"""Small, checked XNU 8796 source adaptations for the Xcode 16 compiler."""
import os
from pathlib import Path
import re
import subprocess


REV = "1b191cb58250d0705d8a51287127505aa4bc0789"
UIO = "bsd/sys/uio_internal.h"
SORT = "bsd/kern/qsort.c"
EVENT = "bsd/skywalk/lib/net_filter_event.c"
EVENT_H = "bsd/skywalk/lib/net_filter_event.h"
PINS = {
    UIO: "74a2036cf69e15e4f1671677896be360fa3aeb28",
    SORT: "74c506b20e179ea8dc0d700da837654efc3a58aa",
    EVENT: "37f4d6f9f26b7c4ad4a21098a8caa5199cef10d5",
    EVENT_H: "97bb200d1a31cc5aaa9312f3bdbf100ca017b04d",
}
# Include declarations in optional configurations, even if they were absent
# from the diagnostic log of the RELEASE target.
KNOWN = {
    "bsd/kern/decmpfs.c": 1, "bsd/kern/kpi_socket.c": 1,
    "bsd/kern/sys_generic.c": 4, "bsd/kern/uipc_syscalls.c": 1,
    "bsd/nfs/nfs_serv.c": 5, "bsd/vfs/vfs_attrlist.c": 5,
    "bsd/vfs/vfs_lookup.c": 1, "bsd/vfs/vfs_quota.c": 4,
    "bsd/vfs/vfs_subr.c": 1, "bsd/vfs/vfs_vnops.c": 1,
    "security/mac_vfs_subr.c": 2,
}
ARRAY = re.compile(
    r"^([ \t]*)uio_stackbuf_t([ \t]+[A-Za-z_]\w*[ \t]*\[UIO_SIZEOF\([^\n;]+\)\])([ \t]*;)",
    re.M,
)


def _require(ok, message):
    if not ok:
        raise ValueError("SWEET16 legacy I/O: " + message)


def _one(source, before, after):
    _require(source.count(before) == 1, "unexpected anchor " + repr(before))
    return source.replace(before, after)


def adapt(root):
    root = Path(root)
    _require(os.environ.get("GITHUB_ACTIONS") == "true" and
             os.environ.get("RUNNER_OS") == "macOS" and
             os.environ.get("GITHUB_REPOSITORY") == "botnetpy/sweet-ram-lab" and
             root.resolve() == Path(os.environ["GITHUB_WORKSPACE"]).resolve() / "xnu" and
             not root.is_symlink() and not (root/"BUILD").exists(), "expected a fresh runner tree")

    def git(*args):
        return subprocess.check_output(["git", "-C", str(root), *args])

    def source(name):
        f = root/name
        _require(f.is_file() and not f.is_symlink() and
                 f.resolve() == root.resolve()/name, "unexpected path " + name)
        return f.read_bytes().decode("utf-8", errors="surrogateescape")

    _require(git("rev-parse", "HEAD").decode().strip() == REV, "unexpected commit")
    for name, expected in PINS.items():
        digest = git("hash-object", "--no-filters", "--", name).decode().strip()
        _require(expected == digest, "unexpected input " + name)
    align = "__attribute__((aligned(_Alignof(union iovecs))))"
    _require("typedef char " + align + " uio_stackbuf_t;" in source(UIO), "unexpected alignment")

    # Put the alignment on the object, leaving the exact byte length and
    # every sizeof(buffer) unchanged. A VLA bound must be evaluated once.
    filenames = git("grep", "-l", "-z", "-w", "uio_stackbuf_t", "HEAD",
                    "--", "*.c").decode().split("\0")
    updates = {}
    counts = {}
    for item in filter(None, filenames):
        _require(item.startswith("HEAD:"), "unexpected git path")
        name = item[len("HEAD:"):]
        previous = git("show", item).decode("utf-8", errors="surrogateescape")
        body = source(name)
        # VFS guards may already be present. Compare just these declarations.
        _require(ARRAY.findall(body) == ARRAY.findall(previous), "changed declarations in " + name)
        edited, n = ARRAY.subn(r"\1char\2 " + align + r"\3", body)
        _require(not re.search(r"\buio_stackbuf_t\s+\w+\s*\[", edited),
                 "unreviewed array syntax in " + name)
        if n:
            _require(edited.count("UIO_SIZEOF(") == body.count("UIO_SIZEOF(") and
                     edited.count(align) == body.count(align) + n, "array layout in " + name)
            counts[name] = n
            updates[name] = edited
    _require(all(counts.get(k) == v for k, v in KNOWN.items()), "missing stack buffers")

    # Only the base alignment test changes. Preserve element-size and swap
    # selection logic, and use an address-width unsigned integer.
    sort = _one(source(SORT), "#include <sys/types.h>",
                "#include <sys/types.h>\n#include <stdint.h>")
    updates[SORT] = _one(sort, "((char *)a - (char *)0) % sizeof(long)",
                          "((uintptr_t)(a)) % sizeof(long)")

    # The declared callback takes a fixed-underlying-type enum. Pass the
    # actual function to the registration API, with no conversion of its type.
    prototype = ("typedef void (*net_filter_event_callback_t) (struct eventhandler_entry_arg,\n"
                 "    enum net_filter_event_subsystems);")
    header = source(EVENT_H)
    _require(prototype in header and "enum net_filter_event_subsystems : uint32_t" in header,
             "unexpected event callback protocol")
    prefix = "net_filter_event_callback(struct eventhandler_entry_arg arg0 __unused,\n    "
    updates[EVENT] = _one(source(EVENT), prefix + "uint32_t state)",
                          prefix + "enum net_filter_event_subsystems state)")
    _require("net_filter_event_register(net_filter_event_callback);" in updates[EVENT],
             "unexpected callback registration")
    for name, body in updates.items():
        (root/name).write_bytes(body.encode("utf-8", errors="surrogateescape"))
    print("SWEET16 aligned", sum(counts.values()), "byte arrays in", len(counts),
          "units, checked qsort address width and network event enum")

"""Static SWEET 8796 storage checks on the temporary Mac.

Inspect real kernel objects, never test doubles. A partial invocation reports
missing evidence and must not replace the failing make exit status. Even the
full audit does not establish that DMA, firmware or MMIO are isolated.
"""
import argparse
import os
from pathlib import Path
import re
import struct
import subprocess

from source import verify

BUILD = Path("xnu/BUILD")
OBJ = BUILD / "obj/RELEASE_ARM64_SWEET"
NAME = "kernel.release.sweet"
# Restrict this scan to identifiable board/controller names. Generic XNU
# filesystem, logging and abstract I/O APIs are not evidence of a device.
FORBIDDEN = re.compile(
    r"^_+(?:sweet_?(?:ufs|scsi|nvme|disk_write|log_|persist(?:ent)?_log)|"
    r"ufs_(?:read_blocks|write_blocks|host|scsi|init|probe)|ufshcd_|"
    r"qcom_ufs|ufs_qcom|sweetin_ufs|sweetin_log_)", re.I)
IMPORTS = {
    "arm_init": {"_sweet_adt_check_seeded_bank"},
    "bsd_init": {"_IOFindBSDRoot", "_IOSecureBSDRoot"},
    "bsd_stubs": {"_sweet_accept_block", "_sweet_accept_char"},
    "IOKitBSDInit": {"_sweet_register_root", "_mdevlookup"},
    "handoff": {"_sweet_boot_validate", "_lab_check_registration"},
    "sweet_binding": {"_sweet_md0_add", "_mdevlookup", "_mdevgetrange"},
    "memdev": {"_buf_seterror", "_buf_biodone"},
}
DEFS = {
    "IOKitBSDInit": {"_IOSetRecoveryBoot", "_IOFindBSDRoot", "_IOSecureBSDRoot"},
    "memdev": {"_mdevadd", "_sweet_accept_block", "_sweet_accept_char", "_sweet_md0_add"},
    "vfs_subr": {"_vfs_mountroot"},
    "handoff": {"_sweet_register_root"},
    "sweet_binding": {"_lab_check_registration"},
    "sweet_boot": {"_sweet_boot_validate"},
    "sweet_adt": {"_sweet_adt_check_seeded_bank"},
}
UNITS = set(IMPORTS) | set(DEFS) | {"IOPolledInterface"}


def require(ok, msg):
    if not ok:
        raise ValueError(msg)


def tool(*args):
    proc = subprocess.run(["xcrun", *args], text=True, capture_output=True, errors="replace")
    require(proc.returncode == 0, f"{args[0]} failed {proc.stderr[:140]}")
    if args[0] == "nm":
        for line in proc.stderr.splitlines():
            require(not line.strip() or line.rstrip().endswith(": no symbols"),
                    "incomplete name scan " + line[:160])
    return proc.stdout


def scan(paths):
    for i in range(0, len(paths), 48):
        names = tool("nm", "-j", *paths[i:i+48]).split()
        bad = sorted(set(s for s in names if FORBIDDEN.search(s)))
        require(not bad, "unexpected storage/log names " + repr(bad[:8]))
    print("SWEET16 storage scanned", len(paths), "inputs for known UFS and board logging names")


def function(ir, name):
    signature = r"^define [^\n]*?@" + name + r"\([^\n]*\{\n(.*?)^\}"
    hits = re.findall(signature, ir, flags=re.M | re.S)
    require(len(hits) == 1, "missing or ambiguous bitcode definition " + name)
    return hits[0]


def constant_result(ir, name, value):
    body = function(ir, name)
    require(re.findall(r"\bret i32 ([^\s,]+)", body) == [str(value)],
            "unexpected return value in " + name)
    # Clang may add stack or debug intrinsics but no platform operations
    # are needed for these two denials.
    require(not re.search(r"\b(?:call|invoke)\b[^\n]*?@(?!llvm\.)", body) and
            not re.search(r"\b(?:store|callbr|asm)\b|(?:call|invoke)[^\n]*?%\w+\(", body),
            "unexpected side effect in " + name)


def inspect_ir(p):
    # Bitcode is never executed. The compiler prints LLVM text only.
    ir = tool("clang", "-target", "arm64-apple-macos13.5", "-x", "ir",
              "-S", "-emit-llvm", str(p), "-o", "-")
    if p.stem == "IOKitBSDInit":
        constant_result(ir, "IOSetRecoveryBoot", 0)
        require("@sweet_register_root(" in function(ir, "IOFindBSDRoot"),
                "RAM handoff missing in IOFindBSDRoot")
        print("SWEET16 storage IR recovery request denied and RAM registration referenced")
    if p.stem == "memdev":
        constant_result(ir, "mdevadd", -1)
        strategy = function(ir, "mdevstrategy")
        for name in ("mdevopen", "mdevrw"):
            require(re.search(r"\b30\b", function(ir, name)),
                    "expected Darwin EROFS value absent from " + name)
        require("@buf_seterror(" in strategy and "@buf_biodone(" in strategy and
                re.search(r"@buf_seterror\([^\n]*\b30\b", strategy) and
                "mdevstrategy: source address" not in ir,
                "missing RAM strategy denial or physical write branch still present")
        print("SWEET16 storage IR generic add denied, EROFS markers in open, rw and strategy")


def inspect_unit(p):
    with p.open("rb") as fh:
        header = fh.read(20)
    magic, = struct.unpack_from("<I", header)
    if magic == 0xfeedfacf:
        check_macho(header, 1)
        kind = "ARM64 object"
    else:
        require(magic in (0x0b17c0de, 0xdec04342), "unrecognized object format")
        if magic == 0x0b17c0de:
            require(struct.unpack_from("<I", header, 16)[0] == 0x100000c,
                    "unexpected bitcode wrapper CPU type")
        kind = "LLVM bitcode"
    defined = set(tool("nm", "-gUj", p).split())
    imports = set(tool("nm", "-uj", p).split())
    missing = (DEFS.get(p.stem, set()) - defined) | (IMPORTS.get(p.stem, set()) - imports)
    require(not missing, "missing storage symbols " + repr(sorted(missing)))
    if p.stem == "IOKitBSDInit":
        for name in ("PEWriteNVRAMProperty", "PEHaltRestart", "IODTNVRAM"):
            require(not any(name in s for s in imports), "unexpected recovery import " + name)
        require(b"recovery-broken-seal-uuid" not in p.read_bytes(), "recovery NVRAM key present")
    if p.stem == "IOPolledInterface":
        for method in ("Open", "Close", "Read", "Write", "Seek", "Flush"):
            require(any("IOPolledFile"+method in s for s in defined), "missing polled " + method)
        for ref in ("for_direct_io", "_VNOP_", "_vnode_open", "_vnode_write", "_vnode_read"):
            require(not any(ref in s for s in imports), "unexpected polled import " + ref)
    if p.stem in ("memdev", "IOKitBSDInit"):
        if kind == "LLVM bitcode":
            inspect_ir(p)
        else:
            # A missing recovery import alone would not catch an indirect
            # call. Require a straight-line denial for the native object.
            fn, value = ("mdevadd", "-1") if p.stem == "memdev" else ("IOSetRecoveryBoot", "0")
            dis = tool("otool", "-tvV", p)
            part = dis.split("_"+fn+":\n")
            require(len(part) == 2, "missing native denial " + fn)
            body = re.split(r"^\S+:\s*$", part[1], maxsplit=1, flags=re.M)[0]
            ops = [re.sub(r"\s+", " ", s.strip().split(";", 1)[0].strip())
                   for s in re.findall(r"^\s*[0-9a-fA-F]{8,16}\s+(.+)$", body, re.M)]
            ops = [s for s in ops if s != "nop"]
            patterns = {"0": r"mov [wx]0, (?:[wx]zr|#(?:0x)?0)",
                        "-1": r"mov [wx]0, #(?:-1|-0x1|0xf{8}|0xf{16})"}
            require(len(ops) == 2 and re.fullmatch(patterns[value], ops[0]) and ops[1] == "ret",
                    "review native denial instructions " + fn)
    print("SWEET16 storage checked", p.name, kind, "registration or policy symbols")


def check_macho(header, filetype):
    magic, cpu, subtype, kind = struct.unpack_from("<4I", header)
    require((magic, cpu, subtype & 0xffffff, kind) == (0xfeedfacf, 0x100000c, 0, filetype),
            "expected plain ARM64 Mach-O")


def check_images(partial):
    images = [OBJ / (NAME+".unstripped.noctf"), BUILD/"dst/System/Library/Kernels"/NAME]
    for p in images:
        if partial and not p.exists():
            print("SWEET16 storage image unavailable", p.name)
            continue
        require(p.is_file() and not p.is_symlink(), "missing regular image " + p.name)
        with p.open("rb") as fh:
            check_macho(fh.read(20), 2)
        require(not tool("nm", "-uj", p).strip(), "image has unresolved names")
        scan([p])
        if p == images[0]:
            public = set(tool("nm", "-gjU", p).split())
            private = {"_sweet_md0_add", "_sweet_register_root", "_sweet_accept_block",
                       "_sweet_accept_char", "_lab_check_registration"}
            require(not private & public, "unexpected public RAM registration API")
        print("SWEET16 storage inspected", p.name, "for imports and controller names")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--partial", action="store_true")
    partial = parser.parse_args().partial
    require(os.getenv("GITHUB_REPOSITORY") == "botnetpy/sweet-ram-lab", "expected lab runner")
    verify()
    # Pair the source checks in storage.py with observed compiled references.
    # No XNU code executes, and no intermediate file leaves the runner.
    inputs, seen, errors = [], set(), []
    for p in sorted(OBJ.rglob("*")):
        if p.suffix not in {".o", ".cpo", ".a"} or not p.is_file():
            continue
        if p.is_symlink() or not p.stat().st_size:
            errors.append("invalid or incomplete input " + p.name)
            continue
        if p.name == "genassym.o" and p.parts[-3:-1] == ("osfmk", "RELEASE"):
            # The XNU rules save genassym as assembly text despite its suffix.
            source = p.read_text(encoding="utf-8")
            require("\0" not in source and re.search(r"^\s*DEFINITION__define__\w+:", source, re.M),
                    "unexpected genassym input")
            continue
        inputs.append(p)
        if p.stem not in UNITS or p.suffix == ".a":
            continue
        try:
            inspect_unit(p)
            seen.add(p.stem)
        except (ValueError, struct.error) as exc:
            errors.append(p.name + " " + str(exc))
    missing = sorted(UNITS - seen)
    print("SWEET16 storage checked", len(seen), "of", len(UNITS), "key units. Missing or unverified", missing)
    if not partial and missing:
        errors.append("missing or unverified required units")
    for check in (lambda: scan(inputs), lambda: check_images(partial)):
        try:
            check()
        except (ValueError, struct.error) as exc:
            errors.append(str(exc))
    for msg in errors[:20]:
        print("SWEET16 storage finding", msg[:220])
    print("SWEET16 storage", "partial" if partial else "full",
          "static inspection only. Physical storage isolation and firmware unverified.")
    if errors:
        raise SystemExit("SWEET16 storage requires review")


if __name__ == "__main__":
    main()

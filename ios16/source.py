"""Verify the XNU 8796 ARM64 seam and derive the pinned memory-device API."""
import os
from pathlib import Path
import re
import subprocess

ROOT = Path("xnu")
PIN = "1b191cb58250d0705d8a51287127505aa4bc0789"


def verify():
    if os.environ.get("GITHUB_ACTIONS") != "true" or os.environ.get("RUNNER_OS") != "macOS":
        raise SystemExit("Requires the temporary macOS runner")
    head = subprocess.check_output(["git", "-C", str(ROOT), "rev-parse", "HEAD"], text=True).strip()
    if head != PIN:
        raise SystemExit("Unexpected XNU revision")
    boot = (ROOT/"pexpert/pexpert/arm64/boot.h").read_text()
    if re.findall(r"^#define BOOT_LINE_LENGTH\s+(\d+)$", boot, re.M) != ["608"]:
        raise SystemExit("Unexpected ARM64 handoff")
    api = (ROOT/"iokit/bsddev/IOKitBSDInit.cpp").read_text()
    decls = []
    for name in ("mdevadd", "mdevlookup", "mdevgetrange"):
        decl, = re.findall(r"^extern (?:dev_t|int) "+name+r"\([\w ,*]+\);$", api, re.M)
        decls.append(decl)
    decls.append(decls[0].replace("mdevadd(", "sweet_md0_add("))
    return "\n".join(decls)+"\n"


if __name__ == "__main__":
    declarations = verify()
    subprocess.run(["git", "-C", str(ROOT), "diff", "--exit-code", "--quiet", "HEAD"], check=True)
    out = Path(os.environ["MD_HEADER_DIRECTORY"])
    if Path(os.environ["RUNNER_TEMP"]).resolve() not in out.resolve().parents:
        raise SystemExit("Output outside temporary directory")
    with (out/"md_api.h").open("x") as f:
        f.write("#include <stdint.h>\n#include <sys/types.h>\n"+declarations)
    print("Verified Apple XNU 8796.141.3", PIN, "and three memory-device declarations")

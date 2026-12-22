"""Check the exact upstream tree and report whether the requested target exists."""
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess

X = Path("xnu")
commit = "ac9718fb1af618d5ce8678d0dc6e8a58f252216f"
if subprocess.check_output(["git","-C",str(X),"rev-parse","HEAD"],text=True).strip()!=commit:
    raise SystemExit("XNU revision changed")
inputs = json.loads(Path("xnu-inputs.json").read_bytes())
for file,expected in inputs.items():
    blob=(X / file).read_bytes()
    if hashlib.sha1(b"blob "+str(len(blob)).encode()+b"\0"+blob).hexdigest()!=expected:
        raise SystemExit("changed XNU input "+file)
config=(X / "makedefs/MakeInc.def").read_text()
targets=sorted(set(t for group in re.findall(r"^SUPPORTED_ARM64_MACHINE_CONFIGS\s*=\s*(.*)$",config,re.M)
                   for t in group.split()))
if not targets or "VMAPPLE" not in targets:
    raise SystemExit("unknown target table")
print("Verified Apple XNU 12377.121.6 and",len(inputs),"source files.")
print("ARM64 targets:", " ".join(targets))
if "SWEET" in targets:
    raise SystemExit("unexpected target requires new review")
print("::warning::No SWEET target in this Apple release. No complete kernel will be generated.")
with open(os.environ["GITHUB_STEP_SUMMARY"],"a") as report:
    report.write("### Kernel build status\n\n")
    report.write("**Blocked at board selection.** XNU 12377.121.6 does not list SWEET. ")
    report.write("No kernel link, runtime isolation or phone recovery has been verified.\n\n")
    report.write("Supported ARM64 entries in the checked source include "+", ".join(targets)+".\n\n")

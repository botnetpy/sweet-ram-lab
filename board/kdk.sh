#!/bin/bash
# Exactly one pinned binary, on the ephemeral public macOS runner only.
# Do not install or execute anything from the image. No uploads or caches.
set -euo pipefail
export LC_ALL=C
test "$GITHUB_ACTIONS" = true && test "$RUNNER_OS" = macOS || exit 1
test "$GITHUB_REPOSITORY" = botnetpy/sweet-ram-lab
test "$KIT_RUNNER" = github-hosted
case "$1" in
    fetch) work=$(mktemp -d "$RUNNER_TEMP/kit.XXXXXX") ;;
    inspect)
        work=${SWEET_KIT_WORK:?missing verified fetch directory}
        test "$(dirname "$work")" = "$RUNNER_TEMP"
        [[ "$(basename "$work")" =~ ^kit\.[a-zA-Z0-9]{6}$ ]]
        test -d "$work" && test ! -L "$work" || exit 1
        ;;
    *) exit 1 ;;
esac
dmg="$work/kit.dmg"
vol="$work/vol"
url=https://github.com/dortania/KdkSupportPkg/releases/download/25F71/Kernel_Debug_Kit_26.5_build_25F71.dmg
sum=90ed319cd1ba6e23d1eefcee89fa1b10743f4cf60b85208ae52aa9f45543c7aa
df -h "$work"
if test "$1" = fetch; then
    curl --fail --silent --show-error --location --proto '=https' --proto-redir '=https' \
        --connect-timeout 25 --speed-limit 8192 --speed-time 50 --max-time 300 \
        --retry 1 --max-filesize 1179313408 --output "$dmg" "$url"
fi
test -f "$dmg" && test ! -L "$dmg" || exit 1
test "$(stat -f %z "$dmg")" = 1179313408
printf '%s  %s\n' "$sum" "$dmg" | shasum -a 256 -c -
echo "Verified pinned image SHA-256 $sum"
if test "$1" = fetch; then
    printf 'SWEET_KIT_WORK=%s\n' "$work" >> "$GITHUB_ENV"
    exit 0
fi
mkdir "$vol"
hdiutil attach -readonly -nobrowse -noautoopen -mountpoint "$vol" "$dmg" </dev/null
trap 'hdiutil detach "$vol"' EXIT
shopt -s nullglob
packages=("$vol"/*.pkg)
if test "${#packages[@]}" -ne 1; then echo 'Expected one Apple installer package'; exit 1; fi
pkg=${packages[0]}
test -f "$pkg" && test ! -L "$pkg" || exit 1
pkgutil --check-signature "$pkg" | tee "$work/signature"
python3 - "$work/signature" <<'PY'
from pathlib import Path
import re, sys
report = Path(sys.argv[1]).read_text()
certs = re.findall(r'^\s*\d+\.\s+([^\n]+)', report, re.M)
if not re.search(r'^\s*Status: signed Apple Software\s*$',report,re.M):
    raise SystemExit("Expected macOS verification of Apple Software")
if certs != ["Software Update","Apple Software Update Certification Authority","Apple Root CA"]:
    raise SystemExit("Unexpected signer chain")
# https://support.apple.com/en-us/102130
fps = re.findall(r'SHA256 Fingerprint:\s*((?:[A-F0-9]{2}\s+){31}[A-F0-9]{2})',report)
if len(fps) != 3 or ''.join(fps[1].split()) != '1299E9BFE776A29FF452F8C4F5E55F3B4DFD2934349DD1850B8274F35C71745C':
    raise SystemExit("Mismatch with Apple's published Software Update CA fingerprint")
print("Verified Apple installer signer")
PY
pkgutil --expand-full "$pkg" "$work/expanded"
hdiutil detach "$vol"
trap - EXIT
python3 - "$work/expanded" <<'PY'
from pathlib import Path
import mmap, os, sys, plistlib
from xml.etree import ElementTree
root = Path(sys.argv[1]).resolve()
kits = [p for p in root.rglob("KDK_26.5_25F71.kdk") if p.is_dir() and not p.is_symlink()]
direct = root/"KDK.pkg/Payload"
if not kits and (direct/"System/Library/KernelSupport").is_dir():
    kits.append(direct)
if not kits:
    for f in root.rglob("PackageInfo"):
        if not f.is_file() or f.is_symlink(): continue
        path = ElementTree.parse(f).getroot().get("install-location","").rstrip("/")
        payload = f.parent/"Payload"
        if path == "/Library/Developer/KDKs/KDK_26.5_25F71.kdk" and (payload/"System/Library").is_dir():
            kits.append(payload)
if len(kits) != 1:
    print("Kit names", [p.name for p in root.rglob("*.kdk")][:10])
    print("Support locations", [str(p.relative_to(root)) for p in root.rglob("KernelSupport")][:5])
    raise SystemExit("Expected macOS 26.5 build 25F71 payload")
kit = kits[0].resolve()
kit.relative_to(root)
observed = False
for plist in (kit/"KDKInfo.plist", kit/"System/Library/CoreServices/SystemVersion.plist"):
    if not plist.is_file(): continue
    data = plistlib.loads(plist.read_bytes())
    for key in ("ProductBuildVersion","BuildVersion","Build"):
        build = data.get(key)
        if not isinstance(build, str): continue
        print(plist.name, key, build)
        if build == "25F71": observed = True
found = []
for kernel in sorted((kit/"System/Library/Kernels").glob("kernel.*")):
    if kernel.is_symlink() or not kernel.is_file() or kernel.stat().st_size < 1024: continue
    with kernel.open("rb") as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as view:
        if view.find(b"xnu-12377.121.6~2/RELEASE_ARM64_") >= 0:
            observed = True
            found.append(kernel.name)
print("Matching ARM64 XNU 12377.121.6~2 images",found)
if not observed:
    raise SystemExit("No matching Apple build identifier in KDK")
alias = root.parent/"KDK_26.5_25F71.kdk"
alias.symlink_to(kit, target_is_directory=True)
support = kit/"System/Library/KernelSupport"
headers = list(kit.rglob("TrustCache/API.h"))
print("Apple KDK 26.5 (25F71) expanded in temporary storage")
print("TrustCache headers", [str(p.relative_to(kit)) for p in headers])
for p in kit.rglob("*"):
    if p.name.lower() not in ("trustcache","coreentitlements","libtrustcache.a"): continue
    print("Related KDK item",p.relative_to(kit),"link",p.is_symlink())
    if p.is_dir() and not p.is_symlink():
        print("Related KDK header names",sorted(str(v.relative_to(p)) for v in p.rglob("*.h"))[:35])
for name in ("CoreEntitlements/V2/API.h", "CoreEntitlements/V2/Kernel.h"):
    print(name, "present", any(p.is_file() for p in kit.rglob(name)))
print("KernelSupport present", support.is_dir())
print("RELEASE platform archives", sorted(p.name for p in support.glob('lib*.os.RELEASE.a')))
print("SWEET support archive present", (support/'libSWEET.os.RELEASE.a').is_file())
if len(headers) == 1:
    api = headers[0].resolve()
    api.relative_to(kit)
    if not api.is_file(): raise SystemExit("Bad TrustCache header")
    with open(os.environ['GITHUB_ENV'], 'a') as e:
        print("SWEET_TC_INCLUDE="+str(alias/api.parent.parent.relative_to(kit)),file=e)
with open(os.environ['GITHUB_ENV'], 'a') as e:
    print("SWEET_KDK="+str(alias),file=e)
PY
df -h "$work"

"""Look for genuine build inputs in every signed payload and installed 26.5 SDK."""
import os
import re
from pathlib import Path

if os.environ.get('GITHUB_ACTIONS') != 'true' or os.environ.get('RUNNER_OS') != 'macOS':
    raise SystemExit('temporary macOS runner only')
base = Path(os.environ['SWEET_KIT_WORK']).resolve(strict=True)
root = (base / 'expanded').resolve(strict=True)
kit = Path(os.environ['SWEET_KDK']).resolve(strict=True)
kit.relative_to(root)
api = ('TrustCache/API.h', 'CoreEntitlements/V2/API.h', 'CoreEntitlements/V2/Kernel.h')
platform = 'System/Library/Frameworks/Kernel.framework/Versions/A/PrivateHeaders/platform'
sdk_dir = Path('/Applications/Xcode_26.5.app/Contents/Developer/Platforms').resolve(strict=True)

def bounded(p, boundary):
    try:
        target = p.resolve(strict=True)
        target.relative_to(boundary)
        if target.is_file():
            return target
    except (FileNotFoundError, NotADirectoryError, RuntimeError, ValueError):
        pass
    return None

def inventory(scope, boundary, label):
    seen = {key:set() for key in api}
    for pwd, dirs, files in os.walk(scope, followlinks=False):
        if 'API.h' not in files and 'Kernel.h' not in files:
            continue
        for key in api:
            p = Path(pwd) / Path(key).name
            if not p.as_posix().endswith('/' + key):
                continue
            target = bounded(p, boundary)
            if target:
                seen[key].add(target)
    # Also probe the logical paths directly. Framework version directories can be links.
    for key in api:
        for sub in (platform, 'System/Library/KernelSupport', 'usr/local/include/kernel'):
            p = bounded(scope / sub / key, boundary)
            if p:
                seen[key].add(p)
        print('Header inventory', label, key, len(seen[key]))
    return seen

# No package scripts are executed. Never use links out of the signed expansion.
scan = inventory(root, root, 'all-package-payloads')
print('KDK logical platform directory', (kit/platform).is_dir())
for name in api:
    print('KDK direct platform path', name, bool(bounded(kit/platform/name, root)))
for name, env in zip(api[:2], ('SWEET_TC_INCLUDE', 'SWEET_CE_INCLUDE')):
    hits = scan[name]
    if len(hits) != 1:
        continue
    header = next(iter(hits))
    # Only consume a fully contained header at its exact include path.
    folder = header.parents[len(Path(name).parts)-1]
    if not header.is_relative_to(kit) or folder / name != header:
        print('Additional payload needs manual provenance review', name)
        continue
    if not re.fullmatch(r'[/A-Za-z0-9._-]+', str(folder)):
        raise SystemExit('unsupported KDK include path')
    with open(os.environ['GITHUB_ENV'],'a') as f:
        print(env + '=' + str(folder), file=f)
    print('Selected signed KDK include', name)

# Inspect dependency names as yes/no facts only. Keep the private header on the runner.
for h in scan[api[2]]:
    if not h.is_relative_to(kit) or h.stat().st_size > 1048576:
        continue
    body = h.read_text()
    for term in ('CEKernelAPI_t', 'CEContext_t', 'contextGetLegacyContext', 'CoreEntitlements/V2/API.h'):
        print('Kernel.h references',term,term in body)
sdks = set()
for candidate in sdk_dir.glob('*.platform/Developer/SDKs/*.sdk'):
    resolved = candidate.resolve(strict=True)
    if resolved.is_dir() and resolved.is_relative_to(sdk_dir):
        sdks.add(resolved)
for sdk in sorted(sdks):
    inventory(sdk, sdk_dir, sdk.name)
print('Unique bundled SDKs inspected', len(sdks))
if not sdks:
    raise SystemExit('no SDKs inspected')

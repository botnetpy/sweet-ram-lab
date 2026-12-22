"""Look for genuine build inputs in every signed payload and installed 26.5 SDK."""
import os
import re
from pathlib import Path
from xml.etree import ElementTree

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
# The signed installer can install multiple component payloads into the
# same virtual KDK. Resolve by physical containment rather than assuming
# that all files share a parent with the kernel images.
selected = base / 'signed-apis'
selected.mkdir()
for name in api:
    hits = scan[name]
    if len(hits) != 1:
        raise SystemExit('missing or ambiguous signed input: '+name)
    header = next(iter(hits))
    rel = header.relative_to(root)
    print('Signed package member', str(rel))
    payload = next((p for p in header.parents if p.name == 'Payload' and p.is_relative_to(root)),None)
    if not payload:
        raise SystemExit('unexpected component path')
    manifest = bounded(payload.parent / 'PackageInfo', root)
    if not manifest or manifest.parent != payload.parent:
        raise SystemExit('missing signed component metadata')
    metadata = ElementTree.parse(manifest).getroot()
    location = metadata.get('install-location','')
    ident = metadata.get('identifier','')
    print('Package metadata',repr(ident),repr(location))
    component = 'KDK' if name == api[2] else 'KDK_SDK'
    expected = ('System/Library/KernelSupport' if component == 'KDK' else platform)
    if (metadata.tag != 'pkg-info' or ident != 'com.apple.pkg.'+component+'.25F71' or
            location.rstrip('/') != '/Library/Developer/KDKs/KDK_26.5_25F71.kdk' or
            rel != Path(component+'.pkg')/'Payload'/expected/name):
        raise SystemExit('unexpected 25F71 component identity or include path')
    folder = header.parents[len(Path(name).parts)-1]
    if not folder.is_relative_to(payload) or folder/name != header or not header.stat().st_size:
        raise SystemExit('unexpected include path')
    # Expose only the two named families, leaving all Apple files intact.
    family = name.split('/')[0]
    source = folder / family
    for item in source.rglob('*.h'):
        real = bounded(item,root)
        if real is None or not real.is_relative_to(payload) or real != item:
            raise SystemExit('unexpected header redirection')
        target = selected / item.relative_to(folder)
        target.parent.mkdir(parents=True,exist_ok=True)
        if target.is_symlink():
            if target.resolve(strict=True) != real:
                raise SystemExit('conflicting headers in signed packages')
        else:
            target.symlink_to(real)
    if (selected/name).resolve(strict=True) != header:
        raise SystemExit('API identity check failed')
    print('Selected signed KDK include', name)
if not re.fullmatch(r'[/A-Za-z0-9._-]+',str(selected)):
    raise SystemExit('unsupported temporary folder name')
with open(os.environ['GITHUB_ENV'],'a') as f:
    print('SWEET_SIGNED_APIS='+str(selected),file=f)
    # This exact payload and installation prefix were checked for both API families.
    sdk_payload = root / 'KDK_SDK.pkg' / 'Payload'
    if sdk_payload.resolve(strict=True) != sdk_payload:
        raise SystemExit('unexpected SDK payload link')
    print('SWEET_KDK_SDK='+str(sdk_payload),file=f)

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

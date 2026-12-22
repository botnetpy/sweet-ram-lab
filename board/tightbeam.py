"""Read-only Tightbeam inventory for the SWEET build on a temporary Mac."""
import os
from pathlib import Path
import re
import subprocess
import sys


STARTUP = '_tb_transport_startup'
PLATFORM = Path('usr/local/lib/kernel/platform')
ARCHIVE = PLATFORM / 'libTightbeam.a'


def xcrun(*args):
    # Only derived facts leave this process. Suppress tool diagnostics and paths.
    try:
        proc = subprocess.run(['xcrun', *args], stdout=subprocess.PIPE,
                              stderr=subprocess.DEVNULL, text=True, errors='replace',
                              timeout=45)
    except (OSError, subprocess.TimeoutExpired):
        return None
    return proc.stdout if proc.returncode == 0 else None


def regular(path, root):
    try:
        return (path.resolve(strict=True).is_relative_to(root) and
                path.is_file() and path.stat().st_size > 0)
    except (OSError, RuntimeError):
        return False


def label(path):
    return re.sub('[^A-Za-z0-9._+-]', '_', path.name)[:100]


def inventory():
    expanded = (Path(os.environ['SWEET_KIT_WORK']) / 'expanded').resolve(strict=True)
    sdk = xcrun('--sdk', 'macosx', '--show-sdk-path')
    if not sdk or not sdk.strip():
        raise SystemExit('Tightbeam SDK lookup failed')
    sdk = Path(sdk.strip()).resolve(strict=True)
    sdk.relative_to(Path(os.environ['DEVELOPER_DIR']).resolve(strict=True))
    roots = [('SDK', sdk)]
    for component in ('KDK', 'KDK_SDK'):
        root = Path(os.environ['SWEET_' + component]).resolve(strict=True)
        if root != expanded / (component + '.pkg') / 'Payload':
            raise SystemExit('Unexpected Tightbeam package location')
        roots.append((component, root))

    matched = []
    for scope, root in roots:
        # MakeInc.def probes only SDKROOT and KDKROOT. The SDK component
        # extracted from the Apple package is a separate tree on this runner.
        print('Tightbeam', scope, 'canonical archive', regular(root / ARCHIVE, root),
              'exports', regular(root / ARCHIVE.with_suffix('.exports'), root))
        checked = unknown = found = 0
        archives = set(root.rglob('*.a'))
        if regular(root / ARCHIVE, root):
            archives.add(root / ARCHIVE)
        for path in sorted(archives):
            named = 'tightbeam' in path.name.lower()
            if not (named or path.is_relative_to(root / 'usr/local/lib/kernel') or
                    path.is_relative_to(root / 'System/Library/KernelSupport')):
                continue
            if not regular(path, root):
                unknown += 1
                continue
            checked += 1
            archs = xcrun('lipo', '-archs', path)
            arm64e = 'arm64e' in archs.split() if archs else None
            symbols = None
            if arm64e is not False:
                symbols = xcrun('nm', '-arch', 'arm64e', '-gU', path)
            provides = None if symbols is None else bool(re.search(
                r'\bT\s+' + STARTUP + r'\s*$', symbols, re.MULTILINE))
            if arm64e is None or (arm64e and symbols is None):
                unknown += 1
            if provides and arm64e:
                found += 1
                if path == root / ARCHIVE and regular(path.with_suffix('.exports'), root):
                    matched.append((scope,path.parent))
            if named or provides:
                print('Tightbeam candidate', scope, label(path),
                      'canonical', path == root / ARCHIVE, 'arm64e', arm64e,
                      'startup text definition', provides,
                      'paired exports', regular(path.with_suffix('.exports'), root))
        print('Tightbeam', scope, 'archives checked', checked,
              'arm64e providers', found, 'inconclusive', unknown)
    expected = (expanded / 'KDK_SDK.pkg/Payload' / PLATFORM).resolve(strict=True)
    if matched != [('KDK_SDK', expected)] or not re.fullmatch(r'[/A-Za-z0-9._-]+',str(expected)):
        raise SystemExit('Reject unexpected Tightbeam selection')
    if str(expected) != os.environ.get('SWEET_TIGHTBEAM_DIR'):
        raise SystemExit('Tightbeam build directory differs from verified source')
    print('Tightbeam selected signed 25F71 SDK ARM64e provider and matching exports')


def consumers(directory):
    build = Path('xnu/BUILD').resolve(strict=True)
    root = Path(directory).resolve(strict=True)
    root.relative_to(build)
    from export_view import compiled_inputs
    objects = sorted(compiled_inputs(p for p in root.rglob('*') if p.suffix in ('.o', '.cpo')
                     and 'SWEET' in str(p.relative_to(build))
                     and regular(p, root)))
    callers = []
    other = set()
    skipped = 0

    def inspect(batch):
        nonlocal skipped
        imports = xcrun('nm', '-uj', *batch)
        if imports is None and len(batch) == 1:
            skipped += 1
            return
        # Avoid relying on nm's filename formatting for multiple inputs.
        names = {line.split()[-1] for line in (imports or '').splitlines() if line.strip()}
        other.update(n for n in names if n.startswith('_tb_') and n != STARTUP)
        if imports is not None and STARTUP not in names:
            return
        if len(batch) > 1:
            half = len(batch) // 2
            inspect(batch[:half])
            inspect(batch[half:])
            return
        obj = batch[0]
        arm_imports = xcrun('nm', '-arch', 'arm64e', '-uj', obj)
        callers.append(label(obj))
        print('Tightbeam startup import', label(obj), 'arm64e nm confirmation',
              STARTUP in arm_imports.split() if arm_imports is not None else 'unknown')

    for start in range(0, len(objects), 48):
        inspect(objects[start:start + 48])
    print('Tightbeam SWEET objects', len(objects), 'unreadable objects', skipped,
          'startup consumers', len(callers), 'other distinct tb imports', len(other))


if __name__ == '__main__':
    if os.environ.get('GITHUB_ACTIONS') != 'true' or os.environ.get('RUNNER_OS') != 'macOS':
        raise SystemExit('temporary macOS runner only')
    if len(sys.argv) == 1:
        inventory()
    elif len(sys.argv) == 2:
        consumers(sys.argv[1])
    else:
        raise SystemExit('usage: tightbeam.py [OBJROOT]')

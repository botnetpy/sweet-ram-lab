#!/bin/bash
# Apple-source XNU build probe. All dependencies and products stay on the runner.
set -euo pipefail
test "$GITHUB_ACTIONS" = true
test "$RUNNER_OS" = macOS
test "$GITHUB_REPOSITORY" = botnetpy/sweet-ram-lab
test "$(uname -m)" = x86_64
test -z "${KDKROOT:-}"
test -z "${SWEET_KDK:-}"
test "$(git -C xnu rev-parse HEAD)" = 1b191cb58250d0705d8a51287127505aa4bc0789
test "$(git -C versions rev-parse HEAD)" = f3b52ca75ee842a8ac593bd7b03f9f4768c15755
test "$(git -C dispatch rev-parse HEAD)" = cdb61e93e803d0093635f356753a9a30c09836db
test ! -e xnu/BUILD/obj/RELEASE_ARM64_SWEET
export LC_ALL=C
out=$(mktemp -d "$RUNNER_TEMP/sweet16.XXXXXX")
export SWEET16_OVERLAY="$out/overlay" SWEET16_SOURCE="$PWD/xnu"
sdk=$SWEET16_OVERLAY
mkdir -p "$sdk"

# Sonoma runners have retired. Probe the earliest installed 16.x toolchain
# on Sequoia and report its actual IIG compatibility with this older XNU.
DEVELOPER_DIR=$(python3 - <<'PY'
from pathlib import Path
import re
candidates = {}
for p in Path('/Applications').glob('Xcode_16*.app'):
    m = re.fullmatch(r'Xcode_(16(?:\.\d+){0,2})\.app',p.name)
    dev = p / 'Contents/Developer'
    if m and (dev / 'usr/bin/xcodebuild').is_file():
        candidates[tuple(map(int,m[1].split('.')))] = dev
if not candidates:
    raise SystemExit('SWEET16 needs a preinstalled Xcode 16.x')
print(candidates[min(candidates)])
PY
)
export DEVELOPER_DIR
xcodebuild -version
xcrun --find iig
sdkpath=$(xcrun --sdk macosx --show-sdk-path)
PLATFORMPATH=$(xcrun --sdk macosx --show-sdk-platform-path)
SDKVERSION=$(xcrun --sdk macosx --show-sdk-version)
export PLATFORMPATH SDKVERSION PLATFORM=MacOSX
export RC_DARWIN_KERNEL_VERSION=22.6.0
export RC_ProjectNameAndSourceVersion=xnu-8796.141.3
echo "SWEET16 XNU 8796.141.3 Mac SDK $SDKVERSION, RELEASE ARM64 SWEET, no KDK"

# macOS does not supply GNU timeout. Give each build a separate process
# group so an expired step cannot continue writing into the next step.
step() {
    local label=$1 seconds=$2
    shift 2
    python3 - "$label" "$seconds" "$out/$label.log" "$@" <<'PY'
from collections import Counter
from pathlib import Path
import os, re, signal, subprocess, sys
name, seconds, logfile, *command = sys.argv[1:]
seconds = int(seconds)
if not 1 <= seconds <= 1800:
    raise SystemExit('Unexpected build budget')
print('SWEET16 starting',name,'time limit',seconds,'seconds',flush=True)
with open(logfile,'wb') as log:
    child = subprocess.Popen(command,stdout=log,stderr=subprocess.STDOUT,start_new_session=True)
    try:
        rc = child.wait(timeout=seconds)
    except subprocess.TimeoutExpired:
        try:
            os.killpg(child.pid,signal.SIGTERM)
            child.wait(timeout=6)
        except subprocess.TimeoutExpired:
            os.killpg(child.pid,signal.SIGKILL)
            child.wait()
        except ProcessLookupError:
            child.wait()
        rc = 124
        print('SWEET16 time limit reached. Counts are partial.')
errors, failed, warnings, symbols = Counter(), Counter(), Counter(), set()
with open(logfile,errors='replace') as log:
    for line in log:
        line = re.sub(r'\x1b\[[0-9;]*m','',line).strip()
        if 'warning:' in line:
            flag = re.search(r'\[(-W[^]]+)\]',line)
            warnings[flag[1] if flag else 'other'] += 1
        match = re.search(r'\*\*\* \[([^]]+)\] Error [1-9]',line)
        if match:
            failed[Path(match[1]).name[:100]] += 1
        match = re.match(r'"([^"]+)", referenced from:',line)
        if match:
            symbols.add(re.sub(r'[^a-zA-Z0-9_$.:<> ()~+-]','?',match[1])[:100])
        if re.search(r'\b(?:fatal )?error:|^(?:ld(?:64)?|libtool|xcrun|xcodebuild):|'
                     r'^make(?:\[\d+\])?: \*\*\* (?!\[)|No such file|command not found|'
                     r'Unable to locate|not a valid SDK|[Pp]ermission denied',line):
            if 'warning:' not in line:
                msg = re.sub(r'/Users/runner/[^ :]+/','',line)
                errors[re.sub(r'[\x00-\x1f]', ' ',msg)[:220]] += 1
print('SWEET16',name,'exit',rc,'distinct diagnostic lines',len(errors),
      'failed targets',len(failed),'warnings',sum(warnings.values()))
if rc:
    groups = Counter()
    examples = {}
    for msg,n in errors.most_common():
        warning = re.search(r'\[-Werror,(-W[^]]+)',msg)
        kind = warning[1] if warning else re.split(r'(?:fatal )?error: ',msg)[-1]
        kind = re.sub(r'\b0[xX][0-9a-fA-F]+\b|\b\d+\b','N',kind)
        groups[kind] += n
        examples.setdefault(kind,msg)
    for kind,n in groups.most_common(48):
        msg = examples[kind]
        print('SWEET16 error',n,msg)
    for path in ('sweet_', 'handoff.', 'memdev.', 'IOKitBSDInit.', 'bsd_init.', 'arm_init.', 'vfs_subr.'):
        selected = [s for s in errors if path in s and '-Werror,' not in s]
        for msg in selected[:4]:
            print('SWEET16 board diagnostic',msg)
    for target,n in failed.most_common(16):
        print('SWEET16 failed target',n,target)
    if warnings:
        print('SWEET16 largest warning groups',warnings.most_common(6))
if name == 'kernel':
    objs = Path('xnu/BUILD/obj/RELEASE_ARM64_SWEET')
    paths = [p for p in objs.rglob('*') if p.is_file() and p.stat().st_size]
    counts = Counter(p.suffix for p in paths if p.name != 'genassym.o')
    board = {'start','pmap','locore','pcb','cswitch','machine_routines_asm','cpu','machine_routines',
             'sweet_boot','sweet_adt','sweet_irq','sweet_irq_el1','handoff',
             'sweet_binding','memdev','vfs_subr','arm_init','IOKitBSDInit','bsd_init'}
    print('SWEET16 observed units',sorted(p.name for p in paths if p.stem in board and p.suffix in {'.o','.cpo'}))
    for opt in ('CONFIG_ENFORCE_SIGNED_CODE','CONFIG_KERNEL_INTEGRITY','CONFIG_SECURE_BSD_ROOT',
                'CONFIG_PMAP_PPL','KPC','KPERF','CONFIG_EMBEDDED','NOS_ARM_PMAP','NOS_ARM_ASM'):
        definitions = set()
        for file in paths:
            if file.name not in ('.CFLAGS','config.h','config.cflags','config.cppflags'):
                continue
            definitions.update(re.findall(r'(?:-D|#define[ \t]+)'+opt+r'(?:[= \t]+([01]))?\b',file.read_text(errors='replace')))
        if definitions:
            print('SWEET16 generated option',opt,sorted(definitions))
    print('SWEET16 nonempty object files excluding genassym',counts['.o'],counts['.cpo'])
    print('SWEET16 raw linker product present',
          any(p.name == 'kernel.release.sweet.unstripped.noctf' for p in paths))
    if symbols:
        print('SWEET16 distinct reported linker names',len(symbols))
        for sym in sorted(symbols)[:32]:
            print('SWEET16 unresolved',sym)
    elif rc:
        print('SWEET16 no undefined-name block parsed. Link success unconfirmed.')
sys.exit(rc if rc >= 0 else 128 - rc)
PY
}

# Resolve XNU's symbol aliasing input from the pinned Apple version tools,
# without altering the registered SDK or making an external SDK directory.
cat > "$out/aliasing.sh" <<'EOF'
#!/bin/bash
set -eu
exec "$SWEET16_SOURCE/bsd/sys/make_symbol_aliasing.sh" "$SWEET16_OVERLAY" "$2"
EOF
chmod +x "$out/aliasing.sh"
args=(SDKROOT=macosx MAKE_SYMBOL_ALIASING="$out/aliasing.sh")
step versions 60 make -C versions DSTROOT="$sdk" install_script install_header install_kernel_symlink
test -x "$sdk/usr/local/libexec/availability.pl"
deps=0
if step headers 210 make -C xnu -j4 "${args[@]}" ARCH_CONFIGS="X86_64 ARM64" installhdrs; then
    ditto xnu/BUILD/dst "$sdk"
else
    deps=1
fi
headers="$sdk/System/Library/Frameworks/Kernel.framework/Versions/A"
mkdir "$out/inc"
ln -s "$PWD/xnu/osfmk/atm" "$out/inc/atm"
incs="$PWD/dispatch $PWD/xnu/libkern/firehose $out/inc $headers/PrivateHeaders $headers/Headers"
incs="$incs $sdk/usr/local/include $sdk/usr/local/include/os $sdk/usr/local/include/firehose"
if step firehose 150 xcodebuild -project dispatch/libdispatch.xcodeproj install -sdk macosx \
    -target libfirehose_kernel ARCHS=arm64 VALID_ARCHS=arm64 ONLY_ACTIVE_ARCH=NO \
    HEADER_SEARCH_PATHS="\$(inherited) $incs" \
    OTHER_CFLAGS="\$(inherited) -idirafter $PWD/xnu/osfmk -idirafter $PWD/xnu/libkern" \
    PRODUCT_NAME=firehose_kernel DSTROOT="$out/firehose"; then
    ditto "$out/firehose/usr/local" "$sdk/usr/local"
    xcrun lipo "$sdk/usr/local/lib/kernel/libfirehose_kernel.a" -verify_arch arm64
    echo 'SWEET16 Firehose plain ARM64 slice verified'
else
    deps=1
fi
# Limit the architecture selection to this standalone SWEET invocation.
# Leave all code signing, secure root, page map and compiler policy intact.
incs="-I$sdk/usr/local/include/kernel -I$sdkpath/usr/local/include/kernel"
platform="-I$headers/PrivateHeaders/platform -I$headers/Headers/platform"
platform="$platform -I$sdkpath/System/Library/Frameworks/Kernel.framework/PrivateHeaders/platform"
libs="-L$sdk/usr/local/lib/kernel -L$sdkpath/usr/local/lib/kernel -L$sdkpath/usr/local/lib/kernel/platform"
kernel_result=0
step kernel "${SWEET16_KERNEL_SECONDS:-1320}" make -C xnu -k -j4 "${args[@]}" \
    ARCH_STRING_FOR_CURRENT_MACHINE_CONFIG=arm64 \
    "INCFLAGS_SDK=$incs" "INCFLAGS_PLATFORM=$platform" "LDFLAGS_KERNEL_SDK=$libs" \
    TARGET_CONFIGS='RELEASE ARM64 SWEET' install_kernels || kernel_result=$?
if ((kernel_result)); then
    python3 ios16/audit_storage.py --partial || echo 'SWEET16 partial storage audit has findings'
    exit "$kernel_result"
fi
test "$deps" -eq 0
python3 ios16/audit_storage.py

python3 - <<'PY'
from pathlib import Path
import hashlib, struct, subprocess
files = [p for p in Path('xnu/BUILD/dst').rglob('kernel.release.sweet')
         if p.is_file() and not p.is_symlink() and '.dSYM' not in str(p)]
if len(files) != 1:
    raise SystemExit('SWEET16 missing or ambiguous installed kernel')
p, = files
b = p.read_bytes()
magic, cpu, subtype, kind, count, size = struct.unpack_from('<6I',b)
if (magic,cpu,subtype & 0xffffff,kind) != (0xfeedfacf,0x100000c,0,2):
    raise SystemExit('SWEET16 expected plain ARM64 executable')
if not count or not 8*count <= size <= len(b)-32:
    raise SystemExit('SWEET16 invalid Mach-O command extent')
if subprocess.check_output(['xcrun','nm','-uj',p],text=True).strip():
    raise SystemExit('SWEET16 unexpected undefined imports')
print('SWEET16 linked ARM64 release',len(b),'SHA256',hashlib.sha256(b).hexdigest())
print('SWEET16 compile evidence only. Storage isolation, trusted boot and device support unverified.')
PY

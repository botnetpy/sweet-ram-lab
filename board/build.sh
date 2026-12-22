#!/bin/bash
# Isolated runner only. No phone, signing keys, SDK modifications or artifact uploads.
set -euo pipefail
test "$GITHUB_ACTIONS" = true
test -z "${SWEET_SOURCE_CONTRACT:-}" || exit 1
test "$(uname -m)" = x86_64
test -s "${SWEET_BOARD_ARCHIVE:?missing board archive}"
test "$(basename "$SWEET_BOARD_ARCHIVE")" = libSWEET.os.RELEASE.a
export DEVELOPER_DIR=/Applications/Xcode_26.5.app/Contents/Developer
xcodebuild -version
test "$(xcrun --sdk macosx --show-sdk-version)" = 26.5
python3 - <<'PY'
from pathlib import Path
import subprocess
sdk = Path(subprocess.check_output(["xcrun","--sdk","macosx","--show-sdk-path"],text=True).strip())
for filename in ("TrustCache/API.h","CoreEntitlements/V2/API.h"):
    print("SDK",filename,[str(f.relative_to(sdk)) for f in sdk.rglob(filename) if f.is_file()][:4])
PY
out=$(mktemp -d "$RUNNER_TEMP/xnu.XXXXXX")
sdk="$out/overlay"
mkdir "$sdk"
for arch in arm64 arm64e; do
    echo "Compiler profile $arch"
    xcrun clang -arch "$arch" -march=armv8.2-a -dM -E -x c /dev/null | grep -E 'arm64|PAUTH|PAC_|__ARM_FEATURE_BTI' || true
done
k="${SWEET_KDK:?missing verified Apple build inputs}"
test -d "$k" && test "$(basename "$k")" = KDK_26.5_25F71.kdk || exit 1
kdk_args=("KDKROOT=$k")
signed="${SWEET_SIGNED_APIS:?signed package API inputs missing}"
test "$signed" = "$(cd "$SWEET_KIT_WORK" && pwd -P)/signed-apis"
for path in TrustCache/API.h CoreEntitlements/V2/API.h CoreEntitlements/V2/Kernel.h; do
    test -s "$signed/$path"
    printf '#if !__has_include(<%s>)\n#error Missing signed header\n#endif\n' "$path" |
        xcrun clang -target arm64e-apple-macos26.5 -nostdinc -I"$signed" -E -x c - >/dev/null
    echo "ARM64e preprocessor resolved $path from verified package"
done
if test ! -f "${k:-}/System/Library/KernelSupport/libSWEET.os.RELEASE.a"; then
    echo 'Apple KDK lacks a SWEET library. Using the separately built partial archive.'
fi

export SWEET_TIGHTBEAM_DIR="$SWEET_KDK_SDK/usr/local/lib/kernel/platform"
python3 board/tightbeam.py

trial() {
    local name=$1 status=0
    shift
    echo "=== $name ==="
    "$@" > "$out/$name.log" 2>&1 || status=$?
    echo "$name exit $status" | tee -a "$GITHUB_STEP_SUMMARY"
    if ((status)) && test "$name" != kernel; then
        grep -Ei 'fatal|error:|failed|cannot|unsupported|not found|No such| \*\*\*|denied|missing|unknown (argument|option)' "$out/$name.log" | awk '!seen[$0]++ && ++k<=40' | cut -c1-360 || true
        grep -E 'fatal error:|error: .*required|error: .*support|error: SWEET' "$out/$name.log" | awk '!seen[$0]++ && ++k<=25' | cut -c1-360 || true
        tail -10 "$out/$name.log" | cut -c1-360
    fi
    if test "$name" = kernel; then
        python3 board/diagnostics.py "$out/$name.log"
        python3 board/tightbeam.py xnu/BUILD
        echo 'Compilation progress'
        SWEET_MAKE_EXIT="$status" python3 - <<'PY'
from pathlib import Path
import os
import subprocess
from board.monitor.check_pin import inspect, inspect_pages
from board.export_view import audit
files = [p for p in Path('xnu/BUILD').rglob('*') if 'SWEET' in str(p) and p.is_file()]
print('SWEET object counts', {ext:sum(p.suffix==ext and p.stat().st_size>0 for p in files) for ext in ('.o','.cpo')})
wanted = set('monotonic IOUserServer KUNCUserNotifications kdp caches sweet_boot sweet_binding sweet_irq handoff vfs_bio cpu arm_init IOKitBSDInit vfs_cache IOSkywalkSupport'.split())
wanted.update('IOPolledInterface cpuid machine_routines_common sleh pcb kperfbsd kern_descrip systrace kern_sysctl kern_mib thread_call unix_signal frag6 necp trie_utility model_dep callstack OSNumber classq_fq_codel tcp_prague'.split())
wanted.update('pe_serial status vm_shared_region vm_shared_region_pager sysctl'.split())
wanted.add('memdev')
required = {
    'cpu': {'_sweet_gate_entry'},
    'machine_routines': {'_sweet_gate_lock','_sweet_client_activate','_sweet_client_fuse'},
    'sweet_client': {'_sweet_platform_exchange','_sweet_seal_same','_sweet_seal_evidence',
                     '_sweet_seal_plan_valid'},
    'handoff': {'_sweet_gate_root','_sweet_hfsx_preflight'},
    'sweet_gate': {'_sweet_vendor_boot_plan','_sweet_vendor_request',
                   '_sweet_vendor_read_protected','_sweet_seal_evidence','_sweet_seal_same'},
    'start': {'_sweet_vendor_pac_bootstrap','_sweet_vendor_pac_reject',
              '_sweet_vendor_cpu_tunables','_sweet_vendor_cpu_reject'},
    'pmap': {'_sweet_vendor_dma_bootstrap','_sweet_vendor_change_pages','_sweet_vendor_check_pages',
             '_code_signing_configuration'},
    'cswitch': {'_sweet_vendor_pac_switch','_sweet_vendor_pac_reject'},
    'machine_routines_asm': {'_sweet_vendor_pac_enable_jop','_sweet_vendor_pac_disable_jop'},
    'status': {'_pmap_auth_user_ptr','_pmap_sign_user_ptr'},
    'sysctl': {'_ml_task_get_disable_user_jop'},
    'vm_shared_region': {'_pmap_sign_user_ptr'},
    'vm_shared_region_pager': {'_ml_default_jop_pid'},
}
wanted.update(required)
definitions = {
    'memdev': {'_sweet_md0_add','_sweet_accept_block','_sweet_accept_char'},
    'machine_routines': {'_ml_enable_monitor', '_ml_device_is_prod_fused'},
    'pmap': {'_pmap_cs_configuration','_pmap_has_iofilter_protected_write'},
    'sweet_client': {'_sweet_client_activate','_sweet_client_fuse','_sweet_vendor_dma_bootstrap',
                     '_sweet_vendor_boot_plan','_sweet_vendor_request','_sweet_vendor_read_protected',
                     '_sweet_vendor_change_pages','_sweet_vendor_check_pages'}
}
wanted.update('locore caches_asm pmap_cs pmap_data pmap_ppl_interface pmap_iommu pmap_misc machine_routines_apple iofilter iofilter_asm gxf_exceptions pinst'.split())
wanted.add('sweet_policy')
confirmed = set()
gate_objects = []
page_objects = []
for obj in files:
    if obj.suffix not in ('.o','.cpo') or obj.stem not in wanted or not obj.stat().st_size:
        continue
    print("SWEET object observed",obj.name)
    if obj.stem == 'start':
        subprocess.run(['python3','board/affinity/verify.py',str(obj)],check=True)
    if obj.stem == 'memdev':
        ir = subprocess.check_output(['xcrun','clang','-target','arm64e-apple-macos26.5',
            '-x','ir','-S','-emit-llvm',str(obj),'-o','-'],text=True)
        if 'mdevstrategy: source address' in ir or not all(s in ir for s in
                ('@mdevstrategy(', '@mdevrw(', '@mdevopen(', '@sweet_md0_add(', '@buf_seterror(')):
            raise SystemExit('Unexpected memory disk object or physical write path')
        print('SWEET read-only memory disk dispatch and registration inspected in release IR')
    if obj.stem == 'sweet_client':
        print('SWEET release session pin verified in',inspect(obj,client=True),'__DATA,__const')
    if obj.stem in definitions:
        defined = subprocess.check_output(['xcrun','nm','-gUj',str(obj)],text=True).splitlines()
        if definitions[obj.stem].difference(defined):
            raise SystemExit('Missing expected definitions in '+obj.name)
        print('SWEET verified definitions',obj.name,*sorted(definitions[obj.stem]))
    if obj.stem in required or obj.stem == 'sweet_policy':
        imports = subprocess.check_output(['xcrun','nm','-uj',str(obj)],text=True).splitlines()
        observed = sorted(set(name for name in imports if name.startswith('_sweet_')))
        if observed:
            print('SWEET monitor imports',obj.name,' '.join(observed))
        if obj.stem in required:
            missing = required[obj.stem].difference(imports)
            if missing:
                print('SWEET missing imports',obj.name,*sorted(missing))
            else:
                confirmed.add(obj.stem)
                print('SWEET verified imports',obj.name,*sorted(required[obj.stem]))
        if obj.stem == 'sweet_gate':
            gate_objects.append(str(obj))
        if obj.stem == 'pmap':
            page_objects.append(obj)
    if obj.stem=='arm_init':
        imports = subprocess.check_output(['xcrun','nm','-uj',str(obj)],text=True).splitlines()
        inputs = {'_sweet_adt_check_seeded_bank':'PE device tree',
                  '_sweet_adt_check_bank':'SPTM bootstrap arguments'}
        selected = [inputs[name] for name in inputs if name in imports]
        if len(selected) != 1:
            raise SystemExit('Review early boot input selection')
        print('SWEET compiled seed input',selected[0])
    if obj.stem=='IOKitBSDInit':
        syms = subprocess.check_output(['xcrun','nm','-uj',str(obj)],text=True).splitlines()
        print('Compiled IOKitBSDInit references AMFI', '_amfi' in syms)
    if obj.stem=='IOPolledInterface':
        refs = subprocess.check_output(['xcrun','nm','-uj',str(obj)],text=True)
        funcs = subprocess.check_output(['xcrun','nm','-gjU',str(obj)],text=True)
        for name in ('IOPolledFileOpen','IOPolledFileClose','IOPolledFileRead',
                     'IOPolledFileWrite','IOPolledFileFlush','IOPolledFileSeek'):
            if name not in funcs:
                raise SystemExit('Missing polled method '+name)
        if any(t in refs for t in ('for_direct_io','_VNOP_','_vnode_open','_vnode_write','_vnode_read')):
            raise SystemExit('Unexpected direct disk reference in polled interface')
        print('SWEET polled interface object checked. No direct file or vnode I/O imports.')
names = ['TrustCache/API.h','CoreEntitlements/V2/API.h','CoreEntitlements/V2/Kernel.h']
seen = {name:0 for name in names}
for f in files:
    if f.suffix not in ('.d','.cpd','.dep','.dtmp','.cdep') and not f.name.endswith('.d.tmp'):
        continue
    data = f.read_bytes()
    for name in names:
        if name.encode() in data:
            seen[name] += 1
for name,count in seen.items():
    print('SWEET dependency files',name,count)
if not gate_objects:
    raise SystemExit('Missing SWEET verifier object')
subprocess.run(['python3','board/monitor/check_pin.py',*gate_objects],check=True)
print('SWEET kernel pin verified in __DATA,__const')
if set(required) != confirmed:
    print('SWEET unconfirmed objects',*sorted(set(required)-confirmed))
    if not int(os.environ['SWEET_MAKE_EXIT']):
        raise SystemExit('Required protected interfaces missing from build')
else:
    print('SWEET verified five previously blocked objects and eight protection dependencies')
for obj in page_objects:
    inspect_pages(obj)
audit(Path('xnu'), Path('xnu/BUILD'), Path(os.environ['SWEET_BOARD_ARCHIVE']))
if not any(obj.name=='memdev.o' and obj.stat().st_size for obj in files):
    raise SystemExit('No release memory disk object')
subprocess.run(['python3','board/postlink.py'],check=True)
if set(required) != confirmed:
    raise SystemExit('Required protected interfaces missing from build')
PY
        find xnu/BUILD -path '*SWEET*' -type f \( -name 'config*.h' -o -name '*.cflags' -o -name '.CFLAGS' \) \
            -exec grep -Eoh 'CONFIG_(PMAP_PPL|KERNEL_INTEGRITY|SECURE_BSD_ROOT|CPU_COUNTERS|SPTM)(=[[:digit:]]+)?' {} + | sort -u || true
        grep -E '(^|[[:space:]])(CC|CXX|C\+\+|AS|LD|MIG|IIG|COMPILE) ' "$out/$name.log" | tail -12 | cut -c1-180 || true
        find xnu/BUILD -type f -name '*.o' | wc -l
    fi
    return "$status"
}

# Use Xcode's registered SDK for tool lookup. Stage extra inputs separately.
export PLATFORMPATH="$(xcrun -sdk macosx -show-sdk-platform-path)"
export PLATFORM=MacOSX
export SDKVERSION="$(xcrun -sdk macosx -show-sdk-version)"
# Darwin version for the pinned 26.5 release.
export RC_DARWIN_KERNEL_VERSION=25.5.0
export RC_ProjectNameAndSourceVersion=xnu-12377.121.6
export SWEET_OVERLAY="$sdk" SWEET_XNU="$PWD/xnu"
cat > "$out/aliasing.sh" <<'ALIAS'
#!/bin/bash
set -eu
exec "$SWEET_XNU/bsd/sys/make_symbol_aliasing.sh" "$SWEET_OVERLAY" "$2"
ALIAS
chmod +x "$out/aliasing.sh"
makeflags=(SDKROOT=macosx MAKE_SYMBOL_ALIASING="$out/aliasing.sh")
cmake=$(command -v cmake || echo "$ANDROID_HOME/cmake/3.31.5/bin/cmake")
ninja=$(command -v ninja || echo ninja)
deps=0
if trial versions make -C versions install CMAKE="$cmake" NINJA="$ninja"; then
    ditto versions/dst/usr/local/libexec "$sdk/usr/local/libexec"
else
    deps=1
fi
if trial headers make -C xnu -j4 "${makeflags[@]}" ARCH_CONFIGS="X86_64 ARM64" installhdrs; then
    ditto xnu/BUILD/dst "$sdk"
else
    deps=1
fi
find "$sdk" -name atomic_private.h
headers="$sdk/System/Library/Frameworks/Kernel.framework/Versions/A"
mkdir "$out/includes"
ln -s "$PWD/xnu/osfmk/atm" "$out/includes/atm"
incs="$PWD/xnu/libkern/firehose $out/includes $sdk/usr/local/include $headers/PrivateHeaders $headers/Headers"
if trial firehose xcodebuild -project dispatch/libdispatch.xcodeproj install -sdk macosx \
    HEADER_SEARCH_PATHS="\$(inherited) $incs" \
    OTHER_CFLAGS="\$(inherited) -idirafter $PWD/xnu/osfmk -idirafter $PWD/xnu/libkern" \
    ARCHS='x86_64 arm64e' VALID_ARCHS='x86_64 arm64e' -target libfirehose_kernel \
    PRODUCT_NAME=firehose_kernel DSTROOT="$out/dispatch"; then
    ditto "$out/dispatch/usr/local" "$sdk/usr/local"
else
    deps=1
fi
echo 'make TARGET_CONFIGS="RELEASE ARM64 SWEET" install_kernels'
# Preserve order and warnings. Advertise only real directories to clang.
sdk_inc="-I$signed" platform_inc= sdk_lib=
for prefix in "$sdk" "$(xcrun -sdk macosx -show-sdk-path)" "$k" "$SWEET_KDK_SDK"; do
    if ! test -d "$prefix"; then continue; fi
    fw="$prefix/System/Library/Frameworks/Kernel.framework/Versions/A"
    for d in "$prefix/usr/local/include/kernel" "$prefix/usr/local/include/iBoot" "$fw/PrivateHeaders/AppleFeatures"; do
        if test -d "$d"; then sdk_inc="$sdk_inc -I$d"; fi
    done
    if test "$prefix" = "$k"; then
        for d in "$fw/PrivateHeaders" "$prefix/System/Library/KernelSupport"; do
            if test -d "$d"; then sdk_inc="$sdk_inc -I$d"; fi
        done
    fi
    for d in "$fw/Headers/platform" "$fw/PrivateHeaders/platform"; do
        if test -d "$d"; then platform_inc="$platform_inc -I$d"; fi
    done
    for d in "$prefix/usr/local/lib/kernel" "$prefix/usr/local/lib/kernel/platform"; do
        if test -d "$d"; then sdk_lib="$sdk_lib -L$d"; fi
    done
done
case "$sdk_inc $platform_inc" in
    *board/interfaces*) echo 'Refusing source-test include paths' >&2; exit 1 ;;
esac
# Keep compiling independent files after an error. make -k still fails the
# build and never links a target whose prerequisites failed.
trial kernel make -C xnu -k -j4 "${makeflags[@]}" "${kdk_args[@]}" \
    "SWEET_BOARD_ARCHIVE=$SWEET_BOARD_ARCHIVE" \
    "SWEET_TIGHTBEAM_DIR=$SWEET_TIGHTBEAM_DIR" \
    "INCFLAGS_SDK=$sdk_inc" "INCFLAGS_PLATFORM=$platform_inc" "LDFLAGS_KERNEL_SDK=$sdk_lib" \
    TARGET_CONFIGS='RELEASE ARM64 SWEET' install_kernels
test "$deps" -eq 0
python3 - <<'PY'
from pathlib import Path
import hashlib, struct
files = list(Path('xnu/BUILD/dst').rglob('kernel.release.sweet'))
if not files:
    raise SystemExit('No SWEET release kernel in DSTROOT')
for p in files:
    if p.is_symlink() or not p.is_file():
        raise SystemExit('Expected regular release kernel file')
    body = p.read_bytes()
    magic, cpu, subtype, kind, ncmd, size = struct.unpack_from('<6I', body)
    if (magic, cpu, subtype & 0xffffff, kind) != (0xfeedfacf, 0x100000c, 2, 2):
        raise SystemExit('Expected ARM64e Mach-O executable')
    if not ncmd or size < 8*ncmd or size > len(body) - 32:
        raise SystemExit('Invalid load command extent')
    print(p, len(body), hashlib.sha256(body).hexdigest())
PY
echo 'Linked output requires a separate security and storage audit. No deployment.'

#!/bin/bash
# Isolated runner only. No phone, signing keys, SDK modifications or artifact uploads.
set -euo pipefail
test "$GITHUB_ACTIONS" = true
test "$(uname -m)" = x86_64
export DEVELOPER_DIR=/Applications/Xcode_26.1.1.app/Contents/Developer
xcodebuild -version
out=$(mktemp -d "$RUNNER_TEMP/xnu.XXXXXX")
sdk="$out/overlay"
mkdir "$sdk"
for arch in arm64 arm64e; do
    echo "Compiler profile $arch"
    xcrun clang -arch "$arch" -march=armv8.2-a -dM -E -x c /dev/null | grep -E 'arm64|PAUTH|PAC_|__ARM_FEATURE_BTI' || true
done
kdk_args=()
for k in /Library/Developer/KDKs/KDK_26.5_*.kdk; do
    if test -d "$k"; then kdk_args=("KDKROOT=$k"); break; fi
done
if test ${#kdk_args[@]} -eq 0; then echo 'No matching KDK on runner'; fi
if test ! -f "${k:-}/System/Library/KernelSupport/libSWEET.os.RELEASE.a"; then
    echo 'No SWEET kernel support library on runner'
fi

trial() {
    local name=$1 status=0
    shift
    echo "=== $name ==="
    "$@" > "$out/$name.log" 2>&1 || status=$?
    echo "$name exit $status" | tee -a "$GITHUB_STEP_SUMMARY"
    if ((status)); then
        grep -Ei 'fatal|error:|failed|cannot|unsupported|not found|No such| \*\*\*|denied|missing|unknown (argument|option)' "$out/$name.log" | head -22 | cut -c1-360 || true
        tail -10 "$out/$name.log" | cut -c1-360
    fi
    return "$status"
}

# Use Xcode's registered SDK for tool lookup. Stage extra inputs separately.
export PLATFORMPATH="$(xcrun -sdk macosx -show-sdk-platform-path)"
export PLATFORM=MacOSX
export SDKVERSION="$(xcrun -sdk macosx -show-sdk-version)"
# Darwin version for the pinned 26.5 release, not the host SDK version.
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
if trial headers make -C xnu -j3 "${makeflags[@]}" ARCH_CONFIGS="X86_64 ARM64" installhdrs; then
    ditto xnu/BUILD/dst "$sdk"
else
    deps=1
fi
find "$sdk" -name atomic_private.h
headers="$sdk/System/Library/Frameworks/Kernel.framework/Versions/A"
incs="$sdk/usr/local/include $sdk/usr/local/include/kernel $headers/PrivateHeaders $headers/Headers"
if trial firehose xcodebuild -project dispatch/libdispatch.xcodeproj install -sdk macosx \
    HEADER_SEARCH_PATHS="\$(inherited) $incs" \
    ARCHS='x86_64 arm64e' VALID_ARCHS='x86_64 arm64e' -target libfirehose_kernel \
    PRODUCT_NAME=firehose_kernel DSTROOT="$out/dispatch"; then
    ditto "$out/dispatch/usr/local" "$sdk/usr/local"
else
    deps=1
fi
echo 'make TARGET_CONFIGS="RELEASE ARM64 SWEET" install_kernels'
trial kernel make -C xnu -j3 "${makeflags[@]}" ${kdk_args[@]+"${kdk_args[@]}"} \
    'INCFLAGS_EXTERN=-I$(SRCROOT)/EXTERNAL_HEADERS -I$(SWEET_OVERLAY)/usr/local/include/kernel -I$(SWEET_OVERLAY)/System/Library/Frameworks/Kernel.framework/Versions/A/PrivateHeaders' \
    'LDFLAGS_KERNEL_SDK=-L$(SWEET_OVERLAY)/usr/local/lib/kernel -L$(SDKROOT)/usr/local/lib/kernel -L$(SDKROOT)/usr/local/lib/kernel/platform -L$(KDKROOT)/usr/local/lib/kernel/platform' \
    TARGET_CONFIGS='RELEASE ARM64 SWEET' install_kernels
test "$deps" -eq 0
find xnu/BUILD/dst -type f -name 'kernel*' -print | tee "$out/list"
grep -iq 'kernel.*sweet' "$out/list"
echo 'Linked output requires a separate security and storage audit. No deployment.'

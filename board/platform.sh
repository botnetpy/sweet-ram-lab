#!/bin/bash
# Source-only CI. No package signing, image creation or artifact publication.
set -euo pipefail
test "$GITHUB_ACTIONS" = true
test "$RUNNER_OS" = macOS
export DEVELOPER_DIR=/Applications/Xcode_26.5.app/Contents/Developer
test "$(xcrun --sdk macosx --show-sdk-version)" = 26.5
out=$(mktemp -d "$RUNNER_TEMP/boardlib.XXXXXX")
flags=(-I . -I board/platform -std=c11 -Wall -Wextra -Werror -Wmissing-prototypes)
p=board/platform
exercise() {
    local kind=$1
    shift
    xcrun clang "${flags[@]}" -O1 -g -fsanitize=address,undefined \
        -fno-sanitize-recover=all -fno-omit-frame-pointer "$@" -o "$out/$kind"
    "$out/$kind"
    echo "Sanitized $kind tests passed" | tee -a "$GITHUB_STEP_SUMMARY"
}
exercise trust "$p"/trust/{sweet_tc,test_tc}.c
exercise entitlements "$p"/entitlements/{sweet_entitlements,test_entitlements}.c
exercise monitor "$p"/{sweet_monitor,test_monitor}.c
exercise geometry -I xnu/pexpert -DARM64_BOARD_CONFIG_SWEET "$p"/adt/{sweet_adt,test_adt}.c
bash board/cache/check.sh
bash board/affinity/check.sh
bash board/hfsx/check.sh

# Compile only production units. Apple KDK contents and test harnesses are
# deliberately excluded. Check that the compiler selected authenticated calls.
cat > "$out/abi.h" <<'EOF'
#if !defined(__arm64e__) || !__has_feature(ptrauth_calls)
#error The SWEET platform library requires compiler support for ARM64e calls
#endif
_Static_assert(sizeof(void*) == 8, "requires LP64");
EOF
objs=()
for src in board/boot/sweet_boot.c board/cache/sweet_cache.c board/reject/reject.c \
           board/channel/entry.c board/channel/exchange.c board/hfsx/sweet_hfsx.c \
           board/irq/sweet_irq{,_el1}.c "$p/sweet_monitor.c" \
           "$p/adt/sweet_adt.c" "$p/trust/sweet_tc.c" "$p/entitlements/sweet_entitlements.c"; do
    obj="$out/$(basename "$src" .c).o"
    xcrun clang "${flags[@]}" -O2 -target arm64e-apple-macos26.5 -ffreestanding \
        -fno-builtin -mkernel -mno-red-zone -mgeneral-regs-only -fstack-protector-strong \
        -ftrivial-auto-var-init=zero -include "$out/abi.h" -c "$src" -o "$obj"
    objs+=("$obj")
done
bash board/reject/check.sh "$out/reject.o"
bash board/channel/check.sh "$out/entry.o" "$out/exchange.o"
archive="$out/libSWEET.os.RELEASE.a"
xcrun libtool -static -o "$archive" "${objs[@]}"
xcrun lipo "$archive" -verify_arch arm64e
xcrun ar -t "$archive" | tee "$out/members"
for obj in "${objs[@]}"; do basename "$obj"; done | LC_ALL=C sort > "$out/expected"
grep -v '^__.SYMDEF' "$out/members" | LC_ALL=C sort | diff -u "$out/expected" -
xcrun nm -gUj "$archive" | grep '^_' | LC_ALL=C sort > "$out/exports"
LC_ALL=C sort "$p/exports.txt" | diff -u - "$out/exports"
xcrun nm -uj "$archive" > "$out/imports"
if grep '^_' "$out/imports" | grep -Ev '^(___stack_chk_fail|___stack_chk_guard|_memcpy|_memset|_bzero|_memcmp)$'; then
    echo 'Unexpected platform import' >&2
    exit 1
fi
echo "Verified ARM64e board archive members and $(wc -l < "$out/exports" | tr -d ' ') exports"
bash board/monitor/check.sh
(cd "$out" && shasum -a 256 libSWEET.os.RELEASE.a) | tee -a "$GITHUB_STEP_SUMMARY"
echo 'Client drivers only. No secure monitor firmware or Apple security provider is linked.' >> "$GITHUB_STEP_SUMMARY"
printf 'SWEET_BOARD_ARCHIVE=%s\n' "$archive" >> "$GITHUB_ENV"

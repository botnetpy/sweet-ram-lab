#!/bin/bash
# Independent metadata components on the temporary Actions runner.
set -euo pipefail
test "$GITHUB_ACTIONS" = true
test "$RUNNER_OS" = macOS
export DEVELOPER_DIR=/Applications/Xcode_26.5.app/Contents/Developer
test "$(xcrun --sdk macosx --show-sdk-version)" = 26.5
out=$(mktemp -d "$RUNNER_TEMP/loader-inputs.XXXXXX")
flags=(-std=c11 -Wall -Wextra -Werror -Wmissing-prototypes -I . -I xnu/pexpert -DARM64_BOARD_CONFIG_SWEET)
tests=(-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
p=board/loader
a=board/platform/adt
xcrun clang "${flags[@]}" "${tests[@]}" "$p"/{facts,test_facts}.c -o "$out/facts"
"$out/facts"
xcrun clang "${flags[@]}" "${tests[@]}" -DSWEET_TEST_LOADER \
    "$p"/{prepare,test_prepare}.c "$a"/{sweet_adt,test_adt}.c board/boot/sweet_boot.c -o "$out/metadata"
"$out/metadata"
for arch in arm64 arm64e; do
    objs=()
    for src in "$p"/{facts,prepare}.c "$a"/sweet_adt.c board/boot/sweet_boot.c; do
        obj="$out/$(basename "$src" .c).$arch.o"
        xcrun clang "${flags[@]}" -O2 -target "$arch-apple-macos26.5" -ffreestanding \
            -fno-builtin -mno-red-zone -mgeneral-regs-only -fstack-protector-strong \
            -ftrivial-auto-var-init=zero -c "$src" -o "$obj"
        objs+=("$obj")
    done
    archive="$out/sweet_inputs.$arch.a"
    xcrun libtool -static -o "$archive" "${objs[@]}"
    xcrun lipo "$archive" -verify_arch "$arch"
    xcrun nm -gjU "$archive" | grep '^_' | LC_ALL=C sort > "$out/exports"
    printf '%s\n' _sweet_cpu_facts _sweet_loader_{plan,prepare,erase} _sweet_boot_validate \
        _sweet_adt_check{,_bank,_seeded_bank} | LC_ALL=C sort | diff -u - "$out/exports"
    xcrun nm -uj "$archive" > "$out/imports"
    if grep '^_' "$out/imports" | grep -Fvx -f "$out/exports" | grep -Ev '^(___stack_chk_fail|___stack_chk_guard|_bzero|_memcpy|_memset|_memcmp)$'; then
        echo "Unexpected import"
        exit 1
    fi
    echo "Checked $arch loader metadata archive and 8 exports. No entry point or hardware I/O implementation."
    (cd "$out" && shasum -a 256 "$(basename "$archive")")
done

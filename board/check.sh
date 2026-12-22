#!/bin/bash
set -euo pipefail
export DEVELOPER_DIR=/Applications/Xcode_26.1.1.app/Contents/Developer
out=$(mktemp -d "$RUNNER_TEMP/board.XXXXXX")
MD_HEADER_DIRECTORY="$out" python3 source_check.py
flags=(-std=c11 -O2 -Wall -Wextra -Werror -Wmissing-prototypes -I . -I "$out" -I board/boot -I board/irq -I xnu/pexpert)
xcrun clang "${flags[@]}" board/boot/{test_boot,sweet_boot}.c -o "$out/layout"
"$out/layout"
echo 'RAM reservation tests passed' | tee -a "$GITHUB_STEP_SUMMARY"
xcrun clang "${flags[@]}" board/irq/{test_irq,sweet_irq}.c -o "$out/irq"
"$out/irq"
echo 'Single-CPU GICv3 timer model passed' | tee -a "$GITHUB_STEP_SUMMARY"
xcrun clang "${flags[@]}" board/test_storage.c -o "$out/storage"
"$out/storage" | tee -a "$GITHUB_STEP_SUMMARY"
xcrun clang++ -std=c++17 -Wall -Wextra -Werror -I . -I xnu/pexpert -DARM64_BOARD_CONFIG_SWEET \
    board/test_root.cpp -o "$out/registry"
"$out/registry" | tee -a "$GITHUB_STEP_SUMMARY"
sed -n 's/ mdevadd(/ sweet_md0_add(/p' "$out/md_api.h" > "$out/private.h"
cat "$out/private.h" >> "$out/md_api.h"
flags+=(-DARM64_BOARD_CONFIG_SWEET)
xcrun clang "${flags[@]}" board/test_handoff.c board/handoff.c board/boot/sweet_boot.c binding.c -o "$out/adapter"
"$out/adapter" | tee -a "$GITHUB_STEP_SUMMARY"

for arch in arm64 arm64e; do
    objs=()
    for src in board/boot/sweet_boot.c board/irq/sweet_irq{,_el1}.c binding.c board/handoff.c; do
        obj="$out/$(basename "$src" .c).$arch.o"
        xcrun clang "${flags[@]}" -target "$arch-apple-macos26.1" -ffreestanding -fno-builtin -c "$src" -o "$obj"
        objs+=("$obj")
    done
    archive="$out/libsweet_board.$arch.a"
    xcrun libtool -static -o "$archive" "${objs[@]}"
    xcrun lipo "$archive" -verify_arch "$arch"
    xcrun nm -uj "${objs[@]}" | grep '^_' | LC_ALL=C sort -u > "$out/imports"
    cat "$out/imports"
    grep -Fx '_sweet_md0_add' "$out/imports"
    if grep -Ev '^(_sweet_md0_add|_mdevlookup|_mdevgetrange|_sweet_boot_validate|_lab_check_registration|___stack_chk_fail|___stack_chk_guard|_memcpy|_memset)$' "$out/imports"; then
        echo "Unexpected board dependency" >&2
        exit 1
    fi
    for symbol in _sweet_boot_validate _sweet_irq_init _sweet_irq_el1_read _sweet_irq_service _sweet_register_root _lab_check_registration; do
        xcrun nm -gUj "$archive" > "$out/symbols"
        grep -Fx "$symbol" "$out/symbols"
    done
    (cd "$out" && shasum -a 256 "libsweet_board.$arch.a") | tee -a "$GITHUB_STEP_SUMMARY"
done
echo 'Two component archives checked. No kernel or boot image produced in this job.'

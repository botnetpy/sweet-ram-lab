#!/bin/bash
# Compile the 8796 interface, run synthetic tests, and check ARM64 imports.
set -euo pipefail
test "$GITHUB_ACTIONS:$RUNNER_OS" = true:macOS && test "$(uname -m)" = x86_64 || exit 1
out=$(mktemp -d "$RUNNER_TEMP/ram16.XXXXXX")
MD_HEADER_DIRECTORY="$out" python3 ios16/source.py
xcodebuild -version
xcrun --sdk macosx --show-sdk-version
flags=(-std=c11 -Wall -Wextra -Werror -Wmissing-prototypes -DSWEET_XNU_8796
       -DARM64_BOARD_CONFIG_SWEET -I . -I board -I board/boot -I board/irq -I "$out" -I xnu/pexpert)
host=(-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
arm=(-target arm64-apple-macos13.5 -march=armv8.2-a -ffreestanding -fno-builtin -O2
     -mno-red-zone -mgeneral-regs-only -fstack-protector-strong -ftrivial-auto-var-init=zero)
run_host() {
    local label=$1
    shift
    xcrun clang "${flags[@]}" "${host[@]}" "$@" -o "$out/$label"
    "$out/$label" | tee -a "$GITHUB_STEP_SUMMARY"
    echo "Passed $label"
}
run_host policy -DSWEET_LAB_SDK test.c ram_only_backend.c
run_host storage board/test_storage.c
run_host root_policy ios16/test_policy.c
run_host panel ios16/panel.c ios16/test_panel.c
xcrun clang "${flags[@]}" "${arm[@]}" -c ios16/panel.c -o "$out/panel.o"
xcrun nm -uj "$out/panel.o" > "$out/panel.imports"
if grep -Ev '^(___stack_chk_guard|___stack_chk_fail|_bzero|_memset)$' "$out/panel.imports"; then
    echo 'Unexpected viewport dependency' >&2
    exit 1
fi
xcrun clang++ -std=c++17 -Wall -Wextra -Werror "${host[@]}" -I . -I xnu/pexpert \
    -DSWEET_XNU_8796 -DARM64_BOARD_CONFIG_SWEET board/test_root.cpp -o "$out/registry"
"$out/registry" | tee -a "$GITHUB_STEP_SUMMARY"
run_host boot board/boot/{test_boot,sweet_boot}.c
run_host gic board/irq/{test_irq,sweet_irq}.c
run_host facts board/loader/{test_facts,facts}.c
run_host handoff board/test_handoff.c board/handoff.c board/boot/sweet_boot.c binding.c
meta=(-DSWEET_TEST_LOADER board/platform/adt/{sweet_adt,test_adt}.c board/loader/prepare.c board/boot/sweet_boot.c)
run_host metadata "${meta[@]}" board/loader/test_prepare.c
run_host roundtrip "${meta[@]}" ios16/test_roundtrip.c board/handoff.c binding.c
xcrun clang "${flags[@]}" "${host[@]}" -DSWEET_HOST_TEST \
    board/hfsx/{sweet_hfsx,test_hfsx}.c -o "$out/hfsx"
python3 board/hfsx/test_fixture.py | "$out/hfsx" | tee -a "$GITHUB_STEP_SUMMARY"

objects=()
for src in board/boot/sweet_boot.c board/irq/sweet_irq{,_el1}.c board/loader/{facts,prepare}.c \
    board/platform/adt/sweet_adt.c board/hfsx/sweet_hfsx.c board/handoff.c layout.c binding.c; do
    obj="$out/$(basename "$src" .c).o"
    xcrun clang "${flags[@]}" "${arm[@]}" -c "$src" -o "$obj"
    objects+=("$obj")
done
xcrun ld -r -arch arm64 -platform_version macos 13.5 "$(xcrun --sdk macosx --show-sdk-version)" \
    -o "$out/components.o" "${objects[@]}"
xcrun lipo "$out/components.o" -verify_arch arm64
xcrun nm -uj "$out/components.o" | LC_ALL=C sort > "$out/imports"
xcrun nm -gUj "$out/components.o" | LC_ALL=C sort > "$out/exports"
python3 - "$out" <<'PY'
from pathlib import Path
import struct
import sys
root = Path(sys.argv[1])
for obj in root.glob('*.o'):
    if struct.unpack_from('<4I', obj.read_bytes()) != (0xfeedfacf, 0x100000c, 0, 1):
        raise SystemExit('Expected a plain ARM64 relocatable object: '+obj.name)
imports = set((root/'imports').read_text().splitlines())
exports = set((root/'exports').read_text().splitlines())
md = set("_sweet_md0_add _mdevgetrange _mdevlookup".split())
other = set("___stack_chk_fail ___stack_chk_guard _memcpy _memcmp _memset _bzero".split())
required = set("""_sweet_loader_prepare _sweet_loader_plan _sweet_loader_erase _sweet_adt_check_seeded_bank
    _sweet_boot_validate _sweet_irq_init _sweet_irq_el1_read _sweet_irq_service _sweet_hfsx_preflight
    _sweet_register_root _lab_check_registration _lab_command_allowed _sweet_cpu_facts""".split())
if imports - (md | other) or md - imports or required - exports:
    raise SystemExit(f"Unexpected imports {sorted(imports)}, missing exports {sorted(required - exports)}")
print("Verified 10 plain ARM64 objects and their combined relocatable link, imports", sorted(imports))
PY
echo 'SWEET 8796 handoff verified with 736-byte arguments and 608-byte command. No boot test.' | tee -a "$GITHUB_STEP_SUMMARY"
(cd "$out" && shasum -a 256 components.o)

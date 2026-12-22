#!/bin/bash
# No hardware, firmware or signing keys. All output stays on the runner.
set -euo pipefail
test "$GITHUB_ACTIONS" = true
test "$RUNNER_OS" = macOS
d=board/monitor
out=$(mktemp -d "$RUNNER_TEMP/seal.XXXXXX")
flags=(-I board/platform -I "$d" -std=c11 -Wall -Wextra -Werror -Wmissing-prototypes)
tests=(-DSWEET_HOST_TEST -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
common=("$d/policy.c" board/platform/sweet_monitor.c)
xcrun clang "${flags[@]}" "${tests[@]}" "$d/test_pages.c" -o "$out/pages"
"$out/pages"
for pair in service:test_seal gate:test_gate; do
    xcrun clang "${flags[@]}" "${tests[@]}" "${common[@]}" \
        "$d/${pair%:*}.c" "$d/${pair#*:}.c" -o "$out/host"
    if test "$pair" = service:test_seal; then
        "$out/host"
    else
        # Start each synthetic boot in a separate process. No reset hook.
        "$out/host" 3 0
        cases=1
        for at in 1 2 3; do
            for issue in {1..28}; do
                if (( at == 1 && issue >= 10 && issue <= 16 )); then continue; fi
                if (( issue <= 23 && (at == 1 && issue > 21 || at == 2 && issue > 19) )); then continue; fi
                "$out/host" "$at" "$issue"
                cases=$((cases+1))
            done
        done
        test "$cases" -eq 72
        echo "$cases isolated kernel session cases passed, including 14 paired plan changes and 15 additional transport cases"
    fi
done

# An authenticated vendor backend is a mandatory link-time dependency.
# Without it even an ordinary host link must fail on all three symbols.
echo '#include "gate.h"' > "$out/link_check.c"
echo 'int main(void) { return sweet_gate_lock(); }' >> "$out/link_check.c"
if xcrun clang "${flags[@]}" "${common[@]}" "$d/gate.c" "$out/link_check.c" \
   -o "$out/invalid" > "$out/link.log" 2>&1; then
    echo 'Unexpected link without hardware attestation'
    exit 1
fi
grep -q '_sweet_vendor_read_protected' "$out/link.log"
grep -q '_sweet_vendor_boot_plan' "$out/link.log"
grep -q '_sweet_vendor_request' "$out/link.log"
echo 'Negative link test passed. All three vendor interfaces are required.'
if xcrun clang "${flags[@]}" -DSWEET_HOST_TEST "${common[@]}" "$d/gate.c" \
   "$d/client.c" "$out/link_check.c" -o "$out/missing" > "$out/transport.log" 2>&1; then
    echo 'Unexpected link without authenticated transport'
    exit 1
fi
grep -q '_sweet_platform_exchange' "$out/transport.log"
echo 'SWEET negative link test passed. Client requires external authenticated transport.'
xcrun clang "${flags[@]}" "${tests[@]}" "${common[@]}" "$d/gate.c" \
    "$d/service.c" "$d/client.c" "$d/test_client.c" -o "$out/client"
for kind in 0 1 2 3; do "$out/client" 0 "$kind"; done
count=4
for step in {1..15}; do
    for issue in {1..25}; do
        if (( (issue == 18 || issue == 19) && step < 2 )); then continue; fi
        if (( issue >= 21 && issue <= 23 )); then
            case "$step" in 6|7|9|10|12|13) ;; *) continue ;; esac
        fi
        if (( issue == 24 && step < 14 || issue == 25 && step != 15 )); then continue; fi
        "$out/client" "$step" "$issue"
        count=$((count+1))
    done
done
test "$count" -eq 323
echo "SWEET protection client passed $count isolated host cases with synthetic replies."

# The trusted-side modules must be freestanding AArch64 ELF relocatables.
# Only the pure layout predicate is reused from the older monitor client.
resource=$(xcrun clang -print-resource-dir)
for source in "${common[@]}" "$d/service.c"; do
    obj="$out/$(basename "$source" .c).o"
    xcrun clang "${flags[@]}" -DSWEET_LAYOUT_ONLY -target aarch64-none-elf -march=armv8-a \
        -O2 -ffreestanding -fno-builtin -fstack-protector-strong -ftrivial-auto-var-init=zero \
        -mgeneral-regs-only -mstrict-align -nostdinc -isystem "$resource/include" \
        -c "$source" -o "$obj"
done
python3 "$d/elf.py" "$out"
# Build the kernel-side checker separately against ARM64e.
mkdir -p "$out/headers/libkern"
ln -s "$PWD/xnu/libkern/libkern/section_keywords.h" "$out/headers/libkern/section_keywords.h"
xcrun clang "${flags[@]}" -I "$out/headers" -target arm64e-apple-macos26.5 -O2 -ffreestanding \
    -fno-builtin -mkernel -mgeneral-regs-only -fstack-protector-strong \
    -ftrivial-auto-var-init=zero -c "$d/client.c" -o "$out/client.macho"
xcrun lipo "$out/client.macho" -verify_arch arm64e
xcrun nm -uj "$out/client.macho" > "$out/client-imports"
grep -Fxq _sweet_platform_exchange "$out/client-imports"
xcrun nm -m "$out/client.macho" > "$out/client-sections"
grep -E '\(__DATA,__const\).* _sweet_session_pin$' "$out/client-sections"
echo 'SWEET ARM64e monitor client requires external transport and pins the boot session.'
xcrun clang "${flags[@]}" -I "$out/headers" -target arm64e-apple-macos26.5 -O2 -ffreestanding \
    -fno-builtin -mkernel -mgeneral-regs-only -fstack-protector-strong \
    -ftrivial-auto-var-init=zero -c "$d/gate.c" -o "$out/gate.macho"
xcrun lipo "$out/gate.macho" -verify_arch arm64e
xcrun nm -uj "$out/gate.macho" > "$out/imports"
xcrun clang "${flags[@]}" -I "$out/headers" -target arm64e-apple-macos26.5 -O2 -ffreestanding \
    -fno-builtin -mkernel -mgeneral-regs-only -fstack-protector-strong -flto \
    -ftrivial-auto-var-init=zero -c "$d/gate.c" -o "$out/gate.lto.o"
python3 "$d/check_pin.py" "$out/gate.macho" "$out/gate.lto.o"
echo 'ARM64e pinned plan is in the XNU late-constant section.'
xcrun nm -uj "$out/gate.lto.o" > "$out/lto-imports"
for symbol in _sweet_vendor_boot_plan _sweet_vendor_request _sweet_vendor_read_protected _sweet_seal_evidence _sweet_seal_same; do
    grep -Fxq "$symbol" "$out/imports"
    grep -Fxq "$symbol" "$out/lto-imports"
done
echo 'ARM64e verifier retains vendor dependencies. No test provider in target objects.'

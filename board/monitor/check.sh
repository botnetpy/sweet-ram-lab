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
for pair in service:test_seal gate:test_gate; do
    xcrun clang "${flags[@]}" "${tests[@]}" "${common[@]}" \
        "$d/${pair%:*}.c" "$d/${pair#*:}.c" -o "$out/host"
    "$out/host"
done

# An authenticated vendor backend is a mandatory link-time dependency.
# Without it even an ordinary host link must fail on both symbols.
echo '#include "gate.h"' > "$out/link_check.c"
echo 'int main(void) { return sweet_gate_lock(); }' >> "$out/link_check.c"
if xcrun clang "${flags[@]}" "${common[@]}" "$d/gate.c" "$out/link_check.c" \
   -o "$out/invalid" > "$out/link.log" 2>&1; then
    echo 'Unexpected link without hardware attestation'
    exit 1
fi
grep -q '_sweet_vendor_read_protected' "$out/link.log"
grep -q '_sweet_vendor_boot_plan' "$out/link.log"
echo 'Negative link test passed. Both vendor interfaces are required.'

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
xcrun clang "${flags[@]}" -target arm64e-apple-macos26.5 -O2 -ffreestanding \
    -fno-builtin -mkernel -mgeneral-regs-only -fstack-protector-strong \
    -ftrivial-auto-var-init=zero -c "$d/gate.c" -o "$out/gate.macho"
xcrun lipo "$out/gate.macho" -verify_arch arm64e
xcrun nm -uj "$out/gate.macho" > "$out/imports"
for symbol in _sweet_vendor_boot_plan _sweet_vendor_read_protected _sweet_seal_evidence; do
    grep -Fxq "$symbol" "$out/imports"
done
echo 'ARM64e verifier retains vendor dependencies. No test provider in target objects.'

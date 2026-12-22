#!/bin/bash
# Temporary runner only. Keep all fixtures in a private test pipe.
set -euo pipefail
test "$GITHUB_ACTIONS" = true
test "$RUNNER_OS" = macOS
test "$(uname -m)" = x86_64
d=board/hfsx
out=$(mktemp -d "$RUNNER_TEMP/hfsx.XXXXXX")
xcrun clang -std=c11 -Wall -Wextra -Werror -Wmissing-prototypes \
    -O1 -g -DSWEET_HOST_TEST -fsanitize=address,undefined \
    -fno-sanitize-recover=all -fno-omit-frame-pointer \
    "$d/sweet_hfsx.c" "$d/test_hfsx.c" -o "$out/check"
python3 "$d/test_fixture.py" | "$out/check" | tee -a "$GITHUB_STEP_SUMMARY"

xcrun clang -target arm64e-apple-macos26.5 -std=c11 -Wall -Wextra -Werror \
    -Wmissing-prototypes -ffreestanding -fno-builtin -mkernel -O2 -mno-red-zone \
    -mgeneral-regs-only -fstack-protector-strong -ftrivial-auto-var-init=zero \
    -c "$d/sweet_hfsx.c" -o "$out/sweet_hfsx.o"
xcrun lipo "$out/sweet_hfsx.o" -verify_arch arm64e
test "$(xcrun nm -gUj "$out/sweet_hfsx.o")" = '_sweet_hfsx_preflight'
xcrun nm -uj "$out/sweet_hfsx.o" > "$out/imports"
if grep -Ev '^(___stack_chk_guard|___stack_chk_fail|_memcpy|_memset|_bzero|_memcmp)$' "$out/imports"; then
    echo 'Unexpected HFSX preflight import' >&2
    exit 1
fi
echo 'SWEET HFSX ARM64e structural preflight imports checked. No storage API.'

#!/bin/bash
# Run through board/platform.sh on the temporary Intel macOS runner.
set -euo pipefail
test "$GITHUB_ACTIONS" = true
test "$RUNNER_OS" = macOS
test "$(uname -m)" = x86_64
d=board/cache
out=$(mktemp -d "$RUNNER_TEMP/cache-check.XXXXXX")
flags=(-std=c11 -Wall -Wextra -Werror -Wmissing-prototypes)

# Refuse silent drift from the pinned LP64 declaration and board geometry.
grep -Fq 'extern void CleanPoC_DcacheRegion_Force_nopreempt_nohid(vm_offset_t va, size_t length);' xnu/osfmk/arm/pmap/pmap.h
grep -Eq 'typedef[[:space:]]+uintptr_t[[:space:]]+vm_offset_t[[:space:]]' xnu/osfmk/mach/arm/vm_types.h
grep -Fxq '#define MMU_CLINE 6' xnu/osfmk/arm64/proc_reg.h

xcrun clang "${flags[@]}" -O1 -g -DSWEET_HOST_TEST -fsanitize=address,undefined \
    -fno-omit-frame-pointer -fno-sanitize-recover=all "$d/test_cache.c" -o "$out/test"
"$out/test"

# Inspect the non-executed kernel object, then check the generated instructions.
target=(-target arm64e-apple-macos26.5 -O2 -ffreestanding -mkernel -fno-builtin
        -mno-red-zone -mgeneral-regs-only -fstack-protector-strong -ftrivial-auto-var-init=zero)
xcrun clang "${flags[@]}" "${target[@]}" -c "$d/sweet_cache.c" -o "$out/clean.o"
xcrun lipo "$out/clean.o" -verify_arch arm64e
test "$(xcrun nm -gUj "$out/clean.o")" = '_CleanPoC_DcacheRegion_Force_nopreempt_nohid'
xcrun nm -uj "$out/clean.o" > "$out/imports"
test ! -s "$out/imports"
xcrun clang "${flags[@]}" "${target[@]}" -S "$d/sweet_cache.c" -o "$out/clean.s"
python3 - "$out/clean.s" <<'PY'
from pathlib import Path
import re
import sys

lines = [s.split(';',1)[0].strip().lower() for s in Path(sys.argv[1]).read_text().splitlines()]
read = [n for n,s in enumerate(lines) if re.fullmatch(r'mrs\s+x\d+,\s*ctr_el0',s)]
clean = [n for n,s in enumerate(lines) if re.fullmatch(r'dc\s+cvac,\s*x\d+',s)]
barriers = [n for n,s in enumerate(lines) if re.fullmatch(r'dsb\s+sy',s)]
if (len(read)!=1 or len(barriers)!=2 or not clean or
    not read[0] < barriers[0] < min(clean) or not max(clean) < barriers[-1]):
    raise SystemExit('Review SWEET clean-to-PoC code generation')
if any(re.match(r'(?:msr|bl|blr)\s',s) for s in lines):
    raise SystemExit('Unexpected system write or external call in cache driver')
print('SWEET ARM64e clean-to-PoC export, CTR, CVAC and both DSB barriers checked. No device execution.')
PY

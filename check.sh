#!/bin/bash
set -euo pipefail
test "$(uname -s)" = Darwin
test "$(uname -m)" = x86_64
export DEVELOPER_DIR=/Applications/Xcode_26.1.1.app/Contents/Developer
test -d "$DEVELOPER_DIR"
xcodebuild -version
xcodebuild -version | grep -Fx 'Xcode 26.1.1'
sdk=$(xcrun --sdk macosx --show-sdk-path)
xcrun --sdk macosx --show-sdk-version
python3 source_check.py
out=$(mktemp -d "$RUNNER_TEMP/sweet.XXXXXX")
args=(-std=c11 -O2 -Wall -Wextra -Werror -Wmissing-prototypes -isysroot "$sdk")
arm=(-target arm64-apple-macos26.1 -ffreestanding -fno-stack-protector -fno-builtin)
xcrun clang "${args[@]}" -DSWEET_LAB_SDK test.c ram_only_backend.c -o "$out/test"
"$out/test" | tee "$out/results"
xcrun clang "${args[@]}" "${arm[@]}" -I xnu/pexpert -c layout.c -o "$out/layout.o"
xcrun clang "${args[@]}" "${arm[@]}" -DSWEET_LAB_SDK -c ram_only_backend.c -o "$out/backend.o"
xcrun ld -r -arch arm64 -platform_version macos 26.1 26.1 -o "$out/checks.o" "$out/layout.o" "$out/backend.o"
file "$out/checks.o"
xcrun lipo -verify_arch arm64 "$out/checks.o"
xcrun nm -gUj "$out/backend.o" | LC_ALL=C sort > "$out/names"
diff -u exported.txt "$out/names"
xcrun nm -uj "$out/backend.o" > "$out/imports"
test ! -s "$out/imports"
xcrun otool -tv "$out/backend.o" > "$out/backend.txt"
python3 - "$out/backend.txt" <<'PY'
from pathlib import Path
import re, sys
text=Path(sys.argv[1]).read_text()
ops=re.findall(r"^\s*[0-9a-fA-F]{16}\s+([a-zA-Z][a-zA-Z0-9.]*)",text,re.M)
if ops.count("ret")!=8 or set(ops)-{"mov","ret","nop","movz","orr"}:
    print(text)
    raise SystemExit("Unexpected storage component instructions")
print("Eight constant-return or no-op functions checked.")
PY
{
  echo '### Component verification'
  echo
  cat "$out/results"
  echo
  echo 'ARM64 boot structure offsets and the 1024-byte kernel field compiled against the upstream header.'
  echo 'All eight storage-denial exports matched. The relocatable component link has no kernel entry point.'
  echo
  echo '~~~'
  (cd "$out" && shasum -a 256 layout.o backend.o checks.o)
  echo '~~~'
} >> "$GITHUB_STEP_SUMMARY"

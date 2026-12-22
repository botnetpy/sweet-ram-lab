#!/bin/bash
set -euo pipefail
test "$GITHUB_ACTIONS" = true
test "$RUNNER_OS" = macOS
test "$(uname -m)" = x86_64
test "$#" = 2
out=$(mktemp -d "$RUNNER_TEMP/channel.XXXXXX")
xcrun clang -I board/platform -std=c11 -Wall -Wextra -Werror -Wmissing-prototypes \
    -O1 -g -DSWEET_CHANNEL_TEST -fsanitize=address,undefined \
    -fno-sanitize-recover=all -fno-omit-frame-pointer board/channel/test_exchange.c -o "$out/transcript"
"$out/transcript"
for obj in "$1" "$2"; do xcrun lipo "$obj" -verify_arch arm64e; done
python3 board/channel/check_entry.py "$1"
xcrun nm -gUj "$2" > "$out/channel-names"
test "$(cat "$out/channel-names")" = _sweet_platform_exchange
python3 - "$2" <<'PY'
import sys,struct
from pathlib import Path
obj=Path(sys.argv[1]).read_bytes()
if struct.pack('<I',0xd4000002) not in obj:
    raise SystemExit('Missing required register interface')
print('SWEET external firmware transition present in ARM64e client object.')
PY

#!/bin/bash
# Temporary source-only contracts cannot enter the protected build.
set -euo pipefail
test "$GITHUB_ACTIONS" = true && test "$RUNNER_OS" = macOS || exit 1
export DEVELOPER_DIR=/Applications/Xcode_26.5.app/Contents/Developer
test "$(xcrun --sdk macosx --show-sdk-version)" = 26.5
t=$(mktemp -d "$RUNNER_TEMP/contract.XXXXXX")
p=board/interfaces
flags=(-DSWEET_SOURCE_CONTRACT=1 -I "$p" -I board/platform/trust -I board/platform/entitlements
       -isystem xnu/EXTERNAL_HEADERS -fblocks -Wall -Wextra -Werror)
san=(-std=c11 -O1 -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all)
python3 "$p/public_calls.py" "$t/calls.c"

exercise() {
    local name=$1
    shift
    xcrun clang "${flags[@]}" "${san[@]}" "$@" -o "$t/$name"
    "$t/$name"
    echo "Sanitized $name contract tests passed" | tee -a "$GITHUB_STEP_SUMMARY"
}
exercise trust "$p/test_tc.c" board/platform/trust/sweet_tc.c
exercise entitlements "$p/test_ce.c" board/platform/entitlements/sweet_entitlements.c
for pair in 'c c11' 'c++ c++17'; do
    read -r lang std <<< "$pair"
    xcrun clang "${flags[@]}" -target arm64e-apple-macos26.5 -x "$lang" -std="$std" \
        -fsyntax-only "$t/calls.c"
    echo "ARM64e public caller syntax passed for $std" | tee -a "$GITHUB_STEP_SUMMARY"
done
for header in TrustCache/API.h CoreEntitlements/V2/API.h; do
    if echo "#include <$header>" | xcrun clang "${flags[@]}" -DKERNEL=1 -x c \
          -fsyntax-only - 2>"$t/reject"; then
        echo "A test header allowed a kernel compilation" >&2
        exit 1
    fi
    grep -Eq 'error: (This interface is isolated|SWEET entitlement contexts require)' "$t/reject"
done
test ! -e "$p/CoreEntitlements/V2/Kernel.h"
echo "Both test headers rejected kernel builds. No runtime provider was registered." | tee -a "$GITHUB_STEP_SUMMARY"

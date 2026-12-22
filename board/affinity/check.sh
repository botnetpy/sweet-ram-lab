#!/bin/bash
set -euo pipefail
test "$GITHUB_ACTIONS" = true
test "$RUNNER_OS" = macOS
test "$(uname -m)" = x86_64
python3 board/affinity/verify.py

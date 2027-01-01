#!/bin/bash
# Build the sabyOS installed-fix helper (C++ only, no Qt, no Python).
# Usage: ./build.sh [output-binary]
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="${1:-$HERE/sabyos-installed-fix-helper}"
g++ -std=c++17 -Os -s -fno-exceptions -fno-rtti -Wall -Wextra -o "$OUT" "$HERE/installed-fix-helper.cpp"
strip "$OUT" 2>/dev/null || true
chmod 755 "$OUT"
echo "built $OUT ($(stat -c %s "$OUT") bytes)"

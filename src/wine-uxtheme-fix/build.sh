#!/bin/bash
# Build sabyOS Wine uxtheme fix (C++, no Qt, no Python).
# Usage: ./build.sh [output-binary]
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="${1:-$HERE/sabyos-wine-uxtheme-fix}"
g++ -std=c++17 -O2 -Wall -Wextra -o "$OUT" "$HERE/main.cpp" -static-libstdc++ -static-libgcc
strip "$OUT" 2>/dev/null || true
chmod 755 "$OUT"
echo "built $OUT ($(stat -c %s "$OUT") bytes)"

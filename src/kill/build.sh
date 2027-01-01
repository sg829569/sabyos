#!/bin/bash
# Build sabyOS End task helper (C++17, no Qt, no Python).
# Usage: ./build.sh [output-binary]
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="${1:-$HERE/sabyos-kill}"
COMPAT="$(mktemp /tmp/sabyos-kill-compat.XXXXXX.o)"
trap 'rm -f "$COMPAT"' EXIT
gcc -O2 -fPIC -c "$HERE/../taskmanager/compat.c" -o "$COMPAT"
g++ -std=c++17 -Os -fPIC -ffunction-sections -fdata-sections -Wl,--gc-sections -o "$OUT" \
    "$HERE/sabyos-kill.cpp" "$COMPAT" -static-libstdc++ -static-libgcc
strip "$OUT" 2>/dev/null || true
chmod 755 "$OUT"
echo "built $OUT ($(stat -c %s "$OUT") bytes)"

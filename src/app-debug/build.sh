#!/bin/bash
# Build sabyOS app debug helper (C++ only, no Qt / no Python).
# Usage: ./build.sh [output-binary]
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="${1:-$HERE/sabyos-app-debug}"
COMPAT_SRC="$HERE/../compat-glibc/compat_glibc.c"
COMPAT_OBJ="$(mktemp /tmp/sabyos-app-debug-compat.XXXXXX.o)"
trap 'rm -f "$COMPAT_OBJ"' EXIT
gcc -O2 -fPIC -c "$COMPAT_SRC" -o "$COMPAT_OBJ"
g++ -O2 -std=c++17 -Wall -Wextra -o "$OUT" "$HERE/sabyos-app-debug.cpp" "$COMPAT_OBJ" \
    -static-libstdc++ -static-libgcc
strip "$OUT" 2>/dev/null || true
chmod 755 "$OUT"
echo "built $OUT ($(stat -c %s "$OUT") bytes)"

#!/bin/bash
# Build sabyOS fingerprint helper (C++17, no Qt, no Python).
# Usage: ./build.sh [output-binary]
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="${1:-$HERE/sabyos-fingerprint}"
COMPAT_SRC="$HERE/../compat-glibc/compat_glibc.c"
COMPAT_OBJ="$(mktemp /tmp/sabyos-fingerprint-compat.XXXXXX.o)"
trap 'rm -f "$COMPAT_OBJ"' EXIT
gcc -O2 -fPIC -c "$COMPAT_SRC" -o "$COMPAT_OBJ"
g++ -std=c++17 -O2 -Wall -Wextra -o "$OUT" "$HERE/sabyos-fingerprint.cpp" "$COMPAT_OBJ" \
    -static-libstdc++ -static-libgcc
strip "$OUT" 2>/dev/null || true
chmod 755 "$OUT"
echo "built $OUT ($(stat -c %s "$OUT") bytes)"

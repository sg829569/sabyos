#!/bin/bash
# Build the sabyOS LOCKDOWN Protocol helpers (C++17, no Python).
# Usage: ./build.sh [output-dir]   (default: ../../overlay/usr/local/bin)
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="${1:-$HERE/../../overlay/usr/local/bin}"
mkdir -p "$OUT"
FLAGS="-std=c++17 -O2 -Wall -Wextra -fPIC"
COMPAT_OBJ="$(mktemp /tmp/sabyos-lockdown-compat.XXXXXX.o)"
trap 'rm -f "$COMPAT_OBJ"' EXIT
gcc -O2 -fPIC -c "$HERE/../compat-glibc/compat_glibc.c" -o "$COMPAT_OBJ"
for name in sabyos-lockdown-fix sabyos-lockdown-ue4ss sabyos-lockdown-dexpatch; do
    g++ $FLAGS -o "$OUT/$name" "$HERE/$name.cpp" "$COMPAT_OBJ" -static-libstdc++ -static-libgcc
    strip "$OUT/$name" 2>/dev/null || true
    chmod 755 "$OUT/$name"
    echo "built $OUT/$name ($(stat -c %s "$OUT/$name") bytes)"
done

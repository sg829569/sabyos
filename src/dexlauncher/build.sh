#!/bin/bash
# Build the sabyOS DexLauncher shim (C, LD_PRELOAD, no Python).
# Usage: ./build.sh [output-dir]   (default: ../../overlay/usr/local/lib)
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="${1:-$HERE/../../overlay/usr/local/lib}"
mkdir -p "$OUT"
gcc -std=gnu11 -O2 -fPIC -shared -Wall -Wextra \
    -o "$OUT/sabyos-dexlauncher-shim.so" "$HERE/sabyos-dexlauncher-shim.c" -ldl
strip --strip-unneeded "$OUT/sabyos-dexlauncher-shim.so" 2>/dev/null || true
chmod 755 "$OUT/sabyos-dexlauncher-shim.so"
echo "built $OUT/sabyos-dexlauncher-shim.so ($(stat -c %s "$OUT/sabyos-dexlauncher-shim.so") bytes)"

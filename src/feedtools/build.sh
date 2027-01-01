#!/bin/bash
# Build the sabyOS update feed tools (C++17, no Python).
# Usage: ./build.sh [OUTPUT_DIR]
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
OUT="${1:-$ROOT}"
mkdir -p "$OUT/tools" "$OUT/scripts"
FLAGS="-std=c++17 -Os -Wall -Wextra -fPIC -ffunction-sections -fdata-sections -Wl,--gc-sections"
COMPAT_OBJ="$(mktemp /tmp/sabyos-feedtools-compat.XXXXXX.o)"
trap 'rm -f "$COMPAT_OBJ"' EXIT
gcc -O2 -fPIC -c "$HERE/../compat-glibc/compat_glibc.c" -o "$COMPAT_OBJ"
gcc -O2 -fPIC -c "$HERE/compat_random.c" -o "${COMPAT_OBJ%.o}-rand.o"
RAND_OBJ="${COMPAT_OBJ%.o}-rand.o"
trap 'rm -f "$COMPAT_OBJ" "$RAND_OBJ"' EXIT
build_one() {
    local src="$1" out="$2"
    g++ $FLAGS -o "$out" "$HERE/$src" "$COMPAT_OBJ" "$RAND_OBJ" -static-libstdc++ -static-libgcc
    strip "$out" 2>/dev/null || true
    chmod 755 "$out"
    echo "built $out ($(stat -c %s "$out") bytes)"
}
build_one build-update-feed.cpp "$OUT/tools/build-update-feed"
build_one verify-update-feed.cpp "$OUT/tools/verify-update-feed"
build_one make-update.cpp "$OUT/scripts/make-update"

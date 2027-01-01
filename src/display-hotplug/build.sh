#!/bin/bash
# Build sabyOS display hotplug helper (C++, no Qt, no Python).
# Usage: ./build.sh [output-binary]
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="${1:-$HERE/sabyos-display-hotplug}"
COMPAT_SRC="$HERE/../compat-glibc/compat_glibc.c"
COMPAT_OBJ="$(mktemp /tmp/sabyos-display-hotplug-compat.XXXXXX.o)"
trap 'rm -f "$COMPAT_OBJ"' EXIT
if [ -f "$COMPAT_SRC" ]; then
    gcc -O2 -fPIC -c "$COMPAT_SRC" -o "$COMPAT_OBJ"
    g++ -O2 -std=c++17 -Wall -Wextra -o "$OUT" "$HERE/sabyos-display-hotplug.cpp" "$COMPAT_OBJ" \
        -static-libstdc++ -static-libgcc
else
    g++ -O2 -std=c++17 -Wall -Wextra -o "$OUT" "$HERE/sabyos-display-hotplug.cpp" \
        -static-libstdc++ -static-libgcc
fi
strip "$OUT" 2>/dev/null || true
chmod 755 "$OUT"
echo "built $OUT ($(stat -c %s "$OUT") bytes)"

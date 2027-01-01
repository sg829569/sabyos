#!/bin/bash
# Build sabyOS automatic update checks (C++ / Qt5 Core, no Python).
# Usage: ./build.sh [output-binary]
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="${1:-$HERE/sabyos-update-autocheck}"
QT_INC="${QT_INC:-/usr/include/x86_64-linux-gnu/qt5}"
LIBDIRS="${QT_LIBDIRS:-}"
RPATHLINK="${QT_RPATHLINK:-}"
FLAGS="-std=c++17 -O2 -fPIC -Wall -Wextra -I$QT_INC -I$QT_INC/QtCore"
for d in $LIBDIRS; do FLAGS="$FLAGS -L$d"; done
for d in $RPATHLINK; do FLAGS="$FLAGS -Wl,-rpath-link,$d"; done
COMPAT_OBJ="$(mktemp /tmp/sabyos-update-autocheck-compat.XXXXXX.o)"
trap 'rm -f "$COMPAT_OBJ"' EXIT
gcc -O2 -fPIC -c "$HERE/../taskmanager/compat.c" -o "$COMPAT_OBJ"
g++ $FLAGS -o "$OUT" "$HERE/sabyos-update-autocheck.cpp" "$COMPAT_OBJ" -lQt5Core -static-libstdc++ -static-libgcc
strip "$OUT" 2>/dev/null || true
chmod 755 "$OUT"
echo "built $OUT ($(stat -c %s "$OUT") bytes)"

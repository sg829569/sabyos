#!/bin/bash
# Build sabyOS GPU Driver (C++ / Qt5 Widgets, no Python).
# Usage: ./build.sh [output-binary]
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="${1:-$HERE/sabyos-gpu-driver}"
QT_INC="${QT_INC:-/usr/include/x86_64-linux-gnu/qt5}"
LIBDIRS="${QT_LIBDIRS:-}"
RPATHLINK="${QT_RPATHLINK:-}"
FLAGS="-std=c++17 -O2 -fPIC -Wall -Wextra -I$QT_INC -I$QT_INC/QtCore -I$QT_INC/QtGui -I$QT_INC/QtWidgets"
for d in $LIBDIRS; do FLAGS="$FLAGS -L$d"; done
for d in $RPATHLINK; do FLAGS="$FLAGS -Wl,-rpath-link,$d"; done
COMPAT_SRC="$HERE/../taskmanager/compat.c"
COMPAT_OBJ="$(mktemp /tmp/sabyos-gpu-driver-compat.XXXXXX.o)"
trap 'rm -f "$COMPAT_OBJ"' EXIT
if [ -f "$COMPAT_SRC" ]; then
    gcc -O2 -fPIC -c "$COMPAT_SRC" -o "$COMPAT_OBJ"
    g++ $FLAGS -o "$OUT" "$HERE/sabyos-gpu-driver.cpp" "$COMPAT_OBJ" -lQt5Widgets -lQt5Gui -lQt5Core -static-libstdc++ -static-libgcc
else
    g++ $FLAGS -o "$OUT" "$HERE/sabyos-gpu-driver.cpp" -lQt5Widgets -lQt5Gui -lQt5Core -static-libstdc++ -static-libgcc
fi
strip "$OUT" 2>/dev/null || true
chmod 755 "$OUT"
echo "built $OUT ($(stat -c %s "$OUT") bytes)"

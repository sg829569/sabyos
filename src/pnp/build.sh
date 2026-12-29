#!/bin/bash
# Build sabyOS Plug and Play (C++ / Qt5 Widgets + CLI).
# Needs g++, qtbase5-dev, qtbase5-dev-tools, libgl-dev (same as src/taskmanager).
# Usage: ./build.sh [output-binary]
# Extra env for cross-building on a newer distro: QT_INC, QT_LIBDIRS, QT_RPATHLINK.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="${1:-$HERE/sabyos-pnp}"
QT_INC="${QT_INC:-/usr/include/x86_64-linux-gnu/qt5}"
LIBDIRS="${QT_LIBDIRS:-}"
RPATHLINK="${QT_RPATHLINK:-}"
FLAGS="-std=c++17 -O2 -fPIC -Wall -Wextra -I$QT_INC -I$QT_INC/QtCore -I$QT_INC/QtGui -I$QT_INC/QtWidgets -I$QT_INC/QtConcurrent"
for d in $LIBDIRS; do FLAGS="$FLAGS -L$d"; done
for d in $RPATHLINK; do FLAGS="$FLAGS -Wl,-rpath-link,$d"; done
COMPAT_OBJ="$(mktemp /tmp/sabyos-pnp-compat.XXXXXX.o)"
trap 'rm -f "$COMPAT_OBJ"' EXIT
gcc -O2 -fPIC -c "$HERE/../taskmanager/compat.c" -o "$COMPAT_OBJ"
g++ $FLAGS -o "$OUT" "$HERE/sabyos-pnp.cpp" "$COMPAT_OBJ" -lQt5Widgets -lQt5Gui -lQt5Concurrent -lQt5Core -static-libstdc++ -static-libgcc
strip "$OUT" 2>/dev/null || true
chmod 755 "$OUT"
echo "built $OUT ($(stat -c %s "$OUT") bytes)"

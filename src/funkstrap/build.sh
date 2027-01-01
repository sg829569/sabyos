#!/bin/bash
# Build the sabyOS Funkstrap bridge, permission dialog and settings app
# (C++ / Qt5, no Python).
# Needs g++, qtbase5-dev, libx11-dev, libgl-dev (same as src/winver).
# Usage: ./build.sh [output-directory]
# Extra env for cross-building on a newer distro: QT_INC, QT_LIBDIRS, QT_RPATHLINK.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
OUTDIR="${1:-$HERE/../../overlay/usr/local/bin}"
mkdir -p "$OUTDIR"
QT_INC="${QT_INC:-/usr/include/x86_64-linux-gnu/qt5}"
LIBDIRS="${QT_LIBDIRS:-}"
RPATHLINK="${QT_RPATHLINK:-}"
FLAGS="-std=c++17 -O2 -fPIC -Wall -Wextra -I$HERE -I$QT_INC -I$QT_INC/QtCore -I$QT_INC/QtGui -I$QT_INC/QtWidgets"
for d in $LIBDIRS; do FLAGS="$FLAGS -L$d"; done
for d in $RPATHLINK; do FLAGS="$FLAGS -Wl,-rpath-link,$d"; done
COMPAT_OBJ="$(mktemp /tmp/sabyos-funkstrap-compat.XXXXXX.o)"
trap 'rm -f "$COMPAT_OBJ"' EXIT
gcc -O2 -fPIC -c "$HERE/../taskmanager/compat.c" -o "$COMPAT_OBJ"
g++ $FLAGS -o "$OUTDIR/sabyos-funkstrap-bridge" "$HERE/sabyos-funkstrap-bridge.cpp" "$COMPAT_OBJ" \
    -lQt5Core -lX11 -static-libstdc++ -static-libgcc
g++ $FLAGS -o "$OUTDIR/sabyos-funkstrap-ask" "$HERE/sabyos-funkstrap-ask.cpp" "$COMPAT_OBJ" \
    -lQt5Widgets -lQt5Gui -lQt5Core -static-libstdc++ -static-libgcc
g++ $FLAGS -o "$OUTDIR/sabyos-funkstrap" "$HERE/sabyos-funkstrap.cpp" "$COMPAT_OBJ" \
    -lQt5Widgets -lQt5Gui -lQt5Core -static-libstdc++ -static-libgcc
for out in sabyos-funkstrap-bridge sabyos-funkstrap-ask sabyos-funkstrap; do
    strip "$OUTDIR/$out" 2>/dev/null || true
    chmod 755 "$OUTDIR/$out"
    echo "built $OUTDIR/$out ($(stat -c %s "$OUTDIR/$out") bytes)"
done

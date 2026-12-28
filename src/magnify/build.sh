#!/bin/bash
# Build sabyOS Magnifier (C++ / Qt5 Widgets + X11).
#
# Needs Qt5 Widgets/Network headers, X11 + Xext headers and a C++17 compiler:
#   Debian 12:  sudo apt install g++ qtbase5-dev libx11-dev libxext-dev libxcomposite-dev libgl-dev
#   Ubuntu:     sudo apt install g++ qtbase5-dev libx11-dev libxext-dev libxcomposite-dev libgl-dev
#
# Usage: ./build.sh [output-binary]
# The binary links only to the Qt5 libraries that sabyOS already ships
# (libQt5Widgets, libQt5Gui, libQt5Core, libQt5Network), libX11, libXext and
# libXcomposite, plus the C/C++ runtime.
#
# Extra environment variables for cross-building on a newer distro:
#   QT_INC        Qt5 include dir (contains QtCore, QtGui, QtWidgets, QtNetwork)
#   QT_LIBDIRS    extra -L dirs that contain libQt5*.so symlinks
#   QT_RPATHLINK  extra -Wl,-rpath-link dirs (where libQt5*.so.5 lives)
#   X11_INC       dir that contains X11/Xlib.h (default /usr/include)
#   CPLUS_INCLUDE_PATH  set to the dir that contains GL/gl.h
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="${1:-$HERE/sabyos-magnify}"
QT_INC="${QT_INC:-/usr/include/x86_64-linux-gnu/qt5}"
X11_INC="${X11_INC:-/usr/include}"
LIBDIRS="${QT_LIBDIRS:-}"
RPATHLINK="${QT_RPATHLINK:-}"
FLAGS="-std=c++17 -O2 -fPIC -Wall -Wextra -I$QT_INC -I$QT_INC/QtCore -I$QT_INC/QtGui -I$QT_INC/QtWidgets -I$QT_INC/QtNetwork -I$X11_INC"
for d in $LIBDIRS; do FLAGS="$FLAGS -L$d"; done
for d in $RPATHLINK; do FLAGS="$FLAGS -Wl,-rpath-link,$d"; done
# compat.c keeps binaries built on glibc 2.38+ (Ubuntu 24.04) runnable on Debian 12.
COMPAT_OBJ="$(mktemp /tmp/sabyos-magnify-compat.XXXXXX.o)"
trap 'rm -f "$COMPAT_OBJ"' EXIT
gcc -O2 -fPIC -c "$HERE/compat.c" -o "$COMPAT_OBJ"
g++ $FLAGS -o "$OUT" "$HERE/main.cpp" "$COMPAT_OBJ" \
    -lQt5Widgets -lQt5Gui -lQt5Core -lQt5Network -lX11 -lXext -lXcomposite \
    -static-libstdc++ -static-libgcc
strip "$OUT" 2>/dev/null || true
chmod 755 "$OUT"
echo "built $OUT ($(stat -c %s "$OUT") bytes)"

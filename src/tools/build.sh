#!/bin/bash
# Build the C++ sabyOS repository tools (make-sounds, make-wallpaper,
# make-xbox-installer). Needs g++, qtbase5-dev (Core/Gui), libgl-dev.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
QT_INC="${QT_INC:-/usr/include/x86_64-linux-gnu/qt5}"
LIBDIRS="${QT_LIBDIRS:-}"
RPATHLINK="${QT_RPATHLINK:-}"
COMMON="-std=c++17 -O2 -fPIC -Wall -Wextra"
QTFLAGS="-I$QT_INC -I$QT_INC/QtCore -I$QT_INC/QtGui"
for d in $LIBDIRS; do QTFLAGS="$QTFLAGS -L$d"; done
for d in $RPATHLINK; do QTFLAGS="$QTFLAGS -Wl,-rpath-link,$d"; done
set -x
g++ $COMMON -o "$ROOT/tools/make-sounds" "$HERE/make-sounds.cpp" -static-libstdc++ -static-libgcc
g++ $COMMON $QTFLAGS -o "$ROOT/tools/make-wallpaper" "$HERE/make-wallpaper.cpp" -lQt5Gui -lQt5Core -static-libstdc++ -static-libgcc
g++ $COMMON $QTFLAGS -o "$ROOT/tools/make-xbox-installer" "$HERE/make-xbox-installer.cpp" -lQt5Gui -lQt5Core -static-libstdc++ -static-libgcc
set +x
strip "$ROOT/tools/make-sounds" "$ROOT/tools/make-wallpaper" "$ROOT/tools/make-xbox-installer" 2>/dev/null || true
chmod 755 "$ROOT/tools/make-sounds" "$ROOT/tools/make-wallpaper" "$ROOT/tools/make-xbox-installer"
ls -l "$ROOT/tools/make-sounds" "$ROOT/tools/make-wallpaper" "$ROOT/tools/make-xbox-installer"

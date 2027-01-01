#!/bin/bash
# Build sabyOS Screensaver (C++ / Qt5 Widgets) and its light daemon (C++).
# Needs g++, qtbase5-dev, libgl-dev (same as src/winver).
# Usage: ./build.sh [output-dir]
#   output-dir defaults to overlay/usr/local/bin next to the sabyos tree.
# Extra env for cross-building: QT_INC, QT_LIBDIRS, QT_RPATHLINK.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
OUTDIR="${1:-$ROOT/overlay/usr/local/bin}"
mkdir -p "$OUTDIR"
OUT_APP="$OUTDIR/sabyos-screensaver"
OUT_DAEMON="$OUTDIR/sabyos-screensaver-daemon"
QT_INC="${QT_INC:-/usr/include/x86_64-linux-gnu/qt5}"
LIBDIRS="${QT_LIBDIRS:-}"
RPATHLINK="${QT_RPATHLINK:-}"
FLAGS="-std=c++17 -O2 -fPIC -Wall -Wextra -I$QT_INC -I$QT_INC/QtCore -I$QT_INC/QtGui -I$QT_INC/QtWidgets"
for d in $LIBDIRS; do FLAGS="$FLAGS -L$d"; done
for d in $RPATHLINK; do FLAGS="$FLAGS -Wl,-rpath-link,$d"; done
COMPAT_OBJ="$(mktemp /tmp/sabyos-screensaver-compat.XXXXXX.o)"
trap 'rm -f "$COMPAT_OBJ"' EXIT
gcc -O2 -fPIC -c "$HERE/../taskmanager/compat.c" -o "$COMPAT_OBJ"
g++ $FLAGS -o "$OUT_APP" "$HERE/screensaver.cpp" "$COMPAT_OBJ" \
    -lQt5Widgets -lQt5Gui -lQt5Core -static-libstdc++ -static-libgcc
strip "$OUT_APP" 2>/dev/null || true
chmod 755 "$OUT_APP"
g++ -std=c++17 -Os -ffunction-sections -fdata-sections -Wall -Wextra \
    -Wl,--gc-sections -o "$OUT_DAEMON" "$HERE/daemon.cpp" "$COMPAT_OBJ" \
    -ldl -static-libstdc++ -static-libgcc
strip "$OUT_DAEMON" 2>/dev/null || true
chmod 755 "$OUT_DAEMON"
echo "built $OUT_APP ($(stat -c %s "$OUT_APP") bytes)"
echo "built $OUT_DAEMON ($(stat -c %s "$OUT_DAEMON") bytes)"

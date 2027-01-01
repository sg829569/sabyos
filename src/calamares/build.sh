#!/bin/bash
# Build the sabyOS Calamares C++ job modules (qtplugin interface, no Python).
# Needs g++ and the Calamares 3.2 headers/libs + Qt5Core headers/libs.
# On the development host the private copies are in .debug/qtdev, .debug/qtlibs
# and .debug/root39. Override with QT_INC, CAL_INC, QT_LIBDIR if needed.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
SABY="$(cd "$HERE/../.." && pwd)"
WS="$(cd "$SABY/.." && pwd)"
OUT_DIR="${1:-$SABY/overlay/usr/lib/x86_64-linux-gnu/calamares/modules}"
QT_INC="${QT_INC:-$WS/.debug/qtdev/usr/include/x86_64-linux-gnu/qt5}"
CAL_INC="${CAL_INC:-$WS/.debug/root39/usr/include/libcalamares}"
QT_LIBDIR="${QT_LIBDIR:-$WS/.debug/root39/usr/lib/x86_64-linux-gnu}"
QT_HOST_INC="${QT_HOST_INC:-$WS/.debug/qtdev/usr/include}"
if [ -d "$WS/.debug/qtlibs" ]; then
    LIBDIRS="$WS/.debug/qtlibs $QT_LIBDIR"
else
    LIBDIRS="$QT_LIBDIR"
fi
FLAGS="-std=c++17 -O2 -fPIC -Wall -Wextra -I$QT_INC -I$QT_INC/QtCore -I$CAL_INC -I$CAL_INC/utils -I$CAL_INC/modulesystem -I$QT_HOST_INC"
for d in $LIBDIRS; do
    FLAGS="$FLAGS -L$d"
done
LINK=""
for d in $LIBDIRS; do
    LINK="$LINK -Wl,-rpath-link,$d"
done
for name in sabyos-choices sabyos-components sabyos-preflight; do
    mkdir -p "$OUT_DIR/$name"
    out="$OUT_DIR/$name/libcalamares_job_$name.so"
    g++ $FLAGS -shared $LINK -o "$out" "$HERE/$name.cpp" -lQt5Core -lcalamares -static-libstdc++ -static-libgcc
    strip "$out" 2>/dev/null || true
    chmod 755 "$out"
    echo "built $out ($(stat -c %s "$out") bytes)"
done

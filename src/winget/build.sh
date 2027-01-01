#!/bin/bash
# Build sabyOS winget (C++ / QtCore, no Python).
# Uses curl for HTTPS and QtCore for JSON, SHA-256 and process control.
# Usage: ./build.sh [output-binary]
# Cross-build env: QT_INC, QT_LIBDIRS, QT_RPATHLINK (same as src/winver).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="${1:-$HERE/winget}"
QT_INC="${QT_INC:-/usr/include/x86_64-linux-gnu/qt5}"
LIBDIRS="${QT_LIBDIRS:-}"
RPATHLINK="${QT_RPATHLINK:-}"
FLAGS="-std=c++17 -O2 -fPIC -Wall -Wextra -I$QT_INC -I$QT_INC/QtCore"
for d in $LIBDIRS; do FLAGS="$FLAGS -L$d"; done
for d in $RPATHLINK; do FLAGS="$FLAGS -Wl,-rpath-link,$d"; done
COMPAT_SRC="$HERE/../compat-glibc/compat_glibc.c"
COMPAT_OBJ="$(mktemp /tmp/sabyos-winget-compat.XXXXXX.o)"
trap 'rm -f "$COMPAT_OBJ"' EXIT
gcc -O2 -fPIC -c "$COMPAT_SRC" -o "$COMPAT_OBJ"
g++ $FLAGS -o "$OUT" "$HERE/winget.cpp" "$COMPAT_OBJ" \
    -lQt5Core -static-libstdc++ -static-libgcc
strip "$OUT" 2>/dev/null || true
chmod 755 "$OUT"
echo "built $OUT ($(stat -c %s "$OUT") bytes)"

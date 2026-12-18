#!/bin/bash
# Copy private GitHub overrides into a sabyOS root filesystem.
# Usage: ./scripts/apply-overrides.sh /path/to/rootfs [overrides-dir]
set -euo pipefail

ROOTFS=${1:?Usage: apply-overrides.sh ROOTFS [OVERRIDES_DIR]}
HERE=$(cd "$(dirname "$0")" && pwd)
SRC=${2:-"$HERE/../overrides"}

[ -d "$SRC" ] || { echo "overrides folder not found: $SRC"; exit 1; }
[ -d "$ROOTFS" ] || { echo "rootfs folder not found: $ROOTFS"; exit 1; }

echo "[overrides] copying $SRC into $ROOTFS"
tar -C "$SRC" --exclude=README.md --exclude='.*' -cf - . | tar -C "$ROOTFS" -xpf -
echo "[overrides] done"

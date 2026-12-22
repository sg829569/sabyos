#!/bin/bash
# sabyOS 1.6.0 "Green Bloom" - assemble the live/installable hybrid ISO.
#
# Inputs:
#   ROOTFS  Debian 12 root filesystem with the sabyOS overlay and theme-setup.sh applied
#   STAGE   ISO staging tree (sabyos/iso + live/vmlinuz, live/initrd.img, boot/grub/efi.img)
#   OUT     Output ISO path
#
# Usage: sudo ./build-iso.sh /path/to/rootfs /path/to/stage /path/to/sabyOS-1.6.0-amd64.iso
set -euo pipefail

ROOTFS=${1:?rootfs directory}
STAGE=${2:?ISO staging directory}
OUT=${3:-sabyOS-1.6.0-amd64.iso}

# The live system needs world-readable folders (755) and setuid root helpers
# (sudo, pkexec, su ...). Workspace copies can leave folders at mode 700,
# which makes SDDM show a black screen with a cursor and stops user shells.
FIXPERM="$(cd "$(dirname "$0")" && pwd)/tools/fix-permissions.sh"
if [ -f "$FIXPERM" ]; then
    echo "[sabyos] fixing rootfs permissions..."
    bash "$FIXPERM" "$ROOTFS"
else
    echo "[sabyos] warning: tools/fix-permissions.sh not found; rootfs permissions not checked" >&2
fi

echo "[sabyos] packing rootfs into squashfs..."
mksquashfs "$ROOTFS" "$STAGE/live/filesystem.squashfs" \
    -comp xz -Xbcj x86 -b 1M -Xdict-size 100% -noappend -all-root -no-xattrs -wildcards \
    -e 'proc/*' 'sys/*' 'tmp/*' 'run/*' 'dev/shm/*' 'dev/pts/*'

stat -c %s "$STAGE/live/filesystem.squashfs" > "$STAGE/live/filesystem.size"

echo "[sabyos] building hybrid BIOS/UEFI ISO (under 1.5 GB target)..."
xorriso -as mkisofs \
    -iso-level 3 -full-iso9660-filenames \
    -volid SABYOS_1_6_0 \
    -publisher "sabyOS" \
    -preparer "sabyOS 1.6.0 ISO builder" \
    -A "sabyOS 1.6.0 Green Bloom amd64" \
    -isohybrid-mbr "$STAGE/isolinux/isohdpfx.bin" \
    -c isolinux/boot.cat \
    -b isolinux/isolinux.bin -no-emul-boot -boot-load-size 4 -boot-info-table \
    -eltorito-alt-boot -e boot/grub/efi.img -no-emul-boot \
    -isohybrid-gpt-basdat -rock -joliet -joliet-long \
    -o "$OUT" "$STAGE"

echo "[sabyos] done: $OUT"

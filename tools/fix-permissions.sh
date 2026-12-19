#!/bin/bash
# Fix permissions and setuid bits in a sabyOS rootfs before mksquashfs.
# The live/installed system needs sudo, pkexec and su to be setuid root.
# Usage: sudo tools/fix-permissions.sh /path/to/rootfs
set -euo pipefail

ROOT=${1:?rootfs directory}
ROOT=${ROOT%/}

# Workspace tools can leave folders with mode 700. The live user cannot start
# apps from a 700 folder, so make all folders readable and searchable.
find "$ROOT" -xdev -type d -exec chmod 755 {} +

# Setuid root helpers (the ISO rootfs is packed with mksquashfs -all-root).
for f in \
    usr/bin/sudo usr/bin/pkexec usr/bin/su usr/bin/passwd \
    usr/bin/chsh usr/bin/chfn usr/bin/newgrp usr/bin/gpasswd \
    usr/bin/mount usr/bin/umount usr/bin/fusermount3 \
    usr/bin/chage usr/bin/expiry usr/bin/wall usr/bin/sg \
    usr/bin/vmware-user-suid-wrapper \
    usr/lib/dbus-1.0/dbus-daemon-launch-helper \
    usr/sbin/unix_chkpwd; do
    [ -f "$ROOT/$f" ] && chmod 4755 "$ROOT/$f"
done

# Admin config files must not be writable by normal users.
for f in etc/sudoers etc/sudoers.d/90-sabyos-live etc/polkit-1/rules.d/49-sabyos-live.rules; do
    [ -f "$ROOT/$f" ] && chmod 440 "$ROOT/$f"
done
chmod 755 "$ROOT/etc/sudoers.d" "$ROOT/etc/polkit-1/rules.d"

# Scripts and desktop launchers stay executable.
chmod +x "$ROOT"/usr/local/bin/sabyos-* "$ROOT"/usr/local/bin/yt-dlp \
         "$ROOT"/usr/local/bin/winetricks "$ROOT"/usr/bin/sabyos-welcome \
         "$ROOT"/usr/sbin/bootloader-config \
         "$ROOT"/usr/lib/x86_64-linux-gnu/calamares/modules/sabyos-components/main.py \
         2>/dev/null || true
exit 0

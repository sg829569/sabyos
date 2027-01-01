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
# Keep the standard world-writable sticky folders. Flatpak fails with
# "open(O_TMPFILE): Permission denied" when /var/tmp is 0755.
for d in tmp var/tmp dev/shm run/lock; do
    [ -d "$ROOT/$d" ] && chmod 1777 "$ROOT/$d"
done

# Setuid root helpers (the ISO rootfs is packed with mksquashfs -all-root).
for f in \
    usr/bin/sudo usr/bin/pkexec usr/bin/su usr/bin/passwd \
    usr/bin/chsh usr/bin/chfn usr/bin/newgrp usr/bin/gpasswd \
    usr/bin/mount usr/bin/umount usr/bin/fusermount3 \
    usr/bin/chage usr/bin/expiry usr/bin/wall usr/bin/sg \
    usr/bin/vmware-user-suid-wrapper usr/bin/slock \
    usr/lib/dbus-1.0/dbus-daemon-launch-helper \
    usr/lib/polkit-1/polkit-agent-helper-1 \
    usr/sbin/unix_chkpwd sbin/unix_chkpwd; do
    [ -f "$ROOT/$f" ] && chmod 4755 "$ROOT/$f"
done

# Admin config files must not be writable by normal users.
for f in etc/sudoers etc/sudoers.d/90-sabyos-live etc/polkit-1/rules.d/49-sabyos-live.rules; do
    [ -f "$ROOT/$f" ] && chmod 440 "$ROOT/$f"
done
chmod 755 "$ROOT/etc/sudoers.d" "$ROOT/etc/polkit-1/rules.d"

# Scripts and desktop launchers stay executable.
chmod +x "$ROOT"/usr/local/bin/sabyos-* "$ROOT"/usr/local/bin/winget \
         "$ROOT"/usr/local/bin/yt-dlp "$ROOT"/usr/local/bin/winetricks \
         "$ROOT"/usr/local/bin/wine "$ROOT"/usr/local/bin/wine64 \
         "$ROOT"/usr/local/bin/winecfg "$ROOT"/usr/local/bin/wineboot \
         "$ROOT"/usr/local/bin/wineserver "$ROOT"/usr/local/bin/winepath \
         "$ROOT"/usr/local/bin/wine32 "$ROOT"/usr/local/bin/winetricks \
         "$ROOT"/usr/bin/sabyos-welcome \
         "$ROOT"/usr/sbin/bootloader-config \
         "$ROOT"/usr/lib/x86_64-linux-gnu/calamares/modules/sabyos-components/main.py \
         "$ROOT"/usr/lib/x86_64-linux-gnu/calamares/modules/sabyos-choices/main.py \
         "$ROOT"/usr/lib/x86_64-linux-gnu/calamares/modules/sabyos-preflight/main.py \
         2>/dev/null || true
exit 0

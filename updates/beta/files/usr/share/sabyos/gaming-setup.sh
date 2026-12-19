#!/bin/bash
# sabyOS Gaming Setup: installs Steam (Flatpak) for the current user.
# Run in a terminal (or from the "Steam and Proton Setup" app).
set -u
echo "sabyOS Gaming Setup"
echo "==================="
echo
if ! command -v flatpak >/dev/null 2>&1; then
    echo "Flatpak is not installed on this system."
    read -n 1 -p "Press Enter to close..."
    exit 1
fi
# Flatpak needs a writable sticky /var/tmp. Older sabyOS images packed it
# as 0755, which makes the download fail with: open(O_TMPFILE): Permission denied.
for d in /var/tmp /tmp /dev/shm; do
    if [ -d "$d" ] && { [ ! -w "$d" ] || [ "$(stat -c %a "$d" 2>/dev/null)" != "1777" ]; }; then
        pkexec chmod 1777 "$d" 2>/dev/null || sudo -n chmod 1777 "$d" 2>/dev/null || true
    fi
done
if ! flatpak remotes --user 2>/dev/null | grep -q '^flathub'; then
    flatpak remote-add --user --if-not-exists flathub /usr/share/sabyos/flathub.flatpakrepo 2>/dev/null \
        || flatpak remote-add --user --if-not-exists flathub https://dl.flathub.org/repo/flathub.flatpakrepo
fi
echo "Installing Steam with Flatpak. This downloads about 1 GB the first time..."
echo
if flatpak install --user -y flathub com.valvesoftware.Steam; then
    echo
    echo "Steam is installed."
    echo "Open Steam from the Start menu. Then turn on:"
    echo "  Steam > Settings > Compatibility > Enable Steam Play for all titles"
    echo "That lets Windows games run with Proton."
else
    echo
    echo "Steam install failed. Check your internet connection and try again."
fi
echo
read -n 1 -p "Press Enter to close..."

#!/bin/bash
# sabyOS 1.0.0 - in-rootfs theme setup.
# Run inside the Debian 12 root filesystem after the sabyOS overlay is copied
# to /. It builds the green Plasma desktop theme, recolors Papirus folders,
# brands Calamares and regenerates the initramfs with the sabyOS boot splash.
set -euo pipefail

echo "[sabyos] building the Saby Dark Green Plasma style..."
THEME=/usr/share/plasma/desktoptheme/saby-dark-green
if [ -d /usr/share/plasma/desktoptheme/default ]; then
    rm -rf "$THEME"
    cp -a /usr/share/plasma/desktoptheme/default "$THEME"
    cp -a /usr/share/plasma/desktoptheme/breeze-dark/metadata.json "$THEME/metadata.json"
    cp -a /usr/share/plasma/desktoptheme/breeze-dark/plasmarc "$THEME/plasmarc"
    cp /usr/share/color-schemes/SabyDarkGreen.colors "$THEME/colors"
    find "$THEME" -type f -name '*.svgz' -print0 2>/dev/null | while IFS= read -r -d '' f; do
        raw="$(mktemp)" || continue
        out="$(mktemp)" || { rm -f "$raw"; continue; }
        if gzip -dc "$f" > "$raw" 2>/dev/null; then
            if sed -e 's/#3daee9/#2be879/gI' \
                   -e 's/#3daee6/#2be879/gI' \
                   -e 's/#2980b9/#21c66b/gI' \
                   -e 's/#1d99f3/#2be879/gI' \
                   -e 's/#1e92ff/#27d86c/gI' \
                   -e 's/#93cee9/#7cf2ae/gI' \
                   -e 's/#31363b/#0d1a14/gI' \
                   -e 's/#232629/#07110c/gI' \
                   -e 's/#eff0f1/#e8f6ee/gI' \
                   -e 's/#fcfcfc/#f0faf4/gI' \
                   -e 's/#e4e6e8/#cfe6da/gI' \
                   -e 's/#7b7c7e/#6f8f7e/gI' \
                   -e 's/#1b1e20/#07110c/gI' "$raw" > "$out" 2>/dev/null; then
                if ! cmp -s "$raw" "$out"; then
                    gzip -n -9 -c "$out" > "$f" 2>/dev/null || true
                fi
            fi
        fi
        rm -f "$raw" "$out"
    done
    # Metadata edited separately so translations are not carried over.
    cat > "$THEME/metadata.json" <<'JSON'
{
  "KPlugin": {
    "Authors": [{"Name": "sabyOS; based on Breeze by KDE Visual Design Group"}],
    "Description": "Saby Dark Green - the sabyOS Plasma style",
    "Id": "saby-dark-green",
    "License": "LGPL-2.1-or-later",
    "Name": "Saby Dark Green",
    "ServiceTypes": ["Plasma/DesktopTheme"],
    "Version": "1.0.0",
    "Website": "https://sabyos.example/"
  },
  "X-Plasma-Contrast": 4
}
JSON
fi

echo "[sabyos] recoloring Papirus-Dark folders green..."
if [ -x /usr/local/bin/papirus-folders ] && [ -d /usr/share/icons/Papirus-Dark ]; then
    bash /usr/local/bin/papirus-folders -C green -t Papirus-Dark >/dev/null 2>&1 || true
fi

echo "[sabyos] branding Calamares..."
sed -i -E 's/^branding:[[:space:]]*debian[[:space:]]*$/branding: sabyos/' /etc/calamares/settings.conf
# The live session's desktop-icon helper copies install-debian.desktop; make
# that file the sabyOS installer entry and drop Debian-only leftovers.
if [ -f /usr/share/applications/sabyos-installer.desktop ]; then
    cp /usr/share/applications/sabyos-installer.desktop /usr/share/applications/install-debian.desktop
fi
rm -f /usr/share/applications/calamares.desktop.orig
rm -rf /etc/calamares/branding/debian

echo "[sabyos] generating en_US.UTF-8 locale..."
if [ -f /etc/locale.gen ]; then
    sed -i -E 's/^#[[:space:]]*en_US\.UTF-8/en_US.UTF-8/' /etc/locale.gen
    locale-gen >/dev/null 2>&1 || true
fi

echo "[sabyos] generating the Saby Green and Dex Pink icon, GTK and Plasma themes..."
if [ -x /usr/local/bin/sabyos-theme ]; then
    /usr/local/bin/sabyos-theme generate-all || true
    /usr/local/bin/sabyos-theme system-apply saby-green || true
fi

echo "[sabyos] selecting Plymouth theme and rebuilding the initramfs..."
if command -v plymouth-set-default-theme >/dev/null 2>&1; then
    plymouth-set-default-theme sabyos >/dev/null 2>&1 || true
fi
if command -v update-initramfs >/dev/null 2>&1; then
    update-initramfs -u -k all >/dev/null 2>&1 || true
fi

echo "[sabyos] theme setup complete."

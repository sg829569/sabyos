#!/usr/bin/env python3
"""Patch the Debian 12 Breeze window decoration for sharp window corners.

sabyOS uses square window corners (like Windows 10). KDE Plasma 5.27 Breeze
draws every window with rounded corners when compositing is on. The radius is
computed in two places of breezedecoration.so:

    18fd4:  f2 0f 58 c0   addsd  %xmm0,%xmm0
    1c379:  f2 0f 58 c0   addsd  %xmm0,%xmm0

The instruction doubles smallSpacing() before it is saved as the window
corner radius (m_scaledCornerRadius). This script replaces each instruction
with "pxor %xmm0,%xmm0" (66 0f ef c0), so the radius is 0. Nothing else in
the plugin changes.

Usage: patch-breeze-corners.py ORIGINAL_SO OUTPUT_SO

The original file is from Debian 12 (bookworm) kwin-style-breeze 5.27.5-2:
/usr/lib/x86_64-linux-gnu/qt5/plugins/org.kde.kdecoration2/breezedecoration.so
"""
import hashlib
import sys

PATCHES = (
    (0x18FD4, bytes.fromhex("f20f58c0")),
    (0x1C379, bytes.fromhex("f20f58c0")),
)
SHARP = bytes.fromhex("660fefc0")


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def main():
    if len(sys.argv) != 3:
        print(__doc__.strip())
        return 2
    src, dst = sys.argv[1], sys.argv[2]
    with open(src, "rb") as fh:
        data = bytearray(fh.read())
    for offset, old in PATCHES:
        if data[offset:offset + 4] != old:
            print("Unexpected bytes at 0x%x in %s: %s" % (
                offset, src, data[offset:offset + 4].hex()))
            return 1
        data[offset:offset + 4] = SHARP
    with open(dst, "wb") as fh:
        fh.write(data)
    print("patched %s -> %s" % (src, dst))
    print("original sha256: %s" % sha256(open(src, "rb").read()))
    print("patched  sha256: %s" % sha256(bytes(data)))
    return 0


if __name__ == "__main__":
    sys.exit(main())

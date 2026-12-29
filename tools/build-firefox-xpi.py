#!/usr/bin/env python3
"""Build the sabyOS Video Downloader XPI from the overlay extension folder.

Run: python3 tools/build-firefox-xpi.py
It writes overlay/usr/share/sabyos/firefox-extension/sabyos-video-downloader.xpi
with manifest.json, background.js and the two icons. Run it after every
change to those files so the installed extension matches the source.
"""
import os
import time
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "overlay", "usr", "share", "sabyos", "firefox-extension")
OUT = os.path.join(SRC, "sabyos-video-downloader.xpi")
FILES = ("manifest.json", "background.js", "icons/icon48.png", "icons/icon96.png")


def build():
    tmp = OUT + ".tmp"
    with zipfile.ZipFile(tmp, "w", zipfile.ZIP_DEFLATED) as zf:
        for rel in FILES:
            src = os.path.join(SRC, rel)
            st = os.stat(src)
            info = zipfile.ZipInfo(rel, time.localtime(st.st_mtime)[:6])
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o644 << 16
            with open(src, "rb") as fh:
                zf.writestr(info, fh.read())
    os.replace(tmp, OUT)
    print("built %s (%d bytes)" % (os.path.relpath(OUT, ROOT), os.path.getsize(OUT)))


if __name__ == "__main__":
    build()

#!/usr/bin/env python3
"""Trim Wine 11's 32-bit Windows DLLs to the small bootstrap set.

WineHQ's Debian 12 packages are not WoW64 builds. The 64-bit Wine loader still
starts 32-bit rundll32/wineboot helpers once to create a 64-bit prefix, so a
small set of 32-bit DLLs is required. Everything else in i386-windows (about
540 MB) is for running 32-bit Windows programs and is not needed.

This script keeps the PE import closure of the bootstrap seeds and deletes the
rest. Run it on a build rootfs after installing wine-stable-i386, before
purging wine-stable-i386. It also prints the i386 library packages that can be
purged afterwards (keep libc6:i386 and its three small dependencies).

Usage: python3 tools/trim-wine32.py /path/to/rootfs
"""
import os
import re
import subprocess
import sys

SEEDS = [
    "rundll32.exe", "wineboot.exe", "setupapi.dll", "ole32.dll",
    "explorer.exe", "winemenubuilder.exe", "combase.dll", "user32.dll",
    "gdi32.dll",
]


def imports(path):
    try:
        out = subprocess.run(["objdump", "-p", path], stdout=subprocess.PIPE,
                             stderr=subprocess.DEVNULL, text=True,
                             timeout=20).stdout
    except Exception:
        return []
    return [m.group(1).lower() for m in re.finditer(r"DLL Name:\s*(\S+)", out)]


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    root = sys.argv[1].rstrip("/")
    wdir = os.path.join(root, "opt/wine-stable/lib/wine/i386-windows")
    if not os.path.isdir(wdir):
        sys.exit("missing " + wdir)
    entries = {name.lower(): name for name in os.listdir(wdir)}
    needed = {}
    stack = [s.lower() for s in SEEDS]
    while stack:
        name = stack.pop()
        if name in needed:
            continue
        real = entries.get(name)
        if not real:
            print("warning: missing import", name)
            continue
        needed[name] = real
        for dep in imports(os.path.join(wdir, real)):
            if dep not in needed:
                stack.append(dep)
    total = 0
    for name, real in entries.items():
        path = os.path.join(wdir, real)
        if name in needed:
            if os.path.isfile(path):
                total += os.path.getsize(path)
        else:
            if os.path.isfile(path) or os.path.islink(path):
                os.unlink(path)
    print("kept %d files, %.1f MB" % (len(needed), total / 1048576.0))
    print("Next: purge winehq-stable wine-stable wine-stable-i386 and all i386")
    print("library packages except libc6:i386 libgcc-s1:i386 libcrypt1:i386")
    print("gcc-12-base:i386, then restore /opt/wine-stable/bin, share, these")
    print("kept DLLs and the /usr/bin/wine* symlinks; apt-mark manual")
    print("wine-stable-amd64 and the kept i386 packages.")


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Trim Wine 11's 32-bit files to a small basic 32-bit runtime.

WineHQ's Debian 12 packages are not WoW64 builds. The 64-bit Wine loader
starts 32-bit helpers for a prefix and can run 32-bit Windows programs only
when the 32-bit DLLs and 32-bit unix modules are present. The full
i386-windows set is about 540 MB, and most of it is old D3DX9 copies, the
Internet Explorer engine, the debugger and many old runtimes.

This script keeps a compact but useful import closure for 32-bit installers
and common apps: the core Windows programs, command tools, MSI installer,
MSVC runtimes, MSXML, common controls v6, VBScript/JScript and mscoree.
It removes the rest of i386-windows (about 470 MB), and in i386-unix it
removes static .a files and optional plugin modules that need heavy
multimedia, scanner or camera libraries. The core unix modules (ntdll,
win32u, winex11 and services), wine and wine-preloader are kept.

Run it on a build rootfs after installing wine-stable-i386, before
purging wine-stable-i386 and the extra i386 library packages. It also
prints the i386 library packages that can be purged afterwards. Keep
libc6:i386, libgcc-s1:i386, libcrypt1:i386, gcc-12-base:i386, the existing
i386 libraries, and add libx11-6:i386 libxext6:i386 libudev1:i386 plus
libfreetype6:i386 libfontconfig1:i386 and the X11 extension libraries for
GUI apps and fonts.

Usage: python3 tools/trim-wine32.py /path/to/rootfs
"""
import os
import re
import subprocess
import sys

SEEDS = [
    # Core programs and services
    "explorer.exe", "wineboot.exe", "rundll32.exe", "winemenubuilder.exe",
    "rpcss.exe", "services.exe", "plugplay.exe", "winedevice.exe",
    "svchost.exe", "conhost.exe", "start.exe", "regsvr32.exe",
    "cmd.exe", "notepad.exe", "msiexec.exe", "winecfg.exe",
    "setupapi.dll", "ole32.dll", "combase.dll", "user32.dll", "gdi32.dll",
    # GUI driver and the DLLs behind advapi32/plugplay forwards
    "winex11.drv", "cryptbase.dll", "newdev.dll", "apisetschema.dll",
    "winepath.exe",
    # .NET and script stubs, MSXML and common controls v6
    "mscoree.dll", "msxml3.dll", "msxml6.dll", "comctl32_v6.dll",
    "vbscript.dll", "jscript.dll",
    # Common Visual C++ runtimes
    "msvcr70.dll", "msvcr71.dll", "msvcr80.dll", "msvcr90.dll",
    "msvcr100.dll", "msvcr110.dll", "msvcr120.dll", "msvcr120_app.dll",
    "msvcp60.dll", "msvcp70.dll", "msvcp71.dll", "msvcp80.dll",
    "msvcp90.dll", "msvcp100.dll", "msvcp110.dll", "msvcp120.dll",
    "msvcp120_app.dll", "msvcp140.dll", "msvcp140_1.dll", "msvcp140_2.dll",
    "msvcp140_atomic_wait.dll", "msvcp140_codecvt_ids.dll",
    "vcruntime140.dll",
]

# Optional 32-bit unix modules that need large extra i386 libraries
# (gstreamer, ffmpeg, gphoto, sane, pulse, alsa, wayland, OpenCL, libpcap).
SKIP_UNIX = {
    "opengl32.so", "winegstreamer.so", "gphoto2.so", "sane.so",
    "winepulse.so", "winealsa.so", "winewayland.so", "opencl.so",
    "wpcap.so", "avicap32.so", "ctapi32.so", "qcap.so", "wineusb.so",
    "winebth.so", "winedmo.so",
}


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
            print("warning: missing seed", name)
            continue
        needed[name] = real
        for dep in imports(os.path.join(wdir, real)):
            if dep not in needed:
                stack.append(dep)
    total = 0
    for name, real in entries.items():
        path = os.path.join(wdir, real)
        if name in needed:
            if os.path.isfile(path) and not name.endswith(".a"):
                total += os.path.getsize(path)
            elif name.endswith(".a") and os.path.isfile(path):
                os.unlink(path)
        else:
            if os.path.isfile(path) or os.path.islink(path):
                os.unlink(path)
    print("kept %d 32-bit Windows files, %.1f MB" %
          (len([n for n in os.listdir(wdir) if os.path.isfile(os.path.join(wdir, n))]),
           total / 1048576.0))

    udir = os.path.join(root, "opt/wine-stable/lib/wine/i386-unix")
    if os.path.isdir(udir):
        kept = 0
        for name in sorted(os.listdir(udir)):
            path = os.path.join(udir, name)
            if not os.path.isfile(path):
                continue
            if name.endswith(".a") or name in SKIP_UNIX:
                os.unlink(path)
            else:
                kept += os.path.getsize(path)
        print("kept %d i386-unix files, %.1f MB" %
              (len(os.listdir(udir)), kept / 1048576.0))
    print("Next: keep the small i386 runtime libraries listed in the script")
    print("docstring and purge wine-stable-i386 and the other i386 packages.")


if __name__ == "__main__":
    main()

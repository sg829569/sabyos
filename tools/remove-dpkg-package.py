#!/usr/bin/env python3
"""Remove package entries from an unpacked rootfs dpkg database.

Usage: python3 tools/remove-dpkg-package.py ROOTFS PACKAGE [PACKAGE ...]

This removes the package stanzas from /var/lib/dpkg/status and status-old and
deletes the package control files (PACKAGE.list, PACKAGE.postinst, ...) from
/var/lib/dpkg/info. It does not delete files installed by the package; remove
those separately (for example the old /lib/modules directory of a kernel).
"""
import os
import re
import sys


def split_stanzas(text):
    out = []
    for chunk in re.split(r"\n\s*\n", text.strip()):
        chunk = chunk.strip("\n")
        if chunk.strip():
            out.append(chunk)
    return out


def package_name(block):
    m = re.search(r"^Package:\s*(\S+)", block, re.M)
    return m.group(1) if m else ""


def remove_from_status(path, names):
    if not os.path.isfile(path):
        return 0
    with open(path, encoding="utf-8", errors="replace") as fh:
        blocks = split_stanzas(fh.read())
    kept = [b for b in blocks if package_name(b) not in names]
    removed = len(blocks) - len(kept)
    if not removed:
        return 0
    tmp = path + ".sabyos-tmp"
    with open(tmp, "w", encoding="utf-8") as fh:
        fh.write("\n\n".join(kept) + "\n")
    os.chmod(tmp, 0o644)
    os.replace(tmp, path)
    return removed


def remove_info_files(info_dir, names):
    removed = 0
    if not os.path.isdir(info_dir):
        return 0
    for name in sorted(os.listdir(info_dir)):
        if any(name.startswith(pkg + ".") or name.startswith(pkg + ":")
               for pkg in names):
            path = os.path.join(info_dir, name)
            try:
                os.unlink(path)
                removed += 1
            except OSError:
                pass
    return removed


def main():
    if len(sys.argv) < 3:
        print(__doc__.strip())
        return 2
    root = os.path.abspath(sys.argv[1])
    names = set(sys.argv[2:])
    dpkg = os.path.join(root, "var/lib/dpkg")
    removed = 0
    for fname in ("status", "status-old"):
        removed += remove_from_status(os.path.join(dpkg, fname), names)
    files = remove_info_files(os.path.join(dpkg, "info"), names)
    print("removed %d stanza(s) and %d control file(s) for: %s"
          % (removed, files, " ".join(sorted(names))))
    return 0


if __name__ == "__main__":
    sys.exit(main())

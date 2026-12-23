#!/usr/bin/env python3
"""Repair the dpkg database in an unpacked rootfs.

Usage: python3 tools/fix-dpkg-status.py ROOTFS

The old rootfs-add-debs.py kept only one package stanza per package name in
/var/lib/dpkg/status. For multiarch packages the i386 stanza replaced the
amd64 stanza. apt then thinks core libraries such as libc6 are not installed,
and Calamares fails at the packages step with "Unmet dependencies" (error
code 100).

This script:
1. Adds back every package stanza (Package + Architecture) that is in
   /var/lib/dpkg/status-old but missing in /var/lib/dpkg/status.
2. Renames control files (package.list, package.md5sums, ...) to
   package:arch.* for Multi-Arch: same packages, because dpkg looks for the
   architecture-qualified names.
3. Copies the repaired status to status-old.

It is safe to run again: it only adds missing stanzas and renames a file when
the old name exists and the new name does not.
"""
import os
import re
import shutil
import sys


def split_stanzas(text):
    out = []
    for chunk in re.split(r"\n\s*\n", text.strip()):
        chunk = chunk.strip("\n")
        if chunk.strip():
            out.append(chunk)
    return out


def field(block, name):
    m = re.search(r"^" + re.escape(name) + r":\s*(.*)$", block, re.M)
    return m.group(1).strip() if m else ""


def key(block):
    return (field(block, "Package"), field(block, "Architecture"))


def main():
    if len(sys.argv) != 2:
        print(__doc__.strip())
        return 2
    root = os.path.abspath(sys.argv[1])
    dpkg = os.path.join(root, "var/lib/dpkg")
    status_path = os.path.join(dpkg, "status")
    old_path = os.path.join(dpkg, "status-old")
    if not os.path.isfile(status_path):
        print("missing " + status_path, file=sys.stderr)
        return 1

    with open(status_path, encoding="utf-8", errors="replace") as fh:
        current = split_stanzas(fh.read())
    current_keys = {key(b) for b in current}
    added = []
    if os.path.isfile(old_path):
        with open(old_path, encoding="utf-8", errors="replace") as fh:
            old = split_stanzas(fh.read())
        seen = set(current_keys)
        for block in old:
            k = key(block)
            if k[0] and k not in seen:
                added.append(block)
                seen.add(k)
    merged = current + added
    merged.sort(key=lambda b: key(b))
    text = "\n\n".join(merged) + "\n"
    tmp = status_path + ".sabyos-tmp"
    with open(tmp, "w", encoding="utf-8") as fh:
        fh.write(text)
    os.chmod(tmp, 0o644)
    os.replace(tmp, status_path)
    print("added %d missing package stanzas (%d total)" % (len(added), len(merged)))

    info_dir = os.path.join(dpkg, "info")
    renamed = 0
    if os.path.isdir(info_dir):
        names = set(os.listdir(info_dir))
        for block in merged:
            pkg = field(block, "Package")
            arch = field(block, "Architecture")
            multi = field(block, "Multi-Arch")
            if not pkg or not arch or arch == "all" or multi != "same":
                continue
            prefix = pkg + "."
            qualified = pkg + ":" + arch + "."
            for name in sorted(names):
                if not name.startswith(prefix):
                    continue
                suffix = name[len(prefix):]
                if suffix.startswith(arch + "."):
                    continue
                src = os.path.join(info_dir, name)
                dst = os.path.join(info_dir, qualified + suffix)
                if os.path.exists(dst):
                    continue
                os.rename(src, dst)
                names.discard(name)
                names.add(qualified + suffix)
                renamed += 1
    print("renamed %d multiarch control files" % renamed)

    try:
        shutil.copyfile(status_path, old_path)
    except OSError as exc:
        print("warning: could not update status-old: %s" % exc, file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())

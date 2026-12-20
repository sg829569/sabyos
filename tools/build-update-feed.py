#!/usr/bin/env python3
"""Build the sabyOS update feeds (stable and beta) from the overlay folder.

Usage: python3 tools/build-update-feed.py [--notes-file FILE]

Every regular file in overlay/ is copied to updates/<channel>/files/<path>,
hashed and listed in updates/<channel>/manifest.json. Host and runtime files
and symlinks are left out.
"""
import hashlib
import json
import os
import re
import shutil
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OVERLAY = os.path.join(ROOT, "overlay")
UPDATES = os.path.join(ROOT, "updates")

EXCLUDE_EXACT = {
    "boot/grub/.keep",
    "etc/default/grub",
    "etc/hostname",
    "etc/hosts",
    "etc/fstab",
    "etc/swap.conf",
    "etc/machine-id",
    "etc/polkit-1/rules.d/49-sabyos-live.rules",
    "etc/sudoers.d/90-sabyos-live",
}
EXCLUDE_PREFIXES = (
    "boot/",
    "etc/systemd/system/apt-daily",
    "etc/systemd/system/multi-user.target.wants/",
)
EXCLUDE_PARTS = ("__pycache__",)

NOTES = (
    "sabyOS 1.5.0 Green Bloom: fixed PackageKit errors and added GNOME Software, "
    "Synaptic and Apper; new original startup and shutdown sounds; Store Extensions "
    "and Community tabs plus Wine version installer; Windows Compatibility Layer "
    "(sabyWine based on Wine 11.0 with Microsoft DirectX-Headers and DXC, GE-Proton "
    "and Proton with umu-launcher, experimental LiberNT NT mode); Super Smash Flash 2 "
    "installable from Store Games (Windows AIR via Wine 11 or Linux build); 32/64-bit "
    "Windows EXE hotfixes; VMware display autofit fix; standalone sabyOS Settings app; "
    "Firefox Private Window shortcut; Shift+wheel side scrolling; green S + Tux "
    "neofetch logo; KDE Plasma and LXDE login screen session selection fixed; and all "
    "1.4.0 hotfixes."
)


def included(rel):
    rel = rel.replace(os.sep, "/")
    if rel in EXCLUDE_EXACT:
        return False
    if any(rel.startswith(p) for p in EXCLUDE_PREFIXES):
        return False
    if any(part in EXCLUDE_PARTS for part in rel.split("/")):
        return False
    if rel.endswith(".pyc"):
        return False
    return True


def collect():
    paths = []
    for base, dirs, files in os.walk(OVERLAY):
        dirs[:] = sorted(d for d in dirs if d not in EXCLUDE_PARTS)
        for name in sorted(files):
            full = os.path.join(base, name)
            if os.path.islink(full) or not os.path.isfile(full):
                continue
            rel = os.path.relpath(full, OVERLAY).replace(os.sep, "/")
            if included(rel):
                paths.append(rel)
    return paths


def sha256_file(path):
    digest = hashlib.sha256()
    with open(path, "rb") as fh:
        for chunk in iter(lambda: fh.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def build_channel(channel, notes):
    out_dir = os.path.join(UPDATES, channel)
    files_dir = os.path.join(out_dir, "files")
    manifest_path = os.path.join(out_dir, "manifest.json")
    version = "1.5.0"
    codename = "Green Bloom"
    released = "2026-12-20"
    if os.path.isfile(manifest_path):
        try:
            old = json.load(open(manifest_path, encoding="utf-8"))
            version = old.get("version", version)
            codename = old.get("codename", codename)
            released = old.get("released", released)
        except Exception:
            pass
    if os.path.isdir(files_dir):
        shutil.rmtree(files_dir)
    os.makedirs(files_dir, exist_ok=True)
    entries = []
    for rel in collect():
        src = os.path.join(OVERLAY, rel)
        dst = os.path.join(files_dir, rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copyfile(src, dst)
        os.chmod(dst, 0o755 if os.access(src, os.X_OK) else 0o644)
        mode = "0755" if os.access(src, os.X_OK) else "0644"
        entries.append({
            "path": rel,
            "url": "files/" + rel,
            "sha256": sha256_file(dst),
            "mode": mode,
        })
    manifest = {
        "version": version,
        "channel": channel,
        "codename": codename,
        "released": released,
        "notes": notes,
        "files": entries,
    }
    with open(manifest_path, "w", encoding="utf-8") as fh:
        json.dump(manifest, fh, indent=2)
        fh.write("\n")
    return len(entries)


def main():
    notes = NOTES
    if "--notes-file" in sys.argv:
        idx = sys.argv.index("--notes-file")
        if idx + 1 < len(sys.argv):
            notes = open(sys.argv[idx + 1], encoding="utf-8").read().strip()
    for channel in ("stable", "beta"):
        count = build_channel(channel, notes)
        print("%s: %d files" % (channel, count))


if __name__ == "__main__":
    main()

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
    "sabyOS 1.6.0 Green Bloom: new Recovery boot menu (live ISO GRUB/ISOLINUX "
    "and installed GRUB entry) that starts with sabyos.recovery=1 and opens "
    "the new sabyOS Storage Space app to expand or retract ext2/3/4 partitions; "
    "Super Smash Flash 2 moved to the sabyOS Community repo (GitHub release "
    "ssf2-1.4.0.1, Store Community tab); smaller ISO (removed AppStream icon "
    "cache, Breeze_Snow icon theme, caches, logs and temp files); version text "
    "and feeds updated to 1.6.0; boot fix (same-day ISO update): the first "
    "1.6.0 ISO showed a black screen with only a cursor (folders had mode 700 "
    "and no setuid bits; build-iso.sh now runs tools/fix-permissions.sh), SDDM "
    "preselects the desktop from the boot entry (full session path), Storage "
    "Space reads the disk list and the free space for Expand on Debian 12 "
    "(lsblk without the PARTN column, disk size from sysfs instead of the "
    "missing sfdisk lastlba field), and low-RAM boot no longer leaves "
    "root-owned KDE config files in the "
    "user's home folder; hotfix 2 (update 1.6.0.1): sabyOS Store app details "
    "page with longer descriptions, screenshots from screenshots.debian.net, "
    "Flathub and community screenshots, and Open and Uninstall buttons for "
    "installed apps; the Installed tab lists installed Debian packages, "
    "extensions and community apps and Search finds every curated app; the "
    "SDDM lock screen desktop menu now works on SDDM 0.19 so LXDE can be "
    "chosen; and includes all 1.5.1 and earlier features."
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
    version = "1.6.0.1"
    codename = "Green Bloom"
    released = "2026-12-21"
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

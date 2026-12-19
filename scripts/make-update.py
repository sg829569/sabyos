#!/usr/bin/python3
"""Build a sabyOS hotfix manifest for the stable or beta channel.

Usage:
    script/make-update.py --channel beta VERSION "Release notes" overlay/path [...]

Examples:
    # Test hotfix on beta first:
    python3 scripts/make-update.py --channel beta 1.1.1-beta1 \\
        "Fix notes" overlay/usr/local/bin/sabyos-store

    # After beta testing, publish the same hotfix to stable:
    python3 scripts/make-update.py --channel stable 1.1.1 \\
        "Fix notes" overlay/usr/local/bin/sabyos-store

Each file path must start with "overlay/". The file is copied to
updates/<channel>/files/<system path>, and updates/<channel>/manifest.json is
rewritten with the new version, notes, sizes and SHA-256 checksums. Files
already listed in that channel's manifest stay listed, so an update only
downloads the files that changed.
"""
import datetime
import hashlib
import json
import os
import shutil
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CHANNELS = ("stable", "beta")
CODENAME = "Green Bloom"


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as fh:
        for chunk in iter(lambda: fh.read(1024 * 256), b""):
            h.update(chunk)
    return h.hexdigest()


def main():
    args = sys.argv[1:]
    channel = "stable"
    if "--channel" in args:
        idx = args.index("--channel")
        if idx + 1 >= len(args):
            print("--channel needs stable or beta", file=sys.stderr)
            return 1
        channel = args[idx + 1].strip().lower()
        del args[idx:idx + 2]
    if channel not in CHANNELS:
        print("Unknown channel: %s (use stable or beta)" % channel, file=sys.stderr)
        return 1
    if len(args) < 3:
        print(__doc__)
        return 1
    version, notes = args[0], args[1]
    new_files = args[2:]
    channel_dir = os.path.join(ROOT, "updates", channel)
    manifest_path = os.path.join(channel_dir, "manifest.json")
    keep = {}
    if os.path.isfile(manifest_path):
        try:
            with open(manifest_path, encoding="utf-8") as fh:
                old = json.load(fh)
            keep = {e["path"]: e for e in old.get("files", [])}
        except (OSError, ValueError, KeyError):
            keep = {}
    for src in new_files:
        src = os.path.relpath(os.path.abspath(src), ROOT)
        if not src.startswith("overlay/"):
            print("Skip (not in overlay/): %s" % src, file=sys.stderr)
            return 1
        system_path = src[len("overlay/"):]
        full = os.path.join(ROOT, src)
        if not os.path.isfile(full):
            print("File not found: %s" % src, file=sys.stderr)
            return 1
        dest = os.path.join(channel_dir, "files", system_path)
        os.makedirs(os.path.dirname(dest), exist_ok=True)
        shutil.copy2(full, dest)
        mode = oct(os.stat(full).st_mode & 0o777)[2:].zfill(4)
        keep[system_path] = {
            "path": system_path,
            "url": "files/" + system_path,
            "sha256": sha256(dest),
            "mode": mode,
        }
    manifest = {
        "version": version,
        "channel": channel,
        "codename": CODENAME,
        "released": datetime.date.today().isoformat(),
        "notes": notes,
        "files": [keep[k] for k in sorted(keep)],
    }
    os.makedirs(channel_dir, exist_ok=True)
    with open(manifest_path, "w", encoding="utf-8") as fh:
        json.dump(manifest, fh, indent=2)
        fh.write("\n")
    print("Wrote %s (channel %s, version %s, %d files)" % (
        manifest_path, channel, version, len(manifest["files"])))
    print("Next: commit and push the updates/%s folder." % channel)
    return 0


if __name__ == "__main__":
    sys.exit(main())

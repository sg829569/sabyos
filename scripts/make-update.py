#!/usr/bin/python3
"""Build a sabyOS hotfix in updates/stable/ from changed overlay files.

Usage:
    script/make-update.py VERSION "Release notes" overlay/usr/local/bin/foo [...]

Each file path must start with "overlay/". The file is copied to
updates/stable/files/<system path>, and updates/stable/manifest.json is
rewritten with the new version, notes, sizes and SHA-256 checksums.
"""
import hashlib
import json
import os
import shutil
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STABLE = os.path.join(ROOT, "updates", "stable")
MANIFEST = os.path.join(STABLE, "manifest.json")


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as fh:
        for chunk in iter(lambda: fh.read(1024 * 256), b""):
            h.update(chunk)
    return h.hexdigest()


def main():
    if len(sys.argv) < 4:
        print(__doc__)
        return 1
    version, notes = sys.argv[1], sys.argv[2]
    new_files = sys.argv[3:]
    manifest = {"version": version, "codename": "Green Bloom", "files": []}
    if os.path.isfile(MANIFEST):
        with open(MANIFEST, encoding="utf-8") as fh:
            old = json.load(fh)
        manifest["codename"] = old.get("codename", manifest["codename"])
        keep = {e["path"]: e for e in old.get("files", [])}
    else:
        keep = {}
    for src in new_files:
        src = src.rstrip("/")
        if not src.startswith("overlay/"):
            print(f"Skip (not in overlay/): {src}", file=sys.stderr)
            return 1
        system_path = src[len("overlay/"):]
        if not os.path.isfile(src):
            print(f"File not found: {src}", file=sys.stderr)
            return 1
        dest = os.path.join(STABLE, "files", system_path)
        os.makedirs(os.path.dirname(dest), exist_ok=True)
        shutil.copy2(src, dest)
        mode = oct(os.stat(src).st_mode & 0o777)[2:].zfill(4)
        keep[system_path] = {
            "path": system_path,
            "url": "files/" + system_path,
            "sha256": sha256(dest),
            "mode": mode,
        }
    manifest["released"] = __import__("datetime").date.today().isoformat()
    manifest["notes"] = notes
    manifest["files"] = [keep[k] for k in sorted(keep)]
    os.makedirs(STABLE, exist_ok=True)
    with open(MANIFEST, "w", encoding="utf-8") as fh:
        json.dump(manifest, fh, indent=2)
        fh.write("\n")
    print(f"Wrote {MANIFEST} (version {version}, {len(manifest['files'])} files)")
    return 0


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
"""Verify that the stable and beta update feeds are complete and correct.

Checks that every manifest file exists, matches its SHA-256, has the same
content as the overlay source, and that no extra files sit in files/.
Run: python3 tools/verify-update-feed.py
"""
import hashlib
import json
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def sha256_file(path):
    digest = hashlib.sha256()
    with open(path, "rb") as fh:
        for chunk in iter(lambda: fh.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def main():
    bad = 0
    for channel in ("stable", "beta"):
        manifest = os.path.join(ROOT, "updates", channel, "manifest.json")
        if not os.path.isfile(manifest):
            print("Missing %s" % manifest)
            bad = 1
            continue
        try:
            with open(manifest, encoding="utf-8") as fh:
                data = json.load(fh)
        except ValueError as exc:
            print("Bad JSON in %s: %s" % (manifest, exc))
            bad = 1
            continue
        files = {}
        for entry in data.get("files", []):
            if isinstance(entry, dict) and entry.get("path"):
                files[entry["path"]] = entry
        files_dir = os.path.join(ROOT, "updates", channel, "files")
        for rel, entry in files.items():
            if rel.startswith("/") or ".." in rel.split("/"):
                print("Bad path in %s manifest: %s" % (channel, rel))
                bad = 1
                continue
            fp = os.path.join(files_dir, rel)
            overlay_fp = os.path.join(ROOT, "overlay", rel)
            if not os.path.isfile(fp):
                print("Missing %s feed file: %s" % (channel, rel))
                bad = 1
                continue
            digest = sha256_file(fp)
            if digest != entry.get("sha256"):
                print("Hash mismatch: %s/%s" % (channel, rel))
                bad = 1
            if not os.path.isfile(overlay_fp):
                print("Feed file has no overlay source: %s/%s" % (channel, rel))
                bad = 1
            elif sha256_file(overlay_fp) != digest:
                print("Overlay differs from feed: %s/%s" % (channel, rel))
                bad = 1
        for base, _dirs, names in os.walk(files_dir):
            for name in names:
                rel = os.path.relpath(os.path.join(base, name), files_dir).replace(os.sep, "/")
                if rel not in files:
                    print("Extra %s feed file not in manifest: %s" % (channel, rel))
                    bad = 1
        print("%s: %d files checked" % (channel, len(files)))
    return bad


if __name__ == "__main__":
    sys.exit(main())

# sabyOS update feed

`sabyOS Update` on every installed system reads:

    https://raw.githubusercontent.com/sg829569/sabyos/main/updates/stable/manifest.json

The manifest is a small JSON file:

```json
{
  "version": "1.0.1",
  "codename": "Green Bloom",
  "released": "2026-12-20",
  "notes": "Fixes and small improvements.",
  "files": [
    {
      "path": "usr/local/bin/sabyos-update",
      "url": "files/usr/local/bin/sabyos-update",
      "sha256": "<sha256 of the file>",
      "mode": "0755"
    }
  ]
}
```

- `version` is compared with `SABYOS_VERSION` in `/etc/sabyos-release`. Only a
  higher version is offered to users.
- Each entry in `files` is installed over `/` after its SHA-256 checksum is
  checked. `path` is the path on the sabyOS system (no leading slash).
- `url` is relative to the `updates/stable/` folder or a full `https://` URL.
- `mode` is optional; default is `0644`, or the old file mode when the file
  already exists.
- The system packages (Debian apt) are updated separately by
  `sabyos-update --full` or from the sabyOS Update app.

## Publish a hotfix (no new USB flash needed)

1. Change the file in the project (for example `overlay/usr/local/bin/foo`).
2. From the project root run:

       python3 scripts/make-update.py 1.0.1 "Short notes for users" overlay/usr/local/bin/foo

   The script copies the file to `updates/stable/files/...` and rewrites
   `updates/stable/manifest.json` with the new version and checksum.
3. Commit and push the `updates/` folder to GitHub `main`.
4. On any installed sabyOS, open **sabyOS Update** (or run
   `sabyos-update --check` / `sabyos-update --apply`). A daily timer also
   checks for updates in the background.

Users keep their files, apps and settings. Only the changed files are
downloaded.

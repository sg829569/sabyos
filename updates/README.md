# sabyOS update feed

sabyOS has two update channels. Both use the same small update engine,
`sabyos-update`, and the sabyOS Update app.

| Channel | Feed URL | Who uses it |
| --- | --- | --- |
| `stable` | `updates/stable/manifest.json` | Normal users. Tested releases only. This is the default. |
| `beta` | `updates/beta/manifest.json` | Hotfixes and test updates. They go here first. |

Installed systems read these files from the public GitHub repository:

    https://raw.githubusercontent.com/sg829569/sabyos/main/updates/stable/manifest.json
    https://raw.githubusercontent.com/sg829569/sabyos/main/updates/beta/manifest.json

## Manifest format

```json
{
  "version": "1.1.1-beta1",
  "channel": "beta",
  "codename": "Green Bloom",
  "released": "2026-12-20",
  "notes": "Fixes and small improvements.",
  "files": [
    {
      "path": "usr/local/bin/sabyos-store",
      "url": "files/usr/local/bin/sabyos-store",
      "sha256": "<sha256 of the file>",
      "mode": "0755"
    }
  ]
}
```

- `version` is compared with `SABYOS_VERSION` in `/etc/sabyos-release`. A
  normal release is newer only when its version is higher. A beta such as
  `1.1.1-beta1` is newer than `1.1.0` but older than `1.1.1`.
- Each entry in `files` is installed over `/` after its SHA-256 checksum is
  checked. `path` is the path on the sabyOS system (no leading slash).
- `url` is relative to the channel folder or a full `https://` URL.
- `mode` is optional; default is `0644`, or the old file mode when the file
  already exists.
- Debian system packages are updated separately with `sabyos-update --full`
  or the button in the Update app.

## Channels and rollback

- The default channel is `stable`. Change it in the sabyOS Update app or in a
  terminal:

      sudo sabyos-update --channel beta
      sudo sabyos-update --channel stable

- Check, install and roll back:

      sabyos-update --check
      sudo sabyos-update --apply
      sabyos-update --history
      sudo sabyos-update --uninstall-last
      sudo sabyos-update --rollback
      sudo sabyos-update --rollback 1.1.0
      sudo sabyos-update --delete-backups

- Before an update changes any file, `sabyos-update` downloads and checks all
  files first. Then it saves the old files and `/etc/sabyos-release` in
  `/var/lib/sabyos-updates/backups/<snapshot>/` and writes
  `/var/lib/sabyos-updates/history.json`.
- `--uninstall-last` uninstalls the last update. `--rollback` with no version
  does the same. `--rollback 1.1.0` undoes all updates back to `1.1.0`.
  Uninstall puts back the old files and the old version number, removes
  files that the update added and the old version does not need, and removes
  empty folders that the update created. If an update fails halfway, the old
  files are put back at once and the version number is not changed.
- Important files are never removed or changed by an update or uninstall:
  `/home`, `/root`, `/boot`, `/etc/passwd`, `/etc/shadow`, `/etc/group`,
  `/etc/gshadow`, `/etc/sudoers`, `/etc/sudoers.d`, `/etc/fstab`,
  `/etc/hostname`, `/etc/hosts`, `/etc/machine-id`,
  `/etc/NetworkManager/system-connections`, `/etc/ssh`, `/etc/ssl/private`,
  `/var/lib/sabyos-updates` and `/etc/sabyos/installed`. A manifest that
  lists one of these paths is refused. Saved settings
  (`/etc/sabyos/update.conf`, `/etc/sabyos/sudo-password`) stay when an
  update added them.
- Uninstall does not remove your personal files, apps or settings. Reboot
  after an update or uninstall to make every change active.
- The Update app shows an **Uninstall last update** button for the same
  action and keeps one snapshot per update until you delete old versions.
- `--delete-backups` deletes all saved old versions and clears the rollback
  history. This frees disk space. The installed system, apps and personal
  files are not removed. The Update app has a **Delete old versions** button
  for the same action and shows how much space old versions use.

## Install now, hotfix later: the update workflow

1. Users install the current ISO (for example sabyOS 1.1.0). It contains the
   updater, both channels and rollback.
2. Fix a file in the project (for example `overlay/usr/local/bin/sabyos-store`).
   Test it on your own system or in a VM.
3. Publish the hotfix to **beta** first:

       python3 scripts/make-update.py --channel beta 1.1.1-beta1 \
           "Short notes for testers" overlay/usr/local/bin/sabyos-store
       git add updates/beta
       git commit -m "Beta hotfix 1.1.1-beta1"
       git push

4. On a beta system, open **sabyOS Update**, choose **Beta**, save the
   channel and click **Install update**. In a terminal:

       sudo sabyos-update --channel beta
       sabyos-update --check
       sudo sabyos-update --apply

   Users on stable do not get this beta build.

5. When beta testing is good, publish the same files to **stable** with the
   normal version number:

       python3 scripts/make-update.py --channel stable 1.1.1 \
           "Short notes for all users" overlay/usr/local/bin/sabyos-store
       git add updates/stable
       git commit -m "Release 1.1.1"
       git push

6. Stable systems see the update on their next check (the background timer
   checks daily, or click **Check for updates**). They can roll back to
   `1.1.0` at any time from the Update app or with
   `sudo sabyos-update --rollback 1.1.0`.

`sabyos-update --apply --channel beta` can also be used for a one-off beta
check without saving the channel. The date and version in the examples are
just examples; use the next version number for each release.

## Files in this folder

- `updates/stable/` - stable manifest and changed files.
- `updates/beta/` - beta manifest and changed files.
- `scripts/make-update.py` - creates or updates a channel manifest.

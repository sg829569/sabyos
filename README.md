# sabyOS private overrides

This private repository is the control page for sabyOS 1.0.0 "Green Bloom".
You can add or edit files in `overrides/` from the GitHub web editor, and a GitHub Action validates and packs them.

## How overrides work

Put a file in `overrides/` with the same path it has on the sabyOS system.

Examples:

- `overrides/etc/skel/.config/kdeglobals` replaces `/etc/skel/.config/kdeglobals`
- `overrides/usr/share/sabyos/welcome.html` replaces the welcome page
- `overrides/home/user/Desktop/hello.txt` adds a file to the live user's desktop

Do not use a leading slash or `..` in override paths. `README.md` and dotfiles are ignored by the apply script.

## Apply overrides to a rootfs or ISO build

```bash
./scripts/apply-overrides.sh /path/to/rootfs
```

This copies everything from `overrides/` into the rootfs. Rebuild the ISO after that with `sabyOS/build-iso.sh`.

## Other files

- `.github/workflows/validate-overrides.yml` checks paths, then uploads `sabyos-overrides.tar.gz` as a workflow artifact
- `scripts/apply-overrides.sh` copies overrides into a rootfs

## Notes

- Keep the repository private. Do not add passwords, tokens or private keys.
- Large binary files can be added through the GitHub web uploader.

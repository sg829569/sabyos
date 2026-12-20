# Building sabyOS 1.1.0 from source

The ISO is built on Debian 12 (bookworm) amd64 as root. The root filesystem
is made with `debootstrap`, the `overlay/` tree is copied into it, then the
rootfs is packed to squashfs (XZ) and assembled into a hybrid BIOS/UEFI ISO.
The ISO must stay below 1,000,000,000 bytes to fit on a 1 GB USB drive.

## 1. Base system

```bash
debootstrap --arch=amd64 --include=systemd,systemd-sysv,locales,tzdata,ca-certificates \
    bookworm /path/to/chroot http://deb.debian.org/debian
```

Add `contrib non-free non-free-firmware` to the apt sources (needed for
firmware and some packages). Add the i386 architecture and the WineHQ
repository for the latest Wine 11 (64-bit support; see the Wine note below):

```bash
dpkg --add-architecture i386
mkdir -pm755 /etc/apt/keyrings
wget -O /etc/apt/keyrings/winehq-archive.key https://dl.winehq.org/wine-builds/winehq.key
echo "deb [signed-by=/etc/apt/keyrings/winehq-archive.key] https://dl.winehq.org/wine-builds/debian/ bookworm main" \
    > /etc/apt/sources.list.d/winehq.list
```

Then install the sabyOS package set inside the chroot:

```bash
apt-get update
apt-get install -y --no-install-recommends \
  kde-plasma-desktop plasma-workspace plasma-discover plasma-discover-backend-flatpak \
  kwin-x11 kwin-decoration-oxygen systemsettings dolphin konsole kdialog \
  kio-extras kio-admin gvfs-backends fonts-ubuntu papirus-icon-theme \
  calamares calamares-settings-debian locales libc-l10n squashfs-tools rsync \
  live-boot live-config live-config-systemd live-tools live-task-localisation \
  grub-common grub-pc-bin grub-efi-amd64-bin grub2-common \
  efibootmgr dosfstools mtools os-prober ntfs-3g \
  xserver-xorg-core xserver-xorg-video-* xserver-xorg-video-vmware xinit x11-xserver-utils \
  open-vm-tools open-vm-tools-desktop \
  sddm sddm-theme-debian-breeze \
  plymouth plymouth-themes \
  mesa-utils libgl1-mesa-dri libglx-mesa0 libegl-mesa0 libgbm1 libvulkan1 \
  mesa-vulkan-drivers mesa-va-drivers firmware-linux firmware-linux-nonfree \
  firmware-amd-graphics firmware-iwlwifi firmware-realtek \
  firmware-brcm80211 firmware-sof-signed firmware-intel-sound \
  alsa-utils usbutils libnotify-bin xdg-utils ffmpeg \
  python3-pyqt5 python3-psutil \
  winehq-stable wine-stable wine-stable-amd64 wine-stable-i386 \
  flatpak zram-tools curl
```

Notes:

- **Wine 11**: `winehq-stable` installs Wine 11.0.0.0 to `/opt/wine-stable`.
  The `wine-stable` wrapper package provides `/usr/bin/wine*`. Bookworm's
  WineHQ packages are not WoW64, so the 64-bit loader needs the 32-bit
  DLLs and unix modules from `wine-stable-i386` to run 32-bit helpers and
  programs. To fit under 1 GB, `python3 tools/trim-wine32.py /path/to/chroot`
  keeps a compact basic 32-bit runtime (about 90 files, 180 MB) from
  `i386-windows`: the core Windows programs and services, command tools,
  MSI installer, MSVC runtimes, MSXML, common controls v6, VBScript/JScript
  and mscoree. It removes about 470 MB (old D3DX9 copies, mshtml, winedbg
  and other rare files). In `i386-unix` it keeps the core modules, `wine`
  and `wine-preloader` and removes static `.a` files and optional plugins
  that need GStreamer, ALSA, PulseAudio, Wayland or camera libraries. Then
  purge `wine-stable-i386` and the extra i386 library packages; keep
  `libc6:i386 libgcc-s1:i386 libcrypt1:i386 gcc-12-base:i386`, the existing
  i386 libraries, and add `libx11-6:i386 libxext6:i386 libudev1:i386` plus
  `libfreetype6:i386 libfontconfig1:i386` and the X11 extension libraries
  (`libxrender1:i386 libxrandr2:i386 libxfixes3:i386 libxi6:i386
  libxcursor1:i386 libxinerama1:i386 libxcomposite1:i386`). Restore
  `/opt/wine-stable/bin`, `/opt/wine-stable/share`, the kept 32-bit DLLs
  and the `/usr/bin/wine*` symlinks, and mark `wine-stable-amd64` and the
  kept i386 packages as manual (`apt-mark manual`). This gives Wine 11 for
  64-bit Windows programs and basic 32-bit Windows programs and installers.
  .NET apps and 32-bit Direct3D apps may still not run.
  Purge Debian's old `wine`, `wine64`, `libwine` and `winetricks` packages.
  Download the latest `winetricks` script from
  <https://raw.githubusercontent.com/Winetricks/winetricks/master/src/winetricks>
  and install it as `/usr/local/bin/winetricks`.
- **yt-dlp**: unpack the latest `yt-dlp` wheel into `/opt/sabyos/yt-dlp` and
  put the wrapper at `/usr/local/bin/yt-dlp` (provided in `overlay/`).
- **Firefox Developer Edition** is not in Debian. Download the Linux x64
  tarball from Mozilla and unpack it to `/opt/firefox-developer-edition`.
  The overlay adds the launcher, icon and default preferences. Purge
  `firefox-esr` if it was installed by the desktop task.
- The config in `overlay/etc/xdg/mimeapps.list` and
  `overlay/usr/share/applications/` registers `.exe`, `.msi`, `.bat`, `.cmd`,
  `.deb`, `.AppImage` and the `sabyos://` URI handler.
- **VMware support**: `open-vm-tools` and `open-vm-tools-desktop` add the
  VMware guest service, clipboard, drag and drop and screen resize.
  `xserver-xorg-video-vmware` adds the X11 display driver. The Debian 12
  kernel already contains `vmwgfx` (3D display) and `vmxnet3` (network).
- Add the Flathub remote as a system remote:
  `flatpak remote-add --if-not-exists --system flathub /usr/share/sabyos/flathub.flatpakrepo`
- Remove packages and files that are not needed so the ISO stays under 1 GB:
  purge `kate gwenview okular kate5-data libgs10 fonts-noto-core
  poppler-data`, then remove `/usr/share/man`, `/usr/share/doc`,
  `/usr/share/info`, `/usr/share/gtk-doc`, `/usr/share/icons/Papirus`
  (keep `Papirus-Dark`), `/usr/share/icons/Adwaita`,
  `/usr/share/icons/breeze-dark`, non-English `/usr/share/locale/*` folders,
  `/usr/share/poppler`,   apt caches, apt lists, logs, `/boot/initrd.img-*`
  (after copying it to the ISO), `/tmp/*`, `/debootstrap` and `/workspace`.
  Keep `/var/cache/debconf` (run `perl /usr/share/debconf/fix_db.pl` if it
  is empty). `live-config` needs the debconf templates to create the live
  user; without them the live login fails.
  Delete unused Wine development archives:
  `find /opt/wine-stable/lib/wine -name '*.a' -delete` (about 120 MB, not
  used at runtime).

## 2. Apply the overlay and theme

```bash
# Build the classic green wallpaper files (needs python3-pil and Pillow).
python3 tools/make-wallpaper.py
cp -a overlay/. /path/to/chroot/
chmod +x /path/to/chroot/usr/local/bin/sabyos-* \
         /path/to/chroot/usr/local/bin/yt-dlp \
         /path/to/chroot/usr/local/bin/winetricks \
         /path/to/chroot/usr/share/sabyos/gaming-setup.sh
```

`tools/make-wallpaper.py` reads `artwork/wallpaper.jpg` and writes the
1920x1080 and 3840x2160 wallpapers, the Plasma previews, the login background,
the Calamares welcome and slide pictures and the GRUB background.
`tools/make-xbox-installer.py` builds the Xbox 360 style Calamares orb,
welcome, slide pictures and the sabyOS Installer icons. Run it before copying
the overlay.

Run `tools/theme-setup.sh` inside the chroot. It builds the
`saby-dark-green` Plasma style, recolors Papirus folders green, brands
Calamares, generates en_US.UTF-8 and sets the Plymouth theme.

```bash
cp tools/theme-setup.sh /path/to/chroot/usr/local/bin/sabyos-theme-setup
chroot /path/to/chroot /usr/local/bin/sabyos-theme-setup
```

`overlay/lib/live/config/0085-sddm` stops `live-config` from adding an
autologin entry, so the live ISO shows the sabyOS SDDM lock/login screen
(live password `poyo_tesing404`, shown on the lock screen) instead of signing
in automatically. The password hash is in
`overlay/lib/live/config/0030-user-setup`. The installer does not copy the
live account to disk: the Users page asks the user for their own password.

Calamares needs `locales` and `/usr/sbin/locale-gen`, `/etc/locale.gen` to
finish an install. The unpackfs step also needs `unsquashfs`
(`squashfs-tools`) and `rsync`; without them the install stops with
"Failed to find unsquashfs" or "rsync failed with error code 127". Keep
`/var/cache/debconf` in the installed system. The welcome check in
`overlay/etc/calamares/modules/welcome.conf` allows 0.5 GB RAM and 8 GB disk.
`overlay/etc/calamares/modules/packages.conf` lists only live packages that
are installed. `sabyos-components` checks the target dpkg status before it
purges anything.

Keep `/lib` as a symlink to `usr/lib` in a merged-/usr rootfs. If you unpack
`rsync` (or another `.deb`) with `dpkg -x` after the rootfs is built,
`/lib/systemd/system/rsync.service` can turn `/lib` into a real folder. Then
`/sbin/init -> /lib/systemd/systemd` fails at boot with `run-init: can't
execute '/sbin/init'`. Move the unit to `/usr/lib/systemd/system/` and run
`ln -s usr/lib /path/to/chroot/lib` again.

The installed system needs `grub-pc-bin` (BIOS) and `grub-efi-amd64-bin`
(UEFI), plus an empty `/boot/grub` folder before `update-grub` runs. The
overlay adds `/boot/grub/.keep` and a fixed
`overlay/usr/sbin/bootloader-config`: it creates `/boot/grub` and skips the
`apt-get install grub-pc` download when `grub-pc-bin` and `grub-install` are
already in the target (offline install).

Calamares runs `initramfscfg` and `initramfs` before `bootloader-config`,
`grubcfg` and `bootloader` (see `overlay/etc/calamares/settings.conf`). If
`update-grub` runs before the initramfs exists, `grub.cfg` has no `initrd`
line and the installed system stops at boot with
`VFS: Unable to mount root fs on unknown-block(0,0)`.

`sabyos-components` writes a clean installed `/etc/motd` (no live password)
and sets `/var/lib/sddm/state.conf` to the new user name so the login screen
shows it. The sabyOS SDDM theme in
`overlay/usr/share/sddm/themes/sabyos/Main.qml` also has an editable user
name field, so another user can still sign in.

Enable the sabyOS services inside the chroot:

```bash
systemctl enable sabyos-lowram.service sabyos-windows-drive.service \
                 sabyos-audio-init.service sabyos-pnp.service \
                 sabyos-pnp-online.service zramswap.service \
                 open-vm-tools.service
systemctl enable --now sabyos-update-check.timer   # in a booted system
```

Also set `/etc/initramfs-tools/initramfs.conf` to `COMPRESS=gzip` and run
`update-initramfs -u -k $(uname -r)` inside the chroot. The gzip initrd boots
on more machines than the default XZ initrd. The Plymouth theme in
`overlay/usr/share/plymouth/themes/sabyos/` is copied into the initrd, so run
`update-initramfs` again after changing it.

**Permissions:** before packing, run `sudo tools/fix-permissions.sh
/path/to/chroot`. It makes folders 755, restores the setuid root bit (4755)
on `sudo`, `pkexec`, `su`, `passwd`, `mount`, `fusermount3` and the other
helpers, and makes `sudoers`/polkit files 440. Without this, `sudo` fails with
"must be owned by uid 0 and have the setuid bit set" and Calamares cannot
start.

## 3. Stage the ISO files

Copy `iso/` to a staging folder, then add the kernel, initrd and UEFI image
from the rootfs:

```bash
cp -a iso/. /path/to/stage/
cp /path/to/chroot/boot/vmlinuz-* /path/to/stage/live/vmlinuz
cp /path/to/chroot/boot/initrd.img-* /path/to/stage/live/initrd.img
```

The UEFI boot image (`boot/grub/efi.img`, 8 MB FAT image containing
`EFI/BOOT/BOOTX64.EFI`) is built with `grub-mkimage` using the `linux`
module. `iso/EFI/BOOT/grub.cfg` chains to `/boot/grub/grub.cfg`.
`boot/grub/grub.cfg` and `isolinux/isolinux.cfg` have the "Low RAM mode",
"Safe graphics" and "Boot from local drive" entries. Both menus wait 3
seconds.

## 4. Build the ISO

```bash
./build-iso.sh /path/to/chroot /path/to/stage sabyOS-1.1.0-amd64.iso
ls -l sabyOS-1.1.0-amd64.iso   # must be < 1,000,000,000 bytes
```

The script packs the rootfs to `live/filesystem.squashfs` with XZ compression
and calls `xorriso` to make a hybrid ISO that boots on BIOS (ISOLINUX) and
UEFI (GRUB). The result is about 900 MB and fits on a 1 GB USB drive.

Write it to a USB stick with `dd if=sabyOS-1.1.0-amd64.iso of=/dev/sdX
bs=4M status=progress oflag=sync` (replace `/dev/sdX` with your USB device).

## 5. Publish a hotfix (no USB flash)

See [updates/README.md](updates/README.md). In short: test on beta first,
then promote to stable.

```bash
# 1. Test hotfix on beta
python3 scripts/make-update.py --channel beta 1.1.1-beta1 \
    "Fix notes for testers" overlay/usr/local/bin/some-file
git add updates/beta && git commit -m "Beta hotfix 1.1.1-beta1" && git push

# 2. After testing, publish to stable
python3 scripts/make-update.py --channel stable 1.1.1 \
    "Fix notes for all users" overlay/usr/local/bin/some-file
git add updates/stable && git commit -m "Release 1.1.1" && git push
```

Installed systems pick it up from the sabyOS Update app or
`sabyos-update --apply`. Users can roll back with `sabyos-update --rollback`
or `sabyos-update --rollback 1.1.0`.

## 6. Overrides folder

`overrides/` is kept for quick changes from the GitHub web editor. Each file
under `overrides/` is copied to the same path on the system by
`scripts/apply-overrides.sh /path/to/chroot`, then rebuild the ISO. The
workflow `.github/workflows/validate-overrides.yml` checks paths on push.

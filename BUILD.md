# Building sabyOS 1.6.0 from source

The ISO is built on Debian 12 (bookworm) amd64 as root. The root filesystem
is made with `debootstrap`, the `overlay/` tree is copied into it, then the
rootfs is packed to squashfs (gzip, level 9) and assembled into a hybrid BIOS/UEFI ISO.
The ISO must stay below 1,500,000,000 bytes to fit on a 1.5 GB USB drive.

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
  python3-filelock unzip \
  lxde-core lxpanel pcmanfm lxsession openbox lxde-common lxde-icon-theme \
  lxterminal lxrandr lxsession-logout lxmenu-data suckless-tools \
  winehq-stable wine-stable wine-stable-amd64 wine-stable-i386 \
  flatpak zram-tools curl wget systemd-timesyncd
```

Notes:

- **Kernel**: the ISO ships the newest Debian 12 backports kernel,
  `linux-image-6.12.95+deb12-amd64` and `linux-image-amd64`
  (6.12.95-1~bpo12+1) from `bookworm-backports`. Remove the old
  `linux-image-6.1.0-59-amd64` package and `/lib/modules/6.1.0-59-amd64`,
  run `depmod -a 6.12.95+deb12-amd64`, then run
  `update-initramfs -c -k 6.12.95+deb12-amd64` inside the chroot. Point
  `/vmlinuz` to `boot/vmlinuz-6.12.95+deb12-amd64`, remove the dangling
  `/vmlinuz.old` symlink and remove the left-over
  `/usr/share/bug/linux-image-6.1.0-59-amd64` folder. The 6.12 kernel tree
  already has `drm_display_helper`, `cec` and `rc-core`, so no overlay kernel
  modules are needed.
- **wget**: `wget` is in the package list. `sabyos-check-deps` requires it
  and searches `/usr/sbin` and `/sbin` too (disk tools), and the
  `sabyos-components` job checks `/usr/bin/wget`. Installed systems from
  older ISOs get `wget` from apt in the background (`sabyos-installed-fix`).
- **Installer preflight**: the `sabyos-preflight` Calamares job runs before
  `partition` in `etc/calamares/settings.conf`. It blocks "Erase disk" and
  "Replace a partition" when a disk has Windows on it and checks the live
  system (dpkg, apt, tools, kernel modules, initramfs hooks, live image)
  before any disk change.

- **Wine 11**: `winehq-stable` installs Wine 11.0.0.0 to `/opt/wine-stable`.
  Wine 12 (unstable) is not in the ISO because of the 1.5 GB size limit. The
  overlay adds `/usr/local/bin/sabyos-wine12-install`, which downloads the
  pinned Wine 12.0-rc2 amd64-wow64 community build (about 100 MB) from
  `Kron4ek/Wine-Builds`, checks its SHA-256, unpacks it to `/opt/wine-devel`
  and selects it. The installer and sabyOS Store call this script on demand;
  it needs Internet and an installed disk. Wine 11 stays as a fallback.
  The `wine-stable` wrapper package provides `/usr/bin/wine*`. Bookworm's
  WineHQ packages are not WoW64, so the 64-bit loader needs the 32-bit
  DLLs and unix modules from `wine-stable-i386` to run 32-bit helpers and
  programs. To keep the ISO small, `tools/trim-wine32 /path/to/chroot`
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
  and install it as `/usr/local/bin/winetricks`. The overlay also contains
  the small local package `usr/share/sabyos/packages/sabyos-wine-compat_1.5.0_all.deb`;
  it provides `wine`, `wine32` and `wine64`, so sabyOS Store installs
  Winetricks and PlayOnLinux without apt pulling Debian Wine 8 and an i386
  stack.
- **Wine 12 unpacking**: `/usr/local/bin/sabyos-wine12-install` extracts the
  `.tar.xz` archive with Python's built-in `lzma` and `tarfile` modules and
  restores the executable bits itself. Do not add a dependency on the `xz`
  command line tool, because the minimal Debian image does not always have
  it. The Wine 12 amd64-wow64 build has no `i386-unix` folder; the wine
  runner treats it as a combined 64/32-bit runtime with the shared `~/.wine`
  profile and `syswow64` DLLs.
- **DXVK 32-bit DLLs**: `overlay/usr/share/sabyos/dxvk/x32/` holds the
  DXVK 3.2.1 x86 DLLs (about 24 MB). The 64-bit DLLs stay at the root of
  `overlay/usr/share/sabyos/dxvk/`. The Compatibility Layer copies x64 DLLs
  to `system32` and x32 DLLs to `syswow64`; a Wine 11 `win32` prefix copies
  the x32 DLLs to `system32`.
- **yt-dlp**: unpack the latest `yt-dlp` wheel into `/opt/sabyos/yt-dlp` and
  put the wrapper at `/usr/local/bin/yt-dlp` (provided in `overlay/`). The
  overlay adds `opt/sabyos/yt-dlp/yt_dlp_ejs/` (yt-dlp-ejs 0.9.0, the
  JavaScript scripts for YouTube) and `usr/local/lib/sabyos/qjs` (QuickJS-ng
  0.19.0, 2.8 MB static binary, sha256
  `a3ccc5e977de30b9441a9100fa07479f2e307330d9df6cd62dec0ea7e14393cb`). The
  wrapper adds `--js-runtimes quickjs:<path>`. `sabyos-ytdlp-update` keeps a
  user-local copy of the official yt-dlp release file (with yt-dlp-ejs
  inside) in `~/.local/share/sabyos/yt-dlp` up to date; the wrapper uses it
  when it exists.
- **Firefox Developer Edition** is not in Debian. Download the Linux x64
  tarball from Mozilla and unpack it to `/opt/firefox-developer-edition`.
  The overlay adds the launcher, icon, speed preferences (`sabyos.cfg` with
  `lockPref`/`defaultPref` and `distribution/policies.json`: 4 content
  processes, Fission, VA-API video decode, bigger caches, Back/Forward
  cache, no telemetry) and the live-only disk-cache lock. Purge
  `firefox-esr` if it was installed by the desktop task.
- **Browser alternative**: after unpacking Firefox, run
  `update-alternatives --install /usr/bin/x-www-browser x-www-browser
  /opt/firefox-developer-edition/firefox 200` and the same for
  `gnome-www-browser`. `sabyos-installed-fix` also does this on installed
  systems.
- **LXDE (Low-end gaming)**: `lxde-core` and its components are in the live
  image. `suckless-tools` provides `slock` for Super+L in LXDE; keep
  `/usr/bin/slock` setuid root. The installer lets the user keep KDE Plasma,
  LXDE, or both, and removes the desktop packages that are not selected.
  The overlay adds `sabyos-lxde-tune` and `sabyos-lxde-desktop`; on 5 GB RAM
  or less they skip the PCManFM desktop process, turn off Openbox iconify
  animation, thumbnails, panel background image and screen blanking, and
  use swappiness 30 when the disk swap file is active. The initrd must be
  rebuilt after changing `/etc/sabyos` or the overlay.
- The config in `overlay/etc/xdg/mimeapps.list` and
  `overlay/usr/share/applications/` registers `.exe`, `.msi`, `.bat`, `.cmd`,
  `.deb`, `.AppImage` and the `sabyos://` URI handler.
- **VMware support**: `open-vm-tools` and `open-vm-tools-desktop` add the
  VMware guest service, clipboard, drag and drop and screen resize.
  `xserver-xorg-video-vmware` adds the X11 display driver. The Debian 12
  kernel already contains `vmwgfx` (3D display) and `vmxnet3` (network).
- Add the Flathub remote as a system remote:
  `flatpak remote-add --if-not-exists --system flathub /usr/share/sabyos/flathub.flatpakrepo`
- Remove packages and files that are not needed so the ISO stays small:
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
# Build the classic green wallpaper files.
tools/make-wallpaper
cp -a overlay/. /path/to/chroot/
chmod +x /path/to/chroot/usr/local/bin/sabyos-* \
         /path/to/chroot/usr/local/bin/yt-dlp \
         /path/to/chroot/usr/local/bin/winetricks \
         /path/to/chroot/usr/share/sabyos/gaming-setup.sh
```

`tools/make-wallpaper` reads `artwork/wallpaper.jpg` and writes the
1920x1080 and 3840x2160 wallpapers, the Plasma previews, the login background,
the Calamares welcome and slide pictures and the GRUB background.
`tools/make-xbox-installer` builds the Xbox 360 style Calamares orb,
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
                 sabyos-clock.service \
                 sabyos-update-check-boot.service open-vm-tools.service
systemctl enable --now sabyos-update-check.timer   # in a booted system
```
The overlay also adds `sabyos-update-autocheck`, `sabyos-update-notify`,
the login autostart entry `etc/xdg/autostart/sabyos-update-login.desktop`,
the desktop version badge `sabyos-desktop-version`, and
`etc/sabyos/update.conf` with both automatic checks enabled.
The boot unit and login entry check for updates on installed systems; the
live USB skips the check. The settings are in **sabyOS Settings > Updates
and notifications** and **Desktop version**. The Store helper and the
Wine 12 installer are in `overlay/usr/local/bin/`; the local Wine provider
package is under `overlay/usr/share/sabyos/packages/`.

Also set `/etc/initramfs-tools/initramfs.conf` to `COMPRESS=gzip` and run
`update-initramfs -u -k $(uname -r)` inside the chroot. The gzip initrd boots
on more machines than the default XZ initrd. The Plymouth theme in
`overlay/usr/share/plymouth/themes/sabyos/` is copied into the initrd, so run
`update-initramfs` again after changing it.

**Hotfix 20 packages in the rootfs:** install `debootstrap` and `testdisk` in the
chroot before packing, so Debian 13 tools (`sabyos-debian13 create`) and
partition/file recovery (`testdisk`, `photorec` in sabyOS Recovery) work
offline from the live USB:

```bash
chroot /path/to/chroot /bin/sh -c \
  'apt-get update && apt-get install -y --no-install-recommends debootstrap testdisk && apt-get clean && rm -rf /var/lib/apt/lists/*'
```

Hotfix 20 also adds these overlay files: `usr/local/bin/sabyos-theme` (custom
themes: new, export, import, import-url, install, remove), `usr/local/bin/sabyos-recovery`
(partition-table backup/restore, Windows boot repair, sabyOS GRUB repair,
TestDisk/PhotoRec), `usr/local/bin/sabyos-media` (picture, music and video
viewer) with `usr/share/applications/sabyos-media.desktop` and hicolor icons,
`usr/local/bin/sabyos-live-persist` (live USB persistence), `usr/local/bin/sabyos-debian13`
(separate Debian 13 chroot in `/opt/sabyos-debian13`), the updated Store with
the Customization tab, `usr/share/sabyos/themes` support in `sabyos_theme.py`,
and the new singing-dot startup/shutdown sounds. The live boot entries
"keep changes on USB" use `persistence persistence-label=persistence`.

**Hotfix 21 (1.6.0.20) files for a rebuild:** copy these overlay files into
`work/rootfs`: `etc/sabyos-release`,
`usr/share/sabyos/release-notes-1.6.0.txt`,
`etc/systemd/system/sabyos-pnp.service`,
`etc/systemd/system/sabyos-pnp-online.service`,
`usr/local/bin/sabyos-pnp-session`, `usr/local/bin/sabyos-recovery`,
`usr/local/bin/sabyos-chromebook` (mode 755) and
`usr/share/applications/sabyos-chromebook.desktop`. Copy
`iso/boot/grub/grub.cfg`, `iso/isolinux/isolinux.cfg` and
`iso/boot/grub/theme/sabyos/theme.txt` into `work/stage`. The two Recovery
entries pass `sabyos.pnp=0`; `sabyos-pnp.service` has no
`Before=display-manager.service` and has no start order against SDDM
(`After=local-fs.target systemd-udev-trigger.service` only).

**Hotfix 22 (1.6.0.21) files for a rebuild:** install `systemd-timesyncd`
in the chroot (the old ISO had no NTP client) and copy these overlay files
into `work/rootfs`: `etc/sabyos-release`,
`usr/share/sabyos/release-notes-1.6.0.txt`,
`etc/systemd/system/sabyos-clock.service`,
`etc/systemd/system/multi-user.target.wants/sabyos-clock.service` (symlink),
`usr/local/bin/sabyos-clock` (mode 755), `usr/local/bin/sabyos-lowram`,
`usr/local/bin/sabyos-store-helper`, `usr/local/bin/sabyos-store`,
`usr/local/bin/sabyos-update` and `usr/local/bin/sabyos-installed-fix`. Run
`systemctl enable sabyos-clock.service` in the chroot; no live boot menu
change is needed. The clock service syncs the time from an HTTPS server
(`sabyos-clock fix`), keeps the RTC in UTC and turns on
`systemd-timesyncd`; it has no start order against SDDM. The Store helper
and `sabyos-update --full` sync the clock on a Release-file date error and
repeat `apt-get update` with `-o Acquire::Check-Date=false` as a last
fallback.

**Hotfix 23 (1.6.0.22) files for a rebuild:** install `libzbar0` in the
chroot (`apt-get install -y --no-install-recommends libzbar0`; it pulls
`libv4l-0` and `libv4lconvert0`). Copy the overlay as before (`etc`, `usr`,
`boot`, `opt`, `lib`). New files: `usr/lib/python3/dist-packages/sabyos_netqr.py`,
`usr/local/bin/sabyos-wifi-qr`, `usr/local/bin/sabyos-kwallet`,
`etc/xdg/kwalletrc`, `usr/share/applications/sabyos-wifi-qr.desktop`, the
rebuilt `usr/local/bin/sabyos-settings`, and the updated
`sabyos-network-setup`, `sabyos-store`, `sabyos-store-helper`,
`sabyos-installed-fix`, `sabyos-sudo-password`, `sabyos-hostname-hosts` and
`sabyos-hostname-hosts.service` (no `RemainAfterExit=yes`), plus the changed
`etc/sabyos-release` and release notes. Run `/usr/local/bin/sabyos-kwallet
off` in the chroot to move the wallet service files aside (`*.sabyos-off`),
write `/etc/xdg/kwalletrc` and `/var/lib/sabyos/kwallet-off`. Check that
`/usr/bin/kwalletd5.sabyos-off` exists and `sabyos-kwallet status` prints
`off`.

**Hotfix 24 (1.6.0.23) files for a rebuild:** no new packages and no live
boot menu change. Copy the overlay as before; the changed files are
`usr/lib/python3/dist-packages/sabyos_netqr.py` (new `CameraStream`: one
ffmpeg process, 800 x 600 `rgb24` frames from `/dev/video*` at 12 fps;
`scan_camera_frame` reads the stream), `usr/local/bin/sabyos-wifi-qr` (the
camera loop uses `CameraStream`, color preview, `sudo -v` then `sudo -n`)
and `usr/local/bin/sabyos-network-setup` (`connect`: writes the password
into a saved profile for the SSID with
`802-11-wireless-security.key-mgmt=wpa-psk`, `psk-flags=0`, `psk` and runs
`nmcli connection up uuid ...`; fallbacks delete and recreate the profile),
plus `etc/sabyos-release` and the release notes. No rebuild of
`sabyos-settings` is needed.

**Hotfix 25 (1.6.0.24) files for a rebuild:** no new packages and no live
boot menu change. Copy the overlay as before (it now also has
`etc/NetworkManager/conf.d/sabyos-wifi-powersave.conf`). The changed files
are `usr/local/bin/sabyos-network-setup` (`connect`: delete old profiles for
the SSID, one clean `nmcli --wait 60 device wifi connect ...`, one
compatibility retry with `--wait 35` for real MAC when random MAC is on
and/or WPA3 SAE for a WPA3-only scan; real error messages; report file
`~/sabyos-wifi-report.txt` with password hidden; `wifi-report` command),
`usr/local/bin/sabyos-wifi-qr` (connect timeout 180000 ms and the report
path in the error dialog), `etc/sabyos-release` and the release notes. No
rebuild of `sabyos-settings` is needed.

**Hotfix 26 (1.6.0.25) files for a rebuild:** install two new packages in
the chroot: `p7zip-full` and `unrar-free` (Debian 12 main; about 1.5 MB of
packages, about 6 MB installed), and check that `7z` runs. Copy the overlay
as before (it now also has `etc/xdg/breezerc` and
`etc/skel/.config/breezerc`). The changed files are
`usr/local/bin/sabyos-network-setup` (saved profile is kept and updated;
password saved with `psk-flags 0`; connect with an empty password uses the
saved password; `need_password`; DHCP retry with `ipv4.dhcp-client-id none`,
real MAC, `sae`; `finalize_wifi_profile`; `saved`/`has_password` in `scan`;
device state and saved profiles in the report),
`usr/local/bin/sabyos-sudo-password` (state file `/etc/sabyos/sudo-password`,
live rules moved to `.sabyos-off` on `on`, `enforce` mode),
`usr/local/bin/sabyos-installed-fix` (`ensure_sudo_mode`,
`ensure_archives` for `p7zip-full unrar-free`, one-time font marker
`/var/lib/sabyos/fonts-ubuntu-v1`), `usr/local/bin/sabyos-lowram`
(one-time stamps `sabyos-lowram.stamp` and
`/var/lib/sabyos/lowram-system.stamp`, `breezerc`, `GLTextureFilter=1`,
`AnimationDurationFactor=0`, Avahi/CUPS browsing masks),
`usr/local/bin/sabyos-check-deps` (requires `7z`),
`usr/local/bin/sabyos-wifi-qr` (connect timeout 300000 ms),
`usr/local/bin/sabyos-settings` (rebuilt: `[saved]` in the Wi-Fi list,
empty password connects with a saved profile, sudo failure dialog),
`etc/xdg/breezerc`, `etc/skel/.config/breezerc`, `etc/sabyos-release` and
the release notes. No live boot menu change.

**Hotfix 27 (1.6.0.26) files for a rebuild:** install two new packages in
the chroot: `fprintd` and `libpam-fprintd` (Debian 12 main; `libfprint-2-2`
comes as a dependency; about 0.5 MB of packages, about 3 MB installed).
Check that `/usr/bin/fprintd-enroll` and
`/lib/x86_64-linux-gnu/security/pam_fprintd.so` exist. Copy the overlay as
before (it now also has `etc/modprobe.d/sabyos-rtw88.conf`,
`etc/modules-load.d/sabyos-touchpad.conf`,
`etc/X11/xorg.conf.d/50-sabyos-touchpad.conf`,
`usr/local/bin/sabyos-touchpad` and
`usr/local/bin/sabyos-fingerprint`). The changed files are
`usr/local/bin/sabyos-network-setup` (rtw88 power fix section in the Wi-Fi
report, restart hint for DHCP errors when the fix is not active),
`usr/local/bin/sabyos-installed-fix` (`ensure_hardware_configs` writes the
missing rtw88 modprobe, touchpad modules-load and xorg files;
`ensure_fingerprint_support` installs `fprintd libpam-fprintd` in the
background at boot with the `fprint-install-tried` daily marker),
`usr/local/bin/sabyos-check-deps` (requires `sabyos-touchpad` and
`sabyos-fingerprint`), `usr/local/bin/sabyos-settings` (rebuilt: Touchpad
card on the Mouse page, new Fingerprint page with reader status, Add
fingerprint, Remove selected / Remove all, fingerprint sign-in switch and
Install fingerprint support), `etc/sabyos-release` and the release notes.
No live boot menu change and no change to `/etc/pam.d/*` in the image:
the fingerprint PAM blocks are written only by `sabyos-fingerprint login on`
(when a fingerprint is saved) and removed by `login off`. `pinctrl-amd` is
built in (`CONFIG_PINCTRL_AMD=y`); `i2c-hid-acpi`, `hid-multitouch`,
`psmouse` and `elan_i2c` are already in the kernel package.

**Hotfix 28 (1.6.0.27) files for a rebuild:** no new packages and no live
boot menu change. Copy the overlay as before. The changed files are
`usr/local/bin/sabyos-network-setup` (static IP fallback when DHCP times
out: ARP gateway search in common home-router subnets, free address
choice, static profile save, restore to DHCP on failure, new `static-ip
SSID [GATEWAY]` command, "Static IP fallback (Hotfix 28)" report section),
`etc/sabyos-release` and the release notes. `sabyos-settings` is not
changed. `sabyos-network-setup` uses only the Python 3 standard library
(`socket`, `ipaddress`) and `nmcli`; the static IP test reads
`/proc/net/arp` and sends small UDP packets to make the kernel send ARP
requests.

**Hotfix 29 (1.6.0.28) files for a rebuild:** no new packages and no live
boot menu change. Copy the overlay as before. The changed files are
`usr/local/bin/sabyos-network-setup` (Internet test after connect, IPv4-only
and public-DNS repair when the test fails, static IP fallback with IPv6 off
and an Internet check, new `fix-internet [SSID]` command, "Internet test
(Hotfix 29)" report section), `etc/sabyos-release` and the release notes.
`sabyos-settings` is not changed. The helper still uses only the Python 3
standard library (`socket`, `threading`, `ipaddress`, `json`) and `nmcli`.

**Hotfix 30 (1.6.0.29) files for a rebuild:** no new packages and no live
boot menu change. Copy the overlay as before. New file
`usr/lib/x86_64-linux-gnu/qt5/plugins/org.kde.kdecoration2/breezedecoration.so`
(276,744 bytes, sha256
`69ce700116163562eae4d33a474e4361ed8495bf59335022c7877ba4c294812a`,
mode 0644) gives windows square corners. It is patched from the Debian 12
`kwin-style-breeze` 5.27.5-2 plugin (original sha256
`faa2dd2abc85b8ad5d80f1d44e8fb227d8e36fe6c47b488836e6ceaefb5b59a5`)
with `tools/patch-breeze-corners` (two `addsd %xmm0,%xmm0` instructions
at 0x18fd4 and 0x1c379 become `pxor %xmm0,%xmm0`). Changed files:
`usr/local/bin/sabyos-lowram` (stamp `lowram-1.6.0.29`, background package
timers masked on all low-RAM machines, Plasma env file
`~/.config/plasma-workspace/env/sabyos-lowram.sh` with `MALLOC_ARENA_MAX=2`,
`RoundedCorners=false`), `usr/local/bin/sabyos-fingerprint` (USB fingerprint
scan, `usb_readers` in `status`, USB hardware in the enroll error, apt
timeouts, starts `fprintd.service` after install),
`usr/local/bin/sabyos-installed-fix` (fprintd install retries at the next
boot, 10 minutes apart, apt timeouts, starts `fprintd.service`),
`usr/local/bin/sabyos-settings` (Fingerprint page shows USB hardware and its
USB ID), `etc/xdg/breezerc` and `etc/skel/.config/breezerc`
(`RoundedCorners=false`), `etc/sabyos-release` and the release notes. The
helpers use only the Python 3 standard library.

**Hotfix 31 (1.6.0.30) files for a rebuild:** no new packages in the ISO and
no live boot menu change. Copy the overlay as before. New files:
`usr/local/bin/sabyos-gpu-fix` (mode 0755; Python 3 standard library only;
`status`, `fix` and `--auto`), `etc/systemd/system/sabyos-gpu-fix.service`
(oneshot, `After=network-online.target NetworkManager.service`,
`ConditionPathExists=!/var/lib/sabyos/gpu-vulkan-ok`, `TimeoutStartSec=1500`)
and the symlink `etc/systemd/system/multi-user.target.wants/sabyos-gpu-fix.service
-> /etc/systemd/system/sabyos-gpu-fix.service`. The helper checks the AMD
GPU (`/sys/class/drm/card*/device/vendor` 0x1002, driver `amdgpu`), and
`mesa-vulkan-drivers` (and `:i386`) versions with `dpkg-query`. When Mesa is
older than 25.0 and Steam is present, it writes
`/etc/apt/sources.list.d/sabyos-bookworm-backports.list`
(`deb http://deb.debian.org/debian bookworm-backports main contrib non-free
non-free-firmware`), enables i386 with `dpkg --add-architecture i386`,
runs `apt-get update` and `apt-get -y --no-install-recommends -t
bookworm-backports install mesa-vulkan-drivers mesa-vulkan-drivers:i386`
(apt pulls `libdrm2`/`libdrm-amdgpu1` 2.4.123 from backports because Mesa
25.0.7 needs libdrm >= 2.4.121; the ISO has 2.4.114). If the i386 install
fails it retries with `mesa-vulkan-drivers` only. Success writes
`/var/lib/sabyos/gpu-vulkan-ok`; the log is `/var/log/sabyos-gpu-fix.log`.
With `nomodeset` in `/proc/cmdline` on an installed system (when
`/boot/grub/grub.cfg` exists), it removes `nomodeset` from
`/etc/default/grub` (and `/etc/default/grub.d/*.cfg`) and runs
`update-grub`. Changed files: `usr/local/bin/sabyos-installed-fix`
(`ensure_gpu_vulkan_fix` creates the wants symlink, runs `systemctl
daemon-reload` and starts `sabyos-gpu-fix.service` without blocking when the
gpu-vulkan-ok marker is absent and an AMD GPU is present),
`usr/local/bin/sabyos-check-deps` (requires `sabyos-gpu-fix`),
`etc/systemd/system-preset/90-sabyos-vmware.preset` (enables
`sabyos-gpu-fix.service`), `etc/sabyos-release` and the release notes. The
ISO still ships Mesa 22.3.6 (the Mesa 25.0.7 debs are 11.4 MB + 11.6 MB and
do not fit the ISO free space); the installed system downloads them from
`deb.debian.org` after the update. The update feed carries the helper and
unit file; `sabyos-update` runs `sabyos-installed-fix` after applying an
update, which enables and starts the service.

**Hotfix 32 (1.6.0.31) files for a rebuild:** the ISO adds the packages
`cabextract` and `xz-utils` (winetricks needs cabextract; both are small).
Copy the overlay as before. New files: `usr/local/bin/sabyos-wine-dotnet`
(mode 0755; Python 3 standard library only; `status`, `fix`, `--auto`),
`usr/local/bin/sabyos-wine-dlls` (mode 0755; bash wrapper for the bundled
winetricks), `usr/local/bin/sabyos-pnp-wait` (mode 0755; sh),
`etc/systemd/system/sabyos-wine-dotnet.service` (oneshot,
`ConditionKernelCommandLine=!boot=live`, `After=network-online.target
local-fs.target`, `TimeoutStartSec=1500`) and the symlink
`etc/systemd/system/multi-user.target.wants/sabyos-wine-dotnet.service ->
/etc/systemd/system/sabyos-wine-dotnet.service`. Changed files:
`etc/systemd/system/sabyos-pnp.service` and `sabyos-pnp-online.service`
(`ConditionKernelCommandLine=boot=live`,
`ExecStartPre=/usr/local/bin/sabyos-pnp-wait`, `TimeoutStartSec=960`),
`etc/systemd/system-preset/90-sabyos-vmware.preset` (enables
`sabyos-wine-dotnet.service`), `etc/xdg/lxsession/LXDE/autostart` (no
`sabyos-compositor` line), `etc/xdg/autostart/sabyos-update-login.desktop`
(`OnlyShowIn=KDE;`), `usr/local/bin/sabyos-lxde-desktop` (8 GB limit),
`usr/local/bin/sabyos-lxde-tune` (stops an old xcompmgr on low RAM),
`usr/local/bin/sabyos-lowram` (stamp `lowram-1.6.0.31`, masks
`sabyos-update-check.timer`, `sabyos-update-check.service` and
`sabyos-update-check-boot.service` on 8 GB and less with per-boot
`/run/systemd/system/<unit>.d/50-sabyos-lowram.conf` drop-ins
(`ConditionPathExists=!/run/sabyos-lowram`), then
`systemctl daemon-reload`),
`usr/local/bin/sabyos-swap` (`LOW_RAM_KB = 8388608`),
`usr/local/bin/sabyos-installed-fix` (removes the compositor line from user
LXDE autostart files, `ensure_low_ram_swap` 8 GB limit, `ensure_archives`
adds `cabextract`/`xz-utils`, new `ensure_wine_dotnet` creates the wants
symlink and starts the service), `usr/local/bin/sabyos-win-runner` (installs
Wine Mono from the cached MSI, hides only the Gecko prompt when the MSI
exists, new error hints), `usr/local/bin/sabyos-check-deps` (`cabextract`,
new helpers), `usr/local/bin/sabyos-settings` (8 GB swap text),
`etc/sabyos-release` and the release notes. The ISO still has no room for
the Wine Mono MSIs (85 MB per version); installed systems download them
from dl.winehq.org into `/var/lib/sabyos/wine-mono/`.

**Hotfix 38 (1.6.0.37) files for a rebuild:** no new packages in the ISO and
no live boot menu change. Copy the overlay as before. New files:
`usr/local/bin/sabyos-hdmi` (mode 0755; Python 3 standard library only;
`status`, `detect`, `drivers`, `fix`, `--auto`), `usr/local/bin/sabyos-display-hotplug`
(mode 0755; Python 3 standard library only; daemon and `--once`; xrandr
hotplug for LXDE), `etc/xdg/autostart/sabyos-display-hotplug.desktop` (mode
0644; `OnlyShowIn=LXDE;`), `etc/systemd/system/sabyos-hdmi-fix.service`
(oneshot, `ExecStart=/usr/local/bin/sabyos-hdmi --auto`,
`ConditionKernelCommandLine=!boot=live`, `TimeoutStartSec=1500`),
`etc/systemd/journald.conf.d/50-sabyos-lowram.conf` (mode 0644;
`RuntimeMaxUse=16M`, `SystemMaxUse=64M`) and the symlink
`etc/systemd/system/multi-user.target.wants/sabyos-hdmi-fix.service
-> /etc/systemd/system/sabyos-hdmi-fix.service`. Changed files:
`etc/xdg/lxsession/LXDE/autostart` (new `@/usr/local/bin/sabyos-display-hotplug`
line), `etc/systemd/system-preset/90-sabyos-vmware.preset` (enables
`sabyos-hdmi-fix.service`), `usr/local/bin/sabyos-installed-fix` (new
`ensure_hdmi_fix` chmods the helpers, adds the wants symlink, LXDE
autostart line and autostart entry, then starts the service; new
`ensure_wifi_stable_mac` runs `sabyos-network-setup random-mac migrate`),
`usr/local/bin/sabyos-check-deps` (requires `sabyos-hdmi` and
`sabyos-display-hotplug`), `usr/local/bin/sabyos-network-setup` (private
stable MAC setting `wifi.cloned-mac-address=stable`, `mac_random_mode`,
`migrate_stable_mac`, `random-mac migrate`, status adds `mode`),
`usr/local/bin/sabyos-lowram` (`lowram-1.6.0.37`; stops `cups.service`
when no printer is set up, restarts `systemd-journald`, `vm.dirty_bytes`
67108864, `vm.dirty_background_bytes` 16777216, `vm.min_free_kbytes`
16384), `usr/local/bin/sabyos-win-runner` (`MALLOC_ARENA_MAX=2`),
`usr/local/bin/sabyos-settings` (rebuilt 375,656 B from
`src/settings/sabyos-settings.cpp`: "Use a private MAC address for Wi-Fi",
stable-per-network texts), `etc/sabyos-release` and the release notes. The
update feed gains 5 files (637: the service symlink is not in the feed).
The ISO carries the two new helpers, the autostart entry, the service and
the journald drop-in.

**Hotfix 72 (1.6.0.71) files for a rebuild:** no new files (726 files in the
update feed). Changed files: `usr/local/bin/sabyos-installed-fix` (195,302 B:
embedded helper rebuilt 55,512 B, max GLIBC 2.34, from
`src/installed-fix-helper/installed-fix-helper.cpp`: new `vdf-set FILE VALUE
BLOCKKEY... VALUEKEY` command edits VDF files and keeps one backup as
`FILE.sabyos-backup`; `ensure_dexlauncher_wrapper` also wraps RiceLauncher
(`ricelauncher`, `ricelauncher-*`, `ricelauncher.*`, `rice-launcher*`,
`ricemod-launcher*`, 4 folders deep) and replaces the wrapper when a new ELF
is downloaded over it; new `ensure_steam_desktop_optimize` adds
`-cef-disable-gpu` to `Exec=` in `usr/share/applications/steam.desktop`; new
`ensure_steam_optimize` sets `GPUAccelWebViewsV3=0` in every Steam
`registry.vdf` and `LibraryLowPerfMode`, `LibraryLowBandwidthMode`,
`LibraryDisableCommunityContent` to 1 in every
`userdata/*/config/localconfig.vdf`, only when Steam is not running, once per
user via `~/.config/sabyos/steam-optimize-v1`),
`usr/local/bin/sabyos-support` (rebuilt 433,032 B, version 1.6.0.71),
`usr/local/bin/sabyos-steam-free` (rebuilt 314,208 B, version 1.6.0.71),
`usr/local/bin/sabyos-dexlauncher` (2,623 B, version 1.6.0.71),
`usr/local/bin/sabyos-bluetooth` and `usr/local/bin/sabyos-app-manager`
(version 1.6.0.71), `usr/local/bin/sabyos-steam-install` (4,616 B, Steam
optimization note), `usr/local/bin/sabyos-gaming-optimize` (5,885 B, Steam
optimization note), `etc/sabyos-release` (1.6.0.71),
`usr/share/sabyos/release-notes-1.6.0.txt`, `tools/release-feed-notes.txt`,
`tools/release-feed-released.txt` (2027-01-02), README.md and BUILD.md. Feeds
rebuilt stable/beta 1.6.0.71 with 726 files; verify-update-feed passes. The ISO
is not rebuilt.

**Hotfix 71 (1.6.0.70) files for a rebuild:** no new files (726 files in the
update feed). Changed files: `usr/local/bin/sabyos-theme` (rebuilt 559,976 B
from `src/theme/sabyos-theme.cpp`: `applySystemFiles` and `systemApply` have
`touchUsers`; `ensure` passes `false` and keeps existing `/home` user configs,
`system-apply` still updates all users), `usr/local/bin/sabyos-update`
(rebuilt 379,752 B from `src/update/sabyos-update.cpp`: `ensureBootServiceEnabled`
links `sabyos-update-boot.service`, `sabyos-audio-init.service` and
`sabyos-audio-save.service`), `usr/local/bin/sabyos-support` (rebuilt 433,032 B
from `src/support/sabyos-support.cpp`: version 1.6.0.70, async upload with
`QProcess` for Send report, `DontUseNativeDialog` save dialog),
`usr/local/bin/sabyos-media` (rebuilt 244,576 B), `usr/local/bin/sabyos-report`
(rebuilt 588,640 B), `usr/local/bin/sabyos-screenshot` (rebuilt 265,056 B),
`usr/local/bin/sabyos-store` (rebuilt 748,424 B), `usr/local/bin/sabyos-wifi-qr`
(rebuilt 416,632 B), `usr/local/bin/sabyos-recovery` (rebuilt 351,072 B) -
these six apps use `QFileDialog::DontUseNativeDialog`;
`usr/local/bin/sabyos-steam-free` (rebuilt 314,208 B, version 1.6.0.70),
`usr/local/bin/sabyos-funkstrap-bridge` (rebuilt 285,544 B from
`src/funkstrap/sabyos-funkstrap-bridge.cpp`: `soberData` falls back to
`~/.local/share/Froststrap/Versions/Sober/data/sober`),
`usr/local/bin/sabyos-funkstrap-ask` and `usr/local/bin/sabyos-funkstrap`
(rebuilt 150,368 B and 195,424 B, no source change),
`usr/local/bin/sabyos-roblox-sober` (rebuilt 207,712 B from
`src/roblox-sober/sabyos-roblox-sober.cpp`: `launch` installs Sober with
`pkexec` and `sabyos-store-helper flatpak org.vinegarhq.Sober` when missing),
`usr/local/bin/sabyos-funkstrap-setup` (19,662 B: new `install-sober`
subcommand, `clear_identity_files` also clears the Froststrap Sober data),
`usr/local/bin/sabyos-funkstrap-launch` (2,144 B: install Sober with
administrator rights when missing), `usr/local/bin/sabyos-installed-fix`
(183,943 B, embedded helper rebuilt 51,416 B: locked portal prefs in
`policy-extension`, `firefox-prefs` sets both portal prefs to 0,
`ensure_hostname_units` links `sabyos-audio-init.service` and
`sabyos-audio-save.service`, `ensure_funkstrap_bridge` starts `install-sober`,
`ensure_plasma_session` uses the `plasma-extra-v3` marker,
`ensure_firefox_speed_prefs` writes `lockPref` for the portal prefs),
`src/installed-fix-helper/installed-fix-helper.cpp`,
`usr/local/bin/sabyos-plasma-fix` (23,272 B: adds `xdg-desktop-portal`,
`bubblewrap` and `plasma-integration`), `usr/local/bin/sabyos-store-helper`
(45,430 B: runs `sabyos-funkstrap-setup install-sober` in the background after
`funkstrap-linux`, adds the portal packages to `desktop-plasma`),
`usr/local/bin/sabyos-dexlauncher`, `usr/local/bin/sabyos-bluetooth` and
`usr/local/bin/sabyos-app-manager` (version 1.6.0.70),
`etc/firefox/policies/policies.json` and
`opt/firefox-developer-edition/distribution/policies.json` (portal prefs
`locked`), `opt/firefox-developer-edition/sabyos.cfg` and `firefox/sabyos.cfg`
(`lockPref` portal prefs), `usr/share/sabyos/community-index.json` (Funkstrap
for Linux installs Sober automatically), `etc/systemd/system-preset/90-sabyos-vmware.preset`
(`enable sabyos-audio-save.service`), `etc/sabyos-release` (1.6.0.70),
`usr/share/sabyos/release-notes-1.6.0.txt`, `tools/release-feed-notes.txt`,
`tools/release-feed-released.txt` (2027-01-02), README.md and BUILD.md. Feeds
rebuilt stable/beta 1.6.0.70 with 726 files; verify-update-feed passes. The ISO
is not rebuilt.

**Hotfix 70 (1.6.0.69) files for a rebuild:** 6 new files (726 files in the
update feed). New files: `usr/local/lib/sabyos-dexlauncher-shim.so` (0755,
26,984 B, C LD_PRELOAD shim built from `src/dexlauncher/sabyos-dexlauncher-shim.c`
and `src/dexlauncher/build.sh`; max GLIBC symbol 2.34), `usr/local/bin/sabyos-dexlauncher`
(0755, 2,623 B, starts DexLauncher with the shim), `usr/share/applications/sabyos-dexlauncher.desktop`,
`usr/local/bin/sabyos-audio-save` (0755, 2,091 B, ALSA state and user volume
save at shutdown), `etc/systemd/system/sabyos-audio-save.service` (enabled
link in `multi-user.target.wants`), `etc/xdg/plasma-workspace/shutdown/sabyos-audio-save.sh`
(0755, Plasma logout save). Changed files: `usr/local/bin/sabyos-lockdown-dexpatch`
(rebuilt 1,227,952 B from `src/lockdown/sabyos-lockdown-dexpatch.cpp`: Steam
Linux Runtime detection, Proton version pick, `runinprefix` through
`_v2-entry-point`, status JSON `proton`/`runtime`/`container`),
`usr/local/bin/sabyos-lockdown-ue4ss` (rebuilt 1,322,128 B from
`src/lockdown/sabyos-lockdown-ue4ss.cpp`: keep foreign/newer UE4SS,
`--ensure-override`, override for every prefix when UE4SS files exist,
running-game guard, status `foreign`), `usr/local/bin/sabyos-lockdown-fix`
(rebuilt 1,240,144 B, no source change), `usr/local/bin/sabyos-lockdown-watch`
(calls `sabyos-lockdown-ue4ss --ensure-override` at login and when Steam
starts; helper paths can be set with `SABYOS_LOCKDOWN_FIX` and
`SABYOS_LOCKDOWN_UE4SS` for tests), `usr/local/bin/sabyos-steam-free`
(rebuilt 314,208 B from `src/steam-free/steam-free.cpp`: version 1.6.0.69,
LOCKDOWN `WINEDLLOVERRIDES=dwmapi=n,b`, runs `sabyos-lockdown-ue4ss
--ensure-override` before launch), `usr/local/bin/sabyos-installed-fix`
(172,094 B: `ensure_dexlauncher_wrapper`), `usr/local/bin/sabyos-audio-user`
(11,693 B: saved-sink restore, self-healing watcher, save on TERM/HUP,
unchanged-file skip), `usr/local/bin/sabyos-audio-init` (2,326 B: stores
first-boot state), `usr/local/bin/sabyos-support` (rebuilt 420,744 B,
version 1.6.0.69), `usr/local/bin/sabyos-bluetooth` and
`usr/local/bin/sabyos-app-manager` (version 1.6.0.69), `etc/sabyos-release`
(1.6.0.69), `usr/share/sabyos/release-notes-1.6.0.txt`,
`tools/release-feed-notes.txt`, `tools/release-feed-released.txt`
(2027-01-02), README.md and BUILD.md. Feeds rebuilt stable/beta 1.6.0.69
with 726 files; verify-update-feed passes. The ISO is not rebuilt.

**Hotfix 69 (1.6.0.68) files for a rebuild:** 8 new files (720 files in the
update feed). New files: `usr/local/bin/sabyos-crash-guard` (0755, 9,376 B,
POSIX shell: boot guard, crash records in
`/var/lib/sabyos/crashes/` and Safe Mode), `usr/local/bin/sabyos-safe-mode-check`
(0755, 441 B, starts the Safe Mode notice in LXDE),
`usr/local/bin/sabyos-app-updates` (0755, 2,578 B, checks Debian and Flatpak
updates), `usr/local/bin/sabyos-app-manager` (0755, 17,929 B, installed apps
list and uninstall), `usr/local/bin/sabyos-support` (0755, 420,744 B, built
from `src/support/sabyos-support.cpp` and `src/support/build.sh`: Support app,
bundle preview, Save/Copy/Send, envs.sh upload and GitHub issue, Safe Mode
notice; max GLIBC symbol 2.35), `usr/share/applications/sabyos-support.desktop`,
`etc/systemd/system/sabyos-crash-guard.service` (enabled link in
`multi-user.target.wants`), `etc/xdg/autostart/sabyos-safe-mode.desktop`.
Changed files: `usr/local/bin/sabyos-store` (rebuilt 748,424 B from
`src/store/sabyos-store.cpp` and `src/store/store-data.h`: Updates tab,
Update/Update all, `sabyos-app-updates` checker), `usr/local/bin/sabyos-store-helper`
(`upgrade apt|flatpak|all`), `usr/local/bin/sabyos-settings` (rebuilt
498,840 B from `src/settings/sabyos-settings.cpp`: Bluetooth status and
install texts, 30 s timeout, Windows 11 style Installed apps page),
`usr/local/bin/sabyos-bluetooth` (BlueZ core first, optional pairing window,
unmask/reset/start service, JSON `bluez`/`dialog_missing`),
`usr/local/bin/sabyos-lowram` (no longer stops or masks
`bluetooth.service`), `usr/local/bin/sabyos-steam-free` (rebuilt 314,208 B
from `src/steam-free/steam-free.cpp`: automatic Source `-game` parameters),
`usr/local/bin/sabyos-report` (rebuilt 588,640 B from
`src/report/sabyos-report.cpp`: Bluetooth section),
`usr/local/bin/sabyos-plasma-session` (safe desktop fallback after Plasma
fails or crashes and crash-fallback log), `usr/local/bin/sabyos-installed-fix`
(ensures the crash guard service link), `src/taskmanager/compat.c`
(`arc4random` helper for glibc 2.35), `etc/sabyos-release` (1.6.0.68),
`usr/share/sabyos/release-notes-1.6.0.txt`, `tools/release-feed-notes.txt`,
README.md and BUILD.md. Also includes Hotfix 68 changes: `usr/local/bin/sabyos-update`
(379,752 B), `usr/local/bin/sabyos-update-gui` (260,960 B), installed-fix
and lowram lock screen helper repair. Feeds rebuilt stable/beta 1.6.0.68
with 720 files; verify-update-feed passes. The ISO is not rebuilt.

**Hotfix 68 (1.6.0.67) files for a rebuild:** no new files and no new
packages (712 files in the update feed). Changed files:
`usr/local/bin/sabyos-update` (rebuilt 379,752 B from
`src/update/sabyos-update.cpp`: old update list and catch-up in `--check`,
missing-file and old-fix repair in `--stage` / `--apply` / `--apply-staged`,
ledger `/var/lib/sabyos-updates/installed-updates.json`, same-version repair
entries skipped in rollback options, direct `unix_chkpwd` / `/etc/shadow`
permission repair, 300 s installed-fix wait; Qt5 Core only),
`usr/local/bin/sabyos-update-gui` (rebuilt 260,960 B from
`src/update-gui/sabyos-update-gui.cpp`: repair status, Download repair and
Install repair buttons, old update list, repair entries skipped in the
rollback combo), `usr/local/bin/sabyos-installed-fix` (runs lock PAM and
admin helper repair first), `usr/local/bin/sabyos-lowram` (fixes
`unix_chkpwd` setuid root and `/etc/shadow` mode before installed-fix),
`etc/sabyos-release` (1.6.0.67),
`usr/share/sabyos/release-notes-1.6.0.txt`, `tools/release-feed-notes.txt`,
README.md and BUILD.md. Feeds rebuilt stable/beta 1.6.0.67 with 712 files.
The ISO is not rebuilt.

**Hotfix 67 (1.6.0.66) files for a rebuild:** no new files and no new
packages (712 files in the update feed). Changed files: `etc/pam.d/kde`
(self-contained password stack, no `@include common-auth`),
`usr/local/bin/sabyos-installed-fix` (`ensure_kde_lock_pam` rewrites the old
sabyOS `kde` file, fixes `unix_chkpwd` owner/mode and `/etc/shadow` mode,
adds `unix_chkpwd` to the setuid helper list), `usr/local/bin/sabyos-fingerprint`
(rebuilt 1,441,904 B from `src/fingerprint/sabyos-fingerprint.cpp` and
`src/compat-glibc/compat_glibc.c`: self-contained kde default,
`pam_permit.so` after password/fingerprint blocks, 10 s lock screen
fingerprint timeout; `compat_glibc.c` adds an `arc4random()` fallback so the
helper also runs on glibc 2.35 hosts), `src/compat-glibc/compat_glibc.c`,
`usr/local/bin/sabyos-report`
(rebuilt 576,352 B from
`src/report/sabyos-report.cpp`: KDE lock screen PAM, `/etc/shadow`,
lockscreen-pam.log and kscreenlocker/unix_chkpwd journal diagnostics),
`tools/fix-permissions.sh` (`sbin/unix_chkpwd` in the setuid list),
`etc/sabyos-release` (1.6.0.66),
`usr/share/sabyos/release-notes-1.6.0.txt`, `tools/release-feed-notes.txt`,
README.md and BUILD.md. Feeds rebuilt stable/beta 1.6.0.66 with 712 files.
The ISO is not rebuilt.

**Hotfix 66 (1.6.0.65) files for a rebuild:** two new files and the new
package `python3-filelock` (712 files in the update feed). New files:
`usr/local/bin/sabyos-winboat` (0755, shell, WinBoat host files only;
`status [--json]`, `install`, `launch`, `gui`; no Windows image, ISO or
license), `usr/share/applications/sabyos-winboat.desktop` (Start menu entry
"Windows (WinBoat)"; also added to the Plasma favorites). Changed files:
`usr/local/bin/sabyos-steam-free` (0755, 306,016 B, rebuilt from
`src/steam-free/steam-free.cpp`, 1.6.0.65: launch fallback chain runtime ->
Proton -> Wine, compat/shader folders, LOCKDOWN fix only for appid 2780980,
Steam DRM message and Open Steam button, `steam` command, no pyfilelock
shim), `usr/local/bin/sabyos-win-runner` (.NET 8 runtime auto-install,
missing DLL auto setup with `sabyos-wine-dlls auto` and one retry),
`usr/local/bin/sabyos-wine-dotnet` (new `ready` subcommand),
`usr/local/bin/sabyos-wine-dotnet8` (Microsoft .NET 8 Desktop Runtime
8.0.12 x64), `usr/local/bin/sabyos-wine-dlls` (more verbs and `auto`),
`usr/local/bin/umu-run` (shell Proton launcher, no Python launcher),
`usr/local/bin/yt-dlp` (official user-local release via
`sabyos-ytdlp-update`), `usr/local/bin/sabyos-win-layer` (shell JSON reads,
unzip extraction, `sabyos-wine-dotnet ready`), `usr/local/bin/sabyos-steam-install`
and `sabyos-gaming-optimize` (`python3-filelock`), `sabyos-check-deps`
(.NET 8 + WinBoat checks, no PyQt5 requirement, flags Python scripts),
`usr/local/bin/sabyos-store-helper`, `sabyos-lxde-tune`, `sabyos-lowram`,
`sabyos-user-mode`, `sabyos-wine-install-version`, `sabyos-wine12-install`,
`sabyos-wine-version`, `sabyos-windows-app` and `tools/theme-setup.sh` (no
inline Python), `usr/share/sabyos/win-layer.json`,
`usr/share/plasma/.../org.kde.plasma.desktop-layout.js`,
`usr/share/sabyos/release-notes-1.6.0.txt`, `.github/workflows/validate-overrides.yml`
(no Python; uses `jq` and `tools/verify-update-feed`), `etc/sabyos-release`
(1.6.0.65), `tools/release-feed-notes.txt`, README.md and BUILD.md. The
Python-to-shell/C++ rebuild from Hotfix 66 also replaces every other
sabyOS Python program, module, tool and Calamares module (sources in
`src/`; removed `overlay/usr/lib/python3/dist-packages/sabyos_theme.py`,
`overlay/usr/lib/sabyos/pyfilelock/filelock.py`,
`overlay/usr/lib/sabyos/umu/umu-run` and
`overlay/opt/sabyos/yt-dlp/yt_dlp_ejs/*.py`); rebuild the C++ apps with
their `src/*/build.sh` when changing them. Feeds rebuilt stable/beta
1.6.0.65 with 712 files. The ISO is not rebuilt.

**Hotfix 65 (1.6.0.64) files for a rebuild:** no new files and no new
packages (722 total in the update feed). Changed files:
`usr/local/bin/sabyos-audio-user` (volume save/restore and watcher),
`usr/local/bin/sabyos-audio-init` (keeps saved ALSA state),
`usr/share/sabyos/screensaver_common.py` and
`usr/local/bin/sabyos-screensaver-daemon` (no keyboard grab; no saver over a
lock screen), `usr/local/bin/sabyos-bluetooth` (0755, 1.6.0.64, fixed
install-support and GUI auto-install), `usr/local/bin/sabyos-installed-fix`
(`ensure_kde_lock_screen_qml`), `usr/local/bin/sabyos-report` (saved volume,
steam-free log, UE4SS and LOCKDOWN logs), `usr/local/bin/sabyos-steam-free`
(0755, 289,632 B, Steam compat env and exit code log; source
`src/steam-free/steam-free.cpp`), `usr/local/bin/sabyos-pnp` (0755, 301,928
B, `--no-upgrade`, driver backup and rollback button; source
`src/pnp/sabyos-pnp.cpp`), `etc/sabyos-release`,
`usr/share/sabyos/release-notes-1.6.0.txt`, `tools/build-update-feed.py`
(HOTFIX65, version 1.6.0.64), README.md and BUILD.md. Rebuild
`sabyos-steam-free` and `sabyos-pnp` with their `src/*/build.sh`. Feeds
rebuilt stable/beta 1.6.0.64 with 722 files.

**Hotfix 64 (1.6.0.63) files for a rebuild:** three new files and no new
packages (3 files in the update feed; 722 total). New files:
`usr/local/bin/winver` (0755, shell wrapper), `usr/local/bin/sabyos-winver`
(0755, 199,520 B, C++/Qt5 winver dialog, no Python; source
`src/winver/sabyos-winver.cpp` and `build.sh`),
`usr/share/applications/sabyos-winver.desktop` (0644, Start menu entry
"About sabyOS (winver)"). Changed files: `etc/sabyos-release`,
`usr/share/sabyos/release-notes-1.6.0.txt`,
`tools/build-update-feed.py` (HOTFIX64, version 1.6.0.63), README.md and
BUILD.md. Rebuild `sabyos-winver` with `src/winver/build.sh`. Feeds rebuilt
stable/beta 1.6.0.63 with 722 files.

**Hotfix 63 (1.6.0.62) files for a rebuild:** two new files and no new
packages (2 files in the update feed; 719 total). New files:
`etc/polkit-1/rules.d/50-sabyos-wifi-scan.rules` (0644, Wi-Fi scan
polkit rule) and `usr/lib/sabyos/pyfilelock/filelock.py` (0644, small
filelock module for Proton scripts). Changed files:
`usr/local/bin/sabyos-bluetooth` (0755, rewritten in POSIX shell, no
Python), `usr/local/bin/sabyos-settings` (0755, 457,880 B: Bluetooth tab
with scan and pair, Bluetooth card removed from Network & Wi-Fi),
`usr/local/bin/sabyos-steam-free` (0755, 289,632 B, rewritten in C++/Qt5,
no Python; source `src/steam-free/steam-free.cpp` and `build.sh`),
`usr/local/bin/sabyos-installed-fix` (`ensure_wifi_scan_polkit`),
`etc/sabyos-release`, `usr/share/sabyos/release-notes-1.6.0.txt`,
`tools/build-update-feed.py` (HOTFIX63, version 1.6.0.62), README.md and
BUILD.md. Rebuild `sabyos-settings` and `sabyos-steam-free` with their
`src/*/build.sh` scripts. Feeds rebuilt stable/beta 1.6.0.62 with 719
files.

**Hotfix 62 (1.6.0.61) files for a rebuild:** no new files and no new
packages (0 new files in the update feed; 717 total). Changed files:
`opt/firefox-developer-edition/sabyos.cfg` and `firefox/sabyos.cfg`
(identical: `lockPref("browser.download.useDownloadDir", true)`, partial
downloads in tmp, XDG portal file picker off),
`opt/firefox-developer-edition/distribution/policies.json` and
`etc/firefox/policies/policies.json` (identical: locked useDownloadDir,
alwaysOpenPanel, always_ask false, portal prefs 0),
`usr/local/bin/sabyos-installed-fix` (Firefox profile prefs repair, XDG
Downloads owner/mode/user-dirs repair; Hotfix 62 download block in
sabyos.cfg), `usr/local/bin/sabyos-lockdown-fix` (low-memory
`[SystemSettings]` block with 512 MB texture pool, Lumen and virtual shadow maps off, FXAA,
67% screen scale, 60 FPS; `low_memory` in status; undo strips the block;
logs changes only), `usr/local/bin/sabyos-lockdown-watch` (15 s poll),
`usr/local/bin/sabyos-steam-free` (1.6.0.61: LOCKDOWN Protocol env
`WINEDEBUG=-all`, `PROTON_LOG=0`, `DXVK_LOG_LEVEL=none`, `VKD3D_DEBUG=none`,
`MALLOC_ARENA_MAX=2`), `usr/local/bin/sabyos-report` (`low_memory=yes/no`),
`etc/sabyos-release`, `usr/share/sabyos/release-notes-1.6.0.txt`,
`tools/build-update-feed.py` (HOTFIX62, version 1.6.0.61), README.md and
BUILD.md. No C++ binary rebuild is needed. Feeds rebuilt stable/beta
1.6.0.61 with 717 files.

**Hotfix 61 (1.6.0.60) files for a rebuild:** two new files and no new
packages (2 files in the update feed). New files:
`usr/local/bin/sabyos-bluetooth` (0755) and
`usr/share/applications/sabyos-bluetooth.desktop` (0644). Changed files:
`usr/local/bin/sabyos-roblox-sober` (Hotfix 61: new log file for every
launch, Funkstrap `Versions` folder targets, `patch` command that patches
the log wait in `Funkstrap.exe`; see Hotfix 60 for the shim),
`usr/share/sabyos/roblox-sober-shim.exe` (4096 B, rebuilt with
`python3 tools/make-roblox-shim.py`; writes
`Roblox\logs\sabyos-sober-<pid>.log`), `usr/local/bin/sabyos-steam-free`
(1.6.0.60: cwd fix for Linux games, `is_tool_app` hides Steam runtime
tools, root `.sh` start scripts first, `bin` folders in `LD_LIBRARY_PATH`),
`usr/local/bin/sabyos-sudo-password` (explicit desktop user in sudoers and
polkit rules without `local`/`active`, saved user file, user detection,
`enforce` updates old installs), `usr/local/bin/sabyos-user-mode` (passes
the user to the sudo helper), `usr/local/bin/sabyos-installed-fix`
(`ensure_bluetooth_support`, patches `/opt/.../Funkstrap.exe` as root),
`usr/local/bin/sabyos-store-helper` (patches Funkstrap after install;
`bluedevil` in the KDE Plasma extension), `usr/local/bin/sabyos-check-deps`
(requires `sabyos-bluetooth`), `usr/local/bin/sabyos-report` (sudo mode,
rule files and groups), `usr/lib/x86_64-linux-gnu/calamares/modules/
sabyos-components/main.py` (explicit desktop user in the installer's
sudoers and polkit rules), `usr/local/bin/sabyos-settings` (rebuilt
433,280 B: Bluetooth card on the Network & Wi-Fi page),
`src/settings/sabyos-settings.cpp`, the release notes,
`etc/sabyos-release`, `tools/build-update-feed.py` and `src/settings`
source. The ISO carries the two new files.

**Hotfix 60 (1.6.0.59) files for a rebuild:** nine new files and no new
packages (9 files in the update feed). New files:
`usr/local/bin/sabyos-roblox-sober` (0755),
`usr/local/bin/sabyos-expert-linux` (0755),
`usr/local/bin/sabyos-steam-free` (0755),
`usr/local/bin/konsole` (0755), `usr/local/bin/lxterminal` (0755),
`usr/share/sabyos/roblox-sober-shim.exe` (0644, 3072 B; rebuilt with
`python3 tools/make-roblox-shim.py`),
`etc/xdg/autostart/sabyos-roblox-sober.desktop` (0644),
`etc/xdg/autostart/sabyos-expert-linux.desktop` (0644) and
`usr/share/applications/sabyos-steam-free.desktop` (0644). Changed files:
`usr/local/bin/sabyos-swap` (4 GB default, resize, dd retry, log,
diagnostics, installed detection), `usr/local/bin/sabyos-lowram`
(installed marker detection, swappiness 60 with swap file),
`usr/local/bin/sabyos-installed-fix` (4 GB default,
`ensure_roblox_sober`, `ensure_expert_linux`),
`usr/local/bin/sabyos-terminal` (Expert Linux guard),
`usr/local/bin/sabyos-admin-run` (no terminal fallback in simple mode),
`usr/local/bin/sabyos-gaming-setup` (runs without a terminal),
`usr/local/bin/sabyos-store` (refuses terminal programs in simple mode),
`usr/local/bin/sabyos-win-runner` (Funkstrap hook),
`usr/local/bin/sabyos-report` (swap, Roblox/Sober, Expert Linux and Steam
sections), `usr/local/bin/sabyos-check-deps`,
`usr/local/bin/sabyos-magnify` (rebuilt 215,904 B: Windows 11 style edge
pan in Full mode), `usr/local/bin/sabyos-settings` (rebuilt 420,992 B:
Expert Linux card, hidden terminal hints, 4 GB swap text),
`src/magnify/main.cpp`, `src/settings/sabyos-settings.cpp`,
`etc/sabyos-release`, release notes, `README.md`, `BUILD.md` and
`tools/build-update-feed.py`. The update feed gains 9 files.

**Hotfix 59 (1.6.0.58) files for a rebuild:** four new files and no new
packages (4 files in the update feed). New files:
`usr/local/bin/sabyos-wine-uxtheme-fix` (0755),
`usr/local/bin/sabyos-wine-profilefix` (0755),
`usr/local/bin/sabyos-lockdown-watch` (0755) and
`etc/xdg/autostart/sabyos-lockdown-watch.desktop` (0644). Changed files:
`usr/local/bin/sabyos-win-runner` (Proton profile fixes, .NET 6
`runtimeconfig.json` detection), `usr/local/bin/sabyos-wine-exec` (profile
fixes for wine/wineboot), `usr/local/bin/sabyos-wine-install-version`,
`usr/local/bin/sabyos-wine12-install` and `usr/local/bin/sabyos-win-layer`
(uxtheme fix after install), `usr/local/bin/sabyos-installed-fix`
(`ensure_wine_uxtheme`, `ensure_lockdown_watch`),
`usr/local/bin/sabyos-lockdown-fix` (always Vulkan in `--auto`, all project
and config folders, install `DefaultEngine.ini`, `.wine*` profiles),
`usr/local/bin/sabyos-magnify` (rebuilt 211,808 B: Lens Exit button and
lens hold), `usr/local/bin/sabyos-pnp` (rebuilt 285,544 B: new Linux
driver rules), `src/pnp/sabyos-pnp.cpp`, `usr/local/bin/sabyos-report`
(LOCKDOWN section, uxtheme fix state), `usr/local/bin/sabyos-check-deps`,
`etc/sabyos-release`, release notes, `README.md`, `BUILD.md` and
`tools/build-update-feed.py`. The update feed gains 4 files.

**Hotfix 58 (1.6.0.57) files for a rebuild:** one new file and no new
packages. New file: `usr/local/bin/sabyos-vroid-prep` (0755). Changed
files: `usr/local/bin/sabyos-magnify` (rebuilt 211,808 B from
`src/magnify/main.cpp`: override-redirect Full window, fresh native
window on mode switches, `raiseFull`, input shapes for Lens/Pane/Docked),
`usr/local/bin/sabyos-lockdown-fix` (`GPU_CONF`, `gpu_mode`,
`LAUNCH_FLAG_RE` with `-vulkan-1` and IGNORECASE, `_launch_config_files`,
`_vdf_value_span`, `_fix_launch_options`; `--auto` replaces DX12 on the
stable driver, manual apply removes Launch Options flags, `status` adds
`gpu_mode`), `usr/local/bin/sabyos-funkstrap-bridge`
(`PERMISSION_COMMANDS`, auto permission request for SetWindowTitle and
window commands), `usr/local/bin/sabyos-win-runner` (`VROID_APP`,
`vroid_prepare`), `usr/local/bin/sabyos-wine-exec` (VRoid prefs hook),
`usr/local/bin/sabyos-report` (VRoid prefs and Player.log lines),
`usr/local/bin/sabyos-installed-fix` (Hotfix 58 Firefox download prefs),
`usr/local/bin/sabyos-check-deps` (requires `sabyos-vroid-prep`),
`opt/firefox-developer-edition/sabyos.cfg` (and `firefox/sabyos.cfg`),
both `policies.json` files, `etc/sabyos-release`, release notes,
`README.md`, `BUILD.md` and `tools/build-update-feed.py`. The update
feed gains 1 file (702).

**Hotfix 57 (1.6.0.56) files for a rebuild:** no new files and no new
packages. Changed files: `usr/local/bin/sabyos-installed-fix`
(`PULSE_NO_AUTOSPAWN`, `ensure_pulse_autospawn_off`,
`_global_pipewire_units`), `usr/local/bin/sabyos-audio-user` (local Plasma
mode `--local`, CRD audio variables removed from the session and systemd
user manager, `PULSE_SERVER` local socket; autospawn=no, PipeWire and
PulseAudio unit handling, log), `usr/local/bin/sabyos-plasma-session`
(`CRD_AUDIO_VARS`, `clean_audio_env`, `start_audio` runs
`sabyos-audio-user --local`), `usr/local/bin/sabyos-report`
(`local_pipewire_env`, session and systemd audio environment, CRD audio
folder, local PipeWire checks, `pnp_section` with `pnp-gui.log`),
`usr/local/bin/sabyos-pnp` (rebuilt 273,256 B from
`src/pnp/sabyos-pnp.cpp` with `src/pnp/build.sh` and `-lQt5Concurrent`:
background scan with `QtConcurrent::run` and `QFutureWatcher`, streaming
apt output `runCmdStream`, `DPkg::Lock::Timeout=120`, `appendGuiLog` to
`~/.local/state/sabyos/pnp-gui.log`), the release notes, `README.md`,
`BUILD.md` and `tools/build-update-feed.py`. The update feed keeps its
file count (701).

**Hotfix 56 (1.6.0.55) files for a rebuild:** no new files and no new
packages. Changed files: `usr/local/bin/sabyos-installed-fix`
(`ensure_chrome_remote_session`, `CHROME_REMOTE_PATHS`,
`CHROME_REMOTE_LXDE`, `_session_text_runs_plasma`, `_alternative_target`,
`fix_kwin` adds `UnredirectFullscreen=true`),
`usr/local/bin/sabyos-lxde-tune` (local LXDE login stops leftover Plasma
user units and processes), `usr/local/bin/sabyos-plasma-session`
(`PROC_ROOT`, `proc_display`, `on_our_display`, `norm_display`,
display-filtered `proc_running`, `sync_systemd_env`,
`cleanup_glcore_settings` + `glcore-settings-cleanup-v2`; XRender cleanup
sets `GLCore=false` and `UnredirectFullscreen=true`),
`usr/local/bin/sabyos-lowram` (stamp `lowram-1.6.0.55`, `GLCore=false`,
`UnredirectFullscreen=true`), `usr/local/bin/sabyos-report`
(`chrome_remote_section`, kwin_x11 X display, OpenGL cleanup marker), the
release notes, `README.md`, `BUILD.md` and `tools/build-update-feed.py`.
The update feed keeps its file count (701).

**Hotfix 55 (1.6.0.54) files for a rebuild:** no new files and no new
packages. Changed files: `usr/local/bin/sabyos-update` (`--uninstall-last`,
`is_protected`, `keep_on_uninstall`, `PROTECTED_PREFIXES`,
`PROTECTED_FILES`, `KEEP_ON_UNINSTALL`, `_missing_rel_dirs`, snapshot
`created_dirs`, rollback removes files and empty folders added by the
update and keeps important files, `_resolve_entries` refuses important
paths), `usr/local/bin/sabyos-update-gui` ("Uninstall last update" button,
new note and question), `etc/sabyos-release`, the release notes,
`README.md`, `BUILD.md`, `updates/README.md` and
`tools/build-update-feed.py`. The update feed keeps its file count (701).

**Hotfix 54 (1.6.0.53) files for a rebuild:** no new files. New package:
`rtkit` (realtime audio priority; installed by `sabyos-installed-fix`).
Changed files: `usr/local/bin/sabyos-lowram` (stamp `lowram-1.6.0.53`;
kwinrc `Backend=OpenGL`, `GLCore=true`, `OpenGLIsUnsafe=false`,
`AllowTearing=true`, `AnimationSpeed=0`), `usr/local/bin/sabyos-plasma-session`
(one-time XRender cleanup `xrender-settings-cleanup-v1`),
`usr/local/bin/sabyos-installed-fix` (`rtkit` in `AUDIO_PIPEWIRE_INSTALL`
and `PLASMA_PACKAGES`, keep the `pulseaudio` package when `plasma-pa` is
installed, `disable_pulseaudio_autostart`),
`usr/local/bin/sabyos-plasma-fix` and `usr/local/bin/sabyos-store-helper`
(`rtkit` in the Plasma package lists), `usr/local/bin/sabyos-funkstrap-bridge`
(identity check every 5 s, `identity_missing`, `recover_universe`,
`_set_universe`, RPC command logging, status `identity_files_ok`),
`usr/local/bin/sabyos-report` (`GLCore`, `AnimationSpeed`, XRender cleanup
marker, low-RAM stamp, `audio-fix.log`, PipeWire marker, `rtkit`,
pulseaudio autostart state, RPC command counts,
`RequestWindowPermission` lines, bridge process environment, filtered
bridge log), the release notes, `README.md`, `BUILD.md` and
`tools/build-update-feed.py`. The update feed keeps its file count (701).

**Hotfix 53 (1.6.0.52) files for a rebuild:** no new files and no new
binary packages. Changed files: `etc/xdg/autostart/sabyos-audio-unmute.desktop`
(`OnlyShowIn=KDE;` removed, runs in LXDE too),
`usr/local/bin/sabyos-audio-user` (stops/masks PulseAudio user units,
starts `pipewire.socket`, `pipewire-pulse.socket` and `wireplumber`, waits
for `pactl`, unmutes), `usr/local/bin/sabyos-plasma-session` (one-time
cleanup of the 1.6.0.50 retry settings `retry-settings-cleanup-v1`,
`OpenGLIsUnsafe=false` on restore, fills `XDG_RUNTIME_DIR`, starts
`sabyos-audio-user` before Plasma), `usr/local/bin/sabyos-installed-fix`
(`ensure_pipewire_audio`, `pipewire_audio_plan`, PipeWire packages in
`PLASMA_PACKAGES`), `usr/local/bin/sabyos-plasma-fix` (PipeWire packages in
`PLASMA_PACKAGES`), `usr/local/bin/sabyos-store-helper` (PipeWire packages
in the `desktop-plasma` extension), `usr/local/bin/sabyos-funkstrap-bridge`
(allowed `<universeId>.png` written before Sober starts and kept; X11
reconnect; XAUTHORITY fallback; join/rejoin notification),
`usr/local/bin/sabyos-funkstrap-setup` (`session_display_env`),
`usr/local/bin/sabyos-funkstrap` (new permission texts),
`usr/local/bin/sabyos-report` (audio units/processes/packages/socket,
`[Compositing]`, `startkderc`, `kwin_x11` environment, cleanup marker,
Sober symlink and `setAssetFolder`), the release notes, `README.md`,
`BUILD.md` and `tools/build-update-feed.py`. The update feed keeps its
file count (701).

**Hotfix 52 (1.6.0.51) files for a rebuild:** no new files and no new
packages. Changed files: `usr/local/bin/sabyos-plasma-session` (60 s
startup wait for `ksmserver`, `kwin_x11` and `plasmashell`; start time of
each core process logged; partial startup without `ksmserver` is stopped
after 60 s; a missing core process gets 30 s to come back; logout with
`ksmserver` gone is not broken; unit states and user journal copied for
every failed attempt), `usr/local/bin/sabyos-report` (120 lines of
`plasma-session-run.log`), `etc/sabyos-release`,
`usr/share/sabyos/release-notes-1.6.0.txt`, `README.md`, `BUILD.md` and
`tools/build-update-feed.py`. The update feed keeps its file count (701).

**Hotfix 51 (1.6.0.50) files for a rebuild:** no new packages in the ISO and
no live boot menu change. Copy the overlay as before. New files:
`usr/local/bin/sabyos-ytdlp-update`, `usr/local/lib/sabyos/qjs` (QuickJS-ng
0.19.0, mode 755), `opt/sabyos/yt-dlp/yt_dlp_ejs/` (yt-dlp-ejs 0.9.0 files
from the wheel) and `tools/build-firefox-xpi.py` (rebuilds the XPI from
`usr/share/sabyos/firefox-extension`, run it with `python3` after extension
changes; the XPI is now 1.1.0). Changed files: `usr/local/bin/yt-dlp`
(user-local updated copy first, `--js-runtimes quickjs:<path>`),
`usr/local/bin/sabyos-video-downloader-host` (update wait, worker,
Firefox-cookie retry, finish/fail notification, new format order, file
name with video ID), `usr/share/sabyos/firefox-extension/manifest.json`
(`tabs` permission, `browser_action`, version 1.1.0),
`usr/share/sabyos/firefox-extension/background.js` (YouTube link clean-up,
toolbar button, blob: player fallback), the XPI,
`opt/firefox-developer-edition/sabyos.cfg` and `firefox/sabyos.cfg`
(speed prefs), both `policies.json` files (identical, speed prefs),
`usr/local/bin/sabyos-installed-fix` (new `ensure_firefox_speed_prefs`),
`usr/local/bin/sabyos-report` (speed prefs, locked policy prefs,
`yt-dlp-ejs`/QuickJS, update state, 10 log lines),
`usr/local/bin/sabyos-check-deps` (`yt-dlp`, `sabyos-ytdlp-update`, qjs),
`etc/sabyos-release`, `usr/share/sabyos/release-notes-1.6.0.txt`, `README.md`,
`BUILD.md` and `tools/build-update-feed.py`. The update feed gains 9 files
(qjs and the 7 `yt_dlp_ejs` files are in it too, about 3 MB). The ISO
carries the new helpers, the qjs runtime and the yt_dlp_ejs files.

**Hotfix 50 (1.6.0.49) files for a rebuild:** no new packages in the ISO and
no live boot menu change. Copy the overlay as before. New files:
`usr/local/bin/sabyos-funkstrap-bridge`,
`usr/local/bin/sabyos-funkstrap` (Funkstrap settings app),
`usr/local/bin/sabyos-funkstrap-ask` (permission dialog),
`usr/local/bin/sabyos-funkstrap-setup`,
`usr/local/bin/sabyos-funkstrap-launch`,
`usr/local/bin/froststrap` (wrapper), `usr/local/bin/sabyos-amd-ip-firmware`,
`etc/xdg/autostart/sabyos-funkstrap-bridge.desktop` (mode 644) and
`usr/share/applications/sabyos-funkstrap.desktop`. Changed files:
`usr/local/bin/sabyos-plasma-session` (check that Plasma really runs, wait
for the session, broken-session detection, old `startplasma-x11`,
DBUS/activation environment, valid `[General]` entry, ksplash theme check,
software OpenGL attempt, diagnostics and failed-attempt journal),
`usr/local/bin/sabyos-installed-fix` (new `ensure_funkstrap_bridge`, Plasma
QML packages, `plasma-extra-v2` and `plasma-default-session-v3` markers,
`ensure_amd_firmware_upgrade` runs once more for the IP discovery firmware),
`usr/local/bin/sabyos-plasma-fix` (QML packages),
`usr/local/bin/sabyos-store-helper` (`sabyos-funkstrap-setup install` after
the `funkstrap-linux` deb and `remove` on uninstall),
`usr/local/bin/sabyos-hdmi` (calls `sabyos-amd-ip-firmware`),
`usr/local/bin/sabyos-report` (new "Funkstrap bridge (Froststrap)" section,
AMD IP discovery firmware/log, `regulatory.db`, marker v3, longer Plasma
log), `usr/share/sabyos/community-index.json`, `etc/sabyos-release`,
`usr/share/sabyos/release-notes-1.6.0.txt`. The bridge needs `python3`,
`libx11-6` and (for its windows) `python3-pyqt5`, which the desktop already
has. The stable and beta update feeds are rebuilt with
`tools/build-update-feed.py` and checked with `tools/verify-update-feed.py`.
`sabyos-community` `apps/funkstrap-linux` (`app.json`, `README.md`) and
`index.json` get the new Funkstrap description.

**Hotfix 49 (1.6.0.48) files for a rebuild:** no new packages in the ISO and
no live boot menu change. Copy the overlay as before. Changed files:
`etc/skel/.config/ksplashrc` (`Engine=KSplashQML`),
`etc/xdg/autostart/sabyos-audio-unmute.desktop` and
`etc/xdg/autostart/calamares-desktop-icon.desktop` (mode 644),
`etc/grub.d/41_sabyos_recovery` (normal `/etc/default/grub` options,
`root=UUID=`, valid `--id 'sabyos-recovery'`, new safe graphics entry
`sabyos-recovery-safe` with `nomodeset`, matching kernel/initrd),
`usr/local/bin/sabyos-theme` (`Engine=KSplashQML`),
`usr/local/bin/sabyos-plasma-session` (stop old Plasma user units,
leftover processes and `plasma_waitforname`; 75 s watchdog; ksplashrc fix),
`usr/local/bin/sabyos-recovery-setup` (log to
`/var/lib/sabyos/recovery-boot.log`, `SABYOS_ROOT`/`SABYOS_CMDLINE_FILE`
test hooks), `usr/local/bin/sabyos-recovery-session` (no `sudo -n true`
test; `sudo -n <app> --recovery`), `usr/local/bin/sabyos-installed-fix`
(new `ensure_ksplash_engine`, `ensure_admin_helpers` with
`polkit-agent-helper-1`, `ensure_sddm_dirs`, `ensure_autostart_modes`,
rewritten `ensure_recovery_menu` with valid entry check and log,
`wireless-regdb` in `ensure_archives`), `usr/local/bin/sabyos-plasma-fix`
(dpkg lock wait), `usr/local/bin/sabyos-store-helper` (AppImage
`libfuse.so.2` check, Froststrap note), `usr/share/sabyos/community-index.json`
(new `funkstrap-linux` deb entry, Funkstrap description),
`usr/local/bin/sabyos-report` (new "Sessions and recovery boot" section,
admin helper setuid and ksplashrc checks), `etc/sabyos-release`,
`usr/share/sabyos/release-notes-1.6.0.txt`, and
`tools/fix-permissions.sh` (`usr/lib/polkit-1/polkit-agent-helper-1` in the
setuid list). The stable and beta update feeds are rebuilt with
`tools/build-update-feed.py` and checked with `tools/verify-update-feed.py`.
`sabyos-community` `index.json` also gets the `funkstrap-linux` entry.

**Hotfix 48 (1.6.0.47) files for a rebuild:** no new packages in the ISO and
no live boot menu change. Copy the overlay as before. New files:
`usr/local/bin/sabyos-plasma-session`, `usr/local/bin/sabyos-wine-webview2`,
`etc/modprobe.d/sabyos-audio.conf`. Changed files:
`usr/local/bin/sabyos-installed-fix` (locale, XDG folders, `user-dirs.dirs`,
Firefox download folder repair, apt temp file cleanup, audio modprobe, AMD
firmware service start, Plasma session wrapper, WebView2 marker),
`usr/local/bin/sabyos-plasma-fix` (wrapper session file and extra packages),
`usr/local/bin/sabyos-hdmi` (`firmware-amd-graphics` 20250410 from
bookworm-backports once, `update-initramfs`), `usr/local/bin/sabyos-win-runner`
(WebView2 block), `usr/local/bin/sabyos-store-helper` (Funkstrap WebView2
marker), `usr/local/bin/sabyos-report` (Firefox, Audio, app stores/locale
sections, Plasma logs, WebView2, glxinfo/vulkaninfo/xrandr),
`opt/firefox-developer-edition/sabyos.cfg` and both `policies.json` files
(download prefs), `usr/local/bin/sabyos-check-deps`, `etc/sabyos-release`,
`usr/share/sabyos/release-notes-1.6.0.txt`. The update feed gains 3 files.

**Hotfix 47 (1.6.0.46) files for a rebuild:** no new packages in the ISO and
no live boot menu change. Copy the overlay as before. Changed files:
`usr/share/sddm/themes/sabyos/Main.qml` (`plasmaIndex()` and
`preferredSessionIndex()`: KDE Plasma is the default desktop in the session
list, also when state.conf says LXDE; a menu click sets `sessionChosen` and
still picks LXDE; the Repeater delegate keeps `model.file`),
`usr/local/bin/sabyos-installed-fix` (`ensure_plasma_default_session` marker
`/var/lib/sabyos/plasma-default-session-v2`, switch runs again after the
Hotfix 46 marker, log `/var/lib/sabyos/plasma-session.log`),
`usr/local/bin/sabyos-win-runner` (one-time WPF font setup per Wine profile:
`HKCU\Software\Wine\Fonts\Replacements` `REG_MULTI_SZ` entries for Segoe UI,
Segoe UI Variable, Segoe UI Symbol, Ebrima, Microsoft Sans Serif, Lucida
Sans Unicode, Segoe Fluent Icons and Segoe MDL2 Assets -> Ubuntu, DejaVu
Sans, Liberation Sans, Arial, Tahoma; marker `.sabyos-wpf-fonts-v1`),
`usr/local/bin/sabyos-win-runner` also calls new
`usr/local/bin/sabyos-wine-powershell` once per profile (PowerShell 7.4.11
MSI from Microsoft + PowerShell Wrapper for Wine v4.2.0: `pwsh.exe`,
`WindowsPowerShell/v1.0/powershell.exe` in system32 and syswow64,
`profile.ps1`, native `powershell.exe` DLL override; pinned URLs and
SHA-256; marker `.sabyos-powershell-v1`), new
`usr/local/bin/sabyos-boot-debug` (GRUB `debug` switch and boot log) and
`usr/local/bin/sabyos-app-debug` (app list and debug environment for the
new **Debug** page of the rebuilt `usr/local/bin/sabyos-settings`,
416,896 B), `usr/local/bin/sabyos-report` (SDDM theme, session markers and
log; new "Windows layer (Wine)" section with WPF fonts and PowerShell),
`etc/sabyos-release`, `usr/share/sabyos/release-notes-1.6.0.txt`,
`README.md`, `BUILD.md` and `tools/build-update-feed.py`. The update feed has
the same 680 files (3 new helpers).

**Hotfix 46 (1.6.0.45) files for a rebuild:** no new packages in the ISO and
no live boot menu change. Copy the overlay as before. Changed files:
`usr/local/bin/sabyos-installed-fix` (new `ensure_plasma_default_session`
sets `/var/lib/sddm/state.conf` to `Session=/usr/share/xsessions/plasma.desktop`
one time when Plasma is complete; marker
`/var/lib/sabyos/plasma-default-session-v1`; `kactivitymanagerd` added to
the core Plasma packages), `usr/local/bin/sabyos-plasma-fix`
(`kactivitymanagerd` added to the core and install lists),
`usr/local/bin/sabyos-report` (`kactivitymanagerd` found in libexec;
autologin line says on/off, missing `User=`, and the config file),
`etc/sabyos-release`, `usr/share/sabyos/release-notes-1.6.0.txt`,
`README.md`, `BUILD.md` and `tools/build-update-feed.py`. The update feed
has the same 677 files.

**Hotfix 45 (1.6.0.44) files for a rebuild:** no new packages in the ISO and
no live boot menu change. Copy the overlay as before. Changed files:
`usr/local/bin/sabyos-gpu-fix` (`package_version` asks `dpkg-query` for
`${Status}|${Version}|${Architecture}` with a newline, checks the version
text and picks the 64-bit record when a name matches 64-bit and 32-bit
packages; without the newline the two records of a multiarch package ran
together and no version pin was made for them), `etc/sabyos-release`,
`usr/share/sabyos/release-notes-1.6.0.txt`, `README.md`, `BUILD.md` and
`tools/build-update-feed.py`. The update feed has the same 677 files.

**Hotfix 44 (1.6.0.43) files for a rebuild:** no new packages in the ISO and
no live boot menu change. Copy the overlay as before. Changed files:
`usr/local/bin/sabyos-gpu-fix` (`downgrade_vulkan` gets the Debian 12
versions with `apt-cache madison` and pins `pkg=version` for the Mesa and
libdrm stacks, 64-bit and i386, because `apt-get -t bookworm` alone does not
downgrade installed backports packages; it checks the result and reports an
error when apt changes nothing; `--auto` writes `stable` to
`/etc/sabyos/gpu-driver.conf` when the file is missing; `report` shows
`stable Mesa active`), `usr/local/bin/sabyos-report` (new `Plasma login`
section; kernel log from `dmesg`, `journalctl -k` or `/var/log/kern.log`),
`etc/sabyos-release`, `usr/share/sabyos/release-notes-1.6.0.txt`,
`README.md`, `BUILD.md` and `tools/build-update-feed.py`. The update feed
has the same 677 files.

**Hotfix 43 (1.6.0.42) files for a rebuild:** no new packages in the ISO and
no live boot menu change. Copy the overlay as before. New files:
`usr/local/bin/sabyos-plasma-fix` (mode 0755; sync Plasma package repair,
`fix`, `status`, `report`, log and status JSON, `dpkg --configure -a`,
apt lock wait and network timeouts, disables its timer when complete),
`etc/systemd/system/sabyos-plasma-fix.service` and
`etc/systemd/system/sabyos-plasma-fix.timer` (oneshot + 2 minute retry
timer; the timer symlink in `timers.target.wants` is created by
`sabyos-installed-fix`, not shipped in the feed),
`usr/local/bin/sabyos-gpu-driver` (mode 0755; PyQt5 app to switch driver
modes) and `usr/share/applications/sabyos-gpu-driver.desktop`,
`usr/local/bin/sabyos-kill` (mode 0755; ends a process tree, stops the
systemd system service first and elevates via `sabyos-admin-run`),
`usr/local/bin/sabyos-terminal` (mode 0755; tries five terminals and keeps
the first that stays open), `usr/local/share/applications/lxterminal.desktop`
(panel/menu launcher override using `sabyos-terminal`) and
`usr/share/applications/sabyos-terminal.desktop`,
`usr/local/bin/sabyos-report` (mode 0755; PyQt5 report window, `--text`,
`--save`) and `usr/share/applications/sabyos-report.desktop`. Changed files:
`usr/local/bin/sabyos-installed-fix` (`ensure_plasma_session` now enables
and starts the Plasma fix timer/service instead of a silent background
apt-get; new `ensure_terminals` repairs a broken x-terminal-emulator link
and writes `/var/lib/sabyos/terminal-fix.log`; new
`ensure_gpu_driver_mode` removes `/var/lib/sabyos/gpu-vulkan-ok` once so
`sabyos-gpu-fix.service` switches to stable Mesa; `TOUCHPAD_MODULES_CONF`
lists five modules and old sabyOS module files are updated),
`usr/local/bin/sabyos-gpu-fix` (driver mode in `/etc/sabyos/gpu-driver.conf`,
`stable` default with `downgrade_vulkan` using `apt-get --allow-downgrades
-t bookworm` for Mesa and libdrm, `new`/`fix` upgrade, `--auto` follows the
mode, `report` command, status adds `mode`), `usr/local/bin/sabyos-touchpad`
(`fix` and `report` commands), `usr/local/bin/sabyos-store`
(`desktop-plasma` installed check also needs `kwin_x11` and `kwin-x11`),
`usr/local/bin/sabyos-check-deps` (requires the five new helpers),
`etc/modules-load.d/sabyos-touchpad.conf` (five modules),
`src/taskmanager/sabyos-taskmanager.cpp` and rebuilt
`usr/local/bin/sabyos-taskmanager` (469,880 bytes; selection guard and
restore by PID, whole-row selection, async kill through `sabyos-kill`,
JSON result parsing), `etc/sabyos-release`,
`usr/share/sabyos/release-notes-1.6.0.txt`, `README.md`, `BUILD.md` and
`tools/build-update-feed.py`. The update feed gains 11 files (677). The ISO
carries the new helpers, desktop entries and systemd units; rebuild the ISO
with the overlay as before (the task manager build needs the Qt5 dev headers
and `CPLUS_INCLUDE_PATH` with `GL/gl.h`).

**Hotfix 42 (1.6.0.41) files for a rebuild:** no new packages in the ISO and
no live boot menu change. Copy the overlay as before. New file:
`usr/local/bin/sabyos-wine-dotnet6` (mode 0755, Microsoft .NET 6 Desktop
Runtime 6.0.36 x64 installer helper with the official Microsoft URL and
SHA-256; `ensure` and `status`). Changed files:
`usr/local/bin/sabyos-wine-dotnet` (reads `#arch=win32`/`win64` from
`system.reg`, skips a legacy 32-bit prefix when no installed Wine has
`lib/wine/i386-unix`, only gives a `win32` prefix to win32-capable Wines,
`status` adds `arch` and `skipped`, `fix` exits 0 when only skipped
prefixes remain), `usr/local/bin/sabyos-win-layer` and
`usr/local/bin/sabyos-store` (.NET support counts `skipped` prefixes as
fine; Store dialog note), `usr/local/bin/sabyos-win-runner` (reads the
`.sabyos-needs-dotnet6-desktop` marker next to the program and runs
`sabyos-wine-dotnet6 ensure` once before the first start; error hints say
.NET Framework for `sabyos-wine-dotnet`), `usr/local/bin/sabyos-store-helper`
(validator reads `windows_runtime: dotnet6-desktop`; writes the marker into
`/opt/sabyos-community/ID`), `usr/local/bin/sabyos-installed-fix`
(`ensure_community_windows_runtimes` writes the marker into an existing
`/opt/sabyos-community/funkstrap`), `usr/local/bin/sabyos-check-deps`
(requires `sabyos-wine-dotnet6`), `usr/share/sabyos/community-index.json`
(Funkstrap entry `windows_runtime: dotnet6-desktop`; text mentions the
.NET 6 Desktop Runtime and its 57 MB download), `usr/share/sabyos/win-layer.json`
(dotnet note), `etc/sabyos-release`,
`usr/share/sabyos/release-notes-1.6.0.txt`, `README.md`, `BUILD.md` and
`tools/build-update-feed.py`. The update feed gains 1 file (666). The ISO
carries the new helper. `sabyos-magnify` is unchanged (still 1.6.0.40).

**Hotfix 41 (1.6.0.40) files for a rebuild:** no new packages in the ISO and
no live boot menu change. Copy the overlay as before. New file:
`etc/pam.d/kde` (mode 0644, PAM password stack for the KDE lock screen).
Changed files: `usr/local/bin/sabyos-installed-fix` (new
`ensure_kde_lock_pam` writes `/etc/pam.d/kde` when it is missing or empty and
restores the setuid/setgid bit on `/usr/sbin/unix_chkpwd`; runs before
`ensure_plasma_session`), `usr/local/bin/sabyos-fingerprint`
(`KDE_PAM_DEFAULT`; `apply_kde_pam(False)` restores the password-only file
instead of deleting `/etc/pam.d/kde`; sabyOS-written PAM files are accepted
again when fingerprint sign-in is turned on),
`usr/share/sabyos/community-index.json` (new `funkstrap` entry with kind
`windows`, official v1.2.0 URL and SHA-256; new `sober-roblox` entry with
kind `flatpak`, ref `org.vinegarhq.Sober`; updated date 2026-12-28),
`usr/local/bin/sabyos-store` (community kind `windows`, merge bundled
community index entries with the online index, open/uninstall/installed
handling for `community-windows`), `usr/local/bin/sabyos-store-helper`
(`install_windows_community_app` downloads the .exe, checks SHA-256, installs
Wine 11 if missing, creates `/opt/sabyos-community/ID/run` and a desktop
entry; `community-windows` uninstall), `usr/local/bin/sabyos-magnify`
(rebuilt from `src/magnify/main.cpp` with version 1.6.0.40),
`etc/sabyos-release`, `usr/share/sabyos/release-notes-1.6.0.txt`, `README.md`,
`BUILD.md` and `tools/build-update-feed.py`. The update feed gains 1 file
(665). The ISO carries the new PAM file.

**Hotfix 40 (1.6.0.39) files for a rebuild:** no new packages in the ISO and
no live boot menu change. Copy the overlay as before. Changed files:
`usr/share/sabyos/win-layer.json` (GE-Proton11-20 with its new URL and
SHA-256, DirectX-Headers v1.621.0 with its new URL and SHA-256, new `dotnet`
component with `kind: dotnet`),
`usr/local/bin/sabyos-win-layer` (`dotnet` status and install through
`sabyos-wine-dotnet fix`; GE-Proton status accepts 11-20 or 11-19),
`usr/local/bin/sabyos-win-runner` (prefers GE-Proton11-20, falls back to
GE-Proton11-19), `usr/local/bin/umu-run` (example path 11-20),
`usr/local/bin/sabyos-wine-dotnet` (also finds GE-Proton and UMU-Proton
`files` Wine installs), `usr/local/bin/sabyos-store` (Windows Layer dialog
shows .NET support, GE-Proton11-20 and 11-19 fallback),
`usr/local/bin/sabyos-store-helper` (allows `dotnet` in the winlayer
whitelist; `desktop-plasma` installs `plasma-desktop kwin-x11
plasma-workspace systemsettings kscreen plasma-nm plasma-pa
polkit-kde-agent-1 breeze breeze-gtk-theme kde-style-breeze
kwin-style-breeze powerdevil` and restores the Plasma X11 session file),
`usr/local/bin/sabyos-installed-fix` (`ensure_plasma_session` repairs
missing Plasma core packages in the background, restores the X11 session
file, fixes SDDM theme permissions and root-owned KDE config files in user
homes; invalid SDDM sessions fall back to Plasma; runs before
`ensure_login_sessions`), `usr/local/bin/sabyos-magnify` (rebuilt from
`src/magnify/main.cpp` with version 1.6.0.39), `etc/sabyos-release`,
`usr/share/sabyos/release-notes-1.6.0.txt`, `README.md`, `BUILD.md` and
`tools/build-update-feed.py`. The update feed keeps 664 files. The ISO
carries the new helpers only.

**Hotfix 39 (1.6.0.38) files for a rebuild:** no new packages in the ISO and
no live boot menu change. Copy the overlay as before. New files:
`usr/local/bin/sabyos-screenshot` (mode 0755, Python 3 + PyQt5) and
`usr/local/bin/sabyos-magnify` (mode 0755, C++17/Qt5 ELF built from
`src/magnify/main.cpp` + `compat.c` + `build.sh`; it links only
libQt5Widgets/Gui/Core/Network, libX11, libXext and libXcomposite, which
are already in the ISO), five desktop entries
(`sabyos-screenshot.desktop`, `sabyos-magnify.desktop` and the hidden
shortcut launchers `sabyos-magnify-in.desktop`, `sabyos-magnify-out.desktop`,
`sabyos-magnify-close.desktop`), `etc/skel/.config/openbox/lxde-rc.xml`
(copy of the Openbox config for new users) and the hicolor icons
`usr/share/icons/hicolor/{16x16,22x22,24x24,32x32,48x48,64x64,128x128,256x256,512x512}/apps/sabyos-screenshot.png`
and `sabyos-magnify.png` (18 PNG files). Changed files:
`etc/xdg/openbox/LXDE/rc.xml` (F10 and Print run
`/usr/local/bin/sabyos-screenshot`; `W-equal`, `W-minus` and `W-Escape`
run `sabyos-magnify --zoom-in`, `--zoom-out` and `--close`; `C-A-f`,
`C-A-l`, `C-A-d`, `C-A-m`, `C-A-i` and `C-A-minus` run the Windows 11
view, invert and 100% toggle commands),
`etc/xdg/kglobalshortcutsrc` and `etc/skel/.config/kglobalshortcutsrc`
(KDE shortcuts `[services][sabyos-screenshot.desktop]` `_launch=F10`,
`[services][sabyos-magnify-in.desktop]` `_launch=Meta+=`,
`[services][sabyos-magnify-out.desktop]` `_launch=Meta+-` and
`[services][sabyos-magnify-close.desktop]` `_launch=Meta+Esc`),
`usr/local/bin/sabyos-installed-fix` (`openbox_screenshot_fix` adds the F10
key and replaces `gnome-screenshot` in old user Openbox configs;
`openbox_magnify_fix` adds the three Meta keys; `fix_kglobalshortcuts` adds
the four KDE sections independently to existing user shortcut files;
`fix_xfce_magnify` adds the shortcuts with `xfconf-query` when Xfce is
installed; all run from `fix_user_home`), `usr/local/bin/sabyos-theme`
(`openbox_screenshot_fix` and `openbox_magnify_fix` run in
`update_openbox`), `usr/local/bin/sabyos-check-deps` (requires
`sabyos-screenshot` and `sabyos-magnify`), `usr/local/bin/sabyos-fingerprint`
(new `install-wip-driver` command builds the work-in-progress libfprint MR !588
driver for the FocalTech 2808:c652 USB reader; it is not part of the ISO
packages and needs Internet and build tools), `etc/X11/xorg.conf.d/50-sabyos-touchpad.conf`
and `usr/local/bin/sabyos-touchpad` (reverse scrolling on by default,
`ScrollPixelDistance` 30 for smooth scroll, new `reverse=on|off` alias),
`usr/local/bin/sabyos-installed-fix` (`upgrade_touchpad_conf` upgrades an old
unmarked sabyOS touchpad config once; `ensure_firefox_video_extension`
merges the Firefox policy, signature pref and XPI on installed systems),
`usr/local/bin/sabyos-settings` (rebuilt from
`src/settings/sabyos-settings.cpp`: Reverse scrolling label and hint),
`opt/firefox-developer-edition/distribution/policies.json` and
`etc/firefox/policies/policies.json` (now identical: ExtensionSettings for
`sabyos-video-downloader@sabyos.org` plus low-memory prefs),
`opt/firefox-developer-edition/sabyos.cfg` (`lockPref` for
`xpinstall.signatures.required` false), `usr/share/sabyos/firefox-extension/`
(manifest and XPI 1.0.1) and new
`opt/firefox-developer-edition/distribution/extensions/sabyos-video-downloader@sabyos.org.xpi`,
`etc/sabyos-release`, `usr/share/sabyos/release-notes-1.6.0.txt`, `README.md`,
`BUILD.md` and `tools/build-update-feed.py`. The source `src/magnify/` is in
the repo (not in the ISO). The update feed gains 27 files (664: images and
desktop entries are included as before). The ISO carries the two apps, the five
desktop entries, the 18 icons and the default Openbox config.

**Hotfix 37 (1.6.0.36) files for a rebuild:** no new packages in the ISO and
no live boot menu change. Copy the overlay as before. Changed files:
`usr/local/bin/sabyos-lockdown-ue4ss` (guarded copies of the stock
`ConsoleEnablerMod` and `CheatManagerEnablerMod` scripts, written after the
zip extraction or in place for an existing install; `_lua_fix_ok`,
`_lua_only_needed`, `_apply_lua_fix`, marker `lua_fix=1`, `status` fields
`lua_fix` and `lua_fix_version`; `--auto` patches an old install from the
helper itself without a zip download), `etc/sabyos-release` and the release
notes. The pinned zip `extras/ue4ss/UE4SS_v3.0.1-1012-gc838a8ac.zip` is
unchanged (sha256 `4cbb48e18d5d7d920df7c742a871749b725116241b7b9e33788e191e891a73ff`);
the update feed keeps 632 files. The ISO carries the new helper only.

**Hotfix 36 (1.6.0.35) files for a rebuild:** no new packages in the ISO and
no live boot menu change. Copy the overlay as before. New file:
`usr/local/bin/sabyos-lockdown-dexpatch` (mode 0755; Python 3 standard
library only; `status`, `help`). It finds the running LOCKDOWN Protocol
Wine process in `/proc`, stages `~/.local/share/DexLauncher/DexHelper.exe`
and `~/.local/share/DexPatch/dexpatch/DexPatch.dll` in the game's Proton
prefix and runs `wine64 C:\DexHelper.exe inject ...` without `LD_PRELOAD`
and `LD_AUDIT`. Changed files: `usr/local/bin/sabyos-lockdown-ue4ss` (zip
cache fallback to `~/.cache/sabyos/lockdown-ue4ss/` when
`/var/lib/sabyos/lockdown-ue4ss/` is not writable; temp fallback folder
is removed after the install; `status` shows `cached_zip.user_path` and
`user_exists`), `etc/xdg/openbox/LXDE/rc.xml`
(Client mouse bindings focus only an unfocused window; Steam menu click
fix), `usr/local/bin/sabyos-installed-fix` (`openbox_click_focus_fix`
applies the same to `~/.config/openbox/lxde-rc.xml` in `fix_openbox`),
`usr/local/bin/sabyos-theme` (`openbox_click_focus_fix` in `update_openbox`,
so `/etc/skel` and user configs written at login or theme switch get the
fixed Client mouse bindings), `usr/local/bin/sabyos-check-deps` (requires
`sabyos-lockdown-dexpatch`),
`etc/sabyos-release` and the release notes. The update feed gains one file
(632). The ISO carries the new helper only.

**Hotfix 35 (1.6.0.34) files for a rebuild:** no new packages in the ISO and
no live boot menu change. Copy the overlay as before. New file:
`usr/local/bin/sabyos-lockdown-ue4ss` (mode 0755; Python 3 standard library
only; `install [ZIP]`, `status`, `undo`, `--auto`). It installs the UE4SS
build `v3.0.1-1012-gc838a8ac` (`dwmapi.dll` + `ue4ss/`) into every LOCKDOWN
Protocol `Win64` folder and sets `"dwmapi"="native,builtin"` in
`[Software\Wine\DllOverrides]` of the game's Proton prefix `user.reg`
(`compatdata/2780980/pfx`). New folder `extras/ue4ss/` in the repository
(not in the ISO, not in the overlay): `UE4SS_v3.0.1-1012-gc838a8ac.zip`
(7,181,826 B, sha256 in `extras/ue4ss/README.md`), `LICENSE` (MIT) and
`README.md`. Installed systems download the zip from
`raw.githubusercontent.com/sg829569/sabyos/main/extras/ue4ss/` into
`/var/lib/sabyos/lockdown-ue4ss/`; the ISO has no room for the 7.2 MB zip.
Changed files: `usr/local/bin/sabyos-installed-fix` (new
`ensure_lockdown_ue4ss` starts `sabyos-lockdown-ue4ss --auto` in the
background at boot and after an update), `usr/local/bin/sabyos-check-deps`
(requires `sabyos-lockdown-ue4ss`), `etc/sabyos-release` and the release
notes. The update feed gains one file (631). The ISO carries the helper
only.

**Hotfix 34 (1.6.0.33) files for a rebuild:** no new packages in the ISO and
no live boot menu change. Copy the overlay as before. New file:
`usr/local/bin/sabyos-lockdown-fix` (mode 0755; Python 3 standard library
only; `status`, `undo`, `dx11`, `dx12`, `vulkan`, `--auto`). It writes
`DefaultGraphicsRHI=DefaultGraphicsRHI_Vulkan` into the LOCKDOWN Protocol
saved `Engine.ini` of Steam/Proton and sabyOS Wine profiles and keeps the
old file as `Engine.ini.sabyos-backup`. Changed files:
`usr/local/bin/sabyos-installed-fix` (new `ensure_lockdown_vulkan` runs
`sabyos-lockdown-fix --auto` at boot and after an update),
`usr/local/bin/sabyos-check-deps` (requires `sabyos-lockdown-fix`),
`etc/sabyos-release` and the release notes. The ISO carries the helper;
installed systems get it through the update feed.

**Hotfix 33 (1.6.0.32) files for a rebuild:** no new packages in the ISO and
no live boot menu change. Copy the overlay as before. New files:
`usr/local/bin/sabyos-game-meta` (mode 0755; Python 3 standard library,
ctypes libX11 and GdkPixbuf through PyGObject, both already in the ISO),
`usr/lib/sabyos/sabyos-meta-agent.exe` (48,640 bytes, 32-bit Windows PE,
sha256 `b09772740bd0c3c09b1c2cc81b629dbf1693228b63a2c4770f06d19acb2e1ec7`,
built with `i686-w64-mingw32-gcc-win32 -Os -s -mwindows` from
`src/meta/sabyos-meta-agent.c`) and `src/meta/metatest.c` (test program, not
in the ISO). Changed files: `usr/local/bin/sabyos-compositor` (new lease
commands `acquire TOKEN`, `release TOKEN`, `stop`; the old start behaviour
is kept; xcompmgr stops only when this helper started it and no lease is
left), `usr/local/bin/sabyos-win-runner` (overlay apps always switch to
GE-Proton 11-19 + umu when installed, also from sabyWine/Proton; compositor
leases; game meta auto-detect, agent/bridge start and cleanup in the Proton
and Wine branches; new `--meta`, `--no-meta` flags and `SABYOS_META`),
`usr/local/bin/sabyos-fingerprint` (SPI/eSPI/HID/I2C/ACPI scan, ELAN SPI
support table, `builtin_readers` in `status`, new `detect` and `prepare`
commands; `usb_readers` also contains built-in entries with empty `id` and
`built_in: true`), `usr/local/bin/sabyos-lowram` (stamp
`lowram-1.6.0.32`; stops and runtime-masks `bluetooth.service` when
`/sys/class/bluetooth/hci*` is missing; sets `IconsOnly=1` and
`tooltips=0` in LXPanel panel copies under `/etc/skel` and `/home/*`; per
user stamp loop), `etc/xdg/lxpanel/LXDE/panels/panel` (`tooltips=0`,
`IconsOnly=1`), `usr/local/bin/sabyos-installed-fix`
(`ensure_fingerprint_spi` runs `sabyos-fingerprint prepare` on installed
systems with an ELAN SPI sensor, 10 minutes between tries; the
`ensure_fingerprint_support` install command also runs `prepare`),
`usr/local/bin/sabyos-check-deps` (requires `sabyos-compositor`,
`sabyos-game-meta`, `/usr/lib/sabyos/sabyos-meta-agent.exe`),
`usr/local/bin/sabyos-settings` (rebuilt: 375,656 bytes, sha256
`3e0d1893b5160db0c906d3b79b824b7aa807267a5e6fdad0412cc4c446c37af1`; host
g++ 13.3 with Debian 12 `qtbase5-dev` 5.15.8 headers and libraries from a
private sysroot, `CPATH`, `QT_INC`, `QT_LIBDIRS`, `QT_RPATHLINK` and
`src/settings/build.sh`; the Fingerprint page now reads `builtin_readers`
and shows detect/prepare hints), `etc/sabyos-release` and the release
notes. Unity transparency needs GE-Proton 11-19 and umu-launcher from the
Store extension; the ISO's `libfprint-2-2` 1.94.5 already contains the
`elanspi` driver and the `70-libfprint-2.rules` udev rule, and `spidev` is
built into the kernel. The game meta bridge was tested with a stand-in
Windows program, not with the real Myths of Yamaha mod; its Proton branch
was not run because GE-Proton is not in the ISO.

**Permissions:** `build-iso.sh` runs `tools/fix-permissions.sh
/path/to/chroot` automatically before packing (run it by hand if you pack
the squashfs yourself). It makes folders 755, restores the setuid root bit
(4755) on `sudo`, `pkexec`, `su`, `passwd`, `mount`, `fusermount3`, `slock`
and the other helpers, and makes `sudoers`/polkit files 440. It also marks
`wine32` and `winetricks` executable. Without this, folders stay at mode
700, `sudo` fails with "must be owned by uid 0 and have the setuid bit
set", Calamares cannot start, and the live ISO stops at a black screen with
only a cursor (sddm and the live user cannot start the session).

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
`boot/grub/grub.cfg` and `isolinux/isolinux.cfg` have the "Live - KDE
Plasma", "Live - LXDE Low-end gaming", "Low RAM mode", "Safe graphics" and
"Live - KDE Plasma, keep changes on USB", "Live - LXDE, keep changes on USB",
"Low RAM mode", "Safe graphics", "Recovery - repair sabyOS, Windows and partitions",
"Recovery - safe graphics, repair tools" and "Boot from local drive" entries. Both menus wait 2 seconds.

## 4. Build the ISO

```bash
./build-iso.sh /path/to/chroot /path/to/stage sabyOS-1.6.0-amd64.iso
ls -l sabyOS-1.6.0-amd64.iso   # must be < 1,500,000,000 bytes
```

The script packs the rootfs to `live/filesystem.squashfs`. Hotfix 20 ISOs use
gzip compression at level 9 (`mksquashfs ... -comp gzip -Xcompression-level 9 -b 1M`),
which is faster to build than XZ and keeps the ISO under 1.5 GB. `xorriso` makes a
hybrid ISO that boots on BIOS (ISOLINUX) and UEFI (GRUB). The result is about
1.4 GB and fits on a 1.5 GB USB drive.

Write it to a USB stick with `dd if=sabyOS-1.6.0-amd64.iso of=/dev/sdX
bs=4M status=progress oflag=sync` (replace `/dev/sdX` with your USB device).

### Chromebook Recovery Utility (.bin)

The Chromebook Recovery Utility only shows `.bin` files (and `.zip` files with
one image inside). After `build-iso.sh` makes the ISO, make the `.bin` copy:

```bash
tools/make-cru-image sabyOS-1.6.0-amd64.iso --zip
```

The tool checks that the ISO is a hybrid BIOS/UEFI image (ISO 9660, MBR boot
signature and GPT header), copies the bytes without changes and prints the
SHA-256 (same as the ISO). Upload `sabyOS-1.6.0-amd64.iso`,
`sabyOS-1.6.0-amd64.bin` (and `sabyOS-1.6.0-amd64-cru.zip` if you want) to the
release. The Hotfix 20 rebuild workflow uploads the `.iso` and the `.bin`.
The `.bin` and the Utility only make the USB stick (or SD card). Installing
sabyOS on a Chromebook's internal disk needs MrChromebox firmware: see
"Install sabyOS on a Chromebook" in [README.md](README.md).

## 5. Publish a hotfix (no USB flash)

See [updates/README.md](updates/README.md). In short: test on beta first,
then promote to stable.

```bash
# 1. Test hotfix on beta
scripts/make-update --channel beta 1.1.1-beta1 \
    "Fix notes for testers" overlay/usr/local/bin/some-file
git add updates/beta && git commit -m "Beta hotfix 1.1.1-beta1" && git push

# 2. After testing, publish to stable
scripts/make-update --channel stable 1.1.1 \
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

# Building sabyOS 1.0.0 from source

The ISO is built on Debian 12 (bookworm) amd64 as root. The root filesystem
is made with `debootstrap`, the `overlay/` tree is copied into it, then the
rootfs is packed to squashfs (XZ) and assembled into a hybrid BIOS/UEFI ISO.

## 1. Base system

```bash
debootstrap --arch=amd64 --include=systemd,systemd-sysv,locales,tzdata,ca-certificates \
    bookworm /path/to/chroot http://deb.debian.org/debian
```

Add `contrib non-free non-free-firmware` to the apt sources (needed for
firmware and some packages), then install the sabyOS package set inside the
chroot:

```bash
apt-get update
apt-get install -y --no-install-recommends \
  kde-plasma-desktop plasma-workspace plasma-discover plasma-discover-backend-flatpak \
  kwin-x11 kwin-decoration-oxygen systemsettings dolphin konsole kdialog \
  kio-extras kio-admin gvfs-backends fonts-ubuntu papirus-icon-theme \
  calamares calamares-settings-debian \
  live-boot live-config live-config-systemd live-tools live-task-localisation \
  grub-common grub-pc-bin grub-efi-amd64-bin grub2-common \
  efibootmgr dosfstools mtools os-prober ntfs-3g \
  xserver-xorg-core xserver-xorg-video-* xserver-xorg-video-vmware xinit x11-xserver-utils \
  open-vm-tools open-vm-tools-desktop \
  sddm sddm-theme-debian-breeze \
  plymouth plymouth-themes \
  mesa-utils libgl1-mesa-dri libglx-mesa0 libegl-mesa0 libgbm1 libvulkan1 \
  mesa-vulkan-drivers firmware-linux firmware-linux-nonfree \
  firmware-amd-graphics firmware-iwlwifi firmware-realtek \
  wine64 wine winetricks \
  flatpak zram-tools earlyoom \
  qps curl
```

Notes:

- **Firefox Developer Edition** is not in Debian. Download the Linux x64
  tarball from Mozilla and unpack it to `/opt/firefox-developer-edition`.
  The overlay adds the launcher, icon and default preferences. Purge
  `firefox-esr` if it was installed by the desktop task.
- `wine64` is 64-bit only. 32-bit Windows programs need `wine32` (i386
  multiarch), which is left out to keep the ISO under 1 GB.
- The config in `overlay/etc/xdg/mimeapps.list` and
  `overlay/usr/share/applications/` registers `.exe`, `.msi`, `.bat`, `.cmd`,
  `.deb` and `.AppImage`.
- **VMware support**: `open-vm-tools` and `open-vm-tools-desktop` add the
  VMware guest service, clipboard, drag and drop and screen resize.
  `xserver-xorg-video-vmware` adds the X11 display driver. The Debian 12
  kernel already contains `vmwgfx` (3D display) and `vmxnet3` (network).
- Add the Flathub remote as a system remote:
  `flatpak remote-add --if-not-exists --system flathub /usr/share/sabyos/flathub.flatpakrepo`

## 2. Apply the overlay and theme

```bash
# Build the classic green wallpaper files (needs python3-pil and Pillow).
python3 tools/make-wallpaper.py
cp -a overlay/. /path/to/chroot/
chmod +x /path/to/chroot/usr/local/bin/sabyos-* \
         /path/to/chroot/usr/share/sabyos/gaming-setup.sh
```

`tools/make-wallpaper.py` reads `artwork/wallpaper.jpg` and writes the
1920x1080 and 3840x2160 wallpapers, the Plasma previews, the login background,
the Calamares welcome and slide pictures and the GRUB background.

Run `tools/theme-setup.sh` inside the chroot. It builds the
`saby-dark-green` Plasma style, recolors Papirus folders green, brands
Calamares, generates en_US.UTF-8 and sets the Plymouth theme.

```bash
cp tools/theme-setup.sh /path/to/chroot/usr/local/bin/sabyos-theme-setup
chroot /path/to/chroot /usr/local/bin/sabyos-theme-setup
```

Enable the sabyOS services inside the chroot:

```bash
systemctl enable sabyos-lowram.service sabyos-windows-drive.service \
                 zramswap.service earlyoom.service open-vm-tools.service
systemctl enable --now sabyos-update-check.timer   # in a booted system
```

Also set `/etc/initramfs-tools/initramfs.conf` to `COMPRESS=gzip` and run
`update-initramfs -u -k $(uname -r)` inside the chroot. The gzip initrd boots
on more machines than the default XZ initrd.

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
"Safe graphics" and "Boot from local drive" entries.

## 4. Build the ISO

```bash
./build-iso.sh /path/to/chroot /path/to/stage sabyOS-1.0.0-amd64.iso
```

The script packs the rootfs to `live/filesystem.squashfs` with XZ compression
and calls `xorriso` to make a hybrid ISO that boots on BIOS (ISOLINUX) and
UEFI (GRUB). The result is about 900 MB and fits on a 1 GB USB drive.

Write it to a USB stick with `dd if=sabyOS-1.0.0-amd64.iso of=/dev/sdX
bs=4M status=progress oflag=sync` (replace `/dev/sdX` with your USB device).

## 5. Publish a hotfix (no USB flash)

See [updates/README.md](updates/README.md). In short:

```bash
python3 scripts/make-update.py 1.0.1 "Fix notes" overlay/usr/local/bin/some-file
git add updates && git commit -m "Update 1.0.1" && git push
```

Installed systems pick it up from the sabyOS Update app or
`sabyos-update --apply`.

## 6. Overrides folder

`overrides/` is kept for quick changes from the GitHub web editor. Each file
under `overrides/` is copied to the same path on the system by
`scripts/apply-overrides.sh /path/to/chroot`, then rebuild the ISO. The
workflow `.github/workflows/validate-overrides.yml` checks paths on push.

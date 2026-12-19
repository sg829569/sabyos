<p align="center">
  <img src="artwork/sabyos-logo.svg" width="96" alt="sabyOS logo">
</p>

# sabyOS 1.0.0 "Green Bloom"

A full Linux operating system with a Windows 11 style desktop, a classic
Windows Me style green background, a dark green theme, and a small download
that fits on a 1 GB USB drive. It starts as a live desktop straight from the
USB stick and can also install itself to the hard drive. It is built on
Debian 12 (bookworm) with KDE Plasma 5.27. It also runs in VMware.

**No web app and no browser wrapper.** sabyOS is a native Linux system. Every
part of the desktop, the apps, the Store, the installer and the updater are
normal Linux programs. Nothing runs in a web page.

---

## What it looks like

![sabyOS 1.0.0 live desktop](screenshots/desktop.webp)

![sabyOS classic green wallpaper](artwork/wallpaper.jpg)

- Windows 11 style desktop: one centered bottom taskbar with the Start button,
  pinned apps, running apps, and a system tray and clock on the right
- Classic green background (from the supplied Windows Me wallpaper picture) on
  the desktop, login screen, installer and boot menu. The 4:3 picture is
  kept in full and the sides are extended to fill a widescreen display
- Dark green theme everywhere: green folders, green Plasma style, green login
  screen, boot splash and installer
- Sharp corners on windows, menus, buttons and dialogs (no rounded edges)
- Ubuntu font for the whole system (Ubuntu Mono for fixed-width text)

## What it can do

### Everyday desktop
- Web browsing with **Firefox Developer Edition** (the default browser)
- Files with **Dolphin**, terminal with **Konsole**, settings with **System
  Settings**
- **Ubuntu font**, dark green look and sharp edges are set for every new user
- **sabyOS Store**: open it to install thousands of apps and games from
  Flathub with one click (no terminal needed)
- **Task Manager**: click the Task Manager icon on the taskbar, or press
  **Ctrl + Shift + Esc**, to see running programs and memory use and close
  stuck apps
- **Low RAM mode**: turns on by itself when the PC has less than 4 GB of RAM
  (there is also a "Low RAM mode" entry in the boot menu). It turns off
  transparency, blur, animations and file indexing, and adds compressed swap
  (zram) and an out-of-memory helper so old laptops stay usable

### Windows apps and files
- Open **`.exe`**, **`.msi`**, **`.bat`** and **`.cmd`** files from the file
  manager or the "Run Windows App" icon. They run with **Wine 64-bit**
  (Wine 8.0), with "Wine Configuration" and "Winetricks" included
- This works for **64-bit Windows programs**. 32-bit Windows programs need
  wine32, which is not included because it would not fit on a 1 GB USB drive
- Open **`.deb`** packages with the "Install .deb Package" app. It uses apt
  and asks for your password, then installs the package and its dependencies
- Open **`.AppImage`** files. sabyOS makes them executable and runs them, or
  adds them to the applications menu
- There is no web app in this system. All of these are native Linux tools

### Games
- **Steam and Proton Setup** (in the Start menu) installs Steam from Flathub.
  In Steam, turn on *Settings > Compatibility > Enable Steam Play for all
  titles* to run Windows games with Proton
- **Portal** and **Portal 2** have native Linux versions in Steam. They run
  without Proton. A Vulkan driver (Mesa) and 3D drivers for Intel, AMD and
  NVIDIA cards (open-source) are included
- **LOCKDOWN Protocol** is a Windows game, so it runs through Steam Play
  (Proton). UE4SS Lua mods work under Proton: put the UE4SS files in the
  game's `Win64` folder where `LOCKDOWNProtocol.exe` lives and add this to
  the game's Launch Options in Steam:

      WINEDLLOVERRIDES="dwmapi=n,b" %command%

  (use the name of the proxy DLL in your UE4SS folder, for example
  `dwmapi`, `xinput1_3` or `version`)
- Other games from the Steam profile
  <https://steamcommunity.com/id/Jr-steam_404/games/?tab=all> run the same
  way: Linux games natively, Windows games through Proton. Games that need
  anti-cheat (Easy Anti-Cheat, BattlEye) do not run on Linux
- The Store and Steam need internet access. Steam downloads about 1 GB the
  first time

### Windows drive and dual-boot
- **Live desktop**: at boot sabyOS looks for NTFS drives that contain a
  Windows install. It mounts them **read-only** under
  `/media/sabyos/Windows` and puts a **Windows C: Drive** icon on the desktop.
  Open it with Dolphin to copy your files out of Windows before installing.
  sabyOS never writes to the Windows drive in live mode
- **Install next to Windows**: the installer has "Install alongside" and
  "Manual partitioning". Windows stays on the disk and GRUB shows a menu with
  both **sabyOS** and **Windows** at boot. `os-prober`, `ntfs-3g`, GRUB and
  EFI tools are included for this
- Keep Windows installed first. Shrink the Windows partition from Windows
  Disk Management to leave free space, then boot sabyOS and use "Install
  alongside"
- For Windows laptops, turn off **Secure Boot** in the firmware settings
  before booting the USB (the boot loader is not signed)

### VMware
- **VMware Workstation, Player, Fusion and ESXi** work with the open VMware
  guest drivers that are included: `open-vm-tools`,
  `open-vm-tools-desktop` and the X11 `vmware` display driver, plus the
  `vmwgfx` graphics and `vmxnet3` network drivers from the Debian 12 kernel
- Clipboard copy and paste, drag and drop between host and guest, automatic
  screen resize for the desktop, time sync and clean shutdown work when
  `open-vm-tools.service` is enabled (it is enabled in this ISO)
- Make a new virtual machine and choose **Linux > Debian 12 64-bit** (or
  **Other Linux 6.x kernel 64-bit**). Give it at least 2 GB of RAM and 20 GB
  of disk. Attach the sabyOS ISO and start the virtual machine
- Turn on **Accelerate 3D graphics** in the virtual machine settings for
  smoother Plasma and games. Secure Boot must stay off
- Shared folders can be mounted in a terminal with
  `sudo vmhgfs-fuse .host:/ /mnt/hgfs -o allow_other` after you turn on a
  shared folder in the VMware settings
- If you installed an older sabyOS build, run
  `sudo apt install open-vm-tools open-vm-tools-desktop xserver-xorg-video-vmware`
  and `sudo systemctl enable --now open-vm-tools` once

### Updates without reflashing the USB
- **sabyOS Update** in the Start menu checks the public GitHub repository for
  a newer version or hotfix, shows the release notes, and installs it with
  one click. You do not need to flash the USB again
- A background timer checks for updates every day
- In a terminal: `sabyos-update --check`, `sabyos-update --apply`, or
  `sabyos-update --full` (also installs Debian package updates)
- The sabyOS Store / Discover can also install Debian system updates
- How updates are published is in [updates/README.md](updates/README.md)

### Installer
- **Install sabyOS** (desktop icon, Start menu or the installer icon on the
  taskbar) starts the Calamares installer with sabyOS branding. It supports
  BIOS and UEFI boot, whole disk or alongside Windows, and asks for your user
  name and password

## What it cannot do (yet)

- 32-bit Windows programs and 32-bit Linux Steam games are not included
  (wine32 and 32-bit Steam libraries are left out to stay under 1 GB)
- Games with kernel anti-cheat (Easy Anti-Cheat, BattlEye) do not run
- The closed-source NVIDIA driver is not included. NVIDIA cards use the
  open-source `nouveau` driver, which works for the desktop but is slow for
  many 3D games
- Secure Boot must be turned off
- The Store, Steam and updates need an internet connection
- sabyOS Update installs the overlay files listed in the update feed and
  Debian package updates. It is not a rolling release like Arch
- Printing, Bluetooth audio and some laptop fingerprint readers are basic
  Debian defaults and are not tested
- The live ISO is not stored in this git repository (it is about 890 MB, under 1 GB).
  Build it from the source with the steps in [BUILD.md](BUILD.md)

## Tested and not tested

Tested in a virtual machine (QEMU/KVM):

- Live boot on BIOS (2 GB RAM) and UEFI (4.5 GB RAM)
- Live boot of the build with the supplied Windows Me green wallpaper and
  the VMware guest packages (BIOS, 3 GB RAM)
- Low RAM mode turns on at 2 GB RAM and stays off at 4.5 GB RAM
- Desktop layout, Start menu, dark green theme, Ubuntu font, sharp corners
- Firefox Developer Edition, sabyOS Store (Flathub catalog)
- Wine 8.0 opens 64-bit Windows Notepad
- Calamares installer opens with sabyOS branding
- Task Manager opens from the taskbar and with Ctrl + Shift + Esc
- A Windows NTFS disk is mounted read-only and appears as "Windows C: Drive"
- sabyOS Update reports "up to date"
- File types are mapped for `.exe`, `.msi`, `.bat`, `.cmd`, `.deb` and
  `.AppImage`

Not tested end-to-end yet:

- Completing a full disk install and booting sabyOS and Windows from the GRUB
  menu (the installer, GRUB, `os-prober` and `ntfs-3g` are included and
  configured, but the full install was not finished in the test machine)
- Downloading and installing a real `.deb` or `.AppImage` from the file manager
- Installing and running a game in Steam / Proton, including UE4SS mods
- Booting inside VMware and checking clipboard, drag and drop and screen
  resize there (the guest drivers are installed and enabled, but VMware was
  not available in the test machine)
- Writing the ISO to a physical 1 GB USB drive
- Real Wi-Fi, printer, Bluetooth and laptop GPU hardware

## Project layout

- `artwork/` - SVG sources for the logo and icons, and the classic green
  wallpaper (`wallpaper.jpg`, the supplied 640x480 picture)
- `overlay/` - files copied into the Debian root filesystem (`/etc`, `/usr`,
  `/home/user` skeleton)
- `iso/` - GRUB and ISOLINUX configs and themes (boot binaries are not in git)
- `firefox/` - Firefox Developer Edition default preferences
- `tools/` - in-rootfs green theme setup script and `make-wallpaper.py`, which
  builds all background sizes from the source picture
- `updates/` - remote update feed read by sabyOS Update
- `scripts/` - update manifest builder and override helper
- `overrides/` - sample override folder for quick changes from GitHub web
- `build-iso.sh` - packs the rootfs to squashfs and builds the hybrid ISO
- `screenshots/` - the live desktop screenshot used in this README
- `BUILD.md` - full build instructions

The repository holds the source, configuration, scripts and SVG artwork.
Large generated files are not stored in git: the rendered PNG artwork and
icons, the syslinux/GRUB boot binaries and the ISO itself. The green Plasma
theme is rebuilt with `tools/theme-setup.sh` from the installed KDE theme,
and [BUILD.md](BUILD.md) describes the full ISO build.

## Repository

<https://github.com/sg829569/sabyos>

The repository is public so sabyOS Update can read the update feed. Use
GitHub Issues to report bugs or ask for features.

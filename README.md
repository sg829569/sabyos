<p align="center">
  <img src="artwork/sabyos-logo.svg" width="96" alt="sabyOS logo">
</p>

# sabyOS 1.1.0 "Green Bloom"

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

![sabyOS 1.1.0 live desktop](screenshots/desktop.webp)

![sabyOS classic green wallpaper](artwork/wallpaper.jpg)

![Windows 11 style Task Manager](screenshots/task-manager.png)

## New in 1.1.0

- **Ubuntu font everywhere.** Fontconfig, KDE Plasma, Qt, GTK 2/3/4, SDDM,
  Calamares, the sabyOS Store and the Update app use Ubuntu (Ubuntu Mono for
  fixed-width text) as a strong first choice. If Ubuntu has no glyph, such as
  CJK or emoji, the normal fallback font is still used
- **Live password is now `poyo_tesing404`.** This password is only for the
  live USB session. It is shown on the live lock screen. When sabyOS is
  installed to a disk, the installer asks you to make your own user name and
  password, and the live account is not copied to the installed system
- **Installer can run on 800 MB of RAM.** The Calamares welcome check now
  needs 0.5 GB RAM (not 1 GB) and 8 GB storage (not 10 GB). Low RAM mode turns
  on below 8 GB, uses zram swap and turns off heavy desktop services on very
  small machines (under 1.2 GB RAM)
- **Fixed installer failures.** added the missing `locales` package and
  `/etc/locale.gen` (Calamares needs `locale-gen` to finish an install), kept
  `/var/cache/debconf` in the installed system so apt and dpkg keep working,
  only purged Wine package names that are really installed, trimmed the
  live-package removal list to packages that exist, restored `/etc/fstab`
  with a trap even if the installer window is closed, and removed the live
  "Install sabyOS" desktop icon after install
- **Xbox 360 style installer.** Carbon black, brushed silver and glossy green
  blade look with rounded green buttons, a new glossy green "S" orb logo,
  new welcome and slide artwork and new installer icons. The Ubuntu font is
  used on every installer screen
- **New sabyOS Store app.** A native Qt 5 app with the sabyOS Green Bloom
  look: sidebar, featured banner, search, categories, app cards with icons,
  install buttons and progress, an Installed view, a button for sabyOS
  Update and a button for KDE Discover (full Flathub catalogue). It installs
  curated Debian packages and Flathub apps with one click
- **Update channels and rollback.** Choose **stable** (tested releases,
  default) or **beta** (hotfixes and test updates first). The Update app and
  `sabyos-update` save a rollback snapshot before every update. **Roll back**
  restores the previous version and its files, or you can go back to a
  specific version. See [Updates without reflashing](#updates-without-reflashing-the-usb)
- **Drive requirement for new installs:** install media now fits the same
  1 GB USB limit; the new ISO is sabyOS 1.1.0

## What changed in 1.0.0

- **Fixed the installer and sudo.** `sudo`, `pkexec` and `su` keep their
  setuid root bits in the live and installed system, so `sudo apt update`
  works and the Calamares installer opens and installs normally
- **Windows-style boot screen.** A new Plymouth theme shows the sabyOS logo
  and a spinning Windows-style circle on the classic green background
- **Lock screen.** The sabyOS lock screen shows at boot before the desktop.
  Press **Meta + L** to lock at any time. It also locks after 10 minutes idle
  and when the PC wakes from sleep. On the live USB the password is
  `poyo_tesing404` (shown on the lock screen); after install, sign in with
  your own password from the installer
- **Windows-style window buttons.** Minimize, maximize and close buttons are
  on the right side of every window title bar
- **Sound works at boot.** sabyOS starts with the sound card unmuted at 85%
  volume so the desktop does not look broken
- **Faster boot.** Boot menu wait is 3 seconds, the boot splash wait is 2
  seconds, non-essential services are disabled and the desktop starts after
  the network is ready instead of waiting for it
- **Lighter desktop.** Most desktop effects (blur, sliding popups, wiggling
  windows, window fade and scale animations) and file indexing are off by
  default, and Low RAM mode now turns on below 8 GB of RAM. This keeps RAM
  and CPU use low on normal laptops
- **Latest Wine 11.** Wine 11.0.0.0 from WineHQ with 64-bit Windows support
  (the same 64-bit limit as earlier builds so the ISO stays under 1 GB),
  plus the latest Winetricks script
- **Plug and Play drivers.** A new `sabyos-pnp` service detects the platform
  (Lenovo laptop, AMD GPU/audio/GPIO/I2C/SMBus, Intel/Realtek/Atheros Wi-Fi,
  VMware, VirtualBox, QEMU, Hyper-V) and loads the matching Linux kernel
  modules and firmware. Live boot installs missing packages into RAM
  (temporary, lost at reboot). Installed sabyOS installs them to disk
  (permanent)
- **Firefox video downloader.** Right-click a YouTube (or other yt-dlp site)
  video and choose **Download video with sabyOS**. It uses the included
  `yt-dlp` and `ffmpeg` and saves the best MP4 (up to 1080p) to `~/Videos`
- **Windows 11 style Task Manager.** Dark, simple and arranged like Windows
  11: Processes, Performance, App history, Startup apps, Users, Details and
  Services
- **Small installed OS with a component chooser.** The installer now has an
  "Apps and features" page. Tick Wine, LibreOffice, Steam/gaming tools,
  developer tools or VLC, or leave them unticked. Unticked Wine is removed
  from the installed system, which saves about 850 MB of disk space. Live-only
  files and caches are cleaned after install
- **Live system is up to date.** The image is built from upgraded Debian 12
  packages and current Firefox Developer Edition, Wine 11 and yt-dlp
- **Fixed the "Install sabyOS" icon and Firefox link.** They open the
  installer with the `sabyos://install` URI handler instead of asking Firefox
  to download a `.desktop` file
- **Ubuntu font is the system default** for desktop, apps and fixed-width text
- **Clean desktop.** New desktops show only sabyOS icons (Install sabyOS,
  sabyOS Store and, when a Windows drive is found, Windows C: Drive)
- **No build leftovers.** `/debootstrap`, `/workspace`, apt caches, package
  lists, docs, man pages and build scripts are removed from the ISO rootfs

## What it can do

### Everyday desktop
- Web browsing with **Firefox Developer Edition** (the default browser)
- Files with **Dolphin**, terminal with **Konsole**, settings with **System
  Settings**
- **Ubuntu font**, dark green look and sharp edges are set for every new user
- **sabyOS Store**: a native, Green Bloom themed store. It lists featured
  apps, games, creative tools, developer tools and system tools. Click
  Install to install a Debian package or a Flathub app with one click. Use
  **Open Discover** inside the Store for the full Flathub catalogue
- **Task Manager**: click the Task Manager icon on the taskbar, or press
  **Ctrl + Shift + Esc**, to see running programs and memory use and close
  stuck apps
- **Low RAM mode**: turns on by itself when the PC has less than 8 GB of RAM
  (there is also a "Low RAM mode" entry in the boot menu). The installer
  check and low-memory tuning allow a PC with 800 MB of RAM. On very small
  machines (under 1.2 GB RAM) zram swap is used eagerly and background
  services are stopped
- **Lock screen**: shown at boot, **Meta + L**, or after 10 minutes idle. The
  live USB password is `poyo_tesing404`. Installed systems use the password
  chosen during install

### Plug and Play drivers
- `sabyos-pnp` reads the computer vendor/model (DMI), PCI/USB IDs and ACPI IDs
  at boot. It matches them to Linux kernel modules and Debian firmware
  packages, loads the modules and installs missing packages when the network
  is up
- **Temporary drivers (live boot):** packages go into the RAM overlay. They
  work for this live session and disappear at reboot
- **Permanent drivers (installed OS):** the same helper installs packages to
  the installed system's disk, so drivers stay after reboot
- Run `sabyos-pnp detect` in a terminal to see the detected platform,
  hardware and driver status. `sudo sabyos-pnp fix` installs missing packages
  now
- **About the supplied Windows drivers:** the attached Lenovo, AMD Display
  and SmallDrivers packages contain Windows kernel drivers (`.sys`, `.inf`,
  `.dll`). Linux cannot load Windows kernel drivers, and decompiling them
  does not make them run in the Linux kernel. sabyOS instead reads the
  hardware IDs from those packages (for example AMD Radeon Picasso
  `1002:15d8`, AMD HDMI audio `1002:15de`, AMD GPIO/I2C/SMBus controllers,
  Lenovo 20QF laptop, Realtek `10ec:8168`) and uses the native Linux
  equivalents: `amdgpu`, `snd_hda_intel`, `pinctrl-amd`, `i2c-designware-platform`,
  `i2c-piix4`, `ideapad_laptop`/`thinkpad_acpi`, `r8169`, Mesa and the AMD
  firmware. These drivers are included or installed on demand by `sabyos-pnp`

### Windows apps and files
- Open **`.exe`**, **`.msi`**, **`.bat`** and **`.cmd`** files from the file
  manager or the "Run Windows App" icon. They run with **Wine 11**
  (WineHQ 11.0.0.0) for **64-bit Windows programs**, with "Wine
  Configuration" and "Winetricks" included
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
- **sabyOS Update** in the Start menu (and the **sabyOS Update** button in
  sabyOS Store) checks the public GitHub repository for a newer version on
  your channel, shows the release notes, and installs it with one click. You
  do not need to flash the USB again
- **Two channels.** `stable` is for normal users and gets tested releases.
  `beta` gets hotfixes and test updates first. The channel is saved in
  `/etc/sabyos/update.conf`; choose it in the Update app or with
  `sudo sabyos-update --channel beta` / `--channel stable`
- **Rollback.** Before an update changes any file, the old files and
  `/etc/sabyos-release` are saved under `/var/lib/sabyos-updates/backups/`.
  Roll back the last update in the Update app, or use
  `sudo sabyos-update --rollback`. To go back to a specific version, use
  `sudo sabyos-update --rollback 1.1.0`. `sabyos-update --history` shows the
  saved snapshots. If an update fails halfway, the old files are put back at
  once and the version number does not change
- A background timer checks for updates every day on machines with enough
  RAM. In a terminal: `sabyos-update --check`, `sudo sabyos-update --apply`,
  `sabyos-update --history`, `sabyos-update --rollback [VERSION]`, or
  `sabyos-update --full` (also installs Debian package updates)
- How to publish a beta hotfix and then promote it to stable is in
  [updates/README.md](updates/README.md)

### Installer
- **Install sabyOS** (desktop icon, Start menu or the installer icon on the
  taskbar) starts the Xbox 360 style Calamares installer. It supports BIOS
  and UEFI boot, whole disk or alongside Windows, and asks for your own user
  name and password for the installed system
- The installer check accepts **800 MB of RAM** and 8 GB of disk. The
  "Apps and features" page lets you choose optional components so the
  installed system stays small. Do not tick optional apps for the smallest
  install

## What it cannot do (yet)

- 32-bit Windows programs are not supported. The image keeps Wine 11
  64-bit (plus the small 32-bit startup pieces Wine needs) to stay under the
  1 GB ISO size
- Windows kernel drivers (`.sys`) cannot run in Linux. sabyOS maps the
  hardware to native Linux drivers instead
- Games with kernel anti-cheat (Easy Anti-Cheat, BattlEye) do not run
- The closed-source NVIDIA driver is not included. NVIDIA cards use the
  open-source `nouveau` driver, which works for the desktop but is slow for
  many 3D games
- Secure Boot must be turned off
- The Store, Steam, option installs in the installer and updates need an
  internet connection
- sabyOS Update installs the overlay files listed in the update feed and
  Debian package updates. It is not a rolling release like Arch. Rollback
  restores files changed by sabyOS updates; it does not roll back Debian
  packages installed by `apt`
- The sabyOS Store catalogue is a curated list. Use **Open Discover** in the
  Store for the full Flathub catalogue
- Printing, Bluetooth audio and some laptop fingerprint readers are basic
  Debian defaults and are not tested
- The live ISO is not stored in this git repository (it is under 1 GB).
  Build it from the source with the steps in [BUILD.md](BUILD.md)

## Tested and not tested

Tested in a virtual machine (QEMU/KVM) with this build:

- Live ISO boot on BIOS with 3 GB RAM: Windows-style boot splash, sabyOS
  lock/login screen with the `live` password hint, login, and desktop
- Lock screen with Meta + L and unlock with the `live` password
- Desktop shows only the sabyOS icons (Install sabyOS, sabyOS Store)
- Ubuntu font is the default (`fc-match sans-serif`)
- Task Manager opens with Ctrl + Shift + Esc and looks like Windows 11
- Minimize, maximize and close buttons are on the right side of windows
- `sudo` is setuid root and works without errors (`sudo -n true` passes)
- The installer opens from the desktop launcher and from the `sabyos://install`
  link handler (`sabyos-uri sabyos://install`). Calamares shows the sabyOS
  branding and the Apps and features page, then stops at the minimum
  requirements check because the test VM has no disk
- `x-scheme-handler/sabyos` maps to `sabyos-uri.desktop`, and the Firefox
  default preferences and policy include the external `sabyos` protocol handler
- Sound starts unmuted at 85% (`amixer` shows Master Playback 85% [on])
- Wine 11.0.0.0 prints `wine-11.0` and runs a 64-bit Windows program headless
- `sabyos-pnp detect` detects QEMU/KVM, lists the hardware, modules and
  packages, and reports live boot mode (temporary drivers in RAM)
- Low RAM mode turns on with 3 GB RAM; `systemctl --failed` shows no failures
- Live boot on BIOS (2 GB RAM) and UEFI (4.5 GB RAM) in earlier builds
- Desktop layout, Start menu, dark green theme, sharp corners
- Firefox Developer Edition, sabyOS Store (Flathub catalog)
- `sabyos-pnp detect` also detects a Lenovo laptop with AMD GPU/HDMI audio,
  Realtek network and AMD GPIO controllers in a mock hardware test and maps
  them to Linux drivers
- A Windows NTFS disk is mounted read-only and appears as "Windows C: Drive"
  in an earlier build
- sabyOS Update reports "up to date" in an earlier build
- File types are mapped for `.exe`, `.msi`, `.bat`, `.cmd`, `.deb` and
  `.AppImage`

Not tested end-to-end yet:

- Completing a full disk install and booting sabyOS and Windows from the GRUB
  menu (the installer, component job, GRUB, `os-prober` and `ntfs-3g` are
  included and configured, but the full install was not finished in the test
  machine)
- Installing optional components from the installer with Internet
- Windows driver files on real laptop hardware (the supplied `.sys`/`.inf`
  files were inspected and their hardware IDs were mapped, but they cannot
  run on Linux and were not loaded)
- Firefox YouTube context-menu download on a real YouTube page (the native
  host, `yt-dlp` and `ffmpeg` were tested with a sample MP4)
- Booting inside VMware and checking clipboard, drag and drop and screen
  resize there (the guest drivers are installed and enabled, but VMware was
  not available in the test machine)
- Downloading and installing a real `.deb` or `.AppImage` from the file manager
- Installing and running a game in Steam / Proton, including UE4SS mods
- Writing the ISO to a physical 1 GB USB drive
- Real Wi-Fi, printer, Bluetooth and laptop GPU hardware

## Project layout

- `artwork/` - SVG sources for the logo and icons, and the classic green
  wallpaper (`wallpaper.jpg`, the supplied 640x480 picture)
- `overlay/` - files copied into the Debian root filesystem (`/etc`, `/usr`,
  `/home/user` skeleton)
- `iso/` - GRUB and ISOLINUX configs and themes (boot binaries are not in git)
- `firefox/` - Firefox Developer Edition default preferences
- `tools/` - in-rootfs green theme setup script, `make-wallpaper.py`, which
  builds all background sizes from the source picture, `make-xbox-installer.py`,
  which builds the Xbox 360 style installer orb, welcome, slides and icons,
  and `fix-permissions.sh`, which restores setuid bits before packing the ISO
- `updates/` - stable and beta update feeds read by sabyOS Update
- `scripts/` - update manifest builder and override helper
- `overrides/` - sample override folder for quick changes from GitHub web
- `build-iso.sh` - packs the rootfs to squashfs and builds the hybrid ISO
- `screenshots/` - the boot splash, lock screen, desktop, Task Manager and installer screenshots used here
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

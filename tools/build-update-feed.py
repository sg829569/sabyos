#!/usr/bin/env python3
"""Build the sabyOS update feeds (stable and beta) from the overlay folder.

Usage: python3 tools/build-update-feed.py [--notes-file FILE]

Every regular file in overlay/ is copied to updates/<channel>/files/<path>,
hashed and listed in updates/<channel>/manifest.json. Host and runtime files
and symlinks are left out.
"""
import hashlib
import json
import os
import re
import shutil
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OVERLAY = os.path.join(ROOT, "overlay")
UPDATES = os.path.join(ROOT, "updates")

EXCLUDE_EXACT = {
    "boot/grub/.keep",
    "etc/default/grub",
    "etc/hostname",
    "etc/hosts",
    "etc/fstab",
    "etc/swap.conf",
    "etc/machine-id",
    "etc/polkit-1/rules.d/49-sabyos-live.rules",
    "etc/sudoers.d/90-sabyos-live",
}
EXCLUDE_PREFIXES = (
    "boot/",
    "etc/systemd/system/apt-daily",
    "etc/systemd/system/multi-user.target.wants/",
)
EXCLUDE_PARTS = ("__pycache__",)

HOTFIX4 = (
    ' Hotfix 4 (update 1.6.0.3): force fullscreen for apps that can'
    'not resize or maximize. New sabyos-force-fullscreen tool saves'
    ' a window rule for KDE Plasma (kwinrulesrc, Fullscreen = Force'
    ') and LXDE/Openbox (lxde-rc.xml, fullscreen = yes) and makes m'
    'atching open windows fullscreen at once; commands: add [patter'
    'n] (no pattern = active window), add-pre, remove, apply, clear'
    ', list. The Windows version of Super Smash Flash 2 gets a rule'
    ' for SSF2 and Super Smash Flash 2 from its launcher, and sabyo'
    's-windows-app has a new --fullscreen flag for any Windows prog'
    'ram. Task Manager is now a C++ (Qt5) program with no Python or'
    ' psutil.'
)

HOTFIX5 = (
    ' Hotfix 4 also rewrites the Plug and Play driver helper (sabyo'
    's-pnp) in C++/Qt5 and adds a Plug and Play screen at live boot'
    ': it shows the computer specs and detected hardware, matches d'
    'evices by PCI vendor and class (no laptop or PC model list) an'
    'd downloads the missing Linux driver and firmware packages fro'
    'm the online Debian archive (or keeps them in RAM on live boot'
    '). Windows .sys/.inf files cannot load in the Linux kernel, so'
    ' the same hardware gets its Linux driver instead.'
)

HOTFIX6 = (
    ' Hotfix 5 (update 1.6.0.4): sabyOS Settings has a Windows 11 s'
    'tyle layout: a left sidebar with search, user name and categor'
    'ies (Accounts, Personalization, Apps, System, Mouse, Update & '
    'security, About, Log) and pages with rounded cards, blue accen'
    't controls and a dark Windows 11 color scheme. New Update on s'
    'tartup option in Settings > Update & security: when it is on, '
    'the boot service checks for updates and installs them automati'
    'cally (sabyos-update --apply) without showing a notification; '
    'the setting is saved as SABYOS_AUTO_INSTALL_ON_STARTUP in /etc'
    '/sabyos/update.conf.'
)

HOTFIX7 = (
    ' Hotfix 6 (update 1.6.0.5): sabyOS Settings is rewritten in C++'
    '/Qt5 with no Python. It follows the active Saby Green or Dex P'
    'ink theme and keeps the Windows 11 layout with all pages (Acco'
    'unts, Personalization, Apps, System, Mouse, Update & security,'
    ' About, Log) and a search box that filters the pages. Theme sw'
    'itching is faster: PNG theme assets are copied instead of reco'
    'lored, the initramfs rebuild, Wine theme apply and desktop relo'
    'ad run in the background, and the helper does not create Wine '
    'prefixes. The sabyOS version is baked into the desktop wallpap'
    'er (bottom right, with the edition) in both themes; the separa'
    'te desktop version badge app and its setting are removed. Dex '
    'Pink uses the supplied animated GIF as the KDE Plasma desktop '
    'wallpaper (Plasma plays animated GIF wallpapers); the lightwei'
    'ght LXDE desktop uses a flat image. Wine windows, menus and di'
    'alogs follow the active theme (colors written to each existing'
    ' Wine prefix). The installer removes more files to shrink the '
    'installed system (non-English translations, extra wallpapers a'
    'nd login/boot themes, help files and static libraries). The IS'
    'O size limit is raised to 1.5 GB (1,500,000,000 bytes). Unity ov'
    'erlay apps with transparent windows (for example Mate Engine with a'
    ' VRM model) are optimized: sabyos-win-runner detects them and uses'
    ' GE-Proton 11-19 with layered window alpha and direct present, lim'
    'its Unity apps to a 4-core CPU topology on larger CPUs, and start'
    's the light xcompmgr compositor on LXDE. KWin keeps its compositor'
    ' on for transparent windows (WindowsBlockCompositing=false), also'
    ' on 4 GB machines with the light XRender backend.'
    ' Hotfix 7 (update 1.6.0.6): /etc/hosts now follows the computer na'
    'me. The new sabyos-hostname-hosts helper runs at boot and when /etc/hostname'
    ' changes (systemd path unit), so sudo no longer prints "unable to re'
    'solve host" after a hostname change. sabyos-lowram.service is enabl'
    'ed on installed systems. The Dex Pink animated wallpaper is re-enc'
    'oded from the supplied 2560x1440 GIF: 1920x1080, all 300 frames at '
    '30 fps, 256 colors, 10 s loop (54 MB), with clean colors and no he'
    'avy dither noise. More of the UI follows the active theme now: GTK'
    ' checkbox, radio, scrollbar, entry and combo images, the KDE boot '
    'splash, the Plasma look-and-feel defaults, and the Firefox welcome'
    ' and home page.'
)

HOTFIX8 = (
    ' Hotfix 8 (update 1.6.0.7): LXDE now follows the active Saby Green and '
    'Dex Pink themes fully: LXSession sets the GTK and icon theme names, '
    'LXPanel uses the theme tint and font colors, GTK 2 rc/widget files and '
    'neutral PNG assets are recolored, the icon theme inherits nuoveXT2 and '
    'hicolor with fallback icons, and refresh restarts LXPanel and PCManFM '
    'and sets the theme wallpaper. New original synthesized Longhorn-beta-'
    'style startup and shutdown sounds replace the old startup and shutdown '
    '/ logoff sounds; no Microsoft or third-party audio files are used.'
)

HOTFIX9 = (
    ' Hotfix 9 (update 1.6.0.8): new richer startup and shutdown sounds are '
    'rendered with sampled instruments (piano, harp, celesta, glockenspiel, '
    'strings, choir, horn and flute) through FluidSynth and the free '
    'FluidR3_GM SoundFont instead of simple waveform synthesis. Startup is '
    '8.2 s and shutdown is 7.0 s; the shutdown sound is also used for logoff '
    'and KDE logout. No Microsoft audio is used. Stable and beta update feeds '
    'and /etc/sabyos-release are version 1.6.0.8.'
)

HOTFIX10 = (
    ' Hotfix 10 (update 1.6.0.9): fixed the live KDE Plasma theme bug. The '
    'live user home now starts from a complete /etc/skel, and sabyos-theme '
    'copies missing skeleton and LXDE files into existing homes, so the '
    'sabyOS panel layout, wallpaper, icons and Desktop icons appear at login. '
    'Wi-Fi works now: the image includes wpa_supplicant, iw, rfkill, libnl and '
    'the missing Wi-Fi firmware, and sabyOS Settings has a new Network & Wi-Fi '
    'page to turn Wi-Fi on or off, scan networks, connect with a password, see '
    'Ethernet/IP status and install missing Wi-Fi support. sabyos-pnp detects '
    'missing firmware files and repairs them. AMD Picasso/Raven laptops get a '
    'graphics boot fix: amd_iommu=off, early amdgpu in the initramfs, the '
    'modesetting Xorg driver and a software-rendered SDDM login screen. Stable '
    'and beta update feeds and /etc/sabyos-release are version 1.6.0.9.'
)

HOTFIX11 = (
    ' Hotfix 11 (update 1.6.0.10): added the original Microsoft 3D Pinball '
    'for Windows - Space Cadet from Windows 98/XP (exact Windows XP SP3 '
    'files, verified SHA-1 checksums). The game files are in '
    '/usr/share/sabyos/games/pinball and open from the Start menu or the '
    'Desktop as "3D Pinball for Windows - Space Cadet". sabyos-pinball is a '
    'shell launcher with no Python: it copies the game to the user folder '
    'and runs PINBALL.EXE with 32-bit Wine. Stable and beta update feeds and '
    '/etc/sabyos-release are version 1.6.0.10.'
)

HOTFIX12 = (
    ' Hotfix 12 (update 1.6.0.11): fixed the GRUB boot menu theme error '
    '(theme.txt property value invalid) and the black terminal box that '
    'covered the boot menu; the theme now uses a full-screen terminal. The '
    'live boot entries no longer start the Plymouth splash, so SDDM starts '
    'directly; this fixes the black screen with a blinking cursor on AMD '
    'Picasso/Raven laptops when booting without Safe graphics. Stable and '
    'beta update feeds and /etc/sabyos-release are version 1.6.0.11.'
)

HOTFIX13 = (
    ' Hotfix 13 (update 1.6.0.12): fixed the boot hang where the boot log '
    'stopped at "Starting plymouth-quit-wait.service" and "Starting '
    'plymouth-quit.service". Removing splash was not enough because Debian '
    'starts Plymouth unless the kernel command line has nosplash or '
    'plymouth.enable=0. All live boot entries in GRUB and BIOS now pass '
    'nosplash plymouth.enable=0, so Plymouth does not start and SDDM starts '
    'directly. This fixes the black screen with a blinking cursor on AMD '
    'Picasso/Raven laptops. Stable and beta update feeds and '
    '/etc/sabyos-release are version 1.6.0.12.'
)

HOTFIX14 = (
    ' Hotfix 14 (update 1.6.0.13): better support for Mate Engine X and '
    'other Unity desktop pets with a transparent window under Wine/Proton. '
    'Overlay Unity apps start with -job-worker-count 2 (idle Unity job '
    'workers spin under Wine and make the app lag), the click-through area is '
    'updated every 200 ms instead of every 100 ms, and overlay apps are no '
    'longer limited to 4 CPUs. sabyos-compositor turns KWin compositing on '
    'and sets "Allow applications to block compositing" to off on KDE Plasma '
    '(on LXDE it still starts xcompmgr). sabyOS shows a message when GE-Proton '
    'is not installed or when it runs without hardware Vulkan (Safe graphics '
    'mode). SABYOS_OVERLAY_MODE=shape selects the XShape mode when the alpha '
    'mode crashes. Stable and beta update feeds and /etc/sabyos-release are '
    'version 1.6.0.13.'
)

HOTFIX15 = (
    ' Hotfix 15 (update 1.6.0.14): live boot shows the full boot log on '
    'screen again. All live GRUB and BIOS boot entries no longer pass quiet, '
    'and they pass loglevel=7 and systemd.show_status=1, so kernel messages '
    'and the systemd service start and stop lines stay visible. This shows '
    'where the boot stops on hardware where the login screen still does not '
    'appear. Plymouth stays off (nosplash plymouth.enable=0). Stable and beta '
    'update feeds and /etc/sabyos-release are version 1.6.0.14.'
)

HOTFIX16 = (
    ' Hotfix 16 (update 1.6.0.15): fixed the AMD graphics driver (amdgpu) on '
    'the live ISO. The image was missing two kernel modules that amdgpu '
    'needs (cec.ko and rc-core.ko, used by drm_display_helper), so '
    'drm_display_helper and amdgpu failed with "Unknown symbol drm_dp_..." '
    'messages and SDDM did not show the login screen on AMD Picasso/Raven '
    'laptops. Both modules are back in the root file system and in the '
    'initramfs, and the module dependencies are rebuilt. Stable and beta '
    'update feeds and /etc/sabyos-release are version 1.6.0.15.'
)

HOTFIX17 = (
    ' Hotfix 17 (update 1.6.0.16): fixed the installer error "Package Manager '
    'error ... returned error code 100" at the end of the installation, when '
    'the installer removes the live-boot packages. The package database in '
    'the ISO had lost the amd64 entries for 36 core libraries (for example '
    'libc6), so apt-get remove failed with "Unmet dependencies". All missing '
    'amd64 package entries are back, and the package control files use the '
    'correct architecture names. The installer now finishes, and the '
    'installed system has a complete package database for future updates. '
    'Stable and beta update feeds and /etc/sabyos-release are version '
    '1.6.0.16.'
)

HOTFIX18 = (
    ' Hotfix 18 (update 1.6.0.17): fixed the installer error "Command '
    'update-initramfs finished with exit code 1" (the plymouth hook failed). '
    'The installer cleanup step removed the base Plymouth themes details and '
    'text, and the Debian initramfs hook always copies both of them. The '
    'installer now keeps the details and text Plymouth themes, so the '
    'initramfs step and theme changes on the installed system finish without '
    'this error. Stable and beta update feeds and /etc/sabyos-release are '
    'version 1.6.0.17.'
)

HOTFIX19 = (
    ' Hotfix 19 (update 1.6.0.18): Windows protection in the installer. '
    '"Erase disk" and "Replace a partition" are blocked before any disk '
    'changes when a disk has Windows on it (NTFS with Windows or bootmgr, an '
    'EFI system partition with /EFI/Microsoft, or a mounted Windows drive). '
    'The installer tells the user to use "Manual partitioning" (or "Install '
    'alongside" when shown) or disconnect the Windows disk. A new '
    'sabyos-preflight job runs before '
    'partitioning and stops before any disk change when the live system is '
    'not complete (package database, apt checks, live package removal test, '
    'installer tools, kernel and initramfs modules, Plymouth details/text '
    'themes, live filesystem image). wget 1.21.3-1+deb12u1 is back in the '
    'ISO and checked by sabyos-check-deps (which now also finds disk tools '
    'in /usr/sbin and /sbin) and the installer; installed '
    'systems install it from apt in the background once. The kernel is '
    'updated to 6.12.95+deb12-amd64 (linux-image-amd64 6.12.95-1~bpo12+1 '
    'from Debian 12 backports); the old 6.1.0-59 kernel and modules are '
    'removed. Stable and beta update feeds and /etc/sabyos-release are '
    'version 1.6.0.18.'
)

HOTFIX20 = (
    ' Hotfix 20 (update 1.6.0.19): new startup and shutdown sounds made with a '
    '"singing dot" epicycle instrument (a pen dot that draws turning circles: '
    'its height is the pitch and its sideways speed is the loudness). Every '
    'sound is made by sabyOS; there is no Microsoft or third-party audio. '
    'Startup is faster: the startup sound no longer sleeps 4 seconds, the boot '
    'menu waits 2 seconds (live and installed) and the first-run wait is '
    'shorter. The dpkg bug "apt thinks libc6 is missing" is not in the ISO '
    '(fixed in Hotfix 17); sabyos-installed-fix now also adds missing stanzas '
    'to /var/lib/dpkg/status from status-old on older installed systems. The '
    'recovery system is bigger: before partitioning, the installer saves the '
    'partition table of every disk; the new sabyOS Recovery app puts a saved '
    'partition table back, clears the Windows NTFS dirty flag, adds the '
    'Windows UEFI boot entry, repairs the sabyOS GRUB boot loader, and opens '
    'TestDisk and PhotoRec to find lost partitions and files. sabyOS is very '
    'customizable: colors, wallpaper and startup/shutdown sounds. New '
    'sabyos-theme commands: new, export, import, import-url, install, remove. '
    'sabyOS Store has a new Customization tab with community themes, Create a '
    'theme and Share. The sabyOS Community repo has a themes/ section with '
    'three example themes and a theme guide. Debian 13 (Trixie) tools: the new '
    'sabyos-debian13 app makes a separate Debian 13 chroot in '
    '/opt/sabyos-debian13 with its own C library and packages, so Debian 13 '
    'never tangles with Debian 12; debootstrap is in the ISO. New sabyOS Media '
    'viewer for pictures, music and videos (live desktop, installer item, and '
    'a sabyos-media .deb in the Community store). Live USB persistence: new '
    '"keep changes on USB" boot entries, the sabyos-live-persist helper and '
    '/persistence.conf. With persistence on, sabyos-update keeps updates on the '
    'live USB without writing the ISO again. Chromebook Recovery Utility: the '
    'release now also has sabyOS-1.6.0-amd64.bin (the same bytes as the ISO) '
    'because the Utility only shows .bin files, and tools/make-cru-image.py '
    'makes a .bin or .zip from a downloaded ISO. Stable and beta update feeds '
    'and /etc/sabyos-release are version 1.6.0.19.'
)

HOTFIX21 = (
    ' Hotfix 21 (update 1.6.0.20): the live boot no longer stops at the Plug '
    'and Play hardware check. sabyos-pnp.service no longer runs before the '
    'login screen: it starts after the desktop is ready, has a time limit and '
    'a clean kill, so a slow driver or module cannot hold SDDM. The live Plug '
    'and Play window ("Hardware check and driver download") no longer opens by '
    'itself at live login; it is still in the menu as Plug and Play Drivers '
    '(sabyos-pnp gui). The two Recovery boot entries pass sabyos.pnp=0 and skip '
    'the Plug and Play check, so the recovery desktop starts even when a '
    'driver has a problem. New Windows file rescue in sabyOS Recovery: the '
    '"Copy Windows files to a USB disk..." button and the command '
    '"sabyos-recovery --rescue-files DEST [--source DEV]" copy Desktop, '
    'Documents, Downloads, Pictures, Music, Videos, Favorites, Contacts, '
    'Links, Saved Games, Searches and OneDrive from every Windows user '
    'profile to a USB disk. The Windows partitions are mounted READ-ONLY '
    '(ntfs-3g with force, so dirty or hibernated volumes open for reading); '
    'nothing on them is changed, and unreadable files are listed while the '
    'copy continues. New Chromebook install check (sabyos-chromebook app) and '
    'a README guide: the Chromebook Recovery Utility only writes the USB '
    'stick, not the internal disk. To install sabyOS on the Chromebook '
    'itself, use an Intel/AMD Chromebook with MrChromebox firmware (RW_LEGACY: '
    'keeps ChromeOS, Ctrl+L at boot; or UEFI Full ROM: removes ChromeOS, needs '
    'write-protect off), start the installer from the sabyOS USB stick and '
    'pick the internal disk. ARM Chromebooks cannot run sabyOS; many '
    'Chromebooks need the chromebook-linux-audio setup for sound (kernel 6.12 '
    'here, chrultrabook recommends 6.19 or newer). Stable and beta update '
    'feeds and /etc/sabyos-release are version 1.6.0.20.'
)

HOTFIX22 = (
    ' Hotfix 22 (update 1.6.0.21): sabyOS Store app installs no longer fail '
    'when the computer clock is wrong. The old ISO had no NTP client, so the '
    'clock could stay behind (for example after Windows kept the hardware '
    'clock in local time). apt then refused the bookworm-updates and '
    'bookworm-backports Release files with "Release file ... is not valid yet '
    '(invalid for another 46min 20s)" and the Store showed "Install failed". '
    'New /usr/local/bin/sabyos-clock helper and sabyos-clock.service sync the '
    'time from an HTTPS time server at every boot, keep the hardware clock in '
    'UTC and turn on systemd-timesyncd (included in new ISOs; older installed '
    'systems install it in the background). The service does not hold the '
    'login screen. The Store helper and sabyOS Update see this apt error, '
    'sync the clock and try the package list update again; as a last fallback '
    'they repeat it with -o Acquire::Check-Date=false. The Store error text '
    'asks to check the computer clock too; run sabyos-clock status or sudo '
    'sabyos-clock fix to check or correct the time by hand. Less memory used '
    'at idle on computers with 8 GB RAM or less: Low RAM mode writes the '
    'light desktop settings system-wide (/etc/xdg/kwinrc, kded5rc, '
    'baloofilerc) and as user service masks (/etc/systemd/user), so they also '
    'work for the live user; KWin keeps the compositor on with the light '
    'XRender backend and no effect animations, the global-menu bridge and '
    'Baloo indexer and runner stay off, and PackageKit and ModemManager are '
    'stopped at idle (PackageKit starts again when an app store asks for it). '
    'Low RAM mode now uses the real kded5 module names, so the optional '
    'global menu, Baloo search, Apper, proxy scout, timezone watcher, remote '
    'notifier and free-space notifier modules are off (about 10 MB less RAM; '
    'Bluetooth stays on). The apt PackageKit hook now notifies PackageKit '
    'only when it is already running, so apt and dpkg at boot do not start it '
    'on low-RAM systems. sabyOS Store loads the 64,000-package Debian 12 list '
    'only when it is needed (search, the Debian 12 repo tab, Debian '
    'categories or Installed); on the featured page it used 153 MB in the '
    '8 GB QEMU test instead of 464 MB, and 230 MB with the Debian list '
    'loaded. Stable and beta update feeds and /etc/sabyos-release are '
    'version 1.6.0.21.'
)

HOTFIX23 = (
    ' Hotfix 23 (update 1.6.0.22): new Wi-Fi QR code scanner. Open sabyOS '
    'Settings > Network & Wi-Fi > "Scan Wi-Fi QR code" or the "Wi-Fi QR '
    'Scanner" app (sabyos-wifi-qr): point the webcam at a Wi-Fi QR code or '
    'choose a picture of the code, check the network name, security and '
    'password, then connect. The scanner reads WPA/WPA2/WPA3, WEP and open '
    'network codes, hidden networks and escaped or quoted passwords. '
    'Terminal: sabyos-network-setup qr TEXT, qr-image FILE, qr-frame '
    '[DEVICE], qr-support and install-qr-support (new ISOs include libzbar0 '
    'with libv4l-0 and libv4lconvert0; the scanner uses ffmpeg). KDE Wallet '
    'is now off by default and only installs from sabyOS Store. '
    '/etc/xdg/kwalletrc has Enabled=false and First Use=false, and kwalletd5, '
    'kwallet-query, the D-Bus service and the desktop files are moved aside '
    '(*.sabyos-off with dpkg-divert), so Plasma no longer asks to create a '
    '"kdewallet" wallet and Wi-Fi passwords stay in the NetworkManager '
    'connection. sabyOS Store (System tab) has a "KDE Wallet" item that '
    'installs KWalletManager and turns the wallet service on; removing it '
    'turns the wallet off again. New helper sabyos-kwallet '
    'status|off|enable|remove; sabyos-installed-fix turns the wallet off '
    'once on updated systems and keeps it off, but leaves a Store install '
    'on. New random MAC address option for Wi-Fi: Settings > Network & Wi-Fi '
    '> "Use a random MAC address for Wi-Fi" (or sudo sabyos-network-setup '
    'random-mac on|off) writes /etc/NetworkManager/conf.d/'
    '90-sabyos-random-mac.conf with wifi.scan-rand-mac-address=yes and '
    'wifi.cloned-mac-address=random and reloads NetworkManager. Hostname and '
    'sudo password fix: sabyos-hostname-hosts.service had RemainAfterExit=yes, '
    'so after its first run (at boot on installed systems) the '
    'sabyos-hostname-hosts.path unit could not start it again. After a '
    'hostname change /etc/hosts kept the old name and sudo printed "unable '
    'to resolve host <name>: Name or service not known" on every admin '
    'command, including the sudo password switch in Settings, so turning the '
    'sudo password off looked like it failed. The service is a fresh oneshot '
    'again (runs on every hostname change), the helper always sets the '
    '127.0.1.1 line to the current hostname, sabyos-sudo-password repairs '
    '/etc/hosts first, and sabyos-installed-fix reloads systemd and starts '
    'the path unit right away. sabyOS Settings hides sudo warning lines and '
    'forgets the old sudo password answer after a change. Stable and beta '
    'update feeds and /etc/sabyos-release are version 1.6.0.22.'
)

HOTFIX24 = (
    ' Hotfix 24 (update 1.6.0.23): Wi-Fi QR scanner camera and Wi-Fi '
    'connect fixes. The scanner used a new ffmpeg process for every '
    'picture, so the webcam preview was dark and slow (about one picture '
    'per second) and the first frames were dark before auto exposure. It '
    'now keeps the camera open in one ffmpeg process and reads 800 x 600 '
    'color frames about 12 times per second (sabyos_netqr.py CameraStream); '
    'the preview is bright and in color and the QR code is found faster. '
    'sabyos-network-setup qr-frame now scans the live stream for a few '
    'seconds too. Wi-Fi connect fix: nmcli device wifi connect reuses a '
    'saved profile with the same SSID but does not put the password into a '
    'profile that has no stored password (for example from an old try or '
    'from Plasma while KDE Wallet was off), so it failed with "(7) Secrets '
    'were required, but not provided" and sabyOS showed "The Wi-Fi password '
    'is wrong or missing" even with a correct QR code. sabyos-network-setup '
    'connect now sets key-mgmt=wpa-psk, psk-flags=0 and the password in the '
    'saved profile and runs nmcli connection up uuid ...; if that fails it '
    'deletes the damaged profile and connects directly again, cleans up an '
    'empty profile left by a failed try and tries once more, removes an old '
    'profile for open networks and sets hidden yes for hidden networks. '
    'The QR scanner checks the administrator password with sudo -v first '
    'and runs the helper with sudo -n, so the Wi-Fi password on stdin does '
    'not mix with the administrator password. Stable and beta update feeds '
    'and /etc/sabyos-release are version 1.6.0.23.'
)

HOTFIX25 = (
    ' Hotfix 25 (update 1.6.0.24): Wi-Fi connect timeout and diagnostics. '
    'The connect helper could wait for three 45-second NetworkManager tries '
    '(up to about 135 seconds), but the QR scanner stopped it after 120 '
    'seconds and showed "The command took too long." even when '
    'NetworkManager had a real error. sabyos-network-setup connect now '
    'removes old profiles for the SSID and does one clean nmcli device wifi '
    'connect with the password (wait 60 seconds). If that fails it makes one '
    'short compatibility retry (wait 35 seconds): it uses the real MAC '
    'address when the random MAC option is on (some routers block random MAC '
    'addresses) and WPA3 SAE when the scan shows a WPA3-only router. The '
    'helper always ends with the real NetworkManager error (DHCP timeout, '
    'password, network not in range, timeout) and the QR scanner waits up to '
    '180 seconds, so the command is not stopped early. On failure the helper '
    'writes ~/sabyos-wifi-report.txt (no password) with the nmcli output, '
    'device status, scan result, profile settings without secrets, the last '
    'NetworkManager journal lines, the Wi-Fi driver and modules, power save '
    'state and kernel messages; the error dialog shows the file path. New '
    'command: sabyos-network-setup wifi-report. Wi-Fi power saving is off by '
    'default (NetworkManager/conf.d/sabyos-wifi-powersave.conf, '
    'wifi.powersave=2) and the connect helper reloads the NetworkManager '
    'configuration before it connects, so updated systems use it without a '
    'reboot. Stable and beta update feeds and /etc/sabyos-release are '
    'version 1.6.0.24.'
)

HOTFIX26 = (
    ' Hotfix 26 (update 1.6.0.25): saved settings, Wi-Fi password and DHCP '
    'fix, sharp window edges, less RAM and 7-Zip. sabyos-network-setup '
    'connect keeps and updates the saved Wi-Fi profile instead of deleting '
    'it: the password is stored in the profile (psk-flags=0) with '
    'auto-connect, retries=0, power saving off and IPv4/IPv6 automatic, and '
    'a saved network connects with an empty password field (Settings shows '
    '[saved]). When NetworkManager reports "IP configuration is unavailable" '
    'or another DHCP error, one retry uses ipv4.dhcp-client-id=none (plus '
    'the real MAC address when random MAC is on and WPA3 SAE for a WPA3-only '
    'router); the working settings stay in the profile. sabyos-sudo-password '
    'keeps the mode in /etc/sabyos/sudo-password, "on" also moves the '
    'live-session rules aside, and sabyos-installed-fix enforces the saved '
    'mode at every boot (Settings shows a warning dialog when a change '
    'fails). sabyos-lowram and the Ubuntu font rewrite in '
    'sabyos-installed-fix now apply once per settings version (stamp files), '
    'so KWin, font, effects and autostart settings stay as saved. New '
    'breezerc files turn window shadows off (ShadowNone, thin dark border), '
    'kwinrc adds GLTextureFilter=1 and AnimationDurationFactor=0, and '
    'low-RAM systems stop and block Avahi and CUPS browsing. The ISO '
    'includes p7zip-full (7z) and unrar-free for Ark; installed systems '
    'install them in the background at boot. Stable and beta update feeds '
    'and /etc/sabyos-release are version 1.6.0.25.'
)

HOTFIX27 = (
    ' Hotfix 27 (update 1.6.0.26): Realtek RTL8822CE Wi-Fi DHCP fix, '
    'touchpad support and fingerprint reader support. Wi-Fi: the user '
    'report shows a Realtek RTL8822CE card (rtw_8822ce, rtw88_8822ce / '
    'rtw88_8822c / rtw88_pci / rtw88_core): the WPA2 network was found but '
    'DHCP got no IP address. New /etc/modprobe.d/sabyos-rtw88.conf sets '
    'options rtw88_pci disable_aspm=1 and options rtw88_core '
    'disable_lps_deep=1 (keep the card awake for routers that do not '
    'answer DHCP with ASPM/deep power saving on); restart once after the '
    'update. The Wi-Fi report has a Realtek rtw88 power fix section with '
    'the config file and the active disable_aspm and disable_lps_deep '
    'values, and a DHCP error says to restart when the fix is not active '
    'yet. Touchpad: new /etc/X11/xorg.conf.d/50-sabyos-touchpad.conf sets '
    'libinput defaults for KDE Plasma and LXDE (tap to click, two-finger '
    'scrolling, no natural scrolling, tapping drag, disable while typing) '
    'and /etc/modules-load.d/sabyos-touchpad.conf loads i2c_hid_acpi and '
    'hid_multitouch at boot. sabyOS Settings > Mouse & Touchpad has a '
    'Touchpad card (detected touchpad, loaded modules, switches for tap to '
    'click, two-finger scrolling, natural scrolling and disable while '
    'typing) and the new helper sabyos-touchpad shows status or saves the '
    'settings (log out and sign in again to use them). Fingerprint: the '
    'ISO includes fprintd, libpam-fprintd and libfprint-2-2; installed '
    'systems install fprintd and libpam-fprintd in the background at boot. '
    'New Settings > Fingerprint page and sabyos-fingerprint helper: show '
    'the reader, add a fingerprint (touch the reader about 5 times), '
    'remove fingerprints, install support and turn fingerprint sign-in on '
    'or off. Fingerprint PAM blocks are added only when a fingerprint is '
    'saved: login screen (SDDM), KDE lock screen (/etc/pam.d/kde) and sudo '
    'accept the password as before, or Enter with an empty password and '
    'then a finger touch; the common PAM stack is not changed and '
    'fingerprint sign-in turns off when the last fingerprint is removed. '
    'sabyos-installed-fix writes the new hardware config files and installs '
    'the fingerprint packages on older installed systems. Stable and beta '
    'update feeds and /etc/sabyos-release are version 1.6.0.26.'
)

HOTFIX28 = (
    ' Hotfix 28 (update 1.6.0.27): static IP fallback when Wi-Fi DHCP '
    'times out. When the router does not give an IP address (DHCP timeout), '
    'sabyos-network-setup connect now tests one address in each usual '
    'home-router subnet (192.168.1.x, 192.168.0.x, 10.0.0.x and others), '
    'finds the router with ARP (no DHCP server needed), picks a free host '
    'address near the router (from .250 down) and saves a static IP address '
    '(/24), gateway and DNS (router, 1.1.1.1, 8.8.8.8) in the Wi-Fi '
    'profile. If it works the profile stays static and auto-connects after '
    'a reboot; a new Connect in Settings tries DHCP first, then the static '
    'IP again. New command sudo sabyos-network-setup static-ip "SSID" '
    '[ROUTER_IP] tries the static IP directly (needs the saved Wi-Fi '
    'password; give the router address from the phone Wi-Fi details for '
    'other subnets). The Wi-Fi report has a "Static IP fallback (Hotfix '
    '28)" section with every saved profile IPv4 method, address and '
    'gateway. If the router does not answer ARP either, sabyOS says so and '
    'keeps DHCP for the next try. Stable and beta update feeds and '
    '/etc/sabyos-release are version 1.6.0.27.'
)

HOTFIX29 = (
    ' Hotfix 29 (update 1.6.0.28): Wi-Fi Internet test and repair when the '
    'Wi-Fi connects but there is no Internet. After a Wi-Fi connection '
    'starts, sabyos-network-setup connect tests real Internet access (TCP to '
    '1.1.1.1 and 8.8.8.8, a DNS lookup and a small web page). If the test '
    'fails it turns IPv6 off for that profile and sets DNS to 1.1.1.1 and '
    '8.8.8.8 (Comcast/Xfinity IPv6 DNS servers can time out and stop all '
    'apps); if the Internet still fails it tries a static IP with IPv6 off, '
    '.254, .253 and .252 first, and keeps it only when the Internet test '
    'works. New command sudo sabyos-network-setup fix-internet ["SSID"] '
    'repairs the connected Wi-Fi without waiting for DHCP. The Wi-Fi report '
    'has a new "Internet test (Hotfix 29)" section. Stable and beta update '
    'feeds and /etc/sabyos-release are version 1.6.0.28.'
)

HOTFIX30 = (
    ' Hotfix 30 (update 1.6.0.29): sharp square window corners, more Low RAM '
    'trims and fingerprint hardware in Settings. Windows now have square '
    'corners (like Windows 10) instead of the rounded Breeze corners: the '
    'ISO ships a Breeze window decoration patched to draw a corner radius of '
    '0, and breezerc sets RoundedCorners=false. Low RAM mode (8 GB and less) '
    'now also stops and masks apt-daily, apt-daily-upgrade, '
    'unattended-upgrades and motd-news until the next boot (a manual '
    'apt-get update still works) and limits glibc memory pools in the Plasma '
    'session (MALLOC_ARENA_MAX=2); the Low RAM stamp is bumped so the newest '
    'settings apply once to every user. sabyOS Settings and '
    'sabyos-fingerprint status now find USB fingerprint hardware that '
    'fprintd/libfprint has no driver for (usb_readers, with the reader name '
    'and USB ID) and show it on the Fingerprint page; adding a fingerprint '
    'still needs libfprint support, and the page says so. The background '
    'fprintd install now retries at the next boot after a failure and starts '
    'fprintd.service when it succeeds. Stable and beta update feeds and '
    '/etc/sabyos-release are version 1.6.0.29.'
)

HOTFIX31 = (
    ' Hotfix 31 (update 1.6.0.30): Steam games such as LOCKDOWN Protocol '
    'now run on AMD graphics. Newer Steam Proton versions use DXVK 2.7/3.x '
    'and vkd3d-proton, which need VK_KHR_maintenance5 and newer Vulkan '
    'features (RADV 25.0, Mesa 25.0). Debian 12 Mesa 22.3 does not have '
    'them, so DXVK finds no GPU and Unreal Engine games show "A '
    'D3D11-compatible GPU (Feature Level 11.0, Shader Model 5.0) is '
    'required to run the engine." The new helper /usr/local/bin/sabyos-gpu-fix '
    'and service sabyos-gpu-fix.service check the AMD amdgpu driver and Mesa '
    'and, when Mesa is older than 25.0 and Steam is installed, add the '
    'Debian 12 backports source and install mesa-vulkan-drivers (64-bit and '
    '32-bit) with the needed libdrm packages from bookworm-backports (Mesa '
    '25.0.7, RADV 25.0). The service runs at boot and after this update, '
    'waits up to 90 seconds for the Internet, retries at the next boot when '
    'offline and writes /var/lib/sabyos/gpu-vulkan-ok when the driver is new '
    'enough. Commands: sabyos-gpu-fix status and sudo sabyos-gpu-fix. If GRUB '
    'contains nomodeset, it is removed and update-grub runs. The ISO still '
    'ships Mesa 22.3; installed systems upgrade from the Internet. Close '
    'Steam completely and start it again (or restart the computer) after the '
    'update. Stable and beta update feeds and /etc/sabyos-release are '
    'version 1.6.0.30.'
)

HOTFIX32 = (
    ' Hotfix 32 (update 1.6.0.31): .NET and DLL support for Wine, Plug and '
    'Play only when the live desktop starts, and less RAM use on LXDE and '
    '8 GB PCs. New helper sabyos-wine-dotnet and service '
    'sabyos-wine-dotnet.service (installed systems only; no done marker, so '
    'it checks again at each boot and exits at once when ready) read the '
    'Wine Mono version and SHA-256 that each Wine install expects from '
    'appwiz.cpl, download the matching wine-mono MSI from dl.winehq.org, '
    'verify it, keep it in /var/lib/sabyos/wine-mono, copy it to '
    '/home/*/.cache/wine and /etc/skel/.cache/wine and run wineboot -u as '
    'the owner for existing prefixes (.wine, .wine32, .wine-proton, '
    '.wine-sabyos, .wine-sabyos32, .wine-sabywine, .wine-sabywine32) that '
    'have no Mono yet. This covers Wine 11 (Mono 10.4.1), sabyWine and '
    'Wine 12 (Mono 11.3.0). The 85 MB MSIs do not fit the ISO, so the live '
    'ISO does not download them at boot: run "sudo sabyos-wine-dotnet fix" '
    'there when an app needs .NET. sabyos-win-runner installs Mono from the '
    'cached MSI for new and existing prefixes (it hides only the Gecko '
    'prompt) and points error dialogs to the new helpers. New package '
    'cabextract (and xz-utils) for winetricks; installed systems install '
    'them in the background. New command sabyos-wine-dlls runs the bundled '
    'winetricks quietly (list, install, --all, --prefix) for common DLL '
    'verbs such as vcrun2022, vb6run and d3dx9. sabyos-pnp.service and '
    'sabyos-pnp-online.service now have ConditionKernelCommandLine=boot=live '
    '(live ISO only) and wait for the desktop session with the new '
    'sabyos-pnp-wait pre-start (marker /run/sabyos-pnp-desktop-seen), with a '
    '960 second start limit. RAM reducer: on 8 GB and less, '
    'sabyos-lxde-desktop also skips the PCManFM desktop process (about '
    '44 MB) for a solid background, the LXDE autostart no longer starts '
    'xcompmgr (about 4 MB plus X pixmap memory; overlay apps start it on '
    'demand), the login update check runs only in KDE Plasma and Low RAM '
    'mode stops and blocks the sabyos-update-check timer and services at '
    'idle with per-boot systemd drop-ins and a reload (a reboot clears '
    'them). The Low RAM stamp is lowram-1.6.0.31. Installed 8 GB PCs now '
    'use the 2 GB disk swap file by default (was 4 GB), and Settings shows '
    'the new 8 GB text. Stable and beta update feeds and '
    '/etc/sabyos-release are version 1.6.0.31.'
)

HOTFIX33 = (
    ' Hotfix 33 (update 1.6.0.32): LXDE RAM, built-in fingerprint readers, '
    'Unity transparency and FNF fourth-wall game mods. Low RAM mode now stops '
    'and blocks bluetooth.service when the PC has no Bluetooth adapter (before: '
    'VMs only, with a permanent mask; now a runtime mask, so a dongle works '
    'after a reboot), the LXPanel taskbar is icons-only without tooltips, and '
    'the Low RAM stamp is lowram-1.6.0.32. xcompmgr is started through a lease '
    '(sabyos-compositor acquire/release TOKEN) and stops when the last overlay '
    'app closes. sabyos-fingerprint finds built-in readers that are not on USB: '
    'SPI (ELAN7001/ELAN70A1 touchpad sensors, Goodix GXFPxxxx, Synaptics '
    'SYNA8xxx), eSPI and HID/I2C; it matches ELAN SPI sensors with the ELAN '
    'touchpad HID product ID and the libfprint 1.94.5 elanspi list (3057, '
    '3087, 30c6, 3134, 3148, 30b2, 309f, 241f). New commands '
    '"sabyos-fingerprint detect" (JSON diagnostic) and "sudo sabyos-fingerprint '
    'prepare" (bind spidev, restart fprintd); status has builtin_readers; '
    'Settings > Fingerprint shows built-in readers and next steps; installed '
    'systems run prepare at boot and after installing fingerprint support. '
    'sabyos-win-runner always selects GE-Proton 11-19 and umu-launcher for '
    'overlay apps when installed, also with sabyWine/Proton selected. New FNF '
    'meta bridge: sabyos-meta-agent.exe (fake Shell_TrayWnd, Progman, '
    'SHELLDLL_DefView, SysListView32 windows and a canary window, and watches '
    'the Wine wallpaper) plus sabyos-game-meta (hides lxpanel and the PCManFM '
    'desktop window, minimizes and restores other windows, shows the requested '
    'wallpaper on the X root window and in PCManFM, restores everything on '
    'exit). The runner enables it on LXDE for FNF/Codename Engine/Psych names '
    'or freaky-windows/hideDesktopIcons NDLL folders, with new --meta and '
    '--no-meta flags (SABYOS_META). Fake notifications are not changed. '
    'Stable and beta update feeds and /etc/sabyos-release are version '
    '1.6.0.32.'
)

HOTFIX34 = (
    ' Hotfix 34 (update 1.6.0.33): LOCKDOWN Protocol Vulkan renderer fix. '
    'The game could stop with the Unreal error "Result failed with error '
    'DXGI_ERROR_INVALID_CALL" at D3D11Query.cpp:366 when it used the '
    'Direct3D 11 (DXVK) renderer under Proton. New command '
    'sabyos-lockdown-fix finds the LOCKDOWN Protocol profile in every Steam '
    'library and in the sabyOS Wine/Proton profiles, keeps the old saved '
    'Engine.ini as Engine.ini.sabyos-backup, and sets '
    'DefaultGraphicsRHI=DefaultGraphicsRHI_Vulkan in the Windows target '
    'section, so the game uses the native Vulkan renderer (no DXVK or '
    'vkd3d-proton). Options: dx12, dx11, undo, status, --auto. Installed '
    'systems run it at boot and after an update through '
    'sabyos-installed-fix; the boot check sets Vulkan when the renderer is '
    'not set, Default or DirectX 11, and keeps Vulkan or DirectX 12. '
    'sabyos-check-deps checks the helper. Stable and beta update feeds and '
    '/etc/sabyos-release are version 1.6.0.33.'
)

HOTFIX35 = (
    ' Hotfix 35 (update 1.6.0.34): UE4SS support for LOCKDOWN Protocol. '
    'The game can load UE4SS mods under Proton. UE4SS is the Unreal Engine '
    'script and C++ mod loader; it loads through a native dwmapi.dll proxy '
    'next to the game executable and keeps its files in a ue4ss folder '
    '(UE4SS.dll, UE4SS-settings.ini, built-in mods and Mods/). New command '
    'sabyos-lockdown-ue4ss installs the UE4SS experimental build '
    'v3.0.1-1012-gc838a8ac (MIT license) into LOCKDOWN Protocol/Lockdown'
    'Protocol/Binaries/Win64 in every Steam library. The 7.2 MB zip is not '
    'in the ISO; it is kept in the sabyOS repository under extras/ue4ss/ '
    'and downloaded once into /var/lib/sabyos/lockdown-ue4ss/. The helper '
    'also sets "dwmapi"="native,builtin" in the DllOverrides key of the game '
    'Proton prefix (compatdata/2780980/pfx/user.reg), so Proton loads the '
    'native UE4SS dwmapi.dll. Old files that differ are kept as '
    '*.sabyos-backup. Options: install [ZIP] (for example a Nexus UE4SS '
    'zip), undo, status, --auto. Installed systems run it at boot and after '
    'an update through sabyos-installed-fix in the background; folders with '
    'ue4ss.sabyos-off (undo) or another UE4SS build are kept. Mods go in '
    'Win64/ue4ss/Mods; LogicMods .pak files go in LockdownProtocol/Content/'
    'Paks/LogicMods. sabyos-check-deps checks the helper. Stable and beta '
    'update feeds and /etc/sabyos-release are version 1.6.0.34.'
)

HOTFIX36 = (
    ' Hotfix 36 (update 1.6.0.35): Steam menus on LXDE, UE4SS helper cache '
    'and DexPatch injection. LXDE/Openbox: the Client mouse bindings now '
    'focus a window only when it has no focus, so Openbox does not send an '
    'unfocus event before every click; this fixes the Steam client and Steam '
    'in-game overlay context menus that lost clicks (Valve issue 9273). The '
    'fix is in the stock /etc/xdg/openbox/LXDE/rc.xml and in '
    '~/.config/openbox/lxde-rc.xml for every user (sabyos-installed-fix at '
    'boot); sabyos-theme applies the same fix when it writes an Openbox '
    'config (live session at login, theme switches, /etc/skel for new users). '
    'sabyos-lockdown-ue4ss now saves the zip in '
    '~/.cache/sabyos/lockdown-ue4ss/ when /var/lib/sabyos/lockdown-ue4ss/ '
    'is not writable (no more Permission denied for normal users), reads a '
    'valid zip from the system cache and uses a temporary folder when both '
    'caches cannot be written; status shows cached_zip.user_path and '
    'user_exists. New command sabyos-lockdown-dexpatch loads DexPatch into '
    'the running LOCKDOWN Protocol with DexLauncher\'s downloaded '
    'DexHelper.exe and DexPatch.dll through Proton wine64 without '
    'LD_PRELOAD and LD_AUDIT, so the ld.so GLIBC_2.38 and ELFCLASS32 errors '
    'from the game environment do not stop the injection; options: status, '
    'help. sabyos-check-deps checks the new helper. Stable and beta update '
    'feeds and /etc/sabyos-release are version 1.6.0.35.'
)

HOTFIX37 = (
    ' Hotfix 37 (update 1.6.0.36): UE4SS server-join fix for LOCKDOWN '
    'Protocol. The game could freeze or stop when it joined a friend\'s '
    'server with a UE4SS mod loaded. The stock ConsoleEnablerMod of UE4SS '
    'calls UnregisterHook() inside its own ClientRestart hook; UE4SS build '
    'v3.0.1-1012-gc838a8ac frees that callback, and the next ClientRestart '
    '(server join or map travel) runs through freed memory in UE4SS.dll. '
    'sabyos-lockdown-ue4ss now writes guarded copies of the two stock '
    'scripts ConsoleEnablerMod/Scripts/main.lua and CheatManagerEnablerMod/'
    'Scripts/main.lua after the install: the console hook stays registered '
    'and does nothing after the console exists, and every engine call in '
    'both hooks runs in pcall. Mod files and the pinned UE4SS zip are not '
    'changed. An existing install is patched in place by install or --auto: '
    'only these two scripts are replaced, the old files are kept as '
    '*.sabyos-backup, and no new download is needed (also offline or with an '
    'empty zip cache). status shows lua_fix and lua_fix_version. Stable and '
    'beta update feeds and /etc/sabyos-release are version 1.6.0.36.'
)

HOTFIX38 = (
    ' Hotfix 38 (update 1.6.0.37): HDMI output, laptop drivers, Xfinity Wi-Fi '
    'and low RAM fixes. New helper sabyos-display-hotplug runs at LXDE login '
    'and watches the outputs with xrandr; it turns a newly connected HDMI, '
    'DisplayPort, DVI or VGA monitor on with its best mode, to the right of '
    'the built-in screen (or as the only screen when the lid is closed), and '
    'adds 1920x1080, 1280x720 or 1024x768 fallback modes when the monitor '
    'sends no mode list. sabyos-display-hotplug --once does the check one '
    'time. New helper sabyos-hdmi checks the graphics driver, HDMI audio '
    'module, monitor connections and Debian driver packages for the laptop '
    'hardware (AMD/Intel/NVIDIA graphics, AMD/Intel HDMI audio, Realtek '
    'RTL8822CE and other Wi-Fi/Ethernet cards): status (JSON), detect (short '
    'report), drivers (hardware, Linux modules and packages), and fix '
    '(installs missing packages such as firmware-amd-graphics, '
    'xserver-xorg-video-amdgpu, mesa-va-drivers, firmware-realtek, '
    'wpasupplicant, x11-xserver-utils and lxrandr, loads kernel modules, and '
    'removes nomodeset from the GRUB boot settings when an installed system '
    'booted with it, then runs update-grub). Windows .inf and .sys drivers '
    'cannot load in Linux. New service sabyos-hdmi-fix.service runs '
    'sabyos-hdmi --auto on installed systems; sabyos-installed-fix adds its '
    'wants symlink, the LXDE autostart line and the autostart entry and '
    'starts the service once. sabyos-check-deps checks the two new helpers. '
    'Xfinity and other routers showed the laptop two or more times: the old '
    'random MAC option (wifi.cloned-mac-address=random) gave Wi-Fi a new MAC '
    'address on every connection, so the router listed the laptop as a new '
    'device each time. The option (now "Use a private MAC address for Wi-Fi" '
    'in Settings > Network & Wi-Fi) writes wifi.cloned-mac-address=stable: '
    'one private MAC address that stays the same each time the computer '
    'joins the same Wi-Fi network. sabyos-installed-fix runs '
    'sabyos-network-setup random-mac migrate at boot; it changes the old '
    'config file and saved connection profiles with cloned-mac-address=random '
    'to stable and reloads NetworkManager. Reconnect Wi-Fi once, then remove '
    'the old extra laptop entry in the Xfinity app; use only one of Ethernet '
    'and Wi-Fi. random-mac status adds mode, and the Settings texts are '
    'updated. Low RAM fixes for 8 GB and smaller PCs: the systemd journal is '
    'limited to 16 MB in RAM and 64 MB on disk '
    '(etc/systemd/journald.conf.d/50-sabyos-lowram.conf; sabyos-lowram '
    'restarts systemd-journald), dirty page cache is limited to 64 MB '
    '(background 16 MB), vm.min_free_kbytes is 16 MB (was 32 MB), CUPS is '
    'stopped while no printer is set up (the socket starts it again), and '
    'Wine/Proton processes use MALLOC_ARENA_MAX=2. The Low RAM stamp is '
    'lowram-1.6.0.37. Stable and beta update feeds and /etc/sabyos-release '
    'are version 1.6.0.37.'
)

HOTFIX39 = (
    'Hotfix 39 (sabyOS 1.6.0.38): new sabyOS Screenshot app (menu entry '
    '"sabyOS Screenshot", /usr/local/bin/sabyos-screenshot). Press F10 in any '
    'app (or Print on LXDE) to open it. Four modes: Full screen (all '
    'monitors), Region (drag a rectangle with the mouse), Window (click a '
    'window) and Free draw (draw around the area with the mouse). Right '
    'click or Esc cancels. The preview copies the picture to the clipboard '
    'at once and has Copy, Save, Save as... and New buttons. Save writes PNG '
    'files to ~/Pictures/Screenshots/ named '
    'Screenshot_YYYY-MM-DD_HH-MM-SS.png. Openbox (LXDE) binds F10 and Print '
    'to sabyos-screenshot; Print no longer calls gnome-screenshot. '
    'sabyos-installed-fix and sabyos-theme add the F10 key to old user '
    'Openbox configs. KDE Plasma gets the F10 global shortcut '
    '[services][sabyos-screenshot.desktop] _launch=F10 in kglobalshortcutsrc, '
    'and sabyos-installed-fix adds it to existing user shortcut files. New '
    'sabyOS Magnifier app (menu entry "sabyOS Magnifier", '
    '/usr/local/bin/sabyos-magnify): an always-on-top pane shows the screen '
    'around the mouse pointer, 2x by default (1.5x to 8x). The mouse wheel, '
    'the + and - buttons or keys change the zoom, the top bar moves the pane, '
    '0 resets to 2x and Esc closes it. The pane is not shown in its own '
    'picture and the picture freezes while the mouse is on the pane. New '
    'icons in hicolor sizes 16 to 512 for both apps. sabyos-check-deps checks '
    'both helpers. Stable and beta update feeds and /etc/sabyos-release are '
    'version 1.6.0.38.'
)

HOTFIX40 = (
    'Hotfix 40 (sabyOS 1.6.0.39): Windows Compatibility Layer updated. '
    'GE-Proton11-20 replaces GE-Proton11-19 (sabyos-win-runner prefers 11-20 '
    'and still works with 11-19 when only that is installed) and Microsoft '
    'DirectX-Headers is v1.621.0, checked with SHA-256. New .NET support '
    '(Wine Mono) in Store > Extensions > Windows Compatibility Layer and '
    '"sudo sabyos-win-layer install dotnet": sabyos-wine-dotnet now also finds '
    'GE-Proton and UMU-Proton Wine installs, downloads the matching Wine Mono '
    'MSI, checks SHA-256 and updates existing prefixes. LiberNT NT mode keeps '
    'the newest full image nt10.0-043-2555; Microsoft DXC v1.10.2611 and '
    'UMU-Proton 11.0-2e are unchanged. KDE Plasma login fixed: the Store KDE '
    'Plasma extension installed plasma-desktop with --no-install-recommends, '
    'which left out kwin-x11 (a Recommends package), so Plasma exited back to '
    'the login screen. The extension now installs kwin-x11, plasma-workspace, '
    'systemsettings, kscreen, plasma-nm, plasma-pa, polkit-kde-agent-1, breeze, '
    'breeze-gtk-theme, kde-style-breeze, kwin-style-breeze and powerdevil. '
    'sabyos-installed-fix installs missing Plasma core packages in the '
    'background from the Debian archive, restores '
    '/usr/share/xsessions/plasma.desktop, fixes SDDM session paths and theme '
    'permissions, and gives root-owned KDE config files in home folders back '
    'to the user. Also includes the Hotfix 39 follow-ups: touchpad reverse '
    'scrolling on by default and smooth scrolling with ScrollPixelDistance 30, '
    'reverse=on|off in sabyos-touchpad, Firefox video downloader extension '
    'install fixed (policies merged in distribution/policies.json and '
    '/etc/firefox, unsigned local extension allowed, XPI 1.0.1), C++ Windows 11 '
    'style magnifier toolbar and zoom range, and the experimental FocalTech '
    '2808:c652 fingerprint driver command. Stable and beta update feeds and '
    '/etc/sabyos-release are version 1.6.0.39.'
)

HOTFIX41 = (
    'Hotfix 41 (sabyOS 1.6.0.40): KDE lock screen after sleep fixed and '
    'Funkstrap added to the Community store. The KDE lock screen (kscreenlocker) '
    'checks passwords with the PAM service "kde", but the image had no '
    '/etc/pam.d/kde file, so after sleep the KDE lock screen said "invalid '
    'password" for every password (SDDM with "Switch User" still worked). '
    'sabyOS now ships /etc/pam.d/kde with the common-auth password stack, and '
    'sabyos-installed-fix (ensure_kde_lock_pam) restores it at boot when it is '
    'missing and keeps the setuid/setgid bit on unix_chkpwd. '
    'sabyos-fingerprint no longer deletes /etc/pam.d/kde when fingerprint '
    'sign-in is turned off; it restores the password-only PAM file instead. '
    'Community store: new Funkstrap entry (kind windows) downloads the official '
    'Funkstrap v1.2.0 Funkstrap.exe, checks SHA-256, installs it to '
    '/opt/sabyos-community/funkstrap and adds a Start menu launcher that runs it '
    'with the sabyOS Windows layer (Wine). New Roblox (Sober, Linux runtime) '
    'entry installs org.vinegarhq.Sober from Flathub so Roblox can be played on '
    'sabyOS (Roblox anti-cheat blocks the Windows Roblox Player in Wine, so '
    'Funkstrap cannot start Roblox games on Linux). sabyOS Store merges '
    'entries from the bundled community index with the online index, so the new '
    'apps appear before the online sabyOS Community index is updated. Stable '
    'and beta update feeds and /etc/sabyos-release are version 1.6.0.40.'
)

HOTFIX42 = (
    'Hotfix 42 (sabyOS 1.6.0.41): .NET fix and Funkstrap fix. '
    'sabyos-wine-dotnet no longer fails on old 32-bit Wine profiles. '
    'Wine 11 and Wine 12 on sabyOS are combined WoW64 builds: they run '
    '32-bit and 64-bit apps in the shared 64-bit profile (~/.wine) and '
    'cannot open an old #arch=win32 profile such as ~/.wine32, so every '
    'boot logged "Wine Mono setup is not complete". The helper now skips '
    'a legacy 32-bit profile when no installed Wine build can run it, logs '
    'one line, and "sudo sabyos-wine-dotnet fix" finishes normally. Wine '
    'Mono stays enabled for .NET Framework apps. sabyos-win-layer and '
    'sabyOS Store no longer show .NET support as not installed because of '
    'an old 32-bit profile. Funkstrap is a .NET 6 Desktop (WPF) x64 app, '
    'not a .NET Framework app, so Wine Mono was not enough; extra Winetricks '
    'DLLs are not needed. New helper sabyos-wine-dotnet6 installs the '
    'official Microsoft .NET 6 Desktop Runtime 6.0.36 (x64) into the Wine '
    'profile with a SHA-256 check, and sabyos-win-runner installs it '
    'automatically on the first start of a Windows app that needs it. '
    'Funkstrap gets the runtime on its next start after the update '
    '(sabyos-installed-fix marks existing Funkstrap installs at boot; new '
    'Store installs write the marker themselves). Roblox games still need '
    'Roblox (Sober) because Roblox anti-cheat blocks Wine. Stable and beta '
    'update feeds and /etc/sabyos-release are version 1.6.0.41.'
)

HOTFIX43 = (
    'Hotfix 43 (sabyOS 1.6.0.42): KDE Plasma repair, stable Vulkan driver, '
    'touchpad and terminal repair, and task manager fixes. '
    'KDE Plasma: the old boot repair started apt-get in the background with '
    '10 s timeouts, 0 retries and wrote a "tried" marker even when it failed, '
    'so at boot (Wi-Fi not connected yet) Plasma packages were never fixed. '
    'New helper sabyos-plasma-fix logs to /var/lib/sabyos/plasma-fix.log and '
    'writes /var/lib/sabyos/plasma-fix-status.json, runs "dpkg --configure -a" '
    'first, waits for the apt lock, retries with longer timeouts, writes the '
    'Plasma X11 session file, and sabyos-plasma-fix.timer retries every 2 '
    'minutes until plasma-desktop, plasma-workspace and kwin-x11 are complete '
    '(then it turns itself off). sabyos-installed-fix enables and starts the '
    'timer and the service instead of the silent apt-get; sabyOS Store counts '
    'the KDE Plasma extension as installed only when kwin_x11, kwin-x11 and '
    'plasma-desktop are all present, so a partial install shows Install again. '
    'GPU stutter: Mesa 25.0.7 from backports (Hotfix 31) caused graphics and '
    'sound stutter after about 5 minutes in LOCKDOWN Protocol with its native '
    'Vulkan renderer on AMD Picasso; the stock Debian 12 Mesa 22.3 driver '
    'worked before. sabyos-gpu-fix now has two modes: stable (default, Mesa '
    '22.3 and libdrm 2.4.114 from bookworm) and new (Mesa 25.0 from '
    'backports). Existing systems switch to stable once at boot and '
    'sabyos-gpu-fix.service downgrades the packages with apt-get '
    '--allow-downgrades -t bookworm. New app "sabyOS GPU Driver" '
    '(sabyos-gpu-driver) switches between stable and new with one click; '
    '"sudo sabyos-gpu-fix new" or "fix" upgrades again for DXVK 3.x games; '
    'the mode is saved in /etc/sabyos/gpu-driver.conf. Touchpad: '
    'sabyos-touchpad fix loads i2c_hid, i2c_hid_acpi, hid_multitouch, '
    'elan_i2c and psmouse now, rewrites /etc/modules-load.d/sabyos-touchpad.conf '
    'and the Xorg libinput config; sabyos-touchpad report prints devices, '
    'modules, I2C/ACPI names, dmesg and Xorg log lines. Terminal: '
    'sabyos-installed-fix repairs a broken x-terminal-emulator link and logs '
    'the terminal state; new launcher sabyos-terminal tries lxterminal, '
    'Konsole, QTerminal, Xfce Terminal and xterm and the lxterminal.desktop '
    'override makes the panel and menu use it. Task manager: a selected '
    'process no longer loses its highlight and End task button after one 1.5 s '
    'refresh (rebuild ignores its own selection signals and restores the row by '
    'PID; whole row is highlighted); End task runs asynchronously, so the '
    'window no longer freezes for 2 s, and the new helper sabyos-kill stops a '
    'systemd service such as ollama.service with systemctl stop first, ends '
    'the child process tree with SIGTERM then SIGKILL, and uses '
    'sabyos-admin-run when the process belongs to root or another user. New '
    'app "sabyOS Report" (sabyos-report) saves a support report (Plasma, '
    'terminal, touchpad, GPU, Ollama, dmesg) without a terminal. Stable and '
    'beta update feeds and /etc/sabyos-release are version 1.6.0.42.'
)

HOTFIX44 = (
    'Hotfix 44 (sabyOS 1.6.0.43): stable Vulkan driver switch fixed, Plasma '
    'login checks in sabyOS Report. The Hotfix 43 stable switch ran "apt-get '
    '--allow-downgrades -t bookworm install mesa-vulkan-drivers ...", but '
    'apt-get does not downgrade a package that is already installed from '
    'bookworm-backports: it says "already the newest version" and exits with '
    'code 0, so Mesa stayed at 25.0.7 and libdrm at 2.4.123. sabyos-gpu-fix '
    'now reads the Debian 12 versions with "apt-cache madison" and installs '
    'exact versions (pkg=version) for mesa-vulkan-drivers, libgl1-mesa-dri, '
    'libglx-mesa0, libegl-mesa0, libgbm1, libglapi-mesa, libosmesa6, '
    'mesa-va-drivers, mesa-vdpau-drivers and libdrm* (64-bit and i386), then '
    'checks the result. A switch that does not change Mesa is an error in the '
    'log and on screen. The first automatic switch saves stable in '
    '/etc/sabyos/gpu-driver.conf. sabyOS Report has a new "Plasma login" '
    'section (display manager, SDDM service and autologin settings, session '
    'files, Plasma session programs, ~/.xsession-errors, SDDM session logs, '
    'Plasma/KWin user journal lines and last SDDM journal lines); the kernel '
    'log uses dmesg, then journalctl -k, then /var/log/kern.log. '
    '"sabyos-gpu-fix report" shows if the stable Mesa driver is active. Stable '
    'and beta update feeds and /etc/sabyos-release are version 1.6.0.43.'
)

HOTFIX45 = (
    'Hotfix 45 (sabyOS 1.6.0.44): stable Vulkan driver switch pins all Mesa '
    'and libdrm packages. The Hotfix 44 package check ran "dpkg-query '
    '-f=${Status}|${Version}" without a newline. On the laptop '
    'mesa-vulkan-drivers, libgl1-mesa-dri, libdrm2 and other packages are '
    'installed for 64-bit and 32-bit, so dpkg-query put two records on one '
    'line ("25.0.7-2~bpo12+1install ok installed|25.0.7-2~bpo12+1"). The '
    'version test failed for those packages, so only libdrm-common and '
    'mesa-vdpau-drivers got exact version pins and apt-get stopped with '
    '"held broken packages". sabyos-gpu-fix now reads one record per line '
    'with the Architecture field and uses the 64-bit record for a name '
    'without architecture. Every installed Mesa and libdrm package that is '
    'newer than Debian 12 gets an exact pkg=version pin for 64-bit and '
    '32-bit. Stable and beta update feeds and /etc/sabyos-release are '
    'version 1.6.0.44.'
)

HOTFIX46 = (
    'Hotfix 46 (sabyOS 1.6.0.45): KDE Plasma is the saved login session when '
    'Plasma is complete. On the laptop KDE Plasma was installed and complete, '
    'but SDDM still preselected LXDE at the login screen: '
    '/var/lib/sddm/state.conf saved Session=/usr/share/xsessions/LXDE.desktop '
    'from the time Plasma did not start. Typing the password at the lock '
    'screen then started LXDE. sabyos-installed-fix now sets the saved SDDM '
    'session to /usr/share/xsessions/plasma.desktop one time when the Plasma '
    'session file and startplasma-x11, ksmserver, kwin_x11 and plasmashell '
    'exist; the marker /var/lib/sabyos/plasma-default-session-v1 keeps a '
    'later manual choice of LXDE. sabyos-plasma-fix and sabyos-installed-fix '
    'now also count the kactivitymanagerd package as a core Plasma package. '
    'sabyOS Report finds kactivitymanagerd in libexec (it is not in PATH on '
    'Debian 12), and says if SDDM autologin is on or off (SDDM needs User=) '
    'and which config file sets it. Stable and beta update feeds and '
    '/etc/sabyos-release are version 1.6.0.45.'
)

HOTFIX47 = (
    'Hotfix 47 (sabyOS 1.6.0.46): KDE Plasma is the default at the login '
    'screen and Funkstrap (WPF) no longer crashes in Wine. The Hotfix 46 '
    'state.conf switch did not change the login session on the laptop '
    '(report 1.6.0.45 still logged into LXDE). The sabyOS SDDM theme now '
    'preselects KDE Plasma whenever plasma.desktop is in the desktop list, '
    'also when state.conf says LXDE; a click on the Desktop menu still picks '
    'LXDE for that login. sabyos-installed-fix runs the state.conf Plasma '
    'switch again once with a new marker '
    '/var/lib/sabyos/plasma-default-session-v2 and writes '
    '/var/lib/sabyos/plasma-session.log. Funkstrap (WPF, .NET 6) stopped '
    'with error 35 (Unrecoverable system error in MapUnresolvedCharacters) '
    'because the Windows UI font families (Segoe UI, Segoe Fluent Icons, '
    'Ebrima, ...) do not exist in a Wine profile (Wine bug 60172). '
    'sabyos-win-runner now adds HKCU\\Software\\Wine\\Fonts\\Replacements '
    'entries once per profile that map those names to Ubuntu, DejaVu Sans, '
    'Liberation Sans, Arial and Tahoma. sabyOS Report shows the SDDM theme, '
    'the Plasma session markers and log, and has a new Windows layer (Wine) '
    'section with the profiles, font replacements and .NET 6 runtime. '
    'Windows PowerShell 7.4.11 and the PowerShell Wrapper for Wine v4.2.0 are '
    'now installed once into every Wine profile: new helper '
    'sabyos-wine-powershell (pinned URLs, SHA-256 checks, pwsh.exe, native '
    'powershell.exe wrapper, DLL override) is called by sabyos-win-runner, so '
    'apps that run powershell commands (for example LarpCode) work. sabyOS '
    'Settings has a new Debug page: "Boot debug text" shows kernel and '
    'service messages at startup (GRUB quiet/splash removed, debug added; '
    'new helper sabyos-boot-debug on|off|status|boot-log) and "View boot '
    'debug text" shows the boot log; "Debug log from any app" starts any app '
    'from the menu with debug output on (Qt, GTK, Electron, Mesa; for Windows '
    'apps the Wine log too), shows the log live, saves it in '
    '~/.local/state/sabyos/app-debug/ and can stop the app (new helper '
    'sabyos-app-debug). sabyOS Report shows PowerShell in the Windows layer '
    'section. Stable and beta update feeds and /etc/sabyos-release are '
    'version 1.6.0.46.'
)

HOTFIX48 = (
    'Hotfix 48 (sabyOS 1.6.0.47): Firefox downloads, locale, apt temp file, '
    'Plasma login log and retries, Funkstrap WebView2, AMD firmware and audio. '
    'sabyos-installed-fix now creates the XDG folders (Downloads, Videos, ...) '
    'and ~/.config/user-dirs.dirs for every user, resets a Firefox download '
    'folder that does not exist, and fixes root-owned Firefox folders '
    '(Mozilla bug 1737926). Firefox sabyos.cfg and policies save downloads in '
    '~/Downloads by default. sabyos-installed-fix also generates en_US.UTF-8 '
    '(or falls back to C.UTF-8) so perl, apt and lxsession stop printing '
    'locale warnings, and removes stale /etc/apt/apt.conf.d/*.sabyos-tmp files '
    '(the "Ignoring file 20packagekit.sabyos-tmp" apt warning). '
    'sabyos-plasma-fix installs the missing Plasma helpers (libpam-systemd, '
    'dbus-user-session, dbus-x11, xdg-user-dirs, locales, '
    'kde-config-screenlocker, kde-cli-tools, ksystemstats, kio-extras, '
    'qml-module-org-kde-pipewire, kwin-addons, plasma-workspace-wallpapers, '
    'xdg-desktop-portal-kde, upower, udisks2, fonts-noto-core). The new Plasma '
    'session wrapper /usr/local/bin/sabyos-plasma-session logs every start to '
    '~/.local/state/sabyos/plasma-session-run.log and retries with classic '
    'boot and then with KWin compositing off when startplasma-x11 exits in '
    'less than 30 seconds. Funkstrap now gets the Microsoft Edge WebView2 '
    'Runtime through new helper sabyos-wine-webview2 (Windows 7 app mode for '
    'msedgewebview2.exe, EdgeUpdate Clients registry key, Edge update service '
    'disabled) and WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS=--disable-gpu '
    '--no-sandbox. sabyos-hdmi installs firmware-amd-graphics 20250410 from '
    'bookworm-backports once (the bookworm 20230210 firmware is too old for '
    'the 6.12 kernel) and updates the initramfs. New modprobe setting '
    'sabyos-audio.conf keeps snd-hda-intel awake (power_save=0) to stop audio '
    'clicks. sabyOS Report adds Firefox, Audio and app stores/locale sections, '
    'full Plasma session logs, WebView2 and graphics details. Stable and beta '
    'update feeds and /etc/sabyos-release are version 1.6.0.47.'
)

HOTFIX49 = (
    'Hotfix 49 (sabyOS 1.6.0.48): KDE Plasma login (KSplash Engine name, '
    'old Plasma units and plasma_waitforname), sabyOS Recovery GRUB entries '
    'and session, admin helpers setuid (polkit-agent-helper-1), SDDM home '
    'folders, autostart file modes, wireless-regdb, dpkg lock wait, and '
    'Funkstrap combined with Froststrap (funkstrap-linux in the Store). '
    'sabyOS wrote Engine=ksplashqml in ksplashrc, but startplasma-x11 only '
    'starts ksplashqml with Engine=KSplashQML, so org.kde.KSplash was never '
    'registered and plasma_waitforname waited 60 seconds at every Plasma '
    'login. sabyos-theme, /etc/skel/.config/ksplashrc and a new '
    'sabyos-installed-fix check (system and every user) now write '
    'KSplashQML. /usr/local/bin/sabyos-plasma-session now stops old Plasma '
    'user units (plasma-workspace-x11.target, plasma-workspace.target, '
    'plasma-ksplash) and leftover Plasma processes and plasma_waitforname '
    'before each start, and stops startplasma-x11 if it hangs for 75 '
    'seconds without a Plasma process. /etc/grub.d/41_sabyos_recovery now '
    'copies the /etc/default/grub options (amd_iommu=off, quiet, splash) '
    'and root=UUID= to the Recovery entries, uses a valid --id '
    '"sabyos-recovery" and adds "sabyos-recovery-safe" (nomodeset); '
    'sabyos-installed-fix regenerates grub.cfg when the valid entry is '
    'missing and logs to /var/lib/sabyos/recovery-grub.log. '
    'sabyos-recovery-session no longer runs "sudo -n true" (which the '
    'restricted recovery sudoers rule always refuses), so sabyOS Recovery '
    'starts as admin from the installed GRUB entry. '
    'sabyos-installed-fix restores the setuid bit on sudo, pkexec, su, '
    'passwd, the polkit agent helper and other admin helpers '
    '(polkit-agent-helper-1 lost its setuid bit; administrator dialogs '
    'failed), gives /var/lib/sddm and its .local folders to the sddm user, '
    'sets XDG autostart .desktop files to mode 644, installs wireless-regdb '
    'when regulatory.db is missing, and tools/fix-permissions.sh includes '
    'polkit-agent-helper-1. The Store Community tab now has "Funkstrap for '
    'Linux (Froststrap)": Windows-only Funkstrap is combined with '
    'Froststrap 2.0.12 (Linux, Avalonia, MPL-2.0, official '
    'froststrap-linux-x86_64.deb with SHA-256 check), which uses Sober '
    '(Flatpak) for Roblox. The AppImage launcher checks libfuse.so.2 with '
    'ldconfig. sabyos-plasma-fix waits for the dpkg lock. sabyOS Report adds '
    'a "Sessions and recovery boot" section (loginctl sessions and linger, '
    'desktop processes, start sources, first boot session journal lines, '
    'Recovery GRUB lines and logs), admin helper setuid status and '
    'ksplashrc Engine lines. Stable and beta update feeds and '
    '/etc/sabyos-release are version 1.6.0.48.'
)

HOTFIX50 = (
    'Hotfix 50 (sabyOS 1.6.0.49): Funkstrap settings and identity in Roblox '
    '(Project: Afternight), KDE Plasma login hardening, AMD IP discovery '
    'firmware. The new sabyOS Funkstrap layer turns the official Froststrap '
    'package into Funkstrap for Linux: sabyos-funkstrap-bridge writes '
    'enabled.png and <universeId>.png (6 x 1 permission pixels) into '
    "Sober's asset_overlay/content/bloxstrap (and the merged "
    'assets/content/bloxstrap), follows sober_logs/latest.log for '
    'game_join_loadtime universeid and [BloxstrapRPC] commands, asks the '
    'user on RequestWindowPermission (sabyos-funkstrap-ask) and controls '
    'the Sober X11 window with libX11 (SetWindow, SetWindowTitle, '
    'SetWindowTransparency, SetWindowBorderless, ResetWindow/StopWindow, '
    'SendNotification; _NET_WM_WINDOW_OPACITY, _MOTIF_WM_HINTS, '
    '_NET_WM_NAME). New "Funkstrap settings" app (sabyos-funkstrap) has '
    'the Funkstrap window permissions, allow-all and allowed/blocked game '
    'IDs; window color, wallpaper and desktop toggles are shown as '
    'Windows-only. sabyos-funkstrap-setup adds the bridge autostart '
    'entry, per-user default settings, the Froststrap menu launcher '
    '(sabyos-funkstrap-launch, /usr/local/bin/froststrap wrapper) and '
    'starts the bridge; sabyos-store-helper calls it after the '
    'funkstrap-linux deb install and removes it on uninstall, and '
    'sabyos-installed-fix runs it at boot when Froststrap is installed. '
    'sabyOS Report adds a "Funkstrap bridge (Froststrap)" section '
    '(package, autostart, bridge state, settings, identity files, Sober '
    'log RPC/join lines, bridge log). KDE Plasma: sabyos-plasma-session '
    'now checks that Plasma really runs, waits for the session to end '
    'instead of starting a second copy, stops a broken session when '
    'kwin_x11 or plasmashell is missing 8 seconds after the start, logs '
    'loginctl/user-unit/process state and the failed attempt user journal, '
    'kills an old startplasma-x11, fills DBUS_SESSION_BUS_ADDRESS and runs '
    'dbus-update-activation-environment, uses a valid [General] '
    'systemdBoot=false entry, checks the ksplash theme exists, and adds a '
    'fourth attempt with software OpenGL. sabyos-plasma-fix and '
    'sabyos-installed-fix install the missing Plasma QML modules '
    '(qml-module-qt-labs-platform, qml-module-qtquick-controls2, '
    'qml-module-qtquick-templates2, qml-module-qtquick-shapes, '
    'qml-module-qtgraphicaleffects, qml-module-org-kde-kirigami2, '
    'qml-module-org-kde-kquickcontrolsaddons, '
    'qml-module-org-kde-qqc2desktopstyle and others; new plasma-extra-v2 '
    'marker), and the Plasma default session switch runs again '
    '(plasma-default-session-v3). New sabyos-amd-ip-firmware downloads '
    'the AMD IP discovery firmware files Debian does not ship '
    '(amdgpu/picasso_ip_discovery.bin, raven_ip_discovery.bin, '
    'raven2_ip_discovery.bin) from the official linux-firmware repository '
    'with pinned SHA-256 values, installs them in /lib/firmware/amdgpu and '
    'updates the initramfs once; sabyos-hdmi --auto/fix calls it and '
    'sabyos-installed-fix starts the HDMI helper once more for it. sabyOS '
    'Report shows the IP discovery files, marker and log and whether '
    'wireless regulatory.db is present. Stable and beta update feeds and '
    '/etc/sabyos-release are version 1.6.0.49.'
)

HOTFIX51 = (
    'Hotfix 51 (sabyOS 1.6.0.50): Firefox video downloader and Firefox '
    'speed. The video downloader works on YouTube again: the extension '
    '(1.1.0) has the "tabs" permission (a YouTube page address was hidden '
    'and the player uses a blob: address), a new toolbar button starts a '
    'download with one click, and YouTube links (www.youtube.com/watch, '
    'youtu.be, /shorts/, /live/, music.youtube.com) are changed to a clean '
    'watch address. The overlay carries yt_dlp_ejs 0.9.0 and the QuickJS-ng '
    '0.19.0 runtime (/usr/local/lib/sabyos/qjs); the yt-dlp wrapper adds '
    '--js-runtimes quickjs:<path>. New sabyos-ytdlp-update keeps the '
    'official yt-dlp release file (with yt-dlp-ejs inside) and QuickJS-ng '
    'up to date in ~/.local/share/sabyos/yt-dlp (GitHub releases, SHA-256 '
    'checked, one check per day, new file must start). The helper '
    'sabyos-video-downloader-host waits for the first update, runs a '
    'worker, tries again with Firefox cookies when the first try fails, '
    'shows "Download finished" or "Download failed" and prefers H.264 MP4 '
    'up to 1080p. Firefox speed: multi-process and Fission are back '
    '(4 content processes, tab prelaunch on), VA-API hardware video '
    'decode, 500 MB disk cache, 64 MB memory cache, 256 MB media cache, '
    'Back/Forward cache on, faster first paint, and telemetry, studies, '
    'sponsored links, Pocket and Quick Suggest off. '
    'sabyos-installed-fix (ensure_firefox_speed_prefs) updates sabyos.cfg '
    'and both policy files on installed systems. sabyOS Report shows the '
    'speed prefs, locked policy prefs, yt-dlp-ejs, QuickJS, the update '
    'state and 10 log lines. Stable and beta update feeds and '
    '/etc/sabyos-release are version 1.6.0.50.'
)

HOTFIX52 = (
    'Hotfix 52 (sabyOS 1.6.0.51): KDE Plasma login loop. On 1.6.0.50 the '
    'sabyOS splash screen showed, went away and showed again, and Plasma '
    'never loaded: sabyos-plasma-session stopped an attempt when kwin_x11 '
    'or plasmashell was not running 8 seconds after the start. systemd '
    'gives plasma-plasmashell.service 40 seconds to start, so a Plasma '
    'session that was still starting was stopped again and again. The '
    'wrapper now waits up to 60 seconds for all three core processes '
    '(ksmserver, kwin_x11, plasmashell) to start, logs when each one '
    'starts, and stops an attempt when only some Plasma processes run and '
    'the rest do not start in 60 seconds (before, kwin_x11 running '
    'without ksmserver was never seen as broken). A core process that '
    'was running and disappears (for example a crashed plasmashell that '
    'systemd starts again) has 30 seconds to come back. When ksmserver '
    'exits (logout), the ending session is no longer treated as broken. '
    'The wrapper writes the systemd unit states and the user journal of '
    'every failed attempt to ~/.local/state/sabyos/plasma-session-run.log '
    'and sabyOS Report shows 120 lines of this log. The retry settings '
    '(classic boot, KWin compositing off) of a failed login only last one '
    'login: the next login starts with the normal boot mode and KWin '
    'compositing on again, and the classic-boot setting that 1.6.0.50 left '
    'in ~/.config/startkderc is removed. Stable and beta update feeds and '
    '/etc/sabyos-release are version 1.6.0.51.'
)

HOTFIX53 = (
    'Hotfix 53 (sabyOS 1.6.0.52): Plasma graphics speed, sound in Plasma '
    'and Funkstrap core files. Graphics: the retry settings that 1.6.0.50 '
    'wrote without a marker (classic boot in ~/.config/startkderc and KWin '
    'compositing off in kwinrc/kwin_x11rc) stayed on every login, so Plasma '
    'ran without the compositor (slow, low frame rate). sabyos-plasma-session '
    'now removes these old leftovers once (marker retry-settings-cleanup-v1; '
    'KWin compositing on, OpenGLIsUnsafe=false, systemdBoot key removed); a '
    'later user choice is kept. Sound: PulseAudio 16.1 and pipewire-pulse both own the '
    'PulseAudio socket; when PulseAudio wins, PipeWire holds the sound card '
    'and Plasma shows "No output or input devices found". sabyOS now uses '
    'PipeWire only: sabyos-installed-fix (ensure_pipewire_audio) installs '
    'pipewire, pipewire-pulse, wireplumber and pulseaudio-utils and purges '
    'pulseaudio (--no-remove, background apt, marker pipewire-audio-v1, log '
    '/var/lib/sabyos/audio-fix.log); sabyos-audio-user stops and masks the '
    'PulseAudio user units, starts pipewire.socket, pipewire-pulse.socket and '
    'wireplumber and then unmutes the default sink; the Plasma wrapper fills '
    'XDG_RUNTIME_DIR and starts sabyos-audio-user before Plasma; the unmute '
    'autostart entry runs in LXDE too; PLASMA_PACKAGES and the Store '
    'desktop-plasma extension include the PipeWire packages. Funkstrap: the '
    'bridge now writes <universeId>.png for every allowed game before Sober '
    'starts (bridge start, login, sabyos-funkstrap-launch --write-identity) '
    'and keeps allowed PNGs when another game joins (blocked and removed '
    'games are deleted); after a new permission a notification says to leave '
    'and rejoin the game if it does not react; the bridge retries X11 and finds '
    'the session XAUTHORITY file, and sabyos-funkstrap-setup reads DISPLAY '
    'and XAUTHORITY from the user systemd manager. sabyOS Report adds '
    'PipeWire/PulseAudio unit, process and package lines together with the '
    'pulse socket, kwinrc [Compositing]/startkderc/kwin_x11 environment '
    'flags and the cleanup marker, and the Sober data symlink, '
    'assets/content and setAssetFolder line. Stable and beta update feeds and '
    '/etc/sabyos-release are version 1.6.0.52.'
)

HOTFIX54 = (
    'Hotfix 54 (sabyOS 1.6.0.53): Plasma graphics speed on 8 GB machines '
    'and Funkstrap identity files. Graphics: sabyos-lowram (runs before the '
    'login screen) wrote Backend=XRender, GLCore=false and '
    'OpenGLIsUnsafe=true to ~/.config/kwinrc on machines with 8 GB RAM and '
    'less. XRender composites on the CPU, so Plasma was still slow with a '
    'low frame rate after Hotfix 53. sabyos-lowram now keeps the compositor '
    'on with the OpenGL backend (Backend=OpenGL, GLCore=true, '
    'OpenGLIsUnsafe=false, AllowTearing=true, Enabled=true, AnimationSpeed=0, '
    'effects off) and uses the new stamp lowram-1.6.0.53, so every user gets '
    'the new settings once. sabyos-plasma-session also moves old XRender '
    'settings back to OpenGL once (marker xrender-settings-cleanup-v1). '
    'Audio: Debian 12 plasma-pa depends on the pulseaudio package, so the '
    'purge pulseaudio step of 1.6.0.52 failed and repeated at each boot. '
    'sabyos-installed-fix now keeps the pulseaudio package when plasma-pa '
    'needs it (the daemon stays off with masked user units), disables '
    '/etc/xdg/autostart/pulseaudio.desktop, installs rtkit for realtime audio '
    'priority and writes the pipewire-audio-v1 marker; sabyOS Report shows '
    'audio-fix.log, the marker, rtkit and the pulseaudio autostart state. '
    'Funkstrap: the bridge checks every 5 seconds that enabled.png and the '
    'allowed <universeId>.png files exist and are current in Sober\'s '
    'asset_overlay and assets/content folders and writes them again if Sober '
    'removed or changed them. When a game join line was missed (for example '
    'after a bridge restart), the bridge reads the active universe from the '
    'end of Sober\'s log and logs each RPC command once per game. sabyOS '
    'Report shows GLCore, AnimationSpeed, the XRender cleanup marker, the '
    'low-RAM settings stamp, RPC command counts, RequestWindowPermission '
    'lines, the bridge process environment and the game, RPC and permission '
    'lines of the bridge log. Stable and beta update feeds and '
    '/etc/sabyos-release are version 1.6.0.53.'
)

HOTFIX55 = (
    'Hotfix 55 (sabyOS 1.6.0.54): uninstall the last update, with removed '
    'files and protected important files. The sabyOS Update app and '
    'sabyos-update can now uninstall the last update: new command '
    '"sudo sabyos-update --uninstall-last" (the same as --rollback). The '
    'Update app shows an "Uninstall last update" button and says what it '
    'does. Uninstall puts back the system files from before the update and '
    'the old version number, removes files that the update added and the '
    'old version does not need, and removes empty folders that the update '
    'created. Important files are never removed or changed by an update '
    'or uninstall: personal files in /home and /root, /boot, accounts '
    '(/etc/passwd, /etc/shadow, /etc/group, /etc/gshadow, /etc/sudoers, '
    '/etc/sudoers.d), /etc/fstab, /etc/hostname, /etc/hosts, '
    '/etc/machine-id, saved Wi-Fi profiles '
    '(/etc/NetworkManager/system-connections), /etc/ssh, /etc/ssl/private, '
    'the update backups in /var/lib/sabyos-updates and the install marker '
    '/etc/sabyos/installed. Saved settings (/etc/sabyos/update.conf, '
    '/etc/sabyos/sudo-password) are kept when an update added them. An '
    'update manifest that lists an important file is refused before any '
    'file changes. If an update fails halfway, all files are put back and '
    'the folders it created are removed. Stable and beta update feeds and '
    '/etc/sabyos-release are version 1.6.0.54.'
)

HOTFIX56 = (
    'Hotfix 56 (sabyOS 1.6.0.55): KDE Plasma login and KWin speed. A '
    'hidden Chrome Remote Desktop session started a second Plasma desktop at '
    'boot on display :20. Its kwin_x11 and plasmashell kept running in the '
    'background (high CPU use, low game FPS) and blocked the KDE Plasma '
    'login on the screen. sabyos-installed-fix now points Chrome Remote '
    'Desktop to the light LXDE desktop when it would start Plasma (one-time, '
    'per-user .chrome-remote-desktop-session; other desktops stay). Local '
    'LXDE login stops leftover Plasma units and processes; the Plasma '
    'wrapper counts only processes on the login display (Plasma now starts on '
    'the screen, not on the hidden remote display), sets the systemd '
    'user manager DISPLAY/XAUTHORITY for the session, and falls back to '
    'KWin\'s default OpenGL compatibility profile (GLCore=false, one-time '
    'cleanup glcore-settings-cleanup-v2) and UnredirectFullscreen=true for '
    'fullscreen games. sabyos-lowram stamp '
    'lowram-1.6.0.55. sabyOS Report adds a Chrome Remote Desktop section and '
    'the X display of kwin_x11 and other Plasma processes. Stable and beta '
    'update feeds and /etc/sabyos-release are version 1.6.0.55.'
)

HOTFIX57 = (
    'Hotfix 57 (sabyOS 1.6.0.56): KDE Plasma sound and the Plug and Play '
    'app. Plasma showed "No output or input devices found" because Chrome '
    'Remote Desktop imports its audio variables (PULSE_RUNTIME_PATH='
    '/run/user/1000/crd_audio, PULSE_SINK=chrome_remote_desktop_session, '
    'PIPEWIRE_REMOTE, ...) into the systemd user manager at boot and Plasma '
    'core processes are systemd user units. The Plasma volume applet '
    'connected to the CRD audio server, which has no hardware devices. '
    'sabyos-plasma-session and sabyos-audio-user --local now remove these '
    'variables from the Plasma session and the systemd user manager and '
    'set PULSE_SERVER to unix:$XDG_RUNTIME_DIR/pulse/native (the CRD LXDE '
    'desktop keeps its audio variables for remote sound). PulseAudio '
    'autospawn is off (system drop-in and user client.conf), PulseAudio '
    'units stay masked and PipeWire starts before Plasma. sabyOS Report '
    'shows session and systemd audio environment, the CRD audio folder, '
    '~/.config/pulse/client.conf, local PipeWire checks and a new Plug and '
    'Play section (files, state, logs, detect output). The Plug and Play '
    'app checks hardware in a background thread (QtConcurrent::run), shows '
    'apt-get output line by line, waits up to 120 seconds for the dpkg '
    'lock (DPkg::Lock::Timeout=120) and logs to '
    '~/.local/state/sabyos/pnp-gui.log. Stable and beta update feeds and '
    '/etc/sabyos-release are version 1.6.0.56.'
)

HOTFIX58 = (
    'Hotfix 58 (sabyOS 1.6.0.57): Magnify, LOCKDOWN Protocol, VRoid Studio, '
    'Funkstrap and Firefox downloads. sabyOS Magnifier no longer freezes the '
    'desktop after a mode switch: the Full screen overlay is a fresh '
    'override-redirect window (the window manager never moves it or restores '
    'an old geometry), keeps itself above other windows and takes input only '
    'on its toolbar, while Lens takes no input and Pane/Docked take all '
    'input. LOCKDOWN Protocol no longer stops with "A D3D11-compatible GPU '
    '(Feature Level 11.0, Shader Model 5.0) is required to run the engine.": '
    'sabyos-lockdown-fix --auto writes Vulkan when Engine.ini says DX11 or '
    'nothing, replaces DX12 on the stable Mesa driver (DX12 stays only with '
    'the new Mesa 25 driver), and removes renderer flags (-dx11, -d3d11, '
    '-dx12, -d3d12, -vulkan, -vulkan-1, LP_DX11=1, LP_DX12=1) from the '
    'LOCKDOWN Protocol Steam Launch Options. VRoid Studio no longer stays on '
    'the "Get Started" screen under Wine: the new helper sabyos-vroid-prep '
    'writes the first-run preferences file (terms, privacy policy and '
    'tutorial accepted) and the custom_items folder before VRoid starts, and '
    'sabyOS Report shows VRoid preferences and Player.log graphics lines. '
    'The Funkstrap bridge now asks for game permission when a game uses a '
    'window command or a window title without permission (Project: '
    'Afternight never sent RequestWindowPermission, so its permission PNG '
    'was missing). Firefox again asks where to save each download: '
    'browser.download.useDownloadDir is false and partial downloads start in '
    'the temporary folder, so .part files no longer stay in ~/Downloads. '
    'Stable and beta update feeds and /etc/sabyos-release are version '
    '1.6.0.57.'
)

HOTFIX59 = (
    'Hotfix 59 (sabyOS 1.6.0.58): every Wine version gets the Wine fixes and '
    'the Funkstrap NotImplementedException is fixed. New helper '
    'sabyos-wine-uxtheme-fix rewrites Wine\'s builtin '
    'uxtheme.SetWindowThemeAttribute (a stub that returns E_NOTIMPL) to '
    'return S_OK in every installed Wine and Proton tree: Wine 11, Wine 12, '
    'sabyWine, the Wine version list and GE-Proton/UMU-Proton. WPF UI apps '
    'such as Funkstrap no longer stop with "(0x80004001) '
    'System.NotImplementedException: The method or operation is not '
    'implemented." when they call Wpf.Ui.Interop.RemoveWindowCaption on '
    'Windows 11 mode; the fix was checked with Funkstrap on Wine 11 before '
    'and after the patch. New helper sabyos-wine-profilefix applies the '
    'Windows 10 mode, WPF font fallbacks, Microsoft DXC shader DLLs and '
    'PowerShell setup to Proton/umu profiles (sabyos-win-runner) and to '
    'direct wine/wineboot calls (sabyos-wine-exec), so every engine and '
    'profile uses the same fixes. sabyos-win-runner also reads '
    '<app>.runtimeconfig.json and installs the .NET 6 Desktop Runtime for '
    'any .NET 6 desktop app, not only Funkstrap. LOCKDOWN Protocol: '
    'sabyos-lockdown-fix --auto now always writes the native Vulkan '
    'renderer (DX12 is no longer kept), scans every *lockdown*protocol* '
    'project folder with the Windows, WindowsClient and WindowsNoEditor '
    'config folders and every .wine* profile, and also fixes the install '
    'level Config/DefaultEngine.ini. New sabyos-lockdown-watch autostart '
    'runs sabyos-lockdown-fix --auto when Steam or the game starts and '
    'while they run, so a saved Engine.ini written back by Steam Cloud gets '
    'Vulkan again. sabyOS Report has a LOCKDOWN Protocol section and the '
    'uxtheme fix state. sabyOS Magnifier Lens mode has a visible Exit '
    'button in the top-right corner that takes mouse input (the rest of the '
    'lens stays click-through) and the lens holds still while the cursor is '
    'inside it. Plug and Play matches more Linux drivers: Bluetooth, SD '
    'card readers, cameras, USB/Thunderbolt controllers, fingerprint '
    'readers, more Wi-Fi modules and Intel graphics firmware (Windows '
    '.sys/.inf drivers cannot run in the Linux kernel; the same hardware '
    'gets its matching Linux driver instead). The fixes did not use leaked '
    'source code; only public open-source Wine and Linux driver code was '
    'changed. Not verified on the laptop hardware. Stable and beta update '
    'feeds and /etc/sabyos-release are version 1.6.0.58.'
)

HOTFIX60 = (
    'Hotfix 60 (sabyOS 1.6.0.59): LOCKDOWN Protocol no longer crashes after a '
    'long black-screen pause, Funkstrap opens Roblox through Sober, Full '
    'screen Magnifier pans at the screen edges like Windows 11, sabyOS is '
    'simple without a terminal until Expert Linux is on, and Steam games '
    'start without Steam. LOCKDOWN Protocol was stopped by the Linux '
    'out-of-memory killer: the sabyOS Report showed 7.5 GB RAM with no swap, '
    'because older installs have no /etc/sabyos/installed marker and the '
    'swap file was never set up. sabyos-lowram now detects an installed '
    'disk system from its root filesystem (no boot=live, no live mounts) and '
    'writes /etc/sabyos/installed before sabyos-installed-fix runs. '
    'sabyos-swap follows the default 4 GB swap file when the user did not '
    'choose a setting, grows an old 2 GB /swapfile to 4 GB, retries with dd '
    'when fallocate/swapon fails, logs to /var/lib/sabyos/swap-apply.log and '
    'prints swap diagnostics; sabyos-installed-fix sets 4 GB, sabyos-lowram '
    'raises vm.swappiness to 60 when the swap file is active, and sabyOS '
    'Settings and Report show the 4 GB file and the swap state. Funkstrap '
    'showed "Roblox failed to launch." because RobloxPlayerBeta.exe cannot '
    'run under Wine. New sabyos-roblox-sober replaces RobloxPlayerBeta.exe in '
    'every Wine profile with a small Windows shim (roblox-sober-shim.exe, '
    'real file kept as .sabyos-orig); the shim writes '
    'Roblox\\logs\\sabyos-sober.log and starts Sober (Flatpak '
    'org.vinegarhq.Sober), the Linux Roblox runtime, so the Funkstrap Play '
    'button opens Roblox. A watcher keeps the shim in place after updates. '
    'sabyOS Magnifier Full screen mode now works like Windows 11: the view '
    'starts centered on the cursor and stays still while the cursor is in '
    'the middle of the screen; it pans only when the cursor comes near a '
    'screen edge, toward that edge, faster near the edge. Zoom changes keep '
    'the view center. New Expert Linux switch in sabyOS Settings > System '
    '(off by default): there is no terminal in simple mode; the terminal '
    'entries are hidden from menus and the taskbar, sabyos-terminal, konsole '
    'and lxterminal show a friendly message, sabyos-admin-run does not open '
    'a terminal and sabyOS Store refuses terminal programs. sabyOS Gaming '
    'Setup also runs without a terminal. New sabyos-steam-free "Steam Games '
    '(no Steam needed)" app starts installed Steam games without the Steam '
    'app: Windows games with Proton (GE-Proton, Proton Experimental, Proton '
    '9...) or Wine fallback, Linux games directly, with SteamAppId and a '
    'per-game compatdata prefix. Games that use Steam DRM or online '
    'multiplayer still need Steam. Stable and beta update feeds and '
    '/etc/sabyos-release are version 1.6.0.59.'
)

HOTFIX61 = (
    'Hotfix 61 (sabyOS 1.6.0.60): Funkstrap now starts Roblox, the Steam '
    'Games app starts Linux games without the list index error and hides '
    'Steam runtime tools, the no-password sudo setting works in remote '
    'sessions, and sabyOS has Bluetooth. Funkstrap still showed "Roblox '
    'failed to launch." because Wine\'s .NET FileSystemWatcher never reports '
    'the new Roblox log file, so Funkstrap waited 15 seconds and showed the '
    'error. sabyos-roblox-sober now writes a new log file for every launch, '
    'replaces RobloxPlayerBeta.exe in the Funkstrap Versions folder too, and '
    'patches the log wait in Funkstrap.exe (same file size, backup '
    'Funkstrap.exe.sabyos-orig): the wait is 0.25 seconds and the error '
    'branch is skipped. The Store copy in /opt is patched as root at boot and '
    'after a new Store install; the copies in the Wine profiles are patched '
    'before Funkstrap starts. Steam Games (no Steam needed) no longer fails '
    'with "Could not start the game: list index out of range" for Linux '
    'games, uses start scripts such as hl2.sh first, adds the game bin '
    'folder to LD_LIBRARY_PATH (libmimalloc.so for Portal and Half-Life 2) '
    'and hides Steam Linux Runtime, Proton, SteamVR and Steamworks Shared '
    'from the list. Games that use Steam DRM or online multiplayer still '
    'need Steam. The no-sudo-password setting now writes the desktop user '
    'directly in the sudoers rule and in the polkit rule without the '
    'local/active check, so Wi-Fi, Wi-Fi scans, Steam and other admin actions '
    'work in Chrome Remote Desktop and other remote sessions too; the user '
    'is saved in /etc/sabyos/sudo-password-user, old installs update the '
    'rules at boot and the installer writes the same rules. New Bluetooth '
    'app (Start menu > Bluetooth) opens the KDE pairing window '
    '(bluedevil-wizard); sabyOS Settings > Network & Wi-Fi has a Bluetooth '
    'card with the adapter state, paired devices, Open Bluetooth devices and '
    'Install Bluetooth support (BlueZ and bluedevil); sabyos-bluetooth also '
    'has status, scan, pair, connect, disconnect, trust, forget, on and off. '
    'sabyos-installed-fix enables bluetooth.service and clears a soft rfkill '
    'block at boot, and the KDE Plasma extension includes bluedevil. '
    'Stable and beta update feeds and /etc/sabyos-release are version '
    '1.6.0.60.'
)

HOTFIX62 = (
    "Hotfix 62 (sabyOS 1.6.0.61): Firefox downloads work again and LOCKDOWN "
    "Protocol uses much less memory. Firefox now saves every download directly "
    "to ~/Downloads without the save dialog: browser.download.useDownloadDir "
    "is locked true, partial files stay in the temporary folder "
    "(browser.download.start_downloads_in_tmp_dir=true), and the XDG desktop "
    "portal file picker is off, so file pickers use GTK directly. "
    "sabyos-installed-fix repairs old Firefox download prefs in every profile "
    "(useDownloadDir=false, folderList values 0/3 or a broken custom folder, "
    "always_ask_before_handling_new_types=true), gives root-owned or "
    "non-writable ~/Downloads folders back to the user, fixes user-dirs.dirs "
    "when XDG_DOWNLOAD_DIR points to a missing folder and replaces a regular "
    "file named Downloads with a folder. sabyos-lockdown-fix now adds a "
    "low-memory [SystemSettings] block to every LOCKDOWN Protocol Engine.ini: "
    "r.Streaming.PoolSize=512, r.Streaming.MaxTempMemoryAllowed=32, "
    "r.Shadow.Virtual.Enable=0, 1024 px shadow maps, no Lumen GI or "
    "reflections (r.DynamicGlobalIlluminationMethod=0, r.ReflectionMethod=0), "
    "no volumetric fog or SSR, FXAA (r.AntiAliasingMethod=1), "
    "r.ScreenPercentage=67 and t.MaxFPS=60. The block is also added when the "
    "Vulkan renderer is already set; Engine.ini.sabyos-backup and "
    "sabyos-lockdown-fix undo restore the old file. The watcher runs every "
    "15 seconds while Steam or the game runs and logs only real changes. "
    "Steam Games (no Steam needed) starts LOCKDOWN Protocol with WINEDEBUG=-all, "
    "PROTON_LOG=0, DXVK_LOG_LEVEL=none, VKD3D_DEBUG=none and MALLOC_ARENA_MAX=2. "
    "sabyOS Report shows low_memory=yes/no for each Engine.ini. The 4 GB disk "
    "swap file stays as a safety buffer, but the game should need little or no "
    "swap. Stable and beta update feeds and /etc/sabyos-release are version "
    "1.6.0.61."
)

HOTFIX63 = (
    "Hotfix 63 (sabyOS 1.6.0.62): Wi-Fi scans no longer ask for the "
    "administrator password, Bluetooth has its own Settings tab with Scan for "
    "devices and Pair, and Steam Games (no Steam needed) starts Proton games "
    "and Portal 2: Community Edition. A new polkit rule "
    "(50-sabyos-wifi-scan.rules) lets netdev, sudo and wheel users scan for "
    "nearby Wi-Fi networks without a password prompt; changing a connection "
    "still asks when the sudo password is on, and sabyos-installed-fix writes "
    "the rule at boot. sabyOS Settings has a Bluetooth tab after Network & "
    "Wi-Fi with Turn Bluetooth on/off, Scan for devices, the device list, "
    "Pair, Connect, Disconnect, Forget, Open Bluetooth devices and Install "
    "Bluetooth support. sabyos-bluetooth is now a POSIX shell script and "
    "sabyos-steam-free is now a C++/Qt5 program (no Python). Steam Games "
    "starts Windows games through the installed Steam Linux Runtime "
    "(_v2-entry-point --verb=waitforexitandrun -- proton waitforexitandrun "
    "game.exe), like the Steam client, then umu-launcher, then direct Proton "
    "or Wine; a small filelock module (/usr/lib/sabyos/pyfilelock) fixes "
    "direct Proton starts when python3-filelock is missing. Portal 2: "
    "Community Edition (appid 440000) and games with bin/linux64 run through "
    "the Steam Linux Runtime sniper without a forced LD_LIBRARY_PATH. Stable "
    "and beta update feeds and /etc/sabyos-release are version 1.6.0.62."
)

HOTFIX64 = (
    "Hotfix 64 (sabyOS 1.6.0.63): new winver command and About sabyOS "
    "dialog, like Windows 11 winver. Run winver to open a sharp-edged dialog "
    "that shows sabyOS 1.6.0, Version Green Bloom (OS build 1.6.0.63), the "
    "copyright line, Debian 12 (bookworm) base, kernel, desktop and the "
    "active Saby Green or Dex Pink theme. winver --text prints the version "
    "details in a terminal, winver --version prints the version and OS build, "
    "and winver --help shows the options. With no display, winver prints the "
    "text. /usr/local/bin/sabyos-winver is a new C++/Qt5 program (no Python; "
    "source in src/winver/) and About sabyOS (winver) is in the Start menu. "
    "Only the winver layout and text format are copied from Windows 11; no "
    "Microsoft code, logo or other assets are used and no background process "
    "is added. Stable and beta update feeds and /etc/sabyos-release are "
    "version 1.6.0.63."
)

HOTFIX65 = (
    "Hotfix 65 (sabyOS 1.6.0.64): sound volume and mute state are saved in "
    "~/.local/state/sabyos/audio-volume.conf and restored at login (no more "
    "forced 80%); sabyos-audio-init keeps the saved ALSA mixer state; the "
    "screensaver no longer grabs the keyboard or covers the lock screen and "
    "sabyos-installed-fix patches Breeze LockScreenUi.qml (KDE bug 439604 / "
    "450753) so the password box gets keyboard focus; Bluetooth helper "
    "install checks bluedevil/kcm_bluetooth.so, installs bluez and bluedevil "
    "with apt lock timeout and Dpkg options, shows errors and the Bluetooth "
    "app installs missing support on open; Steam Games sets "
    "STEAM_COMPAT_APP_ID, STEAM_COMPAT_PROTON, STEAM_COMPAT_TOOL_PATHS, "
    "STEAM_COMPAT_MOUNTS and STEAM_COMPAT_SHADER_PATH for Proton runtime "
    "starts, logs the game exit code, and sabyOS Report shows steam-free.log, "
    "UE4SS state and LOCKDOWN Protocol logs/crashes; Plug and Play installs "
    "Linux drivers with --no-upgrade, saves newly added packages in "
    "/var/lib/sabyos/pnp-driver-backup.txt and adds sabyos-pnp rollback and "
    "Remove added drivers (Windows .sys/.inf drivers cannot run on Linux). "
    "Stable and beta update feeds and /etc/sabyos-release are version "
    "1.6.0.64."
)

NOTES = (
    "sabyOS 1.6.0 Green Bloom: new Recovery boot menu (live ISO GRUB/ISOLINUX "
    "and installed GRUB entry) that starts with sabyos.recovery=1 and opens "
    "the new sabyOS Storage Space app to expand or retract ext2/3/4 partitions; "
    "Super Smash Flash 2 moved to the sabyOS Community repo (GitHub release "
    "ssf2-1.4.0.1, Store Community tab); smaller ISO (removed AppStream icon "
    "cache, Breeze_Snow icon theme, caches, logs and temp files); version text "
    "and feeds updated to 1.6.0; boot fix (same-day ISO update): the first "
    "1.6.0 ISO showed a black screen with only a cursor (folders had mode 700 "
    "and no setuid bits; build-iso.sh now runs tools/fix-permissions.sh), SDDM "
    "preselects the desktop from the boot entry (full session path), Storage "
    "Space reads the disk list and the free space for Expand on Debian 12 "
    "(lsblk without the PARTN column, disk size from sysfs instead of the "
    "missing sfdisk lastlba field), and low-RAM boot no longer leaves "
    "root-owned KDE config files in the "
    "user's home folder; hotfix 2 (update 1.6.0.1): sabyOS Store app details "
    "page with longer descriptions, screenshots from screenshots.debian.net, "
    "Flathub and community screenshots, and Open and Uninstall buttons for "
    "installed apps; the Installed tab lists installed Debian packages, "
    "extensions and community apps and Search finds every curated app; the "
    "SDDM lock screen desktop menu now works on SDDM 0.19 so LXDE can be "
    "chosen; hotfix 3 (update 1.6.0.2): desktop themes. New Saby Green (default) "
    "and Dex Pink themes with a Desktop theme picker in sabyOS Settings. Saby "
    "Green now uses green and dark green icons (SabyGreen icon theme) and a "
    "green GTK theme. Dex Pink adds the DexPatch style pink theme: pink icons "
    "(DexPink icon theme), pink GTK, Openbox, LXDE panel and Plasma color and "
    "desktop themes, pink wallpaper made from the supplied MEGA image, pink SDDM "
    "login screen, pink Plymouth boot splash, pink neofetch art and pink sabyOS "
    "apps (Settings, Store, Update, Task Manager, Screensaver, Storage, error "
    "dialog and desktop version badge). Both themes work on KDE Plasma and LXDE "
    "and apply to the login screen, boot splash and every user." + HOTFIX4 + HOTFIX5 + HOTFIX6 + HOTFIX7 + HOTFIX8 + HOTFIX9 + HOTFIX10 + HOTFIX11 + HOTFIX12 + HOTFIX13 + HOTFIX14 + HOTFIX15 + HOTFIX16 + HOTFIX17 + HOTFIX18 + HOTFIX19 + HOTFIX20 + HOTFIX21 + HOTFIX22 + HOTFIX23 + HOTFIX24 + HOTFIX25 + HOTFIX26 + HOTFIX27 + HOTFIX28 + HOTFIX29 + HOTFIX30 + HOTFIX31 + HOTFIX32 + HOTFIX33 + HOTFIX34 + HOTFIX35 + HOTFIX36 + HOTFIX37 + HOTFIX38 + HOTFIX39 + HOTFIX40 + HOTFIX41 + HOTFIX42 + HOTFIX43 + HOTFIX44 + HOTFIX45 + HOTFIX46 + HOTFIX47 + HOTFIX48 + HOTFIX49 + HOTFIX50 + HOTFIX51 + HOTFIX52 + HOTFIX53 + HOTFIX54 + HOTFIX55 + HOTFIX56 + HOTFIX57 + HOTFIX58 + HOTFIX59 + HOTFIX60 + HOTFIX61 + HOTFIX62 + HOTFIX63 + HOTFIX64 + HOTFIX65 + " Includes "
    "all 1.5.1 and earlier features."
)


def included(rel):
    rel = rel.replace(os.sep, "/")
    if rel in EXCLUDE_EXACT:
        return False
    if any(rel.startswith(p) for p in EXCLUDE_PREFIXES):
        return False
    if any(part in EXCLUDE_PARTS for part in rel.split("/")):
        return False
    if rel.endswith(".pyc"):
        return False
    return True


def collect():
    paths = []
    for base, dirs, files in os.walk(OVERLAY):
        dirs[:] = sorted(d for d in dirs if d not in EXCLUDE_PARTS)
        for name in sorted(files):
            full = os.path.join(base, name)
            if os.path.islink(full) or not os.path.isfile(full):
                continue
            rel = os.path.relpath(full, OVERLAY).replace(os.sep, "/")
            if included(rel):
                paths.append(rel)
    return paths


def sha256_file(path):
    digest = hashlib.sha256()
    with open(path, "rb") as fh:
        for chunk in iter(lambda: fh.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def build_channel(channel, notes):
    out_dir = os.path.join(UPDATES, channel)
    files_dir = os.path.join(out_dir, "files")
    manifest_path = os.path.join(out_dir, "manifest.json")
    version = "1.6.0.64"
    codename = "Green Bloom"
    released = "2027-01-01"
    if os.path.isdir(files_dir):
        shutil.rmtree(files_dir)
    os.makedirs(files_dir, exist_ok=True)
    entries = []
    for rel in collect():
        src = os.path.join(OVERLAY, rel)
        dst = os.path.join(files_dir, rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copyfile(src, dst)
        os.chmod(dst, 0o755 if os.access(src, os.X_OK) else 0o644)
        mode = "0755" if os.access(src, os.X_OK) else "0644"
        entries.append({
            "path": rel,
            "url": "files/" + rel,
            "sha256": sha256_file(dst),
            "mode": mode,
        })
    manifest = {
        "version": version,
        "channel": channel,
        "codename": codename,
        "released": released,
        "notes": notes,
        "files": entries,
    }
    with open(manifest_path, "w", encoding="utf-8") as fh:
        json.dump(manifest, fh, indent=2)
        fh.write("\n")
    return len(entries)


def main():
    notes = NOTES
    if "--notes-file" in sys.argv:
        idx = sys.argv.index("--notes-file")
        if idx + 1 < len(sys.argv):
            notes = open(sys.argv[idx + 1], encoding="utf-8").read().strip()
    for channel in ("stable", "beta"):
        count = build_channel(channel, notes)
        print("%s: %d files" % (channel, count))


if __name__ == "__main__":
    main()

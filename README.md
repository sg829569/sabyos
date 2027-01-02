<p align="center">
  <img src="artwork/sabyos-logo.svg" width="96" alt="sabyOS logo">
</p>

# sabyOS 1.6.0 "Green Bloom"

A full Linux operating system with a Windows 11 style desktop, a classic
Windows Me style green background, a dark green theme, and a small download
that fits on a 1.5 GB USB drive. It starts as a live desktop straight from the
USB stick and can also install itself to the hard drive. It is built on
Debian 12 (bookworm) with KDE Plasma 5.27 and LXDE, a very light desktop for
low-end gaming on 8 GB, 4 GB or less RAM. You can pick either desktop at live
boot, at the lock screen, and in the installer (both, or only one). It also
runs in VMware.

Two desktop themes work on **both** KDE Plasma and LXDE: **Saby Green**
(default, green and dark green icons) and **Dex Pink** (DexPatch style pink:
pink icons, plum panels, the supplied animated GIF wallpaper on KDE Plasma
(a flat image on LXDE), pink login screen, boot splash and pink sabyOS apps).
Change the theme in **sabyOS Settings > Personalization** or with
`sudo sabyos-theme system-apply dex-pink` / `saby-green`. The active theme is
saved in `/etc/sabyos/theme`.

## Write sabyOS to a USB stick (Chromebook Recovery Utility and others)

The GitHub release has two files with the same bytes:

- `sabyOS-1.6.0-amd64.iso` - for `dd`, Rufus (DD mode), Ventoy and balenaEtcher.
- `sabyOS-1.6.0-amd64.bin` - for the **Chromebook Recovery Utility**, because it
  only shows `.bin` files. It is the same image with the same SHA-256.

Chromebook Recovery Utility steps:

1. Install **Chromebook Recovery Utility** from the Chrome Web Store.
2. Download `sabyOS-1.6.0-amd64.bin` from the release page.
3. Open the app, click the gear icon (top right), and choose **Use local image**.
4. Choose the `.bin` file. Choose the USB stick (4 GB or more) and click
   **Continue**, then **Create now**. All data on the USB stick is erased.
5. On a normal PC, open the boot menu (F12, F9, Esc or F2 at start) and pick
   the USB stick, then choose **Start sabyOS**. On a Chromebook, see **Install
   sabyOS on a Chromebook** below (MrChromebox firmware: RW_LEGACY with Ctrl+L
   at the Developer Mode screen, or UEFI Full ROM).

Already downloaded the ISO? Make the `.bin` on any PC or in the Chromebook
Linux terminal:

```sh
python3 tools/make-cru-image.py sabyOS-1.6.0-amd64.iso          # writes sabyOS-1.6.0-amd64.bin
python3 tools/make-cru-image.py sabyOS-1.6.0-amd64.iso --zip    # also writes a .zip for the Utility
```

The bytes are not changed. On a Chromebook you can also rename the ISO in the
Files app so that its name ends in `.bin` (Downloads, two-finger click >
Rename). The Utility writes the raw image to the USB stick; it does not check
that the image is ChromeOS.

### Install sabyOS on a Chromebook

Can the Chromebook Recovery Utility install sabyOS on the Chromebook itself?
No. The Utility only writes a USB stick or SD card. It cannot write to the
Chromebook's internal disk. Make the sabyOS USB stick with the Utility, start
from that stick, and install sabyOS to the internal disk with the sabyOS
installer:

1. **Check the CPU.** sabyOS is amd64 (Intel or AMD x86_64) only. ARM
   Chromebooks cannot run it. Open **Chromebook install check** in the menu
   (or run `sabyos-chromebook`): it shows the board, the CPU type and the
   boot mode of the computer it runs on.
2. **Make the USB stick** with the Chromebook Recovery Utility and
   `sabyOS-1.6.0-amd64.bin` (see above).
3. **Firmware.** Stock Chromebook firmware does not install sabyOS to the
   internal disk. Flash MrChromebox firmware with the Firmware Utility Script
   from `mrchromebox.tech` (it can back up the stock firmware first):
   - **RW_LEGACY (AltFW):** keeps ChromeOS and adds a Linux boot option.
     Press Ctrl+L at the Developer Mode screen. No write-protect change is
     needed. Some hardware (for example touchscreens) may not work, and you
     press Ctrl+L at each boot.
   - **UEFI Full ROM:** removes ChromeOS and turns the Chromebook into a
     normal UEFI PC. It needs the firmware write-protect disabled. This is
     the best choice when sabyOS should be the only system on the disk.
4. **Start from the USB stick** (Ctrl+L at the Developer Mode screen with
   RW_LEGACY; Esc at the coreboot screen with UEFI Full ROM), open **Install
   sabyOS** and choose the internal disk. The installer saves the partition
   table before it changes a disk. Test the live desktop first: nothing is
   written to the internal disk until you start the installer.
5. **Sound and extra keys.** Many Chromebooks need the audio setup script
   from the chrultrabook guide (`docs.chrultrabook.com`,
   `chromebook-linux-audio`). sabyOS has Linux kernel 6.12; the chrultrabook
   guide recommends kernel 6.19 or newer for full support, so some
   Chromebook hardware may not work yet.

**Hotfix 6 (sabyOS 1.6.0.5):** sabyOS Settings is now a C++/Qt5 app with Saby
Green and Dex Pink theme support and all pages (Accounts, Personalization,
Apps, System, Mouse, Update & security, About, Log). Theme changes apply
faster, Wine windows follow the theme, the sabyOS version is baked into the
desktop wallpaper instead of a badge app, Dex Pink uses the animated GIF as
the Plasma wallpaper, the installed system is smaller, and the ISO limit is
1.5 GB. Unity apps with transparent overlay windows (for example Mate Engine
with a VRM model) are optimized: sabyos-win-runner detects them, uses
GE-Proton 11-19 with layered window alpha and direct present, and starts the
light xcompmgr compositor on LXDE. Plasma keeps its compositor on for
transparent windows, also on 4 GB machines with the XRender backend. Unity
apps get a 4-core CPU topology on CPUs with more than 4 threads.

**Hotfix 20 (sabyOS 1.6.0.19):** New startup and shutdown sounds made with
a "singing dot" epicycle instrument (a pen dot that draws turning circles:
height is pitch, sideways speed is loudness; no Microsoft or third-party
audio). Startup is faster: no 4-second sleep before the startup sound, 2-second
boot menu (live and installed), shorter first-run wait. The dpkg bug "apt
thinks libc6 is missing" is not in the ISO (fixed in Hotfix 17); the boot
fix now also repairs missing stanzas in `/var/lib/dpkg/status` from
`status-old` on older installed systems. Bigger recovery: the installer saves
the partition table of every disk before partitioning, and the new **sabyOS
Recovery** app (`sabyos-recovery`, in the Recovery boot entries) restores a
saved partition table, clears the Windows NTFS dirty flag and adds the
Windows UEFI boot entry, repairs the sabyOS GRUB boot loader, and starts
TestDisk and PhotoRec. **OS customization:** any colors, any wallpaper, your
own startup/shutdown sounds; new `sabyos-theme` commands (`new`, `export`,
`import`, `import-url`, `install`, `remove`); new **Customization** tab in
sabyOS Store with **Create a theme**, **Apply**, **Share** and community
themes; the sabyOS Community repo has a `themes/` section with three example
themes and `docs/THEMES.md`. **Debian 13 (Trixie) tools:** new
`sabyos-debian13` app makes a separate Debian 13 chroot in
`/opt/sabyos-debian13` with its own C library and packages, so Debian 13
never tangles with Debian 12 (`debootstrap` is in the ISO; optional installer
item). New **sabyOS Media** viewer for pictures, music and videos (live
desktop, installer item, and `sabyos-media_1.6.0_all.deb` in the Community
store). **Live USB persistence:** new "keep changes on USB" boot entries and
`sabyos-live-persist` helper; with persistence on, `sabyos-update` updates the
live USB without writing the ISO again.

**Hotfix 21 (sabyOS 1.6.0.20):** The live boot no longer stops at the Plug and
Play hardware check. `sabyos-pnp.service` no longer runs before the login
screen: it has no boot order against SDDM, starts in parallel with the rest
of the boot, and has a time limit and a clean kill, so a slow driver or
module cannot hold SDDM. The live **Hardware check
and driver download** window (`sabyOS Plug and Play`) no longer opens by
itself at live login; it is still in the menu as **Plug and Play Drivers**
(`sabyos-pnp gui`). The two **Recovery** boot entries pass `sabyos.pnp=0`
and skip the Plug and Play check, so the recovery desktop starts even when a
driver has a problem. **Windows file rescue:** new **Copy Windows files to a
USB disk...** button in sabyOS Recovery and the command `sabyos-recovery
--rescue-files DEST [--source DEV]` copy Desktop, Documents, Downloads,
Pictures, Music, Videos, Favorites, Contacts, Links, Saved Games, Searches
and OneDrive from every Windows user profile to a USB disk. The Windows
disks are mounted read-only (also when they are dirty or hibernated) and are
not changed. New **Chromebook install check** app (`sabyos-chromebook`) and
the section **Install sabyOS on a Chromebook** below.

**Hotfix 22 (sabyOS 1.6.0.21):** Fixed the **sabyOS Store "Install failed"**
message that shows Debian apt errors such as `Release file for
http://deb.debian.org/debian/dists/bookworm-updates/InRelease is not valid
yet (invalid for another 46min 20s)`. The old ISO had no NTP client, so the
computer clock could be wrong and apt refused the Debian Release files.
New `sabyos-clock` helper and `sabyos-clock.service` sync the time from an
HTTPS time server at every boot, keep the hardware clock in UTC and turn on
`systemd-timesyncd` (included in new ISOs; older installed systems install
it in the background). The clock service has no start order against SDDM, so
it never holds the login screen. The Store helper and sabyOS Update now see
this apt error, sync the clock and try the package list update again; as a
last fallback they use `-o Acquire::Check-Date=false`. Check the clock with
`sabyos-clock status` or correct it with `sudo sabyos-clock fix`. **Lower
RAM use at idle on computers with 8 GB RAM or less:** Low RAM mode now puts
the light KDE settings in `/etc/xdg` and masks optional user services in
`/etc/systemd/user`, so they also apply to the live user and before the
first login. KWin keeps its compositor on with the light XRender backend
and no animations; the global-menu bridge, Baloo indexer and runner stay
off; PackageKit and ModemManager stop at idle (PackageKit starts again when
an app store needs it). The apt PackageKit hook now notifies PackageKit only
when it is already running, so apt and dpkg at boot do not start it. Low RAM
mode also turns off the optional kded5 modules with their real names (global
menu, Baloo search, Apper, proxy scout, timezone watcher, remote and
free-space notifiers). sabyOS Store now loads the 64,000-package Debian 12
list only on a search, the Debian 12 repo tab, Debian categories or
Installed; in the 8 GB QEMU test it used 153 MB on the featured page instead
of 464 MB, and 230 MB with the Debian list loaded.

**Hotfix 25 (sabyOS 1.6.0.24):** Fixed **"Could not connect ... The command
took too long."** and added a Wi-Fi problem report. The connect helper could
run three NetworkManager tries with 45 seconds of waiting each (up to about
135 seconds), but the QR scanner stopped it after 120 seconds, so the real
error was lost. `sabyos-network-setup connect` now removes old saved
profiles for the network and makes one clean `nmcli device wifi connect`
with the password (wait 60 seconds); if that fails it makes one short
compatibility retry (wait 35 seconds) that uses the real MAC address when
the random MAC option is on (some routers block random MAC addresses) and
WPA3 SAE when the scan shows a WPA3-only router. The helper always ends
with the real NetworkManager error, and the QR scanner now waits up to 180
seconds. On failure the helper writes `~/sabyos-wifi-report.txt` (no
password) with the nmcli commands and output, device status, scan result,
profile settings, NetworkManager journal, Wi-Fi driver and modules, power
save state and kernel messages; the error dialog shows the file path. New
command: `sabyos-network-setup wifi-report`. Wi-Fi power saving is now off
by default (`/etc/NetworkManager/conf.d/sabyos-wifi-powersave.conf`, `wifi.powersave=2`)
and the connect helper reloads the NetworkManager configuration first.

**Hotfix 26 (sabyOS 1.6.0.25):** Saved the **Wi-Fi password**, made the **sudo
password setting stay**, fixed **"(wlp2s0) IP configuration is unavailable"**
with a DHCP retry, made window edges **sharp**, cut **RAM use** and added
**7-Zip**. `sabyos-network-setup connect` now keeps the saved Wi-Fi profile
instead of deleting it: it stores the password in the profile (`psk-flags=0`)
with auto-connect, retries=0, power saving off and IPv4/IPv6 automatic, so a
saved network connects with an empty password field (Settings shows
`[saved]` and "Saved password - leave empty to connect"). When
NetworkManager reports an IP configuration or DHCP error, one retry in the
same profile uses `ipv4.dhcp-client-id=none` (some routers do not answer DHCP
with a client-id, but phone hotspots do), plus the real MAC address when the
random MAC option is on and WPA3 SAE for a WPA3-only router; the working
settings stay in the profile after success. `sabyos-sudo-password` keeps the
mode in `/etc/sabyos/sudo-password`, "Ask for my password" also moves the
live-session rules aside (so it really asks on the live USB too), and
`sabyos-installed-fix` enforces the saved mode at every boot; Settings shows
a warning dialog when a change fails. `sabyos-lowram` and the Ubuntu font
rewrite in `sabyos-installed-fix` now apply once per settings version (stamp
files), so KWin, font, effects and autostart settings stay as saved. New
`breezerc` files turn window shadows off (`ShadowSize=ShadowNone`, thin dark
border), `kwinrc` adds `GLTextureFilter=1` and `AnimationDurationFactor=0`,
and low-RAM systems stop and block Avahi and CUPS browsing. The ISO includes
`p7zip-full` (`7z`) and `unrar-free` for Ark; installed systems install them
in the background at boot, and `sabyos-check-deps` checks for `7z`.

**Hotfix 27 (sabyOS 1.6.0.26):** Fixed **Realtek RTL8822CE Wi-Fi DHCP
timeouts** (power saving), added **touchpad support** and **fingerprint
reader support**. The Wi-Fi report shows a Realtek RTL8822CE card
(`rtw_8822ce`, modules `rtw88_8822ce` / `rtw88_8822c` / `rtw88_pci` /
`rtw88_core`): the WPA2 network was found but DHCP got no IP address. New
`/etc/modprobe.d/sabyos-rtw88.conf` sets `options rtw88_pci disable_aspm=1`
and `options rtw88_core disable_lps_deep=1`, so the card stays awake for
routers that do not answer DHCP while ASPM and deep low-power states are
on; restart the computer once after the update. The Wi-Fi report has a
"Realtek rtw88 power fix" section with the config file and the active
`disable_aspm` / `disable_lps_deep` values, and a DHCP error says to restart
when the fix is not active yet. Touchpad: new
`/etc/X11/xorg.conf.d/50-sabyos-touchpad.conf` sets the libinput defaults
for KDE Plasma and LXDE (tap to click, two-finger scrolling, no natural
scrolling, tapping drag, disable the touchpad while typing) and
`/etc/modules-load.d/sabyos-touchpad.conf` loads `i2c_hid_acpi` and
`hid_multitouch` at boot. Settings > Mouse & Touchpad has a Touchpad card
with the detected touchpad, loaded modules and switches for tap to click,
two-finger scrolling, natural scrolling and typing protection; the new
helper `sabyos-touchpad` shows status or saves the settings (log out and
sign in again to use them). Fingerprint: the ISO includes `fprintd`,
`libpam-fprintd` and `libfprint-2-2`; installed systems install `fprintd`
and `libpam-fprintd` in the background at boot. New Settings > Fingerprint
page and `sabyos-fingerprint` helper: show the reader, add a fingerprint
(touch the reader about 5 times), remove fingerprints, install support and
turn fingerprint sign-in on or off. Fingerprint PAM blocks are added only
when a fingerprint is saved: the login screen (SDDM), the KDE lock screen
(`/etc/pam.d/kde`) and sudo accept the password as before, or Enter with an
empty password and then a finger touch. The common PAM stack is not
changed, so pkexec and other administrator prompts still ask for the
password, and fingerprint sign-in turns off when the last fingerprint is
removed. `sabyos-installed-fix` writes the new hardware config files and
installs the fingerprint packages on older installed systems. The Windows
driver for the same Wi-Fi card is the Realtek WLAN driver
(`netrtwlane.inf` / `rtwlane.sys`, version 2024.x), not the Linux `rtw88`
driver.

**Hotfix 29 (sabyOS 1.6.0.28):** **Wi-Fi Internet test and repair when the
Wi-Fi connects but there is no Internet.** After a Wi-Fi connection starts,
`sabyos-network-setup connect` now tests real Internet access (TCP to a
public IPv4 address, a DNS lookup and a small HTTP page). If the test fails,
sabyOS turns IPv6 off for that Wi-Fi profile and sets DNS to `1.1.1.1` and
`8.8.8.8` (some routers, for example Comcast/Xfinity gateways, advertise
IPv6 DNS servers that can time out, and then all apps hang). If the Internet
still fails, sabyOS tries a static IP address again and tests the Internet;
the fallback turns IPv6 off and tries `.254`, `.253` and `.252` first, then
`.250` down, and keeps the static IP only when the Internet works. New
command `sudo sabyos-network-setup fix-internet ["SSID"]` repairs the
connected Wi-Fi without waiting for DHCP. The Wi-Fi report has a new
"Internet test (Hotfix 29)" section with the device DNS servers.

**Hotfix 36 (sabyOS 1.6.0.35):** **Steam menus on LXDE, UE4SS helper
cache and DexPatch injection.**

- **Steam context menus on LXDE/Openbox.** A right click in the Steam
  client or in the Steam in-game overlay opened a menu that did not take
  clicks, and clicks stopped to work. Openbox sends a focus request (and
  so an unfocus event) before every pointer click; Steam's menus close
  again or lose the click when that happens (Valve issue
  `steam-for-linux#9273`; Steam has the same option under Settings >
  Interface > Enable context menu focus compatibility mode). The Client
  mouse bindings of the Openbox config now focus a window only when it
  has no focus. The stock `/etc/xdg/openbox/LXDE/rc.xml` is changed,
  `sabyos-installed-fix` updates `~/.config/openbox/lxde-rc.xml` for
  every user at boot (the next boot or desktop login uses it), and
  `sabyos-theme` applies the same fix whenever it writes an Openbox config
  (the live session at login through `sabyos-first-run`, theme switches,
  new users from `/etc/skel` and installed systems).
- **UE4SS helper cache.** `sabyos-lockdown-ue4ss` failed with
  `UE4SS was not installed: [Errno 13] Permission denied:
  /var/lib/sabyos/lockdown-ue4ss/...zip.part-...` when a normal user ran
  it and the system cache had no zip. It now saves the zip in
  `~/.cache/sabyos/lockdown-ue4ss/` when `/var/lib/sabyos/lockdown-ue4ss/`
  is not writable, still uses a valid zip in the system cache, and falls
  back to a temporary folder when neither cache can be written (the
  helper removes that folder after the install).
  `sabyos-lockdown-ue4ss status` shows `cached_zip.user_path` and
  `user_exists`.
- **DexPatch injection (DexLauncher).** DexLauncher's Load button could
  stop with ld.so errors from `LD_PRELOAD`: `wrong ELF class: ELFCLASS32`
  and `libc.so.6: version 'GLIBC_2.38' not found`. DexLauncher starts
  Proton's `wine64` with the full environment of the running game, and
  the preload libraries in it need a newer glibc than Debian 12 has. New
  helper `/usr/local/bin/sabyos-lockdown-dexpatch` does the same steps as
  DexLauncher's Load button (stage `DexHelper.exe` and the downloaded
  `DexPatch.dll` in the game's Proton prefix and run `DexHelper.exe
  inject`) and starts `wine64` without `LD_PRELOAD` and `LD_AUDIT`. It
  uses the files DexLauncher keeps in
  `~/.local/share/DexLauncher/DexHelper.exe` and
  `~/.local/share/DexPatch/dexpatch/DexPatch.dll`, finds the running game
  in `/proc`, and adds the Proton library folders to `WINEDLLPATH` and
  `LD_LIBRARY_PATH`. Run it while LOCKDOWN Protocol runs:
  `sabyos-lockdown-dexpatch` (inject), `sabyos-lockdown-dexpatch status`
  (JSON) or `sabyos-lockdown-dexpatch help`. `sabyos-check-deps` checks
  the new helper.

**Hotfix 72 (sabyOS 1.6.0.71):** **RiceMod starts with Proton 11, and Steam uses fewer GPU resources.**

- **RiceMod works with Proton 11 and newer.** RiceLauncher starts
  `RiceHelper.exe` with the running game's Proton `wine` directly, so
  Proton 11 wine fails on Debian 12 with
  `libc.so.6: version 'GLIBC_2.38' not found` and
  `the loader stopped before it finished (exit code 1)`.
  `sabyos-installed-fix` now wraps a downloaded `RiceLauncher` binary
  (same as `DexLauncher`) as `RiceLauncher.sabyos-real` plus a small
  wrapper that starts it with `/usr/local/lib/sabyos-dexlauncher-shim.so`.
  The shim runs Proton's wine inside the game's Steam Linux Runtime 4
  (`proton runinprefix`), which has the newer libraries. The wrapper stays
  when RiceLauncher updates itself or is downloaded again. It matches
  `RiceLauncher` (also with suffix, dash or `.`), `rice-launcher*` and
  `ricemod-launcher*` up to 4 folders deep in each home folder.
- **Steam optimization.** `sabyos-installed-fix` sets Steam's Low
  Performance Mode, Low Bandwidth Mode and Disable Community Content in
  every `userdata/*/config/localconfig.vdf`, sets `GPUAccelWebViewsV3=0`
  in `~/.steam/registry.vdf`, and starts Steam from the desktop entry with
  `-cef-disable-gpu`. The Library loads less content and its web views use
  software rendering, which keeps the GPU and CPU free for the game. This
  runs once for each user (marker `~/.config/sabyos/steam-optimize-v1`),
  only when Steam is not running, and keeps a backup of each changed file
  as `<file>.sabyos-backup`. `sabyos-gaming-optimize` and
  `sabyos-steam-install` show a short note about it.
- **Not verified on the laptop hardware.** Checked with host tests and fake
  files only; the real RiceMod launch, the Steam UI and the Proton runtime
  were not run. The ISO is not rebuilt.

**Hotfix 71 (sabyOS 1.6.0.70):** **File and upload buttons work, volume and System Settings changes stay saved, and Funkstrap works with Sober.**

- **File and upload buttons in apps.** The Qt apps `sabyos-media`,
  `sabyos-report`, `sabyos-screenshot`, `sabyos-store`, `sabyos-wifi-qr`,
  `sabyos-recovery` and `sabyos-support` now use
  `QFileDialog::DontUseNativeDialog`, so the Open, Choose a file and Save As
  buttons open the Qt file dialog right away instead of locking the app;
  drag and drop is no longer the only way to pick a file. The **Send report**
  button in sabyOS Support no longer blocks the window while the bundle
  uploads: curl runs in a `QProcess`, the app stays usable and shows the link
  or the error when it finishes. The Firefox XDG portal file-picker prefs
  are locked to 0 in `policies.json` and `sabyos.cfg`, and the boot helper
  fixes the user prefs in every Firefox `prefs.js`.
  `sabyos-plasma-fix` and sabyOS Store also install `xdg-desktop-portal`,
  `bubblewrap` and `plasma-integration`.
- **Volume settings stay saved.** The update feed does not carry the files in
  `multi-user.target.wants`, so updated laptops had no
  `sabyos-audio-save.service` or `sabyos-audio-init.service` link.
  `sabyos-installed-fix` (`ensure_hostname_units`) and `sabyos-update`
  (`ensureBootServiceEnabled`) now create both links, and the systemd preset
  enables `sabyos-audio-save.service`.
- **System Settings changes stay after reboot.** `sabyos-theme ensure` ran at
  every boot and applied the theme to every `/home` user, which overwrote
  `kdeglobals`, `plasmarc`, `ksplashrc`, `kscreenlockerrc`, the Plasma
  applets config, GTK settings and LXDE configs each boot. `ensure` now
  updates only the system theme files and `/etc/skel` and keeps the existing
  user configs; changing the theme in Settings (`system-apply`) still applies
  it to all users.
- **Funkstrap works with Sober.** Froststrap ran `flatpak install` as the
  user, but flatpak installs system-wide and needs root, so the automatic
  Sober install failed. New `sabyos-funkstrap-setup install-sober` adds the
  system Flathub remote and runs `flatpak install -y --noninteractive
  --system flathub org.vinegarhq.Sober`, logs to
  `/var/lib/sabyos/funkstrap-sober-install.log` and installs flatpak when it
  is missing. `sabyos-store-helper` runs it in the background after the
  Funkstrap for Linux install, `sabyos-installed-fix` runs it at boot when
  Froststrap is installed and Sober is missing, and
  `sabyos-funkstrap-launch` and `sabyos-roblox-sober launch` install Sober
  with administrator rights before Froststrap starts. The Funkstrap bridge
  also finds the Sober data in
  `~/.local/share/Froststrap/Versions/Sober/data/sober`, and removing
  Funkstrap clears the identity files there too.
- **Not verified on the laptop hardware.** Checked with host tests and fake
  tools only; the ISO is not rebuilt.

**Hotfix 70 (sabyOS 1.6.0.69):** **DexPatch Load works with Proton 11, other LOCKDOWN Protocol mods (UE4SS) load, and sound volume is saved at shutdown.**

- **DexPatch Load with Proton 11.** DexLauncher started DexHelper.exe with
  the running game's Proton wine directly. Proton 11 wine needs glibc 2.38
  or newer, but sabyOS is Debian 12 (glibc 2.36), so the Load button failed
  with `version 'GLIBC_2.38' not found`. The new
  `/usr/local/lib/sabyos-dexlauncher-shim.so` (C, source
  `src/dexlauncher/sabyos-dexlauncher-shim.c` and `build.sh`) is an
  LD_PRELOAD shim that turns the wine start into the game's Steam Linux
  Runtime command (`_v2-entry-point --verb=waitforexitandrun -- proton
  runinprefix ...`), so DexHelper runs in the same container as the game.
  `sabyos-installed-fix` renames a downloaded DexLauncher binary to
  `DexLauncher.sabyos-real` and puts a small wrapper with the same name in
  its place (the DexLauncher self-update updates `.sabyos-real`, the
  wrapper stays). The Start menu has **DexLauncher**
  (`/usr/local/bin/sabyos-dexlauncher`, `sabyos-dexlauncher.desktop`).
  `sabyos-lockdown-dexpatch` starts DexHelper through Proton's
  `runinprefix` verb inside the matching runtime (Steam Linux Runtime 4
  for Proton 11+, sniper for Proton 8-10, soldier for Proton 5-7) and
  falls back to direct wine when no runtime is installed.
- **Other LOCKDOWN Protocol mods (UE4SS).** Proton loads its own
  `dwmapi.dll` unless the dwmapi override is set. `sabyos-lockdown-ue4ss`
  keeps a newer UE4SS installed by DexLauncher (or the user) instead of
  replacing it with the pinned build, sets `dwmapi=native,builtin` in every
  LOCKDOWN Proton `user.reg` for it, and has a fast `--ensure-override` mode
  that does nothing while the game runs. `sabyos-steam-free` sets
  `WINEDLLOVERRIDES=dwmapi=n,b` for LOCKDOWN Protocol and runs the override
  check before the start; `sabyos-lockdown-watch` runs it at login and when
  Steam starts without the game.
- **Sound volume saves at shutdown.** New `sabyos-audio-save` (root) and
  `sabyos-audio-save.service` (enabled, `ExecStop` at shutdown and reboot)
  store the ALSA mixer state to `/var/lib/alsa/asound.state` and run
  `sabyos-audio-user --save` for each logged-in user with a sound server.
  `sabyos-audio-init` stores the first-boot state too. The PipeWire watcher
  saves on SIGTERM/SIGHUP, restarts `pactl subscribe` when it stops and
  saves at least every 20 seconds. `restore_volume` uses the saved sink
  again (`set-default-sink`) when it still exists. New Plasma logout hook
  `/etc/xdg/plasma-workspace/shutdown/sabyos-audio-save.sh`.
- **Not verified on the laptop hardware.** Checked with host tests, fake
  tools and fake Steam/Proton/runtime folders only; the ISO is not rebuilt.

**Hotfix 69 (sabyOS 1.6.0.68):** **Crash fallback to Safe Mode, sabyOS Support, app updates in sabyOS Store, Bluetooth fixes, Portal launch fix and a Windows 11 style Apps page.**

- **Crash fallback to the system.** New `sabyos-crash-guard` service
  (`sabyos-crash-guard.service`) runs before the login screen and writes a
  boot state marker. If the computer crashes, freezes or loses power, the
  next boot saves the previous boot logs to `/var/lib/sabyos/crashes/`,
  enables the light LXDE desktop (or Openbox) with SDDM autologin, and
  starts a Safe Mode notice. A clean shutdown or **Return to normal
  desktop** (`sabyos-crash-guard recover`) removes the fallback and the
  normal KDE Plasma desktop returns. `sabyos-plasma-session` also starts
  the same safe desktop if Plasma fails to start or crashes, and writes
  `~/.local/state/sabyos/crash-fallback.log` and `safe-session`.
  `sabyos-safe-mode-check` starts the Safe Mode notice at LXDE login.
- **sabyOS Support app.** New `sabyos-support` (C++/Qt5, Start menu
  **sabyOS Support**) collects system info, crash logs (crash guard
  records, Plasma session log, session fallback log, Funkstrap bridge log
  and journal error lines) and the full `sabyos-report` text into one
  bundle. It shows a bundle preview and a list of what is sent; password,
  token and secret values are replaced with `<hidden>`. **Save bundle...**
  saves a text file, **Copy bundle** copies it, and **Send report...**
  uploads the bundle to envs.sh, copies the link and opens a new GitHub
  issue with the link. The Safe Mode notice can open Support or return to
  the normal desktop. Commands: `sabyos-support --text`,
  `--collect [FILE]`, `--upload [FILE]`, `--recover`, `--safe-notice` and
  `--version`. `sabyos-report` now has a Bluetooth section (BlueZ
  packages, service state, rfkill, adapters, runtime/permanent masks and
  journal lines).
- **App updater in sabyOS Store.** New Store **Updates** tab and new
  `sabyos-app-updates` checker list available updates for installed
  Debian 12 packages (`apt list --upgradable`) and Flathub app updates
  (`flatpak remote-ls --updates`). Each update card has an **Update**
  button and the page has **Update all**. `sabyos-store-helper upgrade apt
  PACKAGE`, `upgrade flatpak APP-ID` and `upgrade all` run the update as
  root, clean live USB caches and refresh desktop entries. sabyOS system
  hotfixes stay in the sabyOS Update app.
- **Bluetooth fixes.** `sabyos-lowram` no longer stops and masks
  `bluetooth.service` at boot when no adapter is visible, so BlueZ can
  start. `sabyos-bluetooth` now installs the BlueZ core (`bluez`, `rfkill`)
  first and treats `bluedevil`/`blueman` as optional pairing windows; it
  unmasks, resets, enables and starts the service, reports clear errors
  when BlueZ is missing, and its JSON status lists `bluez` and
  `dialog_missing`. Settings > Bluetooth uses a 30-second helper timeout,
  reports missing support or errors, and lets the built-in scan and pair
  work with BlueZ only. BlueZ is the Linux Bluetooth service from
  <https://github.com/bluez/bluez>; KDE's pairing window is optional for
  PIN/passkey devices.
- **Portal and Steam-free launch fix.** `sabyos-steam-free` adds the
  Source engine `-game` parameter automatically: Portal (`hl2.exe -game
  portal`), Portal 2 (`portal2`), Half-Life 2 (`hl2`), Episodes, Lost
  Coast, HL2 Deathmatch, Half-Life, Counter-Strike, Team Fortress Classic,
  Day of Defeat and Garry's Mod. It works for the Linux runtime, direct
  Linux, Proton and Wine launches unless `-game` is already present.
  `-nosteam` is not a Source parameter; Portal for Windows is DRM-free
  and starts with `hl2.exe -game portal`.
- **Windows 11 style Apps page.** sabyOS Settings > Apps is now an
  Installed apps list built with the new `sabyos-app-manager` helper
  (shell only). It has a search box, filters (All apps, Desktop apps,
  Flatpak apps, sabyOS Community, System apps), sorting by name or size,
  app icons, package and size info, and an **Uninstall** button for user
  apps. System packages are marked **System app** and protected.
  Uninstall asks for confirmation and runs through root. The Windows app
  settings card stays below the list.
- **Not verified on the laptop hardware.** Checked with host tests, fake
  tools and offscreen screenshots only; the ISO is not rebuilt.

**Hotfix 68 (sabyOS 1.6.0.67):** **Old updates catch-up and lock screen helper repair.**

- **Install old updates that were not installed.** `sabyos-update --check`
  now looks at the update history and the files on disk. It lists the old
  update versions between your version and the new update (for example
  `1.6.0.61` to `1.6.0.65` when you go from `1.6.0.60` to `1.6.0.66`) and
  says that the new update includes them. Each update feed has all current
  files, so `--stage` and `--apply` install the files from those skipped
  updates together with the new update. A local ledger,
  `/var/lib/sabyos-updates/installed-updates.json`, records installed
  updates and missed versions.
- **Repair missing old update files and fixes.** Even when the version is
  already the latest, `--check` detects files from the manifest that are
  missing on disk and old update fixes that were not applied (for example
  the KDE lock screen password helper permissions). The update app shows
  **Download repair** or **Install repair**, and `--stage` / `--apply`
  install only the missing files and apply the fixes. Existing files and
  settings (theme, update channel, fingerprint PAM) are kept. Rollback
  lists skip same-version repair entries.
- **Lock screen helper permissions on boot and update.** The report from
  1.6.0.66 showed the new `/etc/pam.d/kde` file but
  `/usr/sbin/unix_chkpwd` still at mode `2755`. `sabyos-installed-fix`
  now runs `ensure_kde_lock_pam` and `ensure_admin_helpers` first, before
  slow theme work and before its 300-second update wait;
  `sabyos-lowram` sets `unix_chkpwd` to `root:root` `4755` and `/etc/shadow`
  to `0640` before it starts `sabyos-installed-fix`; and `sabyos-update`
  makes the same repair itself after every update or repair.
- **Not verified on the laptop hardware.** Checked with host tests and fake
  update feeds only; the ISO is not rebuilt.

**Hotfix 67 (sabyOS 1.6.0.66):** **KDE Plasma lock screen unlock.**

- **Password unlock on the KDE lock screen.** `/etc/pam.d/kde` now has a
  self-contained PAM stack: `pam_env.so`, `pam_unix.so` for auth, then
  `pam_unix.so` for account, password and session. It no longer includes
  `common-auth`, so the lock screen does not depend on other PAM files.
  `sabyos-installed-fix` upgrades the old sabyOS `kde` file at boot and
  after an update, fixes `/sbin/unix_chkpwd` and
  `/usr/sbin/unix_chkpwd` to `root:root` mode `4755` (setuid root), and
  keeps `/etc/shadow` at mode `0640` (`root:shadow` when the group
  exists). The old check accepted a setgid bit, so a `root:root` `2755`
  helper could stay unprivileged when `/etc/shadow` was `root:shadow`;
  `pam_unix` as the desktop user needs the setuid helper to read
  `/etc/shadow`. Fingerprint PAM blocks now close the password jump with
  `auth required pam_permit.so`, and the lock screen fingerprint block
  uses `max-tries=1 timeout=10`. `sabyOS Report` shows
  `/etc/pam.d/kde`, `/etc/shadow`, `/var/lib/sabyos/lockscreen-pam.log`
  and the `kscreenlocker_greet` / `unix_chkpwd` journal lines.

**Hotfix 66 (sabyOS 1.6.0.65):** **Windows apps with WinBoat (host files
only), Steam Games fallback chain with Open Steam, .NET 8 and more DLLs,
Funkstrap window fixes with Sober, and shell or C++ only.**

- **Windows support with WinBoat (no Windows image).** The new
  `sabyos-winboat` helper and the Start menu entry **Windows (WinBoat)**
  install only the WinBoat 0.9.2 host files
  (`winboat-0.9.2-amd64.deb`, SHA-256 checked) and their prerequisites:
  Podman 4 with `podman-compose` (or Docker with Compose v2), FreeRDP 3
  (`xfreerdp3` or the FreeRDP Flatpak), KVM, and the 4 GB RAM / 32 GB disk
  checks. Commands: `sabyos-winboat status [--json]`,
  `sudo sabyos-winboat install`, `sabyos-winboat launch` and
  `sabyos-winboat gui`. sabyOS does not download or ship Windows, a
  Windows ISO or a license; WinBoat runs Windows in a KVM virtual machine
  inside a container with the user's own ISO. Wine apps stay in the
  existing Windows app launchers. Windows `.sys`/`.inf` drivers still
  cannot load in Linux.
- **Steam Games (no Steam needed).** The app now tries the launchers in
  order: Steam Linux Runtime, Proton directly, then Wine as the last
  fallback (Linux games: runtime, then direct). It creates
  `steamapps/compatdata/<appid>/pfx` and
  `steamapps/shadercache/<appid>` before the first start, runs
  `sabyos-lockdown-fix --auto` only for LOCKDOWN Protocol, and logs each
  attempt with its exit code. When all launchers close at once, the error
  shows each attempt and the last log lines. If the log or game files show
  Steam DRM or the Steam API, the window shows a clear Steam DRM message
  and a new **Open Steam** button (`sabyos-steam-free steam` opens Steam
  or the Steam Flatpak). Steam DRM and online multiplayer games still
  need Steam signed in.
- **.NET 8 and more Windows DLLs.** `sabyos-win-runner` detects .NET 8
  desktop apps (`.sabyos-needs-dotnet8-desktop` marker,
  `<app>.runtimeconfig.json` with `net8.0` / `Microsoft.WindowsDesktop.App`
  / `Microsoft.NETCore.App`, or a runtime error at start) and installs the
  new Microsoft .NET 8 Desktop Runtime 8.0.12 x64 helper
  `sabyos-wine-dotnet8` once per profile, like .NET 6. On a missing DLL
  error it runs `sabyos-wine-dlls auto` once per profile (vcrun2022,
  d3dcompiler_47, gdiplus, msxml6, xna40) and retries once.
  `sabyos-wine-dlls` has more verbs and `auto [PREFIX]`.
  `python3-filelock` is installed with the game packages for Proton.
- **Funkstrap window mods with Sober.** The C++/Qt5
  `sabyos-funkstrap-bridge` writes the Bloxstrap identity PNGs to the old
  overlay folder, the live `assets/content/bloxstrap` folder and the Sober
  1.8+ `assets/asset_overlay/content/bloxstrap` folder, so the Project
  Afternight move, transparency and fullscreen mods find the identity
  files in Sober. Window move and resize remove `_NET_WM_STATE_FULLSCREEN`
  and the maximized states; `SetWindow` handles the reset flag; borderless
  is applied to the client window and the WM frame; transparency acquires
  the sabyOS compositor (`xcompmgr` on LXDE) and sets
  `_NET_WM_WINDOW_OPACITY` on the client and the frame; window lookup
  retries for about 3 seconds. Roblox games still need Sober.
- **Shell and C++ only.** All sabyOS Python programs, modules, tools and
  Calamares modules are replaced by shell, C++/Qt5 or Calamares Qt
  plugins. `sabyos-win-layer` and `sabyos-store-helper` no longer call
  Python to read JSON; `umu-run` is a shell Proton launcher and the Python
  umu-launcher is removed; the `pyfilelock` and `sabyos_theme.py` files are
  removed; the `yt_dlp_ejs` `.py` files are removed and `yt-dlp` downloads
  the official release file with `sabyos-ytdlp-update` on demand;
  `tools/build-update-feed`, `tools/verify-update-feed` and
  `scripts/make-update` are C++ binaries. The validate workflow checks for
  no Python files and runs `tools/verify-update-feed`. Proton and yt-dlp
  themselves are upstream Python programs and still use the Python
  runtime.
- Not verified on the laptop hardware or in a real WinBoat VM. Checked
  with host tests and fake tools only. The ISO is not rebuilt.

**Hotfix 65 (sabyOS 1.6.0.64):** **Sound volume persists, the lock screen
accepts the keyboard, Bluetooth support installs, Steam Games passes the
Steam environment, and Plug and Play has a Linux driver fallback.**

- **Sound volume.** `sabyos-audio-user` saves the output volume and mute
  state in `~/.local/state/sabyos/audio-volume.conf`, restores it at login
  instead of forcing 80%, and saves changes with a small `pactl subscribe`
  watcher. `sabyos-audio-user --save` saves at once. `sabyos-audio-init`
  restores the saved ALSA mixer state when it exists and sets 85% only on
  first boot.
- **KDE lock screen typing.** The screensaver no longer calls
  `grabKeyboard()`, and the screensaver daemon does not show or keep the
  screensaver while a desktop lock screen is active. `sabyos-installed-fix`
  removes the focus-blocking `visible: opacity > 0` / `enabled: visible`
  lines from Breeze `LockScreenUi.qml` (backup `.sabyos-orig`), the KDE bug
  439604 / 450753 fix, so the password field gets keyboard focus.
- **Bluetooth helper install.** `sabyos-bluetooth` checks for
  `bluedevil-wizard` or `kcm_bluetooth.so` instead of accepting any
  `systemsettings`, installs missing `bluez` and `bluedevil` together, runs
  `dpkg --configure -a` and apt with `APT::Sandbox::User=root`,
  `DPkg::Lock::Timeout=180` and `Dpkg::Options` force-confdef/force-confold,
  shows apt errors, and the Bluetooth app installs missing support on open.
- **Steam Games (no Steam needed).** Proton and runtime starts now set
  `STEAM_COMPAT_APP_ID`, `STEAM_COMPAT_PROTON`, `STEAM_COMPAT_TOOL_PATHS`,
  `STEAM_COMPAT_MOUNTS` and `STEAM_COMPAT_SHADER_PATH`, so the Steam Linux
  Runtime mounts Proton and the game library. The wrapper logs the exit code;
  sabyOS Report adds `steam-free.log`, UE4SS state and LOCKDOWN Protocol
  Saved/Logs and crash folder. Steam DRM/online games still need Steam.
- **Plug and Play fallback.** Windows `.sys`/`.inf` drivers cannot load in
  Linux, so sabyOS keeps Linux drivers. Plug and Play installs missing
  drivers with `--no-upgrade`, saves the newly added Linux package names in
  `/var/lib/sabyos/pnp-driver-backup.txt`, and the new `sabyos-pnp rollback`
  command and **Remove added drivers** button remove only those packages to
  fall back to the earlier Linux drivers (rebuilt `sabyos-pnp` 301,928 B).
- Not verified on the laptop hardware. Checked with host tests and fake tools
  only.

**Hotfix 64 (sabyOS 1.6.0.63):** **New `winver` command and About dialog,
like Windows 11.**

- **`winver` command.** Run `winver` to open the sharp-edged About sabyOS
  window. It shows the sabyOS version and OS build in the Windows 11 winver
  layout: `sabyOS 1.6.0`, `Version Green Bloom (OS build 1.6.0.63)`, the
  copyright line, base `Debian 12 (bookworm)`, kernel, desktop and the active
  theme. `winver --text` prints the same details in a terminal, `winver
  --version` prints the version and build, and `winver --help` shows the
  options. With no display, `winver` prints the text. The window follows the
  active Saby Green or Dex Pink theme.
- **C++/Qt5 app, no Python.** The command starts
  `/usr/local/bin/sabyos-winver` (source in `src/winver/`, 199,520 B). A
  Start menu entry **About sabyOS (winver)** runs `/usr/local/bin/winver`.
  Only the winver layout and text format are like Windows 11; no Microsoft
  code, logo or other assets are copied, and the app adds no background
  process, so sabyOS stays light.
- Not verified on the laptop hardware. The command, text output and dialog
  were checked with host tests and offscreen screenshots only.

**Hotfix 63 (sabyOS 1.6.0.62):** **Wi-Fi scans need no password, Bluetooth
has its own Settings tab, and Steam Games starts Portal 2: Community
Edition and Proton games.**

- **Wi-Fi scan password prompt.** The new polkit rule
  `/etc/polkit-1/rules.d/50-sabyos-wifi-scan.rules` allows only
  `org.freedesktop.NetworkManager.wifi.scan` for users in the `netdev`,
  `sudo` or `wheel` groups. Searching for nearby Wi-Fi networks no longer
  opens an administrator password dialog; changing a connection still asks
  when the sudo password is on. `sabyos-installed-fix` writes the rule at
  boot.
- **Bluetooth tab in Settings.** New Bluetooth page after Network & Wi-Fi:
  status, Turn Bluetooth on/off, Scan for devices, the device list, Pair,
  Connect, Disconnect, Forget, Open Bluetooth devices and Install Bluetooth
  support. The Bluetooth card is removed from the Network & Wi-Fi page.
  `sabyos-bluetooth` is rewritten in POSIX shell (no Python) with the same
  commands: `gui`, `status [--json]`, `list`, `scan [SECS] [--json]`, `pair`,
  `connect`, `disconnect`, `trust`, `forget`, `on`, `off` and
  `install-support`. Rebuilt `sabyos-settings` 457,880 B.
- **Steam Games (no Steam needed) in C++/Qt5.** `sabyos-steam-free` is
  rewritten in C++ with no Python (source in `src/steam-free/`, 289,632 B).
  Windows games start through the installed Steam Linux Runtime
  (`_v2-entry-point --verb=waitforexitandrun -- proton waitforexitandrun
  game.exe`), like the Steam client, then `umu-run`, then direct Proton or
  Wine. A small `filelock` module in `/usr/lib/sabyos/pyfilelock` fixes
  direct GE-Proton starts when `python3-filelock` is missing. Portal 2:
  Community Edition (appid 440000) and games with `bin/linux64` start
  through the Steam Linux Runtime sniper without a forced `LD_LIBRARY_PATH`.
  A game that closes right after the start shows its log tail.
- Not verified on the laptop hardware. Wi-Fi scanning, a real Bluetooth
  adapter and Portal 2: Community Edition were not tried in this session;
  the helper, launcher and Settings page were checked with host tests and
  offscreen screenshots only.

**Hotfix 62 (sabyOS 1.6.0.61):** **Firefox downloads work again and LOCKDOWN
Protocol uses much less memory.**

- **Firefox downloads (still failing after Hotfix 48 and Hotfix 58).**
  Firefox now saves every download directly to `~/Downloads` without a save
  dialog: `browser.download.useDownloadDir` is locked `true` in
  `sabyos.cfg` and both `policies.json` files. Partial files stay in the
  temporary folder (`browser.download.start_downloads_in_tmp_dir=true`),
  the downloads panel still opens, and `always_ask_before_handling_new_types`
  is `false`. The XDG desktop portal file picker is off
  (`widget.use-xdg-desktop-portal.file-picker=0` and
  `widget.use-xdg-desktop-portal.open-uri=0`), so file pickers use GTK
  directly. `sabyos-installed-fix` repairs every Firefox profile at boot:
  `useDownloadDir=false` becomes `true`, a missing or not writable custom
  download folder (`folderList=2`) and any `folderList` value other than 1
  or a valid 2 becomes 1, and `always_ask_before_handling_new_types=true`
  becomes `false`. It also gives a root-owned or wrong-owner `~/Downloads`
  back to the user, adds the owner read/write/enter mode when it is missing,
  replaces a regular file named `Downloads` with a folder
  (`Downloads.sabyos-old` keeps the old file), writes missing entries in
  `user-dirs.dirs`, and resets `XDG_DOWNLOAD_DIR` when it points to a
  missing or not writable folder.
- **LOCKDOWN Protocol low memory (no swap needed).** `sabyos-lockdown-fix`
  now adds a marked low-memory `[SystemSettings]` block to the end of every
  LOCKDOWN Protocol `Engine.ini` (saved profiles, candidate files and the
  install-level `Config/DefaultEngine.ini`), also when the Vulkan renderer is
  already set. Values: `r.Streaming.PoolSize=512`,
  `r.Streaming.MaxTempMemoryAllowed=32`, `r.Streaming.HLODStrategy=0`,
  `r.Shadow.Virtual.Enable=0`, `r.Shadow.MaxResolution=1024`,
  `r.Shadow.MaxCSMResolution=1024`, `r.Shadow.CSM.MaxCascades=2`,
  `r.Shadow.DistanceScale=0.7`, `r.DynamicGlobalIlluminationMethod=0`,
  `r.ReflectionMethod=0`, `r.Lumen.HardwareRayTracing=0`,
  `r.ScreenPercentage=67`, `r.AntiAliasingMethod=1`, `r.VolumetricFog=0`,
  `r.SSR.Quality=0`, `r.MotionBlurQuality=0`, `r.BloomQuality=0`,
  `r.DepthOfFieldQuality=0`, `r.SceneColorFringeQuality=0`,
  `r.LensFlareQuality=0` and `t.MaxFPS=60`. The texture pool, Lumen, virtual
  shadow maps, FXAA and 67% render scale cut RAM and video memory use a
  lot on integrated graphics. `Engine.ini.sabyos-backup` keeps the old file;
  `sabyos-lockdown-fix undo` restores it without the block. The
  low-memory block stays when the game or Steam Cloud writes the renderer
  back; `sabyos-lockdown-fix status` shows `low_memory` for each Engine.ini
  and `sabyOS Report` prints `low_memory=yes/no`. `sabyos-lockdown-watch`
  checks every 15 seconds while Steam or the game runs and writes a log line
  only when something changed. `sabyos-steam-free` starts LOCKDOWN Protocol
  with `WINEDEBUG=-all`, `PROTON_LOG=0`, `DXVK_LOG_LEVEL=none`,
  `VKD3D_DEBUG=none` and `MALLOC_ARENA_MAX=2`. The 4 GB disk swap file stays
  as a safety buffer, but the game should need little or no swap.
- Not verified on the laptop hardware. The Firefox pref repair and the
  LOCKDOWN Protocol Engine.ini memory block were checked with host tests
  only; Firefox and the game were not started in this session.

**Hotfix 61 (sabyOS 1.6.0.60):** **Funkstrap starts Roblox, Steam games
run, no-password sudo works in remote sessions and Bluetooth works.**

- **Funkstrap "Roblox failed to launch." (still broken after Hotfix 60).**
  Wine's .NET `FileSystemWatcher` never reports the new Roblox log file, so
  Funkstrap waited 15 seconds and showed the error, although the log file
  was there. `sabyos-roblox-sober` now writes a new log file for every
  launch (`Roblox\logs\sabyos-sober-<pid>.log`), replaces
  `RobloxPlayerBeta.exe` in the Funkstrap `Versions` folder too, and patches
  the log wait in `Funkstrap.exe` (same file size, backup
  `Funkstrap.exe.sabyos-orig`): the wait is 0.25 seconds and the error
  branch is skipped. The Windows shim is a 4096-byte file with a new log
  name for every launch. `sabyos-installed-fix` patches the root-owned Store
  copy in `/opt/sabyos-community/funkstrap/Funkstrap.exe` at boot and
  `sabyos-store-helper` patches it after a new Store install. The helper
  (`sabyos-roblox-sober patch [FILE...]`) patches the copy in every Wine
  profile before Funkstrap starts.
- **Steam Games (no Steam needed).** The error "Could not start the game:
  list index out of range" for Linux games is fixed. Steam runtime tools
  (Steam Linux Runtime, Proton, SteamVR, Steamworks Shared...) are hidden
  from the list. Start scripts such as `hl2.sh` are used first (also when
  they are not executable), and the game `bin` folders are added to
  `LD_LIBRARY_PATH`, so `libmimalloc.so` and other game libraries load
  (Portal, Half-Life 2). Games that use Steam DRM or online multiplayer
  still need Steam.
- **No-password sudo setting (Settings > Accounts).** The saved rule now
  names the desktop user directly in `/etc/sudoers.d/90-sabyos-nopasswd`
  and in `/etc/polkit-1/rules.d/49-sabyos-nopasswd.rules`, without the
  `local`/`active` check, so Wi-Fi, Wi-Fi scans, Steam and other admin
  actions work in Chrome Remote Desktop and other remote sessions too. The
  user is saved in `/etc/sabyos/sudo-password-user`; the helper finds it
  from the argument, the saved file, `SUDO_USER`, `PKEXEC_UID`,
  `/etc/sabyos/user-mode` or `/etc/passwd`. `sabyos-sudo-password enforce`
  updates old installs at boot, `sabyos-user-mode` passes the user, the
  installer writes the same rules, and `sabyOS Report` shows the sudo mode,
  the rule files and the groups of the user.
- **Bluetooth.** New app `/usr/local/bin/sabyos-bluetooth` and Start menu
  entry "Bluetooth" (`sabyos-bluetooth.desktop`): `gui` opens KDE's pairing
  window (`bluedevil-wizard`), or `blueman-manager` when installed.
  Commands: `status [--json]`, `list`, `scan [SECONDS]`, `pair MAC`,
  `connect MAC`, `disconnect MAC`, `trust MAC`, `forget MAC`, `on`, `off`,
  `install-support` (installs `bluez` and `bluedevil` with apt, enables and
  starts `bluetooth.service`, clears the rfkill block, powers the adapter
  on). Settings > Network & Wi-Fi has a new Bluetooth card with the adapter
  state, paired devices, "Open Bluetooth devices" and "Install Bluetooth
  support" (the button is shown when support is missing).
  `sabyos-installed-fix` enables `bluetooth.service` and clears a soft
  rfkill block at boot (`ensure_bluetooth_support`), the Store KDE Plasma
  extension includes `bluedevil`, and `sabyos-check-deps` requires the new
  helper. Rebuilt `sabyos-settings` 433,280 B.
- Not verified on the laptop hardware. The Funkstrap patch was checked with
  Wine 11 in the sabyOS rootfs (`Funkstrap.exe -player` exits with code 0,
  the log says "Got log file as" and the Sober launcher is called); Steam,
  sudo and Bluetooth were checked with host tests; Settings was checked
  offscreen.

**Hotfix 60 (sabyOS 1.6.0.59):** **LOCKDOWN Protocol crash, Funkstrap Roblox,
Magnify Full screen, Expert Linux and Steam games without Steam.**

- **LOCKDOWN Protocol black-screen pause and crash.** The report showed
  the Linux out-of-memory killer stopping `GameThread`: 7.5 GB RAM and no
  swap (`SwapTotal: 0`). Older installs have no `/etc/sabyos/installed`
  marker, so the swap setup never ran. `sabyos-lowram` now detects an
  installed disk system (no `boot=live`, no live mounts, `/dev/...` root)
  and writes the marker before `sabyos-installed-fix` runs. `sabyos-swap`
  uses a 4 GB `/swapfile` default (was 2 GB), grows an old 2 GB file,
  follows the new default unless the user chose a setting, retries with
  `dd` when `fallocate`/`swapon` fails, logs to
  `/var/lib/sabyos/swap-apply.log` and prints swap diagnostics. The log
  also shows if the marker was written (`/var/lib/sabyos/install-marker.log`).
  `sabyos-lowram` sets `vm.swappiness=60` when the swap file is active.
  Settings and Report show the 4 GB file and the swap state.
- **Funkstrap "Roblox failed to launch."** Roblox Player cannot run under
  Wine. New `/usr/local/bin/sabyos-roblox-sober` replaces
  `RobloxPlayerBeta.exe` in every `~/.wine*` profile with a 3072-byte
  Windows shim (`/usr/share/sabyos/roblox-sober-shim.exe`, built by
  `tools/make-roblox-shim.py`; the real program is kept as
  `RobloxPlayerBeta.exe.sabyos-orig`). The shim writes
  `...\Roblox\logs\sabyos-sober.log` (the log file Funkstrap waits for)
  and starts `sabyos-roblox-sober launch` through Wine's `start.exe
  /unix`. That helper starts Sober (`flatpak run org.vinegarhq.Sober`),
  the Linux Roblox runtime, and keeps the Funkstrap bridge running.
  `sabyos-win-runner` runs `ensure` before Funkstrap starts and the
  autostart watcher `/etc/xdg/autostart/sabyos-roblox-sober.desktop`
  repeats it after Funkstrap/Roblox updates.
- **sabyOS Magnifier Full screen mode.** Works like Windows 11: the view
  starts centered on the cursor and stays still while the cursor is in the
  middle of the screen. It pans only when the cursor comes near a screen
  edge, toward that edge, at a speed that grows near the edge (up to 20
  screen pixels per tick). The toolbar does not pan. Zoom changes keep
  the view center. The binary is rebuilt from `src/magnify/main.cpp`
  (215,904 B, version 1.6.0.59).
- **Expert Linux.** sabyOS is simple by default: no terminal. New
  `/usr/local/bin/sabyos-expert-linux` stores the per-user setting
  `~/.config/sabyos/expert-linux` (`on`/`off`, default `off`). In simple
  mode it hides the terminal desktop entries (sabyos-terminal, lxterminal,
  konsole, qterminal, xfce4-terminal, xterm and the Linux tools that run
  in a terminal) and removes konsole from the Plasma launcher list.
  `sabyos-terminal`, the new `/usr/local/bin/konsole` and
  `/usr/local/bin/lxterminal` wrappers show a friendly message;
  `sabyos-admin-run` does not open a terminal; `sabyos-store` refuses
  terminal programs; `sabyos-gaming-setup` runs the Steam installer in the
  background and shows the result in a dialog. Settings > System has an
  "Expert Linux (terminal)" card with an Apply button (no root needed)
  and hides the "Terminal commands:" hints while it is off. The autostart
  entry `/etc/xdg/autostart/sabyos-expert-linux.desktop` applies the
  setting at login; `sabyos-installed-fix` applies it at boot.
- **Steam games without Steam.** New `/usr/local/bin/sabyos-steam-free`
  and menu entry "Steam Games (no Steam needed)": reads the Steam
  libraries (`libraryfolders.vdf`, `/media/*/SteamLibrary`), lists the
  games and starts them directly. Windows games run with Proton
  (GE-Proton, Proton Experimental, Proton 9..., or the per-game
  `CompatToolMapping`) or with `/opt/wine-stable` when no Proton is
  installed; Linux games run directly. Each game gets `SteamAppId` and its
  own `compatdata/<appid>` prefix. CLI: `list`, `launch <appid>
  [--dry-run]`, `--status`. Games with Steam DRM or online multiplayer
  still need Steam. `sabyos-check-deps` and sabyOS Report include it.

**Hotfix 59 (sabyOS 1.6.0.58):** **Funkstrap exception, Wine fixes for every
engine, LOCKDOWN Protocol, Magnify Lens Exit and Linux drivers.**

- **Funkstrap `System.NotImplementedException`.** Wine's builtin
  `uxtheme.SetWindowThemeAttribute` is a stub that returns `E_NOTIMPL`;
  WPF UI apps call it from `RemoveWindowCaption` and stop with
  `(0x80004001) System.NotImplementedException: The method or operation
  is not implemented.` New helper `/usr/local/bin/sabyos-wine-uxtheme-fix`
  rewrites only the first bytes of that Wine DLL function to return `S_OK`
  in every installed Wine and Proton tree (Wine 11, Wine 12, sabyWine,
  `/opt/wine-versions/*`, GE-Proton and UMU-Proton). It runs after every
  Wine/Proton install (`sabyos-wine-install-version`, `sabyos-wine12-install`,
  `sabyos-win-layer`) and at boot/update (`sabyos-installed-fix`). It also
  has `--check` and `--restore`.
- **Every Wine engine and profile gets the same Wine fixes.** New helper
  `/usr/local/bin/sabyos-wine-profilefix` applies Windows 10 mode, the WPF
  font fallbacks, the Microsoft DXC shader DLLs and the PowerShell setup to
  Proton/umu profiles (`sabyos-win-runner`) and direct `wine`/`wineboot`
  calls (`sabyos-wine-exec`). `sabyos-win-runner` also reads
  `<app>.runtimeconfig.json` and installs the .NET 6 Desktop Runtime for
  any .NET 6 desktop app.
- **LOCKDOWN Protocol (D3D11 error).** `sabyos-lockdown-fix --auto` now
  always writes `DefaultGraphicsRHI_Vulkan` (DX12 is not kept). It scans
  every project folder with `lockdown` and `protocol` in its name, the
  `Windows`, `WindowsClient` and `WindowsNoEditor` config folders, every
  `.wine*` profile and the install-level `Config/DefaultEngine.ini`. New
  `/usr/local/bin/sabyos-lockdown-watch` autostart
  (`/etc/xdg/autostart/sabyos-lockdown-watch.desktop`) runs the fix when
  Steam or the game starts and every 8 seconds while they run, so a saved
  `Engine.ini` written back by Steam Cloud gets Vulkan again. `sabyOS
  Report` has a LOCKDOWN Protocol section and shows the uxtheme fix state.
- **sabyOS Magnifier Lens mode.** Lens now draws an **Exit** button in the
  top-right corner that takes mouse input, while the rest of the lens stays
  click-through. The lens holds still while the cursor is inside it so the
  cursor can reach Exit. The binary is rebuilt from `src/magnify/main.cpp`
  (211,808 B, version 1.6.0.58).
- **Plug and Play drivers.** More Linux driver rules in `sabyos-pnp`:
  Bluetooth (0x0d), SD card readers (0x08), cameras (0x0e),
  USB/Thunderbolt controllers (0x0c), Synaptics/Elan/Goodix fingerprint
  readers, more Realtek, MediaTek and Intel Wi-Fi modules and Intel graphics
  firmware (`firmware-misc-nonfree`). Windows `.sys`/`.inf` drivers cannot
  run in the Linux kernel; the same hardware gets its matching Linux
  driver instead. The binary is rebuilt (285,544 B).

**Hotfix 58 (sabyOS 1.6.0.57):** **Magnify, LOCKDOWN Protocol, VRoid Studio,
Funkstrap and Firefox downloads.**

- **sabyOS Magnifier (softlock after a mode switch).** Full screen mode
  is now a fresh override-redirect window: the window manager cannot
  move it or restore an old geometry, it raises itself above other
  windows, and it takes mouse input only on its toolbar (the rest of the
  screen stays clickable). Lens takes no mouse input; Pane and Docked
  take all mouse input. The helper rebuilds its native X window when
  switching between Full screen and the other modes, so the window
  manager never keeps an old window state. The binary is rebuilt
  (211,808 B from `src/magnify/main.cpp`, version 1.6.0.57).
- **LOCKDOWN Protocol (D3D11 error).** `sabyos-lockdown-fix --auto`
  now writes Vulkan when Engine.ini says DX11 or nothing, and replaces
  DX12 on the stable Mesa driver (DX12 stays only with the new Mesa 25
  driver, `SABYOS_GPU_DRIVER=new` in `/etc/sabyos/gpu-driver.conf`).
  It also removes renderer flags (`-dx11`, `-d3d11`, `-dx12`, `-d3d12`,
  `-vulkan`, `-vulkan-1`, `LP_DX11=1`, `LP_DX12=1`) from the LOCKDOWN
  Protocol Steam Launch Options in `localconfig.vdf`. `status` adds
  `gpu_mode`.
- **VRoid Studio (stuck on "Get Started").** New helper
  `/usr/local/bin/sabyos-vroid-prep` writes the first-run preferences
  file (`editoroption.xml` with terms, privacy policy and tutorial
  accepted) and the `custom_items` folder into each Wine user
  (`AppData/LocalLow/pixiv/VRoid Studio`), only when the file is
  missing. `sabyos-win-runner` (Wine and Proton) and `sabyos-wine-exec`
  run the helper before VRoidStudio.exe starts. `sabyOS Report` shows
  the VRoid preferences state and graphics lines from `Player.log`.
- **Funkstrap bridge.** An unallowed game that sends a window command
  (SetWindow, StartWindow, ...) now gets the permission dialog at once;
  SetWindowTitle also asks once and still sets the title. Project:
  Afternight never sent RequestWindowPermission, so its permission PNG
  was never written.
- **Firefox downloads.** Firefox again asks where to save each download:
  `browser.download.useDownloadDir=false`,
  `browser.download.start_downloads_in_tmp_dir=true` in `sabyos.cfg` and
  both `policies.json` files, and `sabyos-installed-fix` replaces the
  Hotfix 48 download prefs on existing systems. Partial `.part` files
  now stay in the temporary folder, not `~/Downloads`.
- Not verified on the laptop hardware: the Magnify fix ran in Xvfb with
  KWin; VRoid Studio, Funkstrap and LOCKDOWN Protocol were not started
  in this session. If VRoid Studio still stays on the Get Started screen,
  or LOCKDOWN Protocol still stops with the D3D11 error, run sabyOS
  Report and send it.

**Hotfix 57 (sabyOS 1.6.0.56):** **KDE Plasma sound; Plug and Play app
progress and logging.**

- **KDE Plasma sound ("No output or input devices found").** The 1.6.0.55
  report showed that the Plasma sound tools connected to the Chrome Remote
  Desktop audio server (`/run/user/1000/crd_audio/native`) instead of the
  local PipeWire server. Chrome Remote Desktop imports its audio variables
  (`PULSE_RUNTIME_PATH`, `PULSE_SINK=chrome_remote_desktop_session`,
  `PIPEWIRE_REMOTE`, ...) into the systemd user manager at boot. Plasma
  core processes are systemd user units and inherited them, so the volume
  applet saw only the CRD screen-sharing sink and no sound card.
  `sabyos-plasma-session` removes these variables from the Plasma session
  and the systemd user manager and sets `PULSE_SERVER` to the local socket
  (`$XDG_RUNTIME_DIR/pulse/native`). `sabyos-audio-user --local` does the
  same; the remote LXDE desktop keeps its CRD variables (remote sound still
  works). PulseAudio autospawn is off and PulseAudio user units stay masked.
- **sabyOS Report** Audio section shows the session and systemd user audio
  environment, the CRD audio folder, `~/.config/pulse/client.conf` and the
  local PipeWire state. New "Plug and Play" section shows files, state,
  `/var/log/sabyos-pnp.log`, `~/.local/state/sabyos/pnp-gui.log`,
  `sabyos-pnp detect` and journal lines.
- **Plug and Play app.** The hardware and package check runs in a
  background thread (`QtConcurrent::run` + `QFutureWatcher`), so the window
  opens at once and stays usable when dpkg is busy. Install shows apt-get
  output line by line, waits up to 120 seconds for the dpkg lock
  (`DPkg::Lock::Timeout=120`), and writes `pnp-gui.log`.
- Not verified on the laptop hardware: the audio problem was found in the
  1.6.0.55 report; the fixes ran in host tests only. If Plug and Play still
  fails, run `sabyos-pnp gui` in a terminal and send the text plus a new
  sabyOS Report.

**Hotfix 56 (sabyOS 1.6.0.55):** **KDE Plasma login and KWin speed (hidden
Chrome Remote Desktop session).**

- **Hidden Plasma session stopped.** Chrome Remote Desktop starts its own X
  session at boot on display `:20`. On the laptop it ran KDE Plasma there:
  `kwin_x11` and `plasmashell` kept running in the background next to the
  desktop on the screen, used CPU and GPU, lowered the game frame rate, and
  blocked the KDE Plasma login on the screen. `sabyos-installed-fix` now
  makes Chrome Remote Desktop start the light LXDE desktop when its session
  command would start Plasma (per-user `~/.chrome-remote-desktop-session`;
  other desktops stay). Log: `/var/lib/sabyos/chrome-remote.log`.
- **LXDE login cleans up.** A local LXDE login stops leftover Plasma user
  units and processes. The Plasma wrapper counts only processes on the
  login's X display and gives the systemd user manager this session's
  `DISPLAY` and `XAUTHORITY`, so Plasma starts on the screen.
- **KWin speed.** `sabyos-lowram` (stamp `lowram-1.6.0.55`) and the one-time
  `glcore-settings-cleanup-v2` use KWin's default OpenGL compatibility
  profile (`GLCore=false`) and set `UnredirectFullscreen=true` for
  fullscreen games. Effects and animations stay off.
- **sabyOS Report** adds a "Chrome Remote Desktop" section and the X
  display of `kwin_x11`.
- Not verified on the laptop hardware: found in the 1.6.0.52 report log;
  this fix ran in host tests only.

**Hotfix 55 (sabyOS 1.6.0.54):** **Uninstall the last update; important files
stay safe.**

- **Uninstall the last update (rollback).** The sabyOS Update app now has an
  **Uninstall last update** button (the rollback card). In a terminal run
  `sudo sabyos-update --uninstall-last` (`--rollback` still works). It puts
  back the system files and the version number from before the update. It
  removes files that the update added and the old version does not need,
  and removes empty folders that the update created.
- **Important files are never removed or changed.** Personal files in
  `/home` and `/root`, `/boot`, accounts (`/etc/passwd`, `/etc/shadow`,
  `/etc/group`, `/etc/gshadow`, `/etc/sudoers`, `/etc/sudoers.d`),
  `/etc/fstab`, `/etc/hostname`, `/etc/hosts`, `/etc/machine-id`, saved
  Wi-Fi profiles (`/etc/NetworkManager/system-connections`), `/etc/ssh`,
  `/etc/ssl/private`, the update backups in `/var/lib/sabyos-updates` and
  `/etc/sabyos/installed` are protected. Saved settings
  (`/etc/sabyos/update.conf`, `/etc/sabyos/sudo-password`) stay when an
  update added them. An update whose file list contains an important file
  is refused before any file changes. Uninstall only removes files that the
  update itself added; old files are put back from the saved copy. If an
  update fails halfway, all files are put back and the folders it created
  are removed.
- Not verified on the laptop hardware: the uninstall feature ran in host
  tests only; no 1.6.0.53 report was available.

**Hotfix 54 (sabyOS 1.6.0.53):** **Plasma graphics speed on 8 GB machines
and Funkstrap identity files.**

- **Slow Plasma graphics on 8 GB machines.** After Hotfix 53 the
  compositor was on, but `sabyos-lowram` (runs before the login screen)
  still wrote `Backend=XRender`, `GLCore=false` and `OpenGLIsUnsafe=true`
  to `~/.config/kwinrc` on machines with 8 GB RAM and less. XRender
  composites on the CPU, so Plasma stayed slow with a low frame rate.
  `sabyos-lowram` now uses the OpenGL backend (`Backend=OpenGL`,
  `GLCore=true`, `OpenGLIsUnsafe=false`, `AllowTearing=true`,
  `Enabled=true`, `AnimationSpeed=0`) and keeps effects off; the new stamp
  `lowram-1.6.0.53` writes these values to every user once.
  `sabyos-plasma-session` also moves old XRender settings back to OpenGL
  once (marker `xrender-settings-cleanup-v1`).
- **Audio glitches and the unfinished sound fix.** In Debian 12,
  `plasma-pa` (the Plasma volume applet) depends on the `pulseaudio`
  package. The `purge pulseaudio` step of Hotfix 53 therefore failed with
  `--no-remove` and repeated at each boot, so the `pulseaudio` package and
  its autostart entry stayed. `sabyos-installed-fix` now keeps the
  `pulseaudio` package when `plasma-pa` needs it (the daemon stays off
  with the masked user units), disables
  `/etc/xdg/autostart/pulseaudio.desktop`, installs `rtkit` for realtime
  audio priority and writes the `pipewire-audio-v1` marker. `sabyOS
  Report` shows `audio-fix.log`, the marker, `rtkit` and the `pulseaudio`
  autostart state.
- **Funkstrap identity files and missed game joins.** The bridge now
  checks every 5 seconds that `enabled.png` and the allowed
  `<universeId>.png` files still exist and are current in Sober's
  `asset_overlay` and `assets/content` folders and writes them again if
  Sober removed or changed them. When the bridge starts after the game
  join line (for example after a restart), it reads the active universe
  from the end of Sober's log, so a permission request is not dropped
  with "no universeid". The bridge logs each RPC command once per game.
  `sabyos-funkstrap-bridge --status` shows `identity_files_ok`; `sabyOS
  Report` shows `GLCore`, `AnimationSpeed`, the XRender cleanup marker,
  the low-RAM settings stamp, RPC command counts, `RequestWindowPermission`
  lines, the bridge process environment and the game, RPC and permission
  lines of the bridge log.
- Not verified on the laptop hardware: these fixes ran in host tests only
  and no 1.6.0.52 report for these changes was available. If Plasma is
  still slow or Funkstrap still does not work, log in to Plasma (or
  LXDE), open `sabyOS Report` and send the report.

**Hotfix 53 (sabyOS 1.6.0.52):** **Plasma graphics speed fixed, Plasma
sound fixed ("No output or input devices found"), Funkstrap core files
load before Sober starts.**

- **Slow Plasma graphics, low frame rate.** The retry attempts of sabyOS
  1.6.0.50 wrote classic boot (`systemdBoot=false` in
  `~/.config/startkderc`) and KWin compositing off (`Enabled=false` in
  `kwinrc` and `kwin_x11rc`) without a marker. Hotfix 52 restored only
  settings with a marker, so the old settings stayed on every login and
  Plasma ran without the compositor. `sabyos-plasma-session` now removes
  these old leftovers once (KWin compositing on, `OpenGLIsUnsafe=false`,
  classic-boot key removed). After that one-time cleanup a later choice
  of the user is kept. `sabyOS Report` shows `[Compositing]`, `startkderc`
  and the `kwin_x11` environment flags.
- **No output or input devices in Plasma.** PulseAudio 16.1 and
  `pipewire-pulse` both own `$XDG_RUNTIME_DIR/pulse/native` and their
  user sockets conflict. When PulseAudio wins, PipeWire already holds
  the sound card and Plasma's volume applet finds no devices. sabyOS now
  uses PipeWire only: `sabyos-installed-fix` (`ensure_pipewire_audio`)
  installs `pipewire`, `pipewire-pulse`, `wireplumber` and
  `pulseaudio-utils` and removes the `pulseaudio` package (with
  `--no-remove`, in the background, marker `pipewire-audio-v1` and log
  `/var/lib/sabyos/audio-fix.log`). `sabyos-audio-user` stops and masks
  the PulseAudio user units, starts `pipewire.socket`,
  `pipewire-pulse.socket` and `wireplumber`, then unmutes the default
  sink. The Plasma wrapper fills `XDG_RUNTIME_DIR` and starts
  `sabyos-audio-user` before Plasma; the unmute autostart entry runs in
  LXDE too. The Plasma package lists and the Store Plasma extension
  include the PipeWire packages.
- **Funkstrap core files for window movement and transparency.** Sober
  reads `asset_overlay/content` when the app starts. The bridge now
  writes `<universeId>.png` for every allowed game before Sober starts
  (at bridge start, at login and with `sabyos-funkstrap-launch`
  `--write-identity`) and keeps the allowed PNGs when another game
  joins; blocked and removed games lose their PNG. After a new
  permission, a notification says to leave and rejoin the game if it
  does not react. The bridge also retries X11 when the display was not
  ready at start and finds the session `XAUTHORITY` file;
  `sabyos-funkstrap-setup` reads `DISPLAY` and `XAUTHORITY` from the
  user's systemd manager. `sabyOS Report` shows the Sober data symlink,
  `assets/content` and the `setAssetFolder` log line.
- **AMD graphics firmware:** the pinned linux-firmware URLs and SHA-256
  values of `sabyos-amd-ip-firmware` were checked again and match; no
  new driver file was needed.
- Not verified on the laptop hardware: these fixes ran in host tests
  only and no 1.6.0.51 report was available. If a problem stays, log in
  to LXDE or Plasma, open `sabyOS Report` and send the report.

**Hotfix 52 (sabyOS 1.6.0.51):** **KDE Plasma login loop fixed (splash screen
showed again and again, Plasma did not load).**

- **KDE Plasma login loop.** `sabyos-plasma-session` stopped an attempt
  when `kwin_x11` or `plasmashell` was not running 8 seconds after the
  start. systemd gives `plasma-plasmashell.service` 40 seconds to start,
  and `kwin_x11` and `plasmashell` start after `kcminit`, `kded5` and
  `ksmserver`. A Plasma session that was still starting was stopped
  again and again (the splash screen came back on every attempt).
- The wrapper now waits up to 60 seconds for all three core processes
  (`ksmserver`, `kwin_x11`, `plasmashell`) to start and logs when each
  one starts. It stops an attempt when only some Plasma processes run
  and the rest do not start in 60 seconds (before, `kwin_x11` running
  without `ksmserver` was never seen as broken).
- When a Plasma session was fully up, a missing core process (for
  example a crashed `plasmashell` that systemd starts again) has 30
  seconds to come back. When `ksmserver` exits (logout), the wrapper no
  longer treats the ending session as broken.
- The wrapper writes the systemd unit states and the user journal of
  every failed attempt to
  `~/.local/state/sabyos/plasma-session-run.log`, including the last
  attempt and a broken running session. `sabyOS Report` shows 120 lines
  of this log.
- The retry settings (classic boot, KWin compositing off) of a failed
  login only last one login: the next login starts with the normal boot
  mode and KWin compositing on again. This also removes the classic-boot
  setting that 1.6.0.50 left in `~/.config/startkderc`.
- Not verified on the laptop hardware: the loop was seen on the laptop
  after update 1.6.0.50, but no new report log was available. If Plasma
  still does not load, log in to LXDE, open `sabyOS Report` and send the
  report.

**Hotfix 51 (sabyOS 1.6.0.50):** **Firefox video downloader fixed for
YouTube, Firefox speed improved.**

- **Firefox video downloader works on YouTube again.** The extension had no
  `tabs` permission, so on a YouTube page the page and tab address were
  hidden; the player address is a `blob:` address, so "Download video with
  sabyOS" answered "This item has no video address." The extension (1.1.0)
  now has the `tabs` permission and a **toolbar button**: one click on a
  YouTube page starts the download. YouTube links
  (`www.youtube.com/watch?v=...`, `youtu.be/...`, `/shorts/`, `/live/`,
  `music.youtube.com`) are changed to a clean watch address and the
  playlist part is dropped.
- **yt-dlp with a JavaScript runtime.** YouTube needs a JavaScript runtime
  for its player challenges. The overlay now carries `yt_dlp_ejs` 0.9.0 in
  `/opt/sabyos/yt-dlp/yt_dlp_ejs` and the QuickJS-ng 0.19.0 runtime in
  `/usr/local/lib/sabyos/qjs`; the `yt-dlp` wrapper adds
  `--js-runtimes quickjs:<path>` to every call. New `sabyos-ytdlp-update`
  keeps the official yt-dlp release file (with yt-dlp-ejs inside) and
  QuickJS-ng up to date in `~/.local/share/sabyos/yt-dlp`: GitHub
  releases, SHA-256 from the release API checked, at most one check per
  day, and a new file must start correctly before it is installed. The
  wrapper uses this copy when it exists.
- **Download helper.** `sabyos-video-downloader-host` waits for the first
  yt-dlp update, then starts a worker. The worker tries again with the
  Firefox cookies (`--cookies-from-browser firefox`) when the first try
  fails, shows **Download finished: <file>** or **Download failed:
  <reason>**, and writes all yt-dlp output to
  `~/.cache/sabyos-video-downloader.log`. Format order: H.264 MP4 up to
  1080p (fast on old AMD GPUs), VP9 WebM, the best single MP4, then the
  best of any format. File names include the video ID.
- **Firefox speed.** Hotfix 50 and older locked Firefox to one process
  (Fission and remote autostart off) and turned off the Back/Forward
  cache, which made YouTube and pages with many tabs slow. `sabyos.cfg`
  and both `policies.json` files now use 4 content processes, Fission on,
  tab prelaunch on, VA-API hardware video decode
  (`media.ffmpeg.vaapi.enabled`), a 500 MB disk cache, 64 MB memory
  cache, 256 MB media cache, faster first paint and the Back/Forward
  cache on. Telemetry, studies, sponsored new-tab links, Pocket
  suggestions and Quick Suggest are off; the low-RAM memory saver stays
  on. `sabyos-installed-fix` (`ensure_firefox_speed_prefs`) updates
  `sabyos.cfg` and both policy files on installed systems. **Restart
  Firefox after the update.**
- **sabyOS Report and checks.** The "Firefox and downloads" section shows
  the speed prefs, locked policy prefs, `yt-dlp-ejs`, the QuickJS runtime,
  the local yt-dlp update state and 10 lines of the video downloader log.
  `sabyos-check-deps` checks `yt-dlp`, `sabyos-ytdlp-update` and the
  QuickJS runtime. `tools/build-firefox-xpi.py` rebuilds the XPI from the
  extension folder.
- **Not verified on the laptop hardware.** YouTube asked for a sign-in
  from the build network, so the YouTube extraction itself could not be
  tested there. The yt-dlp JavaScript runtime, the extension logic, the
  helper and a complete download through the helper were tested with a
  sample video.

**Hotfix 50 (sabyOS 1.6.0.49):** **Funkstrap settings and Funkstrap identity
in Roblox (Project: Afternight), KDE Plasma login hardening, AMD GPU IP
discovery firmware.**

- **Funkstrap for Linux is now a full Funkstrap layer on Froststrap.**
  Installed Froststrap (official deb) writes nothing to
  `rbxasset://bloxstrap/`, so Roblox games did not see Funkstrap and there
  were no Funkstrap settings. New `sabyos-funkstrap-bridge` writes
  `enabled.png` and `<universeId>.png` (the 6 x 1 permission PNG) into
  Sober's `asset_overlay/content/bloxstrap` and `assets/content/bloxstrap`
  before Sober starts, follows `sober_logs/latest.log` for
  `Report game_join_loadtime: ... universeid:` and `[BloxstrapRPC] {...}`
  lines, asks the user on `RequestWindowPermission`
  (`sabyos-funkstrap-ask`: allow this game, always allow, block, not now)
  and runs the Funkstrap window commands on the Sober X11 window with
  libX11 (`SetWindow`, `SetWindowTitle`, `SetWindowTransparency`,
  `SetWindowBorderless`, `ResetWindow`/`StopWindow`, `SendNotification`).
  Window color, wallpaper and desktop toggles are Windows-only and stay
  off. New Start menu app **Funkstrap settings** (`sabyos-funkstrap`) has
  the Funkstrap window permissions, allow-all and allowed/blocked game IDs
  and a live bridge status line. `sabyos-funkstrap-setup` adds the bridge
  autostart entry, per-user default settings, the Froststrap menu launcher
  (`sabyos-funkstrap-launch`, `/usr/local/bin/froststrap` wrapper) and
  starts the bridge; `sabyos-store-helper` runs it after the
  `funkstrap-linux` install and removes it on uninstall, and
  `sabyos-installed-fix` keeps it up to date at boot. `sabyOS Report` has a
  new "Funkstrap bridge (Froststrap)" section.
- **KDE Plasma login.** `sabyos-plasma-session` now checks that Plasma
  really runs after `startplasma-x11` (it used to retry and kill a working
  session when `startplasma-x11` exited early), waits for the session to
  end, and stops a broken session when `kwin_x11` or `plasmashell` is
  missing 8 seconds after the start. It kills an old `startplasma-x11`,
  waits until old processes are gone, fills `DBUS_SESSION_BUS_ADDRESS` and
  runs `dbus-update-activation-environment --systemd`, writes
  `[General] systemdBoot=false` correctly, checks that the ksplash theme
  exists, adds a fourth attempt with software OpenGL, and logs loginctl
  sessions, linger, user units, Plasma processes and the Plasma lines of
  the failed attempt's user journal. `sabyos-plasma-fix` and
  `sabyos-installed-fix` install the missing QML modules
  (`qml-module-qt-labs-platform`, `qml-module-qtquick-controls2`,
  `qml-module-org-kde-kirigami2`, `qml-module-org-kde-qqc2desktopstyle` and
  others, new `plasma-extra-v2` marker), and the default SDDM session is
  set to Plasma again once (`plasma-default-session-v3`).
- **AMD GPU IP discovery firmware.** Debian's `firmware-amd-graphics` does
  not ship `amdgpu/picasso_ip_discovery.bin`, `raven_ip_discovery.bin` and
  `raven2_ip_discovery.bin`, so the 6.12 kernel logs a missing firmware
  warning at boot. New `sabyos-amd-ip-firmware` downloads the files from
  the official linux-firmware repository with pinned SHA-256 values,
  installs them in `/lib/firmware/amdgpu` and updates the initramfs once.
  `sabyos-hdmi --auto`/`fix` calls it, and `sabyOS Report` shows the files,
  the marker, the log and whether wireless `regulatory.db` is present.

**Hotfix 49 (sabyOS 1.6.0.48):** **KDE Plasma login fixed, sabyOS Recovery
from GRUB fixed, admin helper setuid, and Funkstrap for Linux (Froststrap).**

- **KDE Plasma login.** `ksplashrc` had `Engine=ksplashqml`, but
  `startplasma-x11` only starts ksplashqml with `Engine=KSplashQML`. KSplash
  never registered on D-Bus and `plasma_waitforname` waited 60 seconds at
  every Plasma login. `sabyos-theme`, `/etc/skel/.config/ksplashrc` and
  `sabyos-installed-fix` (system and every user) now write `KSplashQML`.
  `sabyos-plasma-session` now stops old Plasma user units
  (`plasma-workspace-x11.target`, `plasma-workspace.target`, `plasma-ksplash`)
  and leftover Plasma processes and `plasma_waitforname` before each start,
  and stops `startplasma-x11` if it hangs for 75 seconds without Plasma.
- **sabyOS Recovery from the installed GRUB menu.** The hook wrote a broken
  `--id`, dropped the normal boot options (`amd_iommu=off`, `quiet`,
  `splash`), and `sabyos-recovery-session` ran `sudo -n true`, which the
  restricted recovery sudoers rule always refuses, so Recovery did not
  start. `/etc/grub.d/41_sabyos_recovery` now copies the
  `/etc/default/grub` options and `root=UUID=`, writes valid
  `sabyos-recovery` and `sabyos-recovery-safe` (`nomodeset`) entries, and
  `sabyos-installed-fix` regenerates `grub.cfg` when the valid entry is
  missing and logs to `/var/lib/sabyos/recovery-grub.log`.
  `sabyos-recovery-session` starts the recovery app with
  `sudo -n <app> --recovery`.
- **Administrator dialogs.** `/usr/lib/polkit-1/polkit-agent-helper-1` lost
  its setuid bit (`needs to be setuid root`). `sabyos-installed-fix`
  restores the setuid bit on it and other admin helpers at every boot, and
  `tools/fix-permissions.sh` includes it.
- **Other fixes.** `/var/lib/sddm` and its `.local` folders are given to the
  `sddm` user, XDG autostart `.desktop` files lose the executable bit
  (warning at login), `wireless-regdb` is installed when `regulatory.db` is
  missing, `sabyos-plasma-fix` waits for the dpkg lock, and the AppImage
  launcher checks `libfuse.so.2` correctly.
- **Funkstrap for Linux (Froststrap).** Funkstrap is Windows-only, so the
  Store Community tab has a new `funkstrap-linux` entry: Froststrap 2.0.12
  (Linux, Avalonia, MPL-2.0, official `froststrap-linux-x86_64.deb`,
  SHA-256 checked) with Sober (Flatpak) for Roblox. The Windows Funkstrap
  entry stays. `sabyOS Report` adds a "Sessions and recovery boot" section
  and admin helper/ksplashrc checks.

**Hotfix 48 (sabyOS 1.6.0.47):** **Firefox downloads, locale warnings, apt
temp file warning, Plasma login log and retries, Funkstrap WebView2, AMD
firmware and audio power saving.**

- **Firefox downloads.** `~/Downloads` and the other XDG folders did not
exist and there was no `~/.config/user-dirs.dirs`, so Firefox could not save
downloads (Mozilla bug 1737926). `sabyos-installed-fix` creates all XDG
folders and `user-dirs.dirs` for every user, resets a Firefox download folder
that points to a missing directory, and gives root-owned `.mozilla` files
back to the user. `sabyos.cfg` and both `policies.json` files set
`browser.download.folderList=1` and `browser.download.useDownloadDir=true`.
- **Locale and apt warnings.** `sabyos-installed-fix` generates `en_US.UTF-8`
(or falls back to `C.UTF-8`) so perl, apt and lxsession stop printing locale
warnings. It also removes stale `/etc/apt/apt.conf.d/*.sabyos-tmp` files
(the `Ignoring file 20packagekit.sabyos-tmp` warning).
- **KDE Plasma login.** `sabyos-plasma-fix` installs missing Plasma helpers
(`libpam-systemd`, `dbus-user-session`, `xdg-user-dirs`, `locales`,
`kde-config-screenlocker` and others). The new session wrapper
`/usr/local/bin/sabyos-plasma-session` logs every start to
`~/.local/state/sabyos/plasma-session-run.log` and retries with classic boot,
then with KWin compositing off, when `startplasma-x11` exits in less than
30 seconds. The report reads this log and more of the user and SDDM journals.
- **Funkstrap and WebView2.** New helper `sabyos-wine-webview2` installs the
Microsoft Edge WebView2 Runtime (x64) into the Wine profile once, sets
Windows 7 app mode for `msedgewebview2.exe`, adds the EdgeUpdate Clients
registry key and disables the Edge update service. `sabyos-win-runner` sets
`WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS=--disable-gpu --no-sandbox` for apps
with the `.sabyos-needs-webview2` marker (Funkstrap).
- **Graphics and audio.** `sabyos-hdmi` installs `firmware-amd-graphics`
20250410 from bookworm-backports once and updates the initramfs. New
`/etc/modprobe.d/sabyos-audio.conf` keeps `snd-hda-intel` awake
(`power_save=0`). sabyOS Report adds Firefox, Audio and app stores/locale
sections, plus `glxinfo`, `vulkaninfo`, `xrandr`, HDMI log and WebView2 state.

**Hotfix 47 (sabyOS 1.6.0.46):** **KDE Plasma is the default at the login
screen; Funkstrap (WPF) no longer crashes in Wine; PowerShell in all Wine
profiles; new Debug page in Settings.**

- **Why the Hotfix 46 switch was not enough.** The report from 1.6.0.45
  still showed `session: desktop=LXDE`. SDDM writes
  `/var/lib/sddm/state.conf` again on every login, and the one-time marker
  could already be used up. The sabyOS SDDM theme now selects **KDE Plasma**
  at every login screen when `plasma.desktop` is in the desktop list, also
  when `state.conf` says LXDE. Click the desktop name and choose LXDE to use
  LXDE for that login. `sabyos-installed-fix` runs the `state.conf` switch
  again once (new marker `/var/lib/sabyos/plasma-default-session-v2`) and
  writes the result to `/var/lib/sabyos/plasma-session.log`.
- **Funkstrap and other WPF apps in Wine.** Funkstrap (a .NET 6 WPF app)
  closed with error code 35 and `Unrecoverable system error` in
  `TypefaceMap.MapUnresolvedCharacters`. WPF asks for Windows font families
  such as `Segoe UI`, `Segoe Fluent Icons` and `Ebrima`, which do not exist
  in a Wine profile (Wine bug 60172). `sabyos-win-runner` now adds
  `HKCU\Software\Wine\Fonts\Replacements` entries once per Wine profile
  that map those names to installed fonts (Ubuntu, DejaVu Sans, Liberation
  Sans, Arial, Tahoma). Funkstrap windows and dialogs can then open. Roblox
  Player itself still needs **Roblox (Sober)** from Store > Community.
- **PowerShell in all Wine profiles.** Some Windows apps and installers
  (for example LarpCode) run `powershell` commands. Wine has only a stub
  `powershell.exe` that does nothing. New helper `sabyos-wine-powershell`
  installs **PowerShell 7.4.11** (Microsoft MSI) and the **PowerShell
  Wrapper for Wine v4.2.0** once into each Wine profile: `pwsh.exe`, the
  native `powershell.exe` wrapper in `system32` and `syswow64`,
  `profile.ps1` and the `powershell.exe` native DLL override. URLs are
  pinned and checked with SHA-256. `sabyos-win-runner` calls the helper on
  the first start of a Windows app in that profile; a failed setup does not
  block the app and retries next time. The first start takes longer while
  PowerShell is installed (about 110 MB download).
- **New Debug page in sabyOS Settings.**
  - **Boot debug text:** switch and **Apply** (asks for the sudo password):
    removes `quiet` and `splash` from GRUB, adds `debug`, runs `update-grub`,
    so kernel and service messages show on screen at startup. Turn it off
    again for `quiet splash`. The live USB cannot keep this setting.
    **View boot debug text** opens the boot log of the current start
    (`journalctl -b`, or `dmesg` / `/var/log/kern.log`). Helper:
    `sabyos-boot-debug status|on|off|boot-log`.
  - **Debug log from any app:** choose any app from the application menu.
    sabyOS starts it with debug output on (Qt, GTK, Electron, Mesa; for
    Windows apps `WINEDEBUG` and the Wine log), shows the output live in a
    new window with **Stop app**, and saves it in
    `~/.local/state/sabyos/app-debug/<app>.log`. Helper: `sabyos-app-debug`.
- **sabyOS Report.** The Plasma login section shows the SDDM theme, the
  Plasma default session markers and the new log. New **Windows layer
  (Wine)** section: Wine binary, each profile, WPF font replacements, marker,
  PowerShell, .NET 6 runtime and the last matching `wine.log` lines.
- **Not verified on the laptop hardware.** The helper tests, the rebuilt
  sabyOS Settings (**Debug** page), the updated Qt 5.15.8 SDDM theme test and
  the feed checks ran on the build host. After the update, reboot (the login
  screen shows **Desktop: KDE Plasma (X11)**), start Funkstrap again, and
  start a Windows app to install PowerShell into its Wine profile.
- The stable and beta update feeds and `/etc/sabyos-release` are version
  1.6.0.46.

**Hotfix 46 (sabyOS 1.6.0.45):** **KDE Plasma is the login session when
Plasma is complete.**

- **Why Plasma still did not start.** KDE Plasma was installed and complete
  on the laptop, but SDDM preselects the desktop saved in
  `/var/lib/sddm/state.conf`. It still saved
  `Session=/usr/share/xsessions/LXDE.desktop` from the time Plasma was
  broken, so typing the password at the lock screen started LXDE. The
  sabyOS SDDM theme sends the desktop index to SDDM correctly (checked with
  the real theme file on Qt 5.15.8 and the SDDM 0.19 session model). The
  SDDM autologin setting `Session=plasma` on the laptop has no `User=`, so
  SDDM ignores it and shows the login screen.
- **Plasma saved as the default session.** `sabyos-installed-fix`
  (`ensure_plasma_default_session`) changes `/var/lib/sddm/state.conf` to
  `Session=/usr/share/xsessions/plasma.desktop` one time, when
  `/usr/share/xsessions/plasma.desktop` and the programs `startplasma-x11`,
  `ksmserver`, `kwin_x11` and `plasmashell` exist. The marker
  `/var/lib/sabyos/plasma-default-session-v1` keeps a later manual choice of
  LXDE at the login screen. `sabyos-plasma-fix` and `sabyos-installed-fix`
  now also count the `kactivitymanagerd` package as a core Plasma package.
- **sabyOS Report.** The Plasma login section finds `kactivitymanagerd` in
  `/usr/lib/*/libexec` (Debian 12 does not put it in `PATH`), says if SDDM
  autologin is on or off (it needs `User=`), and shows the SDDM config file
  with the autologin settings.
- **Not verified on the laptop hardware.** The helper tests and an offscreen
  Qt 5.15.8 test of the SDDM theme ran on the build host. After the update,
  reboot; the login screen shows **Desktop: KDE Plasma (X11)**. Type your
  password to start KDE Plasma (the desktop name can still be clicked to
  choose LXDE). Open **sabyOS Report** again and send the saved report if a
  problem remains.
- The stable and beta update feeds and `/etc/sabyos-release` are version
  1.6.0.45.

**Hotfix 45 (sabyOS 1.6.0.44):** **Stable Vulkan driver switch pins every
Mesa and libdrm package.**

- **Package version check fixed.** Hotfix 44 read package versions with
  `dpkg-query -f=${Status}|${Version}`. That format has no newline, and on
  the laptop `mesa-vulkan-drivers`, `libgl1-mesa-dri`, `libdrm2` and the
  other Mesa and libdrm packages are installed for 64-bit and 32-bit. So
  `dpkg-query` put two records on one line:
  `25.0.7-2~bpo12+1install ok installed|25.0.7-2~bpo12+1`. The version
  check failed for those packages, only `libdrm-common` and
  `mesa-vdpau-drivers` got exact version pins, and apt-get stopped with
  "held broken packages". `sabyos-gpu-fix` now asks for one record per line
  and reads the Architecture field (the 64-bit record for a name without
  architecture). Every installed Mesa and libdrm package that is newer than
  Debian 12 now gets an exact `pkg=version` pin for 64-bit and 32-bit.
- **Not verified on the laptop hardware.** On the build host, a Debian 12
  package-list simulation with 64-bit and 32-bit packages showed apt-get
  downgrades all Mesa 25.0.7 and libdrm 2.4.123 packages to Mesa 22.3.6 and
  libdrm 2.4.114 with the pinned list, and removes `mesa-libgallium`. The
  real install on the laptop and the game were not run here. After the
  update, wait a few minutes and open **sabyOS Report** again; send the
  saved report if a problem remains.
- The stable and beta update feeds and `/etc/sabyos-release` are version
  1.6.0.44.

**Hotfix 44 (sabyOS 1.6.0.43):** **Stable Vulkan driver switch fixed,
Plasma login checks in sabyOS Report.**

- **Stable Vulkan driver switch now works.** The Hotfix 43 switch ran
  `apt-get --allow-downgrades -t bookworm install mesa-vulkan-drivers ...`,
  but apt-get does not downgrade a package that is already installed from
  backports: it answers "already the newest version" and exits with code 0.
  Mesa stayed at 25.0.7 and libdrm at 2.4.123. `sabyos-gpu-fix` now reads
  the Debian 12 package versions with `apt-cache madison` and installs
  exact versions (`pkg=version`) for the Mesa packages
  (`mesa-vulkan-drivers`, `libgl1-mesa-dri`, `libglx-mesa0`, `libegl-mesa0`,
  `libgbm1`, `libglapi-mesa`, `libosmesa6`, `mesa-va-drivers`,
  `mesa-vdpau-drivers`) and the `libdrm*` packages, for 64-bit and i386.
  After the install it checks the result. A switch that does not change
  Mesa is logged as an error and shown on screen. The first automatic switch
  also saves `stable` in `/etc/sabyos/gpu-driver.conf`.
- **More graphics and Plasma information in sabyOS Report.** The report has
  a new **Plasma login** section: display manager link, SDDM service and
  autologin settings, session files in `/usr/share/xsessions`, Plasma
  session programs, `~/.xsession-errors`, SDDM session logs, Plasma/KWin
  lines from the user journal and the last SDDM journal lines. The kernel
  log section now tries `dmesg`, then `journalctl -k`, then
  `/var/log/kern.log`. `sabyos-gpu-fix report` shows whether the stable Mesa
  driver is active.
- **Not verified on the laptop hardware.** On the build host with a Debian
  12 package-list simulation, apt-get selected Mesa 22.3.6 and libdrm
  2.4.114 for the installed Mesa and libdrm packages when the versions were
  pinned. The real install on the laptop, the Plasma login and the game were
  not run here. After the update, wait a few minutes and open **sabyOS
  Report** again; send the saved report if a problem remains.
- The stable and beta update feeds and `/etc/sabyos-release` are version
  1.6.0.43.

**Hotfix 43 (sabyOS 1.6.0.42):** **KDE Plasma repair, stable Vulkan
driver, touchpad and terminal repair, task manager fixes.**

- **KDE Plasma login fixed after an update.** The boot repair in
  `ensure_plasma_session` started `apt-get` in the background with 10 s
  timeouts, 0 retries and wrote `/var/lib/sabyos/plasma-fix-tried` even when
  it failed. At boot Wi-Fi is not connected yet, so the install always
  failed and every retry was blocked for 10 minutes. New helper
  `sabyos-plasma-fix` logs to `/var/lib/sabyos/plasma-fix.log` and writes
  `/var/lib/sabyos/plasma-fix-status.json`; it runs `dpkg --configure -a`
  first, waits for the apt lock, uses 20 s network timeouts with 1 retry,
  installs the KDE Plasma package list (`plasma-desktop`, `plasma-workspace`,
  `kwin-x11` and the rest) and fixes `/usr/share/xsessions/plasma.desktop`.
  New `sabyos-plasma-fix.service` and `sabyos-plasma-fix.timer` retry every
  2 minutes until Plasma is complete, then turn the timer off.
  `sabyos-installed-fix` enables the timer and starts the service instead of
  the silent apt-get command. sabyOS Store now counts the KDE Plasma
  extension as installed only when `plasma-desktop`, `kwin-x11` and
  `/usr/bin/kwin_x11` exist, so a partial install shows the Install button
  again. `sabyos-plasma-fix status` and `report` show what is missing and
  the last error.
- **Graphics and sound stutter after the Vulkan driver update fixed.**
  Hotfix 31 moved Mesa Vulkan from the Debian 12 version 22.3.6 to the
  bookworm-backports version 25.0.7 (and libdrm to 2.4.123). LOCKDOWN
  Protocol uses its native Vulkan renderer, and on the AMD Picasso laptop
  the game stuttered with graphics and sound after about 5 minutes, then
  only a restart helped; before the update it ran smoothly. `sabyos-gpu-fix`
  now has two driver modes saved in `/etc/sabyos/gpu-driver.conf`: `stable`
  (default: Debian 12 Mesa 22.3.6 and libdrm 2.4.114) and `new` (Mesa 25.0
  from bookworm-backports, needed by DXVK 3.x and some newer Steam/Proton
  games). `sabyos-installed-fix` switches existing systems once
  (`ensure_gpu_driver_mode`) and lets `sabyos-gpu-fix.service` downgrade the
  packages with `apt-get --allow-downgrades -t bookworm`; when the stock
  driver is already active it only records the state. New app **sabyOS GPU
  Driver** (`sabyos-gpu-driver`, Start menu) shows the current driver and
  switches between stable and new in one click. `sudo sabyos-gpu-fix new`
  or `fix` selects and installs the newer driver; `sudo sabyos-gpu-fix
  stable` selects and installs the stable driver. `--auto` follows the saved
  mode. `sabyos-gpu-fix report` shows the mode, Mesa versions and log.
- **Touchpad diagnostics and module reload.** `sabyos-touchpad fix` loads
  `i2c_hid`, `i2c_hid_acpi`, `hid_multitouch`, `elan_i2c` and `psmouse` now,
  rewrites `/etc/modules-load.d/sabyos-touchpad.conf` and the Xorg libinput
  config, and reports which touchpad is visible. `sabyos-touchpad report`
  prints input devices, loaded modules, I2C and ACPI device names, dmesg
  lines and Xorg log lines. The overlay `modules-load.d` file now lists all
  five modules, and `sabyos-installed-fix` updates an old sabyOS module file.
- **Terminal that does not open.** New launcher `sabyos-terminal` tries
  lxterminal, Konsole, QTerminal, Xfce Terminal and xterm and keeps the
  first one that stays open (a terminal that crashes is skipped). The new
  `/usr/local/share/applications/lxterminal.desktop` makes the LXDE panel
  and menu button use this launcher, and a new "Terminal" menu entry runs it
  too. `sabyos-installed-fix` (`ensure_terminals`) repairs a broken
  `/etc/alternatives/x-terminal-emulator` link and writes
  `/var/lib/sabyos/terminal-fix.log`.
- **Task manager: selection stays highlighted and Ollama can be ended.**
  `ProcessesPage::refresh()` cleared the table every 1.5 s, and `clear()`
  fired `itemSelectionChanged`, which reset the selected PID and disabled
  **End task**. The rebuild now ignores those signals, restores the selected
  row by PID after every refresh and highlights the whole row. **End task**
  runs in the background, so the window no longer freezes for 2 seconds. The
  new helper `sabyos-kill` stops a systemd system service such as
  `ollama.service` with `systemctl stop` first (so systemd does not restart
  it), ends child processes with SIGTERM then SIGKILL, and asks for
  administrator rights through `sabyos-admin-run` when the process belongs
  to root or another user. The result is shown in the status line. The
  task manager binary is rebuilt (469,880 bytes).
- **sabyOS Report (no terminal needed).** New app `sabyos-report` (Start
  menu > **sabyOS Report**) collects Plasma repair state, terminal check,
  touchpad report, GPU driver mode and log, Ollama processes and dmesg
  lines. **Save report...** writes `~/sabyos-report.txt`; **Copy report**
  copies it. `sabyos-report --text` and `--save` work in a terminal.
- **Not verified on the laptop hardware.** The new helpers and checks ran on
  the build host; the Plasma package install, the Mesa downgrade on the real
  laptop, touchpad hardware, the terminal failure and ending the real Ollama
  service were not run there. If a problem remains, open **sabyOS Report**
  and send the saved report.
- The stable and beta update feeds and `/etc/sabyos-release` are version
  1.6.0.42.

**Hotfix 42 (sabyOS 1.6.0.41):** **.NET fix and Funkstrap fix.**

- **`sudo sabyos-wine-dotnet fix` fixed.** Wine 11 and Wine 12 on sabyOS are
  combined WoW64 builds: they run 32-bit and 64-bit apps in the shared 64-bit
  profile (`~/.wine`) and cannot open an old pure 32-bit Wine profile
  (`#arch=win32`, for example `~/.wine32`). The boot service and
  `sabyos-wine-dotnet fix` failed every time with "Wine Mono setup is not
  complete". `sabyos-wine-dotnet` now skips a legacy 32-bit profile when no
  installed Wine build can run it and logs one line; `fix` finishes
  normally. `status` shows `"skipped": true` for such a profile, and
  `sabyos-win-layer` and sabyOS Store count it as fine instead of showing
  .NET support as not installed. Wine Mono stays enabled for .NET Framework
  apps.
- **Funkstrap fixed: .NET 6 Desktop Runtime installed automatically.**
  Funkstrap is a framework-dependent .NET 6 Desktop (WPF) x64 app, not a
  .NET Framework app, so Wine Mono was not enough. It needs no extra
  Winetricks DLLs. New helper `sabyos-wine-dotnet6` downloads the official
  Microsoft .NET 6 Desktop Runtime 6.0.36 (x64) installer, checks SHA-256
  and installs it into the Wine profile with `/quiet`. `sabyos-win-runner`
  runs the helper once on the first start of an app whose folder has the
  `.sabyos-needs-dotnet6-desktop` marker (about 57 MB download, cached in
  `~/.cache/sabyos/wine-dotnet6`). The Community Funkstrap entry has
  `"windows_runtime": "dotnet6-desktop"`; the Store helper writes the
  marker, and `sabyos-installed-fix` (`ensure_community_windows_runtimes`)
  adds it at boot to an existing `/opt/sabyos-community/funkstrap`.
- **Roblox still needs Sober.** Funkstrap now opens its installer window
  under Wine, but Roblox anti-cheat blocks Roblox Player in Wine. Install
  Roblox (Sober) from Store > Community to play Roblox.
- **Not verified on the laptop hardware.** On the build host (Wine 11,
  Xvfb), `sabyos-wine-dotnet fix` skipped the legacy `win32` profile and
  installed Wine Mono in the 64-bit profile; `sabyos-wine-dotnet6` installed
  the runtime in a fresh profile and Funkstrap showed its "Choose preferred
  language" installer window. The Store install, the real `.wine32` on the
  laptop and the full Funkstrap install were not run.
- The stable and beta update feeds and `/etc/sabyos-release` are version
  1.6.0.41.

**Hotfix 41 (sabyOS 1.6.0.40):** **KDE lock screen after sleep fixed and
Funkstrap in the Community store.**

- **KDE lock screen after sleep fixed.** The KDE lock screen
  (`kscreenlocker`) checks the password with the PAM service `kde`, but the
  image had no `/etc/pam.d/kde` file. After sleep/wake, the KDE lock screen
  said "invalid password" for every password, and **Switch User** opened
  SDDM (which uses its own PAM file) where the password worked. sabyOS now
  ships `/etc/pam.d/kde` with the `common-auth` password stack, and
  `sabyos-installed-fix` (`ensure_kde_lock_pam`) writes it at boot when it
  is missing and keeps the setuid/setgid bit on `unix_chkpwd`.
  `sabyos-fingerprint` no longer deletes `/etc/pam.d/kde` when fingerprint
  sign-in is turned off; it writes the password-only PAM file instead.
- **Funkstrap in the Community store.** New **Funkstrap (Roblox bootstrapper,
  Windows)** entry in Store > Community. It downloads the official Funkstrap
  v1.2.0 `Funkstrap.exe` from GitHub, checks SHA-256, installs it to
  `/opt/sabyos-community/funkstrap` and adds a Start menu launcher that runs
  it with the sabyOS Windows layer (Wine). Funkstrap is Windows-only and
  Roblox anti-cheat blocks Roblox Player under Wine, so Funkstrap cannot
  start Roblox games on Linux.
- **Roblox can be played on sabyOS with Sober.** New **Roblox (Sober, Linux
  runtime)** entry in Store > Community installs `org.vinegarhq.Sober` from
  Flathub. Sober is the unofficial Linux runtime for Roblox and works without
  Wine. sabyOS Store now merges the bundled community index with the online
  index so new entries show up before the online sabyOS Community repo is
  updated. The stable and beta update feeds and `/etc/sabyos-release` are
  version 1.6.0.40.

**Hotfix 40 (sabyOS 1.6.0.39):** **Windows layer update, .NET support and
KDE Plasma login fix.**

- **Windows layer updated.** `GE-Proton11-20` replaces `GE-Proton11-19`
  (new SHA-256; `sabyos-win-runner` prefers 11-20 and still uses 11-19 when
  only that is installed), Microsoft **DirectX-Headers** is v1.621.0
  (new SHA-256). **LiberNT NT mode** keeps the newest full image
  `nt10.0-043-2555`; Microsoft DXC v1.10.2611 and UMU-Proton 11.0-2e are
  unchanged.
- **.NET support in the Windows layer.** New `.NET support for Windows apps
  (Wine Mono)` component in Store > Extensions > Windows Compatibility Layer
  and new command `sudo sabyos-win-layer install dotnet`. It downloads Wine
  Mono, checks SHA-256, copies it to every user and updates existing Wine
  prefixes. `sabyos-wine-dotnet` now also finds GE-Proton and UMU-Proton Wine
  installs. Installed systems also run it at boot.
- **KDE Plasma login fixed.** The Store **KDE Plasma desktop** extension
  installed only `plasma-desktop` with `--no-install-recommends`. Debian
  puts `kwin-x11` in Recommends, so Plasma had no window manager and returned
  to the login screen. The extension now installs `kwin-x11`,
  `plasma-workspace`, `systemsettings`, `kscreen`, `plasma-nm`, `plasma-pa`,
  `polkit-kde-agent-1`, `breeze`, `breeze-gtk-theme`, `kde-style-breeze`,
  `kwin-style-breeze` and `powerdevil`. `sabyos-installed-fix`
  (`ensure_plasma_session`) installs missing Plasma core packages in the
  background, restores `/usr/share/xsessions/plasma.desktop`, fixes SDDM
  session paths and theme permissions, and gives root-owned KDE config files
  in home folders back to the user.
- **Hotfix 39 follow-ups included.** Touchpad reverse scrolling on by default
  with smooth scrolling (`ScrollPixelDistance` 30) and `reverse=on|off`;
  Firefox video downloader extension install fixed (merged policies,
  unsigned local extension allowed, XPI 1.0.1); C++ Windows 11 style
  magnifier toolbar and 100%-1600% zoom; experimental FocalTech fingerprint
  driver command. The stable and beta update feeds and `/etc/sabyos-release`
  are version 1.6.0.39.

**Hotfix 39 (sabyOS 1.6.0.38):** **Screenshot app (F10) and magnifier
app.**

- **sabyOS Screenshot (F10).** New app `/usr/local/bin/sabyos-screenshot`
  (menu entry **sabyOS Screenshot**). Press **F10** in any app, or **Print**
  on LXDE, to open the screenshot window. It has four modes:
  - **Full screen** - the whole desktop (all monitors in one picture).
  - **Region** - drag a rectangle with the mouse.
  - **Window** - click a window; the window under the mouse is outlined
    and its title is shown.
  - **Free draw** - draw around the area you want with the mouse; only the
    inside of the drawn shape is kept.
  Right click or **Esc** cancels. The preview window copies the screenshot
  to the clipboard at once (like the Windows 11 Snipping Tool) and has
  **Copy**, **Save**, **Save as...** and **New** buttons. **Save** writes a
  PNG file to `~/Pictures/Screenshots/Screenshot_YYYY-MM-DD_HH-MM-SS.png`
  (a number is added when that name already exists). The screenshot modes
  use a frozen picture of the screen, so menus and tooltips do not open
  while you select.
- **F10 and Print shortcuts.** In LXDE the Openbox config
  (`etc/xdg/openbox/LXDE/rc.xml`) and the default user config
  (`etc/skel/.config/openbox/lxde-rc.xml`) bind `F10` and `Print` to
  `/usr/local/bin/sabyos-screenshot`; `Print` no longer calls the missing
  `gnome-screenshot`. `sabyos-installed-fix` (`openbox_screenshot_fix`)
  and `sabyos-theme` (`update_openbox`) add the F10 key to old user Openbox
  configs. In KDE Plasma `etc/xdg/kglobalshortcutsrc` and
  `etc/skel/.config/kglobalshortcutsrc` add
  `[services][sabyos-screenshot.desktop]` with `_launch=F10,none,Take
  Screenshot`, and `sabyos-installed-fix`
  (`fix_kglobalshortcuts`) adds it to existing user shortcut files.
- **sabyOS Magnifier (C++17 / Qt5).** New app
  `/usr/local/bin/sabyos-magnify` (menu entry **sabyOS Magnifier**),
  rewritten in C++17 with Qt5 (`src/magnify/`, built like Task Manager).
  It is single-instance (QLocalServer): later starts send `--zoom-in`,
  `--zoom-out`, `--reset`, `--invert`, `--mode [full|pane|lens|docked]`,
  `--close` or `--toggle` to the running window. It has four modes:
  - **Full** (default) - zooms the whole desktop in a full-screen layer.
    The view follows the mouse and keeps the desktop point under the
    cursor under the cursor, so clicks still hit the magnified target.
    Only the top-center control bar takes the mouse; the rest of the screen
    passes clicks and keys through to the apps below.
  - **Pane** - floating 560x360 window; drag it by the top bar.
  - **Lens** - small input-transparent window that follows the mouse.
  - **Docked** - 200px strip at the top of the screen with
    `_NET_WM_STRUT_PARTIAL`, so maximized windows leave room for it.
  It works like Windows 11 Magnifier: a small **Magnifier** toolbar at the
  top center with **-**, the zoom percent (200% at start), **+**, the view
  button, **Invert** and **X**. Zoom is 100% to 1600% (25% steps, 200%
  default): mouse wheel, **-** / **+** buttons, `-` / `+` keys or
  `--zoom-in` / `--zoom-out`; `0` resets to 200%, `I` inverts the colors,
  `M` cycles the mode, `F` / `P` / `L` / `D` select a mode, **Esc** or **Q**
  closes it. `--toggle-zoom` switches between 100% and the set zoom. Capture uses XComposite redirected
  window pixmaps, so the magnifier never shows its own window; XShmGetImage
  (MIT-SHM) is the fast root fallback and `QScreen::grabWindow` is the last
  fallback. Colors follow `/etc/sabyos/theme` (saby-green or dex-pink).
- **Magnifier shortcuts.** LXDE Openbox binds **Meta+Plus** (`W-equal`)
  to `sabyos-magnify --zoom-in`, **Meta+Minus** (`W-minus`) to
  `--zoom-out` and **Meta+Escape** (`W-Escape`) to `--close` in
  `etc/xdg/openbox/LXDE/rc.xml` and the skel config. The same config also
  binds the Windows 11 view keys: **Ctrl+Alt+F** full screen, **Ctrl+Alt+L**
  lens, **Ctrl+Alt+D** docked, **Ctrl+Alt+M** cycle views, **Ctrl+Alt+I**
  invert colors and **Ctrl+Alt+Minus** toggle 100% / set zoom.
  `sabyos-installed-fix` (`openbox_magnify_fix`) and `sabyos-theme`
  (`update_openbox`) add all of them to old user configs. KDE Plasma gets the
  global shortcuts `[services][sabyos-magnify-in.desktop]`
  `_launch=Meta+=`, `[services][sabyos-magnify-out.desktop]`
  `_launch=Meta+-` and `[services][sabyos-magnify-close.desktop]`
  `_launch=Meta+Esc` in both `kglobalshortcutsrc` files, with hidden
  launchers `sabyos-magnify-in.desktop`, `sabyos-magnify-out.desktop` and
  `sabyos-magnify-close.desktop`. `sabyos-installed-fix`
  (`fix_kglobalshortcuts`) adds all four sections independently to
  existing user shortcut files, and `fix_xfce_magnify` registers
  `<Super>equal`, `<Super>minus` and `<Super>Escape` with `xfconf-query`
  when Xfce is installed.
- **Experimental FocalTech fingerprint driver.** Debian 12's libfprint does
  not support the USB reader `2808:c652` (FocalTech FT9362). New command
  `sudo sabyos-fingerprint install-wip-driver` builds the work-in-progress
  libfprint merge request !588 driver (only `focaltech`), installs it in
  `/usr/local/lib/x86_64-linux-gnu` and adds
  `/etc/ld.so.conf.d/sabyos-libfprint-wip.conf`, then restarts fprintd.
  It needs Internet and the build packages; it is experimental and may not
  verify fingerprints yet.
- **Trackpad scrolling (reverse and smooth).** Touchpad scrolling now
  uses reverse (natural) scrolling by default, like Windows and phones:
  swipe down with two fingers to move the page down. The libinput config
  `etc/X11/xorg.conf.d/50-sabyos-touchpad.conf` and the helper
  `sabyos-touchpad` add `Option "ScrollPixelDistance" "30"` for smaller,
  smoother scroll steps instead of large mouse-wheel steps. The new
  `reverse=on|off` key is an alias for `natural=on|off`:
  `sudo sabyos-touchpad set reverse=on`. Settings > Mouse & Touchpad has
  a **Reverse scrolling (natural: move the page with your fingers)** box.
  `sabyos-installed-fix` upgrades an old unmarked sabyOS touchpad config
  once; configs saved by the new helper and custom configs stay unchanged.
  Log out and sign in again after a change.
- **Firefox video downloader extension install fixed.** Firefox Developer
  Edition reads `opt/firefox-developer-edition/distribution/policies.json`,
  but the video downloader policy was only in
  `/etc/firefox/policies/policies.json`, so Firefox ignored it. Both policy
  files now have the same `ExtensionSettings` entry for
  `sabyos-video-downloader@sabyos.org` and the low-memory preferences.
  `sabyos.cfg` now sets `lockPref("xpinstall.signatures.required", false)`
  so Developer Edition accepts the local unsigned extension. The extension
  is version 1.0.1 and is also in
  `opt/firefox-developer-edition/distribution/extensions/`.
  `sabyos-installed-fix` (`ensure_firefox_video_extension`) merges the
  policy, signature pref and XPI into existing installed systems. Restart
  Firefox after the update.
- **Icons and checks.** Both apps have new icons in
  `usr/share/icons/hicolor/*/apps/` (sizes 16 to 512).
  `sabyos-check-deps` checks `sabyos-screenshot` and `sabyos-magnify`.
  The stable and beta update feeds and `/etc/sabyos-release` are version
  1.6.0.38.

**Hotfix 38 (sabyOS 1.6.0.37):** **HDMI output, laptop drivers, Xfinity Wi-Fi
and low RAM fixes.**

- **HDMI monitor stays black.** On some laptops LXDE did not turn on a
  connected HDMI or DisplayPort monitor: xrandr showed the monitor as
  `connected`, but it had no active mode. New helper
  `/usr/local/bin/sabyos-display-hotplug` starts at LXDE login (from
  `etc/xdg/lxsession/LXDE/autostart` and
  `etc/xdg/autostart/sabyos-display-hotplug.desktop`). It reads
  `xrandr --query` every 2 seconds and turns a newly connected HDMI,
  DisplayPort, DVI or VGA output on with `xrandr --output NAME --auto
  --right-of <built-in screen>` (or `--primary` when no built-in screen
  is active). If the monitor gives no mode list, it adds a 1920x1080,
  1280x720 or 1024x768 modeline first. `sabyos-display-hotplug --once`
  does the same check one time; the log is
  `~/.cache/sabyos/display-hotplug.log`.
- **Driver check and repair.** New helper
  `/usr/local/bin/sabyos-hdmi` checks the graphics driver, the HDMI
  audio module, monitor connectors in `/sys/class/drm` and the Debian
  driver packages for the detected PCI hardware. It knows AMD, Intel,
  NVIDIA, VMware and QEMU graphics, AMD and Intel HDMI audio, and laptop
  network cards (including Realtek RTL8822CE Wi-Fi `10ec:c822` with
  `rtw88_8822ce` and RTL8168 Ethernet with `r8169`). Commands:
  `sabyos-hdmi status` (JSON), `sabyos-hdmi detect` (short report),
  `sabyos-hdmi drivers` (detected hardware, Linux kernel modules and
  packages) and `sudo sabyos-hdmi fix` (installs missing packages such
  as `firmware-amd-graphics`, `xserver-xorg-video-amdgpu`,
  `mesa-va-drivers`, `firmware-realtek`, `wpasupplicant`,
  `x11-xserver-utils` and `lxrandr`, and loads the kernel modules).
  Windows `.inf`/`.sys` drivers cannot load in Linux.
- **nomodeset and boot service.** If `nomodeset` is in the boot options
  of an installed system, `sabyos-hdmi fix` removes it from
  `/etc/default/grub` and `/etc/default/grub.d/*.cfg` and runs
  `update-grub`; the next boot loads the graphics driver.
  `etc/systemd/system/sabyos-hdmi-fix.service` runs `sabyos-hdmi --auto`
  on installed systems (not in the live ISO). `sabyos-installed-fix`
  adds the wants symlink, the LXDE autostart line and the autostart
  entry and starts the service once after an update. `sabyos-check-deps`
  checks both new helpers.
- **Xfinity Wi-Fi duplicate.** Xfinity and other routers showed the
  laptop two or more times. The old random MAC option
  (`wifi.cloned-mac-address=random`) gave the Wi-Fi card a new hardware
  (MAC) address on every connection, so the router listed the laptop as a
  new device each time. The option (now "Use a private MAC address for
  Wi-Fi" in Settings > Network & Wi-Fi; `sudo sabyos-network-setup
  random-mac on|off`) writes `wifi.cloned-mac-address=stable`: one private
  MAC address that stays the same each time the computer joins the same
  Wi-Fi network. On updated systems `sabyos-installed-fix` runs
  `sabyos-network-setup random-mac migrate` at boot; it changes the old
  config file and saved connection profiles with `cloned-mac-address=random`
  to `stable` and reloads NetworkManager. Reconnect Wi-Fi once, then remove
  the old extra laptop entry in the Xfinity app. If Ethernet and Wi-Fi are
  both connected to the gateway, the gateway can also list the computer
  twice; use one connection. `random-mac status` now also shows `mode`,
  and the Settings card and texts are updated.
- **Low RAM fixes.** On 8 GB and smaller PCs the systemd journal is limited
  to 16 MB in RAM and 64 MB on disk
  (`etc/systemd/journald.conf.d/50-sabyos-lowram.conf`; `sabyos-lowram`
  restarts `systemd-journald` so the limit applies at once), dirty page
  cache is limited to 64 MB (background 16 MB) instead of about 800 MB on
  8 GB, `vm.min_free_kbytes` is 16 MB (was 32 MB), the CUPS printing
  service is stopped while no printer is set up (the CUPS socket starts it
  again when needed), and Wine/Proton processes use `MALLOC_ARENA_MAX=2`
  for fewer glibc memory pools. The Low RAM stamp is `lowram-1.6.0.37`.
  The update feed gains 5 files (637).

**Hotfix 37 (sabyOS 1.6.0.36):** **UE4SS server-join fix for LOCKDOWN
Protocol.**

- **Freeze when joining a server.** LOCKDOWN Protocol could freeze or stop
  when it joined a friend's server with a UE4SS mod loaded. The stock
  `ConsoleEnablerMod` of UE4SS calls `UnregisterHook()` inside its own
  `ClientRestart` hook. UE4SS build `v3.0.1-1012-gc838a8ac` (the build in
  `extras/ue4ss/`) frees that callback, and the next `ClientRestart`
  (server join or map travel) runs through freed memory in `UE4SS.dll`.
  The pinned `UE4SS.dll` has the same instructions at the fault address of
  the crash dump from the user's Windows PC (`UE4SS.dll+0x36F265`:
  `mov rax,[rbx]; mov r9,[rcx+rax]; jmp r9`). `sabyos-lockdown-ue4ss` now
  writes guarded copies of the two stock scripts
  `ue4ss/Mods/ConsoleEnablerMod/Scripts/main.lua` and
  `ue4ss/Mods/CheatManagerEnablerMod/Scripts/main.lua` after the install:
  the console hook stays registered and does nothing after the console
  exists, and every engine call in both hooks runs in `pcall` (no
  `StaticFindObject` fallback inside the hook). Mod files and the pinned
  UE4SS zip are not changed.
- **Existing installs.** `sabyos-lockdown-ue4ss install` and `--auto` patch
  an old install in place: only these two scripts are replaced and the old
  files are kept as `*.sabyos-backup`. The patch comes from the helper
  itself, so it works without a new download, also when the zip cache is
  empty or the computer is offline. `status` shows `lua_fix` and
  `lua_fix_version`; the marker gets `lua_fix=1`.

**Hotfix 35 (sabyOS 1.6.0.34):** **UE4SS mods for LOCKDOWN Protocol.**
LOCKDOWN Protocol can load UE4SS mods under Proton. UE4SS is the Unreal
Engine script and C++ mod loader: it loads through a native `dwmapi.dll`
proxy next to the game executable (`LockdownProtocol/Binaries/Win64`) and
keeps its files in a `ue4ss` folder (`UE4SS.dll`, `UE4SS-settings.ini`,
built-in mods and `Mods/`). New helper
`/usr/local/bin/sabyos-lockdown-ue4ss` installs the UE4SS experimental build
`v3.0.1-1012-gc838a8ac` (MIT license; the zip is kept in the sabyOS
repository under `extras/ue4ss/`, because the ISO has no room for it) into
every LOCKDOWN Protocol folder in the Steam libraries and downloads it once
into `/var/lib/sabyos/lockdown-ue4ss/`. Proton loads a native `dwmapi.dll`
only when Wine is told to: the helper sets `"dwmapi"="native,builtin"` in
`[Software\Wine\DllOverrides]` in the game's Proton prefix
(`compatdata/2780980/pfx/user.reg`). Old files that differ are kept as
`*.sabyos-backup`. Installed systems run the helper at boot and after an
update through `sabyos-installed-fix` (`--auto`, in the background); it
skips folders with a `ue4ss.sabyos-off` file (from `undo`) or another
UE4SS build, and retries at the next boot when offline. Commands:
`sabyos-lockdown-ue4ss` (install), `sabyos-lockdown-ue4ss install ZIP`
(install another UE4SS zip, for example from Nexus),
`sabyos-lockdown-ue4ss status` (JSON) and `sabyos-lockdown-ue4ss undo`
(remove UE4SS, restore backups and remove the `dwmapi` setting). Put mods
in `Win64/ue4ss/Mods/` and LogicMods `.pak` files in
`LockdownProtocol/Content/Paks/LogicMods/`. Close LOCKDOWN Protocol before
you run the helper, then start it again. `sabyos-check-deps` checks the
helper.

**Hotfix 34 (sabyOS 1.6.0.33):** **LOCKDOWN Protocol starts again (Vulkan
renderer fix).** LOCKDOWN Protocol could stop with the Unreal dialog
`Result failed with error DXGI_ERROR_INVALID_CALL` at `D3D11Query.cpp:366`.
This error comes from the game's Direct3D 11 (DXVK) renderer. New helper
`/usr/local/bin/sabyos-lockdown-fix` writes the native Vulkan renderer
(`DefaultGraphicsRHI=DefaultGraphicsRHI_Vulkan`) into the game's saved
`Engine.ini` in every Steam/Proton profile it finds (all Steam libraries,
`~/.wine-proton` and the other sabyOS Wine profiles). The Vulkan renderer
uses Vulkan directly and does not use DXVK or vkd3d-proton, so the D3D11
query crash cannot happen. The old file is kept as
`Engine.ini.sabyos-backup`. Installed systems run the fix at boot through
`sabyos-installed-fix`, and after a sabyOS update. It sets Vulkan when the
renderer is not set, `Default` or DirectX 11, and keeps Vulkan or DirectX 12.
Commands: `sabyos-lockdown-fix` (apply Vulkan), `sabyos-lockdown-fix dx12`
(try DirectX 12 with vkd3d-proton), `sabyos-lockdown-fix dx11` (back to
DirectX 11), `sabyos-lockdown-fix undo` (restore the backup; the boot check
leaves that profile alone) and `sabyos-lockdown-fix status` (JSON, also
shows renderer flags in the game's Steam Launch Options). Close the game
before you apply it, and remove `-dx11` / `-d3d11` from the game's Steam
Launch Options if you added them. `sabyos-check-deps` checks the helper.

**Hotfix 33 (sabyOS 1.6.0.32):** **LXDE RAM, built-in fingerprint readers,
Unity transparency and FNF "fourth wall" game mods.** On 8 GB and less,
Low RAM mode now stops and runtime-masks `bluetooth.service` when the PC has
no Bluetooth adapter (before: VMs only, with a permanent mask), the LXPanel
taskbar is icons-only without tooltips (`IconsOnly=1`, `tooltips=0`), and
the Low RAM stamp is `lowram-1.6.0.32`. `sabyos-compositor` has
`acquire TOKEN` / `release TOKEN` lease commands: `sabyos-win-runner` holds
a lease while a transparent overlay app runs and `xcompmgr` stops when the
last lease ends (fewer RAM and CPU at idle). Overlay apps now always use
GE-Proton 11-19 with umu-launcher when installed, also when sabyWine or
Proton is the saved runner (this fixes Unity transparency under other
runners). `sabyos-fingerprint` also finds fingerprint readers that are not
on USB: SPI (ELAN7001/ELAN70A1 "fingerprint in touchpad" sensors, Goodix
GXFPxxxx, Synaptics SYNA8xxx), eSPI, HID (I2C) and ACPI devices. It matches
an ELAN SPI sensor with the ELAN touchpad HID product ID and the elanspi
table of libfprint 1.94.5 (touchpads 3057, 3087, 30c6, 3134, 3148, 30b2,
309f, 241f). New commands `sabyos-fingerprint detect` (JSON diagnostic:
SPI/HID/I2C/ACPI devices, touchpad model, libfprint support, hints) and
`sudo sabyos-fingerprint prepare` (bind `spidev`, restart fprintd); `status`
has a new `builtin_readers` list, and built-in entries are also in
`usb_readers` with an empty `id` for older Settings builds. Settings >
Fingerprint shows built-in readers and what to do next. Installed systems
with an ELAN SPI sensor run `prepare` at boot (at most every 10 minutes)
and after installing fingerprint support. For FNF Codename Engine mods such
as Myths of Yamaha, new `/usr/lib/sabyos/sabyos-meta-agent.exe` (Windows PE)
and `/usr/local/bin/sabyos-game-meta` (Python + libX11/GdkPixbuf) let the
mods' NDLL calls act on the LXDE desktop: the helper owns fake
`Shell_TrayWnd`, `Progman`, `SHELLDLL_DefView` and `SysListView32` windows
and a small invisible canary window and watches the Wine desktop wallpaper;
the bridge hides/maps the lxpanel windows and the PCManFM desktop window,
minimizes and restores the other normal windows, shows the requested
wallpaper on the X root window (scaled and cropped) and in PCManFM, and
restores everything when the game exits. The runner enables the bridge
automatically on LXDE for FNF/Codename Engine/Psych style names or folders
with freaky-windows / hideDesktopIcons / window NDLLs, with new `--meta` and
`--no-meta` flags (`SABYOS_META=1/0`). Fake notifications and in-game window
effects are not changed. `sabyos-check-deps` checks `sabyos-compositor`,
`sabyos-game-meta` and the agent exe.

**Hotfix 32 (sabyOS 1.6.0.31):** **.NET and DLL support for Wine, Plug and
Play only when the live desktop starts, and a RAM reducer for LXDE and
8 GB PCs.** New helper `/usr/local/bin/sabyos-wine-dotnet` and service
`sabyos-wine-dotnet.service` give every Wine install Wine Mono (the Wine
.NET runtime). The helper reads the Wine Mono version and SHA-256 that each
Wine build expects from `appwiz.cpl` (Wine 11.0: Mono 10.4.1, sabyWine and
Wine 12.0-rc2: Mono 11.3.0), downloads `wine-mono-<version>-x86.msi` from
`dl.winehq.org`, verifies the SHA-256 and keeps it in
`/var/lib/sabyos/wine-mono/`. It copies the MSI to `/home/*/.cache/wine/`
and `/etc/skel/.cache/wine/` and runs `wineboot -u` as the prefix owner
with `mshtml` hidden for existing prefixes (`.wine`, `.wine32`,
`.wine-proton`, `.wine-sabyos`, `.wine-sabyos32`, `.wine-sabywine`,
`.wine-sabywine32`) that have no Mono yet. The service runs at each boot on
installed systems and exits at once when everything is ready. The 85 MB
MSIs do not fit the ISO, so the live ISO does not download them at boot:
run `sudo sabyos-wine-dotnet fix` there when an app needs .NET.
`sabyos-win-runner` now lets Wine install Mono from the cached MSI for new
and existing prefixes (it hides only the Gecko prompt) and its error
dialogs point to the new helpers. **DLL support:** the ISO adds `cabextract`
and `xz-utils`, and installed systems install them in the background. New
command `sabyos-wine-dlls` runs the bundled `winetricks` quietly on Wine
prefixes (`list`, `install [VERBS...]`, `--all`, `--prefix PATH`) with
common verbs such as `vcrun2022`, `vb6run` and `d3dx9`. **Plug and Play**
`sabyos-pnp.service` and `sabyos-pnp-online.service` now have
`ConditionKernelCommandLine=boot=live`, so installed systems skip them.
New `/usr/local/bin/sabyos-pnp-wait` runs as `ExecStartPre` and waits for
the desktop session (LXDE or KDE Plasma), not early boot or the login
screen; the first success writes `/run/sabyos-pnp-desktop-seen` so the
second service returns at once. The start limit is 960 seconds. **RAM
reducer:** on 8 GB and less, `sabyos-lxde-desktop` now skips the PCManFM
desktop process (about 44 MB RSS) too and draws a solid background
(`SABYOS_LXDE_DESKTOP=1` forces icons), and the LXDE autostart no longer
starts `xcompmgr` (about 4 MB plus X pixmap memory; `sabyos-win-runner`
still starts it for transparent overlay apps and `sabyos-lxde-tune` stops
an old one). `sabyos-update-login.desktop` now runs only in KDE Plasma.
Low RAM mode (8 GB and less) stops and blocks the `sabyos-update-check`
timer and services at idle with per-boot drop-ins in `/run/systemd/system`
and a `daemon-reload` (a reboot clears them), and its stamp is
`lowram-1.6.0.31`. Installed systems with 8 GB RAM or less now use the
2 GB disk swap file by default (was 4 GB or less); Settings shows the new
8 GB text.

**Hotfix 31 (sabyOS 1.6.0.30):** **Steam games such as LOCKDOWN Protocol
run on AMD graphics.** Newer Steam Proton versions use DXVK 2.7/3.x and
vkd3d-proton, which need the Vulkan features of `VK_KHR_maintenance5` and
newer (RADV 25.0, Mesa 25.0). Debian 12 ships Mesa 22.3 (RADV 22.3.6),
which lacks them, so DXVK finds no Vulkan adapter and Unreal Engine games
stop with "A D3D11-compatible GPU (Feature Level 11.0, Shader Model 5.0)
is required to run the engine." New helper `/usr/local/bin/sabyos-gpu-fix`
and service `sabyos-gpu-fix.service` check the AMD `amdgpu` driver and the
Mesa Vulkan driver. When Mesa is older than 25.0 and Steam is installed,
they add the Debian 12 backports source and install `mesa-vulkan-drivers`
(64-bit and 32-bit) with the needed libdrm packages from
`bookworm-backports` (Mesa 25.0.7, RADV 25.0.7; about 23 MB download). The
service starts at boot and after the update, waits up to 90 seconds for the
Internet, retries at the next boot when offline, and writes
`/var/lib/sabyos/gpu-vulkan-ok` when the driver is new enough. Commands:
`sabyos-gpu-fix status` (JSON) and `sudo sabyos-gpu-fix`. If GRUB contains
`nomodeset`, the helper removes it and runs `update-grub`. The ISO still
ships Mesa 22.3; installed systems upgrade from the Internet. Close Steam
completely and start it again (or restart the computer) after the update.

**Hotfix 30 (sabyOS 1.6.0.29):** **Sharp square window corners, more Low
RAM trims and fingerprint hardware in Settings.** Plasma windows now have
square corners like Windows 10, not the rounded Breeze corners: the ISO
ships a patched `breezedecoration.so` (corner radius 0, built from the
Debian 12 `kwin-style-breeze` 5.27.5-2 package by
`tools/patch-breeze-corners.py`) and `breezerc` sets `RoundedCorners=false`.
Low RAM mode (8 GB and less) now stops and masks the `apt-daily`,
`apt-daily-upgrade`, `unattended-upgrades` and `motd-news` timers until the
next boot and sets `MALLOC_ARENA_MAX=2` in the Plasma session. The
Fingerprint page in sabyOS Settings and `sabyos-fingerprint status` now find
fingerprint hardware on the USB bus even when fprintd/libfprint has no
driver for it (for example a reader built into the touchpad) and show its
name and USB ID; adding a fingerprint still needs libfprint support. The
background fprintd install now retries at the next boot after a failure.
Log out and sign in again after the update to see the square corners.

**Hotfix 28 (sabyOS 1.6.0.27):** **Wi-Fi static IP fallback when DHCP times
out.** When the router does not give an IP address (`IP configuration could
not be reserved` / DHCP timeout), `sabyos-network-setup connect` now tries
to get an address without DHCP: it tests one address in each usual
home-router subnet (`192.168.1.x`, `192.168.0.x`, `10.0.0.x` and others),
uses ARP to find the router (no DHCP server is needed), picks a free
address near the router (from `.250` down) and saves a static IP address
(`/24`), gateway and DNS (router, `1.1.1.1`, `8.8.8.8`) in the Wi-Fi
profile. If that works, the profile stays static and auto-connects after a
reboot; a new Connect in Settings tries DHCP first, then the static IP
again. New command `sudo sabyos-network-setup static-ip "SSID" [ROUTER_IP]`
tries it directly (for example with the router address from a phone's
Wi-Fi details); it needs the saved Wi-Fi password. The Wi-Fi report has a
new "Static IP fallback (Hotfix 28)" section with every profile's IPv4
method, address and gateway. A router that does not answer ARP either
cannot be reached this way; sabyOS then keeps DHCP for the next try.

**Hotfix 24 (sabyOS 1.6.0.23):** Fixed the **Wi-Fi QR scanner camera**:
before, it started a new ffmpeg process for each frame, so the webcam
preview was dark and slow (about one frame per second; webcams send dark
first frames until auto exposure settles). The scanner now keeps the camera
open in one ffmpeg process and reads 800 x 600 color frames about 12 times
per second, so the preview is bright and in color and the QR code is found
faster; `sabyos-network-setup qr-frame` now also scans the live stream for a
few seconds. Fixed **"The Wi-Fi password is wrong or missing"** when
connecting with a correct QR code: `nmcli device wifi connect` reuses a
saved profile for the same SSID but does not put the password into a
profile without a stored password (for example from an old try, or from
Plasma while KDE Wallet was off), so it failed with "Secrets were
required". `sabyos-network-setup connect` now writes the password into the
saved profile (`wpa-psk`, `psk-flags=0`, `psk`) and starts it with
`nmcli connection up uuid ...`; if that fails it removes the damaged profile
and connects directly again, cleans up an empty profile left by a failed
try, removes an old profile for open networks and sets `hidden yes` for
hidden networks. The QR scanner also checks the administrator password with
`sudo -v` first and runs the helper with `sudo -n`, so the Wi-Fi password on
standard input does not mix with the administrator password.

**Hotfix 23 (sabyOS 1.6.0.22):** New **Wi-Fi QR code scanner**: sabyOS
Settings > Network & Wi-Fi > **Scan Wi-Fi QR code** (or the **Wi-Fi QR
Scanner** app, `sabyos-wifi-qr`) reads a Wi-Fi QR code with the webcam or
from a picture, shows the network name, security and password, and connects.
It reads WPA/WPA2/WPA3, WEP and open networks, hidden networks and escaped
or quoted passwords; terminal users can run `sabyos-network-setup qr TEXT`,
`qr-image FILE` or `qr-frame [DEVICE]`. New ISOs include `libzbar0`
(with `libv4l-0`/`libv4lconvert0`) and the scanner uses `ffmpeg`.
**KDE Wallet is off by default and only installs from sabyOS Store**:
`/etc/xdg/kwalletrc` sets `Enabled=false`, and `kwalletd5`, `kwallet-query`,
the D-Bus service and desktop files are moved aside (`*.sabyos-off` with
`dpkg-divert`), so Plasma no longer asks to create a `kdewallet` wallet and
Wi-Fi passwords stay with the NetworkManager connection. The Store
**System** tab has a **KDE Wallet** item that installs KWalletManager and
turns the wallet service on; removing it turns the wallet off again.
`sabyos-kwallet status|off|enable|remove` controls it, and
`sabyos-installed-fix` keeps updated systems off. **Random MAC address for
Wi-Fi:** Settings > Network & Wi-Fi > **Use a random MAC address for Wi-Fi**
(or `sudo sabyos-network-setup random-mac on|off`) writes
`/etc/NetworkManager/conf.d/90-sabyos-random-mac.conf`
(`wifi.scan-rand-mac-address=yes`, `wifi.cloned-mac-address=random`) and
reloads NetworkManager. **Hostname and sudo password fix:** the
`sabyos-hostname-hosts.service` oneshot had `RemainAfterExit=yes`, so after
the boot run the `.path` unit could not start it again; after a hostname
change `/etc/hosts` kept the old name, `sudo` printed
`unable to resolve host <name>`, and the sudo password switch in Settings
looked like it failed. The service runs on every hostname change again, the
helper always updates the `127.0.1.1` line, `sabyos-sudo-password` repairs
`/etc/hosts` first, `sabyos-installed-fix` reloads systemd and starts the
path unit, and Settings hides sudo warning lines and forgets the old sudo
answer after a change.

**Hotfix 19 (sabyOS 1.6.0.18):** Added Windows protection to the installer.
`Erase disk` and `Replace a partition` are now blocked before any disk is
changed when a disk has Windows on it: the installer shows a message and
tells the user to use `Manual partitioning` (or `Install alongside` when it
is shown), or disconnect the Windows disk. A new pre-install check (`sabyos-preflight`, before the `partition`
job) also stops before any disk change when the live system is not complete
(package database, apt checks, installer tools, kernel and initramfs modules,
Plymouth `details`/`text` themes, live image). `wget` is back in the ISO and
in `sabyos-check-deps`; `sabyos-check-deps` now also finds disk tools in
`/usr/sbin` and `/sbin` (no false "Missing items" on installed systems).
Installed systems install `wget` once in the background.
The kernel is updated to `6.12.95+deb12-amd64` from Debian 12 backports.

**Hotfix 18 (sabyOS 1.6.0.17):** Fixed the installer error `Command
update-initramfs finished with exit code 1` (the plymouth hook failed). The
installer cleanup step removed the base Plymouth themes `details` and `text`,
and the Debian initramfs hook always copies both of them. The installer now
keeps both base themes, so the initramfs step and theme changes on the
installed system finish without this error.

**Hotfix 17 (sabyOS 1.6.0.16):** Fixed the installer error `Package Manager
error ... returned error code 100` at the end of the installation, when the
installer removes the live-boot packages. The package database in the ISO
had lost the amd64 entries for 36 core libraries (for example `libc6`), so
`apt-get remove` failed with `Unmet dependencies`. The missing entries are
back, the package control files have the correct architecture names, and
`tools/rootfs-add-debs.py` now keeps entries for all architectures.

**Hotfix 16 (sabyOS 1.6.0.15):** Fixed the AMD graphics driver (`amdgpu`)
on the live ISO. Two kernel modules that `amdgpu` needs (`cec.ko` and
`rc-core.ko`, used by `drm_display_helper`) were missing from the image, so
`drm_display_helper` and `amdgpu` failed to load with `Unknown symbol
drm_dp_...` messages and SDDM did not show the login screen on AMD
Picasso/Raven laptops. Both modules are back in the root file system and the
initramfs, and the module dependencies are rebuilt.

**Hotfix 15 (sabyOS 1.6.0.14):** Live boot now shows the full boot log on
screen again. All live GRUB and BIOS entries no longer pass `quiet`, and they
pass `loglevel=7` and `systemd.show_status=1`. Kernel messages and the systemd
service start lines stay visible, so you can see where the boot stops on
hardware where the login screen still does not appear. Plymouth stays off
(`nosplash plymouth.enable=0`).

**Hotfix 14 (sabyOS 1.6.0.13):** Better support for Mate Engine X and other
Unity desktop pets with a transparent window under Wine/Proton. Overlay
Unity apps start with `-job-worker-count 2` (idle Unity job workers spin
under Wine and make the app lag), the click-through area is updated every
200 ms instead of every 100 ms, and overlay apps are no longer limited to 4
CPUs. `sabyos-compositor` turns KWin compositing on and sets "Allow
applications to block compositing" to off on KDE Plasma (on LXDE it still
starts xcompmgr). sabyOS shows a message when GE-Proton is not installed or
when it runs without hardware Vulkan (Safe graphics mode), and
`SABYOS_OVERLAY_MODE=shape` selects the XShape mode when the alpha mode
crashes.

**Hotfix 13 (sabyOS 1.6.0.12):** Fixed the boot hang where the boot log
stopped at `Starting plymouth-quit-wait.service` and `Starting
plymouth-quit.service`. Removing `splash` was not enough: Debian starts
Plymouth unless the kernel command line has `nosplash` or
`plymouth.enable=0`. All live boot entries in GRUB and BIOS now pass
`nosplash plymouth.enable=0`, so Plymouth does not start and SDDM starts
directly. This fixes the black screen with a blinking cursor on AMD
Picasso/Raven laptops.

**Hotfix 12 (sabyOS 1.6.0.11):** Fixed the GRUB boot menu theme error
(`theme.txt: property value invalid; enclose literal values in quotes`) and
the black terminal box that covered the boot menu; the theme now uses a
full-screen terminal. The live boot entries no longer start the Plymouth
splash, so SDDM starts directly; this fixes the black screen with a blinking
text cursor on AMD Picasso/Raven laptops when booting without Safe graphics.

**Hotfix 11 (sabyOS 1.6.0.10):** Added the original Microsoft **3D Pinball for
Windows - Space Cadet** from Windows 98/XP. The exact Windows XP SP3 game
files are in `/usr/share/sabyos/games/pinball` and open from the Start menu
or Desktop as **3D Pinball for Windows - Space Cadet**. The `sabyos-pinball`
launcher is a shell script with no Python; it copies the game to the user's
folder and runs `PINBALL.EXE` with 32-bit Wine. Wine 11's trimmed 32-bit
runtime now keeps `winex11.drv`, `cryptbase.dll`, `newdev.dll`,
`apisetschema.dll` and `winepath.exe`, so 32-bit GUI Windows programs start
in the standard 32-bit profile.

**Hotfix 10 (sabyOS 1.6.0.9):** Fixed the live KDE Plasma theme bug where the
default blue Breeze panel and wallpaper appeared. The live user now starts
from a complete `/etc/skel`, and `sabyos-theme` copies missing skeleton and
LXDE files into existing homes, so the sabyOS panel, wallpaper, icons and
Desktop icons show at login. Wi-Fi now works: the ISO includes
`wpa_supplicant`, `iw`, `rfkill`, `libnl` and the missing Wi-Fi firmware.
**sabyOS Settings > Network & Wi-Fi** turns Wi-Fi on or off, scans networks,
connects with a password, shows Ethernet and IPv4 status and installs missing
Wi-Fi support. AMD Picasso/Raven laptops get a graphics boot fix
(`amd_iommu=off`, early `amdgpu` in the initramfs, the modesetting Xorg driver
and a software-rendered SDDM login screen); the Safe graphics entry still
works.

**Hotfix 9 (sabyOS 1.6.0.8):** New richer startup and shutdown sounds are
rendered with sampled piano, harp, celesta, glockenspiel, strings, choir,
horn and flute through FluidSynth and the free FluidR3_GM SoundFont. Startup
is 8.2 s and shutdown is 7.0 s; the shutdown sound is also used for logoff
and KDE logout. No Microsoft audio is used.

**Hotfix 8 (sabyOS 1.6.0.7):** LXDE now follows the active Saby Green and
Dex Pink themes fully: the panel tint, menu and GTK apps, icons, wallpaper
and live theme switch all update. New original startup and shutdown sounds
in the style of the Windows Longhorn beta sounds replace the old startup and
shutdown sounds; the shutdown sound is also used for KDE logoff. All sounds
are synthesized by `tools/make-sounds.py`.

**Hotfix 7 (sabyOS 1.6.0.6):** `/etc/hosts` now follows the computer name.
A new `sabyos-hostname-hosts` helper runs at boot and when `/etc/hostname`
changes, so `sudo` no longer prints "unable to resolve host" after a hostname
change; `sabyos-lowram.service` is enabled on installed systems. The Dex Pink
animated wallpaper is re-encoded from the supplied 2560x1440 GIF: 1920x1080,
all 300 frames at 30 fps, 256 colors, 10 s loop (54 MB), with clean colors
and no heavy dither noise. More of the UI follows the theme now: GTK
checkbox/radio/scrollbar/entry images, the KDE boot splash, the Plasma
look-and-feel defaults and the Firefox welcome/home page.

**No web app and no browser wrapper.** sabyOS is a native Linux system. Every
part of the desktop, the apps, the Store, the installer and the updater are
normal Linux programs. Nothing runs in a web page.

---

## What it looks like

![sabyOS 1.3.11 live desktop](screenshots/desktop.webp)

![sabyOS classic green wallpaper](artwork/wallpaper.jpg)

![Windows 11 style Task Manager](screenshots/task-manager.png)

## New in 1.6.0

- **Recovery boot menu and Storage Space app.** The GRUB and ISOLINUX menus
  have new **Recovery** entries (normal and safe graphics) that start sabyOS
  with `sabyos.recovery=1`, auto-login on LXDE and open **sabyOS Recovery -
  Storage space**. Installed systems get a **sabyOS Recovery** GRUB entry
  (`/etc/grub.d/41_sabyos_recovery`, added by `sabyos-installed-fix`).
- **Expand or retract storage space.** The new `sabyos-storage` app (also in
  the Start menu as **sabyOS Storage Space**) grows an ext2/ext3/ext4
  partition and its filesystem into free space after it (online for mounted
  ext4), or shrinks the filesystem and partition to free space. Shrinking
  needs an unmounted partition, so use sabyOS Recovery from the live USB to
  shrink the system partition. It refuses to change the live USB system.
- **Super Smash Flash 2 moved to the sabyOS Community repo.** The Windows AIR
  and Linux game downloads are now GitHub Release assets
  (`sabyos-community` release `ssf2-1.4.0.1`) with SHA-256 checks. Store's
  **Community** tab lists both; the built-in Games entries are removed. The
  Store helper now installs community `ssf2` and `ssf2-linux` entries.
- **Smaller ISO.** Removed unneeded files from the image: the AppStream icon
  cache (`/var/lib/swcatalog/icons`), the unused Breeze_Snow icon theme,
  cached package lists, logs and temporary files. Firmware, kernel modules,
  Wine and Firefox are kept. The ISO stays under 1,000,000,000 bytes.
- **Version text and update feeds updated to 1.6.0.** sabyWine labels say
  1.6.0; `sabyos-wine-compat_1.5.0_all.deb` is unchanged.
- **Boot fix (same-day ISO update).** The first 1.6.0 ISO showed a black
  screen with only a cursor after the boot menu. The image folders were
  packed with mode 700 and no setuid bits, so the `sddm` user and the live
  user could not start the login screen or a shell. `build-iso.sh` now runs
  `tools/fix-permissions.sh` before packing; **download the ISO again**. The
  same update fixes the SDDM desktop preselection (the state file now uses
  the full session path `/usr/share/xsessions/...`), the Storage Space disk
  list on Debian 12 (`lsblk` has no `PARTN` column there; `sfdisk` has no
  `lastlba` field, so the app now reads the disk size from sysfs to find the
  free space for **Expand**), and the KDE Plasma login on 8 GB or less RAM: `sabyos-lowram` wrote its config files
  as root, so Plasma showed "kded5rc is not writable" at login. It now gives
  those files back to the home folder owner.
- **Store details page and desktop switch fix (hotfix 2, update 1.6.0.1).**
  Click an app in sabyOS Store, or its **Details** button, to open a details
  page with a longer description and screenshots when the app has them
  (Debian 12 packages use the full Debian description and
  screenshots.debian.net, Flathub apps use Flathub, and community apps can
  list `screenshots` image URLs in their index entry). Installed apps get an
  **Open** button and an **Uninstall** button in the details page. The
  **Installed** tab now also lists installed Debian packages, extensions and
  community apps, and **Search** finds every curated app. The SDDM lock
  screen desktop menu now works on SDDM 0.19 (Debian 12): the theme used
  `sessionModel.count`, which SDDM 0.19 does not have, so the menu did not
  open and LXDE could not be chosen. **Download the ISO again** for the live
  USB. Installed systems get the same files from the update feed (version
  1.6.0.1).
- **Desktop themes: green icons and Dex Pink (hotfix 3, update 1.6.0.2).**
  **SabyOS Settings** has a new **Desktop theme** card with **Saby Green** and
  **Dex Pink**. **Saby Green** (default) now recolors the Papirus icons to
  green and dark green (`SabyGreen` icon theme, dark green folders and a green
  GTK theme). **Dex Pink** is a DexPatch style pink theme: pink icons
  (`DexPink`), pink GTK, Openbox and LXDE panel colors, pink KDE Plasma color
  scheme (`DexPink.colors`) and desktop style (`dex-pink`), the Dex Pink
  wallpaper made from the supplied MEGA image (Plasma, lock screen and LXDE),
  the pink SDDM login screen, the `dex-pink` Plymouth boot splash (initramfs
  is rebuilt on installed systems), pink neofetch art and pink sabyOS apps
  (Settings, Store, Update, Task Manager, Screensaver, Storage, error dialog
  and desktop version badge). Both themes work on KDE Plasma and LXDE, apply
  to the login screen, boot splash and every user home folder, and are
  re-applied at boot by `sabyos-installed-fix` / `sabyos-theme ensure`.
  `/etc/sabyos-release` and the update feeds are 1.6.0.2. **Download the ISO
  again** for the live USB.
- **Task Manager is now a C++ (Qt5) program.** `sabyos-taskmanager` no
  longer uses Python or psutil: it reads `/proc` directly, keeps the same
  pages (Processes, Performance, App history, Startup apps, Users, Details,
  Services) and follows the active Saby Green / Dex Pink theme. Source:
  `src/taskmanager/` (build with `src/taskmanager/build.sh`). The other
  Python apps are not converted yet.
- **Force fullscreen for apps that cannot resize (hotfix 4, update 1.6.0.3).**
  New command `sabyos-force-fullscreen` saves a window rule for **KDE Plasma**
  (`~/.config/kwinrulesrc`, Fullscreen = Force) and **LXDE/Openbox**
  (`~/.config/openbox/lxde-rc.xml`, fullscreen = yes), and makes matching open
  windows fullscreen at once. Commands: `list`, `add` (no text = active
  window), `add-pre <text>`, `remove`, `apply`, `clear`. The **Windows version
  of Super Smash Flash 2** gets a rule for `SSF2` and `Super Smash Flash 2`
  from its launcher automatically; `sabyos-windows-app --fullscreen` does the
  same for any Windows program. `/etc/sabyos-release` and the update feeds are
  1.6.0.3.
- **Plug and Play screen and C++ driver helper (hotfix 4).** `sabyos-pnp` is
  now a C++/Qt5 program (`src/pnp/`). On live boot, `sabyos-pnp-session` opens
  the **Plug and Play** screen: it shows the computer specs and detected
  hardware, lists needed Linux driver/firmware packages with their status and
  has an **Install missing drivers (online)** button. Hardware is matched by
  PCI vendor and class (plus virtual machine DMI strings), so there is no
  laptop or PC model list. The screen is also in the menu as **Plug and Play
  Drivers**. Windows `.sys` / `.inf` drivers cannot load in the Linux kernel;
  the same hardware gets the Linux driver instead.

## New in 1.5.1 (hotfix)

- **Fix failed "Validate overrides" GitHub check.** The workflow now checks the
  real `overlay/` folder, JSON files, script syntax and update feed hashes. It
  also packs `overlay/` instead of the missing `overrides/` folder.
- **Fix missing `lxqt-sudo` error.** The Software Sources launcher now uses
  `pkexec software-properties-qt`. `sabyos-check-deps` reports no missing items.
- **Remove stray `__pycache__` `.pyc` files** from the overlay and ISO.
- **Fix the SDDM login theme error.** `Main.qml` set `Component.onCompleted`
  twice, so SDDM showed "Property value set multiple times" instead of the
  login screen. Both handlers are now one.
- **Remove stale broken symlinks** from the ISO root filesystem (icon theme,
  font CMap, ghostscript, AppStream metadata and old man page links).
- **sabyWine docs and labels updated to 1.5.1.** The 1.5.0 package
  `sabyos-wine-compat_1.5.0_all.deb` is unchanged.

## New in 1.5.0

- **Discover / PackageKit error fixed.** `packagekit.service` is no longer
  masked. Stock Debian PackageKit hooks are back. Old mask symlinks are removed
  at boot by `sabyos-installed-fix`.
- **Startup, login and shutdown sounds updated.** New original 4-note D-major
  bell, piano and choir motif (fake Longhorn style) in
  `usr/share/sounds/sabyos-longhorn/`.
- **More app stores.** GNOME Software with Flatpak, Synaptic, Apper and
  PackageKit tools are in the ISO. sabyOS Store has sidebar buttons for them.
- **sabyOS Store 1.5:**
  - **Extensions tab** installs any live-installer component later: Plasma,
    LXDE, Wine 11, Wine 12, LibreOffice, Steam and gaming tools, developer
    tools, VLC, Winetricks, sudo password setting and the Wine version installer.
  - **Community tab** reads the new
    [sabyOS Community repo](https://github.com/sg829569/sabyos-community) with
    index, schema, submit guide, validator and CI checks.
  - **Wine version installer** selects, downloads, verifies and switches
    sabyWine 1.5.0, Wine 12.0-rc2, 11.23, 11.0 or 10.0.
  - **Windows Compatibility Layer:** sabyWine (our modified Wine based on
    Wine 11.0 with sabyOS tuning, Microsoft DirectX-Headers v1.621.0 and DXC),
    .NET support with Wine Mono, GE-Proton11-20 and Proton (UMU-Proton 11.0-2e)
    started with the bundled umu-launcher 1.4.4, and experimental LiberNT NT
    mode in QEMU. sabyWine
    runs inside the combined layer and as its own layer (~/.wine-sabywine).
    Commands: `sabyos-win-layer` and `sabyos-windows-app --sabywine|--proton|--engine`.
- **Windows EXE support hotfixes.** PE header detection picks 32-bit or 64-bit
  Wine profiles, Windows 10 mode for all profiles, no Mono/Gecko prompt block.
- **VMware display fixed.** open-vm-tools, vmwgfx and vmware-user are checked
  at boot; `sabyos-vmware-display` starts auto-fit and clipboard at login in
  Plasma and LXDE. SDDM theme uses the real screen size.
- **Super Smash Flash 2 test:** the Windows AIR build opened the game window
  under Wine 11 in a headless Xvfb test; the Linux build opened Flash Player
  27 after `trust-ssf2.sh`. The game is not shipped in the ISO.
- **Super Smash Flash 2 in the Store.** Games tab entries install the Windows
  AIR build (Wine) or the Linux build (no Wine) from the official downloads.
- **Standalone sabyOS Settings app**, pinned to the Plasma taskbar and LXDE
  panel.
- **Shift + mouse wheel** sideways scrolling in sabyOS Qt apps.
- **Green S + green Tux neofetch logo** (custom ASCII art, default for the
  `neofetch` command).
- **Firefox Private Window shortcut** in the Start menu, taskbar and LXDE panel.
- **SDDM desktop selection fixed** for KDE Plasma and LXDE.
- **Community repo folder format** with template, build_index and upload guide.
- **Not done:** the Python/PyQt5 desktop apps were not rewritten in C++/Rust.

## New in 1.4.0

- **KDE Plasma or LXDE at live boot and install.** The GRUB and BIOS boot
  menus now have **Live - KDE Plasma** and **Live - LXDE Low-end gaming**
  entries. The SDDM lock screen preselects the desktop from the boot entry;
  you can still click the desktop name to switch. The installer **Apps and
  features** page has two desktop check boxes: **KDE Plasma desktop
  (5.27, default)** and **LXDE desktop (Low-end gaming: 8 GB, 4 GB or less
  RAM)**. Both are ticked by default. Tick one to install only that desktop;
  the installer removes the other desktop packages. If neither is ticked,
  both stay installed. LXDE includes `lxde-core`, lxpanel, Openbox, PCManFM,
  LXTerminal, LXRandR and logout, plus `slock` for **Super+L** screen lock.
- **LXDE install from sabyOS Store.** The Store has a one-click **LXDE
  (Low-end gaming desktop)** item. The LXDE session entry now uses
  `TryExec=/usr/bin/startlxde`, so SDDM hides LXDE when its files are not
  installed (for example on an older updated system).
- **Wine 12 (unstable) with combined 32-bit and 64-bit support.** Tick
  **Wine 12 (unstable, needs Internet)** in the installer or install **Wine
  12 (unstable, 32/64-bit)** from the Store. It downloads the pinned Wine
  12.0-rc2 development build (amd64-wow64, about 100 MB; about 650 MB on
  disk) to `/opt/wine-devel` and selects it. Wine 12 runs 32-bit and 64-bit
  programs in the shared 64-bit `~/.wine` profile with its `syswow64`
  folder. Wine 11 stays installed as a fallback; its 32-bit launcher uses a
  separate `~/.wine32` profile. Switch with `sudo sabyos-wine-version use
  stable` or `use 12`. Wine 12 needs Internet and an installed sabyOS disk;
  it is refused on the live USB so it does not fill the RAM overlay.
- **Run 32-bit Windows App.** New launcher in the applications menu and new
  `wine32` command; the Run Windows App dialog also has a 32-bit mode. The
  Compatibility Layer now includes 32-bit DXVK DLLs and copies them to
  `syswow64`, so 32-bit and 64-bit Direct3D apps both get DXVK when Vulkan
  works.
- **Winetricks and PlayOnLinux in sabyOS Store fixed.** The Store has new
  one-click cards for **Winetricks** and **PlayOnLinux**. A small local
  `sabyos-wine-compat` package provides the `wine`, `wine32` and `wine64`
  names, so apt no longer pulls Debian Wine 8 and an i386 stack. The Store
  helper enables contrib sources, installs PlayOnLinux without unneeded
  Wine recommends, fetches the current Winetricks script, and fixes the
  computer name in `/etc/hosts` before apt runs so sudo does not warn
  "unable to resolve host".
- **LXDE low-end tuning for 4 GB VMs (Bongo Cat crash fix).** On LXDE with
  5 GB RAM or less (or the Low RAM boot entry), the desktop skips the
  PCManFM desktop process and uses a solid green root background, turns off
  Openbox iconify animation, panel background image, PCManFM thumbnails and
  screen blanking, and uses swappiness 30 with the active disk swap file.
  Set `SABYOS_LXDE_DESKTOP=1` to force desktop icons. Existing LXDE configs
  are repaired at boot.
- **Desktop version badge in both desktops.** **sabyOS Settings > Desktop
  version** has "Show the sabyOS version on the desktop (KDE Plasma and
  LXDE)". It shows `sabyOS 1.4.0` and `Green Bloom - Debian 12` at the
  bottom right of the desktop, behind windows and without taking clicks.
  The setting is per user and off by default.
- **Update checks at sign-in and boot, with Windows 11 style
  notifications.** **sabyOS Settings > Updates and notifications** has
  "Search for updates when I sign in" and "Search for updates when the
  computer starts (boot)", both on by default. When an update is found, a
  dark green toast appears at the top right with the new version, your
  version and channel, **Later** and **Open sabyOS Update**. It works in
  KDE Plasma and LXDE without a notification daemon and shows once per
  version for each user. The live USB does not check for updates.
- **Updated Firefox welcome page and hostname fix.** The welcome page
  describes 1.4.0: desktop choice, Wine 12, the Store, Settings, update
  checks and 4 GB tips. The installed-system repair fixes `/etc/hosts`
  first and runs each repair step safely.
- **Firefox single-process lock fixed for existing profiles.** `sabyos.cfg`
  now uses `lockPref` for `fission.autostart=false`,
  `dom.ipc.processCount=1`, `dom.ipc.processCount.webIsolated=1` and the
  related process prefs. A locked `distribution/policies.json` applies the
  same values. Old `prefs.js` and `user.js` values can no longer override
  them, so Firefox no longer starts large extra content processes.
- **`/usr/bin/x-www-browser` fixed.** Firefox Developer Edition is registered
  for `x-www-browser` and `gnome-www-browser` with `update-alternatives`, both
  in the ISO and by `sabyos-installed-fix` on existing systems. Links from
  LXDE, GTK apps and Wine open Firefox. `sabyos-check-deps` checks this now.
- **Disk swap default for 4 GB PCs.** Installed systems with 4 GB RAM or less
  now get a 2 GB `/swapfile` on disk by default. It is created at boot, uses
  disk space and no RAM until needed, and gives games a safety buffer before
  the OOM killer. Larger PCs keep no swap. A choice saved in sabyOS Settings
  is marked `user` and is never changed.
- **Live USB RAM use lower.** Live boot locks Firefox disk cache off
  (`browser.cache.disk.enable=false`) and cleans apt and PackageKit caches.
  `sabyos-pnp` and sabyOS Store clean apt archives and lists after every live
  install. Temporary drivers and apps no longer fill the RAM overlay silently.
- **DXVK fallback for VMware and software Vulkan.** The Compatibility Layer
  checks Vulkan on every run and rejects software-only renderers (llvmpipe,
  lavapipe, SwiftShader). If no real Vulkan device is usable, it skips DXVK
  and uses WineD3D graphics instead.
- **Dual-boot NTFS safety.** `sabyos-find-windows` no longer uses `force` for
  read/write mounts and never mounts the kernel `ntfs3` driver read/write. A
  hibernated, Fast Startup or dirty Windows volume stays read-only.
  `GRUB_DISABLE_OS_PROBER=false` is enforced in `/etc/default/grub` and
  `/etc/default/grub.d/sabyos-os-prober.cfg`.
- **Includes all 1.3.11 changes:** Task Manager memory display, basic 32-bit
  Wine 11 runtime, and the LXDE desktop.

### Notes for existing systems
- sabyOS Update delivers the changed overlay files, including the new
  scripts, update check unit and login entry, desktop version badge, welcome
  page, 32-bit DXVK DLLs and the `sabyos-wine-compat` provider package. LXDE
  desktop packages and Wine 12 are not in the small update feed: install
  LXDE from sabyOS Store or use the 1.4.0 ISO. Wine 12 always needs Internet.

## New in 1.3.11

- **Task Manager memory display fixed.** The big memory percentage now
  matches the **In use** value: in use divided by total usable RAM. **Free**
  shows total usable RAM minus memory in use, so 4 GB installed RAM shows
  about 3.8 GB usable and about 3.1 GB free when 764 MB is in use. The Memory
  page also shows **Cached (reusable)** memory and **Available for new
  apps** on separate lines. The earlier display showed 27% with 764.5 MB in
  use and 2.8 GB available because it mixed two different Linux memory
  numbers. It now shows 20%, 764.5 MB in use and 3.1 GB free. The footer now
  shows the real sabyOS version.
- **Wine error 53 fixed (basic 32-bit Windows support).** sabyOS now has a
  small 32-bit Wine 11 runtime for 32-bit installers and common apps: core
  Windows system files, command tools, the MSI installer, MSVC runtimes,
  MSXML, common controls v6, VBScript/JScript and `mscoree`, with the small
  32-bit X11, font and udev libraries. Apps that need .NET, extra DLLs or
  32-bit Direct3D graphics may still fail. The error dialog for error 53 now
  explains that a needed file is missing, shows the first useful line from
  the Wine log, and says when a system has only 64-bit Wine. Extra arguments
  after an `.exe`, `.msi`, `.bat` or `.cmd` file are now passed to the app.
- **Very light LXDE desktop at the lock screen.** The lock screen now has a
  clickable desktop name. Click it and choose **LXDE (Very Light)** or **KDE
  Plasma (X11)**, then sign in. LXDE includes lxpanel, Openbox, the PCManFM
  file manager, LXTerminal, LXRandR and logout. It uses the sabyOS green
  wallpaper, Ubuntu font and a dark green panel. KDE Plasma stays the
  default. LXDE is a good choice for old PCs and 4 GB RAM.
- **Notes for existing 1.3.10 systems.** sabyOS Update delivers the changed
  overlay files (Task Manager, Wine runner, lock screen theme and LXDE
  session entry). The new 32-bit Wine runtime files and LXDE desktop packages
  are part of the 1.3.11 ISO, not the small update feed; use the new ISO for
  the full LXDE desktop and 32-bit Wine support.
- **Includes all 1.3.10 changes:** Windows 11 style staged updater, lighter
  4 GB mode, Windows app fixes, clean apt and sudo output.

## New in 1.3.10

- **Windows 11 style updater.** **sabyOS Update** now works in two steps.
  **Download update** downloads and checks the changed update files into
  `/var/lib/sabyos-updates/staged` while you keep using the desktop. The
  button then changes to **Restart and install**. At the next start, a small
  updater service runs before the login screen and before the low-RAM setup,
  shows the sabyOS Update screen, applies the downloaded files with a
  rollback snapshot and restarts into the new version. If the check fails,
  the old files and staged download are kept safe and the desktop still
  starts. Updates from 1.3.8 or 1.3.9 use the old direct install once, then
  later updates use the staged flow. Terminal: `sabyos-update --stage`,
  `sabyos-update --restart`, `sabyos-update --apply-staged`.
- **More 4 GB RAM savings.** On machines under 5 GB, low RAM mode now also
  stops and masks ModemManager, Avahi, cups-browsed and
  NetworkManager-wait-online, and turns off the KDE time zone watcher. The
  kernel uses a higher `vm.vfs_cache_pressure` (150) to free file cache
  sooner. Firefox uses one process, turns off animations, and has smaller
  undo and disk caches. The 1.3.9 low-RAM changes (compositor off, effects
  off, fewer services and no swap in RAM) stay active.
- **More Windows app fixes.** The compatibility runner keeps your existing
  `WINEDLLOVERRIDES` values when it adds the DXVK overrides. If `winepath`
  fails, the runner builds a `Z:\...` path itself, so files with spaces still
  open. Profile setup has a longer 180 second timeout. DXVK is still copied
  only when Vulkan works, and failed apps still write the exit code and log
  path.
- **Cleaner apt and sudo output.** The stock apt hook no longer calls the
  masked PackageKit service, so `apt update` does not print the masked unit
  error. Installed-system repair adds the current hostname to `/etc/hosts`,
  so `sudo` does not print "unable to resolve host".
- **Includes all 1.3.9 changes:** lighter Plasma with effects off on 4 GB,
  the **Swap memory** setting (No swap or 2 GB disk swap file), new original
  Longhorn-style sounds, the fixed Update refresh button, boot splash then
  sabyOS lock screen, bundled DXVK 3.2.1, lower Firefox RAM use, the Crazy
  Error app and readable theme folder permissions.

## New in 1.3.9

- **Lighter desktop on 4 GB RAM.** Low RAM mode now turns off the KWin
  compositor on machines with 5 GB of RAM or less (including 4 GB). Blur,
  translucency, fade, maximize, overview, window view and other heavy effects
  are off. The global-menu bridge, accessibility helper, backup daemon,
  Klipper clipboard history, phone integration and, in a VM, the power daemon
  and Bluetooth do not start. Baloo user services are masked and the kded
  Baloo, Bluetooth, printer and proxy modules do not autoload. On machines
  under 5 GB, the daily update check, apt timers, PackageKit,
  unattended-upgrades and motd-news also stop; sabyOS Update still checks
  when opened. The Plasma desktop and Windows 11 style look stay the same.
- **No swap in RAM.** zram swap is blocked by default, so the 4 GB stays free
  for the desktop, games and apps. The new **Swap memory** card in **sabyOS
  Settings** offers **No swap** (default: no zram and no disk swap) or
  **Swap file on disk** (a 2 GB `/swapfile` on the installed disk, storage
  only). The setting is saved in `/etc/sabyos/swap.conf` and applied at boot;
  disk swap is not used on the live USB. Terminal commands: `sabyos-swap
  status`, `sudo sabyos-swap set none`, `sudo sabyos-swap set file`.
- **New original Longhorn-style sounds.** The startup, logon, logoff,
  notification, positive, warning and error sounds are new original
  synthesized sounds with slow choir/string pads, warm electric piano,
  glassy bells, a wider stereo echo and longer soft tails. Their lengths and
  softer peaks are closer to the Longhorn-style reference set. They are made
  by `tools/make-sounds.py`; no Microsoft or third-party audio files are
  included. The standard KDE login, logout, notification, warning, error,
  question and positive sounds also use them. Preview with
  `sabyos-play-sound startup` (or `logon`, `logoff`, `notify`, `positive`,
  `warning`, `error`).
- **Cleaner Windows apps and graphics layer.** Fixed the bug that forced
  native DirectX DLLs when DXVK was not installed. sabyOS now bundles the
  open-source DXVK 3.2.1 layer (zlib license) for 64-bit Direct3D 8/9/10/11
  apps. In the **sabyOS Compatibility Layer**, the DLLs are copied to the
  separate `~/.wine-sabyos` profile only when Vulkan works; otherwise Wine
  built-in graphics are kept. Profile setup hides the Mono/Gecko installer
  prompts only while the profile is made. `.exe`, `.msi`, `.bat` and `.cmd`
  files opened from a file manager get a correct Windows path and keep the
  app exit code. Failed apps show the exit code and the log path
  `~/.local/state/sabyos/wine.log`.
- **Update app refresh button fixed.** **Check for updates** now runs in the
  background with QProcess. It shows **Checking for updates...** at once, no
  longer freezes the window, unlocks again when done or after a 45 second
  timeout, and recovers from network or server errors so you can try again.
- **Boot screen, then lock screen.** SDDM now waits for Plymouth to finish,
  so the boot splash shows first and then the sabyOS lock screen. The
  installed-system repair restores the SDDM display-manager link, the sabyOS
  Plymouth theme and readable theme folder permissions. The live USB still
  has no autologin.
- **Lower Firefox RAM use.** Firefox uses one content process, Fission is
  off, the back-forward page cache is off, the memory cache is 16 MB, the
  media cache is smaller and inactive tabs unload sooner when memory is low.
- **Clean apt and sudo messages.** apt no longer calls PackageKit after
  `apt update`, so the masked-service error is gone while PackageKit stays
  masked. The installed-system repair adds the current computer name to
  `/etc/hosts` (`127.0.1.1 <hostname>`) when it is missing, so `sudo` does not
  print "unable to resolve host".
- **Crazy Error windows.** The joke error windows are now normal non-modal
  desktop windows with a title bar and close button. A small Stop pill, Esc
  or the tray icon stops all of them. The tune is still an original 170 BPM
  chiptune.

## New in 1.3.8

- **Lower RAM use on 4 GB systems.** Firefox uses a memory saver setup:
  inactive tabs can unload when memory is low, content processes are limited
  to 2 and the memory cache is smaller. KDE and Qt programs use fewer memory
  arenas (`MALLOC_ARENA_MAX=2`). The idle screensaver helper no longer keeps
  PyQt5 loaded; it uses a light Python process and starts the screensaver
  only when needed.
- **Low RAM tuning for 4 GB VMs.** Low RAM mode stops the Klipper clipboard
  history and, in a virtual machine, the power daemon. zram swap tuning uses
  swappiness 150, page-cluster 0, fewer cache clusters and lower emergency
  free memory. These changes reduce idle memory use with Firefox open.
- **New original Longhorn-style sounds.** The startup, logon, logoff,
  notification, positive, warning and error sounds are new original
  synthesized sounds with soft choir pads, glassy bells, a warm stereo echo
  and longer tails. Preview them with `sabyos-play-sound startup` (or
  `logon`, `logoff`, `notify`, `positive`, `warning`, `error`). No Microsoft
  sound files are included. All sounds are made by `tools/make-sounds.py`.
- **Crazy Error app.** New joke app in the Start menu. Click **Start Crazy
  Error** to fill the screen with fake sabyOS error windows in time with an
  original fast chiptune tune. Press **Esc** or **Stop** to end it. Every
  window is fake and no files are changed. The tune is an original waveform,
  not the linked third-party song.

## New in 1.3.7

- **Delete old versions and free storage.** The sabyOS Update app now has a
  **Delete old versions** button. It shows how much space the saved old
  versions use. After you confirm, it deletes all saved rollback snapshots
  and frees that space. Your installed sabyOS, apps and personal files are
  not removed. You cannot roll back after this.
- **Terminal command.** Run `sudo sabyos-update --delete-backups` to delete
  saved old versions. Run `sabyos-update --history` to see the saved versions
  and their size.

## New in 1.3.6

- **Portal: First Slice and old Steam games fixed.** The Steam installer
  now installs the missing 32-bit game libraries: 32-bit Mesa OpenGL
  (`libglx-mesa0:i386`), EGL/GBM, Vulkan, SDL2, OpenAL, PulseAudio/ALSA,
  X11 and `libtcmalloc-minimal4:i386`. Portal: First Slice and other old
  32-bit Linux games can now start with Steam.
- **GameMode and MangoHud included.** GameMode switches the CPU governor to
  performance, raises game priority, raises the AMD GPU power level and
  stops the screensaver while a game runs. Add `gamemoderun %command%` in
  Steam Launch Options. For Portal: First Slice, if the game closes at
  launch, use:
  `LD_PRELOAD=/usr/lib/i386-linux-gnu/libtcmalloc_minimal.so.4 gamemoderun %command%`.
- **Game tuning at boot.** KWin allows screen tearing for lower input delay
  in full-screen games. The kernel uses a larger `vm.max_map_count` for
  Source and Proton games and enables user namespaces for the Steam Linux
  Runtime. Existing systems run a one-time self-repair after the update and
  reboot, or you can run **Steam and Proton Setup** at any time.

## New in 1.3.5

- **Steam starts without a missing package prompt.** The Steam installer now
  installs every package that Steam asks for, including
  `xdg-desktop-portal-kde`, `xdg-desktop-portal`, `bubblewrap` and the 64-bit
  and 32-bit graphics libraries. This also removes the `packagekit.service is
  masked` error. If Steam is already installed, run the Steam and Proton Setup
  app one time to install the missing packages.
- **Task Manager click crash fixed.** Clicking a process no longer closes
  Task Manager. The selected process is shown in the list and "End task" can
  end it.

## New in 1.3.4

- **Installer check boxes fixed.** On the "Apps and features" page, the check
  boxes are visible again and work. The green tick images now load from the
  full path. Click a box to choose optional apps, Steam and gaming tools, or
  the "Ask for sudo password" option.

## New in 1.3.3

- **No big swap partition.** The installer now uses the whole disk for the
  root partition and makes no 8.4 GB swap partition. The OS files are about
  3.2 GB (about 2.4 GB without Wine). sabyOS uses no swap by default; in
  **sabyOS Settings > Swap memory** an installed system can choose No swap or
  a 2 GB swap file on disk (not in RAM).

## New in 1.3.2

- **Steam from the official Steam website.** Gaming Setup, the Store and the
  installer's gaming option now install Steam from Valve's official Steam
  repository (`repo.steampowered.com/steam`) or Valve's official
  `steam_latest.deb`, not Flatpak.
- **Password prompt no longer disappears.** The Update app, Store, System
  Settings and the .deb installer now ask for your password in their own
  window and use sudo directly. They no longer open a polkit/pkexec window
  that closes by itself. Terminal tools ask for the password in the same
  terminal. Default no-password installs still need no password.

## New in 1.3.1

- **Update app fix.** The Install update, Roll back, Change channel and System
  packages buttons no longer fail with "Could not start: pkexec". The app now
  uses password-free sudo on default installs, finds pkexec by full path when
  sudo asks for a password, and opens a terminal for sudo if pkexec is
  missing. System Settings, Store, the .deb installer and Gaming Setup use the
  same `sabyos-admin-run` helper.
- **pkexec installed and dependencies checked.** The installer now installs
  and checks pkexec, polkitd, sudo, PyQt5 and the admin tools. Run
  `sabyos-check-deps` to check every app and launcher on your system.
- **User access command.** The installer ensures the new user is in the admin
  and desktop groups and owns their home folder. `sabyos-user-mode status`
  shows access, `sabyos-user-mode root` gives full administrator access with
  no password, and `sabyos-user-mode normal` asks for the password again.

## New in 1.3.0

- **Installer app is removed after install.** The "Install sabyOS" icon, the
  Start menu entry and the installer launcher are removed from the installed
  drive. Existing installs remove them at the next boot after the update.
- **Better Windows drive access.** sabyOS looks at every NTFS partition,
  including Windows on the same disk as sabyOS (dual-boot). It mounts the
  Windows C: drive at `/media/sabyos/Windows` read/write when Windows was shut
  down fully (read-only as a safe fallback), and adds a **Windows C: Drive**
  desktop icon, a Dolphin Places entry and a GTK file dialog bookmark.
- **Longhorn-style sounds.** Original synthesized chimes inspired by the
  Windows Longhorn/Vista sound style play for login/startup, logout/shutdown,
  notifications, warnings and errors. Preview them with
  `sabyos-play-sound startup` (or `logon`, `logoff`, `notify`, `error`).
- **Ubuntu font fixed everywhere.** The taskbar clock, panel menus, tooltips,
  window titles and GTK apps now use Ubuntu. Existing user settings are fixed
  at the next boot after the update.
- **Small fixes.** Version text on the boot splash is current (1.3.0), new
  desktops keep two-click icons by default, and the installer no longer adds
  an installer favourite to the Start menu or taskbar.

## New in 1.2.0

- **sabyOS Update works correctly.** It compares your installed version with
  the latest version. It says "You are on the latest version" and disables
  the Install button ("Up to date") when no update is needed.
- **sabyOS Store + Debian 12 repository.** The Store loads packages from the
  Debian 12 `bookworm` repositories too, so you can search and install more
  apps with one click. The helper also fixes `/tmp`, `/var/tmp` and
  `/dev/shm` permissions.
- **`winget` command.** Install Windows apps from the official Microsoft
  `winget-pkgs` repository:
  `winget search 7zip`, `winget install --id 7zip.7zip --exact`.
- **Pick how Windows apps run.** In **sabyOS Settings** choose **Standard
  Wine 11** or the **sabyOS Compatibility Layer** (a separate modern 64-bit
  Windows 10 profile with extra graphics and DLL tuning). Right-click a
  Windows app to use the other runner once. `winget install --runner compat`
  also works. The compatibility profile uses bundled DXVK 3.2.1 graphics DLLs
  when Vulkan works and keeps Wine built-in graphics when it does not.
- **Installer check boxes with multi-select.** Tick any apps and features you
  want: Windows apps (Wine), LibreOffice, Steam and gaming tools, developer
  tools, VLC, and "Ask for sudo password".
- **Sudo password choice.** Keep the password prompt (default) or allow sudo
  and admin apps without a password. Change it later in **System Settings >
  System Administration > sabyOS Settings** (or `sudo sabyos-sudo-password
  on|off`).
- **One-click or two-click desktop.** Desktop icons open with **two clicks**
  by default, like Windows. Choose one or two clicks in **sabyOS Settings**.
  The Start menu app launcher always opens apps with one click.
- **Screensaver app.** **sabyOS Screensaver** in System Settings > Appearance
  or the Start menu offers **Bubbles** (Windows style), **Mystify**, **Green
  Rain**, **Blank** and **Off**, with an idle time.
- **Steam Flatpak fix.** `/tmp`, `/var/tmp` and `/dev/shm` are 1777 again, so
  Flatpak and Steam no longer fail with `open(O_TMPFILE): Permission denied`.
- **Optimizations.** Daily apt timers, PackageKit and the Discover notifier
  are masked, and the default lock screen delay is longer so the chosen
  screensaver shows first.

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
  "Install sabyOS" desktop icon after install. Also added the missing
  `squashfs-tools` (`unsquashfs`) and `rsync` tools, fixed boot loader setup
  (`/boot/grub` is created, the offline `grub-pc` download is skipped when
  `grub-pc-bin` is present), and now builds the initramfs before GRUB writes
  `grub.cfg`, so the installed system has an `initrd` line and boots
- **Clean installed login.** The installed login screen shows your new user
  name, the user name can be edited, and the installed message of the day
  no longer shows the live USB password `poyo_tesing404`. The live password
  hint only appears on the live USB lock screen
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
  (there is also a "Low RAM mode - LXDE" entry in the boot menu). The
  installer check and low-memory tuning allow a PC with 800 MB of RAM. On
  4 GB machines (5 GB or less) low RAM mode turns off the KWin compositor and
  heavy effects, stops the Klipper clipboard history, global-menu bridge,
  backup and accessibility helpers, Baloo indexing and, in a VM, the power
  daemon and Bluetooth. Under 5 GB it also stops daily update timers, apt
  timers, PackageKit, unattended-upgrades, motd-news, ModemManager, Avahi,
  cups-browsed and NetworkManager-wait-online, and turns off the KDE time
  zone watcher; the Update app still works on demand. **Hotfix 22:** on all
  low-RAM machines (8 GB and less) the light settings are written to
  `/etc/xdg` for every user, `plasma-gmenudbusmenuproxy` and the Baloo user
  services are masked, KWin uses the XRender backend without animations,
  PackageKit and ModemManager are stopped at idle, the apt hook no longer
  starts PackageKit, optional kded5 modules stay off, and sabyOS Store
  loads the Debian package list only when needed. **Hotfix 32:** on 8 GB
  and less the background `sabyos-update-check` timer and services are
  stopped and blocked at idle for the rest of the boot (per-boot systemd
  drop-ins and a `daemon-reload`), and on LXDE the PCManFM desktop process and
  the xcompmgr compositor are skipped (about 48 MB less RAM at idle;
  `SABYOS_LXDE_DESKTOP=1` brings the desktop icons back). There is no zram
  swap in RAM
- **Swap memory setting**: in **sabyOS Settings > Swap memory** choose **No
  swap** or **Swap file on disk** (2 GB on the installed disk only). Installed
  PCs with 8 GB RAM or less use the disk swap file by default (Hotfix 32;
  was 4 GB); larger PCs use no swap. The live USB always uses no swap
- **Crazy Error**: a joke app in the Start menu. Click **Start Crazy Error**
  for fake sabyOS error windows in time with an original fast tune. The
  windows are normal non-modal desktop windows; a small Stop pill, **Esc** or
  the tray icon stops them. No files are changed
- **Very light desktop choice (Low-end gaming)**: choose **Live - KDE Plasma**
  or **Live - LXDE Low-end gaming** in the boot menu, then sign in. At the
  lock screen, click the desktop name (for example **Desktop: KDE Plasma
  (X11)**) and choose **LXDE (Low-end gaming)** or **KDE Plasma (X11)** before
  you sign in. LXDE is for 8 GB, 4 GB or less RAM and starts with lxpanel,
  Openbox, PCManFM, LXTerminal, LXRandR and logout. KDE Plasma stays the
  default. **Super+L** locks the screen in LXDE with `slock`; the logout
  button on the panel returns to the lock screen. On LXDE with 8 GB RAM or
  less (Hotfix 32; was 5 GB), PCManFM desktop icons and the xcompmgr
  compositor are skipped for a solid green background, and animations,
  thumbnails and screen blanking are off
- **Desktop version badge**: turn on **Show the sabyOS version on the
  desktop** in **sabyOS Settings > Desktop version** to show `sabyOS 1.4.0`
  at the bottom right in KDE Plasma or LXDE. The badge stays behind windows
  and does not take clicks
- **Lock screen**: shown after the boot splash at power on, with **Meta + L**, or after 10 minutes idle. On
  the lock screen you can also choose the desktop. The live USB password is
  `poyo_tesing404`. Installed systems use the password chosen during
  install

### Plug and Play drivers
- `sabyos-pnp` reads the computer vendor/model (DMI), PCI/USB IDs and ACPI IDs
  at boot. It matches them to Linux kernel modules and Debian firmware
  packages, loads the modules and installs missing packages when the network
  is up
- **Hotfix 21:** the boot service has no start order against SDDM, so it
  never holds the login screen; the Plug and Play window no longer opens by
  itself at live login. Open **Plug and Play Drivers** in the menu or run
  `sabyos-pnp gui`. The Recovery boot entries pass `sabyos.pnp=0` and skip
  the check completely
- **Hotfix 32:** Plug and Play is for the live ISO only (installed systems
  skip it) and starts when the desktop session shows up, not during early
  boot or at the login screen. `sabyos-pnp-wait` waits for LXDE or KDE
  Plasma and writes `/run/sabyos-pnp-desktop-seen`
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

### sabyOS Recovery and Windows files
- The Recovery boot entries (**Recovery - repair sabyOS, Windows and
  partitions** and **Recovery - safe graphics, repair tools**) auto-login on
  LXDE and open **sabyOS Recovery**. **Copy Windows files to a USB disk...**
  copies Desktop, Documents, Downloads, Pictures, Music, Videos, Favorites,
  Contacts, Links, Saved Games, Searches and OneDrive from every Windows user
  profile (`Users\<name>`) to a mounted USB disk. The Windows disk is only
  read. The same copy runs in a terminal: `sudo sabyos-recovery --rescue-files
  /path/to/usb` (add `--source /dev/nvme0n1p3` to pick one partition).
  Unreadable files are listed and the copy continues. A BitLocker disk needs
  the recovery key and cannot be read by sabyOS.
- Other buttons: back up or restore partition tables, repair the Windows boot
  files and UEFI entry, repair the sabyOS GRUB boot loader, TestDisk (lost
  partitions) and PhotoRec (lost files).

### Windows apps and files
- Use **Run 32-bit Windows App** in the applications menu, the `wine32`
  command, or 32-bit mode in the Run Windows App dialog for 32-bit
  programs. Wine 12 runs 32-bit and 64-bit apps together in `~/.wine`;
  Wine 11 uses a separate 32-bit `~/.wine32` profile
- Open **`.exe`**, **`.msi`**, **`.bat`** and **`.cmd`** files from the file
  manager or the "Run Windows App" icon. They run with **Wine 11**
  (WineHQ 11.0.0.0, stable) for **64-bit Windows programs** and **basic 32-bit
  Windows programs and installers**, with "Wine Configuration" and
  "Winetricks" included. You can also install **Wine 12 (unstable)** from the
  installer or sabyOS Store (pinned 12.0-rc2 amd64-wow64 build; needs
  Internet and an installed disk); it runs 32-bit and 64-bit apps together
  in the shared `~/.wine` profile. sabyOS Store also has one-click cards for
  **Winetricks** and **PlayOnLinux**, with the `sabyos-wine-compat` provider
  so apt does not pull Debian Wine 8. sabyOS opens files with a correct
  Windows path, keeps the app exit code and passes extra arguments to the app
- **sabyOS Windows Compatibility Layer** combines sabyWine (our modified
  Wine 11.0 layer), GE-Proton and Proton (UMU-Proton) with umu-launcher,
  and experimental LiberNT NT mode (QEMU virtual machine). Install the
  parts in sabyOS Store > Extensions > Windows Compatibility Layer. Use
  `sabyos-win-layer run --engine ge-proton -- game.exe` or the new menu
  actions. sabyWine also runs as its own layer with the sabyWine runner.
- **sabyOS Compatibility Layer** uses a separate 64-bit Windows 10 profile.
  sabyOS bundles **DXVK 3.2.1** (zlib license) for Direct3D 8/9/10/11 apps.
  DXVK is copied into the compatibility profile only when a real Vulkan
  device works; software-only Vulkan (llvmpipe/lavapipe, common in VMware) is
  rejected and WineD3D graphics are used instead. The Vulkan check runs again
  on every launch. Failed Windows apps show a dialog with the exit code and
  the log path `~/.local/state/sabyos/wine.log`. Error 53 means Wine could
  not load a file that the app needs; the dialog shows the first useful log
  line and the log path
- Open **`.deb`** packages with the "Install .deb Package" app. It uses apt
  and asks for your password, then installs the package and its dependencies
- Open **`.AppImage`** files. sabyOS makes them executable and runs them, or
  adds them to the applications menu
- There is no web app in this system. All of these are native Linux tools

### Games
- **Steam and Proton Setup** (in the Start menu) installs Steam from Valve's
  official Steam repository (`repo.steampowered.com/steam`), not Flatpak,
  and adds the 32-bit game libraries. In Steam, turn on *Settings >
  Compatibility > Enable Steam Play for all titles* to run Windows games
  with Proton
- **Portal** and **Portal 2** have native Linux versions in Steam. They run
  without Proton. The Steam installer adds the 32-bit Mesa OpenGL and Source
  engine libraries they need. For GameMode, add `gamemoderun %command%` in
  the game's Launch Options. If Portal: First Slice closes at launch, use
  `LD_PRELOAD=/usr/lib/i386-linux-gnu/libtcmalloc_minimal.so.4 gamemoderun %command%`.
  A Vulkan driver (Mesa) and 3D drivers for Intel, AMD and NVIDIA cards
  (open-source) are included
- **LOCKDOWN Protocol** is a Windows game, so it runs through Steam Play
  (Proton). UE4SS Lua mods work under Proton: put the UE4SS files in the
  game's `Win64` folder where `LOCKDOWNProtocol.exe` lives and add this to
  the game's Launch Options in Steam:

      WINEDLLOVERRIDES="dwmapi=n,b" %command%

  (use the name of the proxy DLL in your UE4SS folder, for example
  `dwmapi`, `xinput1_3` or `version`)
- **DexPatch (DexLauncher) with LOCKDOWN Protocol.** DexLauncher's Load
  button can stop with ld.so `LD_PRELOAD` errors (ELFCLASS32,
  `GLIBC_2.38` not found) on sabyOS. Run LOCKDOWN Protocol, press Load in
  DexLauncher once (it downloads DexPatch and unpacks `DexHelper.exe`),
  then run `sabyos-lockdown-dexpatch` in a terminal while the game runs.
  It loads DexPatch with a clean `LD_PRELOAD`. `sabyos-lockdown-dexpatch
  status` shows the game process, Proton wine, prefix and the files it
  found.
- Other games from the Steam profile
  <https://steamcommunity.com/id/Jr-steam_404/games/?tab=all> run the same
  way: Linux games natively, Windows games through Proton. Games that need
  anti-cheat (Easy Anti-Cheat, BattlEye) do not run on Linux
- The Store and Steam need internet access. Steam downloads about 1 GB the
  first time

### Windows drive and dual-boot
- **Live desktop**: at boot sabyOS looks for NTFS drives that contain a
  Windows install and mounts them under `/media/sabyos/Windows` with a
  **Windows C: Drive** icon on the desktop. sabyOS never forces read/write on
  NTFS. If Windows is hibernated, uses Fast Startup or the volume is dirty,
  the drive stays **read-only** (and the kernel `ntfs3` driver is used
  read-only only). Open it with Dolphin to copy your files out of Windows
  before installing. Live mode does not write to the Windows drive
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
  do not need to flash the USB again. The **Check for updates** button runs
  the check in the background and shows **Checking for updates...** at once;
  it works again when the check finishes or times out (45 seconds), even
  after a network or server error
- **Two channels.** `stable` is for normal users and gets tested releases.
  `beta` gets hotfixes and test updates first. The channel is saved in
  `/etc/sabyos/update.conf`; choose it in the Update app or with
  `sudo sabyos-update --channel beta` / `--channel stable`
- **Download first, install at restart.** On 1.3.10 and later,
  **Download update** downloads and checks the changed files into
  `/var/lib/sabyos-updates/staged` without changing the system. Then
  **Restart and install** starts the small updater service before the login
  screen. It applies the staged update, makes a rollback snapshot and
  restarts. On 1.3.8 and 1.3.9, the first update to 1.3.10 uses the old
  direct install, and later updates use the staged flow
- **Update checks at sign-in and boot.** In **sabyOS Settings > Updates and
  notifications**, turn on **Search for updates when I sign in** and/or
  **Search for updates when the computer starts (boot)**; both are on by
  default. A boot service, a login autostart entry and the daily timer run
  the check. When an update is found, a Windows 11 style dark green toast
  appears at the top right with **Later** and **Open sabyOS Update**; it
  shows once per version per user. Terminal: `sabyos-update-autocheck
  status`, `sudo sabyos-update-autocheck set login=on boot=off`,
  `sabyos-update-autocheck run boot`. The live USB skips update checks
- **What 1.4.0 updates deliver.** The update feed carries changed overlay
  files, including the new scripts, update check boot unit and login entry,
  desktop version badge, updated welcome page, 32-bit DXVK DLLs and the
  `sabyos-wine-compat` provider package, but not whole desktop packages.
  Install LXDE from sabyOS Store or use the 1.4.0 ISO for the complete LXDE
  desktop; Wine 12 is always downloaded on demand
- **Uninstall the last update (rollback).** Before an update changes any
  file, the old files and `/etc/sabyos-release` are saved under
  `/var/lib/sabyos-updates/backups/`. Uninstall the last update in the
  Update app (**Uninstall last update**), or use
  `sudo sabyos-update --uninstall-last` (or `--rollback`). Uninstall puts
  back the old files, removes files and empty folders that the update added
  and the old version does not need, and keeps personal files, apps,
  settings and important system files. To go back to a specific version,
  use `sudo sabyos-update --rollback 1.1.0`. `sabyos-update --history` shows the
  saved snapshots and their size. Use **Delete old versions** in the Update
  app or `sudo sabyos-update --delete-backups` to remove all saved old
  versions and free disk space. You cannot roll back after this. If an update
  fails halfway, the old files are put back at once and the version number
  does not change
- A background timer checks for updates every day on machines with enough
  RAM. In a terminal: `sabyos-update --check`, `sabyos-update --stage`,
  `sabyos-update --restart`, `sabyos-update --apply-staged`,
  `sudo sabyos-update --apply`, `sabyos-update --history`,
  `sabyos-update --rollback [VERSION]`,
  `sudo sabyos-update --delete-backups`, or `sabyos-update --full` (also
  installs Debian package updates)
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

- Some 32-bit Windows programs still do not run. To stay under the 1 GB ISO
  size, sabyOS includes a small basic 32-bit Wine 11 runtime (core system
  files, command tools, MSI installer, MSVC runtimes, MSXML and common
  controls) with basic 32-bit X11 and font libraries. Wine 12 (needs
  Internet and an installed disk) adds a combined 32-bit and 64-bit runtime
  and 32-bit DXVK DLLs. .NET apps use Wine Mono, which
  `sabyos-wine-dotnet` downloads and installs for every Wine install on
  installed systems (run `sudo sabyos-wine-dotnet fix` on live or to install
  it now), and `sabyos-wine-dlls` installs common DLLs with winetricks
  (cabextract is included); some apps with other .NET versions or missing
  DLLs may still fail with error 53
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
  Debian defaults; the fingerprint feature supports the readers in libfprint
  1.94 (Debian 12), and some laptop readers are not supported
- The live ISO is not stored in this git repository (it is under 1 GB).
  Build it from the source with the steps in [BUILD.md](BUILD.md)

## Tested and not tested

Tested for 1.4.0 in the build environment (not a live VM boot):

- sabyOS Settings with PyQt5 offscreen: the window opens with the new
  **Desktop version** and **Updates and notifications** cards. The update
  card shows **Current setting: sign in and boot** with both check boxes
  ticked; the desktop version card shows **Current setting: Hidden** with
  the box clear; both Apply buttons are present. The screen was viewed as an
  offscreen image only, not on a real Plasma or LXDE desktop
- Desktop version badge offscreen: a 172x56 opaque dark green badge with a
  green border and the text **sabyOS 1.4.0** and **Green Bloom - Debian 12**;
  all pixels are opaque and the window uses click-through and stay-behind
  flags. Default is off
- Update notification offscreen: a 390x155 dark green toast with the title
  **sabyOS Update**, the text **sabyOS 1.4.0 is ready to install (Green
  Bloom).**, **You have 1.3.11 - stable channel**, and the **Later** and
  **Open sabyOS Update** buttons
- Automatic update check with a temporary root and a `file://` manifest:
  status showed `login=1`, `boot=1`; `set login=off boot=on` wrote
  `SABYOS_CHECK_ON_LOGIN="0"` and `SABYOS_CHECK_ON_BOOT="1"`; `run boot`
  wrote `/var/lib/sabyos-updates/available.json` with `available=true`,
  `latest=1.4.0`, `installed=1.3.11`, `channel=stable`; with boot off it did
  not write the file; with login off it did not write the user cache; with
  login on it wrote `~/.cache/sabyos/update-check.json` with the same update
- Swap dry run in a temporary root: 4 GB detected default was a 2048 MB
  `file` swap + `/etc/fstab` entry; 8 GB default was `none`; a saved user
  choice stayed `SABYOS_SWAP_CHOICE="user"` for both `none` and `file` after
  the boot apply path was fixed
- installed-fix helper functions in an isolated harness: the computer name
  was added as `127.0.1.1 <hostname>` when missing, a second run changed
  nothing, an old `127.0.1.1` entry was replaced, existing aliases were
  kept; the Openbox fix added the Super+L `sabyos-lock` binding, set
  `animateIconify` to `no`, and kept valid XML
- Wine 12 installer in the chroot: downloaded the 93.9 MiB archive, checked
  its SHA-256, unpacked it with Python lzma/tarfile without an `xz` command
  (the minimal image has no `xz`), and set modes so `/opt/wine-devel` and
  `bin/wine` are 755 and executable. `wine --version` and `wine32 --version`
  both printed `wine-12.0-rc2`; the layout has 1114 `i386-windows` files and
  294 `x86_64-unix` files and no `i386-unix`; `wineboot -u` created a
  combined prefix with `system32` and `syswow64` (896 entries). Wine 12 was
  removed after the test; Wine 11 fallback still reports `wine-11.0`
- Store dependency simulation: with the `sabyos-wine-compat` provider
  installed, `apt-get -s install --no-install-recommends playonlinux` pulls
  only `playonlinux` (no Wine or i386 stack); the Winetricks simulation
  pulls only Winetricks and its small helper tools. The real Store install
  was not run end to end
- `sabyos-check-deps` in the chroot passes all checks, including
  `x-www-browser` and PyQt5 imports; all changed shell scripts pass
  `bash -n`/`sh -n`, all changed Python files pass `py_compile`, and the
  JSON/XML/desktop files parse
- ISO built at **974,127,104 bytes** (under the 1,000,000,000 byte limit)
  with SHA-256 `d91041b21aa77595b107c4371e5b7051cf3f60059aeba5b814162cd47bdece79`.
  unsquashfs checks showed version 1.4.0, both desktop entries in GRUB and
  ISOLINUX, release notes 1.4.0, `SABYOS_CHECK_ON_LOGIN="1"` and
  `SABYOS_CHECK_ON_BOOT="1"`, the new scripts (desktop version, update
  check and toast, LXDE tuning, Wine 12 installer, `wine32`, 32-bit launcher
  and Store helper), the 32-bit DXVK DLLs, the `sabyos-wine-compat` deb, the
  update check boot unit with its wants symlink and the login autostart
  entry, `slock` mode 4755, `x-www-browser` and `gnome-www-browser` pointing
  to Firefox, `/lib -> usr/lib`, and no `/etc/sabyos/installed`, `/swapfile`,
  `/opt/wine-devel`, old `/etc/sabyos/swap.conf`, old 1.3.9/1.3.10 notes,
  test files or apt lists

Tested earlier for 1.3.10 in the build environment (not a live VM boot):

- Staged updater engine in a temporary root with a `file://` feed: `--stage`
  downloaded only changed files and left the system unchanged; `--check`
  showed pending, staged-updater and last-result fields; `--apply-staged`
  installed files, mode and version, removed pending and saved backup,
  history and result; rollback restored the old files; a corrupt staged
  file was rejected with exit code 1; legacy `--apply` still works
- sabyOS update-boot wrapper inside a chroot: applied a staged update with
  `SABYOS_NO_REBOOT=1`, wrote the new version and cleared the staged folder
- sabyOS Update GUI offscreen: showed **Download update**, **Restart and
  install** for a pending update, and **Install update** for a legacy
  updater; each button called `--stage`, `--restart` or `--apply`
- Low RAM mode with fake 4 GB `/proc/meminfo`: compositor and effects off,
  ModemManager, Avahi, cups-browsed and NetworkManager-wait-online stopped
  and masked, kded time zone watcher off, `vm.vfs_cache_pressure=150`
- installed-fix created the `sabyos-update-boot.service` wants link;
  earlier tests repaired `/etc/hosts` for a new hostname and made the apt
  PackageKit hook quiet (`apt-config dump` shows no PackageKit apt hook)
- Wine runner headless: standard batch file runs, compatibility batch file
  runs, broken exe returns 1 with a log, DXVK marker exists and copied
  `d3d11.dll` is 7.6 MB, custom `WINEDLLOVERRIDES` values are kept together
  with the DXVK overrides
- All sabyOS scripts pass syntax and PyQt5 import checks. ISO built at
  925,892,608 bytes and checked with unsquashfs for version 1.3.10, the
  update-boot wrapper, unit and wants link, release notes 1.3.10, apt hook,
  `/etc/hosts`, Firefox single-process prefs, sounds, DXVK DLLs and 755 theme
  folders

Not tested for 1.4.0:

- The 1.4.0 ISO was not booted in a live VM, and Plasma/LXDE were not
  started in a real graphical session. The desktop version badge and update
  toast were viewed only as offscreen images, not on the real desktops, and
  the boot unit and login entry were tested by running the check helper
  directly, not by booting systemd or signing in
- Bongo Cat and other Windows apps were not run on a real 4 GB VM; the LXDE
  low-RAM tuning and swappiness change were checked statically and through
  the helper code, and RAM use was not measured
- No real 32-bit Windows GUI app or game was launched. Wine 12 was checked
  by version, layout and a combined `wineboot` prefix; the Run 32-bit
  Windows App dialog and DXVK 32-bit copy were not tried with a real app or
  Vulkan game
- Winetricks and PlayOnLinux were not installed end to end from sabyOS
  Store; only the apt dependency simulation and helper code were checked
- The hostname and Openbox fixes were checked as isolated functions, not by
  running the complete installed-system repair at boot
- Audio was not listened to; the sounds are unchanged from 1.3.11

Tested in a virtual machine (QEMU/KVM) with an older 1.1.0 build:

- Live ISO boot on BIOS with 800 MB RAM: serial login and graphical login
  with `user` / `poyo_tesing404` on the sabyOS login screen (with the live
  password hint and an editable user name field)
- Ubuntu font is the default (`fc-match sans-serif` and `fc-match Arial` show
  Ubuntu, `fc-match monospace` shows Ubuntu Mono, KDE font is Ubuntu 10)
- Low RAM mode is active at 800 MB; zram swap is active; `systemctl --failed`
  shows no failed units; apt-daily, apt-daily-upgrade, PackageKit and
  unattended-upgrades are masked at runtime and no package refresh runs at
  boot, so the live RAM overlay stays at about 8 MB (7.6 MB measured)
- sabyOS Store and sabyOS Update open from the live desktop with the Green
  Bloom theme and Ubuntu font. sabyOS Update shows the beta hotfix notes and
  rollback buttons
- Calamares Xbox 360 style installer at 800 MB: the welcome check passes
  (`ram`, `storage`, `root` and `partitions` satisfied), the Apps and features
  page opens with the Xbox 360 promotion, and a full GUI install to a 14 GB
  disk finishes all jobs (user `Saby Tester`, name `sabytest`, host
  `sabyos-pc`, own password `sabytest123`, no optional apps)
- Installed system on the test disk: BIOS GRUB menu shows `sabyOS GNU/Linux`,
  `grub.cfg` has an `initrd` line, the disk boots at 800 MB to the sabyOS login
  screen (user name preselected, no live password hint) and KDE Plasma
  desktop; `/etc/sabyos-release` shows 1.1.0; `/home/user` and the live
  sudoers/polkit rules are removed; `sabytest` is UID 1000 and `sudo` asks for
  the installed password; fonts are Ubuntu and Ubuntu Mono; low RAM mode and
  zram are active; `systemctl --failed` shows no failures; the update channel
  is stable and `sabyos-update --check` says up to date
- Beta update flow from the live 1.1.0 system at 800 MB with the public
  GitHub feed: `--check --channel beta` offered `1.1.1-beta1`; `--apply`
  downloaded the file, checked its SHA-256, updated `/etc/sabyos-release` and
  saved a rollback snapshot; `--rollback` restored 1.1.0, removed the new file
  and cleared the history; the stable channel reported up to date
- Earlier 1.1.0 build tests: lock screen with Meta + L, desktop icons (only
  Install sabyOS and sabyOS Store), Task Manager with Ctrl + Shift + Esc,
  window buttons on the right, setuid `sudo`, `sabyos://install` link handler,
  Firefox `sabyos` protocol policy, audio unmuted at 85%, Wine 11.0.0.0
  headless 64-bit program, `sabyos-pnp detect` (QEMU/KVM and mock Lenovo AMD
  hardware), read-only Windows NTFS mount, file type mapping for `.exe`,
  `.msi`, `.bat`, `.cmd`, `.deb` and `.AppImage`, BIOS and UEFI boot in QEMU

Not tested end-to-end yet:

- Booting Windows from GRUB alongside sabyOS (the test VM has no Windows
  disk; `os-prober`, `ntfs-3g` and GRUB are included and configured)
- Installing optional apps (LibreOffice, Steam/gaming tools, developer tools,
  VLC) from the installer with Internet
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
- The Hotfix 21 Plug and Play change on the real AMD laptop (the boot order,
  the `sabyos.pnp=0` skip and the recovery entries were checked in QEMU and
  with service checks, not on the laptop)
- Copying files from a real dirty or hibernated Windows 11 disk with
  `sabyos-recovery --rescue-files` (tested on a test NTFS image; BitLocker
  disks are not tested)
- Installing sabyOS on a real Chromebook with MrChromebox firmware, and
  booting sabyOS from a USB stick made by the Chromebook Recovery Utility
  on a real Chromebook
- The Hotfix 22 clock fix on the real laptop (the clock service and the
  Store retry were checked in QEMU with a clock that was 49 minutes behind;
  the real laptop was not available)
- The Hotfix 23 Wi-Fi QR scanner with a real webcam and real Wi-Fi
  networks (QR decoding was checked with test pictures and the CLI in QEMU;
  no camera and no Wi-Fi hardware were passed to QEMU)
- KDE Wallet off/on in a real Plasma session and on the real laptop
  (sabyos-kwallet, the config files and the Store entry were checked in QEMU
  and on the command line)
- Random MAC addresses on real Wi-Fi hardware (only the NetworkManager
  configuration and status commands were checked)
- The Hotfix 23 hostname fix on the real laptop (hostname changes and the
  sudo password switch were checked in the QEMU live session; the real
  laptop was not available)
- The Hotfix 24 camera and Wi-Fi connect fixes on the real laptop, real
  webcam and real Wi-Fi (the camera stream, QR decoding and connect commands
  were checked on the host with a synthetic camera and a fake nmcli; the Qt
  window was not run and no real webcam or Wi-Fi hardware was available)
- The Hotfix 25 Wi-Fi connect flow on a real router and real Wi-Fi card
  (the helper, retries, error messages and report file were checked on the
  host with a fake nmcli; no real Wi-Fi hardware was available, and the Qt
  dialog with the report path was not run)
- The Hotfix 26 changes on the real laptop: saved Wi-Fi password across
  reboots, the DHCP/"IP configuration is unavailable" retry on the real
  router, the sudo password setting after a reboot, sharp window edges and
  idle RAM use in Plasma, 7z in Ark, and the new Settings labels and dialogs
  (the helpers were checked on the host with a fake nmcli and a sandbox
  root; the Settings binary was rebuilt but its window was not run, no real
  Wi-Fi hardware or router was available, and no OCR/7-Zip archive was
  opened in Ark)
- Idle memory use on a real 8 GB laptop (QEMU with 8 GB RAM was measured;
  real drivers and background apps can differ)
- The Hotfix 27 changes on the real laptop and real hardware: the rtw88
  power fix with the real RTL8822CE card and router, touchpad tapping and
  scrolling on the real touchpad, and fingerprint enrollment, sign-in,
  lock screen and sudo with the real fingerprint reader (the helpers were
  checked on the host with a fake busctl, fprintd tools and sandbox PAM
  files; the Settings binary was rebuilt, but no real Wi-Fi, touchpad or
  fingerprint hardware was available, and the Qt window was not run)
- The Hotfix 28 static IP fallback on the real laptop and router: finding
  the router with ARP, a free address, and Internet access with the static
  IP (the helper was checked on the host with a fake nmcli, a fake ARP
  table and a sandbox root; no real Wi-Fi hardware or router was available,
  and no real DHCP timeout was tested)
- The Hotfix 29 Internet test and repair on the real laptop and router:
  the IPv4-only and public-DNS fix, the verified static IP and   the `fix-internet` command (the helper was checked on the host with a fake
  nmcli, a fake ARP table and fake Internet test results; no real Wi-Fi
  hardware, router or IPv6/DNS failure was available to test)
- The Hotfix 30 square corners, Low RAM trims and fingerprint hardware scan
  on the real laptop: the patched Breeze plugin was checked by disassembly
  only (not loaded into a running KWin), the Low RAM changes were checked on
  the host with a sandbox root, and the fingerprint scan was checked with
  fake sysfs USB devices; the Settings binary was rebuilt but its window was
  not run, no real fingerprint reader or 8 GB laptop RAM measurement was
  available, and no real fingerprint was enrolled
- The Hotfix 31 Vulkan driver fix on the real laptop and in LOCKDOWN
  Protocol: the helper was checked on the host with fake sysfs, dpkg,
  apt-get and update-grub commands and a sandbox root; the Debian 12
  backports package versions were checked in the backports package lists,
  but the Mesa 25.0 upgrade was not run on a real Debian 12 system and no
  real Vulkan driver, Steam, Proton or LOCKDOWN Protocol session was
  available to test
- The Hotfix 32 .NET/DLL support, Plug and Play wait and LXDE RAM changes on
  the real laptop: Wine Mono auto-install was tested on the host with real
  Wine 11.0 and Wine 12.0-rc2 (not with a .NET application), and the helper,
  services and scripts were checked with sandbox roots and fake commands; the
  live ISO was booted in QEMU (LXDE, 8 GB RAM) to check the desktop, Plug and
  Play start order and RAM use, but no real Windows .NET app or DLL installer
  was run and the systemd ordering was not measured on real hardware
- The Hotfix 39 screenshot and magnifier apps on a real desktop session:
  both apps were checked on the host with offscreen Qt5 windows (mode
  window, preview, save and clipboard status, region, free draw and window
  pick overlays with a fake frozen screen, and the magnifier crop, zoom,
  buttons, wheel and keys) and on the published ISO in QEMU (live LXDE
  guest: F10 and Print shortcuts, full screen capture, region, free draw,
  window pick, save, copy, magnifier window and zoom); the KDE Plasma F10
  shortcut and real multi-monitor setups were not tested
- The Hotfix 38 HDMI display hotplug and laptop driver helper, the Xfinity
  Wi-Fi MAC change and the low RAM changes on the real laptop and with a
  real HDMI monitor or Xfinity gateway: `sabyos-display-hotplug` and
  `sabyos-hdmi` were tested on the host with fake sysfs, dpkg-query,
  apt-get, modprobe, update-grub and xrandr commands and sandbox roots
  (HDMI connected/disabled, fallback modelines, nomodeset removal, missing
  and broken firmware packages), the stable MAC setting and the migration
  from the old random setting were tested on the host with sandbox roots
  and NetworkManager config and connection files (not with a real
  NetworkManager or Xfinity gateway), and the low RAM changes (CUPS stop,
  journald limit, sysctl values, Wine memory pools) were checked on the
  host and in QEMU; the published ISO was checked in QEMU (live LXDE
  guest: helpers, service, autostart, a fake xrandr hotplug run, MAC
  migration and Low RAM files); no real AMD Picasso laptop, HDMI port,
  HDMI monitor, installed Debian 12 system with nomodeset, Xfinity gateway
  or real RAM measurement on the laptop was available, so HDMI output, the
  Xfinity device list and the RAM use on the real laptop were not verified
- The Hotfix 37 UE4SS server-join fix for LOCKDOWN Protocol on the real
  laptop and in the game: the pinned `UE4SS.dll` was checked for the faulting
  instruction of the
  user's Windows crash dump (`UE4SS.dll+0x36F265`), the guarded Lua scripts
  were run in a mock UE4SS Lua environment (console hook stays registered,
  no `UnregisterHook`, `pcall` guards) and `sabyos-lockdown-ue4ss` was
  tested on the host with the real UE4SS zip for fresh installs, old
  installs with user edits, `--auto` without a zip, custom zips and undo;
  no real Steam, Proton, LOCKDOWN Protocol, friend server or ImGui mod
  session was available, so the server join with the user's mod was not
  run or verified
- The Hotfix 36 Steam context menu fix, UE4SS cache fallback and DexPatch
  helper on the real laptop and in the game: the Openbox focus change was
  checked on the stock and user config XML (structure, idempotence, CRLF,
  in `sabyos-theme` and `sabyos-installed-fix`) and in the live ISO,
  `sabyos-lockdown-ue4ss` was tested on the host with
  a read-only system cache and the real UE4SS zip, and
  `sabyos-lockdown-dexpatch` was tested with a fake `/proc`, Proton wine64,
  prefix and helper files; no real Steam client, Steam overlay, DexLauncher,
  DexPatch or LOCKDOWN Protocol session was available, so the Steam menus,
  the DexHelper run in the real Proton prefix and DexPatch in the game were
  not verified
- The Hotfix 35 UE4SS support for LOCKDOWN Protocol on the real laptop and
  in the game: `sabyos-lockdown-ue4ss` was tested on the host with the real
  UE4SS zip and fake Steam libraries, Proton prefixes and `localconfig.vdf`
  files (install, download and cache, existing-file backups, custom zip,
  auto, undo and status), and the published ISO was checked for the new
  helper and the pinned zip in `extras/ue4ss/`; no real Steam, Proton,
  LOCKDOWN Protocol or ImGui mod session was available, so UE4SS loading
  in the game and the user's own ImGui mod were not run or verified
- The Hotfix 34 LOCKDOWN Protocol renderer fix on the real laptop and in the
  game: `sabyos-lockdown-fix` was tested on the host with fake Steam
  libraries, Proton/Wine prefixes and `localconfig.vdf` files (create, update,
  backup, undo, dx12, auto and status), and the published ISO was checked for
  the new helper; the real game, Steam, Proton and Vulkan renderer on the AMD
  Picasso laptop were not available to test, so the crash itself was not
  reproduced or confirmed fixed
- The Hotfix 33 built-in fingerprint scan, game meta bridge and Unity overlay
  changes on the real laptop: the ELAN SPI/HID/ACPI scan was checked with
  fixture sysfs trees, and `detect`/`prepare`/`status` were tested with
  fake fprintd and system commands; no real ELAN or other built-in reader was
  available, so no fingerprint was enrolled and `prepare` was not run on
  real hardware. The game meta helper and bridge were tested with a
  stand-in Windows program (wallpaper change, taskbar/icons/windows hide and
  restore) under Wine in QEMU, not with the real Myths of Yamaha mod; the
  Proton branch of the bridge and the real Mate Engine Unity overlay were not
  run (GE-Proton is not in the ISO), and the 8 GB LXDE RAM use was only
  measured in QEMU, not on the real laptop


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
- `tools/make-cru-image.py` - makes a `.bin` (or `.zip`) copy of the ISO for the Chromebook Recovery Utility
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

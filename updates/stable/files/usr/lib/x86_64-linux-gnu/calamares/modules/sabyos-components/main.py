#!/usr/bin/env python3
"""sabyOS component job for Calamares.

Reads the packagechooser selection, installs the chosen optional apps, removes
the large components that were not chosen (for example Wine), and cleans up
the installed system so it stays small and has no live-only files.

The job is careful: it only purges package names that are really installed,
and it keeps /var/cache/debconf so package installs work after installation.
"""
import glob
import os
import re
import shutil

import libcalamares

# Packages installed when an item is ticked. Wine is already in the live
# image, so ticking "wine" only keeps it.
INSTALL = {
    "office": ["libreoffice-writer", "libreoffice-calc", "libreoffice-impress"],
    "gaming": ["gamemode", "mangohud"],
    "dev": ["build-essential", "git", "python3-pip", "python3-venv"],
    "media": ["vlc"],
    # sabyOS Media is already in the live image (overlay files). Ticking the
    # item keeps it in the installed system; unticked removes it.
    "mediaviewer": [],
    # Debian 13 (Trixie) tools live in a separate chroot in /opt/sabyos-debian13.
    "debian13": [],
}

WINE_PACKAGES = [
    "winehq-stable", "wine-stable", "wine-stable-amd64", "wine-stable-i386",
    "wine", "wine64", "libwine", "winetricks",
]

# Desktop environment packages. The live image has both desktops. The
# installer keeps both or removes the one the user did not select. Purge
# without --auto-remove so shared libraries and sabyOS tools stay installed.
PLASMA_PURGE = [
    "kde-plasma-desktop", "plasma-desktop", "plasma-desktop-data",
    "plasma-workspace", "plasma-workspace-data", "kwin-x11", "kwin-common",
    "kwin-data", "kwin-style-breeze", "breeze", "sddm-theme-breeze",
    "systemsettings", "plasma-nm", "plasma-pa", "powerdevil",
    "powerdevil-data", "plasma-integration", "plasma-workspace-wayland",
]
LXDE_PURGE = [
    "lxde-core", "lxpanel", "lxpanel-data", "pcmanfm", "lxsession",
    "lxsession-data", "lxsession-logout", "lxterminal", "lxrandr",
    "openbox", "openbox-lxde-session", "lxde-common", "lxde-icon-theme",
    "lxmenu-data",
]

APT_OPTS = [
    "-o", "APT::Sandbox::User=root",
    "-o", "Dpkg::Options::=--force-confdef",
    "-o", "Dpkg::Options::=--force-confold",
]


def _target_call(args, timeout=1800):
    try:
        return libcalamares.utils.target_env_call(args, timeout=timeout)
    except TypeError:
        return libcalamares.utils.target_env_call(args)


def _apt(args, timeout=1800):
    cmd = ["env", "DEBIAN_FRONTEND=noninteractive", "apt-get", "-y"] + APT_OPTS + args
    return _target_call(cmd, timeout)


def _write(root, relpath, text, mode=None):
    path = os.path.join(root.rstrip("/") + "/" + relpath.lstrip("/"))
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8") as fh:
        fh.write(text)
    if mode is not None:
        try:
            os.chmod(path, mode)
        except OSError:
            pass


def _remove(root, relpath):
    path = os.path.join(root.rstrip("/") + "/" + relpath.lstrip("/"))
    try:
        if os.path.isdir(path) and not os.path.islink(path):
            shutil.rmtree(path, ignore_errors=True)
        else:
            os.unlink(path)
    except OSError:
        pass


def _remove_glob(root, pattern):
    base = root.rstrip("/") + "/"
    for path in glob.glob(base + pattern.lstrip("/")):
        try:
            if os.path.isdir(path) and not os.path.islink(path):
                shutil.rmtree(path, ignore_errors=True)
            else:
                os.unlink(path)
        except OSError:
            pass


def _installed_packages(root, names):
    """Return only the package names that are installed in the target."""
    wanted = set(names)
    installed = set()
    status = os.path.join(root.rstrip("/"), "var/lib/dpkg/status")
    try:
        with open(status, encoding="utf-8", errors="replace") as fh:
            data = fh.read()
    except OSError:
        return []
    for block in data.split("\n\n"):
        m_pkg = re.search(r"^Package:\s*(\S+)", block, re.M)
        m_status = re.search(r"^Status:\s*(.+)$", block, re.M)
        if m_pkg and m_status and "install ok installed" in m_status.group(1):
            if m_pkg.group(1) in wanted:
                installed.add(m_pkg.group(1))
    return sorted(installed)


def _purge_if_installed(root, package_names, timeout=600, auto_remove=True):
    """Purge installed packages from a list. Missing names are ignored."""
    present = _installed_packages(root, package_names)
    if not present:
        return 0
    args = ["purge"]
    if auto_remove:
        args.append("--auto-remove")
    return _apt(args + present, timeout=timeout)


def _selected_components(choice_packages, choice_packagechooser):
    """Turn netinstall package ticks (or old packagechooser ids) into ids."""
    selected = []
    def add(name):
        if name and name not in selected:
            selected.append(name)
    package_map = {}
    for item, pkgs in INSTALL.items():
        for pkg in pkgs:
            package_map[pkg] = item
    for pkg in WINE_PACKAGES:
        package_map[pkg] = "wine"
    package_map["wine-devel"] = "wine12"
    package_map["wine12"] = "wine12"
    for pkg in ("plasma-desktop", "kde-plasma-desktop", "plasma-workspace",
                "kwin-x11", "sddm-theme-breeze"):
        package_map[pkg] = "desktop-plasma"
    for pkg in ("lxde-core", "lxpanel", "pcmanfm", "lxsession",
                "openbox", "openbox-lxde-session", "lxterminal", "lxrandr",
                "lxsession-logout"):
        package_map[pkg] = "desktop-lxde"
    package_map["sudo"] = "sudo-password"
    for pkg in choice_packages or []:
        if pkg in package_map:
            add(package_map[pkg])
    for item in choice_packagechooser or []:
        item = str(item).strip()
        if item in ("wine", "wine12", "office", "gaming", "dev", "media",
                    "mediaviewer", "debian13",
                    "sudo-password", "desktop-plasma", "desktop-lxde"):
            add(item)
    return selected


def _shrink_installed(root):
    """Remove files that the installed system does not need (smaller disk use)."""
    base = root.rstrip("/")
    # 1. Translations for other languages (keep English and locale aliases).
    loc = os.path.join(base, "usr/share/locale")
    if os.path.isdir(loc):
        for name in os.listdir(loc):
            if (name == "en" or name.startswith("en_") or name.startswith("en@")
                    or name.startswith("locale.alias")):
                continue
            _remove(root, "usr/share/locale/" + name)
    # 2. Help files, demos, extra avatars/emoji data and unused icon themes.
    for rel in (
        "usr/share/help",
        "usr/share/gnome/help",
        "usr/share/mesa-demos",
        "usr/share/icons/nuoveXT2",
        "usr/share/plasma/avatars",
        "usr/share/plasma/emoji",
        "usr/share/kf5/locale",
        "opt/wine-stable/share/man",
    ):
        _remove(root, rel)
    # The generated sabyOS icon themes replace Papirus-Dark on installed systems.
    if (os.path.isdir(os.path.join(base, "usr/share/icons/SabyGreen"))
            and os.path.isdir(os.path.join(base, "usr/share/icons/DexPink"))):
        _remove(root, "usr/share/icons/Papirus-Dark")
    # 3. Keep only the sabyOS wallpapers, login, boot and GTK themes.
    for folder, keep in (
        ("usr/share/wallpapers", ("sabyOS", "DexPink")),
        ("usr/share/backgrounds", ("sabyos", "dex-pink")),
        ("usr/share/sddm/themes", ("sabyos",)),
        # Keep "details" and "text": the Debian plymouth initramfs hook
        # copies both of them for every theme and fails without them.
        ("usr/share/plymouth/themes", ("sabyos", "dex-pink", "details", "text")),
        ("usr/share/themes", ("SabyGreen", "DexPink", "Breeze", "Breeze-Dark", "Default")),
    ):
        d = os.path.join(base, folder)
        if not os.path.isdir(d):
            continue
        for name in os.listdir(d):
            if name not in keep:
                _remove(root, folder + "/" + name)
    # 4. Wine debugger and extra demo programs that sabyOS does not use.
    wine = os.path.join(base, "opt/wine-stable/lib/wine")
    if os.path.isdir(wine):
        for arch in os.listdir(wine):
            adir = os.path.join(wine, arch)
            if not os.path.isdir(adir):
                continue
            for name in os.listdir(adir):
                if name.lower().startswith(("winedbg", "winemine", "winhlp32",
                                            "wordpad", "oleview", "winefile")):
                    _remove(root, "opt/wine-stable/lib/wine/%s/%s" % (arch, name))


def run():
    root = libcalamares.globalstorage.value("rootMountPoint") or "/"
    try:
        choice_packages = libcalamares.globalstorage.value("sabyos_choices_packages") or []
    except Exception:
        choice_packages = []
    try:
        raw = libcalamares.globalstorage.value("sabyos_choices_packagechooser") or ""
    except Exception:
        raw = ""
    if not raw:
        for key in ("packagechooser_packagechooser",
                    "packagechooser_sabyos-components",
                    "packagechooser"):
            value = libcalamares.globalstorage.value(key)
            if value:
                raw = value if isinstance(value, str) else ",".join(value)
                break
    choice_packagechooser = [x.strip() for x in raw.split(",") if x.strip()]
    selected = _selected_components(choice_packages, choice_packagechooser)
    libcalamares.utils.debug("sabyOS components selected: %r (packages: %r)" % (selected, choice_packages))

    # Desktop environments: keep both, or keep only the selected one.
    desktops = [d for d in selected if d in ("desktop-plasma", "desktop-lxde")]
    if not desktops:
        # At least one desktop must exist. If both boxes were unticked, keep both.
        desktops = ["desktop-plasma", "desktop-lxde"]
        libcalamares.utils.warning(
            "sabyOS: no desktop environment was ticked; keeping KDE Plasma and LXDE")
    desktop_names = ["plasma" if d == "desktop-plasma" else "lxde" for d in desktops]
    # SDDM 0.19 stores and compares the full path of the session file.
    default_session = ("/usr/share/xsessions/LXDE.desktop"
                       if desktop_names == ["lxde"]
                       else "/usr/share/xsessions/plasma.desktop")
    libcalamares.utils.debug("sabyOS desktops: %r (login session: %s)" %
                             (desktop_names, default_session))

    # Remember the choice so the PnP helper and the update app can show it.
    _write(root, "etc/sabyos/installed-components", ",".join(selected) + "\n")
    _write(root, "etc/sabyos/desktops", ",".join(desktop_names) + "\n")
    _write(root, "etc/sabyos/installed", "1\n")
    # 1. Install optional apps that the user ticked (needs Internet).
    wanted = []
    for item, pkgs in INSTALL.items():
        if item in selected:
            wanted += pkgs
    pending = []
    if wanted:
        libcalamares.utils.debug("sabyOS: apt-get update before optional apps")
        _apt(["update"], timeout=300)
        libcalamares.utils.debug("sabyOS: installing " + " ".join(wanted))
        rc = _apt(["install", "--no-install-recommends"] + wanted, timeout=3600)
        if rc != 0:
            pending += wanted
            libcalamares.utils.warning(
                "Could not install optional apps (offline?): " + " ".join(wanted))
    if "gaming" in selected:
        libcalamares.utils.debug("sabyOS: installing Steam from Valve's official repository")
        rc = _target_call(["/usr/local/bin/sabyos-steam-install"], timeout=1800)
        if rc != 0:
            pending.append("steam")
            libcalamares.utils.warning(
                "Could not install Steam from Valve's repository (offline?)")
    if "wine12" in selected:
        libcalamares.utils.debug("sabyOS: installing Wine 12 (unstable) from the pinned build")
        rc = _target_call(["/usr/local/bin/sabyos-wine12-install"], timeout=1800)
        if rc != 0:
            pending.append("wine12")
            libcalamares.utils.warning(
                "Could not install Wine 12 (offline?). Install it later from sabyOS Store.")

    # 2. Remove the desktop environment and large components not ticked.
    if "desktop-plasma" not in desktops:
        libcalamares.utils.debug("sabyOS: removing KDE Plasma desktop (not selected)")
        _purge_if_installed(root, PLASMA_PURGE, timeout=900, auto_remove=False)
    if "desktop-lxde" not in desktops:
        libcalamares.utils.debug("sabyOS: removing LXDE desktop (not selected)")
        _purge_if_installed(root, LXDE_PURGE, timeout=900, auto_remove=False)

    if "wine" not in selected and "wine12" not in selected:
        libcalamares.utils.debug("sabyOS: removing Wine (not selected)")
        _purge_if_installed(root, WINE_PACKAGES, timeout=600)
        # Keep the Wine version manager scripts and its version list so the
        # Store Extensions tab can install Wine 11 or 12 later on this PC.
        for rel in (
            "opt/wine-stable", "opt/wine-devel", "opt/wine-versions",
            "etc/sabyos/wine-version",
            "usr/local/bin/wine", "usr/local/bin/wine64", "usr/local/bin/wine32",
            "usr/local/bin/winecfg", "usr/local/bin/wineboot",
            "usr/local/bin/wineserver", "usr/local/bin/winepath",
            "usr/local/bin/winetricks",
        ):
            _remove(root, rel)
        for pattern in (
            "usr/bin/wine*",
            "usr/share/applications/wine*.desktop",
            "usr/share/applications/sabyos-winecfg.desktop",
            "usr/share/applications/sabyos-windows-app.desktop",
            "usr/share/applications/sabyos-windows-app32.desktop",
        ):
            _remove_glob(root, pattern)
    else:
        # Keep Wine (Wine 12 still keeps Wine 11 as a fallback). Remove old
        # Debian Wine 8 packages if any remain.
        _purge_if_installed(root, ["wine", "wine64", "libwine"], timeout=300)

    # 2b. sabyOS Media viewer: keep the overlay files when ticked, remove
    # them when the user did not tick the item.
    if "mediaviewer" not in selected:
        libcalamares.utils.debug("sabyOS: removing sabyOS Media (not selected)")
        for rel in ("usr/local/bin/sabyos-media",
                    "usr/share/applications/sabyos-media.desktop"):
            _remove(root, rel)
        _remove_glob(root, "usr/share/icons/hicolor/*/apps/sabyos-media.png")

    # 2c. Debian 13 (Trixie) tools: a separate chroot in /opt/sabyos-debian13.
    # It has its own libc and packages, so it never touches the Debian 12
    # (bookworm) system libraries. Needs Internet; offline installs finish and
    # the user can run 'sudo sabyos-debian13 create' later.
    if "debian13" in selected:
        libcalamares.utils.debug("sabyOS: creating the Debian 13 (Trixie) tools environment")
        debootstrap_path = os.path.join(root.rstrip("/"), "usr/sbin/debootstrap")
        if not os.path.isfile(debootstrap_path):
            _apt(["update"], timeout=300)
            _apt(["install", "--no-install-recommends", "debootstrap"], timeout=900)
        rc = _target_call(["/usr/local/bin/sabyos-debian13", "create"], timeout=2700)
        if rc != 0:
            pending.append("debian13")
            libcalamares.utils.warning(
                "Could not create the Debian 13 tools environment (offline?). "
                "Run 'sudo sabyos-debian13 create' later.")
    else:
        _remove(root, "opt/sabyos-debian13")

    # 3. Keep the boot menu fast (2 seconds), similar to Windows, and keep
    # the Windows entry from os-prober for dual-boot systems.
    grub_default = os.path.join(root.rstrip("/"), "etc/default/grub")
    try:
        with open(grub_default, encoding="utf-8") as fh:
            lines = fh.read().splitlines()
        out = []
        seen_os_prober = False
        for line in lines:
            if line.startswith("GRUB_TIMEOUT="):
                line = "GRUB_TIMEOUT=2"
            if line.strip().startswith("GRUB_DISABLE_OS_PROBER="):
                line = "GRUB_DISABLE_OS_PROBER=false"
                seen_os_prober = True
            out.append(line)
        if not seen_os_prober:
            out.append("GRUB_DISABLE_OS_PROBER=false")
        with open(grub_default, "w", encoding="utf-8") as fh:
            fh.write("\n".join(out) + "\n")
    except OSError:
        pass
    _write(root, "etc/default/grub.d/sabyos-os-prober.cfg",
           "# Keep other operating systems (Windows) in the GRUB boot menu.\n"
           "GRUB_DISABLE_OS_PROBER=false\n")

    # 3a. Configure sudo password mode chosen on the installer check box page.
    # Hotfix 61: add an explicit rule for the desktop user (polkit without
    # local/active), so remote sessions such as Chrome Remote Desktop also
    # work without a password prompt.
    sudo_user = ""
    try:
        with open(os.path.join(root.rstrip("/"), "etc/passwd"), encoding="utf-8") as fh:
            for line in fh:
                parts = line.strip().split(":")
                if len(parts) < 7:
                    continue
                try:
                    uid = int(parts[2])
                except ValueError:
                    continue
                if 1000 <= uid < 60000 and parts[6] not in ("/usr/sbin/nologin", "/bin/false"):
                    sudo_user = parts[0]
                    break
    except OSError:
        pass
    nopasswd_sudoers = (
        "# sabyOS: password-free sudo for members of the sudo group.\n"
        "# Change this in System Settings > sabyOS Sudo Password or with:\n"
        "#   sudo sabyos-sudo-password on\n"
        "%sudo ALL=(ALL:ALL) NOPASSWD: ALL\n"
    )
    if sudo_user:
        nopasswd_sudoers += "%s ALL=(ALL:ALL) NOPASSWD: ALL\n" % sudo_user
    nopasswd_polkit = (
        "/* sabyOS: the desktop user and members of the sudo group can use admin apps\n"
        "   without a password. Remote desktop sessions count too.\n"
        "   Change this in System Settings > sabyOS Sudo Password or with:\n"
        "     sudo sabyos-sudo-password on */\n"
        "polkit.addRule(function(action, subject) {\n"
    )
    if sudo_user:
        nopasswd_polkit += (
            "    if (subject.user == \"%s\") {\n"
            "        return polkit.Result.YES;\n"
            "    }\n" % sudo_user
        )
    nopasswd_polkit += (
        "    if ((subject.isInGroup(\"sudo\") || subject.isInGroup(\"wheel\")) &&\n"
        "        subject.local && subject.active) {\n"
        "        return polkit.Result.YES;\n"
        "    }\n"
        "});\n"
    )
    if "sudo-password" in selected:
        _remove(root, "etc/sudoers.d/90-sabyos-nopasswd")
        _remove(root, "etc/polkit-1/rules.d/49-sabyos-nopasswd.rules")
        _remove(root, "etc/sabyos/sudo-password-user")
        _write(root, "etc/sabyos/sudo-password", "required\n")
        libcalamares.utils.debug("sabyOS: sudo will ask for the user password")
    else:
        _write(root, "etc/sudoers.d/90-sabyos-nopasswd", nopasswd_sudoers, 0o440)
        _write(root, "etc/polkit-1/rules.d/49-sabyos-nopasswd.rules", nopasswd_polkit, 0o644)
        _write(root, "etc/sabyos/sudo-password", "not-required\n")
        if sudo_user:
            _write(root, "etc/sabyos/sudo-password-user", sudo_user + "\n", 0o644)
        libcalamares.utils.debug("sabyOS: sudo and admin apps will not ask for a password")

    # 3a-2. Swap default: installed 4 GB (or smaller) PCs get a 2 GB disk swap
    # file. Larger PCs keep no swap. /swapfile uses disk space, not RAM.
    mem_kb = 0
    try:
        with open("/proc/meminfo", encoding="utf-8", errors="replace") as fh:
            for line in fh:
                if line.startswith("MemTotal:"):
                    mem_kb = int(line.split()[1])
                    break
    except (OSError, ValueError, IndexError):
        mem_kb = 0
    swap_mode = "file" if 0 < mem_kb <= 4194304 else "none"
    _write(
        root, "etc/sabyos/swap.conf",
        "# sabyOS swap settings. Change in sabyOS Settings > Swap memory.\n"
        "# 4 GB PCs get a 2 GB disk swap file by default so games have a safety buffer.\n"
        'SABYOS_SWAP_MODE="%s"\n'
        'SABYOS_SWAP_SIZE_MB="2048"\n'
        'SABYOS_SWAP_CHOICE="default"\n' % swap_mode,
        0o644,
    )
    if swap_mode == "file":
        fstab = os.path.join(root.rstrip("/"), "etc/fstab")
        try:
            with open(fstab, encoding="utf-8", errors="replace") as fh:
                fstab_text = fh.read()
        except OSError:
            fstab_text = ""
        has_swap = any(line.split()[:3] == ["/swapfile", "none", "swap"]
                       for line in fstab_text.splitlines() if line.strip())
        if not has_swap:
            try:
                with open(fstab, "w", encoding="utf-8") as fh:
                    fh.write(fstab_text.rstrip("\n") + "\n/swapfile none swap sw 0 0\n")
            except OSError:
                pass
    libcalamares.utils.debug("sabyOS: swap default %s (MemTotal %d kB)" % (swap_mode, mem_kb))

    # Standard writable sticky temp folders. Flatpak fails with
    # open(O_TMPFILE): Permission denied when /var/tmp is 0755.
    for rel in ("tmp", "var/tmp", "dev/shm"):
        path = os.path.join(root.rstrip("/"), rel)
        try:
            if os.path.isdir(path):
                os.chmod(path, 0o1777)
        except OSError:
            pass

    # 3b. Installed systems must not show the live password. Set a clean
    # message of the day and preselect the new user on the SDDM login screen.
    _write(
        root, "etc/motd",
        "   Welcome to sabyOS 1.6.0 (Green Bloom)\n\n"
        "   Update channel: sabyos-update --set-channel stable|beta\n"
        "   Updates:        sabyos-update --check / --apply / --rollback\n\n"
    )
    new_user = ""
    try:
        with open(os.path.join(root.rstrip("/"), "etc/passwd"), encoding="utf-8") as fh:
            for line in fh:
                parts = line.strip().split(":")
                if len(parts) < 7:
                    continue
                try:
                    uid = int(parts[2])
                except ValueError:
                    continue
                if 1000 <= uid < 60000 and parts[6] not in ("/usr/sbin/nologin", "/bin/false"):
                    new_user = parts[0]
                    break
    except OSError:
        pass
    if new_user:
        _write(root, "var/lib/sddm/state.conf",
               "[Last]\nSession=%s\nUser=%s\n" % (default_session, new_user))
        try:
            os.chmod(os.path.join(root.rstrip("/"), "var/lib/sddm/state.conf"), 0o644)
        except OSError:
            pass

    # 3c. Make sure the admin and app tools are installed. Fresh installs
    # from the ISO already have them. If a package is missing, install it now
    # with apt (best effort: an offline install still finishes).
    required_tools = (
        ("usr/bin/pkexec", ["pkexec", "polkitd"]),
        ("usr/bin/sudo", ["sudo"]),
        ("usr/bin/python3", ["python3"]),
        ("usr/bin/python3", ["python3-pyqt5"]),
        ("usr/lib/python3/dist-packages/PyQt5", ["python3-pyqt5"]),
        ("usr/bin/konsole", ["konsole"]),
        ("usr/bin/kdialog", ["kdialog"]),
        ("usr/bin/flatpak", ["flatpak"]),
        ("usr/bin/apt-get", ["apt"]),
        ("usr/bin/wget", ["wget"]),
        ("usr/bin/dolphin", ["dolphin"]),
        ("usr/bin/gnome-software", ["gnome-software", "gnome-software-plugin-flatpak"]),
        ("usr/bin/synaptic-pkexec", ["synaptic"]),
        ("usr/bin/apper", ["apper"]),
        ("usr/bin/pkcon", ["packagekit-tools", "packagekit"]),
    )
    missing_pkgs = []
    for rel, pkgs in required_tools:
        if not os.path.exists(os.path.join(root.rstrip("/"), rel)):
            for pkg in pkgs:
                if pkg not in missing_pkgs:
                    missing_pkgs.append(pkg)
    if missing_pkgs:
        libcalamares.utils.warning(
            "sabyOS: installing missing required tools: " + " ".join(missing_pkgs))
        _apt(["update"], timeout=180)
        rc = _apt(["install", "--no-install-recommends"] + missing_pkgs, timeout=600)
        if rc != 0:
            libcalamares.utils.warning(
                "Could not install required tools now: " + " ".join(missing_pkgs))
    else:
        libcalamares.utils.debug("sabyOS: all required admin and app tools are installed")

    # 3c-2. Register Firefox for x-www-browser / gnome-www-browser so links
    # open in LXDE, GTK apps and Wine.
    firefox = os.path.join(root.rstrip("/"), "opt/firefox-developer-edition/firefox")
    if os.path.isfile(firefox) and os.access(firefox, os.X_OK):
        for name in ("x-www-browser", "gnome-www-browser"):
            try:
                _target_call(["update-alternatives", "--install",
                              "/usr/bin/" + name, name,
                              "/opt/firefox-developer-edition/firefox", "200"],
                             timeout=60)
            except Exception as exc:
                libcalamares.utils.warning(
                    "sabyOS: could not set %s alternative: %s" % (name, exc))

    # 3d. Make sure the new user can access their files and admin tools.
    if new_user:
        try:
            import pwd as _pwd
            entry = _pwd.getpwnam(new_user)
            user_groups = []
            group_file = os.path.join(root.rstrip("/"), "etc/group")
            names_in_group = set()
            try:
                with open(group_file, encoding="utf-8", errors="replace") as fh:
                    for line in fh:
                        parts = line.strip().split(":")
                        if parts and len(parts) >= 3:
                            names_in_group.add(parts[0])
            except OSError:
                pass
            for g in ("sudo", "adm", "users", "audio", "video", "plugdev",
                      "netdev", "lpadmin", "scanner", "bluetooth", "cdrom",
                      "floppy", "dip"):
                if g in names_in_group and g != entry.pw_name:
                    user_groups.append(g)
            if user_groups:
                _target_call(["usermod", "-aG", ",".join(user_groups), new_user], timeout=60)
            if os.path.isdir(entry.pw_dir):
                _target_call(["chown", "-R", "%d:%d" % (entry.pw_uid, entry.pw_gid),
                              entry.pw_dir], timeout=120)
            libcalamares.utils.debug(
                "sabyOS: user %s has groups %s and owns %s" %
                (new_user, ",".join(user_groups), entry.pw_dir))
        except Exception as exc:
            libcalamares.utils.warning("sabyOS: could not finish user access setup: %s" % exc)

    # 4. Remove live-only files and clean package caches for a small install.
    # Keep /var/cache/debconf: without it, apt and dpkg break after install.
    for rel in (
        "etc/sudoers.d/90-sabyos-live",
        "etc/polkit-1/rules.d/49-sabyos-live.rules",
        "etc/xdg/autostart/calamares-desktop-icon.desktop",
        "etc/skel/Desktop/sabyos-installer.desktop",
        "usr/share/applications/sabyos-installer.desktop",
        "usr/share/applications/calamares.desktop",
        "usr/local/bin/sabyos-installer",
        "home/user",
    ):
        _remove(root, rel)
    for pattern in ("home/*/Desktop/sabyos-installer.desktop",
                    "home/*/Desktop/sabyos-windows-app.desktop",
                    "usr/share/icons/*/apps/sabyos-installer.png",
                    "usr/share/icons/*/*/apps/sabyos-installer.png"):
        _remove_glob(root, pattern)
    for rel in ("var/cache/apt/archives", "var/cache/apt", "var/lib/apt/lists",
                "var/cache/swcatalog", "var/cache/man", "var/log/installer"):
        _remove(root, rel)
    for d in ("var/cache/apt/archives/partial", "var/lib/apt/lists/partial",
              "var/cache/apt", "var/lib/apt/lists"):
        os.makedirs(os.path.join(root.rstrip("/"), d), exist_ok=True)
    _remove(root, "usr/share/man")
    _remove(root, "usr/share/info")
    _remove(root, "usr/share/gtk-doc")
    _remove(root, "usr/src")
    _remove(root, "usr/share/icons/Papirus")  # keep Papirus-Dark (the default)
    _remove(root, "workspace")
    _remove(root, "root/.bash_history")

    # Keep Debian copyright files, drop the rest of /usr/share/doc.
    doc_root = os.path.join(root.rstrip("/"), "usr/share/doc")
    if os.path.isdir(doc_root):
        for name in os.listdir(doc_root):
            folder = os.path.join(doc_root, name)
            if not os.path.isdir(folder):
                continue
            for child in os.listdir(folder):
                if child not in ("copyright", "changelog.Debian.gz"):
                    path = os.path.join(folder, child)
                    if os.path.isdir(path) and not os.path.islink(path):
                        shutil.rmtree(path, ignore_errors=True)
                    else:
                        try:
                            os.unlink(path)
                        except OSError:
                            pass

    if pending:
        _write(root, "etc/sabyos/pending-components", "\n".join(pending) + "\n")
    else:
        _remove(root, "etc/sabyos/pending-components")

    try:
        _shrink_installed(root)
    except Exception as exc:
        libcalamares.utils.warning("sabyOS: could not shrink the installed system: %s" % exc)

    _apt(["clean"], timeout=120)
    return None

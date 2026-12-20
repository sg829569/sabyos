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
}

WINE_PACKAGES = [
    "winehq-stable", "wine-stable", "wine-stable-amd64", "wine-stable-i386",
    "wine", "wine64", "libwine", "winetricks",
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


def _purge_if_installed(root, package_names, timeout=600):
    """Purge installed packages from a list. Missing names are ignored."""
    present = _installed_packages(root, package_names)
    if not present:
        return 0
    return _apt(["purge", "--auto-remove"] + present, timeout=timeout)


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
    package_map["sudo"] = "sudo-password"
    for pkg in choice_packages or []:
        if pkg in package_map:
            add(package_map[pkg])
    for item in choice_packagechooser or []:
        item = str(item).strip()
        if item in ("wine", "office", "gaming", "dev", "media", "sudo-password"):
            add(item)
    return selected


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

    # Remember the choice so the PnP helper and the update app can show it.
    _write(root, "etc/sabyos/installed-components", ",".join(selected) + "\n")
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

    # 2. Remove large components the user did not tick.
    if "wine" not in selected:
        libcalamares.utils.debug("sabyOS: removing Wine (not selected)")
        _purge_if_installed(root, WINE_PACKAGES, timeout=600)
        for rel in ("opt/wine-stable", "usr/local/bin/wine", "usr/local/bin/winetricks"):
            _remove(root, rel)
        for pattern in (
            "usr/bin/wine*",
            "usr/share/applications/wine*.desktop",
            "usr/share/applications/sabyos-winecfg.desktop",
            "usr/share/applications/sabyos-windows-app.desktop",
        ):
            _remove_glob(root, pattern)
    else:
        # Keep Wine, but remove the old Debian Wine 8 packages if any remain.
        _purge_if_installed(root, ["wine", "wine64", "libwine"], timeout=300)

    # 3. Keep the boot menu fast (3 seconds) and similar to Windows.
    grub_default = os.path.join(root.rstrip("/"), "etc/default/grub")
    try:
        with open(grub_default, encoding="utf-8") as fh:
            lines = fh.read().splitlines()
        out = []
        for line in lines:
            if line.startswith("GRUB_TIMEOUT="):
                line = "GRUB_TIMEOUT=3"
            out.append(line)
        with open(grub_default, "w", encoding="utf-8") as fh:
            fh.write("\n".join(out) + "\n")
    except OSError:
        pass

    # 3a. Configure sudo password mode chosen on the installer check box page.
    nopasswd_sudoers = (
        "# sabyOS: password-free sudo for members of the sudo group.\n"
        "# Change this in System Settings > sabyOS Sudo Password or with:\n"
        "#   sudo sabyos-sudo-password on\n"
        "%sudo ALL=(ALL:ALL) NOPASSWD: ALL\n"
    )
    nopasswd_polkit = (
        "/* sabyOS: members of the sudo group can use admin apps without a password.\n"
        "   Change this in System Settings > sabyOS Sudo Password or with:\n"
        "     sudo sabyos-sudo-password on */\n"
        "polkit.addRule(function(action, subject) {\n"
        "    if ((subject.isInGroup(\"sudo\") || subject.isInGroup(\"wheel\")) &&\n"
        "        subject.local && subject.active) {\n"
        "        return polkit.Result.YES;\n"
        "    }\n"
        "});\n"
    )
    if "sudo-password" in selected:
        _remove(root, "etc/sudoers.d/90-sabyos-nopasswd")
        _remove(root, "etc/polkit-1/rules.d/49-sabyos-nopasswd.rules")
        _write(root, "etc/sabyos/sudo-password", "required\n")
        libcalamares.utils.debug("sabyOS: sudo will ask for the user password")
    else:
        _write(root, "etc/sudoers.d/90-sabyos-nopasswd", nopasswd_sudoers, 0o440)
        _write(root, "etc/polkit-1/rules.d/49-sabyos-nopasswd.rules", nopasswd_polkit, 0o644)
        _write(root, "etc/sabyos/sudo-password", "not-required\n")
        libcalamares.utils.debug("sabyOS: sudo and admin apps will not ask for a password")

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
        "   Welcome to sabyOS 1.3.10 (Green Bloom)\n\n"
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
               "[Last]\nSession=plasma.desktop\nUser=%s\n" % new_user)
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
        ("usr/bin/dolphin", ["dolphin"]),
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

    _apt(["clean"], timeout=120)
    return None

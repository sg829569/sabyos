#!/usr/bin/env python3
"""sabyOS component job for Calamares.

Reads the packagechooser selection, installs the chosen optional apps, removes
the large components that were not chosen (for example Wine), and cleans up
the installed system so it stays small and has no live-only files.
"""
import os
import shutil

import libcalamares

# Packages installed when an item is ticked. Wine is already in the live
# image, so ticking "wine" only keeps it.
INSTALL = {
    "office": ["libreoffice-writer", "libreoffice-calc", "libreoffice-impress"],
    "gaming": ["steam", "gamemode", "mangohud"],
    "dev": ["build-essential", "git", "python3-pip", "python3-venv"],
    "media": ["vlc"],
}

# Packages removed when an item is not ticked.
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


def _write(root, relpath, text):
    path = os.path.join(root.rstrip("/") + "/" + relpath.lstrip("/"))
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8") as fh:
        fh.write(text)


def _remove(root, relpath):
    path = os.path.join(root.rstrip("/") + "/" + relpath.lstrip("/"))
    try:
        if os.path.isdir(path) and not os.path.islink(path):
            shutil.rmtree(path, ignore_errors=True)
        else:
            os.unlink(path)
    except OSError:
        pass


def run():
    root = libcalamares.globalstorage.value("rootMountPoint") or "/"
    raw = ""
    for key in ("packagechooser_packagechooser",
                "packagechooser_sabyos-components",
                "packagechooser"):
        value = libcalamares.globalstorage.value(key)
        if value:
            raw = value if isinstance(value, str) else ",".join(value)
            break
    selected = [item.strip() for item in raw.split(",") if item.strip()]
    libcalamares.utils.debug("sabyOS components selected: %r" % selected)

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

    # 2. Remove large components the user did not tick.
    if "wine" not in selected:
        libcalamares.utils.debug("sabyOS: removing Wine (not selected)")
        _apt(["purge", "--auto-remove"] + WINE_PACKAGES, timeout=600)
        _remove(root, "opt/wine-stable")
        _remove(root, "usr/local/bin/wine")
        _remove(root, "usr/local/bin/winetricks")
        for name in ("wine", "wine64", "wineboot", "winecfg", "wineconsole",
                     "winedbg", "winefile", "winemine", "winepath", "wineserver",
                     "winetricks", "msiexec", "notepad", "regedit", "regsvr32"):
            _remove(root, "usr/bin/" + name)
    else:
        # Keep Wine, but remove the old Debian Wine 8 packages if any remain.
        _apt(["purge", "wine", "wine64", "libwine"], timeout=300)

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

    # 4. Remove live-only files and clean package caches for a small install.
    for rel in (
        "etc/sudoers.d/90-sabyos-live",
        "etc/polkit-1/rules.d/49-sabyos-live.rules",
        "etc/xdg/autostart/calamares-desktop-icon.desktop",
        "home/user",
    ):
        _remove(root, rel)
    for rel in ("var/cache/apt/archives", "var/cache/apt", "var/lib/apt/lists",
                "var/cache/swcatalog", "var/cache/man", "var/cache/debconf"):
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

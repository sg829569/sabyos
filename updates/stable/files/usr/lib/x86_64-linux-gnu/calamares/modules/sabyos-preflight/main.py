#!/usr/bin/env python3
"""sabyOS pre-install safety checks for Calamares.

This job runs before the partition job, so it can stop the installer before
any disk is changed.

1. Windows protection: when "Erase disk" or "Replace a partition" is
   selected, it looks for a Windows installation on every disk (NTFS
   partitions with Windows or bootmgr, EFI system partitions with
   /EFI/Microsoft, and the Windows drive that sabyos-find-windows already
   mounted). If Windows is found, the job fails with an explanation and the
   disk is not touched. "Erase disk" is hidden by Calamares when a Windows
   partition is mounted, but "Replace a partition" stays available and can
   overwrite a Windows partition, so both choices are blocked.
2. Live system check: it tests the things that made earlier installs fail
   after partitioning: dpkg database, apt dependency check, simulated purge of
   the live packages, required tools, the running kernel and its modules,
   the amdgpu initramfs dependencies, Plymouth base themes and the live
   squashfs image.
"""
import json
import os
import shutil
import subprocess
import time

import libcalamares

ESP_PARTTYPE = "c12a7328-f81f-11d2-ba4b-00a0c93ec93b"
LIVE_PACKAGES = [
    "live-boot",
    "live-boot-initramfs-tools",
    "live-config",
    "live-config-systemd",
    "calamares-settings-debian",
]
REQUIRED_COMMANDS = [
    "update-initramfs",
    "update-grub",
    "grub-install",
    "unsquashfs",
    "rsync",
    "dpkg",
    "apt-get",
    "os-prober",
    "ntfsresize",
]
REQUIRED_EFI_COMMANDS = ["efibootmgr", "mkfs.vfat", "mcopy", "mmd"]
SEARCH_DIRS = ("/usr/sbin", "/sbin", "/usr/bin", "/bin",
               "/usr/local/sbin", "/usr/local/bin")
LIVE_SQUASHFS = "/run/live/medium/live/filesystem.squashfs"
LIVE_SQUASHFS_SIZE = "/run/live/medium/live/filesystem.size"
WINDOWS_DRIVE_MARKER = "/etc/sabyos/windows-drive"
RECOVERY_DIR = "/var/lib/sabyos/recovery"
BACKUP_KEEP = 12


def _command(name):
    """Find an executable by name, also in sbin when PATH is short."""
    if os.path.isabs(name):
        return name if os.path.isfile(name) and os.access(name, os.X_OK) else None
    found = shutil.which(name)
    if found:
        return found
    for folder in SEARCH_DIRS:
        path = os.path.join(folder, name)
        if os.path.isfile(path) and os.access(path, os.X_OK):
            return path
    return None


def _run(cmd, timeout=60):
    """Run a command without a terminal. Return (exit code, output text)."""
    env = dict(os.environ)
    env["LC_ALL"] = "C"
    try:
        proc = subprocess.run(cmd, input="", stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, text=True,
                              timeout=timeout, env=env)
        return proc.returncode, proc.stdout or ""
    except subprocess.TimeoutExpired:
        return 124, "timeout after %d seconds" % timeout
    except OSError as exc:
        return 127, str(exc)


def _short(text, limit=300):
    lines = [line.strip() for line in (text or "").splitlines() if line.strip()]
    out = " | ".join(lines[-3:]) if lines else "no output"
    if len(out) > limit:
        out = out[-limit:]
    return out


# ---------------------------------------------------------------------------
# Windows detection
# ---------------------------------------------------------------------------

def _lsblk_disks():
    lsblk = _command("lsblk")
    if not lsblk:
        return []
    rc, out = _run([lsblk, "-J", "-b", "-o",
                    "NAME,KNAME,PATH,TYPE,FSTYPE,PARTTYPE,LABEL,MOUNTPOINT"],
                   timeout=30)
    if rc != 0:
        return []
    try:
        data = json.loads(out)
    except ValueError:
        return []
    return [d for d in data.get("blockdevices", []) if d.get("type") == "disk"]


def _disk_partitions(disk):
    parts = []

    def walk(node):
        for child in node.get("children") or []:
            if child.get("type") == "part":
                parts.append(child)
            walk(child)

    walk(disk)
    return parts


def _part_path(part):
    path = part.get("path")
    if path:
        return path
    return "/dev/" + (part.get("kname") or part.get("name") or "")


def _ntfs_is_windows(path):
    """True when an NTFS root has Windows folders or boot files."""
    ntfsls = _command("ntfsls")
    if not ntfsls:
        return False
    rc, out = _run([ntfsls, "-f", "-p", "/", path], timeout=20)
    if rc != 0:
        return False
    names = set()
    for line in out.splitlines():
        name = line.strip().strip("/").lower()
        if name:
            names.add(name)
    for marker in ("windows", "bootmgr", "bootnxt", "program files",
                   "program files (x86)"):
        if marker in names:
            return True
    return False


def _fat_has_microsoft(path):
    """True when a FAT EFI system partition has /EFI/Microsoft."""
    mdir = _command("mdir")
    if not mdir:
        return False
    for target in ("::/EFI/Microsoft", "::/efi/microsoft", "::/EFI", "::/efi"):
        rc, out = _run([mdir, "-i", path, target], timeout=20)
        if rc != 0:
            continue
        if target.lower().endswith("microsoft"):
            return True
        if "microsoft" in out.lower():
            return True
    return False


def _windows_on_disk(disk):
    for part in _disk_partitions(disk):
        path = _part_path(part)
        if not path or not os.path.exists(path):
            continue
        fstype = (part.get("fstype") or "").lower()
        parttype = (part.get("parttype") or "").lower()
        label = (part.get("label") or "").lower()
        if fstype.startswith("ntfs") or fstype == "fuseblk":
            if _ntfs_is_windows(path):
                return True
        if fstype in ("vfat", "fat", "fat32", "msdos") and (
                parttype == ESP_PARTTYPE
                or label in ("efi", "esp", "system", "efi system partition")):
            if _fat_has_microsoft(path):
                return True
    return False


def find_windows_disks():
    """Return the paths of disks that have a Windows installation."""
    found = []
    seen = set()
    for disk in _lsblk_disks():
        name = disk.get("path") or disk.get("name") or "disk"
        if name in seen:
            continue
        try:
            if _windows_on_disk(disk):
                seen.add(name)
                found.append(name)
        except Exception as exc:
            libcalamares.utils.warning(
                "sabyOS preflight: Windows check on %s failed: %s" % (name, exc))
    return found


def _mounted_windows_drive():
    try:
        with open(WINDOWS_DRIVE_MARKER, encoding="utf-8", errors="replace") as fh:
            return fh.read().strip()
    except OSError:
        return ""


def _install_choice():
    try:
        choices = libcalamares.globalstorage.value("partitionChoices")
    except Exception:
        choices = None
    if isinstance(choices, dict):
        value = choices.get("install")
        if isinstance(value, str) and value.strip():
            return value.strip().lower()
    return ""


def windows_guard(choice):
    """Return an error tuple when a destructive choice would delete Windows."""
    if choice not in ("erase", "replace"):
        return None
    disks = find_windows_disks()
    mounted = _mounted_windows_drive()
    if not disks and not mounted:
        return None
    action = "Erase disk" if choice == "erase" else "Replace a partition"
    lines = [
        "sabyOS stopped the installation before it changed any disk. "
        "Your Windows installation and your files are still on the disk.",
        "",
        "You selected \"%s\", but this computer has Windows installed" % action
        + (" on: " + ", ".join(disks) if disks else "") + ".",
    ]
    if choice == "erase":
        lines.append("\"Erase disk\" deletes the whole selected disk, including "
                     "Windows and all files on it.")
    else:
        lines.append("\"Replace a partition\" formats the selected partition. "
                     "If that partition belongs to Windows, Windows and its "
                     "files are gone.")
    if mounted:
        lines.append("sabyOS mounted the Windows drive at: " + mounted)
    lines += [
        "",
        "How to continue:",
        "1. To keep Windows, close the installer and start it again. Choose "
        "\"Manual partitioning\" and create the sabyOS partitions in the free "
        "space without deleting the Windows partitions. If \"Install "
        "alongside\" is shown on the partitioning page, you can choose it too.",
        "2. If you really want to remove Windows, choose \"Manual partitioning\" "
        "and delete the Windows partitions there. You can see what you delete.",
        "3. If Windows is on a disk that sabyOS must not touch, shut down the "
        "PC, disconnect that disk, and start the installer again.",
    ]
    return ("Windows protection: no disk was changed", "\n".join(lines))


# ---------------------------------------------------------------------------
# Live system check
# ---------------------------------------------------------------------------

def _check_environment(problems):
    # 1. Package database and dependency check.
    dpkg = _command("dpkg") or "dpkg"
    rc, out = _run([dpkg, "--audit"], timeout=60)
    if rc != 0 or out.strip():
        problems.append("The package database is not clean (dpkg --audit): "
                        + _short(out))
    apt = _command("apt-get") or "apt-get"
    rc, out = _run([apt, "-o", "APT::Sandbox::User=root", "check"], timeout=120)
    if rc != 0:
        problems.append("The package manager check failed (apt-get check, "
                        "exit %d): %s" % (rc, _short(out)))

    # 2. Simulate the live package purge from the packages job. A failure here
    # used to stop the installation at the end, after the disk was erased.
    rc, out = _run(
        [apt, "-s", "-o", "APT::Sandbox::User=root",
         "-o", "Dpkg::Options::=--force-confdef",
         "-o", "Dpkg::Options::=--force-confold",
         "--purge", "-q", "-y", "remove"] + LIVE_PACKAGES,
        timeout=180)
    if rc != 0:
        problems.append("The live package removal test failed (apt-get remove, "
                        "exit %d): %s" % (rc, _short(out)))

    # 3. Tools that the installer jobs call.
    for name in REQUIRED_COMMANDS:
        if not _command(name):
            problems.append("The installer tool is missing: " + name)
    if os.path.isdir("/sys/firmware/efi"):
        for name in REQUIRED_EFI_COMMANDS:
            if not _command(name):
                problems.append("The EFI boot tool is missing: " + name)

    # 4. Running kernel, its module tree and dependency list.
    release = os.uname().release
    moddir = "/lib/modules/" + release
    if not os.path.isdir(moddir):
        problems.append("The kernel modules for the running kernel are missing: "
                        + moddir)
    elif not os.path.isfile(os.path.join(moddir, "modules.dep")):
        problems.append("The kernel module dependency list is missing: "
                        + os.path.join(moddir, "modules.dep"))
    if not os.path.isfile("/boot/vmlinuz-" + release):
        problems.append("The kernel image for the running kernel is missing: "
                        "/boot/vmlinuz-" + release)

    # 5. Modules loaded from the initramfs config (amdgpu for AMD laptops).
    wanted_modules = []
    try:
        with open("/etc/initramfs-tools/modules", encoding="utf-8",
                  errors="replace") as fh:
            for line in fh:
                line = line.split("#", 1)[0].strip()
                if line:
                    wanted_modules.append(line.split()[0])
    except OSError:
        pass
    if "amdgpu" not in wanted_modules:
        wanted_modules.append("amdgpu")
    modprobe = _command("modprobe")
    if not modprobe:
        problems.append("The modprobe tool is missing.")
    else:
        for mod in wanted_modules:
            rc, out = _run([modprobe, "--show-depends", mod], timeout=30)
            if rc != 0:
                problems.append(
                    "The kernel module %s for %s is missing or incomplete. "
                    "The initramfs would fail to boot: %s"
                    % (mod, release, _short(out)))
            elif mod == "amdgpu":
                needed = [name for name in ("amdgpu.ko", "drm_display_helper.ko",
                                            "cec.ko", "rc-core.ko")
                          if name not in out]
                if needed:
                    problems.append(
                        "The amdgpu module dependencies are incomplete (missing "
                        "%s). AMD graphics would fail to start." % ", ".join(needed))

    # 6. Plymouth base themes used by the Debian initramfs hook.
    for theme in ("details", "text"):
        path = "/usr/share/plymouth/themes/" + theme
        if not os.path.isdir(path):
            problems.append("A Plymouth theme needed by the initramfs hook is "
                            "missing: " + path)

    # 7. The live filesystem image that unpackfs copies to the target disk.
    if not os.path.isfile(LIVE_SQUASHFS):
        problems.append("The live filesystem image is missing: " + LIVE_SQUASHFS
                        + " (is the USB stick or ISO still connected?)")
    elif os.path.getsize(LIVE_SQUASHFS) <= 0:
        problems.append("The live filesystem image is empty: " + LIVE_SQUASHFS)
    elif os.path.isfile(LIVE_SQUASHFS_SIZE):
        expected = 0
        try:
            with open(LIVE_SQUASHFS_SIZE, encoding="utf-8") as fh:
                expected = int(fh.read().strip())
        except (OSError, ValueError):
            expected = 0
        actual = os.path.getsize(LIVE_SQUASHFS)
        if expected and expected != actual:
            problems.append(
                "The live filesystem image is incomplete (size %d, expected %d "
                "bytes). Write the sabyOS ISO to the USB stick again."
                % (actual, expected))


# ---------------------------------------------------------------------------
# Recovery backup before the partition job
# ---------------------------------------------------------------------------

def _is_live_medium(disk):
    for part in _disk_partitions(disk):
        mp = part.get("mountpoint") or ""
        if mp.startswith(("/run/live", "/lib/live", "/cdrom")):
            return True
        if (part.get("fstype") or "") == "iso9660":
            return True
    return False


def save_partition_backup(choice=""):
    """Save the partition table of every fixed disk (for sabyOS Recovery).

    A partition-table backup is not a file backup: it can put the partition
    entries back after a failed install, but files that a new filesystem
    overwrote are gone. sabyOS Recovery uses these backups to repair sabyOS
    and Windows after a failed install.
    """
    sfdisk = _command("sfdisk")
    sgdisk = _command("sgdisk")
    if not sfdisk:
        return None
    os.makedirs(RECOVERY_DIR, exist_ok=True)
    stamp = time.strftime("%Y%m%d-%H%M%S")
    folder = os.path.join(RECOVERY_DIR, stamp)
    suffix = 1
    while os.path.exists(folder):
        suffix += 1
        folder = os.path.join(RECOVERY_DIR, "%s-%d" % (stamp, suffix))
    os.makedirs(folder, exist_ok=True)
    manifest = {"format": 1, "time": time.strftime("%Y-%m-%d %H:%M:%S"),
                "reason": "pre-install", "install_choice": choice, "disks": []}
    for disk in _lsblk_disks():
        path = disk.get("path") or ""
        if not path or not os.path.exists(path) or _is_live_medium(disk):
            continue
        name = os.path.basename(path)
        entry = {"disk": path, "size": disk.get("size") or 0,
                 "pttype": disk.get("pttype") or "", "sfdisk": "", "sgdisk": "", "table": ""}
        rc, out = _run([sfdisk, "--dump", path], timeout=30)
        if rc == 0 and "label:" in out:
            dump = os.path.join(folder, name + ".sfdisk")
            with open(dump, "w", encoding="utf-8") as fh:
                fh.write(out)
            os.chmod(dump, 0o600)
            entry["sfdisk"] = os.path.basename(dump)
        rc, out = _run([sfdisk, "--list", path], timeout=30)
        if rc == 0:
            table = os.path.join(folder, name + "-table.txt")
            with open(table, "w", encoding="utf-8") as fh:
                fh.write(out)
            entry["table"] = os.path.basename(table)
        if sgdisk and (disk.get("pttype") or "") == "gpt":
            gpt = os.path.join(folder, name + ".gpt.bak")
            rc, _out = _run([sgdisk, "--backup=" + gpt, path], timeout=30)
            if rc == 0 and os.path.isfile(gpt):
                os.chmod(gpt, 0o600)
                entry["sgdisk"] = os.path.basename(gpt)
        manifest["disks"].append(entry)
    lsblk = _command("lsblk")
    if lsblk:
        rc, out = _run([lsblk, "-a", "-o", "NAME,KNAME,PATH,TYPE,SIZE,FSTYPE,LABEL,PARTTYPE,MOUNTPOINT"], timeout=30)
        if rc == 0:
            with open(os.path.join(folder, "lsblk.txt"), "w", encoding="utf-8") as fh:
                fh.write(out)
    efi = _command("efibootmgr")
    if efi and os.path.isdir("/sys/firmware/efi"):
        rc, out = _run([efi, "-v"], timeout=20)
        if rc == 0:
            with open(os.path.join(folder, "efibootmgr.txt"), "w", encoding="utf-8") as fh:
                fh.write(out)
    with open(os.path.join(folder, "backup.json"), "w", encoding="utf-8") as fh:
        json.dump(manifest, fh, indent=2)
        fh.write("\n")
    try:
        names = sorted(n for n in os.listdir(RECOVERY_DIR)
                       if os.path.isdir(os.path.join(RECOVERY_DIR, n))
                       and os.path.isfile(os.path.join(RECOVERY_DIR, n, "backup.json")))
        for old in names[:-BACKUP_KEEP]:
            shutil.rmtree(os.path.join(RECOVERY_DIR, old), ignore_errors=True)
    except OSError:
        pass
    return folder


def run():
    try:
        choice = _install_choice()
    except Exception:
        choice = ""
    libcalamares.utils.debug(
        "sabyOS preflight: install choice %r" % choice)

    try:
        guard = windows_guard(choice)
    except Exception as exc:
        libcalamares.utils.warning(
            "sabyOS preflight: Windows check failed: %s" % exc)
        guard = None
    if guard:
        return guard

    problems = []
    try:
        _check_environment(problems)
    except Exception as exc:
        problems.append("The pre-install check itself failed: %s" % exc)
    if problems:
        lines = ["sabyOS stopped the installation before it changed any disk. "
                 "This live system is not complete, so the installation would "
                 "fail or leave a broken system.", ""]
        lines += ["- " + item for item in problems]
        lines += [
            "",
            "Download the newest sabyOS ISO again, write it to the USB stick "
            "with dd or Rufus (DD mode), and start the installer again.",
        ]
        return ("sabyOS installer check failed: no disk was changed",
                "\n".join(lines))

    # Save the partition tables of all disks before the partition job changes
    # one. sabyOS Recovery can put them back (and repair Windows and sabyOS).
    try:
        folder = save_partition_backup(choice)
        if folder:
            libcalamares.utils.debug("sabyOS preflight: partition-table backup %s" % folder)
        else:
            libcalamares.utils.warning("sabyOS preflight: no partition-table backup was made")
    except Exception as exc:
        libcalamares.utils.warning("sabyOS preflight: backup failed: %s" % exc)

    libcalamares.utils.debug("sabyOS preflight: all checks passed")
    return None

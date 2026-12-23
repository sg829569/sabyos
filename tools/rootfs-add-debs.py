#!/usr/bin/env python3
"""Add Debian .deb files to an unpacked rootfs without chroot/root.

Usage: python3 tools/rootfs-add-debs.py ROOTFS DEB [DEB ...]

The files are extracted with dpkg-deb -x. Packages that are not installed yet
are also added to /var/lib/dpkg/status and /var/lib/dpkg/info, so dpkg-query,
apt and sabyos-pnp see them as installed. A package that is already installed
with the same version only gets its files restored (used to put back firmware
files removed by image trimming).
"""
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tempfile


def deb_field(deb, field):
    out = subprocess.check_output(["dpkg-deb", "-f", deb, field], text=True)
    return out.strip()


def deb_field_opt(deb, field):
    try:
        return deb_field(deb, field)
    except subprocess.CalledProcessError:
        return ""


def md5_file(path):
    digest = hashlib.md5()
    with open(path, "rb") as fh:
        for chunk in iter(lambda: fh.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def split_status(text):
    blocks = []
    for chunk in re.split(r"\n\s*\n", text.strip()):
        if chunk.strip():
            blocks.append(chunk.strip("\n"))
    return blocks


def parse_stanza(block):
    fields = {}
    current = None
    for line in block.splitlines():
        if line[:1] in (" ", "\t") and current:
            fields[current] += "\n" + line
        elif ":" in line:
            key, value = line.split(":", 1)
            current = key.strip()
            fields[current] = value.strip()
    return fields


def status_key(pkg, arch):
    # Multiarch packages have one stanza per architecture. Keying only by
    # package name made the i386 stanza overwrite the amd64 stanza.
    return (pkg, arch or "")


def status_packages(text):
    pkgs = {}
    for block in split_status(text):
        fields = parse_stanza(block)
        pkg = fields.get("Package")
        if pkg:
            pkgs[status_key(pkg, fields.get("Architecture", ""))] = block
    return pkgs


def file_list(deb, root):
    out = subprocess.check_output(["dpkg-deb", "-c", deb], text=True,
                                  errors="replace")
    paths = []
    for line in out.splitlines():
        parts = line.split(None, 5)
        if len(parts) < 6:
            continue
        rel = parts[5]
        if rel == "./":
            continue
        if rel.startswith("./"):
            rel = rel[2:]
        if not rel:
            continue
        path = "/" + rel.rstrip("/")
        if path != "/" and path not in paths:
            paths.append(path)
    return paths


def merge_tree(src, dst):
    """Merge an extracted package tree into root, following root symlinks.

    dpkg-deb -x run directly on a rootfs replaces merged-/usr symlinks
    (/lib -> usr/lib, /sbin -> usr/sbin) with real folders, so /sbin/init
    disappears and the image cannot boot. Extract into a temp folder first
    and copy through the rootfs symlinks instead.
    """
    for name in os.listdir(src):
        sp = os.path.join(src, name)
        dp = os.path.join(dst, name)
        if os.path.islink(sp):
            if os.path.lexists(dp):
                os.unlink(dp)
            os.symlink(os.readlink(sp), dp)
        elif os.path.isdir(sp):
            os.makedirs(dp, exist_ok=True)
            merge_tree(sp, dp)
        else:
            if os.path.islink(dp):
                os.unlink(dp)
            shutil.copy2(sp, dp)


def install_deb(root, deb, status_text, pkgs):
    pkg = deb_field(deb, "Package")
    ver = deb_field(deb, "Version")
    arch = deb_field_opt(deb, "Architecture")
    multi = deb_field_opt(deb, "Multi-Arch")
    key = status_key(pkg, arch)
    info_name = pkg + ":" + arch if multi == "same" and arch != "all" else pkg
    with tempfile.TemporaryDirectory() as extract_tmp:
        subprocess.run(["dpkg-deb", "-x", deb, extract_tmp], check=True)
        merge_tree(extract_tmp, root)
    existing = pkgs.get(key)
    if existing:
        fields = parse_stanza(existing)
        if (fields.get("Status") == "install ok installed"
                and fields.get("Version") == ver):
            print("restored files for %s %s (already installed)" % (pkg, ver))
            return status_text, pkgs
    with tempfile.TemporaryDirectory() as tmp:
        subprocess.run(["dpkg-deb", "-e", deb, tmp], check=True)
        control_path = os.path.join(tmp, "control")
        with open(control_path, encoding="utf-8", errors="replace") as fh:
            control = fh.read().strip("\n")
        lines = control.splitlines()
        rest = [line for line in lines if not line.startswith("Package:")]
        stanza_lines = ["Package: " + pkg, "Status: install ok installed"] + rest
        conffiles_path = os.path.join(tmp, "conffiles")
        conf_lines = []
        if os.path.isfile(conffiles_path):
            with open(conffiles_path, encoding="utf-8", errors="replace") as fh:
                for line in fh:
                    rel = line.strip()
                    if not rel:
                        continue
                    target = os.path.join(root, rel.lstrip("/"))
                    if os.path.isfile(target):
                        conf_lines.append(" %s %s" % (md5_file(target), rel))
        if conf_lines:
            stanza_lines += ["Conffiles:"] + conf_lines
        stanza = "\n".join(stanza_lines)
        info_dir = os.path.join(root, "var/lib/dpkg/info")
        os.makedirs(info_dir, exist_ok=True)
        with open(os.path.join(info_dir, info_name + ".list"), "w",
                  encoding="utf-8") as fh:
            for path in file_list(deb, root):
                fh.write(path + "\n")
        for name in ("md5sums", "conffiles", "shlibs", "symbols", "triggers"):
            src = os.path.join(tmp, name)
            if os.path.isfile(src):
                dst = os.path.join(info_dir, info_name + "." + name)
                shutil.copyfile(src, dst)
                os.chmod(dst, 0o644)
        for name in ("preinst", "postinst", "prerm", "postrm", "config"):
            src = os.path.join(tmp, name)
            if os.path.isfile(src):
                dst = os.path.join(info_dir, info_name + "." + name)
                shutil.copyfile(src, dst)
                os.chmod(dst, 0o755)
    pkgs[key] = stanza
    print("registered %s %s" % (pkg, ver))
    return status_text, pkgs


def main():
    if len(sys.argv) < 3:
        print(__doc__.strip())
        return 2
    root = os.path.abspath(sys.argv[1])
    status_path = os.path.join(root, "var/lib/dpkg/status")
    with open(status_path, encoding="utf-8", errors="replace") as fh:
        status_text = fh.read()
    pkgs = status_packages(status_text)
    for deb in sys.argv[2:]:
        status_text, pkgs = install_deb(root, deb, status_text, pkgs)
    ordered = [pkgs[k] for k in sorted(pkgs)]
    tmp = status_path + ".sabyos-tmp"
    with open(tmp, "w", encoding="utf-8") as fh:
        fh.write("\n\n".join(ordered) + "\n")
    os.chmod(tmp, 0o644)
    os.replace(tmp, status_path)
    print("updated %s (%d packages)" % (status_path, len(pkgs)))
    return 0


if __name__ == "__main__":
    sys.exit(main())

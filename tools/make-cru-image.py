#!/usr/bin/env python3
"""Make a sabyOS image for the Chromebook Recovery Utility (CRU).

The Chromebook Recovery Utility writes raw disk images to a USB stick. Its
"Use local image" menu (gear icon, top right) only shows files that end in
.bin (or a .zip that has one image file inside). It does not read .iso files
by their name.

A sabyOS ISO is already a raw hybrid disk image: the same bytes boot on BIOS
(ISOLINUX) and UEFI (GRUB) when they are written to a USB stick. This tool
makes a .bin copy of the ISO for the Recovery Utility, or a .zip with the
.bin inside. The bytes are never changed, so the .bin file has the same
SHA-256 as the ISO.

Usage:
  python3 tools/make-cru-image.py sabyOS-1.6.0-amd64.iso
      Write sabyOS-1.6.0-amd64.bin next to the ISO.
  python3 tools/make-cru-image.py sabyOS-1.6.0-amd64.iso --zip
      Also write sabyOS-1.6.0-amd64-cru.zip with the .bin inside
      (no compression: the ISO is already compressed, so this is fast).
  python3 tools/make-cru-image.py sabyOS-1.6.0-amd64.iso --link
      Make a hard link or symbolic link instead of a copy (same disk, fast).
  python3 tools/make-cru-image.py sabyOS-1.6.0-amd64.iso --out DIR
      Put the new files in DIR.
  python3 tools/make-cru-image.py --check sabyOS-1.6.0-amd64.bin
      Check that a file is a sabyOS hybrid BIOS/UEFI image.

Write the USB stick with the Recovery Utility:
  1. Install "Chromebook Recovery Utility" from the Chrome Web Store.
  2. Open it and click the gear icon (top right), then "Use local image".
  3. Choose the sabyOS .bin file (or the .zip file).
  4. Choose the USB stick (4 GB or larger) and click "Continue", then
     "Create now". All data on the USB stick is erased.
  5. On the Chromebook itself: turn on Developer Mode and press Ctrl+L at
     the boot screen (legacy boot), or use a Chromebook with UEFI firmware.
     On a normal PC: open the boot menu (F12, F9, Esc or F2 at start) and
     pick the USB stick. Choose "Start sabyOS" in the boot menu.

On a Chromebook you can also rename the ISO in the Files app (Downloads,
two-finger click or right click > Rename) so that its name ends in .bin.
You do not need this tool for that. The sabyOS GitHub release also has a
ready .bin file: sabyOS-1.6.0-amd64.bin (same bytes as the ISO).
"""
import argparse
import hashlib
import os
import shutil
import sys
import zipfile

ISO_SIG_OFFSET = 32769  # "CD001" (ISO 9660 primary volume descriptor)
GPT_SIG_OFFSET_FROM_END = 512


def sha256_file(path):
    digest = hashlib.sha256()
    with open(path, "rb") as fh:
        for chunk in iter(lambda: fh.read(4 * 1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def inspect_image(path):
    """Return a dict that says what kind of bootable image the file is."""
    info = {"path": path, "size": os.path.getsize(path), "iso9660": False,
            "mbr_boot": False, "gpt": False, "efi": False}
    with open(path, "rb") as fh:
        head = fh.read(512)
        info["mbr_boot"] = len(head) >= 512 and head[510:512] == b"\x55\xaa"
        fh.seek(ISO_SIG_OFFSET)
        info["iso9660"] = fh.read(5) == b"CD001"
        # A few well-known offsets: the EFI boot image is inside the ISO; also
        # look for the GPT header near the end (xorriso puts it before the
        # backup header at the last LBA).
        fh.seek(max(0, info["size"] - 1024 * 1024))
        tail = fh.read()
        info["gpt"] = b"EFI PART" in tail
    return info


def report(info):
    print("File:      %s" % info["path"])
    print("Size:      %s bytes (%.2f GB)" % (format(info["size"], ","), info["size"] / 1e9))
    print("BIOS boot: %s (MBR boot signature)" % ("yes" if info["mbr_boot"] else "no"))
    print("ISO 9660:  %s" % ("yes" if info["iso9660"] else "no"))
    print("GPT/UEFI:  %s" % ("yes, GPT header found" if info["gpt"] else "not found in the last 1 MB"))
    print("SHA-256:   %s" % sha256_file(info["path"]))


def is_hybrid_image(info):
    return info["size"] > 0 and info["iso9660"] and info["mbr_boot"] and info["gpt"]


def write_progress(src, dst):
    total = os.path.getsize(src)
    done = 0
    with open(src, "rb") as inp, open(dst, "wb") as out:
        while True:
            chunk = inp.read(8 * 1024 * 1024)
            if not chunk:
                break
            out.write(chunk)
            done += len(chunk)
            if total:
                print("\r  %3d%%  %.2f / %.2f GB" % (
                    int(done * 100 / total), done / 1e9, total / 1e9), end="", flush=True)
    print("")


def make_bin(iso, out_dir, use_link=False):
    base = os.path.basename(iso)
    root = base[:-4] if base.lower().endswith(".iso") else base
    out_dir = out_dir or os.path.dirname(os.path.abspath(iso))
    os.makedirs(out_dir, exist_ok=True)
    target = os.path.join(out_dir, root + ".bin")
    if os.path.abspath(target) == os.path.abspath(iso):
        print("The file already ends in .bin: %s" % iso)
        return target
    if os.path.exists(target):
        print("Already exists: %s" % target)
        if os.path.getsize(target) == os.path.getsize(iso) and sha256_file(target) == sha256_file(iso):
            print("It has the same bytes as the ISO. Keeping it.")
            return target
        print("It is different from the ISO. Replacing it.")
        os.unlink(target)
    if use_link:
        print("Linking %s -> %s" % (target, os.path.basename(iso)))
        try:
            os.link(iso, target)
            print("Hard link made (no extra disk space used).")
            return target
        except OSError:
            try:
                os.symlink(os.path.abspath(iso), target)
                print("Symbolic link made. Copy the real file to another PC if you move it.")
                return target
            except OSError:
                pass
    tmp = target + ".part"
    print("Writing %s from the ISO (the same bytes, no changes)..." % os.path.basename(target))
    write_progress(iso, tmp)
    os.replace(tmp, target)
    return target


def make_zip(bin_path):
    base = os.path.basename(bin_path)
    root = base[:-4] if base.lower().endswith(".bin") else base
    zip_path = os.path.join(os.path.dirname(bin_path), root + "-cru.zip")
    if os.path.exists(zip_path):
        os.unlink(zip_path)
    tmp = zip_path + ".part"
    print("Writing %s (no compression)..." % os.path.basename(zip_path))
    with zipfile.ZipFile(tmp, "w", zipfile.ZIP_STORED, allowZip64=True) as zf:
        zf.write(bin_path, arcname=base)
    os.replace(tmp, zip_path)
    return zip_path


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Make a .bin (or .zip) image for the Chromebook Recovery Utility from the sabyOS ISO.")
    parser.add_argument("iso", nargs="?", help="sabyOS ISO file (or a .bin file with --check)")
    parser.add_argument("--zip", action="store_true", help="also write a .zip with the .bin inside")
    parser.add_argument("--link", action="store_true", help="use a link instead of a copy for the .bin")
    parser.add_argument("--out", metavar="DIR", help="folder for the new files")
    parser.add_argument("--check", metavar="FILE", help="check a .bin/.iso file and exit")
    args = parser.parse_args(argv)

    if args.check:
        path = args.check
        if not os.path.isfile(path):
            print("File not found: %s" % path)
            return 1
        info = inspect_image(path)
        report(info)
        if not path.lower().endswith(".bin"):
            print("Note: the Recovery Utility only shows .bin files. Rename it or run this tool to make a .bin copy.")
        if not is_hybrid_image(info):
            print("This is not a sabyOS hybrid BIOS/UEFI image (ISO 9660 + MBR + GPT were not all found).")
            return 1
        print("OK: this is a sabyOS hybrid BIOS/UEFI image. It works as a CRU .bin file.")
        return 0

    if not args.iso:
        parser.print_help()
        return 2
    iso = args.iso
    if not os.path.isfile(iso):
        print("File not found: %s" % iso)
        return 1
    info = inspect_image(iso)
    report(info)
    if not is_hybrid_image(info):
        print("This file is not a sabyOS hybrid BIOS/UEFI ISO (ISO 9660 + MBR + GPT were not all found).")
        return 1
    bin_path = make_bin(iso, args.out, use_link=args.link)
    print("CRU image ready: %s" % bin_path)
    if args.zip:
        zip_path = make_zip(bin_path)
        print("CRU zip ready:   %s" % zip_path)
    print("")
    print("In the Chromebook Recovery Utility: gear icon > Use local image > choose the .bin file")
    print("(or the .zip) > choose the USB stick > Continue > Create now.")
    return 0


if __name__ == "__main__":
    sys.exit(main())

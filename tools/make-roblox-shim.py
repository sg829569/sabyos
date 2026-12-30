#!/usr/bin/env python3
"""Build the sabyOS Roblox-to-Sober shim (roblox-sober-shim.exe).

Funkstrap (Windows, Wine) starts
  <prefix>/drive_c/users/<user>/AppData/Local/Roblox/Versions/<version>/RobloxPlayerBeta.exe
and waits 15 seconds for a new *.log file in .../Roblox/logs. Real Roblox
cannot run under Wine (Hyperion anti-cheat), so Funkstrap showed
"Roblox failed to launch.".

sabyos-roblox-sober replaces RobloxPlayerBeta.exe with this small Windows PE
program (the real file is kept as RobloxPlayerBeta.exe.sabyos-orig). The shim
writes ...\\Roblox\\logs\\sabyos-sober.log and starts
/usr/local/bin/sabyos-roblox-sober launch with Wine's start.exe /unix.
That helper starts Sober (Flatpak org.vinegarhq.Sober), the Linux Roblox
runtime, so the Funkstrap Play button starts real Roblox.

No Windows compiler is needed: this script writes the PE32+ file by hand.
It imports only kernel32: GetModuleFileNameA, lstrcatA, CreateFileA,
WriteFile, CloseHandle, WinExec and ExitProcess.

Usage: python3 tools/make-roblox-shim.py [OUTPUT.exe]
       (default: overlay/usr/share/sabyos/roblox-sober-shim.exe)
"""
import os
import struct
import sys

IMAGE_BASE = 0x140000000
TEXT_RVA = 0x1000
DATA_RVA = 0x2000
HEADER_SIZE = 0x400
SECTION_RAW = 0x400

LAUNCH_CMD = ("C:\\windows\\system32\\start.exe /unix "
              "/usr/local/bin/sabyos-roblox-sober launch")
LOG_SUFFIX = "\\..\\..\\logs\\sabyos-sober.log"
LOG_TEXT = "sabyOS: Roblox started through Sober (Linux runtime).\n"

IMPORTS = (
    "GetModuleFileNameA",   # 0
    "lstrcatA",             # 1
    "CreateFileA",          # 2
    "WriteFile",            # 3
    "CloseHandle",          # 4
    "WinExec",              # 5
    "ExitProcess",          # 6
)


def align_up(value, alignment):
    return (value + alignment - 1) // alignment * alignment


def build_data():
    """Return (bytes for .data, dict of RVA labels)."""
    labels = {}
    blobs = []

    def add(name, data, align=1):
        off = align_up(len(blobs_data), align)
        blobs_data.extend(b"\x00" * (off - len(blobs_data)))
        labels[name] = DATA_RVA + off
        blobs_data.extend(data)
        labels[name + "_end"] = DATA_RVA + len(blobs_data)

    blobs_data = bytearray()
    add("path_buf", b"\x00" * 520, 8)
    add("log_text", LOG_TEXT.encode("ascii") + b"\x00", 1)
    add("cmd", LAUNCH_CMD.encode("ascii") + b"\x00", 1)
    add("suffix", LOG_SUFFIX.encode("ascii") + b"\x00", 1)
    add("dll_name", b"KERNEL32.dll\x00", 1)

    hint_names = bytearray()
    hint_rvas = []
    hint_base = align_up(len(blobs_data), 2)
    for name in IMPORTS:
        off = align_up(len(hint_names), 2)
        hint_names.extend(b"\x00" * (off - len(hint_names)))
        hint_rvas.append(DATA_RVA + hint_base + off)
        hint_names.extend(b"\x00\x00" + name.encode("ascii") + b"\x00")
    add("hint_names", bytes(hint_names), 2)

    # IAT (filled by the loader) and ILT (same thunk values before loading).
    add("iat", b"".join(struct.pack("<Q", rva) for rva in hint_rvas)
        + struct.pack("<Q", 0), 8)
    add("ilt", b"".join(struct.pack("<Q", rva) for rva in hint_rvas)
        + struct.pack("<Q", 0), 8)

    # Import directory table: one descriptor + null terminator.
    desc = struct.pack("<IIIII", labels["ilt"], 0, 0, labels["dll_name"],
                       labels["iat"])
    add("import_dir", desc + b"\x00" * 20, 4)

    add("written", b"\x00" * 8, 8)
    add("handle", b"\x00" * 8, 8)
    if len(blobs_data) > SECTION_RAW:
        raise SystemExit("shim .data is too large: %d bytes" % len(blobs_data))
    blobs_data.extend(b"\x00" * (SECTION_RAW - len(blobs_data)))
    return bytes(blobs_data), labels


def build_text(labels):
    code = bytearray()
    fixups = []  # (offset_of_disp32, target_rva)

    def emit(data):
        code.extend(data)

    def lea(reg_opcode, target_rva):
        # reg_opcode: 0x0d = rcx, 0x15 = rdx, 0x05 = rax etc. (48 8D /r)
        emit(bytes([0x48, 0x8D, reg_opcode, 0, 0, 0, 0]))
        fixups.append((len(code) - 4, target_rva))

    def call_iat(target_rva):
        emit(b"\xFF\x15\x00\x00\x00\x00")
        fixups.append((len(code) - 4, target_rva))

    def mov_r8d(value):
        emit(b"\x41\xB8" + struct.pack("<I", value))

    def mov_qword_rsp(offset, value):
        emit(b"\x48\xC7\x44\x24" + bytes([offset]) + struct.pack("<I", value))

    iat = labels["iat"]
    slot = 8

    emit(b"\x48\x83\xEC\x58")                    # sub rsp, 0x58
    # GetModuleFileNameA(NULL, path_buf, 260)
    emit(b"\x31\xC9")                            # xor ecx, ecx
    lea(0x15, labels["path_buf"])                # lea rdx, [rip+path_buf]
    mov_r8d(260)
    call_iat(iat + 0 * slot)
    # Cut the file name: find the last '\\' in path_buf and end the string
    # there, so the suffix goes from the version folder to ..\..\logs.
    emit(b"\x41\x89\xC2")                        # mov r10d, eax (length)
    emit(b"\x4C\x8D\x15\x00\x00\x00\x00")        # lea r10? no: rdx below
    code[-7:] = b"\x48\x8D\x15\x00\x00\x00\x00"  # lea rdx, [rip+path_buf]
    fixups.append((len(code) - 4, labels["path_buf"]))
    emit(b"\x4D\x85\xD2")                        # test r10, r10
    emit(b"\x74\x18")                            # jz done (patched below)
    jz_pos = len(code) - 1
    loop_pos = len(code)
    emit(b"\x49\xFF\xCA")                        # dec r10
    emit(b"\x42\x80\x3C\x12\x5C")                # cmp byte [rdx+r10], '\\'
    emit(b"\x74\x06")                            # je found (patched below)
    je_cut_pos = len(code) - 1
    emit(b"\x4D\x85\xD2")                        # test r10, r10
    emit(b"\x75\x00")                            # jnz loop (patched below)
    jnz_pos = len(code) - 1
    emit(b"\xEB\x00")                            # jmp done (patched below)
    jmp_done_pos = len(code) - 1
    found_pos = len(code)
    emit(b"\x42\xC6\x04\x12\x00")                # mov byte [rdx+r10], 0
    done_pos = len(code)
    code[jz_pos] = (done_pos - (jz_pos + 1)) & 0xFF
    code[je_cut_pos] = (found_pos - (je_cut_pos + 1)) & 0xFF
    code[jnz_pos] = (loop_pos - (jnz_pos + 1)) & 0xFF
    code[jmp_done_pos] = (done_pos - (jmp_done_pos + 1)) & 0xFF
    # lstrcatA(path_buf, suffix)
    lea(0x0D, labels["path_buf"])                # lea rcx, [rip+path_buf]
    lea(0x15, labels["suffix"])                  # lea rdx, [rip+suffix]
    call_iat(iat + 1 * slot)
    # CreateFileA(path_buf, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
    #             FILE_ATTRIBUTE_NORMAL, NULL)
    lea(0x0D, labels["path_buf"])
    emit(b"\xBA\x00\x00\x00\x40")                # mov edx, 0x40000000
    emit(b"\x45\x31\xC0")                        # xor r8d, r8d
    emit(b"\x45\x31\xC9")                        # xor r9d, r9d
    mov_qword_rsp(0x20, 2)                       # CREATE_ALWAYS
    mov_qword_rsp(0x28, 0x80)                    # FILE_ATTRIBUTE_NORMAL
    mov_qword_rsp(0x30, 0)                       # hTemplateFile = NULL
    call_iat(iat + 2 * slot)
    # if (h != INVALID_HANDLE_VALUE && h != 0) { write; close; }
    emit(b"\x48\x83\xF8\xFF")                    # cmp rax, -1
    emit(b"\x74\x00")                            # je skip (patched below)
    je_pos = len(code) - 1
    emit(b"\x48\x89\x05\x00\x00\x00\x00")        # mov [rip+handle], rax
    fixups.append((len(code) - 4, labels["handle"]))
    emit(b"\x48\x8B\xC8")                        # mov rcx, rax
    lea(0x15, labels["log_text"])                # lea rdx, [rip+log_text]
    mov_r8d(len(LOG_TEXT))
    lea(0x0D, labels["written"])                 # lea rcx? no: r9 = written
    # Replace the last lea with the r9 form: 4C 8D 0D disp32
    code[-7:] = b"\x4C\x8D\x0D\x00\x00\x00\x00"
    fixups.pop()
    fixups.append((len(code) - 4, labels["written"]))
    mov_qword_rsp(0x20, 0)                       # lpOverlapped = NULL
    call_iat(iat + 3 * slot)                     # WriteFile
    emit(b"\x48\x8B\x0D\x00\x00\x00\x00")        # mov rcx, [rip+handle]
    fixups.append((len(code) - 4, labels["handle"]))
    call_iat(iat + 4 * slot)                     # CloseHandle
    skip_pos = len(code)
    code[je_pos] = (skip_pos - (je_pos + 1)) & 0xFF  # je rel8
    # WinExec(cmd, SW_HIDE)
    lea(0x0D, labels["cmd"])                     # lea rcx, [rip+cmd]
    emit(b"\x31\xD2")                            # xor edx, edx
    call_iat(iat + 5 * slot)                     # WinExec
    # ExitProcess(0)
    emit(b"\x31\xC9")                            # xor ecx, ecx
    call_iat(iat + 6 * slot)                     # ExitProcess
    emit(b"\xCC" * 8)

    for off, target in fixups:
        insn_end = off + 4
        disp = target - (TEXT_RVA + insn_end)
        struct.pack_into("<i", code, off, disp)
    if len(code) > SECTION_RAW:
        raise SystemExit("shim .text is too large: %d bytes" % len(code))
    code.extend(b"\x00" * (SECTION_RAW - len(code)))
    return bytes(code)


def build_pe():
    data, labels = build_data()
    text = build_text(labels)
    out = bytearray(HEADER_SIZE + SECTION_RAW + SECTION_RAW)

    # DOS header
    out[0:2] = b"MZ"
    struct.pack_into("<I", out, 0x3C, 0x80)
    # PE signature + COFF header
    pe = 0x80
    out[pe:pe + 4] = b"PE\x00\x00"
    coff = struct.pack(
        "<HHIIIHH",
        0x8664,   # Machine: AMD64
        2,        # NumberOfSections
        0,        # TimeDateStamp
        0,        # PointerToSymbolTable
        0,        # NumberOfSymbols
        0xF0,     # SizeOfOptionalHeader (PE32+)
        0x0022,   # Characteristics: EXECUTABLE_IMAGE | LARGE_ADDRESS_AWARE
    )
    out[pe + 4:pe + 24] = coff

    # Optional header (PE32+), 240 bytes
    opt = bytearray()
    opt += struct.pack("<HBBIIIII", 0x20B, 14, 0, SECTION_RAW, SECTION_RAW,
                       0, TEXT_RVA, TEXT_RVA)
    opt += struct.pack("<Q", IMAGE_BASE)
    opt += struct.pack("<II", 0x1000, 0x200)          # Section/File alignment
    opt += struct.pack("<HHHHHH", 6, 1, 0, 0, 6, 1)   # OS/image/subsystem ver
    opt += struct.pack("<I", 0)                       # Win32VersionValue
    opt += struct.pack("<III", 0x3000, HEADER_SIZE, 0)  # Image size, headers, checksum
    opt += struct.pack("<HH", 2, 0)                   # Subsystem GUI, DllChars=0
    opt += struct.pack("<QQQQ", 0x100000, 0x1000, 0x100000, 0x1000)
    opt += struct.pack("<II", 0, 16)                  # LoaderFlags, RvaAndSizes
    dirs = [(0, 0)] * 16
    dirs[1] = (labels["import_dir"], 40)
    dirs[12] = (labels["iat"], 8 * (len(IMPORTS) + 1))
    for rva, size in dirs:
        opt += struct.pack("<II", rva, size)
    assert len(opt) == 240, len(opt)
    out[pe + 24:pe + 24 + 240] = opt
    sec_off = pe + 24 + 240
    text_sec = struct.pack("<8sIIIIIIHHI", b".text\x00\x00\x00", SECTION_RAW,
                           TEXT_RVA, SECTION_RAW, 0x400, 0, 0, 0, 0, 0x60000020)
    data_sec = struct.pack("<8sIIIIIIHHI", b".data\x00\x00\x00", SECTION_RAW,
                           DATA_RVA, SECTION_RAW, 0x800, 0, 0, 0, 0, 0xC0000040)
    out[sec_off:sec_off + 40] = text_sec
    out[sec_off + 40:sec_off + 80] = data_sec
    out[0x400:0x400 + SECTION_RAW] = text
    out[0x800:0x800 + SECTION_RAW] = data
    return bytes(out)


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    default = os.path.join(here, "..", "overlay", "usr", "share", "sabyos",
                           "roblox-sober-shim.exe")
    out_path = sys.argv[1] if len(sys.argv) > 1 else default
    out_path = os.path.abspath(out_path)
    blob = build_pe()
    os.makedirs(os.path.dirname(out_path), exist_ok=True)
    with open(out_path, "wb") as fh:
        fh.write(blob)
    os.chmod(out_path, 0o644)
    print("wrote %s (%d bytes)" % (out_path, len(blob)))


if __name__ == "__main__":
    main()

// Build the sabyOS Roblox-to-Sober shim (roblox-sober-shim.exe).
// C++ port of tools/make-roblox-shim.py (no Python needed).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;

static const uint64_t IMAGE_BASE = 0x140000000ULL;
static const uint32_t TEXT_RVA = 0x1000;
static const uint32_t DATA_RVA = 0x2000;
static const uint32_t HEADER_SIZE = 0x400;
static const uint32_t SECTION_RAW = 0x600;

static const char *LAUNCH_CMD =
    "C:\\windows\\system32\\start.exe /unix "
    "/usr/local/bin/sabyos-roblox-sober launch";
static const char *ENV_NAME = "LOCALAPPDATA";
static const char *LOG_PREFIX = "\\Roblox\\logs\\sabyos-sober-";
static const char *LOG_EXT = ".log";
static const char *FALLBACK_PREFIX = "\\..\\..\\logs\\sabyos-sober-";
static const char *LOG_TEXT = "sabyOS: Roblox started through Sober (Linux runtime).\n";

static const char *IMPORTS[] = {
    "GetModuleFileNameA",
    "GetEnvironmentVariableA",
    "GetCurrentProcessId",
    "lstrcatA",
    "CreateFileA",
    "WriteFile",
    "CloseHandle",
    "WinExec",
    "ExitProcess",
};
static const int NIMPORTS = 9;

static uint32_t align_up(uint32_t value, uint32_t alignment) {
    return (value + alignment - 1) / alignment * alignment;
}

static void append32(Bytes &b, uint32_t v) {
    b.push_back((uint8_t)(v & 0xff));
    b.push_back((uint8_t)((v >> 8) & 0xff));
    b.push_back((uint8_t)((v >> 16) & 0xff));
    b.push_back((uint8_t)((v >> 24) & 0xff));
}

static void append64(Bytes &b, uint64_t v) {
    append32(b, (uint32_t)(v & 0xffffffffULL));
    append32(b, (uint32_t)(v >> 32));
}

static void put32(Bytes &b, size_t off, uint32_t v) {
    b[off] = (uint8_t)(v & 0xff);
    b[off + 1] = (uint8_t)((v >> 8) & 0xff);
    b[off + 2] = (uint8_t)((v >> 16) & 0xff);
    b[off + 3] = (uint8_t)((v >> 24) & 0xff);
}

static bool build_data(Bytes &blobs, std::map<std::string, uint32_t> &labels) {
    blobs.clear();
    labels.clear();
    auto add = [&](const std::string &name, const Bytes &data, uint32_t align) {
        uint32_t off = align_up((uint32_t)blobs.size(), align);
        blobs.resize(off, 0);
        labels[name] = DATA_RVA + off;
        blobs.insert(blobs.end(), data.begin(), data.end());
        labels[name + "_end"] = DATA_RVA + (uint32_t)blobs.size();
    };
    auto add_str = [&](const std::string &name, const char *text, uint32_t align) {
        Bytes d(text, text + std::strlen(text));
        d.push_back(0);
        add(name, d, align);
    };

    add("path_buf", Bytes(260, 0), 8);
    add("env_buf", Bytes(260, 0), 8);
    add("pid_hex", Bytes(16, 0), 8);
    add_str("log_text", LOG_TEXT, 1);
    add_str("log_prefix", LOG_PREFIX, 1);
    add_str("log_ext", LOG_EXT, 1);
    add_str("fallback_prefix", FALLBACK_PREFIX, 1);
    add_str("env_name", ENV_NAME, 1);
    add_str("cmd", LAUNCH_CMD, 1);
    add_str("dll_name", "KERNEL32.dll", 1);

    Bytes hint_names;
    std::vector<uint32_t> hint_rvas;
    uint32_t hint_base = align_up((uint32_t)blobs.size(), 2);
    for (int i = 0; i < NIMPORTS; ++i) {
        uint32_t off = align_up((uint32_t)hint_names.size(), 2);
        hint_names.resize(off, 0);
        hint_rvas.push_back(DATA_RVA + hint_base + off);
        hint_names.push_back(0);
        hint_names.push_back(0);
        const char *name = IMPORTS[i];
        hint_names.insert(hint_names.end(), name, name + std::strlen(name));
        hint_names.push_back(0);
    }
    add("hint_names", hint_names, 2);

    Bytes iat;
    for (uint32_t rva : hint_rvas) append64(iat, rva);
    append64(iat, 0);
    add("iat", iat, 8);
    add("ilt", iat, 8);

    Bytes desc;
    append32(desc, labels["ilt"]);
    append32(desc, 0);
    append32(desc, 0);
    append32(desc, labels["dll_name"]);
    append32(desc, labels["iat"]);
    desc.resize(40, 0);
    add("import_dir", desc, 4);

    add("written", Bytes(8, 0), 8);
    add("handle", Bytes(8, 0), 8);
    if (blobs.size() > SECTION_RAW) {
        std::fprintf(stderr, "shim .data is too large: %zu bytes\n", blobs.size());
        return false;
    }
    blobs.resize(SECTION_RAW, 0);
    return true;
}

struct Code {
    Bytes code;
    std::vector<std::pair<size_t, uint32_t>> fixups;

    void emit(std::initializer_list<uint8_t> data) {
        code.insert(code.end(), data.begin(), data.end());
    }
    void lea(uint8_t reg_opcode, uint32_t target) {
        emit({0x48, 0x8D, reg_opcode, 0, 0, 0, 0});
        fixups.push_back({code.size() - 4, target});
    }
    void call_iat(uint32_t target) {
        emit({0xFF, 0x15, 0x00, 0x00, 0x00, 0x00});
        fixups.push_back({code.size() - 4, target});
    }
    void mov_r8d(uint32_t value) {
        emit({0x41, 0xB8});
        append32(code, value);
    }
    void mov_qword_rsp(uint8_t offset, uint32_t value) {
        emit({0x48, 0xC7, 0x44, 0x24, offset});
        append32(code, value);
    }
};

static bool build_text(const std::map<std::string, uint32_t> &labels, Bytes &out) {
    Code c;
    auto labels_at = [&](const char *name) { return labels.at(name); };
    uint32_t iat = labels_at("iat");
    const uint32_t slot = 8;
    auto I = [&](int n) { return iat + (uint32_t)n * slot; };

    c.emit({0x48, 0x83, 0xEC, 0x58});

    c.call_iat(I(2));
    c.lea(0x15, labels_at("pid_hex"));
    c.emit({0xB9, 0x08, 0x00, 0x00, 0x00});
    size_t hex_loop = c.code.size();
    c.emit({0xC1, 0xC0, 0x04});
    c.emit({0x41, 0x89, 0xC0});
    c.emit({0x41, 0x83, 0xE0, 0x0F});
    c.emit({0x41, 0x83, 0xC0, 0x30});
    c.emit({0x41, 0x83, 0xF8, 0x39});
    size_t jbe_pos = c.code.size();
    c.emit({0x76, 0x00});
    c.emit({0x41, 0x83, 0xC0, 0x07});
    size_t store_pos = c.code.size();
    c.emit({0x44, 0x88, 0x02});
    c.emit({0x48, 0xFF, 0xC2});
    c.emit({0xFF, 0xC9});
    size_t jnz_pos = c.code.size();
    c.emit({0x75, 0x00});
    c.emit({0xC6, 0x02, 0x00});
    c.code[jbe_pos + 1] = (uint8_t)((store_pos - (jbe_pos + 2)) & 0xFF);
    c.code[jnz_pos + 1] = (uint8_t)((hex_loop - (jnz_pos + 2)) & 0xFF);

    c.lea(0x0D, labels_at("env_name"));
    c.lea(0x15, labels_at("env_buf"));
    c.mov_r8d(260);
    c.call_iat(I(1));
    c.emit({0x85, 0xC0});
    size_t jz_env_pos = c.code.size();
    c.emit({0x0F, 0x84, 0x00, 0x00, 0x00, 0x00});
    c.lea(0x0D, labels_at("path_buf"));
    c.emit({0xC6, 0x01, 0x00});
    c.lea(0x0D, labels_at("path_buf"));
    c.lea(0x15, labels_at("env_buf"));
    c.call_iat(I(3));
    c.lea(0x0D, labels_at("path_buf"));
    c.lea(0x15, labels_at("log_prefix"));
    c.call_iat(I(3));
    size_t jmp_env_pos = c.code.size();
    c.emit({0xE9, 0x00, 0x00, 0x00, 0x00});

    size_t fallback_pos = c.code.size();
    c.emit({0x31, 0xC9});
    c.lea(0x15, labels_at("path_buf"));
    c.mov_r8d(260);
    c.call_iat(I(0));
    c.emit({0x41, 0x89, 0xC2});
    c.lea(0x15, labels_at("path_buf"));
    c.emit({0x4D, 0x85, 0xD2});
    c.emit({0x74, 0x00});
    size_t jz_done_pos = c.code.size() - 1;
    size_t loop_pos = c.code.size();
    c.emit({0x49, 0xFF, 0xCA});
    c.emit({0x42, 0x80, 0x3C, 0x12, 0x5C});
    c.emit({0x74, 0x00});
    size_t je_found_pos = c.code.size() - 1;
    c.emit({0x4D, 0x85, 0xD2});
    c.emit({0x75, 0x00});
    size_t jnz_loop_pos = c.code.size() - 1;
    c.emit({0xEB, 0x00});
    size_t jmp_done_pos = c.code.size() - 1;
    size_t found_pos = c.code.size();
    c.emit({0x42, 0xC6, 0x04, 0x12, 0x00});
    size_t done_pos = c.code.size();
    c.code[jz_done_pos] = (uint8_t)((done_pos - (jz_done_pos + 1)) & 0xFF);
    c.code[je_found_pos] = (uint8_t)((found_pos - (je_found_pos + 1)) & 0xFF);
    c.code[jnz_loop_pos] = (uint8_t)((loop_pos - (jnz_loop_pos + 1)) & 0xFF);
    c.code[jmp_done_pos] = (uint8_t)((done_pos - (jmp_done_pos + 1)) & 0xFF);
    c.lea(0x0D, labels_at("path_buf"));
    c.lea(0x15, labels_at("fallback_prefix"));
    c.call_iat(I(3));

    size_t append_pid_pos = c.code.size();
    put32(c.code, jz_env_pos + 2,
          (uint32_t)((int64_t)fallback_pos - (int64_t)(jz_env_pos + 6)));
    put32(c.code, jmp_env_pos + 1,
          (uint32_t)((int64_t)append_pid_pos - (int64_t)(jmp_env_pos + 5)));
    c.lea(0x0D, labels_at("path_buf"));
    c.lea(0x15, labels_at("pid_hex"));
    c.call_iat(I(3));
    c.lea(0x0D, labels_at("path_buf"));
    c.lea(0x15, labels_at("log_ext"));
    c.call_iat(I(3));

    c.lea(0x0D, labels_at("path_buf"));
    c.emit({0xBA, 0x00, 0x00, 0x00, 0x40});
    c.emit({0x45, 0x31, 0xC0});
    c.emit({0x45, 0x31, 0xC9});
    c.mov_qword_rsp(0x20, 2);
    c.mov_qword_rsp(0x28, 0x80);
    c.mov_qword_rsp(0x30, 0);
    c.call_iat(I(4));
    c.emit({0x48, 0x83, 0xF8, 0xFF});
    c.emit({0x74, 0x00});
    size_t je_pos = c.code.size() - 1;
    c.emit({0x48, 0x89, 0x05, 0x00, 0x00, 0x00, 0x00});
    c.fixups.push_back({c.code.size() - 4, labels_at("handle")});
    c.emit({0x48, 0x8B, 0xC8});
    c.lea(0x15, labels_at("log_text"));
    c.mov_r8d((uint32_t)std::strlen(LOG_TEXT));
    c.emit({0x4C, 0x8D, 0x0D, 0x00, 0x00, 0x00, 0x00});
    c.fixups.push_back({c.code.size() - 4, labels_at("written")});
    c.mov_qword_rsp(0x20, 0);
    c.call_iat(I(5));
    c.emit({0x48, 0x8B, 0x0D, 0x00, 0x00, 0x00, 0x00});
    c.fixups.push_back({c.code.size() - 4, labels_at("handle")});
    c.call_iat(I(6));
    size_t skip_pos = c.code.size();
    c.code[je_pos] = (uint8_t)((skip_pos - (je_pos + 1)) & 0xFF);

    c.lea(0x0D, labels_at("cmd"));
    c.emit({0x31, 0xD2});
    c.call_iat(I(7));
    c.emit({0x31, 0xC9});
    c.call_iat(I(8));
    for (int i = 0; i < 8; ++i) c.emit({0xCC});

    for (auto &fx : c.fixups) {
        size_t off = fx.first;
        uint32_t target = fx.second;
        size_t insn_end = off + 4;
        int64_t disp = (int64_t)target - (int64_t)(TEXT_RVA + insn_end);
        put32(c.code, off, (uint32_t)disp);
    }
    if (c.code.size() > SECTION_RAW) {
        std::fprintf(stderr, "shim .text is too large: %zu bytes\n", c.code.size());
        return false;
    }
    c.code.resize(SECTION_RAW, 0);
    out = std::move(c.code);
    return true;
}

static bool build_pe(Bytes &out) {
    Bytes data;
    std::map<std::string, uint32_t> labels;
    if (!build_data(data, labels)) return false;
    Bytes text;
    if (!build_text(labels, text)) return false;
    uint32_t data_raw = HEADER_SIZE + SECTION_RAW;
    out.assign(HEADER_SIZE + 2 * SECTION_RAW, 0);

    out[0] = 'M';
    out[1] = 'Z';
    put32(out, 0x3C, 0x80);
    size_t pe = 0x80;
    out[pe] = 'P';
    out[pe + 1] = 'E';
    out[pe + 2] = 0;
    out[pe + 3] = 0;
    // COFF header: Machine, NumberOfSections, TimeDateStamp,
    // PointerToSymbolTable, NumberOfSymbols, SizeOfOptionalHeader, Characteristics
    out[pe + 4] = 0x64;
    out[pe + 5] = 0x86;
    out[pe + 6] = 2;
    out[pe + 7] = 0;
    put32(out, pe + 8, 0);  // TimeDateStamp
    put32(out, pe + 12, 0); // PointerToSymbolTable
    put32(out, pe + 16, 0); // NumberOfSymbols
    out[pe + 20] = 0xF0;
    out[pe + 21] = 0x00;
    out[pe + 22] = 0x22;
    out[pe + 23] = 0x00;

    Bytes opt;
    // Magic, MajorLinkerVersion, MinorLinkerVersion, SizeOfCode,
    // SizeOfInitializedData, SizeOfUninitializedData, AddressOfEntryPoint,
    // BaseOfCode
    opt.push_back(0x0B);
    opt.push_back(0x02);
    opt.push_back(14);
    opt.push_back(0);
    append32(opt, SECTION_RAW);
    append32(opt, SECTION_RAW);
    append32(opt, 0);
    append32(opt, TEXT_RVA);
    append32(opt, TEXT_RVA);
    append64(opt, IMAGE_BASE);
    append32(opt, 0x1000);
    append32(opt, 0x200);
    // MajorOperatingSystemVersion, MinorOS, MajorImageVersion, MinorImage,
    // MajorSubsystemVersion, MinorSubsystem
    for (uint16_t v : {6, 1, 0, 0, 6, 1}) {
        opt.push_back((uint8_t)(v & 0xff));
        opt.push_back((uint8_t)(v >> 8));
    }
    append32(opt, 0);
    append32(opt, 0x3000);
    append32(opt, HEADER_SIZE);
    append32(opt, 0);
    for (uint16_t v : {2, 0}) {
        opt.push_back((uint8_t)(v & 0xff));
        opt.push_back((uint8_t)(v >> 8));
    }
    for (uint64_t v : {0x100000ULL, 0x1000ULL, 0x100000ULL, 0x1000ULL})
        append64(opt, v);
    append32(opt, 0);
    append32(opt, 16);
    for (int i = 0; i < 16; ++i) {
        uint32_t rva = 0, size = 0;
        if (i == 1) {
            rva = labels["import_dir"];
            size = 40;
        } else if (i == 12) {
            rva = labels["iat"];
            size = 8 * (NIMPORTS + 1);
        }
        append32(opt, rva);
        append32(opt, size);
    }
    if (opt.size() != 240) {
        std::fprintf(stderr, "internal error: optional header %zu\n", opt.size());
        return false;
    }
    std::memcpy(out.data() + pe + 24, opt.data(), opt.size());
    size_t sec_off = pe + 24 + 240;
    // .text section header
    std::memcpy(out.data() + sec_off, ".text\0\0\0", 8);
    put32(out, sec_off + 8, SECTION_RAW);
    put32(out, sec_off + 12, TEXT_RVA);
    put32(out, sec_off + 16, SECTION_RAW);
    put32(out, sec_off + 20, HEADER_SIZE);
    put32(out, sec_off + 24, 0);
    put32(out, sec_off + 28, 0);
    put32(out, sec_off + 36, 0x60000020);
    // .data section header
    std::memcpy(out.data() + sec_off + 40, ".data\0\0\0", 8);
    put32(out, sec_off + 48, SECTION_RAW);
    put32(out, sec_off + 52, DATA_RVA);
    put32(out, sec_off + 56, SECTION_RAW);
    put32(out, sec_off + 60, data_raw);
    put32(out, sec_off + 64, 0);
    put32(out, sec_off + 68, 0);
    put32(out, sec_off + 76, 0xC0000040);
    std::memcpy(out.data() + HEADER_SIZE, text.data(), text.size());
    std::memcpy(out.data() + data_raw, data.data(), data.size());
    return true;
}

int main(int argc, char **argv) {
    fs::path exe = fs::read_symlink("/proc/self/exe");
    fs::path tools_dir = exe.parent_path();
    fs::path out_path;
    if (argc > 1) {
        out_path = fs::absolute(argv[1]);
    } else {
        out_path = fs::path(tools_dir / ".." / "overlay" / "usr" / "share" /
                            "sabyos" / "roblox-sober-shim.exe")
                       .lexically_normal();
    }
    Bytes blob;
    if (!build_pe(blob)) return 1;
    std::error_code ec;
    fs::create_directories(out_path.parent_path(), ec);
    std::ofstream fh(out_path, std::ios::binary | std::ios::trunc);
    if (!fh) {
        std::fprintf(stderr, "cannot write %s\n", out_path.c_str());
        return 1;
    }
    fh.write((const char *)blob.data(), (std::streamsize)blob.size());
    fh.close();
    ::chmod(out_path.c_str(), 0644);
    std::printf("wrote %s (%zu bytes)\n", out_path.c_str(), blob.size());
    return 0;
}

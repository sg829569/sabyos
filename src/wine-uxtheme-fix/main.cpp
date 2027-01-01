// sabyOS Wine uxtheme fix (C++, no Python).
//
// Rewrites the first bytes of Wine's builtin uxtheme.SetWindowThemeAttribute
// stub so that it returns S_OK (0): on x86_64 "xor eax,eax; ret", on i386
// "xor eax,eax; ret 16". Only the Wine stub that returns E_NOTIMPL
// (0x80004001) is changed; Microsoft DLLs and other implementations are
// skipped. The original file is saved once as uxtheme.dll.sabyos-orig.
//
// Usage:
//   sabyos-wine-uxtheme-fix [--quiet] [--restore] [--check] [WINE_DIR...]
//
// Without WINE_DIR, checks /opt/wine-stable, /opt/wine-devel,
// /opt/sabyos-wine, /opt/wine-versions/*, /opt/sabyos-proton/*.
// Exit code 0 when every uxtheme.dll is fixed (or already fixed), 1 when a
// patch failed or --check found an unfixed Wine E_NOTIMPL stub.
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <glob.h>
#include <map>
#include <set>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <utime.h>
#include <vector>

static const char *FUNC_NAME = "SetWindowThemeAttribute";
static const char *ORIG_SUFFIX = ".sabyos-orig";
static const unsigned char PATCH_X64[] = {0x31, 0xc0, 0xc3};
static const unsigned char PATCH_X86[] = {0x31, 0xc0, 0xc2, 0x10, 0x00};
static const unsigned char E_NOTIMPL_BYTES[] = {0xb8, 0x01, 0x40, 0x00, 0x80};

static const char *DEFAULT_ROOTS[] = {
    "/opt/wine-stable",
    "/opt/wine-devel",
    "/opt/sabyos-wine",
    "/opt/wine-versions/*",
    "/opt/sabyos-proton/*",
};

struct Buf {
    std::vector<unsigned char> d;
    bool has(size_t off, size_t n) const { return off <= d.size() && n <= d.size() - off; }
    uint16_t u16(size_t off) const {
        return (uint16_t)d[off] | ((uint16_t)d[off + 1] << 8);
    }
    uint32_t u32(size_t off) const {
        return (uint32_t)d[off] | ((uint32_t)d[off + 1] << 8) |
               ((uint32_t)d[off + 2] << 16) | ((uint32_t)d[off + 3] << 24);
    }
};

static bool read_file(const std::string &path, std::vector<unsigned char> &out) {
    FILE *f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    out.clear();
    unsigned char buf[65536];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0)
        out.insert(out.end(), buf, buf + n);
    bool ok = !std::ferror(f);
    std::fclose(f);
    return ok;
}

static bool write_file(const std::string &path, const std::vector<unsigned char> &data,
                       mode_t mode, uid_t uid, gid_t gid) {
    std::string tmp = path + ".sabyos-new";
    FILE *f = std::fopen(tmp.c_str(), "wb");
    if (!f) return false;
    if (!data.empty() && std::fwrite(data.data(), 1, data.size(), f) != data.size()) {
        std::fclose(f);
        ::unlink(tmp.c_str());
        return false;
    }
    if (std::fclose(f) != 0) {
        ::unlink(tmp.c_str());
        return false;
    }
    ::chmod(tmp.c_str(), mode & 07777);
    if (::geteuid() == 0) ::chown(tmp.c_str(), uid, gid);
    if (::rename(tmp.c_str(), path.c_str()) != 0) {
        ::unlink(tmp.c_str());
        return false;
    }
    return true;
}

static bool pe_export_offset(const Buf &b, const char *name, size_t &out) {
    if (b.d.size() < 0x40 || b.d[0] != 'M' || b.d[1] != 'Z') return false;
    uint32_t e_lfanew = b.u32(0x3c);
    if ((uint64_t)e_lfanew + 24 > b.d.size()) return false;
    if (b.d[e_lfanew] != 'P' || b.d[e_lfanew + 1] != 'E' ||
        b.d[e_lfanew + 2] != 0 || b.d[e_lfanew + 3] != 0)
        return false;
    size_t coff = (size_t)e_lfanew + 4;
    if (!b.has(coff, 20)) return false;
    uint16_t machine = b.u16(coff);
    uint16_t nsec = b.u16(coff + 2);
    uint16_t optsize = b.u16(coff + 16);
    if ((machine != 0x14c && machine != 0x8664) || nsec < 1 || nsec > 96) return false;
    size_t opt = coff + 20;
    if (!b.has(opt, 4)) return false;
    uint16_t magic = b.u16(opt);
    size_t dd;
    if (magic == 0x20b) dd = opt + 112;
    else if (magic == 0x10b) dd = opt + 96;
    else return false;
    if (!b.has(dd, 8)) return false;
    uint32_t exp_rva = b.u32(dd);
    uint32_t exp_size = b.u32(dd + 4);
    if (exp_rva == 0 || exp_size == 0) return false;
    struct Sec { uint32_t va, vsz, rptr, rsz; };
    std::vector<Sec> secs;
    size_t so = opt + optsize;
    for (uint16_t i = 0; i < nsec; ++i) {
        size_t s = so + (size_t)i * 40;
        if (!b.has(s, 40)) return false;
        Sec sec;
        sec.vsz = b.u32(s + 8);
        sec.va = b.u32(s + 12);
        sec.rsz = b.u32(s + 16);
        sec.rptr = b.u32(s + 20);
        if (sec.vsz < sec.rsz) sec.vsz = sec.rsz;
        secs.push_back(sec);
    }
    auto off_of = [&](uint32_t rva, size_t &res) -> bool {
        for (const Sec &s : secs) {
            uint64_t end = (uint64_t)s.va + s.vsz;
            if (rva >= s.va && (uint64_t)rva < end && (uint64_t)(rva - s.va) < s.rsz) {
                res = (size_t)s.rptr + (rva - s.va);
                return true;
            }
        }
        return false;
    };
    size_t eo;
    if (!off_of(exp_rva, eo) || !b.has(eo, 40)) return false;
    uint32_t nfun = b.u32(eo + 20);
    uint32_t nnames = b.u32(eo + 24);
    uint32_t afun = b.u32(eo + 28);
    uint32_t anames = b.u32(eo + 32);
    uint32_t aord = b.u32(eo + 36);
    if (!(nnames > 0 && nnames <= 65536 && nfun > 0 && nfun <= 65536)) return false;
    size_t a_names, a_ords, a_funs;
    if (!off_of(anames, a_names) || !off_of(aord, a_ords) || !off_of(afun, a_funs))
        return false;
    for (uint32_t i = 0; i < nnames; ++i) {
        size_t p = a_names + (size_t)i * 4;
        if (!b.has(p, 4)) return false;
        uint32_t nrva = b.u32(p);
        size_t no;
        if (!off_of(nrva, no)) continue;
        size_t end = no;
        size_t limit = std::min(no + (size_t)256, b.d.size());
        while (end < limit && b.d[end] != 0) ++end;
        if (end >= limit) continue;
        std::string sym((const char *)&b.d[no], end - no);
        if (sym != name) continue;
        size_t po = a_ords + (size_t)i * 2;
        if (!b.has(po, 2)) return false;
        uint16_t ordi = b.u16(po);
        if (ordi >= nfun) return false;
        size_t fp = a_funs + (size_t)ordi * 4;
        if (!b.has(fp, 4)) return false;
        uint32_t frva = b.u32(fp);
        return off_of(frva, out);
    }
    return false;
}

struct Result {
    std::string status;
    std::string msg;
};

static Result patch_dll(const std::string &path, bool restore, bool check) {
    struct stat st;
    if (::stat(path.c_str(), &st) != 0)
        return {"error", std::strerror(errno)};
    std::vector<unsigned char> data;
    if (!read_file(path, data))
        return {"error", std::strerror(errno)};
    if (restore) {
        std::string orig = path + ORIG_SUFFIX;
        struct stat ost;
        if (::stat(orig.c_str(), &ost) != 0 || !S_ISREG(ost.st_mode))
            return {"skip", "no backup"};
        std::vector<unsigned char> back;
        if (!read_file(orig, back)) return {"error", std::strerror(errno)};
        if (!write_file(path, back, st.st_mode & 07777, st.st_uid, st.st_gid))
            return {"error", std::strerror(errno)};
        return {"restored", "ok"};
    }
    if (data.size() < 2 || data[0] != 'M' || data[1] != 'Z')
        return {"skip", "not a PE file"};
    if (data.size() < 0x40)
        return {"skip", "short PE header"};
    Buf b{data};
    uint32_t e_lfanew = b.u32(0x3c);
    if ((uint64_t)e_lfanew + 6 > data.size())
        return {"skip", "short PE header"};
    uint16_t machine = b.u16((size_t)e_lfanew + 4);
    const unsigned char *patch = nullptr;
    size_t patch_len = 0;
    if (machine == 0x8664) { patch = PATCH_X64; patch_len = sizeof(PATCH_X64); }
    else if (machine == 0x14c) { patch = PATCH_X86; patch_len = sizeof(PATCH_X86); }
    else {
        char msg[64];
        std::snprintf(msg, sizeof(msg), "unsupported machine 0x%x", machine);
        return {"skip", msg};
    }
    size_t fo = 0;
    if (!pe_export_offset(b, FUNC_NAME, fo))
        return {"skip", std::string("no ") + FUNC_NAME + " export"};
    if (!b.has(fo, 32))
        return {"skip", "export outside the file"};
    if (std::memcmp(&data[fo], patch, patch_len) == 0)
        return {"ok", "already fixed"};
    bool stub = false;
    for (size_t i = 0; i + sizeof(E_NOTIMPL_BYTES) <= 32 && fo + i + sizeof(E_NOTIMPL_BYTES) <= data.size(); ++i) {
        if (std::memcmp(&data[fo + i], E_NOTIMPL_BYTES, sizeof(E_NOTIMPL_BYTES)) == 0) {
            stub = true;
            break;
        }
    }
    if (!stub)
        return {"skip", "not the Wine E_NOTIMPL stub"};
    if (check)
        return {"missing", "Wine E_NOTIMPL stub (not fixed)"};
    std::string orig = path + ORIG_SUFFIX;
    struct stat ost;
    if (::stat(orig.c_str(), &ost) != 0) {
        // shutil.copy2: copy bytes and mode; ignore failure like the original.
        std::vector<unsigned char> copy = data;
        if (write_file(orig, copy, st.st_mode & 07777, st.st_uid, st.st_gid)) {
            struct utimbuf times;
            times.actime = st.st_atime;
            times.modtime = st.st_mtime;
            ::utime(orig.c_str(), &times);
        }
    }
    std::memcpy(&data[fo], patch, patch_len);
    if (!write_file(path, data, st.st_mode & 07777, st.st_uid, st.st_gid))
        return {"error", std::strerror(errno)};
    return {"patched", "ok"};
}

static std::string real_path(const std::string &path) {
    char *rp = ::realpath(path.c_str(), nullptr);
    if (!rp) return path;
    std::string s(rp);
    std::free(rp);
    return s;
}

static void add_glob(const std::string &pattern, std::vector<std::string> &out) {
    glob_t g;
    std::memset(&g, 0, sizeof(g));
    if (::glob(pattern.c_str(), 0, nullptr, &g) == 0) {
        for (size_t i = 0; i < g.gl_pathc; ++i)
            out.push_back(g.gl_pathv[i]);
        ::globfree(&g);
    }
}

static void dll_paths_for_root(const std::string &root, std::vector<std::string> &out) {
    static const char *patterns[] = {
        "lib/wine/*-windows/uxtheme.dll",
        "lib64/wine/*-windows/uxtheme.dll",
        "share/default_pfx/drive_c/windows/system32/uxtheme.dll",
        "share/default_pfx/drive_c/windows/syswow64/uxtheme.dll",
    };
    for (const std::string &base : {root, root + "/files"}) {
        for (const char *pat : patterns)
            add_glob(base + "/" + pat, out);
    }
}

static void print_help() {
    std::printf(
        "sabyOS Wine uxtheme fix\n\n"
        "Wine's builtin uxtheme.SetWindowThemeAttribute() returns E_NOTIMPL\n"
        "(0x80004001). This helper patches only the Wine stub in uxtheme.dll\n"
        "to return S_OK (0). Microsoft DLLs are not touched. The original file\n"
        "is saved as uxtheme.dll.sabyos-orig.\n\n"
        "Usage:\n"
        "  sabyos-wine-uxtheme-fix [--quiet] [--restore] [--check] [WINE_DIR...]\n\n"
        "With --check nothing is written; exit code 1 when a Wine uxtheme.dll\n"
        "with the E_NOTIMPL stub was found.\n\n"
        "Without WINE_DIR, checks /opt/wine-stable, /opt/wine-devel,\n"
        "/opt/sabyos-wine, /opt/wine-versions/* and /opt/sabyos-proton/*.\n");
}

int main(int argc, char **argv) {
    bool quiet = false, restore = false, check = false;
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "-q" || a == "--quiet") quiet = true;
        else if (a == "--restore") restore = true;
        else if (a == "--check") check = true;
        else if (a == "-h" || a == "--help") { print_help(); return 0; }
        else if (!a.empty() && a[0] == '-') {
            std::fprintf(stderr, "sabyos-wine-uxtheme-fix: unknown option: %s\n", a.c_str());
            return 2;
        } else {
            args.push_back(a);
        }
    }
    std::vector<std::string> roots;
    if (!args.empty()) {
        roots = args;
    } else {
        const char *env = std::getenv("SABYOS_WINE_UXTHEME_ROOTS");
        if (env && *env) {
            std::string s(env);
            size_t start = 0;
            while (start <= s.size()) {
                size_t pos = s.find(':', start);
                std::string item = pos == std::string::npos ? s.substr(start) : s.substr(start, pos - start);
                if (!item.empty()) roots.push_back(item);
                if (pos == std::string::npos) break;
                start = pos + 1;
            }
        } else {
            for (const char *pat : DEFAULT_ROOTS) {
                std::string p(pat);
                if (p.find_first_of("*?[") != std::string::npos) add_glob(p, roots);
                else roots.push_back(p);
            }
        }
    }
    std::set<std::string> seen;
    std::map<std::string, int> counts;
    for (const char *k : {"patched", "ok", "skip", "error", "restored", "missing"})
        counts[k] = 0;
    for (const std::string &root : roots) {
        struct stat st;
        if (::stat(root.c_str(), &st) != 0) continue;
        std::vector<std::string> dlls;
        dll_paths_for_root(root, dlls);
        for (const std::string &path : dlls) {
            std::string real = real_path(path);
            if (!seen.insert(real).second) continue;
            Result r = patch_dll(real, restore, check);
            counts[r.status]++;
            bool show = r.status == "patched" || r.status == "restored" ||
                        r.status == "error" || r.status == "missing" ||
                        (!quiet && r.status == "skip" && !check);
            if (show)
                std::printf("%s: %s (%s)\n", r.status.c_str(), real.c_str(), r.msg.c_str());
        }
    }
    if (!quiet) {
        if (check) {
            std::printf("sabyos-wine-uxtheme-fix check: %d fixed, %d not fixed, %d skipped, %d errors\n",
                        counts["ok"], counts["missing"], counts["skip"], counts["error"]);
        } else {
            std::printf("sabyos-wine-uxtheme-fix: %d patched, %d already fixed, %d skipped, %d errors\n",
                        counts["patched"], counts["ok"], counts["skip"], counts["error"]);
        }
    }
    return (counts["error"] || counts["missing"]) ? 1 : 0;
}

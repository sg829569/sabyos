// Trim Wine 11's 32-bit files to a small basic 32-bit runtime.
// C++ port of tools/trim-wine32.py.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;

static const char *DOC =
    "Trim Wine 11's 32-bit files to a small basic 32-bit runtime.\n"
    "\n"
    "Usage: trim-wine32 /path/to/rootfs\n";

static const char *SEEDS[] = {
    "explorer.exe", "wineboot.exe", "rundll32.exe", "winemenubuilder.exe",
    "rpcss.exe", "services.exe", "plugplay.exe", "winedevice.exe",
    "svchost.exe", "conhost.exe", "start.exe", "regsvr32.exe",
    "cmd.exe", "notepad.exe", "msiexec.exe", "winecfg.exe",
    "setupapi.dll", "ole32.dll", "combase.dll", "user32.dll", "gdi32.dll",
    "winex11.drv", "cryptbase.dll", "newdev.dll", "apisetschema.dll",
    "winepath.exe",
    "mscoree.dll", "msxml3.dll", "msxml6.dll", "comctl32_v6.dll",
    "vbscript.dll", "jscript.dll",
    "msvcr70.dll", "msvcr71.dll", "msvcr80.dll", "msvcr90.dll",
    "msvcr100.dll", "msvcr110.dll", "msvcr120.dll", "msvcr120_app.dll",
    "msvcp60.dll", "msvcp70.dll", "msvcp71.dll", "msvcp80.dll",
    "msvcp90.dll", "msvcp100.dll", "msvcp110.dll", "msvcp120.dll",
    "msvcp120_app.dll", "msvcp140.dll", "msvcp140_1.dll", "msvcp140_2.dll",
    "msvcp140_atomic_wait.dll", "msvcp140_codecvt_ids.dll",
    "vcruntime140.dll",
};

static const std::set<std::string> SKIP_UNIX = {
    "opengl32.so", "winegstreamer.so", "gphoto2.so", "sane.so",
    "winepulse.so", "winealsa.so", "winewayland.so", "opencl.so",
    "wpcap.so", "avicap32.so", "ctapi32.so", "qcap.so", "wineusb.so",
    "winebth.so", "winedmo.so",
};

static std::string lower(std::string s) {
    for (char &c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

static bool ends_with(const std::string &s, const std::string &suf) {
    return s.size() >= suf.size() &&
           s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
}

static std::string shell_quote(const std::string &s) {
    std::string out = "'";
    for (char c : s) {
        if (c == '\'') out += "'\\''";
        else out += c;
    }
    out += "'";
    return out;
}

static std::vector<std::string> imports(const std::string &path) {
    std::vector<std::string> out;
    std::string cmd = "objdump -p " + shell_quote(path) + " 2>/dev/null";
    FILE *fp = ::popen(cmd.c_str(), "r");
    if (!fp) return out;
    char buf[4096];
    while (std::fgets(buf, sizeof(buf), fp)) {
        std::string line(buf);
        size_t p = line.find("DLL Name:");
        if (p == std::string::npos) continue;
        p += 9;
        while (p < line.size() && (line[p] == ' ' || line[p] == '\t')) ++p;
        size_t q = p;
        while (q < line.size() && !std::isspace((unsigned char)line[q])) ++q;
        if (q > p) out.push_back(lower(line.substr(p, q - p)));
    }
    ::pclose(fp);
    return out;
}

static std::vector<std::string> list_dir(const fs::path &dir) {
    std::vector<std::string> names;
    std::error_code ec;
    for (auto &e : fs::directory_iterator(dir, ec)) {
        names.push_back(e.path().filename().string());
    }
    if (ec) return {};
    std::sort(names.begin(), names.end());
    return names;
}

int main(int argc, char **argv) {
    if (argc != 2) {
        std::fputs(DOC, stdout);
        return 1;
    }
    std::string root = argv[1];
    while (!root.empty() && root.back() == '/') root.pop_back();
    fs::path wdir = fs::path(root) / "opt/wine-stable/lib/wine/i386-windows";
    std::error_code ec;
    if (!fs::is_directory(wdir, ec)) {
        std::fprintf(stderr, "missing %s\n", wdir.c_str());
        return 1;
    }
    std::map<std::string, std::string> entries;
    for (const std::string &n : list_dir(wdir)) entries[lower(n)] = n;
    std::set<std::string> needed;
    std::vector<std::string> stack;
    for (const char *s : SEEDS) stack.push_back(s);
    while (!stack.empty()) {
        std::string name = stack.back();
        stack.pop_back();
        if (needed.count(name)) continue;
        auto it = entries.find(name);
        if (it == entries.end()) {
            std::printf("warning: missing seed %s\n", name.c_str());
            continue;
        }
        needed.insert(name);
        for (const std::string &dep : imports((wdir / it->second).string())) {
            if (!needed.count(dep)) stack.push_back(dep);
        }
    }
    unsigned long long total = 0;
    for (auto &kv : entries) {
        fs::path path = wdir / kv.second;
        bool isfile = fs::is_regular_file(path, ec);
        bool islink = fs::is_symlink(path, ec);
        if (needed.count(kv.first)) {
            if (isfile && !ends_with(kv.first, ".a")) {
                total += fs::file_size(path, ec);
            } else if (ends_with(kv.first, ".a") && isfile) {
                fs::remove(path, ec);
            }
        } else {
            if (isfile || islink) fs::remove(path, ec);
        }
    }
    long kept_count = 0;
    for (const std::string &n : list_dir(wdir))
        if (fs::is_regular_file(wdir / n, ec)) ++kept_count;
    char num[64];
    std::snprintf(num, sizeof(num), "%.1f", total / 1048576.0);
    std::printf("kept %ld 32-bit Windows files, %s MB\n", kept_count, num);

    fs::path udir = fs::path(root) / "opt/wine-stable/lib/wine/i386-unix";
    if (fs::is_directory(udir, ec)) {
        unsigned long long kept = 0;
        for (const std::string &name : list_dir(udir)) {
            fs::path path = udir / name;
            if (!fs::is_regular_file(path, ec)) continue;
            if (ends_with(name, ".a") || SKIP_UNIX.count(name)) {
                fs::remove(path, ec);
            } else {
                kept += fs::file_size(path, ec);
            }
        }
        long count = (long)list_dir(udir).size();
        std::snprintf(num, sizeof(num), "%.1f", kept / 1048576.0);
        std::printf("kept %ld i386-unix files, %s MB\n", count, num);
    }
    std::printf("Next: keep the small i386 runtime libraries listed in the script\n");
    std::printf("docstring and purge wine-stable-i386 and the other i386 packages.\n");
    return 0;
}

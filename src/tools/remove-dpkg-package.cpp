// Remove package entries from an unpacked rootfs dpkg database.
// C++ port of tools/remove-dpkg-package.py.
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;

static const char *DOC =
    "Remove package entries from an unpacked rootfs dpkg database.\n"
    "\n"
    "Usage: remove-dpkg-package ROOTFS PACKAGE [PACKAGE ...]\n";

static std::string trim(const std::string &s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) ++a;
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}

static std::string strip_nl(const std::string &s) {
    size_t a = 0, b = s.size();
    while (a < b && s[a] == '\n') ++a;
    while (b > a && s[b - 1] == '\n') --b;
    return s.substr(a, b - a);
}

static std::vector<std::string> split_stanzas(const std::string &input) {
    std::string text = trim(input);
    std::vector<std::string> out;
    std::string cur;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t nl = text.find('\n', pos);
        std::string line = text.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
        bool last = (nl == std::string::npos);
        if (trim(line).empty()) {
            if (!cur.empty()) {
                out.push_back(strip_nl(cur));
                cur.clear();
            }
        } else {
            if (!cur.empty()) cur += "\n";
            cur += line;
        }
        if (last) break;
        pos = nl + 1;
    }
    if (!cur.empty()) out.push_back(strip_nl(cur));
    std::vector<std::string> result;
    for (auto &b : out)
        if (!trim(b).empty()) result.push_back(b);
    return result;
}

static std::string package_name(const std::string &block) {
    size_t pos = 0;
    while (pos <= block.size()) {
        size_t nl = block.find('\n', pos);
        std::string line = block.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
        if (line.compare(0, 8, "Package:") == 0) {
            std::string rest = line.substr(8);
            size_t a = 0;
            while (a < rest.size() && std::isspace((unsigned char)rest[a])) ++a;
            size_t b = a;
            while (b < rest.size() && !std::isspace((unsigned char)rest[b])) ++b;
            return rest.substr(a, b - a);
        }
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    return "";
}

static int remove_from_status(const fs::path &path, const std::set<std::string> &names) {
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) return 0;
    std::ifstream in(path, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(in)),
                     std::istreambuf_iterator<char>());
    std::vector<std::string> blocks = split_stanzas(text);
    std::vector<std::string> kept;
    for (const auto &b : blocks)
        if (!names.count(package_name(b))) kept.push_back(b);
    int removed = (int)blocks.size() - (int)kept.size();
    if (!removed) return 0;
    std::string out;
    for (size_t i = 0; i < kept.size(); ++i) {
        if (i) out += "\n\n";
        out += kept[i];
    }
    out += "\n";
    fs::path tmp = path.string() + ".sabyos-tmp";
    std::ofstream fh(tmp, std::ios::binary | std::ios::trunc);
    fh.write(out.data(), (std::streamsize)out.size());
    fh.close();
    ::chmod(tmp.c_str(), 0644);
    fs::rename(tmp, path, ec);
    return removed;
}

static int remove_info_files(const fs::path &info_dir, const std::set<std::string> &names) {
    std::error_code ec;
    if (!fs::is_directory(info_dir, ec)) return 0;
    int removed = 0;
    std::vector<std::string> entries;
    for (auto &e : fs::directory_iterator(info_dir, ec))
        entries.push_back(e.path().filename().string());
    std::sort(entries.begin(), entries.end());
    for (const std::string &name : entries) {
        bool hit = false;
        for (const std::string &pkg : names) {
            if (name.compare(0, pkg.size() + 1, pkg + ".") == 0 ||
                name.compare(0, pkg.size() + 1, pkg + ":") == 0) {
                hit = true;
                break;
            }
        }
        if (!hit) continue;
        std::error_code e2;
        if (fs::remove(info_dir / name, e2)) ++removed;
    }
    return removed;
}

int main(int argc, char **argv) {
    if (argc < 3) {
        std::printf("%s", DOC);
        return 2;
    }
    fs::path root = fs::absolute(argv[1]).lexically_normal();
    std::set<std::string> names;
    for (int i = 2; i < argc; ++i) names.insert(argv[i]);
    fs::path dpkg = root / "var/lib/dpkg";
    int removed = 0;
    removed += remove_from_status(dpkg / "status", names);
    removed += remove_from_status(dpkg / "status-old", names);
    int files = remove_info_files(dpkg / "info", names);
    std::string joined;
    for (const std::string &n : names) {
        if (!joined.empty()) joined += " ";
        joined += n;
    }
    std::printf("removed %d stanza(s) and %d control file(s) for: %s\n", removed,
                files, joined.c_str());
    return 0;
}

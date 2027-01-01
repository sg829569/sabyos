// Repair the dpkg database in an unpacked rootfs.
// C++ port of tools/fix-dpkg-status.py.
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using Key = std::pair<std::string, std::string>;

static const char *DOC =
    "Repair the dpkg database in an unpacked rootfs.\n"
    "\n"
    "Usage: fix-dpkg-status ROOTFS\n";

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

static std::string read_file(const fs::path &p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return "";
    return std::string((std::istreambuf_iterator<char>(in)),
                       std::istreambuf_iterator<char>());
}

static std::vector<std::string> split_stanzas(const std::string &input) {
    std::string text = trim(input);
    std::vector<std::string> out;
    std::vector<std::string> lines;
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

static std::string field(const std::string &block, const std::string &name) {
    // Regex "^NAME:\s*(.*)$" multiline: find a line starting with NAME:.
    size_t pos = 0;
    while (pos <= block.size()) {
        size_t nl = block.find('\n', pos);
        std::string line = block.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
        if (line.compare(0, name.size(), name) == 0 && line.size() > name.size() &&
            line[name.size()] == ':') {
            std::string v = line.substr(name.size() + 1);
            // Remove the first regex whitespace run (\s* is greedy but only one
            // line; regex .* captures the rest, then .strip() is applied).
            return trim(v);
        }
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    return "";
}

static Key key_of(const std::string &block) {
    return {field(block, "Package"), field(block, "Architecture")};
}

int main(int argc, char **argv) {
    if (argc != 2) {
        std::printf("%s", DOC);
        return 2;
    }
    fs::path root = fs::absolute(argv[1]).lexically_normal();
    fs::path dpkg = root / "var/lib/dpkg";
    fs::path status_path = dpkg / "status";
    fs::path old_path = dpkg / "status-old";
    std::error_code ec;
    if (!fs::is_regular_file(status_path, ec)) {
        std::fprintf(stderr, "missing %s\n", status_path.c_str());
        return 1;
    }
    std::vector<std::string> current = split_stanzas(read_file(status_path));
    std::set<Key> current_keys;
    for (const auto &b : current) current_keys.insert(key_of(b));
    std::vector<std::string> added;
    if (fs::is_regular_file(old_path, ec)) {
        std::vector<std::string> old = split_stanzas(read_file(old_path));
        std::set<Key> seen = current_keys;
        for (const auto &block : old) {
            Key k = key_of(block);
            if (!k.first.empty() && !seen.count(k)) {
                added.push_back(block);
                seen.insert(k);
            }
        }
    }
    std::vector<std::string> merged = current;
    merged.insert(merged.end(), added.begin(), added.end());
    std::sort(merged.begin(), merged.end(),
              [](const std::string &a, const std::string &b) {
                  return key_of(a) < key_of(b);
              });
    std::string text;
    for (size_t i = 0; i < merged.size(); ++i) {
        if (i) text += "\n\n";
        text += merged[i];
    }
    text += "\n";
    fs::path tmp = status_path.string() + ".sabyos-tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) {
            std::fprintf(stderr, "cannot write %s\n", tmp.c_str());
            return 1;
        }
        out.write(text.data(), (std::streamsize)text.size());
    }
    ::chmod(tmp.c_str(), 0644);
    fs::rename(tmp, status_path, ec);
    std::printf("added %zu missing package stanzas (%zu total)\n", added.size(),
                merged.size());

    fs::path info_dir = dpkg / "info";
    long renamed = 0;
    if (fs::is_directory(info_dir, ec)) {
        std::set<std::string> names;
        for (auto &e : fs::directory_iterator(info_dir, ec))
            names.insert(e.path().filename().string());
        for (const auto &block : merged) {
            std::string pkg = field(block, "Package");
            std::string arch = field(block, "Architecture");
            std::string multi = field(block, "Multi-Arch");
            if (pkg.empty() || arch.empty() || arch == "all" || multi != "same")
                continue;
            std::string prefix = pkg + ".";
            std::string qualified = pkg + ":" + arch + ".";
            std::vector<std::string> snapshot(names.begin(), names.end());
            for (const std::string &name : snapshot) {
                if (name.compare(0, prefix.size(), prefix) != 0) continue;
                std::string suffix = name.substr(prefix.size());
                if (suffix.compare(0, arch.size() + 1, arch + ".") == 0) continue;
                fs::path src = info_dir / name;
                fs::path dst = info_dir / (qualified + suffix);
                std::error_code ec2;
                if (fs::exists(dst, ec2)) continue;
                std::error_code ec3;
                fs::rename(src, dst, ec3);
                if (!ec3) {
                    names.erase(name);
                    names.insert(qualified + suffix);
                    ++renamed;
                }
            }
        }
    }
    std::printf("renamed %ld multiarch control files\n", renamed);
    std::error_code cpec;
    fs::copy_file(status_path, old_path, fs::copy_options::overwrite_existing, cpec);
    if (cpec) {
        std::fprintf(stderr, "warning: could not update status-old: %s\n",
                     cpec.message().c_str());
    }
    return 0;
}

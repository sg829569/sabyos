// Add Debian .deb files to an unpacked rootfs without chroot/root.
// C++ port of tools/rootfs-add-debs.py.
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <stdexcept>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using Key = std::pair<std::string, std::string>;

static const char *DOC =
    "Add Debian .deb files to an unpacked rootfs without chroot/root.\n"
    "\n"
    "Usage: rootfs-add-debs ROOTFS DEB [DEB ...]\n";

struct RunResult {
    int status = -1;
    std::string out;
};

static RunResult run_argv(const std::vector<std::string> &args) {
    RunResult r;
    int fds[2];
    if (::pipe(fds) != 0) return r;
    pid_t pid = ::fork();
    if (pid < 0) {
        ::close(fds[0]);
        ::close(fds[1]);
        return r;
    }
    if (pid == 0) {
        ::close(fds[0]);
        ::dup2(fds[1], 1);
        ::close(fds[1]);
        std::vector<char *> argv;
        for (const std::string &a : args)
            argv.push_back(const_cast<char *>(a.c_str()));
        argv.push_back(nullptr);
        ::execvp(argv[0], argv.data());
        std::_Exit(127);
    }
    ::close(fds[1]);
    char buf[4096];
    ssize_t n;
    while ((n = ::read(fds[0], buf, sizeof(buf))) > 0)
        r.out.append(buf, (size_t)n);
    ::close(fds[0]);
    int st = 0;
    ::waitpid(pid, &st, 0);
    if (WIFEXITED(st)) r.status = WEXITSTATUS(st);
    else r.status = 1;
    return r;
}

static std::string trim(const std::string &s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) ++a;
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}

static std::string strip_nl_both(const std::string &s) {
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

static void write_file(const fs::path &p, const std::string &text, int mode) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    if (!out) throw std::runtime_error("cannot write " + p.string());
    out.write(text.data(), (std::streamsize)text.size());
    out.close();
    ::chmod(p.c_str(), mode);
}

static std::string deb_field(const std::string &deb, const std::string &field) {
    RunResult r = run_argv({"dpkg-deb", "-f", deb, field});
    if (r.status != 0) throw std::runtime_error("dpkg-deb -f failed for " + deb);
    return trim(r.out);
}

static std::string deb_field_opt(const std::string &deb, const std::string &field) {
    try {
        return deb_field(deb, field);
    } catch (...) {
        return "";
    }
}

static std::string md5_file(const fs::path &path) {
    RunResult r = run_argv({"md5sum", path.string()});
    if (r.status != 0) throw std::runtime_error("md5sum failed for " + path.string());
    std::string out = trim(r.out);
    size_t sp = out.find_first_of(" \t");
    return sp == std::string::npos ? out : out.substr(0, sp);
}

static std::vector<std::string> split_status(const std::string &input) {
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
                out.push_back(strip_nl_both(cur));
                cur.clear();
            }
        } else {
            if (!cur.empty()) cur += "\n";
            cur += line;
        }
        if (last) break;
        pos = nl + 1;
    }
    if (!cur.empty()) out.push_back(strip_nl_both(cur));
    std::vector<std::string> result;
    for (auto &b : out)
        if (!trim(b).empty()) result.push_back(b);
    return result;
}

static std::map<std::string, std::string> parse_stanza(const std::string &block) {
    std::map<std::string, std::string> fields;
    std::string current;
    size_t pos = 0;
    while (pos <= block.size()) {
        size_t nl = block.find('\n', pos);
        std::string line = block.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
        bool last = (nl == std::string::npos);
        if (!line.empty() && (line[0] == ' ' || line[0] == '\t') && !current.empty()) {
            fields[current] += "\n" + line;
        } else {
            size_t c = line.find(':');
            if (c != std::string::npos) {
                current = trim(line.substr(0, c));
                fields[current] = trim(line.substr(c + 1));
            }
        }
        if (last) break;
        pos = nl + 1;
    }
    return fields;
}

static Key status_key(const std::string &pkg, const std::string &arch) {
    return {pkg, arch};
}

static std::map<Key, std::string> status_packages(const std::string &text) {
    std::map<Key, std::string> pkgs;
    for (const std::string &block : split_status(text)) {
        auto fields = parse_stanza(block);
        auto it = fields.find("Package");
        if (it == fields.end() || it->second.empty()) continue;
        auto ait = fields.find("Architecture");
        std::string arch = ait == fields.end() ? "" : ait->second;
        pkgs[status_key(it->second, arch)] = block;
    }
    return pkgs;
}

static std::vector<std::string> split_ws_max(const std::string &line, int maxparts) {
    std::vector<std::string> parts;
    size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && std::isspace((unsigned char)line[i])) ++i;
        if (i >= line.size()) break;
        if ((int)parts.size() == maxparts - 1) {
            parts.push_back(line.substr(i));
            break;
        }
        size_t j = i;
        while (j < line.size() && !std::isspace((unsigned char)line[j])) ++j;
        parts.push_back(line.substr(i, j - i));
        i = j;
    }
    return parts;
}

static std::vector<std::string> file_list(const std::string &deb) {
    RunResult r = run_argv({"dpkg-deb", "-c", deb});
    if (r.status != 0) throw std::runtime_error("dpkg-deb -c failed for " + deb);
    std::vector<std::string> paths;
    size_t pos = 0;
    while (pos <= r.out.size()) {
        size_t nl = r.out.find('\n', pos);
        std::string line = r.out.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
        bool last = (nl == std::string::npos);
        auto parts = split_ws_max(line, 6);
        if (parts.size() < 6) {
            if (last) break;
            pos = nl + 1;
            continue;
        }
        std::string rel = parts[5];
        if (rel == "./") {
            if (last) break;
            pos = nl + 1;
            continue;
        }
        if (rel.compare(0, 2, "./") == 0) rel = rel.substr(2);
        if (rel.empty()) {
            if (last) break;
            pos = nl + 1;
            continue;
        }
        while (!rel.empty() && rel.back() == '/') rel.pop_back();
        std::string path = "/" + rel;
        if (path != "/" &&
            std::find(paths.begin(), paths.end(), path) == paths.end())
            paths.push_back(path);
        if (last) break;
        pos = nl + 1;
    }
    return paths;
}

static void merge_tree(const fs::path &src, const fs::path &dst) {
    std::error_code ec;
    for (auto &e : fs::directory_iterator(src)) {
        fs::path sp = e.path();
        fs::path dp = dst / sp.filename();
        std::error_code lec;
        if (fs::is_symlink(fs::symlink_status(sp, lec))) {
            if (fs::exists(fs::symlink_status(dp, lec))) fs::remove(dp, lec);
            fs::create_symlink(fs::read_symlink(sp), dp, lec);
            if (lec) throw std::runtime_error("cannot create symlink " + dp.string());
        } else if (fs::is_directory(sp, lec)) {
            fs::create_directories(dp, lec);
            merge_tree(sp, dp);
        } else {
            if (fs::is_symlink(fs::symlink_status(dp, lec))) fs::remove(dp, lec);
            fs::copy_file(sp, dp, fs::copy_options::overwrite_existing, lec);
            if (lec) throw std::runtime_error("cannot copy " + dp.string());
            auto perm = fs::status(sp, lec).permissions();
            fs::permissions(dp, perm, fs::perm_options::replace, lec);
        }
    }
}

struct TempDir {
    fs::path path;
    TempDir() {
        std::string tmpl = "/tmp/sabyos-add-debs-XXXXXX";
        std::vector<char> buf(tmpl.begin(), tmpl.end());
        buf.push_back('\0');
        char *p = ::mkdtemp(buf.data());
        if (!p) throw std::runtime_error("mkdtemp failed");
        path = p;
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

static void install_deb(const fs::path &root, const std::string &deb,
                        std::map<Key, std::string> &pkgs) {
    const std::string pkg = deb_field(deb, "Package");
    const std::string ver = deb_field(deb, "Version");
    const std::string arch = deb_field_opt(deb, "Architecture");
    const std::string multi = deb_field_opt(deb, "Multi-Arch");
    Key key = status_key(pkg, arch);
    std::string info_name = (multi == "same" && arch != "all") ? pkg + ":" + arch : pkg;
    {
        TempDir tmp;
        RunResult r = run_argv({"dpkg-deb", "-x", deb, tmp.path.string()});
        if (r.status != 0) throw std::runtime_error("dpkg-deb -x failed for " + deb);
        merge_tree(tmp.path, root);
    }
    auto existing = pkgs.find(key);
    if (existing != pkgs.end()) {
        auto fields = parse_stanza(existing->second);
        auto sit = fields.find("Status");
        auto vit = fields.find("Version");
        if (sit != fields.end() && sit->second == "install ok installed" &&
            vit != fields.end() && vit->second == ver) {
            std::printf("restored files for %s %s (already installed)\n",
                        pkg.c_str(), ver.c_str());
            return;
        }
    }
    std::string stanza;
    {
        TempDir tmp;
        RunResult r = run_argv({"dpkg-deb", "-e", deb, tmp.path.string()});
        if (r.status != 0) throw std::runtime_error("dpkg-deb -e failed for " + deb);
        fs::path control_path = tmp.path / "control";
        std::string control = read_file(control_path);
        control = strip_nl_both(control);
        std::vector<std::string> lines;
        size_t pos = 0;
        while (pos <= control.size()) {
            size_t nl = control.find('\n', pos);
            lines.push_back(control.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos));
            if (nl == std::string::npos) break;
            pos = nl + 1;
        }
        std::vector<std::string> stanza_lines;
        stanza_lines.push_back("Package: " + pkg);
        stanza_lines.push_back("Status: install ok installed");
        for (const std::string &line : lines)
            if (line.compare(0, 8, "Package:") != 0) stanza_lines.push_back(line);
        fs::path conffiles_path = tmp.path / "conffiles";
        std::vector<std::string> conf_lines;
        std::error_code ec;
        if (fs::is_regular_file(conffiles_path, ec)) {
            std::string cf = read_file(conffiles_path);
            size_t p = 0;
            while (p <= cf.size()) {
                size_t nl = cf.find('\n', p);
                std::string rel = trim(cf.substr(p, nl == std::string::npos ? std::string::npos : nl - p));
                if (!rel.empty()) {
                    std::string stripped = rel;
                    size_t a = 0;
                    while (a < stripped.size() && stripped[a] == '/') ++a;
                    fs::path target = root / stripped.substr(a);
                    std::error_code tec;
                    if (fs::is_regular_file(target, tec)) {
                        conf_lines.push_back(" " + md5_file(target) + " " + rel);
                    }
                }
                if (nl == std::string::npos) break;
                p = nl + 1;
            }
        }
        if (!conf_lines.empty()) {
            stanza_lines.push_back("Conffiles:");
            for (const std::string &l : conf_lines) stanza_lines.push_back(l);
        }
        for (size_t i = 0; i < stanza_lines.size(); ++i) {
            if (i) stanza += "\n";
            stanza += stanza_lines[i];
        }
        fs::path info_dir = root / "var/lib/dpkg/info";
        fs::create_directories(info_dir, ec);
        std::string list_text;
        for (const std::string &path : file_list(deb)) list_text += path + "\n";
        write_file(info_dir / (info_name + ".list"), list_text, 0644);
        const char *copies644[] = {"md5sums", "conffiles", "shlibs", "symbols", "triggers"};
        for (const char *name : copies644) {
            fs::path src = tmp.path / name;
            std::error_code ec2;
            if (fs::is_regular_file(src, ec2)) {
                fs::path dst = info_dir / (info_name + "." + name);
                fs::copy_file(src, dst, fs::copy_options::overwrite_existing, ec2);
                ::chmod(dst.c_str(), 0644);
            }
        }
        const char *copies755[] = {"preinst", "postinst", "prerm", "postrm", "config"};
        for (const char *name : copies755) {
            fs::path src = tmp.path / name;
            std::error_code ec2;
            if (fs::is_regular_file(src, ec2)) {
                fs::path dst = info_dir / (info_name + "." + name);
                fs::copy_file(src, dst, fs::copy_options::overwrite_existing, ec2);
                ::chmod(dst.c_str(), 0755);
            }
        }
    }
    pkgs[key] = stanza;
    std::printf("registered %s %s\n", pkg.c_str(), ver.c_str());
}

int main(int argc, char **argv) {
    if (argc < 3) {
        std::printf("%s", DOC);
        return 2;
    }
    try {
        fs::path root = fs::absolute(argv[1]).lexically_normal();
        fs::path status_path = root / "var/lib/dpkg/status";
        std::string status_text = read_file(status_path);
        std::map<Key, std::string> pkgs = status_packages(status_text);
        for (int i = 2; i < argc; ++i)
            install_deb(root, argv[i], pkgs);
        std::string ordered;
        bool first = true;
        for (const auto &kv : pkgs) {
            if (!first) ordered += "\n\n";
            ordered += kv.second;
            first = false;
        }
        ordered += "\n";
        fs::path tmp = status_path.string() + ".sabyos-tmp";
        write_file(tmp, ordered, 0644);
        fs::rename(tmp, status_path);
        std::printf("updated %s (%zu packages)\n", status_path.c_str(), pkgs.size());
        return 0;
    } catch (const std::exception &e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}

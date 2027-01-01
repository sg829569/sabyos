// Shared helpers for the sabyOS LOCKDOWN Protocol tools (C++17, no Python).
#pragma once
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace saby {

struct Owner {
    uid_t uid = 0;
    gid_t gid = 0;
    bool valid = false;
};

inline std::string envStr(const char *name) {
    const char *v = std::getenv(name);
    return v ? std::string(v) : std::string();
}

inline std::string rootStrip(const std::string &prefix) {
    std::string p = prefix;
    while (!p.empty() && p.back() == '/') p.pop_back();
    return p;
}

inline std::string trim(const std::string &s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) ++a;
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}

inline std::string lower(std::string s) {
    for (char &c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

inline bool startsWith(const std::string &s, const std::string &p) {
    return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
}
inline bool endsWith(const std::string &s, const std::string &p) {
    return s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0;
}
inline bool contains(const std::string &s, const std::string &p) {
    return s.find(p) != std::string::npos;
}
inline bool containsWordInsensitive(const std::string &text, const std::string &w) {
    return lower(text).find(lower(w)) != std::string::npos;
}

inline std::string joinPath(const std::string &a, const std::string &b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    if (a.back() == '/') return a + b;
    return a + "/" + b;
}

inline std::string joinPath(const std::string &a, const std::string &b, const std::string &c) {
    return joinPath(joinPath(a, b), c);
}

inline std::string baseName(const std::string &p) {
    std::string s = p;
    while (s.size() > 1 && s.back() == '/') s.pop_back();
    size_t pos = s.find_last_of('/');
    return pos == std::string::npos ? s : s.substr(pos + 1);
}

inline std::string dirName(const std::string &p) {
    std::string s = p;
    while (s.size() > 1 && s.back() == '/') s.pop_back();
    size_t pos = s.find_last_of('/');
    if (pos == std::string::npos) return "";
    if (pos == 0) return "/";
    return s.substr(0, pos);
}

inline std::string normalizePath(const std::string &path) {
    if (path.empty()) return path;
    bool absolute = path[0] == '/';
    std::vector<std::string> parts;
    std::string cur;
    for (size_t i = 0; i <= path.size(); ++i) {
        char c = i < path.size() ? path[i] : '/';
        if (c == '/') {
            if (!cur.empty() && cur != ".") {
                if (cur == "..") {
                    if (!parts.empty() && parts.back() != "..") parts.pop_back();
                    else if (!absolute) parts.push_back("..");
                } else {
                    parts.push_back(cur);
                }
            }
            cur.clear();
        } else {
            cur += c;
        }
    }
    std::string out = absolute ? "/" : "";
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i) out += "/";
        out += parts[i];
    }
    if (out.empty()) out = absolute ? "/" : ".";
    return out;
}

inline bool isDir(const std::string &p) {
    struct stat st;
    return !p.empty() && ::stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}
inline bool isFile(const std::string &p) {
    struct stat st;
    return !p.empty() && ::stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}
inline bool pathExists(const std::string &p) {
    struct stat st;
    return !p.empty() && ::stat(p.c_str(), &st) == 0;
}
inline bool isSymlink(const std::string &p) {
    struct stat st;
    return !p.empty() && ::lstat(p.c_str(), &st) == 0 && S_ISLNK(st.st_mode);
}
inline bool isExec(const std::string &p) {
    struct stat st;
    return !p.empty() && ::stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode) &&
           ::access(p.c_str(), X_OK) == 0;
}
inline bool lexists(const std::string &p) {
    struct stat st;
    return !p.empty() && ::lstat(p.c_str(), &st) == 0;
}

inline long long fileSize(const std::string &p) {
    struct stat st;
    if (::stat(p.c_str(), &st) != 0) return -1;
    return (long long)st.st_size;
}

inline Owner ownerOf(const std::string &p) {
    struct stat st;
    Owner o;
    if (::stat(p.c_str(), &st) == 0) {
        o.uid = st.st_uid;
        o.gid = st.st_gid;
        o.valid = true;
    }
    return o;
}

inline int fileMode(const std::string &p) {
    struct stat st;
    if (::stat(p.c_str(), &st) != 0) return 0644;
    return (int)(st.st_mode & 07777);
}

inline void chownMaybe(const std::string &p, const Owner &o) {
    if (o.valid && ::geteuid() == 0) {
        if (::chown(p.c_str(), o.uid, o.gid) != 0) { /* best effort */ }
    }
}

inline std::vector<std::string> listDir(const std::string &path) {
    std::vector<std::string> out;
    DIR *d = ::opendir(path.c_str());
    if (!d) return out;
    struct dirent *e;
    while ((e = ::readdir(d)) != nullptr) {
        std::string n = e->d_name;
        if (n == "." || n == "..") continue;
        out.push_back(n);
    }
    ::closedir(d);
    std::sort(out.begin(), out.end());
    return out;
}

// Python-like os.makedirs(..., exist_ok=True) with owner fix for new folders.
inline bool makeDirs(const std::string &folder, const Owner &owner = Owner()) {
    if (folder.empty() || folder == "/" || isDir(folder)) return true;
    std::vector<std::string> missing;
    std::string cur = folder;
    while (!cur.empty() && cur != "/" && !isDir(cur)) {
        missing.push_back(cur);
        std::string parent = dirName(cur);
        if (parent == cur || parent.empty()) break;
        cur = parent;
    }
    for (auto it = missing.rbegin(); it != missing.rend(); ++it) {
        if (::mkdir(it->c_str(), 0755) != 0 && errno != EEXIST) return false;
        ::chmod(it->c_str(), 0755);
        chownMaybe(*it, owner);
    }
    return isDir(folder);
}

inline bool readFile(const std::string &path, std::string &out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

inline std::string readFileOr(const std::string &path, const std::string &def = "") {
    std::string out;
    return readFile(path, out) ? out : def;
}

// Atomic write like the Python helpers (_write_bytes / _write_file).
inline bool writeFileAtomic(const std::string &path, const std::string &data,
                            const Owner &owner = Owner(), int mode = 0644,
                            bool fixOwner = false) {
    std::string dir = dirName(path);
    if (!dir.empty() && !makeDirs(dir, fixOwner ? owner : Owner())) return false;
    std::string tmp = path + ".sabyos-tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out.write(data.data(), (std::streamsize)data.size());
        if (!out) { out.close(); ::unlink(tmp.c_str()); return false; }
    }
    ::chmod(tmp.c_str(), mode);
    if (fixOwner) chownMaybe(tmp, owner);
    if (::rename(tmp.c_str(), path.c_str()) != 0) {
        ::unlink(tmp.c_str());
        return false;
    }
    return true;
}

inline bool copyFile2(const std::string &src, const std::string &dst, const Owner &owner = Owner()) {
    std::string data;
    if (!readFile(src, data)) return false;
    int mode = fileMode(src);
    if (!writeFileAtomic(dst, data, owner, mode, false)) return false;
    if (owner.valid) chownMaybe(dst, owner);
    return true;
}

inline std::string realPathOf(const std::string &p) {
    char buf[4096];
    if (!p.empty() && ::realpath(p.c_str(), buf)) return std::string(buf);
    return p;
}

inline std::vector<std::string> splitLines(const std::string &text) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start <= text.size()) {
        if (start == text.size()) {
            if (!text.empty() && text.back() != '\n') out.push_back("");
            break;
        }
        size_t pos = text.find('\n', start);
        if (pos == std::string::npos) {
            std::string line = text.substr(start);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            out.push_back(line);
            break;
        }
        std::string line = text.substr(start, pos - start);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        out.push_back(line);
        start = pos + 1;
        if (start == text.size()) break; // Python splitlines drops trailing empty
    }
    return out;
}

inline std::string joinLines(const std::vector<std::string> &lines, const std::string &nl) {
    std::string out;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i) out += nl;
        out += lines[i];
    }
    return out;
}

inline std::string rstripCRLF(const std::string &s) {
    size_t e = s.size();
    while (e > 0 && (s[e - 1] == '\r' || s[e - 1] == '\n')) --e;
    return s.substr(0, e);
}

inline std::string nowLocal() {
    std::time_t t = std::time(nullptr);
    std::tm tm;
    ::localtime_r(&t, &tm);
    char buf[64];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tm);
    return buf;
}

inline std::string nowUtc() {
    std::time_t t = std::time(nullptr);
    std::tm tm;
    ::gmtime_r(&t, &tm);
    char buf[64];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S UTC", &tm);
    return buf;
}

// Run a program with arguments, capture stdout/stderr, with timeout in seconds.
struct RunResult {
    int rc = -1;
    bool timedOut = false;
    bool started = false;
    std::string out;
    std::string err;
};

inline RunResult runCapture(const std::vector<std::string> &args, int timeoutSec = 120,
                            const std::string &cwd = "", const std::map<std::string, std::string> *envOverride = nullptr,
                            const std::vector<std::string> &unsetEnv = {}, bool clearEnv = false) {
    RunResult res;
    if (args.empty()) return res;
    char tmplOut[] = "/tmp/sabyos-cap-out-XXXXXX";
    char tmplErr[] = "/tmp/sabyos-cap-err-XXXXXX";
    int fdOut = ::mkstemp(tmplOut);
    int fdErr = ::mkstemp(tmplErr);
    if (fdOut < 0 || fdErr < 0) {
        if (fdOut >= 0) { ::close(fdOut); ::unlink(tmplOut); }
        if (fdErr >= 0) { ::close(fdErr); ::unlink(tmplErr); }
        return res;
    }
    ::close(fdOut);
    ::close(fdErr);
    pid_t pid = ::fork();
    if (pid < 0) {
        ::unlink(tmplOut);
        ::unlink(tmplErr);
        return res;
    }
    if (pid == 0) {
        int o = ::open(tmplOut, O_WRONLY | O_TRUNC);
        int e = ::open(tmplErr, O_WRONLY | O_TRUNC);
        if (o >= 0) { ::dup2(o, 1); ::close(o); }
        if (e >= 0) { ::dup2(e, 2); ::close(e); }
        int devnull = ::open("/dev/null", O_RDONLY);
        if (devnull >= 0) { ::dup2(devnull, 0); ::close(devnull); }
        if (!cwd.empty() && ::chdir(cwd.c_str()) != 0) { /* ignore */ }
        if (clearEnv) ::clearenv();
        if (envOverride) {
            for (const auto &kv : *envOverride) ::setenv(kv.first.c_str(), kv.second.c_str(), 1);
        }
        for (const auto &k : unsetEnv) ::unsetenv(k.c_str());
        std::vector<char *> argv;
        for (const auto &a : args) argv.push_back(const_cast<char *>(a.c_str()));
        argv.push_back(nullptr);
        ::execvp(argv[0], argv.data());
        ::_exit(127);
    }
    res.started = true;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(timeoutSec);
    int status = 0;
    while (true) {
        pid_t w = ::waitpid(pid, &status, WNOHANG);
        if (w == pid) break;
        if (w < 0) { status = 0; break; }
        if (std::chrono::steady_clock::now() >= deadline) {
            res.timedOut = true;
            ::kill(pid, SIGKILL);
            ::waitpid(pid, &status, 0);
            break;
        }
        ::usleep(20000);
    }
    if (!res.timedOut) {
        if (WIFEXITED(status)) res.rc = WEXITSTATUS(status);
        else if (WIFSIGNALED(status)) res.rc = 128 + WTERMSIG(status);
    }
    readFile(tmplOut, res.out);
    readFile(tmplErr, res.err);
    ::unlink(tmplOut);
    ::unlink(tmplErr);
    return res;
}

inline std::string findTool(const std::string &name) {
    std::vector<std::string> dirs{"/usr/bin", "/bin", "/usr/local/bin", "/usr/sbin", "/sbin"};
    for (const auto &d : dirs) {
        std::string p = d + "/" + name;
        if (isExec(p)) return p;
    }
    const std::string path = envStr("PATH");
    std::string cur;
    for (size_t i = 0; i <= path.size(); ++i) {
        if (i == path.size() || path[i] == ':') {
            if (!cur.empty()) {
                std::string p = cur + "/" + name;
                if (isExec(p)) return p;
            }
            cur.clear();
        } else {
            cur += path[i];
        }
    }
    return "";
}

inline bool sha256File(const std::string &path, std::string &hex) {
    std::string tool = findTool("sha256sum");
    if (tool.empty()) return false;
    RunResult r = runCapture({tool, "--", path}, 120);
    if (r.rc != 0) return false;
    std::string line = trim(r.out);
    if (line.size() < 64) return false;
    hex = lower(line.substr(0, 64));
    return true;
}

inline std::string sha256BytesViaTemp(const std::string &data) {
    char tmpl[] = "/tmp/sabyos-sha-XXXXXX";
    int fd = ::mkstemp(tmpl);
    if (fd < 0) return "";
    {
        size_t off = 0;
        while (off < data.size()) {
            ssize_t w = ::write(fd, data.data() + off, data.size() - off);
            if (w <= 0) break;
            off += (size_t)w;
        }
    }
    ::close(fd);
    std::string hex;
    sha256File(tmpl, hex);
    ::unlink(tmpl);
    return hex;
}

// ---------------------------------------------------------------------------
// Tiny JSON value / parser / sorted pretty printer (json.dumps indent=2,
// sort_keys=True compatible output).
// ---------------------------------------------------------------------------
struct Json {
    enum Type { NUL, BOOL, INT, STR, ARR, OBJ } type = NUL;
    bool b = false;
    long long i = 0;
    std::string s;
    std::vector<Json> a;
    std::map<std::string, Json> o;

    static Json null() { return Json(); }
    static Json boolean(bool v) { Json j; j.type = BOOL; j.b = v; return j; }
    static Json integer(long long v) { Json j; j.type = INT; j.i = v; return j; }
    static Json str(const std::string &v) { Json j; j.type = STR; j.s = v; return j; }
    static Json array() { Json j; j.type = ARR; return j; }
    static Json object() { Json j; j.type = OBJ; return j; }
    Json &set(const std::string &k, const Json &v) { type = OBJ; o[k] = v; return *this; }
    Json &push(const Json &v) { type = ARR; a.push_back(v); return *this; }
    const Json *get(const std::string &k) const {
        if (type != OBJ) return nullptr;
        auto it = o.find(k);
        return it == o.end() ? nullptr : &it->second;
    }
};

inline std::string jsonEscape(const std::string &s) {
    std::string out = "\"";
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += (char)c;
                }
        }
    }
    out += "\"";
    return out;
}

inline void jsonDumpRec(const Json &j, int indent, std::string &out) {
    switch (j.type) {
        case Json::NUL: out += "null"; break;
        case Json::BOOL: out += j.b ? "true" : "false"; break;
        case Json::INT: out += std::to_string(j.i); break;
        case Json::STR: out += jsonEscape(j.s); break;
        case Json::ARR: {
            if (j.a.empty()) { out += "[]"; break; }
            out += "[\n";
            for (size_t k = 0; k < j.a.size(); ++k) {
                out.append((size_t)indent + 2, ' ');
                jsonDumpRec(j.a[k], indent + 2, out);
                if (k + 1 < j.a.size()) out += ",";
                out += "\n";
            }
            out.append((size_t)indent, ' ');
            out += "]";
            break;
        }
        case Json::OBJ: {
            if (j.o.empty()) { out += "{}"; break; }
            out += "{\n";
            size_t k = 0;
            for (const auto &kv : j.o) { // std::map is sorted by key
                out.append((size_t)indent + 2, ' ');
                out += jsonEscape(kv.first) + ": ";
                jsonDumpRec(kv.second, indent + 2, out);
                if (++k < j.o.size()) out += ",";
                out += "\n";
            }
            out.append((size_t)indent, ' ');
            out += "}";
            break;
        }
    }
}

inline std::string jsonDump(const Json &j, int indent = 0) {
    std::string out;
    jsonDumpRec(j, indent, out);
    return out;
}

class JsonParser {
public:
    explicit JsonParser(const std::string &text) : t(text) {}
    bool parse(Json &out) {
        skip();
        if (!value(out)) return false;
        skip();
        return pos == t.size();
    }
private:
    const std::string &t;
    size_t pos = 0;
    void skip() {
        while (pos < t.size() && (t[pos] == ' ' || t[pos] == '\t' || t[pos] == '\n' || t[pos] == '\r')) ++pos;
    }
    bool value(Json &out) {
        skip();
        if (pos >= t.size()) return false;
        char c = t[pos];
        if (c == '{') return object(out);
        if (c == '[') return array(out);
        if (c == '"') { std::string s; if (!string(s)) return false; out = Json::str(s); return true; }
        if (t.compare(pos, 4, "true") == 0) { pos += 4; out = Json::boolean(true); return true; }
        if (t.compare(pos, 5, "false") == 0) { pos += 5; out = Json::boolean(false); return true; }
        if (t.compare(pos, 4, "null") == 0) { pos += 4; out = Json::null(); return true; }
        return number(out);
    }
    bool string(std::string &out) {
        if (pos >= t.size() || t[pos] != '"') return false;
        ++pos;
        out.clear();
        while (pos < t.size()) {
            char c = t[pos++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos >= t.size()) return false;
                char e = t[pos++];
                switch (e) {
                    case '"': out += '"'; break;
                    case '\\': out += '\\'; break;
                    case '/': out += '/'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'n': out += '\n'; break;
                    case 'r': out += '\r'; break;
                    case 't': out += '\t'; break;
                    case 'u': {
                        if (pos + 4 > t.size()) return false;
                        unsigned cp = 0;
                        for (int i = 0; i < 4; ++i) {
                            char h = t[pos++];
                            cp <<= 4;
                            if (h >= '0' && h <= '9') cp |= (unsigned)(h - '0');
                            else if (h >= 'a' && h <= 'f') cp |= (unsigned)(h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') cp |= (unsigned)(h - 'A' + 10);
                            else return false;
                        }
                        if (cp < 0x80) out += (char)cp;
                        else if (cp < 0x800) {
                            out += (char)(0xC0 | (cp >> 6));
                            out += (char)(0x80 | (cp & 0x3F));
                        } else {
                            out += (char)(0xE0 | (cp >> 12));
                            out += (char)(0x80 | ((cp >> 6) & 0x3F));
                            out += (char)(0x80 | (cp & 0x3F));
                        }
                        break;
                    }
                    default: out += e; break;
                }
            } else {
                out += c;
            }
        }
        return false;
    }
    bool number(Json &out) {
        size_t start = pos;
        if (pos < t.size() && (t[pos] == '-' || t[pos] == '+')) ++pos;
        bool digits = false;
        while (pos < t.size() && std::isdigit((unsigned char)t[pos])) { ++pos; digits = true; }
        if (!digits) return false;
        if (pos < t.size() && (t[pos] == '.' || t[pos] == 'e' || t[pos] == 'E')) {
            while (pos < t.size() && (std::isdigit((unsigned char)t[pos]) || t[pos] == '.' || t[pos] == 'e' || t[pos] == 'E' || t[pos] == '-' || t[pos] == '+')) ++pos;
        }
        out = Json::integer(std::atoll(t.substr(start, pos - start).c_str()));
        return true;
    }
    bool object(Json &out) {
        if (t[pos] != '{') return false;
        ++pos;
        out = Json::object();
        skip();
        if (pos < t.size() && t[pos] == '}') { ++pos; return true; }
        while (true) {
            skip();
            std::string k;
            if (!string(k)) return false;
            skip();
            if (pos >= t.size() || t[pos] != ':') return false;
            ++pos;
            Json v;
            if (!value(v)) return false;
            out.o[k] = v;
            skip();
            if (pos >= t.size()) return false;
            if (t[pos] == ',') { ++pos; continue; }
            if (t[pos] == '}') { ++pos; return true; }
            return false;
        }
    }
    bool array(Json &out) {
        if (t[pos] != '[') return false;
        ++pos;
        out = Json::array();
        skip();
        if (pos < t.size() && t[pos] == ']') { ++pos; return true; }
        while (true) {
            Json v;
            if (!value(v)) return false;
            out.a.push_back(v);
            skip();
            if (pos >= t.size()) return false;
            if (t[pos] == ',') { ++pos; continue; }
            if (t[pos] == ']') { ++pos; return true; }
            return false;
        }
    }
};

inline bool jsonParse(const std::string &text, Json &out) {
    JsonParser p(text);
    return p.parse(out);
}

// ---------------------------------------------------------------------------
// Steam library discovery and VDF helpers shared by lockdown-fix and ue4ss
// ---------------------------------------------------------------------------
inline const std::vector<std::string> &steamRels() {
    static const std::vector<std::string> rels = {
        ".steam/steam", ".local/share/Steam", ".steam/root",
        ".var/app/com.valvesoftware.Steam/.local/share/Steam"};
    return rels;
}

inline std::vector<std::string> homeDirs(const std::string &prefix) {
    std::vector<std::string> homes;
    if (::geteuid() != 0 && prefix.empty()) {
        std::string home = envStr("HOME");
        if (!home.empty() && isDir(home)) homes.push_back(home);
        return homes;
    }
    std::string base = prefix + "/home";
    for (const auto &name : listDir(base)) {
        std::string path = joinPath(base, name);
        if (isDir(path)) homes.push_back(path);
    }
    std::string root = prefix + "/root";
    if (!prefix.empty() && isDir(root)) {
        homes.push_back(root);
    } else if (prefix.empty() && ::geteuid() == 0 && isDir("/root")) {
        homes.push_back("/root");
    }
    return homes;
}

inline std::vector<std::string> steamLibraries(const std::string &home) {
    std::vector<std::string> roots;
    for (const auto &rel : steamRels()) {
        std::string path = joinPath(home, rel);
        if (isDir(path)) {
            std::string real = realPathOf(path);
            if (std::find(roots.begin(), roots.end(), real) == roots.end()) roots.push_back(real);
        }
    }
    std::vector<std::string> libraries;
    auto addLib = [&](const std::string &p) {
        if (std::find(libraries.begin(), libraries.end(), p) == libraries.end()) libraries.push_back(p);
    };
    for (const auto &root : roots) {
        std::string steamapps = joinPath(root, "steamapps");
        if (!isDir(steamapps)) continue;
        addLib(realPathOf(steamapps));
        std::string vdf = joinPath(steamapps, "libraryfolders.vdf");
        std::string text;
        if (!readFile(vdf, text)) continue;
        // Find every "path" "VALUE" pair.
        size_t pos = 0;
        while (pos < text.size()) {
            size_t quote = text.find('"', pos);
            if (quote == std::string::npos) break;
            size_t end = text.find('"', quote + 1);
            if (end == std::string::npos) break;
            std::string key = text.substr(quote + 1, end - quote - 1);
            pos = end + 1;
            if (lower(key) != "path") continue;
            size_t q2 = text.find('"', pos);
            if (q2 == std::string::npos) break;
            size_t e2 = text.find('"', q2 + 1);
            if (e2 == std::string::npos) break;
            std::string value = text.substr(q2 + 1, e2 - q2 - 1);
            pos = e2 + 1;
            std::string cleaned;
            for (size_t i = 0; i < value.size(); ++i) {
                if (value[i] == '\\' && i + 1 < value.size()) {
                    cleaned += value[i + 1];
                    ++i;
                } else {
                    cleaned += value[i];
                }
            }
            std::string other = joinPath(cleaned, "steamapps");
            if (isDir(other)) addLib(realPathOf(other));
        }
    }
    return libraries;
}

struct VdfToken {
    bool isString;
    std::string value;
};

inline std::vector<VdfToken> vdfTokens(const std::string &text) {
    std::vector<VdfToken> out;
    size_t i = 0, n = text.size();
    while (i < n) {
        char c = text[i];
        if (c == '{' || c == '}') {
            out.push_back({false, std::string(1, c)});
            ++i;
        } else if (c == '"') {
            ++i;
            std::string buf;
            while (i < n && text[i] != '"') {
                if (text[i] == '\\' && i + 1 < n) {
                    buf += text[i + 1];
                    i += 2;
                } else {
                    buf += text[i++];
                }
            }
            if (i < n) ++i;
            out.push_back({true, buf});
        } else {
            ++i;
        }
    }
    return out;
}

inline bool vdfAppValue(const std::string &text, const std::string &appid,
                        const std::string &wanted, std::string &value) {
    auto tokens = vdfTokens(text);
    std::vector<std::string> stack;
    size_t i = 0;
    while (i < tokens.size()) {
        if (tokens[i].isString) {
            if (i + 1 < tokens.size() && !tokens[i + 1].isString && tokens[i + 1].value == "{") {
                stack.push_back(tokens[i].value);
                i += 2;
                continue;
            }
            if (std::find(stack.begin(), stack.end(), appid) != stack.end() &&
                i + 1 < tokens.size() && tokens[i + 1].isString) {
                if (tokens[i].value == wanted) {
                    value = tokens[i + 1].value;
                    return true;
                }
                i += 2;
                continue;
            }
            ++i;
            continue;
        }
        if (tokens[i].value == "}" && !stack.empty()) stack.pop_back();
        ++i;
    }
    return false;
}

inline std::string steamLaunchOptions(const std::vector<std::string> &homes,
                                      const std::string &appid) {
    for (const auto &home : homes) {
        for (const auto &rel : steamRels()) {
            std::string userdata = joinPath(joinPath(home, rel), "userdata");
            if (!isDir(userdata)) continue;
            for (const auto &name : listDir(userdata)) {
                std::string vdf = joinPath(userdata, name + "/config/localconfig.vdf");
                if (!isFile(vdf)) continue;
                std::string text;
                if (!readFile(vdf, text)) continue;
                std::string value;
                if (vdfAppValue(text, appid, "LaunchOptions", value) && !value.empty())
                    return value;
            }
        }
    }
    return "";
}

inline std::string toLowerStr(const std::string &s) { return lower(s); }

} // namespace saby

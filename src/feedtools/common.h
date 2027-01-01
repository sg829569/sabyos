// Shared helpers for the sabyOS build/update feed tools (C++17, no Python).
#pragma once

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <utime.h>
#include <vector>

namespace sbt {

// ---------------------------------------------------------------------------
// Basic path and file helpers
// ---------------------------------------------------------------------------
static inline bool startsWith(const std::string &s, const std::string &p) {
    return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
}

static inline bool endsWith(const std::string &s, const std::string &p) {
    return s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0;
}

static inline std::string trim(const std::string &s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n'))
        ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n'))
        --b;
    return s.substr(a, b - a);
}

static inline std::string lowerAscii(std::string s) {
    for (char &c : s)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return s;
}

static inline std::string dirName(const std::string &p) {
    const size_t i = p.find_last_of('/');
    if (i == std::string::npos) return ".";
    if (i == 0) return "/";
    return p.substr(0, i);
}

static inline std::string baseName(const std::string &p) {
    const size_t i = p.find_last_of('/');
    if (i == std::string::npos) return p;
    return p.substr(i + 1);
}

static inline bool pathExists(const std::string &p) {
    struct stat st;
    return ::lstat(p.c_str(), &st) == 0;
}

static inline bool isDir(const std::string &p) {
    struct stat st;
    return ::lstat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

static inline bool isRegular(const std::string &p) {
    struct stat st;
    return ::lstat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

static inline bool isSymlink(const std::string &p) {
    struct stat st;
    return ::lstat(p.c_str(), &st) == 0 && S_ISLNK(st.st_mode);
}

static inline bool fileReadable(const std::string &p) {
    struct stat st;
    if (::lstat(p.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) return false;
    return ::access(p.c_str(), R_OK) == 0;
}

static inline std::string readFile(const std::string &p) {
    int fd = ::open(p.c_str(), O_RDONLY);
    if (fd < 0) throw std::runtime_error("cannot read " + p + ": " + std::strerror(errno));
    std::string out;
    char buf[65536];
    for (;;) {
        ssize_t n = ::read(fd, buf, sizeof(buf));
        if (n < 0) {
            if (errno == EINTR) continue;
            int e = errno;
            ::close(fd);
            throw std::runtime_error("cannot read " + p + ": " + std::strerror(e));
        }
        if (n == 0) break;
        out.append(buf, (size_t)n);
    }
    ::close(fd);
    return out;
}

static inline bool readFileBool(const std::string &p, std::string &out) {
    try {
        out = readFile(p);
        return true;
    } catch (...) {
        return false;
    }
}

static inline void writeFile(const std::string &p, const std::string &data, mode_t mode = 0644) {
    int fd = ::open(p.c_str(), O_WRONLY | O_CREAT | O_TRUNC, mode);
    if (fd < 0) throw std::runtime_error("cannot write " + p + ": " + std::strerror(errno));
    size_t off = 0;
    while (off < data.size()) {
        ssize_t n = ::write(fd, data.data() + off, data.size() - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            int e = errno;
            ::close(fd);
            throw std::runtime_error("cannot write " + p + ": " + std::strerror(e));
        }
        off += (size_t)n;
    }
    if (::fchmod(fd, mode) != 0) { /* ignore */ }
    ::close(fd);
}

static inline void mkdirs(const std::string &p) {
    if (p.empty() || p == "/" || p == ".") return;
    struct stat st;
    if (::stat(p.c_str(), &st) == 0) {
        if (S_ISDIR(st.st_mode)) return;
        throw std::runtime_error("not a directory: " + p);
    }
    mkdirs(dirName(p));
    if (::mkdir(p.c_str(), 0755) != 0 && errno != EEXIST)
        throw std::runtime_error("cannot make directory " + p + ": " + std::strerror(errno));
}

static inline void removeTree(const std::string &p) {
    struct stat st;
    if (::lstat(p.c_str(), &st) != 0) return;
    if (S_ISDIR(st.st_mode)) {
        DIR *d = ::opendir(p.c_str());
        if (!d) return;
        std::vector<std::string> names;
        struct dirent *e;
        while ((e = ::readdir(d)) != nullptr) {
            std::string n = e->d_name;
            if (n == "." || n == "..") continue;
            names.push_back(n);
        }
        ::closedir(d);
        for (const std::string &n : names) removeTree(p + "/" + n);
        ::rmdir(p.c_str());
    } else {
        ::unlink(p.c_str());
    }
}

static inline void copyFileBytes(const std::string &src, const std::string &dst, mode_t mode) {
    int in = ::open(src.c_str(), O_RDONLY);
    if (in < 0) throw std::runtime_error("cannot read " + src + ": " + std::strerror(errno));
    int out = ::open(dst.c_str(), O_WRONLY | O_CREAT | O_TRUNC, mode);
    if (out < 0) {
        int e = errno;
        ::close(in);
        throw std::runtime_error("cannot write " + dst + ": " + std::strerror(e));
    }
    char buf[262144];
    for (;;) {
        ssize_t n = ::read(in, buf, sizeof(buf));
        if (n < 0) {
            if (errno == EINTR) continue;
            int e = errno;
            ::close(in);
            ::close(out);
            throw std::runtime_error("cannot read " + src + ": " + std::strerror(e));
        }
        if (n == 0) break;
        size_t off = 0;
        while (off < (size_t)n) {
            ssize_t w = ::write(out, buf + off, (size_t)n - off);
            if (w < 0) {
                if (errno == EINTR) continue;
                int e = errno;
                ::close(in);
                ::close(out);
                throw std::runtime_error("cannot write " + dst + ": " + std::strerror(e));
            }
            off += (size_t)w;
        }
    }
    ::close(in);
    if (::fchmod(out, mode) != 0) { /* ignore */ }
    ::close(out);
}

// Copy content, permission bits and timestamps (like shutil.copy2 for a file).
static inline void copyFile2(const std::string &src, const std::string &dst) {
    struct stat st;
    if (::stat(src.c_str(), &st) != 0)
        throw std::runtime_error("cannot stat " + src + ": " + std::strerror(errno));
    copyFileBytes(src, dst, st.st_mode & 07777);
    struct timespec ts[2];
    ts[0] = st.st_atim;
    ts[1] = st.st_mtim;
    ::utimensat(AT_FDCWD, dst.c_str(), ts, 0);
}

// Normalize a path lexically (like os.path.normpath/abspath without symlinks).
static inline std::string normPath(const std::string &in) {
    std::string p = in;
    bool absolute = !p.empty() && p[0] == '/';
    std::vector<std::string> parts;
    size_t i = 0;
    while (i < p.size()) {
        while (i < p.size() && p[i] == '/') ++i;
        size_t j = i;
        while (j < p.size() && p[j] != '/') ++j;
        if (j > i) {
            std::string part = p.substr(i, j - i);
            if (part == "." || part.empty()) {
                // skip
            } else if (part == "..") {
                if (!parts.empty() && parts.back() != "..") parts.pop_back();
                else if (!absolute) parts.push_back("..");
            } else {
                parts.push_back(part);
            }
        }
        i = j;
    }
    std::string out = absolute ? "/" : "";
    for (size_t k = 0; k < parts.size(); ++k) {
        if (k) out += "/";
        out += parts[k];
    }
    if (out.empty()) out = absolute ? "/" : ".";
    return out;
}

static inline std::string absPath(const std::string &p) {
    if (!p.empty() && p[0] == '/') return normPath(p);
    char cwd[PATH_MAX];
    if (!::getcwd(cwd, sizeof(cwd))) return normPath(p);
    return normPath(std::string(cwd) + "/" + p);
}

// Like os.path.relpath(target, base). Both paths must be normalized/absolute.
static inline std::string relPath(const std::string &target, const std::string &base) {
    std::string t = normPath(target);
    std::string b = normPath(base);
    std::vector<std::string> tp, bp;
    auto split = [](const std::string &s, std::vector<std::string> &out) {
        size_t i = 0;
        while (i < s.size()) {
            while (i < s.size() && s[i] == '/') ++i;
            size_t j = i;
            while (j < s.size() && s[j] != '/') ++j;
            if (j > i) out.push_back(s.substr(i, j - i));
            i = j;
        }
    };
    split(t, tp);
    split(b, bp);
    size_t common = 0;
    while (common < tp.size() && common < bp.size() && tp[common] == bp[common]) ++common;
    std::vector<std::string> out;
    for (size_t i = common; i < bp.size(); ++i) out.push_back("..");
    for (size_t i = common; i < tp.size(); ++i) out.push_back(tp[i]);
    std::string res;
    for (size_t i = 0; i < out.size(); ++i) {
        if (i) res += "/";
        res += out[i];
    }
    return res.empty() ? "." : res;
}

// Find the repository root. Works from tools/, scripts/ or the current folder.
static inline std::string findRoot() {
    auto check = [](std::string d) -> std::string {
        while (!d.empty() && d != "/") {
            if (isDir(d + "/overlay") && isDir(d + "/updates") && isDir(d + "/tools"))
                return d;
            d = dirName(d);
        }
        return "";
    };
    char buf[PATH_MAX];
    ssize_t n = ::readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n > 0) {
        buf[n] = 0;
        std::string r = check(dirName(buf));
        if (!r.empty()) return r;
    }
    char cwd[PATH_MAX];
    if (::getcwd(cwd, sizeof(cwd))) {
        std::string r = check(cwd);
        if (!r.empty()) return r;
    }
    return ".";
}

// ---------------------------------------------------------------------------
// SHA-256
// ---------------------------------------------------------------------------
class Sha256 {
public:
    Sha256() { reset(); }

    void reset() {
        h_[0] = 0x6a09e667; h_[1] = 0xbb67ae85; h_[2] = 0x3c6ef372; h_[3] = 0xa54ff53a;
        h_[4] = 0x510e527f; h_[5] = 0x9b05688c; h_[6] = 0x1f83d9ab; h_[7] = 0x5be0cd19;
        len_ = 0;
        fill_ = 0;
    }

    void update(const unsigned char *data, size_t n) {
        len_ += (uint64_t)n;
        while (n > 0) {
            size_t take = 64 - fill_;
            if (take > n) take = n;
            std::memcpy(buf_ + fill_, data, take);
            fill_ += take;
            data += take;
            n -= take;
            if (fill_ == 64) {
                block(buf_);
                fill_ = 0;
            }
        }
    }

    std::string hexDigest() {
        uint64_t bits = len_ * 8;
        unsigned char pad = 0x80;
        update(&pad, 1);
        unsigned char zero = 0;
        while (fill_ != 56) update(&zero, 1);
        unsigned char sz[8];
        for (int i = 0; i < 8; ++i) sz[7 - i] = (unsigned char)((bits >> (8 * i)) & 0xff);
        // update() would change len_, but the digest is computed after this.
        for (int i = 0; i < 8; ++i) buf_[fill_++] = sz[i];
        block(buf_);
        fill_ = 0;
        static const char *hex = "0123456789abcdef";
        std::string out(64, '0');
        for (int i = 0; i < 8; ++i) {
            for (int j = 0; j < 8; ++j)
                out[i * 8 + j] = hex[(h_[i] >> (28 - 4 * j)) & 0xf];
        }
        return out;
    }

private:
    uint32_t h_[8];
    uint64_t len_;
    unsigned char buf_[64];
    size_t fill_;

    static inline uint32_t ror(uint32_t x, uint32_t n) { return (x >> n) | (x << (32 - n)); }

    void block(const unsigned char *p) {
        static const uint32_t k[64] = {
            0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
            0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
            0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
            0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
            0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
            0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
            0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
            0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
        };
        uint32_t w[64];
        for (int i = 0; i < 16; ++i) {
            w[i] = ((uint32_t)p[i * 4] << 24) | ((uint32_t)p[i * 4 + 1] << 16) |
                   ((uint32_t)p[i * 4 + 2] << 8) | (uint32_t)p[i * 4 + 3];
        }
        for (int i = 16; i < 64; ++i) {
            uint32_t s0 = ror(w[i - 15], 7) ^ ror(w[i - 15], 18) ^ (w[i - 15] >> 3);
            uint32_t s1 = ror(w[i - 2], 17) ^ ror(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h_[0], b = h_[1], c = h_[2], d = h_[3];
        uint32_t e = h_[4], f = h_[5], g = h_[6], h = h_[7];
        for (int i = 0; i < 64; ++i) {
            uint32_t S1 = ror(e, 6) ^ ror(e, 11) ^ ror(e, 25);
            uint32_t ch = (e & f) ^ ((~e) & g);
            uint32_t temp1 = h + S1 + ch + k[i] + w[i];
            uint32_t S0 = ror(a, 2) ^ ror(a, 13) ^ ror(a, 22);
            uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t temp2 = S0 + maj;
            h = g; g = f; f = e; e = d + temp1;
            d = c; c = b; b = a; a = temp1 + temp2;
        }
        h_[0] += a; h_[1] += b; h_[2] += c; h_[3] += d;
        h_[4] += e; h_[5] += f; h_[6] += g; h_[7] += h;
    }
};

static inline std::string sha256File(const std::string &path) {
    int fd = ::open(path.c_str(), O_RDONLY);
    if (fd < 0) throw std::runtime_error("cannot read " + path + ": " + std::strerror(errno));
    Sha256 h;
    unsigned char buf[1 << 20];
    for (;;) {
        ssize_t n = ::read(fd, buf, sizeof(buf));
        if (n < 0) {
            if (errno == EINTR) continue;
            int e = errno;
            ::close(fd);
            throw std::runtime_error("cannot read " + path + ": " + std::strerror(e));
        }
        if (n == 0) break;
        h.update(buf, (size_t)n);
    }
    ::close(fd);
    return h.hexDigest();
}

// ---------------------------------------------------------------------------
// Minimal JSON parser
// ---------------------------------------------------------------------------
struct Json {
    enum Type { Null, Bool, Number, String, Array, Object } type = Null;
    bool boolean = false;
    double number = 0;
    std::string str;
    std::vector<Json> arr;
    std::map<std::string, Json> obj;

    const Json *get(const std::string &key) const {
        if (type != Object) return nullptr;
        auto it = obj.find(key);
        return it == obj.end() ? nullptr : &it->second;
    }
};

class JsonParser {
public:
    explicit JsonParser(const std::string &s) : s_(s), i_(0) {}

    Json parse() {
        skipWs();
        Json v = value();
        skipWs();
        if (i_ != s_.size()) throw std::runtime_error("trailing data");
        return v;
    }

private:
    const std::string &s_;
    size_t i_;

    void skipWs() {
        while (i_ < s_.size() && (s_[i_] == ' ' || s_[i_] == '\t' || s_[i_] == '\n' || s_[i_] == '\r'))
            ++i_;
    }

    [[noreturn]] void fail(const char *msg) { throw std::runtime_error(msg); }

    Json value() {
        skipWs();
        if (i_ >= s_.size()) fail("unexpected end");
        char c = s_[i_];
        if (c == '{') return object();
        if (c == '[') return array();
        if (c == '"') {
            Json v;
            v.type = Json::String;
            v.str = string();
            return v;
        }
        if (c == 't' && s_.compare(i_, 4, "true") == 0) {
            i_ += 4;
            Json v; v.type = Json::Bool; v.boolean = true; return v;
        }
        if (c == 'f' && s_.compare(i_, 5, "false") == 0) {
            i_ += 5;
            Json v; v.type = Json::Bool; v.boolean = false; return v;
        }
        if (c == 'n' && s_.compare(i_, 4, "null") == 0) {
            i_ += 4;
            return Json();
        }
        if (c == '-' || (c >= '0' && c <= '9')) return number();
        fail("bad JSON value");
    }

    Json object() {
        Json v;
        v.type = Json::Object;
        ++i_; // {
        skipWs();
        if (i_ < s_.size() && s_[i_] == '}') { ++i_; return v; }
        for (;;) {
            skipWs();
            if (i_ >= s_.size() || s_[i_] != '"') fail("expected key");
            std::string key = string();
            skipWs();
            if (i_ >= s_.size() || s_[i_] != ':') fail("expected colon");
            ++i_;
            Json val = value();
            v.obj[key] = val;
            skipWs();
            if (i_ < s_.size() && s_[i_] == ',') { ++i_; continue; }
            if (i_ < s_.size() && s_[i_] == '}') { ++i_; break; }
            fail("expected comma or brace");
        }
        return v;
    }

    Json array() {
        Json v;
        v.type = Json::Array;
        ++i_; // [
        skipWs();
        if (i_ < s_.size() && s_[i_] == ']') { ++i_; return v; }
        for (;;) {
            v.arr.push_back(value());
            skipWs();
            if (i_ < s_.size() && s_[i_] == ',') { ++i_; continue; }
            if (i_ < s_.size() && s_[i_] == ']') { ++i_; break; }
            fail("expected comma or bracket");
        }
        return v;
    }

    Json number() {
        size_t start = i_;
        if (s_[i_] == '-') ++i_;
        while (i_ < s_.size() && s_[i_] >= '0' && s_[i_] <= '9') ++i_;
        if (i_ < s_.size() && s_[i_] == '.') {
            ++i_;
            while (i_ < s_.size() && s_[i_] >= '0' && s_[i_] <= '9') ++i_;
        }
        if (i_ < s_.size() && (s_[i_] == 'e' || s_[i_] == 'E')) {
            ++i_;
            if (i_ < s_.size() && (s_[i_] == '+' || s_[i_] == '-')) ++i_;
            while (i_ < s_.size() && s_[i_] >= '0' && s_[i_] <= '9') ++i_;
        }
        Json v;
        v.type = Json::Number;
        v.number = std::strtod(s_.substr(start, i_ - start).c_str(), nullptr);
        return v;
    }

    static void appendUtf8(std::string &out, uint32_t cp) {
        if (cp <= 0x7f) out += char(cp);
        else if (cp <= 0x7ff) {
            out += char(0xc0 | (cp >> 6));
            out += char(0x80 | (cp & 0x3f));
        } else if (cp <= 0xffff) {
            out += char(0xe0 | (cp >> 12));
            out += char(0x80 | ((cp >> 6) & 0x3f));
            out += char(0x80 | (cp & 0x3f));
        } else {
            out += char(0xf0 | (cp >> 18));
            out += char(0x80 | ((cp >> 12) & 0x3f));
            out += char(0x80 | ((cp >> 6) & 0x3f));
            out += char(0x80 | (cp & 0x3f));
        }
    }

    unsigned hex4() {
        if (i_ + 4 > s_.size()) fail("bad unicode escape");
        unsigned v = 0;
        for (int k = 0; k < 4; ++k) {
            char c = s_[i_++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= unsigned(c - '0');
            else if (c >= 'a' && c <= 'f') v |= unsigned(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= unsigned(c - 'A' + 10);
            else fail("bad unicode escape");
        }
        return v;
    }

    std::string string() {
        ++i_; // opening quote
        std::string out;
        while (i_ < s_.size()) {
            char c = s_[i_++];
            if (c == '"') return out;
            if (c == '\\') {
                if (i_ >= s_.size()) fail("bad escape");
                char e = s_[i_++];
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
                        uint32_t cp = hex4();
                        if (cp >= 0xd800 && cp <= 0xdbff && i_ + 2 <= s_.size() &&
                            s_[i_] == '\\' && s_[i_ + 1] == 'u') {
                            i_ += 2;
                            uint32_t lo = hex4();
                            if (lo >= 0xdc00 && lo <= 0xdfff)
                                cp = 0x10000 + ((cp - 0xd800) << 10) + (lo - 0xdc00);
                            else cp = 0xfffd;
                        }
                        appendUtf8(out, cp);
                        break;
                    }
                    default: fail("bad escape");
                }
            } else {
                out += c;
            }
        }
        fail("unterminated string");
    }
};

static inline std::string jsonEscape(const std::string &s) {
    std::string out;
    out.reserve(s.size() + 8);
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
                    out += char(c);
                }
        }
    }
    return out;
}

// ---------------------------------------------------------------------------
// Manifest model
// ---------------------------------------------------------------------------
struct FeedEntry {
    std::string path;
    std::string url;
    std::string sha256;
    std::string mode;
};

struct Manifest {
    std::string version;
    std::string channel;
    std::string codename;
    std::string released;
    std::string notes;
    std::vector<FeedEntry> files;
};

static inline bool parseManifest(const std::string &text, Manifest &out, std::string &err) {
    try {
        Json root = JsonParser(text).parse();
        if (root.type != Json::Object) {
            err = "manifest is not an object";
            return false;
        }
        out = Manifest();
        auto getStr = [&](const char *key, std::string &dst, bool required) -> bool {
            const Json *v = root.get(key);
            if (!v) {
                if (required) { err = std::string("missing ") + key; return false; }
                return true;
            }
            if (v->type != Json::String) {
                if (required) { err = std::string("bad ") + key; return false; }
                return true;
            }
            dst = v->str;
            return true;
        };
        if (!getStr("version", out.version, false)) return false;
        if (!getStr("channel", out.channel, false)) return false;
        if (!getStr("codename", out.codename, false)) return false;
        if (!getStr("released", out.released, false)) return false;
        if (!getStr("notes", out.notes, false)) return false;
        const Json *files = root.get("files");
        if (files) {
            if (files->type != Json::Array) {
                err = "files is not an array";
                return false;
            }
            for (const Json &item : files->arr) {
                if (item.type != Json::Object) continue;
                const Json *p = item.get("path");
                if (!p) continue;
                FeedEntry e;
                if (p->type != Json::String || p->str.empty()) continue;
                e.path = p->str;
                if (const Json *u = item.get("url")) if (u->type == Json::String) e.url = u->str;
                if (const Json *s = item.get("sha256")) if (s->type == Json::String) e.sha256 = s->str;
                if (const Json *m = item.get("mode")) if (m->type == Json::String) e.mode = m->str;
                out.files.push_back(e);
            }
        }
        return true;
    } catch (const std::exception &ex) {
        err = ex.what();
        return false;
    }
}

static inline bool loadManifest(const std::string &path, Manifest &out, std::string &err) {
    std::string text;
    if (!readFileBool(path, text)) {
        err = "cannot read file";
        return false;
    }
    return parseManifest(text, out, err);
}

// Write the manifest with Python json.dump(indent=2) formatting.
static inline std::string renderManifest(const Manifest &m) {
    std::string o;
    o += "{\n";
    o += "  \"version\": \"" + jsonEscape(m.version) + "\",\n";
    o += "  \"channel\": \"" + jsonEscape(m.channel) + "\",\n";
    o += "  \"codename\": \"" + jsonEscape(m.codename) + "\",\n";
    o += "  \"released\": \"" + jsonEscape(m.released) + "\",\n";
    o += "  \"notes\": \"" + jsonEscape(m.notes) + "\",\n";
    if (m.files.empty()) {
        o += "  \"files\": []\n";
    } else {
        o += "  \"files\": [\n";
        for (size_t i = 0; i < m.files.size(); ++i) {
            const FeedEntry &e = m.files[i];
            o += "    {\n";
            o += "      \"path\": \"" + jsonEscape(e.path) + "\",\n";
            o += "      \"url\": \"" + jsonEscape(e.url) + "\",\n";
            o += "      \"sha256\": \"" + jsonEscape(e.sha256) + "\",\n";
            o += "      \"mode\": \"" + jsonEscape(e.mode) + "\"\n";
            o += i + 1 == m.files.size() ? "    }\n" : "    },\n";
        }
        o += "  ]\n";
    }
    o += "}\n";
    return o;
}

static inline std::string modeString(mode_t mode) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%04o", (unsigned)(mode & 0777));
    return buf;
}

// Read SABYOS_VERSION and SABYOS_CODENAME from overlay/etc/sabyos-release.
static inline bool readReleaseInfo(const std::string &root, std::string &version, std::string &codename) {
    std::string text;
    if (!readFileBool(root + "/overlay/etc/sabyos-release", text)) return false;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string::npos) end = text.size();
        std::string line = trim(text.substr(pos, end - pos));
        if (startsWith(line, "SABYOS_VERSION=")) {
            version = trim(line.substr(15));
            if (version.size() >= 2 && version.front() == '"' && version.back() == '"')
                version = version.substr(1, version.size() - 2);
        } else if (startsWith(line, "SABYOS_CODENAME=")) {
            codename = trim(line.substr(16));
            if (codename.size() >= 2 && codename.front() == '"' && codename.back() == '"')
                codename = codename.substr(1, codename.size() - 2);
        }
        if (end == text.size()) break;
        pos = end + 1;
    }
    return !version.empty();
}

// ---------------------------------------------------------------------------
// Feed file selection (same rules as the old build-update-feed.py)
// ---------------------------------------------------------------------------
static inline bool feedIncluded(const std::string &rel) {
    static const std::set<std::string> exact = {
        "boot/grub/.keep", "etc/default/grub", "etc/hostname", "etc/hosts",
        "etc/fstab", "etc/swap.conf", "etc/machine-id",
        "etc/polkit-1/rules.d/49-sabyos-live.rules",
        "etc/sudoers.d/90-sabyos-live",
    };
    static const std::vector<std::string> prefixes = {
        "boot/", "etc/systemd/system/apt-daily",
        "etc/systemd/system/multi-user.target.wants/",
    };
    if (exact.count(rel)) return false;
    for (const std::string &p : prefixes)
        if (startsWith(rel, p)) return false;
    size_t pos = 0;
    while (pos <= rel.size()) {
        size_t e = rel.find('/', pos);
        if (e == std::string::npos) e = rel.size();
        if (rel.substr(pos, e - pos) == "__pycache__") return false;
        if (e == rel.size()) break;
        pos = e + 1;
    }
    if (endsWith(rel, ".pyc")) return false;
    return true;
}

// Same walk order as Python os.walk with sorted dirs/files: files first, then
// directories in sorted order (symlinks are skipped).
static inline void walkFeedFiles(const std::string &relBase, const std::string &absBase,
                                 std::vector<std::string> &out) {
    DIR *d = ::opendir(absBase.c_str());
    if (!d) return;
    std::vector<std::string> names;
    struct dirent *e;
    while ((e = ::readdir(d)) != nullptr) {
        std::string n = e->d_name;
        if (n == "." || n == "..") continue;
        names.push_back(n);
    }
    ::closedir(d);
    std::sort(names.begin(), names.end());
    for (const std::string &n : names) {
        std::string full = absBase + "/" + n;
        std::string rel = relBase.empty() ? n : relBase + "/" + n;
        struct stat st;
        if (::lstat(full.c_str(), &st) != 0) continue;
        if (S_ISLNK(st.st_mode)) continue;
        if (S_ISREG(st.st_mode)) {
            if (feedIncluded(rel)) out.push_back(rel);
        }
    }
    for (const std::string &n : names) {
        std::string full = absBase + "/" + n;
        std::string rel = relBase.empty() ? n : relBase + "/" + n;
        struct stat st;
        if (::lstat(full.c_str(), &st) != 0) continue;
        if (S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode)) continue;
        if (n == "__pycache__") continue;
        walkFeedFiles(rel, full, out);
    }
}

static inline std::vector<std::string> collectOverlayFiles(const std::string &root) {
    std::vector<std::string> out;
    walkFeedFiles("", root + "/overlay", out);
    return out;
}

// List every regular file (or symlink) below a directory, relative to it.
static inline void walkAllFiles(const std::string &relBase, const std::string &absBase,
                                std::vector<std::string> &out) {
    DIR *d = ::opendir(absBase.c_str());
    if (!d) return;
    std::vector<std::string> names;
    struct dirent *e;
    while ((e = ::readdir(d)) != nullptr) {
        std::string n = e->d_name;
        if (n == "." || n == "..") continue;
        names.push_back(n);
    }
    ::closedir(d);
    std::sort(names.begin(), names.end());
    for (const std::string &n : names) {
        std::string full = absBase + "/" + n;
        std::string rel = relBase.empty() ? n : relBase + "/" + n;
        struct stat st;
        if (::lstat(full.c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) walkAllFiles(rel, full, out);
        else out.push_back(rel);
    }
}

} // namespace sbt

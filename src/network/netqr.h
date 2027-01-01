// sabyOS Wi-Fi QR code reader (C++ port of sabyos_netqr.py).
// Shared by sabyos-network-setup and sabyos-wifi-qr. No Python.
// Uses dlopen("libzbar.so.0") for QR decoding and ffmpeg for pictures/camera.
#ifndef SABYOS_NETQR_H
#define SABYOS_NETQR_H

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <glob.h>
#include <mutex>
#include <poll.h>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace netqr {

static const int CAM_W = 800;
static const int CAM_H = 600;
static const int CAM_FPS = 12;

struct WifiQr {
    bool ok = false;
    std::string error;
    std::string ssid, password, security, type;
    bool open = false, hidden = false;
};

struct Cam {
    std::string device, name;
};

struct ScanResult {
    bool ok = false, found = false;
    std::string device, image, text, error;
    std::vector<std::string> texts;
    WifiQr wifi;
};

inline std::string envStr(const char *name) {
    const char *v = std::getenv(name);
    return v ? std::string(v) : std::string();
}

inline std::string prefixRoot() {
    std::string p = envStr("SABYOS_ROOT");
    while (!p.empty() && p.back() == '/') p.pop_back();
    return p;
}

inline bool isFile(const std::string &p) {
    struct stat st;
    return !p.empty() && ::stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}
inline bool isDir(const std::string &p) {
    struct stat st;
    return !p.empty() && ::stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}
inline bool isExec(const std::string &p) {
    struct stat st;
    return !p.empty() && ::stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode) && ::access(p.c_str(), X_OK) == 0;
}

inline std::string lower(std::string s) {
    for (char &c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

inline std::string trim(const std::string &s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) ++a;
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}

inline std::string findInPath(const std::string &name) {
    if (name.find('/') != std::string::npos) return isExec(name) ? name : "";
    const char *path = std::getenv("PATH");
    std::string dirs = path ? path : "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin";
    size_t start = 0;
    while (start <= dirs.size()) {
        size_t end = dirs.find(':', start);
        std::string dir = dirs.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (dir.empty()) dir = ".";
        std::string cand = dir + "/" + name;
        if (isExec(cand)) return cand;
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return "";
}

inline std::string findFfmpeg() {
    std::string found = findInPath("ffmpeg");
    if (!found.empty()) return found;
    std::string root = prefixRoot();
    for (const char *p : {"/usr/bin/ffmpeg", "/usr/local/bin/ffmpeg"}) {
        if (isExec(root + p)) return root + p;
        if (isExec(p)) return p;
    }
    return "";
}

// Escape sequence helpers for the WIFI: QR format.
inline WifiQr wifiFail(const std::string &msg) {
    WifiQr w;
    w.error = msg;
    return w;
}

inline WifiQr parseWifiQr(const std::string &text) {
    std::string s = trim(text);
    if (s.empty()) return wifiFail("The QR code is empty.");
    if (s.size() < 5 || lower(s.substr(0, 5)) != "wifi:")
        return wifiFail("This QR code is not a Wi-Fi QR code.");
    std::string body = s.substr(5);
    std::vector<std::string> fields;
    std::string cur;
    for (size_t i = 0; i < body.size(); ++i) {
        char ch = body[i];
        if (ch == '\\' && i + 1 < body.size()) {
            cur.push_back(body[i + 1]);
            ++i;
            continue;
        }
        if (ch == ';') {
            fields.push_back(cur);
            cur.clear();
            continue;
        }
        cur.push_back(ch);
    }
    if (!cur.empty()) fields.push_back(cur);
    std::string dataT, dataS, dataP, dataH;
    bool hasT = false, hasS = false, hasP = false, hasH = false;
    for (const std::string &field : fields) {
        size_t colon = field.find(':');
        if (field.empty() || colon == std::string::npos) continue;
        std::string key = trim(field.substr(0, colon));
        for (char &c : key) c = (char)std::toupper((unsigned char)c);
        std::string value = field.substr(colon + 1);
        if (key == "S" || key == "P") {
            if (value.size() >= 2 && value.front() == '"' && value.back() == '"')
                value = value.substr(1, value.size() - 2);
        }
        if (key == "T" && !hasT) { dataT = value; hasT = true; }
        else if (key == "S" && !hasS) { dataS = value; hasS = true; }
        else if (key == "P" && !hasP) { dataP = value; hasP = true; }
        else if (key == "H" && !hasH) { dataH = value; hasH = true; }
    }
    if (dataS.empty()) return wifiFail("The QR code has no network name (SSID).");
    if (dataS.size() > 32) return wifiFail("The network name in the QR code is longer than 32 bytes.");
    WifiQr out;
    out.ssid = dataS;
    out.password = dataP;
    out.type = trim(dataT);
    std::string low = lower(out.type);
    std::string h = lower(trim(dataH));
    out.hidden = (h == "true" || h == "1" || h == "yes");
    if (low == "nopass" || low == "none") {
        out.security = "";
        out.open = true;
    } else if (out.type.empty()) {
        out.security = out.password.empty() ? "" : "WPA/WPA2";
        out.open = out.password.empty();
    } else {
        if (low.rfind("wpa", 0) == 0 || low == "sae" || low == "wpa2" || low == "wpa3")
            out.security = "WPA/WPA2";
        else if (low == "wep")
            out.security = "WEP";
        else {
            out.security = out.type;
            for (char &c : out.security) c = (char)std::toupper((unsigned char)c);
        }
        out.open = false;
    }
    if (!out.open && out.password.empty()) return wifiFail("The QR code has no Wi-Fi password.");
    out.ok = true;
    return out;
}

// ---------------------------------------------------------------------------
// libzbar0 loader (dlopen, no headers needed)
// ---------------------------------------------------------------------------
struct ZbarApi {
    void *handle = nullptr;
    void *(*image_scanner_create)() = nullptr;
    void (*image_scanner_destroy)(void *) = nullptr;
    int (*image_scanner_set_config)(void *, int, int, int) = nullptr;
    void *(*image_create)() = nullptr;
    void (*image_destroy)(void *) = nullptr;
    void (*image_set_format)(void *, unsigned long) = nullptr;
    void (*image_set_size)(void *, unsigned int, unsigned int) = nullptr;
    void (*image_set_data)(void *, const void *, unsigned long, void *) = nullptr;
    int (*scan_image)(void *, void *) = nullptr;
    const void *(*scanner_get_results)(const void *) = nullptr;
    const void *(*symbol_set_first_symbol)(const void *) = nullptr;
    const void *(*symbol_next)(const void *) = nullptr;
    const char *(*symbol_get_data)(const void *) = nullptr;
    unsigned int (*symbol_get_data_length)(const void *) = nullptr;
    bool loaded = false;
    std::string error;
};

inline ZbarApi &zbar() {
    static ZbarApi api;
    static bool tried = false;
    if (tried) return api;
    tried = true;
    std::vector<std::string> cands;
    std::string env = trim(envStr("SABYOS_ZBAR_LIB"));
    if (!env.empty()) cands.push_back(env);
    cands.push_back("libzbar.so.0");
    cands.push_back("libzbar.so");
    std::string root = prefixRoot();
    for (const char *pat : {"/usr/lib/*-linux-gnu/libzbar.so.0", "/usr/lib/libzbar.so.0",
                            "/lib/*-linux-gnu/libzbar.so.0", "/lib/libzbar.so.0"}) {
        std::vector<std::string> hits;
        glob_t g;
        std::memset(&g, 0, sizeof(g));
        if (::glob((root + pat).c_str(), 0, nullptr, &g) == 0) {
            for (size_t i = 0; i < g.gl_pathc; ++i) hits.push_back(g.gl_pathv[i]);
            ::globfree(&g);
        }
        std::sort(hits.rbegin(), hits.rend());
        for (const std::string &h : hits) cands.push_back(h);
        hits.clear();
        std::memset(&g, 0, sizeof(g));
        if (::glob(pat, 0, nullptr, &g) == 0) {
            for (size_t i = 0; i < g.gl_pathc; ++i) hits.push_back(g.gl_pathv[i]);
            ::globfree(&g);
        }
        std::sort(hits.rbegin(), hits.rend());
        for (const std::string &h : hits) cands.push_back(h);
    }
    std::string lastError = "libzbar0 is not installed.";
    for (const std::string &path : cands) {
        if (path.empty()) continue;
        void *h = ::dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (!h) {
            lastError = std::string("libzbar0 is not installed (") + (::dlerror() ? ::dlerror() : "load failed") + ").";
            continue;
        }
        auto sym = [h](const char *name) { return ::dlsym(h, name); };
        api.image_scanner_create = (void *(*)())sym("zbar_image_scanner_create");
        api.image_scanner_destroy = (void (*)(void *))sym("zbar_image_scanner_destroy");
        api.image_scanner_set_config = (int (*)(void *, int, int, int))sym("zbar_image_scanner_set_config");
        api.image_create = (void *(*)())sym("zbar_image_create");
        api.image_destroy = (void (*)(void *))sym("zbar_image_destroy");
        api.image_set_format = (void (*)(void *, unsigned long))sym("zbar_image_set_format");
        api.image_set_size = (void (*)(void *, unsigned int, unsigned int))sym("zbar_image_set_size");
        api.image_set_data = (void (*)(void *, const void *, unsigned long, void *))sym("zbar_image_set_data");
        api.scan_image = (int (*)(void *, void *))sym("zbar_scan_image");
        api.scanner_get_results = (const void *(*)(const void *))sym("zbar_image_scanner_get_results");
        api.symbol_set_first_symbol = (const void *(*)(const void *))sym("zbar_symbol_set_first_symbol");
        api.symbol_next = (const void *(*)(const void *))sym("zbar_symbol_next");
        api.symbol_get_data = (const char *(*)(const void *))sym("zbar_symbol_get_data");
        api.symbol_get_data_length = (unsigned int (*)(const void *))sym("zbar_symbol_get_data_length");
        if (!api.image_scanner_create || !api.image_scanner_destroy || !api.image_scanner_set_config ||
            !api.image_create || !api.image_destroy || !api.image_set_format || !api.image_set_size ||
            !api.image_set_data || !api.scan_image || !api.scanner_get_results ||
            !api.symbol_set_first_symbol || !api.symbol_next || !api.symbol_get_data ||
            !api.symbol_get_data_length) {
            lastError = "libzbar0 is not usable (missing symbols).";
            ::dlclose(h);
            continue;
        }
        api.handle = h;
        api.loaded = true;
        api.error.clear();
        return api;
    }
    api.error = lastError;
    return api;
}

inline bool zbarAvailable(std::string &error) {
    ZbarApi &z = zbar();
    if (z.loaded) return true;
    error = z.error;
    return false;
}

inline std::vector<std::string> decodeGray(int width, int height, const uint8_t *gray, size_t grayLen) {
    std::vector<std::string> texts;
    ZbarApi &z = zbar();
    if (!z.loaded) return texts;
    if (width <= 0 || height <= 0 || grayLen < (size_t)width * (size_t)height) return texts;
    void *scanner = z.image_scanner_create();
    void *img = z.image_create();
    if (!scanner || !img) {
        if (scanner) z.image_scanner_destroy(scanner);
        if (img) z.image_destroy(img);
        return texts;
    }
    z.image_scanner_set_config(scanner, 0, 0 /* ZBAR_CFG_ENABLE */, 0);
    z.image_scanner_set_config(scanner, 64 /* ZBAR_QRCODE */, 0, 1);
    z.image_set_format(img, 0x30303859UL /* Y800 */);
    z.image_set_size(img, (unsigned)width, (unsigned)height);
    z.image_set_data(img, gray, (unsigned long)((size_t)width * (size_t)height), nullptr);
    int count = z.scan_image(scanner, img);
    if (count > 0) {
        const void *results = z.scanner_get_results(scanner);
        const void *sym = results ? z.symbol_set_first_symbol(results) : nullptr;
        while (sym) {
            const char *ptr = z.symbol_get_data(sym);
            unsigned int len = z.symbol_get_data_length(sym);
            if (ptr && len) texts.push_back(std::string(ptr, len));
            sym = z.symbol_next(sym);
        }
    }
    z.image_destroy(img);
    z.image_scanner_destroy(scanner);
    return texts;
}

// ---------------------------------------------------------------------------
// PNM / picture loading
// ---------------------------------------------------------------------------
inline bool readPnm(const std::string &path, int &width, int &height, std::vector<uint8_t> &gray, std::string &error) {
    FILE *f = std::fopen(path.c_str(), "rb");
    if (!f) { error = "The picture file was not found."; return false; }
    std::vector<uint8_t> data;
    uint8_t buf[65536];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) data.insert(data.end(), buf, buf + n);
    std::fclose(f);
    std::vector<std::string> tokens;
    size_t i = 0, dlen = data.size();
    while (tokens.size() < 4 && i < dlen) {
        char c = (char)data[i];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { ++i; continue; }
        if (c == '#') {
            while (i < dlen && data[i] != '\r' && data[i] != '\n') ++i;
            continue;
        }
        size_t j = i;
        while (j < dlen && data[j] != ' ' && data[j] != '\t' && data[j] != '\r' && data[j] != '\n' && data[j] != '#') ++j;
        tokens.push_back(std::string((const char *)&data[i], j - i));
        i = j;
    }
    if (i < dlen && (data[i] == ' ' || data[i] == '\t' || data[i] == '\r' || data[i] == '\n')) ++i;
    if (tokens.size() < 4 || (tokens[0] != "P5" && tokens[0] != "P6")) {
        error = "Not a PPM/PGM picture.";
        return false;
    }
    try {
        width = std::stoi(tokens[1]);
        height = std::stoi(tokens[2]);
        int maxval = std::stoi(tokens[3]);
        if (width <= 0 || height <= 0 || width > 20000 || height > 20000 || maxval <= 0) {
            error = "Bad PPM/PGM size.";
            return false;
        }
        int channels = tokens[0] == "P5" ? 1 : 3;
        int bpc = maxval < 256 ? 1 : 2;
        size_t need = (size_t)width * (size_t)height * (size_t)channels * (size_t)bpc;
        if (dlen - i < need) {
            error = "The PPM/PGM picture is incomplete.";
            return false;
        }
        const uint8_t *raw = data.data() + i;
        size_t pixels = (size_t)width * (size_t)height;
        gray.assign(pixels, 0);
        if (maxval > 255) {
            std::vector<uint8_t> tmp(pixels * channels);
            for (size_t p = 0; p < pixels * channels; ++p) tmp[p] = raw[p * 2];
            raw = tmp.data();
        }
        if (channels == 1 && maxval == 255) {
            std::memcpy(gray.data(), raw, pixels);
        } else if (channels == 1) {
            double scale = 255.0 / maxval;
            for (size_t p = 0; p < pixels; ++p) {
                int v = (int)(raw[p] * scale);
                gray[p] = (uint8_t)std::min(255, v);
            }
        } else if (maxval == 255) {
            for (size_t p = 0; p < pixels; ++p) {
                unsigned r = raw[p * 3], g = raw[p * 3 + 1], b = raw[p * 3 + 2];
                gray[p] = (uint8_t)((r * 77 + g * 150 + b * 29) >> 8);
            }
        } else {
            double scale = 255.0 / maxval;
            for (size_t p = 0; p < pixels; ++p) {
                double rr = raw[p * 3] * scale, gg = raw[p * 3 + 1] * scale, bb = raw[p * 3 + 2] * scale;
                gray[p] = (uint8_t)std::min(255, (int)(rr * 0.299 + gg * 0.587 + bb * 0.114));
            }
        }
        return true;
    } catch (...) {
        error = "Bad PPM/PGM header.";
        return false;
    }
}

// Run a program with pipes, capture stdout+stderr, with a timeout in seconds.
struct ProcResult {
    int code = -1;
    std::string out;
    bool timedOut = false;
};

inline ProcResult runCapture(const std::vector<std::string> &argv, int timeoutSec) {
    ProcResult res;
    if (argv.empty()) { res.code = -1; return res; }
    int outPipe[2], errPipe[2];
    if (::pipe(outPipe) != 0) return res;
    if (::pipe(errPipe) != 0) { ::close(outPipe[0]); ::close(outPipe[1]); return res; }
    pid_t pid = ::fork();
    if (pid < 0) {
        ::close(outPipe[0]); ::close(outPipe[1]); ::close(errPipe[0]); ::close(errPipe[1]);
        res.code = -1;
        return res;
    }
    if (pid == 0) {
        int devnull = ::open("/dev/null", O_RDONLY);
        if (devnull >= 0) { ::dup2(devnull, 0); ::close(devnull); }
        ::dup2(outPipe[1], 1);
        ::dup2(errPipe[1], 2);
        ::close(outPipe[0]); ::close(outPipe[1]); ::close(errPipe[0]); ::close(errPipe[1]);
        std::vector<char *> args;
        for (const std::string &a : argv) args.push_back(const_cast<char *>(a.c_str()));
        args.push_back(nullptr);
        ::execvp(args[0], args.data());
        std::fprintf(stderr, "%s\n", std::strerror(errno));
        ::_exit(127);
    }
    ::close(outPipe[1]); ::close(errPipe[1]);
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(timeoutSec);
    ::fcntl(outPipe[0], F_SETFL, O_NONBLOCK);
    ::fcntl(errPipe[0], F_SETFL, O_NONBLOCK);
    bool outOpen = true, errOpen = true;
    auto drain = [&](int fd, bool &open) {
        char buf[8192];
        for (;;) {
            ssize_t r = ::read(fd, buf, sizeof(buf));
            if (r > 0) res.out.append(buf, (size_t)r);
            else if (r == 0) { open = false; break; }
            else {
                if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                if (errno == EINTR) continue;
                open = false; break;
            }
        }
    };
    bool exited = false;
    int status = 0;
    while ((outOpen || errOpen) && std::chrono::steady_clock::now() < deadline) {
        struct pollfd fds[2];
        int nf = 0;
        if (outOpen) { fds[nf].fd = outPipe[0]; fds[nf].events = POLLIN; ++nf; }
        if (errOpen) { fds[nf].fd = errPipe[0]; fds[nf].events = POLLIN; ++nf; }
        ::poll(fds, nf, 50);
        if (outOpen) drain(outPipe[0], outOpen);
        if (errOpen) drain(errPipe[0], errOpen);
        pid_t w = ::waitpid(pid, &status, WNOHANG);
        if (w == pid) exited = true;
    }
    if (!exited) {
        pid_t w = ::waitpid(pid, &status, WNOHANG);
        if (w == pid) exited = true;
        else res.timedOut = true;
    }
    if (outOpen) drain(outPipe[0], outOpen);
    if (errOpen) drain(errPipe[0], errOpen);
    ::close(outPipe[0]); ::close(errPipe[0]);
    if (res.timedOut) {
        ::kill(pid, SIGKILL);
        ::waitpid(pid, &status, 0);
        res.code = -1;
        return res;
    }
    if (!exited) { ::waitpid(pid, &status, 0); }
    if (WIFEXITED(status)) res.code = WEXITSTATUS(status);
    else if (WIFSIGNALED(status)) res.code = 128 + WTERMSIG(status);
    return res;
}

inline bool convertToPgm(const std::string &src, const std::string &dst, std::string &error, int timeout = 20) {
    std::string ffmpeg = findFfmpeg();
    if (ffmpeg.empty()) { error = "ffmpeg is not installed."; return false; }
    std::vector<std::string> cmd = {ffmpeg, "-hide_banner", "-loglevel", "error", "-y", "-i", src,
                                    "-vf", "scale=1280:1280:force_original_aspect_ratio=decrease",
                                    "-pix_fmt", "gray", "-frames:v", "1", "-f", "image2",
                                    "-vcodec", "pgm", dst};
    ProcResult r = runCapture(cmd, timeout);
    if (r.timedOut) { error = "ffmpeg took too long to read the picture."; return false; }
    if (r.code == -1 && r.out.empty()) { error = "ffmpeg could not start."; return false; }
    if (r.code != 0 || !isFile(dst)) {
        std::vector<std::string> lines;
        size_t start = 0;
        while (start <= r.out.size()) {
            size_t end = r.out.find('\n', start);
            std::string ln = trim(r.out.substr(start, end == std::string::npos ? std::string::npos : end - start));
            if (!ln.empty()) lines.push_back(ln);
            if (end == std::string::npos) break;
            start = end + 1;
        }
        std::string detail = lines.empty() ? "" : lines.back();
        if (detail.size() > 200) detail = detail.substr(0, 200);
        error = "ffmpeg could not read the picture." + (detail.empty() ? "" : " " + detail);
        return false;
    }
    struct stat st;
    if (::stat(dst.c_str(), &st) != 0 || st.st_size == 0) {
        error = "ffmpeg could not read the picture.";
        return false;
    }
    return true;
}

inline std::string suffixLower(const std::string &path) {
    size_t slash = path.find_last_of('/');
    size_t dot = path.find_last_of('.');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) return "";
    return lower(path.substr(dot));
}

inline bool pictureToGray(const std::string &path, int &w, int &h, std::vector<uint8_t> &gray, std::string &error) {
    if (!isFile(path)) { error = "The picture file was not found."; return false; }
    std::string suffix = suffixLower(path);
    if (suffix == ".ppm" || suffix == ".pgm" || suffix == ".pnm")
        return readPnm(path, w, h, gray, error);
    char tmpl[] = "/tmp/sabyos-qr-XXXXXX";
    int fd = ::mkstemp(tmpl);
    if (fd < 0) { error = "Could not make a temporary file."; return false; }
    ::close(fd);
    std::string tmp = tmpl;
    bool ok = convertToPgm(path, tmp, error);
    if (ok) ok = readPnm(tmp, w, h, gray, error);
    ::unlink(tmp.c_str());
    return ok;
}

inline ScanResult decodeImageFile(const std::string &path) {
    ScanResult out;
    std::string err;
    if (!zbarAvailable(err)) { out.error = err; return out; }
    int w = 0, h = 0;
    std::vector<uint8_t> gray;
    if (!pictureToGray(path, w, h, gray, err)) { out.error = err; return out; }
    out.texts = decodeGray(w, h, gray.data(), gray.size());
    out.ok = true;
    out.found = !out.texts.empty();
    return out;
}

inline ScanResult scanPicture(const std::string &path) {
    ScanResult r = decodeImageFile(path);
    ScanResult out;
    out.ok = r.ok;
    out.found = r.found;
    out.texts = r.texts;
    out.error = r.error;
    out.wifi = parseWifiQr("");
    if (!r.ok) return out;
    for (const std::string &text : r.texts) {
        WifiQr w = parseWifiQr(text);
        if (w.ok) {
            out.text = text;
            out.wifi = w;
            return out;
        }
    }
    if (!r.texts.empty()) {
        out.text = r.texts.front();
        out.wifi = parseWifiQr(out.text);
    }
    return out;
}

inline std::vector<Cam> cameraList() {
    std::vector<Cam> cams;
    glob_t g;
    std::memset(&g, 0, sizeof(g));
    if (::glob("/dev/video*", 0, nullptr, &g) == 0) {
        std::vector<std::string> devs;
        for (size_t i = 0; i < g.gl_pathc; ++i) devs.push_back(g.gl_pathv[i]);
        ::globfree(&g);
        std::sort(devs.begin(), devs.end());
        for (const std::string &dev : devs) {
            std::string base = dev.substr(dev.find_last_of('/') + 1);
            bool digits = base.size() > 5;
            for (size_t i = 5; digits && i < base.size(); ++i)
                if (!std::isdigit((unsigned char)base[i])) digits = false;
            if (!digits) continue;
            std::string name;
            std::string npath = "/sys/class/video4linux/" + base + "/name";
            FILE *f = std::fopen(npath.c_str(), "r");
            if (f) {
                char buf[512];
                if (std::fgets(buf, sizeof(buf), f)) name = trim(buf);
                std::fclose(f);
            }
            std::string low = lower(name);
            if (low.find("metadata") != std::string::npos) continue;
            cams.push_back({dev, name.empty() ? base : name});
        }
    }
    std::stable_sort(cams.begin(), cams.end(), [](const Cam &a, const Cam &b) {
        std::string la = lower(a.name), lb = lower(b.name);
        bool ia = la.find("infrared") != std::string::npos || la.find("ir ") != std::string::npos;
        bool ib = lb.find("infrared") != std::string::npos || lb.find("ir ") != std::string::npos;
        if (ia != ib) return !ia;
        return a.device < b.device;
    });
    return cams;
}

inline std::string cameraErrorText(const std::string &text) {
    std::string low = lower(text);
    if (low.find("busy") != std::string::npos || low.find("in use") != std::string::npos)
        return "The camera is in use by another app.";
    if (low.find("permission") != std::string::npos) return "No permission to use the camera.";
    if (low.find("no such file") != std::string::npos || low.find("not a video capture") != std::string::npos ||
        low.find("no such device") != std::string::npos)
        return "The camera was not found.";
    std::vector<std::string> lines;
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find('\n', start);
        std::string ln = trim(text.substr(start, end == std::string::npos ? std::string::npos : end - start));
        if (!ln.empty()) lines.push_back(ln);
        if (end == std::string::npos) break;
        start = end + 1;
    }
    std::string detail = lines.empty() ? "" : lines.back();
    if (detail.size() > 160) detail = detail.substr(0, 160);
    return "The camera did not start." + (detail.empty() ? "" : " " + detail);
}

// One ffmpeg process that keeps the camera open and sends RGB frames.
class CameraStream {
public:
    explicit CameraStream(const std::string &dev, int w = CAM_W, int h = CAM_H, int fps = CAM_FPS)
        : device_(dev), width(w), height(h), fps(fps), frameBytes_((size_t)w * (size_t)h * 3) {}
    ~CameraStream() { stop(); }

    bool start() {
        stop();
        {
            std::lock_guard<std::mutex> lk(mu_);
            stop_ = false;
            ended_ = false;
            error_.clear();
            stderr_.clear();
            frame_.clear();
            seq_ = 0;
        }
        std::string ffmpeg = findFfmpeg();
        if (ffmpeg.empty()) { setError("ffmpeg is not installed."); return false; }
        if (device_.empty() || ::access(device_.c_str(), F_OK) != 0) { setError("The camera was not found."); return false; }
        outPipe_[0] = outPipe_[1] = -1;
        errPipe_[0] = errPipe_[1] = -1;
        if (::pipe(outPipe_) != 0) { setError("ffmpeg could not start."); return false; }
        if (::pipe(errPipe_) != 0) {
            ::close(outPipe_[0]); ::close(outPipe_[1]);
            setError("ffmpeg could not start.");
            return false;
        }
        std::string vf = "fps=" + std::to_string(fps) + ",scale=" + std::to_string(width) + ":" +
                         std::to_string(height) + ":force_original_aspect_ratio=decrease,pad=" +
                         std::to_string(width) + ":" + std::to_string(height) + ":(ow-iw)/2:(oh-ih)/2:black";
        std::vector<std::string> argv = {ffmpeg, "-hide_banner", "-loglevel", "error", "-nostdin",
                                         "-f", "v4l2", "-i", device_, "-vf", vf,
                                         "-pix_fmt", "rgb24", "-f", "rawvideo", "-"};
        pid_ = ::fork();
        if (pid_ < 0) {
            ::close(outPipe_[0]); ::close(outPipe_[1]); ::close(errPipe_[0]); ::close(errPipe_[1]);
            setError("ffmpeg could not start.");
            return false;
        }
        if (pid_ == 0) {
            int devnull = ::open("/dev/null", O_RDONLY);
            if (devnull >= 0) { ::dup2(devnull, 0); ::close(devnull); }
            ::dup2(outPipe_[1], 1);
            ::dup2(errPipe_[1], 2);
            ::close(outPipe_[0]); ::close(outPipe_[1]); ::close(errPipe_[0]); ::close(errPipe_[1]);
            std::vector<char *> args;
            for (const std::string &a : argv) args.push_back(const_cast<char *>(a.c_str()));
            args.push_back(nullptr);
            ::execvp(args[0], args.data());
            ::_exit(127);
        }
        ::close(outPipe_[1]); outPipe_[1] = -1;
        ::close(errPipe_[1]); errPipe_[1] = -1;
        errThread_ = std::thread([this] { errLoop(); });
        readThread_ = std::thread([this] { readLoop(); });
        return true;
    }

    // Returns newest frame after lastSeq or lastSeq with null frame on timeout.
    std::pair<int, std::vector<uint8_t>> waitFrame(int lastSeq, double timeoutSec) {
        std::unique_lock<std::mutex> lk(mu_);
        auto end = std::chrono::steady_clock::now() + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
            std::chrono::duration<double>(timeoutSec < 0 ? 0 : timeoutSec));
        while (seq_ <= lastSeq && !ended_ && !stop_) {
            auto left = end - std::chrono::steady_clock::now();
            if (left <= std::chrono::steady_clock::duration::zero()) break;
            cv_.wait_for(lk, std::min(left, std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::milliseconds(250))));
        }
        if (seq_ > lastSeq) return {seq_, frame_};
        return {lastSeq, {}};
    }
    bool ended() const { std::lock_guard<std::mutex> lk(mu_); return ended_; }
    std::string error() const { std::lock_guard<std::mutex> lk(mu_); return error_; }
    int width = CAM_W;
    int height = CAM_H;
    int fps = CAM_FPS;

    void stop() {
        {
            std::lock_guard<std::mutex> lk(mu_);
            stop_ = true;
        }
        if (pid_ > 0) {
            if (::waitpid(pid_, nullptr, WNOHANG) == 0) {
                ::kill(pid_, SIGTERM);
                for (int i = 0; i < 20; ++i) {
                    if (::waitpid(pid_, nullptr, WNOHANG) == pid_) { pid_ = -1; break; }
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
                }
                if (pid_ > 0) { ::kill(pid_, SIGKILL); ::waitpid(pid_, nullptr, 0); pid_ = -1; }
            } else {
                pid_ = -1;
            }
        }
        if (readThread_.joinable()) readThread_.join();
        if (errThread_.joinable()) errThread_.join();
        if (outPipe_[0] >= 0) { ::close(outPipe_[0]); outPipe_[0] = -1; }
        if (errPipe_[0] >= 0) { ::close(errPipe_[0]); errPipe_[0] = -1; }
        {
            std::lock_guard<std::mutex> lk(mu_);
            ended_ = true;
        }
        cv_.notify_all();
    }

private:
    void setError(const std::string &msg) {
        std::lock_guard<std::mutex> lk(mu_);
        error_ = msg;
        ended_ = true;
        cv_.notify_all();
    }
    void errLoop() {
        char buf[4096];
        for (;;) {
            ssize_t r = ::read(errPipe_[0], buf, sizeof(buf));
            if (r > 0) {
                std::lock_guard<std::mutex> lk(mu_);
                stderr_.append(buf, (size_t)r);
                if (stderr_.size() > 2000) stderr_ = stderr_.substr(stderr_.size() - 2000);
            } else if (r < 0 && errno == EINTR) {
                continue;
            } else {
                break;
            }
        }
    }
    void readLoop() {
        std::vector<uint8_t> carry;
        std::vector<uint8_t> chunk(65536);
        for (;;) {
            {
                std::lock_guard<std::mutex> lk(mu_);
                if (stop_) break;
            }
            ssize_t r = ::read(outPipe_[0], chunk.data(), chunk.size());
            if (r > 0) {
                carry.insert(carry.end(), chunk.begin(), chunk.begin() + r);
                while (carry.size() >= frameBytes_) {
                    std::vector<uint8_t> frame(carry.begin(), carry.begin() + frameBytes_);
                    carry.erase(carry.begin(), carry.begin() + frameBytes_);
                    std::lock_guard<std::mutex> lk(mu_);
                    frame_ = std::move(frame);
                    ++seq_;
                    cv_.notify_all();
                }
            } else if (r < 0 && errno == EINTR) {
                continue;
            } else {
                break;
            }
        }
        int status = 0;
        if (pid_ > 0) {
            for (int i = 0; i < 20; ++i) {
                if (::waitpid(pid_, &status, WNOHANG) != 0) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
        }
        if (errThread_.joinable()) errThread_.join();
        std::lock_guard<std::mutex> lk(mu_);
        ended_ = true;
        if (!stop_ && error_.empty()) {
            std::string text = trim(stderr_);
            error_ = text.empty() ? "The camera stopped sending pictures." : cameraErrorText(text);
        }
        cv_.notify_all();
    }

    std::string device_;
    size_t frameBytes_;
    pid_t pid_ = -1;
    int outPipe_[2] = {-1, -1};
    int errPipe_[2] = {-1, -1};
    std::thread readThread_, errThread_;
    mutable std::mutex mu_;
    std::condition_variable cv_;
    std::vector<uint8_t> frame_;
    int seq_ = 0;
    bool ended_ = false;
    bool stop_ = false;
    std::string error_, stderr_;
};

inline ScanResult scanCameraFrame(const std::string &device, double timeoutSec = 10.0) {
    ScanResult empty;
    empty.wifi = parseWifiQr("");
    std::string err;
    if (!zbarAvailable(err)) { empty.error = err; return empty; }
    if (findFfmpeg().empty()) { empty.error = "ffmpeg is not installed."; return empty; }
    std::vector<std::string> devices;
    if (!device.empty()) devices.push_back(device);
    else for (const Cam &c : cameraList()) devices.push_back(c.device);
    if (devices.empty()) { empty.error = "No camera was found."; return empty; }
    auto deadline = std::chrono::steady_clock::now() +
                    std::chrono::milliseconds((long long)(std::max(1.0, timeoutSec) * 1000));
    std::string lastError;
    for (const std::string &dev : devices) {
        if (std::chrono::steady_clock::now() >= deadline) break;
        CameraStream stream(dev);
        if (!stream.start()) {
            lastError = stream.error();
            if (lastError.empty()) lastError = "The camera did not start.";
            continue;
        }
        ScanResult found;
        bool haveFound = false;
        bool produced = false;
        int seq = 0, frames = 0;
        while (std::chrono::steady_clock::now() < deadline) {
            auto now = std::chrono::steady_clock::now();
            double left = std::chrono::duration<double>(deadline - now).count();
            left = std::max(0.05, std::min(1.0, left));
            auto wf = stream.waitFrame(seq, left);
            seq = wf.first;
            if (wf.second.empty()) {
                if (stream.ended()) {
                    if (!produced) {
                        lastError = stream.error();
                        if (lastError.empty()) lastError = "The camera did not send a picture.";
                    }
                    break;
                }
                continue;
            }
            produced = true;
            ++frames;
            const std::vector<uint8_t> &frame = wf.second;
            std::vector<uint8_t> gray((size_t)CAM_W * CAM_H);
            for (size_t i = 0; i < gray.size() && i * 3 + 1 < frame.size(); ++i) gray[i] = frame[i * 3 + 1];
            std::vector<std::string> texts = decodeGray(CAM_W, CAM_H, gray.data(), gray.size());
            if (!texts.empty()) {
                ScanResult r;
                r.ok = true;
                r.found = true;
                r.device = dev;
                r.text = texts.front();
                r.texts = texts;
                r.wifi = parseWifiQr(r.text);
                for (const std::string &t : texts) {
                    WifiQr w = parseWifiQr(t);
                    if (w.ok) { r.text = t; r.wifi = w; break; }
                }
                found = r;
                haveFound = true;
                if (found.wifi.ok || frames >= 8) return found;
            }
        }
        stream.stop();
        if (haveFound) return found;
        if (produced) {
            ScanResult r;
            r.ok = true;
            r.found = false;
            r.device = dev;
            r.wifi = parseWifiQr("");
            return r;
        }
        if (std::chrono::steady_clock::now() >= deadline) break;
    }
    empty.error = lastError.empty() ? "The camera did not send a picture." : lastError;
    empty.device = device;
    return empty;
}

} // namespace netqr

#endif

// sabyOS Video Downloader native helper for Firefox (C++ version, no Python).
//
// Firefox starts this program for the sabyOS Video Downloader extension.
// It reads one JSON message (URL of the video page), starts a worker in the
// background and answers at once. The worker runs yt-dlp, saves the file in
// ~/Videos (or ~/Downloads if Videos is absent) and shows a notification when
// the download ends: "Download finished: <file>" or "Download failed: <why>".
//
// Test hooks: SABYOS_VIDEO_YTDLP, SABYOS_VIDEO_UPDATER, SABYOS_VIDEO_LOG.
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;

static const char *TITLE = "sabyOS Video Downloader";
static const char *FORMAT_STR =
    "bv*[ext=mp4][vcodec^=avc1][height<=1080]+ba[ext=m4a]/"
    "bv*[vcodec^=vp9][height<=1080]+ba[ext=webm]/"
    "b[ext=mp4][height<=1080]/"
    "bv*[height<=1080]+ba/b[height<=1080]/b";

static std::string envOr(const char *name, const std::string &def) {
    const char *v = std::getenv(name);
    return (v && *v) ? std::string(v) : def;
}

static std::string homeDir() {
    return envOr("HOME", "~");
}

static std::string ytdlpPath() { return envOr("SABYOS_VIDEO_YTDLP", "/usr/local/bin/yt-dlp"); }
static std::string updaterPath() {
    return envOr("SABYOS_VIDEO_UPDATER", "/usr/local/bin/sabyos-ytdlp-update");
}
static std::string logPath() {
    return envOr("SABYOS_VIDEO_LOG", homeDir() + "/.cache/sabyos-video-downloader.log");
}

static std::string trim(const std::string &s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) ++a;
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}

static std::string jsonEscape(const std::string &s) {
    std::string out;
    static const char hex[] = "0123456789abcdef";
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
                    out += "\\u00";
                    out += hex[(c >> 4) & 0xf];
                    out += hex[c & 0xf];
                } else {
                    out.push_back((char)c);
                }
        }
    }
    return out;
}

static std::string basenameOf(const std::string &p) {
    size_t pos = p.find_last_of('/');
    return pos == std::string::npos ? p : p.substr(pos + 1);
}

// ---------------------------------------------------------------------------
// Tiny JSON reader for the one native message {"url": "..."}
// ---------------------------------------------------------------------------
static void skipWs(const std::string &s, size_t &i) {
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' ||
                            s[i] == '\r'))
        ++i;
}

static bool parseJsonString(const std::string &s, size_t &i, std::string &out) {
    if (i >= s.size() || s[i] != '"') return false;
    ++i;
    out.clear();
    while (i < s.size()) {
        char c = s[i++];
        if (c == '"') return true;
        if (c == '\\') {
            if (i >= s.size()) return false;
            char e = s[i++];
            switch (e) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    if (i + 4 > s.size()) return false;
                    unsigned cp = 0;
                    for (int k = 0; k < 4; ++k) {
                        char h = s[i++];
                        cp <<= 4;
                        if (h >= '0' && h <= '9') cp |= (unsigned)(h - '0');
                        else if (h >= 'a' && h <= 'f') cp |= (unsigned)(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F') cp |= (unsigned)(h - 'A' + 10);
                        else return false;
                    }
                    if (cp < 0x80) {
                        out.push_back((char)cp);
                    } else if (cp < 0x800) {
                        out.push_back((char)(0xC0 | (cp >> 6)));
                        out.push_back((char)(0x80 | (cp & 0x3F)));
                    } else {
                        out.push_back((char)(0xE0 | (cp >> 12)));
                        out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
                        out.push_back((char)(0x80 | (cp & 0x3F)));
                    }
                    break;
                }
                default: out.push_back(e); break;
            }
        } else {
            out.push_back(c);
        }
    }
    return false;
}

static std::string messageUrl(const std::string &data) {
    size_t i = 0;
    skipWs(data, i);
    if (i >= data.size() || data[i] != '{') return "";
    ++i;
    while (i < data.size()) {
        skipWs(data, i);
        if (i < data.size() && data[i] == '}') break;
        std::string key;
        if (!parseJsonString(data, i, key)) return "";
        skipWs(data, i);
        if (i >= data.size() || data[i] != ':') return "";
        ++i;
        skipWs(data, i);
        std::string val;
        if (i < data.size() && data[i] == '"') {
            if (!parseJsonString(data, i, val)) return "";
        } else {
            // Skip a non-string value.
            size_t start = i;
            while (i < data.size() && data[i] != ',' && data[i] != '}') ++i;
            val = data.substr(start, i - start);
        }
        if (key == "url") return val;
        skipWs(data, i);
        if (i < data.size() && data[i] == ',') ++i;
    }
    return "";
}

static bool readExact(int fd, void *buf, size_t len) {
    size_t got = 0;
    char *p = (char *)buf;
    while (got < len) {
        ssize_t n = ::read(fd, p + got, len - got);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) return false;
        got += (size_t)n;
    }
    return true;
}

static bool writeExact(int fd, const void *buf, size_t len) {
    size_t sent = 0;
    const char *p = (const char *)buf;
    while (sent < len) {
        ssize_t n = ::write(fd, p + sent, len - sent);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        sent += (size_t)n;
    }
    return true;
}

static std::string readMessage() {
    uint32_t len = 0;
    if (!readExact(STDIN_FILENO, &len, 4)) return "";
    if (len > 1024u * 1024u) return "";
    std::string data(len, '\0');
    if (len > 0 && !readExact(STDIN_FILENO, &data[0], len)) return "";
    return data;
}

static void sendMessage(bool ok, const std::string &message) {
    std::string json = std::string("{\"ok\": ") + (ok ? "true" : "false") +
                       ", \"message\": \"" + jsonEscape(message) + "\"}";
    uint32_t len = (uint32_t)json.size();
    writeExact(STDOUT_FILENO, &len, 4);
    writeExact(STDOUT_FILENO, json.data(), len);
}

// ---------------------------------------------------------------------------
// Process helpers
// ---------------------------------------------------------------------------
static std::string findInPath(const std::string &name) {
    if (name.find('/') != std::string::npos) {
        return access(name.c_str(), X_OK) == 0 ? name : "";
    }
    const char *penv = std::getenv("PATH");
    std::string path = penv ? penv : "/usr/local/bin:/usr/bin:/bin";
    size_t start = 0;
    while (start <= path.size()) {
        size_t end = path.find(':', start);
        if (end == std::string::npos) end = path.size();
        std::string folder = path.substr(start, end - start);
        if (!folder.empty()) {
            std::string cand = folder + "/" + name;
            struct stat st;
            if (::stat(cand.c_str(), &st) == 0 && S_ISREG(st.st_mode) &&
                access(cand.c_str(), X_OK) == 0)
                return cand;
        }
        if (end == path.size()) break;
        start = end + 1;
    }
    return "";
}

static int redirectDevNull(int fd, int target, int flags) {
    int devnull = ::open("/dev/null", flags);
    if (devnull < 0) return -1;
    int rc = ::dup2(devnull, target);
    if (devnull != target) ::close(devnull);
    if (rc < 0) return -1;
    (void)fd;
    return 0;
}

static void notify(const std::string &title, const std::string &message) {
    std::vector<std::vector<std::string>> candidates;
    candidates.push_back({"notify-send", "-a", TITLE, "--icon=video-x-generic",
                          title, message});
    candidates.push_back({"kdialog", "--passivepopup", message, "6",
                          "--title", title});
    candidates.push_back({"zenity", "--notification",
                          "--text=" + title + ": " + message});
    for (const auto &cmd : candidates) {
        std::string exe = findInPath(cmd[0]);
        if (exe.empty()) continue;
        pid_t pid = fork();
        if (pid < 0) continue;
        if (pid == 0) {
            setsid();
            redirectDevNull(-1, STDIN_FILENO, O_RDONLY);
            redirectDevNull(-1, STDOUT_FILENO, O_WRONLY);
            redirectDevNull(-1, STDERR_FILENO, O_WRONLY);
            std::vector<char *> argv;
            argv.push_back(const_cast<char *>(exe.c_str()));
            for (size_t i = 1; i < cmd.size(); ++i)
                argv.push_back(const_cast<char *>(cmd[i].c_str()));
            argv.push_back(nullptr);
            execv(exe.c_str(), argv.data());
            _exit(127);
        }
        return;
    }
}

static std::string localDataDir() {
    const char *d = std::getenv("SABYOS_YTDLP_DATA");
    if (d && *d) return d;
    const char *xdg = std::getenv("XDG_DATA_HOME");
    std::string base = (xdg && *xdg) ? xdg : homeDir() + "/.local/share";
    return base + "/sabyos/yt-dlp";
}

static bool localYtdlpReady() {
    std::string data = localDataDir();
    return access((data + "/yt-dlp").c_str(), R_OK) == 0 &&
           access((data + "/qjs").c_str(), X_OK) == 0;
}

static void runUpdater(bool wait) {
    std::string updater = updaterPath();
    if (access(updater.c_str(), X_OK) != 0) return;
    pid_t pid = fork();
    if (pid < 0) return;
    if (pid == 0) {
        if (!wait) setsid();
        redirectDevNull(-1, STDIN_FILENO, O_RDONLY);
        redirectDevNull(-1, STDOUT_FILENO, O_WRONLY);
        redirectDevNull(-1, STDERR_FILENO, O_WRONLY);
        execl(updater.c_str(), updater.c_str(), "--quiet", (char *)nullptr);
        _exit(127);
    }
    if (wait) {
        auto start = std::chrono::steady_clock::now();
        while (true) {
            int status = 0;
            pid_t r = waitpid(pid, &status, WNOHANG);
            if (r == pid || r < 0) break;
            auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
                               std::chrono::steady_clock::now() - start)
                               .count();
            if (elapsed >= 45) {
                kill(pid, SIGKILL);
                waitpid(pid, &status, 0);
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    }
}

static bool firefoxHasCookies() {
    std::string home = homeDir();
    const std::vector<std::string> roots = {
        home + "/.mozilla/firefox",
        home + "/.var/app/org.mozilla.firefox/.mozilla/firefox",
        home + "/snap/firefox/common/.mozilla/firefox"};
    for (const auto &root : roots) {
        std::error_code ec;
        if (!fs::is_directory(root, ec)) continue;
        for (auto it = fs::directory_iterator(root, ec);
             !ec && it != fs::directory_iterator(); it.increment(ec)) {
            std::error_code ec2;
            if (fs::is_regular_file(it->path() / "cookies.sqlite", ec2))
                return true;
        }
    }
    return false;
}

struct YtdlpArgs {
    std::vector<std::string> args;
};

static YtdlpArgs buildCmd(const std::string &url, const std::string &outdir,
                          bool cookies) {
    YtdlpArgs out;
    out.args = {ytdlpPath(), "--no-playlist", "--no-progress", "--no-mtime",
                "-f", FORMAT_STR, "-P", outdir,
                "-o", "%(title).150s [%(id)s].%(ext)s"};
    if (cookies) {
        out.args.push_back("--cookies-from-browser");
        out.args.push_back("firefox");
    }
    out.args.push_back("--");
    out.args.push_back(url);
    return out;
}

static std::string outputPath(const std::string &text) {
    std::string path;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t nl = text.find('\n', pos);
        std::string line = text.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string merger = "[Merger] Merging formats into \"";
        const std::string dest = "[download] Destination: ";
        const std::string already = "[download] ";
        const std::string already_suffix = " has already been downloaded";
        size_t mpos = line.find(merger);
        size_t dpos = line.find(dest);
        size_t apos = line.rfind(already);
        // Prefer the match that starts earliest in the line, like the
        // original single regex alternation.
        size_t best = std::string::npos;
        int kind = 0;
        if (mpos != std::string::npos) { best = mpos; kind = 1; }
        if (dpos != std::string::npos && (best == std::string::npos || dpos < best)) {
            best = dpos; kind = 2;
        }
        if (apos != std::string::npos) {
            size_t after = apos + already.size();
            if (line.find(already_suffix, after) != std::string::npos &&
                (best == std::string::npos || apos < best)) {
                best = apos; kind = 3;
            }
        }
        if (kind == 1) {
            size_t s = mpos + merger.size();
            size_t e = line.find_last_of('"');
            if (e != std::string::npos && e >= s)
                path = trim(line.substr(s, e - s));
        } else if (kind == 2) {
            path = trim(line.substr(dpos + dest.size()));
        } else if (kind == 3) {
            size_t s = apos + already.size();
            size_t e = line.rfind(already_suffix);
            if (e != std::string::npos && e >= s)
                path = trim(line.substr(s, e - s));
        }
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    return path;
}

static std::string collapseSpaces(const std::string &s) {
    std::string out;
    bool inSpace = false;
    for (char c : s) {
        if (std::isspace((unsigned char)c)) {
            if (!inSpace) out.push_back(' ');
            inSpace = true;
        } else {
            out.push_back(c);
            inSpace = false;
        }
    }
    return trim(out);
}

static std::string errorSummary(const std::string &text) {
    std::string last;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t nl = text.find('\n', pos);
        std::string line = text.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
        std::string t = trim(line);
        if (t.find("ERROR:") != std::string::npos) last = t;
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    if (last.empty()) return "yt-dlp stopped with an error.";
    size_t e = last.find("ERROR:");
    std::string msg = trim(last.substr(e + 6));
    // Drop the long help links: re.sub(r"See\s+https?://\S+.*$", "", msg)
    size_t see = msg.find("See");
    while (see != std::string::npos) {
        size_t j = see + 3;
        bool ws = false;
        while (j < msg.size() && std::isspace((unsigned char)msg[j])) {
            ws = true;
            ++j;
        }
        if (ws && (msg.compare(j, 7, "http://") == 0 ||
                   msg.compare(j, 8, "https://") == 0)) {
            msg = msg.substr(0, see);
            break;
        }
        see = msg.find("See", see + 1);
    }
    msg = collapseSpaces(msg);
    if (msg.size() > 150) {
        msg = msg.substr(0, 147);
        while (!msg.empty() && std::isspace((unsigned char)msg.back())) msg.pop_back();
        msg += "...";
    }
    return msg.empty() ? "yt-dlp stopped with an error." : msg;
}

static void appendLog(const std::string &line) {
    std::ofstream out(logPath(), std::ios::binary | std::ios::app);
    if (out) {
        out << line;
        out.flush();
    }
}

// Run yt-dlp with stdout/stderr into LOG. Returns the exit code (or 1).
static int runYtdlp(const YtdlpArgs &cmd, const std::string &logFile) {
    std::string exe = cmd.args[0];
    if (findInPath(exe).empty() && exe.find('/') == std::string::npos) {
        appendLog("ERROR: [Errno 2] No such file or directory: '" + exe + "'\n");
        return 1;
    }
    pid_t pid = fork();
    if (pid < 0) {
        appendLog("ERROR: fork failed\n");
        return 1;
    }
    if (pid == 0) {
        setsid();
        redirectDevNull(-1, STDIN_FILENO, O_RDONLY);
        int fd = ::open(logFile.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (fd < 0) _exit(127);
        ::dup2(fd, STDOUT_FILENO);
        ::dup2(fd, STDERR_FILENO);
        if (fd > 2) ::close(fd);
        std::vector<char *> argv;
        for (const auto &a : cmd.args) argv.push_back(const_cast<char *>(a.c_str()));
        argv.push_back(nullptr);
        if (exe.find('/') != std::string::npos)
            execv(exe.c_str(), argv.data());
        else
            execvp(exe.c_str(), argv.data());
        _exit(127);
    }
    auto start = std::chrono::steady_clock::now();
    while (true) {
        int status = 0;
        pid_t r = waitpid(pid, &status, WNOHANG);
        if (r == pid) {
            if (WIFEXITED(status)) return WEXITSTATUS(status);
            if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
            return 1;
        }
        if (r < 0) return 1;
        auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
                           std::chrono::steady_clock::now() - start)
                           .count();
        if (elapsed >= 6 * 3600) {
            kill(pid, SIGKILL);
            waitpid(pid, &status, 0);
            appendLog("ERROR: yt-dlp timed out after 21600 seconds\n");
            return 1;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
}

static std::string readLogFrom(const std::string &path, long long start) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return "";
    in.seekg(0, std::ios::end);
    long long size = (long long)in.tellg();
    if (size < start) start = 0;
    in.seekg(start, std::ios::beg);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

static long long fileSize(const std::string &path) {
    struct stat st;
    if (::stat(path.c_str(), &st) != 0) return 0;
    return (long long)st.st_size;
}

static std::string timestampNow() {
    time_t t = time(nullptr);
    struct tm tmv;
    localtime_r(&t, &tmv);
    char buf[32];
    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tmv);
    return buf;
}

static int worker(const std::string &outdir, const std::string &url) {
    std::string log = logPath();
    std::error_code ec;
    fs::create_directories(fs::path(log).parent_path(), ec);
    std::vector<bool> attempts = {false};
    if (firefoxHasCookies()) attempts.push_back(true);
    long long start = fs::is_regular_file(log, ec) ? fileSize(log) : 0;
    std::string text;
    int number = 0;
    for (bool cookies : attempts) {
        ++number;
        std::string note = cookies ? ", Firefox cookies" : "";
        {
            std::ofstream out(log, std::ios::binary | std::ios::app);
            if (out) {
                out << "\n[" << timestampNow() << "] " << url << " (attempt "
                    << number << note << ")\n";
                out.flush();
            }
        }
        YtdlpArgs cmd = buildCmd(url, outdir, cookies);
        int rc = runYtdlp(cmd, log);
        text = readLogFrom(log, start);
        if (rc == 0) {
            std::string path = outputPath(text);
            if (!path.empty()) {
                notify(TITLE, "Download finished: " + basenameOf(path));
            } else {
                notify(TITLE, "Download finished in " + outdir);
            }
            return 0;
        }
    }
    notify(TITLE, "Download failed: " + errorSummary(text));
    return 1;
}

static std::string selfExe() {
    char buf[4096];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n > 0) {
        buf[n] = '\0';
        return buf;
    }
    return "";
}

int main(int argc, char **argv) {
    if (argc >= 4 && std::string(argv[1]) == "--worker") {
        return worker(argv[2], argv[3]);
    }
    std::string data = readMessage();
    std::string url = trim(messageUrl(data));
    bool valid = (url.rfind("http://", 0) == 0 || url.rfind("https://", 0) == 0) &&
                 url.size() <= 4096;
    if (!valid) {
        sendMessage(false,
                    "No video address found. Open the video page and try again.");
        return 0;
    }
    std::string home = homeDir();
    std::string outdir = home + "/Videos";
    std::error_code ec;
    if (!fs::is_directory(outdir, ec)) outdir = home + "/Downloads";
    fs::create_directories(outdir, ec);
    runUpdater(!localYtdlpReady());
    std::string exe = selfExe();
    if (exe.empty()) exe = argv[0] ? argv[0] : "";
    pid_t pid = fork();
    if (pid < 0) {
        sendMessage(false, std::string("Could not start yt-dlp: ") + strerror(errno));
        return 1;
    }
    if (pid == 0) {
        setsid();
        redirectDevNull(-1, STDIN_FILENO, O_RDONLY);
        redirectDevNull(-1, STDOUT_FILENO, O_WRONLY);
        redirectDevNull(-1, STDERR_FILENO, O_WRONLY);
        char *args[] = {const_cast<char *>(exe.c_str()),
                        const_cast<char *>("--worker"),
                        const_cast<char *>(outdir.c_str()),
                        const_cast<char *>(url.c_str()), nullptr};
        execv(exe.c_str(), args);
        _exit(127);
    }
    sendMessage(true, "Download started in " + outdir);
    return 0;
}

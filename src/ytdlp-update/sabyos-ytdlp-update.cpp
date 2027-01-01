// sabyOS yt-dlp updater (C++ / QtCore version, no Python in this program).
//
// Keeps a user-local copy of the official yt-dlp release file and the
// QuickJS-ng JavaScript runtime in ~/.local/share/sabyos/yt-dlp.
//
// Both files come from GitHub releases. The SHA-256 value of the asset from
// the GitHub release API is checked before a file is installed. A new file
// must also start correctly (yt-dlp --version, qjs --help) or it is not
// installed. The update check runs at most once per day.
//
// Run: sabyos-ytdlp-update [--force] [--quiet]
// Exit code 0: a working local yt-dlp file is present.
#include <QByteArray>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QString>
#include <QStringList>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <stdexcept>
#include <string>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

static const long long CHECK_SECONDS = 24 * 3600;
static const long long MAX_BYTES = 80LL * 1024 * 1024;
static const char *UA = "sabyos-ytdlp-update/1.0";
static bool g_quiet = false;

static std::string envOr(const char *name, const std::string &def) {
    const char *v = std::getenv(name);
    return (v && *v) ? std::string(v) : def;
}

static std::string homeDir() {
    const char *h = std::getenv("HOME");
    if (h && *h) return h;
    return "~";
}

static std::string dataDir() {
    const char *d = std::getenv("SABYOS_YTDLP_DATA");
    if (d && *d) return d;
    const char *xdg = std::getenv("XDG_DATA_HOME");
    std::string base = (xdg && *xdg) ? xdg : homeDir() + "/.local/share";
    return base + "/sabyos/yt-dlp";
}

static std::string apiBase() {
    std::string api = envOr("SABYOS_YTDLP_API", "https://api.github.com");
    while (!api.empty() && api.back() == '/') api.pop_back();
    return api;
}

static std::string runLog(const std::string &text) {
    if (!g_quiet) {
        std::cout << text << std::endl;
    }
    return text;
}

static bool isExec(const std::string &path) {
    struct stat st;
    return ::stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode) &&
           access(path.c_str(), X_OK) == 0;
}

static bool fileExists(const std::string &path) {
    struct stat st;
    return ::stat(path.c_str(), &st) == 0;
}

static std::string trim(const std::string &s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) ++a;
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}

static std::string lower(std::string s) {
    for (char &c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

static std::string jsonEscape(const std::string &s) {
    std::string out;
    static const char hex[] = "0123456789abcdef";
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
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

// ---------------------------------------------------------------------------
// Process helper
// ---------------------------------------------------------------------------
struct ProcResult {
    int rc = 127;
    std::string out;
    bool tooLarge = false;
    bool timedOut = false;
    bool execFailed = false;
};

static ProcResult runProcess(const std::vector<std::string> &args,
                             size_t maxBytes, int timeoutSec) {
    ProcResult res;
    int pfd[2];
    if (pipe(pfd) != 0) {
        res.execFailed = true;
        return res;
    }
    pid_t pid = fork();
    if (pid < 0) {
        close(pfd[0]);
        close(pfd[1]);
        res.execFailed = true;
        return res;
    }
    if (pid == 0) {
        close(pfd[0]);
        unsetenv("LD_LIBRARY_PATH");
        unsetenv("LD_PRELOAD");
        dup2(pfd[1], STDOUT_FILENO);
        dup2(pfd[1], STDERR_FILENO);
        close(pfd[1]);
        int devnull = open("/dev/null", O_RDONLY);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            if (devnull > 2) close(devnull);
        }
        std::vector<char *> argv;
        for (const auto &a : args) argv.push_back(const_cast<char *>(a.c_str()));
        argv.push_back(nullptr);
        if (args[0].find('/') != std::string::npos)
            execv(args[0].c_str(), argv.data());
        else
            execvp(args[0].c_str(), argv.data());
        _exit(127);
    }
    close(pfd[1]);
    auto start = std::chrono::steady_clock::now();
    bool killed = false;
    int status = 0;
    while (true) {
        char buf[65536];
        ssize_t n = read(pfd[0], buf, sizeof(buf));
        if (n > 0) {
            if (maxBytes > 0 && res.out.size() + (size_t)n > maxBytes) {
                res.out.append(buf, maxBytes - std::min(maxBytes, res.out.size()));
                res.tooLarge = true;
                kill(pid, SIGKILL);
                killed = true;
                break;
            }
            res.out.append(buf, (size_t)n);
            continue;
        }
        if (n == 0) break;
        if (errno == EINTR) continue;
        break;
    }
    close(pfd[0]);
    while (true) {
        pid_t r = waitpid(pid, &status, killed ? 0 : WNOHANG);
        if (r == pid) break;
        if (r < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (timeoutSec > 0) {
            auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
                               std::chrono::steady_clock::now() - start)
                               .count();
            if (elapsed >= timeoutSec) {
                kill(pid, SIGKILL);
                res.timedOut = true;
                waitpid(pid, &status, 0);
                break;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    if (res.timedOut) {
        res.rc = 124;
    } else if (WIFEXITED(status)) {
        res.rc = WEXITSTATUS(status);
        if (res.rc == 127 && res.out.empty()) res.execFailed = true;
    } else if (WIFSIGNALED(status)) {
        res.rc = 128 + WTERMSIG(status);
    }
    return res;
}

static std::string httpGet(const std::string &url, size_t maxBytes,
                           int timeoutSec) {
    std::string api = apiBase();
    ProcResult r = runProcess({"curl", "-sS", "-fL", "--max-time",
                               std::to_string(timeoutSec), "--max-filesize",
                               std::to_string(maxBytes), "-A", UA, url},
                              maxBytes + 1, timeoutSec + 15);
    if (r.execFailed) throw std::runtime_error("curl is missing");
    if (r.tooLarge) throw std::runtime_error("answer is too large");
    if (r.timedOut) throw std::runtime_error("request timed out");
    if (r.rc != 0)
        throw std::runtime_error("HTTP request failed (curl exit " +
                                 std::to_string(r.rc) + ")");
    (void)api;
    return r.out;
}

static std::string httpGetGithub(const std::string &url, size_t maxBytes,
                                 int timeoutSec) {
    ProcResult r = runProcess({"curl", "-sS", "-fL", "--max-time",
                               std::to_string(timeoutSec), "--max-filesize",
                               std::to_string(maxBytes), "-A", UA, "-H",
                               "Accept: application/vnd.github+json", url},
                              maxBytes + 1, timeoutSec + 15);
    if (r.execFailed) throw std::runtime_error("curl is missing");
    if (r.tooLarge) throw std::runtime_error("answer is too large");
    if (r.timedOut) throw std::runtime_error("request timed out");
    if (r.rc != 0)
        throw std::runtime_error("HTTP request failed (curl exit " +
                                 std::to_string(r.rc) + ")");
    return r.out;
}

// ---------------------------------------------------------------------------
// State file
// ---------------------------------------------------------------------------
static QJsonObject loadState(const std::string &path) {
    QFile f(QString::fromStdString(path));
    if (!f.open(QIODevice::ReadOnly)) return QJsonObject();
    QJsonParseError err{};
    QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return QJsonObject();
    return doc.object();
}

static void saveState(const std::string &path, const QJsonObject &state) {
    std::string text = "{\n";
    const QStringList order = {"ytdlp_version", "ytdlp_sha256", "ytdlp_installed",
                               "qjs_version", "qjs_sha256", "qjs_installed",
                               "checked"};
    bool first = true;
    for (const QString &key : order) {
        if (!state.contains(key)) continue;
        if (!first) text += ",\n";
        first = false;
        const QJsonValue v = state.value(key);
        text += "  \"" + key.toStdString() + "\": ";
        if (v.isString()) {
            text += "\"" + jsonEscape(v.toString().toStdString()) + "\"";
        } else if (v.isDouble()) {
            long long num = (long long)v.toDouble();
            text += std::to_string(num);
        } else {
            text += "null";
        }
    }
    if (!first) text += "\n";
    text += "}\n";
    std::string tmp = path + ".tmp";
    QFile f(QString::fromStdString(tmp));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
    f.write(text.data(), (qint64)text.size());
    f.close();
    chmod(tmp.c_str(), 0644);
    rename(tmp.c_str(), path.c_str());
}

// ---------------------------------------------------------------------------
// SHA-256 and downloads
// ---------------------------------------------------------------------------
static std::string sha256File(const std::string &path) {
    QFile f(QString::fromStdString(path));
    if (!f.open(QIODevice::ReadOnly)) return "";
    QCryptographicHash hash(QCryptographicHash::Sha256);
    char buf[65536];
    while (true) {
        qint64 n = f.read(buf, sizeof(buf));
        if (n <= 0) break;
        hash.addData(buf, (int)n);
    }
    return hash.result().toHex().toStdString();
}

static std::string download(const std::string &url, const std::string &dest) {
    ProcResult r = runProcess({"curl", "-sS", "-fL", "--max-time", "180",
                               "--max-filesize", std::to_string(MAX_BYTES),
                               "-A", UA, "-o", dest, url},
                              1024, 195);
    if (r.execFailed) throw std::runtime_error("curl is missing");
    if (r.timedOut) throw std::runtime_error("download timed out");
    if (r.rc != 0)
        throw std::runtime_error("download failed (curl exit " +
                                 std::to_string(r.rc) + ")");
    struct stat st;
    if (::stat(dest.c_str(), &st) != 0)
        throw std::runtime_error("download failed");
    if (st.st_size > MAX_BYTES) throw std::runtime_error("download is too large");
    return sha256File(dest);
}

struct ReleaseInfo {
    std::string tag;
    std::string url;
    std::string sha256;
};

static bool validSha(const std::string &s) {
    if (s.size() != 64) return false;
    for (char c : s)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    return true;
}

static ReleaseInfo releaseInfo(const std::string &repo,
                               const std::string &assetName) {
    const std::string api = apiBase();
    const std::string url = api + "/repos/" + repo + "/releases/latest";
    std::string body = httpGetGithub(url, 1024 * 1024, 20);
    QJsonParseError err{};
    QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(body), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        throw std::runtime_error("API answer is not JSON");
    const QJsonObject obj = doc.object();
    const QString tag = obj.value("tag_name").toString();
    const QJsonArray assets = obj.value("assets").toArray();
    QJsonObject asset;
    bool found = false;
    for (const QJsonValue &v : assets) {
        QJsonObject a = v.toObject();
        if (a.value("name").toString().toStdString() == assetName) {
            asset = a;
            found = true;
            break;
        }
    }
    if (tag.isEmpty() || !found)
        throw std::runtime_error("asset " + assetName +
                                 " not found in the latest release");
    std::string dl = asset.value("browser_download_url").toString().toStdString();
    if (!(dl.rfind("https://", 0) == 0 ||
          (dl.rfind("http://", 0) == 0 && api.rfind("http://", 0) == 0)))
        throw std::runtime_error("bad download address");
    std::string sha;
    std::string digest = asset.value("digest").toString().toStdString();
    if (digest.rfind("sha256:", 0) == 0) {
        sha = lower(trim(digest.substr(7)));
    }
    if (sha.size() != 64) {
        for (const char *sumsName : {"SHA2-256SUMS", "SHA256SUMS"}) {
            QJsonObject sums;
            bool sumsFound = false;
            for (const QJsonValue &v : assets) {
                QJsonObject a = v.toObject();
                if (a.value("name").toString().toStdString() == sumsName) {
                    sums = a;
                    sumsFound = true;
                    break;
                }
            }
            if (!sumsFound) continue;
            std::string sumsUrl =
                sums.value("browser_download_url").toString().toStdString();
            ProcResult req = runProcess({"curl", "-sS", "-fL", "--max-time", "20",
                                         "--max-filesize", "262144", "-A", UA,
                                         sumsUrl},
                                        256 * 1024, 35);
            if (req.rc != 0 || req.execFailed) continue;
            std::string text = req.out;
            size_t pos = 0;
            while (pos <= text.size()) {
                size_t nl = text.find('\n', pos);
                std::string line = text.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                std::vector<std::string> parts;
                size_t s = 0;
                while (s < line.size()) {
                    while (s < line.size() && std::isspace((unsigned char)line[s])) ++s;
                    size_t e = s;
                    while (e < line.size() && !std::isspace((unsigned char)line[e])) ++e;
                    if (e > s) parts.push_back(line.substr(s, e - s));
                    s = e;
                }
                if (parts.size() >= 2) {
                    std::string p1 = parts[1];
                    while (!p1.empty() && p1[0] == '*') p1.erase(p1.begin());
                    if (p1 == assetName) {
                        sha = lower(trim(parts[0]));
                        break;
                    }
                }
                if (nl == std::string::npos) break;
                pos = nl + 1;
            }
            if (sha.size() == 64) break;
        }
    }
    if (!validSha(sha))
        throw std::runtime_error("no SHA-256 value for " + assetName);
    ReleaseInfo info;
    info.tag = tag.toStdString();
    info.url = dl;
    info.sha256 = sha;
    return info;
}

static std::string pythonForProbe() {
    const char *forced = std::getenv("SABYOS_PYTHON");
    if (forced && *forced) return forced;
    const char *penv = std::getenv("PATH");
    std::string path = penv ? penv : "/usr/local/bin:/usr/bin:/bin";
    size_t start = 0;
    while (start <= path.size()) {
        size_t end = path.find(':', start);
        if (end == std::string::npos) end = path.size();
        std::string folder = path.substr(start, end - start);
        if (!folder.empty()) {
            std::string cand = folder + "/python3";
            if (isExec(cand)) return cand;
        }
        if (end == path.size()) break;
        start = end + 1;
    }
    return "/usr/bin/python3";
}

static void probe(const std::string &path, const std::string &kind,
                  const std::string &tag) {
    std::vector<std::string> cmd;
    std::string want;
    if (kind == "ytdlp") {
        // yt-dlp itself is a Python program; run it with the system Python 3.
        cmd = {pythonForProbe(), path, "--version"};
        want = tag;
    } else {
        cmd = {path, "--help"};
        want = "";
    }
    ProcResult r = runProcess(cmd, 1024 * 1024, 30);
    if (r.execFailed || (kind == "qjs" && !isExec(path))) {
        throw std::runtime_error("new file does not start");
    }
    if (r.timedOut) throw std::runtime_error("new file does not start: timed out");
    if (r.rc != 0)
        throw std::runtime_error("new file exits with code " +
                                 std::to_string(r.rc));
    std::string out = trim(r.out);
    std::string first = out;
    size_t nl = out.find('\n');
    if (nl != std::string::npos) first = out.substr(0, nl);
    if (!first.empty() && first.back() == '\r') first.pop_back();
    first = trim(first);
    if (!want.empty() && first != want)
        throw std::runtime_error("new file reports version '" + first +
                                 "', not '" + want + "'");
}

static bool installOne(QJsonObject &state, const std::string &key,
                       const std::string &repo, const std::string &assetName,
                       const std::string &target, const std::string &kind,
                       const std::string &dataDir) {
    const std::string label = (key == "ytdlp") ? "yt-dlp" : key;
    ReleaseInfo info;
    try {
        info = releaseInfo(repo, assetName);
    } catch (const std::exception &exc) {
        runLog(label + ": update check failed: " + exc.what());
        return isExec(target);
    }
    const std::string old = state.value((key + "_version").c_str()).toString().toStdString();
    if (old == info.tag && isExec(target)) {
        runLog(label + ": " + info.tag + " (current)");
        return true;
    }
    std::string tmpl = target + ".XXXXXX";
    std::vector<char> buf(tmpl.begin(), tmpl.end());
    buf.push_back('\0');
    int fd = mkstemp(buf.data());
    if (fd < 0) {
        runLog(label + ": update failed: cannot create temporary file");
        return isExec(target);
    }
    close(fd);
    std::string tmp = buf.data();
    bool success = false;
    try {
        std::string got = download(info.url, tmp);
        if (got != info.sha256)
            throw std::runtime_error("SHA-256 mismatch");
        chmod(tmp.c_str(), 0755);
        probe(tmp, kind, info.tag);
        if (rename(tmp.c_str(), target.c_str()) != 0)
            throw std::runtime_error("could not install the file");
        success = true;
    } catch (const std::exception &exc) {
        runLog(label + ": update failed: " + exc.what());
        unlink(tmp.c_str());
        return isExec(target);
    }
    state.insert(QString::fromStdString(key + "_version"),
                 QString::fromStdString(info.tag));
    state.insert(QString::fromStdString(key + "_sha256"),
                 QString::fromStdString(info.sha256));
    state.insert(QString::fromStdString(key + "_installed"),
                 (double)time(nullptr));
    runLog(label + ": " + info.tag + " (" +
           (old.empty() ? "installed" : "updated from " + old) + ")");
    return success;
}

static void printHelp() {
    std::cout
        << "usage: sabyos-ytdlp-update [-h] [--force] [--quiet]\n"
        << "\n"
        << "Update the sabyOS yt-dlp files.\n"
        << "\n"
        << "options:\n"
        << "  -h, --help   show this help message and exit\n"
        << "  --force      check now, not after 24 hours\n"
        << "  --quiet      print only errors\n";
}

int main(int argc, char **argv) {
    bool force = false;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--force") force = true;
        else if (a == "--quiet") g_quiet = true;
        else if (a == "-h" || a == "--help") {
            printHelp();
            return 0;
        } else {
            std::cerr << "usage: sabyos-ytdlp-update [-h] [--force] [--quiet]\n"
                      << "sabyos-ytdlp-update: error: unrecognized arguments: " << a
                      << "\n";
            return 2;
        }
    }
    const std::string data = dataDir();
    QDir().mkpath(QString::fromStdString(data));
    chmod(data.c_str(), 0755);
    const std::string ytdlp = data + "/yt-dlp";
    const std::string qjs = data + "/qjs";
    const std::string statePath = data + "/state.json";
    const std::string lockPath = data + "/update.lock";
    int lockFd = open(lockPath.c_str(), O_WRONLY | O_CREAT, 0644);
    if (lockFd < 0) {
        std::cerr << "Cannot open the update lock: " << lockPath << "\n";
        return 1;
    }
    flock(lockFd, LOCK_EX);
    QJsonObject state = loadState(statePath);
    long long now = (long long)time(nullptr);
    bool localOk = isExec(ytdlp) && isExec(qjs);
    long long checked = 0;
    if (state.contains("checked")) {
        const QJsonValue v = state.value("checked");
        if (v.isDouble()) checked = (long long)v.toDouble();
        else if (v.isString()) checked = atoll(v.toString().toStdString().c_str());
    }
    if (!force && localOk && now - checked < CHECK_SECONDS) {
        flock(lockFd, LOCK_UN);
        close(lockFd);
        return 0;
    }
    bool ok = true;
    if (!installOne(state, "ytdlp", "yt-dlp/yt-dlp", "yt-dlp", ytdlp, "ytdlp", data))
        ok = false;
    struct utsname un{};
    if (uname(&un) == 0) {
        std::string m = un.machine;
        std::string qjsAsset;
        if (m == "x86_64" || m == "amd64") qjsAsset = "qjs-linux-x86_64";
        else if (m == "aarch64" || m == "arm64") qjsAsset = "qjs-linux-aarch64";
        else if (m == "armv7l") qjsAsset = "qjs-linux-armv7";
        if (!qjsAsset.empty()) {
            if (!installOne(state, "qjs", "quickjs-ng/quickjs", qjsAsset, qjs,
                            "qjs", data))
                ok = false;
        }
    }
    state.insert("checked", (double)now);
    saveState(statePath, state);
    flock(lockFd, LOCK_UN);
    close(lockFd);
    return (ok && isExec(ytdlp)) ? 0 : 1;
}

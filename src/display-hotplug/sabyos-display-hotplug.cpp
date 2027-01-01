// sabyOS display hotplug helper for LXDE - Hotfix 66 (C++ only, no Python).
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <map>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

static const double POLL_SECONDS = 2.0;
static const double RETRY_SECONDS = 10.0;
static int g_lock_fd = -1;

static const char *DOC =
    "sabyOS display hotplug helper for LXDE (Hotfix 38).\n"
    "\n"
    "Some laptops detect an HDMI or DisplayPort monitor but do not turn the\n"
    "output on by themselves in LXDE. The monitor stays black although xrandr\n"
    "shows it as \"connected\". This helper runs at LXDE login, watches the\n"
    "outputs and runs xrandr to enable a newly connected monitor with its best\n"
    "mode, to the right of the built-in screen (or as the only screen when the\n"
    "lid is closed).\n"
    "\n"
    "Usage:\n"
    "  sabyos-display-hotplug          run in the background (autostart)\n"
    "  sabyos-display-hotplug --once   check and enable a connected monitor now\n"
    "  sabyos-display-hotplug help\n"
    "Environment: SABYOS_XRANDR (xrandr command), SABYOS_DISPLAY_HOTPLUG_LOG,\n"
    "SABYOS_DISPLAY_HOTPLUG_POLL (seconds), SABYOS_DISPLAY_HOTPLUG_FORCE=1.";

struct Output {
    std::string name;
    bool connected = false;
    std::string state;
    bool primary = false;
    bool active = false;
    int width = 0;
    int height = 0;
    int x = 0;
    int y = 0;
    std::vector<std::string> modes;
    std::string preferred;
    std::string current_mode;
    std::string current_rate;
};

struct RunResult {
    int rc = -1;
    std::string out;
};

static std::string rtrim(const std::string &s)
{
    size_t n = s.size();
    while (n > 0 && std::isspace((unsigned char)s[n - 1])) --n;
    return s.substr(0, n);
}

static std::string trim(const std::string &s)
{
    size_t a = s.find_first_not_of(" \t\r\n\f\v");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n\f\v");
    return s.substr(a, b - a + 1);
}

static std::vector<std::string> splitWs(const std::string &s)
{
    std::vector<std::string> out;
    std::istringstream ss(s);
    std::string tok;
    while (ss >> tok) out.push_back(tok);
    return out;
}

static std::vector<std::string> splitLines(const std::string &text)
{
    std::vector<std::string> out;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t nl = text.find('\n', pos);
        std::string line = text.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        out.push_back(line);
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    if (!text.empty() && text.back() == '\n') out.pop_back();
    return out;
}

static std::string envOr(const char *name, const std::string &fallback)
{
    const char *v = std::getenv(name);
    return (v && *v) ? std::string(v) : fallback;
}

static bool isExternal(const std::string &name)
{
    static const std::regex re("^(eDP|LVDS|DSI)", std::regex::icase);
    if (std::regex_search(name, re)) return false;
    std::string low = name;
    for (char &c : low) c = (char)std::tolower((unsigned char)c);
    if (low.rfind("writeback", 0) == 0) return false;
    return true;
}

static std::vector<Output> parseXrandr(const std::string &text)
{
    std::vector<Output> outputs;
    bool haveCurrent = false;
    Output current;
    static const std::regex outRe(
        "^(\\S+)\\s+(connected|disconnected|unknown connection)"
        "(?:\\s+(primary))?(?:\\s+(\\d+)x(\\d+)\\+(-?\\d+)\\+(-?\\d+))?"
        "(?:\\s+\\(.*)?$");
    static const std::regex modeRe("^\\d+x\\d+");
    for (const std::string &raw : splitLines(text)) {
        const std::string line = rtrim(raw);
        std::smatch m;
        if (!line.empty() && !std::isspace((unsigned char)line[0]) &&
            std::regex_match(line, m, outRe)) {
            Output o;
            o.name = m[1].str();
            o.state = m[2].str();
            o.connected = (o.state == "connected");
            o.primary = m[3].matched;
            if (m[4].matched) {
                o.active = true;
                o.width = std::atoi(m[4].str().c_str());
                o.height = std::atoi(m[5].str().c_str());
                o.x = std::atoi(m[6].str().c_str());
                o.y = std::atoi(m[7].str().c_str());
            }
            outputs.push_back(o);
            current = o;
            haveCurrent = true;
            continue;
        }
        if (haveCurrent && !line.empty() &&
            (line[0] == ' ' || line[0] == '\t')) {
            std::vector<std::string> parts = splitWs(line);
            if (parts.empty()) continue;
            const std::string mode = parts[0];
            if (!std::regex_search(mode, modeRe)) continue;
            std::vector<std::string> &curMods = outputs.back().modes;
            if (std::find(curMods.begin(), curMods.end(), mode) == curMods.end())
                curMods.push_back(mode);
            const std::string rest = line.substr(std::min(line.size(), mode.size()));
            if (rest.find('*') != std::string::npos) {
                outputs.back().current_mode = mode;
                for (const std::string &tok : splitWs(rest)) {
                    if (tok.find('*') != std::string::npos) {
                        size_t a = tok.find_first_not_of("*+");
                        size_t b = tok.find_last_not_of("*+");
                        outputs.back().current_rate =
                            a == std::string::npos ? "" : tok.substr(a, b - a + 1);
                        break;
                    }
                }
            }
            if (rest.find('+') != std::string::npos && outputs.back().preferred.empty())
                outputs.back().preferred = mode;
        } else if (trim(line).empty()) {
            haveCurrent = false;
        }
    }
    return outputs;
}

static bool fileExecutable(const std::string &p)
{
    struct stat st;
    return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode) && access(p.c_str(), X_OK) == 0;
}

static std::string which(const std::string &name)
{
    if (name.find('/') != std::string::npos) return fileExecutable(name) ? name : "";
    const char *path = std::getenv("PATH");
    std::string paths = path ? path : "/usr/local/bin:/usr/bin:/bin";
    size_t pos = 0;
    while (pos <= paths.size()) {
        size_t colon = paths.find(':', pos);
        std::string dir = paths.substr(pos, colon == std::string::npos ? std::string::npos : colon - pos);
        if (dir.empty()) dir = ".";
        std::string cand = dir + "/" + name;
        if (fileExecutable(cand)) return cand;
        if (colon == std::string::npos) break;
        pos = colon + 1;
    }
    return "";
}

static std::string xrandrCmd()
{
    const char *v = std::getenv("SABYOS_XRANDR");
    if (v && *v) return std::string(v);
    std::string found = which("xrandr");
    return found.empty() ? "/usr/bin/xrandr" : found;
}

static RunResult runCmd(const std::vector<std::string> &args, double timeoutSec)
{
    RunResult res;
    int pipefd[2];
    if (pipe(pipefd) != 0) { res.out = std::strerror(errno); return res; }
    pid_t pid = fork();
    if (pid < 0) { res.out = std::strerror(errno); close(pipefd[0]); close(pipefd[1]); return res; }
    if (pid == 0) {
        close(pipefd[0]);
        dup2(pipefd[1], STDOUT_FILENO);
        dup2(pipefd[1], STDERR_FILENO);
        close(pipefd[1]);
        std::vector<char *> argv;
        for (const std::string &a : args) argv.push_back(const_cast<char *>(a.c_str()));
        argv.push_back(nullptr);
        execvp(argv[0], argv.data());
        std::fprintf(stderr, "%s", std::strerror(errno));
        _exit(127);
    }
    close(pipefd[1]);
    fcntl(pipefd[0], F_SETFL, O_NONBLOCK);
    std::string out;
    int status = 0;
    auto start = std::chrono::steady_clock::now();
    bool done = false;
    while (!done) {
        char buf[4096];
        ssize_t n;
        while ((n = read(pipefd[0], buf, sizeof(buf))) > 0) out.append(buf, (size_t)n);
        pid_t r = waitpid(pid, &status, WNOHANG);
        if (r == pid) {
            while ((n = read(pipefd[0], buf, sizeof(buf))) > 0) out.append(buf, (size_t)n);
            done = true;
            break;
        }
        double elapsed = std::chrono::duration<double>(
            std::chrono::steady_clock::now() - start).count();
        if (elapsed >= timeoutSec) {
            kill(pid, SIGKILL);
            waitpid(pid, &status, 0);
            close(pipefd[0]);
            res.rc = -1;
            res.out = "timed out";
            return res;
        }
        usleep(20000);
    }
    close(pipefd[0]);
    res.out = out;
    if (WIFEXITED(status)) res.rc = WEXITSTATUS(status);
    else if (WIFSIGNALED(status)) res.rc = -WTERMSIG(status);
    else res.rc = -1;
    return res;
}

static RunResult runXrandr(const std::vector<std::string> &args)
{
    std::vector<std::string> cmd;
    cmd.push_back(xrandrCmd());
    for (const std::string &a : args) cmd.push_back(a);
    return runCmd(cmd, 8.0);
}

static bool query(std::vector<Output> &outputs)
{
    RunResult r = runXrandr({"--query"});
    if (r.rc != 0) return false;
    outputs = parseXrandr(r.out);
    return true;
}

static void logLine(const std::string &text)
{
    std::string path = envOr("SABYOS_DISPLAY_HOTPLUG_LOG", "");
    if (path.empty()) {
        std::string base = envOr("XDG_CACHE_HOME", "");
        if (base.empty()) {
            const char *home = std::getenv("HOME");
            base = std::string(home ? home : "") + "/.cache";
        }
        path = base + "/sabyos/display-hotplug.log";
    }
    size_t slash = path.rfind('/');
    std::string dir = slash == std::string::npos ? "" : path.substr(0, slash);
    if (!dir.empty()) {
        std::string cur;
        for (size_t i = 0; i < dir.size(); ++i) {
            if (dir[i] == '/' && i > 0) { cur = dir.substr(0, i); mkdir(cur.c_str(), 0755); }
        }
        mkdir(dir.c_str(), 0755);
    }
    char stamp[64];
    time_t now = time(nullptr);
    struct tm tmv;
    localtime_r(&now, &tmv);
    std::strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", &tmv);
    std::string line = std::string(stamp) + " " + text + "\n";
    struct stat st;
    if (stat(path.c_str(), &st) == 0 && st.st_size > 65536) {
        std::ofstream fh(path, std::ios::binary | std::ios::trunc);
        if (fh) fh << line;
        return;
    }
    std::ofstream fh(path, std::ios::binary | std::ios::app);
    if (fh) fh << line;
}

static std::string lastLine(const std::string &txt)
{
    std::string s = trim(txt);
    if (s.empty()) return "xrandr failed";
    std::vector<std::string> lines = splitLines(s);
    if (lines.empty()) return "xrandr failed";
    return lines.back();
}

static std::vector<std::string> applyOutputs(const std::vector<Output> &outputs,
                                             const std::set<std::string> *only)
{
    std::vector<std::string> actions;
    if (outputs.empty()) return actions;
    int anchor = -1;
    for (size_t i = 0; i < outputs.size(); ++i) {
        const Output &o = outputs[i];
        if (o.connected && o.active && !isExternal(o.name)) { anchor = (int)i; break; }
    }
    if (anchor < 0) {
        for (size_t i = 0; i < outputs.size(); ++i) {
            const Output &o = outputs[i];
            if (o.connected && o.active) { anchor = (int)i; break; }
        }
    }
    static const std::vector<std::pair<std::string, std::string>> fallbackModes = {
        {"1920x1080_60.00", "173.00 1920 2048 2248 2576 1080 1083 1088 1120 -hsync +vsync"},
        {"1280x720_60.00", "74.50 1280 1344 1472 1664 720 723 728 748 -hsync +vsync"},
        {"1024x768_60.00", "63.50 1024 1072 1176 1328 768 771 775 798 -hsync +vsync"},
    };
    for (const Output &out : outputs) {
        const std::string &name = out.name;
        if (only && only->find(name) == only->end()) continue;
        if (!out.connected || !isExternal(name) || out.active) continue;
        std::vector<std::string> base = {"--output", name};
        std::vector<std::string> pos;
        if (anchor >= 0 && outputs[anchor].name != name)
            pos = {"--right-of", outputs[anchor].name};
        else if (anchor < 0)
            pos = {"--primary"};
        bool ok = false;
        std::string detail;
        {
            std::vector<std::string> args = base;
            args.push_back("--auto");
            args.insert(args.end(), pos.begin(), pos.end());
            RunResult r = runXrandr(args);
            if (r.rc == 0) {
                std::string where;
                if (anchor >= 0 && outputs[anchor].name != name)
                    where = " right of " + outputs[anchor].name;
                actions.push_back("enabled " + name + " with its best mode" + where);
                ok = true;
            } else {
                detail = lastLine(r.out);
                std::string mode = !out.preferred.empty()
                    ? out.preferred : (out.modes.empty() ? "" : out.modes[0]);
                if (!mode.empty()) {
                    args = base;
                    args.push_back("--mode");
                    args.push_back(mode);
                    args.insert(args.end(), pos.begin(), pos.end());
                    RunResult r2 = runXrandr(args);
                    if (r2.rc == 0) {
                        actions.push_back("enabled " + name + " at " + mode);
                        ok = true;
                    } else {
                        detail = lastLine(r2.out);
                    }
                }
            }
        }
        if (!ok) {
            for (const auto &fb : fallbackModes) {
                if (!out.modes.empty() &&
                    std::find(out.modes.begin(), out.modes.end(), fb.first) == out.modes.end())
                    continue;
                {
                    std::vector<std::string> args = {"--newmode", fb.first};
                    std::vector<std::string> toks = splitWs(fb.second);
                    args.insert(args.end(), toks.begin(), toks.end());
                    runXrandr(args);
                }
                runXrandr({"--addmode", name, fb.first});
                std::vector<std::string> args = base;
                args.push_back("--mode");
                args.push_back(fb.first);
                args.insert(args.end(), pos.begin(), pos.end());
                RunResult r = runXrandr(args);
                if (r.rc == 0) {
                    actions.push_back("enabled " + name + " at fallback mode " + fb.first);
                    ok = true;
                    break;
                }
                detail = lastLine(r.out);
            }
        }
        if (!ok)
            actions.push_back("could not enable " + name + ": " +
                              (detail.empty() ? "xrandr failed" : detail));
    }
    return actions;
}

static bool acquireLock()
{
    std::string base = envOr("XDG_RUNTIME_DIR", "");
    if (base.empty()) base = "/tmp";
    std::string path = base + "/sabyos-display-hotplug-" + std::to_string(getuid()) + ".lock";
    int fd = open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd < 0) return false;
    if (flock(fd, LOCK_EX | LOCK_NB) != 0) { close(fd); return false; }
    g_lock_fd = fd;
    return true;
}

static void sleepSeconds(double seconds)
{
    if (seconds < 0) seconds = 0;
    struct timespec ts;
    ts.tv_sec = (time_t)seconds;
    ts.tv_nsec = (long)((seconds - (double)ts.tv_sec) * 1e9);
    nanosleep(&ts, nullptr);
}

static int cmdOnce()
{
    std::vector<Output> outputs;
    bool got = false;
    for (int attempt = 0; attempt < 6; ++attempt) {
        if (query(outputs)) { got = true; break; }
        sleepSeconds(0.5);
    }
    if (!got) {
        std::cout << "xrandr could not read the displays.\n";
        return 1;
    }
    std::vector<std::string> actions = applyOutputs(outputs, nullptr);
    if (actions.empty()) {
        std::cout << "No external monitor needs to be turned on.\n";
    } else {
        for (size_t i = 0; i < actions.size(); ++i) {
            std::cout << actions[i] << "\n";
            logLine(actions[i]);
        }
    }
    return 0;
}

static double parseDouble(const std::string &s, double fallback)
{
    try {
        size_t idx = 0;
        double v = std::stod(s, &idx);
        if (idx == 0 || std::isnan(v)) return fallback;
        return v;
    } catch (...) {
        return fallback;
    }
}

static int cmdDaemon()
{
    const char *wayland = std::getenv("WAYLAND_DISPLAY");
    if (wayland && *wayland) return 0;
    const char *session = std::getenv("XDG_SESSION_TYPE");
    if (session && std::string(session) == "wayland") return 0;
    const char *display = std::getenv("DISPLAY");
    if (!display || !*display) return 0;
    std::string desktop = envOr("XDG_CURRENT_DESKTOP", "");
    for (char &c : desktop) c = (char)std::toupper((unsigned char)c);
    bool forced = envOr("SABYOS_DISPLAY_HOTPLUG_FORCE", "") == "1";
    if ((desktop.find("KDE") != std::string::npos ||
         desktop.find("GNOME") != std::string::npos ||
         desktop.find("XFCE") != std::string::npos) && !forced)
        return 0;
    if (!acquireLock()) return 0;
    std::vector<Output> outputs;
    bool got = false;
    for (int attempt = 0; attempt < 40; ++attempt) {
        if (query(outputs)) { got = true; break; }
        sleepSeconds(0.5);
    }
    if (!got) {
        logLine("xrandr is not ready; display hotplug stopped.");
        return 0;
    }
    double poll = parseDouble(envOr("SABYOS_DISPLAY_HOTPLUG_POLL", "2.0"), POLL_SECONDS);
    if (poll < 0.2) poll = 0.2;
    std::string lastSig;
    bool haveSig = false;
    std::map<std::string, double> lastAttempt;
    for (;;) {
        if (!query(outputs)) {
            sleepSeconds(std::max(poll, 1.0));
            continue;
        }
        std::string sig;
        for (size_t i = 0; i < outputs.size(); ++i) {
            const Output &o = outputs[i];
            if (i) sig += ";";
            sig += o.name + "|" + (o.connected ? "1" : "0") + "|" + (o.active ? "1" : "0") +
                   "|" + std::to_string(o.width) + "|" + std::to_string(o.height);
        }
        double now = std::chrono::duration<double>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        std::vector<size_t> pending;
        for (size_t i = 0; i < outputs.size(); ++i) {
            const Output &o = outputs[i];
            if (o.connected && isExternal(o.name) && !o.active) pending.push_back(i);
        }
        if (!haveSig || sig != lastSig) {
            haveSig = true;
            lastSig = sig;
            std::vector<std::string> actions = applyOutputs(outputs, nullptr);
            for (const std::string &a : actions) logLine(a);
            for (size_t idx : pending) lastAttempt[outputs[idx].name] = now;
        } else if (!pending.empty()) {
            std::set<std::string> retrySet;
            for (size_t idx : pending) {
                const std::string &name = outputs[idx].name;
                auto it = lastAttempt.find(name);
                double prev = it == lastAttempt.end() ? 0.0 : it->second;
                if (now - prev >= RETRY_SECONDS) retrySet.insert(name);
            }
            if (!retrySet.empty()) {
                std::vector<std::string> actions = applyOutputs(outputs, &retrySet);
                for (const std::string &a : actions) logLine(a);
                for (const std::string &name : retrySet) lastAttempt[name] = now;
            }
        }
        sleepSeconds(poll);
    }
    return 0;
}

int main(int argc, char **argv)
{
    (void)g_lock_fd;
    if (argc >= 2 && std::string(argv[1]) == "--once") return cmdOnce();
    if (argc >= 2 && (std::string(argv[1]) == "help" || std::string(argv[1]) == "-h" ||
                      std::string(argv[1]) == "--help")) {
        std::cout << DOC << "\n";
        return 0;
    }
    if (argc >= 2) {
        std::cout << DOC << "\n";
        return 2;
    }
    return cmdDaemon();
}

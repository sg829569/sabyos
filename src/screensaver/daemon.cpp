// sabyOS Screensaver daemon - C++ (no Python, no Qt while idle).
//
// Reads the X11 idle time with libXss through dlopen (light memory use).
// When the selected idle time passes, starts
// /usr/local/bin/sabyos-screensaver --saver-only <saver>. While a desktop
// lock screen is active (kscreenlocker, slock, xsecurelock, i3lock,
// swaylock, light-locker) it does not start the saver and closes a running
// saver (Hotfix 65), so the password box keeps keyboard focus.
#include <algorithm>
#include <cctype>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <fstream>
#include <string>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <vector>

static const char *DEFAULT_SCREENSAVER_APP = "/usr/local/bin/sabyos-screensaver";
static const char *LOCK_PROCESSES[] = {"kscreenlocker", "slock", "xsecurelock",
                                       "i3lock", "swaylock", "light-locker"};
static const char *SAVERS[] = {"bubbles", "mystify", "matrix", "blank", "off"};

static volatile sig_atomic_t gStop = 0;

static void onSignal(int) { gStop = 1; }

static std::string homeDir() {
    const char *h = std::getenv("HOME");
    if (h && *h) return h;
    return "/root";
}

static std::string configFile() {
    const char *env = std::getenv("SABYOS_SCREENSAVER_CONFIG");
    if (env && *env) return env;
    return homeDir() + "/.config/sabyos-screensaver.conf";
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

static bool isSaver(const std::string &s) {
    for (const char *k : SAVERS)
        if (s == k) return true;
    return false;
}

struct Config {
    std::string saver = "bubbles";
    int idleMinutes = 5;
};

static Config loadConfig() {
    Config cfg;
    std::ifstream in(configFile());
    if (!in) return cfg;
    std::string line;
    bool general = false;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        if (line.front() == '[' && line.back() == ']') {
            std::string sec = lower(trim(line.substr(1, line.size() - 2)));
            general = (sec == "general");
            continue;
        }
        if (!general) continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = lower(trim(line.substr(0, eq)));
        const std::string val = trim(line.substr(eq + 1));
        if (key == "saver") {
            cfg.saver = lower(val);
        } else if (key == "idle_minutes") {
            try {
                cfg.idleMinutes = std::stoi(val);
            } catch (...) {
            }
        }
    }
    if (!isSaver(cfg.saver)) cfg.saver = "bubbles";
    cfg.idleMinutes = std::max(1, std::min(120, cfg.idleMinutes));
    return cfg;
}

// True while a desktop lock screen is on screen (Hotfix 65).
static bool sessionLocked(const std::string &procDir = "/proc") {
    DIR *dir = opendir(procDir.c_str());
    if (!dir) return false;
    bool locked = false;
    while (struct dirent *ent = readdir(dir)) {
        const char *name = ent->d_name;
        bool numeric = *name != '\0';
        for (const char *p = name; *p; ++p)
            if (!std::isdigit((unsigned char)*p)) { numeric = false; break; }
        if (!numeric) continue;
        std::ifstream f(procDir + "/" + name + "/comm");
        if (!f) continue;
        std::string comm;
        std::getline(f, comm);
        comm = trim(comm);
        for (const char *pat : LOCK_PROCESSES) {
            const size_t n = std::strlen(pat);
            if (comm.size() >= n && comm.compare(0, n, pat) == 0) {
                locked = true;
                break;
            }
        }
        if (locked) break;
    }
    closedir(dir);
    return locked;
}

// ---------------------------------------------------------------------------
// X11 idle time with libXss (dlopen, no headers needed)
// ---------------------------------------------------------------------------
struct XScreenSaverInfo {
    unsigned long window;
    int state;
    int kind;
    unsigned long til_or_since;
    unsigned long idle;
    unsigned long eventMask;
};

typedef void *(*XOpenDisplayFn)(const char *);
typedef unsigned long (*XDefaultRootWindowFn)(void *);
typedef void (*XCloseDisplayFn)(void *);
typedef XScreenSaverInfo *(*XScreenSaverAllocInfoFn)(void);
typedef int (*XScreenSaverQueryInfoFn)(void *, unsigned long, XScreenSaverInfo *);
typedef int (*XResetScreenSaverFn)(void *);

class IdleMonitor {
public:
    IdleMonitor() {
        libX11 = dlopen("libX11.so.6", RTLD_LAZY);
        if (!libX11) libX11 = dlopen("libX11.so", RTLD_LAZY);
        libXss = dlopen("libXss.so.1", RTLD_LAZY);
        if (!libXss) libXss = dlopen("libXss.so", RTLD_LAZY);
        if (!libX11 || !libXss) return;
        auto openDisplay = (XOpenDisplayFn)dlsym(libX11, "XOpenDisplay");
        auto rootWindow = (XDefaultRootWindowFn)dlsym(libX11, "XDefaultRootWindow");
        closeDisplay = (XCloseDisplayFn)dlsym(libX11, "XCloseDisplay");
        allocInfo = (XScreenSaverAllocInfoFn)dlsym(libXss, "XScreenSaverAllocInfo");
        queryInfo = (XScreenSaverQueryInfoFn)dlsym(libXss, "XScreenSaverQueryInfo");
        resetFn = (XResetScreenSaverFn)dlsym(libXss, "XResetScreenSaver");
        if (!openDisplay || !rootWindow || !allocInfo || !queryInfo) return;
        display = openDisplay(nullptr);
        if (!display) return;
        root = rootWindow(display);
        info = allocInfo();
    }

    ~IdleMonitor() {
        if (info) std::free(info);
        if (display && closeDisplay) closeDisplay(display);
        if (libXss) dlclose(libXss);
        if (libX11) dlclose(libX11);
    }

    bool ok() const { return display && info && queryInfo; }

    unsigned long idleMs() {
        if (!ok()) return 0;
        if (queryInfo(display, root, info) && info) return info->idle;
        return 0;
    }

    void reset() {
        if (display && resetFn) resetFn(display);
    }

private:
    void *libX11 = nullptr;
    void *libXss = nullptr;
    void *display = nullptr;
    unsigned long root = 0;
    XScreenSaverInfo *info = nullptr;
    XCloseDisplayFn closeDisplay = nullptr;
    XScreenSaverAllocInfoFn allocInfo = nullptr;
    XScreenSaverQueryInfoFn queryInfo = nullptr;
    XResetScreenSaverFn resetFn = nullptr;
};

// Sleep in short parts so SIGTERM/SIGINT stops the daemon quickly.
static bool sleepMs(int ms) {
    while (ms > 0 && !gStop) {
        const int step = std::min(ms, 100);
        struct timespec ts;
        ts.tv_sec = step / 1000;
        ts.tv_nsec = (long)(step % 1000) * 1000000L;
        nanosleep(&ts, nullptr);
        ms -= step;
    }
    return !gStop;
}

static void stopChild(pid_t &pid) {
    if (pid <= 0) return;
    int status = 0;
    if (waitpid(pid, &status, WNOHANG) == pid) {
        pid = -1;
        return;
    }
    kill(pid, SIGTERM);
    bool gone = false;
    for (int i = 0; i < 20; ++i) {
        if (waitpid(pid, &status, WNOHANG) == pid) { gone = true; break; }
        struct timespec ts = {0, 100000000L};
        nanosleep(&ts, nullptr);
    }
    if (!gone) {
        kill(pid, SIGKILL);
        waitpid(pid, &status, 0);
    }
    pid = -1;
}

static const char *saverApp() {
    const char *env = std::getenv("SABYOS_SCREENSAVER_APP");
    if (env && *env) return env;
    return DEFAULT_SCREENSAVER_APP;
}

static void printHelp() {
    std::printf("sabyOS Screensaver daemon\n"
                "  sabyos-screensaver-daemon                 run the daemon\n"
                "  sabyos-screensaver-daemon --status        show settings\n"
                "  sabyos-screensaver-daemon --check-lock [DIR]\n"
                "  sabyos-screensaver-daemon --version\n");
}

int main(int argc, char **argv) {
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) args.push_back(argv[i]);
    if (!args.empty() && (args[0] == "--help" || args[0] == "-h")) {
        printHelp();
        return 0;
    }
    if (!args.empty() && args[0] == "--version") {
        std::printf("sabyOS Screensaver daemon 1.6.0\n");
        return 0;
    }
    if (!args.empty() && args[0] == "--check-lock") {
        const std::string dir = args.size() > 1 ? args[1] : "/proc";
        const bool locked = sessionLocked(dir);
        std::printf("%s\n", locked ? "locked" : "unlocked");
        return locked ? 0 : 1;
    }
    if (!args.empty() && args[0] == "--status") {
        const Config cfg = loadConfig();
        IdleMonitor monitor;
        std::printf("config=%s\nsaver=%s\nidle_minutes=%d\nx11=%s\n",
                    configFile().c_str(), cfg.saver.c_str(), cfg.idleMinutes,
                    monitor.ok() ? "yes" : "no");
        return 0;
    }

    struct sigaction sa;
    std::memset(&sa, 0, sizeof(sa));
    sa.sa_handler = onSignal;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGTERM, &sa, nullptr);
    sigaction(SIGINT, &sa, nullptr);
    signal(SIGCHLD, SIG_DFL);

    IdleMonitor monitor;
    pid_t child = -1;
    while (!gStop) {
        const bool locked = sessionLocked();
        if (child > 0) {
            if (locked) {
                // The desktop lock screen is up: close the saver so it
                // cannot cover the password box or hold the focus.
                stopChild(child);
                sleepMs(500);
                continue;
            }
            int status = 0;
            const pid_t r = waitpid(child, &status, WNOHANG);
            if (r == 0) {
                sleepMs(400);
                continue;
            }
            child = -1;
            monitor.reset();
            // Let the desktop settle and reset its idle counter.
            sleepMs(2500);
            continue;
        }
        if (locked) {
            sleepMs(1500);
            continue;
        }
        const Config cfg = loadConfig();
        if (cfg.saver == "off") {
            sleepMs(1500);
            continue;
        }
        const long long limit = (long long)std::max(1, cfg.idleMinutes) * 60LL * 1000LL;
        if ((long long)monitor.idleMs() >= limit) {
            const pid_t pid = fork();
            if (pid == 0) {
                const int devnull = open("/dev/null", O_RDWR);
                if (devnull >= 0) {
                    dup2(devnull, STDIN_FILENO);
                    dup2(devnull, STDOUT_FILENO);
                    dup2(devnull, STDERR_FILENO);
                    if (devnull > 2) close(devnull);
                }
                const char *app = saverApp();
                execl(app, app, "--saver-only", cfg.saver.c_str(), (char *)nullptr);
                _exit(127);
            }
            if (pid < 0) {
                sleepMs(5000);
                continue;
            }
            child = pid;
            sleepMs(400);
            continue;
        }
        sleepMs(1200);
    }
    stopChild(child);
    return 0;
}

// sabyOS End task helper (C++17, no Python).
//
// Usage: sabyos-kill <pid> [--json] [--elevated]
//
// Ends a process and its child processes. If the process is the main process
// of a systemd system service, the service is stopped with "systemctl stop"
// first, so systemd does not start it again. If the process belongs to
// another user or is a system service, administrator rights are requested
// through sabyos-admin-run.
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <functional>
#include <map>
#include <pwd.h>
#include <set>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <vector>

static const char *HELPER = "/usr/local/bin/sabyos-kill";
static const char *ADMIN = "/usr/local/bin/sabyos-admin-run";

struct ProcStat {
    char state = '?';
    int ppid = 0;
};

static std::string readText(const std::string &path) {
    FILE *f = std::fopen(path.c_str(), "rb");
    if (!f) return std::string();
    std::string out;
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
    std::fclose(f);
    return out;
}

static std::string trim(const std::string &s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) ++a;
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}

static std::vector<std::string> splitWs(const std::string &s) {
    std::vector<std::string> out;
    std::istringstream is(s);
    std::string part;
    while (is >> part) out.push_back(part);
    return out;
}

static bool procStat(int pid, ProcStat *st) {
    const std::string data = readText("/proc/" + std::to_string(pid) + "/stat");
    if (data.empty()) return false;
    const size_t close = data.rfind(')');
    if (close == std::string::npos) return false;
    const std::string rest = data.substr(close + 2);
    const std::vector<std::string> parts = splitWs(rest);
    if (parts.size() < 2) return false;
    st->state = parts[0].empty() ? '?' : parts[0][0];
    try { st->ppid = std::stoi(parts[1]); } catch (...) { st->ppid = 0; }
    return true;
}

static bool alive(int pid) {
    ProcStat st;
    return procStat(pid, &st) && st.state != 'Z';
}

static std::string procName(int pid) {
    std::string name = trim(readText("/proc/" + std::to_string(pid) + "/comm"));
    if (!name.empty()) return name;
    const std::string cmd = readText("/proc/" + std::to_string(pid) + "/cmdline");
    const size_t nul = cmd.find('\0');
    const std::string first = nul == std::string::npos ? cmd : cmd.substr(0, nul);
    const size_t slash = first.rfind('/');
    const std::string base = slash == std::string::npos ? first : first.substr(slash + 1);
    if (!base.empty()) return base;
    return "PID " + std::to_string(pid);
}

static bool procUid(int pid, int *uid) {
    const std::string text = readText("/proc/" + std::to_string(pid) + "/status");
    std::istringstream is(text);
    std::string line;
    while (std::getline(is, line)) {
        if (line.rfind("Uid:", 0) != 0) continue;
        const std::vector<std::string> parts = splitWs(line);
        if (parts.size() >= 2) {
            try { *uid = std::stoi(parts[1]); return true; } catch (...) { return false; }
        }
    }
    return false;
}

static std::string userName(int uid) {
    struct passwd pw;
    struct passwd *res = nullptr;
    char buf[16384];
    if (getpwuid_r((uid_t)uid, &pw, buf, sizeof(buf), &res) == 0 && res && res->pw_name)
        return std::string(res->pw_name);
    return std::to_string(uid);
}

static std::map<int, ProcStat> allProcs() {
    std::map<int, ProcStat> procs;
    DIR *d = opendir("/proc");
    if (!d) return procs;
    struct dirent *e;
    while ((e = readdir(d)) != nullptr) {
        const char *n = e->d_name;
        if (!*n) continue;
        bool digits = true;
        for (const char *p = n; *p; ++p)
            if (*p < '0' || *p > '9') { digits = false; break; }
        if (!digits) continue;
        const int pid = std::atoi(n);
        ProcStat st;
        if (procStat(pid, &st)) procs[pid] = st;
    }
    closedir(d);
    return procs;
}

static std::vector<int> processTree(int pid, const std::map<int, ProcStat> &procs) {
    std::map<int, std::vector<int>> children;
    for (const auto &kv : procs) children[kv.second.ppid].push_back(kv.first);
    std::vector<int> order;
    std::set<int> seen;
    const int self = (int)getpid();
    std::function<void(int)> walk = [&](int p) {
        if (seen.count(p)) return;
        seen.insert(p);
        auto it = children.find(p);
        if (it != children.end()) {
            std::vector<int> ch = it->second;
            std::sort(ch.begin(), ch.end());
            for (int c : ch) {
                if (c == self) continue;
                walk(c);
            }
        }
        if (p != self) order.push_back(p);
    };
    walk(pid);
    return order;
}

struct UnitInfo {
    bool hasUnit = false;
    std::string unit;
    bool isSystem = false;
    std::string cgroup;
};

static UnitInfo unitForPid(int pid) {
    UnitInfo out;
    const std::string text = readText("/proc/" + std::to_string(pid) + "/cgroup");
    std::istringstream is(text);
    std::string line;
    while (std::getline(is, line)) {
        const size_t pos = line.find("::");
        if (pos == std::string::npos) continue;
        const std::string path = trim(line.substr(pos + 2));
        std::vector<std::string> comps;
        {
            std::stringstream ss(path);
            std::string item;
            while (std::getline(ss, item, '/')) if (!item.empty()) comps.push_back(item);
        }
        auto endsWith = [](const std::string &s, const std::string &suf) {
            return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
        };
        if (path.rfind("/system.slice/", 0) == 0) {
            for (const auto &c : comps) {
                if (endsWith(c, ".service")) {
                    out.hasUnit = true; out.unit = c; out.isSystem = true; out.cgroup = path;
                    return out;
                }
                if (endsWith(c, ".scope")) {
                    out.hasUnit = false; out.isSystem = false; out.cgroup = path;
                    return out;
                }
            }
        } else if (path.rfind("/user.slice/", 0) == 0) {
            bool userSlice = false;
            for (const auto &c : comps)
                if (c.rfind("user@", 0) == 0) { userSlice = true; break; }
            if (userSlice) {
                bool seenUser = false;
                for (const auto &c : comps) {
                    if (c.rfind("user@", 0) == 0 && endsWith(c, ".service")) {
                        seenUser = true;
                        continue;
                    }
                    if (seenUser && endsWith(c, ".service")) {
                        out.hasUnit = true; out.unit = c; out.isSystem = false; out.cgroup = path;
                        return out;
                    }
                }
            }
        }
    }
    return out;
}

static bool haveCommand(const std::string &name) {
    if (name.find('/') != std::string::npos) return access(name.c_str(), X_OK) == 0;
    const char *pathEnv = getenv("PATH");
    std::string path = pathEnv ? pathEnv : "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin";
    std::stringstream ss(path);
    std::string dir;
    while (std::getline(ss, dir, ':')) {
        if (dir.empty()) dir = ".";
        std::string cand = dir + "/" + name;
        struct stat st;
        if (stat(cand.c_str(), &st) == 0 && S_ISREG(st.st_mode) && access(cand.c_str(), X_OK) == 0)
            return true;
    }
    return false;
}

static double nowSeconds() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

// Run a command with stdout+stderr captured. Returns (exit code or -1, output).
static std::pair<int, std::string> runCmd(const std::vector<std::string> &args, double timeout) {
    if (args.empty()) return {-1, "empty command"};
    int pipefd[2];
    if (pipe(pipefd) != 0) return {-1, std::strerror(errno)};
    const pid_t child = fork();
    if (child < 0) {
        close(pipefd[0]); close(pipefd[1]);
        return {-1, std::strerror(errno)};
    }
    if (child == 0) {
        int devnull = open("/dev/null", O_RDONLY);
        if (devnull >= 0) { dup2(devnull, STDIN_FILENO); close(devnull); }
        dup2(pipefd[1], STDOUT_FILENO);
        dup2(pipefd[1], STDERR_FILENO);
        close(pipefd[0]);
        close(pipefd[1]);
        std::vector<char *> argv;
        for (const auto &a : args) argv.push_back(const_cast<char *>(a.c_str()));
        argv.push_back(nullptr);
        execvp(argv[0], argv.data());
        std::fprintf(stderr, "%s", std::strerror(errno));
        _exit(127);
    }
    close(pipefd[1]);
    fcntl(pipefd[0], F_SETFL, O_NONBLOCK);
    std::string out;
    const double end = nowSeconds() + timeout;
    int status = 0;
    bool exited = false;
    bool timedOut = false;
    char buf[4096];
    while (true) {
        ssize_t n;
        while ((n = read(pipefd[0], buf, sizeof(buf))) > 0) out.append(buf, (size_t)n);
        const pid_t r = waitpid(child, &status, WNOHANG);
        if (r == child) { exited = true; break; }
        if (r < 0 && errno != EINTR) { exited = true; break; }
        if (nowSeconds() >= end) {
            timedOut = true;
            kill(child, SIGKILL);
            waitpid(child, &status, 0);
            break;
        }
        struct timespec ts = {0, 20000000};
        nanosleep(&ts, nullptr);
    }
    // Drain the rest of the pipe.
    ssize_t n;
    while ((n = read(pipefd[0], buf, sizeof(buf))) > 0) out.append(buf, (size_t)n);
    close(pipefd[0]);
    if (timedOut) return {-1, "timed out"};
    (void)exited;
    int rc = -1;
    if (WIFEXITED(status)) rc = WEXITSTATUS(status);
    else if (WIFSIGNALED(status)) rc = -WTERMSIG(status);
    return {rc, trim(out)};
}

static bool isServiceMain(int pid, const std::string &unit) {
    if (unit.empty()) return false;
    if (haveCommand("systemctl")) {
        auto res = runCmd({"systemctl", "show", "-p", "MainPID", "--value", unit}, 5);
        std::string out = trim(res.second);
        bool digits = !out.empty();
        for (char c : out) if (c < '0' || c > '9') { digits = false; break; }
        if (res.first == 0 && digits) return std::atoi(out.c_str()) == pid;
    }
    ProcStat st;
    return procStat(pid, &st) && st.ppid == 1;
}

// ---------------------------------------------------------------------------
// JSON output (minimal, keys sorted, like json.dumps(sort_keys=True))
// ---------------------------------------------------------------------------
static std::string jsonEscape(const std::string &s) {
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
                if (c < 0x20 || c >= 0x7f) {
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

class JsonObj {
public:
    void set(const std::string &key, const std::string &value) { items_[key] = jsonEscape(value); }
    void setRaw(const std::string &key, const std::string &raw) { items_[key] = raw; }
    void setBool(const std::string &key, bool value) { items_[key] = value ? "true" : "false"; }
    void setInt(const std::string &key, long long value) { items_[key] = std::to_string(value); }
    void setNull(const std::string &key) { items_[key] = "null"; }
    void setIntList(const std::string &key, const std::vector<int> &values) {
        std::string s = "[";
        for (size_t i = 0; i < values.size(); ++i) {
            if (i) s += ", ";
            s += std::to_string(values[i]);
        }
        s += "]";
        items_[key] = s;
    }
    std::string str() const {
        std::string out = "{";
        bool first = true;
        for (const auto &kv : items_) {
            if (!first) out += ", ";
            first = false;
            out += jsonEscape(kv.first) + ": " + kv.second;
        }
        out += "}";
        return out;
    }
private:
    std::map<std::string, std::string> items_;
};

static int emitJson(const JsonObj &obj) {
    std::string line = obj.str() + "\n";
    std::fwrite(line.data(), 1, line.size(), stdout);
    std::fflush(stdout);
    return 0;
}

static void setUnitField(JsonObj &o, const std::string &unit) {
    if (unit.empty()) o.setNull("unit");
    else o.set("unit", unit);
}

static bool outHasOkTrue(const std::string &line) {
    // Small tolerant check for  "ok": true  in the helper's JSON line.
    size_t pos = line.find("\"ok\"");
    if (pos == std::string::npos) return false;
    pos = line.find(':', pos);
    if (pos == std::string::npos) return false;
    ++pos;
    while (pos < line.size() && std::isspace((unsigned char)line[pos])) ++pos;
    return line.compare(pos, 4, "true") == 0;
}

static std::vector<int> killSignal(const std::vector<int> &pids, int sig) {
    std::vector<int> errors;
    const int self = (int)getpid();
    for (int p : pids) {
        if (p == self || p <= 1) continue;
        if (kill(p, sig) != 0) {
            if (errno == ESRCH) continue;
            if (errno == EPERM) errors.push_back(p);
        }
    }
    return errors;
}

static std::vector<int> waitGone(std::vector<int> pids, double seconds) {
    const double end = nowSeconds() + seconds;
    std::vector<int> pending = pids;
    while (true) {
        std::vector<int> next;
        for (int p : pending) if (alive(p)) next.push_back(p);
        pending = next;
        if (pending.empty() || nowSeconds() >= end) return pending;
        struct timespec ts = {0, 100000000};
        nanosleep(&ts, nullptr);
    }
}

int main(int argc, char **argv) {
    std::vector<std::string> plain;
    std::set<std::string> flags;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a.rfind("--", 0) == 0) flags.insert(a);
        else plain.push_back(a);
    }
    const bool asJson = flags.count("--json") > 0;
    if (plain.size() != 1 || plain[0].empty()) {
        const std::string msg = "Usage: sabyos-kill <pid> [--json]";
        if (asJson) {
            JsonObj o; o.setBool("ok", false); o.set("error", msg);
            emitJson(o);
            return 2;
        }
        std::fprintf(stderr, "%s\n", msg.c_str());
        return 2;
    }
    for (char c : plain[0]) {
        if (c < '0' || c > '9') {
            const std::string msg = "Usage: sabyos-kill <pid> [--json]";
            if (asJson) {
                JsonObj o; o.setBool("ok", false); o.set("error", msg);
                emitJson(o);
                return 2;
            }
            std::fprintf(stderr, "%s\n", msg.c_str());
            return 2;
        }
    }
    const int pid = std::atoi(plain[0].c_str());
    const bool exists = (access(("/proc/" + std::to_string(pid)).c_str(), F_OK) == 0);
    const std::string name = exists ? procName(pid) : "";

    auto baseObj = [&](JsonObj &o) { o.setInt("pid", pid); o.set("name", name); };
    if (pid <= 1) {
        const std::string err = "PID 1 cannot be ended.";
        if (asJson) {
            JsonObj o; baseObj(o); o.setBool("ok", false); o.set("error", err);
            emitJson(o);
            return 1;
        }
        std::fprintf(stderr, "%s\n", err.c_str());
        return 1;
    }
    if (pid == (int)getpid()) {
        const std::string err = "sabyos-kill cannot end itself.";
        if (asJson) {
            JsonObj o; baseObj(o); o.setBool("ok", false); o.set("error", err);
            emitJson(o);
            return 1;
        }
        std::fprintf(stderr, "%s\n", err.c_str());
        return 1;
    }
    if (!alive(pid)) {
        const std::string msg = "The process has already stopped.";
        if (asJson) {
            JsonObj o; baseObj(o);
            o.setBool("ok", true); o.setBool("killed", false); o.set("note", msg);
            o.setNull("unit"); o.set("method", "none"); o.setIntList("remaining", {});
            emitJson(o);
            return 0;
        }
        std::printf("%s (PID %d): %s\n", name.empty() ? "Process" : name.c_str(), pid, msg.c_str());
        return 0;
    }

    int uid = -1;
    const bool hasUid = procUid(pid, &uid);
    const UnitInfo ui = unitForPid(pid);
    const std::string unit = ui.hasUnit ? ui.unit : "";
    const bool isSystem = ui.isSystem;
    const bool serviceMain = isSystem && !unit.empty() && isServiceMain(pid, unit);

    if (asJson) {
        // No output yet; base fields are part of the final object.
    }

    const int myUid = (int)getuid();
    const int myEuid = (int)geteuid();
    bool needAdmin = false;
    if (myEuid != 0 && hasUid && uid != myEuid) needAdmin = true;
    if (myEuid != 0 && serviceMain) needAdmin = true;
    const bool elevated = flags.count("--elevated") > 0;

    if (needAdmin && !elevated) {
        const char *noAdmin = getenv("SABYOS_KILL_NO_ADMIN");
        const bool blocked = (noAdmin && std::string(noAdmin) == "1") ||
                             !(access(ADMIN, X_OK) == 0);
        if (blocked) {
            const std::string err = "Administrator rights are needed to end this process (user " +
                                    userName(hasUid ? uid : myEuid) + ").";
            if (asJson) {
                JsonObj o; baseObj(o);
                setUnitField(o, unit); o.set("user", userName(hasUid ? uid : myEuid));
                o.setBool("system_unit", isSystem);
                o.setBool("ok", false); o.set("error", err); o.set("method", "none");
                o.setIntList("remaining", {});
                emitJson(o);
                return 1;
            }
            std::fprintf(stderr, "%s\n", err.c_str());
            return 1;
        }
        auto res = runCmd({ADMIN, HELPER, std::to_string(pid), "--json", "--elevated"}, 90);
        const std::string &out = res.second;
        std::string parsed;
        std::istringstream is(out);
        std::vector<std::string> lines;
        std::string line;
        while (std::getline(is, line)) lines.push_back(line);
        for (auto it = lines.rbegin(); it != lines.rend(); ++it) {
            const std::string t = trim(*it);
            if (!t.empty() && t.front() == '{' && t.back() == '}')
                { parsed = t; break; }
        }
        if (!parsed.empty()) {
            std::fwrite(parsed.data(), 1, parsed.size(), stdout);
            std::fputc('\n', stdout);
            std::fflush(stdout);
            return outHasOkTrue(parsed) ? 0 : 1;
        }
        std::string tail;
        if (lines.empty()) tail = "no output";
        else {
            size_t start = lines.size() >= 2 ? lines.size() - 2 : 0;
            for (size_t i = start; i < lines.size(); ++i) {
                if (i > start) tail += " | ";
                tail += lines[i];
            }
        }
        const std::string err = "Administrator rights were not given (" + tail + ").";
        if (asJson) {
            JsonObj o; baseObj(o);
            o.setBool("ok", false); o.set("error", err); o.set("method", "none");
            o.setIntList("remaining", {});
            emitJson(o);
            return 1;
        }
        std::fprintf(stderr, "%s\n", err.c_str());
        return 1;
    }

    const auto procs = allProcs();
    std::vector<int> pids = processTree(pid, procs);
    if (std::find(pids.begin(), pids.end(), pid) == pids.end()) pids.push_back(pid);
    std::vector<std::string> methods;
    int stopRc = -99;
    if (!unit.empty() && isSystem && myEuid == 0 && haveCommand("systemctl")) {
        auto res = runCmd({"systemctl", "stop", unit}, 30);
        stopRc = res.first;
        methods.push_back("systemctl stop " + unit + " (rc=" + std::to_string(stopRc) + ")");
        if (stopRc == 0) waitGone({pid}, 1.5);
    } else if (!unit.empty() && !isSystem && myEuid == (hasUid ? uid : -2) &&
               haveCommand("systemctl")) {
        const char *xrd = getenv("XDG_RUNTIME_DIR");
        const char *dbus = getenv("DBUS_SESSION_BUS_ADDRESS");
        if ((xrd && *xrd) || (dbus && *dbus)) {
            auto res = runCmd({"systemctl", "--user", "stop", unit}, 20);
            methods.push_back("systemctl --user stop " + unit + " (rc=" + std::to_string(res.first) + ")");
            if (res.first == 0) waitGone({pid}, 1.0);
        }
    }

    std::vector<int> remaining;
    for (int p : pids) if (alive(p)) remaining.push_back(p);
    if (!remaining.empty()) {
        killSignal(remaining, SIGTERM);
        methods.push_back("SIGTERM");
        remaining = waitGone(remaining, 2.5);
    }
    if (!remaining.empty()) {
        killSignal(remaining, SIGKILL);
        methods.push_back("SIGKILL");
        remaining = waitGone(remaining, 0.7);
    }
    const bool targetAlive = alive(pid);
    std::vector<int> still;
    for (int p : remaining) if (alive(p)) still.push_back(p);
    remaining = still;
    const bool ok = !targetAlive && remaining.empty();
    std::string methodText;
    for (size_t i = 0; i < methods.size(); ++i) {
        if (i) methodText += ", ";
        methodText += methods[i];
    }
    if (methodText.empty()) methodText = "none";

    if (ok) {
        std::string msg;
        if (stopRc == 0 && !unit.empty())
            msg = "Stopped " + unit + " and ended " + (name.empty() ? "process" : name) +
                  " (PID " + std::to_string(pid) + ").";
        else
            msg = "Ended " + (name.empty() ? "process" : name) +
                  " (PID " + std::to_string(pid) + ").";
        if (asJson) {
            JsonObj o; baseObj(o);
            setUnitField(o, unit); o.set("user", userName(hasUid ? uid : myUid));
            o.setBool("system_unit", isSystem);
            o.setBool("ok", true); o.setBool("killed", true);
            o.set("method", methodText); o.setIntList("remaining", {});
            o.set("message", msg);
            emitJson(o);
            return 0;
        }
        std::printf("%s\n", msg.c_str());
        return 0;
    }

    std::string err;
    if (targetAlive) err = "The process is still running (permission denied or it restarts at once).";
    else if (!remaining.empty()) err = "The main process stopped, but some child processes are still running.";
    if (asJson) {
        JsonObj o; baseObj(o);
        setUnitField(o, unit); o.set("user", userName(hasUid ? uid : myUid));
        o.setBool("system_unit", isSystem);
        o.setBool("ok", false); o.setBool("killed", !targetAlive);
        o.set("error", err); o.set("method", methodText);
        o.setIntList("remaining", remaining);
        emitJson(o);
        return 1;
    }
    std::fprintf(stderr, "%s (PID %d): %s\n",
                 name.empty() ? "Process" : name.c_str(), pid, err.c_str());
    return 1;
}

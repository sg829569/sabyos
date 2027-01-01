// sabyOS touchpad helper - Hotfix 66 (C++ only, no Python).
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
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
#include <vector>

static std::string PREFIX;
static std::string CONF;
static std::string PROC_INPUT;
static std::string PROC_MODULES;
static std::string MODULES_LOAD_CONF;
static const char *ADMIN = "/usr/local/bin/sabyos-admin-run";

static const char *MODULES_LOAD_TEXT =
    "# sabyOS: load the common laptop touchpad drivers at boot.\n"
    "# i2c-hid is used by most modern I2C touchpads (ELAN, Synaptics, Goodix,\n"
    "# FocalTech and others); hid-multitouch handles their multi-touch reports.\n"
    "i2c_hid\n"
    "i2c_hid_acpi\n"
    "hid_multitouch\n"
    "elan_i2c\n"
    "psmouse\n";

static const char *DOC =
    "sabyOS touchpad helper.\n"
    "\n"
    "Usage:\n"
    "  sabyos-touchpad status\n"
    "      JSON: detected touchpads, loaded kernel modules and saved settings.\n"
    "  sabyos-touchpad set tap=on|off scroll=on|off reverse=on|off dwt=on|off ...\n"
    "      Save touchpad settings (root). Log out and sign in again to use them.\n"
    "      reverse=on is the same as natural=on: move the page with your fingers.\n"
    "  sabyos-touchpad defaults\n"
    "      Write the default touchpad settings (root).\n"
    "  sabyos-touchpad fix\n"
    "      Load the touchpad kernel modules now and write the config files (root).\n"
    "  sabyos-touchpad report\n"
    "      Short text report for support (devices, modules, config, logs).\n"
    "\n"
    "The Xorg libinput driver reads /etc/X11/xorg.conf.d/50-sabyos-touchpad.conf\n"
    "when a desktop session starts. The file gives tap-to-click, smooth two-finger\n"
    "scrolling (reverse scrolling on by default, like Windows and phones) and\n"
    "typing protection by default. KDE\n"
    "Plasma can also change the touchpad in System Settings > Input Devices >\n"
    "Touchpad. SABYOS_ROOT is used by host tests only.";

struct Values {
    bool tap = true;
    bool scroll = true;
    bool natural = true;
    bool dwt = true;
};

static std::string envOr(const char *name, const std::string &fallback)
{
    const char *v = std::getenv(name);
    if (v && *v) return std::string(v);
    return fallback;
}

static std::string rootPath(const std::string &path) { return PREFIX + path; }

static bool readFile(const std::string &path, std::string &out)
{
    std::ifstream fh(path, std::ios::binary);
    if (!fh) return false;
    std::ostringstream ss;
    ss << fh.rdbuf();
    out = ss.str();
    return true;
}

// Python json.dumps default: ensure_ascii=True, separators ", " and ": ".
static std::string jsonQuote(const std::string &s)
{
    std::string out = "\"";
    size_t i = 0;
    while (i < s.size()) {
        unsigned char c = (unsigned char)s[i];
        if (c == '"') { out += "\\\""; ++i; }
        else if (c == '\\') { out += "\\\\"; ++i; }
        else if (c == '\b') { out += "\\b"; ++i; }
        else if (c == '\f') { out += "\\f"; ++i; }
        else if (c == '\n') { out += "\\n"; ++i; }
        else if (c == '\r') { out += "\\r"; ++i; }
        else if (c == '\t') { out += "\\t"; ++i; }
        else if (c < 0x20) {
            char buf[8];
            std::snprintf(buf, sizeof(buf), "\\u%04x", c);
            out += buf;
            ++i;
        } else if (c < 0x80) {
            out += char(c);
            ++i;
        } else {
            // Decode UTF-8 and emit \uXXXX (or surrogate pair) like Python.
            unsigned int cp = 0;
            int n = 0;
            if ((c & 0xe0) == 0xc0) { cp = c & 0x1f; n = 1; }
            else if ((c & 0xf0) == 0xe0) { cp = c & 0x0f; n = 2; }
            else if ((c & 0xf8) == 0xf0) { cp = c & 0x07; n = 3; }
            else { cp = c; n = 0; }
            bool ok = i + (size_t)n < s.size() || n == 0;
            for (int k = 1; ok && k <= n; ++k) {
                if (i + (size_t)k >= s.size() || ((unsigned char)s[i + k] & 0xc0) != 0x80) ok = false;
                else cp = (cp << 6) | ((unsigned char)s[i + k] & 0x3f);
            }
            if (!ok) {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                out += buf;
                ++i;
            } else if (cp <= 0xffff) {
                char buf[16];
                std::snprintf(buf, sizeof(buf), "\\u%04x", cp);
                out += buf;
                i += (size_t)n + 1;
            } else {
                cp -= 0x10000;
                char buf[24];
                std::snprintf(buf, sizeof(buf), "\\u%04x\\u%04x",
                              0xd800 + (cp >> 10), 0xdc00 + (cp & 0x3ff));
                out += buf;
                i += (size_t)n + 1;
            }
        }
    }
    out += "\"";
    return out;
}

static std::string jsonBool(bool v) { return v ? "true" : "false"; }

static std::string jsonList(const std::vector<std::string> &items)
{
    std::string out = "[";
    for (size_t i = 0; i < items.size(); ++i) {
        if (i) out += ", ";
        out += jsonQuote(items[i]);
    }
    out += "]";
    return out;
}

static std::string jsonSettings(const Values &v)
{
    return "{\"tap\": " + jsonBool(v.tap) + ", \"scroll\": " + jsonBool(v.scroll) +
           ", \"natural\": " + jsonBool(v.natural) + ", \"dwt\": " + jsonBool(v.dwt) + "}";
}

static std::string confText(const Values &v)
{
    std::string scroll = v.scroll ? "twofinger" : "none";
    std::ostringstream out;
    out << "# sabyos-touchpad-v2\n"
        << "# sabyOS touchpad settings (Xorg libinput driver).\n"
        << "# Change them in sabyOS Settings > Mouse > Touchpad, or with:\n"
        << "#   sudo sabyos-touchpad set tap=on scroll=on reverse=on dwt=on\n"
        << "# The file is read when the desktop starts. Log out and sign in again to\n"
        << "# use the new settings.\n"
        << "Section \"InputClass\"\n"
        << "        Identifier \"sabyOS touchpad\"\n"
        << "        MatchDriver \"libinput\"\n"
        << "        MatchIsTouchpad \"on\"\n"
        << "        Option \"Tapping\" \"" << (v.tap ? "on" : "off") << "\"\n"
        << "        Option \"TappingButtonMap\" \"lrm\"\n"
        << "        Option \"TappingDrag\" \"on\"\n"
        << "        Option \"ScrollMethod\" \"" << scroll << "\"\n"
        << "        Option \"ScrollPixelDistance\" \"30\"\n"
        << "        Option \"NaturalScrolling\" \"" << (v.natural ? "on" : "off") << "\"\n"
        << "        Option \"DisableWhileTyping\" \"" << (v.dwt ? "on" : "off") << "\"\n"
        << "EndSection\n";
    return out.str();
}

static bool writeConf(const Values &v, std::string &error)
{
    size_t slash = CONF.rfind('/');
    std::string folder = slash == std::string::npos ? "" : CONF.substr(0, slash);
    if (!folder.empty()) {
        std::string cur;
        for (size_t i = 0; i < folder.size(); ++i) {
            if (folder[i] == '/' && i > 0) {
                cur = folder.substr(0, i);
                mkdir(cur.c_str(), 0755);
            }
        }
        mkdir(folder.c_str(), 0755);
    }
    std::string tmp = CONF + ".sabyos-tmp";
    std::ofstream fh(tmp, std::ios::binary | std::ios::trunc);
    if (!fh) { error = std::strerror(errno); return false; }
    fh << confText(v);
    fh.close();
    if (!fh) { error = std::strerror(errno); return false; }
    chmod(tmp.c_str(), 0644);
    if (rename(tmp.c_str(), CONF.c_str()) != 0) {
        error = std::strerror(errno);
        unlink(tmp.c_str());
        return false;
    }
    return true;
}

static bool parseConfLine(const std::string &text, Values &v)
{
    // regex: Option\s+"([^"]+)"\s+"([^"]*)"
    size_t pos = 0;
    while ((pos = text.find("Option", pos)) != std::string::npos) {
        size_t i = pos + 6;
        while (i < text.size() && std::isspace((unsigned char)text[i])) ++i;
        if (i >= text.size() || text[i] != '"') { pos += 6; continue; }
        size_t a = i + 1, b = text.find('"', a);
        if (b == std::string::npos) break;
        std::string opt = text.substr(a, b - a);
        i = b + 1;
        while (i < text.size() && std::isspace((unsigned char)text[i])) ++i;
        if (i >= text.size() || text[i] != '"') { pos = i; continue; }
        size_t c = i + 1, d = text.find('"', c);
        if (d == std::string::npos) break;
        std::string val = text.substr(c, d - c);
        // trim + lower
        size_t s = val.find_first_not_of(" \t\r\n");
        size_t e = val.find_last_not_of(" \t\r\n");
        val = s == std::string::npos ? "" : val.substr(s, e - s + 1);
        for (char &ch : val) ch = (char)std::tolower((unsigned char)ch);
        if (opt == "Tapping") v.tap = (val == "on");
        else if (opt == "ScrollMethod") v.scroll = !(val == "none" || val == "off" || val == "");
        else if (opt == "NaturalScrolling") v.natural = (val == "on");
        else if (opt == "DisableWhileTyping") v.dwt = (val == "on");
        pos = d + 1;
    }
    return true;
}

static Values readConf()
{
    Values v;
    std::string text;
    if (!readFile(CONF, text)) return v;
    parseConfLine(text, v);
    return v;
}

struct InputBlock {
    std::string name;
    std::string handlers;
    bool abs = false;
    bool rel = false;
};

static std::vector<InputBlock> inputBlocks()
{
    std::vector<InputBlock> blocks;
    std::string text;
    if (!readFile(PROC_INPUT, text)) return blocks;
    // Python text.strip()
    size_t s = text.find_first_not_of(" \t\r\n\f\v");
    size_t e = text.find_last_not_of(" \t\r\n\f\v");
    std::string stripped = s == std::string::npos ? "" : text.substr(s, e - s + 1);
    // re.split(r"\n\s*\n", stripped)
    std::vector<std::string> chunks;
    size_t pos = 0;
    size_t i = 0;
    while (i < stripped.size()) {
        if (stripped[i] == '\n') {
            size_t j = i + 1;
            while (j < stripped.size() && std::isspace((unsigned char)stripped[j])) ++j;
            if (j > i + 1 && stripped[j - 1] == '\n') {
                chunks.push_back(stripped.substr(pos, i - pos));
                pos = j;
                i = j;
                continue;
            }
        }
        ++i;
    }
    chunks.push_back(stripped.substr(pos));
    for (const std::string &chunk : chunks) {
        InputBlock b;
        // ^N:\s*Name="(.*)" (multiline)
        std::istringstream lines(chunk);
        std::string line;
        while (std::getline(lines, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (b.name.empty() && line.rfind("N:", 0) == 0) {
                size_t i = 2;
                while (i < line.size() && std::isspace((unsigned char)line[i])) ++i;
                if (line.compare(i, 6, "Name=\"") == 0) {
                    size_t a = i + 6;
                    size_t z = line.rfind('"');
                    if (z != std::string::npos && z >= a) b.name = line.substr(a, z - a);
                }
            }
            if (b.handlers.empty() && line.rfind("H:", 0) == 0) {
                size_t i = 2;
                while (i < line.size() && std::isspace((unsigned char)line[i])) ++i;
                if (line.compare(i, 9, "Handlers=") == 0) b.handlers = line.substr(i + 9);
            }
        }
        // strip handlers
        size_t hs = b.handlers.find_first_not_of(" \t\r\n");
        size_t he = b.handlers.find_last_not_of(" \t\r\n");
        b.handlers = hs == std::string::npos ? "" : b.handlers.substr(hs, he - hs + 1);
        b.abs = chunk.find("ABS=") != std::string::npos;
        b.rel = chunk.find("REL=") != std::string::npos;
        blocks.push_back(b);
    }
    return blocks;
}

static std::string lower(std::string s)
{
    for (char &c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

static bool containsAny(const std::string &text, std::initializer_list<const char *> words)
{
    for (const char *w : words) {
        if (text.find(w) != std::string::npos) return true;
    }
    return false;
}

static bool isTouchpad(const InputBlock &b)
{
    std::string name = lower(b.name);
    std::string handlers = lower(b.handlers);
    if (handlers.empty()) return false;
    if (containsAny(name, {"touchscreen", "tablet", "pen", "joystick", "gamepad", "mouse"}))
        return false;
    if (containsAny(name, {"touchpad", "trackpad", "glidepoint"})) return true;
    return b.abs && handlers.find("mouse") != std::string::npos;
}

static std::vector<std::string> detectedTouchpads()
{
    std::vector<std::string> out;
    for (const InputBlock &b : inputBlocks()) {
        if (isTouchpad(b) && std::find(out.begin(), out.end(), b.name) == out.end())
            out.push_back(b.name);
    }
    return out;
}

static std::vector<std::string> loadedModules()
{
    std::vector<std::string> out;
    std::ifstream fh(PROC_MODULES);
    if (!fh) return out;
    std::string line;
    while (std::getline(fh, line)) {
        size_t s = line.find_first_not_of(" \t\r\n");
        if (s == std::string::npos) continue;
        size_t e = line.find_first_of(" \t\r\n", s);
        out.push_back(line.substr(s, e == std::string::npos ? std::string::npos : e - s));
    }
    return out;
}

static bool contains(const std::vector<std::string> &v, const std::string &x)
{
    return std::find(v.begin(), v.end(), x) != v.end();
}

static const char *WATCH_MODULES[] = {"i2c_hid_acpi", "i2c_hid", "hid_multitouch", "psmouse",
                                      "elan_i2c", "synaptics_i2c", "hid_rmi", "hid_lenovo"};
static const char *FIX_MODULES[] = {"i2c_hid", "i2c_hid_acpi", "hid_multitouch", "elan_i2c", "psmouse"};

static bool libinputPresent()
{
    const char *paths[] = {"/usr/lib/xorg/modules/input/libinput_drv.so",
                           "/usr/lib/xorg/modules/input/libinput_drv.so.0",
                           "/usr/lib/x86_64-linux-gnu/xorg/modules/input/libinput_drv.so"};
    for (const char *p : paths) {
        struct stat st;
        if (stat(rootPath(p).c_str(), &st) == 0 && S_ISREG(st.st_mode)) return true;
    }
    return false;
}

static bool isExecutableFile(const std::string &p)
{
    struct stat st;
    return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode) && access(p.c_str(), X_OK) == 0;
}

static bool isDir(const std::string &p)
{
    struct stat st;
    return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

static bool isRegular(const std::string &p)
{
    struct stat st;
    return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

static std::vector<std::string> listDirSorted(const std::string &path, bool onlyDirs = false)
{
    std::vector<std::string> out;
    DIR *d = opendir(path.c_str());
    if (!d) return out;
    struct dirent *ent;
    while ((ent = readdir(d)) != nullptr) {
        std::string name = ent->d_name;
        if (name == "." || name == "..") continue;
        if (onlyDirs && !isDir(path + "/" + name)) continue;
        out.push_back(name);
    }
    closedir(d);
    std::sort(out.begin(), out.end());
    return out;
}

static int cmdStatus()
{
    std::vector<std::string> pads = detectedTouchpads();
    std::vector<std::string> loaded = loadedModules();
    std::vector<std::string> watched;
    for (const char *m : WATCH_MODULES) if (contains(loaded, m)) watched.push_back(m);
    if (watched.empty()) {
        for (const char *m : {"i2c_hid_acpi", "hid_multitouch"})
            if (contains(loaded, m)) watched.push_back(m);
    }
    Values vals = readConf();
    std::cout << "{\"ok\": true, \"touchpads\": " << jsonList(pads)
              << ", \"touchpad\": " << jsonBool(!pads.empty())
              << ", \"modules\": " << jsonList(watched)
              << ", \"config\": " << jsonQuote(CONF)
              << ", \"config_present\": " << jsonBool(isRegular(CONF))
              << ", \"settings\": " << jsonSettings(vals) << "}\n";
    return 0;
}

static bool truthy(const std::string &val)
{
    return val == "on" || val == "yes" || val == "true" || val == "1";
}

static bool falsy(const std::string &val)
{
    return val == "off" || val == "no" || val == "false" || val == "0";
}

static std::string trim(const std::string &s)
{
    size_t a = s.find_first_not_of(" \t\r\n\f\v");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n\f\v");
    return s.substr(a, b - a + 1);
}

static int cmdSet(const std::vector<std::string> &tokens)
{
    if (geteuid() != 0 && PREFIX.empty()) {
        std::cout << "{\"ok\": false, \"error\": \"Administrator rights are needed to change touchpad settings.\"}\n";
        return 1;
    }
    Values values = readConf();
    if (tokens.empty()) {
        std::cout << "{\"ok\": false, \"error\": \"Use: sabyos-touchpad set tap=on scroll=on natural=off dwt=on\"}\n";
        return 1;
    }
    for (const std::string &token : tokens) {
        if (token.find('=') == std::string::npos) {
            std::cout << "{\"ok\": false, \"error\": \"Use key=on or key=off, for example tap=on\"}\n";
            return 1;
        }
        size_t eq = token.find('=');
        std::string key = lower(trim(token.substr(0, eq)));
        std::string val = lower(trim(token.substr(eq + 1)));
        if (key != "tap" && key != "scroll" && key != "natural" && key != "reverse" && key != "dwt") {
            std::cout << "{\"ok\": false, \"error\": " << jsonQuote("Unknown touchpad setting: " + key) << "}\n";
            return 1;
        }
        if (key == "reverse") key = "natural";
        if (truthy(val)) {
            if (key == "tap") values.tap = true;
            else if (key == "scroll") values.scroll = true;
            else if (key == "natural") values.natural = true;
            else values.dwt = true;
        } else if (falsy(val)) {
            if (key == "tap") values.tap = false;
            else if (key == "scroll") values.scroll = false;
            else if (key == "natural") values.natural = false;
            else values.dwt = false;
        } else {
            std::cout << "{\"ok\": false, \"error\": " << jsonQuote("Use on or off for " + key) << "}\n";
            return 1;
        }
    }
    std::string error;
    if (!writeConf(values, error)) {
        std::cout << "{\"ok\": false, \"error\": "
                  << jsonQuote("Could not save the touchpad settings: " + error) << "}\n";
        return 1;
    }
    std::cout << "{\"ok\": true, \"settings\": " << jsonSettings(values)
              << ", \"note\": \"Touchpad settings saved. Log out and sign in again (or restart the computer) to use them.\"}\n";
    return 0;
}

static int cmdDefaults()
{
    if (geteuid() != 0 && PREFIX.empty()) {
        std::cout << "{\"ok\": false, \"error\": \"Administrator rights are needed to write the touchpad settings.\"}\n";
        return 1;
    }
    Values values;
    std::string error;
    if (!writeConf(values, error)) {
        std::cout << "{\"ok\": false, \"error\": " << jsonQuote("Could not write the touchpad settings: " + error) << "}\n";
        return 1;
    }
    std::cout << "{\"ok\": true, \"settings\": " << jsonSettings(values)
              << ", \"note\": \"Default touchpad settings written.\"}\n";
    return 0;
}

static std::string lastNonEmptyLine(const std::string &text)
{
    std::vector<std::string> lines;
    std::istringstream ss(text);
    std::string line;
    while (std::getline(ss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t a = line.find_first_not_of(" \t");
        size_t b = line.find_last_not_of(" \t");
        if (a != std::string::npos) lines.push_back(line.substr(a, b - a + 1));
    }
    return lines.empty() ? "" : lines.back();
}

static int runCommand(const std::vector<std::string> &args, int timeoutSec, std::string &output)
{
    int pipefd[2];
    if (pipe(pipefd) != 0) return -1;
    pid_t pid = fork();
    if (pid < 0) { close(pipefd[0]); close(pipefd[1]); return -1; }
    if (pid == 0) {
        close(pipefd[0]);
        dup2(pipefd[1], STDOUT_FILENO);
        dup2(pipefd[1], STDERR_FILENO);
        close(pipefd[1]);
        int devnull = open("/dev/null", O_RDONLY);
        if (devnull >= 0) { dup2(devnull, STDIN_FILENO); close(devnull); }
        std::vector<char *> argv;
        for (const std::string &a : args) argv.push_back(const_cast<char *>(a.c_str()));
        argv.push_back(nullptr);
        execvp(argv[0], argv.data());
        _exit(127);
    }
    close(pipefd[1]);
    fcntl(pipefd[0], F_SETFL, O_NONBLOCK);
    std::string out;
    int status = 0;
    time_t start = time(nullptr);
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
        if (time(nullptr) - start >= timeoutSec) {
            kill(pid, SIGKILL);
            waitpid(pid, &status, 0);
            close(pipefd[0]);
            output = "timed out";
            return -1;
        }
        usleep(20000);
    }
    close(pipefd[0]);
    output = out;
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return -WTERMSIG(status);
    return -1;
}

static int cmdFix()
{
    if (geteuid() != 0 && PREFIX.empty()) {
        if (isExecutableFile(ADMIN)) {
            execl(ADMIN, ADMIN, "/usr/local/bin/sabyos-touchpad", "fix", (char *)nullptr);
        }
        std::cout << "{\"ok\": false, \"error\": \"Administrator rights are needed to load touchpad modules.\"}\n";
        return 1;
    }
    std::vector<std::string> before = detectedTouchpads();
    std::string error;
    if (!writeConf(readConf(), error)) {
        std::cout << "{\"ok\": false, \"error\": "
                  << jsonQuote("Could not write " + CONF + ": " + error) << "}\n";
        return 1;
    }
    {
        size_t slash = MODULES_LOAD_CONF.rfind('/');
        std::string dir = slash == std::string::npos ? "" : MODULES_LOAD_CONF.substr(0, slash);
        if (!dir.empty()) {
            std::string cur;
            for (size_t i = 0; i < dir.size(); ++i) {
                if (dir[i] == '/' && i > 0) { cur = dir.substr(0, i); mkdir(cur.c_str(), 0755); }
            }
            mkdir(dir.c_str(), 0755);
        }
        std::string current;
        readFile(MODULES_LOAD_CONF, current);
        if (current != MODULES_LOAD_TEXT) {
            std::ofstream fh(MODULES_LOAD_CONF, std::ios::binary | std::ios::trunc);
            if (fh) {
                fh << MODULES_LOAD_TEXT;
                fh.close();
                chmod(MODULES_LOAD_CONF.c_str(), 0644);
            }
        }
    }
    std::string modprobe;
    for (const char *cand : {"/usr/sbin/modprobe", "/sbin/modprobe"}) {
        std::string p = rootPath(cand);
        if (isExecutableFile(p)) { modprobe = PREFIX.empty() ? std::string(cand) : p; break; }
    }
    std::vector<std::string> loaded, errors;
    const char *noMod = std::getenv("SABYOS_TOUCHPAD_NO_MODPROBE");
    bool runMod = !modprobe.empty() && !(noMod && std::string(noMod) == "1");
    if (runMod) {
        for (const char *mod : FIX_MODULES) {
            std::string out;
            int rc = runCommand({modprobe, mod}, 20, out);
            if (rc == 0) {
                loaded.push_back(mod);
            } else if (rc == -1 && out == "timed out") {
                errors.push_back(std::string(mod) + ": timed out");
            } else {
                std::string last = lastNonEmptyLine(out);
                if (last.empty()) last = "rc=" + std::to_string(rc);
                errors.push_back(std::string(mod) + ": " + last);
            }
        }
    }
    (void)runMod;
    std::vector<std::string> after = detectedTouchpads();
    std::string note;
    if (!after.empty()) {
        std::string joined;
        for (size_t i = 0; i < after.size(); ++i) { if (i) joined += ", "; joined += after[i]; }
        note = "Touchpad found: " + joined +
               ". If tapping or scrolling does not work, log out and sign in again to load the Xorg libinput settings.";
    } else if (!before.empty()) {
        note = "Touchpad was detected before the reload.";
    } else {
        note = "No touchpad is visible to the kernel. Run 'sabyos-touchpad report' and check that the touchpad is enabled in the BIOS. Some laptops need a reboot after the modules are loaded for the first time.";
    }
    std::cout << "{\"ok\": true, \"touchpads_before\": " << jsonList(before)
              << ", \"touchpads_after\": " << jsonList(after)
              << ", \"touchpad\": " << jsonBool(!after.empty())
              << ", \"loaded\": " << jsonList(loaded)
              << ", \"errors\": " << jsonList(errors)
              << ", \"config\": " << jsonQuote(CONF)
              << ", \"modules_config\": " << jsonQuote(MODULES_LOAD_CONF)
              << ", \"libinput\": " << jsonBool(libinputPresent())
              << ", \"note\": " << jsonQuote(note) << "}\n";
    return 0;
}

static bool matchesRegexWord(const std::string &line, const char *const *words, size_t n)
{
    std::string low = lower(line);
    for (size_t i = 0; i < n; ++i)
        if (low.find(words[i]) != std::string::npos) return true;
    return false;
}

static std::vector<std::string> splitLines(const std::string &text)
{
    std::vector<std::string> out;
    std::istringstream ss(text);
    std::string line;
    while (std::getline(ss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        out.push_back(line);
    }
    return out;
}

static int cmdReport()
{
    std::vector<std::string> lines;
    lines.push_back("Touchpad report");
    std::vector<std::string> pads = detectedTouchpads();
    {
        std::string j;
        for (size_t i = 0; i < pads.size(); ++i) { if (i) j += ", "; j += pads[i]; }
        lines.push_back("  touchpads detected: " + (j.empty() ? "NONE" : j));
    }
    lines.push_back(std::string("  libinput Xorg driver present: ") + (libinputPresent() ? "yes" : "no"));
    std::vector<std::string> loaded = loadedModules();
    {
        std::string j;
        for (const char *m : WATCH_MODULES) {
            if (contains(loaded, m)) { if (!j.empty()) j += ", "; j += m; }
        }
        lines.push_back("  loaded modules: " + (j.empty() ? "none of the touchpad modules" : j));
    }
    lines.push_back("  config file: " + CONF + (isRegular(CONF) ? " (present)" : " (MISSING)"));
    Values vals = readConf();
    lines.push_back(std::string("  settings: tap=") + (vals.tap ? "on" : "off") +
                    " scroll=" + (vals.scroll ? "on" : "off") +
                    " natural=" + (vals.natural ? "on" : "off") +
                    " dwt=" + (vals.dwt ? "on" : "off"));
    lines.push_back("  modules-load file: " + MODULES_LOAD_CONF +
                    (isRegular(MODULES_LOAD_CONF) ? " (present)" : " (missing)"));
    std::vector<InputBlock> blocks = inputBlocks();
    std::vector<InputBlock> interesting;
    for (const InputBlock &b : blocks) {
        std::string hl = lower(b.handlers);
        if (hl.find("mouse") != std::string::npos || b.abs ||
            containsAny(lower(b.name), {"touchpad", "trackpad", "glidepoint"}))
            interesting.push_back(b);
    }
    if (!interesting.empty()) {
        lines.push_back("  input devices with mouse/absolute axes:");
        size_t n = std::min<size_t>(10, interesting.size());
        for (size_t i = 0; i < n; ++i) {
            const InputBlock &b = interesting[i];
            lines.push_back("    - " + (b.name.empty() ? "?" : b.name) + " [" +
                            (b.handlers.empty() ? "?" : b.handlers) + "]" +
                            (b.abs ? " (abs)" : ""));
        }
    } else {
        lines.push_back("  input devices: no mouse or touchpad style device found in " + PROC_INPUT);
    }
    const char *diag = std::getenv("SABYOS_DIAG_SYS");
    bool diagnostics = PREFIX.empty() || (diag && std::string(diag) == "1");
    if (diagnostics) {
        std::string i2cDir = rootPath("/sys/bus/i2c/devices");
        std::string joined;
        int count = 0;
        for (const std::string &entry : listDirSorted(i2cDir)) {
            if (count >= 10) break;
            if (entry.rfind("i2c-", 0) != 0 || entry.find(':') == std::string::npos) continue;
            std::string nm;
            readFile(i2cDir + "/" + entry + "/name", nm);
            nm = trim(nm);
            std::string item = nm.empty() ? entry : entry + " (" + nm + ")";
            if (!joined.empty()) joined += ", ";
            joined += item;
            ++count;
        }
        lines.push_back("  I2C client devices: " + (joined.empty() ? "none" : joined));
        std::string acpiDir = rootPath("/sys/bus/acpi/devices");
        joined.clear();
        count = 0;
        for (const std::string &entry : listDirSorted(acpiDir)) {
            if (count >= 12) break;
            std::string up = entry;
            for (char &c : up) c = (char)std::toupper((unsigned char)c);
            bool match = false;
            for (const char *p : {"SYNA", "ELAN", "FTC", "FTE", "GDX", "GXTP", "PNP0C50", "MSFT", "CYAP", "NXP"})
                if (up.rfind(p, 0) == 0) { match = true; break; }
            if (!match) continue;
            if (!joined.empty()) joined += ", ";
            joined += entry;
            ++count;
        }
        lines.push_back("  ACPI touchpad-style devices: " + (joined.empty() ? "none" : joined));
        std::string out;
        int rc = runCommand({"dmesg"}, 10, out);
        if (rc >= 0) {
            const char *pat[] = {"i2c", "hid", "touchpad", "trackpad", "elan", "synaptics", "psmouse", "input:"};
            std::vector<std::string> hits;
            for (const std::string &ln : splitLines(out)) {
                if (matchesRegexWord(ln, pat, sizeof(pat) / sizeof(pat[0])))
                    hits.push_back(trim(ln));
            }
            if (hits.size() > 10) hits.erase(hits.begin(), hits.end() - 10);
            lines.push_back("  dmesg (last touchpad lines):");
            if (hits.empty()) lines.push_back("    (no matching lines)");
            else for (const std::string &h : hits) lines.push_back("    " + h);
        }
        std::vector<std::string> xlogs;
        xlogs.push_back(rootPath("/var/log/Xorg.0.log"));
        std::string homeRoot = rootPath("/home");
        for (const std::string &user : listDirSorted(homeRoot)) {
            std::string p = homeRoot + "/" + user + "/.local/share/xorg/Xorg.0.log";
            if (isRegular(p)) xlogs.push_back(p);
        }
        for (const std::string &xlog : xlogs) {
            std::string text;
            if (!readFile(xlog, text) || text.empty()) continue;
            const char *pat[] = {"touchpad", "trackpad", "libinput", "synaptics", "elan", "i2c", "psmouse", "mouse"};
            std::vector<std::string> hits;
            for (const std::string &ln : splitLines(text)) {
                if (matchesRegexWord(ln, pat, sizeof(pat) / sizeof(pat[0])))
                    hits.push_back(trim(ln));
            }
            if (hits.size() > 8) hits.erase(hits.begin(), hits.end() - 8);
            lines.push_back("  " + xlog + ":");
            if (hits.empty()) lines.push_back("    (no matching lines)");
            else for (const std::string &h : hits) lines.push_back("    " + h);
            break;
        }
    }
    for (size_t i = 0; i < lines.size(); ++i)
        std::cout << lines[i] << (i + 1 == lines.size() ? "\n" : "\n");
    return 0;
}

int main(int argc, char **argv)
{
    const char *root = std::getenv("SABYOS_ROOT");
    PREFIX = root ? root : "";
    while (!PREFIX.empty() && PREFIX.back() == '/') PREFIX.pop_back();
    CONF = rootPath("/etc/X11/xorg.conf.d/50-sabyos-touchpad.conf");
    PROC_INPUT = envOr("SABYOS_INPUT_DEVICES", rootPath("/proc/bus/input/devices"));
    PROC_MODULES = envOr("SABYOS_PROC_MODULES", rootPath("/proc/modules"));
    MODULES_LOAD_CONF = rootPath("/etc/modules-load.d/sabyos-touchpad.conf");

    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) args.push_back(argv[i]);
    if (args.empty()) {
        std::cout << DOC << "\n";
        return 2;
    }
    const std::string &cmd = args[0];
    if (cmd == "status") return cmdStatus();
    if (cmd == "set") return cmdSet(std::vector<std::string>(args.begin() + 1, args.end()));
    if (cmd == "defaults") return cmdDefaults();
    if (cmd == "fix") return cmdFix();
    if (cmd == "report") return cmdReport();
    if (cmd == "help" || cmd == "-h" || cmd == "--help") {
        std::cout << DOC << "\n";
        return 0;
    }
    std::cout << DOC << "\n";
    return 2;
}

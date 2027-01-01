// sabyOS fingerprint reader helper (C++17, no Python).
// Ported from the Python helper. Uses sysfs, busctl, fprintd-enroll/delete,
// PAM files and optional apt installs. SABYOS_ROOT is used by host tests.
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <poll.h>
#include <pwd.h>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

using namespace std;

static const vector<string> FINGERS = {
    "right-index-finger", "left-index-finger",
    "right-middle-finger", "left-middle-finger",
    "right-ring-finger", "left-ring-finger",
    "right-little-finger", "left-little-finger",
    "right-thumb", "left-thumb",
};

static const map<string, string> FP_USB_VENDORS = {
    {"04f3", "ELAN"}, {"06cb", "Synaptics"}, {"27c6", "Goodix"},
    {"10a5", "FPC"}, {"1c7a", "EgisTec"}, {"2808", "FocalTech"},
    {"138a", "Validity"}, {"147e", "UPEK"}, {"08ff", "AuthenTec"},
    {"0483", "STMicroelectronics"},
};

static const set<string> ELANSPI_V5_PIDS = {"3057", "3087", "30c6", "3134",
                                             "3148", "30b2", "309f", "241f"};
static const set<string> ELANSPI_V10_PIDS = {
    "3057", "3087", "30c6", "3134", "3148", "30b2", "309f", "241f",
    "2766", "3128"};
static const map<string, string> HID_BUS_NAMES = {
    {"0003", "usb"}, {"0005", "bluetooth"}, {"0018", "i2c"},
    {"001c", "spi"}, {"0011", "virtual"}};

static const string MARK_BEGIN = "# sabyOS fingerprint begin";
static const string MARK_END = "# sabyOS fingerprint end";
static const string KDE_PAM_DEFAULT_MARK = "# sabyOS KDE lock screen PAM (password)";

static string PREFIX;  // SABYOS_ROOT without trailing slash

static string rootPath(const string &p) { return PREFIX + p; }

static string pamDir() { return rootPath("/etc/pam.d"); }
static string sddmPam() { return pamDir() + "/sddm"; }
static string sudoPam() { return pamDir() + "/sudo"; }
static string kdePam() { return pamDir() + "/kde"; }

static const char *HELP_TEXT =
    "sabyOS fingerprint reader helper.\n"
    "\n"
    "Usage:\n"
    "  sabyos-fingerprint status\n"
    "      JSON: reader, fingerprint hardware, saved fingerprints and sign-in\n"
    "      setting. Hardware that fprintd/libfprint does not support is listed too:\n"
    "      USB readers in usb_readers, and built-in readers that are not on USB\n"
    "      (SPI / eSPI / I2C, for example an ELAN sensor in the touchpad) in\n"
    "      builtin_readers. Both lists are also in the combined hardware list.\n"
    "  sabyos-fingerprint detect\n"
    "      JSON diagnostic for built-in readers: SPI, HID, I2C and ACPI devices,\n"
    "      ELAN touchpad model, libfprint support and hints. Run it when a built-in\n"
    "      reader is not found.\n"
    "  sudo sabyos-fingerprint prepare\n"
    "      Bind an ELAN SPI touchpad fingerprint sensor (ELAN7001/ELAN70A1) to the\n"
    "      spidev driver, restart fprintd and show the result.\n"
    "  sudo sabyos-fingerprint enroll FINGER [USER]\n"
    "      Add a fingerprint and turn on fingerprint sign-in.\n"
    "  sudo sabyos-fingerprint delete FINGER|all [USER]\n"
    "      Remove one fingerprint or all fingerprints. Sign-in turns off when no\n"
    "      fingerprint is left.\n"
    "  sudo sabyos-fingerprint login on|off\n"
    "      Use the fingerprint reader for the login screen (SDDM), the KDE lock\n"
    "      screen and sudo. Password sign-in keeps working:\n"
    "        - login screen / lock screen: type your password, or press Enter\n"
    "          with an empty password and then touch the reader;\n"
    "        - sudo: type your password, or press Enter with no password and\n"
    "          then touch the reader.\n"
    "  sudo sabyos-fingerprint install-support\n"
    "      Install fprintd and libpam-fprintd from Debian (installed systems).\n"
    "  sudo sabyos-fingerprint install-wip-driver\n"
    "      Experimental: build the work-in-progress libfprint FocalTech FT9362\n"
    "      driver (libfprint merge request !588) for the USB reader 2808:c652.\n"
    "      Needs Internet and build packages. It can be removed again by deleting\n"
    "      /usr/local/lib/x86_64-linux-gnu/libfprint-2* and the file\n"
    "      /etc/ld.so.conf.d/sabyos-libfprint-wip.conf, then running ldconfig and\n"
    "      restarting fprintd.\n"
    "\n"
    "Fingers: right-index-finger, left-index-finger, right-middle-finger,\n"
    "left-middle-finger, right-ring-finger, left-ring-finger,\n"
    "right-little-finger, left-little-finger, right-thumb, left-thumb.\n"
    "SABYOS_ROOT is used by host tests only.";

// ---------------------------------------------------------------------------
// JSON helpers
// ---------------------------------------------------------------------------
static string jsonStr(const string &s) {
    string o = "\"";
    for (unsigned char c : s) {
        switch (c) {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\b': o += "\\b"; break;
            case '\f': o += "\\f"; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\t': o += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    snprintf(buf, sizeof(buf), "\\u%04x", c);
                    o += buf;
                } else {
                    o += (char)c;
                }
        }
    }
    o += "\"";
    return o;
}

static string jBool(bool b) { return b ? "true" : "false"; }

static string jArr(const vector<string> &items) {
    string o = "[";
    for (size_t i = 0; i < items.size(); ++i) {
        if (i) o += ", ";
        o += items[i];
    }
    o += "]";
    return o;
}

static string jArrStr(const vector<string> &items) {
    vector<string> q;
    for (const string &s : items) q.push_back(jsonStr(s));
    return jArr(q);
}

static string jObj(const vector<pair<string, string>> &kv) {
    string o = "{";
    for (size_t i = 0; i < kv.size(); ++i) {
        if (i) o += ", ";
        o += jsonStr(kv[i].first) + ": " + kv[i].second;
    }
    o += "}";
    return o;
}

static void emit(const string &json) {
    cout << json << "\n";
    cout.flush();
}

static string lowerStr(string s) {
    for (char &c : s) c = (char)tolower((unsigned char)c);
    return s;
}

static string trimStr(const string &s) {
    size_t a = 0, b = s.size();
    while (a < b && isspace((unsigned char)s[a])) ++a;
    while (b > a && isspace((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}

static string baseName(const string &p) {
    size_t slash = p.find_last_of('/');
    return slash == string::npos ? p : p.substr(slash + 1);
}

// ---------------------------------------------------------------------------
// Files and sysfs
// ---------------------------------------------------------------------------
static string readText(const string &path) {
    ifstream f(path, ios::in | ios::binary);
    if (!f) return "";
    ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

static optional<string> readTextOpt(const string &path) {
    ifstream f(path, ios::in | ios::binary);
    if (!f) return nullopt;
    ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

static string sysfsText(const string &path) { return trimStr(readText(path)); }

static bool isDir(const string &p) {
    struct stat st;
    return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

static bool isFile(const string &p) {
    struct stat st;
    return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

static bool existsPath(const string &p) {
    struct stat st;
    return stat(p.c_str(), &st) == 0;
}

static bool canExec(const string &p) {
    struct stat st;
    if (stat(p.c_str(), &st) != 0) return false;
    if (!S_ISREG(st.st_mode)) return false;
    return access(p.c_str(), X_OK) == 0;
}

static vector<string> listDirSorted(const string &base) {
    vector<string> out;
    DIR *d = opendir(base.c_str());
    if (!d) return out;
    while (struct dirent *e = readdir(d)) {
        string n = e->d_name;
        if (n == "." || n == "..") continue;
        out.push_back(n);
    }
    closedir(d);
    sort(out.begin(), out.end());
    return out;
}

static string readLinkBase(const string &path) {
    char buf[4096];
    ssize_t n = readlink(path.c_str(), buf, sizeof(buf) - 1);
    if (n <= 0) return "";
    buf[n] = '\0';
    return baseName(string(buf));
}

static string errnoStr(int err, const string &path) {
    return "[Errno " + to_string(err) + "] " + strerror(err) + ": '" + path + "'";
}

static bool writeTextFile(const string &path, const string &text, int defaultMode,
                          string *errOut = nullptr) {
    string folder = path;
    size_t slash = folder.find_last_of('/');
    if (slash != string::npos && slash > 0) folder = folder.substr(0, slash);
    else folder.clear();
    if (!folder.empty()) {
        // mkdir -p
        string cur;
        size_t i = 0;
        if (folder[0] == '/') { cur = "/"; i = 1; }
        while (i <= folder.size()) {
            size_t j = folder.find('/', i);
            if (j == string::npos) j = folder.size();
            string part = folder.substr(i, j - i);
            if (!part.empty()) {
                if (!cur.empty() && cur.back() != '/') cur += "/";
                cur += part;
                if (mkdir(cur.c_str(), 0755) != 0 && errno != EEXIST) {
                    if (errOut) *errOut = errnoStr(errno, cur);
                    return false;
                }
            }
            i = j + 1;
        }
    }
    int mode = defaultMode;
    struct stat st;
    if (stat(path.c_str(), &st) == 0) mode = st.st_mode & 07777;
    string tmp = path + ".sabyos-fp.tmp";
    int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, mode);
    if (fd < 0) {
        if (errOut) *errOut = errnoStr(errno, tmp);
        return false;
    }
    size_t off = 0;
    while (off < text.size()) {
        ssize_t w = write(fd, text.data() + off, text.size() - off);
        if (w < 0) {
            if (errno == EINTR) continue;
            int e = errno;
            close(fd);
            unlink(tmp.c_str());
            if (errOut) *errOut = errnoStr(e, tmp);
            return false;
        }
        off += (size_t)w;
    }
    if (fchmod(fd, mode) != 0) {
        // keep going, like chmod best effort
    }
    close(fd);
    if (rename(tmp.c_str(), path.c_str()) != 0) {
        int e = errno;
        unlink(tmp.c_str());
        if (errOut) *errOut = errnoStr(e, path);
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Running commands
// ---------------------------------------------------------------------------
struct RunResult {
    int code = -1;
    string out;
};

static RunResult runCmd(const vector<string> &args, int timeoutSec,
                        const map<string, string> &envExtra = {}) {
    RunResult res;
    if (args.empty()) return res;
    int pfd[2];
    if (pipe(pfd) != 0) {
        res.code = -1;
        res.out = strerror(errno);
        return res;
    }
    pid_t pid = fork();
    if (pid < 0) {
        res.code = -1;
        res.out = strerror(errno);
        close(pfd[0]);
        close(pfd[1]);
        return res;
    }
    if (pid == 0) {
        dup2(pfd[1], 1);
        dup2(pfd[1], 2);
        close(pfd[0]);
        close(pfd[1]);
        for (const auto &kv : envExtra)
            setenv(kv.first.c_str(), kv.second.c_str(), 1);
        vector<char *> argv;
        argv.reserve(args.size() + 1);
        for (const string &a : args) argv.push_back(const_cast<char *>(a.c_str()));
        argv.push_back(nullptr);
        execvp(argv[0], argv.data());
        _exit(127);
    }
    close(pfd[1]);
    auto deadline = chrono::steady_clock::now() + chrono::seconds(timeoutSec);
    bool timedOut = false;
    bool exited = false;
    int status = 0;
    char buf[8192];
    while (true) {
        auto now = chrono::steady_clock::now();
        if (!timedOut && now >= deadline) {
            timedOut = true;
            kill(pid, SIGKILL);
        }
        int waitMs = 50;
        if (!timedOut) {
            long long remain = chrono::duration_cast<chrono::milliseconds>(deadline - now).count();
            if (remain < 0) remain = 0;
            if (remain < waitMs) waitMs = (int)remain;
        }
        struct pollfd p = {pfd[0], POLLIN, 0};
        int pr = poll(&p, 1, waitMs);
        if (pr > 0) {
            ssize_t n = read(pfd[0], buf, sizeof(buf));
            if (n > 0) res.out.append(buf, (size_t)n);
            else if (n == 0) {
                // EOF
            } else if (errno != EINTR) {
                // ignore
            }
        }
        if (!exited) {
            pid_t w = waitpid(pid, &status, WNOHANG);
            if (w == pid) exited = true;
            else if (w < 0 && errno != EINTR) exited = true;
        }
        if (exited) {
            // drain remaining output
            fcntl(pfd[0], F_SETFL, O_NONBLOCK);
            while (true) {
                ssize_t n = read(pfd[0], buf, sizeof(buf));
                if (n > 0) res.out.append(buf, (size_t)n);
                else break;
            }
            break;
        }
        if (timedOut && exited) break;
        if (timedOut) {
            // keep waiting for kill to complete, bounded
            static int spins = 0;
            (void)spins;
        }
    }
    close(pfd[0]);
    if (timedOut) {
        kill(pid, SIGKILL);
        waitpid(pid, &status, 0);
        res.code = -1;
        res.out = "The command took too long.";
        return res;
    }
    if (WIFEXITED(status)) res.code = WEXITSTATUS(status);
    else if (WIFSIGNALED(status)) res.code = -1;
    else res.code = -1;
    return res;
}

static string cleanOutput(const string &text) {
    vector<string> lines;
    istringstream in(text);
    string raw;
    while (getline(in, raw)) {
        string line = trimStr(raw);
        if (line.empty()) continue;
        if (line.rfind("$ ", 0) == 0 || line.rfind("(exit code", 0) == 0) continue;
        lines.push_back(line);
    }
    string out;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i) out += "\n";
        out += lines[i];
    }
    return out;
}

static string currentUser() {
    const char *sudoUser = getenv("SUDO_USER");
    string su = sudoUser ? trimStr(sudoUser) : "";
    if (!su.empty() && su != "root") return su;
    struct passwd *pw = getpwuid(geteuid());
    if (pw && pw->pw_name) return pw->pw_name;
    const char *user = getenv("USER");
    return (user && *user) ? user : "user";
}

// ---------------------------------------------------------------------------
// Hardware scans
// ---------------------------------------------------------------------------
static string fpAcpiKind(const string &acpiId) {
    string a = acpiId;
    for (char &c : a) c = (char)toupper((unsigned char)c);
    if (a == "ELAN7001" || a == "ELAN70A1") return "elan-spi";
    if (regex_match(a, regex("ELAN7[0-9A-F]{3}"))) return "elan-spi-unknown";
    if (regex_match(a, regex("GXFP[0-9A-F]{4}"))) return "goodix";
    if (regex_match(a, regex("SYNA8[0-9A-F]{3}"))) return "synaptics";
    return "";
}

static bool isHex4(const string &s) {
    if (s.size() != 4) return false;
    for (char c : s)
        if (!isxdigit((unsigned char)c)) return false;
    return true;
}

struct UsbReader {
    string id, name, vendor, product;
};

struct HidDev {
    string entry, bus, vid, pid, name, driver;
};

struct InputDev {
    string bus, vid, pid, name;
};

struct SpiDev {
    string entry, acpi_id, driver, modalias;
    bool bound = false;
};

struct AcpiDev {
    string entry, id;
};

struct Touchpad {
    string id, pid, name, bus, source;
};

struct BuiltinReader {
    string name, vendor, product, bus;
    string acpi_id, hw_id, entry, touchpad_id, driver, kind, note, support;
    bool built_in = true, driver_ready = false;
    int supported = -1; // -1 unknown, 0 false, 1 true
};

struct Scan {
    vector<SpiDev> spi;
    vector<HidDev> hid;
    vector<InputDev> input;
    vector<AcpiDev> acpi;
    vector<Touchpad> touchpads;
    vector<BuiltinReader> builtin;
};

static vector<UsbReader> usbFingerprintReaders() {
    vector<UsbReader> found;
    const char *envBase = getenv("SABYOS_USB_DEVICES");
    string base = (envBase && *envBase) ? string(envBase)
                                        : rootPath("/sys/bus/usb/devices");
    vector<string> entries = listDirSorted(base);
    set<string> seen;
    for (const string &entry : entries) {
        string folder = base + "/" + entry;
        if (!isDir(folder)) continue;
        string vid = lowerStr(sysfsText(folder + "/idVendor"));
        string pid = lowerStr(sysfsText(folder + "/idProduct"));
        if (!isHex4(vid) || !isHex4(pid)) continue;
        string product = sysfsText(folder + "/product");
        string manufacturer = sysfsText(folder + "/manufacturer");
        vector<string> ifaceTexts;
        for (const string &other : entries) {
            if (other.rfind(entry + ":", 0) == 0 && isDir(base + "/" + other)) {
                string it = sysfsText(base + "/" + other + "/interface");
                if (!it.empty()) ifaceTexts.push_back(it);
            }
        }
        string ifaceText;
        for (size_t i = 0; i < ifaceTexts.size(); ++i) {
            if (i) ifaceText += " ";
            ifaceText += ifaceTexts[i];
        }
        string text = lowerStr(product + " " + manufacturer + " " + ifaceText);
        auto vit = FP_USB_VENDORS.find(vid);
        string vendor = vit == FP_USB_VENDORS.end() ? "" : vit->second;
        bool byName = text.find("fingerprint") != string::npos ||
                      text.find("biometric") != string::npos ||
                      text.find("fpc sensor") != string::npos;
        string trimmed = trimStr(text);
        bool bad = trimmed == "hub";
        for (const char *w : {"touchpad", "touch pad", "trackpad", "mouse",
                              "keyboard", "receiver", " hub"}) {
            if (text.find(w) != string::npos) bad = true;
        }
        if (!byName && bad) continue;
        bool byId = (vid == "04f3" && pid.rfind("0c", 0) == 0) ||
                    (vid == "06cb" && (pid.rfind("00", 0) == 0 || pid.rfind("01", 0) == 0)) ||
                    vid == "10a5" || vid == "1c7a";
        if (!byName && !byId) continue;
        string devId = vid + ":" + pid;
        if (seen.count(devId)) continue;
        seen.insert(devId);
        string name;
        if (!product.empty()) name = product;
        else if (!vendor.empty() || !manufacturer.empty())
            name = (vendor.empty() ? manufacturer : vendor) + " fingerprint reader";
        else
            name = "Fingerprint reader";
        if (!manufacturer.empty() && !product.empty() &&
            lowerStr(product).find(lowerStr(manufacturer)) == string::npos)
            name = product + " (" + manufacturer + ")";
        UsbReader r;
        r.id = devId;
        r.name = name;
        r.vendor = !vendor.empty() ? vendor : (!manufacturer.empty() ? manufacturer : vid);
        r.product = !product.empty() ? product : pid;
        found.push_back(r);
    }
    return found;
}

static vector<HidDev> hidDevices() {
    vector<HidDev> out;
    const char *envBase = getenv("SABYOS_HID_DEVICES");
    string base = (envBase && *envBase) ? string(envBase)
                                        : rootPath("/sys/bus/hid/devices");
    for (const string &entry : listDirSorted(base)) {
        string folder = base + "/" + entry;
        if (!isDir(folder)) continue;
        string uevent = sysfsText(folder + "/uevent");
        string modalias = sysfsText(folder + "/modalias");
        string name, bus, vid, pid;
        istringstream ue(uevent);
        string line;
        while (getline(ue, line)) {
            if (line.rfind("HID_NAME=", 0) == 0) {
                name = trimStr(line.substr(9));
            } else if (line.rfind("HID_ID=", 0) == 0) {
                string val = trimStr(line.substr(7));
                vector<string> parts;
                stringstream ps(val);
                string p;
                while (getline(ps, p, ':')) parts.push_back(p);
                if (parts.size() == 3) {
                    bus = lowerStr(parts[0]);
                    vid = lowerStr(parts[1].size() > 4 ? parts[1].substr(parts[1].size() - 4) : parts[1]);
                    pid = lowerStr(parts[2].size() > 4 ? parts[2].substr(parts[2].size() - 4) : parts[2]);
                }
            }
        }
        if ((vid.empty() || pid.empty()) && !modalias.empty()) {
            smatch m;
            if (regex_search(modalias, m,
                             regex("b([0-9a-fA-F]{4}).*v([0-9a-fA-F]{8})p([0-9a-fA-F]{8})"))) {
                bus = lowerStr(m[1].str());
                string v = m[2].str(), p = m[3].str();
                vid = lowerStr(v.substr(v.size() - 4));
                pid = lowerStr(p.substr(p.size() - 4));
            }
        }
        if (vid.empty() || pid.empty()) {
            smatch m;
            if (regex_search(entry, m,
                             regex("([0-9a-fA-F]{4}):([0-9a-fA-F]{4}):([0-9a-fA-F]{4})"))) {
                bus = lowerStr(m[1].str());
                vid = lowerStr(m[2].str());
                pid = lowerStr(m[3].str());
            }
        }
        if (!isHex4(vid) || !isHex4(pid)) continue;
        HidDev d;
        d.entry = entry;
        d.bus = bus;
        d.vid = vid;
        d.pid = pid;
        d.name = name;
        d.driver = readLinkBase(folder + "/driver");
        out.push_back(d);
    }
    return out;
}

static vector<InputDev> inputDevices() {
    vector<InputDev> out;
    const char *envBase = getenv("SABYOS_INPUT_DEVICES");
    string path = (envBase && *envBase) ? string(envBase)
                                        : rootPath("/proc/bus/input/devices");
    string text = sysfsText(path);
    if (text.empty()) return out;
    InputDev cur;
    bool hasCur = false, hasVid = false, hasPid = false;
    vector<string> lines;
    {
        istringstream in(text);
        string line;
        while (getline(in, line)) lines.push_back(line);
        lines.push_back("");
    }
    for (const string &line : lines) {
        if (trimStr(line).empty()) {
            if (hasCur && hasVid && hasPid) out.push_back(cur);
            cur = InputDev();
            hasCur = hasVid = hasPid = false;
            continue;
        }
        if (line.rfind("I:", 0) == 0) {
            if (!hasCur) { cur = InputDev(); hasCur = true; }
            smatch m;
            if (regex_search(line, m,
                             regex("Bus=([0-9a-fA-F]+)\\s+Vendor=([0-9a-fA-F]+)\\s+Product=([0-9a-fA-F]+)"))) {
                auto pad4 = [](string s) {
                    string l = lowerStr(s);
                    while (l.size() < 4) l = "0" + l;
                    return l;
                };
                cur.bus = pad4(m[1].str());
                cur.vid = pad4(m[2].str());
                cur.pid = pad4(m[3].str());
                hasVid = true;
                hasPid = true;
            }
        } else if (line.rfind("N:", 0) == 0) {
            if (!hasCur) { cur = InputDev(); hasCur = true; }
            smatch m;
            if (regex_search(line, m, regex("Name=\"([^\"]*)\""))) cur.name = m[1].str();
        }
    }
    return out;
}

static vector<SpiDev> spiDevices() {
    vector<SpiDev> out;
    const char *envBase = getenv("SABYOS_SPI_DEVICES");
    string base = (envBase && *envBase) ? string(envBase)
                                        : rootPath("/sys/bus/spi/devices");
    for (const string &entry : listDirSorted(base)) {
        if (entry.rfind("spi-", 0) != 0 || !isDir(base + "/" + entry)) continue;
        string tail = entry.substr(4);
        string acpiId = tail;
        size_t colon = tail.find_last_of(':');
        if (colon != string::npos) acpiId = tail.substr(0, colon);
        for (char &c : acpiId) c = (char)toupper((unsigned char)c);
        string folder = base + "/" + entry;
        string modalias = sysfsText(folder + "/modalias");
        if (modalias.rfind("acpi:", 0) == 0) {
            size_t first = modalias.find(':');
            size_t second = modalias.find(':', first + 1);
            string mod = (second == string::npos) ? modalias.substr(first + 1)
                                                  : modalias.substr(first + 1, second - first - 1);
            for (char &c : mod) c = (char)toupper((unsigned char)c);
            if (!mod.empty()) acpiId = mod;
        }
        SpiDev d;
        d.entry = entry;
        d.acpi_id = acpiId;
        d.driver = readLinkBase(folder + "/driver");
        d.bound = !d.driver.empty();
        d.modalias = modalias;
        out.push_back(d);
    }
    return out;
}

static vector<AcpiDev> acpiDevices() {
    vector<AcpiDev> out;
    const char *envBase = getenv("SABYOS_ACPI_DEVICES");
    string base = (envBase && *envBase) ? string(envBase)
                                        : rootPath("/sys/bus/acpi/devices");
    set<string> seen;
    for (const string &entry : listDirSorted(base)) {
        string acpiId = entry;
        size_t colon = entry.find_last_of(':');
        if (colon != string::npos) acpiId = entry.substr(0, colon);
        for (char &c : acpiId) c = (char)toupper((unsigned char)c);
        if (fpAcpiKind(acpiId).empty() || seen.count(acpiId)) continue;
        if (!isDir(base + "/" + entry)) continue;
        seen.insert(acpiId);
        AcpiDev d;
        d.entry = entry;
        d.id = acpiId;
        out.push_back(d);
    }
    return out;
}

static Scan scanBuiltin() {
    Scan s;
    s.spi = spiDevices();
    s.hid = hidDevices();
    s.input = inputDevices();
    s.acpi = acpiDevices();

    set<string> tpSeen;
    auto addTp = [&](const string &src, const string &nameRaw, const string &vid,
                     const string &pid, const string &busRaw, bool isHid) {
        string name = lowerStr(nameRaw);
        if (vid != "04f3") return;
        bool isTp = name.find("touchpad") != string::npos ||
                    name.find("touch pad") != string::npos ||
                    name.find("trackpad") != string::npos ||
                    (isHid && (busRaw == "0018" || busRaw == "001c"));
        if (!isTp) return;
        string tid = "04f3:" + pid;
        if (tpSeen.count(tid)) return;
        tpSeen.insert(tid);
        Touchpad tp;
        tp.id = tid;
        tp.pid = pid;
        tp.name = !nameRaw.empty() ? nameRaw : tid;
        auto it = HID_BUS_NAMES.find(busRaw);
        tp.bus = it == HID_BUS_NAMES.end() ? busRaw : it->second;
        tp.source = src;
        s.touchpads.push_back(tp);
    };
    for (const HidDev &d : s.hid) addTp("hid", d.name, d.vid, d.pid, d.bus, true);
    for (const InputDev &d : s.input) addTp("input", d.name, d.vid, d.pid, d.bus, false);

    auto pickTouchpad = [&]() -> const Touchpad * {
        for (const Touchpad &tp : s.touchpads)
            if (tp.bus == "spi" || tp.bus == "i2c") return &tp;
        return s.touchpads.empty() ? nullptr : &s.touchpads[0];
    };

    set<string> seenHw, coveredAcpi;
    for (const SpiDev &d : s.spi) {
        string aid = d.acpi_id;
        string kind = fpAcpiKind(aid);
        if (kind.empty()) continue;
        coveredAcpi.insert(aid);
        const Touchpad *tp = nullptr;
        if (kind.rfind("elan", 0) == 0) tp = pickTouchpad();
        string tpId = tp ? tp->id : "";
        string tpPid = tp ? tp->pid : "";
        int supported = -1;
        string note;
        string acpiUpper = aid;
        for (char &c : acpiUpper) c = (char)toupper((unsigned char)c);
        if (kind == "elan-spi") {
            if (tpId.empty()) {
                note = "ELAN SPI fingerprint sensor found. The companion ELAN touchpad was not "
                       "found in the HID/input lists, so support cannot be checked; run "
                       "'sudo sabyos-fingerprint prepare' and try again.";
            } else if (ELANSPI_V5_PIDS.count(tpPid)) {
                supported = 1;
                note = "Supported by libfprint 1.94.5 (elanspi driver, touchpad " + tpId + "). "
                       "The sensor needs the spidev driver and fprintd.";
            } else if (ELANSPI_V10_PIDS.count(tpPid)) {
                supported = 0;
                note = "Touchpad " + tpId + " needs libfprint 1.94.10 or newer; the libfprint 1.94.5 "
                       "in sabyOS 1.6.0 does not list it yet.";
            } else {
                supported = 0;
                note = "Touchpad " + tpId + " is not in the libfprint 1.94.5 elanspi list, so the "
                       "sensor model is not supported yet.";
            }
        } else if (kind == "goodix") {
            supported = 0;
            note = "Goodix SPI fingerprint sensor. libfprint 1.94.5 has no driver for it "
                   "(it needs a separate Goodix driver).";
        } else if (kind == "synaptics") {
            supported = 0;
            note = "Synaptics SPI fingerprint sensor. libfprint 1.94.5 has no driver for it.";
        } else {
            supported = 0;
            note = "ELAN SPI device; libfprint 1.94.5 does not know this ACPI ID.";
        }
        BuiltinReader r;
        r.product = aid;
        r.acpi_id = aid;
        r.entry = d.entry;
        r.hw_id = "spi:" + d.entry;
        r.touchpad_id = tpId;
        r.driver = d.driver;
        r.driver_ready = d.bound;
        r.supported = supported;
        r.support = supported == 1 ? "supported" : (supported == 0 ? "unsupported" : "unknown");
        r.kind = kind;
        r.note = note;
        if (kind.rfind("elan", 0) == 0) {
            r.name = aid + " fingerprint sensor (built into the touchpad, SPI" +
                     (tpId.empty() ? "" : ", touchpad " + tpId) + ")";
            r.vendor = "ELAN";
            r.bus = "spi";
        } else if (kind == "goodix") {
            r.name = aid + " fingerprint sensor (Goodix, built in, SPI)";
            r.vendor = "Goodix";
            r.bus = "spi";
        } else {
            r.name = aid + " fingerprint sensor (Synaptics, built in, SPI)";
            r.vendor = "Synaptics";
            r.bus = "spi";
        }
        if (seenHw.count(r.hw_id)) continue;
        seenHw.insert(r.hw_id);
        s.builtin.push_back(r);
    }

    for (const AcpiDev &d : s.acpi) {
        string aid = d.id;
        if (coveredAcpi.count(aid)) continue;
        string kind = fpAcpiKind(aid);
        if (kind.empty()) continue;
        string hw = "acpi:" + aid;
        if (seenHw.count(hw)) continue;
        seenHw.insert(hw);
        BuiltinReader r;
        r.product = aid;
        r.acpi_id = aid;
        r.entry = d.entry;
        r.hw_id = hw;
        r.kind = kind;
        r.driver = "";
        r.driver_ready = false;
        r.supported = 0;
        r.support = "unsupported";
        if (kind.rfind("elan", 0) == 0) {
            r.vendor = "ELAN";
            r.name = aid + " fingerprint sensor (built into the touchpad, ACPI/SPI)";
            r.bus = "spi";
            r.note = "ELAN SPI fingerprint sensor is present in ACPI but has no SPI device "
                     "under /sys/bus/spi/devices yet. Run 'sudo sabyos-fingerprint prepare'.";
        } else if (kind == "goodix") {
            r.vendor = "Goodix";
            r.name = aid + " fingerprint sensor (Goodix, built in, ACPI/eSPI)";
            r.bus = (aid == "GXFP5130") ? "espi" : "acpi";
            r.note = "Goodix built-in fingerprint sensor. libfprint 1.94.5 has no driver "
                     "for it (it needs a separate Goodix driver).";
        } else {
            r.vendor = "Synaptics";
            r.name = aid + " fingerprint sensor (Synaptics, built in, ACPI)";
            r.bus = "acpi";
            r.note = "Synaptics built-in fingerprint sensor. libfprint 1.94.5 has no driver for it.";
        }
        s.builtin.push_back(r);
    }

    vector<UsbReader> usbReaders = usbFingerprintReaders();
    for (const HidDev &d : s.hid) {
        if (d.bus != "0018" && d.bus != "001c") continue;
        string nameL = lowerStr(d.name);
        bool looks = nameL.find("fingerprint") != string::npos ||
                     nameL.find("biometric") != string::npos ||
                     nameL.find("fpc sensor") != string::npos ||
                     d.vid == "10a5" || d.vid == "1c7a";
        if (!looks) continue;
        if (nameL.find("touchpad") != string::npos ||
            nameL.find("trackpad") != string::npos) continue;
        string hw = "hid:" + d.bus + ":" + d.vid + ":" + d.pid;
        if (seenHw.count(hw)) continue;
        string uid = d.vid + ":" + d.pid;
        bool onUsb = false;
        for (const UsbReader &u : usbReaders)
            if (u.id == uid) { onUsb = true; break; }
        if (onUsb) continue;
        seenHw.insert(hw);
        auto vit = FP_USB_VENDORS.find(d.vid);
        string vendor = vit == FP_USB_VENDORS.end() ? d.vid : vit->second;
        auto bit = HID_BUS_NAMES.find(d.bus);
        string bus = bit == HID_BUS_NAMES.end() ? d.bus : bit->second;
        string busUpper = bus;
        for (char &c : busUpper) c = (char)toupper((unsigned char)c);
        BuiltinReader r;
        r.name = !d.name.empty() ? d.name
                                 : (vendor + " fingerprint sensor (HID over " + busUpper + ")");
        r.vendor = vendor;
        r.product = d.pid;
        r.bus = bus;
        r.acpi_id = "";
        r.hw_id = hw;
        r.entry = d.entry;
        r.touchpad_id = "";
        r.driver = d.driver;
        r.driver_ready = false;
        r.supported = 0;
        r.support = "unsupported";
        r.kind = "hid";
        r.note = "HID fingerprint sensor on " + busUpper + ". Check the HID ID with 'lsusb' only if it also "
                 "has a USB function; libfprint 1.94.5 lists no matching driver.";
        s.builtin.push_back(r);
    }
    return s;
}

static vector<BuiltinReader> builtinFingerprintReaders() { return scanBuiltin().builtin; }

// ---------------------------------------------------------------------------
// Tool lookup, D-Bus and PAM
// ---------------------------------------------------------------------------
static string whichTool(const string &name, const vector<string> &fallbacks) {
    const char *pathEnv = getenv("PATH");
    string path = pathEnv ? pathEnv : "/usr/local/bin:/usr/bin:/bin";
    stringstream ps(path);
    string dir;
    while (getline(ps, dir, ':')) {
        if (dir.empty()) continue;
        string cand = dir + "/" + name;
        if (canExec(cand)) return cand;
    }
    for (const string &p : fallbacks) {
        for (const string &cand : {rootPath(p), p}) {
            if (canExec(cand)) return cand;
        }
    }
    return "";
}

static vector<string> supportMissing() {
    vector<string> missing;
    if (whichTool("fprintd-enroll", {"/usr/bin/fprintd-enroll"}).empty())
        missing.push_back("fprintd");
    bool pamFound = false;
    for (const string &p : {rootPath("/lib/x86_64-linux-gnu/security/pam_fprintd.so"),
                            rootPath("/usr/lib/x86_64-linux-gnu/security/pam_fprintd.so"),
                            string("/lib/x86_64-linux-gnu/security/pam_fprintd.so"),
                            string("/usr/lib/x86_64-linux-gnu/security/pam_fprintd.so")}) {
        if (isFile(p)) { pamFound = true; break; }
    }
    if (!pamFound) missing.push_back("libpam-fprintd");
    return missing;
}

static string busctlPath() {
    return whichTool("busctl", {"/usr/bin/busctl", "/bin/busctl"});
}

static vector<string> regexQuoted(const string &text, const string &pattern) {
    vector<string> out;
    regex re(pattern);
    for (sregex_iterator it(text.begin(), text.end(), re), end; it != end; ++it)
        out.push_back((*it)[1].str());
    return out;
}

static void deviceInfo(const string &user, vector<string> &paths,
                       vector<string> &names, vector<string> &prints, bool &answered) {
    paths.clear();
    names.clear();
    prints.clear();
    answered = false;
    string busctl = busctlPath();
    if (busctl.empty()) return;
    RunResult get = runCmd({busctl, "--system", "call", "net.reactivated.Fprint",
                            "/net/reactivated/Fprint/Manager",
                            "net.reactivated.Fprint.Manager", "GetDevices"}, 8);
    if (get.code != 0) return;
    answered = true;
    for (const string &m : regexQuoted(get.out, "\"(/[^\"]+)\"")) paths.push_back(m);
    for (const string &path : paths) {
        RunResult c2 = runCmd({busctl, "--system", "get-property", "net.reactivated.Fprint",
                               path, "net.reactivated.Fprint.Device", "name"}, 6);
        if (c2.code == 0) {
            vector<string> q = regexQuoted(c2.out, "\"([^\"]*)\"");
            names.push_back(!q.empty() ? q[0] : baseName(path));
        } else {
            names.push_back(baseName(path));
        }
        RunResult c3 = runCmd({busctl, "--system", "call", "net.reactivated.Fprint", path,
                               "net.reactivated.Fprint.Device", "ListEnrolledFingers",
                               "s", user}, 8);
        if (c3.code == 0) {
            for (const string &finger : regexQuoted(c3.out, "\"([^\"]+)\"")) {
                if (!finger.empty() &&
                    find(prints.begin(), prints.end(), finger) == prints.end())
                    prints.push_back(finger);
            }
        }
    }
}

static string pamDefaultText() {
    return "#%PAM-1.0\n" + KDE_PAM_DEFAULT_MARK +
           ". kscreenlocker reads this service.\n"
           "# sabyOS Hotfix 67: direct pam_unix stack (no common-auth include).\n"
           "auth required pam_env.so\n"
           "auth required pam_unix.so try_first_pass likeauth nullok\n"
           "account required pam_unix.so\n"
           "password required pam_unix.so\n"
           "session required pam_unix.so\n";
}

static string pamKdeText() {
    return "#%PAM-1.0\n"
           "# KDE lock screen with fingerprint unlock, written by sabyOS.\n"
           "# sabyOS KDE lock screen PAM (password)\n"
           "# sabyOS Hotfix 67: password first, fingerprint second, pam_permit closes the jump.\n" +
           MARK_BEGIN + "\n"
           "auth required pam_env.so\n"
           "auth [success=2 default=ignore] pam_unix.so try_first_pass likeauth nullok\n"
           "auth sufficient pam_fprintd.so max-tries=1 timeout=10\n"
           "auth requisite pam_deny.so\n"
           "auth required pam_permit.so\n" +
           MARK_END + "\n"
           "account required pam_unix.so\n"
           "password required pam_unix.so\n"
           "session required pam_unix.so\n";
}

static vector<string> authBlock(int timeout) {
    return {MARK_BEGIN,
            "auth [success=2 default=ignore] pam_unix.so try_first_pass likeauth nullok",
            "auth sufficient pam_fprintd.so max-tries=1 timeout=" + to_string(timeout),
            "auth requisite pam_deny.so",
            "auth required pam_permit.so", MARK_END};
}

static bool applyIncludeBlock(const string &path, const vector<string> &block,
                              bool enable, string &msg) {
    optional<string> textOpt = readTextOpt(path);
    if (!textOpt) {
        msg = path + " was not found";
        return false;
    }
    vector<string> lines;
    {
        istringstream in(*textOpt);
        string line;
        while (getline(in, line)) lines.push_back(line);
    }
    vector<string> out;
    size_t i = 0;
    bool done = false, hadMarker = false;
    while (i < lines.size()) {
        string stripped = trimStr(lines[i]);
        if (stripped == MARK_BEGIN) {
            hadMarker = true;
            while (i < lines.size() && trimStr(lines[i]) != MARK_END) ++i;
            ++i;
            if (enable) {
                for (const string &b : block) out.push_back(b);
            } else {
                out.push_back("@include common-auth");
            }
            done = true;
            continue;
        }
        if (enable && !done && stripped == "@include common-auth") {
            for (const string &b : block) out.push_back(b);
            done = true;
            ++i;
            continue;
        }
        out.push_back(lines[i]);
        ++i;
    }
    if (enable && !done) {
        msg = path + " has no @include common-auth line";
        return false;
    }
    if (!enable && !hadMarker) {
        msg = "not enabled";
        return true;
    }
    string joined;
    for (size_t k = 0; k < out.size(); ++k) {
        if (k) joined += "\n";
        joined += out[k];
    }
    joined += "\n";
    string err;
    if (!writeTextFile(path, joined, 0644, &err)) {
        msg = err;
        return false;
    }
    msg = "ok";
    return true;
}

static bool kdePamIsSabyos(const optional<string> &text) {
    if (!text) return false;
    return text->find(KDE_PAM_DEFAULT_MARK) != string::npos ||
           text->find(MARK_BEGIN) != string::npos;
}

static bool applyKdePam(bool enable, string &msg) {
    optional<string> text = readTextOpt(kdePam());
    if (enable) {
        if (text && !kdePamIsSabyos(text)) {
            msg = "/etc/pam.d/kde exists and was not written by sabyOS; it was not changed";
            return false;
        }
        string err;
        if (!writeTextFile(kdePam(), pamKdeText(), 0644, &err)) {
            msg = err;
            return false;
        }
        msg = "ok";
        return true;
    }
    string err;
    if (text && text->find(MARK_BEGIN) != string::npos) {
        if (!writeTextFile(kdePam(), pamDefaultText(), 0644, &err)) {
            msg = err;
            return false;
        }
    } else if (!text) {
        string tmp;
        writeTextFile(kdePam(), pamDefaultText(), 0644, &tmp);
    }
    msg = "ok";
    return true;
}

struct PamFlags {
    bool login_enabled = false, sudo_enabled = false, lock_enabled = false;
};

static PamFlags pamFlags() {
    PamFlags f;
    optional<string> sddm = readTextOpt(sddmPam());
    optional<string> sudo = readTextOpt(sudoPam());
    optional<string> kde = readTextOpt(kdePam());
    f.login_enabled = sddm && sddm->find(MARK_BEGIN) != string::npos;
    f.sudo_enabled = sudo && sudo->find(MARK_BEGIN) != string::npos;
    f.lock_enabled = kde && kde->find(MARK_BEGIN) != string::npos;
    return f;
}

static bool applyLogin(bool enable, vector<string> &messages) {
    messages.clear();
    if (enable) {
        optional<string> sddmText = readTextOpt(sddmPam());
        if (!sddmText) {
            messages.push_back("Login screen: " + sddmPam() + " was not found");
            return false;
        }
        if (sddmText->find(MARK_BEGIN) == string::npos &&
            sddmText->find("@include common-auth") == string::npos) {
            messages.push_back("Login screen: " + sddmPam() + " has no @include common-auth line");
            return false;
        }
        optional<string> kdeText = readTextOpt(kdePam());
        if (kdeText && !kdePamIsSabyos(kdeText)) {
            messages.push_back("Lock screen: /etc/pam.d/kde exists and was not written by sabyOS; it was not changed");
            return false;
        }
    }
    bool ok = true;
    vector<string> block = authBlock(10);
    string msg;
    if (!applyIncludeBlock(sddmPam(), block, enable, msg)) {
        ok = false;
        messages.push_back("Login screen: " + msg);
    }
    if (!applyIncludeBlock(sudoPam(), block, enable, msg)) {
        ok = false;
        messages.push_back("sudo: " + msg);
    }
    if (!applyKdePam(enable, msg)) {
        ok = false;
        messages.push_back("Lock screen: " + msg);
    }
    return ok;
}

static bool requireRoot(const string &action) {
    if (geteuid() != 0 && PREFIX.empty()) {
        emit(jObj({{"ok", "false"}, {"error", jsonStr("Administrator rights are needed to " + action + ".")}}));
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// JSON serialisers for hardware
// ---------------------------------------------------------------------------
static string usbReaderJson(const UsbReader &r) {
    return jObj({{"id", jsonStr(r.id)}, {"name", jsonStr(r.name)},
                 {"vendor", jsonStr(r.vendor)}, {"product", jsonStr(r.product)},
                 {"bus", jsonStr("usb")}, {"built_in", "false"}});
}

static string builtinReaderJson(const BuiltinReader &r) {
    string supp;
    if (r.supported == 1) supp = "true";
    else if (r.supported == 0) supp = "false";
    else supp = "null";
    return jObj({{"id", jsonStr("")}, {"name", jsonStr(r.name)},
                 {"vendor", jsonStr(r.vendor)}, {"product", jsonStr(r.product)},
                 {"bus", jsonStr(r.bus)}, {"built_in", "true"},
                 {"acpi_id", jsonStr(r.acpi_id)}, {"hw_id", jsonStr(r.hw_id)},
                 {"entry", jsonStr(r.entry)}, {"touchpad_id", jsonStr(r.touchpad_id)},
                 {"driver", jsonStr(r.driver)}, {"driver_ready", jBool(r.driver_ready)},
                 {"supported", supp}, {"support", jsonStr(r.support)},
                 {"kind", jsonStr(r.kind)}, {"note", jsonStr(r.note)}});
}

static string spiJson(const SpiDev &d) {
    return jObj({{"entry", jsonStr(d.entry)}, {"acpi_id", jsonStr(d.acpi_id)},
                 {"driver", jsonStr(d.driver)}, {"bound", jBool(d.bound)},
                 {"modalias", jsonStr(d.modalias)}});
}

static string hidJson(const HidDev &d) {
    return jObj({{"entry", jsonStr(d.entry)}, {"bus", jsonStr(d.bus)},
                 {"vid", jsonStr(d.vid)}, {"pid", jsonStr(d.pid)},
                 {"name", jsonStr(d.name)}, {"driver", jsonStr(d.driver)}});
}

static string inputJson(const InputDev &d) {
    return jObj({{"bus", jsonStr(d.bus)}, {"vid", jsonStr(d.vid)},
                 {"pid", jsonStr(d.pid)}, {"name", jsonStr(d.name)}});
}

static string acpiJson(const AcpiDev &d) {
    return jObj({{"entry", jsonStr(d.entry)}, {"id", jsonStr(d.id)}});
}

static string touchpadJson(const Touchpad &t) {
    return jObj({{"id", jsonStr(t.id)}, {"pid", jsonStr(t.pid)},
                 {"name", jsonStr(t.name)}, {"bus", jsonStr(t.bus)},
                 {"source", jsonStr(t.source)}});
}

static string scanRawJson(const Scan &s) {
    vector<string> spi, hid, input, acpi, touch;
    for (const auto &d : s.spi) spi.push_back(spiJson(d));
    for (const auto &d : s.hid) hid.push_back(hidJson(d));
    for (const auto &d : s.input) input.push_back(inputJson(d));
    for (const auto &d : s.acpi) acpi.push_back(acpiJson(d));
    for (const auto &d : s.touchpads) touch.push_back(touchpadJson(d));
    return jObj({{"spi", jArr(spi)}, {"hid", jArr(hid)}, {"input", jArr(input)},
                 {"acpi", jArr(acpi)}, {"touchpads", jArr(touch)}});
}

// ---------------------------------------------------------------------------
// Commands
// ---------------------------------------------------------------------------
static int cmdStatus() {
    vector<string> missing = supportMissing();
    string user = currentUser();
    vector<UsbReader> usb = usbFingerprintReaders();
    vector<BuiltinReader> builtin = builtinFingerprintReaders();
    vector<string> paths, names, prints;
    bool dbusOk = false;
    if (missing.empty()) deviceInfo(user, paths, names, prints, dbusOk);
    PamFlags flags = pamFlags();
    vector<string> usbAll;
    for (const UsbReader &r : usb) usbAll.push_back(usbReaderJson(r));
    for (const BuiltinReader &r : builtin) usbAll.push_back(builtinReaderJson(r));
    vector<string> builtinJson;
    for (const BuiltinReader &r : builtin) builtinJson.push_back(builtinReaderJson(r));
    vector<string> readersJson, devicesJson, enrolledJson;
    for (const string &s : names) readersJson.push_back(jsonStr(s));
    for (const string &s : paths) devicesJson.push_back(jsonStr(s));
    for (const string &s : prints) enrolledJson.push_back(jsonStr(s));
    emit(jObj({{"ok", "true"},
               {"installed", jBool(missing.empty())},
               {"missing", jArrStr(missing)},
               {"user", jsonStr(user)},
               {"fingers", jArrStr(FINGERS)},
               {"readers", jArr(readersJson)},
               {"devices", jArr(devicesJson)},
               {"usb_readers", jArr(usbAll)},
               {"builtin_readers", jArr(builtinJson)},
               {"reader_available", jBool(!names.empty())},
               {"hardware_available", jBool(!names.empty() || !usb.empty() || !builtin.empty())},
               {"dbus_ok", jBool(dbusOk)},
               {"enrolled", jArr(enrolledJson)},
               {"login_enabled", jBool(flags.login_enabled)},
               {"lock_enabled", jBool(flags.lock_enabled)},
               {"sudo_enabled", jBool(flags.sudo_enabled)}}));
    return 0;
}

static int cmdDetect() {
    vector<string> missing = supportMissing();
    string user = currentUser();
    vector<UsbReader> usb = usbFingerprintReaders();
    Scan scan = scanBuiltin();
    vector<string> paths, names, prints;
    bool dbusOk = false;
    if (missing.empty()) deviceInfo(user, paths, names, prints, dbusOk);
    vector<string> hints;
    if (!names.empty()) {
        string joined;
        for (size_t i = 0; i < names.size(); ++i) {
            if (i) joined += ", ";
            joined += names[i];
        }
        hints.push_back("fprintd sees a fingerprint reader: " + joined);
    }
    if (usb.empty() && scan.builtin.empty() && names.empty()) {
        hints.push_back("No fingerprint hardware was found on USB, SPI, HID (I2C) or ACPI. "
                        "If the reader is built into the touchpad, check that it is enabled in the BIOS "
                        "and run this command again.");
    }
    for (const BuiltinReader &r : scan.builtin) {
        if (r.kind.rfind("elan", 0) == 0) {
            if (!r.driver_ready) {
                hints.push_back(r.acpi_id + ": run 'sudo sabyos-fingerprint prepare' to bind the spidev driver.");
            }
            if (r.supported == 1) {
                if (names.empty()) {
                    hints.push_back(r.acpi_id + " (touchpad " +
                                    (r.touchpad_id.empty() ? string("unknown") : r.touchpad_id) +
                                    ") is supported by libfprint 1.94.5. After "
                                    "'sudo sabyos-fingerprint prepare', restart the computer; if fprintd "
                                    "still does not list it, send this output to the sabyOS team.");
                }
            } else if (r.supported == 0) {
                hints.push_back(r.acpi_id + " (touchpad " +
                                (r.touchpad_id.empty() ? string("unknown") : r.touchpad_id) +
                                ") is not supported by the libfprint 1.94.5 in this "
                                "sabyOS version yet: " + r.note);
            }
        } else {
            hints.push_back((r.acpi_id.empty() ? r.name : r.acpi_id) + ": " + r.note);
        }
    }
    bool anyElan = false, anyElanReady = false;
    for (const BuiltinReader &r : scan.builtin) {
        if (r.kind.rfind("elan", 0) == 0) {
            anyElan = true;
            if (r.driver_ready) anyElanReady = true;
        }
    }
    if (!scan.builtin.empty() && anyElan && !anyElanReady) {
        hints.push_back("An ELAN SPI sensor without the spidev driver bound is normal before "
                        "'sudo sabyos-fingerprint prepare'.");
    }
    vector<string> usbJson, builtinJson;
    for (const UsbReader &r : usb) usbJson.push_back(usbReaderJson(r));
    for (const BuiltinReader &r : scan.builtin) builtinJson.push_back(builtinReaderJson(r));
    vector<string> readersJson, devicesJson;
    for (const string &s : names) readersJson.push_back(jsonStr(s));
    for (const string &s : paths) devicesJson.push_back(jsonStr(s));
    vector<string> pidsJson;
    for (const string &p : ELANSPI_V5_PIDS) pidsJson.push_back(jsonStr(p));
    emit(jObj({{"ok", "true"},
               {"installed", jBool(missing.empty())},
               {"missing", jArrStr(missing)},
               {"readers", jArr(readersJson)},
               {"devices", jArr(devicesJson)},
               {"usb_readers", jArr(usbJson)},
               {"builtin_readers", jArr(builtinJson)},
               {"spidev_driver", jBool(isDir(rootPath("/sys/bus/spi/drivers/spidev")))},
               {"libfprint_elanspi_pids", jArr(pidsJson)},
               {"raw", scanRawJson(scan)},
               {"hints", jArrStr(hints)}}));
    return 0;
}

struct PrepareResult {
    bool prepared = false;
    vector<string> actions;
    vector<const SpiDev *> elan;
};

static PrepareResult prepareBuiltin() {
    PrepareResult pr;
    Scan scan = scanBuiltin();
    for (const SpiDev &d : scan.spi) {
        if (fpAcpiKind(d.acpi_id).rfind("elan", 0) != 0) continue;
        pr.elan.push_back(&d);
        if (d.bound && d.driver == "spidev") {
            pr.actions.push_back(d.entry + ": already bound to spidev");
            pr.prepared = true;
            continue;
        }
        string devDir = rootPath("/sys/bus/spi/devices") + "/" + d.entry;
        string override = devDir + "/driver_override";
        if (existsPath(override)) {
            int fd = open(override.c_str(), O_WRONLY | O_TRUNC);
            if (fd >= 0) {
                ssize_t w = write(fd, "spidev", 6);
                (void)w;
                close(fd);
                pr.actions.push_back(d.entry + ": driver_override set to spidev");
            } else {
                int e = errno;
                pr.actions.push_back(d.entry + ": driver_override not written (" + errnoStr(e, override) + ")");
            }
        } else {
            pr.actions.push_back(d.entry + ": driver_override is not available on this kernel");
        }
        string bind = rootPath("/sys/bus/spi/drivers/spidev/bind");
        if (!existsPath(bind)) {
            pr.actions.push_back(d.entry + ": spidev bind file not found (" + bind +
                                 "); is the spidev driver missing?");
            continue;
        }
        int fd = open(bind.c_str(), O_WRONLY);
        if (fd >= 0) {
            ssize_t w = write(fd, d.entry.data(), d.entry.size());
            (void)w;
            close(fd);
            pr.actions.push_back(d.entry + ": bind requested for spidev");
            pr.prepared = true;
        } else {
            int e = errno;
            pr.actions.push_back(d.entry + ": spidev bind failed (" + errnoStr(e, bind) + ")");
        }
    }
    if (!pr.elan.empty() && PREFIX.empty()) {
        if (isDir("/sys/bus/spi/devices"))
            runCmd({"udevadm", "trigger", "--action=change", "--subsystem-match=spi"}, 10);
        runCmd({"systemctl", "restart", "fprintd.service"}, 15);
    }
    return pr;
}

static int cmdPrepare() {
    if (!requireRoot("prepare the built-in fingerprint reader")) return 1;
    PrepareResult pr = prepareBuiltin();
    Scan scan = scanBuiltin();
    string user = currentUser();
    vector<string> paths, names, prints;
    bool dbusOk = false;
    if (supportMissing().empty()) deviceInfo(user, paths, names, prints, dbusOk);
    string note;
    if (pr.elan.empty()) {
        note = "No ELAN SPI fingerprint sensor (ELAN7001/ELAN70A1) was found in "
               "/sys/bus/spi/devices. Other built-in readers cannot be prepared yet; "
               "run 'sabyos-fingerprint detect' for details.";
    } else if (!names.empty()) {
        string joined;
        for (size_t i = 0; i < names.size(); ++i) {
            if (i) joined += ", ";
            joined += names[i];
        }
        note = "The fingerprint reader is ready: " + joined;
    } else if (pr.prepared) {
        note = "The built-in ELAN sensor driver was prepared. If fprintd still does not list "
               "the reader, restart the computer and run 'sabyos-fingerprint detect'.";
    } else {
        note = "The built-in ELAN sensor could not be prepared. See the actions list.";
    }
    vector<string> actionsJson, readersJson, devicesJson, builtinJson;
    for (const string &a : pr.actions) actionsJson.push_back(jsonStr(a));
    for (const string &s : names) readersJson.push_back(jsonStr(s));
    for (const string &s : paths) devicesJson.push_back(jsonStr(s));
    for (const BuiltinReader &r : scan.builtin) builtinJson.push_back(builtinReaderJson(r));
    emit(jObj({{"ok", "true"}, {"prepared", jBool(pr.prepared)},
               {"actions", jArr(actionsJson)}, {"readers", jArr(readersJson)},
               {"devices", jArr(devicesJson)}, {"builtin_readers", jArr(builtinJson)},
               {"note", jsonStr(note)}}));
    return 0;
}

static bool isFinger(const string &f) {
    return find(FINGERS.begin(), FINGERS.end(), f) != FINGERS.end();
}

static string joinMsg(const vector<string> &msgs) {
    string s;
    for (size_t i = 0; i < msgs.size(); ++i) {
        if (i) s += "; ";
        s += msgs[i];
    }
    return s;
}

static int cmdEnroll(const string &fingerArg, const string &userArg) {
    string finger = lowerStr(trimStr(fingerArg));
    if (!isFinger(finger)) {
        string list;
        for (size_t i = 0; i < FINGERS.size(); ++i) {
            if (i) list += ", ";
            list += FINGERS[i];
        }
        emit(jObj({{"ok", "false"}, {"error", jsonStr("Unknown finger name. Use one of: " + list)}}));
        return 1;
    }
    if (!requireRoot("add a fingerprint")) return 1;
    if (!supportMissing().empty()) {
        emit(jObj({{"ok", "false"},
                   {"error", jsonStr("Fingerprint support is not installed. Run: sudo sabyos-fingerprint install-support")}}));
        return 1;
    }
    string user = trimStr(userArg);
    if (user.empty()) user = currentUser();
    if (user == "root") {
        emit(jObj({{"ok", "false"},
                   {"error", jsonStr("Give the user name for the fingerprint, for example: sabyos-fingerprint enroll right-index-finger user")}}));
        return 1;
    }
    if (PREFIX.empty()) {
        if (!getpwnam(user.c_str())) {
            emit(jObj({{"ok", "false"}, {"error", jsonStr("User not found: " + user)}}));
            return 1;
        }
    }
    string tool = whichTool("fprintd-enroll", {"/usr/bin/fprintd-enroll"});
    if (tool.empty()) {
        emit(jObj({{"ok", "false"}, {"error", jsonStr("fprintd-enroll is not installed.")}}));
        return 1;
    }
    RunResult r = runCmd({tool, "-f", finger, user}, 120, {{"LC_ALL", "C"}});
    string text = cleanOutput(r.out);
    string lowerText = lowerStr(text);
    bool ok = r.code == 0 && lowerText.find("enroll-completed") != string::npos;
    if (!ok) {
        string low = lowerStr(r.out);
        string hint;
        if (low.find("no device") != string::npos || low.find("no such device") != string::npos) {
            vector<UsbReader> usb = usbFingerprintReaders();
            vector<BuiltinReader> builtin = builtinFingerprintReaders();
            bool any = !usb.empty() || !builtin.empty();
            if (any) {
                vector<string> labels;
                for (const UsbReader &d : usb)
                    labels.push_back(d.name + (d.id.empty() ? "" : " (USB " + d.id + ")"));
                for (const BuiltinReader &d : builtin)
                    labels.push_back(d.name);
                string joined;
                for (size_t i = 0; i < labels.size(); ++i) {
                    if (i) joined += ", ";
                    joined += labels[i];
                }
                hint = "\nThe fingerprint service has no driver for the reader found on this computer: " + joined + ".";
                if (!builtin.empty())
                    hint += " Run 'sabyos-fingerprint detect' for details.";
            } else {
                hint = "\nNo fingerprint reader was found. Check that the reader is on (some laptops turn it off in the BIOS) and try again.";
            }
        } else if (low.find("not authorized") != string::npos ||
                   low.find("not permitted") != string::npos) {
            hint = "\nThe system did not allow the fingerprint change. Run it from Settings or with sudo.";
        } else if (low.find("already enrolled") != string::npos ||
                   low.find("already in use") != string::npos) {
            hint = "\nThis finger is already saved. Delete it first or choose another finger.";
        } else if (low.find("enroll-disconnected") != string::npos ||
                   low.find("enroll-failed") != string::npos ||
                   low.find("enroll-retry-scan") != string::npos) {
            hint = "\nThe scan did not finish. Keep your finger on the reader until the light goes off, and try again.";
        }
        string message = "The fingerprint was not saved.\n" +
                         (text.empty() ? string("fprintd-enroll failed.") : text) + hint;
        emit(jObj({{"ok", "false"}, {"error", jsonStr(message)}, {"output", jsonStr(text)}}));
        return 1;
    }
    bool enabledNow = false;
    if (!pamFlags().login_enabled) {
        vector<string> loginMsgs;
        bool loginOk = applyLogin(true, loginMsgs);
        enabledNow = loginOk;
        if (!loginOk) {
            emit(jObj({{"ok", "false"},
                       {"error", jsonStr("The fingerprint was saved, but sign-in could not be turned on: " + joinMsg(loginMsgs))},
                       {"output", jsonStr(text)}}));
            return 1;
        }
    }
    string note = "Fingerprint saved for " + user + ".";
    if (enabledNow) {
        note += " Fingerprint sign-in is now on: on the login screen or lock screen press Enter with an empty "
                "password and touch the reader (or type your password as usual). For sudo, type your password "
                "or press Enter with no password and touch the reader.";
    }
    emit(jObj({{"ok", "true"}, {"user", jsonStr(user)}, {"finger", jsonStr(finger)},
               {"output", jsonStr(text)}, {"login_enabled", "true"},
               {"note", jsonStr(note)}}));
    return 0;
}

static int cmdDelete(const string &fingerArg, const string &userArg) {
    string finger = lowerStr(trimStr(fingerArg));
    if (finger != "all" && !isFinger(finger)) {
        emit(jObj({{"ok", "false"}, {"error", jsonStr("Use a finger name or all.")}}));
        return 1;
    }
    if (!requireRoot("remove a fingerprint")) return 1;
    if (!supportMissing().empty()) {
        emit(jObj({{"ok", "false"}, {"error", jsonStr("Fingerprint support is not installed.")}}));
        return 1;
    }
    string user = trimStr(userArg);
    if (user.empty()) user = currentUser();
    if (user == "root") {
        emit(jObj({{"ok", "false"},
                   {"error", jsonStr("Give the user name, for example: sabyos-fingerprint delete all user")}}));
        return 1;
    }
    string tool = whichTool("fprintd-delete", {"/usr/bin/fprintd-delete"});
    if (tool.empty()) {
        emit(jObj({{"ok", "false"}, {"error", jsonStr("fprintd-delete is not installed.")}}));
        return 1;
    }
    vector<string> paths, names, prints;
    bool dbusOk = false;
    deviceInfo(user, paths, names, prints, dbusOk);
    vector<string> outputs, targets;
    if (finger == "all") {
        if (dbusOk && prints.empty()) {
            emit(jObj({{"ok", "true"}, {"deleted", "[]"},
                       {"note", jsonStr("No fingerprints are saved for " + user + ".")}}));
            return 0;
        }
        if (!prints.empty()) {
            for (const string &name : prints) {
                RunResult r = runCmd({tool, user, "-f", name}, 20, {{"LC_ALL", "C"}});
                string o = cleanOutput(r.out);
                outputs.push_back(o.empty() ? "Removed " + name : o);
            }
            targets = prints;
        } else {
            RunResult r = runCmd({tool, user}, 20, {{"LC_ALL", "C"}});
            outputs.push_back(cleanOutput(r.out));
            targets.push_back("all");
        }
    } else {
        if (dbusOk && find(prints.begin(), prints.end(), finger) == prints.end()) {
            emit(jObj({{"ok", "true"}, {"deleted", "[]"},
                       {"note", jsonStr("That fingerprint is not saved for " + user + ".")}}));
            return 0;
        }
        RunResult r = runCmd({tool, user, "-f", finger}, 20, {{"LC_ALL", "C"}});
        string o = cleanOutput(r.out);
        outputs.push_back(o.empty() ? "Removed " + finger : o);
        targets.push_back(finger);
    }
    vector<string> afterPaths, afterNames, afterPrints;
    bool afterOk = false;
    deviceInfo(user, afterPaths, afterNames, afterPrints, afterOk);
    bool loginOff = false;
    string note;
    if (afterOk && afterPrints.empty()) {
        vector<string> msgs;
        bool loginOk = applyLogin(false, msgs);
        loginOff = loginOk && !pamFlags().login_enabled;
        if (loginOff)
            note = " No fingerprints are left, so fingerprint sign-in is now off.";
    }
    string outJoined;
    for (size_t i = 0; i < outputs.size(); ++i) {
        if (i) outJoined += "\n";
        outJoined += outputs[i];
    }
    vector<string> targetsJson;
    for (const string &t : targets) targetsJson.push_back(jsonStr(t));
    emit(jObj({{"ok", "true"}, {"deleted", jArr(targetsJson)},
               {"login_enabled", jBool(pamFlags().login_enabled)},
               {"login_turned_off", jBool(loginOff)},
               {"output", jsonStr(outJoined)}, {"note", jsonStr(note)}}));
    return 0;
}

static int cmdLogin(const string &modeArg) {
    string mode = lowerStr(trimStr(modeArg));
    if (mode != "on" && mode != "off") {
        emit(jObj({{"ok", "false"}, {"error", jsonStr("Use: sabyos-fingerprint login on|off")}}));
        return 1;
    }
    if (!requireRoot("change fingerprint sign-in")) return 1;
    if (mode == "on" && !supportMissing().empty()) {
        emit(jObj({{"ok", "false"},
                   {"error", jsonStr("Fingerprint support is not installed. Run: sudo sabyos-fingerprint install-support")}}));
        return 1;
    }
    vector<string> msgs;
    bool ok = applyLogin(mode == "on", msgs);
    if (!ok) {
        emit(jObj({{"ok", "false"}, {"error", jsonStr(joinMsg(msgs))}}));
        return 1;
    }
    PamFlags flags = pamFlags();
    string note;
    if (mode == "on") {
        note = "Fingerprint sign-in is on. Login screen and KDE lock screen: type your password as usual, "
               "or press Enter with an empty password and touch the reader. sudo: type your password, "
               "or press Enter with no password and touch the reader.";
    } else {
        note = "Fingerprint sign-in is off. Password sign-in works as before.";
    }
    emit(jObj({{"ok", "true"}, {"login_enabled", jBool(flags.login_enabled)},
               {"lock_enabled", jBool(flags.lock_enabled)},
               {"sudo_enabled", jBool(flags.sudo_enabled)},
               {"note", jsonStr(note)}}));
    return 0;
}

static int cmdInstallSupport() {
    if (supportMissing().empty()) {
        emit(jObj({{"ok", "true"}, {"installed", "true"},
                   {"note", jsonStr("Fingerprint support is already installed.")}}));
        return 0;
    }
    if (!requireRoot("install fingerprint support")) return 1;
    string apt = whichTool("apt-get", {"/usr/bin/apt-get"});
    if (apt.empty()) {
        emit(jObj({{"ok", "false"}, {"error", jsonStr("apt-get is not installed.")}}));
        return 1;
    }
    map<string, string> env = {{"DEBIAN_FRONTEND", "noninteractive"}};
    vector<string> base = {apt, "-y", "--no-install-recommends", "-o", "APT::Sandbox::User=root",
                           "-o", "Acquire::http::Timeout=15", "-o", "Acquire::https::Timeout=15",
                           "-o", "Acquire::Retries=1"};
    vector<string> install = base;
    install.push_back("install");
    install.push_back("fprintd");
    install.push_back("libpam-fprintd");
    RunResult r = runCmd(install, 300, env);
    if (r.code != 0) {
        runCmd({apt, "update", "-o", "Acquire::http::Timeout=20",
                "-o", "Acquire::https::Timeout=20", "-o", "Acquire::Retries=1"}, 120, env);
        r = runCmd(install, 300, env);
    }
    vector<string> missing = supportMissing();
    if (!missing.empty()) {
        string joined;
        for (size_t i = 0; i < missing.size(); ++i) {
            if (i) joined += ", ";
            joined += missing[i];
        }
        emit(jObj({{"ok", "false"},
                   {"error", jsonStr("Fingerprint support was not installed: " + joined +
                                     ". Connect the computer to the Internet and try again.")},
                   {"output", jsonStr(cleanOutput(r.out))}}));
        return 1;
    }
    string note = "Fingerprint support is installed.";
    if (PREFIX.empty()) {
        PrepareResult pr = prepareBuiltin();
        runCmd({"systemctl", "enable", "--now", "fprintd.service"}, 15, env);
        if (!pr.elan.empty() && pr.prepared)
            note += " The built-in ELAN SPI fingerprint sensor was bound to the spidev driver.";
    }
    emit(jObj({{"ok", "true"}, {"installed", "true"}, {"note", jsonStr(note)},
               {"output", jsonStr(cleanOutput(r.out))}}));
    return 0;
}

static int cmdInstallWipDriver() {
    if (!requireRoot("install the experimental FocalTech fingerprint driver")) return 1;
    vector<UsbReader> usb = usbFingerprintReaders();
    bool found = false;
    for (const UsbReader &r : usb)
        if (r.id == "2808:c652") { found = true; break; }
    if (!found) {
        emit(jObj({{"ok", "false"},
                   {"error", jsonStr("No FocalTech 2808:c652 fingerprint reader was found on USB. "
                                     "This experimental driver only supports 2808:c652.")}}));
        return 1;
    }
    string apt = whichTool("apt-get", {"/usr/bin/apt-get"});
    string git = whichTool("git", {"/usr/bin/git"});
    if (apt.empty() || git.empty()) {
        emit(jObj({{"ok", "false"},
                   {"error", jsonStr("apt-get and git are needed to build this driver.")}}));
        return 1;
    }
    map<string, string> env = {{"DEBIAN_FRONTEND", "noninteractive"}};
    vector<string> base = {apt, "-y", "--no-install-recommends", "-o", "APT::Sandbox::User=root",
                           "-o", "Acquire::http::Timeout=30", "-o", "Acquire::https::Timeout=30",
                           "-o", "Acquire::Retries=1"};
    vector<string> install = base;
    install.push_back("install");
    for (const char *p : {"build-essential", "git", "meson", "ninja-build", "pkg-config",
                          "libglib2.0-dev", "libgusb-dev"})
        install.push_back(p);
    RunResult r = runCmd(install, 600, env);
    if (r.code != 0) {
        runCmd({apt, "update", "-o", "Acquire::http::Timeout=30",
                "-o", "Acquire::https::Timeout=30", "-o", "Acquire::Retries=1"}, 180, env);
        r = runCmd(install, 600, env);
    }
    if (r.code != 0) {
        emit(jObj({{"ok", "false"},
                   {"error", jsonStr("The build packages could not be installed. Connect the "
                                     "computer to the Internet and try again.")},
                   {"output", jsonStr(cleanOutput(r.out))}}));
        return 1;
    }
    const string src = "/tmp/sabyos-libfprint-wip";
    const string build = src + "/build";
    runCmd({"rm", "-rf", src}, 60);
    struct Step { vector<string> cmd; int timeout; };
    vector<Step> steps = {
        {{git, "clone", "--filter=blob:none", "--no-checkout",
          "https://gitlab.freedesktop.org/libfprint/libfprint.git", src}, 300},
        {{git, "-C", src, "fetch", "--depth", "1", "origin", "refs/merge-requests/588/head"}, 300},
        {{git, "-C", src, "checkout", "-q", "FETCH_HEAD"}, 120},
        {{"meson", "setup", build, "--prefix=/usr/local", "--libdir=lib/x86_64-linux-gnu",
          "-Ddrivers=focaltech", "-Dintrospection=disabled", "-Ddoc=false",
          "-Dinstalled-tests=false", "-Dudev_rules=disabled", "-Dudev_hwdb=disabled"}, 240},
        {{"ninja", "-C", build}, 900},
        {{"meson", "install", "-C", build}, 180},
    };
    for (const Step &step : steps) {
        RunResult sr = runCmd(step.cmd, step.timeout, env);
        if (sr.code != 0) {
            string at;
            for (size_t i = 0; i < step.cmd.size() && i < 3; ++i) {
                if (i) at += " ";
                at += step.cmd[i];
            }
            emit(jObj({{"ok", "false"},
                       {"error", jsonStr("The experimental FocalTech driver build failed at: " + at)},
                       {"output", jsonStr(cleanOutput(sr.out))}}));
            return 1;
        }
        r = sr;
    }
    string conf = rootPath("/etc/ld.so.conf.d/sabyos-libfprint-wip.conf");
    string err;
    if (!writeTextFile(conf, "/usr/local/lib/x86_64-linux-gnu\n", 0644, &err)) {
        emit(jObj({{"ok", "false"},
                   {"error", jsonStr("Could not write the library path file: " + err)}}));
        return 1;
    }
    if (PREFIX.empty()) {
        runCmd({"ldconfig"}, 60, env);
        runCmd({"systemctl", "restart", "fprintd.service"}, 30, env);
    }
    vector<string> paths, names, prints;
    bool dbusOk = false;
    if (supportMissing().empty()) deviceInfo(currentUser(), paths, names, prints, dbusOk);
    string note;
    if (!names.empty()) {
        string joined;
        for (size_t i = 0; i < names.size(); ++i) {
            if (i) joined += ", ";
            joined += names[i];
        }
        note = "The experimental FocalTech driver is installed and fprintd now lists: " +
               joined + ". Try adding a fingerprint with "
               "'sudo sabyos-fingerprint enroll right-index-finger'.";
    } else {
        note = "The experimental FocalTech driver was built and installed. Restart the computer "
               "and run 'sabyos-fingerprint status' to check whether fprintd lists the reader. "
               "This driver is work in progress and may not verify fingerprints.";
    }
    emit(jObj({{"ok", "true"}, {"installed", "true"}, {"note", jsonStr(note)},
               {"output", jsonStr(cleanOutput(r.out))}}));
    return 0;
}

int main(int argc, char **argv) {
    const char *root = getenv("SABYOS_ROOT");
    PREFIX = root ? root : "";
    while (!PREFIX.empty() && PREFIX.back() == '/') PREFIX.pop_back();
    if (argc < 2) {
        cout << HELP_TEXT << "\n";
        return 2;
    }
    string cmd = argv[1];
    if (cmd == "status") return cmdStatus();
    if (cmd == "detect") return cmdDetect();
    if (cmd == "prepare") return cmdPrepare();
    if (cmd == "enroll")
        return cmdEnroll(argc > 2 ? argv[2] : "", argc > 3 ? argv[3] : "");
    if (cmd == "delete")
        return cmdDelete(argc > 2 ? argv[2] : "", argc > 3 ? argv[3] : "");
    if (cmd == "login") return cmdLogin(argc > 2 ? argv[2] : "");
    if (cmd == "install-support") return cmdInstallSupport();
    if (cmd == "install-wip-driver" || cmd == "focaltech-wip") return cmdInstallWipDriver();
    if (cmd == "help" || cmd == "-h" || cmd == "--help") {
        cout << HELP_TEXT << "\n";
        return 0;
    }
    cout << HELP_TEXT << "\n";
    return 2;
}

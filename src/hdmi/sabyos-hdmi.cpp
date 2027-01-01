// sabyOS HDMI and display driver helper - Hotfix 66 (C++/QtCore, no Python).
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <QtCore>
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <thread>
#include <unistd.h>
#include <vector>

static std::string PRE;
static const char *LOG_PATH = "/var/log/sabyos-hdmi.log";
static const char *OK_MARKER = "/var/lib/sabyos/hdmi-ok";
static const int APT_TIMEOUT_MS = 900000;
static const int NET_WAIT = 90;
static const char *GENERIC_PACKAGES[] = {"xserver-xorg-core", "x11-xserver-utils", "lxrandr"};
static const char *BACKPORTS_FILE = "/etc/apt/sources.list.d/sabyos-bookworm-backports.list";
static const char *BACKPORTS_LINE =
    "deb http://deb.debian.org/debian bookworm-backports main contrib non-free non-free-firmware";
static const char *AMD_FW_MARKER = "/var/lib/sabyos/amd-firmware-v1";
static const int MIN_AMD_FW = 20250410;

struct Rule {
    const char *vendor;
    const char *cls;
    const char *device;
    const char *name;
    std::vector<const char *> modules;
    std::vector<const char *> packages;
};

static const std::vector<Rule> RULES = {
    {"1002", "03", "", "AMD Radeon graphics",
     {"amdgpu", "snd_hda_intel"},
     {"firmware-amd-graphics", "xserver-xorg-video-amdgpu", "mesa-vulkan-drivers", "mesa-va-drivers"}},
    {"8086", "03", "", "Intel graphics", {"i915"}, {"xserver-xorg-video-intel"}},
    {"10de", "03", "", "NVIDIA graphics", {"nouveau"}, {"firmware-misc-nonfree"}},
    {"15ad", "03", "", "VMware graphics", {"vmwgfx"}, {"xserver-xorg-video-vmware"}},
    {"1234", "03", "", "QEMU graphics", {"bochs_drm", "virtio_gpu", "qxl"}, {}},
    {"1b36", "03", "", "QEMU graphics", {"qxl", "virtio_gpu"}, {}},
    {"1af4", "03", "", "VirtIO graphics", {"virtio_gpu"}, {}},
    {"80ee", "03", "", "VirtualBox graphics", {"vboxvideo"}, {}},
    {"1002", "04", "15de", "AMD HDMI audio",
     {"snd_hda_intel", "snd_hda_codec_hdmi"}, {"firmware-amd-graphics"}},
    {"1022", "04", "15e2", "AMD audio coprocessor",
     {"snd_pci_acp3x", "snd_rn_pci_acp3x"}, {}},
    {"1022", "04", "", "AMD audio",
     {"snd_hda_intel", "snd_hda_codec_hdmi", "snd_hda_codec_realtek"}, {}},
    {"1002", "04", "", "AMD HDMI audio",
     {"snd_hda_intel", "snd_hda_codec_hdmi", "snd_hda_codec_realtek"},
     {"firmware-amd-graphics"}},
    {"8086", "04", "", "Intel audio",
     {"snd_hda_intel", "snd_hda_codec_hdmi", "snd_hda_codec_realtek"},
     {"firmware-intel-sound", "firmware-sof-signed"}},
    {"10ec", "02", "c821", "Realtek RTL8821CE Wi-Fi",
     {"rtw88_8821ce", "rtw88_pci", "rtw88_core"}, {"firmware-realtek", "wpasupplicant"}},
    {"10ec", "02", "c822", "Realtek RTL8822CE Wi-Fi",
     {"rtw88_8822ce", "rtw88_pci", "rtw88_core"}, {"firmware-realtek", "wpasupplicant"}},
    {"10ec", "02", "b822", "Realtek RTL8822BE Wi-Fi",
     {"rtw88_8822be", "rtw88_pci", "rtw88_core"}, {"firmware-realtek", "wpasupplicant"}},
    {"10ec", "02", "b852", "Realtek RTL8852BE Wi-Fi",
     {"rtw89_8852be", "rtw89_pci", "rtw89_core"}, {"firmware-realtek", "wpasupplicant"}},
    {"10ec", "02", "8168", "Realtek Ethernet", {"r8169"}, {"firmware-realtek"}},
    {"10ec", "02", "8125", "Realtek 2.5G Ethernet", {"r8169"}, {}},
    {"10ec", "02", "", "Realtek network",
     {"r8169", "rtw88_8822ce", "rtw88_8822be", "rtw89_8852ae", "rtw89_8852be", "rtw89_8852ce"},
     {"firmware-realtek", "wpasupplicant"}},
    {"8086", "02", "", "Intel network",
     {"e1000e", "igb", "igc", "iwlwifi", "iwlmvm"}, {"firmware-iwlwifi", "wpasupplicant"}},
    {"168c", "02", "", "Atheros network",
     {"ath9k", "ath10k_pci", "ath11k_pci"}, {"firmware-atheros", "wpasupplicant"}},
    {"14e4", "02", "", "Broadcom network",
     {"brcmfmac", "bnx2", "tg3"}, {"firmware-brcm80211", "wpasupplicant"}},
    {"14c3", "02", "", "MediaTek network",
     {"mt7921e", "mt7615e", "mt76x2e"}, {"firmware-misc-nonfree", "wpasupplicant"}},
    {"1af4", "02", "", "VirtIO network", {"virtio_net"}, {}},
    {"15ad", "02", "", "VMware network", {"vmxnet3"}, {}},
    {"1022", "08", "", "AMD system controller", {"pinctrl-amd", "ccp", "k10temp"}, {}},
    {"1022", "0c", "", "AMD serial controller", {"i2c-piix4", "i2c-designware-platform"}, {}},
    {"1022", "10", "", "AMD crypto controller", {"ccp"}, {}},
    {"1022", "13", "", "AMD processor controller", {"k10temp"}, {}},
};

static const char *DOC =
    "sabyOS HDMI and display driver helper (Hotfix 38).\n"
    "\n"
    "Checks the graphics driver, firmware and X11 tools that an HDMI or\n"
    "DisplayPort monitor needs on a laptop. It installs missing Debian driver\n"
    "packages online, removes 'nomodeset' from the installed GRUB settings and\n"
    "loads the graphics and HDMI audio kernel modules.\n"
    "\n"
    "The desktop session turns on a connected monitor: sabyos-display-hotplug\n"
    "runs at LXDE login and uses xrandr to enable new HDMI/DisplayPort outputs.\n"
    "\n"
    "Usage:\n"
    "  sabyos-hdmi status     JSON report: GPUs, driver, HDMI connectors, packages\n"
    "  sabyos-hdmi detect     short text report\n"
    "  sabyos-hdmi drivers    detected laptop hardware and the Linux drivers\n"
    "  sudo sabyos-hdmi fix   install missing drivers and fix GRUB now\n"
    "  sabyos-hdmi --auto     boot service mode: quiet, wait for Internet if needed\n"
    "  sabyos-hdmi help\n"
    "SABYOS_ROOT is used by host tests only.";

static std::string rootPath(const QString &p) { return PRE + p.toStdString(); }
static std::string rootPath(const char *p) { return PRE + std::string(p); }
static std::string rootPath(const std::string &p) { return PRE + p; }

static bool readFile(const std::string &path, std::string &out)
{
    QFile f(QString::fromStdString(path));
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QByteArray data = f.readAll();
    out.assign(data.constData(), (size_t)data.size());
    return true;
}

static std::string readSmall(const std::string &path)
{
    std::string s;
    if (!readFile(path, s)) return "";
    size_t a = s.find_first_not_of(" \t\r\n\f\v");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n\f\v");
    return s.substr(a, b - a + 1);
}

static std::string strip(const std::string &s)
{
    size_t a = s.find_first_not_of(" \t\r\n\f\v");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n\f\v");
    return s.substr(a, b - a + 1);
}

static std::vector<std::string> splitLines(const std::string &text)
{
    std::vector<std::string> out;
    if (text.empty()) return out;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t nl = text.find('\n', pos);
        std::string line = text.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        out.push_back(line);
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    if (text.back() == '\n' && !out.empty()) out.pop_back();
    return out;
}

static std::vector<std::string> splitWs(const std::string &s)
{
    std::vector<std::string> out;
    std::istringstream ss(s);
    std::string tok;
    while (ss >> tok) out.push_back(tok);
    return out;
}

static std::string lower(std::string s)
{
    for (char &c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

static bool startsWith(const std::string &s, const std::string &prefix)
{
    return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}

static bool endsWith(const std::string &s, const std::string &suffix)
{
    return s.size() >= suffix.size() &&
           s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

static bool isExecutableFile(const std::string &p)
{
    struct stat st;
    return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode) && access(p.c_str(), X_OK) == 0;
}

static bool pathExists(const std::string &p)
{
    struct stat st;
    return stat(p.c_str(), &st) == 0;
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

static void appendLog(const std::string &text)
{
    const std::string path = rootPath(LOG_PATH);
    const QString dir = QFileInfo(QString::fromStdString(path)).absolutePath();
    QDir().mkpath(dir);
    QFile f(QString::fromStdString(path));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Append)) return;
    QDateTime now = QDateTime::currentDateTime();
    const QString line = now.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")) + " " +
                         QString::fromStdString(text) + "\n";
    f.write(line.toUtf8());
}

static QString jsonEscape(const QString &s)
{
    QString out = QStringLiteral("\"");
    const QByteArray utf8 = s.toUtf8();
    for (int i = 0; i < utf8.size(); ++i) {
        unsigned char c = (unsigned char)utf8.at(i);
        switch (c) {
        case '"': out += QStringLiteral("\\\""); break;
        case '\\': out += QStringLiteral("\\\\"); break;
        case '\b': out += QStringLiteral("\\b"); break;
        case '\f': out += QStringLiteral("\\f"); break;
        case '\n': out += QStringLiteral("\\n"); break;
        case '\r': out += QStringLiteral("\\r"); break;
        case '\t': out += QStringLiteral("\\t"); break;
        default:
            if (c < 0x20) out += QStringLiteral("\\u%1").arg((int)c, 4, 16, QLatin1Char('0'));
            else if (c < 0x80) out += QChar((ushort)c);
            else {
                uint cp = c;
                int n = 0;
                if ((c & 0xe0) == 0xc0) { cp = c & 0x1f; n = 1; }
                else if ((c & 0xf0) == 0xe0) { cp = c & 0x0f; n = 2; }
                else if ((c & 0xf8) == 0xf0) { cp = c & 0x07; n = 3; }
                bool ok = i + n < utf8.size();
                for (int k = 1; ok && k <= n; ++k) {
                    unsigned char cc = (unsigned char)utf8.at(i + k);
                    if ((cc & 0xc0) != 0x80) ok = false;
                    else cp = (cp << 6) | (cc & 0x3f);
                }
                if (ok) {
                    i += n;
                    if (cp <= 0xffff)
                        out += QStringLiteral("\\u%1").arg(cp, 4, 16, QLatin1Char('0'));
                    else {
                        cp -= 0x10000;
                        out += QStringLiteral("\\u%1\\u%2")
                                   .arg(0xd800 + (cp >> 10), 4, 16, QLatin1Char('0'))
                                   .arg(0xdc00 + (cp & 0x3ff), 4, 16, QLatin1Char('0'));
                    }
                } else {
                    out += QStringLiteral("\\u%1").arg((int)c, 4, 16, QLatin1Char('0'));
                }
            }
        }
    }
    out += QStringLiteral("\"");
    return out;
}

static QString dumpJson(const QJsonValue &v, int ind)
{
    const QString pad(ind, QLatin1Char(' '));
    const QString pad2(ind + 2, QLatin1Char(' '));
    if (v.isUndefined() || v.isNull()) return QStringLiteral("null");
    if (v.isBool()) return v.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    if (v.isDouble()) {
        double d = v.toDouble();
        if (std::isfinite(d) && d == std::floor(d) && std::fabs(d) < 1e15)
            return QString::number((qlonglong)d);
        return QString::number(d, 'g', 15);
    }
    if (v.isString()) return jsonEscape(v.toString());
    if (v.isArray()) {
        const QJsonArray a = v.toArray();
        if (a.isEmpty()) return QStringLiteral("[]");
        QString out = QStringLiteral("[\n");
        for (int i = 0; i < a.size(); ++i) {
            out += pad2 + dumpJson(a.at(i), ind + 2);
            if (i + 1 < a.size()) out += QLatin1Char(',');
            out += QLatin1Char('\n');
        }
        out += pad + QStringLiteral("]");
        return out;
    }
    if (v.isObject()) {
        const QJsonObject o = v.toObject();
        if (o.isEmpty()) return QStringLiteral("{}");
        QString out = QStringLiteral("{\n");
        QStringList keys = o.keys();
        keys.sort(Qt::CaseSensitive);
        for (int i = 0; i < keys.size(); ++i) {
            out += pad2 + jsonEscape(keys.at(i)) + QStringLiteral(": ") +
                   dumpJson(o.value(keys.at(i)), ind + 2);
            if (i + 1 < keys.size()) out += QLatin1Char(',');
            out += QLatin1Char('\n');
        }
        out += pad + QStringLiteral("}");
        return out;
    }
    return QStringLiteral("null");
}

static void emitJson(const QJsonObject &o)
{
    QTextStream out(stdout);
    out << dumpJson(o, 0) << "\n";
}

struct RunResult {
    int rc = -1;
    std::string out;
};

static RunResult runCmd(const QStringList &cmd, int timeoutMs,
                        const QMap<QString, QString> *env = nullptr)
{
    RunResult res;
    if (cmd.isEmpty()) { res.out = "empty command"; return res; }
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.setStandardInputFile(QProcess::nullDevice());
    if (env) {
        QProcessEnvironment pe = QProcessEnvironment::systemEnvironment();
        for (auto it = env->constBegin(); it != env->constEnd(); ++it)
            pe.insert(it.key(), it.value());
        p.setProcessEnvironment(pe);
    }
    p.setProgram(cmd.first());
    p.setArguments(cmd.mid(1));
    p.start();
    if (!p.waitForStarted(5000)) {
        res.rc = -1;
        res.out = p.errorString().toStdString();
        return res;
    }
    if (!p.waitForFinished(timeoutMs)) {
        p.kill();
        p.waitForFinished(1000);
        res.rc = -1;
        res.out = "timed out";
        return res;
    }
    res.out = p.readAllStandardOutput().toStdString();
    res.rc = p.exitStatus() == QProcess::CrashExit ? -1 : p.exitCode();
    return res;
}

static std::string whichTool(const QString &name, const QStringList &fallbacks = {})
{
    const QString found = QStandardPaths::findExecutable(name);
    if (!found.isEmpty()) return found.toStdString();
    for (const QString &p : fallbacks) {
        for (const std::string &c : {rootPath(p), p.toStdString()})
            if (isExecutableFile(c)) return c;
    }
    return "";
}

static std::string normHex(const std::string &text, int width)
{
    std::string t = lower(strip(text));
    if (t.rfind("0x", 0) == 0) t = t.substr(2);
    if (t.empty() || (int)t.size() > width) return "";
    for (char c : t)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return "";
    while ((int)t.size() < width) t = "0" + t;
    return t;
}

static std::string normId(const std::string &text) { return normHex(text, 4); }

static std::string symlinkBase(const std::string &path)
{
    char buf[4096];
    ssize_t n = readlink(path.c_str(), buf, sizeof(buf) - 1);
    if (n <= 0) return "";
    buf[n] = '\0';
    std::string target(buf);
    while (!target.empty() && target.back() == '/') target.pop_back();
    size_t slash = target.rfind('/');
    return slash == std::string::npos ? target : target.substr(slash + 1);
}

static QJsonArray gpus()
{
    QJsonArray out;
    std::string base = rootPath("/sys/class/drm");
    const char *dr = std::getenv("SABYOS_DRM");
    if (dr && *dr) base = dr;
    QDir dir(QString::fromStdString(base));
    QStringList names = dir.entryList(QDir::AllEntries | QDir::NoDotAndDotDot);
    std::vector<std::string> sorted;
    for (const QString &n : names) sorted.push_back(n.toStdString());
    std::sort(sorted.begin(), sorted.end());
    QRegularExpression re(QStringLiteral("^card\\d+$"));
    for (const std::string &name : sorted) {
        if (!re.match(QString::fromStdString(name)).hasMatch()) continue;
        std::string folder = base + "/" + name + "/device";
        if (!isDir(folder)) continue;
        QJsonObject g;
        g.insert(QStringLiteral("card"), QString::fromStdString(name));
        g.insert(QStringLiteral("vendor"), QString::fromStdString(normId(readSmall(folder + "/vendor"))));
        g.insert(QStringLiteral("device"), QString::fromStdString(normId(readSmall(folder + "/device"))));
        g.insert(QStringLiteral("driver"), QString::fromStdString(symlinkBase(folder + "/driver")));
        out.append(g);
    }
    return out;
}

static QJsonArray connectors()
{
    QJsonArray out;
    std::string base = rootPath("/sys/class/drm");
    const char *dr = std::getenv("SABYOS_DRM");
    if (dr && *dr) base = dr;
    QDir dir(QString::fromStdString(base));
    QStringList names = dir.entryList(QDir::AllEntries | QDir::NoDotAndDotDot);
    std::vector<std::string> sorted;
    for (const QString &n : names) sorted.push_back(n.toStdString());
    std::sort(sorted.begin(), sorted.end());
    QRegularExpression re(QStringLiteral("^(card\\d+)-(.+)$"));
    for (const std::string &name : sorted) {
        auto m = re.match(QString::fromStdString(name));
        if (!m.hasMatch()) continue;
        std::string part2 = m.captured(2).toStdString();
        if (lower(part2).rfind("writeback", 0) == 0) continue;
        std::string folder = base + "/" + name;
        std::string statusPath = folder + "/status";
        if (!isRegular(statusPath)) continue;
        std::string status = readSmall(statusPath);
        std::string enabled = readSmall(folder + "/enabled");
        QJsonObject c;
        c.insert(QStringLiteral("name"), QString::fromStdString(part2));
        c.insert(QStringLiteral("card"), m.captured(1));
        c.insert(QStringLiteral("sysfs"), QString::fromStdString(name));
        c.insert(QStringLiteral("status"), QString::fromStdString(status.empty() ? "unknown" : status));
        c.insert(QStringLiteral("enabled"), QString::fromStdString(enabled.empty() ? "unknown" : enabled));
        out.append(c);
    }
    return out;
}

static bool isExternal(const std::string &name)
{
    static const std::regex re("^(eDP|LVDS|DSI)", std::regex::icase);
    if (std::regex_search(name, re)) return false;
    if (lower(name).rfind("writeback", 0) == 0) return false;
    return true;
}

static bool gpuDriverOk(const QJsonObject &gpu)
{
    const std::string driver = gpu.value(QStringLiteral("driver")).toString().toStdString();
    const std::string vendor = gpu.value(QStringLiteral("vendor")).toString().toStdString();
    static const std::set<std::string> bad = {"", "simpledrm", "efifb", "vesa", "fbdev", "vga16fb"};
    if (bad.count(driver)) return false;
    if (vendor == "1002") return driver == "amdgpu";
    if (vendor == "8086") return driver == "i915" || driver == "xe";
    if (vendor == "10de") return driver == "nouveau" || driver == "nvidia" || driver == "nvidia_drm";
    return true;
}

static QJsonArray scanPci()
{
    QJsonArray out;
    std::string base = rootPath("/sys/bus/pci/devices");
    const char *pd = std::getenv("SABYOS_PCI_DIR");
    if (pd && *pd) base = pd;
    QDir dir(QString::fromStdString(base));
    QStringList names = dir.entryList(QDir::AllEntries | QDir::NoDotAndDotDot);
    std::vector<std::string> sorted;
    for (const QString &n : names) sorted.push_back(n.toStdString());
    std::sort(sorted.begin(), sorted.end());
    for (const std::string &slot : sorted) {
        std::string folder = base + "/" + slot;
        if (!isDir(folder)) continue;
        std::string vendor = normId(readSmall(folder + "/vendor"));
        std::string device = normId(readSmall(folder + "/device"));
        std::string klass = normHex(readSmall(folder + "/class"), 6);
        if (vendor.empty() && device.empty() && klass.empty()) continue;
        QJsonObject o;
        o.insert(QStringLiteral("slot"), QString::fromStdString(slot));
        o.insert(QStringLiteral("vendor"), QString::fromStdString(vendor));
        o.insert(QStringLiteral("device"), QString::fromStdString(device));
        o.insert(QStringLiteral("class"), QString::fromStdString(klass));
        out.append(o);
    }
    return out;
}

static QJsonArray hardwareReport()
{
    QJsonArray out;
    for (const QJsonValue &v : scanPci()) {
        QJsonObject dev = v.toObject();
        const std::string vendor = dev.value(QStringLiteral("vendor")).toString().toStdString();
        const std::string device = dev.value(QStringLiteral("device")).toString().toStdString();
        const std::string klass = dev.value(QStringLiteral("class")).toString().toStdString();
        const Rule *found = nullptr;
        for (const Rule &r : RULES) {
            if (vendor != r.vendor) continue;
            if (!startsWith(klass, r.cls)) continue;
            if (r.device[0] != '\0' && device != r.device) continue;
            found = &r;
            break;
        }
        if (!found) continue;
        dev.insert(QStringLiteral("name"), QString::fromLatin1(found->name));
        QJsonArray mods, pkgs;
        for (const char *m : found->modules) mods.append(QString::fromLatin1(m));
        for (const char *p : found->packages) pkgs.append(QString::fromLatin1(p));
        dev.insert(QStringLiteral("modules"), mods);
        dev.insert(QStringLiteral("packages"), pkgs);
        out.append(dev);
    }
    return out;
}

static bool packageInstalled(const QString &pkg)
{
    std::string tool = whichTool(QStringLiteral("dpkg-query"), {QStringLiteral("/usr/bin/dpkg-query")});
    if (tool.empty()) return false;
    RunResult r = runCmd({QString::fromStdString(tool), QStringLiteral("-W"),
                          QStringLiteral("-f=${Status}"), pkg}, 15000);
    return r.rc == 0 && r.out.find("install ok installed") != std::string::npos;
}

static bool firmwareComplete(const QString &pkg)
{
    std::string path = rootPath("/var/lib/dpkg/info/" + pkg + ".list");
    std::string text;
    if (!readFile(path, text)) return true;
    for (const std::string &line : splitLines(text)) {
        std::string s = strip(line);
        if (!(startsWith(s, "/lib/firmware/") || startsWith(s, "/usr/lib/firmware/"))) continue;
        if (endsWith(s, "/")) continue;
        if (!pathExists(rootPath(s))) return false;
    }
    return true;
}

static QJsonObject status()
{
    QJsonArray gpuList = gpus();
    QJsonArray gpuOut;
    bool allDriversOk = !gpuList.isEmpty();
    std::set<std::string> driverSet;
    for (const QJsonValue &v : gpuList) {
        QJsonObject g = v.toObject();
        bool ok = gpuDriverOk(g);
        g.insert(QStringLiteral("driver_ok"), ok);
        if (!ok) allDriversOk = false;
        const QString d = g.value(QStringLiteral("driver")).toString();
        if (!d.isEmpty()) driverSet.insert(d.toStdString());
        gpuOut.append(g);
    }
    QJsonArray hw = hardwareReport();
    QStringList packages;
    QJsonArray modulesArr;
    std::vector<std::string> modules;
    for (const QJsonValue &v : hw) {
        QJsonObject item = v.toObject();
        for (const QJsonValue &p : item.value(QStringLiteral("packages")).toArray()) {
            if (!packages.contains(p.toString())) packages << p.toString();
        }
        for (const QJsonValue &m : item.value(QStringLiteral("modules")).toArray()) {
            if (std::find(modules.begin(), modules.end(), m.toString().toStdString()) == modules.end())
                modules.push_back(m.toString().toStdString());
        }
    }
    for (const char *p : GENERIC_PACKAGES) {
        if (!packages.contains(QString::fromLatin1(p))) packages << QString::fromLatin1(p);
    }
    QJsonObject packageStates;
    QJsonArray missing, reinstall;
    for (const QString &p : packages) {
        if (!packageInstalled(p)) {
            packageStates.insert(p, QStringLiteral("missing"));
            missing.append(p);
        } else if (p.startsWith(QStringLiteral("firmware-")) && !firmwareComplete(p)) {
            packageStates.insert(p, QStringLiteral("repair needed"));
            reinstall.append(p);
        } else {
            packageStates.insert(p, QStringLiteral("installed"));
        }
    }
    QJsonArray conns = connectors();
    QJsonArray external, extDisabled;
    for (const QJsonValue &v : conns) {
        QJsonObject c = v.toObject();
        const QString name = c.value(QStringLiteral("name")).toString();
        if (c.value(QStringLiteral("status")).toString() == QLatin1String("connected") &&
            isExternal(name.toStdString())) {
            external.append(name);
            if (c.value(QStringLiteral("enabled")).toString() != QLatin1String("enabled"))
                extDisabled.append(name);
        }
    }
    std::vector<std::string> cmdline = splitWs(readSmall(rootPath("/proc/cmdline")));
    bool nomodeset = std::find(cmdline.begin(), cmdline.end(), "nomodeset") != cmdline.end();
    bool live = std::find(cmdline.begin(), cmdline.end(), "boot=live") != cmdline.end();
    QJsonObject modObj;
    for (const std::string &m : modules)
        modObj.insert(QString::fromStdString(m), pathExists(rootPath("/sys/module/" + m)));
    std::string gpuDriver;
    {
        bool first = true;
        for (const std::string &d : driverSet) {
            if (!first) gpuDriver += ", ";
            gpuDriver += d;
            first = false;
        }
    }
    const bool driversOk = allDriversOk;
    const bool ok = driversOk && !nomodeset && missing.isEmpty() && reinstall.isEmpty();

    QJsonObject o;
    o.insert(QStringLiteral("ok"), ok);
    o.insert(QStringLiteral("gpus"), gpuOut);
    o.insert(QStringLiteral("driver_ok"), driversOk);
    o.insert(QStringLiteral("gpu_driver"), QString::fromStdString(gpuDriver));
    o.insert(QStringLiteral("nomodeset"), nomodeset);
    o.insert(QStringLiteral("live"), live);
    o.insert(QStringLiteral("connectors"), conns);
    o.insert(QStringLiteral("external_connected"), external);
    o.insert(QStringLiteral("external_disabled"), extDisabled);
    o.insert(QStringLiteral("packages"), packageStates);
    o.insert(QStringLiteral("missing"), missing);
    o.insert(QStringLiteral("reinstall"), reinstall);
    o.insert(QStringLiteral("modules"), modObj);
    o.insert(QStringLiteral("marker"), pathExists(rootPath(OK_MARKER)));
    o.insert(QStringLiteral("needs_fix"), !missing.isEmpty() || !reinstall.isEmpty() || nomodeset ||
                                           (!gpuList.isEmpty() && !driversOk));
    return o;
}

static bool removeNomodeset()
{
    if (!isRegular(rootPath("/boot/grub/grub.cfg"))) return false;
    std::vector<std::string> files{rootPath("/etc/default/grub")};
    std::string folder = rootPath("/etc/default/grub.d");
    QDir d(QString::fromStdString(folder));
    QStringList names = d.entryList(QDir::Files | QDir::NoDotAndDotDot);
    names.sort();
    for (const QString &n : names)
        if (n.endsWith(QStringLiteral(".cfg")))
            files.push_back(folder + "/" + n.toStdString());
    std::vector<std::string> changed;
    for (const std::string &path : files) {
        if (!isRegular(path)) continue;
        std::string text;
        if (!readFile(path, text)) continue;
        std::vector<std::string> out;
        bool fileChanged = false;
        for (const std::string &line : splitLines(text)) {
            std::string newLine = line;
            std::string s = strip(line);
            if (startsWith(s, "GRUB_CMDLINE_LINUX_DEFAULT=") || startsWith(s, "GRUB_CMDLINE_LINUX=")) {
                size_t eq = line.find('=');
                if (eq != std::string::npos) {
                    std::string key = line.substr(0, eq);
                    std::string val = strip(line.substr(eq + 1));
                    std::string quote;
                    if (val.size() >= 2 && val.front() == val.back() &&
                        (val.front() == '"' || val.front() == '\'')) {
                        quote = val.substr(0, 1);
                        val = val.substr(1, val.size() - 2);
                    }
                    std::vector<std::string> words = splitWs(val);
                    if (std::find(words.begin(), words.end(), "nomodeset") != words.end()) {
                        words.erase(std::remove(words.begin(), words.end(), std::string("nomodeset")), words.end());
                        std::string joined;
                        for (size_t i = 0; i < words.size(); ++i) {
                            if (i) joined += " ";
                            joined += words[i];
                        }
                        newLine = key + "=" + quote + joined + quote;
                        fileChanged = true;
                    }
                }
            }
            out.push_back(newLine);
        }
        if (fileChanged) {
            std::string content;
            for (const std::string &l : out) content += l + "\n";
            std::string tmp = path + ".sabyos-tmp";
            QFile f(QString::fromStdString(tmp));
            if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                f.write(content.c_str());
                f.close();
                chmod(tmp.c_str(), 0644);
                if (rename(tmp.c_str(), path.c_str()) == 0) changed.push_back(path);
            }
        }
    }
    if (changed.empty()) return false;
    std::string updater = whichTool(QStringLiteral("update-grub"),
                                    {QStringLiteral("/usr/sbin/update-grub"), QStringLiteral("/usr/bin/update-grub")});
    if (!updater.empty()) {
        RunResult r = runCmd({QString::fromStdString(updater)}, 120000);
        std::vector<std::string> tail = splitLines(strip(r.out));
        appendLog("update-grub rc=" + std::to_string(r.rc) + ": " +
                  (tail.empty() ? std::string("") : tail.back()));
    }
    return true;
}

static bool tcpReachable(int timeoutMs)
{
    struct addrinfo hints;
    std::memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    struct addrinfo *res = nullptr;
    if (getaddrinfo("deb.debian.org", "80", &hints, &res) != 0 || !res) return false;
    bool ok = false;
    for (struct addrinfo *ai = res; ai && !ok; ai = ai->ai_next) {
        int fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (fd < 0) continue;
        int flags = fcntl(fd, F_GETFL, 0);
        fcntl(fd, F_SETFL, flags | O_NONBLOCK);
        int rc = connect(fd, ai->ai_addr, ai->ai_addrlen);
        if (rc == 0) ok = true;
        else if (errno == EINPROGRESS) {
            struct pollfd pfd;
            pfd.fd = fd;
            pfd.events = POLLOUT;
            if (poll(&pfd, 1, timeoutMs) > 0) {
                int err = 0;
                socklen_t len = sizeof(err);
                if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) == 0 && err == 0) ok = true;
            }
        }
        close(fd);
    }
    freeaddrinfo(res);
    return ok;
}

static bool networkAvailable(int waitSeconds)
{
    const char *flagPtr = std::getenv("SABYOS_HDMI_NET");
    std::string flag = flagPtr ? flagPtr : "";
    if (flag == "0") return false;
    if (flag == "1" || !PRE.empty()) return true;
    if (waitSeconds <= 0) return true;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(waitSeconds);
    for (;;) {
        if (tcpReachable(5000)) return true;
        if (std::chrono::steady_clock::now() >= deadline) return false;
        std::this_thread::sleep_for(std::chrono::seconds(5));
    }
}

static int envWaitInt(const char *name, int fallback)
{
    const char *v = std::getenv(name);
    if (!v || !*v) return fallback;
    bool ok = false;
    int n = QString::fromLatin1(v).toInt(&ok);
    return ok ? n : fallback;
}

static QMap<QString, QString> aptEnv()
{
    QMap<QString, QString> env;
    env.insert(QStringLiteral("DEBIAN_FRONTEND"), QStringLiteral("noninteractive"));
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    env.insert(QStringLiteral("APT_LISTCHANGES_FRONTEND"), QStringLiteral("none"));
    return env;
}

static QStringList aptBase(const QString &apt)
{
    return {apt, QStringLiteral("-o"), QStringLiteral("APT::Sandbox::User=root"),
            QStringLiteral("-o"), QStringLiteral("Acquire::Check-Date=false"),
            QStringLiteral("-o"), QStringLiteral("Acquire::http::Timeout=20"),
            QStringLiteral("-o"), QStringLiteral("Acquire::https::Timeout=20"),
            QStringLiteral("-o"), QStringLiteral("Acquire::Retries=1"),
            QStringLiteral("-o"), QStringLiteral("DPkg::Lock::Timeout=300")};
}

static std::string tailJoined(const std::string &out, int n, const char *sep)
{
    std::vector<std::string> lines = splitLines(strip(out));
    if (lines.size() > (size_t)n) lines.erase(lines.begin(), lines.end() - n);
    std::string joined;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i) joined += sep;
        joined += lines[i];
    }
    return joined;
}

static std::string joinList(const QStringList &list, const char *sep = ", ")
{
    std::string out;
    for (int i = 0; i < list.size(); ++i) {
        if (i) out += sep;
        out += list.at(i).toStdString();
    }
    return out;
}

static std::string joinList(const std::vector<std::string> &list, const char *sep = ", ")
{
    std::string out;
    for (size_t i = 0; i < list.size(); ++i) {
        if (i) out += sep;
        out += list[i];
    }
    return out;
}

static void installPackages(const QStringList &missing, const QStringList &reinstall,
                            std::string &msg, QStringList &failed)
{
    msg.clear();
    failed.clear();
    std::string apt = whichTool(QStringLiteral("apt-get"), {QStringLiteral("/usr/bin/apt-get")});
    if (apt.empty()) {
        msg = "apt-get was not found.";
        failed = missing + reinstall;
        return;
    }
    QMap<QString, QString> env = aptEnv();
    QStringList base = aptBase(QString::fromStdString(apt));
    appendLog("apt-get update");
    RunResult r = runCmd(base + QStringList{QStringLiteral("update")}, 240000, &env);
    if (r.rc != 0) {
        appendLog("apt-get update failed (rc=" + std::to_string(r.rc) + "): " +
                  tailJoined(r.out, 4, "\n"));
        msg = "The package list could not be downloaded. Check the Internet connection.";
        failed = missing + reinstall;
        return;
    }
    if (!missing.isEmpty()) {
        appendLog("apt-get install: " + joinList(missing, " "));
        r = runCmd(base + QStringList{QStringLiteral("-y"), QStringLiteral("--no-install-recommends"),
                                      QStringLiteral("install")} + missing, APT_TIMEOUT_MS, &env);
        if (r.rc != 0)
            appendLog("apt-get install failed (rc=" + std::to_string(r.rc) + "): " +
                      tailJoined(r.out, 5, "\n"));
        for (const QString &p : missing)
            if (!packageInstalled(p)) failed.append(p);
    }
    if (!reinstall.isEmpty()) {
        appendLog("apt-get --reinstall: " + joinList(reinstall, " "));
        r = runCmd(base + QStringList{QStringLiteral("-y"), QStringLiteral("--no-install-recommends"),
                                      QStringLiteral("--reinstall"), QStringLiteral("install")} + reinstall,
                   APT_TIMEOUT_MS, &env);
        if (r.rc != 0)
            appendLog("apt-get --reinstall failed (rc=" + std::to_string(r.rc) + "): " +
                      tailJoined(r.out, 5, "\n"));
        for (const QString &p : reinstall)
            if (!packageInstalled(p) || !firmwareComplete(p)) failed.append(p);
    }
    if (!failed.isEmpty()) {
        msg = "Some driver packages could not be installed: " + joinList(failed, ", ");
        return;
    }
}

static std::string packageVersion(const QString &pkg)
{
    std::string tool = whichTool(QStringLiteral("dpkg-query"), {QStringLiteral("/usr/bin/dpkg-query")});
    if (tool.empty()) return "";
    RunResult r = runCmd({QString::fromStdString(tool), QStringLiteral("-W"),
                          QStringLiteral("-f=${Version}"), pkg}, 15000);
    return r.rc == 0 ? strip(r.out) : "";
}

static int firmwareDate(const std::string &version)
{
    if (version.size() < 8) return 0;
    for (int i = 0; i < 8; ++i)
        if (!std::isdigit((unsigned char)version[i])) return 0;
    return std::atoi(version.substr(0, 8).c_str());
}

static void writeTextFile(const std::string &path, const std::string &text)
{
    QDir().mkpath(QFileInfo(QString::fromStdString(path)).absolutePath());
    QFile f(QString::fromStdString(path));
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) f.write(text.c_str());
}

static std::string upgradeAmdFirmware(const QJsonArray &hw)
{
    const char *noapt = std::getenv("SABYOS_HDMI_NOAPT");
    if (noapt && *noapt) return "";
    if (pathExists(rootPath(AMD_FW_MARKER))) return "";
    bool amd = false;
    for (const QJsonValue &v : hw) {
        QJsonObject item = v.toObject();
        if (item.value(QStringLiteral("vendor")).toString() == QLatin1String("1002") &&
            startsWith(item.value(QStringLiteral("class")).toString().toStdString(), "03")) {
            amd = true;
            break;
        }
    }
    if (!amd) return "";
    std::string old = packageVersion(QStringLiteral("firmware-amd-graphics"));
    if (!old.empty() && firmwareDate(old) >= MIN_AMD_FW) {
        writeTextFile(rootPath(AMD_FW_MARKER), "firmware-amd-graphics " + old + "\n");
        return "";
    }
    std::string apt = whichTool(QStringLiteral("apt-get"), {QStringLiteral("/usr/bin/apt-get")});
    if (apt.empty()) return "";
    int wait = envWaitInt("SABYOS_HDMI_WAIT", NET_WAIT);
    if (!networkAvailable(wait)) {
        std::string msg = "No Internet connection; newer AMD graphics firmware was not installed.";
        appendLog(msg);
        return msg;
    }
    {
        std::string src = rootPath(BACKPORTS_FILE);
        std::string text;
        if (isRegular(src)) readFile(src, text);
        if (text.find("bookworm-backports") == std::string::npos) {
            QDir().mkpath(QFileInfo(QString::fromStdString(src)).absolutePath());
            QFile f(QString::fromStdString(src));
            if (!f.open(QIODevice::WriteOnly | QIODevice::Append)) {
                appendLog("Could not write the backports source: " + f.errorString().toStdString());
                return "";
            }
            if (!strip(text).empty() && !text.empty() && text.back() != '\n') f.write("\n");
            f.write((std::string(BACKPORTS_LINE) + "\n").c_str());
        }
    }
    QMap<QString, QString> env = aptEnv();
    QStringList base = aptBase(QString::fromStdString(apt));
    appendLog("apt-get update (AMD firmware)");
    RunResult r = runCmd(base + QStringList{QStringLiteral("update")}, 240000, &env);
    if (r.rc != 0) {
        appendLog("apt-get update for AMD firmware failed (rc=" + std::to_string(r.rc) + "): " +
                  tailJoined(r.out, 3, " | "));
        return "Could not download the package list for the newer AMD graphics firmware.";
    }
    appendLog("apt-get install -t bookworm-backports firmware-amd-graphics");
    r = runCmd(base + QStringList{QStringLiteral("-y"), QStringLiteral("--no-install-recommends"),
                                  QStringLiteral("-t"), QStringLiteral("bookworm-backports"),
                                  QStringLiteral("install"), QStringLiteral("firmware-amd-graphics")},
               900000, &env);
    std::string newVer = packageVersion(QStringLiteral("firmware-amd-graphics"));
    if (r.rc != 0 || firmwareDate(newVer) <= firmwareDate(old)) {
        appendLog("AMD firmware upgrade failed (rc=" + std::to_string(r.rc) + ", version " +
                  newVer + "): " + tailJoined(r.out, 4, " | "));
        return "The newer AMD graphics firmware could not be installed.";
    }
    if (PRE.empty()) {
        std::string initramfs = whichTool(QStringLiteral("update-initramfs"),
                                          {QStringLiteral("/usr/sbin/update-initramfs"),
                                           QStringLiteral("/sbin/update-initramfs")});
        if (!initramfs.empty()) {
            appendLog("update-initramfs -u -k all");
            RunResult ir = runCmd({QString::fromStdString(initramfs), QStringLiteral("-u"),
                                   QStringLiteral("-k"), QStringLiteral("all")}, 300000, &env);
            if (ir.rc != 0)
                appendLog("update-initramfs rc=" + std::to_string(ir.rc) + ": " +
                          tailJoined(ir.out, 3, " | "));
        }
    }
    writeTextFile(rootPath(AMD_FW_MARKER), "firmware-amd-graphics " + newVer + "\n");
    std::string msg = "Installed newer AMD graphics firmware " + newVer + " (was " +
                      (old.empty() ? "none" : old) +
                      ") from bookworm-backports and updated the initramfs.";
    appendLog(msg);
    return msg;
}

static std::string installIpDiscoveryFirmware()
{
    std::string helper;
    for (const std::string &cand : {rootPath("/usr/local/bin/sabyos-amd-ip-firmware"),
                                    std::string("/usr/local/bin/sabyos-amd-ip-firmware")}) {
        if (isExecutableFile(cand)) { helper = cand; break; }
    }
    if (helper.empty()) return "";
    std::string fwdir = rootPath("/lib/firmware/amdgpu");
    std::vector<std::string> names = {"picasso_ip_discovery.bin", "raven_ip_discovery.bin",
                                      "raven2_ip_discovery.bin"};
    std::vector<std::string> missing;
    for (const std::string &n : names)
        if (!isRegular(fwdir + "/" + n)) missing.push_back(n);
    if (missing.empty()) return "";
    if (!networkAvailable(3)) {
        appendLog("No Internet connection; AMD IP discovery firmware not installed (" +
                  joinList(missing, ", ") + ")");
        return "";
    }
    RunResult r = runCmd({QString::fromStdString(helper)}, 420000);
    appendLog("sabyos-amd-ip-firmware rc=" + std::to_string(r.rc) + ": " +
              tailJoined(r.out, 2, " | "));
    if (r.rc == 0) return "Installed AMD GPU IP discovery firmware: " + joinList(missing, ", ");
    return "";
}

static std::vector<std::string> loadModules(const QJsonArray &hw)
{
    std::string modprobe = whichTool(QStringLiteral("modprobe"),
                                     {QStringLiteral("/usr/sbin/modprobe"), QStringLiteral("/sbin/modprobe")});
    if (modprobe.empty()) return {};
    std::vector<std::string> mods;
    for (const QJsonValue &v : hw) {
        for (const QJsonValue &m : v.toObject().value(QStringLiteral("modules")).toArray()) {
            std::string name = m.toString().toStdString();
            if (std::find(mods.begin(), mods.end(), name) == mods.end()) mods.push_back(name);
        }
    }
    std::vector<std::string> loaded;
    for (const std::string &m : mods) {
        if (pathExists(rootPath("/sys/module/" + m))) continue;
        RunResult r = runCmd({QString::fromStdString(modprobe), QStringLiteral("-q"),
                              QString::fromStdString(m)}, 20000);
        if (r.rc == 0) loaded.push_back(m);
    }
    return loaded;
}

static void writeMarker(const QJsonObject &info)
{
    std::string path = rootPath(OK_MARKER);
    QDir().mkpath(QFileInfo(QString::fromStdString(path)).absolutePath());
    const QString drv = info.value(QStringLiteral("gpu_driver")).toString();
    QString text = QStringLiteral("The graphics and HDMI drivers are ready\n");
    text += QStringLiteral("driver=%1\n").arg(drv.isEmpty() ? QStringLiteral("unknown") : drv);
    text += QStringLiteral("date=%1\n").arg(
        QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")));
    QFile f(QString::fromStdString(path));
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) f.write(text.toUtf8());
}

static QStringList jsonStrings(const QJsonValue &v)
{
    QStringList out;
    for (const QJsonValue &x : v.toArray()) out << x.toString();
    return out;
}

static void applyFixes(std::vector<std::string> &actions, QJsonObject &infoOut, bool &reboot)
{
    actions.clear();
    reboot = false;
    QJsonObject info = status();
    if (info.value(QStringLiteral("gpus")).toArray().isEmpty()) {
        actions.push_back("No graphics card was found in /sys/class/drm.");
        appendLog("No graphics card found; nothing to do.");
        infoOut = info;
        return;
    }
    if (info.value(QStringLiteral("nomodeset")).toBool()) {
        if (removeNomodeset()) {
            actions.push_back("Removed nomodeset from the GRUB boot settings.");
            appendLog("nomodeset was removed from GRUB. Restart the computer to load the graphics driver.");
            reboot = true;
        } else {
            actions.push_back("The computer booted with nomodeset; GRUB could not be changed.");
            appendLog("Kernel command line has nomodeset but GRUB was not changed.");
        }
    }
    QJsonArray hw = hardwareReport();
    QStringList missing = jsonStrings(info.value(QStringLiteral("missing")));
    QStringList reinstall = jsonStrings(info.value(QStringLiteral("reinstall")));
    const char *noapt = std::getenv("SABYOS_HDMI_NOAPT");
    bool noApt = noapt && *noapt;
    if ((!missing.isEmpty() || !reinstall.isEmpty()) && !noApt) {
        int wait = envWaitInt("SABYOS_HDMI_WAIT", NET_WAIT);
        if (!networkAvailable(wait)) {
            std::string msg = "No Internet connection; missing driver packages were not installed.";
            actions.push_back(msg);
            appendLog(msg);
        } else {
            std::string msg;
            QStringList failed;
            installPackages(missing, reinstall, msg, failed);
            if (failed.isEmpty()) {
                std::string list = joinList(missing + reinstall, ", ");
                actions.push_back("Installed driver packages: " + list);
                appendLog("Installed driver packages: " + list);
            } else {
                std::string f = joinList(failed, ", ");
                actions.push_back("Could not install: " + f);
                appendLog("Could not install: " + f + (msg.empty() ? "" : " (" + msg + ")"));
            }
        }
    } else if ((!missing.isEmpty() || !reinstall.isEmpty()) && noApt) {
        actions.push_back("Driver packages missing: " + joinList(missing + reinstall, ", "));
    }
    try {
        std::string fw = upgradeAmdFirmware(hw);
        if (!fw.empty()) actions.push_back(fw);
    } catch (const std::exception &exc) {
        appendLog(std::string("AMD firmware upgrade error: ") + exc.what());
    }
    try {
        std::string ip = installIpDiscoveryFirmware();
        if (!ip.empty()) actions.push_back(ip);
    } catch (const std::exception &exc) {
        appendLog(std::string("AMD IP discovery firmware error: ") + exc.what());
    }
    std::vector<std::string> loaded = loadModules(hw);
    if (!loaded.empty()) {
        std::string list = joinList(loaded, ", ");
        actions.push_back("Loaded kernel modules: " + list);
        appendLog("Loaded kernel modules: " + list);
    }
    info = status();
    if (!info.value(QStringLiteral("nomodeset")).toBool() &&
        !info.value(QStringLiteral("gpus")).toArray().isEmpty() &&
        !info.value(QStringLiteral("driver_ok")).toBool()) {
        std::string modprobe = whichTool(QStringLiteral("modprobe"),
                                         {QStringLiteral("/usr/sbin/modprobe"), QStringLiteral("/sbin/modprobe")});
        if (!modprobe.empty()) {
            for (const QJsonValue &v : info.value(QStringLiteral("gpus")).toArray()) {
                QJsonObject g = v.toObject();
                if (g.value(QStringLiteral("driver_ok")).toBool()) continue;
                const QString vendor = g.value(QStringLiteral("vendor")).toString();
                std::string drv;
                if (vendor == QLatin1String("1002")) drv = "amdgpu";
                else if (vendor == QLatin1String("8086")) drv = "i915";
                else if (vendor == QLatin1String("10de")) drv = "nouveau";
                if (!drv.empty())
                    runCmd({QString::fromStdString(modprobe), QStringLiteral("-q"),
                            QString::fromStdString(drv)}, 20000);
            }
            info = status();
        }
    }
    if (info.value(QStringLiteral("ok")).toBool() &&
        !info.value(QStringLiteral("nomodeset")).toBool()) {
        writeMarker(info);
        if (actions.empty()) {
            actions.push_back("The graphics and HDMI drivers are already ready.");
            appendLog("Drivers are ready.");
        }
    } else if (!info.value(QStringLiteral("ok")).toBool()) {
        unlink(rootPath(OK_MARKER).c_str());
    }
    if (!info.value(QStringLiteral("gpus")).toArray().isEmpty() &&
        !info.value(QStringLiteral("nomodeset")).toBool() &&
        !info.value(QStringLiteral("ok")).toBool()) {
        QStringList m2 = jsonStrings(info.value(QStringLiteral("missing")));
        QStringList r2 = jsonStrings(info.value(QStringLiteral("reinstall")));
        if (!m2.isEmpty() || !r2.isEmpty()) {
            actions.push_back("Missing driver packages: " + joinList(m2 + r2, ", "));
        } else if (!info.value(QStringLiteral("driver_ok")).toBool()) {
            actions.push_back("The graphics driver is not active. Restart the computer. If it still fails, run: dmesg | grep -i amdgpu");
        }
    }
    infoOut = info;
}

static QTextStream &outStream()
{
    static QTextStream out(stdout);
    return out;
}

static std::string orQ(const QString &s, const char *fallback)
{
    return s.isEmpty() ? std::string(fallback) : s.toStdString();
}

static int cmdDetect()
{
    QJsonObject info = status();
    outStream() << "sabyOS HDMI and display driver status\n";
    QJsonArray gpuArr = info.value(QStringLiteral("gpus")).toArray();
    if (!gpuArr.isEmpty()) {
        for (const QJsonValue &v : gpuArr) {
            QJsonObject g = v.toObject();
            outStream() << "GPU " << g.value(QStringLiteral("card")).toString() << ": "
                        << orQ(g.value(QStringLiteral("vendor")).toString(), "?").c_str() << ":"
                        << orQ(g.value(QStringLiteral("device")).toString(), "?").c_str()
                        << " driver " << orQ(g.value(QStringLiteral("driver")).toString(), "none").c_str()
                        << " (" << (g.value(QStringLiteral("driver_ok")).toBool() ? "active" : "not active")
                        << ")\n";
        }
    } else {
        outStream() << "GPU: none found in /sys/class/drm\n";
    }
    outStream() << "Graphics driver: "
                << (info.value(QStringLiteral("driver_ok")).toBool() ? "ready" : "NOT ready") << "\n";
    outStream() << "nomodeset in boot options: "
                << (info.value(QStringLiteral("nomodeset")).toBool() ? "yes" : "no") << "\n";
    QJsonArray conns = info.value(QStringLiteral("connectors")).toArray();
    if (!conns.isEmpty()) {
        for (const QJsonValue &v : conns) {
            QJsonObject c = v.toObject();
            const QString name = c.value(QStringLiteral("name")).toString();
            outStream() << "Display " << name << " ("
                        << (isExternal(name.toStdString()) ? "external" : "built-in") << "): "
                        << c.value(QStringLiteral("status")).toString() << ", "
                        << c.value(QStringLiteral("enabled")).toString() << "\n";
        }
    } else {
        outStream() << "Displays: none found (is the graphics driver loaded?)\n";
    }
    QStringList extConn = jsonStrings(info.value(QStringLiteral("external_connected")));
    QStringList extDis = jsonStrings(info.value(QStringLiteral("external_disabled")));
    if (!extConn.isEmpty()) {
        if (!extDis.isEmpty())
            outStream() << "HDMI/DisplayPort monitor connected but off: "
                        << joinList(extDis, ", ").c_str() << "\n";
        else
            outStream() << "HDMI/DisplayPort monitor on: " << joinList(extConn, ", ").c_str() << "\n";
    } else {
        outStream() << "HDMI/DisplayPort monitor: not connected\n";
    }
    QStringList missing = jsonStrings(info.value(QStringLiteral("missing")));
    QStringList reinstall = jsonStrings(info.value(QStringLiteral("reinstall")));
    if (!missing.isEmpty() || !reinstall.isEmpty())
        outStream() << "Driver packages to install or repair: "
                    << joinList(missing + reinstall, ", ").c_str() << "\n";
    else
        outStream() << "Driver packages: ready\n";
    const bool hdmiMod = info.value(QStringLiteral("modules")).toObject()
                             .value(QStringLiteral("snd_hda_codec_hdmi")).toBool();
    outStream() << "HDMI audio module: " << (hdmiMod ? "loaded" : "not loaded") << "\n";
    if (info.value(QStringLiteral("ok")).toBool())
        outStream() << "Result: HDMI output is ready.\n";
    else if (info.value(QStringLiteral("nomodeset")).toBool())
        outStream() << "Result: the computer booted with nomodeset. Run 'sudo sabyos-hdmi fix' and restart.\n";
    else if (!missing.isEmpty() || !reinstall.isEmpty())
        outStream() << "Result: run 'sudo sabyos-hdmi fix' to install the missing driver packages.\n";
    else if (gpuArr.isEmpty())
        outStream() << "Result: no graphics card was found.\n";
    else
        outStream() << "Result: run 'sudo sabyos-hdmi fix'.\n";
    outStream().flush();
    return 0;
}

static int cmdDrivers()
{
    QJsonArray hw = hardwareReport();
    outStream() << "sabyOS laptop drivers\n";
    outStream() << "Detected hardware and the Linux drivers for it:\n";
    if (hw.isEmpty()) outStream() << "- No PCI hardware was found in /sys/bus/pci/devices.\n";
    for (const QJsonValue &v : hw) {
        QJsonObject item = v.toObject();
        outStream() << "- " << item.value(QStringLiteral("slot")).toString() << " "
                    << item.value(QStringLiteral("name")).toString() << " ["
                    << item.value(QStringLiteral("vendor")).toString() << ":"
                    << item.value(QStringLiteral("device")).toString() << " class "
                    << item.value(QStringLiteral("class")).toString() << "]\n";
        QStringList mods = jsonStrings(item.value(QStringLiteral("modules")));
        outStream() << "    kernel modules: "
                    << (mods.isEmpty() ? QStringLiteral("built in") : joinList(mods, ", ").c_str()) << "\n";
        QStringList pkgs = jsonStrings(item.value(QStringLiteral("packages")));
        if (!pkgs.isEmpty()) {
            QStringList states;
            for (const QString &p : pkgs)
                states << p + (packageInstalled(p) ? QStringLiteral(" (installed)")
                                                  : QStringLiteral(" (missing)"));
            outStream() << "    driver packages: " << joinList(states, ", ").c_str() << "\n";
        } else {
            outStream() << "    driver packages: none needed\n";
        }
    }
    outStream() << "Note: Windows .inf and .sys drivers from your laptop CD or download cannot load in Linux.\n";
    outStream() << "Linux uses the kernel modules and Debian firmware above. Run 'sudo sabyos-hdmi fix' to install missing packages.\n";
    outStream().flush();
    return 0;
}

static int cmdFix()
{
    if (geteuid() != 0 && PRE.empty()) {
        std::string admin = whichTool(QStringLiteral("sabyos-admin-run"),
                                      {QStringLiteral("/usr/local/bin/sabyos-admin-run")});
        if (!admin.empty())
            execl(admin.c_str(), admin.c_str(), "/usr/local/bin/sabyos-hdmi", "fix", (char *)nullptr);
        outStream() << "Administrator rights are needed. Run: sudo sabyos-hdmi fix\n";
        outStream().flush();
        return 1;
    }
    std::vector<std::string> actions;
    QJsonObject info;
    bool reboot = false;
    applyFixes(actions, info, reboot);
    for (const std::string &a : actions) outStream() << a.c_str() << "\n";
    if (reboot) {
        outStream() << "Restart the computer. Then log in and connect the HDMI monitor.\n";
        outStream().flush();
        return 0;
    }
    if (info.value(QStringLiteral("ok")).toBool()) {
        QStringList extDis = jsonStrings(info.value(QStringLiteral("external_disabled")));
        QStringList extConn = jsonStrings(info.value(QStringLiteral("external_connected")));
        if (!extDis.isEmpty()) {
            outStream() << "HDMI monitor is connected but off: " << joinList(extDis, ", ").c_str() << "\n";
            outStream() << "Log out and log in again, or run: sabyos-display-hotplug --once\n";
        } else if (!extConn.isEmpty()) {
            outStream() << "HDMI output is ready: " << joinList(extConn, ", ").c_str() << "\n";
        } else {
            outStream() << "The graphics and HDMI drivers are ready. Connect the HDMI monitor; the desktop turns it on.\n";
        }
        outStream().flush();
        return 0;
    }
    if (info.value(QStringLiteral("gpus")).toArray().isEmpty()) {
        outStream().flush();
        return 1;
    }
    if (info.value(QStringLiteral("nomodeset")).toBool())
        outStream() << "This boot has no HDMI output because of nomodeset. Restart after the GRUB change.\n";
    else if (!info.value(QStringLiteral("driver_ok")).toBool())
        outStream() << "The graphics driver is not active. Restart the computer. Then run: sabyos-hdmi detect\n";
    else if (!info.value(QStringLiteral("missing")).toArray().isEmpty() ||
             !info.value(QStringLiteral("reinstall")).toArray().isEmpty())
        outStream() << "Some driver packages are still missing. Check the Internet connection and run it again: sudo sabyos-hdmi fix\n";
    outStream().flush();
    return 1;
}

static int cmdAuto()
{
    if (geteuid() != 0 && PRE.empty()) {
        appendLog("--auto needs root.");
        return 0;
    }
    try {
        std::vector<std::string> actions;
        QJsonObject info;
        bool reboot = false;
        applyFixes(actions, info, reboot);
        if (!actions.empty()) appendLog("auto: " + joinList(actions, " | "));
    } catch (const std::exception &exc) {
        appendLog(std::string("auto error: ") + exc.what());
    }
    return 0;
}

int main(int argc, char **argv)
{
    const char *root = std::getenv("SABYOS_ROOT");
    PRE = root ? root : "";
    while (!PRE.empty() && PRE.back() == '/') PRE.pop_back();

    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) args.push_back(argv[i]);
    if (args.empty()) {
        outStream() << DOC << "\n";
        outStream().flush();
        return 2;
    }
    const std::string &cmd = args[0];
    if (cmd == "help" || cmd == "-h" || cmd == "--help") {
        outStream() << DOC << "\n";
        outStream().flush();
        return 0;
    }
    if (cmd == "status") {
        emitJson(status());
        return 0;
    }
    if (cmd == "detect") return cmdDetect();
    if (cmd == "drivers") return cmdDrivers();
    if (cmd == "fix" || cmd == "--fix") {
        try {
            return cmdFix();
        } catch (const std::exception &exc) {
            outStream() << "The HDMI and driver fix failed: " << exc.what() << "\n";
            outStream().flush();
            return 1;
        }
    }
    if (cmd == "--auto" || cmd == "auto") return cmdAuto();
    outStream() << DOC << "\n";
    outStream().flush();
    return 2;
}

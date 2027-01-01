// sabyOS graphics fix for Steam games - Hotfix 66 (C++/QtCore, no Python).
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
static const char *BACKPORTS_FILE = "/etc/apt/sources.list.d/sabyos-bookworm-backports.list";
static const char *BACKPORTS_LINE =
    "deb http://deb.debian.org/debian bookworm-backports main contrib non-free non-free-firmware";
static const char *OK_MARKER = "/var/lib/sabyos/gpu-vulkan-ok";
static const char *LOG_PATH = "/var/log/sabyos-gpu-fix.log";
static const char *DRIVER_CONF = "/etc/sabyos/gpu-driver.conf";
static const int MIN_MESA_MAJOR = 25, MIN_MESA_MINOR = 0;
static const int APT_TIMEOUT_MS = 600000;
static const int NET_WAIT = 90;
static const char *MESA_PACKAGES[] = {
    "mesa-vulkan-drivers", "libgl1-mesa-dri", "libglx-mesa0", "libegl-mesa0",
    "libgbm1", "libglapi-mesa", "libosmesa6", "mesa-va-drivers", "mesa-vdpau-drivers"};
static const char *DRM_PACKAGES[] = {
    "libdrm2", "libdrm-amdgpu1", "libdrm-intel1", "libdrm-nouveau2",
    "libdrm-radeon1", "libdrm-common", "libdrm-etnaviv1", "libdrm-freedreno1",
    "libdrm-tegra0"};
static const char *STABLE_SUITES[] = {"bookworm", "bookworm-updates", "bookworm-security"};

static const char *DOC =
    "sabyOS graphics fix for Steam games (Hotfix 31).\n"
    "\n"
    "New Steam Proton versions use DXVK 2.7/3.x and vkd3d-proton. They need the\n"
    "Vulkan features of VK_KHR_maintenance5 and newer (RADV 25.0, Mesa 25.0).\n"
    "Debian 12 ships Mesa 22.3, which does not have them. DXVK then finds no GPU\n"
    "and Unreal Engine games stop with:\n"
    "  \"A D3D11-compatible GPU (Feature Level 11.0, Shader Model 5.0) is\n"
    "   required to run the engine.\"\n"
    "\n"
    "This helper checks the AMD graphics driver and the Mesa Vulkan driver, and\n"
    "installs mesa-vulkan-drivers (64-bit and 32-bit) and the needed libdrm\n"
    "packages from Debian 12 backports (Mesa 25.0.7, RADV 25.0) when needed.\n"
    "\n"
    "Usage:\n"
    "  sabyos-gpu-fix status    JSON: GPU, driver, Mesa version, needs_upgrade\n"
    "  sudo sabyos-gpu-fix      Check and fix the Vulkan driver now\n"
    "  sabyos-gpu-fix --auto    Boot service mode: wait for Internet, quiet\n"
    "SABYOS_ROOT is used by host tests only.";

static std::string rootPath(const QString &p) { return PRE + p.toStdString(); }
static std::string rootPath(const char *p) { return PRE + std::string(p); }

static bool readFile(const std::string &path, std::string &out)
{
    QFile f(QString::fromStdString(path));
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QByteArray data = f.readAll();
    out.assign(data.constData(), (size_t)data.size());
    return true;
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

static std::string readSmall(const std::string &path)
{
    std::string s;
    if (!readFile(path, s)) return "";
    return strip(s);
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
            if (c < 0x20) {
                out += QStringLiteral("\\u%1").arg((int)c, 4, 16, QLatin1Char('0'));
            } else if (c < 0x80) {
                out += QChar((ushort)c);
            } else {
                // Python json.dumps escapes non-ASCII with \uXXXX; decode UTF-8.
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
                    if (cp <= 0xffff) {
                        out += QStringLiteral("\\u%1").arg(cp, 4, 16, QLatin1Char('0'));
                    } else {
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
        for (const std::string &c : {rootPath(p), p.toStdString()}) {
            if (isExecutableFile(c)) return c;
        }
    }
    return "";
}

static std::string normId(const std::string &text)
{
    std::string t = lower(strip(text));
    if (t.rfind("0x", 0) == 0) t = t.substr(2);
    if (t.empty() || t.size() > 4) return "";
    for (char c : t)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return "";
    while (t.size() < 4) t = "0" + t;
    return t;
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
        std::string vendor = normId(readSmall(folder + "/vendor"));
        std::string device = normId(readSmall(folder + "/device"));
        std::string driver;
        char buf[4096];
        ssize_t n = readlink((folder + "/driver").c_str(), buf, sizeof(buf) - 1);
        if (n > 0) {
            buf[n] = '\0';
            std::string target(buf);
            while (!target.empty() && target.back() == '/') target.pop_back();
            size_t slash = target.rfind('/');
            driver = slash == std::string::npos ? target : target.substr(slash + 1);
        }
        QJsonObject g;
        g.insert(QStringLiteral("card"), QString::fromStdString(name));
        g.insert(QStringLiteral("vendor"), QString::fromStdString(vendor));
        g.insert(QStringLiteral("device"), QString::fromStdString(device));
        g.insert(QStringLiteral("driver"), QString::fromStdString(driver));
        out.append(g);
    }
    return out;
}

static std::string packageVersion(const QString &pkg)
{
    std::string tool = whichTool(QStringLiteral("dpkg-query"), {QStringLiteral("/usr/bin/dpkg-query")});
    if (tool.empty()) return "";
    RunResult r = runCmd({QString::fromStdString(tool), QStringLiteral("-W"),
                          QStringLiteral("${Status}|${Version}|${Architecture}\n"), pkg}, 15000);
    if (r.rc != 0) return "";
    std::vector<std::pair<std::string, std::string>> found;
    QRegularExpression verRe(QStringLiteral("^[0-9][A-Za-z0-9.+~:-]*$"));
    for (const std::string &line : splitLines(r.out)) {
        QStringList parts = QString::fromStdString(line).trimmed().split(QLatin1Char('|'));
        for (QString &part : parts) part = part.trimmed();
        if (parts.size() < 2 || parts.at(0) != QLatin1String("install ok installed")) continue;
        const QString ver = parts.at(1);
        if (!verRe.match(ver).hasMatch()) continue;
        std::string arch = parts.size() >= 3 ? parts.at(2).toStdString() : "";
        found.emplace_back(ver.toStdString(), arch);
    }
    if (found.empty()) return "";
    for (const auto &p : found)
        if (p.second == "amd64" || p.second.empty()) return p.first;
    return found[0].first;
}

static std::vector<int> versionTuple(const std::string &ver)
{
    std::string v = ver;
    size_t colon = v.rfind(':');
    if (colon != std::string::npos) v = v.substr(colon + 1);
    QRegularExpression re(QStringLiteral("^(\\d+(?:\\.\\d+)*)"));
    auto m = re.match(QString::fromStdString(v));
    if (!m.hasMatch()) return {0};
    std::vector<int> out;
    for (const QString &part : m.captured(1).split(QLatin1Char('.')))
        out.push_back(part.toInt());
    return out;
}

static bool newEnough(const std::string &ver)
{
    if (ver.empty()) return false;
    std::vector<int> t = versionTuple(ver);
    while (t.size() < 2) t.push_back(0);
    return t[0] > MIN_MESA_MAJOR || (t[0] == MIN_MESA_MAJOR && t[1] >= MIN_MESA_MINOR);
}

static std::vector<std::string> foreignArchs()
{
    std::string tool = whichTool(QStringLiteral("dpkg"), {QStringLiteral("/usr/bin/dpkg")});
    if (tool.empty()) return {};
    RunResult r = runCmd({QString::fromStdString(tool), QStringLiteral("--print-foreign-architectures")}, 15000);
    if (r.rc != 0) return {};
    return splitWs(r.out);
}

static bool hasBackportsSource()
{
    std::string list = rootPath("/etc/apt/sources.list");
    std::vector<std::string> candidates{list};
    std::string folder = rootPath("/etc/apt/sources.list.d");
    QDir d(QString::fromStdString(folder));
    QStringList names = d.entryList(QDir::Files | QDir::NoDotAndDotDot);
    names.sort();
    for (const QString &n : names) {
        if (n.endsWith(QStringLiteral(".list")) || n.endsWith(QStringLiteral(".sources")))
            candidates.push_back(folder + "/" + n.toStdString());
    }
    for (const std::string &path : candidates) {
        std::string text = readSmall(path);
        for (const std::string &line : splitLines(text)) {
            std::string s = strip(line);
            if (s.rfind("deb ", 0) == 0 && s.find("bookworm-backports") != std::string::npos)
                return true;
        }
        if (path.size() >= 8 && path.substr(path.size() - 8) == ".sources" &&
            text.find("bookworm-backports") != std::string::npos &&
            text.find("URIs:") != std::string::npos)
            return true;
    }
    return false;
}

static bool steamPresent()
{
    for (const char *rel : {"/usr/bin/steam", "/usr/games/steam", "/usr/bin/steam-launcher",
                            "/usr/share/applications/steam.desktop",
                            "/var/lib/sabyos/gaming-ready",
                            "/var/lib/flatpak/app/com.valvesoftware.Steam"}) {
        if (pathExists(rootPath(rel))) return true;
    }
    for (const char *pkg : {"steam-launcher", "steam-installer", "steam"}) {
        if (!packageVersion(QString::fromLatin1(pkg)).empty()) return true;
    }
    std::string homeDir = rootPath("/home");
    QDir h(QString::fromStdString(homeDir));
    for (const QString &home : h.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        for (const char *rel : {".steam", ".local/share/Steam", "snap/steam"}) {
            if (isDir(homeDir + "/" + home.toStdString() + "/" + rel)) return true;
        }
    }
    return false;
}

static bool nomodesetInCmdline()
{
    for (const std::string &w : splitWs(readSmall(rootPath("/proc/cmdline"))))
        if (w == "nomodeset") return true;
    return false;
}

static std::string readDriverMode()
{
    std::string text = readSmall(rootPath(DRIVER_CONF));
    for (const std::string &line : splitLines(text)) {
        std::string s = strip(line);
        if (s.empty() || s[0] == '#' || s.find('=') == std::string::npos) continue;
        size_t eq = s.find('=');
        std::string key = strip(s.substr(0, eq));
        if (key != "SABYOS_GPU_DRIVER") continue;
        std::string val = lower(strip(s.substr(eq + 1)));
        while (!val.empty() && (val.front() == '"' || val.front() == '\'')) val.erase(val.begin());
        while (!val.empty() && (val.back() == '"' || val.back() == '\'')) val.pop_back();
        if (val == "stable" || val == "stock" || val == "old" || val == "22.3") return "stable";
        if (val == "new" || val == "backports" || val == "25" || val == "25.0") return "new";
    }
    return "stable";
}

static bool writeDriverMode(const std::string &mode)
{
    std::string path = rootPath(DRIVER_CONF);
    std::string text = "# sabyOS Vulkan driver mode (Hotfix 43).\n"
                       "# stable = Debian 12 Mesa 22.3 (best for native Vulkan games).\n"
                       "# new = Mesa 25.0 from bookworm-backports (needed by DXVK 3.x)\n"
                       "SABYOS_GPU_DRIVER=" + mode + "\n";
    const QString dir = QFileInfo(QString::fromStdString(path)).absolutePath();
    if (!QDir().mkpath(dir)) {
        appendLog("Could not write " + std::string(DRIVER_CONF) + ": cannot create folder");
        return false;
    }
    std::string tmp = path + ".sabyos-tmp";
    QFile f(QString::fromStdString(tmp));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        appendLog("Could not write " + std::string(DRIVER_CONF) + ": " + f.errorString().toStdString());
        return false;
    }
    f.write(text.c_str());
    f.close();
    chmod(tmp.c_str(), 0644);
    if (rename(tmp.c_str(), path.c_str()) != 0) {
        appendLog("Could not write " + std::string(DRIVER_CONF) + ": " + std::strerror(errno));
        unlink(tmp.c_str());
        return false;
    }
    return true;
}

static QJsonObject status()
{
    QJsonArray all = gpus();
    QJsonArray amd;
    for (const QJsonValue &v : all) {
        QJsonObject g = v.toObject();
        if (g.value(QStringLiteral("vendor")).toString() == QLatin1String("1002")) amd.append(g);
    }
    std::set<std::string> drvSet;
    bool driverOk = false;
    for (const QJsonValue &v : amd) {
        QJsonObject g = v.toObject();
        const QString d = g.value(QStringLiteral("driver")).toString();
        if (!d.isEmpty()) drvSet.insert(d.toStdString());
        if (d == QLatin1String("amdgpu")) driverOk = true;
    }
    std::string driver;
    if (drvSet.size() == 1) driver = *drvSet.begin();
    else {
        bool first = true;
        for (const std::string &d : drvSet) {
            if (!first) driver += ",";
            driver += d;
            first = false;
        }
    }
    std::string mesa = packageVersion(QStringLiteral("mesa-vulkan-drivers"));
    std::string mesa386 = packageVersion(QStringLiteral("mesa-vulkan-drivers:i386"));
    std::vector<std::string> archs = foreignArchs();
    bool i386 = std::find(archs.begin(), archs.end(), "i386") != archs.end();
    bool amdBool = !amd.isEmpty();
    bool mesaNew = newEnough(mesa);
    bool mesa386New = newEnough(mesa386);

    QJsonObject o;
    o.insert(QStringLiteral("ok"), true);
    o.insert(QStringLiteral("amd_gpu"), amdBool);
    o.insert(QStringLiteral("gpus"), all);
    o.insert(QStringLiteral("driver"), QString::fromStdString(driver));
    o.insert(QStringLiteral("driver_ok"), driverOk);
    o.insert(QStringLiteral("nomodeset"), nomodesetInCmdline());
    o.insert(QStringLiteral("mesa_vulkan"), mesa.empty() ? QJsonValue(QJsonValue::Null)
                                                         : QJsonValue(QString::fromStdString(mesa)));
    o.insert(QStringLiteral("mesa_new_enough"), mesaNew);
    o.insert(QStringLiteral("mesa_vulkan_i386"), mesa386.empty() ? QJsonValue(QJsonValue::Null)
                                                                 : QJsonValue(QString::fromStdString(mesa386)));
    o.insert(QStringLiteral("mesa_i386_new_enough"), mesa386New);
    o.insert(QStringLiteral("i386_enabled"), i386);
    o.insert(QStringLiteral("needs_upgrade"), amdBool && driverOk && !mesaNew);
    o.insert(QStringLiteral("backports_source"), hasBackportsSource());
    o.insert(QStringLiteral("steam"), steamPresent());
    o.insert(QStringLiteral("mode"), QString::fromStdString(readDriverMode()));
    return o;
}

static bool stableActive(const QJsonObject &info)
{
    const QJsonValue mv = info.value(QStringLiteral("mesa_vulkan"));
    if (!mv.isString() || mv.toString().isEmpty()) return false;
    if (info.value(QStringLiteral("mesa_new_enough")).toBool()) return false;
    if (info.value(QStringLiteral("i386_enabled")).toBool() &&
        info.value(QStringLiteral("mesa_i386_new_enough")).toBool()) return false;
    return true;
}

static void writeOk(const QJsonObject &info, const QString &note = QString())
{
    const QString path = QString::fromStdString(rootPath(OK_MARKER));
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
    QDateTime now = QDateTime::currentDateTime();
    QString text = QStringLiteral("Vulkan driver is ready\n");
    const QJsonValue mv = info.value(QStringLiteral("mesa_vulkan"));
    const QJsonValue mi = info.value(QStringLiteral("mesa_vulkan_i386"));
    const QJsonValue dr = info.value(QStringLiteral("driver"));
    text += QStringLiteral("mesa_vulkan=%1\n").arg(mv.isString() && !mv.toString().isEmpty() ? mv.toString() : QStringLiteral("unknown"));
    text += QStringLiteral("mesa_vulkan_i386=%1\n").arg(mi.isString() && !mi.toString().isEmpty() ? mi.toString() : QStringLiteral("none"));
    text += QStringLiteral("driver=%1\n").arg(dr.isString() && !dr.toString().isEmpty() ? dr.toString() : QStringLiteral("unknown"));
    text += QStringLiteral("mode=%1\n").arg(QString::fromStdString(readDriverMode()));
    if (!note.isEmpty()) text += QStringLiteral("note=%1\n").arg(note);
    text += QStringLiteral("date=%1\n").arg(now.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")));
    f.write(text.toUtf8());
}

static bool removeNomodeset()
{
    if (!pathExists(rootPath("/boot/grub/grub.cfg"))) return false;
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
        if (!pathExists(path)) continue;
        std::string text;
        if (!readFile(path, text)) continue;
        std::vector<std::string> out;
        bool fileChanged = false;
        for (const std::string &line : splitLines(text)) {
            std::string newLine = line;
            std::string s = strip(line);
            if (s.rfind("GRUB_CMDLINE_LINUX_DEFAULT=", 0) == 0 ||
                s.rfind("GRUB_CMDLINE_LINUX=", 0) == 0) {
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
            for (size_t i = 0; i < out.size(); ++i) content += out[i] + "\n";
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

static bool ensureI386()
{
    std::vector<std::string> archs = foreignArchs();
    if (std::find(archs.begin(), archs.end(), "i386") != archs.end()) return true;
    std::string tool = whichTool(QStringLiteral("dpkg"), {QStringLiteral("/usr/bin/dpkg")});
    if (tool.empty()) return false;
    RunResult r = runCmd({QString::fromStdString(tool), QStringLiteral("--add-architecture"),
                          QStringLiteral("i386")}, 30000);
    if (r.rc != 0) appendLog("dpkg --add-architecture i386 failed: " + strip(r.out));
    archs = foreignArchs();
    return r.rc == 0 && std::find(archs.begin(), archs.end(), "i386") != archs.end();
}

static bool writeBackportsSource()
{
    std::string path = rootPath(BACKPORTS_FILE);
    std::string text = "# sabyOS: newer Mesa Vulkan drivers (RADV 25.0) for Steam Proton and DXVK\n"
                       + std::string(BACKPORTS_LINE) + "\n";
    QDir().mkpath(QFileInfo(QString::fromStdString(path)).absolutePath());
    std::string tmp = path + ".sabyos-tmp";
    QFile f(QString::fromStdString(tmp));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        appendLog("Could not write " + std::string(BACKPORTS_FILE) + ": " + f.errorString().toStdString());
        return false;
    }
    f.write(text.c_str());
    f.close();
    chmod(tmp.c_str(), 0644);
    if (rename(tmp.c_str(), path.c_str()) != 0) {
        appendLog("Could not write " + std::string(BACKPORTS_FILE) + ": " + std::strerror(errno));
        return false;
    }
    return true;
}

static QStringList aptOpts()
{
    return {QStringLiteral("-o"), QStringLiteral("APT::Sandbox::User=root"),
            QStringLiteral("-o"), QStringLiteral("Acquire::Check-Date=false"),
            QStringLiteral("-o"), QStringLiteral("Acquire::http::Timeout=20"),
            QStringLiteral("-o"), QStringLiteral("Acquire::https::Timeout=20"),
            QStringLiteral("-o"), QStringLiteral("Acquire::Retries=1"),
            QStringLiteral("-o"), QStringLiteral("DPkg::Lock::Timeout=300"),
            QStringLiteral("-o"), QStringLiteral("Dpkg::Options::=--force-confdef"),
            QStringLiteral("-o"), QStringLiteral("Dpkg::Options::=--force-confold")};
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
    QStringList base{apt};
    base += aptOpts();
    return base;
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

static bool upgradeVulkan(bool useI386, std::string &msg)
{
    std::string apt = whichTool(QStringLiteral("apt-get"), {QStringLiteral("/usr/bin/apt-get")});
    if (apt.empty()) {
        appendLog("apt-get was not found.");
        msg = "apt-get was not found.";
        return false;
    }
    if (!hasBackportsSource() && !writeBackportsSource()) {
        msg = "The Debian backports package source could not be added.";
        return false;
    }
    QMap<QString, QString> env = aptEnv();
    QStringList base = aptBase(QString::fromStdString(apt));
    appendLog("apt-get update");
    RunResult r = runCmd(base + QStringList{QStringLiteral("update")}, 240000, &env);
    if (r.rc != 0) {
        appendLog("apt-get update failed (rc=" + std::to_string(r.rc) + "): " +
                  tailJoined(r.out, 4, "\n"));
        msg = "The package list could not be downloaded. Check the Internet connection.";
        return false;
    }
    QStringList packages{QStringLiteral("mesa-vulkan-drivers")};
    if (useI386) packages << QStringLiteral("mesa-vulkan-drivers:i386");
    appendLog("install from bookworm-backports: " + packages.join(QLatin1Char(' ')).toStdString());
    r = runCmd(base + QStringList{QStringLiteral("-y"), QStringLiteral("--no-install-recommends"),
                                  QStringLiteral("-t"), QStringLiteral("bookworm-backports"),
                                  QStringLiteral("install")} + packages, APT_TIMEOUT_MS, &env);
    if (r.rc != 0 && useI386) {
        appendLog("install with i386 failed (rc=" + std::to_string(r.rc) + "): " +
                  tailJoined(r.out, 5, "\n"));
        appendLog("retry 64-bit mesa-vulkan-drivers only");
        r = runCmd(base + QStringList{QStringLiteral("-y"), QStringLiteral("--no-install-recommends"),
                                      QStringLiteral("-t"), QStringLiteral("bookworm-backports"),
                                      QStringLiteral("install"), QStringLiteral("mesa-vulkan-drivers")},
                   APT_TIMEOUT_MS, &env);
    }
    if (r.rc != 0) {
        appendLog("apt-get install failed (rc=" + std::to_string(r.rc) + "): " +
                  tailJoined(r.out, 5, "\n"));
        msg = "The Vulkan driver package could not be installed.";
        return false;
    }
    msg = "ok";
    return true;
}

static bool newerVersion(const std::string &current, const std::string &target)
{
    std::string dpkg = whichTool(QStringLiteral("dpkg"), {QStringLiteral("/usr/bin/dpkg")});
    if (dpkg.empty()) return current != target;
    RunResult r = runCmd({QString::fromStdString(dpkg), QStringLiteral("--compare-versions"),
                          QString::fromStdString(current), QStringLiteral("gt"),
                          QString::fromStdString(target)}, 15000);
    return r.rc == 0;
}

static QStringList bookwormTargets(bool useI386, const QMap<QString, QString> &env)
{
    std::string madison = whichTool(QStringLiteral("apt-cache"), {QStringLiteral("/usr/bin/apt-cache")});
    if (madison.empty()) return {};
    QStringList names;
    auto addPkg = [&](const char *pkg) {
        names << QString::fromLatin1(pkg);
        if (useI386) names << (QString::fromLatin1(pkg) + QStringLiteral(":i386"));
    };
    for (const char *p : MESA_PACKAGES) addPkg(p);
    for (const char *p : DRM_PACKAGES) addPkg(p);
    QStringList targets;
    for (const QString &name : names) {
        std::string current = packageVersion(name);
        if (current.empty()) continue;
        RunResult r = runCmd(QStringList{QString::fromStdString(madison)} + aptOpts() +
                             QStringList{QStringLiteral("madison"), name}, 30000, &env);
        if (r.rc != 0) continue;
        std::string target;
        for (const std::string &line : splitLines(r.out)) {
            QStringList parts = QString::fromStdString(line).split(QLatin1Char('|'));
            for (QString &part : parts) part = part.trimmed();
            if (parts.size() < 3) continue;
            std::vector<std::string> archive = splitWs(parts.at(2).toStdString());
            if (archive.size() < 2 || archive[1].find('/') == std::string::npos) continue;
            std::string suite = archive[1].substr(0, archive[1].find('/'));
            bool stable = false;
            for (const char *s : STABLE_SUITES)
                if (suite == s) stable = true;
            if (stable) { target = parts.at(1).toStdString(); break; }
        }
        if (!target.empty() && newerVersion(current, target))
            targets << QStringLiteral("%1=%2").arg(name, QString::fromStdString(target));
    }
    return targets;
}

static RunResult installStableBookworm(const QStringList &base, const QMap<QString, QString> &env,
                                       bool useI386, const QStringList &targets)
{
    QStringList unpinned{QStringLiteral("mesa-vulkan-drivers"), QStringLiteral("libdrm2"),
                         QStringLiteral("libdrm-amdgpu1"), QStringLiteral("libdrm-intel1"),
                         QStringLiteral("libdrm-nouveau2"), QStringLiteral("libdrm-radeon1"),
                         QStringLiteral("libdrm-common")};
    if (useI386) {
        unpinned << QStringLiteral("mesa-vulkan-drivers:i386");
        for (const QString &pkg : {QStringLiteral("libdrm2:i386"), QStringLiteral("libdrm-amdgpu1:i386")})
            if (!packageVersion(pkg).empty()) unpinned << pkg;
    }
    auto withBase = [](const QStringList &pins, const QStringList &basePkgs) {
        QStringList names;
        for (const QString &item : pins) names << item.section(QLatin1Char('='), 0, 0);
        QStringList out = pins;
        for (const QString &p : basePkgs)
            if (!names.contains(p)) out << p;
        return out;
    };
    QStringList install = withBase(targets, unpinned);
    appendLog("install stable Mesa from bookworm: " + install.join(QLatin1Char(' ')).toStdString());
    RunResult r = runCmd(base + QStringList{QStringLiteral("-y"), QStringLiteral("--no-install-recommends"),
                                            QStringLiteral("--allow-downgrades"),
                                            QStringLiteral("-t"), QStringLiteral("bookworm"),
                                            QStringLiteral("install")} + install, APT_TIMEOUT_MS, &env);
    if (r.rc != 0 && useI386) {
        appendLog("stable install with i386 failed (rc=" + std::to_string(r.rc) + "): " +
                  tailJoined(r.out, 5, "\n"));
        appendLog("retry 64-bit stable packages only");
        QStringList t64, u64;
        for (const QString &t : targets) if (!t.contains(QStringLiteral(":i386"))) t64 << t;
        for (const QString &p : unpinned) if (!p.contains(QStringLiteral(":i386"))) u64 << p;
        QStringList install64 = withBase(t64, u64);
        appendLog("install stable Mesa from bookworm: " + install64.join(QLatin1Char(' ')).toStdString());
        r = runCmd(base + QStringList{QStringLiteral("-y"), QStringLiteral("--no-install-recommends"),
                                      QStringLiteral("--allow-downgrades"),
                                      QStringLiteral("-t"), QStringLiteral("bookworm"),
                                      QStringLiteral("install")} + install64, APT_TIMEOUT_MS, &env);
    }
    return r;
}

static bool downgradeVulkan(bool useI386, std::string &msg)
{
    std::string apt = whichTool(QStringLiteral("apt-get"), {QStringLiteral("/usr/bin/apt-get")});
    if (apt.empty()) {
        appendLog("apt-get was not found.");
        msg = "apt-get was not found.";
        return false;
    }
    QMap<QString, QString> env = aptEnv();
    QStringList base = aptBase(QString::fromStdString(apt));
    appendLog("apt-get update");
    RunResult r = runCmd(base + QStringList{QStringLiteral("update")}, 240000, &env);
    if (r.rc != 0) {
        appendLog("apt-get update failed (rc=" + std::to_string(r.rc) + "): " +
                  tailJoined(r.out, 4, "\n"));
        msg = "The package list could not be downloaded. Check the Internet connection.";
        return false;
    }
    QStringList targets = bookwormTargets(useI386, env);
    r = installStableBookworm(base, env, useI386, targets);
    if (r.rc != 0) {
        appendLog("apt-get install (stable) failed (rc=" + std::to_string(r.rc) + "): " +
                  tailJoined(r.out, 5, "\n"));
        msg = "The stable Vulkan driver could not be installed.";
        return false;
    }
    QJsonObject info = status();
    if (stableActive(info)) {
        msg = "ok";
        return true;
    }
    std::vector<std::string> lines;
    for (const std::string &ln : splitLines(r.out)) {
        std::string s = strip(ln);
        if (!s.empty()) lines.push_back(s);
    }
    std::string joined;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i) joined += " | ";
        joined += lines[i];
    }
    if (joined.size() > 300) joined = joined.substr(joined.size() - 300);
    appendLog("stable Mesa install did not change the driver (rc=0): " +
              (joined.empty() ? std::string("no apt output") : joined));
    msg = "The package manager did not change the Mesa packages.";
    return false;
}

static bool networkAvailable(int waitSeconds)
{
    if (waitSeconds <= 0) return true;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(waitSeconds);
    for (;;) {
        bool ok = false;
        struct addrinfo hints;
        std::memset(&hints, 0, sizeof(hints));
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        struct addrinfo *res = nullptr;
        if (getaddrinfo("deb.debian.org", "80", &hints, &res) == 0 && res) {
            for (struct addrinfo *ai = res; ai && !ok; ai = ai->ai_next) {
                int fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
                if (fd < 0) continue;
                int flags = fcntl(fd, F_GETFL, 0);
                fcntl(fd, F_SETFL, flags | O_NONBLOCK);
                int rc = connect(fd, ai->ai_addr, ai->ai_addrlen);
                if (rc == 0) {
                    ok = true;
                } else if (errno == EINPROGRESS) {
                    struct pollfd pfd;
                    pfd.fd = fd;
                    pfd.events = POLLOUT;
                    if (poll(&pfd, 1, 5000) > 0) {
                        int err = 0;
                        socklen_t len = sizeof(err);
                        if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) == 0 && err == 0)
                            ok = true;
                    }
                }
                close(fd);
            }
        }
        if (res) freeaddrinfo(res);
        if (ok) return true;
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

static void logGpus(const QJsonArray &gpusArr)
{
    QJsonDocument doc(gpusArr);
    appendLog("The amdgpu kernel driver is not active (gpus=" +
              doc.toJson(QJsonDocument::Compact).toStdString() + ").");
}

static int cmdAuto()
{
    QJsonObject info = status();
    if (!info.value(QStringLiteral("amd_gpu")).toBool()) {
        appendLog("No AMD graphics card found; nothing to do.");
        return 0;
    }
    if (!info.value(QStringLiteral("driver_ok")).toBool()) {
        if (info.value(QStringLiteral("nomodeset")).toBool()) {
            if (removeNomodeset())
                appendLog("nomodeset was removed from GRUB. Reboot to load the amdgpu driver.");
            else
                appendLog("Kernel command line has nomodeset but GRUB was not changed.");
            return 0;
        }
        std::string modprobe = whichTool(QStringLiteral("modprobe"),
                                         {QStringLiteral("/usr/sbin/modprobe"), QStringLiteral("/sbin/modprobe")});
        if (!modprobe.empty()) {
            runCmd({QString::fromStdString(modprobe), QStringLiteral("amdgpu")}, 30000);
            info = status();
        }
        if (!info.value(QStringLiteral("driver_ok")).toBool()) {
            logGpus(info.value(QStringLiteral("gpus")).toArray());
            return 0;
        }
    }
    if (!info.value(QStringLiteral("steam")).toBool()) {
        appendLog("Steam was not found; Vulkan driver fix is not needed.");
        return 0;
    }
    if (info.value(QStringLiteral("mode")).toString() == QLatin1String("stable")) {
        if (!pathExists(rootPath(DRIVER_CONF))) writeDriverMode("stable");
        if (stableActive(info)) {
            writeOk(info, QStringLiteral("stable Mesa (Debian 12)"));
            appendLog("Stable Vulkan driver is in use (mesa=" +
                      info.value(QStringLiteral("mesa_vulkan")).toString().toStdString() + ").");
            return 0;
        }
        if (!networkAvailable(envWaitInt("SABYOS_GPU_FIX_WAIT", NET_WAIT))) {
            appendLog("No Internet connection yet; the stable Vulkan driver switch will try again at the next boot.");
            return 0;
        }
        bool useI386 = info.value(QStringLiteral("i386_enabled")).toBool();
        std::string msg;
        downgradeVulkan(useI386, msg);
        info = status();
        const QString mv = info.value(QStringLiteral("mesa_vulkan")).toString();
        const QString mi = info.value(QStringLiteral("mesa_vulkan_i386")).toString();
        if (stableActive(info)) {
            writeOk(info, QStringLiteral("stable Mesa (Debian 12)"));
            appendLog("Vulkan driver switched to stable: mesa=" + mv.toStdString() +
                      " i386=" + mi.toStdString() + " (" + msg + ")");
        } else {
            appendLog("Stable Vulkan driver switch did not finish: " + msg +
                      " (mesa=" + mv.toStdString() + ")");
        }
        return 0;
    }
    if (info.value(QStringLiteral("mesa_new_enough")).toBool() &&
        (!info.value(QStringLiteral("i386_enabled")).toBool() ||
         info.value(QStringLiteral("mesa_i386_new_enough")).toBool())) {
        writeOk(info, QStringLiteral("Mesa 25 backports"));
        appendLog("Vulkan driver is already new enough (mesa=" +
                  info.value(QStringLiteral("mesa_vulkan")).toString().toStdString() + ").");
        return 0;
    }
    if (!networkAvailable(envWaitInt("SABYOS_GPU_FIX_WAIT", NET_WAIT))) {
        appendLog("No Internet connection yet; the Vulkan driver fix will try again at the next boot.");
        return 0;
    }
    bool useI386 = ensureI386() || info.value(QStringLiteral("i386_enabled")).toBool();
    std::string msg;
    upgradeVulkan(useI386, msg);
    info = status();
    const QString mv = info.value(QStringLiteral("mesa_vulkan")).toString();
    const QString mi = info.value(QStringLiteral("mesa_vulkan_i386")).toString();
    if (info.value(QStringLiteral("mesa_new_enough")).toBool()) {
        writeOk(info, QStringLiteral("Mesa 25 backports"));
        appendLog("Vulkan driver updated: mesa=" + mv.toStdString() +
                  " i386=" + mi.toStdString() + " (" + msg + ")");
    } else {
        appendLog("Vulkan driver update did not finish: " + msg +
                  " (mesa=" + mv.toStdString() + ")");
    }
    return 0;
}

static QTextStream &outStream()
{
    static QTextStream out(stdout);
    return out;
}

static int cmdFix(bool autoMode)
{
    if (geteuid() != 0 && PRE.empty()) {
        if (!autoMode) {
            std::string admin = whichTool(QStringLiteral("sabyos-admin-run"),
                                          {QStringLiteral("/usr/local/bin/sabyos-admin-run")});
            if (!admin.empty()) {
                execl(admin.c_str(), admin.c_str(), "/usr/local/bin/sabyos-gpu-fix", "fix", (char *)nullptr);
            }
            outStream() << "Administrator rights are needed. Run: sudo sabyos-gpu-fix\n";
            outStream().flush();
            return 1;
        }
        return 0;
    }
    if (autoMode) return cmdAuto();
    QJsonObject info = status();
    if (!info.value(QStringLiteral("amd_gpu")).toBool()) {
        outStream() << "No AMD graphics card was found. This fix is only for AMD graphics.\n";
        outStream().flush();
        return 0;
    }
    if (!info.value(QStringLiteral("driver_ok")).toBool()) {
        if (info.value(QStringLiteral("nomodeset")).toBool()) {
            if (removeNomodeset()) {
                outStream() << "sabyOS removed nomodeset from the GRUB boot settings.\n";
                outStream() << "Restart the computer, then start the game again.\n";
                outStream().flush();
                return 0;
            }
            outStream() << "The amdgpu driver is not active because of nomodeset, and GRUB could not be changed.\n";
            outStream().flush();
            return 1;
        }
        std::string modprobe = whichTool(QStringLiteral("modprobe"),
                                         {QStringLiteral("/usr/sbin/modprobe"), QStringLiteral("/sbin/modprobe")});
        if (!modprobe.empty()) {
            runCmd({QString::fromStdString(modprobe), QStringLiteral("amdgpu")}, 30000);
            info = status();
        }
        if (!info.value(QStringLiteral("driver_ok")).toBool()) {
            outStream() << "The AMD graphics driver (amdgpu) is not active, so Vulkan cannot be used.\n";
            outStream() << "Restart the computer. If this message comes back, run: dmesg | grep -i amdgpu\n";
            outStream().flush();
            return 1;
        }
    }
    writeDriverMode("new");
    const bool i386Enabled = info.value(QStringLiteral("i386_enabled")).toBool();
    if (info.value(QStringLiteral("mesa_new_enough")).toBool() &&
        (!i386Enabled || info.value(QStringLiteral("mesa_i386_new_enough")).toBool())) {
        writeOk(info, QStringLiteral("Mesa 25 backports"));
        outStream() << "The newer Vulkan driver is already active (Mesa "
                    << info.value(QStringLiteral("mesa_vulkan")).toString() << ").\n";
        if (info.value(QStringLiteral("mesa_vulkan_i386")).isString() &&
            !info.value(QStringLiteral("mesa_vulkan_i386")).toString().isEmpty())
            outStream() << "32-bit Mesa: " << info.value(QStringLiteral("mesa_vulkan_i386")).toString() << "\n";
        outStream().flush();
        return 0;
    }
    outStream() << "Installing the newer Vulkan driver (Mesa 25.0) from Debian 12 backports...\n";
    outStream().flush();
    bool useI386 = ensureI386() || i386Enabled;
    std::string msg;
    upgradeVulkan(useI386, msg);
    info = status();
    if (info.value(QStringLiteral("mesa_new_enough")).toBool()) {
        writeOk(info, QStringLiteral("Mesa 25 backports"));
        QString extra;
        if (info.value(QStringLiteral("mesa_vulkan_i386")).isString() &&
            !info.value(QStringLiteral("mesa_vulkan_i386")).toString().isEmpty())
            extra = QStringLiteral(" (32-bit Mesa %1)").arg(info.value(QStringLiteral("mesa_vulkan_i386")).toString());
        outStream() << "Vulkan driver updated: Mesa "
                    << info.value(QStringLiteral("mesa_vulkan")).toString() << extra << ".\n";
        outStream() << "Close Steam completely (Steam > Quit), start Steam again and start the game.\n";
        outStream().flush();
        return 0;
    }
    outStream() << "The Vulkan driver was not updated: " << QString::fromStdString(msg) << "\n";
    outStream() << "Check the Internet connection and run it again: sudo sabyos-gpu-fix\n";
    outStream().flush();
    return 1;
}

static int cmdStable()
{
    if (geteuid() != 0 && PRE.empty()) {
        std::string admin = whichTool(QStringLiteral("sabyos-admin-run"),
                                      {QStringLiteral("/usr/local/bin/sabyos-admin-run")});
        if (!admin.empty()) {
            execl(admin.c_str(), admin.c_str(), "/usr/local/bin/sabyos-gpu-fix", "stable", (char *)nullptr);
        }
        outStream() << "Administrator rights are needed. Run: sudo sabyos-gpu-fix stable\n";
        outStream().flush();
        return 1;
    }
    QJsonObject info = status();
    if (!info.value(QStringLiteral("amd_gpu")).toBool()) {
        outStream() << "No AMD graphics card was found. This fix is only for AMD graphics.\n";
        outStream().flush();
        return 0;
    }
    writeDriverMode("stable");
    if (!info.value(QStringLiteral("driver_ok")).toBool()) {
        if (info.value(QStringLiteral("nomodeset")).toBool()) {
            if (removeNomodeset()) {
                outStream() << "sabyOS removed nomodeset from the GRUB boot settings.\n";
                outStream() << "Restart the computer, then start the game again.\n";
                outStream().flush();
                return 0;
            }
            outStream() << "The amdgpu driver is not active because of nomodeset, and GRUB could not be changed.\n";
            outStream().flush();
            return 1;
        }
        std::string modprobe = whichTool(QStringLiteral("modprobe"),
                                         {QStringLiteral("/usr/sbin/modprobe"), QStringLiteral("/sbin/modprobe")});
        if (!modprobe.empty()) {
            runCmd({QString::fromStdString(modprobe), QStringLiteral("amdgpu")}, 30000);
            info = status();
        }
        if (!info.value(QStringLiteral("driver_ok")).toBool()) {
            outStream() << "The AMD graphics driver (amdgpu) is not active.\n";
            outStream().flush();
            return 1;
        }
    }
    if (stableActive(info)) {
        writeOk(info, QStringLiteral("stable Mesa (Debian 12)"));
        appendLog("Stable Vulkan driver is already active (mesa=" +
                  info.value(QStringLiteral("mesa_vulkan")).toString().toStdString() + ").");
        outStream() << "The stable Vulkan driver is already active (Mesa "
                    << info.value(QStringLiteral("mesa_vulkan")).toString() << ").\n";
        outStream().flush();
        return 0;
    }
    outStream() << "Switching to the stable Vulkan driver (Mesa 22.3 from Debian 12)...\n";
    outStream().flush();
    std::string msg;
    downgradeVulkan(info.value(QStringLiteral("i386_enabled")).toBool(), msg);
    info = status();
    if (stableActive(info)) {
        writeOk(info, QStringLiteral("stable Mesa (Debian 12)"));
        appendLog("Vulkan driver switched to stable: mesa=" +
                  info.value(QStringLiteral("mesa_vulkan")).toString().toStdString() +
                  " i386=" + info.value(QStringLiteral("mesa_vulkan_i386")).toString().toStdString());
        QString extra;
        if (info.value(QStringLiteral("mesa_vulkan_i386")).isString() &&
            !info.value(QStringLiteral("mesa_vulkan_i386")).toString().isEmpty())
            extra = QStringLiteral(" (32-bit Mesa %1)").arg(info.value(QStringLiteral("mesa_vulkan_i386")).toString());
        outStream() << "Stable Vulkan driver is active: Mesa "
                    << info.value(QStringLiteral("mesa_vulkan")).toString() << extra << ".\n";
        outStream() << "Close Steam completely (Steam > Quit), start Steam again and start the game.\n";
        outStream().flush();
        return 0;
    }
    appendLog("Stable Vulkan driver switch did not finish: " + msg +
              " (mesa=" + info.value(QStringLiteral("mesa_vulkan")).toString().toStdString() + ")");
    outStream() << "The stable Vulkan driver was not installed: " << QString::fromStdString(msg) << "\n";
    outStream() << "Check the Internet connection and run it again: sudo sabyos-gpu-fix stable\n";
    outStream().flush();
    return 1;
}

static int cmdReport()
{
    QJsonObject info = status();
    outStream() << "Vulkan driver mode: " << info.value(QStringLiteral("mode")).toString() << "\n";
    const QString drv = info.value(QStringLiteral("driver")).toString();
    outStream() << "  AMD GPU: " << (info.value(QStringLiteral("amd_gpu")).toBool() ? "yes" : "no")
                << " (driver: " << (drv.isEmpty() ? QStringLiteral("none") : drv) << ")\n";
    outStream() << "  amdgpu active: " << (info.value(QStringLiteral("driver_ok")).toBool() ? "yes" : "no") << "\n";
    outStream() << "  nomodeset: " << (info.value(QStringLiteral("nomodeset")).toBool() ? "yes" : "no") << "\n";
    auto orNot = [](const QJsonValue &v, const QString &missing) {
        return v.isString() && !v.toString().isEmpty() ? v.toString() : missing;
    };
    outStream() << "  Mesa Vulkan (64-bit): " << orNot(info.value(QStringLiteral("mesa_vulkan")), QStringLiteral("not installed")) << "\n";
    outStream() << "  Mesa Vulkan (32-bit): " << orNot(info.value(QStringLiteral("mesa_vulkan_i386")), QStringLiteral("not installed")) << "\n";
    outStream() << "  stable Mesa active: " << (stableActive(info) ? "yes" : "no") << "\n";
    outStream() << "  i386: " << (info.value(QStringLiteral("i386_enabled")).toBool() ? "enabled" : "off") << "\n";
    outStream() << "  backports source: " << (info.value(QStringLiteral("backports_source")).toBool() ? "yes" : "no") << "\n";
    outStream() << "  Steam found: " << (info.value(QStringLiteral("steam")).toBool() ? "yes" : "no") << "\n";
    std::vector<std::string> tail;
    std::string text;
    if (readFile(rootPath(LOG_PATH), text)) {
        std::vector<std::string> lines = splitLines(strip(text));
        if (lines.size() > 12) lines.erase(lines.begin(), lines.end() - 12);
        tail = lines;
    }
    std::string joined;
    for (size_t i = 0; i < tail.size(); ++i) {
        if (i) joined += ", ";
        joined += tail[i];
    }
    outStream() << "  log: " << (joined.empty() ? QStringLiteral("(empty)") : QString::fromStdString(joined)) << "\n";
    outStream().flush();
    return 0;
}

int main(int argc, char **argv)
{
    const char *root = std::getenv("SABYOS_ROOT");
    PRE = root ? root : "";
    while (!PRE.empty() && PRE.back() == '/') PRE.pop_back();

    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) args.push_back(argv[i]);
    std::string cmd = args.empty() ? "fix" : args[0];
    if (cmd == "status") {
        emitJson(status());
        return 0;
    }
    if (cmd == "--auto" || cmd == "auto") {
        if (geteuid() != 0 && PRE.empty()) {
            appendLog("--auto needs root.");
            return 0;
        }
        return cmdFix(true);
    }
    if (cmd == "stable") {
        return cmdStable();
    }
    if (cmd == "report") return cmdReport();
    if (cmd == "help" || cmd == "-h" || cmd == "--help") {
        outStream() << DOC << "\n";
        outStream().flush();
        return 0;
    }
    if (cmd != "fix" && cmd != "new") {
        outStream() << DOC << "\n";
        outStream().flush();
        return 2;
    }
    return cmdFix(false);
}

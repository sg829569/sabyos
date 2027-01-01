// sabyOS network helper (C++ / Qt5 Core port of sabyos-network-setup).
// No Python. Uses NetworkManager (nmcli) and the shared netqr.h QR reader.
#include <QtCore>
#include "netqr.h"

#include <arpa/inet.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <functional>
#include <glob.h>
#include <iostream>
#include <netdb.h>
#include <poll.h>
#include <pwd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <thread>
#include <unistd.h>

using namespace netqr;

static const QStringList FALLBACK_GATEWAYS = {
    "192.168.1.1", "192.168.0.1", "192.168.1.254", "192.168.0.254",
    "10.0.0.1", "10.0.0.138", "10.0.1.1", "10.1.1.1",
    "192.168.8.1", "192.168.18.1", "192.168.31.1", "192.168.2.1",
    "192.168.100.1", "192.168.88.1", "192.168.4.1", "192.168.50.1",
    "192.168.178.1", "172.16.0.1"
};
static const QStringList INTERNET_CHECK_IPS = {"1.1.1.1:443", "8.8.8.8:443"};
static const QString INTERNET_CHECK_HOST = "connectivitycheck.gstatic.com";
static const QString INTERNET_CHECK_PATH = "/generate_204";
static const QString PUBLIC_DNS = "1.1.1.1,8.8.8.8";
static const int PREFERRED_HOST_NUMBERS[] = {254, 253, 252, 250, 249, 248, 247, 246, 245, 244,
                                             243, 242, 241, 240, 239};

static QString rootPrefix() {
    QString p = qEnvironmentVariable("SABYOS_ROOT");
    while (p.endsWith('/')) p.chop(1);
    return p;
}

static QString rootPath(const QString &path) { return rootPrefix() + path; }

static bool fileExists(const QString &p) {
    struct stat st;
    return !p.isEmpty() && ::stat(p.toLocal8Bit().constData(), &st) == 0 && S_ISREG(st.st_mode);
}
static bool dirExists(const QString &p) {
    struct stat st;
    return !p.isEmpty() && ::stat(p.toLocal8Bit().constData(), &st) == 0 && S_ISDIR(st.st_mode);
}
static bool isExecutable(const QString &p) {
    return fileExists(p) && ::access(p.toLocal8Bit().constData(), X_OK) == 0;
}

static QString whichTool(const QString &name, const QStringList &fallbacks) {
    QString found = QStandardPaths::findExecutable(name);
    if (!found.isEmpty()) return found;
    for (const QString &path : fallbacks) {
        for (const QString &cand : {rootPath(path), path}) {
            if (isExecutable(cand)) return cand;
        }
    }
    return QString();
}

static QString nmcliPath() { return whichTool("nmcli", {"/usr/bin/nmcli", "/bin/nmcli"}); }

struct CmdResult {
    int code = -1;
    QString out;
};

static CmdResult runCmd(const QStringList &cmd, int timeoutSec = 15, const QByteArray &stdinData = QByteArray(),
                        const QProcessEnvironment *env = nullptr) {
    CmdResult res;
    if (cmd.isEmpty()) return res;
    QProcess proc;
    if (env) proc.setProcessEnvironment(*env);
    proc.setProcessChannelMode(QProcess::MergedChannels);
    proc.setProgram(cmd.first());
    proc.setArguments(cmd.mid(1));
    proc.start();
    if (!proc.waitForStarted(3000)) {
        res.code = -1;
        res.out = proc.errorString();
        return res;
    }
    if (!stdinData.isEmpty()) proc.write(stdinData);
    proc.closeWriteChannel();
    if (!proc.waitForFinished(timeoutSec * 1000)) {
        proc.kill();
        proc.waitForFinished(500);
        res.code = -1;
        res.out = QStringLiteral("The command timed out.");
        return res;
    }
    res.code = proc.exitCode();
    res.out = QString::fromUtf8(proc.readAll());
    return res;
}

static QStringList nmcliSplit(const QString &line) {
    QStringList fields;
    QString cur;
    int i = 0;
    const int n = line.size();
    while (i < n) {
        const QChar ch = line.at(i);
        if (ch == '\\' && i + 1 < n) {
            cur += line.at(i + 1);
            i += 2;
            continue;
        }
        if (ch == ':') {
            fields << cur;
            cur.clear();
            i += 1;
            continue;
        }
        cur += ch;
        i += 1;
    }
    fields << cur;
    return fields;
}

static void emitJson(const QJsonObject &obj) {
    QByteArray out = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    out += '\n';
    std::fwrite(out.constData(), 1, (size_t)out.size(), stdout);
    std::fflush(stdout);
}

static QStringList splitLines(const QString &text) {
    QStringList out;
    for (const QString &ln : text.split('\n')) out << QString(ln).remove('\r');
    return out;
}

static QString readLineStdin() {
    if (::isatty(0)) return QString();
    std::string line;
    if (!std::getline(std::cin, line)) return QString();
    while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
    return QString::fromStdString(line);
}

// ---------------------------------------------------------------------------
static QStringList firmwareMissing() {
    QStringList missing;
    if (!fileExists(rootPath("/lib/firmware/ath10k/QCA6174/hw3.0/firmware-6.bin")))
        missing << "Atheros Wi-Fi firmware";
    glob_t g;
    std::memset(&g, 0, sizeof(g));
    bool iwl = ::glob(rootPath("/lib/firmware/iwlwifi-*.ucode").toLocal8Bit().constData(), 0, nullptr, &g) == 0 &&
               g.gl_pathc > 0;
    ::globfree(&g);
    if (!iwl) missing << "Intel Wi-Fi firmware";
    if (!fileExists(rootPath("/lib/firmware/rtw88/rtw8822c_fw.bin")) ||
        !fileExists(rootPath("/lib/firmware/rtw89/rtw8852a_fw.bin")))
        missing << "Realtek Wi-Fi firmware";
    if (!dirExists(rootPath("/lib/firmware/mediatek")) ||
        !fileExists(rootPath("/lib/firmware/mediatek/mt7615_n9.bin")))
        missing << "MediaTek Wi-Fi firmware";
    if (!fileExists(rootPath("/lib/firmware/brcm/brcmfmac43602-pcie.bin")))
        missing << "Broadcom Wi-Fi firmware";
    return missing;
}

static QStringList supportMissing() {
    QStringList missing;
    if (whichTool("wpa_supplicant", {"/sbin/wpa_supplicant", "/usr/sbin/wpa_supplicant"}).isEmpty())
        missing << "wpa_supplicant";
    if (whichTool("iw", {"/usr/sbin/iw", "/sbin/iw"}).isEmpty())
        missing << "iw";
    if (whichTool("rfkill", {"/usr/sbin/rfkill", "/sbin/rfkill"}).isEmpty())
        missing << "rfkill";
    missing += firmwareMissing();
    return missing;
}

static bool nmRunning() {
    const QString nm = nmcliPath();
    if (nm.isEmpty()) return false;
    CmdResult r = runCmd({nm, "-t", "-f", "RUNNING", "general"}, 5);
    return r.code == 0 && r.out.trimmed().compare("running", Qt::CaseInsensitive) == 0;
}

static bool wifiRadioState(const QString &nm) {
    CmdResult r = runCmd({nm, "-t", "-f", "WIFI", "radio"}, 5);
    return r.code == 0 && r.out.trimmed().compare("enabled", Qt::CaseInsensitive) == 0;
}

struct DeviceRow {
    QString device, typeText, state, connection;
};

static QList<DeviceRow> deviceRows(const QString &nm) {
    QList<DeviceRow> rows;
    CmdResult r = runCmd({nm, "-t", "-f", "DEVICE,TYPE,STATE,CONNECTION", "device"}, 6);
    if (r.code != 0) return rows;
    for (const QString &line : splitLines(r.out)) {
        if (line.trimmed().isEmpty()) continue;
        QStringList f = nmcliSplit(line);
        while (f.size() < 4) f << "";
        rows.append({f[0].trimmed(), f[1].trimmed().toLower(), f[2].trimmed().toLower(), f[3].trimmed()});
    }
    return rows;
}

static QString deviceIp4(const QString &nm, const QString &device) {
    CmdResult r = runCmd({nm, "-t", "-f", "IP4.ADDRESS", "device", "show", device}, 5);
    if (r.code != 0) return "";
    QStringList addrs;
    for (const QString &line : splitLines(r.out)) {
        int idx = line.indexOf(':');
        if (idx < 0) continue;
        QString val = line.mid(idx + 1).trimmed();
        if (!val.isEmpty() && !addrs.contains(val)) addrs << val;
    }
    return addrs.join(", ");
}

static QString activeSsid(const QString &nm) {
    CmdResult r = runCmd({nm, "-t", "-f", "IN-USE,SSID", "device", "wifi", "list", "--rescan", "no"}, 5);
    if (r.code != 0) return "";
    for (const QString &line : splitLines(r.out)) {
        QStringList f = nmcliSplit(line);
        if (f.size() >= 2 && f[0].trimmed() == "*") return f[1];
    }
    return "";
}

// ---------------------------------------------------------------------------
static QString cleanError(const QString &text) {
    QStringList lines;
    for (const QString &line : splitLines(text)) {
        QString t = line.trimmed();
        if (!t.isEmpty()) lines << t;
    }
    for (int i = lines.size() - 1; i >= 0; --i) {
        QString line = lines.at(i);
        QString low = line.toLower();
        if (low.startsWith("error:") || low.contains("secrets were required") || low.contains("not authorized")) {
            if (low.startsWith("error:")) line = line.mid(6).trimmed();
            return line.left(300);
        }
    }
    return lines.isEmpty() ? QString("") : lines.last().left(300);
}

static QString friendlyConnectError(const QString &out, const QString &ssid, bool hadPassword) {
    Q_UNUSED(hadPassword);
    const QString low = out.toLower();
    const QString detail = cleanError(out);
    QString msg;
    if (low.contains("ip configuration") || low.contains("could not be reserved") || low.contains("dhcp") ||
        (low.contains("timeout") && low.contains("server"))) {
        msg = "The Wi-Fi network was found, but the router did not give an IP address "
              "to this computer (DHCP timeout). Check the router and try again.";
    } else if (low.contains("timeout was reached") || low.contains("timed out") || low.contains("timeout")) {
        msg = "NetworkManager gave up waiting for the network. The router did not answer "
              "in time. Check that the router is on and near, then try again.";
    } else if (low.contains("secrets were required") || low.contains("no secrets") ||
               (low.contains("password") && (low.contains("invalid") || low.contains("wrong") || low.contains("required")))) {
        msg = "The Wi-Fi password is wrong or missing. Check the password and try again.";
    } else if (low.contains("4-way handshake") || (low.contains("supplicant") && low.contains("timeout"))) {
        msg = "The Wi-Fi password is wrong. Check the password and try again.";
    } else if (low.contains("no network with ssid") || (low.contains("not found") && low.contains("ssid"))) {
        msg = "The network is not in range. Move closer and try again.";
    } else if (low.contains("not authorized")) {
        msg = "Not authorized to change network settings. Start sabyOS Settings with admin rights.";
    } else if (low.contains("no wi-fi device")) {
        msg = "No Wi-Fi adapter was found. Install or repair Wi-Fi support first.";
    } else if (low.contains("connection activation failed")) {
        msg = "The network did not start the connection.";
    } else {
        msg = "Could not connect to " + ssid + ".";
    }
    if (!detail.isEmpty() && !msg.toLower().contains(detail.toLower()))
        msg += "\n\nDetails: " + detail;
    return msg;
}

// ---------------------------------------------------------------------------
struct Profile {
    QString uuid, name, ssid;
};

static QList<Profile> wifiProfileRows(const QString &nm) {
    QList<Profile> rows;
    CmdResult r = runCmd({nm, "-t", "-f", "UUID,NAME,TYPE", "connection", "show"}, 10);
    if (r.code != 0) return rows;
    for (const QString &line : splitLines(r.out)) {
        if (line.trimmed().isEmpty()) continue;
        QStringList f = nmcliSplit(line);
        while (f.size() < 3) f << "";
        if (f[2].trimmed() != "802-11-wireless" && f[2].trimmed() != "wifi") continue;
        QString uuid = f[0].trimmed();
        if (uuid.isEmpty()) continue;
        CmdResult r2 = runCmd({nm, "-g", "802-11-wireless.ssid", "connection", "show", "uuid", uuid}, 8);
        QString ssid2 = r2.code == 0 ? r2.out.trimmed() : QString();
        rows.append({uuid, f[1], ssid2});
    }
    return rows;
}

static QList<Profile> profilesForSsid(const QString &nm, const QString &ssid) {
    QList<Profile> out;
    for (const Profile &p : wifiProfileRows(nm))
        if (p.ssid == ssid) out << p;
    return out;
}

static QString nmcliGet(const QString &nm, const QString &uuid, const QString &key, int timeout = 6) {
    CmdResult r = runCmd({nm, "-g", key, "connection", "show", "uuid", uuid}, timeout);
    return r.code == 0 ? r.out.trimmed() : QString();
}

static QString pskFlags(const QString &value) {
    QStringList parts = value.trimmed().toLower().split(' ', Qt::SkipEmptyParts);
    return parts.isEmpty() ? QString("") : parts.first();
}

static QString profileKeyMgmt(const QString &nm, const Profile &prof) {
    return nmcliGet(nm, prof.uuid, "802-11-wireless-security.key-mgmt").trimmed().toLower();
}

static bool profileStoresPassword(const QString &nm, const Profile &prof) {
    QString km = profileKeyMgmt(nm, prof);
    if (km.isEmpty() || km == "none") return true;
    QString flags = pskFlags(nmcliGet(nm, prof.uuid, "802-11-wireless-security.psk-flags"));
    return flags.isEmpty() || flags == "0";
}

static bool pickWifiProfile(const QString &nm, const QString &ssid, Profile &out) {
    QList<Profile> profs = profilesForSsid(nm, ssid);
    for (const Profile &p : profs) {
        if (profileStoresPassword(nm, p)) { out = p; return true; }
    }
    if (!profs.isEmpty()) { out = profs.first(); return true; }
    return false;
}

struct SavedInfo { bool saved = true; bool has_password = false; };

static QMap<QString, SavedInfo> savedWifiInfo(const QString &nm) {
    QMap<QString, SavedInfo> info;
    for (const Profile &prof : wifiProfileRows(nm)) {
        if (prof.ssid.isEmpty()) continue;
        QString km = profileKeyMgmt(nm, prof);
        SavedInfo entry;
        if (km.isEmpty() || km == "none") entry = {true, false};
        else if (profileStoresPassword(nm, prof)) entry = {true, true};
        else continue;
        auto it = info.find(prof.ssid);
        if (it == info.end() || (entry.has_password && !it->has_password)) info[prof.ssid] = entry;
    }
    return info;
}

static QStringList wifiModifyBase(const QString &nm, const QString &uuid, bool hidden,
                                  const QString &password = QString(), const QString &keyMgmt = QString(),
                                  const QString &ipv4Method = "auto", const QString &ipv6Method = "auto") {
    QStringList cmd = {nm, "connection", "modify", "uuid", uuid,
                       "802-11-wireless.powersave", "2",
                       "ipv4.method", ipv4Method,
                       "ipv6.method", ipv6Method,
                       "connection.autoconnect", "yes",
                       "connection.autoconnect-retries", "0"};
    if (ipv4Method == "auto")
        cmd << "ipv4.addresses" << "" << "ipv4.gateway" << "" << "ipv4.dns" << "" << "ipv4.ignore-auto-dns" << "no";
    if (hidden) cmd << "802-11-wireless.hidden" << "yes";
    if (keyMgmt == "none") {
        cmd << "802-11-wireless-security.key-mgmt" << "none";
    } else if (!password.isEmpty()) {
        cmd << "802-11-wireless-security.key-mgmt" << (keyMgmt.isEmpty() ? QString("wpa-psk") : keyMgmt)
            << "802-11-wireless-security.psk-flags" << "0"
            << "802-11-wireless-security.psk" << password;
    } else if (keyMgmt == "sae") {
        cmd << "802-11-wireless-security.key-mgmt" << "sae" << "802-11-wireless-security.psk-flags" << "0";
    } else if (keyMgmt == "wpa-psk") {
        cmd << "802-11-wireless-security.psk-flags" << "0";
    }
    return cmd;
}

static bool isDhcpError(const QString &text) {
    const QString low = text.toLower();
    return low.contains("ip configuration") || low.contains("could not be reserved") || low.contains("dhcp") ||
           low.contains("no lease") || (low.contains("timeout") && low.contains("server"));
}

static QString nmcliDisplayCmd(const QStringList &cmd, const QString &password) {
    QStringList shown;
    bool hideNext = false;
    for (const QString &token : cmd) {
        if (hideNext) { shown << "***"; hideNext = false; continue; }
        if (!password.isEmpty() && token == password) { shown << "***"; continue; }
        shown << token;
        if (token == "password" || token.endsWith(".psk")) hideNext = true;
    }
    return shown.join(' ');
}


// ---------------------------------------------------------------------------
static bool macRandomEnabled();
static QString macRandomMode();

struct RtwPower {
    bool module = false;
    QString disable_aspm, disable_lps_deep;
    bool conf = false, fixed = false;
};

static RtwPower rtw88PowerState() {
    RtwPower info;
    info.module = dirExists(rootPath("/sys/module/rtw88_pci")) || dirExists(rootPath("/sys/module/rtw88_core"));
    info.conf = fileExists(rootPath("/etc/modprobe.d/sabyos-rtw88.conf"));
    auto readParam = [](const QString &path) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) return QString();
        return QString::fromUtf8(f.readAll()).trimmed();
    };
    info.disable_aspm = readParam(rootPath("/sys/module/rtw88_pci/parameters/disable_aspm"));
    info.disable_lps_deep = readParam(rootPath("/sys/module/rtw88_core/parameters/disable_lps_deep"));
    info.fixed = info.conf && (info.disable_aspm == "Y" || info.disable_aspm == "1") &&
                 (info.disable_lps_deep == "Y" || info.disable_lps_deep == "1");
    return info;
}

static QString wifiReportPath() {
    QString override = qEnvironmentVariable("SABYOS_WIFI_REPORT").trimmed();
    if (!override.isEmpty()) return override;
    if (!rootPrefix().isEmpty()) return rootPath("/tmp/sabyos-wifi-report.txt");
    QString user = qEnvironmentVariable("SUDO_USER");
    if (user.isEmpty()) user = qEnvironmentVariable("USER");
    if (!user.isEmpty() && user != "root") {
        struct passwd *pw = ::getpwnam(user.toLocal8Bit().constData());
        if (pw && pw->pw_dir && dirExists(QString::fromLocal8Bit(pw->pw_dir)))
            return QString::fromLocal8Bit(pw->pw_dir) + "/sabyos-wifi-report.txt";
    }
    if (dirExists("/home/user")) return "/home/user/sabyos-wifi-report.txt";
    return "/tmp/sabyos-wifi-report.txt";
}

static bool writeReport(const QString &path, const QString &text) {
    QFileInfo fi(path);
    QDir().mkpath(fi.absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    f.write(text.toUtf8());
    f.close();
    ::chmod(path.toLocal8Bit().constData(), 0644);
    if (rootPrefix().isEmpty()) {
        QString user = qEnvironmentVariable("SUDO_USER");
        if (!user.isEmpty() && user != "root") {
            struct passwd *pw = ::getpwnam(user.toLocal8Bit().constData());
            if (pw) ::chown(path.toLocal8Bit().constData(), pw->pw_uid, pw->pw_gid);
        }
    }
    return true;
}

struct ScanWifi {
    bool found = false;
    QString signal, security, raw;
};

static ScanWifi scannedWifi(const QString &nm, const QString &ssid) {
    ScanWifi res;
    CmdResult r = runCmd({nm, "-t", "-f", "SSID,SIGNAL,SECURITY", "device", "wifi", "list", "--rescan", "no"}, 8);
    res.raw = r.out;
    if (r.code != 0 || ssid.isEmpty()) return res;
    int bestSig = -1;
    QString bestSec;
    bool any = false;
    for (const QString &line : splitLines(r.out)) {
        if (line.trimmed().isEmpty()) continue;
        QStringList f = nmcliSplit(line);
        while (f.size() < 3) f << "";
        if (f[0] != ssid) continue;
        QString sec = f[2].trimmed();
        if (sec == "--" || sec == "none" || sec == "None") sec = "";
        bool ok = false;
        int sig = f[1].trimmed().toInt(&ok);
        if (!ok) sig = 0;
        if (!any || sig > bestSig) { any = true; bestSig = sig; bestSec = sec; }
    }
    if (any) {
        res.found = true;
        res.signal = QString::number(bestSig);
        res.security = bestSec;
    }
    return res;
}

struct InternetStatus { bool ok = false, ip = false, dns = false, web = false; };

static QString internetText(const InternetStatus &st) {
    auto word = [](bool b) { return b ? "works" : "failed"; };
    return QString("IPv4 Internet: %1; DNS lookup: %2; web test: %3; result: %4")
        .arg(word(st.ip), word(st.dns), word(st.web), st.ok ? "Internet works" : "no Internet");
}

static bool tcpOpen(const QString &host, int port, double timeoutSec = 2.5) {
    struct addrinfo hints, *res = nullptr;
    std::memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (::getaddrinfo(host.toLocal8Bit().constData(), QString::number(port).toLocal8Bit().constData(), &hints, &res) != 0 || !res)
        return false;
    bool ok = false;
    for (struct addrinfo *ai = res; ai && !ok; ai = ai->ai_next) {
        int fd = ::socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (fd < 0) continue;
        int flags = ::fcntl(fd, F_GETFL, 0);
        ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
        int rc = ::connect(fd, ai->ai_addr, ai->ai_addrlen);
        if (rc == 0) ok = true;
        else if (errno == EINPROGRESS) {
            struct pollfd pfd{fd, POLLOUT, 0};
            if (::poll(&pfd, 1, (int)(timeoutSec * 1000)) > 0) {
                int err = 0;
                socklen_t len = sizeof(err);
                if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) == 0 && err == 0) ok = true;
            }
        }
        ::close(fd);
    }
    ::freeaddrinfo(res);
    return ok;
}

static bool ipInternetOk(double timeoutSec = 2.5) {
    for (const QString &item : INTERNET_CHECK_IPS) {
        int colon = item.indexOf(':');
        QString host = item.left(colon);
        int port = item.mid(colon + 1).toInt();
        if (tcpOpen(host, port, timeoutSec)) return true;
    }
    return false;
}

static bool dnsLookup(const QString &host = QString(), double timeoutSec = 3.0) {
    QString h = host.isEmpty() ? INTERNET_CHECK_HOST : host;
    auto found = std::make_shared<std::atomic<bool>>(false);
    std::thread worker([h, found]() {
        struct addrinfo hints, *res = nullptr;
        std::memset(&hints, 0, sizeof(hints));
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        if (::getaddrinfo(h.toLocal8Bit().constData(), "80", &hints, &res) == 0 && res) {
            found->store(true);
            ::freeaddrinfo(res);
        }
    });
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds((long long)(timeoutSec * 1000));
    while (!found->load() && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    if (found->load()) {
        worker.join();
        return true;
    }
    worker.detach();
    return false;
}

static bool httpInternetOk(const QString &host = QString(), const QString &path = QString(), double timeoutSec = 4.0) {
    QString h = host.isEmpty() ? INTERNET_CHECK_HOST : host;
    QString p = path.isEmpty() ? INTERNET_CHECK_PATH : path;
    struct addrinfo hints, *res = nullptr;
    std::memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    if (::getaddrinfo(h.toLocal8Bit().constData(), "80", &hints, &res) != 0 || !res) return false;
    std::vector<struct addrinfo *> v4, all;
    for (struct addrinfo *ai = res; ai; ai = ai->ai_next) {
        all.push_back(ai);
        if (ai->ai_family == AF_INET) v4.push_back(ai);
    }
    std::vector<struct addrinfo *> use = v4.empty() ? all : v4;
    bool ok = false;
    int tries = 0;
    for (struct addrinfo *ai : use) {
        if (++tries > 3) break;
        int fd = ::socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (fd < 0) continue;
        int flags = ::fcntl(fd, F_GETFL, 0);
        ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
        int rc = ::connect(fd, ai->ai_addr, ai->ai_addrlen);
        bool connected = (rc == 0);
        if (rc != 0 && errno == EINPROGRESS) {
            struct pollfd pfd{fd, POLLOUT, 0};
            if (::poll(&pfd, 1, (int)(timeoutSec * 1000)) > 0) {
                int err = 0;
                socklen_t len = sizeof(err);
                if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) == 0 && err == 0) connected = true;
            }
        }
        if (connected) {
            QByteArray req = QString("GET %1 HTTP/1.1\r\nHost: %2\r\nUser-Agent: sabyOS\r\nConnection: close\r\n\r\n")
                                 .arg(p, h).toLatin1();
            ssize_t sent = ::send(fd, req.constData(), (size_t)req.size(), 0);
            if (sent == req.size()) {
                struct pollfd pfd{fd, POLLIN, 0};
                if (::poll(&pfd, 1, (int)(timeoutSec * 1000)) > 0) {
                    char buf[64];
                    ssize_t n = ::recv(fd, buf, sizeof(buf) - 1, 0);
                    if (n > 0) {
                        buf[n] = 0;
                        QString line = QString::fromLatin1(buf).section('\r', 0, 0);
                        QStringList parts = line.split(' ', Qt::SkipEmptyParts);
                        if (parts.size() >= 2 && (parts[1] == "200" || parts[1] == "204")) ok = true;
                    }
                }
            }
        }
        ::close(fd);
        if (ok) break;
    }
    ::freeaddrinfo(res);
    return ok;
}

static InternetStatus checkInternet(double waitSec = 0.0, const QString &host = QString(), const QString &path = QString()) {
    if (waitSec > 0) std::this_thread::sleep_for(std::chrono::milliseconds((long long)(waitSec * 1000)));
    InternetStatus st;
    st.ip = ipInternetOk();
    st.dns = dnsLookup(host);
    st.web = st.ip && st.dns && httpInternetOk(host, path);
    st.ok = st.ip && st.dns && st.web;
    return st;
}

static QJsonObject internetJson(const InternetStatus &st) {
    QJsonObject o;
    o["ok"] = st.ok;
    o["ip"] = st.ip;
    o["dns"] = st.dns;
    o["web"] = st.web;
    return o;
}

// ---------------------------------------------------------------------------
struct StepResult { int code = -1; QString out; };
using StepFn = std::function<StepResult(const QStringList &, int)>;
using NoteFn = std::function<void(const QString &)>;

static QStringList buildWifiReport(const QString &nm, const QString &ssid, bool hidden, bool hadPassword,
                                   const QStringList &steps, const QString &result, const QString &message) {
    QStringList lines;
    lines << "sabyOS Wi-Fi connection report"
          << "Time: " + QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss");
    char host[256];
    if (::gethostname(host, sizeof(host)) == 0) {
        host[sizeof(host) - 1] = 0;
        lines << QString("Computer: ") + QString::fromLocal8Bit(host);
    }
    lines << "Network (SSID): " + (ssid.isEmpty() ? QString("(none)") : ssid)
          << QString("Hidden: %1   Password given: %2").arg(hidden ? "yes" : "no", hadPassword ? "yes" : "no")
          << "Result: " + result;
    if (!message.isEmpty()) lines << "Message: " + QString(message).replace("\n", " ");
    lines << "Random MAC option: " + QString(macRandomEnabled() ? "on" : "off")
          << ""
          << "--- commands and output ---";
    lines += steps;
    if (!nm.isEmpty()) {
        lines << "" << "--- nmcli device status ---";
        CmdResult r = runCmd({nm, "device", "status"}, 6);
        lines << r.out.trimmed();
        for (const DeviceRow &row : deviceRows(nm)) {
            if (row.typeText == "wifi" || row.typeText == "802-11-wireless") {
                CmdResult r2 = runCmd({nm, "-f",
                    "GENERAL.STATE,GENERAL.STATE-REASON,GENERAL.CONNECTION,IP4.ADDRESS,IP4.GATEWAY,IP4.DNS,IP6.ADDRESS,IP6.DNS",
                    "device", "show", row.device}, 6);
                lines << "" << "--- Wi-Fi device " + row.device + " state ---" << r2.out.trimmed();
                break;
            }
        }
        lines << "" << "--- saved Wi-Fi profiles ---";
        QMap<QString, SavedInfo> saved = savedWifiInfo(nm);
        if (saved.isEmpty()) lines << "(none)";
        for (auto it = saved.constBegin(); it != saved.constEnd(); ++it)
            lines << QString("%1  (password saved: %2)").arg(it.key(), it->has_password ? "yes" : "no (open)");
        if (!ssid.isEmpty()) {
            lines << "" << "--- scan result for this network ---";
            ScanWifi sw = scannedWifi(nm, ssid);
            if (sw.found)
                lines << QString("found: yes  signal: %1  security: %2").arg(sw.signal, sw.security.isEmpty() ? QString("open") : sw.security);
            else
                lines << "found: no (the network was not in the scan list)";
        }
        lines << "" << "--- saved profile for this network ---";
        QList<Profile> profs = ssid.isEmpty() ? QList<Profile>() : profilesForSsid(nm, ssid);
        if (profs.isEmpty()) lines << "(none)";
        for (const Profile &prof : profs) {
            CmdResult r2 = runCmd({nm, "-f",
                "802-11-wireless-security.key-mgmt,802-11-wireless-security.psk-flags,"
                "802-11-wireless-security.auth-alg,802-11-wireless.cloned-mac-address,"
                "802-11-wireless.bssid,ipv4.method,ipv4.addresses,ipv4.gateway,ipv4.dns,"
                "ipv4.ignore-auto-dns,ipv4.dhcp-client-id,ipv6.method,connection.autoconnect,"
                "connection.autoconnect-retries,802-11-wireless.powersave",
                "connection", "show", "uuid", prof.uuid}, 6);
            lines << QString("profile: %1 (%2)").arg(prof.name, prof.uuid) << r2.out.trimmed();
        }
        lines << "" << "--- Static IP fallback (Hotfix 28) ---"
              << "gateway guesses: " + FALLBACK_GATEWAYS.join(", ");
        for (const Profile &prof : wifiProfileRows(nm)) {
            QString method = nmcliGet(nm, prof.uuid, "ipv4.method");
            QString addr = nmcliGet(nm, prof.uuid, "ipv4.addresses");
            QString gw = nmcliGet(nm, prof.uuid, "ipv4.gateway");
            lines << QString("%1: IPv4 method=%2 address=%3 gateway=%4")
                         .arg(prof.name, method.isEmpty() ? "-" : method, addr.isEmpty() ? "-" : addr, gw.isEmpty() ? "-" : gw);
        }
        lines << "" << "--- Internet test (Hotfix 29) ---";
        InternetStatus st = checkInternet(0.0);
        lines << internetText(st) << "";
        lines << "--- NetworkManager journal (last 70 lines) ---";
        QString journalctl = whichTool("journalctl", {"/usr/bin/journalctl", "/bin/journalctl"});
        if (!journalctl.isEmpty()) {
            CmdResult rj = runCmd({journalctl, "-u", "NetworkManager", "--no-pager", "-n", "70"}, 7);
            QString out = rj.out.trimmed();
            if (out.size() > 9000) out = out.right(9000);
            lines << out;
        } else {
            lines << "(journalctl not found)";
        }
    }
    lines << "" << "--- hardware and driver ---";
    QString lspci = whichTool("lspci", {"/usr/sbin/lspci", "/usr/bin/lspci", "/sbin/lspci"});
    if (!lspci.isEmpty()) {
        CmdResult rl = runCmd({lspci, "-nnk"}, 6);
        QStringList keep, chunk;
        for (const QString &line : splitLines(rl.out)) {
            if (!line.startsWith('\t') && !line.startsWith(' ')) {
                if (!chunk.isEmpty() && (chunk[0].contains("Network controller") || chunk[0].contains("Ethernet controller")))
                    keep += chunk;
                chunk.clear();
                chunk << line;
            } else {
                chunk << line;
            }
        }
        if (!chunk.isEmpty() && (chunk[0].contains("Network controller") || chunk[0].contains("Ethernet controller")))
            keep += chunk;
        lines << (keep.isEmpty() ? QString("(no network controller lines)") : keep.join("\n"));
    } else {
        lines << "(lspci not found)";
    }
    CmdResult rl = runCmd({"/bin/sh", "-c", "lsmod 2>/dev/null | grep -Ei 'rtw|rtl|mt7|ath|iwl|brcm|wl' || true"}, 5);
    lines << "kernel modules:\n" + rl.out.trimmed();
    QString iw = whichTool("iw", {"/usr/sbin/iw", "/sbin/iw"});
    if (!iw.isEmpty()) {
        QString script = QString("%1 dev 2>&1; for n in $(%1 dev 2>/dev/null | awk '/Interface/{print $2}'); do echo \"== $n\"; %1 dev \"$n\" get power_save 2>&1; done || true").arg(iw);
        CmdResult ri = runCmd({"/bin/sh", "-c", script}, 5);
        lines << ri.out.trimmed();
    }
    CmdResult rd = runCmd({"/bin/sh", "-c", "dmesg 2>/dev/null | grep -Ei 'firmware|rtw|rtl|mt7|ath|iwl|brcm' | tail -n 25 || true"}, 5);
    lines << "kernel messages (last 25 Wi-Fi lines):\n" + rd.out.trimmed();
    lines << "" << "--- Realtek rtw88 power fix (Hotfix 27) ---";
    RtwPower power = rtw88PowerState();
    lines << QString("config /etc/modprobe.d/sabyos-rtw88.conf: ") + (power.conf ? "yes" : "no")
          << "rtw88_pci disable_aspm: " + (power.disable_aspm.isEmpty() ? QString("(not loaded)") : power.disable_aspm)
          << "rtw88_core disable_lps_deep: " + (power.disable_lps_deep.isEmpty() ? QString("(not loaded)") : power.disable_lps_deep);
    if (power.module)
        lines << "result: " + QString(power.fixed ? "active (power saving fix is on)"
                                                 : "NOT active - restart the computer once after the update and try again");
    else
        lines << "result: no rtw88 module loaded (not a Realtek rtw88 card)";
    return lines;
}

// ---------------------------------------------------------------------------
// Static IP and Internet repair
// ---------------------------------------------------------------------------
struct ArpEntries {
    QMap<QString, QString> map;
};

static ArpEntries arpEntries(const QString &device = QString()) {
    ArpEntries out;
    QString table = qEnvironmentVariable("SABYOS_ARP_TABLE");
    if (table.isEmpty()) table = rootPath("/proc/net/arp");
    QFile f(table);
    if (!f.open(QIODevice::ReadOnly)) return out;
    QStringList lines = splitLines(QString::fromUtf8(f.readAll()));
    for (int i = 1; i < lines.size(); ++i) {
        QStringList parts = lines.at(i).split(' ', Qt::SkipEmptyParts);
        if (parts.size() < 6) continue;
        QString ip = parts[0], flags = parts[2].toLower(), mac = parts[3], dev = parts[5];
        if (flags != "0x2" || mac.isEmpty() || mac == "00:00:00:00:00:00") continue;
        if (!device.isEmpty() && dev != device) continue;
        out.map[ip] = mac;
    }
    return out;
}

static QStringList probeAddresses(const QStringList &gateways) {
    QStringList addrs;
    QSet<QString> seen;
    for (const QString &gw : gateways) {
        QStringList parts = gw.split('.');
        if (parts.size() != 4) continue;
        QString net = parts.mid(0, 3).join('.');
        if (seen.contains(net)) continue;
        seen.insert(net);
        QString last = gateways.contains(net + ".251") ? "250" : "251";
        addrs << net + "." + last + "/24";
    }
    return addrs;
}

static QList<int> sendArpProbes(const QStringList &ips) {
    QList<int> socks;
    for (const QString &ip : ips) {
        int fd = ::socket(AF_INET, SOCK_DGRAM, 0);
        if (fd < 0) continue;
        int flags = ::fcntl(fd, F_GETFL, 0);
        ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
        struct sockaddr_in sa;
        std::memset(&sa, 0, sizeof(sa));
        sa.sin_family = AF_INET;
        sa.sin_port = htons(9);
        if (::inet_pton(AF_INET, ip.toLatin1().constData(), &sa.sin_addr) == 1) {
            char b = 0;
            ::sendto(fd, &b, 1, 0, (struct sockaddr *)&sa, sizeof(sa));
        }
        socks << fd;
    }
    return socks;
}

static ArpEntries probeArp(const QStringList &ips, const QString &device = QString(), double waitSec = 1.5) {
    ArpEntries entries = arpEntries(device);
    QStringList missing;
    for (const QString &ip : ips)
        if (!entries.map.contains(ip)) missing << ip;
    if (missing.isEmpty()) return entries;
    QList<int> socks = sendArpProbes(missing);
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds((long long)(waitSec * 1000));
    while (std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        entries = arpEntries(device);
        bool all = true;
        for (const QString &ip : missing)
            if (!entries.map.contains(ip)) { all = false; break; }
        if (all) break;
    }
    for (int fd : socks) ::close(fd);
    return entries;
}

static QString pickGateway(const QStringList &gateways, const ArpEntries &entries) {
    for (const QString &gw : gateways)
        if (entries.map.contains(gw)) return gw;
    return "";
}

static QStringList freeIpCandidates(const QString &gateway, int count = 15) {
    int dot = gateway.lastIndexOf('.');
    QString prefix = dot >= 0 ? gateway.left(dot) : gateway;
    QStringList out;
    for (int i = 0; i < count && i < 15; ++i) out << prefix + "." + QString::number(PREFERRED_HOST_NUMBERS[i]);
    return out;
}

static QString wifiDeviceName(const QString &nm) {
    QList<DeviceRow> rows;
    for (const DeviceRow &r : deviceRows(nm))
        if (r.typeText == "wifi" || r.typeText == "802-11-wireless") rows << r;
    for (const DeviceRow &r : rows)
        if (r.state == "connected") return r.device;
    return rows.isEmpty() ? QString() : rows.first().device;
}

static void restoreDhcpProfile(const QString &nm, const QString &uuid, bool hidden, const QString &password,
                               const QString &keyMgmt, const StepFn &step) {
    step(wifiModifyBase(nm, uuid, hidden, password, keyMgmt), 15);
}

static QJsonObject tryStaticFallback(const QString &nm, const QString &ssid, bool hidden, const QString &password,
                                     const QString &keyMgmt, const Profile &prof, const StepFn &step,
                                     const NoteFn &note = NoteFn(), const QStringList &gateways = QStringList(),
                                     const QStringList &excludeIps = QStringList(), bool needInternet = true) {
    auto noteF = note ? note : [](const QString &) {};
    if (prof.uuid.isEmpty()) {
        QJsonObject o; o["ok"] = false; o["error"] = "No saved Wi-Fi profile."; return o;
    }
    const QString uuid = prof.uuid;
    QStringList gwList = gateways.isEmpty() ? FALLBACK_GATEWAYS : gateways;
    QStringList addrs = probeAddresses(gwList);
    if (addrs.isEmpty()) {
        QJsonObject o; o["ok"] = false; o["error"] = "No router gateway address to try."; return o;
    }
    noteF("static IP test: try routers at " + gwList.join(", "));
    QStringList probe = wifiModifyBase(nm, uuid, hidden, password, keyMgmt, "manual", "ignore");
    probe << "ipv4.addresses" << addrs.join(",") << "ipv4.gateway" << "" << "ipv4.dns" << ""
          << "ipv4.ignore-auto-dns" << "yes";
    StepResult sr = step(probe, 15);
    if (sr.code != 0) {
        restoreDhcpProfile(nm, uuid, hidden, password, keyMgmt, step);
        QJsonObject o; o["ok"] = false; o["error"] = "Could not start the static IP test."; return o;
    }
    sr = step({nm, "--wait", "25", "connection", "up", "uuid", uuid}, 30);
    if (sr.code != 0) {
        restoreDhcpProfile(nm, uuid, hidden, password, keyMgmt, step);
        QJsonObject o; o["ok"] = false; o["error"] = "The Wi-Fi connection did not start for the static IP test."; return o;
    }
    QString device = wifiDeviceName(nm);
    ArpEntries entries = probeArp(gwList, device, 2.0);
    QString gateway = pickGateway(gwList, entries);
    if (gateway.isEmpty()) {
        noteF("static IP test: no router answered ARP at those gateway addresses");
        restoreDhcpProfile(nm, uuid, hidden, password, keyMgmt, step);
        QJsonObject o; o["ok"] = false; o["error"] = "No router answered at the usual gateway addresses."; return o;
    }
    noteF("static IP test: router found at " + gateway);
    QSet<QString> excluded;
    for (const QString &e : excludeIps) excluded.insert(e);
    QStringList candidates;
    for (const QString &c : freeIpCandidates(gateway))
        if (c != gateway && !excluded.contains(c)) candidates << c;
    ArpEntries canEntries = probeArp(candidates, device, 1.2);
    for (auto it = canEntries.map.constBegin(); it != canEntries.map.constEnd(); ++it) entries.map[it.key()] = it.value();
    QStringList free;
    for (const QString &ip : candidates)
        if (!entries.map.contains(ip)) free << ip;
    if (free.isEmpty()) {
        noteF("static IP test: no free address found on " + gateway.left(gateway.lastIndexOf('.')) + ".0/24");
        restoreDhcpProfile(nm, uuid, hidden, password, keyMgmt, step);
        QJsonObject o; o["ok"] = false; o["error"] = "No free IP address was found near the router."; return o;
    }
    QStringList tries = free.mid(0, needInternet ? 2 : 1);
    QString dns = gateway + "," + PUBLIC_DNS;
    QString lastError;
    for (const QString &ip : tries) {
        QStringList finalCmd = wifiModifyBase(nm, uuid, hidden, password, keyMgmt, "manual", "disabled");
        finalCmd << "ipv4.addresses" << ip + "/24" << "ipv4.gateway" << gateway << "ipv4.dns" << dns
                 << "ipv4.ignore-auto-dns" << "yes";
        sr = step(finalCmd, 15);
        if (sr.code != 0) { lastError = "Could not start the static IP address."; break; }
        sr = step({nm, "--wait", "30", "connection", "up", "uuid", uuid}, 35);
        if (sr.code != 0) { lastError = "The router did not accept the static IP address."; break; }
        QString d2 = wifiDeviceName(nm);
        if (!d2.isEmpty()) device = d2;
        ArpEntries after = probeArp({gateway}, device, 2.0);
        if (!after.map.contains(gateway)) {
            noteF(QString("static IP test: router %1 did not answer with address %2").arg(gateway, ip));
            lastError = "The router did not answer with the static IP address.";
            continue;
        }
        if (needInternet) {
            InternetStatus st = checkInternet(1.0);
            noteF("Internet test after static IP " + ip + ": " + internetText(st));
            if (!st.ok) { lastError = "The static IP address did not reach the Internet."; continue; }
            noteF(QString("static IP works: address %1/24, router %2, DNS %3").arg(ip, gateway, dns));
            QJsonObject o;
            o["ok"] = true; o["ip"] = ip; o["gateway"] = gateway; o["dns"] = dns; o["internet"] = internetJson(st);
            return o;
        }
        noteF(QString("static IP works: address %1/24, router %2, DNS %3").arg(ip, gateway, dns));
        QJsonObject o; o["ok"] = true; o["ip"] = ip; o["gateway"] = gateway; o["dns"] = dns;
        return o;
    }
    restoreDhcpProfile(nm, uuid, hidden, password, keyMgmt, step);
    QJsonObject o;
    o["ok"] = false;
    o["error"] = lastError.isEmpty() ? "The static IP test failed." : lastError;
    return o;
}

static QJsonObject ensureWifiInternet(const QString &nm, const QString &ssid, bool hidden, const QString &password,
                                      const QString &keyMgmt, const Profile &prof, const StepFn &step,
                                      const NoteFn &note = NoteFn(), bool allowStatic = true) {
    auto noteF = note ? note : [](const QString &) {};
    InternetStatus st = checkInternet(0.5);
    noteF("Internet test: " + internetText(st));
    if (st.ok) {
        QJsonObject o; o["ok"] = true; o["fix"] = ""; o["internet"] = internetJson(st); return o;
    }
    if (prof.uuid.isEmpty()) {
        QJsonObject o; o["ok"] = false; o["error"] = "No saved Wi-Fi profile."; o["internet"] = internetJson(st); return o;
    }
    const QString uuid = prof.uuid;
    QString method = nmcliGet(nm, uuid, "ipv4.method").trimmed().toLower();
    if (method != "manual") method = "auto";
    noteF("Internet test failed. Try IPv4 only with DNS " + PUBLIC_DNS + ".");
    QStringList cmd = wifiModifyBase(nm, uuid, hidden, password, keyMgmt, method, "disabled");
    cmd << "ipv4.ignore-auto-dns" << "yes" << "ipv4.dns" << PUBLIC_DNS;
    StepResult sr = step(cmd, 15);
    if (sr.code == 0) sr = step({nm, "--wait", "30", "connection", "up", "uuid", uuid}, 35);
    if (sr.code == 0) {
        st = checkInternet(1.0);
        noteF("Internet test after IPv4-only fix: " + internetText(st));
        if (st.ok) {
            QJsonObject o; o["ok"] = true; o["fix"] = "ipv4"; o["internet"] = internetJson(st); return o;
        }
    }
    if (allowStatic) {
        QStringList excl;
        if (method == "manual") {
            QString current = nmcliGet(nm, uuid, "ipv4.addresses").section(',', 0, 0);
            QString currentIp = current.section('/', 0, 0).trimmed();
            if (!currentIp.isEmpty()) excl << currentIp;
        }
        QStringList gateways;
        QString dev = wifiDeviceName(nm);
        if (!dev.isEmpty()) {
            CmdResult gr = runCmd({nm, "-g", "IP4.GATEWAY", "device", "show", dev}, 5);
            QString gw = gr.code == 0 ? gr.out.trimmed().section('\n', 0, 0).trimmed() : QString();
            if (!gw.isEmpty()) {
                gateways << gw;
                for (const QString &g : FALLBACK_GATEWAYS)
                    if (g != gw) gateways << g;
            }
        }
        QJsonObject fb = tryStaticFallback(nm, ssid, hidden, password, keyMgmt, prof, step, noteF, gateways, excl, true);
        if (fb.value("ok").toBool()) {
            QJsonObject o;
            o["ok"] = true; o["fix"] = "static";
            o["internet"] = fb.value("internet").toObject();
            o["ip"] = fb.value("ip").toString();
            o["gateway"] = fb.value("gateway").toString();
            o["dns"] = fb.value("dns").toString();
            return o;
        }
    }
    QJsonObject o;
    o["ok"] = false; o["error"] = "The Wi-Fi connected, but the Internet test failed.";
    o["internet"] = internetJson(st);
    return o;
}

// ---------------------------------------------------------------------------
static QJsonObject statusObject(const QString &nm, const QStringList &missing0) {
    QStringList missing = missing0;
    QJsonObject data;
    data["nm"] = false;
    data["wifi_hw"] = false;
    data["wifi_enabled"] = false;
    data["wifi_device"] = "";
    data["wifi_state"] = "";
    data["wifi_ssid"] = "";
    data["active"] = QJsonArray();
    data["saved_networks"] = QJsonArray();
    if (nm.isEmpty()) {
        if (!missing.contains("NetworkManager")) missing << "NetworkManager";
        data["support_missing"] = QJsonArray::fromStringList(missing);
        data["support_ok"] = false;
        return data;
    }
    data["support_missing"] = QJsonArray::fromStringList(missing);
    data["support_ok"] = missing.isEmpty();
    if (!nmRunning()) return data;
    data["nm"] = true;
    data["wifi_enabled"] = wifiRadioState(nm);
    QList<DeviceRow> rows = deviceRows(nm);
    bool hasWifi = false;
    DeviceRow wifiDev;
    QJsonArray active;
    for (DeviceRow row : rows) {
        QString typ = row.typeText;
        if (typ == "802-11-wireless") typ = "wifi";
        if (typ == "802-3-ethernet") typ = "ethernet";
        if (typ == "wifi" && !hasWifi) { hasWifi = true; wifiDev = row; }
        if (row.state == "connected" && (typ == "wifi" || typ == "ethernet" || typ == "bluetooth" || typ == "wwan")) {
            QString name = (!row.connection.isEmpty() && row.connection != "--") ? row.connection : typ;
            QJsonObject a;
            a["name"] = name; a["type"] = typ; a["device"] = row.device; a["ip4"] = deviceIp4(nm, row.device);
            active.append(a);
        }
    }
    data["active"] = active;
    if (hasWifi) {
        data["wifi_hw"] = true;
        data["wifi_device"] = wifiDev.device;
        data["wifi_state"] = wifiDev.state;
        if (wifiDev.state == "connected") {
            QString ssid = activeSsid(nm);
            if (ssid.isEmpty() && wifiDev.connection != "--") ssid = wifiDev.connection;
            data["wifi_ssid"] = ssid;
        }
    }
    QJsonArray savedNets;
    for (const QString &name : savedWifiInfo(nm).keys()) savedNets.append(name);
    data["saved_networks"] = savedNets;
    return data;
}

static int cmdStatus() {
    emitJson(statusObject(nmcliPath(), supportMissing()));
    return 0;
}

static int cmdScan() {
    const QString nm = nmcliPath();
    auto fail = [](const QString &err) {
        QJsonObject o;
        o["ok"] = false; o["networks"] = QJsonArray(); o["error"] = err;
        emitJson(o);
        return 1;
    };
    if (nm.isEmpty()) return fail("NetworkManager (nmcli) is not installed.");
    if (!nmRunning()) return fail("NetworkManager is not running.");
    if (!wifiRadioState(nm)) return fail("Wi-Fi is off.");
    CmdResult r = runCmd({nm, "--wait", "20", "-t", "-f", "IN-USE,SSID,SIGNAL,SECURITY",
                          "device", "wifi", "list", "--rescan", "yes"}, 30);
    if (r.code != 0) {
        QString low = r.out.toLower();
        QString err;
        if (low.contains("no wi-fi device") || low.contains("no wifi device") ||
            (low.contains("not found") && low.contains("device")))
            err = "No Wi-Fi adapter was detected. Install or repair Wi-Fi support below.";
        else if (low.contains("not authorized"))
            err = "Not authorized to scan for Wi-Fi networks.";
        else
            err = cleanError(r.out);
        if (err.isEmpty()) err = "Wi-Fi scan failed.";
        return fail(err);
    }
    struct Net { QString ssid, security; int signal = 0; bool inUse = false; };
    QMap<QString, Net> seen;
    for (const QString &line : splitLines(r.out)) {
        if (line.trimmed().isEmpty()) continue;
        QStringList f = nmcliSplit(line);
        while (f.size() < 4) f << "";
        bool inUse = f[0].trimmed() == "*";
        QString ssid = f[1];
        if (ssid.isEmpty()) continue;
        bool ok = false;
        int sig = f[2].trimmed().toInt(&ok);
        if (!ok) sig = 0;
        QString sec = f[3].trimmed();
        if (sec == "--" || sec == "none" || sec == "None") sec = "";
        auto it = seen.find(ssid);
        if (it == seen.end()) {
            seen.insert(ssid, {ssid, sec, sig, inUse});
        } else {
            it->signal = std::max(it->signal, sig);
            it->inUse = it->inUse || inUse;
            if (it->security.isEmpty() && !sec.isEmpty()) it->security = sec;
        }
    }
    QMap<QString, SavedInfo> saved = savedWifiInfo(nm);
    QList<Net> nets = seen.values();
    std::sort(nets.begin(), nets.end(), [](const Net &a, const Net &b) {
        if (a.inUse != b.inUse) return a.inUse;
        if (a.signal != b.signal) return a.signal > b.signal;
        return a.ssid.toLower() < b.ssid.toLower();
    });
    QJsonArray arr;
    for (const Net &n : nets) {
        QJsonObject o;
        o["ssid"] = n.ssid;
        o["signal"] = n.signal;
        o["security"] = n.security;
        o["in_use"] = n.inUse;
        o["saved"] = saved.contains(n.ssid);
        o["has_password"] = saved.contains(n.ssid) && saved.value(n.ssid).has_password;
        arr.append(o);
    }
    QJsonObject o;
    o["ok"] = true; o["networks"] = arr; o["error"] = "";
    emitJson(o);
    return 0;
}

// ---------------------------------------------------------------------------
static int cmdConnect(const QString &ssid, bool hidden) {
    const QString nm = nmcliPath();
    auto emitFailBase = [](const QString &err, bool needPw = false) {
        QJsonObject o;
        o["ok"] = false; o["error"] = err;
        if (needPw) o["need_password"] = true;
        emitJson(o);
        return 1;
    };
    if (nm.isEmpty()) return emitFailBase("NetworkManager (nmcli) is not installed.");
    if (ssid.isEmpty()) return emitFailBase("No network name was selected.");
    QString pw = readLineStdin();
    QStringList steps;
    QString lastOut;
    StepFn step = [&](const QStringList &cmd, int timeout) -> StepResult {
        CmdResult r = runCmd(cmd, timeout);
        steps << "$ " + nmcliDisplayCmd(cmd, pw);
        if (!r.out.trimmed().isEmpty()) { steps << r.out.trimmed(); lastOut = r.out; }
        steps << QStringLiteral("(exit code %1)").arg(r.code);
        return {r.code, r.out};
    };
    auto failWithReport = [&](const QString &message, bool needPassword = false, const QString &resultText = "FAILED") -> int {
        QString reportPath = wifiReportPath();
        writeReport(reportPath, buildWifiReport(nm, ssid, hidden, !pw.isEmpty(), steps, resultText, message).join("\n") + "\n");
        QJsonObject o;
        o["ok"] = false; o["error"] = message; o["report"] = reportPath;
        if (needPassword) o["need_password"] = true;
        emitJson(o);
        return 1;
    };
    auto reloadNmConf = []() {
        if (!rootPrefix().isEmpty()) return;
        QString nm2 = nmcliPath();
        if (!nm2.isEmpty()) {
            CmdResult r = runCmd({nm2, "general", "reload", "conf"}, 10);
            if (r.code == 0) return;
        }
        QString systemctl = whichTool("systemctl", {"/usr/bin/systemctl", "/bin/systemctl"});
        if (!systemctl.isEmpty()) runCmd({systemctl, "reload-or-try-restart", "NetworkManager"}, 20);
    };
    if (rootPrefix().isEmpty()) reloadNmConf();
    const bool randomOn = macRandomEnabled();
    steps << QString("sabyOS Wi-Fi connect: network='%1' hidden=%2 password_given=%3 random_mac=%4")
                 .arg(ssid, hidden ? "True" : "False", !pw.isEmpty() ? "True" : "False", randomOn ? "on" : "off");
    ScanWifi sw = scannedWifi(nm, ssid);
    const bool found = sw.found;
    const QString sig = sw.signal;
    const QString sec = sw.security;
    steps << QString("scan: found=%1 signal=%2 security=%3").arg(found ? "True" : "False", sig, sec.isEmpty() ? "-" : sec);
    QString secLow = sec.toLower();
    bool useOpen = found && secLow.isEmpty();
    bool useSae = !secLow.isEmpty() && secLow.contains("wpa3") && !secLow.contains("wpa2");
    if (useOpen) pw.clear();

    auto connected = [&](const Profile &profIn) -> int {
        Profile prof2;
        if (!pickWifiProfile(nm, ssid, prof2)) prof2 = profIn;
        QString km = useSae ? "sae" : (useOpen ? "none" : QString());
        QJsonObject res = ensureWifiInternet(nm, ssid, hidden, pw, km, prof2, step, [&](const QString &t) { steps << t; });
        if (res.value("ok").toBool()) {
            QJsonObject result;
            result["ok"] = true; result["saved"] = true;
            QString fix = res.value("fix").toString();
            if (fix == "ipv4") {
                result["internet_fixed"] = "ipv4";
                result["note"] = "The Internet did not work at first. sabyOS turned IPv6 off "
                                 "for this network and set DNS to 1.1.1.1 and 8.8.8.8. "
                                 "The Internet now works.";
            } else if (fix == "static") {
                result["internet_fixed"] = "static";
                result["static_ip"] = res.value("ip").toString();
                result["gateway"] = res.value("gateway").toString();
                result["note"] = QString("DHCP did not work and the Internet did not work at first. "
                                         "sabyOS found the router at %1 and set a static IP address %2. "
                                         "The Internet now works.")
                                     .arg(res.value("gateway").toString(), res.value("ip").toString());
            }
            emitJson(result);
            return 0;
        }
        QString msg = res.value("error").toString();
        if (msg.isEmpty()) msg = "The Wi-Fi connected, but the Internet test failed.";
        msg += "\n\nsabyOS tried IPv4 only with the DNS servers 1.1.1.1 and 8.8.8.8, "
               "and a static IP address without DHCP, but the Internet test still failed. "
               "The details are in ~/sabyos-wifi-report.txt.";
        return failWithReport(msg, false, "NO INTERNET");
    };

    Profile prof;
    bool haveProf = pickWifiProfile(nm, ssid, prof);
    bool savedOk = haveProf && profileStoresPassword(nm, prof);
    if (pw.isEmpty() && !savedOk && !useOpen)
        return failWithReport(QString("The Wi-Fi password for \"%1\" is not saved yet. Type it once, "
                                      "then sabyOS saves it for the next time.").arg(ssid), true);

    QString oldKm = haveProf ? profileKeyMgmt(nm, prof) : QString();
    StepResult sr;
    if (haveProf) {
        QString km;
        if (useOpen) km = "none";
        else if (useSae || oldKm == "sae") km = "sae";
        else km = "wpa-psk";
        sr = step(wifiModifyBase(nm, prof.uuid, hidden, pw, km), 15);
        if (sr.code == 0) sr = step({nm, "--wait", "60", "connection", "up", "uuid", prof.uuid}, 66);
    } else {
        QStringList cmd = {nm, "--wait", "60", "device", "wifi", "connect", ssid};
        if (!pw.isEmpty()) cmd << "password" << pw;
        if (hidden) cmd << "hidden" << "yes";
        sr = step(cmd, 66);
    }
    auto finalize = [&]() {
        Profile p;
        if (!pickWifiProfile(nm, ssid, p)) return;
        QString km = profileKeyMgmt(nm, p);
        QString wantKm;
        if (useSae || km == "sae") wantKm = "sae";
        else if (!pw.isEmpty() || km == "wpa-psk" || km == "sae") wantKm = "wpa-psk";
        step(wifiModifyBase(nm, p.uuid, hidden, pw, wantKm), 15);
    };
    if (sr.code == 0) {
        finalize();
        return connected(prof);
    }

    Profile prof2;
    if (!pickWifiProfile(nm, ssid, prof2)) prof2 = prof;
    bool haveProf2 = !prof2.uuid.isEmpty();
    bool dhcp = isDhcpError(lastOut) || isDhcpError(sr.out);
    if (haveProf2 && (dhcp || randomOn || useSae)) {
        QString km = useSae ? "sae" : (useOpen ? "none" : QString());
        QStringList mod = wifiModifyBase(nm, prof2.uuid, hidden, pw, km);
        if (randomOn) mod << "802-11-wireless.cloned-mac-address" << "permanent";
        if (dhcp) mod << "ipv4.dhcp-client-id" << "none";
        StepResult m = step(mod, 15);
        if (m.code == 0) {
            StepResult u = step({nm, "--wait", "35", "connection", "up", "uuid", prof2.uuid}, 40);
            if (u.code == 0) {
                finalize();
                return connected(prof2);
            }
        }
    }

    QJsonObject fallback;
    fallback["ok"] = false;
    if (dhcp) {
        Profile p;
        if (!pickWifiProfile(nm, ssid, p)) p = prof2;
        if (!p.uuid.isEmpty()) {
            QString km = useSae ? "sae" : (useOpen ? "none" : QString());
            fallback = tryStaticFallback(nm, ssid, hidden, pw, km, p, step, [&](const QString &t) { steps << t; });
            if (fallback.value("ok").toBool()) {
                QJsonObject o;
                o["ok"] = true; o["saved"] = true;
                o["static_ip"] = fallback.value("ip").toString();
                o["gateway"] = fallback.value("gateway").toString();
                o["internet_fixed"] = "static";
                o["note"] = QString("DHCP timed out. sabyOS found the router at %1 and set a "
                                    "static IP address %2. The Internet now works.")
                                .arg(fallback.value("gateway").toString(), fallback.value("ip").toString());
                emitJson(o);
                return 0;
            }
        }
    }

    QString message = friendlyConnectError(lastOut, ssid, !pw.isEmpty());
    QStringList extra;
    if (randomOn)
        extra << "The private MAC address option is on. If your router allows only known "
                 "devices, turn off \"Use a private MAC address for Wi-Fi\" in sabyOS "
                 "Settings > Network & Wi-Fi and try again.";
    if (!found)
        extra << "The network was not in the Wi-Fi scan list. Move closer to the "
                 "router and try again.";
    if (dhcp) {
        RtwPower power = rtw88PowerState();
        if (power.module && !power.fixed)
            extra << "This computer has a Realtek rtw88 Wi-Fi card. sabyOS added the rtw88 "
                     "power fix (/etc/modprobe.d/sabyos-rtw88.conf). Restart the computer "
                     "once after the update, then try again.";
        if (!fallback.value("ok").toBool()) {
            QString detail = fallback.value("error").toString();
            if (detail.isEmpty()) detail = "it did not work.";
            extra << "sabyOS also tried a static IP address without DHCP. Result: " + detail +
                         " Make sure the router is on and that it allows this computer. If you "
                         "know the router IP address (for example from your phone's Wi-Fi "
                         "details), run: sudo sabyos-network-setup static-ip \"" + ssid + "\" ROUTER_IP";
        }
    }
    if (!extra.isEmpty()) message += "\n\n" + extra.join("\n");
    return failWithReport(message);
}

static bool validIpv4(const QString &s) {
    struct in_addr a;
    return ::inet_pton(AF_INET, s.toLatin1().constData(), &a) == 1;
}

static int cmdStaticIp(const QString &ssid, const QString &gatewayArg) {
    const QString nm = nmcliPath();
    auto emitFailBase = [](const QString &err) {
        QJsonObject o; o["ok"] = false; o["error"] = err; emitJson(o); return 1;
    };
    if (nm.isEmpty()) return emitFailBase("NetworkManager (nmcli) is not installed.");
    if (ssid.isEmpty()) return emitFailBase("No network name was selected.");
    QString gateway = gatewayArg.trimmed();
    QStringList gateways;
    if (!gateway.isEmpty()) {
        if (!validIpv4(gateway))
            return emitFailBase("The router address is not a correct IPv4 address (for example 192.168.1.1).");
        gateways << gateway;
    } else {
        gateways = FALLBACK_GATEWAYS;
    }
    QString pw = readLineStdin();
    QStringList steps;
    steps << QString("sabyOS static IP: network='%1' gateway=%2 password_given=%3")
                 .arg(ssid, gateway.isEmpty() ? "auto" : gateway, !pw.isEmpty() ? "True" : "False");
    StepFn step = [&](const QStringList &cmd, int timeout) -> StepResult {
        CmdResult r = runCmd(cmd, timeout);
        steps << "$ " + nmcliDisplayCmd(cmd, pw);
        if (!r.out.trimmed().isEmpty()) steps << r.out.trimmed();
        steps << QStringLiteral("(exit code %1)").arg(r.code);
        return {r.code, r.out};
    };
    auto fail = [&](const QString &message, bool needPassword = false) -> int {
        QString reportPath = wifiReportPath();
        writeReport(reportPath, buildWifiReport(nm, ssid, false, !pw.isEmpty(), steps, "FAILED", message).join("\n") + "\n");
        QJsonObject o;
        o["ok"] = false; o["error"] = message; o["report"] = reportPath;
        if (needPassword) o["need_password"] = true;
        emitJson(o);
        return 1;
    };
    if (rootPrefix().isEmpty()) {
        QString nm2 = nmcliPath();
        if (!nm2.isEmpty()) {
            CmdResult r = runCmd({nm2, "general", "reload", "conf"}, 10);
            if (r.code != 0) {
                QString systemctl = whichTool("systemctl", {"/usr/bin/systemctl", "/bin/systemctl"});
                if (!systemctl.isEmpty()) runCmd({systemctl, "reload-or-try-restart", "NetworkManager"}, 20);
            }
        }
    }
    Profile prof;
    if (!pickWifiProfile(nm, ssid, prof) || (pw.isEmpty() && !profileStoresPassword(nm, prof)))
        return fail(QString("The Wi-Fi password for \"%1\" is not saved yet. Connect once with the "
                            "password, then try the static IP.").arg(ssid), true);
    QString km = profileKeyMgmt(nm, prof);
    if (km.isEmpty()) km = pw.isEmpty() ? QString() : QString("wpa-psk");
    if (!pw.isEmpty() && km == "none") km = "wpa-psk";
    QJsonObject result = tryStaticFallback(nm, ssid, false, pw, km, prof, step,
                                            [&](const QString &t) { steps << t; }, gateways);
    if (result.value("ok").toBool()) {
        QJsonObject o;
        o["ok"] = true;
        o["static_ip"] = result.value("ip").toString();
        o["gateway"] = result.value("gateway").toString();
        o["dns"] = result.value("dns").toString();
        o["internet"] = true;
        o["note"] = QString("Static IP %1 works. Router: %2. The Internet works.")
                        .arg(result.value("ip").toString(), result.value("gateway").toString());
        emitJson(o);
        return 0;
    }
    QString err = result.value("error").toString();
    if (err.isEmpty()) err = "The static IP test failed.";
    return fail(err);
}

static int cmdFixInternet(const QString &ssidArg) {
    const QString nm = nmcliPath();
    auto emitFailBase = [](const QString &err) {
        QJsonObject o; o["ok"] = false; o["error"] = err; emitJson(o); return 1;
    };
    if (nm.isEmpty()) return emitFailBase("NetworkManager (nmcli) is not installed.");
    QString pw = readLineStdin();
    QString ssid = ssidArg;
    if (ssid.isEmpty()) ssid = activeSsid(nm);
    if (ssid.isEmpty()) return emitFailBase("No Wi-Fi network is connected. Connect to Wi-Fi first.");
    QStringList steps;
    steps << QString("sabyOS Internet fix: network='%1' password_given=%2").arg(ssid, !pw.isEmpty() ? "True" : "False");
    StepFn step = [&](const QStringList &cmd, int timeout) -> StepResult {
        CmdResult r = runCmd(cmd, timeout);
        steps << "$ " + nmcliDisplayCmd(cmd, pw);
        if (!r.out.trimmed().isEmpty()) steps << r.out.trimmed();
        steps << QStringLiteral("(exit code %1)").arg(r.code);
        return {r.code, r.out};
    };
    auto fail = [&](const QString &message, bool needPassword = false) -> int {
        QString reportPath = wifiReportPath();
        writeReport(reportPath, buildWifiReport(nm, ssid, false, !pw.isEmpty(), steps, "NO INTERNET", message).join("\n") + "\n");
        QJsonObject o;
        o["ok"] = false; o["error"] = message; o["report"] = reportPath;
        if (needPassword) o["need_password"] = true;
        emitJson(o);
        return 1;
    };
    if (rootPrefix().isEmpty()) {
        QString nm2 = nmcliPath();
        if (!nm2.isEmpty()) {
            CmdResult r = runCmd({nm2, "general", "reload", "conf"}, 10);
            if (r.code != 0) {
                QString systemctl = whichTool("systemctl", {"/usr/bin/systemctl", "/bin/systemctl"});
                if (!systemctl.isEmpty()) runCmd({systemctl, "reload-or-try-restart", "NetworkManager"}, 20);
            }
        }
    }
    Profile prof;
    if (!pickWifiProfile(nm, ssid, prof) || (pw.isEmpty() && !profileStoresPassword(nm, prof)))
        return fail(QString("The Wi-Fi password for \"%1\" is not saved yet. Connect once with the "
                            "password, then try again.").arg(ssid), true);
    QString km = profileKeyMgmt(nm, prof);
    if (km.isEmpty()) km = pw.isEmpty() ? QString() : QString("wpa-psk");
    if (!pw.isEmpty() && km == "none") km = "wpa-psk";
    QJsonObject res = ensureWifiInternet(nm, ssid, false, pw, km, prof, step, [&](const QString &t) { steps << t; });
    if (res.value("ok").toBool()) {
        QString fix = res.value("fix").toString();
        QString note = "The Internet works.";
        if (fix == "ipv4")
            note = "sabyOS turned IPv6 off for this network and set DNS to 1.1.1.1 and 8.8.8.8. The Internet now works.";
        else if (fix == "static")
            note = QString("sabyOS set a static IP address %1 (router %2). The Internet now works.")
                       .arg(res.value("ip").toString(), res.value("gateway").toString());
        QJsonObject o;
        o["ok"] = true; o["fix"] = fix.isEmpty() ? "none" : fix; o["note"] = note;
        if (fix == "static") {
            o["static_ip"] = res.value("ip").toString();
            o["gateway"] = res.value("gateway").toString();
            o["dns"] = res.value("dns").toString();
        }
        emitJson(o);
        return 0;
    }
    QString msg = res.value("error").toString();
    if (msg.isEmpty()) msg = "The Internet test failed.";
    msg += "\n\nsabyOS tried IPv4 only with the DNS servers 1.1.1.1 and 8.8.8.8, "
           "then a static IP address without DHCP, but the Internet test still failed.";
    return fail(msg);
}

static int cmdDisconnect() {
    const QString nm = nmcliPath();
    if (nm.isEmpty()) {
        QJsonObject o; o["ok"] = false; o["error"] = "NetworkManager (nmcli) is not installed."; emitJson(o); return 1;
    }
    QString wifiDev;
    for (const DeviceRow &row : deviceRows(nm))
        if ((row.typeText == "wifi" || row.typeText == "802-11-wireless") && row.state == "connected") {
            wifiDev = row.device; break;
        }
    if (wifiDev.isEmpty()) { QJsonObject o; o["ok"] = true; emitJson(o); return 0; }
    CmdResult r = runCmd({nm, "device", "disconnect", wifiDev}, 15);
    if (r.code == 0) { QJsonObject o; o["ok"] = true; emitJson(o); return 0; }
    QJsonObject o;
    o["ok"] = false;
    o["error"] = cleanError(r.out).isEmpty() ? "Could not disconnect Wi-Fi." : cleanError(r.out);
    emitJson(o);
    return 1;
}

static int cmdWifi(const QString &mode) {
    if (mode != "on" && mode != "off") {
        QJsonObject o; o["ok"] = false; o["error"] = "Use: sabyos-network-setup wifi on|off"; emitJson(o); return 1;
    }
    const QString nm = nmcliPath();
    if (nm.isEmpty()) {
        QJsonObject o; o["ok"] = false; o["error"] = "NetworkManager (nmcli) is not installed."; emitJson(o); return 1;
    }
    if (mode == "on") {
        QString rfkill = whichTool("rfkill", {"/usr/sbin/rfkill", "/sbin/rfkill"});
        if (!rfkill.isEmpty()) runCmd({rfkill, "unblock", "wifi"}, 5);
    }
    CmdResult r = runCmd({nm, "radio", "wifi", mode}, 10);
    if (r.code == 0) {
        if (mode == "on") std::this_thread::sleep_for(std::chrono::seconds(1));
        QJsonObject o; o["ok"] = true; emitJson(o); return 0;
    }
    QJsonObject o;
    o["ok"] = false;
    QString err = cleanError(r.out);
    o["error"] = err.isEmpty() ? ("Could not turn Wi-Fi " + mode + ".") : err;
    emitJson(o);
    return 1;
}

static int cmdInstallSupport() {
    QStringList missing = supportMissing();
    if (missing.isEmpty()) { std::printf("Wi-Fi support is already installed.\n"); return 0; }
    if (::geteuid() != 0) { std::printf("Root rights are needed to install Wi-Fi support.\n"); return 1; }
    std::printf("Missing Wi-Fi support: %s\n", missing.join(", ").toLocal8Bit().constData());
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("DEBIAN_FRONTEND", "noninteractive");
    QString localDir = rootPath("/usr/share/sabyos/packages/wifi");
    QStringList localDebs;
    glob_t g;
    std::memset(&g, 0, sizeof(g));
    if (::glob((localDir + "/*.deb").toLocal8Bit().constData(), 0, nullptr, &g) == 0) {
        for (size_t i = 0; i < g.gl_pathc; ++i) localDebs << QString::fromLocal8Bit(g.gl_pathv[i]);
        ::globfree(&g);
    }
    std::sort(localDebs.begin(), localDebs.end());
    QString dpkg = whichTool("dpkg", {"/usr/bin/dpkg"});
    if (!localDebs.isEmpty() && !dpkg.isEmpty()) {
        std::printf("Installing local Wi-Fi packages (%d files)...\n", (int)localDebs.size());
        CmdResult r = runCmd(QStringList{dpkg, "-i"} + localDebs, 240, QByteArray(), &env);
        std::fwrite(r.out.toUtf8().constData(), 1, (size_t)r.out.toUtf8().size(), stdout);
        std::fflush(stdout);
    }
    missing = supportMissing();
    QString apt = whichTool("apt-get", {"/usr/bin/apt-get"});
    if (!missing.isEmpty() && !apt.isEmpty()) {
        std::printf("Downloading Wi-Fi runtime and firmware from the Debian archive...\n");
        std::fflush(stdout);
        runCmd({apt, "update", "-o", "Acquire::http::Timeout=20", "-o", "Acquire::https::Timeout=20",
                "-o", "Acquire::Retries=1"}, 90, QByteArray(), &env);
        QStringList runtime = {"wpasupplicant", "iw", "rfkill", "libnl-3-200", "libnl-genl-3-200", "libnl-route-3-200"};
        QStringList firmware = {"firmware-atheros", "firmware-iwlwifi", "firmware-realtek",
                                "firmware-brcm80211", "firmware-misc-nonfree"};
        QStringList base = {apt, "-y", "--no-install-recommends", "-o", "APT::Sandbox::User=root"};
        CmdResult r = runCmd(base + QStringList{"install"} + runtime, 240, QByteArray(), &env);
        std::printf("%s", r.out.toUtf8().constData());
        r = runCmd(base + QStringList{"--reinstall", "install"} + firmware, 300, QByteArray(), &env);
        std::printf("%s", r.out.toUtf8().constData());
        std::fflush(stdout);
    }
    missing = supportMissing();
    if (!missing.isEmpty()) {
        std::printf("Still missing: %s\n", missing.join(", ").toLocal8Bit().constData());
        std::printf("Connect the computer to the Internet with an Ethernet cable and try again.\n");
        return 1;
    }
    if (rootPrefix().isEmpty() && dirExists("/run/systemd/system")) {
        QString systemctl = whichTool("systemctl", {"/usr/bin/systemctl", "/bin/systemctl"});
        if (!systemctl.isEmpty()) {
            runCmd({systemctl, "restart", "NetworkManager"}, 30);
            std::this_thread::sleep_for(std::chrono::milliseconds(1500));
        }
    }
    QString rfkill = whichTool("rfkill", {"/usr/sbin/rfkill", "/sbin/rfkill"});
    if (!rfkill.isEmpty()) runCmd({rfkill, "unblock", "all"}, 5);
    QString nm = nmcliPath();
    if (!nm.isEmpty()) runCmd({nm, "radio", "wifi", "on"}, 10);
    std::printf("Wi-Fi support is installed.\n");
    return 0;
}

// ---------------------------------------------------------------------------
static QJsonObject wifiJson(const WifiQr &w) {
    QJsonObject o;
    o["ok"] = w.ok;
    o["error"] = QString::fromStdString(w.error);
    o["ssid"] = QString::fromStdString(w.ssid);
    o["password"] = QString::fromStdString(w.password);
    o["security"] = QString::fromStdString(w.security);
    o["open"] = w.open;
    o["hidden"] = w.hidden;
    if (w.ok) o["type"] = QString::fromStdString(w.type);
    return o;
}

static int cmdQr(const QString &text) {
    WifiQr w = parseWifiQr(text.toStdString());
    emitJson(wifiJson(w));
    return w.ok ? 0 : 1;
}

static int cmdQrImage(const QString &path) {
    auto fail = [](const QString &err) {
        QJsonObject o; o["ok"] = false; o["found"] = false; o["error"] = err; emitJson(o); return 1;
    };
    if (path.isEmpty()) return fail("No picture file was given.");
    ScanResult r = scanPicture(path.toStdString());
    QJsonObject o;
    o["ok"] = r.ok;
    o["found"] = r.found;
    o["text"] = QString::fromStdString(r.text);
    QJsonArray texts;
    for (const std::string &t : r.texts) texts.append(QString::fromStdString(t));
    o["texts"] = texts;
    o["wifi"] = wifiJson(r.wifi);
    o["error"] = QString::fromStdString(r.error);
    emitJson(o);
    return (r.ok && r.found) ? 0 : 1;
}

static QJsonObject scanJson(const ScanResult &r) {
    QJsonObject o;
    o["ok"] = r.ok;
    o["found"] = r.found;
    o["device"] = QString::fromStdString(r.device);
    o["image"] = QString::fromStdString(r.image);
    o["text"] = QString::fromStdString(r.text);
    QJsonArray texts;
    for (const std::string &t : r.texts) texts.append(QString::fromStdString(t));
    o["texts"] = texts;
    o["wifi"] = wifiJson(r.wifi);
    o["error"] = QString::fromStdString(r.error);
    return o;
}

static int cmdQrFrame(const QString &device) {
    ScanResult r = scanCameraFrame(device.toStdString());
    emitJson(scanJson(r));
    return r.ok ? 0 : 1;
}

static int cmdQrSupport() {
    std::string zerr;
    bool zbarOk = zbarAvailable(zerr);
    std::string ffmpeg = findFfmpeg();
    QJsonArray cams;
    for (const Cam &c : cameraList()) {
        QJsonObject o;
        o["device"] = QString::fromStdString(c.device);
        o["name"] = QString::fromStdString(c.name);
        cams.append(o);
    }
    QJsonObject o;
    o["ok"] = zbarOk && !ffmpeg.empty();
    o["zbar"] = zbarOk;
    o["zbar_error"] = QString::fromStdString(zerr);
    o["ffmpeg"] = QString::fromStdString(ffmpeg);
    o["cameras"] = cams;
    emitJson(o);
    return 0;
}

static int cmdInstallQrSupport() {
    std::string zerr;
    if (zbarAvailable(zerr)) {
        std::printf("QR code scanning support is already installed.\n");
        return 0;
    }
    if (::geteuid() != 0) {
        std::printf("Root rights are needed to install QR code scanning support.\n");
        return 1;
    }
    QString apt = whichTool("apt-get", {"/usr/bin/apt-get"});
    if (apt.isEmpty()) {
        std::printf("apt-get is not installed. Install the libzbar0 package.\n");
        return 1;
    }
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("DEBIAN_FRONTEND", "noninteractive");
    QStringList base = {apt, "-y", "--no-install-recommends", "-o", "APT::Sandbox::User=root"};
    std::printf("Installing the QR code reader (libzbar0)...\n");
    std::fflush(stdout);
    auto install = [&]() {
        CmdResult r = runCmd(base + QStringList{"install", "libzbar0"}, 240, QByteArray(), &env);
        std::printf("%s", r.out.toUtf8().constData());
        std::fflush(stdout);
        return r.code;
    };
    int code = install();
    if (code != 0) {
        std::printf("Updating the package list...\n");
        std::fflush(stdout);
        runCmd({apt, "update", "-o", "Acquire::http::Timeout=20", "-o", "Acquire::https::Timeout=20",
                "-o", "Acquire::Retries=1"}, 120, QByteArray(), &env);
        code = install();
    }
    zerr.clear();
    if (!zbarAvailable(zerr)) {
        std::printf("QR code scanning support was not installed: %s\n", zerr.empty() ? "unknown error" : zerr.c_str());
        std::printf("Connect the computer to the Internet and try again.\n");
        return 1;
    }
    std::printf("QR code scanning support is installed.\n");
    return 0;
}

// ---------------------------------------------------------------------------
static QString macConfDir() {
    QString env = qEnvironmentVariable("SABYOS_NM_CONFD");
    return !env.isEmpty() ? env : rootPath("/etc/NetworkManager/conf.d");
}
static QString macConfPath() { return macConfDir() + "/90-sabyos-random-mac.conf"; }
static QString macConnDir() {
    QString env = qEnvironmentVariable("SABYOS_NM_CONNECTIONS");
    return !env.isEmpty() ? env : rootPath("/etc/NetworkManager/system-connections");
}
static QString macConfText() {
    return QString(
        "# sabyOS: use a private MAC address for each Wi-Fi network.\n"
        "# The same private address is used each time this computer joins a\n"
        "# Wi-Fi network, so a router (for example the Xfinity gateway) shows\n"
        "# the computer as one device, not as a new device after every\n"
        "# connection (Hotfix 38).\n"
        "# Change this in sabyOS Settings > Network & Wi-Fi or with:\n"
        "#   sudo sabyos-network-setup random-mac on|off\n"
        "[device]\n"
        "wifi.scan-rand-mac-address=yes\n\n"
        "[connection]\n"
        "wifi.cloned-mac-address=stable\n");
}

static QString macRandomMode() {
    QFile f(macConfPath());
    if (!f.open(QIODevice::ReadOnly)) return "off";
    for (const QString &raw : splitLines(QString::fromUtf8(f.readAll()))) {
        QString s = raw.trimmed();
        if (s.isEmpty() || s.startsWith('#') || s.startsWith(';')) continue;
        if (s == "wifi.cloned-mac-address=stable") return "stable";
        if (s == "wifi.cloned-mac-address=random") return "random";
    }
    return "off";
}
static bool macRandomEnabled() { return macRandomMode() != "off"; }

static void reloadNmConf() {
    if (!rootPrefix().isEmpty()) return;
    QString nm = nmcliPath();
    if (!nm.isEmpty()) {
        CmdResult r = runCmd({nm, "general", "reload", "conf"}, 10);
        if (r.code == 0) return;
    }
    QString systemctl = whichTool("systemctl", {"/usr/bin/systemctl", "/bin/systemctl"});
    if (!systemctl.isEmpty()) runCmd({systemctl, "reload-or-try-restart", "NetworkManager"}, 20);
}

static int migrateStableMac() {
    int changed = 0;
    QString conf = macConfPath();
    if (fileExists(conf)) {
        QFile f(conf);
        if (f.open(QIODevice::ReadOnly)) {
            QStringList out;
            bool fileChanged = false;
            for (const QString &raw : splitLines(QString::fromUtf8(f.readAll()))) {
                QString s = raw.trimmed(), line = raw;
                if (s == "wifi.cloned-mac-address=random" || s == "wifi.cloned-mac-address = random") {
                    line = "wifi.cloned-mac-address=stable";
                    fileChanged = true;
                }
                out << line;
            }
            f.close();
            if (fileChanged) {
                struct stat st;
                if (::stat(conf.toLocal8Bit().constData(), &st) == 0) {
                    QString tmp = conf + ".sabyos-tmp";
                    QFile tf(tmp);
                    if (tf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                        tf.write((out.join("\n") + "\n").toUtf8());
                        tf.close();
                        ::chown(tmp.toLocal8Bit().constData(), st.st_uid, st.st_gid);
                        ::chmod(tmp.toLocal8Bit().constData(), st.st_mode & 07777);
                        if (::rename(tmp.toLocal8Bit().constData(), conf.toLocal8Bit().constData()) == 0) ++changed;
                    }
                }
            }
        }
    }
    QDir connDir(macConnDir());
    for (const QString &name : connDir.entryList(QDir::Files)) {
        if (!name.endsWith(".nmconnection")) continue;
        QString path = connDir.filePath(name);
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) continue;
        QString text = QString::fromUtf8(f.readAll());
        if (!text.contains("cloned-mac-address=random")) continue;
        QStringList out;
        bool fileChanged = false;
        for (const QString &raw : splitLines(text)) {
            QString s = raw.trimmed(), line = raw;
            if (s == "cloned-mac-address=random" || s == "wifi.cloned-mac-address=random") {
                line = s.section('=', 0, 0) + "=stable";
                fileChanged = true;
            }
            out << line;
        }
        f.close();
        if (!fileChanged) continue;
        struct stat st;
        if (::stat(path.toLocal8Bit().constData(), &st) != 0) continue;
        QString tmp = path + ".sabyos-tmp";
        QFile tf(tmp);
        if (!tf.open(QIODevice::WriteOnly | QIODevice::Truncate)) continue;
        tf.write((out.join("\n") + "\n").toUtf8());
        tf.close();
        ::chown(tmp.toLocal8Bit().constData(), st.st_uid, st.st_gid);
        ::chmod(tmp.toLocal8Bit().constData(), st.st_mode & 07777);
        if (::rename(tmp.toLocal8Bit().constData(), path.toLocal8Bit().constData()) == 0) ++changed;
    }
    if (changed) {
        reloadNmConf();
        if (rootPrefix().isEmpty()) {
            QString nm = nmcliPath();
            if (!nm.isEmpty()) runCmd({nm, "connection", "reload"}, 10);
        }
    }
    return changed;
}

static int cmdRandomMac(const QString &modeArg) {
    QString mode = modeArg.trimmed().toLower();
    if (mode.isEmpty()) mode = "status";
    auto emitObj = [](const QJsonObject &o) { emitJson(o); };
    if (mode == "status") {
        QJsonObject o;
        o["ok"] = true; o["enabled"] = macRandomEnabled(); o["mode"] = macRandomMode();
        emitObj(o);
        return 0;
    }
    if (mode != "on" && mode != "off" && mode != "migrate") {
        QJsonObject o; o["ok"] = false; o["error"] = "Use: sabyos-network-setup random-mac status|on|off";
        emitObj(o);
        return 1;
    }
    if (::geteuid() != 0 && rootPrefix().isEmpty()) {
        QJsonObject o; o["ok"] = false; o["error"] = "Root rights are needed to change the MAC address setting.";
        emitObj(o);
        return 1;
    }
    if (mode == "migrate") {
        int changed = migrateStableMac();
        QJsonObject o;
        o["ok"] = true; o["enabled"] = macRandomEnabled(); o["mode"] = macRandomMode(); o["changed"] = changed;
        emitObj(o);
        return 0;
    }
    QDir().mkpath(macConfDir());
    QString conf = macConfPath();
    if (mode == "on") {
        QString tmp = conf + ".sabyos-tmp";
        QFile f(tmp);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            QJsonObject o; o["ok"] = false; o["error"] = "Could not change the NetworkManager setting: " + f.errorString();
            emitObj(o); return 1;
        }
        f.write(macConfText().toUtf8());
        f.close();
        ::chmod(tmp.toLocal8Bit().constData(), 0644);
        ::rename(tmp.toLocal8Bit().constData(), conf.toLocal8Bit().constData());
    } else {
        ::unlink(conf.toLocal8Bit().constData());
    }
    reloadNmConf();
    QString note = mode == "on"
        ? "Wi-Fi now uses a private MAC address that stays the same each time this "
          "computer joins a Wi-Fi network (stable). Disconnect and reconnect Wi-Fi to use it."
        : "Wi-Fi now uses the real MAC address again. Reconnect Wi-Fi to use it.";
    QJsonObject o;
    o["ok"] = true; o["enabled"] = mode == "on"; o["mode"] = macRandomMode(); o["note"] = note;
    emitObj(o);
    return 0;
}

static int cmdWifiReport() {
    const QString nm = nmcliPath();
    const QString path = wifiReportPath();
    QStringList steps = {"Report made by hand: sabyos-network-setup wifi-report"};
    QString text = buildWifiReport(nm, "", false, false, steps, "REPORT", "").join("\n") + "\n";
    if (!writeReport(path, text)) {
        QJsonObject o; o["ok"] = false; o["error"] = "Could not write the Wi-Fi report file."; emitJson(o); return 1;
    }
    QJsonObject o; o["ok"] = true; o["report"] = path; emitJson(o);
    return 0;
}

static QString usageText() {
    return QStringLiteral(
        "sabyOS network helper for sabyOS Settings and the terminal.\n\n"
        "Usage:\n"
        "  sabyos-network-setup status            JSON network and Wi-Fi status\n"
        "  sabyos-network-setup scan              JSON list of Wi-Fi networks\n"
        "  sabyos-network-setup connect SSID      connect to Wi-Fi (password on stdin)\n"
        "  sabyos-network-setup connect SSID hidden   connect to a hidden Wi-Fi network\n"
        "  sabyos-network-setup static-ip SSID [GATEWAY]  try a static IP (no DHCP)\n"
        "  sabyos-network-setup fix-internet [SSID]  fix a connected Wi-Fi with no Internet\n"
        "  sabyos-network-setup wifi-report       save a Wi-Fi problem report file\n"
        "  sabyos-network-setup disconnect        disconnect the active Wi-Fi\n"
        "  sabyos-network-setup wifi on|off       turn the Wi-Fi radio on or off\n"
        "  sabyos-network-setup install-support   install missing Wi-Fi runtime/firmware\n"
        "  sabyos-network-setup qr TEXT           read a Wi-Fi QR code text (JSON)\n"
        "  sabyos-network-setup qr-image FILE     read a Wi-Fi QR code from a picture (JSON)\n"
        "  sabyos-network-setup qr-frame [DEV]    scan one camera frame for a QR code (JSON)\n"
        "  sabyos-network-setup qr-support        JSON: QR reader, ffmpeg and cameras\n"
        "  sabyos-network-setup install-qr-support   install libzbar0 (root)\n"
        "  sabyos-network-setup random-mac status|on|off   private stable MAC address for Wi-Fi\n"
        "  sabyos-network-setup random-mac migrate         change the old random MAC to stable (root)\n\n"
        "The helper uses NetworkManager (nmcli). QR codes need libzbar0 and ffmpeg.");
}

int main(int argc, char **argv) {
    QStringList args;
    for (int i = 1; i < argc; ++i) args << QString::fromLocal8Bit(argv[i]);
    if (args.isEmpty()) {
        std::printf("%s\n", usageText().toLocal8Bit().constData());
        return 2;
    }
    const QString cmd = args[0];
    if (cmd == "status") return cmdStatus();
    if (cmd == "connect") return cmdConnect(args.value(1), args.value(2) == "hidden");
    if (cmd == "static-ip") return cmdStaticIp(args.value(1), args.value(2));
    if (cmd == "fix-internet") return cmdFixInternet(args.value(1));
    if (cmd == "disconnect") return cmdDisconnect();
    if (cmd == "wifi") return cmdWifi(args.value(1));
    if (cmd == "install-support") return cmdInstallSupport();
    if (cmd == "qr") return cmdQr(args.value(1));
    if (cmd == "qr-image") return cmdQrImage(args.value(1));
    if (cmd == "qr-frame") return cmdQrFrame(args.value(1));
    if (cmd == "qr-support") return cmdQrSupport();
    if (cmd == "install-qr-support") return cmdInstallQrSupport();
    if (cmd == "random-mac") return cmdRandomMac(args.value(1, "status"));
    if (cmd == "wifi-report") return cmdWifiReport();
    if (cmd == "scan") return cmdScan();
    std::printf("%s\n", usageText().toLocal8Bit().constData());
    return 2;
}

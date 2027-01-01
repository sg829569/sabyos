// sabyOS automatic update checks - C++ / Qt5 Core (no Python)
//
//   sabyos-update-autocheck status
//   sabyos-update-autocheck set login=on|off boot=on|off startup=on|off
//   sabyos-update-autocheck run boot|login|daily
#include <QtCore>
#include <algorithm>
#include <sys/stat.h>
#include <unistd.h>

static QString envStr(const char *n) {
    return QString::fromLocal8Bit(qgetenv(n));
}

static QString updateBin() {
    QString b = envStr("SABYOS_UPDATE_BIN");
    return b.isEmpty() ? QStringLiteral("/usr/local/bin/sabyos-update") : b;
}
static QString notifyBin() {
    QString b = envStr("SABYOS_UPDATE_NOTIFY_BIN");
    return b.isEmpty() ? QStringLiteral("/usr/local/bin/sabyos-update-notify") : b;
}
static const QString CONF_REL = QStringLiteral("/etc/sabyos/update.conf");
static const QString STATE_REL = QStringLiteral("/var/lib/sabyos-updates");
static const QString AVAILABLE_REL = STATE_REL + "/available.json";
static const QString INSTALLED_REL = QStringLiteral("/etc/sabyos/installed");

struct Settings {
    bool login = true;
    bool boot = true;
    bool startup = false;
};

static QString rootDir() {
    QString r = envStr("SABYOS_ROOT").trimmed();
    while (r.endsWith('/')) r.chop(1);
    return r;
}

static QString rootPath(const QString &relIn) {
    QString rel = relIn;
    while (rel.startsWith('/')) rel.remove(0, 1);
    const QString r = rootDir();
    return r.isEmpty() ? "/" + rel : r + "/" + rel;
}

static QString confPath() { return rootPath(CONF_REL); }
static QString stateDir() { return rootPath(STATE_REL); }
static QString availablePath() { return rootPath(AVAILABLE_REL); }

static bool installed() {
    if (envStr("SABYOS_AUTOCHECK_ALLOW_LIVE") == "1") return true;
    return QFile::exists(rootPath(INSTALLED_REL));
}

static QByteArray readBytes(const QString &path, bool *ok = nullptr) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (ok) *ok = false;
        return QByteArray();
    }
    if (ok) *ok = true;
    return f.readAll();
}

static QString readRawConf() {
    QByteArray b = readBytes(confPath());
    if (b.isEmpty() && !QFile::exists(confPath()))
        return QStringLiteral("# sabyOS Update settings.\n");
    return QString::fromUtf8(b);
}

static QString unquote(const QString &v) {
    QString s = v.trimmed();
    while (s.size() >= 2 && ((s.startsWith('"') && s.endsWith('"')) ||
                             (s.startsWith('\'') && s.endsWith('\''))))
        s = s.mid(1, s.size() - 2).trimmed();
    return s;
}

static bool flagOn(const QString &v, bool defVal) {
    const QString t = v.trimmed().toLower();
    if (t.isEmpty()) return defVal;
    return !(t == "0" || t == "off" || t == "false" || t == "no");
}

static Settings readSettings() {
    QHash<QString, QString> values;
    for (const QString &lineRaw : readRawConf().split('\n')) {
        QString line = lineRaw;
        if (line.endsWith('\r')) line.chop(1);
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith('#') || !line.contains('=')) continue;
        const int idx = line.indexOf('=');
        values.insert(line.left(idx).trimmed(), unquote(line.mid(idx + 1)));
    }
    Settings s;
    s.login = flagOn(values.value("SABYOS_CHECK_ON_LOGIN", "1"), true);
    s.boot = flagOn(values.value("SABYOS_CHECK_ON_BOOT", "1"), true);
    {
        const QString t = values.value("SABYOS_AUTO_INSTALL_ON_STARTUP", "0").trimmed().toLower();
        s.startup = !(t.isEmpty() || t == "0" || t == "off" || t == "false" || t == "no");
    }
    return s;
}

static bool writeSettings(const QMap<QString, QString> &wanted) {
    QString text = readRawConf();
    text.replace("\r\n", "\n");
    QStringList lines = text.split('\n');
    if (!lines.isEmpty() && lines.last().isEmpty()) lines.removeLast();
    QStringList out;
    QSet<QString> seen;
    for (const QString &line : lines) {
        const QString stripped = line.trimmed();
        bool matched = false;
        for (auto it = wanted.constBegin(); it != wanted.constEnd(); ++it) {
            if (stripped.startsWith(it.key() + "=")) {
                out.append(QStringLiteral("%1=\"%2\"").arg(it.key(), it.value()));
                seen.insert(it.key());
                matched = true;
                break;
            }
        }
        if (!matched) out.append(line);
    }
    for (auto it = wanted.constBegin(); it != wanted.constEnd(); ++it)
        if (!seen.contains(it.key()))
            out.append(QStringLiteral("%1=\"%2\"").arg(it.key(), it.value()));
    QString result = out.join('\n');
    while (result.endsWith('\n')) result.chop(1);
    result += "\n";
    const QString path = confPath();
    const QString dir = QFileInfo(path).absolutePath();
    QDir().mkpath(dir);
    QString tmpl = dir + "/.sabyos-update-conf-XXXXXX";
    QByteArray t = QFile::encodeName(tmpl);
    int fd = ::mkstemp(t.data());
    if (fd < 0) return false;
    const QString tmp = QFile::decodeName(t);
    QFile f(tmp);
    bool ok = f.open(QIODevice::WriteOnly | QIODevice::Truncate);
    if (ok) {
        const QByteArray data = result.toUtf8();
        ok = f.write(data) == data.size();
        f.close();
    }
    if (ok) ::chmod(QFile::encodeName(tmp).constData(), 0644);
    if (ok && ::rename(QFile::encodeName(tmp).constData(),
                       QFile::encodeName(path).constData()) != 0) ok = false;
    if (!ok) ::unlink(QFile::encodeName(tmp).constData());
    return ok;
}

static QJsonObject runCheck(bool *ok) {
    *ok = false;
    QProcess p;
    p.setProcessChannelMode(QProcess::SeparateChannels);
    p.start(updateBin(), QStringList{"--check", "--json"});
    if (!p.waitForStarted(10000)) return QJsonObject();
    if (!p.waitForFinished(75000)) {
        p.kill();
        p.waitForFinished(2000);
        return QJsonObject();
    }
    if (p.exitStatus() != QProcess::NormalExit) return QJsonObject();
    const QString out = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
    if (out.isEmpty()) return QJsonObject();
    const QStringList lines = out.split('\n');
    const QString last = lines.last().trimmed();
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(last.toUtf8(), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) return QJsonObject();
    const QJsonObject o = doc.object();
    if (!o.value("ok").toBool()) return QJsonObject();
    *ok = true;
    return o;
}

static QString isoNow() {
    return QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss"));
}

static QJsonObject payloadFromInfo(const QJsonObject &info) {
    QJsonObject d;
    d.insert("available", info.value("available").toBool());
    d.insert("installed", info.value("installed").toString());
    d.insert("latest", info.value("latest").toString());
    QString channel = info.value("channel").toString();
    if (channel.isEmpty()) channel = "stable";
    d.insert("channel", channel);
    d.insert("codename", info.value("codename").toString());
    d.insert("released", info.value("released").toString());
    d.insert("notes", info.value("notes").toString());
    d.insert("checked_at", isoNow());
    d.insert("checked_epoch", double(QDateTime::currentSecsSinceEpoch()));
    return d;
}

static void writePayload(const QString &path, const QJsonObject &data) {
    const QString dir = QFileInfo(path).absolutePath();
    if (!QDir().mkpath(dir)) return;
    QString tmpl = dir + "/.sabyos-update-state-XXXXXX";
    QByteArray t = QFile::encodeName(tmpl);
    int fd = ::mkstemp(t.data());
    if (fd < 0) return;
    const QString tmp = QFile::decodeName(t);
    QFile f(tmp);
    bool ok = f.open(QIODevice::WriteOnly | QIODevice::Truncate);
    if (ok) {
        const QByteArray dataBytes =
            QJsonDocument(data).toJson(QJsonDocument::Indented);
        ok = f.write(dataBytes) == dataBytes.size();
        f.close();
    }
    if (ok) ::chmod(QFile::encodeName(tmp).constData(), 0644);
    if (ok && ::rename(QFile::encodeName(tmp).constData(),
                       QFile::encodeName(path).constData()) != 0) ok = false;
    if (!ok) ::unlink(QFile::encodeName(tmp).constData());
}

static void removeFile(const QString &path) {
    if (QFileInfo::exists(path) || QFileInfo(path).isSymLink()) QFile::remove(path);
}

static int runBoot() {
    if (!installed()) return 0;
    Settings settings = readSettings();
    if (!settings.boot) return 0;
    bool ok = false;
    const QJsonObject info = runCheck(&ok);
    if (!ok) return 0;
    const QJsonObject data = payloadFromInfo(info);
    if (data.value("available").toBool() && settings.startup) {
        QProcess p;
        p.setProcessChannelMode(QProcess::MergedChannels);
        p.start(updateBin(), QStringList{"--apply", "--quiet"});
        if (p.waitForStarted(10000)) {
            if (!p.waitForFinished(1800000)) {
                p.kill();
                p.waitForFinished(2000);
            }
        }
        removeFile(availablePath());
        return 0;
    }
    if (data.value("available").toBool()) writePayload(availablePath(), data);
    else removeFile(availablePath());
    return 0;
}

static int runDaily() {
    if (!installed()) return 0;
    bool ok = false;
    const QJsonObject info = runCheck(&ok);
    if (!ok) return 0;
    const QJsonObject data = payloadFromInfo(info);
    if (data.value("available").toBool()) writePayload(availablePath(), data);
    else removeFile(availablePath());
    return 0;
}

static QString userCachePath() {
    QString base = envStr("XDG_CACHE_HOME");
    if (base.isEmpty()) {
        QString home = envStr("HOME");
        if (home.isEmpty()) home = QDir::homePath();
        base = home + "/.cache";
    }
    return base + "/sabyos/update-check.json";
}

static int runLogin() {
    if (!installed()) return 0;
    const Settings settings = readSettings();
    if (settings.startup) return 0;
    QString target;
    if (settings.login) {
        bool ok = false;
        const QJsonObject info = runCheck(&ok);
        if (ok) {
            const QJsonObject data = payloadFromInfo(info);
            writePayload(userCachePath(), data);
            if (data.value("available").toBool()) target = userCachePath();
        } else if (settings.boot && QFileInfo(availablePath()).isFile()) {
            target = availablePath();
        }
    } else if (settings.boot && QFileInfo(availablePath()).isFile()) {
        target = availablePath();
    }
    if (target.isEmpty()) return 0;
    if (!QFileInfo(notifyBin()).isFile()) return 0;
    qint64 pid = 0;
    QProcess::startDetached(notifyBin(), QStringList{"--file", target}, QString(), &pid);
    return 0;
}

static QString usage() {
    return QStringLiteral(
        "Usage: sabyos-update-autocheck status | set login=on|off boot=on|off "
        "startup=on|off | run boot|login|daily");
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QStringList args;
    for (int i = 1; i < argc; ++i) args.append(QString::fromLocal8Bit(argv[i]));
    QTextStream out(stdout), err(stderr);
    if (args.isEmpty() || args.first() == "status") {
        const Settings s = readSettings();
        out << "login=" << (s.login ? 1 : 0) << "\n";
        out << "boot=" << (s.boot ? 1 : 0) << "\n";
        out << "startup=" << (s.startup ? 1 : 0) << "\n";
        return 0;
    }
    if (args.first() == "set") {
        if (::geteuid() != 0 && envStr("SABYOS_AUTOCHECK_ALLOW_NONROOT") != "1") {
            err << "Changing update settings needs administrator rights. Run it with sudo.\n";
            return 1;
        }
        QMap<QString, QString> wanted;
        for (int i = 1; i < args.size(); ++i) {
            const QString &item = args.at(i);
            if (!item.contains('=')) {
                err << "Use login=on|off boot=on|off startup=on|off\n";
                return 1;
            }
            const int idx = item.indexOf('=');
            const QString key = item.left(idx).trimmed().toLower();
            const QString val = item.mid(idx + 1).trimmed().toLower();
            bool flag = false;
            if (val == "on" || val == "1" || val == "yes" || val == "true" || val == "enable")
                flag = true;
            else if (val == "off" || val == "0" || val == "no" || val == "false" || val == "disable")
                flag = false;
            else {
                err << "Use on or off\n";
                return 1;
            }
            if (key == "login" || key == "logon")
                wanted.insert("SABYOS_CHECK_ON_LOGIN", flag ? "1" : "0");
            else if (key == "boot")
                wanted.insert("SABYOS_CHECK_ON_BOOT", flag ? "1" : "0");
            else if (key == "startup" || key == "update_on_startup" || key == "auto_startup")
                wanted.insert("SABYOS_AUTO_INSTALL_ON_STARTUP", flag ? "1" : "0");
            else {
                err << "Unknown setting: " << key << "\n";
                return 1;
            }
        }
        writeSettings(wanted);
        const Settings s = readSettings();
        out << "Update checks: sign in " << (s.login ? "on" : "off") << ", boot "
            << (s.boot ? "on" : "off") << ". Update on startup: "
            << (s.startup ? "on" : "off") << ".\n";
        return 0;
    }
    if (args.first() == "run" && args.size() >= 2) {
        const QString mode = args.at(1).trimmed().toLower();
        if (mode == "boot") return runBoot();
        if (mode == "login") return runLogin();
        if (mode == "daily") return runDaily();
        err << "Unknown run mode: " << mode << "\n";
        return 2;
    }
    err << usage() << "\n";
    return 2;
}

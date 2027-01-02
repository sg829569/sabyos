// sabyOS Update engine - C++ / Qt5 Core (no Python)
//
// Channels, remote hotfixes, verified downloads, staged boot install and
// rollback. This is the same engine as the old Python script.
//
// Commands:
//   sabyos-update --check [--channel stable|beta] [--json]
//   sabyos-update --apply [--channel stable|beta]
//   sabyos-update --stage [--channel stable|beta]
//   sabyos-update --restart
//   sabyos-update --apply-staged
//   sabyos-update --uninstall-last
//   sabyos-update --rollback [VERSION]
//   sabyos-update --history [--json]
//   sabyos-update --delete-backups
//   sabyos-update --channel stable|beta
//   sabyos-update --full
#include <QtCore>
#include <algorithm>
#include <cstdio>
#include <grp.h>
#include <sys/stat.h>
#include <unistd.h>

static const QString DEFAULT_BASE =
    QStringLiteral("https://raw.githubusercontent.com/sg829569/sabyos/main/updates");
static const QString USER_AGENT = QStringLiteral("sabyOS-Update/2.0");
static const qint64 MAX_MANIFEST = 2LL * 1024 * 1024;
static const qint64 MAX_FILE = 512LL * 1024 * 1024;
static const QString STATE_DIR = QStringLiteral("/var/lib/sabyos-updates");

struct UError {
    QString msg;
    explicit UError(const QString &m) : msg(m) {}
};

static const QStringList PROTECTED_PREFIXES = {
    "home/", "root/", "boot/", "var/", "proc/", "sys/", "dev/", "run/", "tmp/",
    "etc/sudoers.d/", "etc/NetworkManager/system-connections/", "etc/ssh/",
    "etc/ssl/private/"
};
static const QSet<QString> PROTECTED_FILES = {
    "etc/passwd", "etc/shadow", "etc/group", "etc/gshadow", "etc/sudoers",
    "etc/fstab", "etc/hostname", "etc/hosts", "etc/machine-id",
    "etc/sabyos/installed"
};
static const QSet<QString> KEEP_ON_UNINSTALL = {
    "etc/sabyos/update.conf", "etc/sabyos/sudo-password"
};

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------
static QString envStr(const char *name) {
    return QString::fromLocal8Bit(qgetenv(name));
}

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

static QString stateRoot() { return rootPath(STATE_DIR); }
static QString backupsDir() { return stateRoot() + "/backups"; }
static QString historyFile() { return stateRoot() + "/history.json"; }
static QString ledgerFile() { return stateRoot() + "/installed-updates.json"; }
static QString stagedDir() { return stateRoot() + "/staged"; }
static QString pendingFile() { return stagedDir() + "/pending.json"; }

static bool isProtected(const QString &relIn) {
    QString rel = relIn;
    while (rel.startsWith('/')) rel.remove(0, 1);
    if (rel.isEmpty()) return true;
    if (PROTECTED_FILES.contains(rel)) return true;
    for (const QString &p : PROTECTED_PREFIXES)
        if (rel.startsWith(p)) return true;
    return false;
}

static bool keepOnUninstall(const QString &relIn) {
    QString rel = relIn;
    while (rel.startsWith('/')) rel.remove(0, 1);
    return isProtected(rel) || KEEP_ON_UNINSTALL.contains(rel);
}

static QString validRel(const QString &raw) {
    QString rel = raw;
    while (rel.startsWith('/')) rel.remove(0, 1);
    if (rel.isEmpty()) return QString();
    const QStringList parts = rel.split('/');
    for (const QString &p : parts)
        if (p.isEmpty() || p == "." || p == "..") return QString();
    if (rel.contains(QChar(0)) || rel.contains('\\')) return QString();
    return rel;
}

static QStringList splitLines(const QString &textIn) {
    QString text = textIn;
    text.replace("\r\n", "\n");
    text.replace('\r', '\n');
    QStringList out = text.split('\n');
    if (!out.isEmpty() && out.last().isEmpty()) out.removeLast();
    return out;
}

static QString unquote(const QString &v) {
    QString s = v.trimmed();
    while (s.size() >= 2 && ((s.startsWith('"') && s.endsWith('"')) ||
                             (s.startsWith('\'') && s.endsWith('\''))))
        s = s.mid(1, s.size() - 2).trimmed();
    return s;
}

static bool ensureDir(const QString &path) {
    if (path.isEmpty() || path == "/") return true;
    return QDir().mkpath(path);
}

static bool writeAll(QFile &f, const QByteArray &data) {
    return f.write(data) == data.size();
}

static bool atomicWrite(const QString &path, const QByteArray &data, int mode,
                        QString *error = nullptr) {
    const QString dir = QFileInfo(path).absolutePath();
    if (!ensureDir(dir)) {
        if (error) *error = "Could not create the folder " + dir;
        return false;
    }
    QString tmpl = dir + "/.sabyos-write-XXXXXX";
    QByteArray t = QFile::encodeName(tmpl);
    int fd = ::mkstemp(t.data());
    if (fd < 0) {
        if (error) *error = "Could not create a temporary file in " + dir;
        return false;
    }
    const QString tmp = QFile::decodeName(t);
    QFile out(tmp);
    bool ok = out.open(QIODevice::WriteOnly | QIODevice::Truncate);
    if (ok) {
        ok = writeAll(out, data);
        out.close();
    }
    if (ok) ::chmod(QFile::encodeName(tmp).constData(), mode);
    if (ok && ::rename(QFile::encodeName(tmp).constData(),
                       QFile::encodeName(path).constData()) != 0) ok = false;
    if (!ok) {
        ::unlink(QFile::encodeName(tmp).constData());
        if (error) *error = "Could not write " + path;
    }
    return ok;
}

static bool readFileBytes(const QString &path, QByteArray *out, qint64 maxSize = -1,
                          QString *error = nullptr) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = "Could not open " + path;
        return false;
    }
    QByteArray data;
    char buf[65536];
    while (true) {
        const qint64 n = f.read(buf, sizeof(buf));
        if (n < 0) {
            if (error) *error = "Could not read " + path;
            return false;
        }
        if (n == 0) break;
        data.append(buf, int(n));
        if (maxSize >= 0 && data.size() > maxSize) {
            if (error) *error = "too large";
            return false;
        }
    }
    *out = data;
    return true;
}

static QString readText(const QString &path) {
    QByteArray b;
    if (!readFileBytes(path, &b)) return QString();
    return QString::fromUtf8(b);
}

static bool copyFile(const QString &src, const QString &dst, QString *error = nullptr) {
    QFile in(src);
    if (!in.open(QIODevice::ReadOnly)) {
        if (error) *error = "Could not read " + src;
        return false;
    }
    if (!ensureDir(QFileInfo(dst).absolutePath())) {
        if (error) *error = "Could not create the folder for " + dst;
        return false;
    }
    QFile out(dst);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error) *error = "Could not write " + dst;
        return false;
    }
    char buf[131072];
    while (true) {
        const qint64 n = in.read(buf, sizeof(buf));
        if (n < 0) {
            if (error) *error = "Could not read " + src;
            return false;
        }
        if (n == 0) break;
        if (out.write(buf, n) != n) {
            if (error) *error = "Could not write " + dst;
            return false;
        }
    }
    out.close();
    return true;
}

static bool safeUnlink(const QString &path) {
    return QFile::remove(path);
}

static QString sha256File(const QString &path, bool *ok = nullptr) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (ok) *ok = false;
        return QString();
    }
    QCryptographicHash h(QCryptographicHash::Sha256);
    char buf[262144];
    while (true) {
        const qint64 n = f.read(buf, sizeof(buf));
        if (n < 0) {
            if (ok) *ok = false;
            return QString();
        }
        if (n == 0) break;
        h.addData(QByteArray::fromRawData(buf, int(n)));
    }
    if (ok) *ok = true;
    return QString::fromLatin1(h.result().toHex());
}

static int fileMode(const QString &path) {
    struct stat st;
    if (::stat(QFile::encodeName(path).constData(), &st) != 0) return -1;
    return int(st.st_mode & 07777);
}

static qint64 fileSize(const QString &path) {
    struct stat st;
    if (::stat(QFile::encodeName(path).constData(), &st) != 0) return -1;
    return qint64(st.st_size);
}

static QString jvalToString(const QJsonValue &v) {
    if (v.isString()) return v.toString();
    if (v.isDouble()) {
        const double d = v.toDouble();
        if (d == double(qint64(d))) return QString::number(qint64(d));
        return QString::number(d, 'g', 17);
    }
    if (v.isBool()) return v.toBool() ? "true" : "false";
    return QString();
}

static QString formatBytes(qint64 num) {
    if (num < 0) num = 0;
    if (num >= 1024LL * 1024 * 1024)
        return QString::number(num / double(1024LL * 1024 * 1024), 'f', 1) + " GB";
    if (num >= 1024LL * 1024)
        return QString::number(num / double(1024LL * 1024), 'f', 1) + " MB";
    if (num >= 1024)
        return QString::number(num / double(1024), 'f', 1) + " KB";
    return QString::number(num) + " B";
}

static QString trimNumber(const QString &in) {
    QString s = QString::fromUtf8(in.toUtf8());
    return s;
}

static QString isoNow() {
    return QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss"));
}

static QJsonValue modeToJson(bool hasMode, int mode) {
    return hasMode ? QJsonValue(mode) : QJsonValue(QJsonValue::Null);
}

// ---------------------------------------------------------------------------
// Versions
// ---------------------------------------------------------------------------
struct VersionKey {
    QVector<int> core;
    int preFlag = 1; // 1 = final, 0 = pre-release
    QVector<QPair<int, QVariant>> pre;
};

static int compareKeys(const VersionKey &a, const VersionKey &b) {
    const int n = qMax(a.core.size(), b.core.size());
    for (int i = 0; i < n; ++i) {
        const int av = i < a.core.size() ? a.core.at(i) : 0;
        const int bv = i < b.core.size() ? b.core.at(i) : 0;
        if (av != bv) return av < bv ? -1 : 1;
    }
    if (a.preFlag != b.preFlag) return a.preFlag < b.preFlag ? -1 : 1;
    const int m = qMax(a.pre.size(), b.pre.size());
    for (int i = 0; i < m; ++i) {
        if (i >= a.pre.size()) return -1;
        if (i >= b.pre.size()) return 1;
        const QPair<int, QVariant> &x = a.pre.at(i);
        const QPair<int, QVariant> &y = b.pre.at(i);
        if (x.first != y.first) return x.first < y.first ? -1 : 1;
        if (x.first == 0) {
            const qlonglong xv = x.second.toLongLong();
            const qlonglong yv = y.second.toLongLong();
            if (xv != yv) return xv < yv ? -1 : 1;
        } else {
            const QString xv = x.second.toString();
            const QString yv = y.second.toString();
            if (xv != yv) return xv < yv ? -1 : 1;
        }
    }
    return 0;
}

static VersionKey parseVersion(const QString &version) {
    VersionKey key;
    QString text = unquote(version).toLower();
    while (text.startsWith('v')) text.remove(0, 1);
    text = text.section('+', 0, 0);
    static const QRegularExpression re(
        QStringLiteral("^([0-9]+(?:\\.[0-9]+)*)(?:[-._]?(.*))?$"));
    const QRegularExpressionMatch m = re.match(text);
    if (!m.hasMatch()) {
        static const QRegularExpression dre(QStringLiteral("\\d+"));
        auto it = dre.globalMatch(text);
        QVector<int> nums;
        while (it.hasNext()) nums.append(it.next().captured(0).toInt());
        if (nums.isEmpty()) nums.append(0);
        key.core = nums;
        key.preFlag = 1;
        return key;
    }
    for (const QString &p : m.captured(1).split('.')) key.core.append(p.toInt());
    while (key.core.size() > 1 && key.core.last() == 0) key.core.removeLast();
    const QString pre = (m.captured(2)).trimmed();
    if (pre.isEmpty()) {
        key.preFlag = 1;
        return key;
    }
    key.preFlag = 0;
    static const QRegularExpression tre(QStringLiteral("\\d+|[a-z]+"));
    auto it = tre.globalMatch(pre);
    while (it.hasNext()) {
        const QString t = it.next().captured(0);
        bool numOk = false;
        const qlonglong num = t.toLongLong(&numOk);
        if (numOk) key.pre.append(qMakePair(0, QVariant(num)));
        else key.pre.append(qMakePair(1, QVariant(t)));
    }
    return key;
}

static int compareVersions(const QString &remote, const QString &local) {
    const int c = compareKeys(parseVersion(remote), parseVersion(local));
    return c < 0 ? -1 : (c > 0 ? 1 : 0);
}

// List old versions between local and remote (1.6.0.60 -> 1.6.0.63 gives
// 1.6.0.61 and 1.6.0.62). Other version forms have no fixed list.
static QStringList intermediateVersions(const QString &local, const QString &remote) {
    QStringList out;
    const QStringList lp = local.trimmed().split('.');
    const QStringList rp = remote.trimmed().split('.');
    if (lp.size() < 2 || lp.size() != rp.size()) return out;
    for (int i = 0; i < lp.size() - 1; ++i)
        if (lp.at(i) != rp.at(i)) return out;
    bool okL = false, okR = false;
    const int ln = lp.last().toInt(&okL);
    const int rn = rp.last().toInt(&okR);
    if (!okL || !okR || rn <= ln + 1 || rn - ln - 1 > 100) return out;
    const QString prefix = lp.mid(0, lp.size() - 1).join('.');
    for (int n = ln + 1; n < rn; ++n) out << (prefix + "." + QString::number(n));
    return out;
}

// ---------------------------------------------------------------------------
// Config, release, history
// ---------------------------------------------------------------------------
static QString confPath() { return rootPath("etc/sabyos/update.conf"); }

static QHash<QString, QString> readConf() {
    QHash<QString, QString> conf;
    const QString path = confPath();
    if (!QFile::exists(path)) return conf;
    QByteArray bytes;
    if (!readFileBytes(path, &bytes)) return conf;
    for (const QString &lineRaw : splitLines(QString::fromUtf8(bytes))) {
        const QString line = lineRaw.trimmed();
        if (line.isEmpty() || line.startsWith('#') || !line.contains('=')) continue;
        const int idx = line.indexOf('=');
        const QString key = line.left(idx).trimmed();
        const QString value = unquote(line.mid(idx + 1));
        conf.insert(key, value);
    }
    return conf;
}

static bool writeChannel(const QString &channel) {
    const QString path = confPath();
    QStringList lines;
    if (QFile::exists(path)) {
        QByteArray b;
        if (readFileBytes(path, &b)) lines = splitLines(QString::fromUtf8(b));
    }
    bool found = false;
    for (int i = 0; i < lines.size(); ++i) {
        if (lines.at(i).trimmed().startsWith("SABYOS_CHANNEL=")) {
            lines[i] = QStringLiteral("SABYOS_CHANNEL=\"%1\"").arg(channel);
            found = true;
        }
    }
    if (!found) {
        if (lines.isEmpty()) lines.append(QStringLiteral("# sabyOS Update settings."));
        lines.append(QStringLiteral("SABYOS_CHANNEL=\"%1\"").arg(channel));
    }
    return atomicWrite(path, (lines.join('\n') + "\n").toUtf8(), 0644);
}

static bool validChannelName(const QString &channelIn, QString *channelOut) {
    const QString channel = channelIn.trimmed().toLower();
    if (channel == "stable" || channel == "beta") {
        if (channelOut) *channelOut = channel;
        return true;
    }
    return false;
}

static QString selectedChannel(const QString &override) {
    QString ch;
    if (!override.isEmpty()) {
        validChannelName(override, &ch);
        return ch;
    }
    if (validChannelName(envStr("SABYOS_CHANNEL"), &ch)) return ch;
    const QString conf = readConf().value("SABYOS_CHANNEL", "stable").trimmed().toLower();
    return validChannelName(conf, &ch) ? ch : "stable";
}

static QString manifestUrl(const QString &channel) {
    const QHash<QString, QString> conf = readConf();
    QString full = envStr("SABYOS_UPDATE_URL").trimmed();
    if (full.isEmpty()) full = conf.value("SABYOS_UPDATE_URL").trimmed();
    if (!full.isEmpty()) return full;
    QString base = envStr("SABYOS_UPDATE_BASE").trimmed();
    if (base.isEmpty()) base = conf.value("SABYOS_UPDATE_BASE").trimmed();
    if (base.isEmpty()) base = DEFAULT_BASE;
    while (base.endsWith('/')) base.chop(1);
    return base + "/" + channel + "/manifest.json";
}

static QString currentVersion() {
    const QString path = rootPath("etc/sabyos-release");
    QByteArray b;
    if (readFileBytes(path, &b)) {
        for (const QString &line : splitLines(QString::fromUtf8(b))) {
            if (line.startsWith("SABYOS_VERSION="))
                return unquote(line.mid(QStringLiteral("SABYOS_VERSION=").size()));
        }
    }
    return QStringLiteral("0");
}

static bool installedSystem() {
    return QFile::exists(rootPath("etc/sabyos/installed"));
}

static bool liveSystem() {
    if (QDir("/run/live/medium").exists() || QDir("/run/live/overlay").exists())
        return true;
    QByteArray b;
    if (readFileBytes("/proc/cmdline", &b)) {
        for (const QString &tok : QString::fromUtf8(b).split(' ', Qt::SkipEmptyParts))
            if (tok == "boot=live") return true;
    }
    return false;
}

static void liveNote() {
    if (!liveSystem()) return;
    QTextStream out(stdout);
    out << "\n";
    out << "Live USB note: this is the live sabyOS system, not a disk install.\n";
    out << "  - Without persistence, changes are lost at restart.\n";
    out << "  - Turn on persistence once:  sabyos-live-persist setup /dev/sdX1\n";
    out << "    (use a free USB partition or an empty USB disk) and start sabyOS from the\n";
    out << "    menu entry that ends with \"keep changes\".\n";
    out << "  - With persistence on, updates applied here stay after restart. You do not\n";
    out << "    need to write the ISO to the USB stick again.\n";
}

static bool stagedUpdaterReady() {
    return installedSystem()
        && QFile::exists(rootPath("etc/systemd/system/sabyos-update-boot.service"))
        && QFile::exists(rootPath("usr/local/bin/sabyos-update-boot"));
}

static void ensureBootServiceEnabled() {
    static const char *const units[] = {
        "sabyos-update-boot.service", "sabyos-audio-init.service",
        "sabyos-audio-save.service", nullptr
    };
    const QString wants = rootPath("etc/systemd/system/multi-user.target.wants");
    if (!QDir(wants).exists()) return;
    for (int i = 0; units[i]; ++i) {
        const QString name = QString::fromLatin1(units[i]);
        const QString unit = rootPath(QStringLiteral("etc/systemd/system/") + name);
        const QString link = wants + "/" + name;
        if (!QFile::exists(unit)) continue;
        const QFileInfo li(link);
        if (!li.exists() && !li.isSymLink())
            QFile::link(QStringLiteral("/etc/systemd/system/") + name, link);
    }
}

static bool loadHistory(QJsonArray *history) {
    *history = QJsonArray();
    QByteArray b;
    if (!readFileBytes(rootPath("history.json"), &b)) {
        // history.json lives in the state dir, not the root, but keep below.
    }
    if (!readFileBytes(historyFile(), &b)) return false;
    QJsonParseError e;
    const QJsonDocument doc = QJsonDocument::fromJson(b, &e);
    if (e.error != QJsonParseError::NoError || !doc.isArray()) return false;
    *history = doc.array();
    return true;
}

static bool saveHistory(const QJsonArray &history) {
    const QByteArray data = QJsonDocument(history).toJson(QJsonDocument::Indented);
    return atomicWrite(historyFile(), data, 0644);
}

static qint64 backupsSize() {
    qint64 total = 0;
    const QString root = backupsDir();
    const QFileInfo ri(root);
    if (!ri.exists() || ri.isSymLink() || !ri.isDir()) return 0;
    QDirIterator it(root, QDir::Files | QDir::NoDotAndDotDot | QDir::Hidden,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString p = it.next();
        const QFileInfo fi(p);
        if (fi.isSymLink()) continue;
        if (fi.isFile()) total += fi.size();
    }
    return total;
}

static bool loadPending(QJsonObject *out) {
    QByteArray b;
    if (!readFileBytes(pendingFile(), &b)) return false;
    QJsonParseError e;
    const QJsonDocument doc = QJsonDocument::fromJson(b, &e);
    if (e.error != QJsonParseError::NoError || !doc.isObject()) return false;
    const QJsonObject o = doc.object();
    if (jvalToString(o.value("version")).isEmpty() || !o.value("files").isArray())
        return false;
    *out = o;
    return true;
}

static QJsonValue loadLastResult() {
    QByteArray b;
    if (!readFileBytes(stateRoot() + "/last-result.json", &b))
        return QJsonValue(QJsonValue::Null);
    QJsonParseError e;
    const QJsonDocument doc = QJsonDocument::fromJson(b, &e);
    if (e.error != QJsonParseError::NoError || !doc.isObject())
        return QJsonValue(QJsonValue::Null);
    return doc.object();
}

static void writeLastResult(const QJsonObject &result) {
    atomicWrite(stateRoot() + "/last-result.json",
                QJsonDocument(result).toJson(QJsonDocument::Indented), 0644);
}

static QStringList rollbackOptionsFrom(const QJsonArray &history) {
    QStringList out;
    for (const QJsonValue &v : history) {
        const QJsonObject r = v.toObject();
        const QString from = jvalToString(r.value("from_version"));
        const QString to = jvalToString(r.value("to_version"));
        if (!from.isEmpty() && from != to && !out.contains(from)) out.append(from);
    }
    return out;
}

// Local record of installed updates (including repairs). It tells the user
// which old updates were installed; the manifest is a full snapshot of the
// overlay, so a new update also brings every file from skipped updates.
static QJsonArray loadLedger() {
    QByteArray b;
    if (!readFileBytes(ledgerFile(), &b)) return QJsonArray();
    QJsonParseError e;
    const QJsonDocument doc = QJsonDocument::fromJson(b, &e);
    if (e.error != QJsonParseError::NoError || !doc.isArray()) return QJsonArray();
    return doc.array();
}

static void appendLedger(const QString &version, const QString &channel,
                         const QString &fromVersion, bool repair,
                         const QJsonArray &missed) {
    QJsonArray ledger = loadLedger();
    QJsonObject rec;
    rec.insert("version", version);
    rec.insert("channel", channel);
    rec.insert("from_version", fromVersion);
    rec.insert("timestamp", isoNow());
    rec.insert("repair", repair);
    if (!missed.isEmpty()) rec.insert("missed_versions", missed);
    ledger.append(rec);
    atomicWrite(ledgerFile(), QJsonDocument(ledger).toJson(QJsonDocument::Indented), 0644);
}

static QJsonArray installedVersionList(const QJsonArray &history) {
    QStringList out;
    auto add = [&out](const QString &v) {
        if (!v.isEmpty() && !out.contains(v)) out.append(v);
    };
    const QJsonArray ledger = loadLedger();
    for (const QJsonValue &v : ledger) add(jvalToString(v.toObject().value("version")));
    for (const QJsonValue &v : history) {
        const QJsonObject r = v.toObject();
        add(jvalToString(r.value("from_version")));
        add(jvalToString(r.value("to_version")));
    }
    add(currentVersion());
    QJsonArray arr;
    for (const QString &v : out) arr.append(v);
    return arr;
}

// ---------------------------------------------------------------------------
// Download
// ---------------------------------------------------------------------------
static QString fetchManifestText(const QString &url) {
    const QUrl u(url);
    const QString scheme = u.scheme();
    if (scheme != "http" && scheme != "https" && scheme != "file")
        throw UError(QStringLiteral("Unsupported URL: %1").arg(url));
    if (scheme == "file") {
        QByteArray data;
        QString err;
        if (!readFileBytes(u.toLocalFile(), &data, MAX_MANIFEST, &err))
            throw UError(err == "too large" ? QStringLiteral("The update manifest is too large.")
                                            : err);
        return QString::fromUtf8(data);
    }
    QProcess p;
    p.setProcessChannelMode(QProcess::SeparateChannels);
    p.start("curl", QStringList{"-fsSL", "-A", USER_AGENT, "--connect-timeout", "35",
                                "--max-time", "90", url});
    if (!p.waitForStarted(10000))
        throw UError(QStringLiteral("curl could not start"));
    if (!p.waitForFinished(95000)) {
        p.kill();
        p.waitForFinished(2000);
        throw UError(QStringLiteral("The update server did not answer in time."));
    }
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        QString e = QString::fromUtf8(p.readAllStandardError()).trimmed();
        throw UError(e.isEmpty() ? QStringLiteral("curl exit code %1").arg(p.exitCode()) : e);
    }
    const QByteArray data = p.readAllStandardOutput();
    if (data.size() > MAX_MANIFEST)
        throw UError(QStringLiteral("The update manifest is too large."));
    return QString::fromUtf8(data);
}

static void fetchToFile(const QString &url, const QString &dest) {
    const QUrl u(url);
    const QString scheme = u.scheme();
    if (scheme != "http" && scheme != "https" && scheme != "file")
        throw UError(QStringLiteral("Unsupported URL: %1").arg(url));
    if (scheme == "file") {
        QFile in(u.toLocalFile());
        if (!in.open(QIODevice::ReadOnly))
            throw UError(QStringLiteral("Could not open %1").arg(u.toLocalFile()));
        if (!ensureDir(QFileInfo(dest).absolutePath()))
            throw UError(QStringLiteral("Could not create the download folder."));
        QFile out(dest);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate))
            throw UError(QStringLiteral("Could not write %1").arg(dest));
        qint64 total = 0;
        char buf[262144];
        while (true) {
            const qint64 n = in.read(buf, sizeof(buf));
            if (n < 0) throw UError(QStringLiteral("Could not read %1").arg(u.toLocalFile()));
            if (n == 0) break;
            total += n;
            if (total > MAX_FILE)
                throw UError(QStringLiteral("Update file is too large: %1").arg(url));
            if (out.write(buf, n) != n)
                throw UError(QStringLiteral("Could not write %1").arg(dest));
        }
        out.close();
        return;
    }
    QProcess p;
    p.setProcessChannelMode(QProcess::SeparateChannels);
    p.start("curl", QStringList{"-fsSL", "-A", USER_AGENT, "--connect-timeout", "35",
                                "--max-time", "1800", "-o", dest, url});
    if (!p.waitForStarted(10000))
        throw UError(QStringLiteral("curl could not start"));
    if (!p.waitForFinished(1810000)) {
        p.kill();
        p.waitForFinished(2000);
        throw UError(QStringLiteral("The download did not finish in time."));
    }
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        QString e = QString::fromUtf8(p.readAllStandardError()).trimmed();
        throw UError(e.isEmpty() ? QStringLiteral("curl exit code %1").arg(p.exitCode()) : e);
    }
    if (fileSize(dest) > MAX_FILE)
        throw UError(QStringLiteral("Update file is too large: %1").arg(url));
}

static QJsonObject loadManifest(const QString &url) {
    QString text;
    try {
        text = fetchManifestText(url);
    } catch (const UError &e) {
        throw UError(QStringLiteral("Cannot reach the update server: %1").arg(e.msg));
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(text.toUtf8(), &pe);
    if (pe.error != QJsonParseError::NoError)
        throw UError(QStringLiteral("Cannot reach the update server: %1").arg(pe.errorString()));
    if (!doc.isObject() || !doc.object().contains("version"))
        throw UError(QStringLiteral("The update manifest is not valid."));
    const QJsonObject o = doc.object();
    if (o.contains("files") && !o.value("files").isArray())
        throw UError(QStringLiteral("The update manifest file list is not valid."));
    return o;
}

// ---------------------------------------------------------------------------
// Manifest entries
// ---------------------------------------------------------------------------
struct Entry {
    QString path;
    QString url;
    QString sha256;
    bool hasMode = false;
    int mode = 0;
};

static QString joinUrl(const QString &manifestUrlStr, const QString &fileUrl) {
    if (fileUrl.contains(QRegularExpression(QStringLiteral("^[A-Za-z][A-Za-z0-9+.-]*:"))))
        return fileUrl;
    const QUrl base(manifestUrlStr);
    return base.resolved(QUrl(fileUrl)).toString();
}

static QVector<Entry> resolveEntries(const QJsonObject &manifest, const QString &url) {
    const bool manifestIsFile = url.startsWith("file:");
    QVector<Entry> entries;
    QSet<QString> seen;
    const QJsonArray files = manifest.value("files").toArray();
    for (const QJsonValue &fv : files) {
        if (!fv.isObject())
            throw UError(QStringLiteral("Bad entry in the update manifest."));
        const QJsonObject o = fv.toObject();
        const QString rawPath = jvalToString(o.value("path"));
        const QString rel = validRel(rawPath);
        if (rel.isEmpty())
            throw UError(QStringLiteral("Skipping bad path: '%1'").arg(rawPath));
        if (isProtected(rel))
            throw UError(QStringLiteral("The update tries to change an important file: %1").arg(rel));
        if (seen.contains(rel))
            throw UError(QStringLiteral("Duplicate path in the update manifest: %1").arg(rel));
        seen.insert(rel);
        const QString expect = jvalToString(o.value("sha256")).trimmed().toLower();
        static const QRegularExpression shaRe(QStringLiteral("^[0-9a-f]{64}$"));
        if (!shaRe.match(expect).hasMatch())
            throw UError(QStringLiteral("Missing or bad SHA-256 for %1").arg(rel));
        QString fileUrl = jvalToString(o.value("url"));
        if (fileUrl.isEmpty()) fileUrl = "files/" + rel;
        fileUrl = joinUrl(url, fileUrl);
        const QString scheme = QUrl(fileUrl).scheme();
        if (scheme != "http" && scheme != "https" && !(scheme == "file" && manifestIsFile))
            throw UError(QStringLiteral("Unsupported download URL for %1").arg(rel));
        Entry e;
        e.path = rel;
        e.url = fileUrl;
        e.sha256 = expect;
        if (o.contains("mode") && !o.value("mode").isNull() && !o.value("mode").isUndefined()) {
            bool ok = false;
            int mode = 0;
            if (o.value("mode").isString())
                mode = o.value("mode").toString().trimmed().toInt(&ok, 8);
            else if (o.value("mode").isDouble()) {
                mode = int(o.value("mode").toDouble());
                ok = true;
            }
            if (!ok || mode < 0 || mode > 07777)
                throw UError(QStringLiteral("Bad file mode for %1").arg(rel));
            e.hasMode = true;
            e.mode = mode;
        }
        entries.append(e);
    }
    return entries;
}

static bool localMatches(const Entry &e) {
    if (e.path.isEmpty()) return false;
    const QString dest = rootPath(e.path);
    if (!QFileInfo(dest).isFile()) return false;
    bool ok = false;
    const QString sha = sha256File(dest, &ok);
    return ok && sha == e.sha256;
}

// KDE lock screen password helpers must stay setuid root so pam_unix can
// read /etc/shadow as the desktop user. These checks and repairs also cover
// older updates whose installed-fix step did not finish.
static bool lockScreenPermsNeedFix() {
    for (const char *rel : {"usr/sbin/unix_chkpwd", "sbin/unix_chkpwd"}) {
        struct stat st;
        const QString p = rootPath(QString::fromLatin1(rel));
        if (::stat(QFile::encodeName(p).constData(), &st) == 0 && S_ISREG(st.st_mode)) {
            if ((st.st_mode & 07777) != 04755 ||
                (rootDir().isEmpty() && st.st_uid != 0)) return true;
        }
    }
    struct stat sh;
    const QString shadow = rootPath(QStringLiteral("etc/shadow"));
    if (::stat(QFile::encodeName(shadow).constData(), &sh) == 0 && S_ISREG(sh.st_mode)) {
        if ((sh.st_mode & 07777) != 0640) return true;
    }
    return false;
}

static QStringList lockScreenFixNames() {
    QStringList out;
    for (const char *rel : {"usr/sbin/unix_chkpwd", "sbin/unix_chkpwd"}) {
        struct stat st;
        const QString p = rootPath(QString::fromLatin1(rel));
        if (::stat(QFile::encodeName(p).constData(), &st) == 0 && S_ISREG(st.st_mode) &&
            ((st.st_mode & 07777) != 04755 ||
             (rootDir().isEmpty() && st.st_uid != 0)))
            out << QStringLiteral("%1 mode 4755").arg(QString::fromLatin1(rel));
    }
    struct stat sh;
    const QString shadow = rootPath(QStringLiteral("etc/shadow"));
    if (::stat(QFile::encodeName(shadow).constData(), &sh) == 0 && S_ISREG(sh.st_mode) &&
        (sh.st_mode & 07777) != 0640)
        out << QStringLiteral("/etc/shadow mode 0640");
    return out;
}

static void enforceLockScreenPerms() {
    if (rootDir().isEmpty() && ::geteuid() != 0) return;
    const bool realRoot = rootDir().isEmpty() && ::geteuid() == 0;
    QStringList changed;
    QSet<QString> seen;
    for (const char *rel : {"usr/sbin/unix_chkpwd", "sbin/unix_chkpwd"}) {
        const QString p = rootPath(QString::fromLatin1(rel));
        if (seen.contains(p)) continue;
        seen.insert(p);
        struct stat st;
        if (::stat(QFile::encodeName(p).constData(), &st) != 0 || !S_ISREG(st.st_mode)) continue;
        if (realRoot && ::chown(QFile::encodeName(p).constData(), 0, 0) != 0) {}
        if ((st.st_mode & 07777) != 04755) {
            if (::chmod(QFile::encodeName(p).constData(), 04755) == 0)
                changed << QStringLiteral("setuid 4755 %1").arg(QString::fromLatin1(rel));
        }
    }
    const QString shadow = rootPath(QStringLiteral("etc/shadow"));
    struct stat sh;
    if (::stat(QFile::encodeName(shadow).constData(), &sh) == 0 && S_ISREG(sh.st_mode)) {
        if (realRoot) {
            gid_t gid = 0;
            if (struct group *gr = ::getgrnam("shadow")) gid = gr->gr_gid;
            if (::chown(QFile::encodeName(shadow).constData(), 0, gid) != 0) {}
        }
        if ((sh.st_mode & 07777) != 0640) {
            if (::chmod(QFile::encodeName(shadow).constData(), 0640) == 0)
                changed << QStringLiteral("mode 0640 /etc/shadow");
        }
    }
    if (!changed.isEmpty()) {
        const QString log = rootPath(QStringLiteral("var/lib/sabyos/lockscreen-pam.log"));
        ensureDir(QFileInfo(log).absolutePath());
        QFile f(log);
        if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
            const QString line = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss") +
                                 " updater: " + changed.join("; ") + "\n";
            f.write(line.toUtf8());
        }
    }
}

static QStringList missingRelDirs(const QString &rel) {
    QStringList parts = rel.split('/');
    if (!parts.isEmpty()) parts.removeLast();
    QStringList missing;
    QString current;
    for (const QString &part : parts) {
        current = current.isEmpty() ? part : current + "/" + part;
        const QString full = rootPath(current);
        if (!QDir(full).exists()) missing.append(current);
    }
    return missing;
}

// ---------------------------------------------------------------------------
// Restore / rollback engine
// ---------------------------------------------------------------------------
struct Summary {
    int restored = 0;
    int removed = 0;
    int removedDirs = 0;
    QStringList keptImportant;
};

static void mergeSummary(Summary &a, const Summary &b) {
    a.restored += b.restored;
    a.removed += b.removed;
    a.removedDirs += b.removedDirs;
    a.keptImportant += b.keptImportant;
}

static void restoreRecord(const QString &snapshot, const QJsonObject &record,
                          Summary &summary) {
    const QJsonArray files = record.value("files").toArray();
    for (const QJsonValue &fv : files) {
        const QJsonObject item = fv.toObject();
        const QString rel = validRel(jvalToString(item.value("path")));
        if (rel.isEmpty()) continue;
        const QString dest = rootPath(rel);
        const QString backupRel = jvalToString(item.value("backup"));
        const bool existed = item.value("existed").toBool();
        if (existed) {
            if (isProtected(rel)) {
                summary.keptImportant.append(rel);
                continue;
            }
            const QString backup = snapshot + "/" + backupRel;
            if (backupRel.isEmpty() || !QFileInfo(backup).isFile())
                throw UError(QStringLiteral("Backup file is missing for %1").arg(rel));
            ensureDir(QFileInfo(dest).absolutePath());
            const QString dir = QFileInfo(dest).absolutePath();
            QString tmpl = dir + "/.sabyos-rollback-XXXXXX";
            QByteArray t = QFile::encodeName(tmpl);
            int fd = ::mkstemp(t.data());
            const QString tmp = QFile::decodeName(t);
            if (fd >= 0) ::close(fd);
            else throw UError(QStringLiteral("Could not create a temporary file for %1").arg(rel));
            QString err;
            if (!copyFile(backup, tmp, &err)) {
                safeUnlink(tmp);
                throw UError(err);
            }
            int mode = 0644;
            if (item.contains("mode") && !item.value("mode").isNull() &&
                !item.value("mode").isUndefined()) {
                if (item.value("mode").isDouble()) mode = int(item.value("mode").toDouble());
                else if (item.value("mode").isString()) mode = item.value("mode").toString().toInt(nullptr, 8);
            }
            ::chmod(QFile::encodeName(tmp).constData(), mode);
            if (::rename(QFile::encodeName(tmp).constData(),
                         QFile::encodeName(dest).constData()) != 0) {
                safeUnlink(tmp);
                throw UError(QStringLiteral("Could not restore %1").arg(rel));
            }
            summary.restored++;
        } else {
            if (keepOnUninstall(rel)) {
                if (QFileInfo::exists(dest) || QFileInfo(dest).isSymLink())
                    summary.keptImportant.append(rel);
                continue;
            }
            const QFileInfo fi(dest);
            if ((fi.exists() || fi.isSymLink()) && !(fi.isDir() && !fi.isSymLink())) {
                if (safeUnlink(dest)) summary.removed++;
            }
        }
    }
    // Created folders: deepest first, stable order for equal depths.
    QStringList created;
    const QJsonArray dirs = record.value("created_dirs").toArray();
    for (const QJsonValue &dv : dirs) created.append(jvalToString(dv));
    std::stable_sort(created.begin(), created.end(), [](const QString &a, const QString &b) {
        return a.count('/') > b.count('/');
    });
    for (const QString &rawDir : created) {
        const QString relDir = validRel(rawDir);
        if (relDir.isEmpty() || keepOnUninstall(relDir + "/")) continue;
        const QString path = rootPath(relDir);
        const QFileInfo fi(path);
        if (fi.isDir() && !fi.isSymLink()) {
            QDir d(path);
            if (d.entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System).isEmpty()) {
                if (QDir().rmdir(path)) summary.removedDirs++;
            }
        }
    }
    const QString release = rootPath("etc/sabyos-release");
    const QString saveRelease = snapshot + "/release";
    if (record.value("release_existed").toBool()) {
        if (!QFileInfo(saveRelease).isFile())
            throw UError(QStringLiteral("Backup of /etc/sabyos-release is missing"));
        ensureDir(QFileInfo(release).absolutePath());
        const QString dir = QFileInfo(release).absolutePath();
        QString tmpl = dir + "/.sabyos-rollback-XXXXXX";
        QByteArray t = QFile::encodeName(tmpl);
        int fd = ::mkstemp(t.data());
        const QString tmp = QFile::decodeName(t);
        if (fd >= 0) ::close(fd);
        else throw UError(QStringLiteral("Could not create a temporary file for the release file"));
        QString err;
        if (!copyFile(saveRelease, tmp, &err)) {
            safeUnlink(tmp);
            throw UError(err);
        }
        ::chmod(QFile::encodeName(tmp).constData(), 0644);
        if (::rename(QFile::encodeName(tmp).constData(),
                     QFile::encodeName(release).constData()) != 0) {
            safeUnlink(tmp);
            throw UError(QStringLiteral("Could not restore /etc/sabyos-release"));
        }
    } else {
        safeUnlink(release);
    }
}

static void setReleaseVersion(const QString &remote, const QString &codename) {
    const QString release = rootPath("etc/sabyos-release");
    QStringList lines;
    QByteArray b;
    if (readFileBytes(release, &b)) lines = splitLines(QString::fromUtf8(b));
    bool found = false;
    for (int i = 0; i < lines.size(); ++i) {
        if (lines.at(i).startsWith("SABYOS_VERSION=")) {
            lines[i] = QStringLiteral("SABYOS_VERSION=\"%1\"").arg(remote);
            found = true;
        }
    }
    if (!found) lines.prepend(QStringLiteral("SABYOS_VERSION=\"%1\"").arg(remote));
    if (!codename.isEmpty()) {
        for (int i = 0; i < lines.size(); ++i) {
            if (lines.at(i).startsWith("SABYOS_CODENAME="))
                lines[i] = QStringLiteral("SABYOS_CODENAME=\"%1\"").arg(codename);
        }
    }
    atomicWrite(release, (lines.join('\n') + "\n").toUtf8(), 0644);
    safeUnlink(stateRoot() + "/available.json");
}

static void runInstalledFix() {
    if (!rootDir().isEmpty() || !installedSystem() || ::geteuid() != 0) return;
    const QString fix = QStringLiteral("/usr/local/bin/sabyos-installed-fix");
    if (!QFileInfo(fix).isFile()) return;
    QProcess p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("SABYOS_FIX_FORCE", "1");
    p.setProcessEnvironment(env);
    p.setStandardOutputFile(QProcess::nullDevice());
    p.setStandardErrorFile(QProcess::nullDevice());
    p.start(fix, QStringList());
    if (p.waitForStarted(5000)) p.waitForFinished(300000);
}

static bool requireRoot(const QString &action) {
    if (::geteuid() != 0 && rootDir().isEmpty()) {
        QTextStream err(stderr);
        err << "sabyOS Update needs administrator rights for " << action << ".\n"
            << "Run it again with sudo or pkexec (the sabyOS Update app does this for you).\n";
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Check
// ---------------------------------------------------------------------------
struct CheckResult {
    QJsonObject info;
};

static QJsonObject checkInfo(const QString &channelOverride, int *rc) {
    *rc = 0;
    const QString channel = selectedChannel(channelOverride);
    const QString url = manifestUrl(channel);
    const QJsonObject manifest = loadManifest(url);
    const QVector<Entry> entries = resolveEntries(manifest, url);
    const QString local = currentVersion();
    QString remote = jvalToString(manifest.value("version")).trimmed();
    const int cmp = compareVersions(remote, local);
    int missingFiles = 0;
    int outdatedFiles = 0;
    for (const Entry &e : entries) {
        if (!QFileInfo(rootPath(e.path)).isFile()) {
            ++missingFiles;
            continue;
        }
        if (!localMatches(e)) ++outdatedFiles;
    }
    const QStringList lockFixes = lockScreenFixNames();
    const bool repairAvailable = (cmp == 0) && (missingFiles > 0 || lockScreenPermsNeedFix());
    QString status;
    if (cmp > 0) status = "update_available";
    else if (repairAvailable) status = "repair_available";
    else if (cmp == 0) status = "up_to_date";
    else status = "newer_than_channel";
    QJsonArray missed;
    if (cmp > 0)
        for (const QString &v : intermediateVersions(local, remote)) missed.append(v);
    QJsonArray fixes;
    for (const QString &f : lockFixes) fixes.append(f);
    QJsonObject info;
    info.insert("ok", true);
    info.insert("installed", local);
    info.insert("channel", channel);
    info.insert("channels", QJsonArray{"stable", "beta"});
    info.insert("latest", remote);
    info.insert("available", cmp > 0 || repairAvailable);
    info.insert("up_to_date", cmp <= 0 && !repairAvailable);
    info.insert("status", status);
    info.insert("comparison", cmp);
    info.insert("released", jvalToString(manifest.value("released")));
    info.insert("codename", jvalToString(manifest.value("codename")));
    QString notes = jvalToString(manifest.value("notes")).trimmed();
    info.insert("notes", notes);
    info.insert("files", entries.size());
    info.insert("missing_files", missingFiles);
    info.insert("outdated_files", outdatedFiles);
    info.insert("repair_files", cmp == 0 ? missingFiles : 0);
    info.insert("repair_available", repairAvailable);
    info.insert("repair_fixes", fixes);
    info.insert("missed_versions", missed);
    QJsonArray hist;
    loadHistory(&hist);
    info.insert("installed_updates", installedVersionList(hist));
    QJsonArray rb;
    for (const QString &o : rollbackOptionsFrom(hist)) rb.append(o);
    info.insert("rollback_to", rb);
    QJsonObject pending;
    if (loadPending(&pending)) info.insert("pending", pending);
    else info.insert("pending", QJsonValue::Null);
    info.insert("staged_updater", stagedUpdaterReady());
    info.insert("installed_system", installedSystem());
    info.insert("last_result", loadLastResult());
    return info;
}

static int doCheck(bool quiet, const QString &channelOverride, bool asJson) {
    QJsonObject info;
    int rc = 0;
    try {
        info = checkInfo(channelOverride, &rc);
    } catch (const UError &e) {
        if (asJson) {
            QJsonObject o;
            o.insert("ok", false);
            o.insert("error", e.msg);
            QTextStream(stdout) << QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)) << "\n";
        } else if (!quiet) {
            QTextStream(stderr) << e.msg << "\n";
        }
        return 2;
    }
    if (asJson) {
        QTextStream(stdout) << QString::fromUtf8(QJsonDocument(info).toJson(QJsonDocument::Compact)) << "\n";
        return 0;
    }
    QTextStream out(stdout);
    const QString local = info.value("installed").toString();
    const QString remote = info.value("latest").toString();
    const QString channel = info.value("channel").toString();
    const QString status = info.value("status").toString();
    const bool available = info.value("available").toBool();
    const bool repair = status == "repair_available";
    if (!available) {
        if (!quiet) {
            out << "Installed: " << local << "\n";
            out << "Latest:    " << remote << " (" << channel << " channel)\n";
            if (status == "newer_than_channel") {
                out << "Your sabyOS " << local << " is newer than the " << channel
                    << " channel (" << remote << "). No update is needed.\n";
            } else {
                out << "sabyOS " << local << " is the latest version on the " << channel
                    << " channel. All old update files and fixes are installed. No update is needed.\n";
            }
        }
        return 0;
    }
    if (quiet) {
        if (repair) {
            out << "sabyOS " << local << " needs an old update repair ("
                << info.value("repair_files").toInt() << " missing files).\n";
        } else {
            out << "sabyOS " << remote << " is available on the " << channel
                << " channel (installed: " << local << ").\n";
        }
        return 0;
    }
    out << "Installed: " << local << "\n";
    out << "Latest:    " << remote << " (" << channel << " channel)\n";
    if (repair) {
        out << "Old update repair is available for sabyOS " << local << ".\n";
        const int missingFiles = info.value("repair_files").toInt();
        if (missingFiles > 0)
            out << "Files from old updates that were not installed: " << missingFiles << "\n";
        const QJsonArray fixes = info.value("repair_fixes").toArray();
        if (!fixes.isEmpty()) {
            out << "Old update fixes to apply:\n";
            for (const QJsonValue &v : fixes) out << "  " << v.toString() << "\n";
        }
        out << "The updater installs these missing files and fixes from old updates.\n";
        out << "Existing files and your settings are kept.\n";
    } else {
        out << "Update " << remote << " is available on the " << channel
            << " channel (you have " << local << ").\n";
        const QJsonArray missed = info.value("missed_versions").toArray();
        if (!missed.isEmpty()) {
            QStringList versions;
            for (const QJsonValue &v : missed) versions.append(v.toString());
            out << "Old updates not installed: " << versions.join(", ") << "\n";
            out << "sabyOS " << remote << " includes them and installs them with this update.\n";
        }
        if (info.value("missing_files").toInt() > 0)
            out << "Files from old updates that are not on disk: "
                << info.value("missing_files").toInt() << "\n";
    }
    if (!info.value("released").toString().isEmpty())
        out << "Release date: " << info.value("released").toString() << "\n";
    const QString notes = info.value("notes").toString();
    if (!notes.isEmpty()) {
        out << "\nWhat is new:\n";
        for (const QString &line : notes.split('\n')) out << "  " << line << "\n";
    }
    out << "\n";
    if (info.value("pending").isObject())
        out << "This update is already downloaded. Restart to install it with: sabyos-update --restart\n";
    else if (info.value("staged_updater").toBool()) {
        out << (repair ? "Download the repair with: sabyos-update --stage\n"
                       : "Download it with: sabyos-update --stage\n");
        out << "Then restart to install it in the small updater screen.\n";
    } else {
        out << (repair ? "Install the repair with: sabyos-update --apply\n"
                       : "Install it with: sabyos-update --apply\n");
    }
    if (!info.value("rollback_to").toArray().isEmpty())
        out << "You can uninstall it later with: sudo sabyos-update --uninstall-last\n";
    out << "Or open the sabyOS Update app from the Start menu.\n";
    return 0;
}

static int doSetChannel(const QString &rawChannel) {
    QString channel;
    if (!validChannelName(rawChannel, &channel)) {
        QTextStream(stderr) << "Unknown channel: " << rawChannel
                            << " (use stable or beta)\n";
        return 1;
    }
    if (!requireRoot("changing the update channel")) return 1;
    writeChannel(channel);
    QTextStream out(stdout);
    if (channel == "beta")
        out << "sabyOS update channel set to beta. Beta receives hotfixes and test updates before stable.\n";
    else
        out << "sabyOS update channel set to stable. Stable receives tested releases.\n";
    return 0;
}

// ---------------------------------------------------------------------------
// Apply
// ---------------------------------------------------------------------------
static QString snapshotTimestamp() {
    const QDateTime now = QDateTime::currentDateTime();
    return now.toString(QStringLiteral("yyyyMMdd-HHmmss"));
}

static QString makeSnapId(const QString &local) {
    QString safe = local;
    static const QRegularExpression re(QStringLiteral("[^A-Za-z0-9._-]"));
    safe.replace(re, "_");
    return snapshotTimestamp() + "-" + safe;
}

static int doApply(const QString &channelOverride) {
    if (!requireRoot("installing an update")) return 1;
    const QString channel = selectedChannel(channelOverride);
    const QString url = manifestUrl(channel);
    QJsonObject manifest;
    QVector<Entry> entries;
    try {
        manifest = loadManifest(url);
        entries = resolveEntries(manifest, url);
    } catch (const UError &e) {
        QTextStream(stderr) << e.msg << "\n";
        return 2;
    }
    QTextStream out(stdout);
    const QString local = currentVersion();
    const QString remote = jvalToString(manifest.value("version")).trimmed();
    const int cmp = compareVersions(remote, local);
    if (cmp < 0) {
        out << "Your sabyOS " << local << " is newer than the " << channel
            << " channel (" << remote << "). No update is needed.\n";
        return 0;
    }
    if (entries.isEmpty()) {
        QTextStream(stderr) << "This update has no files to install.\n";
        return 1;
    }
    QVector<Entry> missing;
    for (const Entry &e : entries)
        if (!QFileInfo(rootPath(e.path)).isFile()) missing.append(e);
    const QStringList lockFixes = lockScreenFixNames();
    const bool repairOnly = (cmp == 0);
    QVector<Entry> needed;
    if (repairOnly) {
        needed = missing;
        if (needed.isEmpty() && lockFixes.isEmpty()) {
            out << "sabyOS " << local << " is the latest version on the " << channel
                << " channel. All old update files and fixes are installed. No update is needed.\n";
            return 0;
        }
    } else {
        for (const Entry &e : entries)
            if (!localMatches(e)) needed.append(e);
    }
    const QStringList missedList = repairOnly ? QStringList() : intermediateVersions(local, remote);
    QJsonArray missedArr;
    for (const QString &v : missedList) missedArr.append(v);
    if (repairOnly) {
        out << "Repairing sabyOS " << local << ": ";
        if (!needed.isEmpty())
            out << needed.size() << " files from old updates are missing";
        if (!needed.isEmpty() && !lockFixes.isEmpty()) out << " and ";
        if (!lockFixes.isEmpty()) out << "old update fixes are not applied";
        out << ".\n";
    } else {
        if (!missedList.isEmpty()) {
            out << "Old updates not installed: " << missedList.join(", ") << "\n";
            out << "sabyOS " << remote << " includes them and installs them with this update.\n";
        }
        if (!missing.isEmpty())
            out << "Files from old updates that are not on disk: " << missing.size() << "\n";
    }
    ensureDir(backupsDir());
    ensureDir(stateRoot());
    QString stage = stateRoot() + "/stage-" + QString::number(QCoreApplication::applicationPid());
    QDir().mkpath(stage);
    QString snapshot;
    bool snapshotCreated = false;
    QJsonArray records;
    QStringList createdDirs;
    bool releaseExisted = false;
    QStringList recordPaths;
    QVector<bool> recordExisted;
    QVector<QString> recordBackup;
    QVector<bool> recordHasMode;
    QVector<int> recordMode;
    QTextStream err(stderr);
    try {
        if (repairOnly)
            out << "Downloading " << needed.size() << " files for the repair from the " << channel << " channel...\n";
        else
            out << "Downloading sabyOS " << remote << " from the " << channel << " channel...\n";
        out.flush();
        QVector<QPair<Entry, QString>> staged;
        for (int i = 0; i < needed.size(); ++i) {
            const Entry &e = needed.at(i);
            const QString destStage = stage + "/file-" + QString("%1").arg(i, 4, 10, QChar('0'));
            try {
                fetchToFile(e.url, destStage);
            } catch (const UError &ex) {
                throw UError(QStringLiteral("Download failed for %1: %2").arg(e.path, ex.msg));
            }
            bool ok = false;
            const QString actual = sha256File(destStage, &ok);
            if (!ok || actual != e.sha256)
                throw UError(QStringLiteral("Checksum mismatch for %1").arg(e.path));
            staged.append(qMakePair(e, destStage));
        }
        const QString snapId = makeSnapId(local);
        snapshot = backupsDir() + "/" + snapId;
        int suffix = 1;
        while (QFileInfo::exists(snapshot)) {
            ++suffix;
            snapshot = backupsDir() + "/" + snapId + "-" + QString::number(suffix);
        }
        if (!QDir().mkpath(snapshot))
            throw UError(QStringLiteral("Could not create the rollback snapshot folder."));
        snapshotCreated = true;
        const QString release = rootPath("etc/sabyos-release");
        releaseExisted = QFileInfo(release).isFile();
        if (releaseExisted) {
            QString cerr;
            if (!copyFile(release, snapshot + "/release", &cerr)) throw UError(cerr);
        }
        for (const Entry &e : needed) {
            const QString dest = rootPath(e.path);
            const bool existed = QFileInfo(dest).isFile();
            QString backupRel;
            bool hasMode = false;
            int mode = 0;
            if (existed) {
                backupRel = "files/" + e.path;
                const QString backupPath = snapshot + "/" + backupRel;
                ensureDir(QFileInfo(backupPath).absolutePath());
                QString cerr;
                if (!copyFile(dest, backupPath, &cerr)) throw UError(cerr);
                mode = fileMode(dest);
                hasMode = mode >= 0;
            }
            recordPaths.append(e.path);
            recordExisted.append(existed);
            recordBackup.append(backupRel);
            recordHasMode.append(hasMode);
            recordMode.append(mode);
            QJsonObject rec;
            rec.insert("path", e.path);
            rec.insert("existed", existed);
            rec.insert("backup", backupRel);
            rec.insert("mode", modeToJson(hasMode, mode));
            records.append(rec);
        }
        for (const Entry &e : needed) {
            for (const QString &d : missingRelDirs(e.path))
                if (!createdDirs.contains(d)) createdDirs.append(d);
        }
        QJsonArray createdArr;
        for (const QString &d : createdDirs) createdArr.append(d);
        QJsonObject meta;
        meta.insert("id", QFileInfo(snapshot).fileName());
        meta.insert("from_version", local);
        meta.insert("to_version", remote);
        meta.insert("channel", channel);
        meta.insert("timestamp", isoNow());
        meta.insert("notes", jvalToString(manifest.value("notes")).trimmed());
        meta.insert("release_existed", releaseExisted);
        meta.insert("created_dirs", createdArr);
        meta.insert("files", records);
        if (repairOnly) meta.insert("repair", true);
        if (!atomicWrite(snapshot + "/meta.json",
                         QJsonDocument(meta).toJson(QJsonDocument::Indented), 0644))
            throw UError(QStringLiteral("Could not write the rollback record."));
        if (repairOnly)
            out << "Installing old update files for sabyOS " << remote << "...\n";
        else
            out << "Installing sabyOS " << remote << " over " << local << "...\n";
        out.flush();
        for (const auto &pair : staged) {
            const Entry &e = pair.first;
            const QString stagedFile = pair.second;
            const QString dest = rootPath(e.path);
            ensureDir(QFileInfo(dest).absolutePath());
            const int oldMode = QFileInfo(dest).isFile() ? fileMode(dest) : -1;
            const QString dir = QFileInfo(dest).absolutePath();
            QString tmpl = dir + "/.sabyos-update-XXXXXX";
            QByteArray t = QFile::encodeName(tmpl);
            int fd = ::mkstemp(t.data());
            const QString tmp = QFile::decodeName(t);
            if (fd >= 0) ::close(fd);
            else throw UError(QStringLiteral("Could not create a temporary file for %1").arg(e.path));
            QString cerr;
            if (!copyFile(stagedFile, tmp, &cerr)) {
                safeUnlink(tmp);
                throw UError(cerr);
            }
            int mode = 0644;
            if (e.hasMode) mode = e.mode;
            else if (oldMode >= 0) mode = oldMode;
            ::chmod(QFile::encodeName(tmp).constData(), mode);
            if (::rename(QFile::encodeName(tmp).constData(),
                         QFile::encodeName(dest).constData()) != 0) {
                safeUnlink(tmp);
                throw UError(QStringLiteral("Could not install %1").arg(e.path));
            }
            out << "  updated " << e.path << "\n";
        }
        setReleaseVersion(remote, jvalToString(manifest.value("codename")));
        QJsonArray history;
        loadHistory(&history);
        QJsonObject hrec;
        hrec.insert("id", QFileInfo(snapshot).fileName());
        hrec.insert("from_version", local);
        hrec.insert("to_version", remote);
        hrec.insert("channel", channel);
        hrec.insert("timestamp", meta.value("timestamp"));
        if (repairOnly) hrec.insert("repair", true);
        if (!missedArr.isEmpty()) hrec.insert("missed_versions", missedArr);
        history.append(hrec);
        saveHistory(history);
        enforceLockScreenPerms();
        runInstalledFix();
        appendLedger(remote, channel, local, repairOnly, missedArr);
        if (repairOnly)
            out << "sabyOS " << remote << " repair finished. Reboot to be sure every change is active.\n";
        else
            out << "sabyOS " << remote << " is installed. Reboot to be sure every change is active.\n";
        out << "To uninstall this update later: sudo sabyos-update --uninstall-last\n";
        out << "(or sudo sabyos-update --rollback)\n";
        liveNote();
        QDir(stage).removeRecursively();
        return 0;
    } catch (const std::exception &ex) {
        QString msg = QString::fromUtf8(ex.what());
        if (snapshotCreated && QDir(snapshot).exists()) {
            try {
                QJsonObject rec;
                rec.insert("files", records);
                rec.insert("release_existed", releaseExisted);
                QJsonArray createdArr;
                for (const QString &d : createdDirs) createdArr.append(d);
                rec.insert("created_dirs", createdArr);
                Summary sum;
                restoreRecord(snapshot, rec, sum);
            } catch (...) {}
            QDir(snapshot).removeRecursively();
        }
        QDir(stage).removeRecursively();
        err << "Update failed: " << msg << "\n";
        err << "No sabyOS update changes were kept.\n";
        return 1;
    } catch (const UError &ex) {
        if (snapshotCreated && QDir(snapshot).exists()) {
            try {
                QJsonObject rec;
                rec.insert("files", records);
                rec.insert("release_existed", releaseExisted);
                QJsonArray createdArr;
                for (const QString &d : createdDirs) createdArr.append(d);
                rec.insert("created_dirs", createdArr);
                Summary sum;
                restoreRecord(snapshot, rec, sum);
            } catch (...) {}
            QDir(snapshot).removeRecursively();
        }
        QDir(stage).removeRecursively();
        err << "Update failed: " << ex.msg << "\n";
        err << "No sabyOS update changes were kept.\n";
        return 1;
    }
}

// ---------------------------------------------------------------------------
// Stage / apply-staged
// ---------------------------------------------------------------------------
static void clearStaged() {
    QDir d(stagedDir());
    if (d.exists()) d.removeRecursively();
}

static bool pendingFilesValid(const QJsonObject &pending) {
    if (jvalToString(pending.value("version")).isEmpty()) return false;
    if (!pending.value("files").isArray()) return false;
    const QString base = stagedDir();
    for (const QJsonValue &fv : pending.value("files").toArray()) {
        if (!fv.isObject()) return false;
        const QJsonObject item = fv.toObject();
        const QString rel = validRel(jvalToString(item.value("path")));
        const QString stagedRel = validRel(jvalToString(item.value("staged")));
        if (rel.isEmpty() || stagedRel.isEmpty()) return false;
        const QString path = base + "/" + stagedRel;
        if (!QFileInfo(path).isFile()) return false;
        bool ok = false;
        const QString sha = sha256File(path, &ok);
        if (!ok || sha != jvalToString(item.value("sha256")).toLower()) return false;
    }
    return true;
}

static int doStage(const QString &channelOverride) {
    if (!requireRoot("downloading an update")) return 1;
    if (!stagedUpdaterReady()) {
        QTextStream(stderr) << "This system does not have the boot updater yet. "
                               "Use sabyos-update --apply to install this update now.\n";
        return 1;
    }
    const QString channel = selectedChannel(channelOverride);
    const QString url = manifestUrl(channel);
    QJsonObject manifest;
    QVector<Entry> entries;
    try {
        manifest = loadManifest(url);
        entries = resolveEntries(manifest, url);
    } catch (const UError &e) {
        QTextStream(stderr) << e.msg << "\n";
        return 2;
    }
    QTextStream out(stdout), err(stderr);
    const QString local = currentVersion();
    const QString remote = jvalToString(manifest.value("version")).trimmed();
    const int cmp = compareVersions(remote, local);
    if (cmp < 0) {
        clearStaged();
        out << "Your sabyOS " << local << " is newer than the " << channel
            << " channel (" << remote << "). No update is needed.\n";
        return 0;
    }
    if (entries.isEmpty()) {
        err << "This update has no files to install.\n";
        return 1;
    }
    QVector<Entry> missing;
    for (const Entry &e : entries)
        if (!QFileInfo(rootPath(e.path)).isFile()) missing.append(e);
    const QStringList lockFixes = lockScreenFixNames();
    const bool repairOnly = (cmp == 0);
    if (repairOnly && missing.isEmpty() && lockFixes.isEmpty()) {
        clearStaged();
        out << "sabyOS " << local << " is the latest version on the " << channel
            << " channel. All old update files and fixes are installed. No update is needed.\n";
        return 0;
    }
    const QStringList missedList = repairOnly ? QStringList() : intermediateVersions(local, remote);
    QJsonArray missedArr;
    for (const QString &v : missedList) missedArr.append(v);
    QJsonObject pending;
    if (loadPending(&pending) && jvalToString(pending.value("version")) == remote
        && jvalToString(pending.value("channel")) == channel && pendingFilesValid(pending)) {
        ensureBootServiceEnabled();
        if (repairOnly)
            out << "Repair for sabyOS " << remote << " is already downloaded and ready. Restart to install it.\n";
        else
            out << "sabyOS " << remote << " is already downloaded and ready. Restart to install it.\n";
        return 0;
    }
    clearStaged();
    QDir().mkpath(stagedDir());
    try {
        if (repairOnly)
            out << "Downloading repair for sabyOS " << remote << " from the " << channel << " channel...\n";
        else
            out << "Downloading sabyOS " << remote << " from the " << channel << " channel...\n";
        if (!missedList.isEmpty())
            out << "Old updates not installed: " << missedList.join(", ") << "\n";
        out.flush();
        QJsonArray files;
        int index = 0;
        const QVector<Entry> toStage = repairOnly ? missing : entries;
        for (const Entry &e : toStage) {
            if (!repairOnly && localMatches(e)) continue;
            const QString stagedRel = QString("files/file-%1").arg(index, 4, 10, QChar('0'));
            ++index;
            const QString dest = stagedDir() + "/" + stagedRel;
            ensureDir(QFileInfo(dest).absolutePath());
            try {
                fetchToFile(e.url, dest);
            } catch (const UError &ex) {
                throw UError(QStringLiteral("Download failed for %1: %2").arg(e.path, ex.msg));
            }
            bool ok = false;
            const QString actual = sha256File(dest, &ok);
            if (!ok || actual != e.sha256)
                throw UError(QStringLiteral("Checksum mismatch for %1").arg(e.path));
            QJsonObject item;
            item.insert("path", e.path);
            item.insert("staged", stagedRel);
            item.insert("sha256", e.sha256);
            item.insert("mode", modeToJson(e.hasMode, e.mode));
            files.append(item);
        }
        QJsonObject newPending;
        newPending.insert("version", remote);
        newPending.insert("channel", channel);
        newPending.insert("from_version", local);
        newPending.insert("codename", jvalToString(manifest.value("codename")));
        newPending.insert("notes", jvalToString(manifest.value("notes")).trimmed());
        newPending.insert("released", jvalToString(manifest.value("released")));
        newPending.insert("created", isoNow());
        newPending.insert("repair", repairOnly);
        if (!missedArr.isEmpty()) newPending.insert("missed_versions", missedArr);
        newPending.insert("files", files);
        if (!atomicWrite(pendingFile(), QJsonDocument(newPending).toJson(QJsonDocument::Indented), 0644))
            throw UError(QStringLiteral("Could not write the downloaded update state."));
        ensureBootServiceEnabled();
        if (repairOnly) {
            out << "Downloaded old update repair for sabyOS " << remote << " (" << files.size() << " files";
            if (!lockFixes.isEmpty()) out << ", plus old update fixes";
            out << ").\n";
            out << "Restart to install it in the sabyOS updater screen:\n";
        } else {
            out << "Downloaded sabyOS " << remote << " (" << files.size() << " changed files).\n";
            out << "Restart to install it in the sabyOS updater screen:\n";
        }
        out << "  sabyos-update --restart\n";
        return 0;
    } catch (const UError &ex) {
        clearStaged();
        err << "Download failed: " << ex.msg << "\n";
        return 1;
    }
}

static int doApplyStaged() {
    if (!requireRoot("installing the downloaded update")) return 1;
    QJsonObject pending;
    if (!loadPending(&pending)) {
        QTextStream(stdout) << "No downloaded update is waiting.\n";
        return 0;
    }
    QTextStream out(stdout), err(stderr);
    const QString local = currentVersion();
    const QString remote = jvalToString(pending.value("version")).trimmed();
    QString channel = jvalToString(pending.value("channel"));
    if (channel.isEmpty()) channel = selectedChannel(QString());
    const QString now = isoNow();
    if (!pendingFilesValid(pending)) {
        clearStaged();
        QJsonObject result;
        result.insert("ok", false);
        result.insert("version", remote);
        result.insert("error", "The downloaded update files are missing or damaged.");
        result.insert("timestamp", now);
        writeLastResult(result);
        err << "Downloaded update files are missing or damaged. The update was not installed.\n";
        return 1;
    }
    const int cmp = compareVersions(remote, local);
    if (cmp < 0) {
        clearStaged();
        out << "sabyOS " << local << " is newer than the downloaded update (" << remote << ").\n";
        return 0;
    }
    const bool repairOnly = (cmp == 0);
    const QString base = stagedDir();
    struct StagedItem {
        Entry entry;
        QString file;
    };
    QVector<StagedItem> staged;
    for (const QJsonValue &fv : pending.value("files").toArray()) {
        const QJsonObject item = fv.toObject();
        StagedItem si;
        si.entry.path = jvalToString(item.value("path"));
        si.entry.sha256 = jvalToString(item.value("sha256"));
        if (item.contains("mode") && !item.value("mode").isNull() && !item.value("mode").isUndefined()) {
            si.entry.hasMode = true;
            si.entry.mode = item.value("mode").isString()
                ? item.value("mode").toString().toInt(nullptr, 8)
                : int(item.value("mode").toDouble());
        }
        si.file = base + "/" + jvalToString(item.value("staged"));
        staged.append(si);
    }
    if (repairOnly) {
        // A repair only puts back files that are missing from disk. Existing
        // files can hold user settings (theme, channel, fingerprint PAM).
        QVector<StagedItem> missing;
        for (const StagedItem &si : staged)
            if (!QFileInfo(rootPath(si.entry.path)).isFile()) missing.append(si);
        staged = missing;
        if (staged.isEmpty() && lockScreenFixNames().isEmpty()) {
            clearStaged();
            out << "sabyOS " << local << " is already installed. All old update files and fixes are present.\n";
            return 0;
        }
    }
    const QString snapId = makeSnapId(local);
    ensureDir(backupsDir());
    QString snapshot = backupsDir() + "/" + snapId;
    int suffix = 1;
    while (QFileInfo::exists(snapshot)) {
        ++suffix;
        snapshot = backupsDir() + "/" + snapId + "-" + QString::number(suffix);
    }
    bool snapshotCreated = false;
    QJsonArray records;
    QStringList createdDirs;
    const QString release = rootPath("etc/sabyos-release");
    const bool releaseExisted = QFileInfo(release).isFile();
    QJsonObject result;
    result.insert("ok", false);
    result.insert("version", remote);
    result.insert("from_version", local);
    result.insert("channel", channel);
    result.insert("timestamp", now);
    try {
        if (!QDir().mkpath(snapshot))
            throw UError(QStringLiteral("Could not create the rollback snapshot folder."));
        snapshotCreated = true;
        if (releaseExisted) {
            QString cerr;
            if (!copyFile(release, snapshot + "/release", &cerr)) throw UError(cerr);
        }
        for (const StagedItem &si : staged) {
            const Entry &e = si.entry;
            const QString dest = rootPath(e.path);
            const bool existed = QFileInfo(dest).isFile();
            QString backupRel;
            bool hasMode = false;
            int mode = 0;
            if (existed) {
                backupRel = "files/" + e.path;
                const QString backupPath = snapshot + "/" + backupRel;
                ensureDir(QFileInfo(backupPath).absolutePath());
                QString cerr;
                if (!copyFile(dest, backupPath, &cerr)) throw UError(cerr);
                mode = fileMode(dest);
                hasMode = mode >= 0;
            }
            QJsonObject rec;
            rec.insert("path", e.path);
            rec.insert("existed", existed);
            rec.insert("backup", backupRel);
            rec.insert("mode", modeToJson(hasMode, mode));
            records.append(rec);
        }
        for (const StagedItem &si : staged) {
            for (const QString &d : missingRelDirs(si.entry.path))
                if (!createdDirs.contains(d)) createdDirs.append(d);
        }
        QJsonArray createdArr;
        for (const QString &d : createdDirs) createdArr.append(d);
        QJsonObject meta;
        meta.insert("id", QFileInfo(snapshot).fileName());
        meta.insert("from_version", local);
        meta.insert("to_version", remote);
        meta.insert("channel", channel);
        meta.insert("timestamp", now);
        meta.insert("notes", jvalToString(pending.value("notes")).trimmed());
        meta.insert("release_existed", releaseExisted);
        meta.insert("created_dirs", createdArr);
        meta.insert("files", records);
        if (repairOnly) meta.insert("repair", true);
        if (!atomicWrite(snapshot + "/meta.json",
                         QJsonDocument(meta).toJson(QJsonDocument::Indented), 0644))
            throw UError(QStringLiteral("Could not write the rollback record."));
        if (repairOnly)
            out << "Installing old update files for sabyOS " << remote << "...\n";
        else
            out << "Installing sabyOS " << remote << " over " << local << "...\n";
        out.flush();
        for (const StagedItem &si : staged) {
            const Entry &e = si.entry;
            const QString dest = rootPath(e.path);
            ensureDir(QFileInfo(dest).absolutePath());
            const int oldMode = QFileInfo(dest).isFile() ? fileMode(dest) : -1;
            if (QFileInfo(dest).isFile()) {
                bool ok = false;
                if (sha256File(dest, &ok) == e.sha256 && ok) continue;
            }
            const QString dir = QFileInfo(dest).absolutePath();
            QString tmpl = dir + "/.sabyos-update-XXXXXX";
            QByteArray t = QFile::encodeName(tmpl);
            int fd = ::mkstemp(t.data());
            const QString tmp = QFile::decodeName(t);
            if (fd >= 0) ::close(fd);
            else throw UError(QStringLiteral("Could not create a temporary file for %1").arg(e.path));
            QString cerr;
            if (!copyFile(si.file, tmp, &cerr)) {
                safeUnlink(tmp);
                throw UError(cerr);
            }
            int mode = 0644;
            if (e.hasMode) mode = e.mode;
            else if (oldMode >= 0) mode = oldMode;
            ::chmod(QFile::encodeName(tmp).constData(), mode);
            if (::rename(QFile::encodeName(tmp).constData(),
                         QFile::encodeName(dest).constData()) != 0) {
                safeUnlink(tmp);
                throw UError(QStringLiteral("Could not install %1").arg(e.path));
            }
            out << "  updated " << e.path << "\n";
        }
        setReleaseVersion(remote, jvalToString(pending.value("codename")));
        QJsonArray history;
        loadHistory(&history);
        QJsonObject hrec;
        hrec.insert("id", QFileInfo(snapshot).fileName());
        hrec.insert("from_version", local);
        hrec.insert("to_version", remote);
        hrec.insert("channel", channel);
        hrec.insert("timestamp", meta.value("timestamp"));
        if (repairOnly) hrec.insert("repair", true);
        const QJsonArray missedArr = pending.value("missed_versions").toArray();
        if (!missedArr.isEmpty()) hrec.insert("missed_versions", missedArr);
        history.append(hrec);
        saveHistory(history);
        enforceLockScreenPerms();
        runInstalledFix();
        appendLedger(remote, channel, local, repairOnly, missedArr);
        clearStaged();
        result.insert("ok", true);
        result.insert("installed", remote);
        if (repairOnly) result.insert("repair", true);
        writeLastResult(result);
        out << (repairOnly ? QStringLiteral("sabyOS %1 repair finished.\n").arg(remote)
                           : QStringLiteral("sabyOS %1 is installed.\n").arg(remote));
        return 0;
    } catch (const UError &ex) {
        if (snapshotCreated && QDir(snapshot).exists()) {
            try {
                QJsonObject rec;
                rec.insert("files", records);
                rec.insert("release_existed", releaseExisted);
                QJsonArray createdArr;
                for (const QString &d : createdDirs) createdArr.append(d);
                rec.insert("created_dirs", createdArr);
                Summary sum;
                restoreRecord(snapshot, rec, sum);
            } catch (...) {}
            QDir(snapshot).removeRecursively();
        }
        clearStaged();
        result.insert("error", ex.msg);
        writeLastResult(result);
        err << "Update failed: " << ex.msg << "\n";
        err << "The old sabyOS files were put back.\n";
        return 1;
    }
}

// ---------------------------------------------------------------------------
// Restart
// ---------------------------------------------------------------------------
static int doRestart() {
    if (!requireRoot("restarting to install an update")) return 1;
    QJsonObject pending;
    if (!loadPending(&pending)) {
        QTextStream(stderr) << "No downloaded update is waiting. Download one first.\n";
        return 1;
    }
    QString version = jvalToString(pending.value("version"));
    if (version.isEmpty()) version = "the update";
    QTextStream out(stdout);
    out << "Restarting to install sabyOS " << version << "...\n";
    out.flush();
    const QString cmd = envStr("SABYOS_REBOOT_CMD").trimmed();
    QStringList argv;
    if (cmd.isEmpty()) argv << "systemctl" << "reboot";
    else argv = cmd.split(' ', Qt::SkipEmptyParts);
    QProcess p;
    p.setProcessChannelMode(QProcess::ForwardedChannels);
    p.start(argv.first(), argv.mid(1));
    if (!p.waitForStarted(10000)) {
        QTextStream(stderr) << "Could not restart: " << p.errorString() << "\n";
        return 1;
    }
    p.waitForFinished(-1);
    if (p.exitStatus() != QProcess::NormalExit) {
        QTextStream(stderr) << "Could not restart.\n";
        return 1;
    }
    return p.exitCode() == 0 ? 0 : 1;
}

// ---------------------------------------------------------------------------
// Rollback
// ---------------------------------------------------------------------------
static int doRollback(const QString &targetIn) {
    if (!requireRoot("rolling back an update")) return 1;
    QJsonArray history;
    loadHistory(&history);
    QTextStream out(stdout), err(stderr);
    if (history.isEmpty()) {
        err << "There is no saved rollback snapshot.\n";
        return 1;
    }
    const QString current = currentVersion();
    const QString target = targetIn.trimmed();
    int start = 0;
    QString expected;
    if (target.isEmpty() || target.toLower() == "last" || target.toLower() == "previous") {
        start = history.size() - 1;
        expected = jvalToString(history.at(history.size() - 1).toObject().value("from_version"));
    } else {
        if (target == current) {
            out << "sabyOS " << current << " is already installed.\n";
            return 0;
        }
        int found = -1;
        for (int i = 0; i < history.size(); ++i) {
            if (jvalToString(history.at(i).toObject().value("from_version")) == target) {
                found = i;
                break;
            }
        }
        if (found < 0) {
            const QStringList options = rollbackOptionsFrom(history);
            err << "Cannot roll back to " << target << ". Saved rollback versions: "
                << (options.isEmpty() ? QStringLiteral("none") : options.join(", ")) << "\n";
            return 1;
        }
        start = found;
        expected = target;
    }
    struct Prepared {
        QJsonObject record;
        QString snapshot;
        QJsonObject meta;
    };
    QVector<Prepared> prepared;
    try {
        for (int i = start; i < history.size(); ++i) {
            const QJsonObject record = history.at(i).toObject();
            const QString snapId = jvalToString(record.value("id"));
            const QString snapshot = backupsDir() + "/" + snapId;
            const QString metaPath = snapshot + "/meta.json";
            if (snapId.isEmpty() || !QFileInfo(metaPath).isFile())
                throw UError(QStringLiteral("Snapshot %1 is missing").arg(snapId));
            QByteArray mb;
            QString rerr;
            if (!readFileBytes(metaPath, &mb))
                throw UError(QStringLiteral("Snapshot %1 is missing").arg(snapId));
            QJsonParseError pe;
            const QJsonDocument doc = QJsonDocument::fromJson(mb, &pe);
            if (pe.error != QJsonParseError::NoError || !doc.isObject())
                throw UError(QStringLiteral("Snapshot %1 is missing").arg(snapId));
            const QJsonObject meta = doc.object();
            for (const QJsonValue &fv : meta.value("files").toArray()) {
                const QJsonObject item = fv.toObject();
                if (item.value("existed").toBool()) {
                    const QString backup = snapshot + "/" + jvalToString(item.value("backup"));
                    if (!QFileInfo(backup).isFile())
                        throw UError(QStringLiteral("Backup file is missing for %1")
                                         .arg(jvalToString(item.value("path"))));
                }
            }
            if (meta.value("release_existed").toBool() && !QFileInfo(snapshot + "/release").isFile())
                throw UError(QStringLiteral("Snapshot %1 has no release backup").arg(snapId));
            Prepared p;
            p.record = record;
            p.snapshot = snapshot;
            p.meta = meta;
            prepared.append(p);
        }
        out << "Uninstalling sabyOS " << current << " and going back to " << expected << "...\n";
        out.flush();
        Summary summary;
        for (int i = prepared.size() - 1; i >= 0; --i) {
            Summary part;
            restoreRecord(prepared.at(i).snapshot, prepared.at(i).meta, part);
            mergeSummary(summary, part);
            out << "  restored state before "
                << jvalToString(prepared.at(i).record.value("to_version")) << " (from "
                << jvalToString(prepared.at(i).record.value("from_version")) << ")\n";
        }
        QJsonArray keep;
        for (int i = 0; i < start; ++i) keep.append(history.at(i));
        saveHistory(keep);
        QString line = QStringLiteral("  restored %1 files, removed %2 files added by the update")
                           .arg(summary.restored).arg(summary.removed);
        if (summary.removedDirs)
            line += QStringLiteral(", removed %1 empty folders").arg(summary.removedDirs);
        out << line << ".\n";
        if (!summary.keptImportant.isEmpty()) {
            QString shown = summary.keptImportant.mid(0, 5).join(", ");
            if (summary.keptImportant.size() > 5) shown += ", ...";
            out << "  kept " << summary.keptImportant.size() << " important files: " << shown << "\n";
        }
        out << "sabyOS " << expected << " is restored. Reboot to be sure every change is reversed.\n";
        return 0;
    } catch (const UError &e) {
        err << "Rollback failed: " << e.msg << "\n";
        err << "The rollback history was not changed. You can try again.\n";
        return 1;
    }
}

// ---------------------------------------------------------------------------
// History / backups
// ---------------------------------------------------------------------------
static int doHistory(bool asJson) {
    QJsonArray history;
    loadHistory(&history);
    const qint64 size = backupsSize();
    QTextStream out(stdout);
    if (asJson) {
        QJsonObject o;
        o.insert("installed", currentVersion());
        o.insert("channel", selectedChannel(QString()));
        o.insert("history", history);
        QJsonArray rb;
        for (const QString &s : rollbackOptionsFrom(history)) rb.append(s);
        o.insert("rollback_to", rb);
        o.insert("backup_count", history.size());
        o.insert("backup_bytes", double(size));
        out << QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)) << "\n";
        return 0;
    }
    out << "sabyOS " << currentVersion() << " (channel: " << selectedChannel(QString()) << ")\n";
    if (history.isEmpty()) {
        out << "No rollback snapshots yet.\n";
        return 0;
    }
    out << "Rollback snapshots (newest first):\n";
    for (int i = history.size() - 1; i >= 0; --i) {
        const QJsonObject r = history.at(i).toObject();
        out << "  " << jvalToString(r.value("from_version")) << " -> "
            << jvalToString(r.value("to_version")) << "  ["
            << jvalToString(r.value("channel")) << "]  "
            << jvalToString(r.value("timestamp")) << "  (id "
            << jvalToString(r.value("id")) << ")\n";
    }
    out << "Saved old versions use " << formatBytes(size) << ".\n";
    out << "Uninstall the last update with: sudo sabyos-update --uninstall-last\n";
    out << "Roll back with: sabyos-update --rollback [VERSION]\n";
    out << "Delete old versions with: sabyos-update --delete-backups\n";
    return 0;
}

static int doDeleteBackups() {
    if (!requireRoot("deleting old versions")) return 1;
    QTextStream out(stdout), err(stderr);
    const QString root = backupsDir();
    const QFileInfo ri(root);
    const bool hadFiles = ri.exists() && !ri.isSymLink() && ri.isDir();
    QJsonArray history;
    loadHistory(&history);
    if (!hadFiles && history.isEmpty()) {
        out << "No saved old versions to delete.\n";
        return 0;
    }
    const qint64 freed = hadFiles ? backupsSize() : 0;
    if (hadFiles) {
        QDir d(root);
        if (!d.removeRecursively()) {
            err << "Could not delete old versions: " << root << "\n";
            return 1;
        }
    }
    saveHistory(QJsonArray());
    out << "Deleted saved old versions and freed " << formatBytes(freed) << ".\n";
    out << "You cannot roll back older updates now.\n";
    return 0;
}

// ---------------------------------------------------------------------------
// Full system update
// ---------------------------------------------------------------------------
static void syncClock() {
    const QString helper = QStringLiteral("/usr/local/bin/sabyos-clock");
    const QFileInfo fi(helper);
    if (!fi.isFile() || !fi.isExecutable()) return;
    QProcess p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("SABYOS_CLOCK_TRIES", "2");
    env.insert("SABYOS_CLOCK_DELAY", "1");
    p.setProcessEnvironment(env);
    p.setProcessChannelMode(QProcess::ForwardedChannels);
    p.start(helper, QStringList{"fix"});
    if (p.waitForStarted(5000)) p.waitForFinished(60000);
}

static int runApt(const QStringList &args, bool hideOutput = false) {
    QProcess p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("DEBIAN_FRONTEND", "noninteractive");
    p.setProcessEnvironment(env);
    if (hideOutput) p.setProcessChannelMode(QProcess::MergedChannels);
    else p.setProcessChannelMode(QProcess::ForwardedChannels);
    p.start("apt-get", args);
    if (!p.waitForStarted(10000)) return 127;
    p.waitForFinished(-1);
    if (p.exitStatus() != QProcess::NormalExit) return 1;
    return p.exitCode();
}

static int doFull() {
    if (!requireRoot("installing system package updates")) return 1;
    QTextStream err(stderr), out(stdout);
    int code = runApt({"update"});
    if (code != 0) {
        err << "Package list update failed. Syncing the computer clock and trying again...\n";
        syncClock();
        code = runApt({"update"}, true);
        if (code != 0) {
            err << "Trying again without the Release file date check...\n";
            code = runApt({"update", "-o", "Acquire::Check-Date=false"}, true);
        }
        if (code != 0) {
            err << "System package update failed.\n";
            return code;
        }
    }
    code = runApt({"-y", "upgrade"});
    if (code != 0) {
        err << "System package update failed.\n";
        return code;
    }
    out << "System package updates are installed.\n";
    return 0;
}

// ---------------------------------------------------------------------------
// Usage / main
// ---------------------------------------------------------------------------
static void usage() {
    QTextStream out(stdout);
    out << "sabyOS Update\n\n"
        << "  sabyos-update --check [--channel stable|beta] [--json]\n"
        << "  sabyos-update --stage [--channel stable|beta]\n"
        << "                                      download an update and verify it\n"
        << "  sabyos-update --restart             restart to install a downloaded update\n"
        << "  sabyos-update --apply-staged        offline install (used at boot)\n"
        << "  sabyos-update --apply [--channel stable|beta]\n"
        << "                                      download and install now (legacy/live)\n"
        << "  sabyos-update --uninstall-last      uninstall the last update (same as --rollback)\n"
        << "  sabyos-update --rollback [VERSION]  undo the last update or go back\n"
        << "  sabyos-update --history [--json]\n"
        << "  sabyos-update --delete-backups         delete saved old versions to free space\n"
        << "  sabyos-update --channel stable|beta    save the update channel\n"
        << "  sabyos-update --set-channel NAME       save the channel (for scripts)\n"
        << "  sabyos-update --full                   install Debian package updates\n\n"
        << "Live USB:\n"
        << "  sabyos-live-persist status             show if the live USB keeps your changes\n"
        << "  sabyos-live-persist setup /dev/sdX1    make a USB partition keep your changes\n"
        << "  Start from the \"keep changes\" boot menu entry. With persistence on, updates\n"
        << "  applied in the live system stay after restart: no new ISO write needed.\n\n"
        << "Channels:\n"
        << "  stable   tested releases for normal users\n"
        << "  beta     hotfixes and test updates first\n\n"
        << "Updates save the old files, so you can uninstall the last update. Uninstall\n"
        << "removes files and empty folders that the update added and the old version\n"
        << "does not need. Your personal files, apps, settings and important system\n"
        << "files are not removed.\n";
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName("sabyOS Update");
    QStringList args;
    for (int i = 1; i < argc; ++i) args.append(QString::fromLocal8Bit(argv[i]));
    const bool quiet = args.contains("--quiet");
    const bool asJson = args.contains("--json");
    QString channelOverride;
    const int chIdx = args.indexOf("--channel");
    if (chIdx >= 0) {
        if (chIdx + 1 >= args.size()) {
            QTextStream(stderr) << "--channel needs stable or beta\n";
            return 1;
        }
        const QString raw = args.at(chIdx + 1);
        if (!validChannelName(raw, &channelOverride)) {
            QTextStream(stderr) << "Unknown channel: " << raw << " (use stable or beta)\n";
            return 1;
        }
        args.removeAt(chIdx + 1);
        args.removeAt(chIdx);
    }
    QStringList actionArgs;
    for (const QString &a : args)
        if (a != "--quiet" && a != "--json") actionArgs.append(a);
    if (actionArgs.contains("--set-channel")) {
        const int idx = actionArgs.indexOf("--set-channel");
        if (idx + 1 >= actionArgs.size()) {
            QTextStream(stderr) << "--set-channel needs stable or beta\n";
            return 1;
        }
        return doSetChannel(actionArgs.at(idx + 1));
    }
    if (actionArgs.contains("--check")) return doCheck(quiet, channelOverride, asJson);
    if (actionArgs.contains("--stage")) return doStage(channelOverride);
    if (actionArgs.contains("--apply-staged")) return doApplyStaged();
    if (actionArgs.contains("--restart")) return doRestart();
    if (actionArgs.contains("--apply")) return doApply(channelOverride);
    if (actionArgs.contains("--uninstall-last")) return doRollback(QString());
    if (actionArgs.contains("--rollback")) {
        const int idx = actionArgs.indexOf("--rollback");
        QString target;
        if (idx + 1 < actionArgs.size() && !actionArgs.at(idx + 1).startsWith('-'))
            target = actionArgs.at(idx + 1);
        return doRollback(target);
    }
    if (actionArgs.contains("--history")) return doHistory(asJson);
    if (actionArgs.contains("--delete-backups")) return doDeleteBackups();
    if (actionArgs.contains("--full")) return doFull();
    if (!channelOverride.isEmpty()) return doSetChannel(channelOverride);
    usage();
    liveNote();
    return 0;
}

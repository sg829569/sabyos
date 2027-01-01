// sabyOS Storage Space - C++ / Qt5 Widgets (no Python)
//
// Works on ext2, ext3 and ext4 partitions.
//   Expand   grows the partition and the filesystem into the free space that
//            comes directly after it. A mounted ext4 partition can grow online.
//   Retract  shrinks the filesystem and the partition to a smaller size.
//            The partition must not be mounted to shrink it. Boot from the live
//            USB in sabyOS Recovery to shrink the system partition.
//
// Usage:
//   sabyos-storage                       open the app (GUI)
//   sabyos-storage --recovery            open the app in recovery mode (full screen)
//   sabyos-storage --list                list partitions and free space
//   sabyos-storage --expand DEVICE [--dry-run]
//   sabyos-storage --shrink DEVICE SIZE_MB [--dry-run]
//   sabyos-storage --screenshot FILE     save a picture of the window
#include <QtWidgets>
#include <QtGui>
#include <QtCore>

#include <algorithm>
#include <cerrno>
#include <functional>
#include <optional>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

static const qint64 MIB = 1024LL * 1024LL;
static const qint64 GIB = 1024LL * MIB;
static const qint64 ALIGN_BYTES = MIB;
static const qint64 MIN_SHRINK_HEADROOM = 256LL * MIB;
static const QStringList SUPPORTED_FS = {"ext2", "ext3", "ext4"};
static const QStringList LIVE_MOUNTS = {"/run/live/medium", "/lib/live/mount/medium",
                                        "/run/live/overlay"};

struct StorageError {
    QString message;
};

static void fail(const QString &message) { throw StorageError{message}; }

// ---------------------------------------------------------------------------
// Theme (same palette as sabyos-settings / winver)
// ---------------------------------------------------------------------------
struct Theme {
    QString id;
    QString iconTheme;
    QHash<QString, QString> c;

    static QString root() { return QString::fromLocal8Bit(qgetenv("SABYOS_ROOT")).trimmed(); }

    static QString normalize(QString value) {
        value = value.trimmed().toLower().replace('_', '-');
        if (value == "dex-pink" || value == "pink" || value == "dexpink" || value == "dex")
            return "dex-pink";
        return "saby-green";
    }

    static QHash<QString, QString> green() {
        QHash<QString, QString> m = {
            {"bg", "#07110c"}, {"side_bg", "#050d09"}, {"card_bg", "#0c1a13"},
            {"card_title", "#d9ffe9"}, {"item_selected_text", "#f4fff9"},
            {"card_border", "#1e4030"}, {"border_soft", "#28513c"},
            {"field_bg", "#0e1e16"}, {"accent", "#2be879"}, {"accent_hover", "#54f294"},
            {"accent_text", "#04110b"}, {"text", "#e8f6ee"}, {"text_bright", "#f2fff8"},
            {"text_sub", "#b9e6cf"}, {"text_muted", "#94bfa8"}, {"text_disabled", "#5d7c6b"},
            {"good", "#7cf2ae"}, {"warn", "#ffd27a"},
            {"button_bg", "#10241a"}, {"button_hover", "#173b2a"},
            {"item_hover", "#0f2118"}, {"item_selected", "#174a33"},
            {"log_bg", "#050d09"}, {"log_text", "#c8efd9"}, {"scroll", "#2a5942"},
        };
        m["bg_header1"] = m["card_bg"];
        m["bg_header2"] = m["side_bg"];
        m["bg_header3"] = m["bg"];
        m["border"] = m["card_border"];
        m["bg_card"] = m["card_bg"];
        m["text_card_title"] = m["card_title"];
        m["button_hover_bg"] = m["button_hover"];
        m["bg_log"] = m["log_bg"];
        m["text_log"] = m["log_text"];
        m["selection_bg"] = m["item_selected"];
        m["border_disabled"] = m["card_border"];
        return m;
    }

    static QHash<QString, QString> pink() {
        QHash<QString, QString> m = {
            {"bg", "#2a0a1f"}, {"side_bg", "#200815"}, {"card_bg", "#3a1028"},
            {"card_title", "#ffd3ea"}, {"item_selected_text", "#fff0f8"},
            {"card_border", "#6b2550"}, {"border_soft", "#7e2f5f"},
            {"field_bg", "#320d23"}, {"accent", "#ff529e"}, {"accent_hover", "#ff78b6"},
            {"accent_text", "#2a0a1f"}, {"text", "#ffe0f2"}, {"text_bright", "#fff0f8"},
            {"text_sub", "#f5bbd8"}, {"text_muted", "#d69bbb"}, {"text_disabled", "#8f6480"},
            {"good", "#ff9ccb"}, {"warn", "#ffd27a"},
            {"button_bg", "#451433"}, {"button_hover", "#5a1b42"},
            {"item_hover", "#4a1634"}, {"item_selected", "#6b1b4a"},
            {"log_bg", "#200815"}, {"log_text", "#ffd6ea"}, {"scroll", "#7a2f5a"},
        };
        m["bg_header1"] = m["card_bg"];
        m["bg_header2"] = m["side_bg"];
        m["bg_header3"] = m["bg"];
        m["border"] = m["card_border"];
        m["bg_card"] = m["card_bg"];
        m["text_card_title"] = m["card_title"];
        m["button_hover_bg"] = m["button_hover"];
        m["bg_log"] = m["log_bg"];
        m["text_log"] = m["log_text"];
        m["selection_bg"] = m["item_selected"];
        m["border_disabled"] = m["card_border"];
        return m;
    }

    static Theme load() {
        Theme t;
        QString state = QString::fromLocal8Bit(qgetenv("SABYOS_THEME")).trimmed();
        if (state.isEmpty()) {
            QFile f(root() + "/etc/sabyos/theme");
            if (f.open(QIODevice::ReadOnly | QIODevice::Text))
                state = QString::fromUtf8(f.readAll()).trimmed();
        }
        t.id = normalize(state);
        if (t.id == "dex-pink") {
            t.iconTheme = "DexPink";
            t.c = pink();
        } else {
            t.iconTheme = "SabyGreen";
            t.c = green();
        }
        return t;
    }

    QString qss(QString tpl) const {
        static const QRegularExpression rx("(@[a-zA-Z_0-9]+)");
        // Replace longest tokens first to avoid @border inside @border_soft.
        QRegularExpressionMatchIterator it = rx.globalMatch(tpl);
        QVector<QRegularExpressionMatch> matches;
        while (it.hasNext()) matches.append(it.next());
        for (int i = matches.size() - 1; i >= 0; --i) {
            const auto &m = matches.at(i);
            const QString token = m.captured(1).mid(1);
            if (c.contains(token))
                tpl.replace(m.capturedStart(1), m.capturedLength(1), c.value(token));
        }
        return tpl;
    }
};

static Theme gTheme;

static QString rootPath(const QString &path) { return Theme::root() + path; }

static QIcon appIcon() {
    const QString themeDir = gTheme.id == "dex-pink" ? QStringLiteral("dex-pink")
                                                     : QStringLiteral("saby-green");
    const QStringList paths = {
        rootPath("/usr/share/icons/" + gTheme.iconTheme + "/256x256/apps/sabyos.png"),
        rootPath("/usr/share/icons/hicolor/256x256/apps/sabyos.png"),
        rootPath("/usr/share/sabyos/themes/" + themeDir + "/app-icons/128x128/apps/sabyos.png"),
    };
    for (const QString &p : paths) {
        if (QFile::exists(p)) return QIcon(p);
    }
    return QIcon::fromTheme("sabyos");
}

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------
static QString humanBytes(qint64 num) {
    if (num < 0) num = 0;
    double value = static_cast<double>(num);
    static const char *units[] = {"B", "KB", "MB", "GB", "TB"};
    for (int i = 0; i < 5; ++i) {
        const QString unit = QString::fromLatin1(units[i]);
        if (value < 1024.0 || i == 4) {
            if (i == 0) return QString::number(static_cast<qint64>(value)) + " B";
            return QString::number(value, 'f', 1) + " " + unit;
        }
        value /= 1024.0;
    }
    return QString::number(num) + " B";
}

static QString toolPath(const QString &name) {
    if (name.contains('/')) {
        QFileInfo fi(name);
        return (fi.isFile() && fi.isExecutable()) ? name : QString();
    }
    for (const QString &folder : {"usr/local/sbin", "usr/local/bin", "usr/sbin", "usr/bin",
                                  "sbin", "bin"}) {
        const QString path = rootPath("/" + folder + "/" + name);
        QFileInfo fi(path);
        if (fi.isFile() && fi.isExecutable()) return path;
    }
    return QStandardPaths::findExecutable(name);
}

struct CmdResult {
    int rc = 0;
    QString out;
};

static CmdResult runCmd(const QStringList &cmd, const QString &inputText = QString(),
                        const std::function<void(const QString &)> &log = nullptr,
                        bool check = false, int timeoutMs = 3600000) {
    if (cmd.isEmpty()) fail("Empty command.");
    if (log) log("$ " + cmd.join(" "));
    QProcess proc;
    proc.setProcessChannelMode(QProcess::MergedChannels);
    proc.setProgram(cmd.first());
    proc.setArguments(cmd.mid(1));
    proc.start();
    if (!proc.waitForStarted(8000)) {
        if (proc.error() == QProcess::FailedToStart)
            fail(QStringLiteral("The command %1 is not installed.").arg(cmd.first()));
        fail(QStringLiteral("Could not start the command: %1").arg(cmd.join(" ")));
    }
    if (!inputText.isEmpty()) proc.write(inputText.toUtf8());
    proc.closeWriteChannel();
    if (!proc.waitForFinished(timeoutMs)) {
        proc.kill();
        proc.waitForFinished(1000);
        fail(QStringLiteral("The command timed out: %1").arg(cmd.join(" ")));
    }
    const int rc = proc.exitStatus() == QProcess::NormalExit ? proc.exitCode() : 127;
    QString out = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
    if (log && !out.isEmpty()) {
        const QStringList lines = out.split('\n');
        const int start = std::max(0, static_cast<int>(lines.size()) - 40);
        for (int i = start; i < lines.size(); ++i) log("  " + lines.at(i).trimmed());
    }
    if (check && rc != 0) {
        const QStringList lines = out.split('\n', Qt::SkipEmptyParts);
        QString tail;
        const int start = std::max(0, static_cast<int>(lines.size()) - 6);
        for (int i = start; i < lines.size(); ++i) {
            if (!tail.isEmpty()) tail += '\n';
            tail += lines.at(i);
        }
        QString msg = QStringLiteral("%1 failed (exit %2).")
                          .arg(QFileInfo(cmd.first()).fileName()).arg(rc);
        if (!tail.isEmpty()) msg += "\n" + tail;
        fail(msg);
    }
    return CmdResult{rc, out};
}

static QString jstr(const QJsonObject &o, const QString &key) {
    const QJsonValue v = o.value(key);
    if (v.isString()) return v.toString();
    if (v.isDouble()) return QString::number(static_cast<qint64>(v.toDouble()));
    if (v.isBool()) return v.toBool() ? "true" : "false";
    return QString();
}

static qint64 jint(const QJsonObject &o, const QString &key, qint64 def = 0) {
    const QJsonValue v = o.value(key);
    if (v.isDouble()) return static_cast<qint64>(v.toDouble());
    if (v.isString()) {
        bool ok = false;
        const qint64 n = v.toString().trimmed().toLongLong(&ok);
        return ok ? n : def;
    }
    return def;
}

// ---------------------------------------------------------------------------
// Disk and partition reading
// ---------------------------------------------------------------------------
static QJsonArray lsblkRows() {
    QString lsblk = toolPath("lsblk");
    if (lsblk.isEmpty()) lsblk = "lsblk";
    const CmdResult res = runCmd({lsblk, "-J", "-b", "-l", "-o",
                                  "NAME,PATH,TYPE,SIZE,FSTYPE,MOUNTPOINT,MOUNTPOINTS,"
                                  "PKNAME,MODEL,LABEL,UUID"});
    if (res.rc != 0 || res.out.isEmpty())
        fail("Could not read the disk list (lsblk failed).");
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(res.out.toUtf8(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        fail("Could not read the disk list.");
    return doc.object().value("blockdevices").toArray();
}

static QStringList mountsOf(const QJsonObject &row) {
    QStringList mounts;
    const QJsonValue mp = row.value("mountpoints");
    if (mp.isArray()) {
        for (const QJsonValue &v : mp.toArray()) {
            const QString m = v.toString();
            if (!m.isEmpty() && !mounts.contains(m)) mounts.append(m);
        }
    }
    const QString single = jstr(row, "mountpoint");
    if (!single.isEmpty() && !mounts.contains(single)) mounts.append(single);
    return mounts;
}

static int partNumberOf(const QJsonObject &row) {
    bool ok = false;
    const int n = jstr(row, "partn").toInt(&ok);
    if (ok) return n;
    static const QRegularExpression rx("(\\d+)$");
    const auto m = rx.match(jstr(row, "name"));
    return m.hasMatch() ? m.captured(1).toInt() : 0;
}

static QJsonObject partitionTable(const QString &disk) {
    const QString sf = toolPath("sfdisk");
    if (sf.isEmpty()) fail("sfdisk is not installed.");
    const CmdResult res = runCmd({sf, "-J", disk});
    if (res.rc != 0)
        fail(QStringLiteral("Could not read the partition table of %1.").arg(disk));
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(res.out.toUtf8(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        fail(QStringLiteral("Could not read the partition table of %1.").arg(disk));
    return doc.object().value("partitiontable").toObject();
}

static qint64 diskUsableEnd(const QString &disk, const QJsonObject &table) {
    qint64 usableEnd = jint(table, "lastlba", 0);
    if (usableEnd > 0) return usableEnd;
    qint64 total = 0;
    const QString name = QFileInfo(disk).fileName();
    {
        QFile f(rootPath("/sys/class/block/" + name + "/size"));
        if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
            bool ok = false;
            const qint64 v = QString::fromUtf8(f.readAll()).trimmed().toLongLong(&ok);
            if (ok) total = v;
        }
    }
    if (total <= 0) {
        const QString blockdev = toolPath("blockdev");
        if (!blockdev.isEmpty()) {
            const CmdResult res = runCmd({blockdev, "--getsz", disk});
            if (res.rc == 0) {
                bool ok = false;
                const qint64 v = res.out.trimmed().toLongLong(&ok);
                if (ok) total = v;
            }
        }
    }
    if (total <= 0) return 0;
    if (jstr(table, "label").toLower() == "gpt") return total - 34;
    return total - 1;
}

struct Geometry {
    bool valid = false;
    qint64 start = 0;
    qint64 sizeSectors = 0;
    qint64 sectorSize = 512;
    qint64 end = 0;
    qint64 usableEnd = 0;
    qint64 gapSectors = 0;
    qint64 gapBytes = 0;
};

static Geometry partitionGeometry(const QString &disk, const QString &device, int partn) {
    const QJsonObject table = partitionTable(disk);
    const QJsonArray parts = table.value("partitions").toArray();
    const QString want = QFileInfo(device).fileName();
    QJsonObject part;
    bool found = false;
    for (const QJsonValue &v : parts) {
        const QJsonObject item = v.toObject();
        if (QFileInfo(jstr(item, "node")).fileName() == want) {
            part = item;
            found = true;
            break;
        }
    }
    if (!found && partn > 0 && partn <= parts.size()) {
        part = parts.at(partn - 1).toObject();
        found = true;
    }
    if (!found)
        fail(QStringLiteral("The partition table entry of %1 was not found.").arg(device));
    const qint64 sect = std::max<qint64>(1, jint(table, "sectorsize", 512));
    qint64 start = 0, size = 0;
    bool ok1 = false, ok2 = false;
    {
        const QJsonValue sv = part.value("start");
        if (sv.isDouble()) { start = static_cast<qint64>(sv.toDouble()); ok1 = true; }
        else if (sv.isString()) start = sv.toString().toLongLong(&ok1);
    }
    {
        const QJsonValue sv = part.value("size");
        if (sv.isDouble()) { size = static_cast<qint64>(sv.toDouble()); ok2 = true; }
        else if (sv.isString()) size = sv.toString().toLongLong(&ok2);
    }
    if (!ok1 || !ok2)
        fail(QStringLiteral("Could not read the partition table of %1.").arg(disk));
    qint64 usableEnd = diskUsableEnd(disk, table);
    if (usableEnd <= 0) usableEnd = start + size - 1;
    const qint64 end = start + size - 1;
    qint64 nextStart = -1;
    for (const QJsonValue &v : parts) {
        const QJsonObject item = v.toObject();
        bool ok = false;
        qint64 other = 0;
        const QJsonValue sv = item.value("start");
        if (sv.isDouble()) { other = static_cast<qint64>(sv.toDouble()); ok = true; }
        else if (sv.isString()) other = sv.toString().toLongLong(&ok);
        if (!ok) continue;
        if (other > start && (nextStart < 0 || other < nextStart)) nextStart = other;
    }
    const qint64 limit = nextStart >= 0 ? nextStart - 1 : usableEnd;
    const qint64 gap = std::max<qint64>(0, limit - end);
    Geometry g;
    g.valid = true;
    g.start = start;
    g.sizeSectors = size;
    g.sectorSize = sect;
    g.end = end;
    g.usableEnd = usableEnd;
    g.gapSectors = gap;
    g.gapBytes = gap * sect;
    return g;
}

struct Usage {
    bool valid = false;
    qint64 total = 0;
    qint64 used = 0;
    qint64 free = 0;
    qint64 blocksize = 0;
};

static Usage extUsage(const QString &device) {
    Usage u;
    const QString dumpe2fs = toolPath("dumpe2fs");
    if (dumpe2fs.isEmpty()) return u;
    const CmdResult res = runCmd({dumpe2fs, "-h", device});
    if (res.rc != 0) return u;
    QHash<QString, QString> values;
    for (const QString &line : res.out.split('\n')) {
        const int idx = line.indexOf(':');
        if (idx > 0) values.insert(line.left(idx).trimmed(), line.mid(idx + 1).trimmed());
    }
    bool ok1 = false, ok2 = false, ok3 = false;
    const qint64 blocks = values.value("Block count").toLongLong(&ok1);
    const qint64 freeBlocks = values.value("Free blocks").toLongLong(&ok2);
    const qint64 blockSize = values.value("Block size").toLongLong(&ok3);
    if (!ok1 || !ok2 || !ok3 || blocks <= 0 || blockSize <= 0) return u;
    u.valid = true;
    u.total = blocks * blockSize;
    u.free = freeBlocks * blockSize;
    u.used = std::max<qint64>(0, u.total - u.free);
    u.blocksize = blockSize;
    return u;
}

struct PartInfo {
    QString name, device, disk, diskModel, fstype, label, uuid;
    int partn = 0;
    qint64 size = 0;
    QStringList mounts;
    bool supported = false;
    bool liveMedium = false;
    bool hasGeometry = false;
    QString geometryError;
    Geometry geometry;
    Usage usage;
    qint64 fsTotal = 0, fsUsed = 0, fsFree = 0;
};

static Usage usageFor(const PartInfo &info) {
    for (const QString &mount : info.mounts) {
        struct statvfs st;
        if (::statvfs(mount.toLocal8Bit().constData(), &st) == 0) {
            Usage u;
            u.valid = true;
            u.total = static_cast<qint64>(st.f_blocks) * static_cast<qint64>(st.f_frsize);
            u.free = static_cast<qint64>(st.f_bavail) * static_cast<qint64>(st.f_frsize);
            const qint64 used = u.total - static_cast<qint64>(st.f_bfree) *
                                               static_cast<qint64>(st.f_frsize);
            u.used = std::max<qint64>(0, used);
            return u;
        }
    }
    if (SUPPORTED_FS.contains(info.fstype)) return extUsage(info.device);
    return Usage{};
}

static QList<PartInfo> getPartitions() {
    const QJsonArray rows = lsblkRows();
    QHash<QString, QJsonObject> disks;
    for (const QJsonValue &v : rows) {
        const QJsonObject row = v.toObject();
        if (jstr(row, "type") == "disk") {
            QString path = jstr(row, "path");
            if (path.isEmpty()) path = "/dev/" + jstr(row, "name");
            disks.insert(path, row);
        }
    }
    QHash<QString, QJsonObject> tables;
    QList<PartInfo> result;
    for (const QJsonValue &v : rows) {
        const QJsonObject row = v.toObject();
        if (jstr(row, "type") != "part") continue;
        PartInfo info;
        info.name = jstr(row, "name");
        info.device = jstr(row, "path");
        if (info.device.isEmpty()) info.device = "/dev/" + info.name;
        const QString pk = jstr(row, "pkname");
        info.disk = pk.isEmpty() ? QFileInfo(info.device).path() : "/dev/" + pk;
        info.diskModel = jstr(disks.value(info.disk), "model").trimmed();
        info.partn = partNumberOf(row);
        info.mounts = mountsOf(row);
        info.fstype = jstr(row, "fstype");
        info.size = jint(row, "size", 0);
        info.label = jstr(row, "label");
        info.uuid = jstr(row, "uuid");
        info.supported = SUPPORTED_FS.contains(info.fstype);
        for (const QString &m : info.mounts) {
            for (const QString &lm : LIVE_MOUNTS) {
                if (m.startsWith(lm)) info.liveMedium = true;
            }
        }
        info.fsTotal = info.size;
        try {
            if (!tables.contains(info.disk)) tables.insert(info.disk, partitionTable(info.disk));
            const QJsonObject table = tables.value(info.disk);
            const QJsonArray parts = table.value("partitions").toArray();
            const qint64 sect = std::max<qint64>(1, jint(table, "sectorsize", 512));
            QJsonObject item;
            bool found = false;
            for (const QJsonValue &pv : parts) {
                const QJsonObject p = pv.toObject();
                if (QFileInfo(jstr(p, "node")).fileName() == info.name) {
                    item = p;
                    found = true;
                    break;
                }
            }
            if (!found && info.partn > 0 && info.partn <= parts.size()) {
                item = parts.at(info.partn - 1).toObject();
                found = true;
            }
            if (!found) fail("partition table entry not found");
            bool ok1 = false, ok2 = false;
            qint64 start = 0, sizeSectors = 0;
            {
                const QJsonValue sv = item.value("start");
                if (sv.isDouble()) { start = static_cast<qint64>(sv.toDouble()); ok1 = true; }
                else if (sv.isString()) start = sv.toString().toLongLong(&ok1);
            }
            {
                const QJsonValue sv = item.value("size");
                if (sv.isDouble()) { sizeSectors = static_cast<qint64>(sv.toDouble()); ok2 = true; }
                else if (sv.isString()) sizeSectors = sv.toString().toLongLong(&ok2);
            }
            if (!ok1 || !ok2) fail("partition table entry not found");
            qint64 usableEnd = diskUsableEnd(info.disk, table);
            if (usableEnd <= 0) usableEnd = start + sizeSectors - 1;
            const qint64 end = start + sizeSectors - 1;
            qint64 nextStart = -1;
            for (const QJsonValue &pv : parts) {
                const QJsonObject p = pv.toObject();
                bool ok = false;
                qint64 other = 0;
                const QJsonValue sv = p.value("start");
                if (sv.isDouble()) { other = static_cast<qint64>(sv.toDouble()); ok = true; }
                else if (sv.isString()) other = sv.toString().toLongLong(&ok);
                if (!ok) continue;
                if (other > start && (nextStart < 0 || other < nextStart)) nextStart = other;
            }
            const qint64 limit = nextStart >= 0 ? nextStart - 1 : usableEnd;
            const qint64 gap = std::max<qint64>(0, limit - end);
            Geometry geo;
            geo.valid = true;
            geo.start = start;
            geo.sizeSectors = sizeSectors;
            geo.sectorSize = sect;
            geo.end = end;
            geo.usableEnd = usableEnd;
            geo.gapSectors = gap;
            geo.gapBytes = gap * sect;
            info.geometry = geo;
            info.hasGeometry = true;
        } catch (const StorageError &exc) {
            info.geometryError = exc.message;
            info.hasGeometry = false;
        }
        const Usage usage = usageFor(info);
        if (usage.valid) {
            info.usage = usage;
            info.fsTotal = usage.total > 0 ? usage.total : (info.fsTotal > 0 ? info.fsTotal : info.size);
            info.fsUsed = usage.used;
            info.fsFree = usage.free;
        }
        result.append(info);
    }
    return result;
}

static PartInfo getPartition(const QString &device) {
    for (const PartInfo &info : getPartitions()) {
        if (info.device == device) return info;
    }
    fail(QStringLiteral("Partition %1 was not found.").arg(device));
    return PartInfo{};
}

// ---------------------------------------------------------------------------
// Expand and retract
// ---------------------------------------------------------------------------
static void growPartitionTable(const QString &disk, int partn,
                               const std::function<void(const QString &)> &log,
                               bool dryRun) {
    if (!partn) fail("Could not find the partition number.");
    const QString sf = toolPath("sfdisk");
    if (sf.isEmpty()) fail("sfdisk is not installed.");
    const QJsonObject table = partitionTable(disk);
    const QJsonArray parts = table.value("partitions").toArray();
    if (partn > 0 && partn <= parts.size()) {
        try {
            const QJsonObject part = parts.at(partn - 1).toObject();
            const qint64 start = part.value("start").toVariant().toLongLong();
            const qint64 size = part.value("size").toVariant().toLongLong();
            const qint64 end = start + size - 1;
            qint64 nextStart = -1;
            for (const QJsonValue &pv : parts) {
                const QJsonObject item = pv.toObject();
                const qint64 other = item.value("start").toVariant().toLongLong();
                if (other > start && (nextStart < 0 || other < nextStart)) nextStart = other;
            }
            const qint64 usableEnd = diskUsableEnd(disk, table);
            qint64 limit = end;
            if (nextStart >= 0) limit = nextStart - 1;
            else if (usableEnd > 0) limit = usableEnd;
            if (end >= limit)
                fail(QStringLiteral(
                         "There is no free space directly after partition %1 to expand into.")
                         .arg(partn));
        } catch (const StorageError &) {
            throw;
        } catch (...) {
            // Python ignores conversion errors in this check.
        }
    }
    if (dryRun) {
        if (log) log(QStringLiteral("[dry-run] sfdisk: grow partition %1 of %2 to the end of free space")
                         .arg(partn).arg(disk));
        return;
    }
    runCmd({sf, "--force", "--no-reread", "-N", QString::number(partn), disk},
           ", +\n", log, true);
}

static void setPartitionSize(const QString &disk, int partn, qint64 start, qint64 sizeSectors,
                             const std::function<void(const QString &)> &log, bool dryRun) {
    if (!partn) fail("Could not find the partition number.");
    const QString sf = toolPath("sfdisk");
    if (sf.isEmpty()) fail("sfdisk is not installed.");
    if (dryRun) {
        if (log) log(QStringLiteral("[dry-run] sfdisk: set partition %1 of %2 to %3 sectors")
                         .arg(partn).arg(disk).arg(sizeSectors));
        return;
    }
    runCmd({sf, "--force", "--no-reread", "-N", QString::number(partn), disk},
           QStringLiteral("%1, %2\n").arg(start).arg(sizeSectors), log, true);
}

static bool refreshPartitions(const QString &disk,
                              const std::function<void(const QString &)> &log) {
    const QString partx = toolPath("partx");
    if (!partx.isEmpty()) {
        const CmdResult res = runCmd({partx, "-u", disk}, QString(), log);
        if (res.rc == 0) return true;
    }
    const QString partprobe = toolPath("partprobe");
    if (!partprobe.isEmpty()) {
        const CmdResult res = runCmd({partprobe, disk}, QString(), log);
        if (res.rc == 0) return true;
    }
    if (log) log("The kernel still uses the old partition size until the next reboot.");
    return false;
}

static std::optional<qint64> kernelPartitionSectors(const QString &device) {
    const QString name = QFileInfo(QFileInfo(device).canonicalFilePath().isEmpty()
                                       ? device : QFileInfo(device).canonicalFilePath()).fileName();
    QFile f(rootPath("/sys/class/block/" + name + "/size"));
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return std::nullopt;
    bool ok = false;
    const qint64 v = QString::fromUtf8(f.readAll()).trimmed().toLongLong(&ok);
    if (!ok) return std::nullopt;
    return v;
}

static void checkExt(const QString &device, const std::function<void(const QString &)> &log,
                     bool dryRun) {
    const QString e2fsck = toolPath("e2fsck");
    if (e2fsck.isEmpty()) fail("e2fsck is not installed.");
    if (dryRun) {
        if (log) log(QStringLiteral("[dry-run] e2fsck -f -y %1").arg(device));
        return;
    }
    const CmdResult res = runCmd({e2fsck, "-f", "-y", device}, QString(), log);
    if (res.rc != 0 && res.rc != 1 && res.rc != 2) {
        QString tail;
        const QStringList lines = res.out.split('\n', Qt::SkipEmptyParts);
        for (int i = std::max(0, static_cast<int>(lines.size()) - 6); i < lines.size(); ++i) {
            if (!tail.isEmpty()) tail += '\n';
            tail += lines.at(i);
        }
        QString msg = QStringLiteral("The filesystem check failed (exit %1). Nothing was changed.")
                          .arg(res.rc);
        if (!tail.isEmpty()) msg += "\n" + tail;
        fail(msg);
    }
}

static qint64 minFsBytes(const QString &device,
                         const std::function<void(const QString &)> &log) {
    Q_UNUSED(log);
    const QString resize2fs = toolPath("resize2fs");
    if (resize2fs.isEmpty()) return 0;
    const CmdResult res = runCmd({resize2fs, "-P", device});
    if (res.rc != 0) return 0;
    static const QRegularExpression rx("minimum size of the filesystem:\\s*(\\d+)");
    const auto m = rx.match(res.out);
    if (!m.hasMatch()) return 0;
    const qint64 blocks = m.captured(1).toLongLong();
    const Usage usage = extUsage(device);
    const qint64 blockSize = usage.valid && usage.blocksize > 0 ? usage.blocksize : 4096;
    return blocks * blockSize;
}

static void growExtFilesystem(const QString &device,
                              const std::function<void(const QString &)> &log, bool dryRun) {
    const QString resize2fs = toolPath("resize2fs");
    if (resize2fs.isEmpty()) fail("resize2fs is not installed.");
    if (dryRun) {
        if (log) log(QStringLiteral("[dry-run] resize2fs %1").arg(device));
        return;
    }
    const CmdResult res = runCmd({resize2fs, device}, QString(), log);
    if (res.rc != 0) {
        QString tail;
        const QStringList lines = res.out.split('\n', Qt::SkipEmptyParts);
        for (int i = std::max(0, static_cast<int>(lines.size()) - 6); i < lines.size(); ++i) {
            if (!tail.isEmpty()) tail += '\n';
            tail += lines.at(i);
        }
        QString msg = QStringLiteral("resize2fs could not grow the filesystem (exit %1).")
                          .arg(res.rc);
        if (!tail.isEmpty()) msg += "\n" + tail;
        fail(msg);
    }
}

static void shrinkExtFilesystem(const QString &device, qint64 newPartBytes,
                                const std::function<void(const QString &)> &log, bool dryRun) {
    const QString resize2fs = toolPath("resize2fs");
    if (resize2fs.isEmpty()) fail("resize2fs is not installed.");
    const qint64 newMib = newPartBytes / MIB;
    const qint64 fsMib = newMib - 1;
    if (fsMib < 16) fail("The new size is too small.");
    if (!dryRun) checkExt(device, log, false);
    const qint64 smallest = minFsBytes(device, log);
    if (smallest && fsMib * MIB < smallest)
        fail("The new size is too small for the filesystem. Choose a larger size.");
    if (dryRun) {
        if (log) log(QStringLiteral("[dry-run] resize2fs -f %1 %2M").arg(device).arg(fsMib));
        return;
    }
    const CmdResult res = runCmd({resize2fs, "-f", device, QStringLiteral("%1M").arg(fsMib)},
                                 QString(), log);
    if (res.rc != 0) {
        QString tail;
        const QStringList lines = res.out.split('\n', Qt::SkipEmptyParts);
        for (int i = std::max(0, static_cast<int>(lines.size()) - 6); i < lines.size(); ++i) {
            if (!tail.isEmpty()) tail += '\n';
            tail += lines.at(i);
        }
        QString msg = QStringLiteral("resize2fs could not shrink the filesystem (exit %1).")
                          .arg(res.rc);
        if (!tail.isEmpty()) msg += "\n" + tail;
        fail(msg);
    }
}

struct SizeResult {
    QString device;
    qint64 oldBytes = 0;
    qint64 newBytes = 0;
    bool dryRun = false;
};

static SizeResult expandPartition(const QString &device,
                                  const std::function<void(const QString &)> &log,
                                  bool dryRun) {
    const PartInfo info = getPartition(device);
    if (!info.supported)
        fail(QStringLiteral("Only ext2, ext3 and ext4 partitions can be expanded. %1 has %2.")
                 .arg(device, info.fstype.isEmpty() ? QStringLiteral("no filesystem") : info.fstype));
    if (info.liveMedium)
        fail(QStringLiteral("%1 holds the live USB system and cannot be changed.").arg(device));
    if (!info.hasGeometry)
        fail(QStringLiteral("Could not read the partition table of %1.").arg(info.disk));
    const Geometry geo = info.geometry;
    const qint64 gap = geo.gapBytes;
    if (gap < MIB)
        fail(QStringLiteral("There is no free space directly after %1 to expand into.").arg(device));
    const qint64 oldSize = info.size;
    const qint64 newSize = oldSize + gap;
    if (dryRun) {
        if (log) {
            log(QStringLiteral("[dry-run] Expand %1 from %2 to %3 (adds %4).")
                    .arg(device, humanBytes(oldSize), humanBytes(newSize), humanBytes(gap)));
            growPartitionTable(info.disk, info.partn, log, true);
            growExtFilesystem(device, log, true);
        }
        SizeResult res;
        res.device = device;
        res.oldBytes = oldSize;
        res.newBytes = newSize;
        res.dryRun = true;
        return res;
    }
    if (log)
        log(QStringLiteral("Expanding %1 from %2 to %3...")
                .arg(device, humanBytes(oldSize), humanBytes(newSize)));
    growPartitionTable(info.disk, info.partn, log, false);
    refreshPartitions(info.disk, log);
    const qint64 expectedSectors = geo.sizeSectors + geo.gapSectors;
    growExtFilesystem(device, log, false);
    const auto seen = kernelPartitionSectors(device);
    if (seen.has_value() && seen.value() < expectedSectors) {
        fail("The partition table was updated. Restart the computer, then open the app "
             "and press Expand again to finish growing the filesystem.");
    }
    SizeResult res;
    res.device = device;
    res.oldBytes = oldSize;
    res.newBytes = newSize;
    return res;
}

static SizeResult shrinkPartition(const QString &device, qint64 newSizeBytes,
                                  const std::function<void(const QString &)> &log,
                                  bool dryRun) {
    const PartInfo info = getPartition(device);
    if (!info.supported)
        fail(QStringLiteral("Only ext2, ext3 and ext4 partitions can be retracted. %1 has %2.")
                 .arg(device, info.fstype.isEmpty() ? QStringLiteral("no filesystem") : info.fstype));
    if (info.liveMedium)
        fail(QStringLiteral("%1 holds the live USB system and cannot be changed.").arg(device));
    if (!info.mounts.isEmpty() && !dryRun)
        fail(QStringLiteral("%1 is mounted at %2. Unmount it first. To shrink the system partition "
                            "of a running computer, start sabyOS Recovery from the live USB.")
                 .arg(device, info.mounts.join(", ")));
    if (!info.hasGeometry)
        fail(QStringLiteral("Could not read the partition table of %1.").arg(info.disk));
    const Geometry geo = info.geometry;
    const qint64 sect = geo.sectorSize > 0 ? geo.sectorSize : 512;
    const qint64 align = std::max<qint64>(1, ALIGN_BYTES / sect);
    qint64 newSectors = newSizeBytes / sect;
    newSectors = (newSectors / align) * align;
    const qint64 curSectors = geo.sizeSectors;
    if (newSectors <= 0 || newSectors < align) fail("The new size is too small.");
    if (newSectors >= curSectors)
        fail(QStringLiteral("The new size must be smaller than the current size (%1).")
                 .arg(humanBytes(info.size)));
    const qint64 newBytes = newSectors * sect;
    const qint64 used = info.fsUsed;
    if (used && newBytes < used + MIN_SHRINK_HEADROOM)
        fail(QStringLiteral("The new size is too small. The filesystem uses %1; keep at least %2 free.")
                 .arg(humanBytes(used), humanBytes(MIN_SHRINK_HEADROOM)));
    const qint64 smallest = dryRun ? 0 : minFsBytes(device, log);
    if (smallest && newBytes - MIB < smallest)
        fail("The new size is too small for the filesystem. Choose a larger size.");
    if (dryRun) {
        if (log) {
            log(QStringLiteral("[dry-run] Retract %1 from %2 to %3 (frees %4).")
                    .arg(device, humanBytes(info.size), humanBytes(newBytes),
                         humanBytes(info.size - newBytes)));
            shrinkExtFilesystem(device, newBytes, log, true);
            setPartitionSize(info.disk, info.partn, geo.start, newSectors, log, true);
        }
        SizeResult res;
        res.device = device;
        res.oldBytes = info.size;
        res.newBytes = newBytes;
        res.dryRun = true;
        return res;
    }
    if (log)
        log(QStringLiteral("Retracting %1 from %2 to %3...")
                .arg(device, humanBytes(info.size), humanBytes(newBytes)));
    shrinkExtFilesystem(device, newBytes, log, false);
    setPartitionSize(info.disk, info.partn, geo.start, newSectors, log, false);
    refreshPartitions(info.disk, log);
    growExtFilesystem(device, log, false);
    const auto seen = kernelPartitionSectors(device);
    if (seen.has_value() && seen.value() != newSectors)
        fail("The partition was shrunk. Restart the computer so the kernel uses the new size.");
    SizeResult res;
    res.device = device;
    res.oldBytes = info.size;
    res.newBytes = newBytes;
    return res;
}

// ---------------------------------------------------------------------------
// Command line
// ---------------------------------------------------------------------------
static int cliList() {
    const QList<PartInfo> parts = getPartitions();
    if (parts.isEmpty()) {
        QTextStream(stdout) << "No disk partitions were found.\n";
        return 0;
    }
    QTextStream out(stdout);
    for (const PartInfo &info : parts) {
        const Geometry geo = info.hasGeometry ? info.geometry : Geometry{};
        const QString mounts = info.mounts.isEmpty() ? QStringLiteral("-") : info.mounts.join(",");
        out << info.device << " disk=" << info.disk << " partn=" << info.partn
            << " fs=" << (info.fstype.isEmpty() ? QStringLiteral("-") : info.fstype)
            << " size=" << humanBytes(info.size)
            << " used=" << humanBytes(info.fsUsed)
            << " mount=" << mounts
            << " free_after=" << humanBytes(geo.gapBytes)
            << " live=" << (info.liveMedium ? "yes" : "no")
            << " resizable=" << (info.supported ? "yes" : "no") << "\n";
    }
    return 0;
}

static const char *STORAGE_USAGE =
    "sabyOS Storage Space: expand or retract a disk partition.\n"
    "\n"
    "Works on ext2, ext3 and ext4 partitions.\n"
    "  Expand   grows the partition and the filesystem into the free space that\n"
    "           comes directly after it. A mounted ext4 partition can grow online.\n"
    "  Retract  shrinks the filesystem and the partition to a smaller size.\n"
    "           The partition must not be mounted to shrink it. Boot from the live\n"
    "           USB in sabyOS Recovery to shrink the system partition.\n"
    "\n"
    "Usage:\n"
    "  sabyos-storage                       open the app (GUI)\n"
    "  sabyos-storage --recovery            open the app in recovery mode (full screen)\n"
    "  sabyos-storage --list                list partitions and free space\n"
    "  sabyos-storage --expand DEVICE [--dry-run]\n"
    "  sabyos-storage --shrink DEVICE SIZE_MB [--dry-run]\n"
    "\n"
    "The GUI is used by the sabyOS Recovery boot entry. The same app is also in\n"
    "the Start menu as sabyOS Storage Space.\n";

// ---------------------------------------------------------------------------
// GUI
// ---------------------------------------------------------------------------
static const char *STYLE = R"QSS(
* { font-family: "Ubuntu", "DejaVu Sans", sans-serif; font-size: 10pt; }
QMainWindow, QWidget#root, QDialog { background: @bg; color: @text; }
QFrame#header {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:0,
        stop:0 @bg_header1, stop:0.55 @bg_header2, stop:1 @bg_header3);
    border-bottom: 1px solid @accent;
}
QLabel#title { font-size: 20pt; font-weight: 600; color: @text_bright; }
QLabel#subtitle { color: @text_sub; font-size: 10pt; }
QFrame#card {
    background: @bg_card; border: 1px solid @border; border-radius: 8px;
}
QLabel#cardTitle { font-size: 12pt; font-weight: 600; color: @text_card_title; }
QLabel#muted { color: @text_muted; }
QLabel#value { color: @text; font-weight: 600; }
QLabel#warn { color: @warn; }
QComboBox {
    background: @button_bg; color: @text; border: 1px solid @border_soft;
    border-radius: 5px; padding: 7px 10px; min-height: 22px;
}
QComboBox:hover { border-color: @accent; }
QComboBox QAbstractItemView {
    background: @bg_card; color: @text; selection-background-color: @selection_bg;
    border: 1px solid @border_soft;
}
QProgressBar {
    background: @bg_log; border: 1px solid @border; border-radius: 5px;
    text-align: center; color: @text; height: 18px;
}
QProgressBar::chunk { background: @accent; border-radius: 4px; }
QPushButton {
    background: @button_bg; color: @text; border: 1px solid @border_soft;
    border-radius: 5px; padding: 9px 18px;
}
QPushButton:hover { background: @button_hover_bg; border-color: @accent; }
QPushButton#primary {
    background: @accent; color: @accent_text; border: 1px solid @accent;
    font-weight: 600;
}
QPushButton#primary:hover { background: @accent_hover; }
QPushButton:disabled { color: @text_disabled; background: @bg_log; border-color: @border_disabled; }
QPlainTextEdit {
    background: @bg_log; color: @text_log; border: 1px solid @border;
    border-radius: 5px;
}
QDoubleSpinBox {
    background: @button_bg; color: @text; border: 1px solid @border_soft;
    border-radius: 5px; padding: 6px 8px;
}
QScrollBar:vertical { background: @bg; width: 10px; margin: 0; }
QScrollBar::handle:vertical { background: @scroll; border-radius: 4px; min-height: 28px; }
QScrollBar::handle:vertical:hover { background: @accent; }
)QSS";

class ShrinkDialog : public QDialog {
public:
    ShrinkDialog(QWidget *parent, const PartInfo &info, qint64 minBytes, qint64 maxBytes)
        : QDialog(parent) {
        setWindowTitle("Retract partition");
        setMinimumWidth(420);
        auto *lay = new QVBoxLayout(this);
        auto *title = new QLabel(QStringLiteral("New size for %1").arg(info.device));
        title->setObjectName("cardTitle");
        lay->addWidget(title);
        auto *note = new QLabel(QStringLiteral("Current size: %1\nFilesystem used: %2\nMinimum safe size: %3")
                                    .arg(humanBytes(info.size), humanBytes(info.fsUsed),
                                         humanBytes(minBytes)));
        note->setObjectName("muted");
        lay->addWidget(note);
        m_spin = new QDoubleSpinBox();
        m_spin->setDecimals(2);
        m_spin->setSingleStep(0.5);
        m_spin->setSuffix(" GB");
        m_minGb = std::max(0.01, static_cast<double>(minBytes) / static_cast<double>(GIB));
        m_maxGb = std::max(m_minGb, static_cast<double>(maxBytes) / static_cast<double>(GIB));
        m_spin->setRange(m_minGb, m_maxGb);
        const double defaultGb = std::max(m_minGb, m_maxGb - 1.0);
        m_spin->setValue(defaultGb);
        lay->addWidget(m_spin);
        m_freeLabel = new QLabel();
        m_freeLabel->setObjectName("value");
        lay->addWidget(m_freeLabel);
        connect(m_spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
                [this](double) { updateFree(); });
        updateFree();
        auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
        lay->addWidget(box);
    }

    qint64 newBytes() const {
        return static_cast<qint64>(m_spin->value() * static_cast<double>(GIB));
    }

private:
    void updateFree() {
        const qint64 newBytes = static_cast<qint64>(m_spin->value() * static_cast<double>(GIB));
        const qint64 freed = std::max<qint64>(
            0, static_cast<qint64>(m_spin->maximum() * static_cast<double>(GIB)) - newBytes);
        m_freeLabel->setText(QStringLiteral("Frees about %1").arg(humanBytes(freed)));
    }

    QDoubleSpinBox *m_spin = nullptr;
    QLabel *m_freeLabel = nullptr;
    double m_minGb = 0.01;
    double m_maxGb = 0.01;
};

class StorageWindow : public QMainWindow {
public:
    explicit StorageWindow(bool recovery) : m_recovery(recovery) {
        setWindowTitle(m_recovery ? "sabyOS Recovery - Storage space" : "sabyOS Storage Space");
        const QIcon icon = appIcon();
        if (!icon.isNull()) setWindowIcon(icon);
        setStyleSheet(gTheme.qss(QString::fromLatin1(STYLE)));
        m_isRoot = ::geteuid() == 0;

        auto *root = new QWidget();
        root->setObjectName("root");
        setCentralWidget(root);
        auto *outer = new QVBoxLayout(root);
        outer->setContentsMargins(0, 0, 0, 0);
        outer->setSpacing(0);

        auto *header = new QFrame();
        header->setObjectName("header");
        auto *hl = new QHBoxLayout(header);
        hl->setContentsMargins(22, 16, 22, 16);
        if (!icon.isNull()) {
            auto *logo = new QLabel();
            const QPixmap pix = icon.pixmap(48, 48);
            if (!pix.isNull()) {
                logo->setPixmap(pix);
                hl->addWidget(logo);
                hl->addSpacing(10);
            }
        }
        auto *titles = new QVBoxLayout();
        titles->setSpacing(2);
        auto *title = new QLabel(m_recovery ? "sabyOS Recovery" : "Storage space");
        title->setObjectName("title");
        auto *subtitle = new QLabel(
            "Expand or retract storage space. Choose a partition, then grow it "
            "into free space or shrink it to free space.");
        subtitle->setObjectName("subtitle");
        subtitle->setWordWrap(true);
        titles->addWidget(title);
        titles->addWidget(subtitle);
        hl->addLayout(titles, 1);
        outer->addWidget(header);

        auto *bodyWidget = new QWidget();
        auto *body = new QVBoxLayout(bodyWidget);
        body->setContentsMargins(18, 14, 18, 14);
        body->setSpacing(10);
        outer->addWidget(bodyWidget, 1);

        if (!m_isRoot) {
            auto *warn = new QLabel("Administrator rights are needed to change partitions. "
                                    "Run it with: sudo sabyos-storage");
            warn->setObjectName("warn");
            warn->setWordWrap(true);
            body->addWidget(warn);
        }

        auto *pickRow = new QHBoxLayout();
        auto *pickLabel = new QLabel("Partition:");
        pickLabel->setObjectName("muted");
        pickRow->addWidget(pickLabel);
        m_combo = new QComboBox();
        m_combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        pickRow->addWidget(m_combo, 1);
        m_refreshBtn = new QPushButton("Refresh");
        connect(m_refreshBtn, &QPushButton::clicked, this, [this]() { refresh(); });
        pickRow->addWidget(m_refreshBtn);
        body->addLayout(pickRow);

        auto *card = new QFrame();
        card->setObjectName("card");
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(16, 12, 16, 14);
        cl->setSpacing(8);
        auto *grid = new QGridLayout();
        grid->setHorizontalSpacing(18);
        grid->setVerticalSpacing(6);
        const QList<QPair<QString, QString>> rows = {
            {"device", "Device"}, {"disk", "Disk"}, {"fstype", "Filesystem"},
            {"mount", "Mounted at"}, {"size", "Size"}, {"usage", "Used / free"},
            {"free_after", "Free space after"}, {"status", "Status"}};
        int row = 0;
        for (const auto &pair : rows) {
            auto *name = new QLabel(pair.second);
            name->setObjectName("muted");
            auto *value = new QLabel("-");
            value->setObjectName("value");
            value->setTextInteractionFlags(Qt::TextSelectableByMouse);
            grid->addWidget(name, row, 0);
            grid->addWidget(value, row, 1);
            m_detail.insert(pair.first, value);
            ++row;
        }
        grid->setColumnStretch(1, 1);
        cl->addLayout(grid);
        m_bar = new QProgressBar();
        m_bar->setRange(0, 1000);
        m_bar->setValue(0);
        m_bar->setTextVisible(false);
        cl->addWidget(m_bar);
        body->addWidget(card);

        auto *actRow = new QHBoxLayout();
        m_expandBtn = new QPushButton("Expand");
        m_expandBtn->setObjectName("primary");
        connect(m_expandBtn, &QPushButton::clicked, this, [this]() { doExpand(); });
        actRow->addWidget(m_expandBtn, 1);
        m_shrinkBtn = new QPushButton("Retract (shrink)...");
        connect(m_shrinkBtn, &QPushButton::clicked, this, [this]() { doShrink(); });
        actRow->addWidget(m_shrinkBtn, 1);
        body->addLayout(actRow);

        auto *logTitle = new QLabel("Log");
        logTitle->setObjectName("muted");
        body->addWidget(logTitle);
        m_logView = new QPlainTextEdit();
        m_logView->setReadOnly(true);
        m_logView->setMinimumHeight(120);
        m_logView->setMaximumBlockCount(400);
        body->addWidget(m_logView, 1);

        auto *footer = new QHBoxLayout();
        m_restartBtn = new QPushButton("Restart");
        connect(m_restartBtn, &QPushButton::clicked, this, [this]() { powerAction("reboot"); });
        footer->addWidget(m_restartBtn);
        m_powerBtn = new QPushButton("Shut down");
        connect(m_powerBtn, &QPushButton::clicked, this, [this]() { powerAction("poweroff"); });
        footer->addWidget(m_powerBtn);
        footer->addStretch(1);
        auto *closeBtn = new QPushButton("Close");
        connect(closeBtn, &QPushButton::clicked, this, &QWidget::close);
        footer->addWidget(closeBtn);
        body->addLayout(footer);

        connect(m_combo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
                [this](int) { onSelect(); });
        if (m_recovery) showMaximized();
        else resize(840, 700);
        refresh();
        if (m_recovery)
            appendLog("sabyOS Recovery: choose the sabyOS partition to expand or retract.");
    }

    void appendLog(const QString &text) {
        m_logView->appendPlainText(text);
        m_logView->verticalScrollBar()->setValue(m_logView->verticalScrollBar()->maximum());
    }

private:
    bool busy() const { return m_worker && m_worker->isRunning(); }

    const PartInfo *currentPart() const {
        const int idx = m_combo->currentIndex();
        if (idx >= 0 && idx < m_parts.size()) return &m_parts.at(idx);
        return nullptr;
    }

    void refresh() {
        try {
            m_parts = getPartitions();
        } catch (const StorageError &exc) {
            m_parts.clear();
            appendLog("Error: " + exc.message);
        }
        m_combo->blockSignals(true);
        m_combo->clear();
        int selected = 0;
        bool picked = false;
        for (int i = 0; i < m_parts.size(); ++i) {
            const PartInfo &info = m_parts.at(i);
            QString mount;
            if (!info.mounts.isEmpty())
                mount = " - mounted at " + info.mounts.join(", ");
            const QString label = QStringLiteral("%1  -  %2  -  %3%4%5")
                                      .arg(info.device,
                                           info.fstype.isEmpty() ? QStringLiteral("unknown filesystem")
                                                                 : info.fstype,
                                           humanBytes(info.size), mount,
                                           info.liveMedium ? "  -  live USB" : "");
            m_combo->addItem(label, i);
            if (!picked && info.supported && !info.liveMedium) {
                if (info.mounts.contains("/")) {
                    selected = i;
                    picked = true;
                } else if (selected == 0) {
                    selected = i;
                    picked = true;
                }
            }
        }
        m_combo->blockSignals(false);
        if (!m_parts.isEmpty()) m_combo->setCurrentIndex(selected);
        onSelect();
    }

    void setBusy(bool nowBusy) {
        m_combo->setEnabled(!nowBusy);
        m_refreshBtn->setEnabled(!nowBusy);
        m_restartBtn->setEnabled(!nowBusy);
        m_powerBtn->setEnabled(!nowBusy);
        if (nowBusy) {
            m_expandBtn->setEnabled(false);
            m_shrinkBtn->setEnabled(false);
        }
    }

    void onSelect() {
        const PartInfo *p = currentPart();
        if (!p) {
            for (QLabel *label : m_detail) label->setText("-");
            m_bar->setValue(0);
            m_expandBtn->setText("Expand");
            m_expandBtn->setEnabled(false);
            m_shrinkBtn->setEnabled(false);
            return;
        }
        const PartInfo &info = *p;
        Geometry geo = info.hasGeometry ? info.geometry : Geometry{};
        m_detail["device"]->setText(info.device);
        m_detail["disk"]->setText(info.disk +
                                  (info.diskModel.isEmpty() ? "" : " (" + info.diskModel + ")"));
        m_detail["fstype"]->setText(info.fstype.isEmpty() ? "none" : info.fstype);
        m_detail["mount"]->setText(info.mounts.isEmpty() ? "not mounted" : info.mounts.join(", "));
        m_detail["size"]->setText(humanBytes(info.size));
        m_detail["usage"]->setText(QStringLiteral("%1 used / %2 free")
                                       .arg(humanBytes(info.fsUsed), humanBytes(info.fsFree)));
        const qint64 gap = geo.gapBytes;
        m_detail["free_after"]->setText(humanBytes(gap));
        QString status;
        if (info.liveMedium)
            status = "Live USB system partition (not changed)";
        else if (!info.supported)
            status = "Only ext2, ext3 and ext4 partitions can be resized";
        else if (!info.mounts.isEmpty())
            status = "Mounted: expand works, unmount to retract";
        else
            status = "Ready";
        m_detail["status"]->setText(status);
        const qint64 total = info.fsTotal > 0 ? info.fsTotal : (info.size > 0 ? info.size : 1);
        const qint64 used = info.fsUsed;
        const int pct = static_cast<int>(std::max<qint64>(
            0, std::min<qint64>(1000, qRound(1000.0 * used / total))));
        m_bar->setValue(pct);
        const bool canChange = m_isRoot && info.supported && !info.liveMedium;
        const bool canExpand = canChange && info.hasGeometry && gap >= MIB && !busy();
        m_expandBtn->setText(gap >= MIB
                                 ? QStringLiteral("Expand (+%1 free space)").arg(humanBytes(gap))
                                 : QStringLiteral("Expand"));
        m_expandBtn->setEnabled(canExpand);
        m_shrinkBtn->setEnabled(canChange && info.mounts.isEmpty() && canShrink(info));
    }

    static bool canShrink(const PartInfo &info) {
        const qint64 minBytes = std::max<qint64>(info.fsUsed + MIN_SHRINK_HEADROOM, 256 * MIB);
        return info.size >= minBytes + 2 * MIB;
    }

    using Job = std::function<QString(const std::function<void(const QString &)> &)>;

    void startJob(Job job) {
        if (busy()) return;
        setBusy(true);
        QPointer<StorageWindow> self(this);
        m_worker = QThread::create([self, job]() {
            auto log = [self](const QString &text) {
                QMetaObject::invokeMethod(qApp, [self, text]() {
                    if (self) self->appendLog(text);
                }, Qt::QueuedConnection);
            };
            QString message;
            bool ok = true;
            try {
                message = job(log);
            } catch (const StorageError &exc) {
                ok = false;
                message = exc.message;
            } catch (const std::exception &exc) {
                ok = false;
                message = QStringLiteral("Unexpected error: %1").arg(QString::fromUtf8(exc.what()));
            } catch (...) {
                ok = false;
                message = "Unexpected error.";
            }
            if (message.isEmpty()) message = "Done.";
            QMetaObject::invokeMethod(qApp, [self, ok, message]() {
                if (self) self->jobDone(ok, message);
            }, Qt::QueuedConnection);
        });
        connect(m_worker, &QThread::finished, m_worker, &QObject::deleteLater);
        m_worker->start();
    }

    void jobDone(bool ok, const QString &message) {
        setBusy(false);
        refresh();
        if (ok) {
            appendLog("Done: " + message);
            QMessageBox::information(this, "Storage space", message);
        } else {
            appendLog("Error: " + message);
            QMessageBox::critical(this, "Storage space", message);
        }
    }

    void doExpand() {
        const PartInfo *p = currentPart();
        if (!p || !m_isRoot) return;
        const PartInfo info = *p;
        Geometry geo = info.hasGeometry ? info.geometry : Geometry{};
        const qint64 gap = geo.gapBytes;
        if (gap < MIB) return;
        const qint64 newSize = info.size + gap;
        const auto answer = QMessageBox::question(
            this, "Expand partition",
            QStringLiteral("Expand %1 by %2?\n\nCurrent size: %3\nNew size: %4\n\n"
                           "The partition and its %5 filesystem grow into the free space after it. "
                           "Existing files stay on the disk.")
                .arg(info.device, humanBytes(gap), humanBytes(info.size), humanBytes(newSize),
                     info.fstype),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
        if (answer != QMessageBox::Yes) return;
        const QString device = info.device;
        appendLog(QStringLiteral("--- Expand %1 ---").arg(device));
        startJob([device](const std::function<void(const QString &)> &log) {
            const SizeResult result = expandPartition(device, log, false);
            return QStringLiteral("Expanded %1 to %2.").arg(device, humanBytes(result.newBytes));
        });
    }

    void doShrink() {
        const PartInfo *p = currentPart();
        if (!p || !m_isRoot) return;
        const PartInfo info = *p;
        qint64 minBytes = std::max<qint64>(info.fsUsed + MIN_SHRINK_HEADROOM, 256 * MIB);
        minBytes = ((minBytes + MIB - 1) / MIB) * MIB;
        const qint64 maxBytes = info.size - MIB;
        if (minBytes >= maxBytes) {
            QMessageBox::information(this, "Retract partition",
                                     QStringLiteral("%1 is already as small as it can safely be.")
                                         .arg(info.device));
            return;
        }
        ShrinkDialog dialog(this, info, minBytes, maxBytes);
        if (dialog.exec() != QDialog::Accepted) return;
        qint64 newBytes = dialog.newBytes();
        if (newBytes < minBytes) newBytes = minBytes;
        const auto answer = QMessageBox::warning(
            this, "Retract partition",
            QStringLiteral("Shrink %1 to %2?\n\n%3 of space will be freed.\n\n"
                           "The filesystem will be checked and shrunk. Make a backup first. "
                           "Do not turn off the computer during this operation.")
                .arg(info.device, humanBytes(newBytes), humanBytes(info.size - newBytes)),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer != QMessageBox::Yes) return;
        const QString device = info.device;
        appendLog(QStringLiteral("--- Retract %1 ---").arg(device));
        startJob([device, newBytes](const std::function<void(const QString &)> &log) {
            const SizeResult result = shrinkPartition(device, newBytes, log, false);
            return QStringLiteral("Retracted %1 to %2.").arg(device, humanBytes(result.newBytes));
        });
    }

    void powerAction(const QString &action) {
        if (busy()) return;
        const QString label = action == "reboot" ? "Restart the computer?"
                                                 : "Shut down the computer?";
        if (QMessageBox::question(this, "sabyOS Recovery", label,
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) !=
            QMessageBox::Yes)
            return;
        const QString systemctl = toolPath("systemctl");
        if (!systemctl.isEmpty()) {
            QProcess::startDetached(systemctl, {action});
        } else if (!toolPath(action).isEmpty()) {
            QProcess::startDetached(action, {});
        } else {
            appendLog(QStringLiteral("Could not %1: systemctl was not found.").arg(action));
        }
    }

    bool m_recovery = false;
    bool m_isRoot = false;
    QList<PartInfo> m_parts;
    QComboBox *m_combo = nullptr;
    QPushButton *m_refreshBtn = nullptr;
    QPushButton *m_expandBtn = nullptr;
    QPushButton *m_shrinkBtn = nullptr;
    QPushButton *m_restartBtn = nullptr;
    QPushButton *m_powerBtn = nullptr;
    QProgressBar *m_bar = nullptr;
    QPlainTextEdit *m_logView = nullptr;
    QHash<QString, QLabel *> m_detail;
    QPointer<QThread> m_worker;
};

static int g_argc = 0;
static char **g_argv = nullptr;

static int guiMain(bool recovery, const QString &screenshot) {
    if (!screenshot.isEmpty() && qEnvironmentVariableIsEmpty("DISPLAY") &&
        qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY"))
        qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(g_argc, g_argv);
    QIcon::setThemeName(gTheme.iconTheme);
    app.setApplicationName("sabyOS Storage Space");
    StorageWindow win(recovery);
    win.show();
    if (!screenshot.isEmpty()) {
        QTimer::singleShot(900, &app, [&win, &app, screenshot]() {
            win.grab().save(screenshot);
            app.quit();
        });
    }
    return app.exec();
}

int main(int argc, char **argv) {
    g_argc = argc;
    g_argv = argv;
    qputenv("PATH", "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin");
    QStringList args;
    for (int i = 1; i < argc; ++i) args.append(QString::fromLocal8Bit(argv[i]));

    bool recovery = args.removeAll("--recovery") > 0;
    if (args.contains("-h") || args.contains("--help")) {
        QTextStream(stdout) << STORAGE_USAGE;
        return 0;
    }
    QString screenshot;
    const int shotIdx = args.indexOf("--screenshot");
    if (shotIdx >= 0) {
        if (shotIdx + 1 >= args.size()) {
            QTextStream(stderr) << "Usage: sabyos-storage --screenshot FILE\n";
            return 2;
        }
        screenshot = args.at(shotIdx + 1);
        args.removeAt(shotIdx + 1);
        args.removeAt(shotIdx);
    }
    gTheme = Theme::load();

    bool dryRun = args.removeAll("--dry-run") > 0;

    if (args.contains("--list")) {
        try {
            return cliList();
        } catch (const StorageError &exc) {
            QTextStream(stderr) << "Error: " << exc.message << "\n";
            return 1;
        }
    }
    if (args.contains("--expand")) {
        const int idx = args.indexOf("--expand");
        if (idx + 1 >= args.size()) {
            QTextStream(stderr) << "Usage: sabyos-storage --expand DEVICE [--dry-run]\n";
            return 2;
        }
        const QString device = args.at(idx + 1);
        try {
            auto log = [](const QString &text) { QTextStream(stdout) << text << "\n"; };
            const SizeResult result = expandPartition(device, log, dryRun);
            QTextStream(stdout) << (dryRun ? "Would expand " : "Expanded ") << result.device
                                << ": " << humanBytes(result.oldBytes) << " -> "
                                << humanBytes(result.newBytes) << "\n";
            return 0;
        } catch (const StorageError &exc) {
            QTextStream(stderr) << "Error: " << exc.message << "\n";
            return 1;
        }
    }
    if (args.contains("--shrink")) {
        const int idx = args.indexOf("--shrink");
        if (idx + 2 >= args.size()) {
            QTextStream(stderr) << "Usage: sabyos-storage --shrink DEVICE SIZE_MB [--dry-run]\n";
            return 2;
        }
        const QString device = args.at(idx + 1);
        bool ok = false;
        const qint64 sizeMb = args.at(idx + 2).toLongLong(&ok);
        if (!ok) {
            QTextStream(stderr) << "Error: SIZE_MB must be a number.\n";
            return 2;
        }
        try {
            auto log = [](const QString &text) { QTextStream(stdout) << text << "\n"; };
            const SizeResult result = shrinkPartition(device, sizeMb * MIB, log, dryRun);
            QTextStream(stdout) << (dryRun ? "Would retract " : "Retracted ") << result.device
                                << ": " << humanBytes(result.oldBytes) << " -> "
                                << humanBytes(result.newBytes) << "\n";
            return 0;
        } catch (const StorageError &exc) {
            QTextStream(stderr) << "Error: " << exc.message << "\n";
            return 1;
        }
    }
    if (!args.isEmpty()) {
        QTextStream(stderr) << "Unknown option: " << args.join(" ") << "\n";
        return 2;
    }
    return guiMain(recovery, screenshot);
}

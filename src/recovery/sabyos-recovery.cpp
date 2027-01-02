// sabyOS Recovery - C++ / Qt5 Widgets (no Python)
//
// Repair sabyOS, Windows and partition tables after a failed install.
//
// The installer saves the partition table of every disk to
// /var/lib/sabyos/recovery/<time>/ before it changes a disk. This app can put a
// saved partition table back, repair the Windows boot files, repair the sabyOS
// GRUB boot loader, and start TestDisk to find lost partitions and files.
//
// Usage (GUI):
//   sabyos-recovery                 open the recovery app
//   sabyos-recovery --recovery      open full screen (Recovery boot entry)
//
// Usage (terminal, as root):
//   sabyos-recovery --info                 show disks and partitions
//   sabyos-recovery --scan-windows         find Windows installations and boot entries
//   sabyos-recovery --backup [--dir D]     save the partition tables
//   sabyos-recovery --list-backups         list saved partition-table backups
//   sabyos-recovery --restore DIR [--disk /dev/sdX]
//   sabyos-recovery --repair-windows       fix the NTFS dirty flag and add the Windows boot entry
//   sabyos-recovery --repair-sabyos        reinstall the sabyOS GRUB boot loader
//   sabyos-recovery --testdisk [DEVICE]    start TestDisk (partition recovery)
//   sabyos-recovery --photorec [DEVICE]    start PhotoRec (file recovery)
//   sabyos-recovery --rescue-files DEST [--source DEV]
//                                          copy Windows user files to DEST
#include <QtWidgets>
#include <QtGui>
#include <QtCore>

#include <algorithm>
#include <cerrno>
#include <functional>
#include <sys/stat.h>
#include <unistd.h>

static const QString RECOVERY_DIR = "/var/lib/sabyos/recovery";
static const QString ESP_PARTTYPE = "c12a7328-f81f-11d2-ba4b-00a0c93ec93b";
static const QStringList SEARCH_DIRS = {"/usr/sbin", "/sbin", "/usr/bin", "/bin",
                                        "/usr/local/sbin", "/usr/local/bin"};
static const int BACKUP_KEEP = 12;
static const QString RESCUE_MOUNT = "/run/sabyos-recovery-rescue";

static std::function<void(const QString &)> gOut;

static void out(const QString &text = QString()) {
    if (gOut) {
        gOut(text);
    } else {
        QTextStream(stdout) << text << "\n";
        std::fflush(stdout);
    }
}

// ---------------------------------------------------------------------------
// Theme (same palette as sabyos-settings / winver)
// ---------------------------------------------------------------------------
struct Theme {
    QString id, iconTheme;
    QHash<QString, QString> c;

    static QString root() { return QString::fromLocal8Bit(qgetenv("SABYOS_ROOT")).trimmed(); }

    static QString normalize(QString value) {
        value = value.trimmed().toLower().replace('_', '-');
        if (value == "dex-pink" || value == "pink" || value == "dexpink" || value == "dex")
            return "dex-pink";
        return "saby-green";
    }

    static QHash<QString, QString> green() {
        return {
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
    }

    static QHash<QString, QString> pink() {
        return {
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
        t.iconTheme = t.id == "dex-pink" ? "DexPink" : "SabyGreen";
        t.c = t.id == "dex-pink" ? pink() : green();
        return t;
    }

    QString qss(QString tpl) const {
        static const QRegularExpression rx("(@[a-zA-Z_0-9]+)");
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

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------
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

static QString commandPath(const QString &name) {
    if (name.contains('/')) {
        QFileInfo fi(name);
        return (fi.isFile() && fi.isExecutable()) ? name : QString();
    }
    const QString found = QStandardPaths::findExecutable(name);
    if (!found.isEmpty()) return found;
    for (const QString &folder : SEARCH_DIRS) {
        const QString path = rootPath(folder + "/" + name);
        QFileInfo fi(path);
        if (fi.isFile() && fi.isExecutable()) return path;
    }
    return QString();
}

struct RunResult {
    int rc = 0;
    QString out;
};

static RunResult runCmd(const QStringList &cmd, int timeoutSeconds = 60,
                        const QString &stdinPath = QString()) {
    QProcess proc;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("LC_ALL", "C");
    proc.setProcessEnvironment(env);
    proc.setProcessChannelMode(QProcess::MergedChannels);
    proc.setProgram(cmd.first());
    proc.setArguments(cmd.mid(1));
    if (!stdinPath.isEmpty()) proc.setStandardInputFile(stdinPath);
    proc.start();
    if (!proc.waitForStarted(8000)) {
        return RunResult{127, proc.errorString()};
    }
    proc.closeWriteChannel();
    if (!proc.waitForFinished(timeoutSeconds * 1000)) {
        proc.kill();
        proc.waitForFinished(1000);
        return RunResult{124, QStringLiteral("timeout after %1 seconds").arg(timeoutSeconds)};
    }
    const int rc = proc.exitStatus() == QProcess::NormalExit ? proc.exitCode() : 127;
    return RunResult{rc, QString::fromUtf8(proc.readAllStandardOutput())};
}

static bool needRoot() {
    if (::geteuid() != 0) {
        out("This action needs administrator rights. Run it with: sudo sabyos-recovery ...");
        return false;
    }
    return true;
}

static bool writeTextFile(const QString &path, const QString &text, bool privateMode = false) {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    f.write(text.toUtf8());
    f.close();
    if (privateMode)
        f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    return true;
}

static QString lastLinesJoined(const QString &text, int count, const QString &sep) {
    const QStringList lines = text.split('\n', Qt::SkipEmptyParts);
    const int start = std::max(0, static_cast<int>(lines.size()) - count);
    QStringList picked;
    for (int i = start; i < lines.size(); ++i) picked << lines.at(i).trimmed();
    return picked.join(sep);
}

static QString humanSize(qint64 num) {
    double value = static_cast<double>(num < 0 ? 0 : num);
    static const char *units[] = {"B", "KB", "MB", "GB"};
    for (int i = 0; i < 4; ++i) {
        if (value < 1024.0) {
            if (i == 0) return QString::number(static_cast<qint64>(value)) + " B";
            return QString::number(value, 'f', 1) + " " + QString::fromLatin1(units[i]);
        }
        value /= 1024.0;
    }
    return QString::number(value / 1024.0, 'f', 1) + " TB";
}

// ---------------------------------------------------------------------------
// Disks and partitions
// ---------------------------------------------------------------------------
struct Part {
    QString name, kname, path, type, fstype, parttype, label, mountpoint;
    qint64 size = 0;
    int partn = -1;
};

struct Disk {
    QString path;
    qint64 size = 0;
    QString pttype;
    QList<Part> parts;
};

static QString jstr(const QJsonObject &o, const QString &key) {
    const QJsonValue v = o.value(key);
    if (v.isString()) return v.toString();
    if (v.isDouble()) return QString::number(static_cast<qint64>(v.toDouble()));
    return QString();
}

static Part parsePart(const QJsonObject &o) {
    Part p;
    p.name = jstr(o, "name");
    p.kname = jstr(o, "kname");
    p.path = jstr(o, "path");
    if (p.path.isEmpty()) p.path = "/dev/" + (p.kname.isEmpty() ? p.name : p.kname);
    p.type = jstr(o, "type");
    p.fstype = jstr(o, "fstype");
    p.parttype = jstr(o, "parttype");
    p.label = jstr(o, "label");
    p.mountpoint = jstr(o, "mountpoint");
    p.size = o.value("size").toVariant().toLongLong();
    const QJsonValue pn = o.value("partn");
    if (pn.isDouble()) p.partn = static_cast<int>(pn.toDouble());
    else if (pn.isString()) {
        bool ok = false;
        const int v = pn.toString().toInt(&ok);
        if (ok) p.partn = v;
    }
    if (p.partn < 0) {
        static const QRegularExpression rx("(\\d+)$");
        const auto m = rx.match(p.name);
        if (m.hasMatch()) p.partn = m.captured(1).toInt();
    }
    return p;
}

static void collectParts(const QJsonObject &node, QList<Part> &parts) {
    for (const QJsonValue &cv : node.value("children").toArray()) {
        const QJsonObject child = cv.toObject();
        if (jstr(child, "type") == "part") parts.append(parsePart(child));
        collectParts(child, parts);
    }
}

static QList<Disk> listDisks() {
    QList<Disk> disks;
    const QString lsblk = commandPath("lsblk");
    if (lsblk.isEmpty()) return disks;
    const RunResult res = runCmd({lsblk, "-J", "-b", "-o",
                                  "NAME,KNAME,PATH,TYPE,FSTYPE,PARTTYPE,LABEL,MOUNTPOINT,SIZE,PTTYPE"},
                                 30);
    if (res.rc != 0) return disks;
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(res.out.toUtf8(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return disks;
    for (const QJsonValue &v : doc.object().value("blockdevices").toArray()) {
        const QJsonObject o = v.toObject();
        if (jstr(o, "type") != "disk") continue;
        Disk d;
        d.path = jstr(o, "path");
        if (d.path.isEmpty()) d.path = "/dev/" + jstr(o, "name");
        d.size = o.value("size").toVariant().toLongLong();
        d.pttype = jstr(o, "pttype");
        collectParts(o, d.parts);
        disks.append(d);
    }
    return disks;
}

static QString partPath(const Part &p) {
    if (!p.path.isEmpty()) return p.path;
    return "/dev/" + (p.kname.isEmpty() ? p.name : p.kname);
}

static bool isLiveMedium(const Disk &disk) {
    for (const Part &part : disk.parts) {
        const QString mp = part.mountpoint;
        if (mp.startsWith("/run/live") || mp.startsWith("/lib/live") || mp.startsWith("/cdrom"))
            return true;
        if (part.fstype == "iso9660") return true;
    }
    return false;
}

static void showInfo() {
    out("Disks and partitions:");
    for (const Disk &disk : listDisks()) {
        const QString live = isLiveMedium(disk) ? "  [live medium]" : "";
        out(QStringLiteral("  %1  %2  table=%3  %4 GB%5")
                .arg(disk.path)
                .arg(disk.size)
                .arg(disk.pttype.isEmpty() ? QStringLiteral("?") : disk.pttype)
                .arg(disk.size / (1024LL * 1024 * 1024))
                .arg(live));
        for (const Part &part : disk.parts) {
            const bool efi = part.parttype.toLower() == ESP_PARTTYPE;
            out(QStringLiteral("    %1 %2 %3 %4 %5")
                    .arg(partPath(part), -14)
                    .arg(part.fstype.isEmpty() ? QStringLiteral("-") : part.fstype, -8)
                    .arg(part.label.isEmpty() ? QStringLiteral("-") : part.label, -8)
                    .arg(efi ? QStringLiteral("[EFI] ") : QString(), part.mountpoint));
        }
    }
}

// ---------------------------------------------------------------------------
// Windows detection
// ---------------------------------------------------------------------------
static QSet<QString> ntfsNames(const QString &path) {
    QSet<QString> names;
    const QString ntfsls = commandPath("ntfsls");
    if (ntfsls.isEmpty()) return names;
    const RunResult res = runCmd({ntfsls, "-f", "-p", "/", path}, 20);
    if (res.rc != 0) return names;
    for (const QString &line : res.out.split('\n')) {
        QString s = line.trimmed();
        while (s.startsWith('/')) s.remove(0, 1);
        while (s.endsWith('/')) s.chop(1);
        if (!s.isEmpty()) names.insert(s.toLower());
    }
    return names;
}

static bool ntfsIsWindows(const QString &path) {
    const QSet<QString> names = ntfsNames(path);
    if (names.isEmpty()) return false;
    return names.contains("windows") || names.contains("bootmgr") || names.contains("bootnxt") ||
           names.contains("program files") || names.contains("program files (x86)");
}

static bool fatHasMicrosoft(const QString &path) {
    const QString mdir = commandPath("mdir");
    if (mdir.isEmpty()) return false;
    for (const QString &target : {"::/EFI/Microsoft", "::/efi/microsoft", "::/EFI", "::/efi"}) {
        const RunResult res = runCmd({mdir, "-i", path, target}, 20);
        if (res.rc != 0) continue;
        if (target.toLower().endsWith("microsoft") || res.out.toLower().contains("microsoft"))
            return true;
    }
    return false;
}

struct WinFound {
    QStringList ntfs, esp;
};

static WinFound findWindows() {
    WinFound found;
    for (const Disk &disk : listDisks()) {
        for (const Part &part : disk.parts) {
            const QString path = partPath(part);
            if (path.isEmpty() || !QFileInfo::exists(path)) continue;
            const QString fstype = part.fstype.toLower();
            const QString parttype = part.parttype.toLower();
            const QString label = part.label.toLower();
            if (fstype.startsWith("ntfs") || fstype == "fuseblk") {
                if (ntfsIsWindows(path)) found.ntfs.append(path);
            }
            if ((fstype == "vfat" || fstype == "fat" || fstype == "fat32" || fstype == "msdos") &&
                (parttype == ESP_PARTTYPE ||
                 label == "efi" || label == "esp" || label == "system" ||
                 label == "efi system partition")) {
                if (fatHasMicrosoft(path)) found.esp.append(path);
            }
        }
    }
    return found;
}

static QStringList windowsEfiEntries() {
    QStringList result;
    const QString efi = commandPath("efibootmgr");
    if (efi.isEmpty() || !QDir("/sys/firmware/efi").exists()) return result;
    const RunResult res = runCmd({efi}, 20);
    if (res.rc != 0) return result;
    for (const QString &line : res.out.split('\n')) {
        const QString low = line.toLower();
        if (low.contains("windows") || low.contains("sabyos")) result << line.trimmed();
    }
    return result;
}

static WinFound showWindowsScan() {
    out("Windows scan:");
    const WinFound found = findWindows();
    if (found.ntfs.isEmpty() && found.esp.isEmpty())
        out("  No Windows installation was found on the disks.");
    for (const QString &path : found.ntfs) out("  Windows files: " + path);
    for (const QString &path : found.esp) out("  Windows EFI boot files: " + path);
    for (const QString &line : windowsEfiEntries()) out("  UEFI boot entry: " + line);
    if (!QDir("/sys/firmware/efi").exists())
        out("  This boot is legacy BIOS (no UEFI boot entries).");
    return found;
}

// ---------------------------------------------------------------------------
// Partition-table backups
// ---------------------------------------------------------------------------
static void pruneBackups(const QString &destRoot = RECOVERY_DIR) {
    QDir root(destRoot);
    if (!root.exists()) return;
    QStringList names;
    for (const QString &n : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (QFileInfo::exists(root.filePath(n) + "/backup.json")) names << n;
    }
    std::sort(names.begin(), names.end());
    for (int i = 0; i < names.size() - BACKUP_KEEP; ++i)
        QDir(root.filePath(names.at(i))).removeRecursively();
}

static QString makeBackup(const QString &destRoot = RECOVERY_DIR, const QString &reason = "manual") {
    const QString sfdisk = commandPath("sfdisk");
    const QString sgdisk = commandPath("sgdisk");
    QDir().mkpath(destRoot);
    const QString stamp = QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss");
    QString folder = destRoot + "/" + stamp;
    int suffix = 1;
    while (QFileInfo::exists(folder)) {
        ++suffix;
        folder = QStringLiteral("%1/%2-%3").arg(destRoot, stamp).arg(suffix);
    }
    QDir().mkpath(folder);
    QJsonObject manifest;
    manifest.insert("format", 1);
    manifest.insert("time", QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss"));
    manifest.insert("reason", reason);
    QJsonArray diskEntries;
    QString efiText, lsblkText;
    for (const Disk &disk : listDisks()) {
        const QString path = disk.path;
        if (path.isEmpty() || !QFileInfo::exists(path) || isLiveMedium(disk)) continue;
        const QString name = QFileInfo(path).fileName();
        QJsonObject entry;
        entry.insert("disk", path);
        entry.insert("size", static_cast<double>(disk.size));
        entry.insert("pttype", disk.pttype);
        entry.insert("sfdisk", "");
        entry.insert("sgdisk", "");
        entry.insert("table", "");
        if (!sfdisk.isEmpty()) {
            RunResult res = runCmd({sfdisk, "--dump", path}, 30);
            if (res.rc == 0 && res.out.contains("label:")) {
                const QString dump = folder + "/" + name + ".sfdisk";
                if (writeTextFile(dump, res.out, true)) entry.insert("sfdisk", name + ".sfdisk");
            }
            res = runCmd({sfdisk, "--list", path}, 30);
            if (res.rc == 0) {
                const QString table = folder + "/" + name + "-table.txt";
                if (writeTextFile(table, res.out)) entry.insert("table", name + "-table.txt");
            }
        }
        if (!sgdisk.isEmpty() && disk.pttype == "gpt") {
            const QString gpt = folder + "/" + name + ".gpt.bak";
            const RunResult res = runCmd({sgdisk, "--backup=" + gpt, path}, 30);
            if (res.rc == 0 && QFileInfo::exists(gpt)) {
                QFile::setPermissions(gpt, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
                entry.insert("sgdisk", name + ".gpt.bak");
            }
        }
        diskEntries.append(entry);
    }
    manifest.insert("disks", diskEntries);
    const QString lsblk = commandPath("lsblk");
    if (!lsblk.isEmpty()) {
        const RunResult res = runCmd({lsblk, "-a", "-o",
                                      "NAME,KNAME,PATH,TYPE,SIZE,FSTYPE,LABEL,PARTTYPE,MOUNTPOINT"},
                                     30);
        if (res.rc == 0) {
            lsblkText = res.out;
            writeTextFile(folder + "/lsblk.txt", res.out);
        }
    }
    manifest.insert("lsblk", lsblkText);
    const QString efi = commandPath("efibootmgr");
    if (!efi.isEmpty() && QDir("/sys/firmware/efi").exists()) {
        const RunResult res = runCmd({efi, "-v"}, 20);
        if (res.rc == 0) {
            efiText = res.out;
            writeTextFile(folder + "/efibootmgr.txt", res.out);
        }
    }
    manifest.insert("efibootmgr", efiText);
    writeTextFile(folder + "/backup.json",
                  QString::fromUtf8(QJsonDocument(manifest).toJson(QJsonDocument::Indented)) + "\n");
    pruneBackups(destRoot);
    out(QStringLiteral("Saved partition-table backup: %1 (%2 disk(s))")
            .arg(folder).arg(diskEntries.size()));
    return folder;
}

static QList<QJsonObject> listBackups(const QString &destRoot = RECOVERY_DIR) {
    QList<QJsonObject> backups;
    QDir root(destRoot);
    if (!root.exists()) return backups;
    QStringList names;
    for (const QString &n : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (QFileInfo::exists(root.filePath(n) + "/backup.json")) names << n;
    }
    std::sort(names.begin(), names.end());
    for (const QString &name : names) {
        const QString folder = root.filePath(name);
        QFile f(folder + "/backup.json");
        if (!f.open(QIODevice::ReadOnly)) continue;
        QJsonParseError err;
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject()) continue;
        QJsonObject data = doc.object();
        data.insert("folder", folder);
        backups.append(data);
    }
    return backups;
}

static QList<QJsonObject> showBackups() {
    const QList<QJsonObject> backups = listBackups();
    if (backups.isEmpty()) {
        out(QStringLiteral("No partition-table backups were found in %1.").arg(RECOVERY_DIR));
        out("The installer makes one before it changes a disk. You can also run: sabyos-recovery --backup");
        return backups;
    }
    out(QStringLiteral("Partition-table backups in %1:").arg(RECOVERY_DIR));
    for (const QJsonObject &data : backups) {
        QStringList disks;
        for (const QJsonValue &dv : data.value("disks").toArray()) {
            const QJsonObject d = dv.toObject();
            disks << (d.value("disk").toString().isEmpty() ? QStringLiteral("?")
                                                            : d.value("disk").toString());
        }
        out(QStringLiteral("  %1  %2  [%3]  disks: %4")
                .arg(data.value("folder").toString(),
                     data.value("time").toString(QStringLiteral("?")),
                     data.value("reason").toString(QStringLiteral("?")),
                     disks.isEmpty() ? QStringLiteral("none") : disks.join(", ")));
    }
    return backups;
}

static int restoreBackup(const QString &folder, const QString &onlyDisk = QString()) {
    const QString sfdisk = commandPath("sfdisk");
    if (sfdisk.isEmpty()) {
        out("sfdisk is missing. It is part of the util-linux package.");
        return 1;
    }
    const QString manifestPath = folder + "/backup.json";
    if (!QFileInfo::exists(manifestPath)) {
        out(QStringLiteral("Not a sabyOS recovery backup folder (backup.json is missing): %1").arg(folder));
        return 1;
    }
    QFile f(manifestPath);
    if (!f.open(QIODevice::ReadOnly)) {
        out(QStringLiteral("Not a sabyOS recovery backup folder (backup.json is missing): %1").arg(folder));
        return 1;
    }
    const QJsonObject data = QJsonDocument::fromJson(f.readAll()).object();
    QList<QJsonObject> targets;
    for (const QJsonValue &dv : data.value("disks").toArray()) {
        const QJsonObject d = dv.toObject();
        if (onlyDisk.isEmpty() || d.value("disk").toString() == onlyDisk) targets.append(d);
    }
    if (targets.isEmpty()) {
        out(QStringLiteral("No saved disk in this backup matches %1.")
                .arg(onlyDisk.isEmpty() ? QStringLiteral("(none)") : onlyDisk));
        return 1;
    }
    int rcAll = 0;
    for (const QJsonObject &entry : targets) {
        const QString disk = entry.value("disk").toString();
        const QString sfName = entry.value("sfdisk").toString();
        const QString dump = folder + "/" + sfName;
        if (disk.isEmpty() || sfName.isEmpty() || !QFileInfo::exists(dump)) {
            out(QStringLiteral("  %1: no saved partition table, skipped.").arg(disk));
            rcAll = 1;
            continue;
        }
        out(QStringLiteral("  Restoring the partition table of %1 from %2 ...")
                .arg(disk, QFileInfo(dump).fileName()));
        const RunResult res = runCmd({sfdisk, "--force", "--no-reread", disk}, 60, dump);
        if (res.rc != 0) {
            out(QStringLiteral("  sfdisk failed on %1: %2")
                    .arg(disk, lastLinesJoined(res.out, 3, " | ")));
            rcAll = 1;
            continue;
        }
        const QString partprobe = commandPath("partprobe");
        if (!partprobe.isEmpty()) runCmd({partprobe, disk}, 30);
        else runCmd({"blockdev", "--rereadpt", disk}, 30);
        out(QStringLiteral("  Partition table of %1 is back. Run partprobe or restart the computer "
                           "if the partitions do not show up.").arg(disk));
    }
    out("Note: a partition-table backup puts partition entries back. It does not "
        "bring back files that a new filesystem overwrote. Use TestDisk or "
        "PhotoRec (buttons in this app) to look for lost partitions and files.");
    return rcAll == 0 ? 0 : 1;
}

// ---------------------------------------------------------------------------
// Repair Windows
// ---------------------------------------------------------------------------
static bool diskAndPart(const QString &partPathStr, QString *diskPath, int *partNum) {
    for (const Disk &disk : listDisks()) {
        for (const Part &part : disk.parts) {
            if (partPath(part) == partPathStr) {
                int num = part.partn;
                if (num < 0) {
                    QString digits;
                    for (int i = part.name.size() - 1; i >= 0; --i) {
                        if (part.name.at(i).isDigit()) digits.prepend(part.name.at(i));
                        else break;
                    }
                    if (!digits.isEmpty()) num = digits.toInt();
                }
                if (diskPath) *diskPath = disk.path;
                if (partNum) *partNum = num;
                return true;
            }
        }
    }
    return false;
}

static int repairWindows() {
    out("Repairing Windows boot and NTFS state ...");
    int rcAll = 0;
    const WinFound found = showWindowsScan();
    if (found.ntfs.isEmpty() && found.esp.isEmpty()) {
        out("No Windows installation was found. Nothing to repair.");
        return 1;
    }
    const QString ntfsfix = commandPath("ntfsfix");
    for (const QString &path : found.ntfs) {
        if (ntfsfix.isEmpty()) {
            out("ntfsfix is missing (ntfs-3g package).");
            rcAll = 1;
            break;
        }
        out(QStringLiteral("  Checking and clearing the dirty flag on %1 ...").arg(path));
        const RunResult res = runCmd({ntfsfix, "-d", path}, 120);
        if (res.rc != 0) {
            out(QStringLiteral("  ntfsfix reported a problem on %1: %2")
                    .arg(path, lastLinesJoined(res.out, 3, " | ")));
            rcAll = 1;
        } else {
            out(QStringLiteral("  %1 is clean.").arg(path));
        }
    }
    if (!found.esp.isEmpty() && QDir("/sys/firmware/efi").exists()) {
        const QString efibootmgr = commandPath("efibootmgr");
        const QStringList entries = windowsEfiEntries();
        bool hasWindows = false;
        for (const QString &line : entries)
            if (line.toLower().contains("windows boot manager")) hasWindows = true;
        if (!efibootmgr.isEmpty() && !hasWindows) {
            for (const QString &esp : found.esp) {
                QString diskPath;
                int partNum = -1;
                if (!diskAndPart(esp, &diskPath, &partNum) || diskPath.isEmpty() || partNum < 0)
                    continue;
                out(QStringLiteral("  Adding the UEFI boot entry for Windows on %1 ...").arg(esp));
                const RunResult res =
                    runCmd({efibootmgr, "--create", "--disk", diskPath, "--part",
                            QString::number(partNum), "--label", "Windows Boot Manager",
                            "--loader", "\\EFI\\Microsoft\\Boot\\bootmgfw.efi"}, 30);
                if (res.rc == 0)
                    out(QStringLiteral("  Windows Boot Manager entry added. New boot order: %1")
                            .arg(res.out.trimmed()));
                else {
                    out(QStringLiteral("  Could not add the Windows boot entry: %1")
                            .arg(lastLinesJoined(res.out, 3, " | ")));
                    rcAll = 1;
                }
                break;
            }
        } else if (hasWindows) {
            out("  A Windows Boot Manager UEFI entry already exists.");
        } else {
            out("  efibootmgr is missing; the Windows UEFI entry was not checked.");
        }
    }
    if (!commandPath("update-grub").isEmpty()) {
        out("  Tip: after this, run sabyOS boot repair (or 'update-grub' in sabyOS) so the "
            "boot menu shows Windows again.");
    }
    return rcAll;
}

// ---------------------------------------------------------------------------
// Windows file rescue
// ---------------------------------------------------------------------------
static const QSet<QString> PROFILE_SKIP = {"public", "default", "default user", "all users",
                                           "defaultuser0", "wdagutilityaccount", "localservice",
                                           "networkservice"};
static const QStringList PROFILE_FOLDERS = {"Desktop", "Documents", "Downloads", "Pictures",
                                            "Music", "Videos", "Favorites", "Contacts", "Links",
                                            "Saved Games", "Searches", "OneDrive"};

static bool ntfsHasWindowsData(const QString &path) {
    const QSet<QString> names = ntfsNames(path);
    if (names.isEmpty()) return false;
    return names.contains("users") || names.contains("windows") || names.contains("bootmgr") ||
           names.contains("bootnxt") || names.contains("program files") ||
           names.contains("program files (x86)");
}

static QStringList findWindowsPartitions() {
    QStringList parts;
    for (const Disk &disk : listDisks()) {
        if (isLiveMedium(disk)) continue;
        for (const Part &part : disk.parts) {
            const QString path = partPath(part);
            if (path.isEmpty() || parts.contains(path) || !QFileInfo::exists(path)) continue;
            const QString fstype = part.fstype.toLower();
            if (!fstype.isEmpty() && !fstype.startsWith("ntfs") && fstype != "fuseblk") continue;
            if (ntfsHasWindowsData(path)) parts.append(path);
        }
    }
    return parts;
}

static bool mountWindowsRo(const QString &dev) {
    runCmd({"umount", "-R", RESCUE_MOUNT}, 30);
    QDir().mkpath(RESCUE_MOUNT);
    const QList<QStringList> attempts = {
        {"mount", "-t", "ntfs-3g", "-o", "ro,force", dev, RESCUE_MOUNT},
        {"mount", "-t", "ntfs3", "-o", "ro", dev, RESCUE_MOUNT},
        {"mount", "-t", "ntfs-3g", "-o", "ro", dev, RESCUE_MOUNT},
    };
    for (const QStringList &cmd : attempts) {
        if (runCmd(cmd, 90).rc == 0) return true;
    }
    return false;
}

static QList<QPair<QString, QString>> windowsProfiles(const QString &mount) {
    QList<QPair<QString, QString>> profiles;
    const QString users = mount + "/Users";
    QDir dir(users);
    if (!dir.exists()) return profiles;
    for (const QString &name : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QString low = name.toLower();
        if (PROFILE_SKIP.contains(low) || low.startsWith(".")) continue;
        const QString folder = users + "/" + name;
        if (QFileInfo(folder).isDir()) profiles.append(qMakePair(name, folder));
    }
    return profiles;
}

static void countTree(const QString &path, qint64 &files, qint64 &size) {
    QDir dir(path);
    const QFileInfoList entries =
        dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    for (const QFileInfo &fi : entries) {
        if (fi.isDir() && !fi.isSymLink()) {
            countTree(fi.absoluteFilePath(), files, size);
        } else {
            ++files;
            struct stat st;
            if (::lstat(fi.absoluteFilePath().toLocal8Bit().constData(), &st) == 0)
                size += st.st_size;
        }
    }
}

static void copyTree(const QString &src, const QString &dst, QStringList &skipped) {
    QDir().mkpath(dst);
    const QFileInfoList entries = QDir(src).entryInfoList(
        QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    for (const QFileInfo &fi : entries) {
        const QString s = fi.absoluteFilePath();
        const QString d = dst + "/" + fi.fileName();
        if (fi.isSymLink()) {
            const QString target = fi.symLinkTarget();
            QString resolved = target;
            if (!target.startsWith("/")) resolved = QFileInfo(s).absolutePath() + "/" + target;
            if (target.isEmpty() || !QFileInfo::exists(resolved)) continue; // dangling link
            if (::symlink(target.toLocal8Bit().constData(), d.toLocal8Bit().constData()) != 0)
                skipped.append(QStringLiteral("%1: %2").arg(s, QString::fromLocal8Bit(strerror(errno))));
        } else if (fi.isDir()) {
            QDir().mkpath(d);
            copyTree(s, d, skipped);
        } else {
            if (!QFile::copy(s, d)) skipped.append(QStringLiteral("%1: copy failed").arg(s));
        }
    }
}

static int rescueWindowsFiles(const QString &destIn, const QString &onlySource = QString()) {
    if (destIn.isEmpty()) {
        out("Give a destination folder, for example a USB disk: sabyos-recovery --rescue-files /media/user/USB");
        return 1;
    }
    QString dest = destIn;
    if (dest.startsWith("~/")) dest = QDir::homePath() + dest.mid(1);
    else if (dest == "~") dest = QDir::homePath();
    dest = QDir(dest).absolutePath();
    if (!QDir().mkpath(dest)) {
        out(QStringLiteral("Cannot make the destination folder %1: permission denied").arg(dest));
        return 1;
    }
    if (!QFileInfo(dest).isDir() || !QFileInfo(dest).isWritable()) {
        out(QStringLiteral("The destination folder is not writable: %1").arg(dest));
        return 1;
    }
    QStringList parts = findWindowsPartitions();
    if (!onlySource.isEmpty()) parts = QStringList{onlySource};
    if (parts.isEmpty()) {
        out("No NTFS partition with Windows or Windows user folders was found.");
        out("A BitLocker-encrypted disk cannot be read on Linux without the recovery key.");
        return 1;
    }
    const QString stamp = QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss");
    const QString root = dest + "/sabyOS-Windows-files-" + stamp;
    out("sabyOS Windows file rescue");
    out("Destination: " + root);
    out("The Windows disks are mounted READ-ONLY. Nothing on them is changed.");
    qint64 totalFiles = 0, totalBytes = 0;
    int problems = 0;
    bool copiedAny = false;
    for (const QString &dev : parts) {
        out("");
        out("Disk partition " + dev + ":");
        if (!mountWindowsRo(dev)) {
            out(QStringLiteral("  Could not mount %1 read-only (BitLocker, or a damaged file system).").arg(dev));
            ++problems;
            continue;
        }
        const auto profiles = windowsProfiles(RESCUE_MOUNT);
        if (profiles.isEmpty()) {
            out("  No Windows user folders (Users\\<name>) were found on this partition.");
            runCmd({"umount", "-R", RESCUE_MOUNT}, 60);
            QDir().rmdir(RESCUE_MOUNT);
            continue;
        }
        const QString diskDir = root + "/" + QFileInfo(dev).fileName();
        for (const auto &profile : profiles) {
            out("  User profile: " + profile.first);
            for (const QString &sub : PROFILE_FOLDERS) {
                const QString src = profile.second + "/" + sub;
                if (!QFileInfo(src).isDir()) continue;
                qint64 files = 0, size = 0;
                countTree(src, files, size);
                if (files == 0) continue;
                const QString dst = diskDir + "/Users/" + profile.first + "/" + sub;
                QStringList skipped;
                copyTree(src, dst, skipped);
                copiedAny = true;
                totalFiles += files;
                totalBytes += size;
                out(QStringLiteral("    %1 %2 file(s), %3 -> %4")
                        .arg(sub, -10).arg(files).arg(humanSize(size), dst));
                for (int i = 0; i < skipped.size() && i < 5; ++i)
                    out("      skipped: " + skipped.at(i));
                if (skipped.size() > 5)
                    out(QStringLiteral("      ... and %1 more skipped file(s)").arg(skipped.size() - 5));
                problems += skipped.size();
            }
        }
        runCmd({"umount", "-R", RESCUE_MOUNT}, 60);
        QDir().rmdir(RESCUE_MOUNT);
    }
    out("");
    if (copiedAny) {
        out(QStringLiteral("Copied %1 file(s), %2, to %3").arg(totalFiles).arg(humanSize(totalBytes), root));
        out("Check the copied files before you erase or reinstall Windows.");
    } else {
        out("No user files were copied.");
    }
    if (problems) out(QStringLiteral("%1 item(s) could not be read or were skipped (see above).").arg(problems));
    return copiedAny ? 0 : 1;
}

// ---------------------------------------------------------------------------
// Repair sabyOS boot
// ---------------------------------------------------------------------------
static bool mountAt(const QString &src, const QString &target, QString *errText = nullptr) {
    QDir().mkpath(target);
    const RunResult res = runCmd({"mount", src, target}, 60);
    if (errText) *errText = res.out;
    return res.rc == 0;
}

static void umountAt(const QString &target) { runCmd({"umount", "-R", target}, 60); }

static QString findSabyosRoot() {
    for (const Disk &disk : listDisks()) {
        for (const Part &part : disk.parts) {
            const QString path = partPath(part);
            if (!part.fstype.toLower().startsWith("ext")) continue;
            const QString tmp = "/run/sabyos-recovery-probe";
            if (!mountAt(path, tmp)) continue;
            const bool found = QFileInfo::exists(tmp + "/etc/sabyos-release");
            umountAt(tmp);
            if (found) return path;
        }
    }
    return QString();
}

static int repairSabyos() {
    out("Repairing the sabyOS boot loader (GRUB) ...");
    const QString rootPart = findSabyosRoot();
    if (rootPart.isEmpty()) {
        out("No installed sabyOS partition was found (no /etc/sabyos-release on any ext2/3/4 partition).");
        return 1;
    }
    out("  sabyOS system partition: " + rootPart);
    QString diskPath;
    int rootNum = -1;
    diskAndPart(rootPart, &diskPath, &rootNum);
    Q_UNUSED(rootNum);
    const QString base = "/run/sabyos-recovery";
    const QString target = base + "/root";
    umountAt(target);
    QString mountErr;
    if (!mountAt(rootPart, target, &mountErr)) {
        out(QStringLiteral("  Could not mount %1: %2").arg(rootPart, mountErr.trimmed()));
        return 1;
    }
    int rcAll = 0;
    const QString efiMount = target + "/boot/efi";
    bool espMounted = false;
    QString espHost;
    try {
        const bool uefi = QDir("/sys/firmware/efi").exists();
        if (uefi) {
            for (const Disk &disk : listDisks()) {
                if (disk.path != diskPath) continue;
                for (const Part &part : disk.parts) {
                    const QString fstype = part.fstype.toLower();
                    if (part.parttype.toLower() == ESP_PARTTYPE &&
                        (fstype == "vfat" || fstype == "fat" || fstype == "fat32")) {
                        espHost = partPath(part);
                        break;
                    }
                }
                if (!espHost.isEmpty()) break;
            }
            if (!espHost.isEmpty()) {
                QDir().mkpath(efiMount);
                espMounted = mountAt(espHost, efiMount);
                if (!espMounted) {
                    // Python sets rc_all = 1 but continues.
                    out(QStringLiteral("  Could not mount the EFI partition %1.").arg(espHost));
                    rcAll = 1;
                }
            }
        }
        for (const QString &rel : {"dev", "dev/pts", "proc", "sys", "run"}) {
            const QString dst = target + "/" + rel;
            QDir().mkpath(dst);
            runCmd({"mount", "--bind", "/" + rel, dst}, 30);
        }
        if (QDir("/sys/firmware/efi").exists()) {
            const QString dst = target + "/sys/firmware/efi";
            QDir().mkpath(dst);
            runCmd({"mount", "--bind", "/sys/firmware/efi", dst}, 30);
        }
        QByteArray resolv;
        {
            QFile rf("/etc/resolv.conf");
            if (rf.open(QIODevice::ReadOnly)) resolv = rf.readAll();
        }
        {
            const QString dstResolv = target + "/etc/resolv.conf";
            if (QFileInfo(dstResolv).isSymLink()) QFile::remove(dstResolv);
            QFile wf(dstResolv);
            if (wf.open(QIODevice::WriteOnly | QIODevice::Truncate)) wf.write(resolv);
        }
        QString grubInstall = target + "/usr/sbin/grub-install";
        QString updateGrub = target + "/usr/sbin/update-grub";
        if (!QFileInfo::exists(grubInstall)) grubInstall = "/usr/sbin/grub-install";
        if (!QFileInfo::exists(updateGrub)) updateGrub = "/usr/sbin/update-grub";
        if (uefi && !espHost.isEmpty()) {
            const RunResult res = runCmd({"chroot", target, grubInstall, "--target=x86_64-efi",
                                          "--efi-directory=/boot/efi", "--bootloader-id=sabyos",
                                          "--recheck", "--no-nvram"}, 300);
            if (res.rc != 0) {
                out(QStringLiteral("  grub-install failed: %1").arg(lastLinesJoined(res.out, 4, " | ")));
                rcAll = 1;
            } else {
                out(QStringLiteral("  GRUB EFI files are installed on %1.").arg(espHost));
            }
            const QString efibootmgr = commandPath("efibootmgr");
            if (!efibootmgr.isEmpty() && !diskPath.isEmpty()) {
                QString efiDisk;
                int espNum = -1;
                diskAndPart(espHost, &efiDisk, &espNum);
                const QStringList entries = windowsEfiEntries();
                bool hasSaby = false;
                for (const QString &line : entries)
                    if (line.toLower().contains("sabyos")) hasSaby = true;
                if (!hasSaby && !efiDisk.isEmpty() && espNum >= 0) {
                    runCmd({efibootmgr, "--create", "--disk", efiDisk, "--part",
                            QString::number(espNum), "--label", "sabyOS", "--loader",
                            "\\EFI\\sabyos\\grubx64.efi"}, 30);
                    out("  Added the sabyOS UEFI boot entry.");
                }
            }
        } else if (!uefi && !diskPath.isEmpty()) {
            const RunResult res = runCmd({"chroot", target, grubInstall, diskPath}, 300);
            if (res.rc != 0) {
                out(QStringLiteral("  grub-install failed: %1").arg(lastLinesJoined(res.out, 4, " | ")));
                rcAll = 1;
            } else {
                out(QStringLiteral("  GRUB is installed in the boot sector of %1.").arg(diskPath));
            }
        }
        const RunResult res = runCmd({"chroot", target, updateGrub}, 300);
        if (res.rc != 0) {
            out(QStringLiteral("  update-grub failed: %1").arg(lastLinesJoined(res.out, 4, " | ")));
            rcAll = 1;
        } else {
            out("  GRUB menu updated.");
            int printed = 0;
            for (const QString &line : res.out.split('\n')) {
                if (printed >= 8) break;
                if (line.contains("Found") || line.toLower().contains("menuentry")) {
                    out("    " + line.trimmed());
                    ++printed;
                }
            }
        }
    } catch (...) {
    }
    for (const QString &rel : {"sys/firmware/efi", "run", "sys", "proc", "dev/pts", "dev", "boot/efi"})
        runCmd({"umount", "-R", target + "/" + rel}, 30);
    umountAt(target);
    if (rcAll == 0) out("sabyOS boot repair finished. Restart the computer to try it.");
    return rcAll;
}

// ---------------------------------------------------------------------------
// TestDisk / PhotoRec
// ---------------------------------------------------------------------------
static QString terminalProgram() {
    for (const QString &name : {"x-terminal-emulator", "lxterminal", "konsole", "xterm"}) {
        const QString path = commandPath(name);
        if (!path.isEmpty()) return path;
    }
    return QString();
}

static int launchTestdisk(const QString &kind, const QString &device = QString()) {
    const QString prog = commandPath(kind);
    if (prog.isEmpty()) {
        out(QStringLiteral("%1 is not installed on this system. Install the testdisk package: "
                           "sudo apt-get install testdisk").arg(kind));
        return 1;
    }
    QStringList argv{prog};
    if (!device.isEmpty()) argv << device;
    const QString term = qEnvironmentVariableIsEmpty("DISPLAY") ? QString() : terminalProgram();
    if (!term.isEmpty()) {
        QStringList args{"-e"};
        args += argv;
        QProcess::startDetached(term, args);
        out(QStringLiteral("%1 opened in a terminal window.").arg(kind));
        return 0;
    }
    QVector<QByteArray> storage;
    for (const QString &a : argv) storage.append(a.toLocal8Bit());
    QVector<char *> raw;
    for (QByteArray &b : storage) raw.append(b.data());
    raw.append(nullptr);
    ::execv(prog.toLocal8Bit().constData(), raw.data());
    return 1;
}

// ---------------------------------------------------------------------------
// GUI
// ---------------------------------------------------------------------------
class RecoveryWindow : public QMainWindow {
public:
    explicit RecoveryWindow(bool fullscreen, const Theme &theme) {
        setWindowTitle("sabyOS Recovery - repair sabyOS, Windows and partitions");
        resize(980, 700);
        const QIcon icon = appIcon();
        if (!icon.isNull()) setWindowIcon(icon);
        if (!theme.c.isEmpty())
            setStyleSheet(theme.qss(QStringLiteral(
                "QMainWindow, QWidget { background-color: @bg; color: @text; } "
                "QPushButton { background: @button_bg; color: @text; border: 1px solid @border_soft; "
                "border-radius: 5px; padding: 8px 14px; } "
                "QPushButton:hover { background: @button_hover; border-color: @accent; } "
                "QListWidget, QPlainTextEdit { background: @log_bg; color: @text; "
                "border: 1px solid @card_border; border-radius: 5px; } "
                "QPlainTextEdit { color: @log_text; }")));
        gOut = [this](const QString &text) { log(text); };

        auto *central = new QWidget();
        setCentralWidget(central);
        auto *layout = new QVBoxLayout(central);
        layout->setContentsMargins(18, 14, 18, 14);
        layout->setSpacing(10);

        auto *title = new QLabel("sabyOS Recovery");
        title->setStyleSheet("font-size: 20pt; font-weight: 600;");
        layout->addWidget(title);
        auto *intro = new QLabel(
            "Use this app when Windows or sabyOS does not start after an install or a "
            "partition change, or when you want to copy your files from the Windows disk."
            " It copies the Windows user files (Desktop, Documents, Downloads, Pictures, "
            "Music, Videos) to a USB disk and only reads the Windows disk. It can also "
            "put saved partition tables back, repair the Windows boot files and the "
            "sabyOS boot loader, and find lost partitions and files. "
            "A partition-table backup does not bring back files that were overwritten.");
        intro->setWordWrap(true);
        layout->addWidget(intro);

        auto *top = new QHBoxLayout();
        auto *left = new QVBoxLayout();
        left->addWidget(new QLabel("Disks and partitions"));
        m_disks = new QListWidget();
        left->addWidget(m_disks, 1);
        top->addLayout(left, 1);
        auto *right = new QVBoxLayout();
        right->addWidget(new QLabel("Saved partition-table backups"));
        m_backups = new QListWidget();
        m_backups->setMinimumWidth(320);
        right->addWidget(m_backups, 1);
        top->addLayout(right, 1);
        layout->addLayout(top, 1);

        auto *buttons = new QGridLayout();
        buttons->setSpacing(8);
        struct Spec { QString label, tip; std::function<void()> slot; };
        const QList<Spec> specs = {
            {"Copy Windows files to a USB disk...", "Copy Desktop, Documents, Downloads, Pictures, Music and Videos from every Windows user to a USB disk or folder. The Windows disk is only read.", [this]() { actRescue(); }},
            {"Back up partition tables now", "Save the partition tables of all disks before you change them.", [this]() { actBackup(); }},
            {"Restore the selected backup", "Put the partition table of the selected backup back on the disk.", [this]() { actRestore(); }},
            {"Repair Windows boot", "Clear the NTFS dirty flag and add the Windows UEFI boot entry.", [this]() { actWindows(); }},
            {"Repair sabyOS boot", "Reinstall GRUB for sabyOS and update the boot menu.", [this]() { actSabyos(); }},
            {"Find lost partitions (TestDisk)", "Open TestDisk to look for lost partitions.", [this]() { actTestdisk(); }},
            {"Find lost files (PhotoRec)", "Open PhotoRec to look for lost files.", [this]() { actPhotorec(); }},
            {"Storage space tool (expand / retract)", "Open the sabyOS Storage Space tool.", [this]() { actStorage(); }},
            {"Refresh", "Read the disks and backups again.", [this]() { refresh(); }},
        };
        for (int index = 0; index < specs.size(); ++index) {
            auto *btn = new QPushButton(specs.at(index).label);
            btn->setToolTip(specs.at(index).tip);
            connect(btn, &QPushButton::clicked, this, specs.at(index).slot);
            buttons->addWidget(btn, index / 4, index % 4);
        }
        layout->addLayout(buttons);

        layout->addWidget(new QLabel("What happened (log)"));
        m_log = new QPlainTextEdit();
        m_log->setReadOnly(true);
        layout->addWidget(m_log, 1);

        refresh();
        log("sabyOS Recovery is ready.");
        if (::geteuid() != 0)
            log("NOTE: this app is not running as root. Repair buttons need admin rights.");
        Q_UNUSED(fullscreen);
    }

    ~RecoveryWindow() override {
        if (gOut) gOut = nullptr;
    }

    void log(const QString &text) {
        m_log->appendPlainText(text);
        QApplication::processEvents();
    }

private:
    void refresh() {
        m_disks->clear();
        for (const Disk &disk : listDisks()) {
            const QString live = isLiveMedium(disk) ? "  [live medium]" : "";
            m_disks->addItem(QStringLiteral("%1  %2 GB  table=%3%4")
                                 .arg(disk.path)
                                 .arg(disk.size / (1024LL * 1024 * 1024))
                                 .arg(disk.pttype.isEmpty() ? QStringLiteral("?") : disk.pttype)
                                 .arg(live));
            for (const Part &part : disk.parts) {
                const QString efi = part.parttype.toLower() == ESP_PARTTYPE ? " [EFI]" : "";
                m_disks->addItem(QStringLiteral("    %1  %2  %3%4")
                                     .arg(partPath(part),
                                          part.fstype.isEmpty() ? QStringLiteral("-") : part.fstype,
                                          part.label, efi));
            }
        }
        m_backups->clear();
        m_backupList = listBackups();
        for (const QJsonObject &data : m_backupList) {
            QStringList disks;
            for (const QJsonValue &dv : data.value("disks").toArray())
                disks << dv.toObject().value("disk").toString(QStringLiteral("?"));
            m_backups->addItem(QStringLiteral("%1   %2   %3   %4")
                                   .arg(QFileInfo(data.value("folder").toString()).fileName(),
                                        data.value("time").toString(QStringLiteral("?")),
                                        data.value("reason").toString(QStringLiteral("?")),
                                        disks.join(", ")));
        }
        if (m_backupList.isEmpty()) m_backups->addItem("(no backups yet)");
    }

    void guarded(const std::function<void()> &func) {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        try {
            func();
        } catch (const std::exception &exc) {
            log(QStringLiteral("ERROR: %1").arg(QString::fromUtf8(exc.what())));
        } catch (...) {
            log("ERROR: unexpected failure");
        }
        QApplication::restoreOverrideCursor();
        refresh();
    }

    bool confirm(const QString &title, const QString &text) {
        return QMessageBox::question(this, title, text, QMessageBox::Yes | QMessageBox::No,
                                     QMessageBox::No) == QMessageBox::Yes;
    }

    void actBackup() {
        if (!needRoot()) {
            log("Run sabyOS Recovery as administrator to make a backup.");
            return;
        }
        guarded([this]() { makeBackup(RECOVERY_DIR, "manual"); });
    }

    void actRescue() {
        if (!needRoot()) {
            log("Run sabyOS Recovery as administrator to copy Windows files.");
            return;
        }
        QString start = "/media";
        if (!QDir(start).exists()) start = "/";
        const QString dest = QFileDialog::getExistingDirectory(
            this, "Choose the USB disk or folder for the copied Windows files", start,
            QFileDialog::ShowDirsOnly | QFileDialog::DontUseNativeDialog);
        if (dest.isEmpty()) return;
        if (!confirm("Copy Windows files",
                     QStringLiteral("Copy Desktop, Documents, Downloads, Pictures, Music and Videos "
                                    "from every Windows user on this computer to:\n\n%1\n\n"
                                    "The Windows disk is only read. Nothing on it is changed.").arg(dest)))
            return;
        log(QStringLiteral("Copying Windows user files to %1 ...").arg(dest));
        log("Plug in and open the USB disk first if it is not in the list.");
        m_rescueProc = new QProcess(this);
        m_rescueProc->setProcessChannelMode(QProcess::MergedChannels);
        connect(m_rescueProc, &QProcess::readyRead, this, [this]() {
            const QString text = QString::fromUtf8(m_rescueProc->readAll());
            for (const QString &line : text.split('\n')) {
                if (!line.trimmed().isEmpty()) log(line);
            }
        });
        connect(m_rescueProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                [this](int code, QProcess::ExitStatus) {
                    log(QStringLiteral("File rescue finished (exit code %1).").arg(code));
                    refresh();
                });
        m_rescueProc->start(QCoreApplication::applicationFilePath(),
                            {"--rescue-files", dest});
        if (!m_rescueProc->waitForStarted(4000))
            log("Could not start the copy command.");
    }

    void actRestore() {
        if (!needRoot()) {
            log("Run sabyOS Recovery as administrator to restore a partition table.");
            return;
        }
        const int row = m_backups->currentRow();
        if (row < 0 || row >= m_backupList.size()) {
            log("Select a backup in the list first.");
            return;
        }
        const QJsonObject data = m_backupList.at(row);
        QStringList disks;
        for (const QJsonValue &dv : data.value("disks").toArray())
            disks << dv.toObject().value("disk").toString(QStringLiteral("?"));
        if (!confirm("Restore partition table",
                     QStringLiteral("Put the saved partition table back on: %1?\n\n"
                                    "The installer must not be running. Files that a new filesystem "
                                    "overwrote are not restored.").arg(disks.join(", "))))
            return;
        const QString folder = data.value("folder").toString();
        guarded([folder]() { restoreBackup(folder); });
    }

    void actWindows() {
        if (!needRoot()) {
            log("Run sabyOS Recovery as administrator to repair the Windows boot.");
            return;
        }
        guarded([]() { repairWindows(); });
    }

    void actSabyos() {
        if (!needRoot()) {
            log("Run sabyOS Recovery as administrator to repair the sabyOS boot.");
            return;
        }
        guarded([]() { repairSabyos(); });
    }

    void actTestdisk() {
        if (!needRoot()) {
            log("Run sabyOS Recovery as administrator to use TestDisk.");
            return;
        }
        const QString device = selectedDisk();
        if (!device.isEmpty() && !confirm("TestDisk", QStringLiteral("Open TestDisk for %1?").arg(device)))
            return;
        launchTestdisk("testdisk", device);
        log(commandPath("testdisk").isEmpty() ? "TestDisk is not installed." : "TestDisk opened.");
    }

    void actPhotorec() {
        if (!needRoot()) {
            log("Run sabyOS Recovery as administrator to use PhotoRec.");
            return;
        }
        const QString device = selectedDisk();
        if (!device.isEmpty() && !confirm("PhotoRec", QStringLiteral("Open PhotoRec for %1?").arg(device)))
            return;
        launchTestdisk("photorec", device);
        log(commandPath("photorec").isEmpty() ? "PhotoRec is not installed." : "PhotoRec opened.");
    }

    QString selectedDisk() const {
        QListWidgetItem *item = m_disks->currentItem();
        if (!item) return QString();
        const QString text = item->text().trimmed();
        const QString first = text.section(' ', 0, 0, QString::SectionSkipEmpty);
        return first.startsWith("/dev/") ? first : QString();
    }

    void actStorage() {
        const QString exe = "/usr/local/bin/sabyos-storage";
        if (QFileInfo(exe).isExecutable()) {
            QProcess::startDetached(exe, {"--recovery"});
            log("Storage Space tool opened.");
        } else {
            log("sabyos-storage is not installed.");
        }
    }

    QListWidget *m_disks = nullptr;
    QListWidget *m_backups = nullptr;
    QPlainTextEdit *m_log = nullptr;
    QList<QJsonObject> m_backupList;
    QProcess *m_rescueProc = nullptr;
};

// ---------------------------------------------------------------------------
// Command line
// ---------------------------------------------------------------------------
static const char *USAGE =
    "usage: sabyos-recovery [-h] [--recovery] [--info] [--scan-windows] [--backup]\n"
    "                       [--dir DIR] [--list-backups] [--restore DIR] [--disk DEV]\n"
    "                       [--repair-windows] [--repair-sabyos] [--testdisk [DEVICE]]\n"
    "                       [--photorec [DEVICE]] [--rescue-files DEST] [--source DEV]\n"
    "\n"
    "Repair sabyOS, Windows and partition tables after a failed install.\n"
    "\n"
    "options:\n"
    "  -h, --help            show this help message and exit\n"
    "  --recovery            open the recovery window (full screen)\n"
    "  --info                show disks and partitions\n"
    "  --scan-windows        find Windows files and boot entries\n"
    "  --backup              save the partition tables\n"
    "  --dir DIR             backup folder (default /var/lib/sabyos/recovery)\n"
    "  --list-backups        list saved partition-table backups\n"
    "  --restore DIR         restore a saved partition-table backup\n"
    "  --disk DEV            with --restore: only this disk\n"
    "  --repair-windows      repair Windows boot files and entry\n"
    "  --repair-sabyos       repair the sabyOS GRUB boot loader\n"
    "  --testdisk [DEVICE]   start TestDisk\n"
    "  --photorec [DEVICE]   start PhotoRec\n"
    "  --rescue-files DEST   copy Windows user files to DEST\n"
    "  --source DEV          with --rescue-files: only this NTFS partition\n";

struct Args {
    bool recovery = false;
    bool info = false;
    bool scanWindows = false;
    bool backup = false;
    bool listBackups = false;
    bool repairWindows = false;
    bool repairSabyos = false;
    bool testdiskSet = false;
    bool photorecSet = false;
    QString testdisk, photorec;
    QString dir = RECOVERY_DIR;
    QString restore, disk, rescueFiles, source, screenshot;
};

static bool parseArgs(const QStringList &argv, Args &a) {
    const QStringList knownWithValue = {"--dir", "--restore", "--disk", "--rescue-files", "--source",
                                        "--screenshot"};
    for (int i = 0; i < argv.size(); ++i) {
        const QString &arg = argv.at(i);
        if (arg == "-h" || arg == "--help") {
            QTextStream(stdout) << USAGE;
            std::exit(0);
        } else if (arg == "--recovery") a.recovery = true;
        else if (arg == "--info") a.info = true;
        else if (arg == "--scan-windows") a.scanWindows = true;
        else if (arg == "--backup") a.backup = true;
        else if (arg == "--list-backups") a.listBackups = true;
        else if (arg == "--repair-windows") a.repairWindows = true;
        else if (arg == "--repair-sabyos") a.repairSabyos = true;
        else if (arg == "--testdisk" || arg == "--photorec") {
            const bool td = arg == "--testdisk";
            QString value;
            if (i + 1 < argv.size() && !argv.at(i + 1).startsWith("-")) value = argv.at(++i);
            if (td) {
                a.testdiskSet = true;
                a.testdisk = value;
            } else {
                a.photorecSet = true;
                a.photorec = value;
            }
        } else if (knownWithValue.contains(arg)) {
            if (i + 1 >= argv.size()) {
                QTextStream(stderr) << "sabyos-recovery: error: argument " << arg
                                    << ": expected one argument\n";
                return false;
            }
            const QString value = argv.at(++i);
            if (arg == "--dir") a.dir = value;
            else if (arg == "--restore") a.restore = value;
            else if (arg == "--disk") a.disk = value;
            else if (arg == "--rescue-files") a.rescueFiles = value;
            else if (arg == "--source") a.source = value;
            else if (arg == "--screenshot") a.screenshot = value;
        } else if (arg.startsWith("--") && arg.contains('=')) {
            const QString key = arg.section('=', 0, 0);
            const QString value = arg.section('=', 1);
            if (knownWithValue.contains(key)) {
                if (key == "--dir") a.dir = value;
                else if (key == "--restore") a.restore = value;
                else if (key == "--disk") a.disk = value;
                else if (key == "--rescue-files") a.rescueFiles = value;
                else if (key == "--source") a.source = value;
                else if (key == "--screenshot") a.screenshot = value;
            } else {
                QTextStream(stderr) << "sabyos-recovery: error: unrecognized arguments: " << arg << "\n";
                return false;
            }
        } else {
            QTextStream(stderr) << "sabyos-recovery: error: unrecognized arguments: " << arg << "\n";
            return false;
        }
    }
    return true;
}

int main(int argc, char **argv) {
    QStringList rawArgs;
    for (int i = 1; i < argc; ++i) rawArgs.append(QString::fromLocal8Bit(argv[i]));
    Args args;
    if (!parseArgs(rawArgs, args)) return 2;

    if (args.info) {
        showInfo();
        return 0;
    }
    if (args.scanWindows) {
        showWindowsScan();
        return 0;
    }
    if (args.backup) {
        if (!needRoot()) return 1;
        makeBackup(args.dir, "manual");
        return 0;
    }
    if (args.listBackups) {
        showBackups();
        return 0;
    }
    if (!args.restore.isEmpty()) {
        if (!needRoot()) return 1;
        return restoreBackup(args.restore, args.disk);
    }
    if (args.repairWindows) {
        if (!needRoot()) return 1;
        return repairWindows();
    }
    if (args.repairSabyos) {
        if (!needRoot()) return 1;
        return repairSabyos();
    }
    if (args.testdiskSet) {
        if (!needRoot()) return 1;
        return launchTestdisk("testdisk", args.testdisk);
    }
    if (args.photorecSet) {
        if (!needRoot()) return 1;
        return launchTestdisk("photorec", args.photorec);
    }
    if (!args.rescueFiles.isEmpty()) {
        if (!needRoot()) return 1;
        return rescueWindowsFiles(args.rescueFiles, args.source);
    }

    // No terminal action: open the GUI (windowed, or full screen in Recovery mode).
    gOut = nullptr;
    gTheme = Theme::load();
    if (!args.screenshot.isEmpty() && qEnvironmentVariableIsEmpty("DISPLAY") &&
        qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY"))
        qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    QIcon::setThemeName(gTheme.iconTheme);
    app.setApplicationName("sabyOS Recovery");
    RecoveryWindow win(args.recovery, gTheme);
    if (args.recovery) win.showFullScreen();
    else win.show();
    if (!args.screenshot.isEmpty()) {
        QTimer::singleShot(900, &app, [&win, &app, &args]() {
            win.grab().save(args.screenshot);
            app.quit();
        });
    }
    return app.exec();
}

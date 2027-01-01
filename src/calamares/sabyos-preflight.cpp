// sabyOS pre-install safety checks for Calamares (C++/Qt plugin, no Python).
// Runs before the partition job, so it can stop the installer before any
// disk is changed.
#include "common.h"

#include <QDateTime>
#include <QStandardPaths>

using namespace Calamares;
using namespace SabyosCalamares;

namespace
{

const char *ESP_PARTTYPE = "c12a7328-f81f-11d2-ba4b-00a0c93ec93b";
const char *LIVE_SQUASHFS = "/run/live/medium/live/filesystem.squashfs";
const char *LIVE_SQUASHFS_SIZE = "/run/live/medium/live/filesystem.size";
const char *WINDOWS_DRIVE_MARKER = "/etc/sabyos/windows-drive";
const char *RECOVERY_DIR = "/var/lib/sabyos/recovery";
const int BACKUP_KEEP = 12;

QStringList livePackages()
{
    return {QStringLiteral("live-boot"), QStringLiteral("live-boot-initramfs-tools"),
            QStringLiteral("live-config"), QStringLiteral("live-config-systemd"),
            QStringLiteral("calamares-settings-debian")};
}

QStringList requiredCommands()
{
    return {QStringLiteral("update-initramfs"), QStringLiteral("update-grub"),
            QStringLiteral("grub-install"), QStringLiteral("unsquashfs"),
            QStringLiteral("rsync"), QStringLiteral("dpkg"), QStringLiteral("apt-get"),
            QStringLiteral("os-prober"), QStringLiteral("ntfsresize")};
}

QStringList requiredEfiCommands()
{
    return {QStringLiteral("efibootmgr"), QStringLiteral("mkfs.vfat"),
            QStringLiteral("mcopy"), QStringLiteral("mmd")};
}

QString findCommand(const QString &name)
{
    if (QFileInfo(name).isAbsolute())
        return (QFileInfo(name).isFile() && QFileInfo(name).isExecutable()) ? name : QString();
    const QString found = QStandardPaths::findExecutable(name);
    if (!found.isEmpty())
        return found;
    for (const char *folder : {"/usr/sbin", "/sbin", "/usr/bin", "/bin", "/usr/local/sbin",
                               "/usr/local/bin"}) {
        const QString path = QString::fromLatin1(folder) + QLatin1Char('/') + name;
        if (QFileInfo(path).isFile() && QFileInfo(path).isExecutable())
            return path;
    }
    return QString();
}

QString shortText(QString text, int limit = 300)
{
    QStringList lines;
    for (const QString &line : text.split(QLatin1Char('\n'))) {
        const QString trimmed = line.trimmed();
        if (!trimmed.isEmpty())
            lines.append(trimmed);
    }
    QString out = lines.isEmpty() ? QStringLiteral("no output")
                                  : lines.mid(qMax(0, lines.size() - 3)).join(QStringLiteral(" | "));
    if (out.size() > limit)
        out = out.right(limit);
    return out;
}

// ---------------------------------------------------------------------------
// Windows detection
// ---------------------------------------------------------------------------

QList<QVariantMap> lsblkDisks()
{
    QList<QVariantMap> disks;
    const QString lsblk = findCommand(QStringLiteral("lsblk"));
    if (lsblk.isEmpty())
        return disks;
    const auto res = runHost({lsblk, QStringLiteral("-J"), QStringLiteral("-b"),
                              QStringLiteral("-o"),
                              QStringLiteral("NAME,KNAME,PATH,TYPE,FSTYPE,PARTTYPE,LABEL,MOUNTPOINT")},
                             30);
    if (res.first != 0)
        return disks;
    const QJsonDocument doc = QJsonDocument::fromJson(res.second.toUtf8());
    if (!doc.isObject())
        return disks;
    const QJsonArray devices = doc.object().value(QStringLiteral("blockdevices")).toArray();
    for (const QJsonValue &value : devices) {
        if (!value.isObject())
            continue;
        const QJsonObject obj = value.toObject();
        if (obj.value(QStringLiteral("type")).toString() != QLatin1String("disk"))
            continue;
        disks.append(obj.toVariantMap());
    }
    return disks;
}

void walkPartitions(const QVariantMap &node, QList<QVariantMap> &parts)
{
    const QVariant childrenVar = node.value(QStringLiteral("children"));
    QVariantList children;
    if (childrenVar.type() == QVariant::List)
        children = childrenVar.toList();
    for (const QVariant &childVar : children) {
        const QVariantMap child = variantMap(childVar);
        if (child.value(QStringLiteral("type")).toString() == QLatin1String("part"))
            parts.append(child);
        walkPartitions(child, parts);
    }
}

QList<QVariantMap> diskPartitions(const QVariantMap &disk)
{
    QList<QVariantMap> parts;
    walkPartitions(disk, parts);
    return parts;
}

QString partPath(const QVariantMap &part)
{
    QString path = part.value(QStringLiteral("path")).toString();
    if (!path.isEmpty())
        return path;
    QString name = part.value(QStringLiteral("kname")).toString();
    if (name.isEmpty())
        name = part.value(QStringLiteral("name")).toString();
    return QStringLiteral("/dev/") + name;
}

bool ntfsIsWindows(const QString &path)
{
    const QString ntfsls = findCommand(QStringLiteral("ntfsls"));
    if (ntfsls.isEmpty())
        return false;
    const auto res = runHost({ntfsls, QStringLiteral("-f"), QStringLiteral("-p"),
                              QStringLiteral("/"), path}, 20);
    if (res.first != 0)
        return false;
    QSet<QString> names;
    for (const QString &line : res.second.split(QLatin1Char('\n'))) {
        QString name = line.trimmed();
        while (name.startsWith(QLatin1Char('/')))
            name.remove(0, 1);
        while (name.endsWith(QLatin1Char('/')))
            name.chop(1);
        name = name.toLower();
        if (!name.isEmpty())
            names.insert(name);
    }
    for (const char *marker : {"windows", "bootmgr", "bootnxt", "program files",
                               "program files (x86)"}) {
        if (names.contains(QString::fromLatin1(marker)))
            return true;
    }
    return false;
}

bool fatHasMicrosoft(const QString &path)
{
    const QString mdir = findCommand(QStringLiteral("mdir"));
    if (mdir.isEmpty())
        return false;
    for (const char *target : {"::/EFI/Microsoft", "::/efi/microsoft", "::/EFI", "::/efi"}) {
        const QString t = QString::fromLatin1(target);
        const auto res = runHost({mdir, QStringLiteral("-i"), path, t}, 20);
        if (res.first != 0)
            continue;
        if (t.toLower().endsWith(QLatin1String("microsoft")))
            return true;
        if (res.second.toLower().contains(QLatin1String("microsoft")))
            return true;
    }
    return false;
}

bool windowsOnDisk(const QVariantMap &disk)
{
    for (const QVariantMap &part : diskPartitions(disk)) {
        const QString path = partPath(part);
        if (path.isEmpty() || !QFileInfo::exists(path))
            continue;
        const QString fstype = part.value(QStringLiteral("fstype")).toString().toLower();
        const QString parttype = part.value(QStringLiteral("parttype")).toString().toLower();
        const QString label = part.value(QStringLiteral("label")).toString().toLower();
        if (fstype.startsWith(QLatin1String("ntfs")) || fstype == QLatin1String("fuseblk")) {
            if (ntfsIsWindows(path))
                return true;
        }
        const bool fat = fstype == QLatin1String("vfat") || fstype == QLatin1String("fat")
            || fstype == QLatin1String("fat32") || fstype == QLatin1String("msdos");
        const bool efiLabel = label == QLatin1String("efi") || label == QLatin1String("esp")
            || label == QLatin1String("system") || label == QLatin1String("efi system partition");
        if (fat && (parttype == QLatin1String(ESP_PARTTYPE) || efiLabel)) {
            if (fatHasMicrosoft(path))
                return true;
        }
    }
    return false;
}

QStringList findWindowsDisks()
{
    QStringList found;
    QSet<QString> seen;
    for (const QVariantMap &disk : lsblkDisks()) {
        QString name = disk.value(QStringLiteral("path")).toString();
        if (name.isEmpty())
            name = disk.value(QStringLiteral("name")).toString();
        if (name.isEmpty())
            name = QStringLiteral("disk");
        if (seen.contains(name))
            continue;
        if (windowsOnDisk(disk)) {
            seen.insert(name);
            found.append(name);
        }
    }
    return found;
}

QString mountedWindowsDrive()
{
    return readText(QString::fromLatin1(WINDOWS_DRIVE_MARKER)).trimmed();
}

QString installChoice()
{
    GlobalStorage *gs = JobQueue::instanceGlobalStorage();
    if (!gs)
        return QString();
    const QVariant choices = gs->value(QStringLiteral("partitionChoices"));
    if (choices.type() == QVariant::Map || choices.type() == QVariant::Hash) {
        const QVariant value = variantMap(choices).value(QStringLiteral("install"));
        if (value.type() == QVariant::String) {
            const QString text = value.toString().trimmed();
            if (!text.isEmpty())
                return text.toLower();
        }
    }
    return QString();
}

JobResult windowsGuard(const QString &choice)
{
    if (choice != QLatin1String("erase") && choice != QLatin1String("replace"))
        return JobResult::ok();
    const QStringList disks = findWindowsDisks();
    const QString mounted = mountedWindowsDrive();
    if (disks.isEmpty() && mounted.isEmpty())
        return JobResult::ok();
    const QString action = choice == QLatin1String("erase") ? QStringLiteral("Erase disk")
                                                              : QStringLiteral("Replace a partition");
    QStringList lines;
    lines << QStringLiteral("sabyOS stopped the installation before it changed any disk. "
                            "Your Windows installation and your files are still on the disk.")
          << QString();
    QString desktopLine = QStringLiteral("You selected \"%1\", but this computer has Windows installed")
                              .arg(action);
    if (!disks.isEmpty())
        desktopLine += QStringLiteral(" on: ") + disks.join(QStringLiteral(", "));
    desktopLine += QLatin1Char('.');
    lines << desktopLine;
    if (choice == QLatin1String("erase"))
        lines << QStringLiteral("\"Erase disk\" deletes the whole selected disk, including "
                                "Windows and all files on it.");
    else
        lines << QStringLiteral("\"Replace a partition\" formats the selected partition. "
                                "If that partition belongs to Windows, Windows and its "
                                "files are gone.");
    if (!mounted.isEmpty())
        lines << QStringLiteral("sabyOS mounted the Windows drive at: ") + mounted;
    lines << QString()
          << QStringLiteral("How to continue:")
          << QStringLiteral("1. To keep Windows, close the installer and start it again. Choose "
                            "\"Manual partitioning\" and create the sabyOS partitions in the free "
                            "space without deleting the Windows partitions. If \"Install "
                            "alongside\" is shown on the partitioning page, you can choose it too.")
          << QStringLiteral("2. If you really want to remove Windows, choose \"Manual partitioning\" "
                            "and delete the Windows partitions there. You can see what you delete.")
          << QStringLiteral("3. If Windows is on a disk that sabyOS must not touch, shut down the "
                            "PC, disconnect that disk, and start the installer again.");
    return JobResult::error(QStringLiteral("Windows protection: no disk was changed"),
                            lines.join(QLatin1Char('\n')));
}

// ---------------------------------------------------------------------------
// Live system check
// ---------------------------------------------------------------------------

void checkEnvironment(QStringList &problems)
{
    // 1. Package database and dependency check.
    const QString dpkg = findCommand(QStringLiteral("dpkg"));
    auto res = runHost({dpkg.isEmpty() ? QStringLiteral("dpkg") : dpkg, QStringLiteral("--audit")}, 60);
    if (res.first != 0 || !res.second.trimmed().isEmpty())
        problems.append(QStringLiteral("The package database is not clean (dpkg --audit): ")
                        + shortText(res.second));
    const QString apt = findCommand(QStringLiteral("apt-get"));
    const QString aptBin = apt.isEmpty() ? QStringLiteral("apt-get") : apt;
    res = runHost({aptBin, QStringLiteral("-o"), QStringLiteral("APT::Sandbox::User=root"),
                   QStringLiteral("check")}, 120);
    if (res.first != 0)
        problems.append(QStringLiteral("The package manager check failed (apt-get check, exit %1): %2")
                            .arg(res.first).arg(shortText(res.second)));

    // 2. Simulate the live package purge from the packages job.
    QStringList simCmd = {aptBin, QStringLiteral("-s"), QStringLiteral("-o"),
                          QStringLiteral("APT::Sandbox::User=root"), QStringLiteral("-o"),
                          QStringLiteral("Dpkg::Options::=--force-confdef"), QStringLiteral("-o"),
                          QStringLiteral("Dpkg::Options::=--force-confold"), QStringLiteral("--purge"),
                          QStringLiteral("-q"), QStringLiteral("-y"), QStringLiteral("remove")};
    simCmd += livePackages();
    res = runHost(simCmd, 180);
    if (res.first != 0)
        problems.append(QStringLiteral("The live package removal test failed (apt-get remove, "
                                       "exit %1): %2").arg(res.first).arg(shortText(res.second)));

    // 3. Tools that the installer jobs call.
    for (const QString &name : requiredCommands()) {
        if (findCommand(name).isEmpty())
            problems.append(QStringLiteral("The installer tool is missing: ") + name);
    }
    if (QDir(QStringLiteral("/sys/firmware/efi")).exists()) {
        for (const QString &name : requiredEfiCommands()) {
            if (findCommand(name).isEmpty())
                problems.append(QStringLiteral("The EFI boot tool is missing: ") + name);
        }
    }

    // 4. Running kernel, its module tree and dependency list.
    const QString release = unameRelease();
    const QString moddir = QStringLiteral("/lib/modules/") + release;
    if (!QDir(moddir).exists()) {
        problems.append(QStringLiteral("The kernel modules for the running kernel are missing: ")
                        + moddir);
    } else if (!QFileInfo(QStringLiteral("/lib/modules/") + release + QStringLiteral("/modules.dep")).isFile()) {
        problems.append(QStringLiteral("The kernel module dependency list is missing: ")
                        + moddir + QStringLiteral("/modules.dep"));
    }
    if (!QFileInfo(QStringLiteral("/boot/vmlinuz-") + release).isFile())
        problems.append(QStringLiteral("The kernel image for the running kernel is missing: "
                                       "/boot/vmlinuz-") + release);

    // 5. Modules loaded from the initramfs config (amdgpu for AMD laptops).
    QStringList wantedModules;
    const QString modulesText = readText(QStringLiteral("/etc/initramfs-tools/modules"));
    for (QString line : modulesText.split(QLatin1Char('\n'))) {
        const int hash = line.indexOf(QLatin1Char('#'));
        if (hash >= 0)
            line = line.left(hash);
        line = line.trimmed();
        if (!line.isEmpty())
            wantedModules.append(line.split(QRegularExpression(QStringLiteral("\\s+"))).first());
    }
    if (!wantedModules.contains(QStringLiteral("amdgpu")))
        wantedModules.append(QStringLiteral("amdgpu"));
    const QString modprobe = findCommand(QStringLiteral("modprobe"));
    if (modprobe.isEmpty()) {
        problems.append(QStringLiteral("The modprobe tool is missing."));
    } else {
        for (const QString &mod : wantedModules) {
            res = runHost({modprobe, QStringLiteral("--show-depends"), mod}, 30);
            if (res.first != 0) {
                problems.append(QStringLiteral("The kernel module %1 for %2 is missing or incomplete. "
                                               "The initramfs would fail to boot: %3")
                                    .arg(mod, release, shortText(res.second)));
            } else if (mod == QLatin1String("amdgpu")) {
                QStringList needed;
                for (const char *name : {"amdgpu.ko", "drm_display_helper.ko", "cec.ko",
                                         "rc-core.ko"}) {
                    const QString n = QString::fromLatin1(name);
                    if (!res.second.contains(n))
                        needed.append(n);
                }
                if (!needed.isEmpty()) {
                    problems.append(QStringLiteral("The amdgpu module dependencies are incomplete "
                                                   "(missing %1). AMD graphics would fail to start.")
                                        .arg(needed.join(QStringLiteral(", "))));
                }
            }
        }
    }

    // 6. Plymouth base themes used by the Debian initramfs hook.
    for (const char *theme : {"details", "text"}) {
        const QString path = QStringLiteral("/usr/share/plymouth/themes/") + QString::fromLatin1(theme);
        if (!QDir(path).exists())
            problems.append(QStringLiteral("A Plymouth theme needed by the initramfs hook is "
                                           "missing: ") + path);
    }

    // 7. The live filesystem image that unpackfs copies to the target disk.
    const QString livePath = QString::fromLatin1(LIVE_SQUASHFS);
    const QFileInfo liveInfo(livePath);
    if (!liveInfo.isFile()) {
        problems.append(QStringLiteral("The live filesystem image is missing: ") + livePath
                        + QStringLiteral(" (is the USB stick or ISO still connected?)"));
    } else if (liveInfo.size() <= 0) {
        problems.append(QStringLiteral("The live filesystem image is empty: ") + livePath);
    } else if (QFileInfo(QString::fromLatin1(LIVE_SQUASHFS_SIZE)).isFile()) {
        qint64 expected = 0;
        bool ok = false;
        const qint64 parsed = readText(QString::fromLatin1(LIVE_SQUASHFS_SIZE)).trimmed().toLongLong(&ok);
        if (ok)
            expected = parsed;
        const qint64 actual = liveInfo.size();
        if (expected && expected != actual) {
            problems.append(QStringLiteral("The live filesystem image is incomplete (size %1, "
                                           "expected %2 bytes). Write the sabyOS ISO to the USB "
                                           "stick again.").arg(actual).arg(expected));
        }
    }
}

// ---------------------------------------------------------------------------
// Recovery backup before the partition job
// ---------------------------------------------------------------------------

bool isLiveMedium(const QVariantMap &disk)
{
    for (const QVariantMap &part : diskPartitions(disk)) {
        const QString mp = part.value(QStringLiteral("mountpoint")).toString();
        if (mp.startsWith(QLatin1String("/run/live")) || mp.startsWith(QLatin1String("/lib/live"))
            || mp.startsWith(QLatin1String("/cdrom")))
            return true;
        if (part.value(QStringLiteral("fstype")).toString() == QLatin1String("iso9660"))
            return true;
    }
    return false;
}

QString savePartitionBackup(const QString &choice = QString())
{
    const QString sfdisk = findCommand(QStringLiteral("sfdisk"));
    const QString sgdisk = findCommand(QStringLiteral("sgdisk"));
    if (sfdisk.isEmpty())
        return QString();
    const QString recoveryDir = QString::fromLatin1(RECOVERY_DIR);
    QDir().mkpath(recoveryDir);
    const QDateTime now = QDateTime::currentDateTime();
    const QString stamp = now.toString(QStringLiteral("yyyyMMdd-HHmmss"));
    QString folder = recoveryDir + QLatin1Char('/') + stamp;
    int suffix = 1;
    while (QFileInfo::exists(folder)) {
        ++suffix;
        folder = recoveryDir + QStringLiteral("/%1-%2").arg(stamp).arg(suffix);
    }
    QDir().mkpath(folder);
    QJsonObject manifest;
    manifest.insert(QStringLiteral("format"), 1);
    manifest.insert(QStringLiteral("time"), now.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")));
    manifest.insert(QStringLiteral("reason"), QStringLiteral("pre-install"));
    manifest.insert(QStringLiteral("install_choice"), choice);
    QJsonArray disksArray;

    for (const QVariantMap &disk : lsblkDisks()) {
        const QString path = disk.value(QStringLiteral("path")).toString();
        if (path.isEmpty() || !QFileInfo::exists(path) || isLiveMedium(disk))
            continue;
        const QString name = QFileInfo(path).fileName();
        QJsonObject entry;
        entry.insert(QStringLiteral("disk"), path);
        entry.insert(QStringLiteral("size"), disk.value(QStringLiteral("size")).toLongLong());
        entry.insert(QStringLiteral("pttype"), disk.value(QStringLiteral("pttype")).toString());
        entry.insert(QStringLiteral("sfdisk"), QString());
        entry.insert(QStringLiteral("sgdisk"), QString());
        entry.insert(QStringLiteral("table"), QString());
        auto res = runHost({sfdisk, QStringLiteral("--dump"), path}, 30);
        if (res.first == 0 && res.second.contains(QLatin1String("label:"))) {
            const QString dump = folder + QLatin1Char('/') + name + QStringLiteral(".sfdisk");
            QFile f(dump);
            if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                f.write(res.second.toUtf8());
                f.close();
                QFile::setPermissions(dump, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
            }
            entry.insert(QStringLiteral("sfdisk"), QFileInfo(dump).fileName());
        }
        res = runHost({sfdisk, QStringLiteral("--list"), path}, 30);
        if (res.first == 0) {
            const QString table = folder + QLatin1Char('/') + name + QStringLiteral("-table.txt");
            QFile f(table);
            if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                f.write(res.second.toUtf8());
                f.close();
            }
            entry.insert(QStringLiteral("table"), QFileInfo(table).fileName());
        }
        if (!sgdisk.isEmpty() && disk.value(QStringLiteral("pttype")).toString() == QLatin1String("gpt")) {
            const QString gpt = folder + QLatin1Char('/') + name + QStringLiteral(".gpt.bak");
            const auto gres = runHost({sgdisk, QStringLiteral("--backup=") + gpt, path}, 30);
            if (gres.first == 0 && QFileInfo(gpt).isFile()) {
                QFile::setPermissions(gpt, QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                               | QFileDevice::ReadGroup | QFileDevice::ReadOther);
                entry.insert(QStringLiteral("sgdisk"), QFileInfo(gpt).fileName());
            }
        }
        disksArray.append(entry);
    }
    manifest.insert(QStringLiteral("disks"), disksArray);

    const QString lsblk = findCommand(QStringLiteral("lsblk"));
    if (!lsblk.isEmpty()) {
        const auto res = runHost({lsblk, QStringLiteral("-a"), QStringLiteral("-o"),
                                  QStringLiteral("NAME,KNAME,PATH,TYPE,SIZE,FSTYPE,LABEL,PARTTYPE,MOUNTPOINT")},
                                 30);
        if (res.first == 0) {
            QFile f(folder + QStringLiteral("/lsblk.txt"));
            if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                f.write(res.second.toUtf8());
                f.close();
            }
        }
    }
    const QString efi = findCommand(QStringLiteral("efibootmgr"));
    if (!efi.isEmpty() && QDir(QStringLiteral("/sys/firmware/efi")).exists()) {
        const auto res = runHost({efi, QStringLiteral("-v")}, 20);
        if (res.first == 0) {
            QFile f(folder + QStringLiteral("/efibootmgr.txt"));
            if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                f.write(res.second.toUtf8());
                f.close();
            }
        }
    }
    {
        QFile f(folder + QStringLiteral("/backup.json"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            f.write(QJsonDocument(manifest).toJson(QJsonDocument::Indented));
            f.write("\n");
            f.close();
        }
    }

    // Prune old backups, keeping the newest BACKUP_KEEP folders.
    QStringList names;
    const QStringList entries = QDir(recoveryDir).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &n : entries) {
        if (QFileInfo(recoveryDir + QLatin1Char('/') + n + QStringLiteral("/backup.json")).isFile())
            names.append(n);
    }
    names.sort();
    while (names.size() > BACKUP_KEEP)
        QDir(recoveryDir + QLatin1Char('/') + names.takeFirst()).removeRecursively();
    return folder;
}

class SabyosPreflightJob : public CppJob
{
public:
    explicit SabyosPreflightJob(QObject *parent = nullptr) : CppJob(parent) {}
    ~SabyosPreflightJob() override {}

    QString prettyName() const override
    {
        return QStringLiteral("sabyOS pre-install check");
    }

    JobResult exec() override
    {
        const QString choice = installChoice();
        cDebug() << "sabyOS preflight: install choice" << choice;
        JobResult guardResult = windowsGuard(choice);
        if (!guardResult.succeeded()) {
            cWarning() << "sabyOS preflight: Windows protection stopped the install";
            return guardResult;
        }

        QStringList problems;
        checkEnvironment(problems);
        if (!problems.isEmpty()) {
            QStringList lines = {
                QStringLiteral("sabyOS stopped the installation before it changed any disk. "
                               "This live system is not complete, so the installation would "
                               "fail or leave a broken system."),
                QString()};
            for (const QString &item : problems)
                lines.append(QStringLiteral("- ") + item);
            lines << QString()
                  << QStringLiteral("Download the newest sabyOS ISO again, write it to the USB stick "
                                    "with dd or Rufus (DD mode), and start the installer again.");
            return JobResult::error(QStringLiteral("sabyOS installer check failed: no disk was changed"),
                                    lines.join(QLatin1Char('\n')));
        }

        // Save the partition tables of all disks before the partition job changes
        // one. sabyOS Recovery can put them back (and repair Windows and sabyOS).
        const QString folder = savePartitionBackup(choice);
        if (!folder.isEmpty())
            cDebug() << "sabyOS preflight: partition-table backup" << folder;
        else
            cWarning() << "sabyOS preflight: no partition-table backup was made";

        cDebug() << "sabyOS preflight: all checks passed";
        return JobResult::ok();
    }
};

}  // namespace

static const unsigned char qt_pluginMetaData[]
    __attribute__((section(".qtmetadata"), used)) = {
        0x51, 0x54, 0x4d, 0x45, 0x54, 0x41, 0x44, 0x41, 0x54, 0x41, 0x20, 0x21, 0x00, 0x05, 0x0f, 0x00,
        0xbf, 0x02, 0x78, 0x1a, 0x69, 0x6f, 0x2e, 0x63, 0x61, 0x6c, 0x61, 0x6d, 0x61, 0x72, 0x65, 0x73,
        0x2e, 0x50, 0x6c, 0x75, 0x67, 0x69, 0x6e, 0x46, 0x61, 0x63, 0x74, 0x6f, 0x72, 0x79, 0x03, 0x6d,
        0x5a, 0x66, 0x73, 0x4a, 0x6f, 0x62, 0x46, 0x61, 0x63, 0x74, 0x6f, 0x72, 0x79, 0xff};

extern "C" const char *qt_plugin_query_metadata()
{
    return reinterpret_cast<const char *>(qt_pluginMetaData);
}

extern "C" QObject *qt_plugin_instance()
{
    return new SabyosPreflightJob();
}

// sabyOS component job for Calamares (C++/Qt plugin, no Python).
#include "common.h"

#include <pwd.h>
#include <QDirIterator>

using namespace Calamares;
using namespace SabyosCalamares;

namespace
{

struct InstallItem
{
    QString id;
    QStringList packages;
};

const QList<InstallItem> &installItems()
{
    static const QList<InstallItem> items = {
        {QStringLiteral("office"), {QStringLiteral("libreoffice-writer"),
                                     QStringLiteral("libreoffice-calc"),
                                     QStringLiteral("libreoffice-impress")}},
        {QStringLiteral("gaming"), {QStringLiteral("gamemode"), QStringLiteral("mangohud")}},
        {QStringLiteral("dev"), {QStringLiteral("build-essential"), QStringLiteral("git"),
                                  QStringLiteral("python3-pip"), QStringLiteral("python3-venv")}},
        {QStringLiteral("media"), {QStringLiteral("vlc")}},
        {QStringLiteral("mediaviewer"), {}},
        {QStringLiteral("debian13"), {}},
    };
    return items;
}

const QStringList &winePackages()
{
    static const QStringList packages = {
        QStringLiteral("winehq-stable"), QStringLiteral("wine-stable"),
        QStringLiteral("wine-stable-amd64"), QStringLiteral("wine-stable-i386"),
        QStringLiteral("wine"), QStringLiteral("wine64"), QStringLiteral("libwine"),
        QStringLiteral("winetricks")};
    return packages;
}

const QStringList &plasmaPurge()
{
    static const QStringList packages = {
        QStringLiteral("kde-plasma-desktop"), QStringLiteral("plasma-desktop"),
        QStringLiteral("plasma-desktop-data"), QStringLiteral("plasma-workspace"),
        QStringLiteral("plasma-workspace-data"), QStringLiteral("kwin-x11"),
        QStringLiteral("kwin-common"), QStringLiteral("kwin-data"),
        QStringLiteral("kwin-style-breeze"), QStringLiteral("breeze"),
        QStringLiteral("sddm-theme-breeze"), QStringLiteral("systemsettings"),
        QStringLiteral("plasma-nm"), QStringLiteral("plasma-pa"),
        QStringLiteral("powerdevil"), QStringLiteral("powerdevil-data"),
        QStringLiteral("plasma-integration"), QStringLiteral("plasma-workspace-wayland")};
    return packages;
}

const QStringList &lxdePurge()
{
    static const QStringList packages = {
        QStringLiteral("lxde-core"), QStringLiteral("lxpanel"),
        QStringLiteral("lxpanel-data"), QStringLiteral("pcmanfm"),
        QStringLiteral("lxsession"), QStringLiteral("lxsession-data"),
        QStringLiteral("lxsession-logout"), QStringLiteral("lxterminal"),
        QStringLiteral("lxrandr"), QStringLiteral("openbox"),
        QStringLiteral("openbox-lxde-session"), QStringLiteral("lxde-common"),
        QStringLiteral("lxde-icon-theme"), QStringLiteral("lxmenu-data")};
    return packages;
}

QStringList aptOpts()
{
    return {QStringLiteral("-o"), QStringLiteral("APT::Sandbox::User=root"),
            QStringLiteral("-o"), QStringLiteral("Dpkg::Options::=--force-confdef"),
            QStringLiteral("-o"), QStringLiteral("Dpkg::Options::=--force-confold")};
}

int targetCallJob(const QStringList &args, int timeout = 1800)
{
    return targetCall(args, timeout);
}

int apt(const QStringList &args, int timeout = 1800)
{
    QStringList cmd = {QStringLiteral("env"), QStringLiteral("DEBIAN_FRONTEND=noninteractive"),
                       QStringLiteral("apt-get"), QStringLiteral("-y")};
    cmd += aptOpts();
    cmd += args;
    return targetCallJob(cmd, timeout);
}

bool writeFile(const QString &root, const QString &rel, const QString &text, int mode = -1)
{
    return writeTextFile(root, rel, text, mode);
}

QStringList installedPackages(const QString &root, const QStringList &names)
{
    const QSet<QString> wanted(names.begin(), names.end());
    QSet<QString> installed;
    const QString status = sysRootPath(root, QStringLiteral("var/lib/dpkg/status"));
    const QString data = readText(status);
    if (data.isEmpty() && !QFile::exists(status))
        return {};
    static const QRegularExpression pkgRe(QStringLiteral("^Package:\\s*(\\S+)"),
                                          QRegularExpression::MultilineOption);
    static const QRegularExpression statusRe(QStringLiteral("^Status:\\s*(.+)$"),
                                             QRegularExpression::MultilineOption);
    const QStringList blocks = data.split(QStringLiteral("\n\n"));
    for (const QString &block : blocks) {
        const auto mp = pkgRe.match(block);
        const auto ms = statusRe.match(block);
        if (mp.hasMatch() && ms.hasMatch()
            && ms.captured(1).contains(QStringLiteral("install ok installed"))) {
            const QString pkg = mp.captured(1);
            if (wanted.contains(pkg))
                installed.insert(pkg);
        }
    }
    QStringList out(installed.begin(), installed.end());
    out.sort();
    return out;
}

int purgeIfInstalled(const QString &root, const QStringList &names, int timeout = 600,
                     bool autoRemove = true)
{
    const QStringList present = installedPackages(root, names);
    if (present.isEmpty())
        return 0;
    QStringList args = {QStringLiteral("purge")};
    if (autoRemove)
        args.append(QStringLiteral("--auto-remove"));
    args += present;
    return apt(args, timeout);
}

QStringList selectedComponents(const QStringList &choicePackages,
                               const QStringList &choicePackagechooser)
{
    QStringList selected;
    auto add = [&](const QString &name) {
        if (!name.isEmpty() && !selected.contains(name))
            selected.append(name);
    };
    QHash<QString, QString> packageMap;
    for (const InstallItem &item : installItems())
        for (const QString &pkg : item.packages)
            packageMap.insert(pkg, item.id);
    for (const QString &pkg : winePackages())
        packageMap.insert(pkg, QStringLiteral("wine"));
    packageMap.insert(QStringLiteral("wine-devel"), QStringLiteral("wine12"));
    packageMap.insert(QStringLiteral("wine12"), QStringLiteral("wine12"));
    for (const QString &pkg : {QStringLiteral("plasma-desktop"), QStringLiteral("kde-plasma-desktop"),
                               QStringLiteral("plasma-workspace"), QStringLiteral("kwin-x11"),
                               QStringLiteral("sddm-theme-breeze")})
        packageMap.insert(pkg, QStringLiteral("desktop-plasma"));
    for (const QString &pkg : {QStringLiteral("lxde-core"), QStringLiteral("lxpanel"),
                               QStringLiteral("pcmanfm"), QStringLiteral("lxsession"),
                               QStringLiteral("openbox"), QStringLiteral("openbox-lxde-session"),
                               QStringLiteral("lxterminal"), QStringLiteral("lxrandr"),
                               QStringLiteral("lxsession-logout")})
        packageMap.insert(pkg, QStringLiteral("desktop-lxde"));
    packageMap.insert(QStringLiteral("sudo"), QStringLiteral("sudo-password"));
    for (const QString &pkg : choicePackages) {
        const auto it = packageMap.constFind(pkg);
        if (it != packageMap.constEnd())
            add(it.value());
    }
    static const QStringList valid = {
        QStringLiteral("wine"), QStringLiteral("wine12"), QStringLiteral("office"),
        QStringLiteral("gaming"), QStringLiteral("dev"), QStringLiteral("media"),
        QStringLiteral("mediaviewer"), QStringLiteral("debian13"),
        QStringLiteral("sudo-password"), QStringLiteral("desktop-plasma"),
        QStringLiteral("desktop-lxde")};
    for (const QString &item : choicePackagechooser) {
        const QString trimmed = item.trimmed();
        if (valid.contains(trimmed))
            add(trimmed);
    }
    return selected;
}

void shrinkInstalled(const QString &root)
{
    const QString base = root.endsWith(QLatin1Char('/')) && root.size() > 1 ? root.left(root.size() - 1) : root;
    // 1. Translations for other languages (keep English and locale aliases).
    const QString loc = sysRootPath(base, QStringLiteral("usr/share/locale"));
    if (QDir(loc).exists()) {
        const QStringList names = QDir(loc).entryList(QDir::AllEntries | QDir::NoDotAndDotDot
                                                          | QDir::Hidden | QDir::System);
        for (const QString &name : names) {
            if (name == QLatin1String("en") || name.startsWith(QLatin1String("en_"))
                || name.startsWith(QLatin1String("en@"))
                || name.startsWith(QLatin1String("locale.alias")))
                continue;
            removePath(base, QStringLiteral("usr/share/locale/") + name);
        }
    }
    // 2. Help files, demos, extra avatars/emoji data and unused icon themes.
    for (const QString &rel : {QStringLiteral("usr/share/help"), QStringLiteral("usr/share/gnome/help"),
                               QStringLiteral("usr/share/mesa-demos"),
                               QStringLiteral("usr/share/icons/nuoveXT2"),
                               QStringLiteral("usr/share/plasma/avatars"),
                               QStringLiteral("usr/share/plasma/emoji"),
                               QStringLiteral("usr/share/kf5/locale"),
                               QStringLiteral("opt/wine-stable/share/man")})
        removePath(base, rel);
    if (QDir(sysRootPath(base, QStringLiteral("usr/share/icons/SabyGreen"))).exists()
        && QDir(sysRootPath(base, QStringLiteral("usr/share/icons/DexPink"))).exists())
        removePath(base, QStringLiteral("usr/share/icons/Papirus-Dark"));
    // 3. Keep only the sabyOS wallpapers, login, boot and GTK themes.
    struct KeepSet { const char *folder; QStringList keep; };
    const QList<KeepSet> sets = {
        {"usr/share/wallpapers", {QStringLiteral("sabyOS"), QStringLiteral("DexPink")}},
        {"usr/share/backgrounds", {QStringLiteral("sabyos"), QStringLiteral("dex-pink")}},
        {"usr/share/sddm/themes", {QStringLiteral("sabyos")}},
        // Keep "details" and "text": the Debian plymouth initramfs hook
        // copies both of them for every theme and fails without them.
        {"usr/share/plymouth/themes", {QStringLiteral("sabyos"), QStringLiteral("dex-pink"),
                                       QStringLiteral("details"), QStringLiteral("text")}},
        {"usr/share/themes", {QStringLiteral("SabyGreen"), QStringLiteral("DexPink"),
                              QStringLiteral("Breeze"), QStringLiteral("Breeze-Dark"),
                              QStringLiteral("Default")}},
    };
    for (const KeepSet &set : sets) {
        const QString folder = QString::fromLatin1(set.folder);
        const QString d = sysRootPath(base, folder);
        if (!QDir(d).exists())
            continue;
        const QStringList names = QDir(d).entryList(QDir::AllEntries | QDir::NoDotAndDotDot
                                                       | QDir::Hidden | QDir::System);
        for (const QString &name : names) {
            if (!set.keep.contains(name))
                removePath(base, folder + QLatin1Char('/') + name);
        }
    }
    // 4. Wine debugger and extra demo programs that sabyOS does not use.
    const QString wine = sysRootPath(base, QStringLiteral("opt/wine-stable/lib/wine"));
    if (QDir(wine).exists()) {
        const QStringList archs = QDir(wine).entryList(QDir::AllEntries | QDir::NoDotAndDotDot
                                                          | QDir::Hidden | QDir::System);
        for (const QString &arch : archs) {
            const QString adir = wine + QLatin1Char('/') + arch;
            if (!QDir(adir).exists())
                continue;
            const QStringList names = QDir(adir).entryList(QDir::AllEntries | QDir::NoDotAndDotDot
                                                              | QDir::Hidden | QDir::System);
            for (const QString &name : names) {
                const QString low = name.toLower();
                if (low.startsWith(QLatin1String("winedbg"))
                    || low.startsWith(QLatin1String("winemine"))
                    || low.startsWith(QLatin1String("winhlp32"))
                    || low.startsWith(QLatin1String("wordpad"))
                    || low.startsWith(QLatin1String("oleview"))
                    || low.startsWith(QLatin1String("winefile")))
                    removePath(base, QStringLiteral("opt/wine-stable/lib/wine/") + arch
                                         + QLatin1Char('/') + name);
            }
        }
    }
}

QString firstNormalUser(const QString &root)
{
    const QString passwd = readText(sysRootPath(root, QStringLiteral("etc/passwd")));
    for (const QString &line : passwd.split(QLatin1Char('\n'))) {
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty())
            continue;
        const QStringList parts = trimmed.split(QLatin1Char(':'));
        if (parts.size() < 7)
            continue;
        bool ok = false;
        const int uid = parts.at(2).toInt(&ok);
        if (!ok)
            continue;
        if (uid >= 1000 && uid < 60000 && parts.at(6) != QLatin1String("/usr/sbin/nologin")
            && parts.at(6) != QLatin1String("/bin/false"))
            return parts.at(0);
    }
    return QString();
}

void rewriteGrubDefault(const QString &root)
{
    const QString grubDefault = sysRootPath(root, QStringLiteral("etc/default/grub"));
    QString text;
    if (!readTextFile(grubDefault, text))
        return;
    QStringList lines = text.split(QLatin1Char('\n'));
    if (!lines.isEmpty() && lines.last().isEmpty())
        lines.removeLast();
    QStringList out;
    bool seenOsProber = false;
    for (QString line : lines) {
        if (line.startsWith(QLatin1String("GRUB_TIMEOUT=")))
            line = QStringLiteral("GRUB_TIMEOUT=2");
        if (line.trimmed().startsWith(QLatin1String("GRUB_DISABLE_OS_PROBER="))) {
            line = QStringLiteral("GRUB_DISABLE_OS_PROBER=false");
            seenOsProber = true;
        }
        out.append(line);
    }
    if (!seenOsProber)
        out.append(QStringLiteral("GRUB_DISABLE_OS_PROBER=false"));
    writeTextFile(root, QStringLiteral("etc/default/grub"), out.join(QLatin1Char('\n')) + QLatin1Char('\n'));
}

void configureSudo(const QString &root, const QStringList &selected, const QString &sudoUser)
{
    QString nopasswdSudoers =
        QStringLiteral("# sabyOS: password-free sudo for members of the sudo group.\n"
                       "# Change this in System Settings > sabyOS Sudo Password or with:\n"
                       "#   sudo sabyos-sudo-password on\n"
                       "%sudo ALL=(ALL:ALL) NOPASSWD: ALL\n");
    if (!sudoUser.isEmpty())
        nopasswdSudoers += QStringLiteral("%1 ALL=(ALL:ALL) NOPASSWD: ALL\n").arg(sudoUser);
    QString nopasswdPolkit =
        QStringLiteral("/* sabyOS: the desktop user and members of the sudo group can use admin apps\n"
                       "   without a password. Remote desktop sessions count too.\n"
                       "   Change this in System Settings > sabyOS Sudo Password or with:\n"
                       "     sudo sabyos-sudo-password on */\n"
                       "polkit.addRule(function(action, subject) {\n");
    if (!sudoUser.isEmpty())
        nopasswdPolkit +=
            QStringLiteral("    if (subject.user == \"%1\") {\n"
                           "        return polkit.Result.YES;\n"
                           "    }\n").arg(sudoUser);
    nopasswdPolkit +=
        QStringLiteral("    if ((subject.isInGroup(\"sudo\") || subject.isInGroup(\"wheel\")) &&\n"
                       "        subject.local && subject.active) {\n"
                       "        return polkit.Result.YES;\n"
                       "    }\n"
                       "});\n");
    if (selected.contains(QStringLiteral("sudo-password"))) {
        removePath(root, QStringLiteral("etc/sudoers.d/90-sabyos-nopasswd"));
        removePath(root, QStringLiteral("etc/polkit-1/rules.d/49-sabyos-nopasswd.rules"));
        removePath(root, QStringLiteral("etc/sabyos/sudo-password-user"));
        writeTextFile(root, QStringLiteral("etc/sabyos/sudo-password"), QStringLiteral("required\n"));
        cDebug() << "sabyOS: sudo will ask for the user password";
    } else {
        writeTextFile(root, QStringLiteral("etc/sudoers.d/90-sabyos-nopasswd"), nopasswdSudoers, 0440);
        writeTextFile(root, QStringLiteral("etc/polkit-1/rules.d/49-sabyos-nopasswd.rules"), nopasswdPolkit, 0644);
        writeTextFile(root, QStringLiteral("etc/sabyos/sudo-password"), QStringLiteral("not-required\n"));
        if (!sudoUser.isEmpty())
            writeTextFile(root, QStringLiteral("etc/sabyos/sudo-password-user"), sudoUser + QLatin1Char('\n'), 0644);
        cDebug() << "sabyOS: sudo and admin apps will not ask for a password";
    }
}

qint64 memTotalKb()
{
    const QString text = readText(QStringLiteral("/proc/meminfo"));
    for (const QString &line : text.split(QLatin1Char('\n'))) {
        if (line.startsWith(QLatin1String("MemTotal:"))) {
            const QStringList parts = line.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
            if (parts.size() >= 2)
                return parts.at(1).toLongLong();
            break;
        }
    }
    return 0;
}

void configureSwap(const QString &root)
{
    const qint64 memKb = memTotalKb();
    const QString swapMode = (memKb > 0 && memKb <= 4194304) ? QStringLiteral("file")
                                                              : QStringLiteral("none");
    writeTextFile(root, QStringLiteral("etc/sabyos/swap.conf"),
                  QStringLiteral("# sabyOS swap settings. Change in sabyOS Settings > Swap memory.\n"
                                 "# 4 GB PCs get a 2 GB disk swap file by default so games have a safety buffer.\n"
                                 "SABYOS_SWAP_MODE=\"%1\"\n"
                                 "SABYOS_SWAP_SIZE_MB=\"2048\"\n"
                                 "SABYOS_SWAP_CHOICE=\"default\"\n").arg(swapMode),
                  0644);
    if (swapMode == QLatin1String("file")) {
        const QString fstab = sysRootPath(root, QStringLiteral("etc/fstab"));
        const QString fstabText = readText(fstab);
        bool hasSwap = false;
        for (const QString &line : fstabText.split(QLatin1Char('\n'))) {
            if (line.trimmed().isEmpty())
                continue;
            const QStringList fields = line.split(QRegularExpression(QStringLiteral("\\s+")),
                                                   Qt::SkipEmptyParts);
            if (fields.size() >= 3 && fields.at(0) == QLatin1String("/swapfile")
                && fields.at(1) == QLatin1String("none") && fields.at(2) == QLatin1String("swap")) {
                hasSwap = true;
                break;
            }
        }
        if (!hasSwap) {
            QString t = fstabText;
            while (t.endsWith(QLatin1Char('\n')))
                t.chop(1);
            QFile f(fstab);
            if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                f.write((t + QStringLiteral("\n/swapfile none swap sw 0 0\n")).toUtf8());
                f.close();
            }
        }
    }
    cDebug() << "sabyOS: swap default" << swapMode << "(MemTotal" << memKb << "kB)";
}

void ensureTempFolders(const QString &root)
{
    for (const QString &rel : {QStringLiteral("tmp"), QStringLiteral("var/tmp"),
                               QStringLiteral("dev/shm")}) {
        const QString path = sysRootPath(root, rel);
        if (QDir(path).exists())
            ::chmod(QFile::encodeName(path).constData(), 01777);
    }
}

void ensureRequiredTools(const QString &root)
{
    struct ToolReq { const char *rel; QStringList packages; };
    const QList<ToolReq> requiredTools = {
        {"usr/bin/pkexec", {QStringLiteral("pkexec"), QStringLiteral("polkitd")}},
        {"usr/bin/sudo", {QStringLiteral("sudo")}},
        {"usr/bin/python3", {QStringLiteral("python3")}},
        {"usr/bin/python3", {QStringLiteral("python3-pyqt5")}},
        {"usr/lib/python3/dist-packages/PyQt5", {QStringLiteral("python3-pyqt5")}},
        {"usr/bin/konsole", {QStringLiteral("konsole")}},
        {"usr/bin/kdialog", {QStringLiteral("kdialog")}},
        {"usr/bin/flatpak", {QStringLiteral("flatpak")}},
        {"usr/bin/apt-get", {QStringLiteral("apt")}},
        {"usr/bin/wget", {QStringLiteral("wget")}},
        {"usr/bin/dolphin", {QStringLiteral("dolphin")}},
        {"usr/bin/gnome-software", {QStringLiteral("gnome-software"),
                                     QStringLiteral("gnome-software-plugin-flatpak")}},
        {"usr/bin/synaptic-pkexec", {QStringLiteral("synaptic")}},
        {"usr/bin/apper", {QStringLiteral("apper")}},
        {"usr/bin/pkcon", {QStringLiteral("packagekit-tools"), QStringLiteral("packagekit")}},
    };
    QStringList missingPkgs;
    for (const ToolReq &tool : requiredTools) {
        if (!QFileInfo::exists(sysRootPath(root, QString::fromLatin1(tool.rel)))) {
            for (const QString &pkg : tool.packages) {
                if (!missingPkgs.contains(pkg))
                    missingPkgs.append(pkg);
            }
        }
    }
    if (!missingPkgs.isEmpty()) {
        cWarning() << "sabyOS: installing missing required tools:" << missingPkgs.join(QLatin1Char(' '));
        apt({QStringLiteral("update")}, 180);
        const int rc = apt(QStringList{QStringLiteral("install"), QStringLiteral("--no-install-recommends")}
                               + missingPkgs,
                           600);
        if (rc != 0)
            cWarning() << "Could not install required tools now:" << missingPkgs.join(QLatin1Char(' '));
    } else {
        cDebug() << "sabyOS: all required admin and app tools are installed";
    }
}

void registerFirefoxAlternatives(const QString &root)
{
    const QString firefox = sysRootPath(root, QStringLiteral("opt/firefox-developer-edition/firefox"));
    QFileInfo fi(firefox);
    if (!fi.isFile() || !fi.isExecutable())
        return;
    for (const QString &name : {QStringLiteral("x-www-browser"), QStringLiteral("gnome-www-browser")}) {
        targetCall({QStringLiteral("update-alternatives"), QStringLiteral("--install"),
                    QStringLiteral("/usr/bin/") + name, name,
                    QStringLiteral("/opt/firefox-developer-edition/firefox"),
                    QStringLiteral("200")},
                   60);
    }
}

void fixUserAccess(const QString &root, const QString &newUser)
{
    if (newUser.isEmpty())
        return;
    const struct passwd *entry = ::getpwnam(newUser.toLocal8Bit().constData());
    if (!entry) {
        cWarning() << "sabyOS: could not finish user access setup: user not found" << newUser;
        return;
    }
    QSet<QString> namesInGroup;
    const QString groupFile = readText(sysRootPath(root, QStringLiteral("etc/group")));
    for (const QString &line : groupFile.split(QLatin1Char('\n'))) {
        const QString trimmed = line.trimmed();
        const QStringList parts = trimmed.split(QLatin1Char(':'));
        if (parts.size() >= 3)
            namesInGroup.insert(parts.at(0));
    }
    QStringList userGroups;
    for (const QString &g : {QStringLiteral("sudo"), QStringLiteral("adm"), QStringLiteral("users"),
                             QStringLiteral("audio"), QStringLiteral("video"),
                             QStringLiteral("plugdev"), QStringLiteral("netdev"),
                             QStringLiteral("lpadmin"), QStringLiteral("scanner"),
                             QStringLiteral("bluetooth"), QStringLiteral("cdrom"),
                             QStringLiteral("floppy"), QStringLiteral("dip")}) {
        if (namesInGroup.contains(g) && g != QString::fromLocal8Bit(entry->pw_name))
            userGroups.append(g);
    }
    if (!userGroups.isEmpty())
        targetCall({QStringLiteral("usermod"), QStringLiteral("-aG"),
                    userGroups.join(QLatin1Char(',')), newUser}, 60);
    const QString home = QString::fromLocal8Bit(entry->pw_dir);
    if (QDir(home).exists())
        targetCall({QStringLiteral("chown"), QStringLiteral("-R"),
                    QStringLiteral("%1:%2").arg(entry->pw_uid).arg(entry->pw_gid), home}, 120);
    cDebug() << "sabyOS: user" << newUser << "has groups" << userGroups.join(QLatin1Char(','))
             << "and owns" << home;
}

void removeLiveFilesAndClean(const QString &root)
{
    for (const QString &rel : {QStringLiteral("etc/sudoers.d/90-sabyos-live"),
                               QStringLiteral("etc/polkit-1/rules.d/49-sabyos-live.rules"),
                               QStringLiteral("etc/xdg/autostart/calamares-desktop-icon.desktop"),
                               QStringLiteral("etc/skel/Desktop/sabyos-installer.desktop"),
                               QStringLiteral("usr/share/applications/sabyos-installer.desktop"),
                               QStringLiteral("usr/share/applications/calamares.desktop"),
                               QStringLiteral("usr/local/bin/sabyos-installer"),
                               QStringLiteral("home/user")})
        removePath(root, rel);
    for (const QString &pattern : {QStringLiteral("home/*/Desktop/sabyos-installer.desktop"),
                                   QStringLiteral("home/*/Desktop/sabyos-windows-app.desktop"),
                                   QStringLiteral("usr/share/icons/*/apps/sabyos-installer.png"),
                                   QStringLiteral("usr/share/icons/*/*/apps/sabyos-installer.png")})
        removeGlob(root, pattern);
    for (const QString &rel : {QStringLiteral("var/cache/apt/archives"), QStringLiteral("var/cache/apt"),
                               QStringLiteral("var/lib/apt/lists"),
                               QStringLiteral("var/cache/swcatalog"), QStringLiteral("var/cache/man"),
                               QStringLiteral("var/log/installer")})
        removePath(root, rel);
    for (const QString &d : {QStringLiteral("var/cache/apt/archives/partial"),
                             QStringLiteral("var/lib/apt/lists/partial"),
                             QStringLiteral("var/cache/apt"), QStringLiteral("var/lib/apt/lists")})
        QDir().mkpath(sysRootPath(root, d));
    for (const QString &rel : {QStringLiteral("usr/share/man"), QStringLiteral("usr/share/info"),
                               QStringLiteral("usr/share/gtk-doc"), QStringLiteral("usr/src"),
                               QStringLiteral("usr/share/icons/Papirus"),
                               QStringLiteral("workspace"),
                               QStringLiteral("root/.bash_history")})
        removePath(root, rel);

    // Keep Debian copyright files, drop the rest of /usr/share/doc.
    const QString docRoot = sysRootPath(root, QStringLiteral("usr/share/doc"));
    if (QDir(docRoot).exists()) {
        const QFileInfoList folders = QDir(docRoot).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot
                                                                    | QDir::Hidden | QDir::System);
        for (const QFileInfo &folder : folders) {
            if (folder.isSymLink())
                continue;
            const QString folderPath = folder.absoluteFilePath();
            const QFileInfoList children = QDir(folderPath).entryInfoList(
                QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
            for (const QFileInfo &child : children) {
                const QString name = child.fileName();
                if (name == QLatin1String("copyright") || name == QLatin1String("changelog.Debian.gz"))
                    continue;
                if (child.isDir() && !child.isSymLink())
                    QDir(child.absoluteFilePath()).removeRecursively();
                else
                    QFile::remove(child.absoluteFilePath());
            }
        }
    }
}

class SabyosComponentsJob : public CppJob
{
public:
    explicit SabyosComponentsJob(QObject *parent = nullptr) : CppJob(parent) {}
    ~SabyosComponentsJob() override {}

    QString prettyName() const override
    {
        return QStringLiteral("sabyOS components");
    }

    JobResult exec() override
    {
        GlobalStorage *gs = JobQueue::instanceGlobalStorage();
        const QString root = gs ? gs->value(QStringLiteral("rootMountPoint")).toString() : QString();
        const QString baseRoot = root.isEmpty() ? QStringLiteral("/") : root;

        QStringList choicePackages;
        QString raw;
        if (gs) {
            choicePackages = stringList(gs->value(QStringLiteral("sabyos_choices_packages")));
            raw = gs->value(QStringLiteral("sabyos_choices_packagechooser")).toString();
            if (raw.isEmpty()) {
                for (const QString &key : {QStringLiteral("packagechooser_packagechooser"),
                                           QStringLiteral("packagechooser_sabyos-components"),
                                           QStringLiteral("packagechooser")}) {
                    const QVariant value = gs->value(key);
                    if (!value.isValid() || value.isNull())
                        continue;
                    if (value.type() == QVariant::String) {
                        raw = value.toString();
                    } else {
                        raw = stringList(value).join(QLatin1Char(','));
                    }
                    if (!raw.isEmpty())
                        break;
                }
            }
        }
        QStringList choicePackagechooser;
        for (const QString &part : raw.split(QLatin1Char(','))) {
            const QString trimmed = part.trimmed();
            if (!trimmed.isEmpty())
                choicePackagechooser.append(trimmed);
        }
        const QStringList selected = selectedComponents(choicePackages, choicePackagechooser);
        cDebug() << "sabyOS components selected:" << selected << "(packages:" << choicePackages << ")";

        // Desktop environments: keep both, or keep only the selected one.
        QStringList desktops;
        for (const QString &item : selected) {
            if (item == QLatin1String("desktop-plasma") || item == QLatin1String("desktop-lxde"))
                desktops.append(item);
        }
        if (desktops.isEmpty()) {
            desktops = QStringList{QStringLiteral("desktop-plasma"), QStringLiteral("desktop-lxde")};
            cWarning() << "sabyOS: no desktop environment was ticked; keeping KDE Plasma and LXDE";
        }
        QStringList desktopNames;
        for (const QString &d : desktops)
            desktopNames.append(d == QLatin1String("desktop-plasma") ? QStringLiteral("plasma")
                                                                      : QStringLiteral("lxde"));
        // SDDM 0.19 stores and compares the full path of the session file.
        const QString defaultSession = (desktopNames == QStringList{QStringLiteral("lxde")})
            ? QStringLiteral("/usr/share/xsessions/LXDE.desktop")
            : QStringLiteral("/usr/share/xsessions/plasma.desktop");
        cDebug() << "sabyOS desktops:" << desktopNames << "(login session:" << defaultSession << ")";

        // Remember the choice so the PnP helper and the update app can show it.
        writeFile(baseRoot, QStringLiteral("etc/sabyos/installed-components"),
                  selected.join(QLatin1Char(',')) + QLatin1Char('\n'));
        writeFile(baseRoot, QStringLiteral("etc/sabyos/desktops"),
                  desktopNames.join(QLatin1Char(',')) + QLatin1Char('\n'));
        writeFile(baseRoot, QStringLiteral("etc/sabyos/installed"), QStringLiteral("1\n"));

        // 1. Install optional apps that the user ticked (needs Internet).
        QStringList wanted;
        for (const InstallItem &item : installItems()) {
            if (selected.contains(item.id))
                wanted += item.packages;
        }
        QStringList pending;
        if (!wanted.isEmpty()) {
            cDebug() << "sabyOS: apt-get update before optional apps";
            apt({QStringLiteral("update")}, 300);
            cDebug() << "sabyOS: installing" << wanted.join(QLatin1Char(' '));
            const int rc = apt(QStringList{QStringLiteral("install"), QStringLiteral("--no-install-recommends")}
                                   + wanted,
                               3600);
            if (rc != 0) {
                pending += wanted;
                cWarning() << "Could not install optional apps (offline?):" << wanted.join(QLatin1Char(' '));
            }
        }
        if (selected.contains(QStringLiteral("gaming"))) {
            cDebug() << "sabyOS: installing Steam from Valve's official repository";
            const int rc = targetCallJob({QStringLiteral("/usr/local/bin/sabyos-steam-install")}, 1800);
            if (rc != 0) {
                pending.append(QStringLiteral("steam"));
                cWarning() << "Could not install Steam from Valve's repository (offline?)";
            }
        }
        if (selected.contains(QStringLiteral("wine12"))) {
            cDebug() << "sabyOS: installing Wine 12 (unstable) from the pinned build";
            const int rc = targetCallJob({QStringLiteral("/usr/local/bin/sabyos-wine12-install")}, 1800);
            if (rc != 0) {
                pending.append(QStringLiteral("wine12"));
                cWarning() << "Could not install Wine 12 (offline?). Install it later from sabyOS Store.";
            }
        }

        // 2. Remove the desktop environment and large components not ticked.
        if (!desktops.contains(QStringLiteral("desktop-plasma"))) {
            cDebug() << "sabyOS: removing KDE Plasma desktop (not selected)";
            purgeIfInstalled(baseRoot, plasmaPurge(), 900, false);
        }
        if (!desktops.contains(QStringLiteral("desktop-lxde"))) {
            cDebug() << "sabyOS: removing LXDE desktop (not selected)";
            purgeIfInstalled(baseRoot, lxdePurge(), 900, false);
        }

        if (!selected.contains(QStringLiteral("wine")) && !selected.contains(QStringLiteral("wine12"))) {
            cDebug() << "sabyOS: removing Wine (not selected)";
            purgeIfInstalled(baseRoot, winePackages(), 600, true);
            // Keep the Wine version manager scripts and its version list so the
            // Store Extensions tab can install Wine 11 or 12 later on this PC.
            for (const QString &rel : {QStringLiteral("opt/wine-stable"), QStringLiteral("opt/wine-devel"),
                                       QStringLiteral("opt/wine-versions"),
                                       QStringLiteral("etc/sabyos/wine-version"),
                                       QStringLiteral("usr/local/bin/wine"),
                                       QStringLiteral("usr/local/bin/wine64"),
                                       QStringLiteral("usr/local/bin/wine32"),
                                       QStringLiteral("usr/local/bin/winecfg"),
                                       QStringLiteral("usr/local/bin/wineboot"),
                                       QStringLiteral("usr/local/bin/wineserver"),
                                       QStringLiteral("usr/local/bin/winepath"),
                                       QStringLiteral("usr/local/bin/winetricks")})
                removePath(baseRoot, rel);
            for (const QString &pattern : {QStringLiteral("usr/bin/wine*"),
                                           QStringLiteral("usr/share/applications/wine*.desktop"),
                                           QStringLiteral("usr/share/applications/sabyos-winecfg.desktop"),
                                           QStringLiteral("usr/share/applications/sabyos-windows-app.desktop"),
                                           QStringLiteral("usr/share/applications/sabyos-windows-app32.desktop")})
                removeGlob(baseRoot, pattern);
        } else {
            // Keep Wine (Wine 12 still keeps Wine 11 as a fallback). Remove old
            // Debian Wine 8 packages if any remain.
            purgeIfInstalled(baseRoot, {QStringLiteral("wine"), QStringLiteral("wine64"),
                                        QStringLiteral("libwine")}, 300, true);
        }

        // 2b. sabyOS Media viewer: keep the overlay files when ticked, remove
        // them when the user did not tick the item.
        if (!selected.contains(QStringLiteral("mediaviewer"))) {
            cDebug() << "sabyOS: removing sabyOS Media (not selected)";
            for (const QString &rel : {QStringLiteral("usr/local/bin/sabyos-media"),
                                       QStringLiteral("usr/share/applications/sabyos-media.desktop")})
                removePath(baseRoot, rel);
            removeGlob(baseRoot, QStringLiteral("usr/share/icons/hicolor/*/apps/sabyos-media.png"));
        }

        // 2c. Debian 13 (Trixie) tools: a separate chroot in /opt/sabyos-debian13.
        if (selected.contains(QStringLiteral("debian13"))) {
            cDebug() << "sabyOS: creating the Debian 13 (Trixie) tools environment";
            const QString debootstrapPath = sysRootPath(baseRoot, QStringLiteral("usr/sbin/debootstrap"));
            if (!QFileInfo(debootstrapPath).isFile()) {
                apt({QStringLiteral("update")}, 300);
                apt({QStringLiteral("install"), QStringLiteral("--no-install-recommends"),
                     QStringLiteral("debootstrap")}, 900);
            }
            const int rc = targetCallJob({QStringLiteral("/usr/local/bin/sabyos-debian13"),
                                           QStringLiteral("create")}, 2700);
            if (rc != 0) {
                pending.append(QStringLiteral("debian13"));
                cWarning() << "Could not create the Debian 13 tools environment (offline?). "
                              "Run 'sudo sabyos-debian13 create' later.";
            }
        } else {
            removePath(baseRoot, QStringLiteral("opt/sabyos-debian13"));
        }

        // 3. Keep the boot menu fast (2 seconds), similar to Windows, and keep
        // the Windows entry from os-prober for dual-boot systems.
        rewriteGrubDefault(baseRoot);
        writeFile(baseRoot, QStringLiteral("etc/default/grub.d/sabyos-os-prober.cfg"),
                  QStringLiteral("# Keep other operating systems (Windows) in the GRUB boot menu.\n"
                                 "GRUB_DISABLE_OS_PROBER=false\n"));

        // 3a. Configure sudo password mode chosen on the installer check box page.
        const QString sudoUser = firstNormalUser(baseRoot);
        configureSudo(baseRoot, selected, sudoUser);

        // 3a-2. Swap default: installed 4 GB (or smaller) PCs get a 2 GB disk swap file.
        configureSwap(baseRoot);

        // Standard writable sticky temp folders.
        ensureTempFolders(baseRoot);

        // 3b. Installed systems must not show the live password. Set a clean
        // message of the day and preselect the new user on the SDDM login screen.
        writeFile(baseRoot, QStringLiteral("etc/motd"),
                  QStringLiteral("   Welcome to sabyOS 1.6.0 (Green Bloom)\n\n"
                                 "   Update channel: sabyos-update --set-channel stable|beta\n"
                                 "   Updates:        sabyos-update --check / --apply / --rollback\n\n"));
        const QString newUser = firstNormalUser(baseRoot);
        if (!newUser.isEmpty()) {
            writeFile(baseRoot, QStringLiteral("var/lib/sddm/state.conf"),
                      QStringLiteral("[Last]\nSession=%1\nUser=%2\n").arg(defaultSession, newUser), 0644);
        }

        // 3c. Make sure the admin and app tools are installed.
        ensureRequiredTools(baseRoot);

        // 3c-2. Register Firefox for x-www-browser / gnome-www-browser.
        registerFirefoxAlternatives(baseRoot);

        // 3d. Make sure the new user can access their files and admin tools.
        fixUserAccess(baseRoot, newUser);

        // 4. Remove live-only files and clean package caches for a small install.
        removeLiveFilesAndClean(baseRoot);

        if (!pending.isEmpty())
            writeFile(baseRoot, QStringLiteral("etc/sabyos/pending-components"),
                      pending.join(QLatin1Char('\n')) + QLatin1Char('\n'));
        else
            removePath(baseRoot, QStringLiteral("etc/sabyos/pending-components"));

        shrinkInstalled(baseRoot);

        apt({QStringLiteral("clean")}, 120);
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
    return new SabyosComponentsJob();
}

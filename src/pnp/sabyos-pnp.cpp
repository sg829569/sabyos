// sabyOS Plug and Play (PnP) driver helper - C++ / Qt5 (no Python).
//
// Finds the computer platform and hardware from the kernel (DMI, PCI, ACPI,
// /proc/cpuinfo), loads the matching Linux kernel modules and installs the
// missing Linux firmware/driver packages from the online Debian archive.
//
// Hardware is matched by generic PCI vendor + class IDs (and virt DMI strings),
// not by a list of laptop or PC models.  Windows drivers (.sys/.inf) cannot be
// loaded by the Linux kernel; the same hardware gets its Linux driver instead.
//
// Commands:
//   sabyos-pnp boot      fast boot-time detection and module loading (no network)
//   sabyos-pnp online    install missing packages after the network is up
//   sabyos-pnp fix       install missing packages now (needs root)
//   sabyos-pnp rollback  remove the Linux drivers added by Plug and Play
//                        (fallback to the drivers that worked before)
//   sabyos-pnp detect    print specs and driver status
//   sabyos-pnp gui       open the Plug and Play screen (live boot autostart)
//   sabyos-pnp --screenshot FILE   render the GUI to a PNG and exit (test)
//
// Test helpers: SABYOS_ROOT, SABYOS_PNP_SYSFS, SABYOS_PNP_PROC,
//               SABYOS_PNP_LIVE=1, SABYOS_PNP_NOAPT=1.
#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFrame>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <QtConcurrent/QtConcurrentRun>
#include <unistd.h>

static QString rootDir() {
    QString r = qEnvironmentVariable("SABYOS_ROOT");
    if (r.isEmpty()) r = "/";
    if (!r.endsWith('/')) r += '/';
    return r;
}
static QString withSlash(QString s) {
    if (!s.endsWith('/')) s += '/';
    return s;
}
static QString sysDir() {
    QString s = qEnvironmentVariable("SABYOS_PNP_SYSFS");
    return s.isEmpty() ? rootDir() + "sys/" : withSlash(s);
}
static QString procDir() {
    QString s = qEnvironmentVariable("SABYOS_PNP_PROC");
    return s.isEmpty() ? rootDir() + "proc/" : withSlash(s);
}
static QString readFile(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return QString();
    return QString::fromLocal8Bit(f.readAll()).trimmed();
}
static void appendLog(const QString &appRoot, const QString &msg) {
    QString line = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss ") + msg + "\n";
    QString p = appRoot + "var/log/sabyos-pnp.log";
    QDir().mkpath(QFileInfo(p).absolutePath());
    QFile f(p);
    if (f.open(QIODevice::Append | QIODevice::Text)) f.write(line.toLocal8Bit());
}
static QString runCmd(const QStringList &args, int timeoutMs = 120000) {
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(args.first(), args.mid(1));
    if (!p.waitForStarted(5000)) return QString();
    if (!p.waitForFinished(timeoutMs)) { p.kill(); p.waitForFinished(1000); }
    return QString::fromLocal8Bit(p.readAll()).trimmed();
}

// Hotfix 57: the GUI writes its own log. The app can run as the user, so
// /var/log/sabyos-pnp.log (root) may not be writable. sabyOS Report copies
// the last lines of this file into the Plug and Play section.
static void appendGuiLog(const QString &msg) {
    QString dir = QDir::homePath() + "/.local/state/sabyos";
    QDir().mkpath(dir);
    QString path = dir + "/pnp-gui.log";
    QFileInfo fi(path);
    if (fi.exists() && fi.size() > 65536) QFile::remove(path);
    QFile f(path);
    if (f.open(QIODevice::Append | QIODevice::Text)) {
        QString line = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss ") + msg + "\n";
        f.write(line.toLocal8Bit());
    }
}

// Hotfix 57: run apt-get and show its output line by line at once (GUI: the
// QProcess readyRead handler reads stdout; CLI fix mode: direct).
static QString runCmdStream(const QStringList &args, int timeoutMs) {
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(args.first(), args.mid(1));
    if (!p.waitForStarted(5000)) {
        fprintf(stdout, "Could not start %s.\n", qPrintable(args.first()));
        fflush(stdout);
        return QString();
    }
    QByteArray all;
    QElapsedTimer timer;
    timer.start();
    while (p.state() != QProcess::NotRunning) {
        if (p.waitForReadyRead(200) || p.bytesAvailable() > 0) {
            QByteArray chunk = p.readAll();
            if (!chunk.isEmpty()) {
                all += chunk;
                fwrite(chunk.constData(), 1, size_t(chunk.size()), stdout);
                fflush(stdout);
            }
        }
        if (timer.elapsed() > timeoutMs) {
            fprintf(stdout, "\nTimed out after %d seconds.\n", timeoutMs / 1000);
            fflush(stdout);
            p.kill();
            p.waitForFinished(1000);
            break;
        }
    }
    QByteArray rest = p.readAll();
    if (!rest.isEmpty()) {
        all += rest;
        fwrite(rest.constData(), 1, size_t(rest.size()), stdout);
        fflush(stdout);
    }
    return QString::fromLocal8Bit(all).trimmed();
}

struct Rule {
    QString vendor, cls, name;
    QStringList modules, packages;
};
struct HwItem {
    QString slot, vendor, device, name;
    QStringList modules, packages;
};
struct Info {
    QString platform = "Physical computer";
    QString vendor, product, board, bios;
    QString cpu, ram;
    bool live = false;
    QList<HwItem> hardware;
    QStringList modules, packages, missing, reinstall, installed, notes;
};

// Check that the firmware files listed by dpkg really exist.
// The sabyOS image trim removed some firmware files while the dpkg status
// still says "installed". Such a package must be reinstalled.
static bool firmwareFilesComplete(const QString &root, const QString &pkg) {
    QFile list(root + "var/lib/dpkg/info/" + pkg + ".list");
    if (!list.open(QIODevice::ReadOnly | QIODevice::Text)) return true;
    int checked = 0;
    QTextStream in(&list);
    while (!in.atEnd()) {
        const QString rel = in.readLine().trimmed();
        if (rel.isEmpty() || rel.endsWith('/')) continue;
        if (!rel.startsWith("/lib/firmware/") && !rel.startsWith("/usr/lib/firmware/")) continue;
        checked++;
        if (!QFileInfo::exists(root + rel.mid(1))) return false;
    }
    return checked > 0;
}

// Hotfix 59: rules use "*" as a wildcard for the vendor or the class.  The
// table covers more common laptop parts: Bluetooth (class 0x0d), SD card
// readers (0x08), cameras (0x0e), USB/Thunderbolt controllers (0x0c) and
// fingerprint readers.  Linux drivers only; Windows .sys/.inf files cannot
// load in the Linux kernel.
static QList<Rule> pciRules() {
    return {
        {"0x1002", "0x03", "AMD Radeon graphics", {"amdgpu", "snd_hda_intel"},
         {"firmware-amd-graphics", "xserver-xorg-video-amdgpu", "mesa-vulkan-drivers", "mesa-va-drivers"}},
        {"0x8086", "0x03", "Intel graphics", {"i915"}, {"xserver-xorg-video-intel", "firmware-misc-nonfree"}},
        {"0x10de", "0x03", "NVIDIA graphics", {"nouveau"}, {"firmware-misc-nonfree"}},
        {"0x15ad", "0x03", "VMware SVGA graphics", {"vmwgfx"}, {"xserver-xorg-video-vmware", "open-vm-tools-desktop"}},
        {"0x1234", "0x03", "QEMU graphics", {"bochs_drm", "virtio_gpu", "qxl"}, {}},
        {"0x1b36", "0x03", "QEMU graphics", {"qxl", "virtio_gpu"}, {}},
        {"0x1af4", "0x03", "VirtIO graphics", {"virtio_gpu"}, {}},
        {"0x80ee", "0x03", "VirtualBox graphics", {"vboxvideo"}, {"virtualbox-guest-utils"}},
        {"0x8086", "0x02", "Intel network", {"e1000e", "igb", "igc", "iwlwifi", "iwlmvm"}, {"firmware-iwlwifi", "wpasupplicant"}},
        {"0x10ec", "0x02", "Realtek network", {"r8169", "rtw88_8822be", "rtw88_8821ce", "rtw89_8852ae", "rtw89_8852be", "rtw89_8852ce"}, {"firmware-realtek", "wpasupplicant"}},
        {"0x168c", "0x02", "Atheros network", {"ath9k", "ath10k_pci", "ath11k_pci"}, {"firmware-atheros", "wpasupplicant"}},
        {"0x14e4", "0x02", "Broadcom network", {"brcmfmac", "bnx2", "tg3"}, {"firmware-brcm80211", "wpasupplicant"}},
        {"0x14c3", "0x02", "MediaTek network", {"mt7921e", "mt7925e", "mt7615e", "mt76x2e"}, {"firmware-misc-nonfree", "wpasupplicant"}},
        {"0x1af4", "0x02", "VirtIO network", {"virtio_net"}, {}},
        {"0x15ad", "0x02", "VMware network", {"vmxnet3"}, {"open-vm-tools"}},
        {"0x1002", "0x04", "AMD HDMI audio", {"snd_hda_intel", "snd_hda_codec_hdmi", "snd_hda_codec_realtek"}, {"firmware-amd-graphics"}},
        {"0x1022", "0x04", "AMD audio", {"snd_hda_intel", "snd_hda_codec_hdmi", "snd_hda_codec_realtek"}, {}},
        {"0x8086", "0x04", "Intel audio", {"snd_hda_intel", "snd_hda_codec_hdmi", "snd_hda_codec_realtek"}, {"firmware-intel-sound", "firmware-sof-signed"}},
        // Hotfix 59: fingerprint vendors come before the wildcard class rules
        // (a fingerprint reader on a USB controller class must not be taken
        // for a USB controller).
        {"0x06cb", "*", "Synaptics fingerprint reader", {}, {"libfprint-2-2", "fprintd"}},
        {"0x04f3", "*", "Elan fingerprint reader", {}, {"libfprint-2-2", "fprintd"}},
        {"0x27c6", "*", "Goodix fingerprint reader", {}, {"libfprint-2-2", "fprintd"}},
        {"0x10ec", "0x0d", "Realtek Bluetooth", {"btusb", "bluetooth"}, {"bluez", "firmware-realtek"}},
        {"0x8086", "0x0d", "Intel Bluetooth", {"btusb", "bluetooth"}, {"bluez"}},
        {"*", "0x0d", "Bluetooth controller", {"btusb", "bluetooth"}, {"bluez"}},
        {"*", "0x08", "SD card reader", {"sdhci_pci", "rtsx_pci", "rtsx_pci_sdmmc"}, {}},
        {"*", "0x0e", "Camera", {"uvcvideo"}, {}},
        {"*", "0x0c", "USB / serial bus controller", {"xhci_pci", "ehci_pci", "thunderbolt", "i2c_i801"}, {}},
    };
}

static Info detect(bool loadModules, bool doLog) {
    Info info;
    const QString sys = sysDir();
    const QString proc = procDir();
    const QString root = rootDir();
    info.vendor = readFile(sys + "class/dmi/id/sys_vendor");
    info.product = readFile(sys + "class/dmi/id/product_name");
    info.board = readFile(sys + "class/dmi/id/board_name");
    info.bios = readFile(sys + "class/dmi/id/bios_vendor");
    const QString dmi = QStringList{info.vendor, info.product, info.board, info.bios}.join(' ');

    QString cpuinfo = readFile(proc + "cpuinfo");
    for (const QString &line : cpuinfo.split('\n')) {
        if (line.startsWith("model name")) {
            info.cpu = line.section(':', 1).trimmed();
            break;
        }
    }
    if (info.cpu.isEmpty()) info.cpu = cpuinfo.contains("AuthenticAMD") ? "AMD" : (cpuinfo.contains("GenuineIntel") ? "Intel" : "Unknown");

    double memGb = 0;
    QString meminfo = readFile(proc + "meminfo");
    for (const QString &line : meminfo.split('\n')) {
        if (line.startsWith("MemTotal:")) {
            QStringList parts = line.section(':', 1).simplified().split(' ');
            if (!parts.isEmpty()) memGb = parts[0].toDouble() / 1024.0 / 1024.0;
            break;
        }
    }
    info.ram = memGb > 0 ? QString::number(memGb, 'f', 1) + " GB" : "unknown";

    QString cmdline = qEnvironmentVariable("SABYOS_PNP_LIVE") == "1" ? "boot=live" : readFile(proc + "cmdline");
    info.live = cmdline.contains("boot=live") || QFileInfo::exists("/run/live") ||
                QFileInfo::exists(root + "run/live") || QFileInfo::exists("/lib/live/mount");

    auto addUniq = [](QStringList &list, const QString &v) { if (!v.isEmpty() && !list.contains(v)) list.append(v); };

    // Virtual machines: generic DMI strings and PCI vendor IDs (no model list).
    struct Virt { const char *needle; const char *label; QStringList modules; QStringList packages; };
    QList<Virt> virts = {
        {"vmware", "VMware virtual machine", {"vmwgfx", "vmxnet3", "vmw_balloon", "vmw_pvscsi"},
         {"open-vm-tools", "open-vm-tools-desktop", "xserver-xorg-video-vmware"}},
        {"innotek", "VirtualBox virtual machine", {"vboxguest", "vboxsf", "vboxvideo"},
         {"virtualbox-guest-utils", "virtualbox-guest-x11"}},
        {"qemu", "QEMU/KVM virtual machine", {"virtio_gpu", "virtio_net", "virtio_blk", "virtio_scsi", "qxl", "bochs_drm"},
         {"spice-vdagent"}},
        {"kvm", "QEMU/KVM virtual machine", {"virtio_gpu", "virtio_net", "virtio_blk", "virtio_scsi", "qxl", "bochs_drm"},
         {"spice-vdagent"}},
        {"bochs", "QEMU/KVM virtual machine", {"virtio_gpu", "virtio_net", "virtio_blk", "virtio_scsi", "qxl", "bochs_drm"},
         {"spice-vdagent"}},
        {"hyper-v", "Hyper-V virtual machine", {"hv_vmbus", "hv_storvsc", "hv_netvsc", "hv_utils", "hv_balloon"}, {"hyperv-daemons"}},
    };
    bool virtFound = false;
    for (const Virt &v : virts) {
        if (dmi.toLower().contains(v.needle)) {
            info.platform = v.label;
            for (const QString &m : v.modules) addUniq(info.modules, m);
            for (const QString &p : v.packages) addUniq(info.packages, p);
            virtFound = true;
            break;
        }
    }

    // PCI devices: generic vendor + class match.
    const QList<Rule> rules = pciRules();
    QDir pciDir(sys + "bus/pci/devices");
    const QStringList slotNames = pciDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QString &slot : slotNames) {
        const QString base = pciDir.absoluteFilePath(slot) + "/";
        const QString ven = readFile(base + "vendor").toLower();
        const QString dev = readFile(base + "device").toLower();
        const QString cls = readFile(base + "class").toLower().left(4);
        if (ven.isEmpty()) continue;
        if (!virtFound) {
            if (ven == "0x15ad") { info.platform = "VMware virtual machine"; virtFound = true; }
            else if (ven == "0x80ee") { info.platform = "VirtualBox virtual machine"; virtFound = true; }
            else if (ven == "0x1af4" || ven == "0x1234" || ven == "0x1b36") { info.platform = "QEMU/KVM virtual machine"; virtFound = true; }
            else if (ven == "0x1414") { info.platform = "Hyper-V virtual machine"; virtFound = true; }
            if (virtFound) {
                for (const Virt &v : virts) {
                    if ((ven == "0x15ad" && v.packages.contains("open-vm-tools")) ||
                        (ven == "0x80ee" && v.packages.contains("virtualbox-guest-utils")) ||
                        (ven == "0x1414" && v.packages.contains("hyperv-daemons")) ||
                        ((ven == "0x1af4" || ven == "0x1234" || ven == "0x1b36") && v.packages.contains("spice-vdagent"))) {
                        for (const QString &m : v.modules) addUniq(info.modules, m);
                        for (const QString &p : v.packages) addUniq(info.packages, p);
                        break;
                    }
                }
            }
        }
        // Hotfix 59: also match Bluetooth, card readers, cameras and USB.
        // A rule with cls "*" (fingerprint readers) can match any class.
        const bool knownClass = cls.startsWith("0x03") || cls.startsWith("0x02")
            || cls.startsWith("0x04") || cls.startsWith("0x08") || cls.startsWith("0x0c")
            || cls.startsWith("0x0d") || cls.startsWith("0x0e");
        for (const Rule &r : rules) {
            if ((r.vendor != "*" && r.vendor != ven)
                || (r.cls != "*" && !cls.startsWith(r.cls))) continue;
            if (!knownClass && r.cls != "*") continue;
            bool dup = false;
            for (const HwItem &h : info.hardware) if (h.name == r.name) { dup = true; break; }
            if (!dup) {
                HwItem h;
                h.slot = slot; h.vendor = ven; h.device = dev; h.name = r.name;
                h.modules = r.modules; h.packages = r.packages;
                info.hardware.append(h);
                for (const QString &m : r.modules) addUniq(info.modules, m);
                for (const QString &p : r.packages) addUniq(info.packages, p);
            }
            break;
        }
    }

    // Installed packages.
    QString out = runCmd({"dpkg-query", "-W", "-f=${Package}\t${Status}\n"}, 20000);
    for (const QString &line : out.split('\n')) {
        int tab = line.indexOf('\t');
        if (tab < 0) continue;
        if (line.mid(tab + 1).trimmed() == "install ok installed")
            info.installed.append(line.left(tab).section(':', 0, 0));
    }
    for (const QString &p : info.packages) {
        if (!info.installed.contains(p)) info.missing.append(p);
        else if (p.startsWith("firmware-") && !firmwareFilesComplete(root, p))
            info.reinstall.append(p);
    }

    if (loadModules) {
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        for (const QString &m : info.modules)
            runCmd({"modprobe", "-q", m}, 15000);
        Q_UNUSED(env);
    }

    // Save state (best effort).
    auto save = [&](const QString &p) {
        QJsonObject o;
        o["platform"] = info.platform;
        o["cpu"] = info.cpu;
        o["ram"] = info.ram;
        o["live"] = info.live;
        o["modules"] = QJsonArray::fromStringList(info.modules);
        o["missing"] = QJsonArray::fromStringList(info.missing);
        o["reinstall"] = QJsonArray::fromStringList(info.reinstall);
        QDir().mkpath(QFileInfo(p).absolutePath());
        QFile f(p);
        if (f.open(QIODevice::WriteOnly)) f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
    };
    const QString runState = qEnvironmentVariable("SABYOS_PNP_STATE");
    const QString varState = qEnvironmentVariable("SABYOS_PNP_PERSIST");
    save(runState.isEmpty() ? root + "run/sabyos/pnp.json" : runState);
    save(varState.isEmpty() ? root + "var/lib/sabyos/pnp.json" : varState);
    if (doLog) {
        appendLog(root, QString("platform: %1 | live=%2 | hardware=%3 | modules=%4 | missing=%5 | reinstall=%6")
                            .arg(info.platform).arg(info.live ? "yes" : "no")
                            .arg(info.hardware.size()).arg(info.modules.join(","))
                            .arg(info.missing.isEmpty() ? "none" : info.missing.join(","))
                            .arg(info.reinstall.isEmpty() ? "none" : info.reinstall.join(",")));
    }
    return info;
}

static QString driverBackupPath(const QString &root) {
    return root + "var/lib/sabyos/pnp-driver-backup.txt";
}

static QStringList readDriverBackup(const QString &root) {
    QStringList pkgs;
    QFile f(driverBackupPath(root));
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return pkgs;
    for (const QString &line : QString::fromUtf8(f.readAll()).split('\n')) {
        const QString s = line.trimmed();
        if (s.isEmpty() || s.startsWith('#')) continue;
        if (!pkgs.contains(s)) pkgs << s;
    }
    pkgs.sort();
    return pkgs;
}

static void writeDriverBackup(const QString &root, const QStringList &pkgs) {
    const QString path = driverBackupPath(root);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) return;
    QString text = QStringLiteral("# sabyOS Plug and Play driver backup (Hotfix 65)\n"
                                  "# These Linux drivers were added by Plug and Play.\n"
                                  "# sabyos-pnp rollback removes them and keeps the old drivers.\n");
    for (const QString &p : pkgs) text += p + '\n';
    f.write(text.toUtf8());
    f.close();
    QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup
                                | QFile::ReadOther);
}

static int cmdRollback() {
    const QString root = rootDir();
    const QStringList pkgs = readDriverBackup(root);
    QTextStream out(stdout);
    if (pkgs.isEmpty()) {
        out << "No Plug and Play driver backup was found. Nothing to remove.\n";
        return 0;
    }
    out << "Removing Linux drivers added by Plug and Play: " << pkgs.join(" ") << "\n";
    out.flush();
    appendLog(root, "rollback requested: " + pkgs.join(" "));
    if (qEnvironmentVariable("SABYOS_PNP_NOAPT") == "1") {
        out << "SABYOS_PNP_NOAPT=1: package manager skipped.\n";
        return 0;
    }
    QString ignored = runCmdStream({"apt-get", "-o", "DPkg::Lock::Timeout=120", "update"}, 300000);
    Q_UNUSED(ignored);
    QStringList aptArgs = {"-y", "--no-install-recommends", "--no-remove",
                           "-o", "APT::Sandbox::User=root",
                           "-o", "DPkg::Lock::Timeout=120", "remove"};
    aptArgs += pkgs;
    QStringList aptCmd = {"apt-get"};
    aptCmd += aptArgs;
    out << runCmdStream(aptCmd, 600000);
    QStringList left;
    for (const QString &pkg : pkgs) {
        QString st = runCmd({"dpkg-query", "-W", "-f=${Status}", pkg}, 10000);
        if (st.contains("install ok installed")) left.append(pkg);
    }
    if (!left.isEmpty()) {
        out << "Could not remove: " << left.join(", ") << "\n";
        appendLog(root, "rollback failed: " + left.join(","));
        return 1;
    }
    QFile::remove(driverBackupPath(root));
    out << "Removed the added Linux drivers. Reboot to use the previous drivers.\n";
    appendLog(root, "rollback finished: removed " + pkgs.join(" "));
    return 0;
}

static QStringList installMissing(const Info &info, QString *output) {
    QStringList failed;
    if ((info.missing.isEmpty() && info.reinstall.isEmpty()) ||
        qEnvironmentVariable("SABYOS_PNP_NOAPT") == "1") return failed;
    const QString root = rootDir();
    const QStringList all = info.missing + info.reinstall;
    appendLog(root, "installing missing drivers: " + all.join(" "));
    fprintf(stdout, "Updating package lists...\n");
    fflush(stdout);
    QString out = runCmdStream({"apt-get", "-o", "DPkg::Lock::Timeout=120", "update"}, 300000);
    auto runApt = [&](const QStringList &pkgs, bool reinstall) {
        if (pkgs.isEmpty()) return;
        fprintf(stdout, "%s: %s\n", reinstall ? "Reinstalling" : "Installing",
                qPrintable(pkgs.join(" ")));
        fflush(stdout);
        QStringList args = {"-y", "--no-install-recommends", "-o", "APT::Sandbox::User=root",
                            "-o", "DPkg::Lock::Timeout=120"};
        if (reinstall) args << "--reinstall";
        else args << "--no-upgrade";
        args << "install" << pkgs;
        QStringList aptCmd = {"apt-get"};
        aptCmd += args;
        out += "\n" + runCmdStream(aptCmd, 900000);
    };
    runApt(info.missing, false);
    runApt(info.reinstall, true);
    QStringList added;
    for (const QString &pkg : info.missing) {
        QString st = runCmd({"dpkg-query", "-W", "-f=${Status}", pkg}, 10000);
        if (!st.contains("install ok installed")) failed.append(pkg);
        else added.append(pkg);
    }
    for (const QString &pkg : info.reinstall) {
        QString st = runCmd({"dpkg-query", "-W", "-f=${Status}", pkg}, 10000);
        if (!st.contains("install ok installed") || !firmwareFilesComplete(root, pkg))
            failed.append(pkg);
    }
    if (!added.isEmpty()) {
        QStringList backup = readDriverBackup(root);
        for (const QString &pkg : added) if (!backup.contains(pkg)) backup << pkg;
        backup.sort();
        writeDriverBackup(root, backup);
        appendLog(root, "driver backup saved: " + backup.join(" "));
    }
    if (output) *output = out;
    appendLog(root, QString("install finished: missing now %1").arg(failed.isEmpty() ? "none" : failed.join(",")));
    return failed;
}

static int cmdDetect() {
    Info i = detect(false, false);
    QTextStream out(stdout);
    out << "sabyOS Plug and Play driver status\n";
    out << "Platform     : " << i.platform << "\n";
    out << "CPU          : " << i.cpu << "\n";
    out << "Memory       : " << i.ram << "\n";
    out << "Mode         : " << (i.live ? "live boot (temporary drivers in RAM)" : "installed system (drivers stay on disk)") << "\n";
    out << "Hardware     :\n";
    if (i.hardware.isEmpty()) out << "  - no special devices found\n";
    for (const HwItem &h : i.hardware)
        out << "  - " << h.name << " [" << h.vendor.mid(2) << ":" << h.device.mid(2) << "]\n";
    out << "Kernel modules: " << (i.modules.isEmpty() ? "none" : i.modules.join(", ")) << "\n";
    out << "Packages     :\n";
    if (i.packages.isEmpty()) out << "  - no extra packages needed\n";
    for (const QString &p : i.packages) {
        QString state = i.reinstall.contains(p) ? "installed, files missing (repair needed)"
                      : (i.installed.contains(p) ? "installed" : "missing");
        out << "  - " << p << " (" << state << ")\n";
    }
    out << "Windows drivers: .sys/.inf files cannot load on Linux; hardware is matched by PCI vendor and class to Linux drivers.\n";
    const QStringList backup = readDriverBackup(rootDir());
    out << "Linux driver backup: " << (backup.isEmpty() ? QStringLiteral("none") : backup.join(", ")) << "\n";
    return 0;
}

// ------------------------------------------------------------------ GUI ----
struct Theme {
    QColor bg, card, card2, border, text, muted, accent, accentText, good, warn, bad;
};

static Theme loadTheme(const QString &root) {
    QString t = qEnvironmentVariable("SABYOS_THEME");
    if (t.isEmpty()) t = readFile(root + "etc/sabyos/theme");
    bool pink = t.contains("dex-pink");
    Theme th;
    if (pink) {
        th.bg = QColor("#3a1028"); th.card = QColor("#4a1735"); th.card2 = QColor("#411b2d");
        th.border = QColor("#7a2b55"); th.text = QColor("#ffe6f2"); th.muted = QColor("#d8a5be");
        th.accent = QColor("#ff529e"); th.accentText = QColor("#2b0b1d");
        th.good = QColor("#7ef0b0"); th.warn = QColor("#ffd166"); th.bad = QColor("#ff7b8a");
    } else {
        th.bg = QColor("#0c1a13"); th.card = QColor("#123322"); th.card2 = QColor("#1b412b");
        th.border = QColor("#2a6b4a"); th.text = QColor("#e8fff2"); th.muted = QColor("#9cc7b0");
        th.accent = QColor("#35c07a"); th.accentText = QColor("#06150d");
        th.good = QColor("#7ef0b0"); th.warn = QColor("#ffd166"); th.bad = QColor("#ff7b8a");
    }
    return th;
}

class PnpWindow : public QWidget {
public:
    explicit PnpWindow(const Theme &t) : th(t) {
        setWindowTitle("sabyOS Plug and Play");
        resize(920, 660);
        setStyleSheet(QString(
            "QWidget { background: %1; color: %2; font-family: 'Noto Sans','DejaVu Sans',sans-serif; font-size: 10.5pt; }"
            "QFrame#card { background: %3; border: 1px solid %4; border-radius: 14px; }"
            "QLabel#title { font-size: 18pt; font-weight: 700; }"
            "QLabel#sub { color: %5; }"
            "QLabel#badge { background: %6; color: %7; border-radius: 9px; padding: 3px 10px; font-weight: 600; }"
            "QLabel#key { color: %5; }"
            "QTableWidget { background: %8; border: 1px solid %4; border-radius: 10px; gridline-color: %4; }"
            "QHeaderView::section { background: %3; color: %5; border: none; padding: 5px; font-weight: 600; }"
            "QPushButton { background: %6; color: %7; border: none; border-radius: 9px; padding: 9px 16px; font-weight: 600; }"
            "QPushButton:disabled { background: %4; color: %5; }"
            "QPushButton#ghost { background: %8; color: %2; border: 1px solid %4; }"
            "QPlainTextEdit { background: %8; border: 1px solid %4; border-radius: 10px; color: %2; }"
        ).arg(th.bg.name(), th.text.name(), th.card.name(), th.border.name(), th.muted.name(),
              th.accent.name(), th.accentText.name(), th.card2.name()));

        auto *lay = new QVBoxLayout(this);
        lay->setContentsMargins(22, 18, 22, 18);
        lay->setSpacing(12);

        auto *head = new QHBoxLayout();
        auto *titles = new QVBoxLayout();
        auto *title = new QLabel("sabyOS Plug and Play");
        title->setObjectName("title");
        auto *sub = new QLabel("Hardware check and driver download. Matches by device ID, not by computer model.");
        sub->setObjectName("sub");
        sub->setWordWrap(true);
        titles->addWidget(title);
        titles->addWidget(sub);
        head->addLayout(titles, 1);
        badge = new QLabel();
        badge->setObjectName("badge");
        head->addWidget(badge, 0, Qt::AlignTop);
        lay->addLayout(head);

        // This computer card.
        auto *specCard = new QFrame();
        specCard->setObjectName("card");
        auto *sg = new QGridLayout(specCard);
        sg->setContentsMargins(16, 12, 16, 12);
        sg->setHorizontalSpacing(16);
        sg->setVerticalSpacing(6);
        int row = 0;
        auto addSpec = [&](const QString &key, QLabel *&valueLabel) {
            auto *k = new QLabel(key);
            k->setObjectName("key");
            valueLabel = new QLabel("...");
            valueLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
            valueLabel->setWordWrap(true);
            sg->addWidget(k, row, 0, Qt::AlignTop);
            sg->addWidget(valueLabel, row, 1);
            row++;
        };
        addSpec("Computer", platformVal);
        addSpec("CPU", cpuVal);
        addSpec("Memory", ramVal);
        addSpec("Detected hardware", hwVal);
        sg->setColumnStretch(1, 1);
        lay->addWidget(specCard);

        // Drivers card.
        auto *drvCard = new QFrame();
        drvCard->setObjectName("card");
        auto *dl = new QVBoxLayout(drvCard);
        dl->setContentsMargins(16, 12, 16, 12);
        dl->setSpacing(8);
        auto *drvTitle = new QLabel("Drivers and firmware");
        drvTitle->setStyleSheet("font-weight: 700; font-size: 12pt;");
        dl->addWidget(drvTitle);
        table = new QTableWidget(0, 3);
        table->setHorizontalHeaderLabels({"Package", "Status", "For hardware"});
        table->verticalHeader()->setVisible(false);
        table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setSelectionMode(QAbstractItemView::NoSelection);
        table->setFixedHeight(176);
        dl->addWidget(table);
        auto *winNote = new QLabel(
            "Windows drivers (.sys / .inf) cannot run in the Linux kernel, so Windows drivers cannot be installed "
            "in sabyOS. sabyOS reads the PCI vendor and class of each device and downloads the Linux driver "
            "instead, so no laptop or PC model list is needed. Existing Linux drivers are not upgraded, and if a "
            "new Linux driver causes a problem, press Remove added drivers to go back. For Windows games, the "
            "Linux graphics driver plus Wine/DXVK is used.");
        winNote->setObjectName("sub");
        winNote->setWordWrap(true);
        dl->addWidget(winNote);
        auto *btns = new QHBoxLayout();
        installBtn = new QPushButton("Install missing drivers (online)");
        rollbackBtn = new QPushButton("Remove added drivers");
        rollbackBtn->setObjectName("ghost");
        rollbackBtn->setToolTip("Fallback: remove the Linux drivers that Plug and Play added and keep the drivers that worked before.");
        rescanBtn = new QPushButton("Rescan");
        rescanBtn->setObjectName("ghost");
        btns->addWidget(installBtn);
        btns->addWidget(rollbackBtn);
        btns->addWidget(rescanBtn);
        btns->addStretch(1);
        dl->addLayout(btns);
        status = new QLabel();
        status->setObjectName("sub");
        status->setWordWrap(true);
        dl->addWidget(status);
        lay->addWidget(drvCard);

        log = new QPlainTextEdit();
        log->setReadOnly(true);
        log->setFixedHeight(120);
        log->setPlainText("Plug and Play is ready.");
        lay->addWidget(log);

        QObject::connect(rescanBtn, &QPushButton::clicked, [this] { refresh(); });
        QObject::connect(installBtn, &QPushButton::clicked, [this] { installNow(); });
        QObject::connect(rollbackBtn, &QPushButton::clicked, [this] { rollbackNow(); });
        refresh();
    }

    // Hotfix 57: the hardware and package check runs in a background thread.
    // dpkg-query can wait (for example while another package tool holds the
    // dpkg lock or the disk is busy). The window opens at once, shows
    // "Checking..." and stays usable. The result comes back to the GUI thread.
    void refresh() {
        if (scanning) return;
        scanning = true;
        rescanBtn->setEnabled(false);
        installBtn->setEnabled(false);
        if (rollbackBtn) rollbackBtn->setEnabled(false);
        status->setText("Checking hardware and driver packages...");
        appendGuiLog(QString("scan started (display=%1 desktop=%2 platform=%3)")
                     .arg(qEnvironmentVariable("DISPLAY", "-"))
                     .arg(qEnvironmentVariable("XDG_CURRENT_DESKTOP", "-"))
                     .arg(QGuiApplication::platformName()));
        auto *watcher = new QFutureWatcher<Info>(this);
        QObject::connect(watcher, &QFutureWatcher<Info>::finished, this, [this, watcher] {
            Info i = watcher->result();
            watcher->deleteLater();
            scanning = false;
            rescanBtn->setEnabled(true);
            applyInfo(i);
            appendGuiLog(QString("scan done: platform=%1 hardware=%2 packages=%3 missing=%4 reinstall=%5")
                         .arg(i.platform).arg(i.hardware.size()).arg(i.packages.size())
                         .arg(i.missing.isEmpty() ? "none" : i.missing.join(","))
                         .arg(i.reinstall.isEmpty() ? "none" : i.reinstall.join(",")));
        });
        watcher->setFuture(QtConcurrent::run([] { return detect(false, false); }));
    }

    void applyInfo(const Info &i) {
        info = i;
        QString extra = i.vendor;
        if (!i.product.isEmpty()) extra += (extra.isEmpty() ? "" : " / ") + i.product;
        platformVal->setText(extra.isEmpty() ? i.platform : QString("%1  (%2)").arg(i.platform, extra));
        cpuVal->setText(i.cpu);
        ramVal->setText(i.ram);
        QStringList hwNames;
        for (const HwItem &h : i.hardware)
            hwNames << QString("%1 [%2:%3]").arg(h.name, h.vendor.mid(2), h.device.mid(2));
        hwVal->setText(hwNames.isEmpty() ? "No special devices found" : hwNames.join(", "));
        badge->setText(i.live ? "LIVE BOOT  -  drivers load into RAM" : "Installed system  -  drivers stay on disk");

        // Which hardware needs each package.
        QStringList pkgs = i.packages;
        table->setRowCount(pkgs.size());
        int missingCount = 0;
        for (int r = 0; r < pkgs.size(); ++r) {
            const QString &pkg = pkgs[r];
            QStringList usedBy;
            for (const HwItem &h : i.hardware)
                if (h.packages.contains(pkg) && !usedBy.contains(h.name)) usedBy << h.name;
            bool repair = i.reinstall.contains(pkg);
            bool have = i.installed.contains(pkg) && !repair;
            if (!have) missingCount++;
            auto *c0 = new QTableWidgetItem(pkg);
            auto *c1 = new QTableWidgetItem(have ? "Installed"
                                                 : (repair ? "Installed, files missing - repair online"
                                                           : "Missing - download online"));
            c1->setForeground(have ? th.good : th.warn);
            auto *c2 = new QTableWidgetItem(usedBy.isEmpty() ? i.platform : usedBy.join(", "));
            c2->setForeground(th.muted);
            table->setItem(r, 0, c0);
            table->setItem(r, 1, c1);
            table->setItem(r, 2, c2);
        }
        if (pkgs.isEmpty()) {
            table->setRowCount(1);
            table->setItem(0, 0, new QTableWidgetItem("none"));
            auto *ok = new QTableWidgetItem("Nothing to install");
            ok->setForeground(th.good);
            table->setItem(0, 1, ok);
            table->setItem(0, 2, new QTableWidgetItem("All detected hardware uses built-in kernel drivers"));
        }
        installBtn->setEnabled(missingCount > 0);
        if (rollbackBtn) rollbackBtn->setEnabled(!readDriverBackup(rootDir()).isEmpty());
        if (missingCount == 0 && pkgs.isEmpty())
            status->setText(QString("%1 kernel module(s) are ready. No extra driver package is needed.").arg(i.modules.size()));
        else if (missingCount == 0)
            status->setText("All driver packages are installed.");
        else
            status->setText(QString("%1 driver package(s) missing. Press Install missing drivers to download them from the online Debian archive.").arg(missingCount));
    }

    void installNow() {
        if (scanning) return;
        QStringList all = info.missing + info.reinstall;
        if (all.isEmpty()) return;
        installBtn->setEnabled(false);
        rescanBtn->setEnabled(false);
        log->appendPlainText("Downloading: " + all.join(", "));
        appendGuiLog("install requested: " + all.join(" "));
        status->setText(QString("Installing %1 package(s) online. This can take a few minutes...").arg(all.size()));
        QStringList cmd;
        if (geteuid() == 0) cmd = QStringList{"/usr/local/bin/sabyos-pnp", "fix"};
        else if (QFileInfo("/usr/local/bin/sabyos-admin-run").isExecutable())
            cmd = QStringList{"/usr/local/bin/sabyos-admin-run", "/usr/local/bin/sabyos-pnp", "fix"};
        else cmd = QStringList{"pkexec", "/usr/local/bin/sabyos-pnp", "fix"};
        appendGuiLog("install command: " + cmd.join(" "));
        auto *proc = new QProcess(this);
        proc->setProcessChannelMode(QProcess::MergedChannels);
        QObject::connect(proc, &QProcess::readyRead, [this, proc] {
            QString s = QString::fromLocal8Bit(proc->readAll());
            for (const QString &ln : s.split('\n')) {
                if (ln.trimmed().isEmpty()) continue;
                log->appendPlainText(ln);
                appendGuiLog("install: " + ln.trimmed().left(300));
            }
        });
        QObject::connect(proc, &QProcess::errorOccurred, [this, proc](QProcess::ProcessError err) {
            appendGuiLog(QString("install error %1: %2").arg(int(err)).arg(proc->errorString()));
            log->appendPlainText("Install command error: " + proc->errorString());
        });
        QObject::connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                         [this, proc](int code, QProcess::ExitStatus) {
            if (code != 0)
                log->appendPlainText("Install command ended with code " + QString::number(code) + ".");
            appendGuiLog(QString("install finished rc=%1").arg(code));
            proc->deleteLater();
            rescanBtn->setEnabled(true);
            refresh();
        });
        proc->start(cmd.first(), cmd.mid(1));
        if (!proc->waitForStarted(4000)) {
            appendGuiLog("install command could not start: " + cmd.join(" "));
            log->appendPlainText("Could not start the install command.");
            rescanBtn->setEnabled(true);
            refresh();
        }
    }

    void rollbackNow() {
        if (scanning) return;
        installBtn->setEnabled(false);
        rollbackBtn->setEnabled(false);
        rescanBtn->setEnabled(false);
        log->appendPlainText("Removing the Linux drivers added by Plug and Play...");
        appendGuiLog("rollback requested");
        status->setText("Removing the added Linux drivers and keeping the previous Linux drivers...");
        QStringList cmd;
        if (geteuid() == 0) cmd = QStringList{"/usr/local/bin/sabyos-pnp", "rollback"};
        else if (QFileInfo("/usr/local/bin/sabyos-admin-run").isExecutable())
            cmd = QStringList{"/usr/local/bin/sabyos-admin-run", "/usr/local/bin/sabyos-pnp", "rollback"};
        else cmd = QStringList{"pkexec", "/usr/local/bin/sabyos-pnp", "rollback"};
        appendGuiLog("rollback command: " + cmd.join(" "));
        auto *proc = new QProcess(this);
        proc->setProcessChannelMode(QProcess::MergedChannels);
        QObject::connect(proc, &QProcess::readyRead, [this, proc] {
            QString s = QString::fromLocal8Bit(proc->readAll());
            for (const QString &ln : s.split('\n')) {
                if (ln.trimmed().isEmpty()) continue;
                log->appendPlainText(ln);
                appendGuiLog("rollback: " + ln.trimmed().left(300));
            }
        });
        QObject::connect(proc, &QProcess::errorOccurred, [this, proc](QProcess::ProcessError err) {
            appendGuiLog(QString("rollback error %1: %2").arg(int(err)).arg(proc->errorString()));
            log->appendPlainText("Rollback command error: " + proc->errorString());
        });
        QObject::connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                         [this, proc](int code, QProcess::ExitStatus) {
            if (code != 0)
                log->appendPlainText("Rollback command ended with code " + QString::number(code) + ".");
            appendGuiLog(QString("rollback finished rc=%1").arg(code));
            proc->deleteLater();
            rescanBtn->setEnabled(true);
            refresh();
        });
        proc->start(cmd.first(), cmd.mid(1));
        if (!proc->waitForStarted(4000)) {
            appendGuiLog("rollback command could not start: " + cmd.join(" "));
            log->appendPlainText("Could not start the rollback command.");
            rescanBtn->setEnabled(true);
            refresh();
        }
    }

    QPushButton *installBtn = nullptr;
    QPushButton *rollbackBtn = nullptr;
    QPushButton *rescanBtn = nullptr;
    bool scanning = false;
    QTableWidget *table = nullptr;
    QLabel *platformVal = nullptr, *cpuVal = nullptr, *ramVal = nullptr, *hwVal = nullptr;
    QLabel *badge = nullptr, *status = nullptr;
    QPlainTextEdit *log = nullptr;
    Theme th;
    Info info;
};

static int runGui(int argc, char **argv) {
    QApplication app(argc, argv);
    app.setApplicationName("sabyOS Plug and Play");
    appendGuiLog(QString("gui start: uid=%1 display=%2 desktop=%3 session=%4")
                 .arg(geteuid()).arg(qEnvironmentVariable("DISPLAY", "-"))
                 .arg(qEnvironmentVariable("XDG_CURRENT_DESKTOP", "-"))
                 .arg(qEnvironmentVariable("XDG_SESSION_DESKTOP", "-")));
    const Theme th = loadTheme(rootDir());
    PnpWindow w(th);
    QString shot;
    for (int i = 1; i < argc; ++i) {
        if (QString(argv[i]) == "--screenshot" && i + 1 < argc) shot = argv[i + 1];
    }
    if (!shot.isEmpty()) {
        w.show();
        QTimer::singleShot(900, [&] {
            w.grab().save(shot);
            app.quit();
        });
    } else {
        w.show();
    }
    return app.exec();
}

int main(int argc, char **argv) {
    QStringList args;
    for (int i = 1; i < argc; ++i) args << QString::fromLocal8Bit(argv[i]);
    const QString cmd = args.isEmpty() ? "detect" : args.first();
    const QString root = rootDir();
    if (cmd == "gui" || cmd == "--gui" || cmd == "--screenshot") return runGui(argc, argv);
    if (cmd == "boot") {
        Info i = detect(geteuid() == 0, true);
        Q_UNUSED(i);
        return 0;
    }
    if (cmd == "online") {
        Info i = detect(false, true);
        if (!i.missing.isEmpty()) {
            QString out;
            installMissing(i, &out);
            detect(false, true);
        }
        return 0;
    }
    if (cmd == "rollback") return cmdRollback();
    if (cmd == "fix") {
        Info i = detect(false, true);
        QString out;
        QStringList failed = installMissing(i, &out);
        Info after = detect(false, true);
        Q_UNUSED(out);
        QTextStream(stdout) << (failed.isEmpty() ? "Installed missing packages.\n" : "Could not install: " + failed.join(", ") + "\n");
        QTextStream(stdout) << (after.live ? "Live (temporary drivers): drivers are in RAM.\n" : "Installed system (permanent drivers): drivers stay on disk.\n");
        return failed.isEmpty() ? 0 : 1;
    }
    if (cmd == "detect") return cmdDetect();
    QTextStream(stdout) << "Usage: sabyos-pnp boot|online|fix|rollback|detect|gui\n";
    Q_UNUSED(root);
    return 0;
}

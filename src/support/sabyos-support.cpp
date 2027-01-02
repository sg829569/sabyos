// sabyOS Support - C++ / Qt5 Widgets (Hotfix 69, no Python)
//
// Collects crash logs, the sabyOS Report and system info into one support
// bundle. The user can save it, copy it, or send it: sabyOS Support uploads
// the bundle and opens a GitHub issue with the link.
//
// Usage:
//   sabyos-support                 open the Support window
//   sabyos-support --safe-notice   show the Safe Mode notice window
//   sabyos-support --text          print the bundle
//   sabyos-support --collect [FILE] save the bundle (default ~/sabyOS-support-TIME.txt)
//   sabyos-support --upload [FILE] save, upload and print the link
//   sabyos-support --recover       leave Safe Mode (normal desktop after logout)
//   sabyos-support --screenshot FILE
//   sabyos-support --version
#include <QtWidgets>
#include <QtGui>
#include <QtCore>

#include <algorithm>
#include <unistd.h>
#include <sys/utsname.h>

static const QString SUPPORT_VERSION = QStringLiteral("1.6.0.70");
static const QString SUPPORT_GITHUB_ISSUE = QStringLiteral("https://github.com/sg829569/sabyos/issues/new");

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------

static QString appRoot() {
    return QString::fromLocal8Bit(qgetenv("SABYOS_ROOT")).trimmed();
}

static QString sysPath(const QString &path) {
    const QString r = appRoot();
    if (r.isEmpty()) return path;
    for (const char *prefix : {"/etc/", "/usr/", "/var/", "/lib/", "/opt/",
                               "/run/", "/boot/", "/bin/", "/sbin/"}) {
        if (path.startsWith(QLatin1String(prefix))) return r + path;
    }
    return path;
}

static QString homeDir() {
    const QString h = QString::fromLocal8Bit(qgetenv("HOME")).trimmed();
    if (!h.isEmpty()) return h;
    return QDir::homePath();
}

static QStringList splitLines(const QString &text) {
    QStringList out;
    if (text.isEmpty()) return out;
    out = text.split(QLatin1Char('\n'));
    for (QString &s : out)
        if (s.endsWith(QLatin1Char('\r'))) s.chop(1);
    if (!out.isEmpty() && out.last().isEmpty()) out.removeLast();
    return out;
}

static QString tailText(const QString &text, int lines) {
    if (text.isEmpty()) return QString();
    QStringList l = splitLines(text);
    if (l.size() > lines) l = l.mid(l.size() - lines);
    return l.join(QLatin1Char('\n'));
}

static QString cutText(const QString &s, int n) {
    return s.size() > n ? s.left(n) : s;
}

static QString readText(const QString &path, int limit = 400000) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return QString();
    return QString::fromUtf8(f.read(limit)).trimmed();
}

static bool isExecutableFile(const QString &path) {
    const QByteArray p = path.toLocal8Bit();
    if (p.isEmpty()) return false;
    QFileInfo fi(path);
    return fi.exists() && fi.isFile() && ::access(p.constData(), X_OK) == 0;
}

static QString whichCmd(const QString &name) {
    if (name.contains('/')) return isExecutableFile(name) ? name : QString();
    const QString pathEnv = QString::fromLocal8Bit(qgetenv("PATH"));
    for (const QString &dir : pathEnv.split(':', Qt::SkipEmptyParts)) {
        const QString cand = dir + "/" + name;
        if (isExecutableFile(cand)) return cand;
    }
    return QString();
}

struct RunResult {
    int rc = 127;
    QString out;
};

static RunResult runFull(const QString &prog, const QStringList &args, int timeoutMs,
                         const QByteArray &input = QByteArray()) {
    RunResult r;
    if (prog.isEmpty()) return r;
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(prog, args);
    if (!p.waitForStarted(3000)) return r;
    if (!input.isEmpty()) p.write(input);
    p.closeWriteChannel();
    if (!p.waitForFinished(timeoutMs)) {
        p.kill();
        p.waitForFinished(1000);
        r.rc = -9;
    } else {
        r.rc = p.exitCode();
    }
    r.out = QString::fromUtf8(p.readAll());
    return r;
}

static QString redactSecrets(QString text) {
    static const QRegularExpression rx(QStringLiteral(
        "(?i)\\b(password|passwd|passphrase|token|secret|api[_-]?key|authorization)\\b"
        "(\\s*[:=]\\s*)([^\\s\"']+)"));
    text.replace(rx, QStringLiteral("\\1\\2<hidden>"));
    static const QRegularExpression bearer(QStringLiteral("(?i)\\bBearer\\s+[A-Za-z0-9._~+/=-]+"));
    text.replace(bearer, QStringLiteral("Bearer <hidden>"));
    return text;
}

static QString releaseLine(const QString &key) {
    const QString text = readText(sysPath(QStringLiteral("/etc/sabyos-release")), 4096);
    for (const QString &line : splitLines(text)) {
        if (line.startsWith(key + QLatin1Char('='))) {
            QString v = line.mid(key.size() + 1).trimmed();
            if (v.startsWith(QLatin1Char('"'))) v.remove(0, 1);
            if (v.endsWith(QLatin1Char('"'))) v.chop(1);
            return v;
        }
    }
    return QString();
}

// ---------------------------------------------------------------------------
// Theme (same palette as sabyos-settings / sabyos-report)
// ---------------------------------------------------------------------------

struct Theme {
    QString id, name, iconTheme;
    QHash<QString, QString> c;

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
            {"good", "#7cf2ae"}, {"warn", "#ffd27a"}, {"warn_bg", "#35270b"},
            {"warn_border", "#7b5b1e"},
            {"button_bg", "#10241a"}, {"button_hover", "#173b2a"},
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
            {"good", "#ff9ccb"}, {"warn", "#ffd27a"}, {"warn_bg", "#47283a"},
            {"warn_border", "#935074"},
            {"button_bg", "#451433"}, {"button_hover", "#5a1b42"},
            {"log_bg", "#200815"}, {"log_text", "#ffd6ea"}, {"scroll", "#7a2f5a"},
        };
    }

    static Theme load() {
        Theme t;
        QString state = QString::fromLocal8Bit(qgetenv("SABYOS_THEME")).trimmed();
        if (state.isEmpty()) state = readText(sysPath(QStringLiteral("/etc/sabyos/theme")));
        t.id = normalize(state);
        if (t.id == "dex-pink") {
            t.name = "Dex Pink";
            t.iconTheme = "DexPink";
            t.c = pink();
        } else {
            t.name = "Saby Green";
            t.iconTheme = "SabyGreen";
            t.c = green();
        }
        return t;
    }

    QString qss(QString tpl) const {
        static const QRegularExpression rx(QStringLiteral("@([a-z_0-9]+)"));
        auto it = rx.globalMatch(tpl);
        QVector<QRegularExpressionMatch> matches;
        while (it.hasNext()) matches.append(it.next());
        for (int i = matches.size() - 1; i >= 0; --i) {
            const auto &m = matches.at(i);
            if (c.contains(m.captured(1)))
                tpl.replace(m.capturedStart(), m.capturedLength(), c.value(m.captured(1)));
        }
        return tpl;
    }
};

static Theme gTheme;

// ---------------------------------------------------------------------------
// Data collection
// ---------------------------------------------------------------------------

struct CrashData {
    int count = 0;
    QStringList titles;
    QString text;
};

struct BundleData {
    QString text;
    QString summary;
    QString crashSummary;
    QString crashText;
    bool safeMode = false;
};

static bool isSafeModeActive() {
    return QFileInfo::exists(sysPath(QStringLiteral("/var/lib/sabyos/safe-session"))) ||
           QFileInfo::exists(homeDir() + QStringLiteral("/.local/state/sabyos/safe-session"));
}

static QString systemSummary() {
    QStringList lines;
    const QString ver = releaseLine(QStringLiteral("SABYOS_VERSION"));
    const QString codename = releaseLine(QStringLiteral("SABYOS_CODENAME"));
    const QString base = releaseLine(QStringLiteral("SABYOS_BASE"));
    lines << QStringLiteral("sabyOS: %1%2%3")
                 .arg(ver.isEmpty() ? QStringLiteral("unknown") : ver,
                      codename.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(codename),
                      base.isEmpty() ? QString() : QStringLiteral(", %1").arg(base));
    QString host = QSysInfo::machineHostName();
    if (host.isEmpty()) host = readText(sysPath(QStringLiteral("/etc/hostname")));
    if (host.isEmpty()) host = QStringLiteral("unknown");
    lines << QStringLiteral("Computer: %1").arg(host);
    struct utsname u;
    QString kernel = QStringLiteral("unknown");
    if (::uname(&u) == 0)
        kernel = QStringLiteral("%1 %2 %3").arg(QString::fromLocal8Bit(u.sysname),
                                                QString::fromLocal8Bit(u.release),
                                                QString::fromLocal8Bit(u.machine)).trimmed();
    lines << QStringLiteral("Kernel: %1").arg(kernel);
    QString desktop = QString::fromLocal8Bit(qgetenv("XDG_CURRENT_DESKTOP")).trimmed();
    if (desktop.isEmpty()) desktop = QString::fromLocal8Bit(qgetenv("XDG_SESSION_DESKTOP")).trimmed();
    if (desktop.isEmpty()) desktop = QString::fromLocal8Bit(qgetenv("DESKTOP_SESSION")).trimmed();
    if (desktop.isEmpty()) desktop = QStringLiteral("unknown");
    lines << QStringLiteral("Desktop: %1").arg(desktop);

    QString cpu = QSysInfo::currentCpuArchitecture();
    for (const QString &ln : splitLines(readText(QStringLiteral("/proc/cpuinfo"), 200000))) {
        if (ln.startsWith(QStringLiteral("model name"))) {
            const int p = ln.indexOf(QLatin1Char(':'));
            if (p >= 0 && p + 1 < ln.size()) cpu = ln.mid(p + 1).trimmed();
            break;
        }
    }
    lines << QStringLiteral("CPU: %1").arg(cpu);

    QString mem = QStringLiteral("unknown");
    for (const QString &ln : splitLines(readText(QStringLiteral("/proc/meminfo"), 20000))) {
        if (ln.startsWith(QStringLiteral("MemTotal:"))) {
            const QStringList f = ln.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
            if (f.size() >= 2) {
                bool ok = false;
                const double kb = f.at(1).toDouble(&ok);
                if (ok) mem = QStringLiteral("%1 GB").arg(kb / 1024.0 / 1024.0, 0, 'f', 1);
            }
            break;
        }
    }
    lines << QStringLiteral("Memory: %1").arg(mem);

    QString gpu;
    const QString lspci = whichCmd(QStringLiteral("lspci"));
    if (!lspci.isEmpty()) {
        const RunResult r = runFull(lspci, {}, 5000);
        for (const QString &ln : splitLines(r.out)) {
            if (ln.contains(QStringLiteral("VGA"), Qt::CaseInsensitive) ||
                ln.contains(QStringLiteral("3D controller"), Qt::CaseInsensitive) ||
                ln.contains(QStringLiteral("Display controller"), Qt::CaseInsensitive)) {
                const int p = ln.indexOf(QLatin1Char(':'));
                const QString val = p >= 0 ? ln.mid(p + 1).trimmed() : ln.trimmed();
                if (!val.isEmpty()) {
                    if (!gpu.isEmpty()) gpu += QStringLiteral("; ");
                    gpu += val;
                }
            }
        }
    }
    lines << QStringLiteral("GPU: %1").arg(gpu.isEmpty() ? QStringLiteral("unknown") : gpu);

    QString uptime = QStringLiteral("unknown");
    const QString up = readText(QStringLiteral("/proc/uptime"), 1000).section(QLatin1Char(' '), 0, 0);
    bool ok = false;
    const double secs = up.toDouble(&ok);
    if (ok) {
        const int total = int(secs / 60);
        uptime = QStringLiteral("%1 h %2 min").arg(total / 60).arg(total % 60);
    }
    lines << QStringLiteral("Uptime: %1").arg(uptime);
    lines << QStringLiteral("Safe Mode: %1").arg(isSafeModeActive() ? QStringLiteral("active") : QStringLiteral("off"));
    return lines.join(QLatin1Char('\n'));
}

static CrashData collectCrashData() {
    CrashData c;
    const QString crashRoot = sysPath(QStringLiteral("/var/lib/sabyos/crashes"));
    QDir dir(crashRoot);
    QStringList names = dir.entryList(QStringList() << QStringLiteral("crash-*"),
                                      QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    std::reverse(names.begin(), names.end());
    for (const QString &name : names.mid(0, 6)) {
        const QString folder = dir.filePath(name);
        const QString summary = readText(folder + QStringLiteral("/summary.txt"), 8000);
        QString reason;
        for (const QString &ln : splitLines(summary)) {
            if (ln.startsWith(QStringLiteral("Reason:"))) {
                reason = ln.mid(7).trimmed();
                break;
            }
        }
        if (reason.isEmpty()) reason = QStringLiteral("previous boot did not shut down cleanly");
        c.titles << QStringLiteral("%1: %2").arg(name, reason);
        c.text += QStringLiteral("\n--- Crash record %1 ---\n%2\n").arg(name, cutText(summary, 4000));
        for (const char *sub : {"journal-errors.log", "journal-previous.log", "plasma-session-run.log",
                                "crash-fallback.log", "funkstrap-setup.log", "xorg.log"}) {
            const QString body = readText(folder + QStringLiteral("/") + QString::fromLatin1(sub), 30000);
            if (!body.isEmpty())
                c.text += QStringLiteral("\n[%1]\n%2\n").arg(QString::fromLatin1(sub), tailText(body, 120));
        }
        ++c.count;
    }
    const QString fallbackLog = homeDir() + QStringLiteral("/.local/state/sabyos/crash-fallback.log");
    const QString fallback = readText(fallbackLog, 40000);
    if (!fallback.isEmpty()) {
        c.titles << QStringLiteral("Session fallback: %1").arg(cutText(fallback.section(QLatin1Char('\n'), 0, 0), 120));
        c.text += QStringLiteral("\n--- Session fallback log (%1) ---\n%2\n").arg(fallbackLog, tailText(fallback, 150));
        ++c.count;
    }
    const QString guardLog = readText(sysPath(QStringLiteral("/var/lib/sabyos/crash-guard.log")), 30000);
    if (!guardLog.isEmpty())
        c.text += QStringLiteral("\n--- Crash guard log ---\n%1\n").arg(tailText(guardLog, 100));
    const QString plasmaLog = readText(homeDir() + QStringLiteral("/.local/state/sabyos/plasma-session-run.log"), 40000);
    if (!plasmaLog.isEmpty())
        c.text += QStringLiteral("\n--- Plasma session log (tail) ---\n%1\n").arg(tailText(plasmaLog, 100));
    for (const QString &path : {sysPath(QStringLiteral("/var/lib/sabyos/funkstrap-setup.log")),
                                homeDir() + QStringLiteral("/.local/state/sabyos/funkstrap-bridge.log")}) {
        const QString log = readText(path, 30000);
        if (!log.isEmpty())
            c.text += QStringLiteral("\n--- %1 (tail) ---\n%2\n").arg(path, tailText(log, 80));
    }
    const QString journalctl = whichCmd(QStringLiteral("journalctl"));
    if (!journalctl.isEmpty() && appRoot().isEmpty()) {
        for (const QStringList &args : {QStringList{QStringLiteral("-b"), QStringLiteral("-1"),
                                                   QStringLiteral("-p"), QStringLiteral("3"),
                                                   QStringLiteral("-n"), QStringLiteral("80"),
                                                   QStringLiteral("--no-pager")},
                                        QStringList{QStringLiteral("-b"), QStringLiteral("-p"), QStringLiteral("3"),
                                                   QStringLiteral("-n"), QStringLiteral("60"),
                                                   QStringLiteral("--no-pager")}}) {
            const RunResult r = runFull(journalctl, args, 6000);
            if (r.rc == 0 && !r.out.trimmed().isEmpty()) {
                const QString label = args.contains(QStringLiteral("-1"))
                    ? QStringLiteral("Previous boot error log (journalctl -b -1 -p 3)")
                    : QStringLiteral("This boot error log (journalctl -b -p 3)");
                c.text += QStringLiteral("\n--- %1 ---\n%2\n").arg(label, tailText(r.out, 80));
            }
        }
    }
    if (isSafeModeActive()) {
        c.text += QStringLiteral("\n--- Safe Mode ---\nsabyOS started the safe desktop after a crash fallback.\n");
        const QString marker = readText(homeDir() + QStringLiteral("/.local/state/sabyos/safe-session"), 2000);
        if (!marker.isEmpty())
            c.text += QStringLiteral("Session fallback marker:\n%1\n").arg(marker);
    }
    if (c.text.trimmed().isEmpty()) c.text = QStringLiteral("No crash logs found.");
    return c;
}

static QString reportText() {
    QString bin = QString::fromLocal8Bit(qgetenv("SABYOS_REPORT_BIN")).trimmed();
    if (bin.isEmpty()) bin = whichCmd(QStringLiteral("sabyos-report"));
    if (bin.isEmpty()) {
        const QString cand = sysPath(QStringLiteral("/usr/local/bin/sabyos-report"));
        if (isExecutableFile(cand)) bin = cand;
    }
    if (bin.isEmpty()) return QString();
    const RunResult r = runFull(bin, {QStringLiteral("--text")}, 45000);
    return r.rc == 0 ? r.out.trimmed() : QString();
}

static BundleData collectData() {
    BundleData d;
    d.safeMode = isSafeModeActive();
    d.summary = systemSummary();
    const CrashData c = collectCrashData();
    d.crashSummary = QStringLiteral("Safe Mode: %1\n%2 crash record%3 found")
                         .arg(d.safeMode ? QStringLiteral("active") : QStringLiteral("off"))
                         .arg(c.count)
                         .arg(c.count == 1 ? QString() : QStringLiteral("s"));
    if (!c.titles.isEmpty()) {
        QStringList shown = c.titles.mid(0, 5);
        for (const QString &t : shown) d.crashSummary += QStringLiteral("\n- ") + cutText(t, 110);
    } else {
        d.crashSummary += QStringLiteral("\nNo crash logs yet.");
    }
    d.crashText = c.text;
    QStringList parts;
    parts << QStringLiteral("sabyOS Support bundle")
          << QStringLiteral("Generated: %1").arg(QDateTime::currentDateTime().toString(Qt::ISODate))
          << QStringLiteral("Support app version: %1").arg(SUPPORT_VERSION)
          << QString();
    parts << QStringLiteral("=== System summary ===") << d.summary << QString();
    parts << QStringLiteral("=== Crash logs and safe-mode fallback ===") << c.text.trimmed() << QString();
    const QString report = reportText();
    parts << QStringLiteral("=== sabyOS Report ===")
          << (report.isEmpty() ? QStringLiteral("sabyOS Report was not available.") : report) << QString();
    parts << QStringLiteral("=== End of bundle ===");
    QString bundle = parts.join(QLatin1Char('\n')) + QLatin1Char('\n');
    if (bundle.size() > 1500000) {
        bundle = bundle.left(1499000);
        bundle += QStringLiteral("\n\n[Bundle shortened to 1.5 MB.]\n");
    }
    d.text = redactSecrets(bundle);
    return d;
}

// ---------------------------------------------------------------------------
// Save, upload and recovery
// ---------------------------------------------------------------------------

static QString saveBundle(const QString &text, const QString &pathIn = QString()) {
    QString path = pathIn;
    if (path.isEmpty()) {
        path = homeDir() + QStringLiteral("/sabyOS-support-%1.txt")
                                .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")));
    }
    const QString dir = QFileInfo(path).absolutePath();
    if (!QDir().mkpath(dir)) return QString();
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return QString();
    f.write(text.toUtf8());
    f.close();
    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                    QFileDevice::ReadGroup | QFileDevice::ReadOther);
    return path;
}

static QString uploadLinkFromOutput(const QString &out) {
    const QStringList lines = splitLines(out);
    for (int i = lines.size() - 1; i >= 0; --i) {
        const QString line = lines.at(i).trimmed();
        if (line.startsWith(QStringLiteral("https://")) || line.startsWith(QStringLiteral("http://")))
            return line;
    }
    return QString();
}

static QString uploadBundle(const QString &path, QString *error = nullptr) {
    auto setError = [error](const QString &msg) { if (error) *error = msg; };
    const QString curl = whichCmd(QStringLiteral("curl"));
    if (curl.isEmpty()) {
        setError(QStringLiteral("curl is not installed."));
        return QString();
    }
    QString url = QString::fromLocal8Bit(qgetenv("SABYOS_SUPPORT_UPLOAD_URL")).trimmed();
    if (url.isEmpty()) url = QStringLiteral("https://envs.sh");
    const RunResult r = runFull(curl, {QStringLiteral("-fsS"), QStringLiteral("--max-time"),
                                       QStringLiteral("90"), QStringLiteral("-F"),
                                       QStringLiteral("file=@") + path, url}, 95000);
    if (r.rc != 0) {
        setError(cutText(r.out.trimmed(), 500));
        return QString();
    }
    const QString link = uploadLinkFromOutput(r.out);
    if (!link.isEmpty()) return link;
    setError(QStringLiteral("The upload service did not return a link. %1").arg(cutText(r.out.trimmed(), 300)));
    return QString();
}

static QString issueUrl(const BundleData &d, const QString &link) {
    const QString host = QSysInfo::machineHostName();
    const QString title = QStringLiteral("sabyOS support report: %1").arg(host.isEmpty() ? QStringLiteral("crash report") : host);
    QString body = QStringLiteral("I used sabyOS Support to send this report.\n\n");
    body += QStringLiteral("Bundle link: %1\n\n").arg(link);
    body += QStringLiteral("### System summary\n```\n%1\n```\n\n").arg(d.summary);
    body += QStringLiteral("### Crash logs\n```\n%1\n```\n\n").arg(d.crashSummary);
    body += QStringLiteral("### What happened\n(Write what you did before the crash here.)\n");
    if (body.size() > 5000) body = body.left(5000) + QStringLiteral("\n...");
    return SUPPORT_GITHUB_ISSUE + QStringLiteral("?title=") +
           QString::fromLatin1(QUrl::toPercentEncoding(title)) + QStringLiteral("&body=") +
           QString::fromLatin1(QUrl::toPercentEncoding(body));
}

static bool recoverSafeMode(QWidget *parent, QString *message) {
    auto setMsg = [message](const QString &m) { if (message) *message = m; };
    const QString root = appRoot();
    if (!root.isEmpty()) {
        QFile::remove(root + QStringLiteral("/var/lib/sabyos/safe-session"));
        QFile::remove(root + QStringLiteral("/etc/sddm.conf.d/90-sabyos-safe.conf"));
        QFile::remove(homeDir() + QStringLiteral("/.local/state/sabyos/safe-session"));
        setMsg(QStringLiteral("Normal desktop restored. Log out or restart to use KDE Plasma."));
        return true;
    }
    QFile::remove(homeDir() + QStringLiteral("/.local/state/sabyos/safe-session"));
    const bool rootNeeded = QFileInfo::exists(QStringLiteral("/var/lib/sabyos/safe-session")) ||
                            QFileInfo::exists(QStringLiteral("/etc/sddm.conf.d/90-sabyos-safe.conf"));
    if (!rootNeeded) {
        setMsg(QStringLiteral("Normal desktop restored. Log out or restart to use KDE Plasma."));
        return true;
    }
    QString guard = QString::fromLocal8Bit(qgetenv("SABYOS_CRASH_GUARD_BIN")).trimmed();
    if (guard.isEmpty()) guard = QStringLiteral("/usr/local/bin/sabyos-crash-guard");
    if (::geteuid() == 0) {
        const RunResult r = runFull(guard, {QStringLiteral("recover")}, 10000);
        setMsg(r.out.trimmed().isEmpty() ? QStringLiteral("Normal desktop restored.") : r.out.trimmed());
        return r.rc == 0;
    }
    const QString sudo = whichCmd(QStringLiteral("sudo"));
    if (sudo.isEmpty()) {
        setMsg(QStringLiteral("sudo is not installed, so Safe Mode settings cannot be reset."));
        return false;
    }
    RunResult r = runFull(sudo, {QStringLiteral("-n"), guard, QStringLiteral("recover")}, 8000);
    if (r.rc != 0 && parent) {
        bool ok = false;
        const QString password = QInputDialog::getText(parent, QStringLiteral("Administrator password"),
            QStringLiteral("Enter your password to return to the normal KDE Plasma desktop:"),
            QLineEdit::Password, QString(), &ok);
        if (!ok || password.isEmpty()) {
            setMsg(QStringLiteral("Canceled."));
            return false;
        }
        r = runFull(sudo, {QStringLiteral("-S"), QStringLiteral("-p"), QString(), guard,
                           QStringLiteral("recover")}, 10000, password.toUtf8() + "\n");
    }
    const QString out = r.out.trimmed();
    setMsg(out.isEmpty() ? (r.rc == 0 ? QStringLiteral("Normal desktop restored. Log out or restart to use KDE Plasma.")
                                      : QStringLiteral("Could not restore the normal desktop."))
                         : out);
    return r.rc == 0;
}

// ---------------------------------------------------------------------------
// GUI
// ---------------------------------------------------------------------------

static const char *STYLE = R"QSS(
* { font-family: "Ubuntu", "DejaVu Sans", sans-serif; font-size: 10pt; }
QWidget#root { background: @bg; }
QLabel#title { font-size: 18pt; font-weight: 700; color: @text_bright; }
QLabel#sub { color: @text_sub; }
QFrame#card {
    background: @card_bg; border: 1px solid @card_border; border-radius: 10px;
}
QLabel#cardTitle { font-size: 11pt; font-weight: 600; color: @card_title; }
QLabel#cardBody { color: @text; }
QLabel#status { color: @text_muted; }
QTextEdit, QPlainTextEdit {
    background: @log_bg; color: @log_text; border: 1px solid @card_border;
    border-radius: 8px; font-family: "DejaVu Sans Mono", monospace; font-size: 9.5pt;
    padding: 6px;
}
QTextEdit#aboutText {
    background: @card_bg; color: @text;
    font-family: "Ubuntu", "DejaVu Sans", sans-serif; font-size: 10pt;
    border: none; padding: 14px;
}
QTabWidget::pane { border: 1px solid @card_border; border-radius: 8px; background: @card_bg; }
QTabBar::tab {
    background: @button_bg; color: @text_sub; padding: 8px 18px;
    border: 1px solid @card_border; border-bottom: none;
    border-top-left-radius: 6px; border-top-right-radius: 6px;
}
QTabBar::tab:selected { background: @accent; color: @accent_text; border-color: @accent; }
QPushButton {
    background: @button_bg; color: @text; border: 1px solid @border_soft;
    border-radius: 6px; padding: 8px 18px;
}
QPushButton:hover { background: @button_hover; border-color: @accent; }
QPushButton#primary {
    background: @accent; color: @accent_text; border: 1px solid @accent;
    font-weight: 600;
}
QPushButton#primary:hover { background: @accent_hover; }
QFrame#warn { background: @warn_bg; border: 1px solid @warn_border; border-radius: 8px; }
QLabel#warnText { color: @warn; font-weight: 600; }
QScrollBar:vertical { background: @bg; width: 12px; }
QScrollBar::handle:vertical { background: @scroll; border-radius: 5px; min-height: 24px; }
)QSS";

class SupportWindow : public QWidget {
public:
    explicit SupportWindow(const BundleData *preload = nullptr);
    void refresh();
private:
    BundleData data;
    bool collecting = false;
    QFrame *banner = nullptr;
    QLabel *systemLabel = nullptr;
    QLabel *crashLabel = nullptr;
    QLabel *status = nullptr;
    QTextEdit *preview = nullptr;
    QPushButton *saveBtn = nullptr;
    QPushButton *copyBtn = nullptr;
    QPushButton *sendBtn = nullptr;
    QProcess *uploadProc = nullptr;
    QString uploadTemp;
    void applyData(const BundleData &d);
    void setCollecting(bool on);
    void updateBanner();
    void saveAs();
    void copyBundle();
    void sendReport();
    void uploadFinished(int exitCode, QProcess::ExitStatus status);
    void uploadFailed(const QString &message);
    void recover();
};

SupportWindow::SupportWindow(const BundleData *preload) {
    setObjectName(QStringLiteral("root"));
    setWindowTitle(QStringLiteral("sabyOS Support"));
    resize(1080, 760);
    setMinimumSize(860, 620);
    setStyleSheet(gTheme.qss(QString::fromLatin1(STYLE)));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(22, 18, 22, 16);
    layout->setSpacing(10);

    auto *title = new QLabel(QStringLiteral("sabyOS Support"), this);
    title->setObjectName(QStringLiteral("title"));
    layout->addWidget(title);
    auto *sub = new QLabel(QStringLiteral("Send crash logs, the sabyOS Report and system info. "
                                          "This makes problems easier to fix. No passwords are included."), this);
    sub->setObjectName(QStringLiteral("sub"));
    sub->setWordWrap(true);
    layout->addWidget(sub);

    banner = new QFrame(this);
    banner->setObjectName(QStringLiteral("warn"));
    auto *bl = new QHBoxLayout(banner);
    bl->setContentsMargins(14, 10, 14, 10);
    auto *btext = new QLabel(QStringLiteral("Safe Mode is active after a crash. The light safe desktop started "
                                            "so you can use the computer. Send the crash logs to get help."), banner);
    btext->setObjectName(QStringLiteral("warnText"));
    btext->setWordWrap(true);
    bl->addWidget(btext, 1);
    auto *recoverBtn = new QPushButton(QStringLiteral("Return to normal desktop"), banner);
    QObject::connect(recoverBtn, &QPushButton::clicked, this, [this]() { recover(); });
    bl->addWidget(recoverBtn);
    layout->addWidget(banner);

    auto *cards = new QHBoxLayout();
    cards->setSpacing(12);
    auto makeCard = [&](const QString &titleText, QLabel **bodyOut) {
        auto *card = new QFrame(this);
        card->setObjectName(QStringLiteral("card"));
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(14, 12, 14, 12);
        cl->setSpacing(6);
        auto *ct = new QLabel(titleText, card);
        ct->setObjectName(QStringLiteral("cardTitle"));
        cl->addWidget(ct);
        auto *body = new QLabel(card);
        body->setObjectName(QStringLiteral("cardBody"));
        body->setWordWrap(true);
        body->setTextInteractionFlags(Qt::TextSelectableByMouse);
        cl->addWidget(body, 1);
        *bodyOut = body;
        return card;
    };
    cards->addWidget(makeCard(QStringLiteral("This computer"), &systemLabel), 1);
    cards->addWidget(makeCard(QStringLiteral("Crash logs"), &crashLabel), 1);
    layout->addLayout(cards);

    auto *tabs = new QTabWidget(this);
    preview = new QTextEdit(tabs);
    preview->setReadOnly(true);
    preview->setLineWrapMode(QTextEdit::NoWrap);
    tabs->addTab(preview, QStringLiteral("Bundle preview"));
    auto *about = new QLabel(QStringLiteral(
        "The support bundle has three parts:\n\n"
        "1. System info: sabyOS version, kernel, desktop, CPU, memory, GPU and uptime.\n"
        "2. Crash logs: records from the crash fallback guard, the Plasma session log, "
        "the Funkstrap bridge log and error lines from the system journal.\n"
        "3. sabyOS Report: the full report (graphics, audio, Bluetooth, Steam games, "
        "updates, storage and more).\n\n"
        "Lines that look like passwords, tokens or secret keys are replaced with <hidden>.\n"
        "Save the bundle to check it yourself before you send it.\n\n"
        "Send report uploads the bundle to envs.sh (a public file host) and opens a new "
        "GitHub issue in your browser with the link. Click Create issue on GitHub to send it."), tabs);
    about->setObjectName(QStringLiteral("aboutText"));
    about->setWordWrap(true);
    about->setTextInteractionFlags(Qt::TextSelectableByMouse);
    about->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    about->setContentsMargins(16, 14, 16, 14);
    tabs->addTab(about, QStringLiteral("What is sent"));
    layout->addWidget(tabs, 1);

    status = new QLabel(QStringLiteral("Ready."), this);
    status->setObjectName(QStringLiteral("status"));
    status->setWordWrap(true);
    layout->addWidget(status);

    auto *buttons = new QHBoxLayout();
    auto *refreshBtn = new QPushButton(QStringLiteral("Refresh"), this);
    QObject::connect(refreshBtn, &QPushButton::clicked, this, [this]() { refresh(); });
    buttons->addWidget(refreshBtn);
    saveBtn = new QPushButton(QStringLiteral("Save bundle..."), this);
    QObject::connect(saveBtn, &QPushButton::clicked, this, [this]() { saveAs(); });
    buttons->addWidget(saveBtn);
    copyBtn = new QPushButton(QStringLiteral("Copy bundle"), this);
    QObject::connect(copyBtn, &QPushButton::clicked, this, [this]() { copyBundle(); });
    buttons->addWidget(copyBtn);
    auto *reportBtn = new QPushButton(QStringLiteral("Open sabyOS Report"), this);
    QObject::connect(reportBtn, &QPushButton::clicked, this, []() {
        QString bin = whichCmd(QStringLiteral("sabyos-report"));
        if (bin.isEmpty()) bin = QStringLiteral("/usr/local/bin/sabyos-report");
        QProcess::startDetached(bin, {});
    });
    buttons->addWidget(reportBtn);
    buttons->addStretch(1);
    auto *closeBtn = new QPushButton(QStringLiteral("Close"), this);
    QObject::connect(closeBtn, &QPushButton::clicked, this, &QWidget::close);
    buttons->addWidget(closeBtn);
    sendBtn = new QPushButton(QStringLiteral("Send report..."), this);
    sendBtn->setObjectName(QStringLiteral("primary"));
    QObject::connect(sendBtn, &QPushButton::clicked, this, [this]() { sendReport(); });
    buttons->addWidget(sendBtn);
    layout->addLayout(buttons);

    if (preload) {
        applyData(*preload);
    } else {
        preview->setPlainText(QStringLiteral("Collecting crash logs, system info and the sabyOS Report..."));
        systemLabel->setText(QStringLiteral("Collecting..."));
        crashLabel->setText(QStringLiteral("Collecting..."));
        status->setText(QStringLiteral("Collecting data. This can take a few seconds..."));
        QTimer::singleShot(80, this, [this]() { refresh(); });
    }
}

void SupportWindow::updateBanner() {
    banner->setVisible(data.safeMode || isSafeModeActive());
}

void SupportWindow::applyData(const BundleData &d) {
    data = d;
    systemLabel->setText(d.summary);
    crashLabel->setText(d.crashSummary);
    preview->setPlainText(d.text);
    updateBanner();
    status->setText(QStringLiteral("Bundle ready. %1 characters. Review it, then Save or Send report.")
                        .arg(d.text.size()));
    setCollecting(false);
}

void SupportWindow::setCollecting(bool on) {
    collecting = on;
    if (saveBtn) saveBtn->setEnabled(!on);
    if (copyBtn) copyBtn->setEnabled(!on);
    if (sendBtn) sendBtn->setEnabled(!on);
}

void SupportWindow::refresh() {
    if (collecting) return;
    setCollecting(true);
    status->setText(QStringLiteral("Collecting data. This can take a few seconds..."));
    QPointer<SupportWindow> self(this);
    QThread *thread = QThread::create([self]() {
        const BundleData d = collectData();
        if (!self) return;
        QMetaObject::invokeMethod(self, [self, d]() {
            if (self) self->applyData(d);
        }, Qt::QueuedConnection);
    });
    QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
}

void SupportWindow::saveAs() {
    if (data.text.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("sabyOS Support"), QStringLiteral("The bundle is still loading."));
        return;
    }
    const QString def = homeDir() + QStringLiteral("/sabyOS-support-%1.txt")
                                      .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")));
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Save sabyOS support bundle"), def,
                                                       QStringLiteral("Text files (*.txt);;All files (*)"),
                                                       nullptr, QFileDialog::DontUseNativeDialog);
    if (path.isEmpty()) return;
    const QString written = saveBundle(data.text, path);
    if (written.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Save failed"), QStringLiteral("Could not save the bundle."));
        return;
    }
    status->setText(QStringLiteral("Saved to %1").arg(written));
}

void SupportWindow::copyBundle() {
    if (data.text.isEmpty()) return;
    QApplication::clipboard()->setText(data.text);
    status->setText(QStringLiteral("Bundle copied to the clipboard."));
}

void SupportWindow::sendReport() {
    if (data.text.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("sabyOS Support"), QStringLiteral("The bundle is still loading."));
        return;
    }
    const auto answer = QMessageBox::question(this, QStringLiteral("Send report"),
        QStringLiteral("Send this support bundle now?\n\n"
                       "sabyOS Support uploads the bundle to envs.sh (a public file host) and opens a "
                       "GitHub issue in your browser with the link. Click Create issue on GitHub to send it.\n\n"
                       "The bundle has system info, crash logs and the sabyOS Report. Passwords and tokens "
                       "are hidden. You can review the bundle preview first."),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
    if (answer != QMessageBox::Yes) return;

    const QString temp = QDir::tempPath() + QStringLiteral("/sabyos-support-upload-%1.txt")
                                                .arg(QCoreApplication::applicationPid());
    const QString saved = saveBundle(data.text, temp);
    if (saved.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Send failed"), QStringLiteral("Could not make the upload file."));
        return;
    }
    if (uploadProc) return;
    const QString curl = whichCmd(QStringLiteral("curl"));
    if (curl.isEmpty()) {
        QFile::remove(saved);
        QMessageBox::warning(this, QStringLiteral("Upload failed"),
            QStringLiteral("Could not upload the support bundle.\n\ncurl is not installed.\n\n"
                           "Check your Internet connection, then try Save bundle and send the file by hand."));
        return;
    }
    QString url = QString::fromLocal8Bit(qgetenv("SABYOS_SUPPORT_UPLOAD_URL")).trimmed();
    if (url.isEmpty()) url = QStringLiteral("https://envs.sh");
    uploadTemp = saved;
    uploadProc = new QProcess(this);
    QProcess *proc = uploadProc;
    proc->setProcessChannelMode(QProcess::MergedChannels);
    QObject::connect(proc, &QProcess::errorOccurred, this, [this, proc](QProcess::ProcessError err) {
        if (err == QProcess::FailedToStart && uploadProc == proc)
            uploadFailed(QStringLiteral("Could not start curl."));
    });
    QObject::connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                     [this](int code, QProcess::ExitStatus st) { uploadFinished(code, st); });
    status->setText(QStringLiteral("Uploading the support bundle..."));
    setCollecting(true);
    proc->start(curl, {QStringLiteral("-fsS"), QStringLiteral("--max-time"), QStringLiteral("90"),
                       QStringLiteral("-F"), QStringLiteral("file=@") + saved, url});
    QTimer::singleShot(95000, this, [this, proc]() {
        if (uploadProc == proc && proc->state() != QProcess::NotRunning) proc->kill();
    });
}

void SupportWindow::uploadFailed(const QString &message) {
    QProcess *proc = uploadProc;
    uploadProc = nullptr;
    if (proc) {
        proc->disconnect(this);
        proc->deleteLater();
    }
    const QString temp = uploadTemp;
    uploadTemp.clear();
    if (!temp.isEmpty()) QFile::remove(temp);
    setCollecting(false);
    status->setText(QStringLiteral("Upload failed."));
    QMessageBox::warning(this, QStringLiteral("Upload failed"),
        QStringLiteral("Could not upload the support bundle.\n\n%1\n\nCheck your Internet connection, "
                       "then try Save bundle and send the file by hand.").arg(message));
}

void SupportWindow::uploadFinished(int exitCode, QProcess::ExitStatus exitStatus) {
    if (!uploadProc) return;
    QProcess *proc = uploadProc;
    uploadProc = nullptr;
    const QString out = QString::fromUtf8(proc->readAll());
    proc->deleteLater();
    const QString temp = uploadTemp;
    uploadTemp.clear();
    if (!temp.isEmpty()) QFile::remove(temp);
    setCollecting(false);
    if (exitStatus != QProcess::NormalExit || exitCode != 0) {
        QString err = out.trimmed();
        if (err.isEmpty()) err = QStringLiteral("The upload did not finish. curl exit code %1.").arg(exitCode);
        status->setText(QStringLiteral("Upload failed."));
        QMessageBox::warning(this, QStringLiteral("Upload failed"),
            QStringLiteral("Could not upload the support bundle.\n\n%1\n\nCheck your Internet connection, "
                           "then try Save bundle and send the file by hand.").arg(cutText(err, 500)));
        return;
    }
    const QString link = uploadLinkFromOutput(out);
    if (link.isEmpty()) {
        status->setText(QStringLiteral("Upload failed."));
        QMessageBox::warning(this, QStringLiteral("Upload failed"),
            QStringLiteral("Could not upload the support bundle.\n\n%1\n\nCheck your Internet connection, "
                           "then try Save bundle and send the file by hand.")
                .arg(QStringLiteral("The upload service did not return a link. %1").arg(cutText(out.trimmed(), 300))));
        return;
    }
    QApplication::clipboard()->setText(link);
    status->setText(QStringLiteral("Bundle uploaded: %1 (link copied)").arg(link));
    const QString url = issueUrl(data, link);
    QDesktopServices::openUrl(QUrl(url));
    QMessageBox box(this);
    box.setWindowTitle(QStringLiteral("Report uploaded"));
    box.setText(QStringLiteral("The support bundle is uploaded and the link is copied to the clipboard.\n\n%1\n\n"
                               "GitHub opened in your browser. Add what happened and click Create issue.").arg(link));
    box.setInformativeText(QStringLiteral("Keep the link safe: anyone with it can download the bundle."));
    QPushButton *openBtn = box.addButton(QStringLiteral("Open GitHub issue"), QMessageBox::AcceptRole);
    box.addButton(QStringLiteral("Close"), QMessageBox::RejectRole);
    box.exec();
    if (box.clickedButton() == openBtn) QDesktopServices::openUrl(QUrl(url));
}

void SupportWindow::recover() {
    QString msg;
    if (recoverSafeMode(this, &msg)) {
        data.safeMode = isSafeModeActive();
        updateBanner();
        QMessageBox::information(this, QStringLiteral("Normal desktop"), msg);
        refresh();
    } else {
        QMessageBox::warning(this, QStringLiteral("Safe Mode"), msg);
    }
}

static int runGui(const QString &screenshot) {
    const BundleData preload = screenshot.isEmpty() ? BundleData() : collectData();
    SupportWindow win(screenshot.isEmpty() ? nullptr : &preload);
    win.show();
    if (!screenshot.isEmpty()) {
        QTimer::singleShot(300, &win, [&win, screenshot]() {
            win.grab().save(screenshot);
            QApplication::quit();
        });
    }
    return QApplication::exec();
}

static int runSafeNotice(const QString &screenshot) {
    QWidget win;
    win.setObjectName(QStringLiteral("root"));
    win.setWindowTitle(QStringLiteral("sabyOS Safe Mode"));
    win.setMinimumWidth(620);
    win.resize(660, 250);
    win.setStyleSheet(gTheme.qss(QString::fromLatin1(STYLE)));
    auto *layout = new QVBoxLayout(&win);
    layout->setContentsMargins(22, 20, 22, 18);
    layout->setSpacing(10);
    auto *title = new QLabel(QStringLiteral("sabyOS started in Safe Mode"), &win);
    title->setObjectName(QStringLiteral("title"));
    layout->addWidget(title);
    auto *text = new QLabel(QStringLiteral("The last session did not close normally (a crash, freeze or power cut). "
                                           "sabyOS started the light LXDE desktop so the computer stays usable. "
                                           "Crash logs were saved. Open sabyOS Support to send them, or return to "
                                           "the normal KDE Plasma desktop."), &win);
    text->setObjectName(QStringLiteral("sub"));
    text->setWordWrap(true);
    layout->addWidget(text);
    layout->addStretch(1);
    auto *buttons = new QHBoxLayout();
    auto *supportBtn = new QPushButton(QStringLiteral("Open sabyOS Support"), &win);
    supportBtn->setObjectName(QStringLiteral("primary"));
    QObject::connect(supportBtn, &QPushButton::clicked, &win, [&win]() {
        const QString exe = QCoreApplication::applicationFilePath();
        QProcess::startDetached(exe, {});
        win.close();
    });
    buttons->addWidget(supportBtn);
    auto *recoverBtn = new QPushButton(QStringLiteral("Return to normal desktop"), &win);
    QObject::connect(recoverBtn, &QPushButton::clicked, &win, [&win]() {
        QString msg;
        const bool ok = recoverSafeMode(&win, &msg);
        if (ok) QMessageBox::information(&win, QStringLiteral("Normal desktop"), msg);
        else QMessageBox::warning(&win, QStringLiteral("Safe Mode"), msg);
        win.close();
    });
    buttons->addWidget(recoverBtn);
    buttons->addStretch(1);
    auto *closeBtn = new QPushButton(QStringLiteral("Close"), &win);
    QObject::connect(closeBtn, &QPushButton::clicked, &win, &QWidget::close);
    buttons->addWidget(closeBtn);
    layout->addLayout(buttons);
    win.show();
    if (!screenshot.isEmpty()) {
        QTimer::singleShot(300, &win, [&win, screenshot]() {
            win.grab().save(screenshot);
            QApplication::quit();
        });
    }
    return QApplication::exec();
}

// ---------------------------------------------------------------------------
// Entry point
// ---------------------------------------------------------------------------

int main(int argc, char **argv) {
    QStringList args;
    for (int i = 1; i < argc; ++i) args << QString::fromLocal8Bit(argv[i]);
    if (args.contains(QStringLiteral("--help")) || args.contains(QStringLiteral("-h"))) {
        QTextStream out(stdout);
        out << "sabyOS Support: send crash logs, the sabyOS Report and system info.\n\n"
               "Usage:\n"
               "  sabyos-support                  Open the Support window.\n"
               "  sabyos-support --safe-notice    Show the Safe Mode notice.\n"
               "  sabyos-support --text           Print the support bundle.\n"
               "  sabyos-support --collect [FILE] Save the bundle to a file.\n"
               "  sabyos-support --upload [FILE]  Save, upload and print the link.\n"
               "  sabyos-support --recover        Return to the normal desktop.\n"
               "  sabyos-support --screenshot FILE Save a picture of the window.\n"
               "  sabyos-support --version        Show the version.\n";
        return 0;
    }
    if (args.contains(QStringLiteral("--version"))) {
        QTextStream out(stdout);
        out << "sabyOS Support " << SUPPORT_VERSION << "\n";
        return 0;
    }
    if (args.contains(QStringLiteral("--recover"))) {
        QString msg;
        const bool ok = recoverSafeMode(nullptr, &msg);
        QTextStream out(ok ? stdout : stderr);
        out << msg << "\n";
        return ok ? 0 : 1;
    }
    const int shotIdx = args.indexOf(QStringLiteral("--screenshot"));
    const QString shot = (shotIdx >= 0 && shotIdx + 1 < args.size()) ? args.at(shotIdx + 1) : QString();
    const bool wantText = args.contains(QStringLiteral("--text"));
    const int collectIdx = args.indexOf(QStringLiteral("--collect"));
    const bool wantCollect = collectIdx >= 0;
    const int uploadIdx = args.indexOf(QStringLiteral("--upload"));
    const bool wantUpload = uploadIdx >= 0;
    const bool hasDisplay = !qEnvironmentVariableIsEmpty("DISPLAY") ||
                            !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") ||
                            !qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM");
    if (wantText) {
        QTextStream out(stdout);
        out << collectData().text << "\n";
        return 0;
    }
    if (wantCollect || wantUpload) {
        const int idx = wantUpload ? uploadIdx : collectIdx;
        QString path;
        if (idx + 1 < args.size() && !args.at(idx + 1).startsWith('-')) path = args.at(idx + 1);
        const BundleData d = collectData();
        const QString saved = saveBundle(d.text, path);
        if (saved.isEmpty()) {
            QTextStream(stderr) << "Could not save the support bundle.\n";
            return 1;
        }
        if (!wantUpload) {
            QTextStream out(stdout);
            out << saved << "\n";
            return 0;
        }
        QString err;
        const QString link = uploadBundle(saved, &err);
        if (link.isEmpty()) {
            QTextStream(stderr) << "Upload failed: " << err << "\n";
            return 1;
        }
        QTextStream out(stdout);
        out << saved << "\n" << link << "\n";
        return 0;
    }
    if (args.contains(QStringLiteral("--safe-notice"))) {
        if (!shot.isEmpty() || hasDisplay) {
            QApplication app(argc, argv);
            app.setApplicationName(QStringLiteral("sabyOS Support"));
            gTheme = Theme::load();
            return runSafeNotice(shot);
        }
        QTextStream out(stdout);
        out << collectData().text << "\n";
        return 0;
    }
    if (!shot.isEmpty() || hasDisplay) {
        QApplication app(argc, argv);
        app.setApplicationName(QStringLiteral("sabyOS Support"));
        gTheme = Theme::load();
        return runGui(shot);
    }
    QTextStream out(stdout);
    out << collectData().text << "\n";
    return 0;
}

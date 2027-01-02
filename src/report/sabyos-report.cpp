// sabyOS Report - C++ / Qt5 Widgets (no Python, Hotfix 66)
//
// Save a support report without using a terminal. This is a port of the
// former Python helper. It reads system state, helper status output and
// logs, and prints or saves a plain text report.
//
// Usage:
//   sabyos-report                 open the report window
//   sabyos-report --text          print the report
//   sabyos-report --save [FILE]   save to ~/sabyos-report.txt (or FILE)
//   sabyos-report --screenshot FILE
//   sabyos-report --help
//
// Build: see build.sh in this folder.
#include <QtWidgets>
#include <QtGui>
#include <QtCore>

#include <glob.h>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cstring>

static const QString TITLE = QStringLiteral("sabyOS Report");

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------

struct RunResult {
    int rc = 127;
    QString out;
};

static QString appRoot() {
    return QString::fromLocal8Bit(qgetenv("SABYOS_ROOT")).trimmed();
}

// Prefix system paths for tests (SABYOS_ROOT). Home paths are not changed.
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
    struct passwd *pw = getpwuid(getuid());
    if (pw && pw->pw_dir) return QString::fromLocal8Bit(pw->pw_dir);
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

static QString tailText(const QString &text, int lines = 15) {
    if (text.isEmpty()) return QString();
    QStringList l = splitLines(text);
    if (l.size() > lines) l = l.mid(l.size() - lines);
    return l.join(QLatin1Char('\n'));
}

static QString cut(const QString &s, int n) {
    return s.size() > n ? s.left(n) : s;
}

static QString oneLine(const QString &s) {
    QString t = s;
    t.replace(QLatin1Char('\n'), QStringLiteral(" | "));
    return t;
}

static QString joinList(const QStringList &items, const QString &sep) {
    return items.join(sep);
}

static QString readText(const QString &path, int limit = 200000) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return QString();
    const QByteArray data = f.read(limit);
    return QString::fromUtf8(data).trimmed();
}

static QByteArray readBytes(const QString &path, int limit = 4096) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return QByteArray();
    return f.read(limit);
}

static bool isExecutableFile(const QString &path) {
    const QByteArray p = path.toLocal8Bit();
    if (p.isEmpty()) return false;
    QFileInfo fi(path);
    return fi.exists() && fi.isFile() && ::access(p.constData(), X_OK) == 0;
}

static bool fileExists(const QString &path) {
    return QFileInfo(path).isFile();
}

static bool dirExists(const QString &path) {
    return QFileInfo(path).isDir();
}

static bool pathExists(const QString &path) {
    return QFileInfo::exists(path);
}

static bool lexists(const QString &path) {
    struct stat st;
    return ::lstat(QFile::encodeName(path).constData(), &st) == 0;
}

static QString readLinkTarget(const QString &path) {
    const QByteArray p = path.toLocal8Bit();
    char buf[4096];
    const ssize_t n = ::readlink(p.constData(), buf, sizeof(buf) - 1);
    if (n < 0) return QString();
    buf[n] = '\0';
    return QString::fromLocal8Bit(buf);
}

static QString realPath(const QString &path) {
    const QString c = QFileInfo(path).canonicalFilePath();
    return c.isEmpty() ? QFileInfo(path).absoluteFilePath() : c;
}

static qint64 mtimeSecs(const QString &path) {
    struct stat st;
    if (::stat(QFile::encodeName(path).constData(), &st) != 0) return 0;
    return qint64(st.st_mtime);
}

static qint64 fileSize(const QString &path) {
    QFileInfo fi(path);
    return fi.exists() ? fi.size() : 0;
}

static QString octMode(mode_t mode) {
    return QStringLiteral("0o") +
           QString::number(int(mode & 07777), 8).rightJustified(3, QLatin1Char('0'));
}

static QStringList globPaths(const QString &pattern) {
    QStringList out;
    glob_t g;
    std::memset(&g, 0, sizeof(g));
    const QByteArray pat = QFile::encodeName(pattern);
    if (::glob(pat.constData(), 0, nullptr, &g) == 0) {
        for (size_t i = 0; i < g.gl_pathc; ++i)
            out.append(QString::fromLocal8Bit(g.gl_pathv[i]));
        ::globfree(&g);
    }
    return out;
}

static QString runOut(const QStringList &cmd, int timeoutMs = 15000);

static RunResult runFull(const QStringList &cmd, int timeoutMs = 15000,
                         const QProcessEnvironment *env = nullptr) {
    RunResult res;
    if (cmd.isEmpty()) {
        res.rc = 127;
        res.out = QStringLiteral("(could not run: empty command)");
        return res;
    }
    QProcess p;
    if (env) p.setProcessEnvironment(*env);
    p.setProgram(cmd.first());
    p.setArguments(cmd.mid(1));
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.setStandardInputFile(QProcess::nullDevice());
    p.start();
    const QByteArray prog = cmd.first().toLocal8Bit();
    const QByteArray b = QFile::encodeName(cmd.first());
    if (!p.waitForStarted(3000)) {
        res.rc = 127;
        res.out = QStringLiteral("(could not run %1: %2)")
                      .arg(cmd.join(QLatin1Char(' ')), p.errorString());
        return res;
    }
    if (!p.waitForFinished(timeoutMs)) {
        p.kill();
        p.waitForFinished(1000);
        res.rc = 127;
        res.out = QStringLiteral("(could not run %1: time limit)")
                      .arg(cmd.join(QLatin1Char(' ')));
        return res;
    }
    const QByteArray data = p.readAll();
    res.out = QString::fromUtf8(data).trimmed();
    if (p.exitStatus() == QProcess::NormalExit) res.rc = p.exitCode();
    else res.rc = 127;
    return res;
}

static QString runOut(const QStringList &cmd, int timeoutMs) {
    return runFull(cmd, timeoutMs).out;
}

static QString whichCmd(const QString &name) {
    for (const char *dir : {"/usr/local/bin", "/usr/bin", "/bin", "/usr/sbin", "/sbin"}) {
        const QString p = sysPath(QString::fromLatin1(dir)) + QLatin1Char('/') + name;
        if (isExecutableFile(p)) return p;
    }
    return QStandardPaths::findExecutable(name);
}

static QString programPath(const QString &name) {
    const QString p = whichCmd(name);
    if (!p.isEmpty()) return p;
    for (const char *folder : {"/usr/lib/*/libexec/", "/usr/libexec/", "/usr/lib/"}) {
        const QStringList cands = globPaths(sysPath(QString::fromLatin1(folder)) + name);
        for (const QString &cand : cands)
            if (isExecutableFile(cand)) return cand;
    }
    return QString();
}

static void addSection(QStringList &out, const QString &title, const QString &body) {
    out << QString();
    out << QStringLiteral("== %1 ==").arg(title);
    const QString b = body.trimmed();
    out << (b.isEmpty() ? QStringLiteral("(no data)") : b);
}

static bool regexSearch(const QString &pattern, const QString &text,
                        bool caseInsensitive = false) {
    QRegularExpression rx(pattern, caseInsensitive
                                       ? QRegularExpression::CaseInsensitiveOption
                                       : QRegularExpression::NoPatternOption);
    return rx.match(text).hasMatch();
}


static QString pyVal(const QJsonValue &v) {
    if (v.isBool()) return v.toBool() ? QStringLiteral("True") : QStringLiteral("False");
    if (v.isString()) return v.toString();
    if (v.isDouble()) {
        const double d = v.toDouble();
        if (d == double(qint64(d))) return QString::number(qint64(d));
        return QString::number(d, 'g', 15);
    }
    if (v.isNull() || v.isUndefined()) return QStringLiteral("None");
    if (v.isArray()) {
        QStringList items;
        for (const QJsonValue &x : v.toArray()) {
            if (x.isString()) items << QStringLiteral("'%1'").arg(x.toString());
            else items << pyVal(x);
        }
        return QStringLiteral("[%1]").arg(items.join(QStringLiteral(", ")));
    }
    if (v.isObject()) {
        QStringList items;
        const QJsonObject o = v.toObject();
        for (auto it = o.constBegin(); it != o.constEnd(); ++it)
            items << QStringLiteral("'%1': %2").arg(it.key(), pyVal(it.value()));
        return QStringLiteral("{%1}").arg(items.join(QStringLiteral(", ")));
    }
    return QString();
}

static QString pyGetOr(const QJsonObject &o, const QString &key, const QJsonValue &def = QJsonValue()) {
    const QJsonValue v = o.value(key);
    if (v.isUndefined()) return pyVal(def);
    return pyVal(v);
}

static QString pyOrNone(const QJsonValue &v) {
    if (v.isUndefined() || v.isNull()) return QStringLiteral("None");
    if (v.isArray() && v.toArray().isEmpty()) return QStringLiteral("none");
    if (v.isString() && v.toString().isEmpty()) return QStringLiteral("none");
    return pyVal(v);
}

static QJsonObject parseJsonObj(const QString &text, bool *ok = nullptr) {
    if (ok) *ok = false;
    if (text.trimmed().isEmpty()) return QJsonObject();
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(text.toUtf8(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return QJsonObject();
    if (ok) *ok = true;
    return doc.object();
}

static QStringList sortedDirEntries(const QString &dir, const QString &suffix = QString()) {
    QDir d(dir);
    if (!d.exists()) return QStringList();
    QStringList names = d.entryList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    if (!suffix.isEmpty()) {
        QStringList keep;
        for (const QString &n : names)
            if (n.endsWith(suffix)) keep << n;
        names = keep;
    }
    std::sort(names.begin(), names.end());
    return names;
}

// ---------------------------------------------------------------------------
// Theme (same palette as sabyos-settings / winver)
// ---------------------------------------------------------------------------

struct Theme {
    QString id, name, iconTheme;
    QHash<QString, QString> c;

    static QString root() { return appRoot(); }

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
// Report sections
// ---------------------------------------------------------------------------

static QString terminalSection() {
    QStringList lines;
    const QString expert = whichCmd(QStringLiteral("sabyos-expert-linux"));
    if (!expert.isEmpty()) {
        const QStringList sl = splitLines(runOut({expert, QStringLiteral("status")}, 8000));
        lines << QStringLiteral("  Expert Linux: %1")
                     .arg(joinList(sl.mid(0, 2), QStringLiteral(" / ")));
    } else {
        lines << QStringLiteral("  Expert Linux: helper missing (update is old)");
    }
    for (const char *name : {"lxterminal", "konsole", "xterm", "qterminal", "xfce4-terminal"}) {
        const QString p = whichCmd(QString::fromLatin1(name));
        const QString label = QString::fromLatin1(name) + QLatin1Char(':');
        lines << QStringLiteral("  %1 %2")
                     .arg(label.leftJustified(16), p.isEmpty() ? QStringLiteral("not installed") : p);
    }
    const QString link = sysPath(QStringLiteral("/usr/bin/x-terminal-emulator"));
    if (lexists(link)) {
        const QString target = realPath(link);
        const bool ok = fileExists(target) && isExecutableFile(target);
        lines << QStringLiteral("  x-terminal-emulator -> %1 (%2)")
                     .arg(target, ok ? QStringLiteral("working") : QStringLiteral("BROKEN"));
    } else {
        lines << QStringLiteral("  x-terminal-emulator: missing");
    }
    const QString wrapper = sysPath(QStringLiteral("/usr/local/bin/sabyos-terminal"));
    lines << QStringLiteral("  sabyos-terminal wrapper: %1")
                 .arg(isExecutableFile(wrapper) ? QStringLiteral("yes") : QStringLiteral("no"));
    const QString log = sysPath(QStringLiteral("/var/lib/sabyos/terminal-fix.log"));
    const QString text = readText(log);
    if (!text.isEmpty()) {
        lines << QStringLiteral("  /var/lib/sabyos/terminal-fix.log:");
        const QStringList sl = splitLines(text);
        for (const QString &ln : sl.mid(std::max(0, int(sl.size()) - 8)))
            lines << QStringLiteral("    ") + ln;
    }
    const QString ulog = QStringLiteral("/tmp/sabyos-terminal-%1.log").arg(getuid());
    const QString utext = readText(ulog);
    if (!utext.isEmpty()) {
        lines << QStringLiteral("  %1:").arg(ulog);
        const QStringList sl = splitLines(utext);
        for (const QString &ln : sl.mid(std::max(0, int(sl.size()) - 8)))
            lines << QStringLiteral("    ") + ln;
    }
    return lines.join(QLatin1Char('\n'));
}

static QString plasmaLoginSection() {
    QStringList lines;
    const QString dm = sysPath(QStringLiteral("/etc/systemd/system/display-manager.service"));
    if (QFileInfo(dm).isSymLink()) {
        lines << QStringLiteral("  display-manager.service -> %1").arg(readLinkTarget(dm));
    } else if (pathExists(dm)) {
        lines << QStringLiteral("  display-manager.service: present");
    } else {
        lines << QStringLiteral("  display-manager.service: missing");
    }
    const QString sddm = whichCmd(QStringLiteral("sddm"));
    lines << QStringLiteral("  sddm: %1")
                 .arg(sddm.isEmpty() ? QStringLiteral("not installed") : sddm);
    if (!sddm.isEmpty() && !whichCmd(QStringLiteral("systemctl")).isEmpty()) {
        const QString a = runOut({QStringLiteral("systemctl"), QStringLiteral("is-active"),
                                  QStringLiteral("sddm.service")}, 8000);
        lines << QStringLiteral("  sddm.service: %1")
                     .arg(a.isEmpty() ? QStringLiteral("unknown") : a);
    }
    for (const char *folder : {"/usr/share/xsessions", "/usr/share/wayland-sessions"}) {
        const QStringList names = sortedDirEntries(sysPath(QString::fromLatin1(folder)),
                                                    QStringLiteral(".desktop"));
        lines << QStringLiteral("  %1: %2")
                     .arg(QString::fromLatin1(folder),
                          names.isEmpty() ? QStringLiteral("none")
                                          : names.join(QStringLiteral(", ")));
    }
    const QStringList programs = {"startplasma-x11", "ksmserver", "kwin_x11", "plasmashell",
                                  "kded5", "kglobalaccel5", "kactivitymanagerd", "ksplashqml"};
    QStringList found, missing;
    for (const QString &name : programs) {
        if (!programPath(name).isEmpty()) found << name;
        else missing << name;
    }
    lines << QStringLiteral("  Plasma session programs: %1")
                 .arg(found.isEmpty() ? QStringLiteral("none") : found.join(QStringLiteral(", ")));
    if (!missing.isEmpty())
        lines << QStringLiteral("  Plasma session programs missing: %1")
                     .arg(missing.join(QStringLiteral(", ")));

    QStringList autologin, autologinFiles, confFiles = {QStringLiteral("/etc/sddm.conf")};
    const QStringList sddmD = sortedDirEntries(sysPath(QStringLiteral("/etc/sddm.conf.d")),
                                               QStringLiteral(".conf"));
    for (const QString &n : sddmD)
        confFiles << sysPath(QStringLiteral("/etc/sddm.conf.d/") + n);
    QString autologinUser, themeValue;
    QStringList themeFiles;
    for (const QString &path : confFiles) {
        QString sectionName;
        bool foundHere = false, foundTheme = false;
        for (const QString &line : splitLines(readText(path))) {
            const QString s = line.trimmed();
            if (s.startsWith('[') && s.endsWith(']')) {
                sectionName = s;
            } else if (sectionName == "[Autologin]" && s.contains('=')) {
                autologin << s;
                foundHere = true;
                if (s.startsWith("User=")) autologinUser = s.section('=', 1).trimmed();
            } else if (sectionName == "[Theme]" && s.startsWith("Current=")) {
                themeValue = s.section('=', 1).trimmed();
                foundTheme = true;
            }
        }
        if (foundHere) autologinFiles << path;
        if (foundTheme) themeFiles << path;
    }
    QString autoText = autologin.isEmpty() ? QStringLiteral("none")
                                           : autologin.join(QStringLiteral("; "));
    if (!autologin.isEmpty()) {
        if (!autologinUser.isEmpty())
            autoText += QStringLiteral(" (autologin is on for user %1)").arg(autologinUser);
        else
            autoText += QStringLiteral(" (autologin is off: no User=)");
        if (!autologinFiles.isEmpty())
            autoText += QStringLiteral(" [%1]").arg(autologinFiles.join(QStringLiteral(", ")));
    }
    lines << QStringLiteral("  SDDM autologin settings: %1").arg(autoText);
    const QString themeName = themeValue.isEmpty() ? QStringLiteral("sabyos") : themeValue;
    const QString themeQml = sysPath(QStringLiteral("/usr/share/sddm/themes/%1/Main.qml").arg(themeName));
    QString themeLine;
    if (!themeValue.isEmpty())
        themeLine = QStringLiteral("  SDDM theme: Current=%1 [%2]")
                        .arg(themeValue, themeFiles.join(QStringLiteral(", ")));
    else
        themeLine = QStringLiteral("  SDDM theme: not set (default %1)").arg(themeName);
    if (fileExists(themeQml)) {
        themeLine += QStringLiteral(" | %1 present").arg(QStringLiteral("/usr/share/sddm/themes/%1/Main.qml").arg(themeName));
        if (readText(themeQml).contains(QStringLiteral("preferredSessionIndex")))
            themeLine += QStringLiteral(" | KDE Plasma default: yes (Hotfix 47)");
        else
            themeLine += QStringLiteral(" | KDE Plasma default: no");
    } else {
        themeLine += QStringLiteral(" | %1 missing").arg(QStringLiteral("/usr/share/sddm/themes/%1/Main.qml").arg(themeName));
    }
    lines << themeLine;
    QString state = readText(sysPath(QStringLiteral("/var/lib/sddm/state.conf")));
    if (!state.isEmpty())
        lines << QStringLiteral("  SDDM last state: %1")
                     .arg(cut(oneLine(state), 240));
    QStringList markers;
    for (const char *name : {"plasma-default-session-v1", "plasma-default-session-v2",
                             "plasma-default-session-v3"}) {
        const QString n = QString::fromLatin1(name);
        if (fileExists(sysPath(QStringLiteral("/var/lib/sabyos/") + n)))
            markers << n.section('-', -1);
    }
    lines << QStringLiteral("  Plasma default session markers: %1")
                 .arg(markers.isEmpty() ? QStringLiteral("none") : markers.join(QStringLiteral(", ")));
    const QString xsfile = sysPath(QStringLiteral("/usr/share/xsessions/plasma.desktop"));
    QStringList exelines;
    for (const QString &ln : splitLines(readText(xsfile))) {
        const QString s = ln.trimmed();
        if (s.startsWith("Exec=") || s.startsWith("TryExec=")) exelines << s;
    }
    lines << QStringLiteral("  plasma.desktop: %1")
                 .arg(exelines.isEmpty() ? QStringLiteral("missing")
                                         : exelines.join(QStringLiteral(" | ")));
    const QString wrapper = sysPath(QStringLiteral("/usr/local/bin/sabyos-plasma-session"));
    lines << QStringLiteral("  sabyos-plasma-session wrapper: %1")
                 .arg(isExecutableFile(wrapper) ? QStringLiteral("yes") : QStringLiteral("no"));

    const QString pkgs = runOut({QStringLiteral("dpkg-query"), QStringLiteral("-W"),
                                 QStringLiteral("-f=${Package} ${Version} ${Status}\n"),
                                 QStringLiteral("libpam-systemd"), QStringLiteral("dbus-user-session"),
                                 QStringLiteral("dbus-x11"), QStringLiteral("xdg-user-dirs"),
                                 QStringLiteral("locales")}, 10000);
    if (!pkgs.isEmpty() && !pkgs.startsWith(QStringLiteral("(could not"))) {
        lines << QStringLiteral("  login packages:");
        for (const QString &ln : splitLines(pkgs)) lines << QStringLiteral("    ") + ln;
    }
    const QString plog = readText(sysPath(QStringLiteral("/var/lib/sabyos/plasma-session.log")));
    if (!plog.isEmpty()) {
        lines << QStringLiteral("  /var/lib/sabyos/plasma-session.log (last lines):");
        for (const QString &ln : splitLines(tailText(plog, 8)))
            lines << QStringLiteral("    ") + cut(ln, 220);
    }
    const QString home = homeDir();
    for (const char *name : {"kwinrc", "kwin_x11rc"}) {
        const QString path = home + QStringLiteral("/.config/") + QString::fromLatin1(name);
        const QString text = readText(path);
        if (text.isEmpty()) continue;
        QStringList values;
        QString sectionName;
        for (const QString &line : splitLines(text)) {
            const QString s = line.trimmed();
            if (s.startsWith('[') && s.endsWith(']')) {
                sectionName = s;
            } else if (sectionName == "[Compositing]" && s.contains('=')) {
                const QString key = s.section('=', 0, 0).trimmed();
                const QString value = s.section('=', 1).trimmed();
                if (QStringList{"Enabled", "OpenGLIsUnsafe", "Backend", "GLCore",
                                "AllowTearing", "AnimationSpeed",
                                "UnredirectFullscreen"}.contains(key))
                    values << QStringLiteral("%1=%2").arg(key, value);
            }
        }
        if (!values.isEmpty())
            lines << QStringLiteral("  %1 [Compositing]: %2")
                         .arg(QString::fromLatin1(name), values.join(QStringLiteral(", ")));
    }
    const QString sk = readText(home + QStringLiteral("/.config/startkderc"));
    if (!sk.isEmpty()) {
        QStringList vals;
        for (const QString &ln : splitLines(sk))
            if (ln.trimmed().toLower().startsWith(QStringLiteral("systemdboot")))
                vals << ln.trimmed();
        lines << QStringLiteral("  startkderc: %1")
                     .arg(vals.isEmpty() ? QStringLiteral("(no systemdBoot key)")
                                         : vals.join(QStringLiteral(" | ")));
    }
    if (!whichCmd(QStringLiteral("pgrep")).isEmpty()) {
        const QStringList kpids = runOut({QStringLiteral("pgrep"), QStringLiteral("-u"),
                                          QString::number(getuid()), QStringLiteral("-x"),
                                          QStringLiteral("kwin_x11")}, 6000)
                                      .split(QRegularExpression(QStringLiteral("\\s+")),
                                             Qt::SkipEmptyParts);
        for (int i = 0; i < kpids.size() && i < 2; ++i) {
            const QStringList envItems = readText(QStringLiteral("/proc/%1/environ").arg(kpids.at(i)),
                                                  200000).split(QLatin1Char('\0'));
            QString disp;
            for (const QString &item : envItems) {
                if (item.startsWith(QStringLiteral("DISPLAY="))) {
                    disp = item.section('=', 1);
                    break;
                }
            }
            QStringList flags;
            for (const QString &item : envItems)
                if (item.startsWith(QStringLiteral("LIBGL_ALWAYS_SOFTWARE=")) ||
                    item.startsWith(QStringLiteral("KWIN_COMPOSE=")) ||
                    item.startsWith(QStringLiteral("MESA_LOADER_DRIVER_OVERRIDE=")))
                    flags << item;
            lines << QStringLiteral("  kwin_x11 (PID %1) display=%2 environment flags: %3")
                         .arg(kpids.at(i), disp.isEmpty() ? QStringLiteral("?") : disp,
                              flags.isEmpty() ? QStringLiteral("none (hardware compositing)")
                                              : flags.join(QStringLiteral(", ")));
        }
        if (kpids.size() > 2)
            lines << QStringLiteral("  kwin_x11 processes in total: %1").arg(kpids.size());
    }
    const QString stateDir = home + QStringLiteral("/.local/state/sabyos");
    for (const auto &pair : QList<QPair<QString, QString>>{
             {"retry-settings-cleanup-v1", "old retry settings cleanup"},
             {"xrender-settings-cleanup-v1", "old XRender settings cleanup"},
             {"glcore-settings-cleanup-v2", "OpenGL compatibility cleanup"}}) {
        const QString p = stateDir + QLatin1Char('/') + pair.first;
        if (fileExists(p)) {
            const QString t = readText(p);
            lines << QStringLiteral("  %1: %2").arg(pair.second, cut(t, 120).isEmpty() ? QStringLiteral("done") : cut(t, 120));
        }
    }
    const QString lowram = readText(home + QStringLiteral("/.config/sabyos-lowram.stamp"));
    if (!lowram.isEmpty())
        lines << QStringLiteral("  low-RAM settings stamp: %1").arg(cut(lowram, 60));
    const QString runlog = readText(stateDir + QStringLiteral("/plasma-session-run.log"));
    if (!runlog.isEmpty()) {
        lines << QStringLiteral("  plasma-session-run.log (last lines):");
        for (const QString &ln : splitLines(tailText(runlog, 120)))
            lines << QStringLiteral("    ") + cut(ln, 220);
    }
    const QString xerrors = readText(home + QStringLiteral("/.xsession-errors"));
    if (!xerrors.isEmpty()) {
        QStringList xhits;
        for (const QString &ln : splitLines(xerrors))
            if (regexSearch(QStringLiteral("plasma|kwin|ksmserver|startkde|startplasma|ksplash|kdeinit|Could not start|locale not supported"), ln, true))
                xhits << ln;
        if (!xhits.isEmpty()) {
            lines << QStringLiteral("  ~/.xsession-errors (Plasma and locale lines, last lines):");
            for (const QString &ln : xhits.mid(std::max(0, int(xhits.size()) - 12)))
                lines << QStringLiteral("    ") + cut(ln, 220);
        }
        lines << QStringLiteral("  ~/.xsession-errors (last lines):");
        for (const QString &ln : splitLines(tailText(xerrors, 8)))
            lines << QStringLiteral("    ") + cut(ln, 220);
    }
    for (const char *rel : {".local/share/sddm/xorg-session.log", ".local/share/sddm/wayland-session.log"}) {
        const QString text = readText(home + QLatin1Char('/') + QString::fromLatin1(rel));
        if (!text.isEmpty()) {
            lines << QStringLiteral("  ~/%1 (last lines):").arg(QString::fromLatin1(rel));
            for (const QString &ln : splitLines(tailText(text, 10)))
                lines << QStringLiteral("    ") + cut(ln, 220);
        }
    }
    if (!whichCmd(QStringLiteral("systemctl")).isEmpty()) {
        const QString r = runOut({QStringLiteral("systemctl"), QStringLiteral("--user"),
                                  QStringLiteral("is-system-running")}, 8000);
        lines << QStringLiteral("  user systemd: %1")
                     .arg(r.isEmpty() ? QStringLiteral("unknown") : r);
    }
    const QString journal = whichCmd(QStringLiteral("journalctl"));
    if (!journal.isEmpty()) {
        RunResult jr = runFull({journal, QStringLiteral("--user"), QStringLiteral("-b"),
                                QStringLiteral("--no-pager"), QStringLiteral("-n"), QStringLiteral("3000")}, 15000);
        if (jr.rc == 0) {
            QStringList hits;
            for (const QString &ln : splitLines(jr.out))
                if (regexSearch(QStringLiteral("plasma|kwin|ksmserver|ksplash|kded|kactivitymanagerd|startkde|startplasma|kglobalaccel|drkonqi|segfault"), ln, true))
                    hits << ln;
            lines << QStringLiteral("  user journal (Plasma/KWin, last lines):");
            if (!hits.isEmpty())
                for (const QString &ln : hits.mid(std::max(0, int(hits.size()) - 15)))
                    lines << QStringLiteral("    ") + cut(ln, 220);
            else
                lines << QStringLiteral("    (no Plasma or KWin messages since boot)");
        } else {
            lines << QStringLiteral("  user journal: not available");
        }
        jr = runFull({journal, QStringLiteral("-b"), QStringLiteral("--no-pager"),
                      QStringLiteral("-u"), QStringLiteral("sddm.service"),
                      QStringLiteral("-n"), QStringLiteral("150")}, 12000);
        if (jr.rc == 0 && !jr.out.isEmpty()) {
            QStringList hits;
            for (const QString &ln : splitLines(jr.out))
                if (regexSearch(QStringLiteral("Starting:|Starting up|Session|sddm-helper|Failed|error|exited|Authentication"), ln, true))
                    hits << ln;
            lines << QStringLiteral("  sddm journal (last session lines):");
            const QStringList outLines = splitLines(jr.out);
            if (!hits.isEmpty()) {
                for (const QString &ln : hits.mid(std::max(0, int(hits.size()) - 14)))
                    lines << QStringLiteral("    ") + cut(ln, 220);
            } else {
                for (const QString &ln : outLines.mid(std::max(0, int(outLines.size()) - 8)))
                    lines << QStringLiteral("    ") + cut(ln, 220);
            }
        } else {
            lines << QStringLiteral("  sddm journal: not readable by this user");
        }
    }
    QStringList helpers;
    for (const char *rel : {"usr/bin/sudo", "usr/bin/pkexec", "usr/lib/polkit-1/polkit-agent-helper-1",
                            "usr/lib/dbus-1.0/dbus-daemon-launch-helper", "usr/sbin/unix_chkpwd"}) {
        const QString r = QString::fromLatin1(rel);
        struct stat st;
        if (::stat(QFile::encodeName(sysPath(QLatin1Char('/') + r)).constData(), &st) != 0) {
            helpers << QStringLiteral("%1 missing").arg(r);
            continue;
        }
        QString bits;
        if (st.st_mode & S_ISUID) bits += QStringLiteral(" setuid");
        if (st.st_mode & S_ISGID) bits += QStringLiteral(" setgid");
        helpers << QStringLiteral("%1 mode=%2 uid=%3%4")
                       .arg(r, octMode(st.st_mode)).arg(st.st_uid)
                       .arg(bits.isEmpty() ? QStringLiteral(" NO-SETUID") : bits);
    }
    lines << QStringLiteral("  admin helper permissions: %1").arg(helpers.join(QStringLiteral(" | ")));
    {
        const QString pamPath = QStringLiteral("/etc/pam.d/kde");
        const QString pamText = readText(sysPath(pamPath));
        if (pamText.isEmpty()) {
            lines << QStringLiteral("  KDE lock screen PAM: %1 missing or empty").arg(pamPath);
        } else {
            lines << QStringLiteral("  KDE lock screen PAM: %1 present").arg(pamPath);
            int shown = 0;
            for (const QString &ln : splitLines(pamText)) {
                const QString s = ln.trimmed();
                if (s.isEmpty() || s.startsWith(QLatin1Char('#'))) continue;
                if (shown >= 12) break;
                lines << QStringLiteral("    ") + cut(s, 180);
                ++shown;
            }
        }
        struct stat shst;
        if (::stat(QFile::encodeName(sysPath(QStringLiteral("/etc/shadow"))).constData(), &shst) == 0)
            lines << QStringLiteral("  /etc/shadow: mode=%1 uid=%2 gid=%3")
                         .arg(octMode(shst.st_mode)).arg(shst.st_uid).arg(shst.st_gid);
        else
            lines << QStringLiteral("  /etc/shadow: missing or not readable");
        const QString lockLog = readText(sysPath(QStringLiteral("/var/lib/sabyos/lockscreen-pam.log")));
        if (!lockLog.isEmpty()) {
            lines << QStringLiteral("  lockscreen-pam.log (last lines):");
            for (const QString &ln : splitLines(tailText(lockLog, 6)))
                lines << QStringLiteral("    ") + cut(ln, 200);
        }
        if (!journal.isEmpty()) {
            RunResult kl = runFull({journal, QStringLiteral("-b"), QStringLiteral("--no-pager"),
                                    QStringLiteral("-t"), QStringLiteral("kscreenlocker_greet"),
                                    QStringLiteral("-t"), QStringLiteral("unix_chkpwd"),
                                    QStringLiteral("-n"), QStringLiteral("25")}, 10000);
            if (kl.rc == 0 && !kl.out.trimmed().isEmpty()) {
                lines << QStringLiteral("  lock screen journal (kscreenlocker_greet, unix_chkpwd):");
                for (const QString &ln : splitLines(tailText(kl.out, 15)))
                    lines << QStringLiteral("    ") + cut(ln, 220);
            } else {
                lines << QStringLiteral("  lock screen journal: no messages or not readable");
            }
        }
    }
    QString sudoMode = readText(sysPath(QStringLiteral("/etc/sabyos/sudo-password")));
    if (sudoMode.isEmpty()) sudoMode = QStringLiteral("(missing)");
    QString sudoUser = readText(sysPath(QStringLiteral("/etc/sabyos/sudo-password-user")));
    if (sudoUser.isEmpty()) sudoUser = QStringLiteral("(none)");
    lines << QStringLiteral("  sudo password mode: %1 | saved desktop user: %2").arg(sudoMode, sudoUser);
    for (const char *p : {"/etc/sudoers.d/90-sabyos-nopasswd",
                          "/etc/polkit-1/rules.d/49-sabyos-nopasswd.rules",
                          "/etc/sudoers.d/90-sabyos-live",
                          "/etc/polkit-1/rules.d/49-sabyos-live.rules"}) {
        const QString path = QString::fromLatin1(p);
        const QString text = readText(sysPath(path));
        if (text.isEmpty()) {
            lines << QStringLiteral("  %1: missing").arg(path);
            continue;
        }
        lines << QStringLiteral("  %1: present").arg(path);
        QStringList rules;
        for (const QString &ln : splitLines(text)) {
            const QString s = ln.trimmed();
            if (!s.isEmpty() && !s.startsWith('#') && !s.startsWith("/*") &&
                !s.startsWith('*') && !s.startsWith("//"))
                rules << s;
        }
        for (const QString &ln : rules.mid(0, 10))
            lines << QStringLiteral("    ") + cut(ln, 180);
    }
    if (!whichCmd(QStringLiteral("id")).isEmpty())
        lines << QStringLiteral("  id: %1").arg(runOut({QStringLiteral("id")}, 6000));
    if (!whichCmd(QStringLiteral("groups")).isEmpty())
        lines << QStringLiteral("  groups: %1").arg(runOut({QStringLiteral("groups")}, 6000));
    const QString alog = readText(sysPath(QStringLiteral("/var/lib/sabyos/admin-helpers.log")));
    if (!alog.isEmpty()) {
        lines << QStringLiteral("  admin-helpers.log (last lines):");
        for (const QString &ln : splitLines(tailText(alog, 3)))
            lines << QStringLiteral("    ") + cut(ln, 200);
    }
    for (const QString &path : {QStringLiteral("/etc/xdg/ksplashrc"),
                                home + QStringLiteral("/.config/ksplashrc")}) {
        QStringList eng;
        for (const QString &ln : splitLines(readText(sysPath(path))))
            if (ln.trimmed().toLower().startsWith(QStringLiteral("engine")))
                eng << ln.trimmed();
        if (!eng.isEmpty()) {
            bool qml = false;
            for (const QString &e : eng) if (e.contains(QStringLiteral("KSplashQML"))) qml = true;
            QString note = qml ? QString() : QStringLiteral(" (WRONG: Plasma needs KSplashQML)");
            lines << QStringLiteral("  %1: %2%3").arg(path, eng.join(QStringLiteral(" | ")), note);
        } else {
            lines << QStringLiteral("  %1: missing").arg(path);
        }
    }
    return lines.join(QLatin1Char('\n'));
}

static QString firefoxSection() {
    QStringList lines;
    const QString home = homeDir();
    QString ff = whichCmd(QStringLiteral("firefox"));
    if (ff.isEmpty()) ff = whichCmd(QStringLiteral("firefox-developer-edition"));
    lines << QStringLiteral("  firefox: %1")
                 .arg(ff.isEmpty() ? QStringLiteral("not found") : ff);
    if (!ff.isEmpty()) {
        const QString v = runOut({ff, QStringLiteral("--version")}, 12000);
        const QStringList vl = splitLines(v);
        lines << QStringLiteral("  version: %1")
                     .arg(vl.isEmpty() ? QStringLiteral("(no output)") : cut(vl.first(), 120));
    }
    for (const char *folder : {"Desktop", "Documents", "Downloads", "Music", "Pictures", "Videos"}) {
        const QString path = home + QLatin1Char('/') + QString::fromLatin1(folder);
        struct stat st;
        if (dirExists(path) && ::stat(QFile::encodeName(path).constData(), &st) == 0) {
            const bool writable = ::access(QFile::encodeName(path).constData(), W_OK) == 0;
            lines << QStringLiteral("  ~/%1: present, uid=%2, mode=%3, writable=%4")
                         .arg(QString::fromLatin1(folder)).arg(st.st_uid)
                         .arg(octMode(st.st_mode))
                         .arg(writable ? QStringLiteral("yes") : QStringLiteral("no"));
        } else {
            lines << QStringLiteral("  ~/%1: MISSING").arg(QString::fromLatin1(folder));
        }
    }
    const QString ud = readText(home + QStringLiteral("/.config/user-dirs.dirs"));
    lines << QStringLiteral("  ~/.config/user-dirs.dirs: %1")
                 .arg(ud.isEmpty() ? QStringLiteral("MISSING") : QStringLiteral("present"));
    const QString xdg = whichCmd(QStringLiteral("xdg-user-dir"));
    if (!xdg.isEmpty()) {
        const QString d = runOut({xdg, QStringLiteral("DOWNLOAD")}, 8000);
        lines << QStringLiteral("  xdg-user-dir DOWNLOAD: %1")
                     .arg(d.isEmpty() ? QStringLiteral("?") : d);
    }
    const QString cfg = readText(sysPath(QStringLiteral("/opt/firefox-developer-edition/sabyos.cfg")));
    QStringList dl;
    for (const QString &ln : splitLines(cfg))
        if (ln.contains(QStringLiteral("browser.download"))) dl << ln.trimmed();
    lines << QStringLiteral("  sabyos.cfg download prefs: %1")
                 .arg(dl.isEmpty() ? QStringLiteral("missing") : dl.join(QStringLiteral("; ")));
    const QStringList speedKeys = {"fission.autostart", "browser.tabs.remote.autostart",
                                   "dom.ipc.processCount", "dom.ipc.processCount.webIsolated",
                                   "media.ffmpeg.vaapi.enabled", "browser.cache.disk.capacity"};
    QStringList speed;
    for (const QString &ln : splitLines(cfg)) {
        const QString s = ln.trimmed();
        if (!s.startsWith(QStringLiteral("lockPref(")) && !s.startsWith(QStringLiteral("defaultPref(")))
            continue;
        for (const QString &k : speedKeys)
            if (s.contains(QStringLiteral("\"%1\"").arg(k))) { speed << s; break; }
    }
    lines << QStringLiteral("  sabyos.cfg speed prefs: %1")
                 .arg(speed.isEmpty() ? QStringLiteral("missing") : speed.join(QStringLiteral("; ")));
    for (const char *pol : {"/opt/firefox-developer-edition/distribution/policies.json",
                            "/etc/firefox/policies/policies.json"}) {
        QJsonObject prefs;
        const QJsonObject pdata = parseJsonObj(readText(sysPath(QString::fromLatin1(pol)), 500000));
        prefs = pdata.value(QStringLiteral("policies")).toObject()
                    .value(QStringLiteral("Preferences")).toObject();
        QStringList locked;
        for (auto it = prefs.constBegin(); it != prefs.constEnd(); ++it) {
            const QJsonObject po = it.value().toObject();
            if (po.value(QStringLiteral("Status")).toString() == QStringLiteral("locked"))
                locked << QStringLiteral("%1=%2").arg(it.key(), pyVal(po.value(QStringLiteral("Value"))));
        }
        std::sort(locked.begin(), locked.end());
        lines << QStringLiteral("  %1 locked prefs: %2")
                     .arg(QString::fromLatin1(pol),
                          locked.isEmpty() ? QStringLiteral("none") : locked.join(QStringLiteral("; ")));
    }
    const QString profRoot = home + QStringLiteral("/.mozilla/firefox");
    const QStringList entries = sortedDirEntries(profRoot);
    lines << QStringLiteral("  ~/.mozilla/firefox: %1")
                 .arg(entries.isEmpty() ? QStringLiteral("missing")
                                        : entries.join(QStringLiteral(", ")));
    for (const QString &name : entries) {
        const QString prefs = profRoot + QLatin1Char('/') + name + QStringLiteral("/prefs.js");
        if (!fileExists(prefs)) continue;
        struct stat st;
        if (::stat(QFile::encodeName(prefs).constData(), &st) != 0) continue;
        QStringList dlprefs;
        for (const QString &ln : splitLines(readText(prefs, 2000000)))
            if (ln.contains(QStringLiteral("browser.download")) && dlprefs.size() < 8)
                dlprefs << cut(ln.trimmed(), 160);
        lines << QStringLiteral("  %1/prefs.js: uid=%2 mode=%3 | %4")
                     .arg(name).arg(st.st_uid).arg(octMode(st.st_mode))
                     .arg(dlprefs.isEmpty() ? QStringLiteral("(no browser.download prefs)")
                                            : dlprefs.join(QStringLiteral(" ; ")));
    }
    QStringList extFiles;
    for (const QString &p : globPaths(sysPath(QStringLiteral("/usr/share/sabyos/firefox-extension/")) + QStringLiteral("*.xpi")) +
                             globPaths(sysPath(QStringLiteral("/opt/firefox-developer-edition/distribution/extensions/")) + QStringLiteral("*.xpi")))
        extFiles << QStringLiteral("%1=%2").arg(QFileInfo(p).fileName()).arg(fileSize(p));
    extFiles.sort();
    lines << QStringLiteral("  extension files: %1")
                 .arg(extFiles.isEmpty() ? QStringLiteral("none") : extFiles.join(QStringLiteral(" | ")));
    const QString host = sysPath(QStringLiteral("/usr/local/bin/sabyos-video-downloader-host"));
    lines << QStringLiteral("  sabyos-video-downloader-host: %1")
                 .arg(isExecutableFile(host) ? QStringLiteral("yes") : QStringLiteral("missing"));
    const QString vlog = readText(home + QStringLiteral("/.cache/sabyos-video-downloader.log"), 1000000);
    if (!vlog.isEmpty()) {
        lines << QStringLiteral("  video downloader log (last lines):");
        for (const QString &ln : splitLines(tailText(vlog, 10)))
            lines << QStringLiteral("    ") + cut(ln, 200);
    }
    if (!whichCmd(QStringLiteral("yt-dlp")).isEmpty()) {
        const QString v = runOut({QStringLiteral("yt-dlp"), QStringLiteral("--version")}, 30000);
        lines << QStringLiteral("  yt-dlp: %1").arg(v.isEmpty() ? QStringLiteral("?") : v);
    }
    QString data = QString::fromLocal8Bit(qgetenv("SABYOS_YTDLP_DATA"));
    if (data.isEmpty()) {
        QString xdgData = QString::fromLocal8Bit(qgetenv("XDG_DATA_HOME"));
        if (xdgData.isEmpty()) xdgData = home + QStringLiteral("/.local/share");
        data = xdgData + QStringLiteral("/sabyos/yt-dlp");
    }
    QStringList local;
    for (const char *name : {"yt-dlp", "qjs"}) {
        const QString p = data + QLatin1Char('/') + QString::fromLatin1(name);
        if (fileExists(p)) local << QStringLiteral("%1=%2 bytes").arg(QString::fromLatin1(name)).arg(fileSize(p));
    }
    const QJsonObject st = parseJsonObj(readText(data + QStringLiteral("/state.json"), 20000));
    QString checked = QStringLiteral("never");
    if (st.contains(QStringLiteral("checked")) && !st.value(QStringLiteral("checked")).isNull()) {
        const qint64 t = qint64(st.value(QStringLiteral("checked")).toDouble());
        if (t > 0) checked = QDateTime::fromSecsSinceEpoch(t).toString(QStringLiteral("yyyy-MM-dd HH:mm"));
    }
    lines << QStringLiteral("  local yt-dlp update: files=%1 versions=yt-dlp %2, qjs %3 checked=%4")
                 .arg(local.isEmpty() ? QStringLiteral("none") : local.join(QStringLiteral(", ")),
                      st.value(QStringLiteral("ytdlp_version")).toString().isEmpty()
                          ? QStringLiteral("?") : st.value(QStringLiteral("ytdlp_version")).toString(),
                      st.value(QStringLiteral("qjs_version")).toString().isEmpty()
                          ? QStringLiteral("?") : st.value(QStringLiteral("qjs_version")).toString(),
                      checked);
    const QString ejs = sysPath(QStringLiteral("/opt/sabyos/yt-dlp/yt_dlp_ejs/yt/solver/core.min.js"));
    const QString qjs = sysPath(QStringLiteral("/usr/local/lib/sabyos/qjs"));
    lines << QStringLiteral("  yt-dlp-ejs: %1 | QuickJS runtime: %2")
                 .arg(fileExists(ejs) ? QStringLiteral("present") : QStringLiteral("MISSING"),
                      isExecutableFile(qjs) ? QStringLiteral("present") : QStringLiteral("MISSING"));
    return lines.join(QLatin1Char('\n'));
}

static const QStringList AUDIO_ENV_KEYS = {
    QStringLiteral("PULSE_SERVER"), QStringLiteral("PULSE_RUNTIME_PATH"),
    QStringLiteral("PULSE_SINK"), QStringLiteral("PULSE_CONFIG_PATH"),
    QStringLiteral("PULSE_STATE_PATH"), QStringLiteral("PULSE_CLIENTCONFIG"),
    QStringLiteral("PIPEWIRE_REMOTE"), QStringLiteral("CHROME_REMOTE_DESKTOP_AUDIO_PIPE")};

static QProcessEnvironment localPipewireEnv(const QString &runtimeIn) {
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    for (const QString &key : AUDIO_ENV_KEYS) env.remove(key);
    QString runtime = runtimeIn;
    if (runtime.isEmpty())
        runtime = env.value(QStringLiteral("XDG_RUNTIME_DIR"),
                            QStringLiteral("/run/user/%1").arg(getuid()));
    env.insert(QStringLiteral("XDG_RUNTIME_DIR"), runtime);
    env.insert(QStringLiteral("PULSE_SERVER"), QStringLiteral("unix:%1/pulse/native").arg(runtime));
    return env;
}

static QString audioSection() {
    QStringList lines;
    const QString runtime = QString::fromLocal8Bit(qgetenv("XDG_RUNTIME_DIR")).isEmpty()
                                ? QStringLiteral("/run/user/%1").arg(getuid())
                                : QString::fromLocal8Bit(qgetenv("XDG_RUNTIME_DIR"));
    QStringList present;
    for (const QString &key : AUDIO_ENV_KEYS) {
        const QString v = QString::fromLocal8Bit(qgetenv(key.toLocal8Bit().constData()));
        if (!v.isEmpty()) present << cut(QStringLiteral("%1=%2").arg(key, v), 180);
    }
    lines << QStringLiteral("  session audio env: %1")
                 .arg(present.isEmpty() ? QStringLiteral("none") : present.join(QStringLiteral(" | ")));
    QStringList sysEnvLines;
    if (!whichCmd(QStringLiteral("systemctl")).isEmpty()) {
        const RunResult r = runFull({QStringLiteral("systemctl"), QStringLiteral("--user"),
                                     QStringLiteral("show-environment")}, 8000);
        for (const QString &ln : splitLines(r.out))
            if (regexSearch(QStringLiteral("^(PULSE_|PIPEWIRE_|CHROME_REMOTE_DESKTOP_AUDIO_PIPE|LD_LIBRARY_PATH)"), ln))
                sysEnvLines << ln.trimmed();
    }
    {
        QStringList keep = sysEnvLines.mid(0, 12);
        for (QString &s : keep) s = cut(s, 180);
        lines << QStringLiteral("  systemd user audio env: %1")
                     .arg(keep.isEmpty() ? QStringLiteral("none") : keep.join(QStringLiteral(" | ")));
    }
    const QString crdDir = runtime + QStringLiteral("/crd_audio");
    lines << QStringLiteral("  Chrome Remote Desktop audio folder (%1): %2")
                 .arg(crdDir, pathExists(crdDir) ? QStringLiteral("present") : QStringLiteral("missing"));
    bool redirected = false;
    for (const QString &key : AUDIO_ENV_KEYS) {
        if (key == QStringLiteral("PULSE_SERVER")) continue;
        if (!QString::fromLocal8Bit(qgetenv(key.toLocal8Bit().constData())).isEmpty()) {
            redirected = true;
            break;
        }
        for (const QString &v : sysEnvLines)
            if (v.startsWith(key + QLatin1Char('='))) { redirected = true; break; }
        if (redirected) break;
    }
    if (!whichCmd(QStringLiteral("pactl")).isEmpty()) {
        auto keepInfo = [](const QString &out) {
            QStringList keep;
            for (const QString &ln : splitLines(out))
                if (regexSearch(QStringLiteral("Server Name|Server Version|Default Sink|Default Source|Server String|Connection failure|error"), ln, true))
                    keep << ln.trimmed();
            return keep;
        };
        RunResult r = runFull({QStringLiteral("pactl"), QStringLiteral("info")}, 10000);
        QStringList keep = keepInfo(r.out);
        if (keep.size() > 5) keep = keep.mid(0, 5);
        const QStringList ol = splitLines(r.out);
        lines << QStringLiteral("  pactl info: %1")
                     .arg(!keep.isEmpty() ? keep.join(QStringLiteral(" | "))
                                          : (ol.isEmpty() ? QStringLiteral("no output") : cut(ol.first(), 160)));
        r = runFull({QStringLiteral("pactl"), QStringLiteral("list"), QStringLiteral("short"),
                     QStringLiteral("sinks")}, 10000);
        lines << QStringLiteral("  sinks:");
        {
            const QStringList sl = splitLines(r.out);
            if (sl.isEmpty()) lines << QStringLiteral("    (no output)");
            else for (const QString &ln : sl.mid(0, 8)) lines << QStringLiteral("    ") + cut(ln, 200);
        }
        r = runFull({QStringLiteral("pactl"), QStringLiteral("list"), QStringLiteral("short"),
                     QStringLiteral("sources")}, 10000);
        lines << QStringLiteral("  sources:");
        {
            const QStringList sl = splitLines(r.out);
            if (sl.isEmpty()) lines << QStringLiteral("    (no output)");
            else for (const QString &ln : sl.mid(0, 8)) lines << QStringLiteral("    ") + cut(ln, 200);
        }
        r = runFull({QStringLiteral("pactl"), QStringLiteral("list"), QStringLiteral("short"),
                     QStringLiteral("sink-inputs")}, 10000);
        lines << QStringLiteral("  sink inputs: %1").arg(splitLines(r.out).size());
        for (const auto &pair : QList<QPair<QString, QStringList>>{
                 {"default sink mute", {QStringLiteral("get-sink-mute"), QStringLiteral("@DEFAULT_SINK@")}},
                 {"default sink volume", {QStringLiteral("get-sink-volume"), QStringLiteral("@DEFAULT_SINK@")}}}) {
            r = runFull(QStringList{QStringLiteral("pactl")} + pair.second, 8000);
            const QStringList ol2 = splitLines(r.out);
            lines << QStringLiteral("  %1: %2").arg(pair.first,
                                                      ol2.isEmpty() ? QStringLiteral("(no output)") : cut(ol2.first(), 160));
        }
        if (redirected) {
            const QProcessEnvironment lenv = localPipewireEnv(runtime);
            r = runFull({QStringLiteral("pactl"), QStringLiteral("info")}, 10000, &lenv);
            keep = keepInfo(r.out);
            if (keep.size() > 5) keep = keep.mid(0, 5);
            const QStringList ol2 = splitLines(r.out);
            lines << QStringLiteral("  local PipeWire pactl info: %1")
                         .arg(!keep.isEmpty() ? keep.join(QStringLiteral(" | "))
                                              : (ol2.isEmpty() ? QStringLiteral("no output") : cut(ol2.first(), 160)));
            r = runFull({QStringLiteral("pactl"), QStringLiteral("list"), QStringLiteral("short"),
                         QStringLiteral("sinks")}, 10000, &lenv);
            lines << QStringLiteral("  local PipeWire sinks:");
            {
                const QStringList sl = splitLines(r.out);
                if (sl.isEmpty()) lines << QStringLiteral("    (no output)");
                else for (const QString &ln : sl.mid(0, 8)) lines << QStringLiteral("    ") + cut(ln, 200);
            }
            for (const auto &pair : QList<QPair<QString, QStringList>>{
                     {"local default sink mute", {QStringLiteral("get-sink-mute"), QStringLiteral("@DEFAULT_SINK@")}},
                     {"local default sink volume", {QStringLiteral("get-sink-volume"), QStringLiteral("@DEFAULT_SINK@")}}}) {
                r = runFull(QStringList{QStringLiteral("pactl")} + pair.second, 8000, &lenv);
                const QStringList ol3 = splitLines(r.out);
                lines << QStringLiteral("  %1: %2").arg(pair.first,
                                                          ol3.isEmpty() ? QStringLiteral("(no output)") : cut(ol3.first(), 160));
            }
        }
    } else {
        lines << QStringLiteral("  pactl: not installed");
    }
    if (!whichCmd(QStringLiteral("aplay")).isEmpty()) {
        RunResult r = runFull({QStringLiteral("aplay"), QStringLiteral("-l")}, 10000);
        lines << QStringLiteral("  aplay -l:");
        const QStringList sl = splitLines(r.out);
        if (sl.isEmpty()) lines << QStringLiteral("    (no output)");
        else for (const QString &ln : sl.mid(0, 8)) lines << QStringLiteral("    ") + cut(ln, 200);
    } else {
        lines << QStringLiteral("  aplay: not installed");
    }
    if (!whichCmd(QStringLiteral("amixer")).isEmpty()) {
        for (const char *ctl : {"Master", "Speaker", "Headphone"}) {
            RunResult r = runFull({QStringLiteral("amixer"), QStringLiteral("-c"), QStringLiteral("0"),
                                   QStringLiteral("sget"), QString::fromLatin1(ctl)}, 8000);
            if (r.rc == 0 && !r.out.isEmpty()) {
                QStringList keep;
                for (const QString &ln : splitLines(r.out))
                    if (regexSearch(QStringLiteral("Playback|Mono|Front Left|Front Right|dB"), ln))
                        keep << ln.trimmed();
                if (keep.size() > 5) keep = keep.mid(0, 5);
                lines << QStringLiteral("  amixer %1: %2")
                             .arg(QString::fromLatin1(ctl),
                                  keep.isEmpty() ? QStringLiteral("ok") : keep.join(QStringLiteral(" | ")));
                break;
            }
        }
    }
    QStringList cards;
    for (const QString &ln : splitLines(readText(sysPath(QStringLiteral("/proc/asound/cards")))))
        if (!ln.trimmed().isEmpty()) cards << ln.trimmed();
    lines << QStringLiteral("  /proc/asound/cards: %1")
                 .arg(cut(cards.join(QStringLiteral(" | ")), 300).isEmpty()
                          ? QStringLiteral("none") : cut(cards.join(QStringLiteral(" | ")), 300));
    for (const char *mod : {"snd_hda_intel", "snd_hda_codec_conexant", "snd_hda_codec_hdmi", "snd_hda_codec_realtek"}) {
        const QString m = QString::fromLatin1(mod);
        lines << QStringLiteral("  module %1: %2")
                     .arg(m, dirExists(sysPath(QStringLiteral("/sys/module/") + m))
                                  ? QStringLiteral("loaded") : QStringLiteral("not loaded"));
    }
    QString ac = readText(sysPath(QStringLiteral("/etc/modprobe.d/sabyos-audio.conf")));
    lines << QStringLiteral("  sabyos-audio.conf: %1")
                 .arg(cut(oneLine(ac), 200).isEmpty()
                          ? QStringLiteral("missing") : cut(oneLine(ac), 200));
    for (const QString &path : {runtime + QStringLiteral("/pulse/native"),
                                sysPath(QStringLiteral("/etc/xdg/autostart/pulseaudio.desktop"))}) {
        if (pathExists(path)) {
            QString extra;
            if (path.endsWith(QStringLiteral("pulseaudio.desktop"))) {
                const QString pa = readText(path);
                if (pa.contains(QStringLiteral("sabyOS uses PipeWire")) || pa.contains(QStringLiteral("Hidden=true")))
                    extra = QStringLiteral(" (disabled)");
            }
            const QString shown = path.startsWith(runtime) ? path
                                                           : QStringLiteral("/etc/xdg/autostart/pulseaudio.desktop");
            lines << QStringLiteral("  %1: present%2").arg(shown, extra);
        } else {
            const QString shown = path.startsWith(runtime) ? path
                                                           : QStringLiteral("/etc/xdg/autostart/pulseaudio.desktop");
            lines << QStringLiteral("  %1: missing").arg(shown);
        }
    }
    const QString uclient = homeDir() + QStringLiteral("/.config/pulse/client.conf");
    QString uctext = readText(uclient);
    QString autospawn = QStringLiteral("missing");
    if (!uctext.isEmpty()) {
        autospawn = QStringLiteral("set");
        for (const QString &ln : splitLines(uctext))
            if (regexSearch(QStringLiteral("^\\s*autospawn\\s*="), ln)) autospawn = ln.trimmed();
    }
    lines << QStringLiteral("  ~/.config/pulse/client.conf: %1")
                 .arg(uctext.isEmpty() ? QStringLiteral("missing")
                                       : QStringLiteral("%1 (autospawn: %2)")
                                             .arg(cut(oneLine(uctext), 240), autospawn));
    const QString sysdrop = sysPath(QStringLiteral("/etc/pulse/client.conf.d/99-sabyos-no-autospawn.conf"));
    lines << QStringLiteral("  PulseAudio autospawn drop-in: %1")
                 .arg(pathExists(sysdrop) ? QStringLiteral("present") : QStringLiteral("missing"));
    const QString home = homeDir();
    const QString ulog = readText(home + QStringLiteral("/.local/state/sabyos/audio-user.log"));
    if (!ulog.isEmpty()) {
        lines << QStringLiteral("  audio-user.log (last lines):");
        for (const QString &ln : splitLines(tailText(ulog, 12)))
            lines << QStringLiteral("    ") + cut(ln, 220);
    }
    const QString amarker = sysPath(QStringLiteral("/var/lib/sabyos/pipewire-audio-v1"));
    if (fileExists(amarker)) {
        const QString t = readText(amarker);
        lines << QStringLiteral("  PipeWire audio marker: present (%1)")
                     .arg(t.isEmpty() ? QStringLiteral("ok") : cut(t, 80));
    } else {
        lines << QStringLiteral("  PipeWire audio marker: missing");
    }
    const QString alog = readText(sysPath(QStringLiteral("/var/lib/sabyos/audio-fix.log")));
    if (!alog.isEmpty()) {
        lines << QStringLiteral("  /var/lib/sabyos/audio-fix.log (last lines):");
        for (const QString &ln : splitLines(tailText(alog, 15)))
            lines << QStringLiteral("    ") + cut(ln, 220);
    }
    const QString volState = home + QStringLiteral("/.local/state/sabyos/audio-volume.conf");
    QString volText = readText(volState);
    if (!volText.isEmpty()) {
        lines << QStringLiteral("  saved volume state (Hotfix 65): %1")
                     .arg(cut(oneLine(volText), 200));
    } else {
        lines << QStringLiteral("  saved volume state: not created yet");
    }
    if (!whichCmd(QStringLiteral("systemctl")).isEmpty()) {
        QStringList states;
        for (const char *unit : {"pipewire.service", "pipewire.socket", "pipewire-pulse.service",
                                 "pipewire-pulse.socket", "wireplumber.service",
                                 "pulseaudio.service", "pulseaudio.socket"}) {
            const QString u = QString::fromLatin1(unit);
            const QString active = runOut({QStringLiteral("systemctl"), QStringLiteral("--user"),
                                           QStringLiteral("is-active"), u}, 6000);
            const QString enabled = runOut({QStringLiteral("systemctl"), QStringLiteral("--user"),
                                            QStringLiteral("is-enabled"), u}, 6000);
            states << QStringLiteral("%1=%2/%3").arg(u,
                                                     splitLines(active).isEmpty() ? QStringLiteral("?") : splitLines(active).first(),
                                                     splitLines(enabled).isEmpty() ? QStringLiteral("?") : splitLines(enabled).first());
        }
        lines << QStringLiteral("  user units (active/enabled): %1").arg(states.join(QLatin1Char(' ')));
    }
    if (!whichCmd(QStringLiteral("ps")).isEmpty()) {
        const QString procs = runOut({QStringLiteral("ps"), QStringLiteral("-u"), QString::number(getuid()),
                                      QStringLiteral("-o"), QStringLiteral("comm=")}, 6000);
        QStringList names;
        for (const QString &ln : splitLines(procs)) {
            const QString name = ln.trimmed();
            if (QStringList{"pipewire", "pipewire-pulse", "wireplumber", "pulseaudio", "rtkit-daemon"}.contains(name) &&
                !names.contains(name))
                names << name;
        }
        lines << QStringLiteral("  audio processes: %1")
                     .arg(names.isEmpty() ? QStringLiteral("none") : names.join(QStringLiteral(", ")));
    }
    if (!whichCmd(QStringLiteral("dpkg-query")).isEmpty()) {
        const QString pkgs = runOut({QStringLiteral("dpkg-query"), QStringLiteral("-W"),
                                     QStringLiteral("-f=${Package} ${Version} ${Status}\n"),
                                     QStringLiteral("pipewire"), QStringLiteral("pipewire-pulse"),
                                     QStringLiteral("wireplumber"), QStringLiteral("pulseaudio"),
                                     QStringLiteral("pulseaudio-utils"), QStringLiteral("plasma-pa"),
                                     QStringLiteral("rtkit")}, 8000);
        lines << QStringLiteral("  audio packages:");
        const QStringList pl = splitLines(pkgs);
        if (pl.isEmpty()) lines << QStringLiteral("    (no output)");
        else for (const QString &ln : pl) if (!ln.trimmed().isEmpty()) lines << QStringLiteral("    ") + cut(ln.trimmed(), 160);
    }
    return lines.join(QLatin1Char('\n'));
}

static QString pnpSection() {
    QStringList lines;
    for (const char *rel : {"usr/local/bin/sabyos-pnp", "usr/local/bin/sabyos-admin-run",
                            "usr/share/applications/sabyos-pnp.desktop",
                            "etc/xdg/autostart/sabyos-pnp.desktop"}) {
        const QString r = QString::fromLatin1(rel);
        struct stat st;
        if (::stat(QFile::encodeName(sysPath(QLatin1Char('/') + r)).constData(), &st) == 0) {
            lines << QStringLiteral("  %1: present mode=%2 size=%3")
                         .arg(r, octMode(st.st_mode)).arg(qint64(st.st_size));
        } else {
            lines << QStringLiteral("  %1: missing").arg(r);
        }
    }
    for (const char *name : {"/run/sabyos/pnp.json", "/var/lib/sabyos/pnp.json"}) {
        const QString n = QString::fromLatin1(name);
        const QString text = readText(sysPath(n));
        lines << QStringLiteral("  %1: %2")
                     .arg(n, !text.isEmpty() ? cut(text, 300) : QStringLiteral("missing"));
    }
    const QString plog = readText(sysPath(QStringLiteral("/var/log/sabyos-pnp.log")));
    if (!plog.isEmpty()) {
        lines << QStringLiteral("  /var/log/sabyos-pnp.log (last lines):");
        for (const QString &ln : splitLines(tailText(plog, 12)))
            lines << QStringLiteral("    ") + cut(ln, 220);
    } else {
        lines << QStringLiteral("  /var/log/sabyos-pnp.log: missing");
    }
    const QString glogPath = homeDir() + QStringLiteral("/.local/state/sabyos/pnp-gui.log");
    const QString glog = readText(glogPath);
    if (!glog.isEmpty()) {
        lines << QStringLiteral("  ~/.local/state/sabyos/pnp-gui.log (last lines):");
        for (const QString &ln : splitLines(tailText(glog, 15)))
            lines << QStringLiteral("    ") + cut(ln, 220);
    } else {
        lines << QStringLiteral("  ~/.local/state/sabyos/pnp-gui.log: missing");
    }
    const QString pk = whichCmd(QStringLiteral("pkexec"));
    lines << QStringLiteral("  pkexec: %1").arg(pk.isEmpty() ? QStringLiteral("missing") : pk);
    QString exe = whichCmd(QStringLiteral("sabyos-pnp"));
    if (exe.isEmpty()) {
        const QString p = sysPath(QStringLiteral("/usr/local/bin/sabyos-pnp"));
        if (isExecutableFile(p)) exe = p;
    }
    if (!exe.isEmpty()) {
        const RunResult r = runFull({exe, QStringLiteral("detect")}, 15000);
        lines << QStringLiteral("  sabyos-pnp detect (rc=%1):").arg(r.rc);
        const QStringList ol = splitLines(r.out);
        if (ol.isEmpty()) lines << QStringLiteral("    (no output)");
        else for (const QString &ln : ol.mid(0, 18)) lines << QStringLiteral("    ") + cut(ln, 220);
    } else {
        lines << QStringLiteral("  sabyos-pnp detect: command not found");
    }
    const QString journal = whichCmd(QStringLiteral("journalctl"));
    if (!journal.isEmpty()) {
        const RunResult r = runFull({journal, QStringLiteral("-b"), QStringLiteral("--no-pager"),
                                     QStringLiteral("-n"), QStringLiteral("3000")}, 15000);
        if (r.rc == 0) {
            QStringList hits;
            for (const QString &ln : splitLines(r.out))
                if (regexSearch(QStringLiteral("sabyos-pnp|polkit.*agent|pkexec"), ln, true)) hits << ln;
            lines << QStringLiteral("  journal (Plug and Play lines, last lines):");
            if (!hits.isEmpty())
                for (const QString &ln : hits.mid(std::max(0, int(hits.size()) - 15)))
                    lines << QStringLiteral("    ") + cut(ln, 220);
            else
                lines << QStringLiteral("    (no Plug and Play messages since boot)");
        } else {
            lines << QStringLiteral("  journal: not available");
        }
    }
    return lines.join(QLatin1Char('\n'));
}

static const QStringList WINE_PREFIX_NAMES = {
    QStringLiteral(".wine"), QStringLiteral(".wine32"), QStringLiteral(".wine-sabyos"),
    QStringLiteral(".wine-sabyos32"), QStringLiteral(".wine-sabywine"),
    QStringLiteral(".wine-sabywine32"), QStringLiteral(".wine-proton")};

static QStringList wineFontReplacements(const QString &prefix) {
    QStringList names;
    QFile f(prefix + QStringLiteral("/user.reg"));
    if (!f.open(QIODevice::ReadOnly)) return names;
    const QString all = QString::fromUtf8(f.readAll());
    bool inside = false;
    const QRegularExpression rx(QStringLiteral(R"RX(^"((?:[^"\\]|\\.)*)"=)RX"));
    for (const QString &line : splitLines(all)) {
        if (line.startsWith('[')) {
            inside = line.startsWith(QStringLiteral("[Software\\\\Wine\\\\Fonts\\\\Replacements]"));
            continue;
        }
        if (inside && line.startsWith('"')) {
            const auto m = rx.match(line);
            if (m.hasMatch()) names << m.captured(1);
        }
    }
    return names;
}

static void winePowerShellState(const QString &prefix, bool &ok, bool &marker, QString &arch) {
    const QString drive = prefix + QStringLiteral("/drive_c");
    const QString prog = drive + QStringLiteral("/Program Files/PowerShell/7");
    const QString s32 = drive + QStringLiteral("/windows/system32/WindowsPowerShell/v1.0/powershell.exe");
    const QString s64 = drive + QStringLiteral("/windows/syswow64/WindowsPowerShell/v1.0/powershell.exe");
    arch.clear();
    const QString head = QString::fromLatin1(readBytes(prefix + QStringLiteral("/system.reg"), 4096));
    const QRegularExpression rx(QStringLiteral(R"RX(^#arch=(win32|win64)\s*$)RX"),
                                QRegularExpression::MultilineOption);
    const auto m = rx.match(head);
    if (m.hasMatch()) arch = m.captured(1);
    ok = fileExists(prog + QStringLiteral("/pwsh.exe")) && fileExists(s32) &&
         (arch == QStringLiteral("win32") || fileExists(s64));
    marker = fileExists(prefix + QStringLiteral("/.sabyos-powershell-v1"));
}

static void wineWebview2State(const QString &prefix, QString &version, bool &reg, bool &marker) {
    version.clear();
    for (const char *rootRel : {"/drive_c/Program Files (x86)/Microsoft/EdgeWebView/Application",
                                "/drive_c/Program Files/Microsoft/EdgeWebView/Application"}) {
        const QString root = prefix + QString::fromLatin1(rootRel);
        for (const QString &path : globPaths(root + QStringLiteral("/*/msedgewebview2.exe")))
            version = QFileInfo(QFileInfo(path).absolutePath()).fileName();
    }
    reg = QString::fromLatin1(readBytes(prefix + QStringLiteral("/system.reg"), 100000000))
              .toLower().contains(QStringLiteral("f3017226-fe2a-4295-8bdf-00c3a9a7e4c5"));
    marker = fileExists(prefix + QStringLiteral("/.sabyos-webview2-v1"));
}

static QString wineSection() {
    QStringList lines;
    QString wine;
    for (const char *path : {"/opt/sabyos-wine/bin/wine", "/opt/wine-stable/bin/wine",
                             "/opt/wine-devel/bin/wine"}) {
        if (isExecutableFile(sysPath(QString::fromLatin1(path)))) {
            wine = QString::fromLatin1(path);
            break;
        }
    }
    lines << QStringLiteral("  Wine: %1")
                 .arg(wine.isEmpty() ? QStringLiteral("not found") : wine);
    const QString ux = whichCmd(QStringLiteral("sabyos-wine-uxtheme-fix"));
    if (!ux.isEmpty()) {
        const RunResult r = runFull({ux, QStringLiteral("--check")}, 20000);
        QStringList ulines;
        for (const QString &ln : splitLines(r.out))
            if (ln.startsWith(QStringLiteral("ok:")) || ln.startsWith(QStringLiteral("missing:")) ||
                ln.startsWith(QStringLiteral("error:")))
                ulines << ln;
        QString last;
        if (!ulines.isEmpty()) last = ulines.last();
        else if (r.rc != 0) last = QStringLiteral("check failed");
        else last = QStringLiteral("no Wine uxtheme.dll found");
        lines << QStringLiteral("  uxtheme fix: %1").arg(last);
        for (const QString &ln : ulines.mid(0, 12)) lines << QStringLiteral("    ") + cut(ln, 200);
    } else {
        lines << QStringLiteral("  uxtheme fix: sabyos-wine-uxtheme-fix is not installed (update is old)");
    }
    const QString home = homeDir();
    for (const QString &name : WINE_PREFIX_NAMES) {
        const QString prefix = home + QLatin1Char('/') + name;
        if (!fileExists(prefix + QStringLiteral("/system.reg"))) {
            if (name == QStringLiteral(".wine") || name == QStringLiteral(".wine-sabyos") ||
                name == QStringLiteral(".wine-sabywine"))
                lines << QStringLiteral("  %1: missing").arg(name);
            continue;
        }
        const QStringList names = wineFontReplacements(prefix);
        const bool marker = fileExists(prefix + QStringLiteral("/.sabyos-wpf-fonts-v1"));
        const QString dn = prefix + QStringLiteral("/drive_c/Program Files/dotnet/dotnet.exe");
        const QString desktop = prefix + QStringLiteral("/drive_c/Program Files/dotnet/shared/Microsoft.WindowsDesktop.App");
        bool dotnet6 = false, dotnet8 = false;
        if (fileExists(dn) && dirExists(desktop)) {
            for (const QString &e : sortedDirEntries(desktop)) {
                if (e.startsWith(QStringLiteral("6."))) dotnet6 = true;
                if (e.startsWith(QStringLiteral("8."))) dotnet8 = true;
            }
        }
        bool psOk = false, psMarker = false;
        QString psArch;
        winePowerShellState(prefix, psOk, psMarker, psArch);
        QString info = QStringLiteral("present");
        if (!psArch.isEmpty()) info += QStringLiteral(" (%1)").arg(psArch);
        info += QStringLiteral(" | WPF font replacements: %1").arg(names.size());
        if (!names.isEmpty())
            info += QStringLiteral(" (%1)").arg(names.mid(0, 12).join(QStringLiteral(", ")));
        info += QStringLiteral(" | WPF font marker: %1")
                    .arg(marker ? QStringLiteral("yes") : QStringLiteral("no"));
        if (psOk) info += QStringLiteral(" | PowerShell: yes");
        else if (psMarker) info += QStringLiteral(" | PowerShell: broken (marker only)");
        else info += QStringLiteral(" | PowerShell: no");
        if (dotnet6) info += QStringLiteral(" | .NET 6 runtime: yes");
        if (dotnet8) info += QStringLiteral(" | .NET 8 runtime: yes");
        QString wvVersion;
        bool wvReg = false, wvMarker = false;
        wineWebview2State(prefix, wvVersion, wvReg, wvMarker);
        if (!wvVersion.isEmpty() && wvReg) {
            info += QStringLiteral(" | WebView2: yes (%1)").arg(wvVersion);
        } else if (!wvVersion.isEmpty() || wvMarker) {
            info += QStringLiteral(" | WebView2: broken (version=%1, registry=%2, marker=%3)")
                        .arg(wvVersion.isEmpty() ? QStringLiteral("no") : wvVersion,
                             wvReg ? QStringLiteral("yes") : QStringLiteral("no"),
                             wvMarker ? QStringLiteral("yes") : QStringLiteral("no"));
        } else {
            info += QStringLiteral(" | WebView2: no");
        }
        QString vroidDir;
        const QString vusers = prefix + QStringLiteral("/drive_c/users");
        for (const QString &vname : sortedDirEntries(vusers)) {
            const QString cand = vusers + QLatin1Char('/') + vname +
                                 QStringLiteral("/AppData/LocalLow/pixiv/VRoid Studio");
            if (dirExists(cand)) { vroidDir = cand; break; }
        }
        if (!vroidDir.isEmpty()) {
            info += QStringLiteral(" | VRoid Studio: prefs=%1 custom_items=%2")
                        .arg(fileExists(vroidDir + QStringLiteral("/preferences/editoroption.xml"))
                                 ? QStringLiteral("yes") : QStringLiteral("no"),
                             dirExists(vroidDir + QStringLiteral("/custom_items"))
                                 ? QStringLiteral("yes") : QStringLiteral("no"));
        }
        lines << QStringLiteral("  %1: %2").arg(name, info);
    }
    const QString wlog = readText(home + QStringLiteral("/.local/state/sabyos/wine.log"));
    if (!wlog.isEmpty()) {
        QStringList hits;
        for (const QString &ln : splitLines(wlog))
            if (ln.contains(QStringLiteral("=== sabyOS Windows layer:")) || ln.contains(QStringLiteral("FailFast")) ||
                ln.contains(QStringLiteral("Unrecoverable")) || ln.contains(QStringLiteral("app exit code")) ||
                ln.contains(QStringLiteral("WPF font")) || ln.contains(QStringLiteral("PowerShell")) ||
                ln.contains(QStringLiteral("WebView2")) || ln.contains(QStringLiteral("VRoid")))
                hits << ln;
        if (!hits.isEmpty()) {
            lines << QStringLiteral("  wine.log (last matching lines):");
            for (const QString &ln : hits.mid(std::max(0, int(hits.size()) - 6)))
                lines << QStringLiteral("    ") + cut(ln, 200);
        }
    }
    for (const QString &name : WINE_PREFIX_NAMES) {
        const QString prefix = home + QLatin1Char('/') + name;
        const QString vusers = prefix + QStringLiteral("/drive_c/users");
        bool found = false;
        for (const QString &vname : sortedDirEntries(vusers)) {
            const QString plog = vusers + QLatin1Char('/') + vname +
                                 QStringLiteral("/AppData/LocalLow/pixiv/VRoid Studio/Player.log");
            if (!fileExists(plog)) continue;
            const QString text = readText(plog, 200000);
            lines << QStringLiteral("  VRoid Player.log: %1 (%2 bytes)").arg(plog).arg(text.size());
            QStringList vhits;
            for (const QString &ln : splitLines(text))
                if (ln.contains(QStringLiteral("Direct3D")) || ln.contains(QStringLiteral("D3D11")) ||
                    ln.contains(QStringLiteral("D3D12")) || ln.contains(QStringLiteral("Vulkan")) ||
                    ln.contains(QStringLiteral("OpenGL")) || ln.contains(QStringLiteral("GfxDevice")) ||
                    ln.contains(QStringLiteral("Renderer")) || ln.contains(QStringLiteral("DirectX")) ||
                    ln.contains(QStringLiteral("Failed")) || ln.contains(QStringLiteral("Error")) ||
                    ln.contains(QStringLiteral("Exception")) || ln.contains(QStringLiteral("d3d11")) ||
                    ln.contains(QStringLiteral("dxgi")) || ln.contains(QStringLiteral("wined3d")) ||
                    ln.contains(QStringLiteral("vulkan")))
                    vhits << ln;
            for (const QString &ln : vhits.mid(std::max(0, int(vhits.size()) - 8)))
                lines << QStringLiteral("    ") + cut(ln, 200);
            found = true;
            break;
        }
        Q_UNUSED(found);
    }
    return lines.join(QLatin1Char('\n'));
}

static QString ollamaSection() {
    QStringList lines, found;
    const QStringList procs = sortedDirEntries(QStringLiteral("/proc"));
    for (const QString &name : procs) {
        bool digits = !name.isEmpty();
        for (const QChar c : name) if (!c.isDigit()) { digits = false; break; }
        if (!digits) continue;
        const QString comm = readText(QStringLiteral("/proc/%1/comm").arg(name));
        if (!comm.toLower().contains(QStringLiteral("ollama"))) continue;
        const QString cmd = readText(QStringLiteral("/proc/%1/cmdline").arg(name))
                                .replace(QChar(0), QLatin1Char(' ')).trimmed();
        QString uid;
        for (const QString &ln : splitLines(readText(QStringLiteral("/proc/%1/status").arg(name)))) {
            if (ln.startsWith(QStringLiteral("Uid:"))) {
                const QStringList parts = ln.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
                if (parts.size() > 1) uid = parts.at(1);
                break;
            }
        }
        const QString cg = readText(QStringLiteral("/proc/%1/cgroup").arg(name));
        QString unit;
        const QStringList cgl = splitLines(cg);
        if (!cgl.isEmpty()) {
            const QRegularExpression rx(QStringLiteral(R"RX(/([^/]+\.service)\s*$)RX"));
            const auto m = rx.match(cgl.last());
            if (m.hasMatch()) unit = m.captured(1);
        }
        found << QStringLiteral("  PID %1 uid=%2 comm=%3 unit=%4 cmd=%5")
                     .arg(name, uid.isEmpty() ? QStringLiteral("") : uid, comm,
                          unit.isEmpty() ? QStringLiteral("-") : unit, cut(cmd, 120));
    }
    if (!found.isEmpty()) {
        lines << QStringLiteral("Ollama processes found (%1):").arg(found.size());
        lines.append(found.mid(0, 12));
    } else {
        lines << QStringLiteral("Ollama processes: none found");
    }
    if (!whichCmd(QStringLiteral("systemctl")).isEmpty()) {
        QString a = runOut({QStringLiteral("systemctl"), QStringLiteral("is-active"),
                            QStringLiteral("ollama.service")}, 8000);
        lines << QStringLiteral("  ollama.service: %1").arg(a.isEmpty() ? QStringLiteral("unknown") : a);
        a = runOut({QStringLiteral("systemctl"), QStringLiteral("--user"), QStringLiteral("is-active"),
                    QStringLiteral("ollama.service")}, 8000);
        lines << QStringLiteral("  user ollama.service: %1").arg(a.isEmpty() ? QStringLiteral("unknown") : a);
    }
    return lines.join(QLatin1Char('\n'));
}

static QString sessionsRecoverySection() {
    QStringList lines;
    const QString cmdline = readText(sysPath(QStringLiteral("/proc/cmdline")));
    const QString cmdlineShown = cmdline.isEmpty() ? QStringLiteral("?") : cmdline;
    lines << QStringLiteral("  kernel cmdline: %1").arg(cut(cmdlineShown, 320));
    bool recNow = pathExists(sysPath(QStringLiteral("/run/sabyos/recovery")));
    for (const QString &w : cmdlineShown.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts))
        if (w == QStringLiteral("sabyos.recovery=1")) recNow = true;
    lines << QStringLiteral("  recovery mode now: %1")
                 .arg(recNow ? QStringLiteral("yes") : QStringLiteral("no"));
    const QString loginctl = whichCmd(QStringLiteral("loginctl"));
    if (!loginctl.isEmpty()) {
        const QString out = runOut({loginctl, QStringLiteral("list-sessions"), QStringLiteral("--no-legend")}, 10000);
        QStringList rows;
        if (!out.isEmpty() && !out.startsWith(QStringLiteral("(could not"))) {
            for (const QString &ln : splitLines(out).mid(0, 8)) rows << cut(ln.trimmed(), 220);
        }
        lines << QStringLiteral("  loginctl sessions:");
        if (rows.isEmpty()) lines << QStringLiteral("    (none)");
        else for (const QString &ln : rows) lines << QStringLiteral("    ") + ln;
        const QString user = QString::fromLocal8Bit(qgetenv("USER"));
        if (!user.isEmpty()) {
            const QString uo = runOut({loginctl, QStringLiteral("show-user"), user,
                                       QStringLiteral("-p"), QStringLiteral("Linger"),
                                       QStringLiteral("-p"), QStringLiteral("State"),
                                       QStringLiteral("-p"), QStringLiteral("Sessions")}, 10000);
            const QString joined = splitLines(uo).mid(0, 4).join(QStringLiteral(" | "));
            lines << QStringLiteral("  loginctl user %1: %2")
                         .arg(user, cut(joined, 240).isEmpty() ? QStringLiteral("?") : cut(joined, 240));
        }
    }
    if (!whichCmd(QStringLiteral("ps")).isEmpty()) {
        const QString out = runOut({QStringLiteral("ps"), QStringLiteral("-eo"),
                                    QStringLiteral("pid,ppid,user,stat,etimes,args")}, 10000);
        QStringList keep;
        for (const QString &ln : splitLines(out)) {
            if (ln.contains(QStringLiteral("sabyos-report")) || ln.contains(QStringLiteral("journalctl")) ||
                ln.contains(QStringLiteral("ps -eo")))
                continue;
            if (regexSearch(QStringLiteral("(Xorg|Xwayland|sddm|startplasma|plasma[-_]session|plasma_waitforname|ksplashqml|plasmashell|ksmserver|kwin_x11|lxsession|startlxde|openbox)"), ln))
                keep << cut(ln.trimmed(), 200);
        }
        lines << QStringLiteral("  desktop processes (%1):").arg(keep.size());
        for (const QString &ln : keep.mid(0, 16)) lines << QStringLiteral("    ") + ln;
    }
    QStringList sources;
    const QString gettyDir = sysPath(QStringLiteral("/etc/systemd/system/getty@tty1.service.d"));
    for (const QString &n : sortedDirEntries(gettyDir)) {
        const QString body = oneLine(readText(gettyDir + QLatin1Char('/') + n));
        sources << QStringLiteral("/etc/systemd/system/getty@tty1.service.d/%1 [%2]").arg(n, cut(body, 180));
    }
    const QString home = homeDir();
    for (const char *n : {".bash_profile", ".profile", ".xinitrc", ".xprofile", ".xsessionrc", ".xsession"}) {
        const QString p = home + QLatin1Char('/') + QString::fromLatin1(n);
        if (pathExists(p)) sources << p;
    }
    for (const QString &folder : {sysPath(QStringLiteral("/etc/systemd/user")),
                                  home + QStringLiteral("/.config/systemd/user")}) {
        QStringList entries;
        for (const QString &n : sortedDirEntries(folder))
            if (!n.startsWith('.')) entries << n;
        if (!entries.isEmpty())
            sources << folder + QStringLiteral(": ") + entries.mid(0, 14).join(QStringLiteral(", "));
    }
    lines << QStringLiteral("  desktop start sources: %1")
                 .arg(cut(sources.join(QStringLiteral("; ")), 500).isEmpty()
                          ? QStringLiteral("none found") : cut(sources.join(QStringLiteral("; ")), 500));
    const QString journal = whichCmd(QStringLiteral("journalctl"));
    if (!journal.isEmpty()) {
        const RunResult r = runFull({journal, QStringLiteral("-b"), QStringLiteral("--no-pager"),
                                     QStringLiteral("-o"), QStringLiteral("short-monotonic")}, 20000);
        if (r.rc == 0) {
            QStringList hits;
            for (const QString &ln : splitLines(r.out))
                if (regexSearch(QStringLiteral("(sddm|loginctl|New session|session [0-9]+|startplasma|plasma-session|plasma_waitforname|org\\.kde\\.KSplash|ksplash|startlxde|Xorg|getty|autologin|Created session|startkde)"), ln, true))
                    hits << ln;
            lines << QStringLiteral("  boot session lines (first 30 matches):");
            if (hits.mid(0, 30).isEmpty()) lines << QStringLiteral("    (none)");
            else for (const QString &ln : hits.mid(0, 30)) lines << QStringLiteral("    ") + cut(ln, 220);
        } else {
            lines << QStringLiteral("  boot session journal: not readable by this user");
        }
    }
    const QString hook = sysPath(QStringLiteral("/etc/grub.d/41_sabyos_recovery"));
    struct stat st;
    if (::stat(QFile::encodeName(hook).constData(), &st) == 0) {
        lines << QStringLiteral("  recovery GRUB hook: present, mode=%1").arg(octMode(st.st_mode));
    } else {
        lines << QStringLiteral("  recovery GRUB hook: missing");
    }
    const QString cfg = readText(sysPath(QStringLiteral("/boot/grub/grub.cfg")));
    QStringList recLines;
    for (const QString &ln : splitLines(cfg))
        if (regexSearch(QStringLiteral("sabyos-recovery|sabyOS Recovery|sabyos\\.recovery=1"), ln))
            recLines << ln.trimmed();
    QStringList shownRec;
    for (const QString &x : recLines.mid(0, 6)) shownRec << cut(x, 180);
    lines << QStringLiteral("  recovery GRUB lines: %1")
                 .arg(shownRec.isEmpty() ? QStringLiteral("none (entry missing)")
                                         : shownRec.join(QStringLiteral(" | ")));
    const QString rlog = readText(sysPath(QStringLiteral("/var/lib/sabyos/recovery-grub.log")));
    if (!rlog.isEmpty()) {
        lines << QStringLiteral("  recovery-grub.log (last lines):");
        for (const QString &ln : splitLines(tailText(rlog, 4)))
            lines << QStringLiteral("    ") + cut(ln, 200);
    }
    QString conf = readText(sysPath(QStringLiteral("/etc/sddm.conf.d/99-sabyos-recovery.conf")));
    lines << QStringLiteral("  99-sabyos-recovery.conf: %1")
                 .arg(cut(oneLine(conf), 220).isEmpty()
                          ? QStringLiteral("missing") : cut(oneLine(conf), 220));
    const QString blog = readText(sysPath(QStringLiteral("/var/lib/sabyos/recovery-boot.log")));
    if (!blog.isEmpty()) {
        lines << QStringLiteral("  recovery-boot.log (last lines):");
        for (const QString &ln : splitLines(tailText(blog, 4)))
            lines << QStringLiteral("    ") + cut(ln, 200);
    }
    QStringList tmpLogs;
    for (const QString &n : sortedDirEntries(QStringLiteral("/tmp")))
        if (n.startsWith(QStringLiteral("sabyos-recovery-session-"))) tmpLogs << n;
    std::sort(tmpLogs.begin(), tmpLogs.end());
    for (const QString &name : tmpLogs.mid(0, 2)) {
        const QString text = readText(QStringLiteral("/tmp/") + name);
        if (!text.isEmpty()) {
            lines << QStringLiteral("  /tmp/%1 (last lines):").arg(name);
            for (const QString &ln : splitLines(tailText(text, 4)))
                lines << QStringLiteral("    ") + cut(ln, 200);
        }
    }
    return lines.join(QLatin1Char('\n'));
}

static QString chromeRemoteSection() {
    QStringList lines;
    bool installed = false;
    for (const char *p : {"/opt/google/chrome-remote-desktop/chrome-remote-desktop",
                          "/etc/systemd/system/chrome-remote-desktop@.service",
                          "/lib/systemd/system/chrome-remote-desktop@.service",
                          "/usr/lib/systemd/system/chrome-remote-desktop@.service",
                          "/etc/init.d/chrome-remote-desktop"})
        if (pathExists(sysPath(QString::fromLatin1(p)))) { installed = true; break; }
    lines << QStringLiteral("  Chrome Remote Desktop installed: %1")
                 .arg(installed ? QStringLiteral("yes") : QStringLiteral("no"));
    const QString home = homeDir();
    for (const QString &path : {home + QStringLiteral("/.chrome-remote-desktop-session"),
                                sysPath(QStringLiteral("/etc/chrome-remote-desktop-session"))}) {
        QStringList bodyParts;
        for (const QString &ln : splitLines(readText(path))) {
            const QString s = ln.trimmed();
            if (!s.isEmpty() && !s.startsWith('#')) bodyParts << s;
        }
        const QString body = bodyParts.join(QStringLiteral(" | "));
        const QString label = path.startsWith(home) ? path
                                                    : QStringLiteral("/etc/chrome-remote-desktop-session");
        if (!body.isEmpty()) lines << QStringLiteral("  %1: %2").arg(label, cut(body, 240));
        else lines << QStringLiteral("  %1: missing").arg(label);
    }
    const QString alt = sysPath(QStringLiteral("/etc/alternatives/x-session-manager"));
    QString target = readLinkTarget(alt);
    lines << QStringLiteral("  x-session-manager alternative: %1")
                 .arg(target.isEmpty() ? QStringLiteral("missing") : target);
    if (!whichCmd(QStringLiteral("pgrep")).isEmpty()) {
        for (const char *name : {"startplasma-x11", "ksmserver", "kwin_x11", "plasmashell", "plasma_session"}) {
            const QStringList pids = runOut({QStringLiteral("pgrep"), QStringLiteral("-u"),
                                             QString::number(getuid()), QStringLiteral("-x"),
                                             QString::fromLatin1(name)}, 6000)
                                         .split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
            QStringList entries;
            for (const QString &pid : pids.mid(0, 4)) {
                QString disp = QStringLiteral("?");
                for (const QString &item : readText(QStringLiteral("/proc/%1/environ").arg(pid)).split(QLatin1Char('\0')))
                    if (item.startsWith(QStringLiteral("DISPLAY="))) { disp = item.section('=', 1); break; }
                entries << QStringLiteral("%1(DISPLAY=%2)").arg(pid, disp);
            }
            if (!entries.isEmpty())
                lines << QStringLiteral("  %1: %2").arg(QString::fromLatin1(name), entries.join(QStringLiteral(", ")));
        }
        const QString out = runOut({QStringLiteral("loginctl"), QStringLiteral("list-sessions"),
                                    QStringLiteral("--no-legend")}, 6000);
        QStringList crd;
        for (const QString &ln : splitLines(out))
            if (ln.contains(QStringLiteral("chrome-remote-desktop"))) crd << cut(ln.trimmed(), 160);
        if (!crd.isEmpty())
            lines << QStringLiteral("  Chrome Remote Desktop sessions: %1")
                         .arg(crd.mid(0, 4).join(QStringLiteral(" | ")));
    }
    const QString log = readText(sysPath(QStringLiteral("/var/lib/sabyos/chrome-remote.log")));
    if (!log.isEmpty()) {
        lines << QStringLiteral("  /var/lib/sabyos/chrome-remote.log (last lines):");
        for (const QString &ln : splitLines(tailText(log, 6)))
            lines << QStringLiteral("    ") + cut(ln, 220);
    }
    return lines.join(QLatin1Char('\n'));
}

static QString funkstrapSection() {
    QStringList lines;
    const QString home = homeDir();
    const QString pkg = runOut({QStringLiteral("dpkg-query"), QStringLiteral("-W"),
                                QStringLiteral("-f=${Package} ${Version} ${Status}\n"),
                                QStringLiteral("froststrap")}, 8000);
    if (!pkg.isEmpty() && pkg.contains(QStringLiteral("install ok installed")))
        lines << QStringLiteral("  Froststrap package: %1").arg(pkg.trimmed());
    else
        lines << QStringLiteral("  Froststrap package: not installed");
    for (const char *path : {"/usr/bin/froststrap", "/usr/local/bin/froststrap",
                             "/usr/local/bin/sabyos-funkstrap-launch",
                             "/usr/local/bin/sabyos-funkstrap-bridge",
                             "/usr/local/bin/sabyos-funkstrap",
                             "/usr/local/bin/sabyos-funkstrap-setup",
                             "/usr/local/bin/sabyos-funkstrap-ask"}) {
        const QString p = QString::fromLatin1(path);
        lines << QStringLiteral("  %1: %2").arg(p, fileExists(sysPath(p)) ? QStringLiteral("yes") : QStringLiteral("missing"));
    }
    const QString autoPath = sysPath(QStringLiteral("/etc/xdg/autostart/sabyos-funkstrap-bridge.desktop"));
    struct stat st;
    if (::stat(QFile::encodeName(autoPath).constData(), &st) == 0)
        lines << QStringLiteral("  bridge autostart: present (%1 mode=%2)")
                     .arg(QStringLiteral("/etc/xdg/autostart/sabyos-funkstrap-bridge.desktop"), octMode(st.st_mode));
    else
        lines << QStringLiteral("  bridge autostart: missing");
    lines << QStringLiteral("  Froststrap menu launcher override: %1")
                 .arg(fileExists(sysPath(QStringLiteral("/usr/local/share/applications/froststrap.desktop")))
                          ? QStringLiteral("present") : QStringLiteral("missing"));
    lines << QStringLiteral("  Funkstrap settings menu entry: %1")
                 .arg(fileExists(sysPath(QStringLiteral("/usr/share/applications/sabyos-funkstrap.desktop")))
                          ? QStringLiteral("present") : QStringLiteral("missing"));
    QString pidsOut;
    if (!whichCmd(QStringLiteral("pgrep")).isEmpty())
        pidsOut = runOut({QStringLiteral("pgrep"), QStringLiteral("-u"), QString::number(getuid()),
                          QStringLiteral("-f"), QStringLiteral("sabyos-funkstrap-bridge --daemon")}, 6000);
    const QStringList pids = pidsOut.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    lines << QStringLiteral("  bridge process: %1")
                 .arg(pids.isEmpty() ? QStringLiteral("not running")
                                     : QStringLiteral("running (PID %1)").arg(pids.join(QStringLiteral(", "))));
    const QString bridge = sysPath(QStringLiteral("/usr/local/bin/sabyos-funkstrap-bridge"));
    QJsonObject info;
    if (isExecutableFile(bridge)) {
        const RunResult r = runFull({bridge, QStringLiteral("--status")}, 12000);
        if (r.rc == 0) info = parseJsonObj(r.out);
    }
    if (!info.isEmpty()) {
        const QJsonObject cfg = info.value(QStringLiteral("settings")).toObject();
        lines << QStringLiteral("  bridge status: running=%1 pid=%2 x11=%3 display=%4")
                     .arg(pyVal(info.value(QStringLiteral("running"))),
                          info.value(QStringLiteral("pid")).toInt() == 0 ? QStringLiteral("-")
                                                                           : pyVal(info.value(QStringLiteral("pid"))),
                          pyVal(info.value(QStringLiteral("x11"))),
                          info.value(QStringLiteral("display")).toString().isEmpty()
                              ? QStringLiteral("-") : info.value(QStringLiteral("display")).toString());
        lines << QStringLiteral("  settings: enabled=%1 use_window_control=%2 move=%3 title=%4 transparency=%5 allow_all=%6 color=%7 wallpaper=%8 desktop=%9")
                     .arg(pyGetOr(cfg, QStringLiteral("enabled")), pyGetOr(cfg, QStringLiteral("use_window_control")),
                          pyGetOr(cfg, QStringLiteral("move_window_allowed")), pyGetOr(cfg, QStringLiteral("title_control_allowed")),
                          pyGetOr(cfg, QStringLiteral("window_transparency_allowed")), pyGetOr(cfg, QStringLiteral("window_allow_all")),
                          pyGetOr(cfg, QStringLiteral("can_game_change_color")), pyGetOr(cfg, QStringLiteral("wallpaper_control")),
                          pyGetOr(cfg, QStringLiteral("desktop_control")));
        lines << QStringLiteral("  allowed game IDs: %1 | blocked: %2")
                     .arg(pyOrNone(cfg.value(QStringLiteral("window_allowed_universes"))),
                          pyOrNone(cfg.value(QStringLiteral("window_blocked_universes"))));
        lines << QStringLiteral("  identity files ok: %1").arg(pyVal(info.value(QStringLiteral("identity_files_ok"))));
        if (!pids.isEmpty()) {
            const QString firstPid = pids.first();
            const QStringList envs = readText(QStringLiteral("/proc/%1/environ").arg(firstPid)).split(QLatin1Char('\0'));
            QStringList keep;
            for (const QString &item : envs)
                if (item.startsWith(QStringLiteral("DISPLAY=")) || item.startsWith(QStringLiteral("XAUTHORITY=")) ||
                    item.startsWith(QStringLiteral("WAYLAND_DISPLAY=")))
                    keep << item;
            if (!keep.isEmpty())
                lines << QStringLiteral("  bridge process environment (PID %1): %2").arg(firstPid, keep.join(QStringLiteral(", ")));
        }
        lines << QStringLiteral("  Sober log: %1 (%2)")
                     .arg(info.value(QStringLiteral("sober_log_exists")).toBool() ? QStringLiteral("found") : QStringLiteral("not found"),
                          info.value(QStringLiteral("sober_log")).toString().isEmpty()
                              ? QStringLiteral("?") : info.value(QStringLiteral("sober_log")).toString());
        const QJsonObject files = info.value(QStringLiteral("bloxstrap_files")).toObject();
        if (!files.isEmpty()) {
            for (auto it = files.constBegin(); it != files.constEnd(); ++it) {
                QStringList names;
                for (const QJsonValue &v : it.value().toArray()) names << v.toString();
                lines << QStringLiteral("    %1: %2").arg(it.key(), names.isEmpty() ? QStringLiteral("(empty)") : names.join(QStringLiteral(", ")));
            }
        } else {
            lines << QStringLiteral("    no Sober asset_overlay/content/bloxstrap folder yet");
        }
    } else if (fileExists(bridge)) {
        lines << QStringLiteral("  bridge status: could not read");
    }
    const QString flatpak = whichCmd(QStringLiteral("flatpak"));
    if (!flatpak.isEmpty()) {
        const QString fl = runOut({flatpak, QStringLiteral("list"), QStringLiteral("--app"),
                                   QStringLiteral("--columns=application,version")}, 12000);
        QStringList sober;
        for (const QString &ln : splitLines(fl)) if (ln.contains(QStringLiteral("vinegarhq.Sober"))) sober << ln;
        lines << QStringLiteral("  Sober (Flatpak): %1")
                     .arg(sober.isEmpty() ? QStringLiteral("not installed") : sober.first());
    }
    const QString soberDir = home + QStringLiteral("/.var/app/org.vinegarhq.Sober/data/sober");
    lines << QStringLiteral("  Sober data dir: %1")
                 .arg(dirExists(soberDir) ? QStringLiteral("present") : QStringLiteral("missing"));
    const QString varApp = home + QStringLiteral("/.var/app/org.vinegarhq.Sober");
    if (QFileInfo(varApp).isSymLink())
        lines << QStringLiteral("  Sober data symlink: %1 -> %2").arg(varApp, readLinkTarget(varApp));
    else
        lines << QStringLiteral("  Sober data symlink: no (normal Flatpak folder)");
    lines << QStringLiteral("  Sober assets/content folder: %1")
                 .arg(dirExists(soberDir + QStringLiteral("/assets/content")) ? QStringLiteral("present") : QStringLiteral("missing"));
    for (const char *rel : {"asset_overlay/content/bloxstrap", "assets/content/bloxstrap"}) {
        const QString folder = soberDir + QLatin1Char('/') + QString::fromLatin1(rel);
        const QStringList names = sortedDirEntries(folder);
        if (dirExists(folder))
            lines << QStringLiteral("  %1: %2").arg(QString::fromLatin1(rel), names.isEmpty() ? QStringLiteral("(empty)") : names.mid(0, 12).join(QStringLiteral(", ")));
        else
            lines << QStringLiteral("  %1: missing").arg(QString::fromLatin1(rel));
    }
    const QString logpath = soberDir + QStringLiteral("/sober_logs/latest.log");
    const QString logtext = readText(logpath, 4000000);
    if (!logtext.isEmpty()) {
        const QStringList allLines = splitLines(logtext);
        QStringList rpc, joins;
        int creator = 0;
        for (const QString &ln : allLines) {
            if (ln.contains(QStringLiteral("[BloxstrapRPC]"))) rpc << ln;
            if (ln.contains(QStringLiteral("Report game_join_loadtime:"))) joins << ln;
            if (ln.contains(QStringLiteral("FLog::CreatorOutput"))) ++creator;
        }
        lines << QStringLiteral("  Sober latest.log: %1 bytes, %2 CreatorOutput lines, %3 BloxstrapRPC lines")
                     .arg(logtext.size()).arg(creator).arg(rpc.size());
        if (!joins.isEmpty()) lines << QStringLiteral("    last join: %1").arg(cut(joins.last().trimmed(), 200));
        if (!rpc.isEmpty()) {
            QMap<QString, int> counts;
            const QRegularExpression rx(QStringLiteral(R"RX("command"\s*:\s*"([^"]+)")RX"));
            for (const QString &ln : rpc) {
                const auto m = rx.match(ln);
                if (m.hasMatch()) counts[m.captured(1)] += 1;
            }
            if (!counts.isEmpty()) {
                QStringList parts;
                for (auto it = counts.constBegin(); it != counts.constEnd(); ++it)
                    parts << QStringLiteral("%1=%2").arg(it.key()).arg(it.value());
                lines << QStringLiteral("    RPC commands in Sober log: %1").arg(parts.join(QStringLiteral(", ")));
            }
            QStringList reqs;
            for (const QString &ln : rpc) if (ln.contains(QStringLiteral("RequestWindowPermission"))) reqs << ln;
            if (!reqs.isEmpty()) {
                lines << QStringLiteral("    RequestWindowPermission lines in Sober log (last %1):").arg(reqs.size());
                for (const QString &ln : reqs.mid(std::max(0, int(reqs.size()) - 3)))
                    lines << QStringLiteral("      ") + cut(ln.trimmed(), 220);
            }
            lines << QStringLiteral("    RPC lines (last):");
            for (const QString &ln : rpc.mid(std::max(0, int(rpc.size()) - 3)))
                lines << QStringLiteral("      ") + cut(ln.trimmed(), 220);
        }
        QString enabledLast, folderLast;
        for (const QString &ln : allLines) {
            if (ln.contains(QStringLiteral("bloxstrap/enabled.png"))) enabledLast = ln;
            if (ln.contains(QStringLiteral("setAssetFolder"))) folderLast = ln;
        }
        if (!enabledLast.isEmpty())
            lines << QStringLiteral("    enabled.png lookups in Sober log (last): %1").arg(cut(enabledLast.trimmed(), 200));
        if (!folderLast.isEmpty())
            lines << QStringLiteral("    asset folder in Sober log: %1").arg(cut(folderLast.trimmed(), 200));
    } else {
        lines << QStringLiteral("  Sober latest.log: missing or empty (%1)").arg(logpath);
    }
    const QString blog = readText(home + QStringLiteral("/.local/state/sabyos/funkstrap-bridge.log"));
    if (!blog.isEmpty()) {
        lines << QStringLiteral("  funkstrap-bridge.log (last lines):");
        for (const QString &ln : splitLines(tailText(blog, 10)))
            lines << QStringLiteral("    ") + cut(ln, 220);
        QStringList hits;
        for (const QString &ln : splitLines(blog))
            if (regexSearch(QStringLiteral("game join|game leave|RequestWindowPermission|permission|error|failed|dialog|identity files restored|RPC |bridge started"), ln))
                hits << ln;
        if (!hits.isEmpty()) {
            lines << QStringLiteral("  funkstrap-bridge.log (game, RPC and permission lines, last 25):");
            for (const QString &ln : hits.mid(std::max(0, int(hits.size()) - 25)))
                lines << QStringLiteral("    ") + cut(ln, 220);
        }
    }
    const QString sober = sysPath(QStringLiteral("/usr/local/bin/sabyos-roblox-sober"));
    if (isExecutableFile(sober)) {
        lines << QStringLiteral("  Roblox on Wine through Sober (Hotfix 60):");
        for (const QString &ln : splitLines(runOut({sober, QStringLiteral("status")}, 15000)))
            lines << QStringLiteral("    ") + cut(ln, 220);
    } else {
        lines << QStringLiteral("  Roblox on Wine through Sober: helper missing (update is old)");
    }
    return lines.join(QLatin1Char('\n'));
}

static QString swapSection() {
    QStringList lines;
    const QString helper = whichCmd(QStringLiteral("sabyos-swap"));
    if (!helper.isEmpty()) lines.append(splitLines(runOut({helper, QStringLiteral("status")}, 15000)));
    else lines << QStringLiteral("  sabyos-swap: not installed (update is old)");
    lines << QStringLiteral("  /etc/sabyos/installed: %1")
                 .arg(pathExists(sysPath(QStringLiteral("/etc/sabyos/installed")))
                          ? QStringLiteral("present")
                          : QStringLiteral("MISSING (old install; sabyos-lowram writes the marker now)"));
    const QString marker = readText(sysPath(QStringLiteral("/var/lib/sabyos/install-marker.log")));
    if (!marker.isEmpty()) {
        lines << QStringLiteral("  /var/lib/sabyos/install-marker.log (last lines):");
        for (const QString &ln : splitLines(tailText(marker, 5)))
            lines << QStringLiteral("    ") + cut(ln, 200);
    }
    const QString log = readText(sysPath(QStringLiteral("/var/lib/sabyos/swap-apply.log")));
    if (!log.isEmpty()) {
        lines << QStringLiteral("  /var/lib/sabyos/swap-apply.log (last lines):");
        for (const QString &ln : splitLines(tailText(log, 12)))
            lines << QStringLiteral("    ") + cut(ln, 200);
    }
    QStringList swaps = splitLines(readText(sysPath(QStringLiteral("/proc/swaps"))));
    QStringList swapRows;
    if (!swaps.isEmpty()) {
        for (const QString &s : swaps.mid(1)) swapRows << s.trimmed();
    }
    lines << QStringLiteral("  /proc/swaps: %1")
                 .arg(swapRows.isEmpty() ? QStringLiteral("empty (no active swap)")
                                         : swapRows.join(QStringLiteral(" | ")));
    QString rootLine = QStringLiteral("?");
    for (const QString &ln : splitLines(readText(sysPath(QStringLiteral("/proc/mounts"))))) {
        const QStringList p = ln.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
        if (p.size() >= 2 && p.at(1) == QStringLiteral("/")) { rootLine = ln; break; }
    }
    lines << QStringLiteral("  /proc/mounts root: %1").arg(cut(rootLine, 200));
    lines << QStringLiteral("  /proc/cmdline: %1").arg(cut(readText(sysPath(QStringLiteral("/proc/cmdline"))), 220));
    const QString dmesg = whichCmd(QStringLiteral("dmesg"));
    if (!dmesg.isEmpty()) {
        const RunResult r = runFull({dmesg, QStringLiteral("-T")}, 10000);
        QStringList hits;
        for (const QString &ln : splitLines(r.out))
            if (ln.contains(QStringLiteral("Out of memory")) || ln.contains(QStringLiteral("oom-kill")))
                hits << ln.trimmed();
        if (!hits.isEmpty())
            lines << QStringLiteral("  OOM killer events in dmesg: %1 (last: %2)").arg(hits.size()).arg(cut(hits.last(), 200));
        else
            lines << QStringLiteral("  OOM killer events in dmesg: none visible");
    }
    return lines.join(QLatin1Char('\n'));
}

static QString bluetoothSection() {
    QStringList lines;
    const QString helper = whichCmd(QStringLiteral("sabyos-bluetooth"));
    if (!helper.isEmpty()) {
        lines << runOut({helper, QStringLiteral("status")}, 25000);
    } else {
        lines << QStringLiteral("sabyos-bluetooth is not installed (update is old).");
    }
    const QString pkgs = runOut({QStringLiteral("dpkg-query"), QStringLiteral("-W"),
                                 QStringLiteral("-f=${Package} ${Version} ${Status}\\n"),
                                 QStringLiteral("bluez"), QStringLiteral("bluedevil"),
                                 QStringLiteral("blueman"), QStringLiteral("rfkill")}, 10000);
    lines << QStringLiteral("  packages:");
    lines << (pkgs.trimmed().isEmpty() ? QStringLiteral("    (none of bluez, bluedevil, blueman, rfkill are installed)")
                                       : QStringLiteral("    ") + pkgs.trimmed().replace(QLatin1Char('\n'), QStringLiteral("\n    ")));
    const QString active = runOut({QStringLiteral("systemctl"), QStringLiteral("is-active"),
                                   QStringLiteral("bluetooth.service")}, 6000);
    const QString enabled = runOut({QStringLiteral("systemctl"), QStringLiteral("is-enabled"),
                                    QStringLiteral("bluetooth.service")}, 6000);
    lines << QStringLiteral("  service: active=%1 enabled=%2")
                 .arg(active.trimmed().isEmpty() ? QStringLiteral("?") : active.trimmed(),
                      enabled.trimmed().isEmpty() ? QStringLiteral("?") : enabled.trimmed());
    const QString rf = runOut({QStringLiteral("rfkill"), QStringLiteral("list"), QStringLiteral("bluetooth")}, 5000);
    if (!rf.trimmed().isEmpty())
        lines << QStringLiteral("  rfkill: ") + rf.trimmed().replace(QLatin1Char('\n'), QStringLiteral("; "));
    QStringList adapters;
    for (const QString &p : globPaths(sysPath(QStringLiteral("/sys/class/bluetooth/hci*"))))
        adapters << QFileInfo(p).fileName();
    lines << QStringLiteral("  adapters: %1")
                 .arg(adapters.isEmpty() ? QStringLiteral("none") : adapters.join(QStringLiteral(", ")));
    const bool runMask = QFileInfo::exists(sysPath(QStringLiteral("/run/systemd/system/bluetooth.service"))) ||
                         QFileInfo(sysPath(QStringLiteral("/run/systemd/system/bluetooth.service"))).isSymLink();
    const bool etcMask = QFileInfo::exists(sysPath(QStringLiteral("/etc/systemd/system/bluetooth.service"))) ||
                         QFileInfo(sysPath(QStringLiteral("/etc/systemd/system/bluetooth.service"))).isSymLink();
    lines << QStringLiteral("  mask file: runtime=%1 permanent=%2")
                 .arg(runMask ? QStringLiteral("yes") : QStringLiteral("no"),
                      etcMask ? QStringLiteral("yes") : QStringLiteral("no"));
    const QString jr = runOut({QStringLiteral("journalctl"), QStringLiteral("-b"), QStringLiteral("-n"),
                               QStringLiteral("15"), QStringLiteral("--no-pager"),
                               QStringLiteral("-u"), QStringLiteral("bluetooth.service")}, 8000);
    if (!jr.trimmed().isEmpty()) {
        lines << QStringLiteral("  journal (last lines):");
        for (const QString &ln : splitLines(tailText(jr, 15)))
            lines << QStringLiteral("    ") + cut(ln, 220);
    }
    return lines.join(QLatin1Char('\n'));
}

static QString steamFreeSection() {
    const QString helper = whichCmd(QStringLiteral("sabyos-steam-free"));
    if (helper.isEmpty()) return QStringLiteral("sabyos-steam-free is not installed (update is old).");
    QStringList lines;
    lines << runOut({helper, QStringLiteral("--status")}, 20000);
    const QString log = readText(homeDir() + QStringLiteral("/.cache/sabyos/steam-free.log"));
    if (!log.isEmpty()) {
        lines << QStringLiteral("  steam-free.log (last lines):");
        for (const QString &ln : splitLines(tailText(log, 12)))
            lines << QStringLiteral("    ") + cut(ln, 220);
    }
    return lines.join(QLatin1Char('\n'));
}

static QString lockdownSection() {
    QStringList lines;
    const QString helper = whichCmd(QStringLiteral("sabyos-lockdown-fix"));
    if (helper.isEmpty()) return QStringLiteral("  sabyos-lockdown-fix is not installed (update is old).");
    const RunResult r = runFull({helper, QStringLiteral("status")}, 20000);
    const QJsonObject info = r.rc == 0 ? parseJsonObj(r.out) : QJsonObject();
    if (info.isEmpty()) {
        lines << QStringLiteral("  status: could not read (%1)")
                     .arg(cut(r.out.trimmed(), 200).isEmpty() ? QStringLiteral("no output") : cut(r.out.trimmed(), 200));
    } else {
        lines << QStringLiteral("  game: %1 (app %2) installed=%3 gpu_mode=%4 target_rhi=%5")
                     .arg(pyGetOr(info, QStringLiteral("game")), pyGetOr(info, QStringLiteral("appid")),
                          pyGetOr(info, QStringLiteral("installed")), pyGetOr(info, QStringLiteral("gpu_mode")),
                          pyGetOr(info, QStringLiteral("target_rhi")));
        const QJsonArray cfgs = info.value(QStringLiteral("configs")).toArray();
        if (cfgs.isEmpty()) lines << QStringLiteral("  Engine.ini: no LOCKDOWN Protocol profile found");
        for (int i = 0; i < cfgs.size() && i < 12; ++i) {
            const QJsonObject c = cfgs.at(i).toObject();
            lines << QStringLiteral("  %1 [%2]: exists=%3 rhi=%4 low_memory=%5 backup=%6 auto_off=%7")
                         .arg(pyGetOr(c, QStringLiteral("path")),
                              c.value(QStringLiteral("kind")).toString().isEmpty() ? QStringLiteral("saved")
                                                                                   : c.value(QStringLiteral("kind")).toString(),
                              c.value(QStringLiteral("exists")).toBool() ? QStringLiteral("yes") : QStringLiteral("no"),
                              c.value(QStringLiteral("rhi")).toString().isEmpty() ? QStringLiteral("not set")
                                                                                  : c.value(QStringLiteral("rhi")).toString(),
                              c.value(QStringLiteral("low_memory")).toBool() ? QStringLiteral("yes") : QStringLiteral("no"),
                              c.value(QStringLiteral("backup")).toBool() ? QStringLiteral("yes") : QStringLiteral("no"),
                              c.value(QStringLiteral("auto_off")).toBool() ? QStringLiteral("yes") : QStringLiteral("no"));
        }
        QStringList flags;
        for (const QJsonValue &v : info.value(QStringLiteral("launch_option_flags")).toArray()) flags << v.toString();
        const QString launchOptions = info.value(QStringLiteral("launch_options")).toString().isEmpty()
                                          ? QStringLiteral("(empty)")
                                          : info.value(QStringLiteral("launch_options")).toString();
        lines << QStringLiteral("  Steam Launch Options: %1%2")
                     .arg(launchOptions,
                          flags.isEmpty() ? QString()
                                          : QStringLiteral("  [renderer flags: %1]").arg(flags.join(QStringLiteral(" "))));
    }
    const QString ltxt = readText(sysPath(QStringLiteral("/var/log/sabyos-lockdown-fix.log")));
    if (!ltxt.isEmpty()) {
        lines << QStringLiteral("  /var/log/sabyos-lockdown-fix.log (last lines):");
        for (const QString &ln : splitLines(tailText(ltxt, 8)))
            lines << QStringLiteral("    ") + cut(ln, 200);
    }
    const QString home = homeDir();
    const QString wtext = readText(home + QStringLiteral("/.cache/sabyos/lockdown-watch.log"));
    if (!wtext.isEmpty()) {
        lines << QStringLiteral("  lockdown-watch.log (last lines):");
        for (const QString &ln : splitLines(tailText(wtext, 4)))
            lines << QStringLiteral("    ") + cut(ln, 200);
    }
    lines << QStringLiteral("  watcher autostart: %1")
                 .arg(fileExists(sysPath(QStringLiteral("/etc/xdg/autostart/sabyos-lockdown-watch.desktop")))
                          ? QStringLiteral("present") : QStringLiteral("missing"));
    lines << QStringLiteral("  watcher: %1")
                 .arg(fileExists(sysPath(QStringLiteral("/usr/local/bin/sabyos-lockdown-watch")))
                          ? QStringLiteral("present") : QStringLiteral("missing"));
    const QString ue4ss = whichCmd(QStringLiteral("sabyos-lockdown-ue4ss"));
    if (!ue4ss.isEmpty()) {
        const RunResult ur = runFull({ue4ss, QStringLiteral("status")}, 25000);
        const QJsonObject uinfo = parseJsonObj(ur.out);
        if (!uinfo.isEmpty()) {
            const QJsonArray insts = uinfo.value(QStringLiteral("installs")).toArray();
            lines << QStringLiteral("  UE4SS: installed=%1 installs=%2")
                         .arg(uinfo.value(QStringLiteral("installed")).toBool() ? QStringLiteral("yes") : QStringLiteral("no"))
                         .arg(insts.size());
            for (int i = 0; i < insts.size() && i < 4; ++i) {
                const QJsonObject inst = insts.at(i).toObject();
                lines << QStringLiteral("    %1: ue4ss=%2 pinned=%3 lua_fix=%4 off=%5")
                             .arg(inst.value(QStringLiteral("win64")).toString().isEmpty()
                                      ? QStringLiteral("?") : inst.value(QStringLiteral("win64")).toString(),
                                  inst.value(QStringLiteral("ue4ss")).toBool() ? QStringLiteral("yes") : QStringLiteral("no"),
                                  inst.value(QStringLiteral("pinned")).toBool() ? QStringLiteral("yes") : QStringLiteral("no"),
                                  inst.value(QStringLiteral("lua_fix")).toBool() ? QStringLiteral("yes") : QStringLiteral("no"),
                                  inst.value(QStringLiteral("off")).toBool() ? QStringLiteral("yes") : QStringLiteral("no"));
            }
        }
    }
    QStringList gameLogs;
    QSet<QString> seen;
    for (const QString &base : {home + QStringLiteral("/.steam/steam"),
                                home + QStringLiteral("/.local/share/Steam"),
                                home + QStringLiteral("/.steam/root")}) {
        const QString prefix = base + QStringLiteral("/steamapps/compatdata/2780980/pfx");
        const QString pat = prefix + QStringLiteral("/drive_c/users/*/AppData/Local/LockdownProtocol/Saved/Logs/*.log");
        for (const QString &path : globPaths(pat)) {
            const QString real = realPath(path);
            if (!seen.contains(real)) { seen.insert(real); gameLogs << path; }
        }
        const QString cpat = prefix + QStringLiteral("/drive_c/users/*/AppData/Local/LockdownProtocol/Saved/Crashes/*");
        QStringList crashDirs;
        for (const QString &p : globPaths(cpat)) {
            const QString real = realPath(p);
            if (!crashDirs.contains(real)) crashDirs << real;
        }
        crashDirs.sort();
        QStringList existing;
        for (const QString &p : crashDirs) if (dirExists(p)) existing << p;
        if (!existing.isEmpty()) {
            QString latest = existing.first();
            for (const QString &p : existing)
                if (mtimeSecs(p) > mtimeSecs(latest)) latest = p;
            lines << QStringLiteral("  game crash folder: %1").arg(latest);
            const QStringList names = sortedDirEntries(latest).mid(0, 8);
            if (!names.isEmpty())
                lines << QStringLiteral("    files: %1").arg(names.join(QStringLiteral(", ")));
        }
    }
    if (!gameLogs.isEmpty()) {
        QString latest = gameLogs.first();
        for (const QString &p : gameLogs)
            if (mtimeSecs(p) > mtimeSecs(latest)) latest = p;
        lines << QStringLiteral("  game log (last lines): %1").arg(latest);
        for (const QString &ln : splitLines(tailText(readText(latest), 10)))
            lines << QStringLiteral("    ") + cut(ln, 220);
    } else {
        lines << QStringLiteral("  game log: no LockdownProtocol Saved/Logs file found");
    }
    const QString sflog = readText(home + QStringLiteral("/.cache/sabyos/steam-free.log"));
    if (!sflog.isEmpty()) {
        lines << QStringLiteral("  steam-free.log (last lines):");
        for (const QString &ln : splitLines(tailText(sflog, 10)))
            lines << QStringLiteral("    ") + cut(ln, 220);
    }
    return lines.join(QLatin1Char('\n'));
}

static QString buildReport() {
    QStringList out;
    out << QStringLiteral("sabyOS support report");
    out << QStringLiteral("date: %1").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")));
    QString release = readText(sysPath(QStringLiteral("/etc/sabyos-release")));
    out << QStringLiteral("sabyOS release: %1")
               .arg(release.isEmpty() ? QStringLiteral("unknown") : splitLines(release).value(0));
    out << QStringLiteral("host: %1   user: %2   kernel: %3")
               .arg(QSysInfo::machineHostName())
               .arg(QString::fromLocal8Bit(qgetenv("USER")).isEmpty()
                        ? QString::number(getuid()) : QString::fromLocal8Bit(qgetenv("USER")),
                    QSysInfo::kernelVersion());
    out << QStringLiteral("session: desktop=%1 session=%2")
               .arg(QString::fromLocal8Bit(qgetenv("XDG_CURRENT_DESKTOP")).isEmpty()
                        ? QStringLiteral("?") : QString::fromLocal8Bit(qgetenv("XDG_CURRENT_DESKTOP")),
                    QString::fromLocal8Bit(qgetenv("XDG_SESSION_DESKTOP")).isEmpty()
                        ? QStringLiteral("?") : QString::fromLocal8Bit(qgetenv("XDG_SESSION_DESKTOP")));

    const QString plasmaHelper = whichCmd(QStringLiteral("sabyos-plasma-fix"));
    if (!plasmaHelper.isEmpty()) {
        addSection(out, QStringLiteral("KDE Plasma"), runOut({plasmaHelper, QStringLiteral("report")}, 20000));
    } else {
        addSection(out, QStringLiteral("KDE Plasma"),
                   QStringLiteral("sabyos-plasma-fix is not installed (update is old).\n") +
                       runOut({QStringLiteral("dpkg-query"), QStringLiteral("-W"),
                               QStringLiteral("-f=${Package} ${Version} ${Status}\n"),
                               QStringLiteral("plasma-desktop"), QStringLiteral("plasma-workspace"),
                               QStringLiteral("kwin-x11")}, 10000));
    }
    addSection(out, QStringLiteral("Plasma login"), plasmaLoginSection());
    addSection(out, QStringLiteral("Chrome Remote Desktop"), chromeRemoteSection());
    addSection(out, QStringLiteral("Sessions and recovery boot"), sessionsRecoverySection());
    addSection(out, QStringLiteral("Funkstrap bridge (Froststrap)"), funkstrapSection());
    addSection(out, QStringLiteral("Firefox and downloads"), firefoxSection());
    addSection(out, QStringLiteral("Terminal"), terminalSection());
    const QString tp = whichCmd(QStringLiteral("sabyos-touchpad"));
    if (!tp.isEmpty()) addSection(out, QStringLiteral("Touchpad"), runOut({tp, QStringLiteral("report")}, 30000));
    else addSection(out, QStringLiteral("Touchpad"), QStringLiteral("sabyos-touchpad is not installed (update is old)."));

    QStringList gpu;
    const QString gpuHelper = whichCmd(QStringLiteral("sabyos-gpu-fix"));
    if (!gpuHelper.isEmpty()) gpu << runOut({gpuHelper, QStringLiteral("report")}, 20000);
    else gpu << QStringLiteral("sabyos-gpu-fix is not installed (update is old).");
    {
        const QString c = oneLine(readText(sysPath(QStringLiteral("/etc/sabyos/gpu-driver.conf"))));
        gpu << QStringLiteral("  /etc/sabyos/gpu-driver.conf: %1").arg(c.isEmpty() ? QStringLiteral("missing (stable default)") : c);
        const QString v = oneLine(readText(sysPath(QStringLiteral("/var/lib/sabyos/gpu-vulkan-ok"))));
        gpu << QStringLiteral("  gpu-vulkan-ok: %1").arg(v.isEmpty() ? QStringLiteral("missing") : v);
    }
    const QString glog = readText(sysPath(QStringLiteral("/var/log/sabyos-gpu-fix.log")));
    if (!glog.isEmpty()) {
        gpu << QStringLiteral("  /var/log/sabyos-gpu-fix.log (last lines):");
        for (const QString &ln : splitLines(tailText(glog, 12))) gpu << QStringLiteral("    ") + ln;
    }
    const QString glxinfo = whichCmd(QStringLiteral("glxinfo"));
    if (!glxinfo.isEmpty()) {
        const RunResult r = runFull({glxinfo, QStringLiteral("-B")}, 12000);
        QStringList keep;
        for (const QString &ln : splitLines(r.out))
            if (regexSearch(QStringLiteral("OpenGL renderer|OpenGL version|OpenGL core|direct rendering|Error|failed"), ln, true))
                keep << ln.trimmed();
        if (keep.size() > 6) keep = keep.mid(0, 6);
        const QStringList ol = splitLines(r.out);
        gpu << QStringLiteral("  glxinfo -B: %1")
                   .arg(!keep.isEmpty() ? keep.join(QStringLiteral(" | "))
                                        : (ol.isEmpty() ? QStringLiteral("no output") : cut(ol.first(), 160)));
    }
    const QString vkinfo = whichCmd(QStringLiteral("vulkaninfo"));
    if (!vkinfo.isEmpty()) {
        const RunResult r = runFull({vkinfo, QStringLiteral("--summary")}, 15000);
        QStringList keep;
        for (const QString &ln : splitLines(r.out))
            if (regexSearch(QStringLiteral("deviceName|driverName|deviceType|apiVersion|ERROR"), ln)) keep << ln.trimmed();
        if (keep.size() > 8) keep = keep.mid(0, 8);
        gpu << QStringLiteral("  vulkaninfo summary: %1")
                   .arg(keep.isEmpty() ? QStringLiteral("no output") : keep.join(QStringLiteral(" | ")));
    }
    const QString xrandr = whichCmd(QStringLiteral("xrandr"));
    if (!xrandr.isEmpty()) {
        const RunResult r = runFull({xrandr, QStringLiteral("--query")}, 10000);
        QStringList keep;
        for (const QString &ln : splitLines(r.out))
            if (regexSearch(QStringLiteral(" connected| current |Screen \\d"), ln)) keep << ln.trimmed();
        if (keep.size() > 8) keep = keep.mid(0, 8);
        gpu << QStringLiteral("  xrandr: %1")
                   .arg(keep.isEmpty() ? QStringLiteral("no output") : keep.join(QStringLiteral(" | ")));
    }
    const QString hlog = readText(sysPath(QStringLiteral("/var/log/sabyos-hdmi.log")));
    if (!hlog.isEmpty()) {
        gpu << QStringLiteral("  /var/log/sabyos-hdmi.log (last lines):");
        for (const QString &ln : splitLines(tailText(hlog, 10))) gpu << QStringLiteral("    ") + cut(ln, 200);
    }
    QString fwmarker = readText(sysPath(QStringLiteral("/var/lib/sabyos/amd-firmware-v1")));
    gpu << QStringLiteral("  amd-firmware marker: %1")
               .arg(oneLine(fwmarker).isEmpty()
                        ? QStringLiteral("missing") : oneLine(fwmarker));
    QString ipmarker = readText(sysPath(QStringLiteral("/var/lib/sabyos/amd-ip-firmware-v1")));
    gpu << QStringLiteral("  amd-ip-firmware marker: %1")
               .arg(oneLine(ipmarker).isEmpty()
                        ? QStringLiteral("missing") : oneLine(ipmarker));
    QStringList have;
    for (const char *n : {"picasso_ip_discovery.bin", "raven_ip_discovery.bin", "raven2_ip_discovery.bin"})
        if (fileExists(sysPath(QStringLiteral("/lib/firmware/amdgpu/") + QString::fromLatin1(n))))
            have << QString::fromLatin1(n);
    gpu << QStringLiteral("  AMD IP discovery firmware: %1")
               .arg(have.isEmpty() ? QStringLiteral("missing (picasso/raven/raven2)") : have.join(QStringLiteral(", ")));
    bool regdb = false;
    for (const char *p : {"/lib/firmware/regulatory.db", "/usr/lib/firmware/regulatory.db"})
        if (fileExists(sysPath(QString::fromLatin1(p))) && fileSize(sysPath(QString::fromLatin1(p))) > 0) regdb = true;
    gpu << QStringLiteral("  wireless regulatory.db: %1")
               .arg(regdb ? QStringLiteral("present") : QStringLiteral("missing (install wireless-regdb)"));
    const QString iplog = readText(sysPath(QStringLiteral("/var/lib/sabyos/amd-ip-firmware.log")));
    if (!iplog.isEmpty()) {
        gpu << QStringLiteral("  amd-ip-firmware.log (last lines):");
        for (const QString &ln : splitLines(tailText(iplog, 4))) gpu << QStringLiteral("    ") + cut(ln, 200);
    }
    addSection(out, QStringLiteral("GPU and Vulkan driver"), gpu.join(QLatin1Char('\n')));
    addSection(out, QStringLiteral("Audio"), audioSection());
    addSection(out, QStringLiteral("Plug and Play"), pnpSection());
    addSection(out, QStringLiteral("Ollama and task manager"), ollamaSection());
    addSection(out, QStringLiteral("Memory and swap"), swapSection());
    addSection(out, QStringLiteral("Windows layer (Wine)"), wineSection());
    addSection(out, QStringLiteral("LOCKDOWN Protocol"), lockdownSection());
    addSection(out, QStringLiteral("Bluetooth"), bluetoothSection());
    addSection(out, QStringLiteral("Steam games without Steam"), steamFreeSection());

    QStringList info;
    const QString lspci = whichCmd(QStringLiteral("lspci"));
    if (!lspci.isEmpty()) {
        const QString text = runOut({lspci, QStringLiteral("-nnk")}, 15000);
        for (const QString &block : text.split(QStringLiteral("\n\n"))) {
            if (regexSearch(QStringLiteral("VGA compatible|Display controller|3D controller|Audio device"), block)) {
                const QStringList bl = splitLines(block).mid(0, 5);
                QStringList prefixed;
                for (const QString &ln : bl) prefixed << QStringLiteral("  ") + ln;
                info << prefixed.join(QLatin1Char('\n'));
            }
        }
    }
    const QString mem = readText(sysPath(QStringLiteral("/proc/meminfo")));
    for (const char *key : {"MemTotal", "MemAvailable", "SwapTotal", "SwapFree"}) {
        const QString k = QString::fromLatin1(key);
        const QRegularExpression rx(QStringLiteral("^%1:\\s*(.+)$").arg(k), QRegularExpression::MultilineOption);
        const auto m = rx.match(mem);
        if (m.hasMatch()) info << QStringLiteral("  %1: %2").arg(k, m.captured(1).trimmed());
    }
    {
        const QStringList df = splitLines(runOut({QStringLiteral("df"), QStringLiteral("-h"), QStringLiteral("/")}, 8000));
        info << QStringLiteral("  df /: ") + (df.isEmpty() ? QString() : df.last());
    }
    const QString pkgs = runOut({QStringLiteral("dpkg-query"), QStringLiteral("-W"),
                                 QStringLiteral("-f=${Package} ${Version} ${Status}\n"),
                                 QStringLiteral("mesa-vulkan-drivers"), QStringLiteral("libgl1-mesa-dri"),
                                 QStringLiteral("libdrm2"), QStringLiteral("firmware-amd-graphics"),
                                 QStringLiteral("plasma-desktop"), QStringLiteral("plasma-workspace"),
                                 QStringLiteral("kwin-x11"), QStringLiteral("libpam-systemd"),
                                 QStringLiteral("dbus-user-session"), QStringLiteral("xdg-user-dirs"),
                                 QStringLiteral("locales"), QStringLiteral("lxterminal"),
                                 QStringLiteral("konsole"), QStringLiteral("xserver-xorg-input-libinput"),
                                 QStringLiteral("gnome-software"), QStringLiteral("gnome-software-plugin-flatpak"),
                                 QStringLiteral("flatpak"), QStringLiteral("packagekit"),
                                 QStringLiteral("pipewire"), QStringLiteral("pulseaudio"),
                                 QStringLiteral("wireplumber"), QStringLiteral("firefox-esr")}, 10000);
    if (!pkgs.isEmpty() && !pkgs.startsWith(QStringLiteral("(could not"))) {
        info << QStringLiteral("  packages:");
        for (const QString &ln : splitLines(pkgs)) info << QStringLiteral("    ") + ln;
    }
    const QString audit = whichCmd(QStringLiteral("dpkg")).isEmpty()
                               ? QString()
                               : runOut({QStringLiteral("dpkg"), QStringLiteral("--audit")}, 15000);
    info << QStringLiteral("  dpkg --audit: %1").arg(audit.isEmpty() ? QStringLiteral("clean") : audit);
    if (!whichCmd(QStringLiteral("systemctl")).isEmpty()) {
        QString failed = runOut({QStringLiteral("systemctl"), QStringLiteral("--failed"),
                                       QStringLiteral("--no-legend"), QStringLiteral("--plain")}, 10000);
        info << QStringLiteral("  failed systemd units: %1")
                    .arg(cut(oneLine(failed), 300).isEmpty()
                             ? QStringLiteral("none") : cut(oneLine(failed), 300));
    }
    addSection(out, QStringLiteral("System"), info.join(QLatin1Char('\n')));

    QStringList store;
    if (!whichCmd(QStringLiteral("systemctl")).isEmpty()) {
        const QString a = runOut({QStringLiteral("systemctl"), QStringLiteral("is-active"),
                                  QStringLiteral("packagekit.service")}, 8000);
        store << QStringLiteral("  packagekit.service: %1").arg(a.isEmpty() ? QStringLiteral("unknown") : a);
    }
    if (!whichCmd(QStringLiteral("flatpak")).isEmpty()) {
        const QString fr = runOut({QStringLiteral("flatpak"), QStringLiteral("remotes")}, 10000);
        store << QStringLiteral("  flatpak remotes: %1")
                     .arg(!fr.isEmpty() && !fr.startsWith(QStringLiteral("(could not"))
                              ? splitLines(fr).mid(0, 6).join(QStringLiteral(" | "))
                              : (fr.isEmpty() ? QStringLiteral("none") : fr));
    } else {
        store << QStringLiteral("  flatpak: not installed");
    }
    QStringList tmps;
    for (const QString &n : sortedDirEntries(sysPath(QStringLiteral("/etc/apt/apt.conf.d"))))
        if (n.endsWith(QStringLiteral(".sabyos-tmp"))) tmps << n;
    store << QStringLiteral("  stale apt temp files: %1")
                 .arg(tmps.isEmpty() ? QStringLiteral("none") : tmps.join(QStringLiteral(", ")));
    if (!whichCmd(QStringLiteral("locale")).isEmpty()) {
        const QString locout = runOut({QStringLiteral("locale")}, 8000);
        QStringList parts;
        for (const QString &ln : splitLines(locout).mid(0, 5))
            parts << ln.trimmed().replace(QRegularExpression(QStringLiteral("\\s+")), QStringLiteral(" "));
        store << QStringLiteral("  locale: %1")
                     .arg(!locout.isEmpty() && !locout.startsWith(QStringLiteral("(could not"))
                              ? parts.join(QStringLiteral(" | ")) : (locout.isEmpty() ? QStringLiteral("?") : locout));
    }
    QString defLocale = oneLine(readText(sysPath(QStringLiteral("/etc/default/locale"))));
    store << QStringLiteral("  /etc/default/locale: %1")
                 .arg(defLocale.isEmpty() ? QStringLiteral("missing") : defLocale);
    addSection(out, QStringLiteral("App stores, updates and locale"), store.join(QLatin1Char('\n')));

    QString kernelLog, kernelSource;
    if (!whichCmd(QStringLiteral("dmesg")).isEmpty()) {
        const RunResult r = runFull({QStringLiteral("dmesg")}, 10000);
        if (r.rc == 0 && !r.out.isEmpty()) { kernelLog = r.out; kernelSource = QStringLiteral("dmesg"); }
    }
    if (kernelLog.isEmpty() && !whichCmd(QStringLiteral("journalctl")).isEmpty()) {
        const RunResult r = runFull({QStringLiteral("journalctl"), QStringLiteral("-k"), QStringLiteral("-b"),
                                     QStringLiteral("--no-pager"), QStringLiteral("-n"), QStringLiteral("3000")}, 15000);
        if (r.rc == 0 && !r.out.isEmpty()) { kernelLog = r.out; kernelSource = QStringLiteral("journalctl -k"); }
    }
    if (kernelLog.isEmpty()) {
        const QString text = readText(sysPath(QStringLiteral("/var/log/kern.log")), 400000);
        if (!text.isEmpty()) { kernelLog = text; kernelSource = QStringLiteral("/var/log/kern.log"); }
    }
    if (!kernelLog.isEmpty()) {
        QStringList hits;
        for (const QString &ln : splitLines(kernelLog))
            if (regexSearch(QStringLiteral("amdgpu|gpu reset|ring |vulkan|snd_hda|snd_|hdaudio|firmware|segfault|startplasma|kwin|i2c|hid|touchpad|elan|rtw88|oom|killed process"), ln, true))
                hits << ln;
        const QStringList lastHits = hits.mid(std::max(0, int(hits.size()) - 30));
        addSection(out, QStringLiteral("Kernel log (graphics, audio, touchpad, network)"),
                   QStringLiteral("source: %1\n%2").arg(kernelSource,
                                                       lastHits.isEmpty() ? QStringLiteral("(no matching lines)")
                                                                          : lastHits.join(QLatin1Char('\n'))));
    } else {
        addSection(out, QStringLiteral("Kernel log (graphics, audio, touchpad, network)"),
                   QStringLiteral("The kernel log is not readable by this user."));
    }
    out << QString();
    out << QStringLiteral("End of report.");
    return out.join(QLatin1Char('\n'));
}

static QString saveReport(const QString &text, const QString &pathIn = QString()) {
    QString path = pathIn;
    if (path.isEmpty()) path = homeDir() + QStringLiteral("/sabyos-report.txt");
    const QString dir = QFileInfo(path).absolutePath();
    if (!QDir().mkpath(dir)) {
        QTextStream(stderr) << "Could not save " << path << ": cannot make folder\n";
        return QString();
    }
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        QTextStream(stderr) << "Could not save " << path << ": " << f.errorString() << "\n";
        return QString();
    }
    f.write(text.toUtf8());
    f.write("\n");
    f.close();
    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                    QFileDevice::ReadGroup | QFileDevice::ReadOther);
    return path;
}

static const char *STYLE = R"QSS(
* { font-family: "Ubuntu", "DejaVu Sans", sans-serif; font-size: 10pt; }
QWidget#root { background: @bg; }
QLabel#title { font-size: 16pt; font-weight: 700; color: @text_bright; }
QLabel#sub { color: @text_sub; }
QTextEdit {
    background: @log_bg; color: @log_text; border: 1px solid @card_border;
    border-radius: 0px; font-family: "DejaVu Sans Mono", monospace; font-size: 9.5pt;
}
QPushButton {
    background: @button_bg; color: @text; border: 1px solid @border_soft;
    border-radius: 0px; padding: 7px 18px;
}
QPushButton:hover { background: @button_hover; border-color: @accent; }
QPushButton#primary {
    background: @accent; color: @accent_text; border: 1px solid @accent;
    font-weight: 600;
}
QPushButton#primary:hover { background: @accent_hover; }
)QSS";

static int runGui(const QString &screenshot) {
    QWidget win;
    win.setObjectName(QStringLiteral("root"));
    win.setWindowTitle(TITLE);
    win.setMinimumSize(860, 620);
    win.setStyleSheet(gTheme.qss(QString::fromLatin1(STYLE)));
    auto *layout = new QVBoxLayout(&win);
    layout->setContentsMargins(22, 18, 22, 18);
    layout->setSpacing(12);

    auto *title = new QLabel(QStringLiteral("sabyOS Report"), &win);
    title->setObjectName(QStringLiteral("title"));
    layout->addWidget(title);
    auto *sub = new QLabel(QStringLiteral("This report helps find problems with KDE Plasma, Firefox, "
                                         "audio, the terminal, the touchpad, the GPU driver and Ollama. It has no passwords. "
                                         "Click Save and send the file."), &win);
    sub->setObjectName(QStringLiteral("sub"));
    sub->setWordWrap(true);
    layout->addWidget(sub);

    auto *editor = new QTextEdit(&win);
    editor->setReadOnly(true);
    layout->addWidget(editor, 1);

    auto *status = new QLabel(QString(), &win);
    status->setObjectName(QStringLiteral("sub"));
    layout->addWidget(status);

    auto *buttons = new QHBoxLayout();
    auto *saveBtn = new QPushButton(QStringLiteral("Save report..."), &win);
    saveBtn->setObjectName(QStringLiteral("primary"));
    buttons->addWidget(saveBtn);
    auto *copyBtn = new QPushButton(QStringLiteral("Copy report"), &win);
    buttons->addWidget(copyBtn);
    auto *refreshBtn = new QPushButton(QStringLiteral("Refresh"), &win);
    buttons->addWidget(refreshBtn);
    buttons->addStretch(1);
    auto *closeBtn = new QPushButton(QStringLiteral("Close"), &win);
    buttons->addWidget(closeBtn);
    layout->addLayout(buttons);

    auto refresh = [&]() {
        status->setText(QStringLiteral("Collecting data..."));
        QApplication::processEvents();
        editor->setPlainText(buildReport());
        status->setText(QStringLiteral("Report ready."));
    };
    QObject::connect(saveBtn, &QPushButton::clicked, &win, [&]() {
        const QString def = homeDir() + QStringLiteral("/sabyos-report.txt");
        const QString path = QFileDialog::getSaveFileName(&win, QStringLiteral("Save sabyOS report"), def,
                                                          QStringLiteral("Text files (*.txt);;All files (*)"),
                                                          nullptr, QFileDialog::DontUseNativeDialog);
        if (path.isEmpty()) return;
        const QString written = saveReport(editor->toPlainText(), path);
        if (!written.isEmpty()) status->setText(QStringLiteral("Saved to %1").arg(written));
    });
    QObject::connect(copyBtn, &QPushButton::clicked, &win, [&]() {
        QApplication::clipboard()->setText(editor->toPlainText());
        status->setText(QStringLiteral("Report copied to the clipboard."));
    });
    QObject::connect(refreshBtn, &QPushButton::clicked, &win, refresh);
    QObject::connect(closeBtn, &QPushButton::clicked, &win, &QWidget::close);

    win.show();
    refresh();
    if (!screenshot.isEmpty()) {
        QTimer::singleShot(500, &win, [&]() {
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
    QStringList rawArgs;
    for (int i = 1; i < argc; ++i) rawArgs << QString::fromLocal8Bit(argv[i]);
    const bool wantText = rawArgs.contains(QStringLiteral("--text"));
    if (rawArgs.contains(QStringLiteral("--help")) || rawArgs.contains(QStringLiteral("-h"))) {
        QTextStream out(stdout);
        out << "sabyOS Report: save a support report without using a terminal.\n\n"
               "Usage:\n"
               "  sabyos-report            Open the report window (Start menu > sabyOS Report).\n"
               "  sabyos-report --text     Print the report.\n"
               "  sabyos-report --save [FILE]  Save the report to ~/sabyos-report.txt (or FILE).\n"
               "  sabyos-report --screenshot FILE  Save a picture of the window.\n";
        return 0;
    }
    const int saveIdx = rawArgs.indexOf(QStringLiteral("--save"));
    const bool wantSave = saveIdx >= 0;
    QString savePath;
    if (wantSave && saveIdx + 1 < rawArgs.size() && !rawArgs.at(saveIdx + 1).startsWith('-'))
        savePath = rawArgs.at(saveIdx + 1);
    const int shotIdx = rawArgs.indexOf(QStringLiteral("--screenshot"));
    const QString shot = (shotIdx >= 0 && shotIdx + 1 < rawArgs.size()) ? rawArgs.at(shotIdx + 1) : QString();
    const bool hasDisplay = !qEnvironmentVariableIsEmpty("DISPLAY") ||
                            !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") ||
                            !qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM");
    if (wantText) {
        QTextStream out(stdout);
        out << buildReport() << "\n";
        return 0;
    }
    if (wantSave) {
        const QString path = saveReport(buildReport(), savePath);
        if (path.isEmpty()) return 1;
        QTextStream out(stdout);
        out << path << "\n";
        return 0;
    }
    if (!shot.isEmpty() || hasDisplay) {
        QApplication app(argc, argv);
        app.setApplicationName(TITLE);
        gTheme = Theme::load();
        return runGui(shot);
    }
    // No display: print the report instead of failing.
    QTextStream out(stdout);
    out << buildReport() << "\n";
    return 0;
}

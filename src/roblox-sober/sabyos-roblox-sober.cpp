// sabyOS Roblox on Wine through Sober - C++17 (no Python).
// Hotfix 60, 61, 66: replaces RobloxPlayerBeta.exe with the Sober shim in
// every Wine profile, patches Funkstrap.exe so it does not wait 15 seconds for
// a log file, starts Sober and keeps the shim and Funkstrap bridge ready.
#include <QtCore>
#include <glob.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <pwd.h>
#include <cerrno>
#include <cstring>
#include <cmath>
#include <vector>

static const QString SHIM_DEFAULT = QStringLiteral("/usr/share/sabyos/roblox-sober-shim.exe");
static const QString BRIDGE = QStringLiteral("/usr/local/bin/sabyos-funkstrap-bridge");
static const QString SOBER_ID = QStringLiteral("org.vinegarhq.Sober");

static QString homeDir() {
    const QString env = QString::fromLocal8Bit(qgetenv("SABYOS_ROBLOX_SOBER_HOME")).trimmed();
    if (!env.isEmpty()) return env;
    const QString h = QString::fromLocal8Bit(qgetenv("HOME")).trimmed();
    if (!h.isEmpty()) return h;
    struct passwd *pw = getpwuid(getuid());
    return pw && pw->pw_dir ? QString::fromLocal8Bit(pw->pw_dir) : QStringLiteral("/tmp");
}
static QString shimPath() {
    const QString env = QString::fromLocal8Bit(qgetenv("SABYOS_ROBLOX_SOBER_SHIM")).trimmed();
    return env.isEmpty() ? SHIM_DEFAULT : env;
}
static QString cacheDir() { return homeDir() + QStringLiteral("/.cache/sabyos"); }
static QString logPath() { return cacheDir() + QStringLiteral("/roblox-sober.log"); }
static QString lockPath() { return cacheDir() + QStringLiteral("/roblox-sober.lock"); }

static void logLine(const QString &message) {
    QDir().mkpath(cacheDir());
    const QString path = logPath();
    struct stat st;
    if (::stat(QFile::encodeName(path).constData(), &st) == 0 && st.st_size > 131072)
        ::rename(QFile::encodeName(path).constData(), QFile::encodeName(path + ".1").constData());
    QFile f(path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Append)) {
        f.write((QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
                 + QLatin1Char(' ') + message + QLatin1Char('\n')).toUtf8());
        f.close();
    }
}

static QStringList globPaths(const QString &pattern) {
    QStringList out;
    glob_t g;
    std::memset(&g, 0, sizeof(g));
    const QByteArray pat = QFile::encodeName(pattern);
    if (::glob(pat.constData(), 0, nullptr, &g) == 0) {
        for (size_t i = 0; i < g.gl_pathc; ++i) out.append(QFile::decodeName(g.gl_pathv[i]));
        ::globfree(&g);
    }
    out.sort();
    return out;
}

static QStringList winePrefixes() {
    const QString home = homeDir();
    QStringList found;
    for (const QString &path : globPaths(home + QStringLiteral("/.wine"))) {
        if (QFileInfo(path).isDir() && !found.contains(path)) found.append(path);
    }
    for (const QString &path : globPaths(home + QStringLiteral("/.wine*"))) {
        if (QFileInfo(path).isDir() && !found.contains(path)) found.append(path);
    }
    return found;
}

static QStringList localDirs() {
    QStringList found;
    for (const QString &prefix : winePrefixes()) {
        for (const QString &path : globPaths(prefix + QStringLiteral("/drive_c/users/*/AppData/Local"))) {
            if (QFileInfo(path).isDir() && !found.contains(path)) found.append(path);
        }
    }
    return found;
}

static QStringList robloxTargets() {
    QStringList targets;
    for (const QString &local : localDirs()) {
        for (const QString &path : globPaths(local + QStringLiteral("/Versions/*/RobloxPlayerBeta.exe"))) {
            if (QFileInfo(path).isFile() && !targets.contains(path)) targets.append(path);
        }
        for (const QString &path : globPaths(local + QStringLiteral("/*/Versions/*/RobloxPlayerBeta.exe"))) {
            if (QFileInfo(path).isFile() && !targets.contains(path)) targets.append(path);
        }
    }
    return targets;
}

static QByteArray readBytes(const QString &path, qint64 limit = 8 * 1024 * 1024) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return QByteArray();
    const QByteArray data = f.read(limit);
    f.close();
    return data;
}

static qint64 mtimeNs(const struct stat &st) {
    return (qint64)st.st_mtim.tv_sec * 1000000000LL + st.st_mtim.tv_nsec;
}

// Funkstrap.exe IL patch (Bootstrapper::StartRoblox in Bloxstrap.dll):
//   ldc.r8 15.0; call TimeSpan.FromSeconds; callvirt WaitOne; pop;
//   ldloc.0; ldfld logFileName; call String.IsNullOrEmpty; brfalse.s
// Set the wait to 0.25 and replace the 11-byte load/fld/call with
// "ldc.i4.0; nop x10" so the error branch is always skipped.
static const QByteArray FUNK_WAIT = QByteArray("\x00\x00\x00\x00\x00\x00\xd0\x3f", 8);
static const QByteArray FUNK_NO_CALL = QByteArray("\x16\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00", 11);

struct FunkMatch { int waitStart = 0; int seqStart = 0; };

static QVector<FunkMatch> funkMatches(const QByteArray &d) {
    QVector<FunkMatch> out;
    for (int i = 0; i + 33 <= d.size(); ++i) {
        const unsigned char *p = (const unsigned char *)d.constData();
        if (p[i] == 0x23 && p[i + 9] == 0x28 && p[i + 14] == 0x6f
            && p[i + 19] == 0x26 && p[i + 31] == 0x2c) {
            FunkMatch m;
            m.waitStart = i + 1;
            m.seqStart = i + 20;
            out.append(m);
        }
    }
    return out;
}

static QString funkClassify(const QByteArray &data, QByteArray *patched = nullptr) {
    const QVector<FunkMatch> matches = funkMatches(data);
    if (matches.size() != 1) return QStringLiteral("unknown");
    const FunkMatch &m = matches.first();
    const QByteArray wait = data.mid(m.waitStart, 8);
    const QByteArray seq = data.mid(m.seqStart, 11);
    if (wait == FUNK_WAIT && seq == FUNK_NO_CALL) return QStringLiteral("patched");
    bool ok = false;
    const double waitValue = *(const double *)wait.constData();
    Q_UNUSED(ok);
    if (wait.size() == 8 && waitValue == 15.0 && seq.size() == 11
        && (unsigned char)seq.at(0) == 0x06 && (unsigned char)seq.at(1) == 0x7b
        && (unsigned char)seq.at(6) == 0x28) {
        if (patched) {
            QByteArray out = data;
            std::memcpy(out.data() + m.waitStart, FUNK_WAIT.constData(), 8);
            std::memcpy(out.data() + m.seqStart, FUNK_NO_CALL.constData(), 11);
            *patched = out;
        }
        return QStringLiteral("patch");
    }
    return QStringLiteral("unknown");
}

static QStringList funkstrapExes() {
    QStringList found;
    const QString opt = QStringLiteral("/opt/sabyos-community/funkstrap/Funkstrap.exe");
    if (QFileInfo(opt).isFile()) found.append(opt);
    for (const QString &local : localDirs()) {
        for (const QString &cand : QStringList{local + QStringLiteral("/Funkstrap/Funkstrap.exe"),
                                               local + QStringLiteral("/Programs/Funkstrap/Funkstrap.exe")}) {
            if (QFileInfo(cand).isFile() && !found.contains(cand)) found.append(cand);
        }
    }
    return found;
}

static QHash<QString, QPair<qint64, qint64>> gFunkCache;

static int patchFunkstrapFile(const QString &path, bool quiet = false) {
    struct stat st;
    if (::stat(QFile::encodeName(path).constData(), &st) != 0) return 0;
    const QPair<qint64, qint64> key(mtimeNs(st), (qint64)st.st_size);
    if (gFunkCache.value(path) == key) return 0;
    const QByteArray data = readBytes(path, 256 * 1024 * 1024);
    if (data.isEmpty()) {
        gFunkCache.insert(path, key);
        return 0;
    }
    QByteArray patched;
    const QString state = funkClassify(data, &patched);
    bool did = false;
    if (state == QLatin1String("patch")) {
        const QString orig = path + QStringLiteral(".sabyos-orig");
        if (!QFile::exists(orig)) {
            if (!QFile::copy(path, orig)) {
                // best effort; keep going if a copy failed
            } else {
                ::chmod(QFile::encodeName(orig).constData(), st.st_mode & 07777);
                struct timespec times[2] = {st.st_atim, st.st_mtim};
                ::utimensat(AT_FDCWD, QFile::encodeName(orig).constData(), times, 0);
            }
        }
        const QString tmp = path + QStringLiteral(".sabyos-tmp");
        {
            QFile f(tmp);
            if (f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(patched) == patched.size()) {
                f.close();
                ::chmod(QFile::encodeName(tmp).constData(), st.st_mode & 07777);
                if (::rename(QFile::encodeName(tmp).constData(), QFile::encodeName(path).constData()) == 0) {
                    struct timespec times[2] = {st.st_atim, st.st_mtim};
                    ::utimensat(AT_FDCWD, QFile::encodeName(path).constData(), times, 0);
                    logLine(QStringLiteral("Funkstrap log-wait patch installed: %1").arg(path));
                    did = true;
                } else {
                    QFile::remove(tmp);
                    if (!quiet)
                        logLine(QStringLiteral("Funkstrap patch skipped %1: %2")
                                .arg(path, QString::fromLocal8Bit(strerror(errno))));
                }
            } else {
                f.close();
                QFile::remove(tmp);
                if (!quiet)
                    logLine(QStringLiteral("Funkstrap patch skipped %1: cannot write temporary file").arg(path));
            }
        }
    } else if (state == QLatin1String("unknown") && !quiet) {
        logLine(QStringLiteral("Funkstrap build not patched (unknown layout): %1").arg(path));
    }
    struct stat st2;
    if (::stat(QFile::encodeName(path).constData(), &st2) == 0)
        gFunkCache.insert(path, QPair<qint64, qint64>(mtimeNs(st2), (qint64)st2.st_size));
    else
        gFunkCache.insert(path, key);
    return did ? 1 : 0;
}

static int patchFunkstraps(bool quiet = false) {
    int patched = 0;
    for (const QString &exe : funkstrapExes()) patched += patchFunkstrapFile(exe, quiet);
    return patched;
}

static QPair<int, int> ensureShim(bool quiet = false) {
    const QString shimFile = shimPath();
    const QByteArray shim = readBytes(shimFile);
    if (shim.isEmpty() || !shim.startsWith("MZ")) {
        if (!quiet)
            fprintf(stderr, "The Roblox shim is missing: %s\n", shimFile.toLocal8Bit().constData());
        return {0, 0};
    }
    for (const QString &local : localDirs()) QDir().mkpath(local + QStringLiteral("/Roblox/logs"));
    int replaced = 0;
    const QStringList targets = robloxTargets();
    for (const QString &target : targets) {
        struct stat tst;
        if (::stat(QFile::encodeName(target).constData(), &tst) == 0
            && (qint64)tst.st_size == (qint64)shim.size() && readBytes(target) == shim)
            continue;
        const QString orig = target + QStringLiteral(".sabyos-orig");
        if (::rename(QFile::encodeName(target).constData(), QFile::encodeName(orig).constData()) != 0) {
            if (!QFile::copy(target, orig)) { /* keep original when backup fails */ }
        }
        const QString tmp = target + QStringLiteral(".sabyos-tmp");
        bool ok = false;
        {
            QFile f(tmp);
            if (f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(shim) == shim.size()) {
                f.close();
                ::chmod(QFile::encodeName(tmp).constData(), 0644);
                ok = ::rename(QFile::encodeName(tmp).constData(), QFile::encodeName(target).constData()) == 0;
            } else {
                f.close();
            }
        }
        if (!ok) {
            const int err = errno;
            QFile::remove(tmp);
            if (!QFileInfo::exists(target) && QFileInfo(orig).isFile())
                ::rename(QFile::encodeName(orig).constData(), QFile::encodeName(target).constData());
            if (!quiet)
                fprintf(stderr, "Could not replace %s: %s\n", target.toLocal8Bit().constData(),
                        strerror(err));
            continue;
        }
        ++replaced;
        logLine(QStringLiteral("shim installed: %1").arg(target));
    }
    patchFunkstraps(quiet);
    return {replaced, targets.size()};
}

// ---------------------------------------------------------------------------
// Process helpers
// ---------------------------------------------------------------------------
static int runSync(const QStringList &argv, int timeoutMs) {
    if (argv.isEmpty()) return 1;
    const pid_t pid = ::fork();
    if (pid < 0) return 1;
    if (pid == 0) {
        const int devnull = ::open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            ::dup2(devnull, 0);
            ::dup2(devnull, 1);
            ::dup2(devnull, 2);
            if (devnull > 2) ::close(devnull);
        }
        QList<QByteArray> args;
        for (const QString &a : argv) args.append(a.toLocal8Bit());
        QVector<char *> cargv;
        for (QByteArray &a : args) cargv.append(a.data());
        cargv.append(nullptr);
        ::execvp(cargv[0], cargv.data());
        ::_exit(127);
    }
    const qint64 deadline = QDateTime::currentMSecsSinceEpoch() + timeoutMs;
    int status = 0;
    while (true) {
        const pid_t r = ::waitpid(pid, &status, WNOHANG);
        if (r == pid) break;
        if (r < 0) return 1;
        if (QDateTime::currentMSecsSinceEpoch() >= deadline) {
            ::kill(pid, SIGTERM);
            usleep(100000);
            if (::waitpid(pid, &status, WNOHANG) == 0) {
                ::kill(pid, SIGKILL);
                ::waitpid(pid, &status, 0);
            }
            return -1;
        }
        usleep(50000);
    }
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    return 1;
}

static bool spawnDetached(const QStringList &argv, const QString &cwd = QString(),
                          bool appendLog = false) {
    if (argv.isEmpty()) return false;
    const pid_t pid = ::fork();
    if (pid < 0) return false;
    if (pid == 0) {
        ::setsid();
        const pid_t pid2 = ::fork();
        if (pid2 < 0) ::_exit(127);
        if (pid2 > 0) ::_exit(0);
        if (!cwd.isEmpty()) ::chdir(QFile::encodeName(cwd).constData());
        const int in = ::open("/dev/null", O_RDONLY);
        if (in >= 0) { ::dup2(in, 0); if (in > 2) ::close(in); }
        int out = -1;
        if (appendLog) out = ::open(QFile::encodeName(logPath()).constData(),
                                    O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (out < 0) out = ::open("/dev/null", O_WRONLY);
        if (out >= 0) {
            ::dup2(out, 1);
            ::dup2(out, 2);
            if (out > 2) ::close(out);
        }
        QList<QByteArray> args;
        for (const QString &a : argv) args.append(a.toLocal8Bit());
        QVector<char *> cargv;
        for (QByteArray &a : args) cargv.append(a.data());
        cargv.append(nullptr);
        ::execvp(cargv[0], cargv.data());
        ::_exit(127);
    }
    int status = 0;
    ::waitpid(pid, &status, 0);
    return true;
}

static bool bridgeRunning() {
    return runSync({QStringLiteral("pgrep"), QStringLiteral("-u"), QString::number(getuid()),
                    QStringLiteral("-f"), QStringLiteral("sabyos-funkstrap-bridge --daemon")}, 5000) == 0;
}

static void startBridge() {
    if (!QFileInfo(BRIDGE).isExecutable()) return;
    runSync({BRIDGE, QStringLiteral("--write-identity"), QStringLiteral("--quiet")}, 15000);
    if (!bridgeRunning())
        spawnDetached({BRIDGE, QStringLiteral("--daemon"), QStringLiteral("--background")});
}

static QStringList shlexSplit(const QString &text) {
    QStringList out;
    QString cur;
    bool inSingle = false, inDouble = false, have = false;
    for (int i = 0; i < text.size(); ++i) {
        const QChar c = text.at(i);
        if (inSingle) {
            if (c == QLatin1Char('\'')) inSingle = false;
            else cur += c;
            have = true;
        } else if (inDouble) {
            if (c == QLatin1Char('"')) inDouble = false;
            else if (c == QLatin1Char('\\') && i + 1 < text.size()) cur += text.at(++i);
            else cur += c;
            have = true;
        } else if (c == QLatin1Char('\'')) { inSingle = true; have = true; }
        else if (c == QLatin1Char('"')) { inDouble = true; have = true; }
        else if (c == QLatin1Char('\\') && i + 1 < text.size()) { cur += text.at(++i); have = true; }
        else if (c.isSpace()) {
            if (have) { out.append(cur); cur.clear(); have = false; }
        } else { cur += c; have = true; }
    }
    if (have) out.append(cur);
    return out;
}

static QStringList soberCommand() {
    const QString override = QString::fromLocal8Bit(qgetenv("SABYOS_ROBLOX_SOBER_CMD"));
    if (!override.isEmpty()) return shlexSplit(override);
    const QString flatpak = QStandardPaths::findExecutable(QStringLiteral("flatpak"));
    if (flatpak.isEmpty()) return {};
    if (runSync({flatpak, QStringLiteral("info"), SOBER_ID}, 15000) != 0) return {};
    return {flatpak, QStringLiteral("run"), SOBER_ID};
}

static void showError(const QString &message) {
    const QString kdialog = QStandardPaths::findExecutable(QStringLiteral("kdialog"));
    if (kdialog.isEmpty()) return;
    spawnDetached({kdialog, QStringLiteral("--title"), QStringLiteral("Roblox"),
                   QStringLiteral("--error"), message});
}

static bool installSober() {
    const QString helper = QStringLiteral("/usr/local/bin/sabyos-store-helper");
    if (!QFileInfo(helper).isExecutable()) return false;
    const QString pkexec = QStandardPaths::findExecutable(QStringLiteral("pkexec"));
    if (!pkexec.isEmpty()) {
        logLine(QStringLiteral("launch: installing Sober (Flatpak %1) with the store helper").arg(SOBER_ID));
        return runSync({pkexec, helper, QStringLiteral("flatpak"), SOBER_ID}, 900000) == 0;
    }
    const QString sudo = QStandardPaths::findExecutable(QStringLiteral("sudo"));
    if (!sudo.isEmpty()) {
        logLine(QStringLiteral("launch: installing Sober (Flatpak %1) without a password prompt").arg(SOBER_ID));
        return runSync({sudo, QStringLiteral("-n"), helper, QStringLiteral("flatpak"), SOBER_ID}, 900000) == 0;
    }
    return false;
}

static int launchSober() {
    ensureShim(true);
    startBridge();
    QStringList cmd = soberCommand();
    if (cmd.isEmpty()) {
        logLine(QStringLiteral("launch: Sober (Flatpak %1) is not installed").arg(SOBER_ID));
        if (installSober()) cmd = soberCommand();
    }
    if (cmd.isEmpty()) {
        logLine(QStringLiteral("launch: Sober (Flatpak %1) is still not installed").arg(SOBER_ID));
        showError(QStringLiteral("Roblox needs Sober (the Linux Roblox runtime).\n\n"
                                 "Open sabyOS Store > Community and install "
                                 "\"Roblox (Sober, Linux runtime)\", then try again."));
        return 1;
    }
    QDir().mkpath(cacheDir());
    if (!spawnDetached(cmd, homeDir(), true)) {
        logLine(QStringLiteral("launch failed: could not start process"));
        return 1;
    }
    logLine(QStringLiteral("launch: started %1").arg(cmd.join(' ')));
    return 0;
}

static int watchShim() {
    QDir().mkpath(cacheDir());
    const int fd = ::open(QFile::encodeName(lockPath()).constData(), O_WRONLY | O_CREAT, 0644);
    if (fd < 0) return 0;
    if (::flock(fd, LOCK_EX | LOCK_NB) != 0) { ::close(fd); return 0; }
    while (true) {
        ensureShim(true);
        usleep(100000);
    }
    return 0;
}

static QString statusText() {
    const QString shim = shimPath();
    const bool shimOk = QFileInfo(shim).isFile();
    const QStringList targets = robloxTargets();
    const QByteArray shimBytes = shimOk ? readBytes(shim) : QByteArray();
    int shimmed = 0, backups = 0;
    for (const QString &target : targets) {
        if (!shimBytes.isEmpty() && readBytes(target) == shimBytes) ++shimmed;
        if (QFileInfo(target + QStringLiteral(".sabyos-orig")).isFile()) ++backups;
    }
    const QStringList prefixes = winePrefixes();
    const QStringList funkExes = funkstrapExes();
    int funkPatched = 0;
    for (const QString &exe : funkExes) {
        const QByteArray data = readBytes(exe, 256 * 1024 * 1024);
        if (!data.isEmpty() && funkClassify(data) == QLatin1String("patched")) ++funkPatched;
    }
    const QString flatpak = QStandardPaths::findExecutable(QStringLiteral("flatpak"));
    QString sober = QStringLiteral("flatpak is missing");
    if (!flatpak.isEmpty()) {
        const int rc = runSync({flatpak, QStringLiteral("info"), SOBER_ID}, 10000);
        sober = rc == 0 ? QStringLiteral("installed") : QStringLiteral("not installed");
    }
    const bool running = bridgeRunning();
    QStringList lines;
    lines << QStringLiteral("Roblox on Wine through Sober");
    lines << QStringLiteral("  shim: %1 (%2)").arg(shim, shimOk
              ? QStringLiteral("%1 bytes, present").arg(shimBytes.size())
              : QStringLiteral("missing"));
    lines << QStringLiteral("  Wine profiles: %1 | RobloxPlayerBeta.exe: %2 | replaced by shim: %3 | real backups: %4")
             .arg(prefixes.size()).arg(targets.size()).arg(shimmed).arg(backups);
    lines << QStringLiteral("  Funkstrap.exe: %1 | log-wait patched: %2").arg(funkExes.size()).arg(funkPatched);
    lines << QStringLiteral("  Sober (Flatpak %1): %2").arg(SOBER_ID, sober);
    lines << QStringLiteral("  watcher: %1").arg(running ? QStringLiteral("running") : QStringLiteral("not running"));
    QStringList tail;
    QFile lf(logPath());
    if (lf.open(QIODevice::ReadOnly)) {
        QString text = QString::fromUtf8(lf.readAll());
        lf.close();
        if (text.size() > 2000) text = text.right(2000);
        tail = text.split('\n');
        while (!tail.isEmpty() && tail.last().isEmpty()) tail.removeLast();
        // Python splitlines() also splits on \r etc.; \n is enough for our log.
        if (tail.size() > 6) tail = tail.mid(tail.size() - 6);
    }
    if (!tail.isEmpty()) {
        lines << QStringLiteral("  roblox-sober.log (last lines):");
        for (const QString &ln : tail) lines << QStringLiteral("    ") + ln.left(220);
    }
    return lines.join('\n');
}

static QString docText() {
    return QStringLiteral(
        "sabyOS Roblox on Wine through Sober (Hotfix 60, 61, 66).\n\n"
        "Funkstrap (Windows, Wine) starts RobloxPlayerBeta.exe and waits 15 seconds\n"
        "for a NEW *.log file in %LOCALAPPDATA%\\Roblox\\logs. Roblox Player\n"
        "cannot run under Wine (Roblox Hyperion anti-cheat stops it), so Funkstrap\n"
        "showed \"Roblox failed to launch.\".\n\n"
        "This helper puts a small Windows shim (roblox-sober-shim.exe) in place of\n"
        "every RobloxPlayerBeta.exe in every Wine profile. The real file is kept as\n"
        "RobloxPlayerBeta.exe.sabyos-orig. The shim writes\n"
        "  %LOCALAPPDATA%\\Roblox\\logs\\sabyos-sober-<pid>.log\n"
        "and starts \"sabyos-roblox-sober launch\" with Wine's start.exe /unix.\n"
        "launch starts Sober (Flatpak org.vinegarhq.Sober), the Linux Roblox runtime,\n"
        "so the Funkstrap Play button starts real Roblox. sabyos-funkstrap-bridge\n"
        "still controls the Roblox window.\n\n"
        "This helper also patches Funkstrap.exe (backup Funkstrap.exe.sabyos-orig):\n"
        "the 15 second wait becomes 0.25 seconds and the error branch is skipped.\n\n"
        "Usage:\n"
        "  sabyos-roblox-sober ensure [--quiet]   replace real RobloxPlayerBeta.exe\n"
        "  sabyos-roblox-sober watch              repeat it (autostart, after updates)\n"
        "  sabyos-roblox-sober launch             start Sober (called by the shim)\n"
        "  sabyos-roblox-sober patch [FILE...]    patch Funkstrap.exe (or all found)\n"
        "  sabyos-roblox-sober status             show the shim state\n");
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QStringList args;
    for (int i = 1; i < argc; ++i) args.append(QString::fromLocal8Bit(argv[i]));
    if (args.isEmpty() || args.first() == QLatin1String("-h") || args.first() == QLatin1String("--help")
        || args.first() == QLatin1String("help")) {
        QTextStream(stdout) << docText();
        return 0;
    }
    const QString cmd = args.first();
    if (cmd == QLatin1String("ensure")) {
        const bool quiet = args.contains(QStringLiteral("--quiet"));
        const auto res = ensureShim(quiet);
        if (!quiet)
            QTextStream(stdout) << QStringLiteral("Roblox shim: replaced %1 of %2 RobloxPlayerBeta.exe\n")
                                       .arg(res.first).arg(res.second);
        return 0;
    }
    if (cmd == QLatin1String("watch")) return watchShim();
    if (cmd == QLatin1String("launch")) return launchSober();
    if (cmd == QLatin1String("patch")) {
        const bool quiet = args.contains(QStringLiteral("--quiet"));
        QStringList files;
        for (int i = 1; i < args.size(); ++i)
            if (args.at(i) != QLatin1String("--quiet")) files.append(args.at(i));
        int count = 0, total = 0;
        if (files.isEmpty()) {
            count = patchFunkstraps(quiet);
            total = funkstrapExes().size();
        } else {
            for (const QString &f : files) count += patchFunkstrapFile(f, quiet);
            total = files.size();
        }
        if (!quiet)
            QTextStream(stdout) << QStringLiteral("Funkstrap log-wait patch: patched %1 of %2 Funkstrap.exe\n")
                                       .arg(count).arg(total);
        return 0;
    }
    if (cmd == QLatin1String("status")) {
        QTextStream(stdout) << statusText() << "\n";
        return 0;
    }
    QTextStream(stderr) << "Usage: sabyos-roblox-sober ensure|watch|launch|patch|status\n";
    return 2;
}

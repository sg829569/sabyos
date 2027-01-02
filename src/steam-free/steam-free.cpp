// sabyOS Steam Games (no Steam needed) - Hotfix 60, 61, 62, 63, 65, 66.
//
// Play the games in your Steam library on sabyOS without starting the Steam
// app. sabyOS reads the Steam library folders and starts each game directly:
//
//   * Windows games: first with Proton through the Steam Linux Runtime
//     (sniper / Steam Linux Runtime 4) and GE-Proton, exactly like the Steam
//     client; if that closes at once, Proton directly; then Wine as the last
//     fallback. Hotfix 66 adds the automatic fallback chain, creates the
//     compat/shader folders first, and shows an Open Steam button with a clear
//     Steam DRM message when a game needs the Steam app.
//   * Linux games: directly, with SteamAppId set, or through the installed
//     Steam Linux Runtime when the game needs it (Portal 2: Community
//     Edition and other 64-bit games); if the runtime fails, the direct
//     start is tried next.
//
// Commands:
//   sabyos-steam-free steam            open the Steam app (for DRM games)
//
// Commands:
//   sabyos-steam-free                 open the game window
//   sabyos-steam-free list            list the games that were found
//   sabyos-steam-free launch <appid>  start a game
//   sabyos-steam-free launch <appid> --dry-run   show the command only
//   sabyos-steam-free --status        show libraries, Proton and Wine
//   sabyos-steam-free --screenshot FILE          save a picture of the window
//   sabyos-steam-free --version
//
// Hotfix 63: this app is C++ / Qt5 now (it was Python). It starts games the
// same way the Linux Steam client does (Steam Linux Runtime container and
// Proton), and it shows an error with the last log lines when a game closes
// right after the start instead of doing nothing.
#include <QtWidgets>
#include <QtCore>
#include <QtGui>
#include <QDirIterator>
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <functional>
#include <glob.h>
#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>

static const QString APP_TITLE = QStringLiteral("Steam Games (no Steam needed)");
static const QString VERSION = QStringLiteral("1.6.0.70");
static const QString LOCKDOWN_FIX = QStringLiteral("/usr/local/bin/sabyos-lockdown-fix");
static const QString UE4SS_FIX = QStringLiteral("/usr/local/bin/sabyos-lockdown-ue4ss");

// Steam runtime and compatibility tools are in steamapps like games, but
// they are not games. Hide them from the list.
static const QStringList TOOL_APPIDS = {"228980", "1070560", "1391110", "1628350",
                                        "4183110"};
static const QStringList TOOL_WORDS = {
    "steam linux runtime", "steamlinuxruntime", "steam runtime",
    "steamworks", "proton", "steamvr", "steam controller",
    "steam link", "steam play", "steam streaming", "steam 360",
    "steam client", "steam dedicated server",
};
static const QStringList SKIP_ELF_PREFIXES = {
    "vulkaninfo", "entry-point", "pressure-vessel", "pressure_vessel",
    "run-in-steamrt", "steam-launch-wrapper", "steam-runtime", "reaper",
    "crash", "unins", "unitycrashhandler", "steamerrorreporter",
    "setup", "install", "uninstall", "redist", "prereq",
};
static const QStringList SKIP_SCRIPT_WORDS = {
    "setup", "install", "uninstall", "unins", "crash", "redist",
    "prereq", "dedicated", "server", "config", "readme", "test",
};
static const QStringList SKIP_DIR_WORDS = {
    "redist", "support", "_commonredist", "easyanticheat", "battleye",
    "directx", "dotnet", "vcredist", "steamworks", "prerequisites",
    "installers", "installer", "tools",
};
static const QStringList SKIP_EXE_PREFIXES = {
    "vcredist", "dxsetup", "dxwebsetup", "dotnetfx", "oalinst",
    "ue4prereqsetup", "ueprereqsetup", "easyanticheat", "beservice",
    "unins", "crashreport", "crashhandler", "unitycrashhandler",
    "steamerrorreporter", "touchup", "wow_helper", "installscript",
    "vc_redist", "gameoverlayui", "ndp", "msvcr", "msvcp", "python",
};
static const QStringList SKIP_EXE_NAMES = {"setup.exe", "install.exe",
                                           "launcher.exe", "reporter.exe"};

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------
static QString homeDir() {
    const QString h = qEnvironmentVariable("SABYOS_STEAM_FREE_HOME");
    return !h.isEmpty() ? h : QDir::homePath();
}

static QString readText(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return QString();
    return QString::fromUtf8(f.readAll());
}

static bool isDir(const QString &p) {
    return !p.isEmpty() && QFileInfo(p).isDir();
}

static bool isRegular(const QString &p) {
    return !p.isEmpty() && QFileInfo(p).isFile();
}

static bool isExecutable(const QString &p) {
    QFileInfo fi(p);
    return fi.exists() && fi.isFile() && fi.isExecutable();
}

static QString baseName(const QString &p) {
    return QFileInfo(p).fileName();
}

static bool containsWord(const QString &textLower, const QStringList &words) {
    for (const QString &w : words)
        if (textLower.contains(w)) return true;
    return false;
}

static QStringList envDirs(const char *name) {
    QStringList out;
    for (const QString &p : QString::fromLocal8Bit(qgetenv(name)).split(':', Qt::SkipEmptyParts)) {
        const QString t = p.trimmed();
        if (!t.isEmpty() && !out.contains(t)) out.append(t);
    }
    return out;
}

static QStringList globPaths(const QString &pattern) {
    QStringList out;
    glob_t g;
    std::memset(&g, 0, sizeof(g));
    const QByteArray pat = pattern.toLocal8Bit();
    if (::glob(pat.constData(), 0, nullptr, &g) == 0) {
        for (size_t i = 0; i < g.gl_pathc; ++i)
            out.append(QString::fromLocal8Bit(g.gl_pathv[i]));
        ::globfree(&g);
    }
    return out;
}

static QString shellQuote(const QString &s) {
    static const QRegularExpression safe(QStringLiteral("^[A-Za-z0-9_@%+=:,./-]+$"));
    if (!s.isEmpty() && safe.match(s).hasMatch()) return s;
    QString out = QStringLiteral("'");
    for (const QChar c : s) {
        if (c == QLatin1Char('\'')) out += QStringLiteral("'\\''");
        else out += c;
    }
    out += QLatin1Char('\'');
    return out;
}

// ---------------------------------------------------------------------------
// Small Valve data format (VDF) reader
// ---------------------------------------------------------------------------
struct VdfParser {
    QStringList tokens;
    int pos = 0;

    static QStringList tokenize(const QString &text) {
        QStringList out;
        int i = 0;
        const int n = text.size();
        while (i < n) {
            const QChar c = text.at(i);
            if (c == QLatin1Char(' ') || c == QLatin1Char('\t') ||
                c == QLatin1Char('\r') || c == QLatin1Char('\n') ||
                c == QChar(0xfeff)) {
                ++i;
            } else if (c == QLatin1Char('/') && i + 1 < n &&
                       text.at(i + 1) == QLatin1Char('/')) {
                const int j = text.indexOf(QLatin1Char('\n'), i);
                i = (j < 0) ? n : j + 1;
            } else if (c == QLatin1Char('{') || c == QLatin1Char('}')) {
                out.append(QString(c));
                ++i;
            } else if (c == QLatin1Char('"')) {
                int j = i + 1;
                QString buf;
                while (j < n && text.at(j) != QLatin1Char('"')) {
                    if (text.at(j) == QLatin1Char('\\') && j + 1 < n) {
                        buf += text.at(j + 1);
                        j += 2;
                    } else {
                        buf += text.at(j);
                        ++j;
                    }
                }
                out.append(buf);
                i = j + 1;
            } else {
                int j = i;
                while (j < n) {
                    const QChar d = text.at(j);
                    if (d == QLatin1Char(' ') || d == QLatin1Char('\t') ||
                        d == QLatin1Char('\r') || d == QLatin1Char('\n') ||
                        d == QLatin1Char('{') || d == QLatin1Char('}') ||
                        d == QLatin1Char('"'))
                        break;
                    ++j;
                }
                out.append(text.mid(i, j - i));
                i = j;
            }
        }
        return out;
    }

    QVariantMap parseBlock() {
        QVariantMap d;
        while (pos < tokens.size()) {
            const QString key = tokens.at(pos++);
            if (key == QLatin1String("}")) return d;
            if (pos < tokens.size() && tokens.at(pos) == QLatin1String("{")) {
                ++pos;
                d.insert(key, parseBlock());
            } else if (pos < tokens.size()) {
                d.insert(key, tokens.at(pos++));
            }
        }
        return d;
    }

    QVariantMap parseRoot() {
        QVariantMap root;
        while (pos < tokens.size()) {
            const QString key = tokens.at(pos++);
            if (key == QLatin1String("}")) continue;
            if (pos < tokens.size() && tokens.at(pos) == QLatin1String("{")) {
                ++pos;
                root.insert(key, parseBlock());
            } else if (pos < tokens.size()) {
                root.insert(key, tokens.at(pos++));
            } else {
                break;
            }
        }
        return root;
    }
};

static QVariantMap vdfParse(const QString &text) {
    VdfParser p;
    p.tokens = VdfParser::tokenize(text);
    return p.parseRoot();
}

static QVariant vdfGet(const QVariant &v, const QString &key, const QVariant &def = QVariant()) {
    if (v.type() != QVariant::Map && v.type() != QVariant::Hash) return def;
    const QVariantMap m = v.toMap();
    if (m.contains(key)) return m.value(key);
    const QString low = key.toLower();
    for (auto it = m.constBegin(); it != m.constEnd(); ++it) {
        if (it.key().toLower() == low) return it.value();
    }
    return def;
}

static QVariant findKeyCi(const QVariant &v, const QString &key) {
    if (v.type() != QVariant::Map && v.type() != QVariant::Hash) return QVariant();
    const QVariantMap m = v.toMap();
    const QString low = key.toLower();
    for (auto it = m.constBegin(); it != m.constEnd(); ++it) {
        if (it.key().toLower() == low) return it.value();
    }
    for (auto it = m.constBegin(); it != m.constEnd(); ++it) {
        if (it.value().type() == QVariant::Map) {
            const QVariant found = findKeyCi(it.value(), key);
            if (found.isValid()) return found;
        }
    }
    return QVariant();
}

static QString ciString(const QVariant &v, const QString &key, const QString &def = QString()) {
    const QVariant x = vdfGet(v, key);
    if (x.isValid() && !x.toString().isNull()) return x.toString().trimmed();
    return def;
}

// ---------------------------------------------------------------------------
// Steam library discovery
// ---------------------------------------------------------------------------
static QString normRoot(const QString &path) {
    QString p = path;
    p.replace(QStringLiteral("\\\\"), QStringLiteral("\\"));
    const QFileInfo fi(p);
    if (fi.exists()) return fi.canonicalFilePath();
    return QDir::cleanPath(p);
}

static QStringList steamRoots() {
    const QString home = homeDir();
    QStringList cands = envDirs("SABYOS_STEAM_FREE_ROOTS");
    cands << home + "/.steam/steam" << home + "/.steam/root"
          << home + "/.local/share/Steam"
          << home + "/.var/app/com.valvesoftware.Steam/.local/share/Steam";
    for (const QString &pat : QStringList{
             "/media/*/SteamLibrary", "/media/*/*/SteamLibrary",
             "/run/media/*/*/SteamLibrary", "/mnt/*/SteamLibrary",
             "/mnt/*/*/SteamLibrary"}) {
        cands += globPaths(pat);
    }
    QStringList roots;
    QSet<QString> seen;
    for (const QString &c : cands) {
        const QString r = normRoot(c);
        if (r.isEmpty() || seen.contains(r) || !isDir(r + "/steamapps")) continue;
        seen.insert(r);
        roots.append(r);
    }
    // Steam keeps extra library folders in libraryfolders.vdf.
    const QStringList copy = roots;
    static const QRegularExpression pathRe(QStringLiteral("\"path\"\\s+\"([^\"]+)\""),
                                           QRegularExpression::CaseInsensitiveOption);
    for (const QString &r : copy) {
        const QString text = readText(r + "/steamapps/libraryfolders.vdf");
        auto it = pathRe.globalMatch(text);
        while (it.hasNext()) {
            const QString p = normRoot(it.next().captured(1));
            if (!p.isEmpty() && !seen.contains(p) && isDir(p + "/steamapps")) {
                seen.insert(p);
                roots.append(p);
            }
        }
    }
    return roots;
}

// ---------------------------------------------------------------------------
// Game list and program picker
// ---------------------------------------------------------------------------
static QStringList nameTokens(const QString &name) {
    static const QSet<QString> stop = {"the", "and", "for", "with", "demo",
                                       "edition", "game", "pack"};
    QStringList out;
    const QStringList parts = name.toLower().split(QRegularExpression(QStringLiteral("[^a-z0-9]+")),
                                                   Qt::SkipEmptyParts);
    for (const QString &t : parts) {
        if (t.size() >= 3 && !stop.contains(t)) out.append(t);
    }
    return out;
}

static void walkFilesRec(const QString &directory, int level, int maxDepth, QStringList &out) {
    QDir dir(directory);
    const QStringList files = dir.entryList(QDir::Files | QDir::Hidden | QDir::System,
                                            QDir::Name);
    for (const QString &fn : files) out.append(dir.absoluteFilePath(fn));
    if (level >= maxDepth) return;
    QStringList subdirs = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    std::sort(subdirs.begin(), subdirs.end());
    for (const QString &dn : subdirs) {
        if (dn.startsWith('.')) continue;
        const QString low = dn.toLower();
        if (containsWord(low, SKIP_DIR_WORDS)) continue;
        walkFilesRec(dir.absoluteFilePath(dn), level + 1, maxDepth, out);
    }
}

static QStringList walkFiles(const QString &directory, int maxDepth = 3) {
    QStringList out;
    walkFilesRec(directory, 0, maxDepth, out);
    return out;
}

static double scoreProgram(const QString &path, const QString &rel,
                           const QString &gameName, qint64 size, bool native) {
    const QString low = baseName(path).toLower();
    const QString relLow = rel.toLower();
    double score = 0.0;
    for (const QString &t : nameTokens(gameName))
        if (low.contains(t)) { score += 60; break; }
    if (low.contains("shipping") || relLow.contains("win64")) score += 25;
    if (relLow.contains("binaries")) score += 10;
    if (low.contains("launcher")) score -= 15;
    if (rel.count('/') <= 1) score += 8;
    if (native) {
        if (relLow.contains("linux") || low.contains("x86_64")) score += 20;
        if (relLow.contains("binaries")) score += 10;
    }
    score += std::min(static_cast<double>(size) / (50.0 * 1024 * 1024), 20.0);
    return score;
}

struct Game {
    QString appid, name, root, dir, installdir;
    bool installed = false;
    QString exe, kind = QStringLiteral("missing");
};

struct ScoredPath {
    double score = -1e18;
    QString path;
};

static void pickBetter(ScoredPath &best, double score, const QString &path) {
    if (score > best.score || (score == best.score && path > best.path)) {
        best.score = score;
        best.path = path;
    }
}

static void pickProgram(Game &game) {
    if (!isDir(game.dir)) {
        game.exe.clear();
        game.kind = "missing";
        return;
    }
    ScoredPath bestExe, bestLinux;
    const QStringList files = walkFiles(game.dir, 3);
    for (const QString &path : files) {
        const QString name = baseName(path);
        const QString low = name.toLower();
        QFileInfo fi(path);
        if (!fi.isFile()) continue;
        const qint64 size = fi.size();
        const QString rel = QDir(game.dir).relativeFilePath(path);
        if (low.endsWith(".exe")) {
            bool skip = SKIP_EXE_NAMES.contains(low);
            for (const QString &w : SKIP_EXE_PREFIXES)
                if (low.startsWith(w)) { skip = true; break; }
            if (skip) continue;
            pickBetter(bestExe, scoreProgram(path, rel, game.name, size, false), path);
        } else if (low.endsWith(".sh") && rel.count('/') <= 1 && size >= 4) {
            bool skip = false;
            for (const QString &w : SKIP_SCRIPT_WORDS)
                if (low.contains(w)) { skip = true; break; }
            if (skip) continue;
            pickBetter(bestLinux, scoreProgram(path, rel, game.name, size, true) + 60.0,
                       path);
        } else if (size >= 4 && fi.isExecutable()) {
            QFile f(path);
            if (!f.open(QIODevice::ReadOnly)) continue;
            const QByteArray magic = f.read(4);
            f.close();
            if (magic != QByteArray("\x7f" "ELF", 4)) continue;
            bool skip = false;
            for (const QString &w : SKIP_ELF_PREFIXES)
                if (low.startsWith(w)) { skip = true; break; }
            if (skip) continue;
            pickBetter(bestLinux, scoreProgram(path, rel, game.name, size, true), path);
        }
    }
    if (bestLinux.score > -1e17) {
        game.exe = bestLinux.path;
        game.kind = "linux";
    } else if (bestExe.score > -1e17) {
        game.exe = bestExe.path;
        game.kind = "windows";
    } else {
        game.exe.clear();
        game.kind = "missing";
    }
}

static bool isToolApp(const QString &appid, const QString &name, const QString &installdir) {
    if (TOOL_APPIDS.contains(appid)) return true;
    const QString lowDir = installdir.toLower();
    const QString text = (name + " " + lowDir).toLower();
    if (containsWord(text, TOOL_WORDS)) return true;
    return lowDir.startsWith("steamlinuxruntime") || lowDir.startsWith("steamworks") ||
           lowDir.startsWith("proton") || lowDir.startsWith("steamvr") ||
           lowDir.startsWith("steam controller") || lowDir.startsWith("steamlink");
}

static QList<Game> findGames(const QStringList &roots) {
    QList<Game> games;
    QSet<QString> seen;
    for (const QString &root : roots) {
        const QString steamapps = root + "/steamapps";
        QDir sa(steamapps);
        QStringList manifests = sa.entryList({"appmanifest_*.acf"}, QDir::Files, QDir::Name);
        std::sort(manifests.begin(), manifests.end());
        for (const QString &mf : manifests) {
            const QVariantMap data = vdfParse(readText(steamapps + "/" + mf));
            const QVariant stateV = vdfGet(data, "AppState", QVariantMap());
            if (stateV.type() != QVariant::Map && stateV.type() != QVariant::Hash) continue;
            const QString appid = ciString(stateV, "appid");
            const QString installdir = ciString(stateV, "installdir");
            QString name = ciString(stateV, "name");
            if (name.isEmpty()) name = "App " + appid;
            bool digits = !appid.isEmpty();
            for (const QChar c : appid)
                if (!c.isDigit()) { digits = false; break; }
            if (!digits || installdir.isEmpty() || seen.contains(appid)) continue;
            if (isToolApp(appid, name, installdir)) continue;
            seen.insert(appid);
            Game g;
            g.appid = appid;
            g.name = name;
            g.root = root;
            g.installdir = installdir;
            g.dir = steamapps + "/common/" + installdir;
            g.installed = isDir(g.dir);
            pickProgram(g);
            games.append(g);
        }
    }
    std::sort(games.begin(), games.end(), [](const Game &a, const Game &b) {
        return a.name.toLower() < b.name.toLower();
    });
    return games;
}

// ---------------------------------------------------------------------------
// Proton and Wine
// ---------------------------------------------------------------------------
static QString protonScript(const QString &toolDir) {
    for (const QString &rel : QStringList{"proton", "files/bin/proton"}) {
        const QString p = toolDir + "/" + rel;
        if (isExecutable(p)) return p;
    }
    return QString();
}

static QStringList findProtons(const QStringList &roots) {
    QStringList dirs;
    auto add = [&](const QString &d) {
        if (d.isEmpty() || dirs.contains(d) || !isDir(d)) return;
        if (!protonScript(d).isEmpty()) dirs.append(d);
    };
    for (const QString &extra : envDirs("SABYOS_STEAM_FREE_PROTON_DIRS")) add(extra);
    for (const QString &root : roots) {
        for (const QString &base : QStringList{root + "/steamapps/common",
                                               root + "/compatibilitytools.d"}) {
            QDir d(base);
            for (const QString &name : d.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
                if (name.toLower().contains("proton")) add(base + "/" + name);
            }
        }
    }
    const QString compat = homeDir() + "/.local/share/Steam/compatibilitytools.d";
    {
        QDir d(compat);
        for (const QString &name : d.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
            add(compat + "/" + name);
    }
    for (const QString &d : globPaths("/opt/sabyos-proton/*")) add(d);
    for (const QString &d : globPaths("/opt/proton*")) add(d);
    return dirs;
}

static QString normAlnum(const QString &s) {
    QString out;
    for (const QChar c : s.toLower())
        if (c.isLetterOrNumber()) out += c;
    return out;
}

static int toolMatchScore(const QString &toolName, const QString &wantNorm) {
    const QString dn = normAlnum(toolName);
    if (wantNorm.isEmpty() || dn.isEmpty()) return 0;
    if (dn == wantNorm) return 100;
    if (dn.startsWith(wantNorm) || wantNorm.startsWith(dn)) return 80;
    if (dn.contains(wantNorm)) return 50;
    if (wantNorm.contains(dn)) return 40;
    return 0;
}

static QString preferredToolName(const QStringList &roots, const QString &appid) {
    for (const QString &root : roots) {
        const QVariantMap cfg = vdfParse(readText(root + "/config/config.vdf"));
        const QVariant mapping = findKeyCi(cfg, "CompatToolMapping");
        if (mapping.type() != QVariant::Map && mapping.type() != QVariant::Hash) continue;
        const QVariant entry = vdfGet(mapping, appid);
        if (entry.type() == QVariant::Map || entry.type() == QVariant::Hash) {
            const QString name = ciString(entry, "name");
            if (!name.isEmpty()) return name;
        }
    }
    return QString();
}

static QVector<int> versionNumbers(const QString &s) {
    QVector<int> out;
    static const QRegularExpression re(QStringLiteral("\\d+"));
    auto it = re.globalMatch(s);
    while (it.hasNext()) out.append(it.next().captured(0).toInt());
    return out;
}

static bool versionLess(const QVector<int> &a, const QVector<int> &b) {
    const int n = std::max(a.size(), b.size());
    for (int i = 0; i < n; ++i) {
        const int av = i < a.size() ? a[i] : 0;
        const int bv = i < b.size() ? b[i] : 0;
        if (av != bv) return av < bv;
    }
    return false;
}

static void chooseProton(const QStringList &roots, const QString &appid,
                         QString &toolDir, QString &script) {
    toolDir.clear();
    script.clear();
    const QString forced = qEnvironmentVariable("SABYOS_STEAM_FREE_PROTON").trimmed();
    if (!forced.isEmpty()) {
        if (isExecutable(forced)) {
            toolDir = QFileInfo(forced).absolutePath();
            script = forced;
            return;
        }
        if (isDir(forced) && !protonScript(forced).isEmpty()) {
            toolDir = forced;
            script = protonScript(forced);
            return;
        }
    }
    const QStringList protons = findProtons(roots);
    if (protons.isEmpty()) return;
    const QString want = preferredToolName(roots, appid);
    if (!want.isEmpty()) {
        const QString wn = normAlnum(want);
        int bestIdx = -1, bestScore = 0;
        for (int i = 0; i < protons.size(); ++i) {
            const int sc = toolMatchScore(baseName(protons.at(i)), wn);
            if (sc > bestScore) { bestScore = sc; bestIdx = i; }
        }
        if (bestIdx >= 0) {
            toolDir = protons.at(bestIdx);
            script = protonScript(toolDir);
            return;
        }
    }
    int bestIdx = 0;
    for (int i = 1; i < protons.size(); ++i) {
        const QString a = baseName(protons.at(i)).toLower();
        const QString b = baseName(protons.at(bestIdx)).toLower();
        const bool aGe = a.contains("ge-proton");
        const bool bGe = b.contains("ge-proton");
        if (aGe != bGe) { if (aGe) bestIdx = i; continue; }
        const QVector<int> av = versionNumbers(a), bv = versionNumbers(b);
        if (versionLess(bv, av)) { bestIdx = i; continue; }
        if (versionLess(av, bv)) continue;
        const bool aExp = (a != "proton - experimental");
        const bool bExp = (b != "proton - experimental");
        if (aExp && !bExp) bestIdx = i;
    }
    toolDir = protons.at(bestIdx);
    script = protonScript(toolDir);
}

static QString findWine() {
    const QString forced = qEnvironmentVariable("SABYOS_STEAM_FREE_WINE").trimmed();
    if (!forced.isEmpty()) return forced;
    for (const QString &p : QStringList{"/opt/wine-stable/bin/wine",
                                        "/opt/wine-stable/bin/wine64"}) {
        if (isExecutable(p)) return p;
    }
    return QStandardPaths::findExecutable("wine");
}

// ---------------------------------------------------------------------------
// Steam Linux Runtime (the container Steam uses for Proton and new games)
// ---------------------------------------------------------------------------
struct Runtime {
    QString dir;
    QString entry;
    QString name;
    int rank = 0; // 3 = Steam Linux Runtime 4, 2 = sniper, 1 = soldier, 0 = other
};

static QList<Runtime> findRuntimes(const QStringList &roots) {
    QList<Runtime> out;
    const QString forced = qEnvironmentVariable("SABYOS_STEAM_FREE_RUNTIME").trimmed();
    auto add = [&](const QString &dir) {
        if (dir.isEmpty() || !isDir(dir)) return;
        const QString entry = dir + "/_v2-entry-point";
        if (!isExecutable(entry)) return;
        const QString low = baseName(dir).toLower();
        Runtime r;
        r.dir = dir;
        r.entry = entry;
        if (low.contains("sniper")) { r.name = "sniper"; r.rank = 2; }
        else if (low.contains("soldier")) { r.name = "soldier"; r.rank = 1; }
        else if (low.contains("_4") || low.contains("runtime4") || low.contains("steamrt4")) {
            r.name = "Steam Linux Runtime 4";
            r.rank = 3;
        } else {
            r.name = baseName(dir);
            r.rank = 0;
        }
        for (const Runtime &e : out)
            if (e.entry == r.entry) return;
        out.append(r);
    };
    if (!forced.isEmpty()) add(forced);
    for (const QString &root : roots) {
        const QString common = root + "/steamapps/common";
        QDir d(common);
        for (const QString &name : d.entryList(QStringList{"SteamLinuxRuntime*"}, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
            add(common + "/" + name);
    }
    return out;
}

static Runtime pickRuntime(const QList<Runtime> &runtimes, bool forProton) {
    Runtime best;
    best.rank = -1;
    for (const Runtime &r : runtimes) {
        // For games that need newer libraries (Portal 2: Community Edition)
        // sniper is the runtime Steam uses. Proton 11 and newer prefer
        // Steam Linux Runtime 4 when it is installed.
        int score = r.rank;
        if (forProton) {
            if (r.name == "Steam Linux Runtime 4") score = 6;
            else if (r.name == "sniper") score = 5;
            else if (r.name == "soldier") score = 4;
        } else {
            if (r.name == "sniper") score = 6;
            else if (r.name == "soldier") score = 5;
            else if (r.name == "Steam Linux Runtime 4") score = 4;
        }
        if (score > best.rank) {
            best = r;
            best.rank = score;
        }
    }
    return best;
}

// ---------------------------------------------------------------------------
// Launch
// ---------------------------------------------------------------------------
struct Launch {
    QStringList argv;
    QMap<QString, QString> env;
    QString kind;
    QString detail;
    QString error;
};

static bool nativeNeedsRuntime(const Game &game, const QStringList &roots,
                               const QList<Runtime> &runtimes) {
    if (runtimes.isEmpty()) return false;
    if (game.appid == "440000") return true; // Portal 2: Community Edition
    const QString tool = preferredToolName(roots, game.appid).toLower();
    if (tool.contains("steamlinuxruntime")) return true;
    if (isDir(game.dir + "/bin/linux64")) return true;
    return false;
}

// Hotfix 69: Source engine games need their own -game folder when they are
// started without the Steam client. Portal starts with `hl2.exe -game portal`
// (or `hl2.sh -game portal` on Linux). Without -game, Source falls back to
// Half-Life 2 and stops with a gameinfo.txt error. -nosteam is not a Source
// engine parameter; -game <folder> is the correct no-Steam start for Portal.
static QString sourceGameMod(const Game &game) {
    const QString lowName = game.name.toLower();
    const QString lowDir = baseName(game.dir).toLower();
    const QString appid = game.appid;
    if (appid == "400" || appid == "317040") return QStringLiteral("portal");
    if (appid == "620") return QStringLiteral("portal2");
    if (appid == "220") return QStringLiteral("hl2");
    if (appid == "380") return QStringLiteral("episodic");
    if (appid == "420") return QStringLiteral("ep2");
    if (appid == "340") return QStringLiteral("lostcoast");
    if (appid == "320") return QStringLiteral("hl2mp");
    if (appid == "280") return QStringLiteral("hl1");
    if (appid == "240") return QStringLiteral("cstrike");
    if (appid == "440") return QStringLiteral("tf");
    if (appid == "300") return QStringLiteral("dod");
    if (appid == "4000") return QStringLiteral("garrysmod");
    auto hasInfo = [&](const QString &sub) {
        return isRegular(game.dir + "/" + sub + "/gameinfo.txt");
    };
    // Check the game-specific folders before hl2 (Portal and HL2 installs
    // also contain the shared hl2 base folder).
    for (const QString &sub : QStringList{"portal2", "portal", "episodic", "ep2",
                                          "lostcoast", "hl2mp", "cstrike", "tf",
                                          "garrysmod", "dod", "hl1", "hl2"}) {
        if (hasInfo(sub)) return sub;
    }
    if (lowName.contains("portal 2") || lowDir.contains("portal 2")) return QStringLiteral("portal2");
    if (lowName.contains("portal") || lowDir.contains("portal")) return QStringLiteral("portal");
    if (lowName.contains("episode one") || lowName.contains("episode 1")) return QStringLiteral("episodic");
    if (lowName.contains("episode two") || lowName.contains("episode 2")) return QStringLiteral("ep2");
    if (lowName.contains("lost coast")) return QStringLiteral("lostcoast");
    if (lowName.contains("deathmatch")) return QStringLiteral("hl2mp");
    if (lowName.contains("half-life 2") || lowName.contains("half life 2")) return QStringLiteral("hl2");
    if (lowName.contains("counter-strike: source") || lowName.contains("counter strike source")) return QStringLiteral("cstrike");
    if (lowName.contains("team fortress")) return QStringLiteral("tf");
    if (lowName.contains("garry")) return QStringLiteral("garrysmod");
    return QString();
}

static QStringList sourceLaunchArgs(const Game &game, const QStringList &args) {
    QStringList out = args;
    const QString exe = baseName(game.exe).toLower();
    const bool sourceExe = exe == "hl2.exe" || exe == "hl2_linux" ||
                           exe == "hl2.sh" || exe == "portal2.sh";
    if (!sourceExe) return out;
    for (const QString &a : out) {
        if (a == "-game" || a.startsWith("-game=")) return out;
    }
    const QString mod = sourceGameMod(game);
    if (!mod.isEmpty()) {
        out << "-game" << mod;
    }
    return out;
}

static QList<Launch> buildLaunches(const Game &game, const QStringList &args,
                                   const QStringList &roots, const QList<Runtime> &runtimes) {
    QList<Launch> out;
    if (game.exe.isEmpty() || !isRegular(game.exe)) {
        Launch l;
        l.kind = "missing";
        l.error = QStringLiteral(
            "The game files were not found. The game is not installed, or "
            "its drive is not connected. Use Steam once to install it.");
        out.append(l);
        return out;
    }
    const QStringList launchArgs = sourceLaunchArgs(game, args);
    const QString root = game.root;
    const QString compat = root + "/steamapps/compatdata/" + game.appid;
    auto baseEnv = [&](Launch &l) {
        l.env.insert("SteamAppId", game.appid);
        l.env.insert("SteamGameId", game.appid);
        l.env.insert("SteamClientLaunch", "1");
        l.env.insert("STEAM_COMPAT_CLIENT_INSTALL_PATH", root);
        l.env.insert("STEAM_COMPAT_DATA_PATH", compat);
        l.env.insert("STEAM_COMPAT_INSTALL_PATH", game.dir);
        l.env.insert("STEAM_COMPAT_APP_ID", game.appid);
        l.env.insert("STEAM_COMPAT_SHADER_PATH",
                     root + "/steamapps/shadercache/" + game.appid);
        l.env.insert("STEAM_COMPAT_MOUNTS", game.dir);
        QStringList libPaths;
        for (const QString &r : roots) libPaths.append(r + "/steamapps");
        l.env.insert("STEAM_COMPAT_LIBRARY_PATHS", libPaths.join(':'));
        if (game.appid == "2780980") {
            // LOCKDOWN Protocol: less RAM and log overhead (Hotfix 62).
            l.env.insert("WINEDEBUG", "-all");
            l.env.insert("PROTON_LOG", "0");
            l.env.insert("DXVK_LOG_LEVEL", "none");
            l.env.insert("VKD3D_DEBUG", "none");
            l.env.insert("MALLOC_ARENA_MAX", "2");
            // Hotfix 70: load UE4SS dwmapi.dll (other LOCKDOWN mods) and
            // keep any existing DLL overrides.
            QString overrides = QString::fromLocal8Bit(qgetenv("WINEDLLOVERRIDES"));
            if (!overrides.toLower().contains("dwmapi"))
                overrides = overrides.isEmpty() ? QStringLiteral("dwmapi=n,b")
                                                : overrides + ";dwmapi=n,b";
            l.env.insert("WINEDLLOVERRIDES", overrides);
        }
    };
    if (game.kind == "linux") {
        const Runtime rt = pickRuntime(runtimes, false);
        const bool useRt = !rt.entry.isEmpty() && nativeNeedsRuntime(game, roots, runtimes);
        auto addRuntime = [&]() {
            if (rt.entry.isEmpty()) return;
            Launch l;
            baseEnv(l);
            if (game.exe.toLower().endsWith(".sh") && !isExecutable(game.exe)) {
                l.argv << rt.entry << "--verb=waitforexitandrun" << "--" << "/bin/sh" << game.exe;
            } else {
                l.argv << rt.entry << "--verb=waitforexitandrun" << "--" << game.exe;
            }
            l.argv += launchArgs;
            l.kind = "linux";
            l.detail = rt.name;
            out.append(l);
        };
        auto addDirect = [&]() {
            Launch l;
            baseEnv(l);
            const QString gameDir = QFileInfo(game.exe).absolutePath();
            QStringList libDirs;
            for (const QString &d : QStringList{gameDir + "/bin", gameDir + "/bin/linux64",
                                                gameDir + "/bin/x64", gameDir + "/lib",
                                                gameDir + "/lib64", gameDir + "/libs"}) {
                if (isDir(d)) libDirs.append(d);
            }
            const QString prev = QString::fromLocal8Bit(qgetenv("LD_LIBRARY_PATH"));
            if (!libDirs.isEmpty()) {
                if (!prev.isEmpty()) libDirs << prev;
                l.env.insert("LD_LIBRARY_PATH", libDirs.join(':'));
            }
            if (game.exe.toLower().endsWith(".sh") && !isExecutable(game.exe)) {
                l.argv << "/bin/sh" << game.exe;
            } else {
                l.argv << game.exe;
            }
            l.argv += launchArgs;
            l.kind = "linux";
            l.detail = baseName(game.exe);
            out.append(l);
        };
        if (useRt) {
            // Primary: inside the Steam Linux Runtime, like the Steam client.
            addRuntime();
            // Fallback: start the Linux game directly when bubblewrap fails.
            addDirect();
        } else {
            addDirect();
            if (!rt.entry.isEmpty()) addRuntime();
        }
        return out;
    }
    // Windows game: Steam Linux Runtime first, then Proton directly, then
    // Wine as the last fallback. Every launcher gets all Steam compat vars.
    QString toolDir, script;
    chooseProton(roots, game.appid, toolDir, script);
    const Runtime rt = pickRuntime(runtimes, true);
    if (!script.isEmpty()) {
        if (!rt.entry.isEmpty()) {
            Launch l;
            baseEnv(l);
            l.env.insert("STEAM_COMPAT_PROTON", "1");
            QStringList toolPaths;
            if (!toolDir.isEmpty()) toolPaths << toolDir;
            const QString rtDir = QFileInfo(rt.entry).absolutePath();
            if (!rtDir.isEmpty() && !toolPaths.contains(rtDir))
                toolPaths << rtDir;
            l.env.insert("STEAM_COMPAT_TOOL_PATHS", toolPaths.join(':'));
            l.argv << rt.entry << "--verb=waitforexitandrun" << "--" << script
                   << "waitforexitandrun" << game.exe;
            l.argv += launchArgs;
            l.kind = "proton";
            l.detail = baseName(toolDir) + " with " + rt.name;
            out.append(l);
        }
        {
            Launch l;
            baseEnv(l);
            l.env.insert("STEAM_COMPAT_PROTON", "1");
            if (!toolDir.isEmpty()) l.env.insert("STEAM_COMPAT_TOOL_PATHS", toolDir);
            l.argv << script << "run" << game.exe;
            l.argv += launchArgs;
            l.kind = "proton";
            l.detail = baseName(toolDir) + " directly";
            out.append(l);
        }
    }
    const QString wine = findWine();
    if (!wine.isEmpty()) {
        Launch l;
        baseEnv(l);
        l.env.insert("WINEPREFIX", compat + "/pfx");
        l.argv << wine << game.exe;
        l.argv += launchArgs;
        l.kind = "wine";
        l.detail = baseName(wine) + " fallback";
        out.append(l);
    }
    if (out.isEmpty()) {
        Launch l;
        l.kind = "missing";
        l.error = QStringLiteral(
            "No Proton or Wine was found. Run Steam and Proton Setup from the "
            "Start menu, or install a Proton version in Steam.");
        out.append(l);
    }
    return out;
}

static QString launchLogPath() {
    return homeDir() + "/.cache/sabyos/steam-free.log";
}

static QString quotedCmd(const QStringList &argv) {
    QStringList parts;
    for (const QString &a : argv) parts.append(shellQuote(a));
    return parts.join(' ');
}

static bool pidAlive(qint64 pid) {
    if (pid <= 0) return false;
    QFile f(QStringLiteral("/proc/%1/stat").arg(pid));
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QByteArray data = f.readAll();
    const int rp = data.lastIndexOf(')');
    if (rp < 0 || rp + 2 >= data.size()) return false;
    const char st = data.at(rp + 2);
    return st != 'Z' && st != 'X' && st != 'x';
}

static QString tailText(const QString &text, int maxLines = 15) {
    const QStringList lines = text.trimmed().split('\n');
    return lines.mid(std::max(0, lines.size() - maxLines)).join('\n');
}

struct LaunchResult {
    bool ok = false;
    bool needsSteam = false;
    QString message;
    Launch info;
    QString logTail;
};

static QString readLogFrom(const QString &log, qint64 offset) {
    QFile f(log);
    if (!f.open(QIODevice::ReadOnly)) return QString();
    if (offset > 0 && offset <= f.size()) f.seek(offset);
    return QString::fromUtf8(f.readAll());
}

static QString steamDrmHint() {
    return QStringLiteral(
        "This game uses Steam DRM or Steam networking. It needs the Steam app "
        "running and signed in. Press Open Steam (or run: sabyos-steam-free steam), "
        "sign in, and start the game from Steam.");
}

static bool looksLikeSteamDrm(const QString &text) {
    static const QRegularExpression re(QStringLiteral(
        "steam_api|SteamAPI|Steam must be running|Steam is not running|"
        "steamclient|SteamError|Steam DRM|No Steam|failed to initialize Steam|"
        "Steamworks|steam_appid"),
        QRegularExpression::CaseInsensitiveOption);
    return re.match(text).hasMatch();
}

static bool gameHasSteamApi(const Game &game) {
    QDirIterator it(game.dir, QStringList{"steam_api64.dll", "steam_api.dll", "STEAM_API64.DLL",
                                          "Steam_API64.dll", "STEAM_API.DLL", "Steam_API.dll"},
                    QDir::Files, QDirIterator::Subdirectories);
    int seen = 0;
    while (it.hasNext() && seen < 2000) {
        it.next();
        ++seen;
        const QString name = it.fileName().toLower();
        if (name == "steam_api64.dll" || name == "steam_api.dll") return true;
    }
    return false;
}

static bool openSteamApp() {
    QString exe = QStandardPaths::findExecutable("steam");
    if (exe.isEmpty()) {
        for (const QString &p : QStringList{"/usr/bin/steam", "/usr/games/steam", "/usr/local/bin/steam"}) {
            if (isExecutable(p)) { exe = p; break; }
        }
    }
    if (exe.isEmpty()) {
        const QString flatpak = QStandardPaths::findExecutable("flatpak");
        if (!flatpak.isEmpty()) {
            QProcess test;
            test.start(flatpak, {"info", "com.valvesoftware.Steam"});
            if (test.waitForFinished(1500) && test.exitCode() == 0) {
                QProcess p;
                p.setProgram(flatpak);
                p.setArguments({"run", "com.valvesoftware.Steam"});
                p.setStandardInputFile(QProcess::nullDevice());
                p.setStandardOutputFile(QProcess::nullDevice());
                p.setStandardErrorFile(QProcess::nullDevice());
                return p.startDetached();
            }
        }
        return false;
    }
    QProcess p;
    p.setProgram(exe);
    p.setStandardInputFile(QProcess::nullDevice());
    p.setStandardOutputFile(QProcess::nullDevice());
    p.setStandardErrorFile(QProcess::nullDevice());
    return p.startDetached();
}

static LaunchResult launchGame(const Game &game, const QStringList &args, bool dryRun,
                               const QStringList &roots) {
    LaunchResult res;
    const QList<Runtime> runtimes = findRuntimes(roots);
    const QList<Launch> candidates = buildLaunches(game, args, roots, runtimes);
    if (candidates.isEmpty() || candidates.first().argv.isEmpty()) {
        res.message = candidates.isEmpty()
            ? QStringLiteral("The game could not be started.")
            : candidates.first().error;
        return res;
    }
    res.info = candidates.first();
    if (dryRun) {
        res.ok = true;
        res.message = "dry run";
        return res;
    }
    QString lockdown = qEnvironmentVariable("SABYOS_STEAM_FREE_LOCKDOWN_FIX");
    if (lockdown.isEmpty()) lockdown = LOCKDOWN_FIX;
    // The LOCKDOWN Protocol helper is only for LOCKDOWN Protocol (appid 2780980).
    if (game.appid == "2780980" && isExecutable(lockdown)) {
        QProcess fix;
        fix.setStandardInputFile(QProcess::nullDevice());
        fix.setStandardOutputFile(QProcess::nullDevice());
        fix.setStandardErrorFile(QProcess::nullDevice());
        fix.start(lockdown, {"--auto"});
        if (fix.waitForStarted(3000)) {
            if (!fix.waitForFinished(120000)) {
                fix.kill();
                fix.waitForFinished(1000);
            }
        }
    }
    // Hotfix 70: set the Proton dwmapi override when UE4SS files exist (for
    // example after DexLauncher installed UE4SS) before the game starts.
    QString ue4ss = qEnvironmentVariable("SABYOS_STEAM_FREE_UE4SS_FIX");
    if (ue4ss.isEmpty()) ue4ss = UE4SS_FIX;
    if (game.appid == "2780980" && isExecutable(ue4ss)) {
        QProcess fix;
        fix.setStandardInputFile(QProcess::nullDevice());
        fix.setStandardOutputFile(QProcess::nullDevice());
        fix.setStandardErrorFile(QProcess::nullDevice());
        fix.start(ue4ss, {"--ensure-override"});
        if (fix.waitForStarted(3000)) {
            if (!fix.waitForFinished(20000)) {
                fix.kill();
                fix.waitForFinished(1000);
            }
        }
    }
    // Hotfix 66: create the Proton/Steam compat and shader folders first.
    if (game.kind == "windows" || game.kind == "linux") {
        QDir().mkpath(game.root + "/steamapps/compatdata/" + game.appid + "/pfx");
        QDir().mkpath(game.root + "/steamapps/shadercache/" + game.appid);
    }
    const QString log = launchLogPath();
    QDir().mkpath(QFileInfo(log).absolutePath());
    // Status file for the small wrapper that starts the game and records the
    // exit code while the game runs.
    const QString statusFile = QDir::tempPath() +
        QStringLiteral("/sabyos-steam-free.%1.rc").arg(QCoreApplication::applicationPid());
    QFile::remove(statusFile);
    const QString wrapper = QStringLiteral(
        "log=\"$1\"; st=\"$2\"; shift 2\n"
        "\"$@\" >>\"$log\" 2>&1 </dev/null\n"
        "rc=$?\n"
        "printf '%s\\n' \"$rc\" > \"$st\"\n"
        "printf '=== exit code %s at %s ===\\n' \"$rc\" \"$(date '+%Y-%m-%d %H:%M:%S')\" >>\"$log\"\n"
        "exit $rc\n");
    int delay = 1200;
    const QString quickEnv = qEnvironmentVariable("SABYOS_STEAM_FREE_QUICK_MS").trimmed();
    if (!quickEnv.isEmpty()) delay = quickEnv.toInt() > 0 ? quickEnv.toInt() : 1200;
    auto exitCode = [&]() -> int {
        for (int i = 0; i < 10; ++i) {
            if (QFile::exists(statusFile)) {
                bool ok = false;
                const int c = readText(statusFile).trimmed().toInt(&ok);
                QFile::remove(statusFile);
                if (ok) return c;
            }
            QThread::msleep(50);
        }
        QFile::remove(statusFile);
        return -999;
    };
    QStringList failures;
    QStringList tails;
    bool drmSeen = false;
    int attempted = 0;
    for (int ci = 0; ci < candidates.size(); ++ci) {
        const Launch &cand = candidates.at(ci);
        if (cand.argv.isEmpty()) continue;
        ++attempted;
        QFile::remove(statusFile);
        qint64 startOffset = 0;
        {
            QFile out(log);
            if (!out.open(QIODevice::WriteOnly | QIODevice::Append)) {
                res.message = QStringLiteral("Could not open the game log: %1").arg(log);
                return res;
            }
            const QString head = QStringLiteral("\n=== %1 launch %2 (%3: %4; attempt %5/%6) ===\n%7\n")
                .arg(QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss"),
                     game.name, cand.kind, cand.detail)
                .arg(attempted).arg(candidates.size())
                .arg(quotedCmd(cand.argv));
            out.write(head.toUtf8());
            out.flush();
            startOffset = out.size();
            out.close();
        }
        QProcessEnvironment penv = QProcessEnvironment::systemEnvironment();
        for (auto it = cand.env.constBegin(); it != cand.env.constEnd(); ++it)
            penv.insert(it.key(), it.value());
        const QString cwd = QFileInfo(game.exe).absolutePath();
        QProcess proc;
        proc.setProcessEnvironment(penv);
        proc.setWorkingDirectory(cwd);
        proc.setProgram("/bin/sh");
        QStringList wrapArgs;
        wrapArgs << "-c" << wrapper << "sabyos-steam-free" << log << statusFile;
        wrapArgs += cand.argv;
        proc.setArguments(wrapArgs);
        qint64 pid = 0;
        if (!proc.startDetached(&pid)) {
            failures << QStringLiteral("%1 (%2): %3").arg(cand.kind, cand.detail, proc.errorString());
            continue;
        }
        for (int waited = 0; waited < delay; waited += 100) {
            QThread::msleep(100);
            if (!pidAlive(pid)) break;
        }
        if (pidAlive(pid)) {
            // The game is still running after the quick-exit check: start OK.
            res.info = cand;
            res.ok = true;
            if (cand.kind == "proton")
                res.message = QStringLiteral("Started %1 with Proton (%2).").arg(game.name, cand.detail);
            else if (cand.kind == "wine")
                res.message = QStringLiteral("Started %1 with Wine (%2).").arg(game.name, cand.detail);
            else
                res.message = QStringLiteral("Started %1 with the Linux program (%2).").arg(game.name, cand.detail);
            return res;
        }
        const int code = exitCode();
        const QString since = readLogFrom(log, startOffset);
        if (looksLikeSteamDrm(since)) drmSeen = true;
        if (code == 0) {
            // A short helper program that finished cleanly is still a start.
            res.info = cand;
            res.ok = true;
            res.message = QStringLiteral("Started %1 (%2).").arg(game.name, cand.detail);
            return res;
        }
        const QString reason = code == -999
            ? QStringLiteral("closed right after the start")
            : QStringLiteral("exit code %1").arg(code);
        failures << QStringLiteral("%1 (%2): %3").arg(cand.kind, cand.detail, reason);
        const QString tail = tailText(since, 12);
        if (!tail.isEmpty()) tails << tail;
    }
    if (failures.size() > 1) {
        res.message = QStringLiteral("The game closed right after the start with all launchers:\n  - %1")
            .arg(failures.join("\n  - "));
    } else if (!failures.isEmpty()) {
        res.message = QStringLiteral("The game closed right after the start (%1).").arg(failures.first());
    } else {
        res.message = QStringLiteral("The game could not be started.");
    }
    if (!tails.isEmpty()) res.message += "\n\n" + tails.last();
    const bool steamApi = game.kind == "windows" && gameHasSteamApi(game);
    if (drmSeen || steamApi) {
        res.needsSteam = true;
        res.message += "\n\n" + steamDrmHint();
    }
    res.info = candidates.last();
    res.logTail = tails.isEmpty() ? QString() : tails.last();
    return res;
}

static QString dryRunText(const Game &game, const QList<Launch> &launches) {
    QStringList lines;
    lines << QStringLiteral("dry-run: appid=%1 candidates=%2").arg(game.appid).arg(launches.size());
    int i = 1;
    for (const Launch &l : launches) {
        lines << QStringLiteral("candidate %1: kind=%2 tool=%3").arg(i++).arg(l.kind, l.detail);
        for (auto it = l.env.constBegin(); it != l.env.constEnd(); ++it)
            lines << QStringLiteral("  env %1=%2").arg(it.key(), it.value());
        lines << QStringLiteral("  exec ") + quotedCmd(l.argv);
    }
    return lines.join('\n');
}

static QString describeGame(const Game &g, const QStringList &roots) {
    if (g.kind == "linux")
        return QStringLiteral("Linux game: %1").arg(baseName(g.exe));
    if (g.kind == "windows") {
        const QList<Runtime> runtimes = findRuntimes(roots);
        QString tool, script;
        chooseProton(roots, g.appid, tool, script);
        if (!script.isEmpty())
            return QStringLiteral("Windows game: Proton %1").arg(baseName(tool));
        if (!findWine().isEmpty())
            return QStringLiteral("Windows game: Wine fallback (no Proton found)");
        return QStringLiteral("Windows game: needs Proton or Wine");
    }
    return QStringLiteral("Not installed (no game files found)");
}

static QString statusText() {
    const QStringList roots = steamRoots();
    const QList<Game> games = findGames(roots);
    const QStringList protons = findProtons(roots);
    const QString wine = findWine();
    int installed = 0;
    for (const Game &g : games) if (g.kind != "missing") ++installed;
    QStringList lines;
    lines << QStringLiteral("%1 %2").arg(APP_TITLE, VERSION);
    lines << QStringLiteral("  Steam libraries: %1").arg(roots.size());
    for (const QString &r : roots) lines << QStringLiteral("    %1").arg(r);
    lines << QStringLiteral("  Games in the library: %1 (%2 ready to start)")
                 .arg(games.size()).arg(installed);
    for (const Game &g : games)
        lines << QStringLiteral("    %1  [%2]  %3").arg(g.name, g.appid, describeGame(g, roots));
    lines << QStringLiteral("  Proton tools: %1").arg(protons.size());
    QStringList sorted = protons;
    std::sort(sorted.begin(), sorted.end(), [](const QString &a, const QString &b) {
        return baseName(a).toLower() < baseName(b).toLower();
    });
    for (const QString &p : sorted) lines << QStringLiteral("    %1").arg(baseName(p));
    lines << QStringLiteral("  Wine fallback: %1").arg(wine.isEmpty() ? QStringLiteral("not found") : wine);
    lines << QStringLiteral("  Lockdown fix helper: %1")
                 .arg(isRegular(LOCKDOWN_FIX) ? QStringLiteral("present") : QStringLiteral("not present"));
    lines << QStringLiteral("  Launch order: Steam Linux Runtime, Proton directly, Wine fallback.");
    lines << QStringLiteral("  Note: Steam DRM and online multiplayer games still need Steam.");
    return lines.join('\n');
}

static const char *STYLE = R"QSS(
QWidget { background: #0e1a12; color: #e8f5e9; font-size: 14px; }
QLabel#title { font-size: 24px; font-weight: 600; color: #b9f6ca; }
QLabel#sub, QLabel#note { color: #9ccc9c; font-size: 12px; }
QListWidget { background: #12241a; border: 1px solid #1f4d2e; border-radius: 10px;
              padding: 6px; }
QListWidget::item { padding: 10px 8px; border-radius: 8px; }
QListWidget::item:selected { background: #1f6f3a; color: #ffffff; }
QListWidget::item:disabled { color: #6b8f75; }
QPushButton { background: #1f6f3a; border: none; border-radius: 8px;
              padding: 9px 20px; font-weight: 600; }
QPushButton:hover { background: #2a8a4a; }
QPushButton:disabled { background: #24382b; color: #6b8f75; }
QPushButton#secondary { background: #22382b; }
QPushButton#secondary:hover { background: #2f4d3a; }
)QSS";

static int runGui(const QString &screenshot = QString()) {
    QApplication *app = qobject_cast<QApplication *>(QCoreApplication::instance());
    if (!app) return 1;
    app->setApplicationName(APP_TITLE);
    QWidget win;
    win.setWindowTitle(APP_TITLE);
    win.resize(780, 560);
    win.setStyleSheet(QString::fromLatin1(STYLE));
    auto *layout = new QVBoxLayout(&win);
    layout->setContentsMargins(22, 20, 22, 18);
    layout->setSpacing(10);
    auto *title = new QLabel("Steam Games");
    title->setObjectName("title");
    layout->addWidget(title);
    auto *sub = new QLabel("Play games from your Steam library. sabyOS starts them with "
                           "Proton; the Steam app stays closed.");
    sub->setObjectName("sub");
    sub->setWordWrap(true);
    layout->addWidget(sub);
    auto *list = new QListWidget();
    list->setIconSize(QSize(0, 0));
    layout->addWidget(list, 1);
    auto *row = new QHBoxLayout();
    auto *playBtn = new QPushButton("Play");
    playBtn->setEnabled(false);
    auto *refresh = new QPushButton("Refresh");
    refresh->setObjectName("secondary");
    auto *steamBtn = new QPushButton("Open Steam");
    steamBtn->setObjectName("secondary");
    row->addWidget(playBtn);
    row->addWidget(refresh);
    row->addWidget(steamBtn);
    row->addStretch(1);
    layout->addLayout(row);
    auto *status = new QLabel();
    status->setObjectName("sub");
    status->setWordWrap(true);
    layout->addWidget(status);
    auto *note = new QLabel("Note: games that use Steam DRM or online multiplayer still "
                            "need Steam. Press Open Steam and sign in. Proton starts use the "
                            "Steam Linux Runtime first, then Proton directly, then Wine. The "
                            "first start of a Windows game can take a minute.");
    note->setObjectName("note");
    note->setWordWrap(true);
    layout->addWidget(note);

    QStringList roots;
    QList<Game> games;
    std::function<void()> refreshFn;
    std::function<void()> playFn;
    auto selectionChanged = [&]() {
        QListWidgetItem *item = list->currentItem();
        bool ok = false;
        if (item) {
            const int idx = item->data(Qt::UserRole).toInt();
            if (idx >= 0 && idx < games.size()) ok = games.at(idx).kind != "missing";
        }
        playBtn->setEnabled(ok);
    };
    refreshFn = [&]() {
        roots = steamRoots();
        games = findGames(roots);
        list->clear();
        bool playedAny = false;
        int firstPlayable = -1;
        for (int i = 0; i < games.size(); ++i) {
            const Game &g = games.at(i);
            const QString text = QStringLiteral("%1    [%2]\n%3")
                .arg(g.name, g.appid, describeGame(g, roots));
            auto *item = new QListWidgetItem(text);
            item->setData(Qt::UserRole, i);
            if (g.kind == "missing")
                item->setFlags(item->flags() & ~Qt::ItemIsEnabled);
            else {
                playedAny = true;
                if (firstPlayable < 0) firstPlayable = i;
            }
            list->addItem(item);
        }
        playBtn->setEnabled(false);
        if (firstPlayable >= 0) list->setCurrentRow(firstPlayable);
        if (games.isEmpty()) {
            auto *item = new QListWidgetItem(
                "No Steam games were found.\n\nInstall a game with Steam once, "
                "or connect the drive that holds your Steam library, then press Refresh.");
            item->setFlags(item->flags() & ~Qt::ItemIsEnabled);
            list->addItem(item);
            status->setText("No Steam libraries with games were found.");
        } else if (playedAny) {
            status->setText(QStringLiteral("%1 games found. Select a game and press Play.")
                                .arg(games.size()));
        } else {
            status->setText("Games were found, but their files are not installed.");
        }
    };
    playFn = [&]() {
        QListWidgetItem *item = list->currentItem();
        if (!item) return;
        const int idx = item->data(Qt::UserRole).toInt();
        if (idx < 0 || idx >= games.size()) return;
        const Game g = games.at(idx);
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const LaunchResult res = launchGame(g, {}, false, roots);
        QApplication::restoreOverrideCursor();
        if (res.ok) {
            status->setText(res.message);
        } else {
            if (res.needsSteam)
                status->setText("This game needs Steam. Press Open Steam and sign in.");
            QMessageBox::warning(&win, APP_TITLE, res.message);
        }
    };
    QObject::connect(list, &QListWidget::itemSelectionChanged, &win, selectionChanged);
    QObject::connect(list, &QListWidget::itemDoubleClicked, &win,
                     [&](QListWidgetItem *) { playFn(); });
    QObject::connect(playBtn, &QPushButton::clicked, &win, [&]() { playFn(); });
    QObject::connect(refresh, &QPushButton::clicked, &win, [&]() { refreshFn(); });
    QObject::connect(steamBtn, &QPushButton::clicked, &win, [&]() {
        if (openSteamApp())
            status->setText("Starting Steam... Sign in, then start the game from Steam.");
        else
            QMessageBox::information(&win, APP_TITLE,
                "Steam is not installed.\n\nRun Steam Setup from the Start menu to install the official Steam app.");
    });
    refreshFn();
    win.show();
    if (!screenshot.isEmpty()) {
        QTimer::singleShot(700, &win, [&]() {
            win.grab().save(screenshot);
            QCoreApplication::quit();
        });
    }
    return app->exec();
}

// ---------------------------------------------------------------------------
// Command line
// ---------------------------------------------------------------------------
static int cmdList() {
    const QStringList roots = steamRoots();
    const QList<Game> games = findGames(roots);
    if (games.isEmpty()) {
        QTextStream out(stdout);
        out << "No Steam games were found in: "
            << (roots.isEmpty() ? QStringLiteral("no Steam library") : roots.join(", "))
            << "\n";
        return 0;
    }
    QTextStream out(stdout);
    for (const Game &g : games)
        out << g.appid << "  " << g.name << "  [" << describeGame(g, roots) << "]\n";
    return 0;
}

static QString usageText() {
    return QStringLiteral(
        "sabyOS Steam Games (no Steam needed)\n\n"
        "Commands:\n"
        "  sabyos-steam-free                 open the game window\n"
        "  sabyos-steam-free list            list the games that were found\n"
        "  sabyos-steam-free launch <appid>  start a game\n"
        "  sabyos-steam-free launch <appid> --dry-run   show the launch plan only\n"
        "  sabyos-steam-free steam           open the Steam app (for Steam DRM games)\n"
        "  sabyos-steam-free --status        show libraries, Proton and Wine\n"
        "  sabyos-steam-free --screenshot FILE          save a picture of the window\n"
        "  sabyos-steam-free --version\n\n"
        "Launch order: Steam Linux Runtime, then Proton directly, then Wine.\n"
        "Games that use Steam DRM or Steam networking (most online multiplayer\n"
        "games) still need Steam. Use 'sabyos-steam-free steam' to open Steam.\n");
}

static int cmdLaunch(const QStringList &argv) {
    if (argv.isEmpty()) {
        QTextStream(stderr) << "Usage: sabyos-steam-free launch <appid> [--dry-run] [-- game args]\n";
        return 2;
    }
    const QString appid = argv.first();
    QStringList rest = argv.mid(1);
    bool dryRun = rest.contains("--dry-run");
    QStringList extra;
    const int sep = rest.indexOf("--");
    if (sep >= 0) {
        extra = rest.mid(sep + 1);
    } else {
        for (const QString &a : rest)
            if (!a.startsWith("--")) extra.append(a);
    }
    const QStringList roots = steamRoots();
    const QList<Game> games = findGames(roots);
    Game game;
    bool found = false;
    for (const Game &g : games) {
        if (g.appid == appid) { game = g; found = true; break; }
    }
    QTextStream out(stdout), err(stderr);
    if (!found) {
        err << "Game " << appid << " was not found in the Steam libraries (try: sabyos-steam-free list).\n";
        return 1;
    }
    const LaunchResult res = launchGame(game, extra, dryRun, roots);
    if (dryRun) {
        const QList<Launch> candidates = buildLaunches(game, extra, roots, findRuntimes(roots));
        if (!candidates.isEmpty() && !candidates.first().argv.isEmpty()) {
            out << dryRunText(game, candidates) << "\n";
            return 0;
        }
        err << "dry-run error: "
            << (candidates.isEmpty() ? res.message : candidates.first().error) << "\n";
        return 1;
    }
    if (res.ok) {
        out << res.message << "\n";
        return 0;
    }
    err << res.message << "\n";
    return 1;
}

int main(int argc, char **argv) {
    QStringList rawArgs;
    for (int i = 1; i < argc; ++i) rawArgs.append(QString::fromLocal8Bit(argv[i]));
    bool wantGui = rawArgs.isEmpty() &&
                   (!qEnvironmentVariableIsEmpty("DISPLAY") ||
                    !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY"));
    QString shot;
    if (rawArgs.value(0) == "--gui") wantGui = true;
    if (rawArgs.value(0) == "--screenshot") {
        if (rawArgs.size() < 2) {
            QTextStream(stderr) << "Usage: sabyos-steam-free --screenshot FILE\n";
            return 2;
        }
        wantGui = true;
        shot = rawArgs.at(1);
    }
    if (wantGui) {
        QApplication app(argc, argv);
        return runGui(shot);
    }
    QCoreApplication core(argc, argv);
    QStringList args = rawArgs;
    if (args.isEmpty()) args << "list";
    const QString cmd = args.first();
    const QStringList rest = args.mid(1);
    QTextStream out(stdout), err(stderr);
    if (cmd == "-h" || cmd == "--help" || cmd == "help") {
        out << usageText();
        return 0;
    }
    if (cmd == "--version" || cmd == "-V") {
        out << APP_TITLE << " " << VERSION << "\n";
        return 0;
    }
    if (cmd == "--status") {
        out << statusText() << "\n";
        return 0;
    }
    if (cmd == "list") return cmdList();
    if (cmd == "launch") return cmdLaunch(rest);
    if (cmd == "steam" || cmd == "open-steam") {
        if (openSteamApp()) {
            out << "Starting Steam... Sign in, then start the game from Steam.\n";
            return 0;
        }
        err << "Steam is not installed. Run Steam Setup from the Start menu.\n";
        return 1;
    }
    err << "Usage: sabyos-steam-free [list | launch <appid> [--dry-run] | --status]\n";
    return 2;
}

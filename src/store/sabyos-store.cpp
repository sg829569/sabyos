// sabyOS Store - C++ / Qt5 Widgets (Hotfix 66, no Python).
//
// Native OS-themed app store. Reads the Debian 12 package lists, the curated
// catalog, Flathub apps and the sabyOS Community index, and installs apps
// through sabyos-store-helper (sudo). It follows the active Saby Green or
// Dex Pink theme from /etc/sabyos/theme.
//
// Command line:
//   sabyos-store [--tab NAME] [--screenshot FILE]
//
// The catalog, extension list and descriptions are in store-data.h.
#include <QtWidgets>
#include <QtGui>
#include <QtCore>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>

#include <functional>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <unistd.h>
#include <pwd.h>
#include <sys/stat.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif

#include "store-data.h"

static const QString STORE_HELPER = QStringLiteral("/usr/local/bin/sabyos-store-helper");
static const QString UPDATE_APP = QStringLiteral("/usr/local/bin/sabyos-update-gui");
static const QString COMMUNITY_INDEX_URL = QStringLiteral("https://raw.githubusercontent.com/sg829569/sabyos-community/main/index.json");
static const QString COMMUNITY_REPO_URL = QStringLiteral("https://github.com/sg829569/sabyos-community");
static const QString COMMUNITY_FALLBACK = QStringLiteral("/usr/share/sabyos/community-index.json");
static const QString WINE_MANIFEST = QStringLiteral("/usr/share/sabyos/wine-versions.json");
static const QString WIN_LAYER_MANIFEST = QStringLiteral("/usr/share/sabyos/win-layer.json");
static const QString SYSTEM_THEMES_DIR = QStringLiteral("/usr/share/sabyos/themes");
static const QString THEME_SHARE_URL = QStringLiteral("https://github.com/sg829569/sabyos-community/issues/new");
static const QString THEME_GUIDE_URL = QStringLiteral("https://github.com/sg829569/sabyos-community/blob/main/docs/THEMES.md");
static const QString DEBIAN_SHOTS_API = QStringLiteral("https://screenshots.debian.net/json/package/%1");
static const QString FLATHUB_APPSTREAM_API = QStringLiteral("https://flathub.org/api/v2/appstream/%1");
static const qint64 REPO_MAX_AGE = 7 * 24 * 3600;
static const qint64 MEDIA_MAX_AGE = 7 * 24 * 3600;
static const QString THEME_ID_RE = QStringLiteral("^[a-z0-9][a-z0-9._+-]{1,48}$");
static const QString HEX_COLOR_RE = QStringLiteral("^#[0-9a-fA-F]{6}$");

// ---------------------------------------------------------------------------
// Theme (same values as sabyos_theme.py)
// ---------------------------------------------------------------------------

struct Theme {
    QString id;
    QString name;
    QString iconTheme;
    QHash<QString, QString> colors;

    static QString rootPath(const QString &rel) {
        const QString base = QString::fromLocal8Bit(qgetenv("SABYOS_ROOT")).trimmed();
        QString r = rel;
        while (r.startsWith('/')) r.remove(0, 1);
        if (base.isEmpty()) return "/" + r;
        return base + "/" + r;
    }

    static QString normalize(QString value) {
        value = value.trimmed().toLower().replace('_', '-');
        if (value == "dex-pink" || value == "pink" || value == "dexpink" || value == "dex")
            return "dex-pink";
        return "saby-green";
    }

    static Theme load() {
        Theme t;
        QString state = QString::fromLocal8Bit(qgetenv("SABYOS_THEME")).trimmed();
        if (state.isEmpty()) {
            QFile f(rootPath("etc/sabyos/theme"));
            if (f.open(QIODevice::ReadOnly | QIODevice::Text))
                state = QString::fromUtf8(f.readAll()).trimmed();
        }
        t.id = normalize(state);
        const StoreColorDef *defs = (t.id == "dex-pink") ? STORE_COLORS_PINK : STORE_COLORS_GREEN;
        const size_t n = (t.id == "dex-pink") ? sizeof(STORE_COLORS_PINK) / sizeof(STORE_COLORS_PINK[0])
                                              : sizeof(STORE_COLORS_GREEN) / sizeof(STORE_COLORS_GREEN[0]);
        for (size_t i = 0; i < n; ++i) t.colors.insert(QString::fromUtf8(defs[i].key), QString::fromUtf8(defs[i].value));
        if (t.id == "dex-pink") { t.name = "Dex Pink"; t.iconTheme = "DexPink"; }
        else { t.name = "Saby Green"; t.iconTheme = "SabyGreen"; }
        return t;
    }

    QString qss(const QString &tpl) const {
        static const QRegularExpression rx(QStringLiteral("@([a-z_0-9]+)"));
        QString out;
        int last = 0;
        auto it = rx.globalMatch(tpl);
        while (it.hasNext()) {
            const auto m = it.next();
            out += tpl.mid(last, m.capturedStart() - last);
            out += colors.value(m.captured(1), m.captured(0));
            last = m.capturedEnd();
        }
        out += tpl.mid(last);
        return out;
    }

    QString iconPath(const QString &name, int size = 64) const {
        const QString base = rootPath("usr/share/icons/" + iconTheme);
        for (int s : {size, 256, 128, 64, 48, 32, 24, 22, 16}) {
            if (s <= 0) continue;
            const QString cand = QStringLiteral("%1/%2x%2/apps/%3.png").arg(base).arg(s).arg(name);
            if (QFileInfo::exists(cand)) return cand;
        }
        const QString svg = base + "/scalable/apps/" + name + ".svg";
        if (QFileInfo::exists(svg)) return svg;
        for (int s : {size, 256, 128, 64, 48, 32, 24}) {
            if (s <= 0) continue;
            const QString cand = rootPath(QStringLiteral("usr/share/icons/hicolor/%1x%1/apps/%2.png").arg(s).arg(name));
            if (QFileInfo::exists(cand)) return cand;
        }
        return rootPath("usr/share/icons/hicolor/64x64/apps/sabyos.png");
    }
};

static Theme gTheme;

static QString repoCacheDir() {
    return QDir::homePath() + "/.cache/sabyos-store";
}
static QString screenshotCacheDir() {
    return repoCacheDir() + "/screenshots";
}

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------

struct CmdResult {
    int code = 255;
    QByteArray out;
    bool started = false;
};

static CmdResult runCmd(const QString &prog, const QStringList &args, int timeoutMs = 15000,
                        const QByteArray &input = QByteArray(), bool merge = true) {
    CmdResult r;
    QProcess p;
    if (merge) p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(prog, args);
    if (!p.waitForStarted(3000)) return r;
    r.started = true;
    if (!input.isEmpty()) p.write(input);
    p.closeWriteChannel();
    if (!p.waitForFinished(timeoutMs)) {
        p.kill();
        p.waitForFinished(1000);
        r.code = -9;
    } else {
        r.code = p.exitCode();
    }
    r.out = p.readAllStandardOutput();
    if (!merge) r.out += p.readAllStandardError();
    return r;
}

static bool isExecFile(const QString &path) {
    QFileInfo fi(path);
    return fi.exists() && fi.isFile() && fi.isExecutable();
}

static bool isDirPath(const QString &path) {
    return !path.isEmpty() && QFileInfo(path).isDir();
}

static QString whichCmd(const QString &name) {
    if (name.contains('/')) return isExecFile(name) ? name : QString();
    const QString pathEnv = QString::fromLocal8Bit(qgetenv("PATH"));
    for (const QString &dir : pathEnv.split(':', Qt::SkipEmptyParts)) {
        const QString cand = dir + "/" + name;
        if (isExecFile(cand)) return cand;
    }
    return QString();
}

static QString readTextFile(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return QString();
    return QString::fromUtf8(f.readAll());
}

static bool writeTextFile(const QString &path, const QByteArray &data, QIODevice::OpenMode extra = QIODevice::WriteOnly) {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | extra)) return false;
    f.write(data);
    return true;
}

static QByteArray httpGet(const QString &url, int timeoutSec = 20, qint64 maxBytes = 8 * 1024 * 1024) {
    const QString curl = whichCmd("curl");
    if (curl.isEmpty()) return QByteArray();
    CmdResult r = runCmd(curl, {"-fsSL", "--max-time", QString::number(timeoutSec),
                               "--max-filesize", QString::number(maxBytes),
                               "-A", "sabyOS-Store/4.0", url}, (timeoutSec + 5) * 1000,
                         QByteArray(), false);
    if (r.code != 0) return QByteArray();
    if (r.out.size() > maxBytes) return QByteArray();
    return r.out;
}

static bool downloadFile(const QString &url, const QString &path, int timeoutSec = 90) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    const QString tmp = path + ".part";
    const QString curl = whichCmd("curl");
    if (curl.isEmpty()) return false;
    QFile::remove(tmp);
    CmdResult r = runCmd(curl, {"-fsSL", "--retry", "3", "--connect-timeout", "20",
                               "--max-time", QString::number(timeoutSec), "-A", "sabyOS-Store/4.0",
                               "-o", tmp, url}, (timeoutSec + 10) * 1000, QByteArray(), true);
    if (r.code != 0 || !QFileInfo(tmp).isFile() || QFileInfo(tmp).size() == 0) {
        QFile::remove(tmp);
        return false;
    }
    QFile::remove(path);
    return QFile::rename(tmp, path);
}

static QString sha256File(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return QString();
    QCryptographicHash h(QCryptographicHash::Sha256);
    if (!h.addData(&f)) return QString();
    return QString::fromLatin1(h.result().toHex());
}

static QString formatSize(qint64 kb) {
    if (kb <= 0) return "small";
    if (kb < 1024) return QStringLiteral("%1 KB").arg(kb);
    if (kb < 1024 * 1024) return QStringLiteral("%1 MB").arg(kb / 1024.0, 0, 'f', 1);
    return QStringLiteral("%1 GB").arg(kb / (1024.0 * 1024.0), 0, 'f', 1);
}

static QString formatLongDesc(const QStringList &lines) {
    QStringList paras;
    QStringList cur, bullets;
    auto flushText = [&]() {
        if (!cur.isEmpty()) { paras << cur.join(' '); cur.clear(); }
    };
    auto flushBullets = [&]() {
        if (!bullets.isEmpty()) { paras << bullets.join('\n'); bullets.clear(); }
    };
    for (const QString &line : lines) {
        if (line.isEmpty()) { flushText(); flushBullets(); continue; }
        if (line.startsWith("* ") || line.startsWith("- ") || line.startsWith("o ")) {
            flushText();
            bullets << line;
        } else {
            flushBullets();
            cur << line;
        }
    }
    flushText();
    flushBullets();
    return paras.join("\n\n").trimmed();
}

static QString stripHtml(QString text) {
    text.replace(QRegularExpression(QStringLiteral("<br\\s*/?>"), QRegularExpression::CaseInsensitiveOption), "\n");
    text.replace(QRegularExpression(QStringLiteral("</p\\s*>"), QRegularExpression::CaseInsensitiveOption), "\n\n");
    text.replace(QRegularExpression(QStringLiteral("<li[^>]*>"), QRegularExpression::CaseInsensitiveOption), "\n* ");
    text.remove(QRegularExpression(QStringLiteral("<[^>]+>")));
    text.replace("&nbsp;", " ");
    text.replace("&lt;", "<");
    text.replace("&gt;", ">");
    text.replace("&quot;", "\"");
    text.replace("&#39;", "'");
    text.replace("&amp;", "&");
    return text.trimmed();
}

static QString sanitizeKey(const QString &s) {
    QString out = s;
    static const QRegularExpression bad(QStringLiteral("[^A-Za-z0-9._-]"));
    out.replace(bad, "_");
    return out;
}

// ---------------------------------------------------------------------------
// App model
// ---------------------------------------------------------------------------

struct App {
    QString id, kind, name, cat, icon, size, desc, source, author, homepage, version, license;
    QString longDesc, manifestUrl, sha256, previewUrl, previewPath, base, accent, background, text;
    QString buttonLabel;
    QStringList screenshots;
    bool featured = false;
    bool community = false;
    bool local = false;
    bool isSystem = false;
    QJsonObject rawEntry;
    QString rawKind;
};

static App appFromDef(const StoreEntryDef &d) {
    App a;
    a.id = QString::fromUtf8(d.id);
    a.kind = QString::fromUtf8(d.kind);
    a.name = QString::fromUtf8(d.name);
    a.cat = QString::fromUtf8(d.cat);
    a.icon = QString::fromUtf8(d.icon);
    a.size = QString::fromUtf8(d.size);
    a.desc = QString::fromUtf8(d.desc);
    a.source = QString::fromUtf8(d.source);
    a.featured = d.featured;
    a.buttonLabel = QString::fromUtf8(d.button);
    return a;
}

static QList<App> catalogApps() {
    QList<App> out;
    for (const auto &d : STORE_CATALOG) out << appFromDef(d);
    return out;
}
static QList<App> extensionApps() {
    QList<App> out;
    for (const auto &d : STORE_EXTENSIONS) out << appFromDef(d);
    return out;
}

static QString detailFor(const QString &id) {
    for (const auto &d : STORE_DETAILS)
        if (id == QLatin1String(d.id)) return QString::fromUtf8(d.text);
    return QString();
}

static QString categoryForSection(const QString &section) {
    static const QHash<QString, QString> map = {
        {"games", "Games"}, {"graphics", "Creativity"}, {"sound", "Creativity"},
        {"video", "Creativity"}, {"editors", "Creativity"}, {"science", "Creativity"},
        {"office", "Apps"}, {"text", "Apps"}, {"net", "Apps"}, {"mail", "Apps"},
        {"web", "Apps"}, {"news", "Apps"}, {"comm", "Apps"}, {"doc", "Apps"},
        {"education", "Apps"}, {"gnome", "Apps"}, {"kde", "Apps"},
        {"devel", "Developer"}, {"python", "Developer"}, {"javascript", "Developer"},
        {"ruby", "Developer"}, {"perl", "Developer"}, {"interpreters", "Developer"},
        {"libdevel", "Developer"}, {"java", "Developer"}, {"rust", "Developer"},
        {"admin", "System"}, {"utils", "System"}, {"x11", "System"}, {"misc", "System"},
        {"kernel", "System"}, {"libs", "System"}, {"oldlibs", "System"},
    };
    return map.value(section, "Apps");
}

// ---------------------------------------------------------------------------
// Debian 12 repository package lists
// ---------------------------------------------------------------------------

static bool streamXzLines(const QString &path, const std::function<void(const QString &)> &onLine) {
    QString xz = whichCmd("xz");
    if (xz.isEmpty()) return false;
    QProcess p;
    p.start(xz, {"-dc", path});
    if (!p.waitForStarted(3000)) return false;
    QByteArray buf;
    auto drain = [&](bool all) {
        int nl;
        while ((nl = buf.indexOf('\n')) >= 0) {
            QString line = QString::fromUtf8(buf.left(nl));
            buf.remove(0, nl + 1);
            if (line.endsWith('\r')) line.chop(1);
            onLine(line);
        }
        if (all && !buf.isEmpty()) {
            QString line = QString::fromUtf8(buf);
            buf.clear();
            if (line.endsWith('\r')) line.chop(1);
            onLine(line);
        }
    };
    while (p.state() != QProcess::NotRunning) {
        if (p.waitForReadyRead(250)) {
            buf += p.readAllStandardOutput();
            drain(false);
        }
    }
    buf += p.readAllStandardOutput();
    drain(true);
    p.waitForFinished(500);
    return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
}

static QList<App> parsePackagesStream(const QString &path, const QString &sourceName) {
    QList<App> apps;
    QHash<QString, QString> fields;
    QStringList descLines;
    bool inDesc = false;
    auto flush = [&]() {
        const QString name = fields.value("Package");
        if (name.isEmpty()) { fields.clear(); descLines.clear(); return; }
        App a;
        a.id = name;
        a.kind = "apt";
        a.name = name;
        const QString section = fields.value("Section", "misc").split('/').last();
        a.cat = categoryForSection(section);
        a.icon = "package-x-generic";
        a.size = formatSize(fields.value("Installed-Size", fields.value("Size", "0")).toLongLong());
        a.source = sourceName;
        a.version = fields.value("Version");
        a.featured = false;
        QString d = descLines.isEmpty() ? QString() : descLines.first().trimmed();
        if (d.size() > 180) d = d.left(177).trimmed() + "...";
        a.desc = d.isEmpty() ? ("Debian 12 package " + name + ".") : d;
        QStringList rest = descLines.mid(1);
        QString longD = formatLongDesc(rest);
        if (longD.size() > 1200) longD = longD.left(1197).trimmed() + "...";
        a.longDesc = longD;
        apps << a;
        fields.clear();
        descLines.clear();
    };
    streamXzLines(path, [&](const QString &line) {
        if (line.isEmpty()) {
            if (!fields.isEmpty()) flush();
            inDesc = false;
            return;
        }
        if (line.startsWith(' ') || line.startsWith('\t')) {
            if (inDesc) {
                const QString text = line.trimmed();
                if (text == ".") descLines << "";
                else if (!text.isEmpty()) descLines << text;
            }
            return;
        }
        inDesc = false;
        int colon = line.indexOf(": ");
        QString key, value;
        if (colon >= 0) { key = line.left(colon); value = line.mid(colon + 2); }
        else if (line.endsWith(':')) { key = line.left(line.size() - 1); value = ""; }
        else return;
        if (key == "Description") {
            inDesc = true;
            if (!value.trimmed().isEmpty()) { descLines.clear(); descLines << value.trimmed(); }
        } else if (key == "Package" || key == "Version" || key == "Section" ||
                   key == "Installed-Size" || key == "Size") {
            fields.insert(key, value.trimmed());
        }
    });
    if (!fields.isEmpty()) flush();
    return apps;
}

static void applyTranslationFile(const QString &path, const QHash<QString, int> &byId, QList<App> &apps) {
    QString pkg;
    QStringList lines;
    bool inDesc = false;
    auto flush = [&]() {
        if (!pkg.isEmpty() && lines.size() > 1) {
            const int idx = byId.value(pkg, -1);
            if (idx >= 0 && idx < apps.size() && apps[idx].longDesc.trimmed().isEmpty()) {
                QString text = formatLongDesc(lines.mid(1));
                if (!text.isEmpty()) {
                    if (text.size() > 700) text = text.left(697).trimmed() + "...";
                    apps[idx].longDesc = text;
                }
            }
        }
        pkg.clear();
        lines.clear();
    };
    streamXzLines(path, [&](const QString &line) {
        if (line.isEmpty()) { flush(); inDesc = false; return; }
        if (line.startsWith(' ') || line.startsWith('\t')) {
            if (inDesc) {
                const QString text = line.trimmed();
                if (text == ".") lines << "";
                else if (!text.isEmpty()) lines << text;
            }
            return;
        }
        inDesc = false;
        int colon = line.indexOf(": ");
        if (colon < 0) return;
        const QString key = line.left(colon);
        const QString value = line.mid(colon + 2);
        if (key == "Package") pkg = value.trimmed();
        else if (key == "Description") {
            inDesc = true;
            lines.clear();
            if (!value.trimmed().isEmpty()) lines << value.trimmed();
        }
    });
    flush();
}

static QList<App> loadDebianRepo(bool force, QString *errorOut) {
    const QString cache = repoCacheDir();
    QDir().mkpath(cache);
    static const QStringList components = {"main", "contrib", "non-free"};
    QList<App> result;
    QSet<QString> seen;
    QString lastError;
    for (const QString &component : components) {
        const QString url = QStringLiteral("https://deb.debian.org/debian/dists/bookworm/%1/binary-amd64/Packages.xz").arg(component);
        const QString path = cache + "/bookworm-" + component + "-Packages.xz";
        QFileInfo fi(path);
        const bool stale = !fi.isFile() || force ||
            fi.lastModified().secsTo(QDateTime::currentDateTime()) > REPO_MAX_AGE;
        if (stale) {
            if (!downloadFile(url, path, 120)) lastError = "Could not download the " + component + " package list.";
            if (!QFileInfo::exists(path)) continue;
        }
        const QString tpath = cache + "/bookworm-" + component + "-Translation-en.xz";
        const QString turl = QString(url).replace("/binary-amd64/Packages.xz", "/i18n/Translation-en.xz");
        QFileInfo tfi(tpath);
        const bool tstale = !tfi.isFile() || force ||
            tfi.lastModified().secsTo(QDateTime::currentDateTime()) > REPO_MAX_AGE;
        if (tstale) downloadFile(turl, tpath, 120);
        const QString sourceName = component == "main" ? "Debian 12 repo"
                                                       : QStringLiteral("Debian 12 (%1)").arg(component);
        QList<App> parsed = parsePackagesStream(path, sourceName);
        QList<App> kept;
        QHash<QString, int> byId;
        for (int i = 0; i < parsed.size(); ++i) {
            const App &a = parsed.at(i);
            if (seen.contains(a.id)) continue;
            seen.insert(a.id);
            byId.insert(a.id, kept.size());
            kept << a;
        }
        if (QFileInfo::exists(tpath)) applyTranslationFile(tpath, byId, kept);
        result += kept;
    }
    if (result.isEmpty()) {
        if (errorOut) *errorOut = lastError.isEmpty() ? "The Debian package list is empty." : lastError;
        return {};
    }
#ifdef __GLIBC__
    malloc_trim(0);
#endif
    return result;
}

// ---------------------------------------------------------------------------
// sabyOS Community index
// ---------------------------------------------------------------------------

struct CommunityResult {
    QList<App> apps;
    QList<App> themes;
    QString error;
    QString note;
};

static bool validAppId(const QString &id) {
    static const QRegularExpression re(QStringLiteral("^[a-z0-9][a-z0-9._+-]{1,80}$"));
    return re.match(id).hasMatch();
}
static bool validHex64(const QString &s) {
    static const QRegularExpression re(QStringLiteral("^[0-9a-f]{64}$"));
    return re.match(s).hasMatch();
}

static QString safeColor(const QString &value, const QString &fallback) {
    static const QRegularExpression re(HEX_COLOR_RE);
    const QString v = value.trimmed();
    return re.match(v).hasMatch() ? v : fallback;
}

static QString simplified(const QString &s) {
    return s.simplified();
}

static CommunityResult parseCommunityIndex(const QByteArray &raw) {
    CommunityResult res;
    QJsonParseError perr;
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &perr);
    if (perr.error != QJsonParseError::NoError || !doc.isObject()) {
        res.error = "The community index is not valid JSON.";
        return res;
    }
    const QJsonObject root = doc.object();
    const QJsonValue appsVal = root.value("apps");
    if (!appsVal.isArray()) {
        res.error = "the community index has no apps list";
        return res;
    }
    int bad = 0;
    QSet<QString> seen;
    const QJsonArray appsArr = appsVal.toArray();
    for (const QJsonValue &v : appsArr) {
        if (!v.isObject()) { ++bad; continue; }
        const QJsonObject e = v.toObject();
        QString appid = e.value("id").toString().trimmed().toLower();
        const QString name = simplified(e.value("name").toString());
        const QString desc = simplified(e.value("description").toString());
        const QString kind = e.value("kind").toString().trimmed().toLower();
        const QString ref = e.value("ref").toString().trimmed();
        QString author = simplified(e.value("author").toString());
        if (author.isEmpty()) author = "Community";
        if (author.size() > 60) author = author.left(60);
        if (!validAppId(appid) || name.isEmpty() || desc.isEmpty()) { ++bad; continue; }
        QString storeKind, storeId;
        QJsonObject rawEntry;
        if (kind == "apt") {
            static const QRegularExpression pkgRe(QStringLiteral("^[a-z0-9][a-z0-9+.-]+$"));
            if (!pkgRe.match(ref).hasMatch()) { ++bad; continue; }
            storeKind = "apt"; storeId = ref;
        } else if (kind == "flatpak") {
            static const QRegularExpression fpRe(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._+-]*$"));
            if (!fpRe.match(ref).hasMatch()) { ++bad; continue; }
            storeKind = "flatpak"; storeId = ref;
        } else if (kind == "deb" || kind == "appimage" || kind == "ssf2" ||
                   kind == "ssf2-linux" || kind == "windows") {
            bool ws = false;
            for (const QChar &c : ref) if (c.isSpace()) { ws = true; break; }
            const QString sha = e.value("sha256").toString().trimmed().toLower();
            if (!ref.startsWith("https://") || ws || !validHex64(sha)) { ++bad; continue; }
            storeKind = "community-" + kind; storeId = appid;
            rawEntry = e;
            rawEntry.insert("kind", kind);
            rawEntry.insert("id", appid);
        } else {
            ++bad; continue;
        }
        if (seen.contains(appid)) continue;
        seen.insert(appid);
        App a;
        a.id = storeId; a.kind = storeKind; a.name = name; a.desc = desc;
        QString cat = e.value("category").toString();
        if (cat.isEmpty()) cat = "Apps";
        // Python str.title(): capitalize each word.
        QStringList parts = cat.split(' ', Qt::SkipEmptyParts);
        for (QString &p : parts) if (!p.isEmpty()) p = p.left(1).toUpper() + p.mid(1).toLower();
        cat = parts.join(' ');
        if (!(cat == "Apps" || cat == "Games" || cat == "Creativity" || cat == "Developer" || cat == "System"))
            cat = "Apps";
        a.cat = cat;
        QString icon = e.value("icon").toString();
        static const QRegularExpression iconRe(QStringLiteral("^[A-Za-z0-9._+-]+$"));
        a.icon = iconRe.match(icon).hasMatch() ? icon : "package-x-generic";
        a.size = e.value("size").toString();
        if (a.size.isEmpty()) a.size = "Community app";
        a.featured = false;
        a.community = true;
        a.source = "Community \u2022 " + author;
        a.author = author;
        a.homepage = e.value("homepage").toString();
        a.version = e.value("version").toString();
        a.license = e.value("license").toString();
        QString longD = simplified(!e.value("long_description").toString().isEmpty()
                                   ? e.value("long_description").toString()
                                   : e.value("details").toString());
        if (!longD.isEmpty()) a.longDesc = longD.left(2500);
        const QJsonValue shotsV = e.value("screenshots");
        if (shotsV.isArray()) {
            for (const QJsonValue &sv : shotsV.toArray()) {
                const QString shot = sv.toString();
                if (shot.startsWith("https://") && shot.size() < 500 && !a.screenshots.contains(shot))
                    a.screenshots << shot;
                if (a.screenshots.size() >= 6) break;
            }
        }
        if (storeKind.startsWith("community-")) a.rawEntry = rawEntry;
        res.apps << a;
    }
    const QJsonValue themesVal = root.value("themes");
    if (themesVal.isArray()) {
        QSet<QString> tseen;
        static const QRegularExpression tidRe(THEME_ID_RE);
        for (const QJsonValue &tv : themesVal.toArray()) {
            if (!tv.isObject()) continue;
            const QJsonObject e = tv.toObject();
            const QString tid = e.value("id").toString().trimmed().toLower();
            const QString name = simplified(e.value("name").toString());
            const QString desc = simplified(e.value("description").toString());
            QString url = e.value("manifest").toString().trimmed();
            if (url.isEmpty()) url = e.value("manifest_url").toString().trimmed();
            if (url.isEmpty()) url = e.value("ref").toString().trimmed();
            const QString sha = e.value("sha256").toString().trimmed().toLower();
            if (!tidRe.match(tid).hasMatch() || tseen.contains(tid) || name.isEmpty() ||
                desc.isEmpty() || !url.startsWith("https://") || !validHex64(sha)) continue;
            QString preview = e.value("preview").toString().trimmed();
            if (preview.isEmpty()) preview = e.value("preview_url").toString().trimmed();
            App a;
            a.id = tid; a.kind = "theme"; a.name = name.left(60); a.cat = "Customization";
            a.desc = desc.left(300);
            a.longDesc = simplified(e.value("long_description").toString()).left(2000);
            QString author = simplified(e.value("author").toString());
            a.author = (author.isEmpty() ? "Community" : author).left(60);
            a.version = e.value("version").toString("1.0").left(20);
            a.base = e.value("base").toString("saby-green").left(20);
            a.accent = safeColor(e.value("accent").toString(), "#2be879");
            a.background = safeColor(e.value("background").toString(), "#07110c");
            a.text = safeColor(e.value("text").toString(), "#e8f6ee");
            a.manifestUrl = url; a.sha256 = sha;
            a.previewUrl = preview.startsWith("https://") ? preview : QString();
            a.icon = "preferences-desktop-theme"; a.featured = false;
            a.source = "Community theme"; a.size = "Theme";
            a.community = true;
            res.themes << a;
            tseen.insert(tid);
        }
    }
    if (bad > 0) res.note = QStringLiteral("Skipped %1 invalid community entries.").arg(bad);
    return res;
}

static CommunityResult bundledCommunity() {
    CommunityResult res;
    const QString path = Theme::rootPath(COMMUNITY_FALLBACK);
    QFile f(path);
    if (f.open(QIODevice::ReadOnly)) res = parseCommunityIndex(f.readAll());
    return res;
}

static void mergeBundled(CommunityResult &res) {
    const CommunityResult extra = bundledCommunity();
    if (extra.apps.isEmpty() && extra.themes.isEmpty()) return;
    QSet<QString> appIds, themeIds;
    for (const App &a : res.apps) appIds.insert(a.id);
    for (const App &t : res.themes) themeIds.insert(t.id);
    for (const App &a : extra.apps) if (!appIds.contains(a.id)) { res.apps << a; appIds.insert(a.id); }
    for (const App &t : extra.themes) if (!themeIds.contains(t.id)) { res.themes << t; themeIds.insert(t.id); }
}

static void cacheCommunityRaw(const QByteArray &raw) {
    QDir().mkpath(repoCacheDir());
    const QString cache = repoCacheDir() + "/community.json";
    const QString tmp = cache + ".part";
    if (writeTextFile(tmp, raw)) { QFile::remove(cache); QFile::rename(tmp, cache); }
}

static CommunityResult loadCommunityRepo() {
    QDir().mkpath(repoCacheDir());
    const QString cache = repoCacheDir() + "/community.json";
    const QString local = QString::fromLocal8Bit(qgetenv("SABYOS_COMMUNITY_FILE")).trimmed();
    QStringList urls;
    if (!local.isEmpty()) urls << local;
    else urls << COMMUNITY_INDEX_URL;
    QStringList errors;
    for (const QString &url : urls) {
        QByteArray raw;
        if (url.startsWith("file:") || !(url.startsWith("http://") || url.startsWith("https://"))) {
            QFile f(url.startsWith("file:") ? QUrl(url).toLocalFile() : url);
            if (!f.open(QIODevice::ReadOnly)) { errors << "Could not open " + url; continue; }
            raw = f.readAll();
        } else {
            raw = httpGet(url, 20);
            if (raw.isEmpty()) { errors << "Could not download the community index"; continue; }
        }
        CommunityResult res = parseCommunityIndex(raw);
        if (!res.error.isEmpty()) { errors << res.error; continue; }
        if (local.isEmpty()) {
            cacheCommunityRaw(raw);
            mergeBundled(res);
        }
        return res;
    }
    const QString lastError = errors.isEmpty() ? QString() : errors.last();
    QFile cacheFile(cache);
    if (cacheFile.open(QIODevice::ReadOnly)) {
        CommunityResult res = parseCommunityIndex(cacheFile.readAll());
        if (res.error.isEmpty()) {
            if (local.isEmpty()) mergeBundled(res);
            res.note = QStringLiteral("Using the saved community copy (%1)").arg(lastError);
            return res;
        }
    }
    QFile fb(Theme::rootPath(COMMUNITY_FALLBACK));
    if (fb.open(QIODevice::ReadOnly)) {
        CommunityResult res = parseCommunityIndex(fb.readAll());
        if (res.error.isEmpty()) {
            res.note = lastError;
            return res;
        }
    }
    CommunityResult empty;
    empty.error = lastError.isEmpty() ? "The community index is not available." : lastError;
    return empty;
}

// ---------------------------------------------------------------------------
// Installed packages, desktop entries and launch commands
// ---------------------------------------------------------------------------

static QSet<QString> installedPackages() {
    QSet<QString> packages;
    const CmdResult r = runCmd("dpkg-query", {"-W", "-f=${Package}\\t${Status}\\n"}, 10000);
    if (!r.started) return packages;
    for (const QString &line : QString::fromUtf8(r.out).split('\n')) {
        const int tab = line.indexOf('\t');
        if (tab >= 0 && line.mid(tab + 1).contains("install ok installed"))
            packages.insert(line.left(tab).trimmed());
    }
    return packages;
}

static QSet<QString> installedFlatpaks() {
    QSet<QString> flatpaks;
    const QString fp = whichCmd("flatpak");
    if (fp.isEmpty()) return flatpaks;
    const CmdResult r = runCmd(fp, {"list", "--app", "--columns=application"}, 10000);
    if (!r.started) return flatpaks;
    for (const QString &line : QString::fromUtf8(r.out).split('\n')) {
        const QString t = line.trimmed();
        if (!t.isEmpty()) flatpaks.insert(t);
    }
    return flatpaks;
}

struct DesktopInfo {
    QString exec, tryexec, name, path;
    bool nodisplay = false, hidden = false, terminal = false;
    QString type;
};

static DesktopInfo parseDesktopFile(const QString &path) {
    DesktopInfo info;
    info.path = path;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) { info.exec = QStringLiteral("__missing__"); return info; }
    QString section;
    while (!f.atEnd()) {
        const QString line = QString::fromUtf8(f.readLine()).trimmed();
        if (line.isEmpty() || line.startsWith('#')) continue;
        if (line.startsWith('[') && line.endsWith(']')) { section = line.mid(1, line.size() - 2); continue; }
        if (section != "Desktop Entry") continue;
        const int eq = line.indexOf('=');
        if (eq < 0) continue;
        const QString key = line.left(eq).trimmed();
        const QString value = line.mid(eq + 1).trimmed();
        if (key == "Exec") info.exec = value;
        else if (key == "TryExec") info.tryexec = value;
        else if (key == "Name") info.name = value;
        else if (key == "NoDisplay") info.nodisplay = value.toLower() == "true";
        else if (key == "Hidden") info.hidden = value.toLower() == "true";
        else if (key == "Terminal") info.terminal = value.toLower() == "true";
        else if (key == "Type") info.type = value;
    }
    if (info.hidden || info.exec.isEmpty()) info.exec = QString();
    return info;
}

static QStringList execArgv(const QString &execLine) {
    QStringList tokens;
    QString cur;
    bool inTok = false;
    QChar quote;
    for (int i = 0; i < execLine.size(); ++i) {
        const QChar c = execLine.at(i);
        if (!quote.isNull()) {
            if (c == quote) { quote = QChar(); continue; }
            if (c == '\\' && quote == '"' && i + 1 < execLine.size()) { cur += execLine.at(++i); continue; }
            cur += c;
            inTok = true;
            continue;
        }
        if (c == '"' || c == '\'') { quote = c; inTok = true; continue; }
        if (c == '\\' && i + 1 < execLine.size()) { cur += execLine.at(++i); inTok = true; continue; }
        if (c.isSpace()) {
            if (inTok) { tokens << cur; cur.clear(); inTok = false; }
            continue;
        }
        cur += c;
        inTok = true;
    }
    if (inTok) tokens << cur;
    static const QRegularExpression fieldRe(QStringLiteral("%[fFuUdDnNickvm]"));
    QStringList out;
    for (QString t : tokens) {
        t.remove(fieldRe);
        if (!t.isEmpty()) out << t;
    }
    static const QRegularExpression envRe(QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*="));
    while (!out.isEmpty() && (out.first() == "env" || envRe.match(out.first()).hasMatch()))
        out.removeFirst();
    return out;
}

static QStringList desktopDirFiles() {
    const QStringList dirs = {"/usr/share/applications", "/usr/local/share/applications",
                              QDir::homePath() + "/.local/share/applications",
                              "/var/lib/flatpak/exports/share/applications"};
    QStringList out;
    for (const QString &dir : dirs) {
        QDir d(dir);
        if (!d.exists()) continue;
        for (const QString &name : d.entryList({"*.desktop"}, QDir::Files, QDir::Name))
            out << dir + "/" + name;
    }
    return out;
}

struct DesktopMatch {
    bool found = false;
    QStringList argv;
    DesktopInfo info;
};

static DesktopMatch findDesktopEntry(const QStringList &execNames, const QStringList &preferIds = {}) {
    DesktopMatch best;
    QSet<QString> names;
    for (const QString &n : execNames) if (!n.isEmpty()) names.insert(QFileInfo(n).fileName());
    if (names.isEmpty()) return best;
    struct Cand { int negScore; int len; QString base; DesktopMatch m; };
    QList<Cand> cands;
    for (const QString &path : desktopDirFiles()) {
        DesktopInfo info = parseDesktopFile(path);
        if (info.exec.isEmpty()) continue;
        if (!info.type.isEmpty() && info.type != "Application") continue;
        const QStringList argv = execArgv(info.exec);
        if (argv.isEmpty() || !names.contains(QFileInfo(argv.first()).fileName())) continue;
        if (!info.tryexec.isEmpty() && whichCmd(info.tryexec).isEmpty()) continue;
        const QString base = QFileInfo(path).fileName();
        int score = 0;
        if (preferIds.contains(base)) score += 10;
        if (!info.nodisplay) score += 5;
        const QString b0 = QFileInfo(argv.first()).fileName();
        if (b0 != "sh" && b0 != "bash") score += 1;
        DesktopMatch m; m.found = true; m.argv = argv; m.info = info;
        cands.append({-score, argv.size(), base, m});
    }
    if (cands.isEmpty()) return best;
    std::sort(cands.begin(), cands.end(), [](const Cand &a, const Cand &b) {
        if (a.negScore != b.negScore) return a.negScore < b.negScore;
        if (a.len != b.len) return a.len < b.len;
        return a.base < b.base;
    });
    return cands.first().m;
}

static QStringList packageExecNames(const QString &pkg) {
    QStringList names{pkg};
    const CmdResult r = runCmd("dpkg-query", {"-L", pkg}, 8000);
    if (!r.started) return names;
    for (const QString &raw : QString::fromUtf8(r.out).split('\n')) {
        const QString line = raw.trimmed();
        if (!line.contains('/')) continue;
        if (!(line.startsWith("/usr/bin/") || line.startsWith("/usr/games/") ||
              line.startsWith("/bin/") || line.startsWith("/usr/sbin/") ||
              line.startsWith("/usr/local/bin/") || line.startsWith("/opt/"))) continue;
        if (isExecFile(line)) names << QFileInfo(line).fileName();
    }
    return names;
}

static QString communityDebPackage(const QString &appid) {
    const QString marker = QStringLiteral("/var/lib/sabyos/community/%1.installed").arg(appid);
    QFile f(marker);
    if (!f.open(QIODevice::ReadOnly)) return QString();
    static const QRegularExpression pkgRe(QStringLiteral("^[a-z0-9][a-z0-9+.-]+$"));
    while (!f.atEnd()) {
        const QString line = QString::fromUtf8(f.readLine()).trimmed();
        if (line.startsWith("package=")) {
            const QString pkg = line.mid(8).trimmed();
            if (pkgRe.match(pkg).hasMatch()) return pkg;
        }
    }
    return QString();
}

struct LaunchCmd {
    bool ok = false;
    QStringList argv;
    bool terminal = false;
};

static LaunchCmd launchCommandFor(const App &app) {
    LaunchCmd out;
    const QString kind = app.kind, appid = app.id;
    if (kind == "flatpak") { out.ok = true; out.argv = QStringList{"flatpak", "run", appid}; return out; }
    if (kind == "kwallet") {
        DesktopMatch m = findDesktopEntry({"kwalletmanager5", "kwalletmanager"}, {"org.kde.kwalletmanager5.desktop"});
        if (m.found) { out.ok = true; out.argv = m.argv; out.terminal = m.info.terminal; }
        return out;
    }
    if (kind == "apt") {
        DesktopMatch m = findDesktopEntry(packageExecNames(appid), {appid + ".desktop"});
        if (m.found) { out.ok = true; out.argv = m.argv; out.terminal = m.info.terminal; }
        return out;
    }
    if (kind == "steam") {
        for (const QString &cand : {"steam", "steam-launcher"}) {
            const QString prog = whichCmd(cand);
            if (!prog.isEmpty()) { out.ok = true; out.argv = QStringList{prog}; return out; }
        }
        DesktopMatch m = findDesktopEntry({"steam"}, {"steam.desktop"});
        if (m.found) { out.ok = true; out.argv = m.argv; return out; }
        return out;
    }
    auto simple = [&](const QString &path) {
        if (QFileInfo::exists(path)) { out.ok = true; out.argv = QStringList{path}; }
        return out;
    };
    if (kind == "community-appimage") return simple(QStringLiteral("/opt/sabyos-community/%1.run").arg(appid));
    if (kind == "community-windows") return simple(QStringLiteral("/opt/sabyos-community/%1/run").arg(appid));
    if (kind == "ssf2" || kind == "community-ssf2") return simple("/opt/ssf2-win/run-ssf2");
    if (kind == "ssf2-linux" || kind == "community-ssf2-linux") return simple("/opt/ssf2-linux/run-ssf2");
    if (kind == "extension") {
        if (appid == "gaming") { App steam; steam.kind = "steam"; steam.id = "steam"; return launchCommandFor(steam); }
        QStringList names, ids;
        if (appid == "office") { names = QStringList{"libreoffice-startcenter", "libreoffice", "soffice"}; ids = QStringList{"libreoffice-startcenter.desktop", "libreoffice-writer.desktop"}; }
        else if (appid == "media") { names = QStringList{"vlc"}; ids = QStringList{"vlc.desktop"}; }
        else return out;
        DesktopMatch m = findDesktopEntry(names, ids);
        if (m.found) { out.ok = true; out.argv = m.argv; out.terminal = m.info.terminal; }
        return out;
    }
    if (kind == "community-deb") {
        const QString pkg = communityDebPackage(appid);
        if (!pkg.isEmpty()) { App a; a.kind = "apt"; a.id = pkg; return launchCommandFor(a); }
    }
    return out;
}

static bool canUninstallKind(const App &app) {
    const QString &kind = app.kind;
    if (kind == "apt" || kind == "flatpak" || kind == "lxde" || kind == "steam" ||
        kind == "winetricks" || kind == "kwallet" || kind == "community-appimage" ||
        kind == "community-ssf2" || kind == "community-ssf2-linux" || kind == "community-windows") {
        if (kind == "apt" && app.id == "sabyos-store") return false;
        return true;
    }
    if (kind == "community-deb") return !communityDebPackage(app.id).isEmpty();
    if (kind == "theme") return QFileInfo::exists(SYSTEM_THEMES_DIR + "/" + app.id + "/theme.json");
    return false;
}

static bool mediaKindsFor(const App &app) {
    if (!app.screenshots.isEmpty()) return true;
    return app.kind == "apt" || app.kind == "flatpak" || app.kind == "lxde" || app.kind == "winetricks";
}

// ---------------------------------------------------------------------------
// Media (screenshots and longer descriptions)
// ---------------------------------------------------------------------------

struct MediaResult { QStringList paths; QString detail; };

static QJsonDocument fetchCachedJson(const QString &key, const QString &url, bool *ok = nullptr) {
    QDir().mkpath(screenshotCacheDir());
    const QString path = screenshotCacheDir() + "/" + key + ".json";
    QFileInfo fi(path);
    if (fi.isFile() && fi.lastModified().secsTo(QDateTime::currentDateTime()) < MEDIA_MAX_AGE) {
        QFile f(path);
        if (f.open(QIODevice::ReadOnly)) {
            QJsonParseError err;
            const QJsonDocument d = QJsonDocument::fromJson(f.readAll(), &err);
            if (err.error == QJsonParseError::NoError) { if (ok) *ok = true; return d; }
        }
    }
    const QByteArray raw = httpGet(url, 15);
    if (!raw.isEmpty()) {
        QJsonParseError err;
        const QJsonDocument d = QJsonDocument::fromJson(raw, &err);
        if (err.error == QJsonParseError::NoError) {
            const QString tmp = path + ".part";
            if (writeTextFile(tmp, raw)) { QFile::remove(path); QFile::rename(tmp, path); }
            if (ok) *ok = true;
            return d;
        }
    }
    if (fi.isFile()) {
        QFile f(path);
        if (f.open(QIODevice::ReadOnly)) {
            QJsonParseError err;
            const QJsonDocument d = QJsonDocument::fromJson(f.readAll(), &err);
            if (err.error == QJsonParseError::NoError) { if (ok) *ok = true; return d; }
        }
    }
    if (ok) *ok = false;
    return QJsonDocument();
}

static QString downloadImage(const QString &url) {
    QDir().mkpath(screenshotCacheDir());
    const QString ext = url.toLower().contains(".png") ? ".png" : ".jpg";
    const QString name = QString::fromLatin1(QCryptographicHash::hash(url.toUtf8(), QCryptographicHash::Sha1).toHex()) + ext;
    const QString path = screenshotCacheDir() + "/" + name;
    if (QFileInfo::exists(path) && QFileInfo(path).size() > 1000) return path;
    const QByteArray data = httpGet(url, 20, 6 * 1024 * 1024);
    if (data.size() < 1000) return QString();
    const QString tmp = path + ".part";
    if (!writeTextFile(tmp, data)) return QString();
    QFile::remove(path);
    if (!QFile::rename(tmp, path)) { QFile::remove(tmp); return QString(); }
    return path;
}

static MediaResult loadAppMedia(const App &app) {
    MediaResult res;
    QStringList urls;
    if (!app.screenshots.isEmpty()) {
        urls = app.screenshots.mid(0, 4);
    } else if (app.kind == "flatpak") {
        const QString key = "flatpak-" + sanitizeKey(app.id);
        const QJsonDocument d = fetchCachedJson(key, QString(FLATHUB_APPSTREAM_API).arg(QString::fromLatin1(QUrl::toPercentEncoding(app.id, ".-_"))));
        if (d.isObject()) {
            const QJsonObject o = d.object();
            const QJsonArray shots = o.value("screenshots").toArray();
            for (const QJsonValue &sv : shots) {
                if (urls.size() >= 4) break;
                if (!sv.isObject()) continue;
                const QJsonArray sizes = sv.toObject().value("sizes").toArray();
                QString pick;
                for (int want : {752, 624, 1248, 224}) {
                    for (const QJsonValue &szv : sizes) {
                        const QJsonObject sz = szv.toObject();
                        const QString src = sz.value("src").toString();
                        if (sz.value("width").toInt() == want && src.startsWith("https://")) { pick = src; break; }
                    }
                    if (!pick.isEmpty()) break;
                }
                if (pick.isEmpty()) {
                    for (const QJsonValue &szv : sizes) {
                        const QString src = szv.toObject().value("src").toString();
                        if (src.startsWith("https://")) { pick = src; break; }
                    }
                }
                if (!pick.isEmpty()) urls << pick;
            }
            QString detail = stripHtml(o.value("description").toString());
            if (detail.size() > 2500) detail = detail.left(2497).trimmed() + "...";
            res.detail = detail;
        }
    } else if (app.kind == "apt" || app.kind == "lxde" || app.kind == "winetricks") {
        const QString key = "deb-" + sanitizeKey(app.id);
        const QJsonDocument d = fetchCachedJson(key, QString(DEBIAN_SHOTS_API).arg(QString::fromLatin1(QUrl::toPercentEncoding(app.id, "+.-_"))));
        if (d.isObject()) {
            const QJsonArray shots = d.object().value("screenshots").toArray();
            for (const QJsonValue &sv : shots) {
                if (urls.size() >= 4) break;
                if (!sv.isObject()) continue;
                const QJsonObject o = sv.toObject();
                QString url = o.value("screenshot_image_url").toString();
                if (url.isEmpty()) url = o.value("small_image_url").toString();
                if (url.startsWith("https://")) urls << url;
            }
        }
    }
    for (const QString &url : urls) {
        const QString p = downloadImage(url);
        if (!p.isEmpty()) res.paths << p;
    }
    return res;
}

// ---------------------------------------------------------------------------
// Dialogs and cards
// ---------------------------------------------------------------------------

class StoreWindow;

class AppCard : public QFrame {
public:
    App app;
    QPushButton *button = nullptr;
    AppCard(const App &a, bool installed, std::function<void(const App &)> onInstall,
            std::function<void(const App &)> onOpen, QWidget *parent = nullptr);
    void setBusy(const QString &text) { if (button) { button->setText(text); button->setEnabled(false); } }

protected:
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    std::function<void(const App &)> m_open;
};

AppCard::AppCard(const App &a, bool installed, std::function<void(const App &)> onInstall,
                 std::function<void(const App &)> onOpen, QWidget *parent)
    : QFrame(parent), app(a), m_open(onOpen) {
    setObjectName("card");
    setMinimumHeight(188);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    if (onOpen) {
        setCursor(Qt::PointingHandCursor);
        setToolTip("Click for details, screenshots and more options");
    }
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(7);
    auto *top = new QHBoxLayout();
    top->setSpacing(10);
    auto *icon = new QLabel();
    icon->setFixedSize(48, 48);
    QIcon qicon = QIcon::fromTheme(app.icon);
    if (qicon.isNull()) qicon = QIcon::fromTheme("system-software-install");
    if (qicon.isNull()) qicon = QIcon(gTheme.iconPath("sabyos-store", 64));
    icon->setPixmap(qicon.pixmap(48, 48));
    icon->setAlignment(Qt::AlignCenter);
    top->addWidget(icon);
    auto *titles = new QVBoxLayout();
    titles->setSpacing(2);
    auto *name = new QLabel(app.name);
    name->setObjectName("appName");
    name->setWordWrap(true);
    titles->addWidget(name);
    QString sourceLabel = app.source;
    if (sourceLabel.isEmpty()) sourceLabel = (app.kind == "flatpak") ? "Flathub" : "Debian curated";
    auto *meta = new QLabel(QStringLiteral("%1  \u2022  %2  \u2022  %3").arg(app.cat, app.size, sourceLabel));
    meta->setObjectName("appMeta");
    meta->setWordWrap(true);
    meta->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    titles->addWidget(meta);
    top->addLayout(titles, 1);
    layout->addLayout(top);
    auto *desc = new QLabel(app.desc);
    desc->setObjectName("appDesc");
    desc->setWordWrap(true);
    desc->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    layout->addWidget(desc, 1);
    auto *bottom = new QHBoxLayout();
    bottom->addStretch(1);
    if (onOpen) {
        auto *details = new QPushButton("Details");
        details->setObjectName("installedBtn");
        details->setStyleSheet(gTheme.qss("QPushButton { background-color: @button_bg; color: @text_sub; "
            "border: 1px solid @border_soft; border-radius: 4px; padding: 7px 14px; }"
            "QPushButton:hover { background-color: @button_hover_bg; color: @selection_text; "
            "border-color: @accent; }"));
        QObject::connect(details, &QPushButton::clicked, this, [this]() { if (m_open) m_open(app); });
        bottom->addWidget(details);
    }
    const QString buttonText = !app.buttonLabel.isEmpty() ? app.buttonLabel : (installed ? "Installed" : "Install");
    button = new QPushButton(buttonText);
    button->setObjectName(installed ? "installedBtn" : "primary");
    button->setEnabled(!installed || !app.buttonLabel.isEmpty());
    button->setMinimumWidth(110);
    if (installed) {
        button->setStyleSheet(gTheme.qss("QPushButton { background-color: @bg_card; color: @good; "
            "border: 1px solid @border; border-radius: 4px; padding: 7px 14px; }"
            "QPushButton:disabled { background-color: @bg_card; color: @good; border: 1px solid @border; }"));
    } else {
        button->setStyleSheet(gTheme.qss("QPushButton { background-color: @accent; color: @accent_text; "
            "border: 1px solid @accent; border-radius: 4px; padding: 7px 14px; font-weight: 600; }"
            "QPushButton:hover { background-color: @accent_hover; border-color: @accent_hover; }"
            "QPushButton:pressed { background-color: @accent_pressed; }"
            "QPushButton:disabled { background-color: @button_hover_bg; color: @text_card_title; border-color: @accent; }"));
    }
    QObject::connect(button, &QPushButton::clicked, this, [this, onInstall]() { if (onInstall) onInstall(app); });
    bottom->addWidget(button);
    layout->addLayout(bottom);
}

void AppCard::mouseReleaseEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton && m_open) m_open(app);
    QFrame::mouseReleaseEvent(event);
}

class AppDetailDialog : public QDialog {
public:
    AppDetailDialog(StoreWindow *store, const App &app);
private:
    StoreWindow *m_store;
    App m_app;
    QLabel *m_desc = nullptr;
    QLabel *m_shotsTitle = nullptr;
    QLabel *m_shotsNote = nullptr;
    QVBoxLayout *m_shotsBox = nullptr;
    bool m_hasDetail = false;
    void mediaLoaded(const MediaResult &res);
};

class WineManagerDialog : public QDialog {
public:
    explicit WineManagerDialog(StoreWindow *store);
    void reload();
private:
    StoreWindow *m_store;
    QVBoxLayout *m_rows = nullptr;
    struct VersionInfo { QString id, name, dest, size, note; };
    QList<VersionInfo> versions() const;
    bool installed(const VersionInfo &v) const;
    QString active() const;
    void act(const VersionInfo &v, const QString &kind);
};

class WinLayerDialog : public QDialog {
public:
    explicit WinLayerDialog(StoreWindow *store);
    void reload();
private:
    StoreWindow *m_store;
    QVBoxLayout *m_rows = nullptr;
    struct CompInfo { QString id, name, size, source, note; };
    QList<CompInfo> components() const;
    bool installed(const CompInfo &c) const;
};

class ThemeCreateDialog : public QDialog {
public:
    explicit ThemeCreateDialog(QWidget *parent = nullptr);
    bool buildTheme(QString *tmp, App *theme, QString *err);
private:
    QLineEdit *m_name = nullptr;
    QComboBox *m_base = nullptr;
    QLineEdit *m_description = nullptr;
    QLineEdit *m_author = nullptr;
    QHash<QString, QString> m_colors;
    QHash<QString, QPushButton *> m_colorButtons;
    QHash<QString, QString> m_files;
    QHash<QString, QLineEdit *> m_fileEdits;
    void paintButton(const QString &key);
    void pickColor(const QString &key);
    void pickFile(const QString &key, const QString &filter);
};

class ThemeCard : public QFrame {
public:
    App theme;
    ThemeCard(StoreWindow *store, const App &t, bool installed, QWidget *parent = nullptr);
};

class StoreWindow : public QMainWindow {
public:
    StoreWindow();
    void installApp(const App &app);
    void uninstallApp(const App &app);
    void installTheme(const App &theme);
    void applyTheme(const App &theme);
    void removeTheme(const App &theme);
    void shareTheme(const App &theme);
    bool openApp(const App &app);
    bool isInstalled(const App &app) const;
    bool canOpen(const App &app) const;
    bool canUninstall(const App &app) const;
    void showDetails(const App &app);
    QList<App> debianApps;
    QList<App> communityApps;
    QList<App> communityThemes;
    QString communityError;
    bool communityLoaded = false;
    bool busy = false;
    QString output;
    App activeApp;
    QString activeAction;
    QString tempEntry;
    QProcess *proc = nullptr;

private:
    friend class AppDetailDialog;
    friend class ThemeCard;
    friend class WineManagerDialog;
    friend class WinLayerDialog;
    QString currentCat = "Featured";
    QSet<QString> packages;
    QSet<QString> flatpaks;
    QList<AppCard *> cards;
    QString repoError;
    bool repoRunning = false;
    bool communityRunning = false;
    bool updatesChecked = false;
    QList<App> pendingUpdates;
    QString updatesStatus;
    QList<App> catalog;
    QList<App> extensions;
    QListWidget *nav = nullptr;
    QLineEdit *search = nullptr;
    QLabel *sectionTitle = nullptr;
    QGridLayout *grid = nullptr;
    QWidget *gridHost = nullptr;
    QProgressDialog *progress = nullptr;
    QPointer<AppDetailDialog> detailDialog;
    QPointer<WineManagerDialog> wineDialog;
    QPointer<WinLayerDialog> winLayerDialog;
    QTimer *wineRefreshTimer = nullptr;
    QString wineDialogAction;

    void buildUi();
    void startRepoLoad(bool force = false);
    void repoLoaded(const QList<App> &apps, const QString &error);
    void startCommunityLoad();
    void communityLoadFinished(const CommunityResult &res);
    void selectCategory(int row);
    void refreshInstalled();
    void checkUpdates();
    void buildGrid();
    void buildUpdatesPage();
    void buildCustomization();
    void searchChanged();
    bool matches(const App &app, const QString &query) const;
    QList<App> customLocalThemes() const;
    void openUpdate();
    void openDiscover();
    void openGnomeSoftware();
    void openSynaptic();
    void openCommunityRepo();
    bool expertLinuxOn() const;
    void runHelper(const App &app, const QString &helperKind, const QStringList &helperArgs,
                   const QString &action, const QString &busyText, const QString &tempPath = QString());
    void finishInstall(int code, const QString &out);
    void updateApp(const App &app);
    void updateAll();
    void readOutput();
    void createThemeDialog();
    QString sudoPath() const;
    bool sudoNoPasswd() const;
    void reloadDialogs();
};

// ---------------------------------------------------------------------------
// ThemeCard / ThemeCreateDialog
// ---------------------------------------------------------------------------

ThemeCard::ThemeCard(StoreWindow *store, const App &t, bool installed, QWidget *parent)
    : QFrame(parent), theme(t) {
    setObjectName("card");
    setMinimumHeight(188);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(7);
    auto *top = new QHBoxLayout();
    top->setSpacing(10);
    auto *thumb = new QLabel();
    thumb->setFixedSize(84, 52);
    thumb->setAlignment(Qt::AlignCenter);
    thumb->setStyleSheet(gTheme.qss("background-color: @bg_log; border: 1px solid @border_soft; border-radius: 4px;"));
    QPixmap preview;
    if (!theme.previewPath.isEmpty()) preview.load(theme.previewPath);
    if (preview.isNull()) {
        preview = QPixmap(84, 52);
        preview.fill(QColor(theme.background));
        QPainter p(&preview);
        p.fillRect(4, 4, 76, 14, QColor(theme.accent));
        p.fillRect(4, 24, 50, 6, QColor(theme.text));
        p.fillRect(4, 36, 60, 6, QColor(theme.text));
    }
    thumb->setPixmap(preview.scaled(84, 52, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation));
    top->addWidget(thumb);
    auto *titles = new QVBoxLayout();
    titles->setSpacing(2);
    auto *title = new QLabel(theme.name.isEmpty() ? theme.id : theme.name);
    title->setObjectName("appTitle");
    titles->addWidget(title);
    auto *meta = new QLabel(QStringLiteral("Theme  \u2022  by %1  \u2022  base %2")
                            .arg(theme.author.isEmpty() ? "Community" : theme.author,
                                 theme.base.isEmpty() ? "saby-green" : theme.base));
    meta->setObjectName("appMeta");
    meta->setWordWrap(true);
    meta->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    titles->addWidget(meta);
    top->addLayout(titles, 1);
    layout->addLayout(top);
    auto *desc = new QLabel(theme.desc.isEmpty() ? "Custom sabyOS theme." : theme.desc);
    desc->setObjectName("appDesc");
    desc->setWordWrap(true);
    desc->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    layout->addWidget(desc, 1);
    auto *bottom = new QHBoxLayout();
    bottom->addStretch(1);
    auto accentBtnStyle = gTheme.qss("QPushButton { background-color: @accent; color: @accent_text; "
        "border: 1px solid @accent; border-radius: 4px; padding: 7px 14px; font-weight: 600; }"
        "QPushButton:hover { background-color: @accent_hover; border-color: @accent_hover; }");
    auto plainBtnStyle = gTheme.qss("QPushButton { background-color: @button_bg; color: @text; "
        "border: 1px solid @border_soft; border-radius: 4px; padding: 7px 14px; }"
        "QPushButton:hover { background-color: @button_hover_bg; border-color: @accent; }");
    if (installed) {
        auto *applyBtn = new QPushButton("Apply");
        applyBtn->setStyleSheet(accentBtnStyle);
        QObject::connect(applyBtn, &QPushButton::clicked, this, [store, t]() { store->applyTheme(t); });
        bottom->addWidget(applyBtn);
        if (theme.local) {
            auto *shareBtn = new QPushButton("Share");
            shareBtn->setToolTip("Save this theme as a .sabytheme file and share it on GitHub");
            shareBtn->setStyleSheet(plainBtnStyle);
            QObject::connect(shareBtn, &QPushButton::clicked, this, [store, t]() { store->shareTheme(t); });
            bottom->addWidget(shareBtn);
            if (theme.isSystem) {
                auto *rmBtn = new QPushButton("Remove");
                rmBtn->setStyleSheet(plainBtnStyle);
                QObject::connect(rmBtn, &QPushButton::clicked, this, [store, t]() { store->removeTheme(t); });
                bottom->addWidget(rmBtn);
            }
        }
    } else {
        auto *installBtn = new QPushButton("Install");
        installBtn->setStyleSheet(accentBtnStyle);
        QObject::connect(installBtn, &QPushButton::clicked, this, [store, t]() { store->installTheme(t); });
        bottom->addWidget(installBtn);
    }
    layout->addLayout(bottom);
}

ThemeCreateDialog::ThemeCreateDialog(QWidget *parent) : QDialog(parent) {
    setWindowTitle("Create a theme");
    setMinimumWidth(520);
    m_colors = {{"accent", "#2be879"}, {"background", "#07110c"}, {"text", "#e8f6ee"}};
    auto *layout = new QVBoxLayout(this);
    auto *intro = new QLabel("Make a sabyOS theme with any colors, wallpaper and sounds. "
                             "The theme is installed for all users.");
    intro->setWordWrap(true);
    layout->addWidget(intro);
    auto *form = new QFormLayout();
    m_name = new QLineEdit();
    m_name->setPlaceholderText("My Theme");
    form->addRow("Theme name:", m_name);
    m_base = new QComboBox();
    m_base->addItems({"saby-green", "dex-pink"});
    form->addRow("Base theme:", m_base);
    for (const auto &entry : QList<QPair<QString, QString>>{{"accent", "Accent color:"},
                                                            {"background", "Background color:"},
                                                            {"text", "Text color:"}}) {
        const QString key = entry.first;
        auto *btn = new QPushButton(m_colors.value(key));
        m_colorButtons.insert(key, btn);
        paintButton(key);
        QObject::connect(btn, &QPushButton::clicked, this, [this, key]() { pickColor(key); });
        form->addRow(entry.second, btn);
    }
    struct FileRow { QString key; QString label; QString filter; };
    for (const FileRow &fr : {FileRow{"wallpaper", "Wallpaper:", "Images (*.png *.jpg *.jpeg *.webp)"},
                              FileRow{"startup", "Startup sound (optional):", "OGG audio (*.ogg *.oga)"},
                              FileRow{"shutdown", "Shutdown sound (optional):", "OGG audio (*.ogg *.oga)"}}) {
        auto *row = new QHBoxLayout();
        auto *edit = new QLineEdit();
        edit->setReadOnly(true);
        m_fileEdits.insert(fr.key, edit);
        auto *browse = new QPushButton("Choose...");
        QObject::connect(browse, &QPushButton::clicked, this, [this, fr]() { pickFile(fr.key, fr.filter); });
        row->addWidget(edit, 1);
        row->addWidget(browse);
        form->addRow(fr.label, row);
    }
    m_description = new QLineEdit();
    m_description->setPlaceholderText("A short description of your theme");
    form->addRow("Description:", m_description);
    m_author = new QLineEdit();
    m_author->setPlaceholderText("Your name");
    form->addRow("Author:", m_author);
    layout->addLayout(form);
    auto *note = new QLabel("The theme is installed for all users. You can change it later and share it "
                            "on GitHub from its card in this tab.");
    note->setObjectName("muted");
    note->setWordWrap(true);
    layout->addWidget(note);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QObject::connect(buttons, &QDialogButtonBox::accepted, this, [this]() {
        if (m_name->text().trimmed().isEmpty()) {
            QMessageBox::warning(this, "Create theme", "Type a name for the theme.");
            return;
        }
        accept();
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}

void ThemeCreateDialog::paintButton(const QString &key) {
    auto *btn = m_colorButtons.value(key);
    if (!btn) return;
    const QString color = m_colors.value(key);
    btn->setText(color);
    btn->setStyleSheet(QStringLiteral("background-color: %1; color: %2; padding: 5px 14px;")
                           .arg(color, key == "accent" ? "#04110b" : m_colors.value("text")));
}

void ThemeCreateDialog::pickColor(const QString &key) {
    const QColor c = QColorDialog::getColor(QColor(m_colors.value(key)), this, "Pick a color");
    if (c.isValid()) { m_colors.insert(key, c.name()); paintButton(key); }
}

void ThemeCreateDialog::pickFile(const QString &key, const QString &filter) {
    const QString path = QFileDialog::getOpenFileName(this, "Choose a file", QDir::homePath(), filter,
                                                      nullptr, QFileDialog::DontUseNativeDialog);
    if (!path.isEmpty()) {
        m_files.insert(key, path);
        if (auto *e = m_fileEdits.value(key)) e->setText(path);
    }
}

bool ThemeCreateDialog::buildTheme(QString *tmpOut, App *themeOut, QString *err) {
    const QString name = simplified(m_name->text());
    QString tid = name.toLower();
    tid.replace(QRegularExpression(QStringLiteral("[^a-z0-9._+-]+")), "-");
    while (tid.startsWith('-') || tid.startsWith('.') || tid.startsWith('_') || tid.startsWith('+')) tid.remove(0, 1);
    while (tid.endsWith('-') || tid.endsWith('.') || tid.endsWith('_') || tid.endsWith('+')) tid.chop(1);
    static const QRegularExpression idRe(THEME_ID_RE);
    if (!idRe.match(tid).hasMatch()) {
        if (err) *err = "use at least 2 letters or numbers in the name";
        return false;
    }
    const QString tmp = QStringLiteral("/tmp/sabyos-theme-new-%1-%2")
        .arg(QCoreApplication::applicationPid()).arg(QDateTime::currentMSecsSinceEpoch());
    if (!QDir().mkpath(tmp)) { if (err) *err = "could not make a temporary folder"; return false; }
    QFile::setPermissions(tmp, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner |
                               QFile::ReadGroup | QFile::ExeGroup | QFile::ReadOther | QFile::ExeOther);
    QJsonObject spec;
    spec.insert("format", 1);
    spec.insert("id", tid);
    spec.insert("name", name.left(40));
    spec.insert("base", m_base->currentText());
    QString desc = m_description->text().trimmed();
    if (desc.isEmpty()) desc = "A custom sabyOS theme.";
    spec.insert("description", desc);
    QString author = m_author->text().trimmed();
    if (author.isEmpty()) author = QString::fromLocal8Bit(qgetenv("USER"));
    if (author.isEmpty()) author = "sabyOS user";
    spec.insert("author", author);
    spec.insert("version", "1.0");
    spec.insert("accent", m_colors.value("accent"));
    spec.insert("background", m_colors.value("background"));
    spec.insert("text", m_colors.value("text"));
    auto addFile = [&](const QString &key, const QString &src, QJsonObject *entry) -> bool {
        const QString ext = QFileInfo(src).suffix().toLower().isEmpty()
            ? (key == "wallpaper" ? "png" : "ogg")
            : "." + QFileInfo(src).suffix().toLower();
        const QString dstName = key + ext;
        const QString dst = tmp + "/" + dstName;
        if (!QFile::copy(src, dst)) return false;
        QFile::setPermissions(dst, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther);
        entry->insert("file", dstName);
        entry->insert("sha256", sha256File(dst));
        return true;
    };
    const QString wp = m_files.value("wallpaper");
    if (!wp.isEmpty()) {
        QJsonObject entry;
        if (!addFile("wallpaper", wp, &entry)) { if (err) *err = "could not copy the wallpaper"; return false; }
        spec.insert("wallpaper", entry);
        spec.insert("preview", entry);
    }
    QJsonObject sounds;
    for (const QString &key : {"startup", "shutdown"}) {
        const QString src = m_files.value(key);
        if (src.isEmpty()) continue;
        QJsonObject entry;
        if (!addFile(key, src, &entry)) { if (err) *err = "could not copy the sound"; return false; }
        sounds.insert(key, entry);
    }
    if (!sounds.isEmpty()) spec.insert("sounds", sounds);
    const QString man = tmp + "/theme.json";
    if (!writeTextFile(man, QJsonDocument(spec).toJson(QJsonDocument::Indented))) {
        if (err) *err = "could not write theme.json";
        return false;
    }
    QFile::setPermissions(man, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther);
    App t;
    t.id = tid; t.kind = "theme"; t.name = name; t.cat = "Customization";
    t.manifestUrl = tmp; t.sha256.clear(); t.base = spec.value("base").toString();
    t.author = author; t.desc = desc; t.accent = spec.value("accent").toString();
    t.background = spec.value("background").toString(); t.text = spec.value("text").toString();
    t.icon = "preferences-desktop-theme"; t.source = "sabyOS theme"; t.size = "Theme";
    if (themeOut) *themeOut = t;
    if (tmpOut) *tmpOut = tmp;
    return true;
}

// ---------------------------------------------------------------------------
// WineManagerDialog / WinLayerDialog
// ---------------------------------------------------------------------------

WineManagerDialog::WineManagerDialog(StoreWindow *store) : QDialog(store), m_store(store) {
    setWindowTitle("Wine version installer");
    resize(660, 520);
    setStyleSheet(gTheme.qss("QDialog { background: @bg; }\n" + QString::fromUtf8(STORE_STYLE)));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 16, 18, 14);
    layout->setSpacing(10);
    auto *title = new QLabel("Wine version installer");
    title->setObjectName("sectionTitle");
    layout->addWidget(title);
    auto *info = new QLabel("Select the Wine version you want. Install and use downloads the official "
                            "Kron4ek amd64-wow64 build, checks its SHA-256 and makes it the default Wine. "
                            "Each version needs Internet and about 650 MB disk.");
    info->setObjectName("muted");
    info->setWordWrap(true);
    layout->addWidget(info);
    auto *scroll = new QScrollArea();
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *host = new QWidget();
    host->setStyleSheet(gTheme.qss("background: transparent;"));
    m_rows = new QVBoxLayout(host);
    m_rows->setContentsMargins(0, 0, 6, 4);
    m_rows->setSpacing(10);
    m_rows->setAlignment(Qt::AlignTop);
    scroll->setWidget(host);
    layout->addWidget(scroll, 1);
    auto *closeRow = new QHBoxLayout();
    closeRow->addStretch(1);
    auto *closeBtn = new QPushButton("Close");
    QObject::connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    closeRow->addWidget(closeBtn);
    layout->addLayout(closeRow);
    reload();
}

QList<WineManagerDialog::VersionInfo> WineManagerDialog::versions() const {
    QList<VersionInfo> out;
    QFile f(WINE_MANIFEST);
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonDocument d = QJsonDocument::fromJson(f.readAll());
        const QJsonArray arr = d.object().value("versions").toArray();
        for (const QJsonValue &v : arr) {
            const QJsonObject o = v.toObject();
            const QString id = o.value("id").toString();
            if (id.isEmpty()) continue;
            out << VersionInfo{id, o.value("name").toString(), o.value("dest").toString(),
                               o.value("size").toString(), o.value("note").toString()};
        }
    }
    if (!out.isEmpty()) return out;
    out << VersionInfo{"12.0-rc2", "Wine 12.0-rc2 (unstable, newest)", "/opt/wine-devel", "94 MB download / 650 MB disk", "Combined 32-bit and 64-bit Wine 12."}
        << VersionInfo{"11.23", "Wine 11.23 (development)", "/opt/wine-versions/11.23", "94 MB download / 650 MB disk", "Newer Wine 11 development build."}
        << VersionInfo{"11.0", "Wine 11.0 (stable)", "/opt/wine-stable", "70 MB download / 650 MB disk", "Stable Wine 11 fallback."}
        << VersionInfo{"10.0", "Wine 10.0 (older stable)", "/opt/wine-versions/10.0", "62 MB download / 650 MB disk", "Older stable Wine 10 build."};
    return out;
}

bool WineManagerDialog::installed(const VersionInfo &v) const {
    QStringList paths;
    if (!v.dest.isEmpty()) paths << v.dest;
    if (v.id == "12.0-rc2") { paths << "/opt/wine-devel" << "/opt/wine-versions/12.0-rc2"; }
    if (v.id == "11.23") paths << "/opt/wine-versions/11.23";
    if (v.id == "11.0") paths << "/opt/wine-stable" << "/opt/wine-versions/11.0";
    if (v.id == "10.0") paths << "/opt/wine-versions/10.0";
    for (const QString &p : paths) if (isExecFile(p + "/bin/wine") || isExecFile(p + "/bin/wine64")) return true;
    return false;
}

QString WineManagerDialog::active() const {
    QString out;
    if (isExecFile("/usr/local/bin/sabyos-wine-version")) {
        const CmdResult r = runCmd("/usr/local/bin/sabyos-wine-version", {"status-id"}, 8000);
        out = QString::fromUtf8(r.out).trimmed();
    }
    if (out == "12") return "12.0-rc2";
    if (out == "stable" || out == "11") return "11.0";
    return out;
}

void WineManagerDialog::reload() {
    while (m_rows->count()) {
        QLayoutItem *item = m_rows->takeAt(0);
        if (item->widget()) item->widget()->deleteLater();
        delete item;
    }
    const QString actId = active();
    const QList<VersionInfo> list = versions();
    for (const VersionInfo &v : list) {
        const bool isInst = installed(v);
        const bool isActive = v.id == actId;
        auto *frame = new QFrame();
        frame->setObjectName("card");
        auto *row = new QHBoxLayout(frame);
        row->setContentsMargins(14, 12, 14, 12);
        row->setSpacing(12);
        auto *textCol = new QVBoxLayout();
        textCol->setSpacing(4);
        auto *name = new QLabel(v.name.isEmpty() ? v.id : v.name);
        name->setObjectName("appName");
        name->setWordWrap(true);
        textCol->addWidget(name);
        auto *meta = new QLabel(QStringLiteral("Version %1  \u2022  %2").arg(v.id, v.size));
        meta->setObjectName("appMeta");
        textCol->addWidget(meta);
        auto *note = new QLabel(v.note);
        note->setObjectName("appDesc");
        note->setWordWrap(true);
        textCol->addWidget(note);
        auto *status = new QLabel(isActive ? "Installed \u2022 Active" : (isInst ? "Installed" : "Not installed"));
        status->setObjectName("appMeta");
        textCol->addWidget(status);
        row->addLayout(textCol, 1);
        auto *btnCol = new QVBoxLayout();
        btnCol->setSpacing(6);
        if (!isInst) {
            auto *btn = new QPushButton("Install and use");
            btn->setObjectName("primary");
            VersionInfo copy = v;
            QObject::connect(btn, &QPushButton::clicked, this, [this, copy]() { act(copy, "winever-install"); });
            btnCol->addWidget(btn);
        } else if (!isActive) {
            auto *btn = new QPushButton("Use this version");
            btn->setObjectName("primary");
            VersionInfo copy = v;
            QObject::connect(btn, &QPushButton::clicked, this, [this, copy]() { act(copy, "winever-use"); });
            btnCol->addWidget(btn);
        } else {
            auto *label = new QLabel("Active Wine");
            label->setObjectName("heroBadge");
            btnCol->addWidget(label);
        }
        row->addLayout(btnCol);
        m_rows->addWidget(frame);
    }
}

void WineManagerDialog::act(const VersionInfo &v, const QString &kind) {
    App app;
    app.id = v.id; app.kind = kind; app.name = v.name.isEmpty() ? v.id : v.name;
    app.cat = "Extensions"; app.icon = "wine"; app.size = v.size;
    app.source = "Kron4ek Wine builds";
    app.desc = (kind == "winever-install")
        ? QStringLiteral("Install %1 from Kron4ek/Wine-Builds, check its SHA-256 and make it the default Wine. Needs Internet and an installed disk.").arg(app.name)
        : QStringLiteral("Make %1 the default Wine for Windows apps and games.").arg(app.name);
    m_store->installApp(app);
}

WinLayerDialog::WinLayerDialog(StoreWindow *store) : QDialog(store), m_store(store) {
    setWindowTitle("Windows Compatibility Layer");
    resize(700, 560);
    setStyleSheet(gTheme.qss("QDialog { background: @bg; }\n" + QString::fromUtf8(STORE_STYLE)));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 16, 18, 14);
    layout->setSpacing(10);
    auto *title = new QLabel("Windows Compatibility Layer");
    title->setObjectName("sectionTitle");
    layout->addWidget(title);
    auto *info = new QLabel("Install and manage the Windows engines on sabyOS. Each download is checked "
                            "with SHA-256. The layer works without a Windows install or license.");
    info->setObjectName("muted");
    info->setWordWrap(true);
    layout->addWidget(info);
    auto *scroll = new QScrollArea();
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *host = new QWidget();
    host->setStyleSheet(gTheme.qss("background: transparent;"));
    m_rows = new QVBoxLayout(host);
    m_rows->setContentsMargins(0, 0, 6, 4);
    m_rows->setSpacing(10);
    m_rows->setAlignment(Qt::AlignTop);
    scroll->setWidget(host);
    layout->addWidget(scroll, 1);
    auto *closeRow = new QHBoxLayout();
    closeRow->addStretch(1);
    auto *closeBtn = new QPushButton("Close");
    QObject::connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    closeRow->addWidget(closeBtn);
    layout->addLayout(closeRow);
    reload();
}

QList<WinLayerDialog::CompInfo> WinLayerDialog::components() const {
    QList<CompInfo> out;
    QFile f(WIN_LAYER_MANIFEST);
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonDocument d = QJsonDocument::fromJson(f.readAll());
        for (const QJsonValue &v : d.object().value("components").toArray()) {
            const QJsonObject o = v.toObject();
            const QString id = o.value("id").toString();
            if (id.isEmpty() || o.value("kind").toString() == "microsoft") continue;
            out << CompInfo{id, o.value("name").toString(), o.value("size").toString(),
                            o.value("source").toString(), o.value("note").toString()};
        }
    }
    if (!out.isEmpty()) return out;
    out << CompInfo{"sabywine", "sabyWine 1.6.0 (sabyOS Wine, based on Wine 11.0)", "70 MB download / 700 MB disk", "sabyOS Wine layer", "Our modified Wine: Wine 11.0 with sabyOS tuning, Microsoft DirectX tools and optional LiberNT mode."}
        << CompInfo{"dotnet", ".NET support for Windows apps (Wine Mono)", "About 85 MB download", "WineHQ Wine Mono", "Downloads and checks Wine Mono for every Wine install and updates existing Wine profiles so .NET Framework apps run. Windows .NET apps get the Microsoft .NET Desktop Runtime automatically on first start."}
        << CompInfo{"ge-proton", "GE-Proton11-20", "599 MB download / 1.6 GB disk", "GloriousEggroll/proton-ge-custom", "GE-Proton 11-20 for games and launchers, started with umu-launcher."}
        << CompInfo{"proton", "Proton 11 (UMU-Proton 11.0-2e)", "508 MB download / 1.4 GB disk", "Open-Wine-Components/umu-proton", "Valve Proton 11 with umu-launcher support."}
        << CompInfo{"umu", "umu-launcher 1.4.4 (included)", "Included in sabyOS", "Open-Wine-Components/umu-launcher", "Runs GE-Proton and Proton outside Steam with Valve's container runtime."}
        << CompInfo{"libernt", "LiberNT NT mode (amd64 test build)", "242 MB download / 800 MB disk + QEMU", "LiberNT/LiberNT (GPL-3.0)", "Experimental: starts LiberNT in a QEMU virtual machine for apps that do not run in Wine yet."};
    return out;
}

bool WinLayerDialog::installed(const CompInfo &c) const {
    const QString &cid = c.id;
    if (cid == "dotnet") {
        const CmdResult r = runCmd("/usr/local/bin/sabyos-wine-dotnet", {"status"}, 30000);
        if (r.code != 0) return false;
        const QJsonDocument d = QJsonDocument::fromJson(r.out);
        if (!d.isObject()) return false;
        const QJsonObject o = d.object();
        const QJsonArray runtimes = o.value("runtimes").toArray();
        if (runtimes.isEmpty()) return false;
        bool allCached = true;
        for (const QJsonValue &rv : runtimes) if (!rv.toObject().value("cached").toBool()) allCached = false;
        if (!allCached || o.value("homes_missing_msi").toBool()) return false;
        for (const QJsonValue &pv : o.value("prefixes").toArray()) {
            const QJsonObject p = pv.toObject();
            if (!p.value("mono").toBool() && !p.value("skipped").toBool()) return false;
        }
        return true;
    }
    if (cid == "ge-proton") {
        return isExecFile("/opt/sabyos-proton/GE-Proton11-20/proton") ||
               isExecFile("/opt/sabyos-proton/GE-Proton11-19/proton");
    }
    const QHash<QString, QString> paths = {
        {"sabywine", "/opt/sabyos-wine/bin/wine"},
        {"proton", "/opt/sabyos-proton/UMU-Proton-11.0-2e/proton"},
        {"umu", "/usr/lib/sabyos/umu/umu-run"},
        {"libernt", "/opt/sabyos-libernt/image"},
        {"ms-dxheaders", "/opt/sabyos-wine/share/sabyos/ms-oss/DirectX-Headers"},
        {"ms-dxc", "/opt/sabyos-wine/share/sabyos/ms-oss/dxc"},
    };
    const QString path = paths.value(cid);
    return !path.isEmpty() && QFileInfo::exists(path);
}

void WinLayerDialog::reload() {
    while (m_rows->count()) {
        QLayoutItem *item = m_rows->takeAt(0);
        if (item->widget()) item->widget()->deleteLater();
        delete item;
    }
    const QList<CompInfo> list = components();
    for (const CompInfo &c : list) {
        const bool isInst = installed(c);
        auto *frame = new QFrame();
        frame->setObjectName("card");
        auto *row = new QHBoxLayout(frame);
        row->setContentsMargins(14, 12, 14, 12);
        row->setSpacing(12);
        auto *textCol = new QVBoxLayout();
        textCol->setSpacing(4);
        auto *name = new QLabel(c.name.isEmpty() ? c.id : c.name);
        name->setObjectName("appName");
        name->setWordWrap(true);
        textCol->addWidget(name);
        auto *meta = new QLabel(QStringLiteral("%1  \u2022  %2").arg(c.id, c.size));
        meta->setObjectName("appMeta");
        textCol->addWidget(meta);
        auto *note = new QLabel(c.note);
        note->setObjectName("appDesc");
        note->setWordWrap(true);
        textCol->addWidget(note);
        auto *status = new QLabel(isInst ? "Installed" : "Not installed");
        status->setObjectName("appMeta");
        textCol->addWidget(status);
        row->addLayout(textCol, 1);
        auto *btnCol = new QVBoxLayout();
        btnCol->setSpacing(6);
        if (c.id == "umu") {
            auto *label = new QLabel("Included");
            label->setObjectName("heroBadge");
            btnCol->addWidget(label);
        } else if (isInst) {
            auto *label = new QLabel("Installed");
            label->setObjectName("heroBadge");
            btnCol->addWidget(label);
        } else {
            auto *btn = new QPushButton("Install");
            btn->setObjectName("primary");
            CompInfo copy = c;
            QObject::connect(btn, &QPushButton::clicked, this, [this, copy]() {
                App app;
                app.id = copy.id; app.kind = "winlayer-install"; app.name = copy.name.isEmpty() ? copy.id : copy.name;
                app.cat = "Extensions"; app.icon = "wine"; app.size = copy.size;
                app.source = copy.source.isEmpty() ? "sabyOS Windows layer" : copy.source;
                app.desc = copy.note;
                m_store->installApp(app);
            });
            btnCol->addWidget(btn);
        }
        row->addLayout(btnCol);
        m_rows->addWidget(frame);
    }
}

// ---------------------------------------------------------------------------
// AppDetailDialog
// ---------------------------------------------------------------------------

AppDetailDialog::AppDetailDialog(StoreWindow *store, const App &app)
    : QDialog(store), m_store(store), m_app(app) {
    const bool installed = store->isInstalled(app);
    const bool special = (app.kind == "wine-manager" || app.kind == "winlayer");
    setWindowTitle(app.name);
    resize(880, 720);
    setMinimumSize(700, 520);
    setStyleSheet(gTheme.qss("QDialog { background: @bg; }\n" + QString::fromUtf8(STORE_STYLE)));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 16, 18, 14);
    layout->setSpacing(10);
    auto *head = new QHBoxLayout();
    head->setSpacing(14);
    auto *icon = new QLabel();
    icon->setFixedSize(72, 72);
    QIcon qicon = QIcon::fromTheme(app.icon.isEmpty() ? "package-x-generic" : app.icon);
    if (qicon.isNull()) qicon = QIcon::fromTheme("system-software-install");
    if (qicon.isNull()) qicon = QIcon(gTheme.iconPath("sabyos-store", 64));
    icon->setPixmap(qicon.pixmap(72, 72));
    icon->setAlignment(Qt::AlignCenter);
    head->addWidget(icon, 0, Qt::AlignTop);
    auto *titles = new QVBoxLayout();
    titles->setSpacing(4);
    auto *title = new QLabel(app.name);
    title->setObjectName("sectionTitle");
    title->setWordWrap(true);
    titles->addWidget(title);
    QString sourceLabel = app.source;
    if (sourceLabel.isEmpty()) sourceLabel = (app.kind == "flatpak") ? "Flathub" : "Debian curated";
    QString statusText = special ? "sabyOS tool" : (installed ? "Installed" : "Not installed");
    QStringList bits{statusText};
    if (!app.cat.isEmpty()) bits << app.cat;
    if (!app.version.isEmpty()) bits << "Version " + app.version;
    if (!app.size.isEmpty()) bits << app.size;
    bits << sourceLabel;
    auto *meta = new QLabel(bits.join("  \u2022  "));
    meta->setObjectName("appMeta");
    meta->setWordWrap(true);
    titles->addWidget(meta);
    if (!app.author.isEmpty()) {
        auto *by = new QLabel("By " + app.author);
        by->setObjectName("appMeta");
        titles->addWidget(by);
    }
    head->addLayout(titles, 1);
    layout->addLayout(head);
    auto *scroll = new QScrollArea();
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *body = new QWidget();
    body->setStyleSheet(gTheme.qss("background: transparent;"));
    auto *bl = new QVBoxLayout(body);
    bl->setContentsMargins(0, 4, 10, 8);
    bl->setSpacing(8);
    auto *aboutTitle = new QLabel("About this app");
    aboutTitle->setObjectName("appName");
    bl->addWidget(aboutTitle);
    QString deep = app.longDesc.trimmed();
    if (deep.isEmpty()) deep = detailFor(app.id);
    m_hasDetail = !deep.isEmpty();
    m_desc = new QLabel(deep.isEmpty() ? app.desc : deep);
    m_desc->setObjectName("appDesc");
    m_desc->setWordWrap(true);
    m_desc->setTextInteractionFlags(Qt::TextSelectableByMouse);
    bl->addWidget(m_desc);
    m_shotsTitle = new QLabel("Screenshots");
    m_shotsTitle->setObjectName("appName");
    bl->addWidget(m_shotsTitle);
    m_shotsNote = new QLabel("Loading screenshots...");
    m_shotsNote->setObjectName("muted");
    bl->addWidget(m_shotsNote);
    m_shotsBox = new QVBoxLayout();
    m_shotsBox->setSpacing(10);
    bl->addLayout(m_shotsBox);
    bl->addStretch(1);
    scroll->setWidget(body);
    layout->addWidget(scroll, 1);
    auto *actions = new QHBoxLayout();
    actions->setSpacing(8);
    if (special) {
        auto *openBtn = new QPushButton("Open");
        openBtn->setStyleSheet(gTheme.qss(QString::fromUtf8(STORE_PRIMARY_QSS)));
        QObject::connect(openBtn, &QPushButton::clicked, this, [this, store, app]() {
            if (app.kind == "wine-manager") { if (!store->wineDialog) store->wineDialog = new WineManagerDialog(store); store->wineDialog->reload(); store->wineDialog->show(); store->wineDialog->raise(); store->wineDialog->activateWindow(); }
            else { if (!store->winLayerDialog) store->winLayerDialog = new WinLayerDialog(store); store->winLayerDialog->reload(); store->winLayerDialog->show(); store->winLayerDialog->raise(); store->winLayerDialog->activateWindow(); }
            accept();
        });
        actions->addWidget(openBtn);
    } else if (installed) {
        if (store->canOpen(app)) {
            auto *openBtn = new QPushButton("Open");
            openBtn->setStyleSheet(gTheme.qss(QString::fromUtf8(STORE_PRIMARY_QSS)));
            QObject::connect(openBtn, &QPushButton::clicked, this, [this, store, app]() {
                if (!store->openApp(app)) {
                    QMessageBox::warning(this, store->windowTitle(),
                        QStringLiteral("sabyOS Store could not find an app window to open for %1.").arg(app.name));
                }
            });
            actions->addWidget(openBtn);
        }
        if (store->canUninstall(app)) {
            auto *unBtn = new QPushButton("Uninstall");
            unBtn->setStyleSheet(gTheme.qss(QString::fromUtf8(STORE_DANGER_QSS)));
            QObject::connect(unBtn, &QPushButton::clicked, this, [this, store, app]() {
                store->uninstallApp(app);
            });
            actions->addWidget(unBtn);
        }
    } else {
        auto *installBtn = new QPushButton("Install");
        installBtn->setStyleSheet(gTheme.qss(QString::fromUtf8(STORE_PRIMARY_QSS)));
        QObject::connect(installBtn, &QPushButton::clicked, this, [store, app]() { store->installApp(app); });
        actions->addWidget(installBtn);
    }
    actions->addStretch(1);
    if (app.homepage.startsWith("https://")) {
        auto *hpBtn = new QPushButton("Project page");
        hpBtn->setStyleSheet(gTheme.qss(QString::fromUtf8(STORE_SECONDARY_QSS)));
        const QString homepage = app.homepage;
        QObject::connect(hpBtn, &QPushButton::clicked, this, [homepage]() {
            QDesktopServices::openUrl(QUrl(homepage));
        });
        actions->addWidget(hpBtn);
    }
    auto *closeBtn = new QPushButton("Close");
    closeBtn->setStyleSheet(gTheme.qss(QString::fromUtf8(STORE_SECONDARY_QSS)));
    QObject::connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    actions->addWidget(closeBtn);
    layout->addLayout(actions);
    if (mediaKindsFor(app)) {
        QPointer<AppDetailDialog> self(this);
        QThread *thread = QThread::create([self, app]() {
            const MediaResult res = loadAppMedia(app);
            if (!self) return;
            QMetaObject::invokeMethod(self, [self, res]() {
                if (self) self->mediaLoaded(res);
            }, Qt::QueuedConnection);
        });
        QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
        thread->start();
    } else {
        m_shotsTitle->hide();
        m_shotsNote->hide();
    }
}

void AppDetailDialog::mediaLoaded(const MediaResult &res) {
    if (!res.detail.isEmpty() && !m_hasDetail) {
        m_desc->setText(res.detail);
        m_hasDetail = true;
    }
    m_shotsNote->hide();
    if (res.paths.isEmpty()) { m_shotsTitle->hide(); return; }
    for (const QString &path : res.paths.mid(0, 4)) {
        QPixmap pix(path);
        if (pix.isNull()) continue;
        auto *label = new QLabel();
        label->setPixmap(pix.scaled(740, 460, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        label->setAlignment(Qt::AlignLeft);
        label->setStyleSheet(gTheme.qss("background: @bg_card; border: 1px solid @border; border-radius: 6px; padding: 4px;"));
        m_shotsBox->addWidget(label);
    }
    if (m_shotsBox->count() == 0) m_shotsTitle->hide();
}

// ---------------------------------------------------------------------------
// StoreWindow
// ---------------------------------------------------------------------------

static QString sudoPathStatic() {
    for (const QString &p : {QStringLiteral("/usr/bin/sudo"), QStringLiteral("/bin/sudo")})
        if (isExecFile(p)) return p;
    return whichCmd("sudo");
}

QString StoreWindow::sudoPath() const { return sudoPathStatic(); }

bool StoreWindow::sudoNoPasswd() const {
    const QString sudo = sudoPathStatic();
    if (sudo.isEmpty()) return false;
    return runCmd(sudo, {"-n", "true"}, 5000).code == 0;
}

StoreWindow::StoreWindow() {
    catalog = catalogApps();
    extensions = extensionApps();
    packages = installedPackages();
    flatpaks = installedFlatpaks();
    buildUi();
}

void StoreWindow::buildUi() {
    setWindowTitle("sabyOS Store");
    resize(1160, 740);
    setMinimumSize(900, 600);
    QIcon icon(gTheme.iconPath("sabyos-store", 256));
    if (!icon.isNull()) setWindowIcon(icon);
    setStyleSheet(gTheme.qss(QString::fromUtf8(STORE_STYLE)));
    auto *root = new QWidget();
    root->setObjectName("root");
    setCentralWidget(root);
    auto *outer = new QHBoxLayout(root);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);
    auto *sidebar = new QFrame();
    sidebar->setObjectName("sidebar");
    sidebar->setFixedWidth(220);
    auto *side = new QVBoxLayout(sidebar);
    side->setContentsMargins(0, 18, 0, 14);
    side->setSpacing(6);
    auto *brandRow = new QHBoxLayout();
    brandRow->setContentsMargins(16, 0, 12, 4);
    brandRow->setSpacing(10);
    auto *logo = new QLabel();
    QPixmap pix(gTheme.iconPath("sabyos", 64));
    if (!pix.isNull()) logo->setPixmap(pix.scaled(38, 38, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    brandRow->addWidget(logo);
    auto *bt = new QVBoxLayout();
    bt->setSpacing(0);
    auto *st = new QLabel("sabyOS Store");
    st->setObjectName("storeTitle");
    bt->addWidget(st);
    auto *ss = new QLabel("Green Bloom catalogue");
    ss->setObjectName("storeSub");
    bt->addWidget(ss);
    brandRow->addLayout(bt, 1);
    side->addLayout(brandRow);
    nav = new QListWidget();
    nav->setObjectName("nav");
    nav->setIconSize(QSize(18, 18));
    QStyle *style = QApplication::style();
    for (const auto &d : STORE_NAV) {
        QIcon qi = QIcon::fromTheme(QString::fromUtf8(d.icon));
        if (qi.isNull()) qi = style->standardIcon(QStyle::SP_FileDialogContentsView);
        nav->addItem(new QListWidgetItem(qi, QString::fromUtf8(d.label)));
    }
    QObject::connect(nav, &QListWidget::currentRowChanged, this, [this](int row) { selectCategory(row); });
    side->addWidget(nav, 1);
    auto *note = new QLabel("Featured apps, installer extensions, the\ncommunity repo, Debian 12 and Flathub.");
    note->setObjectName("sideNote");
    note->setWordWrap(true);
    note->setContentsMargins(16, 4, 12, 4);
    side->addWidget(note);
    auto *wrap = new QWidget();
    auto *wl = new QVBoxLayout(wrap);
    wl->setContentsMargins(14, 4, 14, 0);
    wl->setSpacing(6);
    auto addSideBtn = [&](const QString &text, const QString &tip, std::function<void()> fn) {
        auto *b = new QPushButton(text);
        b->setToolTip(tip);
        QObject::connect(b, &QPushButton::clicked, this, [fn]() { fn(); });
        wl->addWidget(b);
    };
    addSideBtn("sabyOS Update", "Open the sabyOS Update app (channels, hotfixes, rollback)", [this]() { openUpdate(); });
    addSideBtn("Open Discover", "Open KDE Discover for the full Flathub and Debian catalogue", [this]() { openDiscover(); });
    addSideBtn("Open GNOME Software", "Open GNOME Software as another Flathub and Debian app store", [this]() { openGnomeSoftware(); });
    addSideBtn("Open Synaptic", "Open the Synaptic package manager for every Debian package", [this]() { openSynaptic(); });
    addSideBtn("Community repo", "Open the sabyOS Community repo on GitHub to send an app or port", [this]() { openCommunityRepo(); });
    side->addWidget(wrap);
    outer->addWidget(sidebar);
    auto *main = new QWidget();
    auto *ml = new QVBoxLayout(main);
    ml->setContentsMargins(22, 18, 22, 14);
    ml->setSpacing(12);
    outer->addWidget(main, 1);
    auto *top = new QHBoxLayout();
    top->setSpacing(10);
    search = new QLineEdit();
    search->setPlaceholderText("Search apps, games and tools");
    search->setClearButtonEnabled(true);
    QObject::connect(search, &QLineEdit::textChanged, this, [this](const QString &) { searchChanged(); });
    top->addWidget(search, 1);
    auto *refreshBtn = new QPushButton("Refresh");
    QObject::connect(refreshBtn, &QPushButton::clicked, this, [this]() { refreshInstalled(); });
    top->addWidget(refreshBtn);
    ml->addLayout(top);
    auto *hero = new QFrame();
    hero->setObjectName("hero");
    hero->setFixedHeight(118);
    auto *hl = new QHBoxLayout(hero);
    hl->setContentsMargins(24, 16, 24, 16);
    auto *htext = new QVBoxLayout();
    htext->setSpacing(4);
    auto *ht = new QLabel("The Green Bloom Store");
    ht->setObjectName("heroTitle");
    htext->addWidget(ht);
    auto *hs = new QLabel("Search thousands of Debian 12 packages, featured apps and Flathub. "
                          "One click installs with apt or Flatpak.");
    hs->setObjectName("heroSub");
    hs->setWordWrap(true);
    htext->addWidget(hs);
    hl->addLayout(htext, 1);
    auto *badge = new QLabel("sabyOS 1.6.0  \u2022  Debian + Flathub + Community");
    badge->setObjectName("heroBadge");
    badge->setAlignment(Qt::AlignTop);
    hl->addWidget(badge);
    ml->addWidget(hero);
    sectionTitle = new QLabel("Featured");
    sectionTitle->setObjectName("sectionTitle");
    ml->addWidget(sectionTitle);
    auto *scroll = new QScrollArea();
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    gridHost = new QWidget();
    gridHost->setStyleSheet(gTheme.qss("background: transparent;"));
    grid = new QGridLayout(gridHost);
    grid->setContentsMargins(0, 0, 6, 8);
    grid->setSpacing(12);
    grid->setAlignment(Qt::AlignTop);
    scroll->setWidget(gridHost);
    ml->addWidget(scroll, 1);
    statusBar()->showMessage(QStringLiteral("sabyOS Store  \u2022  %1 featured apps  \u2022  Debian 12 packages load when you search").arg(catalog.size()));
    selectCategory(0);
    startCommunityLoad();
}

void StoreWindow::openUpdate() {
    QProcess::startDetached(UPDATE_APP, {});
    statusBar()->showMessage("Opening sabyOS Update...");
}
void StoreWindow::openDiscover() {
    QProcess::startDetached("plasma-discover", {});
    statusBar()->showMessage("Opening KDE Discover...");
}
void StoreWindow::openGnomeSoftware() {
    QProcess::startDetached("gnome-software", {});
    statusBar()->showMessage("Opening GNOME Software...");
}
void StoreWindow::openSynaptic() {
    if (isExecFile("/usr/bin/synaptic-pkexec")) QProcess::startDetached("/usr/bin/synaptic-pkexec", {});
    else QProcess::startDetached("synaptic", {});
    statusBar()->showMessage("Opening Synaptic Package Manager...");
}
void StoreWindow::openCommunityRepo() {
    QDesktopServices::openUrl(QUrl(COMMUNITY_REPO_URL));
    statusBar()->showMessage("Opening the sabyOS Community repo on GitHub...");
}

void StoreWindow::startRepoLoad(bool force) {
    if (repoRunning) return;
    if (!force && !debianApps.isEmpty()) return;
    if (force) debianApps.clear();
    repoRunning = true;
    statusBar()->showMessage("Loading the Debian 12 package list...");
    QPointer<StoreWindow> self(this);
    QThread *thread = QThread::create([self, force]() {
        QString err;
        const QList<App> apps = loadDebianRepo(force, &err);
        if (!self) return;
        QMetaObject::invokeMethod(self, [self, apps, err]() {
            if (self) self->repoLoaded(apps, err);
        }, Qt::QueuedConnection);
    });
    QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
}

void StoreWindow::repoLoaded(const QList<App> &apps, const QString &error) {
    repoRunning = false;
    if (!apps.isEmpty()) {
        debianApps = apps;
        repoError.clear();
        statusBar()->showMessage(QStringLiteral("%1 featured apps  \u2022  %2 Debian 12 packages available")
                                 .arg(catalog.size()).arg(apps.size()));
    } else {
        repoError = error.isEmpty() ? "The Debian package list is not available." : error;
        statusBar()->showMessage("Debian 12 repo could not load: " + repoError);
    }
    buildGrid();
}

void StoreWindow::startCommunityLoad() {
    if (communityRunning) return;
    communityRunning = true;
    QPointer<StoreWindow> self(this);
    QThread *thread = QThread::create([self]() {
        const CommunityResult res = loadCommunityRepo();
        if (!self) return;
        QMetaObject::invokeMethod(self, [self, res]() {
            if (self) self->communityLoadFinished(res);
        }, Qt::QueuedConnection);
    });
    QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
}

void StoreWindow::communityLoadFinished(const CommunityResult &res) {
    communityRunning = false;
    communityApps = res.apps;
    communityThemes = res.themes;
    communityError = res.error.isEmpty() ? res.note : res.error;
    communityLoaded = true;
    if (currentCat == "Community" || currentCat == "Customization" || !search->text().trimmed().isEmpty())
        buildGrid();
}

void StoreWindow::refreshInstalled() {
    packages = installedPackages();
    flatpaks = installedFlatpaks();
    if (currentCat == "Updates") {
        checkUpdates();
    } else if (!debianApps.isEmpty()) {
        startRepoLoad(true);
    }
    buildGrid();
}

void StoreWindow::checkUpdates() {
    pendingUpdates.clear();
    const QString helper = whichCmd("sabyos-app-updates");
    if (helper.isEmpty()) {
        updatesStatus = "The app updater helper is missing. Run sabyOS Update first.";
        updatesChecked = true;
        return;
    }
    statusBar()->showMessage("Checking for app updates...");
    const CmdResult r = runCmd(helper, {"check"}, 30000);
    const QString text = QString::fromUtf8(r.out);
    for (const QString &raw : text.split('\n', Qt::SkipEmptyParts)) {
        const QString line = raw.trimmed();
        if (line.isEmpty()) continue;
        const QStringList f = line.split('\t');
        if (f.size() < 5) continue;
        const QString kind = f.at(0).trimmed();
        const QString id = f.at(1).trimmed();
        if ((kind != "apt" && kind != "flatpak") || id.isEmpty()) continue;
        const QString name = f.at(2).trimmed().isEmpty() ? id : f.at(2).trimmed();
        const QString oldv = f.at(3).trimmed();
        const QString newv = f.at(4).trimmed();
        const QString summary = f.size() > 5 ? f.at(5).trimmed() : QString();
        App a;
        a.id = id;
        a.kind = kind + "-update";
        a.name = name;
        a.cat = kind == "apt" ? "Debian 12" : "Flathub";
        a.icon = kind == "apt" ? "system-software-update" : "system-software-install";
        a.size = kind == "apt" ? "Debian package" : "Flatpak";
        a.source = kind == "apt" ? "Debian 12 update" : "Flathub update";
        QString desc = summary.isEmpty() ? QString() : summary + "\n";
        desc += QStringLiteral("Installed %1  \u2192  %2").arg(oldv.isEmpty() ? "?" : oldv,
                                                           newv.isEmpty() ? "latest" : newv);
        if (desc.size() > 200) desc = desc.left(197) + "...";
        a.desc = desc;
        a.version = newv;
        a.buttonLabel = "Update";
        pendingUpdates << a;
    }
    if (r.code != 0 && pendingUpdates.isEmpty()) {
        const QString err = text.trimmed();
        updatesStatus = "Could not check for updates." + (err.isEmpty() ? QString() : " " + err.right(300));
    } else if (pendingUpdates.isEmpty()) {
        updatesStatus = "All apps are up to date. Debian 12 packages and Flatpak apps have no updates.";
    } else {
        updatesStatus = QStringLiteral("%1 app update%2 available.")
                            .arg(pendingUpdates.size()).arg(pendingUpdates.size() == 1 ? "" : "s");
    }
    updatesChecked = true;
    statusBar()->showMessage(updatesStatus);
}

void StoreWindow::searchChanged() {
    if (!search->text().trimmed().isEmpty() && debianApps.isEmpty()) startRepoLoad();
    buildGrid();
}

void StoreWindow::selectCategory(int row) {
    if (row < 0 || row >= (int)(sizeof(STORE_NAV) / sizeof(STORE_NAV[0]))) return;
    currentCat = QString::fromUtf8(STORE_NAV[row].label);
    sectionTitle->setText(currentCat);
    if (currentCat == "Updates") {
        checkUpdates();
    } else if (currentCat == "Debian 12 repo" || currentCat == "Apps" || currentCat == "Games" ||
        currentCat == "Creativity" || currentCat == "Developer" || currentCat == "System" ||
        currentCat == "Installed")
        startRepoLoad();
    buildGrid();
}

bool StoreWindow::matches(const App &app, const QString &query) const {
    if (query.isEmpty()) return true;
    const QString text = QStringList{app.name, app.desc, app.cat, app.source, app.author}.join(' ').toLower();
    return text.contains(query);
}

bool StoreWindow::isInstalled(const App &app) const {
    const QString &kind = app.kind;
    const QString &cid = app.id;
    if (kind == "steam") return packages.contains("steam-launcher") || packages.contains("steam");
    if (kind == "lxde") return isExecFile("/usr/bin/startlxde") && isExecFile("/usr/bin/lxpanel");
    if (kind == "wine12") return isExecFile("/opt/wine-devel/bin/wine") || isExecFile("/opt/wine-versions/12.0-rc2/bin/wine");
    if (kind == "winetricks") return isExecFile("/usr/local/bin/winetricks") || packages.contains("winetricks");
    if (kind == "wine-manager" || kind == "winlayer") return false;
    if (kind == "kwallet") return isExecFile("/usr/bin/kwalletmanager5") || isExecFile("/usr/bin/kwalletmanager");
    if (kind == "ssf2" || kind == "community-ssf2") return isExecFile("/opt/ssf2-win/run-ssf2");
    if (kind == "ssf2-linux" || kind == "community-ssf2-linux") return isExecFile("/opt/ssf2-linux/run-ssf2");
    if (kind == "extension") {
        if (cid == "desktop-plasma")
            return isExecFile("/usr/bin/startplasma-x11") && isExecFile("/usr/bin/kwin_x11") &&
                   packages.contains("plasma-desktop") && packages.contains("kwin-x11");
        if (cid == "office") return isExecFile("/usr/bin/libreoffice") || packages.contains("libreoffice-writer");
        if (cid == "gaming") return packages.contains("steam-launcher") || packages.contains("steam");
        if (cid == "dev") return isExecFile("/usr/bin/gcc") && isExecFile("/usr/bin/git");
        if (cid == "media") return isExecFile("/usr/bin/vlc") || packages.contains("vlc");
        if (cid == "wine11") return isExecFile("/opt/wine-stable/bin/wine") || isExecFile("/opt/wine-versions/11.0/bin/wine");
        if (cid == "sudo-password-on") return !QFileInfo::exists("/etc/sudoers.d/90-sabyos-nopasswd");
        if (cid == "sudo-password-off") return QFileInfo::exists("/etc/sudoers.d/90-sabyos-nopasswd");
        return false;
    }
    if (kind == "community-deb" || kind == "community-appimage" || kind == "community-windows")
        return QFileInfo::exists(QStringLiteral("/var/lib/sabyos/community/%1.installed").arg(cid));
    if (kind == "theme") return QFileInfo::exists(SYSTEM_THEMES_DIR + "/" + cid + "/theme.json");
    return kind == "apt" ? packages.contains(cid) : flatpaks.contains(cid);
}

static void clearLayout(QLayout *layout) {
    while (layout->count()) {
        QLayoutItem *item = layout->takeAt(0);
        if (item->widget()) item->widget()->deleteLater();
        if (item->layout()) {
            clearLayout(item->layout());
            delete item->layout();
        }
        delete item;
    }
}

void StoreWindow::buildGrid() {
    clearLayout(grid);
    cards.clear();
    if (currentCat == "Updates") { buildUpdatesPage(); return; }
    if (currentCat == "Customization") { buildCustomization(); return; }
    const QString query = search->text().trimmed().toLower();
    const QString cat = currentCat;
    QList<App> apps;
    QSet<QString> seen;
    auto addApp = [&](const App &app) {
        if (seen.contains(app.id) || !matches(app, query)) return;
        seen.insert(app.id);
        apps << app;
    };
    if (cat == "Extensions") {
        for (const App &a : extensions) addApp(a);
    } else if (cat == "Community") {
        for (const App &a : communityApps) addApp(a);
    } else {
        QSet<QString> curatedIds;
        for (const App &a : catalog) curatedIds.insert(a.id);
        for (const App &a : extensions) curatedIds.insert(a.id);
        for (const App &a : catalog) {
            if (!query.isEmpty()) {
                if (cat == "Installed") { if (!isInstalled(a)) continue; }
                else if (cat != "Featured" && cat != "Installed" && a.cat != cat) continue;
            } else {
                if (cat == "Featured" && !a.featured) continue;
                if (cat == "Debian 12 repo") continue;
                if (cat != "Featured" && cat != "Installed" && a.cat != cat) continue;
                if (cat == "Installed" && !isInstalled(a)) continue;
            }
            addApp(a);
        }
        if (cat == "Installed") {
            for (const App &a : extensions) if (isInstalled(a)) addApp(a);
            for (const App &a : communityApps) if (isInstalled(a)) addApp(a);
        } else if (!query.isEmpty()) {
            for (const App &a : extensions) addApp(a);
            for (const App &a : communityApps) addApp(a);
        }
        if (!debianApps.isEmpty() && (!query.isEmpty() || cat == "Debian 12 repo" ||
            cat == "Apps" || cat == "Games" || cat == "Creativity" || cat == "Developer" ||
            cat == "System" || cat == "Installed")) {
            for (const App &a : debianApps) {
                if (curatedIds.contains(a.id) || seen.contains(a.id)) continue;
                if (cat == "Installed") {
                    if (!isInstalled(a)) continue;
                    if (!query.isEmpty() && !matches(a, query)) continue;
                    if (apps.size() >= 120) break;
                } else if (!query.isEmpty()) {
                    if (!matches(a, query)) continue;
                } else {
                    if (cat == "Debian 12 repo") {
                        if (apps.size() >= 120) break;
                    } else if (a.cat != cat) {
                        continue;
                    } else if (apps.size() >= 120) {
                        break;
                    }
                }
                seen.insert(a.id);
                apps << a;
                if (apps.size() >= 240 && !query.isEmpty()) break;
            }
        }
    }
    if (cat == "Community" && communityApps.isEmpty()) {
        QString msg;
        if (!communityLoaded) msg = "Loading the sabyOS Community repo...";
        else if (!communityError.isEmpty())
            msg = QStringLiteral("No community apps could be loaded. %1\n\nOpen the sabyOS Community repo on GitHub to send an app you made or ported from another Linux distribution.").arg(communityError);
        else msg = "No community apps yet.\n\nOpen the sabyOS Community repo on GitHub to send an app you made or ported from another Linux distribution. Accepted apps appear here after the community index is updated.";
        auto *box = new QWidget();
        auto *bl = new QVBoxLayout(box);
        bl->setContentsMargins(0, 10, 0, 0);
        auto *empty = new QLabel(msg);
        empty->setObjectName("muted");
        empty->setWordWrap(true);
        bl->addWidget(empty);
        auto *repoBtn = new QPushButton("Open community repo on GitHub");
        QObject::connect(repoBtn, &QPushButton::clicked, this, [this]() { openCommunityRepo(); });
        bl->addWidget(repoBtn, 0, Qt::AlignLeft);
        grid->addWidget(box, 0, 0, 1, 3);
        return;
    }
    if (cat == "Debian 12 repo" && debianApps.isEmpty()) {
        const QString msg = repoRunning ? "Loading the Debian 12 package list..."
                                        : QStringLiteral("The Debian 12 package list could not load. %1").arg(repoError);
        auto *empty = new QLabel(msg);
        empty->setObjectName("muted");
        grid->addWidget(empty, 0, 0);
        return;
    }
    if (apps.isEmpty()) {
        QString msg;
        if (!query.isEmpty())
            msg = QStringLiteral("No apps match \"%1\" in the curated list, extensions, community repo or the Debian 12 repository.\nCheck the spelling or press Refresh to reload.").arg(search->text());
        else if (cat == "Extensions") msg = "No extensions match this view.";
        else msg = "No apps match this view.";
        auto *empty = new QLabel(msg);
        empty->setObjectName("muted");
        empty->setWordWrap(true);
        grid->addWidget(empty, 0, 0);
        return;
    }
    int rowOffset = 0;
    if (apps.size() > 120 && cat != "Featured") {
        auto *more = new QLabel(QStringLiteral("Showing %1 results. Type more words in Search to narrow the list.").arg(apps.size()));
        more->setObjectName("muted");
        grid->addWidget(more, 0, 0, 1, 3);
        rowOffset = 1;
    }
    const int columns = 3;
    for (int index = 0; index < apps.size(); ++index) {
        const App app = apps.at(index);
        auto *card = new AppCard(app, isInstalled(app),
            [this](const App &a) { installApp(a); },
            [this](const App &a) { showDetails(a); });
        grid->addWidget(card, rowOffset + index / columns, index % columns);
        cards << card;
    }
    for (int col = 0; col < columns; ++col) grid->setColumnStretch(col, 1);
}

void StoreWindow::buildUpdatesPage() {
    auto *bar = new QWidget();
    auto *bl = new QHBoxLayout(bar);
    bl->setContentsMargins(0, 0, 0, 0);
    bl->setSpacing(8);
    auto *info = new QLabel(updatesStatus);
    info->setObjectName("muted");
    info->setWordWrap(true);
    bl->addWidget(info, 1);
    auto *checkBtn = new QPushButton("Check again");
    QObject::connect(checkBtn, &QPushButton::clicked, this, [this]() {
        if (busy) return;
        checkUpdates();
        buildGrid();
    });
    bl->addWidget(checkBtn);
    auto *allBtn = new QPushButton(QStringLiteral("Update all (%1)").arg(pendingUpdates.size()));
    allBtn->setStyleSheet(gTheme.qss(QString::fromUtf8(STORE_PRIMARY_QSS)));
    allBtn->setEnabled(!busy && !pendingUpdates.isEmpty());
    QObject::connect(allBtn, &QPushButton::clicked, this, [this]() { updateAll(); });
    bl->addWidget(allBtn);
    grid->addWidget(bar, 0, 0, 1, 3);
    int row = 1;
    if (pendingUpdates.isEmpty()) {
        auto *empty = new QLabel("No app updates found.\n\nDebian 12 packages and Flatpak apps are up to date. "
                                 "For sabyOS system hotfixes, open sabyOS Update.");
        empty->setObjectName("muted");
        empty->setWordWrap(true);
        grid->addWidget(empty, row++, 0, 1, 3);
        auto *sysBtn = new QPushButton("Open sabyOS Update");
        QObject::connect(sysBtn, &QPushButton::clicked, this, [this]() { openUpdate(); });
        grid->addWidget(sysBtn, row++, 0, 1, 1, Qt::AlignLeft);
        return;
    }
    const int columns = 3;
    for (int index = 0; index < pendingUpdates.size(); ++index) {
        const App app = pendingUpdates.at(index);
        auto *card = new AppCard(app, false,
            [this](const App &a) { updateApp(a); },
            nullptr);
        grid->addWidget(card, row + index / columns, index % columns);
        cards << card;
    }
    for (int col = 0; col < columns; ++col) grid->setColumnStretch(col, 1);
}

QList<App> StoreWindow::customLocalThemes() const {
    QList<App> themes;
    QSet<QString> seen;
    QString userDir = QString::fromLocal8Bit(qgetenv("SABYOS_USER_THEMES")).trimmed();
    if (userDir.isEmpty()) userDir = QDir::homePath() + "/.local/share/sabyos/themes";
    struct Base { QString path; bool system; };
    for (const Base &b : {Base{SYSTEM_THEMES_DIR, true}, Base{userDir, false}}) {
        QDir dir(b.path);
        if (!dir.exists()) continue;
        for (const QString &name : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
            const QString folder = b.path + "/" + name;
            QFile f(folder + "/theme.json");
            if (!f.open(QIODevice::ReadOnly)) continue;
            const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
            if (!doc.isObject()) continue;
            const QJsonObject data = doc.object();
            const QString tid = data.value("id").toString().trimmed().toLower();
            if (!QRegularExpression(THEME_ID_RE).match(tid).hasMatch() || seen.contains(tid)) continue;
            QString preview;
            for (const QString &key : {QString("preview"), QString("wallpaper")}) {
                const QJsonValue v = data.value(key);
                QString fname;
                if (v.isObject()) fname = v.toObject().value("file").toString();
                else if (v.isString()) fname = v.toString();
                if (fname.isEmpty()) continue;
                const QString cand = folder + "/" + QFileInfo(fname).fileName();
                if (QFileInfo::exists(cand)) { preview = cand; if (key == "preview") break; }
            }
            App t;
            t.id = tid; t.kind = "theme";
            t.name = data.value("name").toString(tid).left(60);
            t.cat = "Customization";
            t.desc = data.value("description").toString("Custom sabyOS theme.").left(300);
            t.author = data.value("author").toString("You").left(60);
            t.version = data.value("version").toString("1.0").left(20);
            t.base = data.value("base").toString("saby-green").left(20);
            t.accent = safeColor(data.value("accent").toString(), "#2be879");
            t.background = safeColor(data.value("background").toString(), "#07110c");
            t.text = safeColor(data.value("text").toString(), "#e8f6ee");
            t.local = true; t.isSystem = b.system;
            t.previewPath = preview;
            t.icon = "preferences-desktop-theme"; t.source = "Installed theme"; t.size = "Theme";
            themes << t;
            seen.insert(tid);
        }
    }
    return themes;
}

void StoreWindow::buildCustomization() {
    auto *bar = new QWidget();
    auto *bl = new QHBoxLayout(bar);
    bl->setContentsMargins(0, 0, 0, 0);
    bl->setSpacing(8);
    auto *info = new QLabel("Change colors, wallpaper and startup/shutdown sounds. Make your own theme, "
                            "install themes from the community, and share your themes with everyone. "
                            "Nothing is locked: any colors and any wallpaper work.");
    info->setObjectName("muted");
    info->setWordWrap(true);
    bl->addWidget(info, 1);
    auto *createBtn = new QPushButton("Create a theme");
    QObject::connect(createBtn, &QPushButton::clicked, this, [this]() { createThemeDialog(); });
    bl->addWidget(createBtn);
    auto *guideBtn = new QPushButton("Theme guide");
    guideBtn->setToolTip("Open the theme guide on GitHub");
    QObject::connect(guideBtn, &QPushButton::clicked, this, []() { QDesktopServices::openUrl(QUrl(THEME_GUIDE_URL)); });
    bl->addWidget(guideBtn);
    grid->addWidget(bar, 0, 0, 1, 3);
    const QList<App> local = customLocalThemes();
    QSet<QString> localIds;
    for (const App &a : local) localIds.insert(a.id);
    QHash<QString, App> communityById;
    for (const App &t : communityThemes) communityById.insert(t.id, t);
    QList<QPair<App, bool>> list;
    for (App item : local) {
        const App known = communityById.value(item.id);
        if (!known.id.isEmpty()) {
            App merged = known;
            merged.local = true;
            merged.isSystem = item.isSystem;
            merged.previewPath = item.previewPath;
            item = merged;
        }
        list << qMakePair(item, true);
    }
    for (const App &t : communityThemes) if (!localIds.contains(t.id)) list << qMakePair(t, false);
    int row = 1;
    if (list.isEmpty()) {
        const QString msg = !communityLoaded ? "Loading community themes..."
            : "No community themes yet. Make the first one with \"Create a theme\" and share it on GitHub.";
        auto *empty = new QLabel(msg);
        empty->setObjectName("muted");
        empty->setWordWrap(true);
        grid->addWidget(empty, row, 0, 1, 3);
        ++row;
    } else {
        const int columns = 3;
        for (int i = 0; i < list.size(); ++i) {
            auto *card = new ThemeCard(this, list.at(i).first, list.at(i).second);
            grid->addWidget(card, row + i / columns, i % columns);
        }
        row += (list.size() + columns - 1) / columns;
    }
    auto *note = new QFrame();
    note->setObjectName("card");
    auto *nl = new QVBoxLayout(note);
    nl->setContentsMargins(14, 12, 14, 12);
    auto *nt = new QLabel("Make and share your own theme");
    nt->setObjectName("appTitle");
    nl->addWidget(nt);
    auto *ntext = new QLabel("Create a theme with any colors, wallpaper and sounds. Then choose Share on its card: "
                             "sabyOS saves a .sabytheme file and opens a GitHub page where you can attach it for "
                             "the community. Theme files and scripts are in /usr/share/sabyos/themes. "
                             "Commands: sabyos-theme new, export, import, export or import .sabytheme files.");
    ntext->setObjectName("appDesc");
    ntext->setWordWrap(true);
    nl->addWidget(ntext);
    grid->addWidget(note, row, 0, 1, 3);
    for (int col = 0; col < 3; ++col) grid->setColumnStretch(col, 1);
}

void StoreWindow::showDetails(const App &app) {
    if (detailDialog) detailDialog->close();
    detailDialog = new AppDetailDialog(this, app);
    detailDialog->show();
    detailDialog->raise();
    detailDialog->activateWindow();
}

void StoreWindow::installTheme(const App &theme) {
    if (busy) return;
    if (theme.manifestUrl.isEmpty() || theme.sha256.isEmpty()) {
        QMessageBox::warning(this, "Theme", "This theme has no download link in the community index.");
        return;
    }
    const auto answer = QMessageBox::question(this, "Install " + theme.name,
        QStringLiteral("Install the theme \"%1\" by %2 for all users?\n\n%3\n\nIt needs administrator rights.")
            .arg(theme.name, theme.author.isEmpty() ? "Community" : theme.author, theme.desc),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
    if (answer != QMessageBox::Yes) return;
    runHelper(theme, "theme-install", {theme.manifestUrl, theme.sha256},
              "theme-install", QStringLiteral("Installing theme %1...").arg(theme.name));
}

void StoreWindow::applyTheme(const App &theme) {
    if (busy) return;
    runHelper(theme, "theme-apply", {theme.id}, "theme-apply",
              QStringLiteral("Applying theme %1...").arg(theme.name));
}

void StoreWindow::removeTheme(const App &theme) {
    if (busy) return;
    const auto answer = QMessageBox::question(this, "Remove " + theme.name,
        QStringLiteral("Remove the theme \"%1\" from the computer?").arg(theme.name),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes) return;
    runHelper(theme, "uninstall", {"theme", theme.id}, "theme-remove",
              QStringLiteral("Removing theme %1...").arg(theme.name));
}

void StoreWindow::shareTheme(const App &theme) {
    const QString out = QDir::homePath() + "/" + theme.id + ".sabytheme";
    runCmd("sabyos-theme", {"export", theme.id, out}, 60000);
    if (!QFileInfo::exists(out)) {
        QMessageBox::warning(this, "Share theme", "Could not export the theme to a .sabytheme file.");
        return;
    }
    const QString body = QStringLiteral("Theme: %1 (%2)\n\nPlease attach the file %3 to this issue.\n"
                                        "You can also add the folder themes/%2/ to the repository and share it there.\n")
                             .arg(theme.name, theme.id, out);
    const QString url = THEME_SHARE_URL + "?title=" + QString::fromLatin1(QUrl::toPercentEncoding("Theme: " + theme.name))
                      + "&body=" + QString::fromLatin1(QUrl::toPercentEncoding(body));
    QMessageBox box(this);
    box.setWindowTitle("Share theme");
    box.setText(QStringLiteral("Your theme file is ready:\n%1\n\nShare it with the community on GitHub.").arg(out));
    auto *openBtn = box.addButton("Open GitHub", QMessageBox::AcceptRole);
    box.addButton("Close", QMessageBox::RejectRole);
    box.exec();
    if (box.clickedButton() == openBtn) QDesktopServices::openUrl(QUrl(url));
}

void StoreWindow::createThemeDialog() {
    if (busy) return;
    ThemeCreateDialog dlg(this);
    if (dlg.exec() != QDialog::Accepted) return;
    QString tmp, err;
    App theme;
    if (!dlg.buildTheme(&tmp, &theme, &err)) {
        QMessageBox::warning(this, "Create theme", "Could not make the theme: " + err);
        return;
    }
    runHelper(theme, "theme-install-dir", {tmp}, "theme-install",
              QStringLiteral("Installing theme %1...").arg(theme.name), tmp);
}

bool StoreWindow::expertLinuxOn() const {
    if (!isExecFile("/usr/local/bin/sabyos-expert-linux")) return true;
    return runCmd("/usr/local/bin/sabyos-expert-linux", {"check"}, 5000).code == 0;
}

bool StoreWindow::canOpen(const App &app) const {
    if (app.kind == "wine-manager" || app.kind == "winlayer") return true;
    if (!isInstalled(app)) return false;
    return launchCommandFor(app).ok;
}

bool StoreWindow::canUninstall(const App &app) const {
    return isInstalled(app) && canUninstallKind(app);
}

bool StoreWindow::openApp(const App &app) {
    LaunchCmd target = launchCommandFor(app);
    if (!target.ok) return false;
    QStringList argv = target.argv;
    if (target.terminal && !expertLinuxOn()) {
        QMessageBox::warning(this, app.name,
            QStringLiteral("%1 is a terminal program. Turn on Expert Linux in sabyOS Settings > System to use it.").arg(app.name));
        return false;
    }
    if (target.terminal) {
        for (const QString &cand : {"x-terminal-emulator", "konsole", "lxterminal", "qterminal", "xterm"}) {
            const QString term = whichCmd(cand);
            if (!term.isEmpty()) { argv.prepend("-e"); argv.prepend(term); break; }
        }
    }
    if (argv.isEmpty()) return false;
    if (!argv.first().startsWith('/')) {
        const QString prog = whichCmd(argv.first());
        if (prog.isEmpty()) {
            QMessageBox::warning(this, app.name, QStringLiteral("The program %1 is not installed.").arg(argv.first()));
            return false;
        }
        argv[0] = prog;
    }
    if (!isExecFile(argv.first())) {
        QMessageBox::warning(this, app.name, QStringLiteral("The program %1 is not installed.").arg(argv.first()));
        return false;
    }
    const QString program = argv.takeFirst();
    if (!QProcess::startDetached(program, argv)) {
        QMessageBox::warning(this, app.name, QStringLiteral("Could not start %1.").arg(app.name));
        return false;
    }
    statusBar()->showMessage(QStringLiteral("Opening %1...").arg(app.name));
    QTimer::singleShot(900, this, [this]() {
        if (isVisible() && !isMinimized()) showMinimized();
    });
    return true;
}

void StoreWindow::readOutput() {
    if (proc) output += QString::fromUtf8(proc->readAllStandardOutput());
}

void StoreWindow::reloadDialogs() {
    if (wineDialog) wineDialog->reload();
    if (winLayerDialog) winLayerDialog->reload();
}

void StoreWindow::finishInstall(int code, const QString &out) {
    if (progress) { progress->close(); progress->deleteLater(); progress = nullptr; }
    busy = false;
    const App app = activeApp;
    if (!tempEntry.isEmpty()) {
        QFileInfo ti(tempEntry);
        if (ti.isDir()) QDir(tempEntry).removeRecursively();
        else QFile::remove(tempEntry);
        tempEntry.clear();
    }
    packages = installedPackages();
    flatpaks = installedFlatpaks();
    buildGrid();
    reloadDialogs();
    QStringList lines = out.trimmed().split('\n', Qt::SkipEmptyParts);
    while (lines.size() > 12) lines.removeFirst();
    const QString tail = lines.join('\n');
    QString action = activeAction;
    if (action == "theme-install" || action == "theme-apply" || action == "theme-remove") {
        activeAction = "install";
        if (code == 0) {
            if (action == "theme-install") {
                statusBar()->showMessage(QStringLiteral("Theme %1 installed.").arg(app.name));
                QMessageBox::information(this, "Theme installed",
                    QStringLiteral("\"%1\" is installed. Click Apply on the theme card to use it.").arg(app.name));
            } else if (action == "theme-apply") {
                statusBar()->showMessage(QStringLiteral("Theme %1 applied.").arg(app.name));
                const QString exe = whichCmd("sabyos-theme").isEmpty() ? QString("/usr/local/bin/sabyos-theme") : whichCmd("sabyos-theme");
                QStringList args{"refresh", app.id};
                QProcess::startDetached(exe, args);
                QMessageBox::information(this, "Theme applied", QStringLiteral("sabyOS now uses the theme \"%1\".").arg(app.name));
            } else {
                statusBar()->showMessage(QStringLiteral("Theme %1 removed.").arg(app.name));
                QMessageBox::information(this, "Theme removed", QStringLiteral("The theme \"%1\" was removed.").arg(app.name));
            }
        } else {
            statusBar()->showMessage(QStringLiteral("Theme action failed for %1.").arg(app.name));
            QMessageBox::warning(this, "Theme action failed",
                QStringLiteral("Could not finish the theme action for \"%1\".\n\n%2").arg(app.name, tail.right(1500)));
        }
        return;
    }
    if (action == "uninstall") {
        activeAction = "install";
        updatesChecked = false;
        if (code == 0) {
            statusBar()->showMessage(QStringLiteral("%1 was uninstalled.").arg(app.name));
            QMessageBox::information(this, "Uninstalled", QStringLiteral("%1 was uninstalled.\n\n%2").arg(app.name, tail.right(800)));
        } else {
            statusBar()->showMessage(QStringLiteral("Uninstall failed for %1.").arg(app.name));
            QMessageBox::warning(this, "Uninstall failed", QStringLiteral("Could not uninstall %1.\n\n%2").arg(app.name, tail.right(1500)));
        }
        return;
    }
    if (action == "update") {
        activeAction = "install";
        updatesChecked = false;
        checkUpdates();
        buildGrid();
        if (code == 0) {
            statusBar()->showMessage(QStringLiteral("%1 updated.").arg(app.name));
            QMessageBox::information(this, "Update finished",
                QStringLiteral("%1 is up to date.\n\n%2").arg(app.name,
                    tail.isEmpty() ? QStringLiteral("The app update finished.") : tail.right(1200)));
        } else {
            statusBar()->showMessage(QStringLiteral("Update failed for %1.").arg(app.name));
            QMessageBox::warning(this, "Update failed",
                QStringLiteral("Could not update %1.\n\n%2\n\nCheck your Internet connection and try again.")
                    .arg(app.name, tail.right(1500)));
        }
        return;
    }
    updatesChecked = false;
    const bool isWinever = app.kind == "winever-install" || app.kind == "winever-use";
    const bool isLayer = app.kind == "winlayer-install";
    if (code == 0) {
        statusBar()->showMessage(QStringLiteral("%1 ready.").arg(app.name));
        if (isLayer) QMessageBox::information(this, "Windows Compatibility Layer", QStringLiteral("%1 is ready.\n\n%2").arg(app.name, tail.right(800)));
        else if (isWinever) QMessageBox::information(this, "Wine version", QStringLiteral("%1 is ready.\n\n%2").arg(app.name, tail.right(800)));
        else QMessageBox::information(this, "Installed", QStringLiteral("%1 is installed.\n\nYou can open it from the Start menu.").arg(app.name));
    } else {
        statusBar()->showMessage(QStringLiteral("Install failed for %1.").arg(app.name));
        QMessageBox::warning(this, "Install failed",
            QStringLiteral("Could not finish %1.\n\n%2\n\nCheck your Internet connection and the computer clock, then try again.").arg(app.name, tail.right(1500)));
    }
}

void StoreWindow::runHelper(const App &app, const QString &helperKind, const QStringList &helperArgs,
                            const QString &action, const QString &busyText, const QString &tempPath) {
    QString sudo = sudoNoPasswd() ? sudoPath() : QString();
    QByteArray stdinData;
    if (sudo.isEmpty()) {
        sudo = sudoPath();
        if (sudo.isEmpty()) {
            QMessageBox::warning(this, "Administrator rights needed",
                                 "sudo is not installed. Run: sabyos-user-mode root");
            return;
        }
        struct passwd *pw = getpwuid(getuid());
        QString user = QString::fromLocal8Bit(qgetenv("USER"));
        if (pw && pw->pw_name) user = QString::fromUtf8(pw->pw_name);
        if (user.isEmpty()) user = "your user";
        bool ok = false;
        const QString actionWord = action.startsWith("uninstall") || action.startsWith("theme-remove")
            ? "remove" : (action == "update" ? "update" : "install");
        const QString password = QInputDialog::getText(this, "Administrator password",
            QStringLiteral("Enter the password for %1\nto %2 %3:").arg(user, actionWord, app.name),
            QLineEdit::Password, QString(), &ok);
        if (!ok || password.isEmpty()) return;
        stdinData = password.toUtf8() + "\n";
    }
    if (!tempPath.isEmpty()) tempEntry = tempPath;
    QStringList cmd;
    if (stdinData.isEmpty()) cmd << sudo << "-n" << STORE_HELPER << helperKind << helperArgs;
    else cmd << sudo << "-S" << "-p" << "" << STORE_HELPER << helperKind << helperArgs;
    busy = true;
    for (AppCard *card : cards) {
        if (card->app.id == app.id && card->app.kind == app.kind) card->setBusy(busyText);
        else if (card->button) card->button->setEnabled(false);
    }
    progress = new QProgressDialog(busyText, QString(), 0, 0, this);
    progress->setWindowTitle("sabyOS Store");
    progress->setCancelButton(nullptr);
    progress->setWindowModality(Qt::WindowModal);
    progress->setMinimumDuration(0);
    progress->show();
    statusBar()->showMessage(busyText.simplified());
    output.clear();
    activeApp = app;
    activeAction = action;
    proc = new QProcess(this);
    proc->setProcessChannelMode(QProcess::MergedChannels);
    QObject::connect(proc, &QProcess::readyReadStandardOutput, this, [this]() { readOutput(); });
    QObject::connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                     [this](int code, QProcess::ExitStatus) {
        readOutput();
        finishInstall(code, output);
    });
    QObject::connect(proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError err) {
        if (err == QProcess::FailedToStart) finishInstall(-1, "Could not start the installer helper. Run sabyos-check-deps to check the system.");
    });
    proc->start(cmd.first(), cmd.mid(1));
    if (!stdinData.isEmpty() && proc->waitForStarted(2000)) {
        proc->write(stdinData);
        proc->closeWriteChannel();
    }
}

void StoreWindow::installApp(const App &app) {
    if (busy) return;
    if (app.kind == "wine-manager") {
        if (!wineDialog) wineDialog = new WineManagerDialog(this);
        wineDialog->reload(); wineDialog->show(); wineDialog->raise(); wineDialog->activateWindow();
        return;
    }
    if (app.kind == "winlayer") {
        if (!winLayerDialog) winLayerDialog = new WinLayerDialog(this);
        winLayerDialog->reload(); winLayerDialog->show(); winLayerDialog->raise(); winLayerDialog->activateWindow();
        return;
    }
    if (app.kind == "theme") { installTheme(app); return; }
    const QString sourceLabel = app.source.isEmpty() ? (app.kind == "flatpak" ? "Flathub" : "Debian curated") : app.source;
    const bool isWinever = app.kind == "winever-install" || app.kind == "winever-use" || app.kind == "winlayer-install";
    const QString verb = app.kind == "winever-use" ? "Use" : "Install";
    const QString extra = app.kind == "winever-use" ? "" : " and Internet";
    const auto answer = QMessageBox::question(this, verb + " " + app.name,
        QStringLiteral("%1 %2 now?\n\nSource: %3\n%4\n\nThis needs administrator rights%5.")
            .arg(verb, app.name, sourceLabel, app.desc, extra),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
    if (answer != QMessageBox::Yes) return;
    QString helperKind = app.kind;
    QString helperArg = app.id;
    QString tempPath;
    if (app.kind == "community-deb" || app.kind == "community-appimage" ||
        app.kind == "community-ssf2" || app.kind == "community-ssf2-linux" ||
        app.kind == "community-windows") {
        const QString path = QStringLiteral("/tmp/sabyos-community-%1-%2.json")
            .arg(QCoreApplication::applicationPid()).arg(QDateTime::currentMSecsSinceEpoch());
        if (!writeTextFile(path, QJsonDocument(app.rawEntry).toJson(QJsonDocument::Compact))) {
            QMessageBox::warning(this, "Community app", "Could not prepare the community app file.");
            return;
        }
        ::chmod(path.toLocal8Bit().constData(), 0644);
        tempPath = path;
        helperKind = "community-file";
        helperArg = path;
    }
    runHelper(app, helperKind, {helperArg}, "install",
              (isWinever ? QStringLiteral("Using %1...") : QStringLiteral("Installing %1...")).arg(app.name) + "\nThis can take a few minutes.",
              tempPath);
}

void StoreWindow::uninstallApp(const App &app) {
    if (busy) return;
    if (!canUninstall(app)) return;
    runHelper(app, "uninstall", {app.kind, app.id}, "uninstall",
              QStringLiteral("Uninstalling %1...\nThis can take a minute.").arg(app.name));
}

void StoreWindow::updateApp(const App &app) {
    if (busy) return;
    const QString kind = app.kind == "apt-update" ? "apt" : "flatpak";
    const auto answer = QMessageBox::question(this, "Update " + app.name,
        QStringLiteral("Update %1 now?\n\n%2\n\nSource: %3\n\nThis needs administrator rights and Internet.")
            .arg(app.name, app.desc, app.source),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
    if (answer != QMessageBox::Yes) return;
    runHelper(app, "upgrade", {kind, app.id}, "update",
              QStringLiteral("Updating %1...").arg(app.name));
}

void StoreWindow::updateAll() {
    if (busy || pendingUpdates.isEmpty()) return;
    const int count = pendingUpdates.size();
    const auto answer = QMessageBox::question(this, "Update all apps",
        QStringLiteral("Update %1 app%2 now?\n\nDebian 12 packages and Flatpak apps are updated. "
                       "This needs administrator rights and Internet.")
            .arg(count).arg(count == 1 ? "" : "s"),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
    if (answer != QMessageBox::Yes) return;
    App app;
    app.id = "all";
    app.kind = "update-all";
    app.name = "All apps";
    runHelper(app, "upgrade", {"all"}, "update",
              QStringLiteral("Updating %1 apps...\nThis can take a few minutes.").arg(count));
}

// ---------------------------------------------------------------------------
// main
// ---------------------------------------------------------------------------

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    gTheme = Theme::load();
    QIcon::setThemeName(gTheme.iconTheme);
    app.setApplicationName("sabyOS Store");
    app.setFont(QFont("Ubuntu", 10));
    StoreWindow window;
    window.show();
    const QStringList args = app.arguments();
    const int tabIdx = args.indexOf("--tab");
    if (tabIdx >= 0 && tabIdx + 1 < args.size()) {
        const QString want = args.at(tabIdx + 1).trimmed().toLower();
        if (auto *nav = window.findChild<QListWidget *>("nav")) {
            for (int row = 0; row < nav->count(); ++row) {
                if (nav->item(row)->text().toLower() == want) { nav->setCurrentRow(row); break; }
            }
        }
    }
    const int shotIdx = args.indexOf("--screenshot");
    if (shotIdx >= 0) {
        const QString shot = (shotIdx + 1 < args.size()) ? args.at(shotIdx + 1) : QStringLiteral("/tmp/store.png");
        QTimer::singleShot(4200, &window, [&window, &app, shot]() {
            window.grab().save(shot);
            app.quit();
        });
    }
    return app.exec();
}

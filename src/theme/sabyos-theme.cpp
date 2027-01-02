// sabyOS theme tool (C++ / Qt5 Core+Gui+Network, no Python).
// Replaces the Python sabyos-theme helper (Hotfix 66).
#include <QtCore>
#include <QtNetwork>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <dirent.h>
#include <cstdio>
#include <cmath>
#include <functional>
#include "themes_data.h.inc"

struct Fail {
    QString message;
    explicit Fail(const QString &m) : message(m) {}
};

static const QStringList BASE_IDS = {"saby-green", "dex-pink"};
static const QStringList PALETTE_TOKENS = {
    "bg", "bg_card", "bg_card_hover", "bg_log", "bg_field", "bg_header1",
    "bg_header2", "bg_header3", "border", "border_soft", "border_input",
    "border_disabled", "accent", "accent_hover", "accent_text", "text",
    "text_bright", "text_title", "text_card_title", "text_sub", "text_muted",
    "text_disabled", "text_log", "good", "warn", "err", "button_bg",
    "button_hover_bg", "scroll", "scroll_hover", "selection_bg",
    "selection_text", "sel_bg", "sel_text", "list_bg", "status_ok",
    "accent_soft", "tab_bg", "item_selected", "accent_pressed", "err_border",
    "err_dark", "border_danger", "danger_bg", "danger_fg", "danger_border",
    "danger_bg_hover", "danger_fg_hover", "danger_bg_off", "danger_fg_off",
    "danger_border_off", "item_selected_text", "button_accent", "graph_bg",
    "graph_grid", "dialog_bg", "toast_bg"
};
static const QStringList SOUND_NAMES = {"startup", "shutdown", "logoff", "logon"};
static const QStringList WALLPAPER_EXT = {".png", ".jpg", ".jpeg", ".webp"};
static const QStringList PREVIEW_EXT = {".png", ".jpg", ".jpeg", ".webp"};
static const QStringList SOUND_EXT = {".ogg", ".oga"};
static const qint64 MAX_WALLPAPER = 25 * 1024 * 1024;
static const qint64 MAX_SOUND = 8 * 1024 * 1024;
static const qint64 MAX_PREVIEW = 4 * 1024 * 1024;
static const QString ICON_STAMP = "sabyos-icon-theme-4";
static const QString PLASMA_STAMP = "sabyos-plasma-theme-2";
static const QString GTK_STAMP = "sabyos-gtk-theme-4";
static const QString THEME_DIR_SYSTEM = "usr/share/sabyos/themes";

static QMap<QString, QJsonObject> gThemes;
static QStringList gThemeIds;

static const char *kDoc =
"sabyos-theme - switch, make and share sabyOS desktop themes.\n"
"\n"
"Built-in themes: saby-green and dex-pink. Any user can add custom themes\n"
"(any colors, wallpaper and startup/shutdown sounds).\n"
"\n"
"Usage:\n"
"  sabyos-theme status                 print the active theme id\n"
"  sabyos-theme list                   list built-in and custom themes\n"
"  sabyos-theme system-apply <id>      (root) apply a theme for the whole system\n"
"  sabyos-theme apply <id>             (root) apply a theme and refresh the desktop\n"
"  sabyos-theme user-apply [id]        apply a theme to the current user only\n"
"  sabyos-theme refresh                reload the running desktop session\n"
"  sabyos-theme ensure                 (root) re-sync the system with the saved theme\n"
"  sabyos-theme generate <id>          (root) build icons / Plasma / GTK assets only\n"
"  sabyos-theme generate-all           (root) build the assets for all themes\n"
"  sabyos-theme new <id> [options]     make a theme in your account (no root):\n"
"      --name NAME --base saby-green|dex-pink --accent #rrggbb\n"
"      --background #rrggbb --text #rrggbb --panel #rrggbb\n"
"      --wallpaper FILE --startup FILE --shutdown FILE --preview FILE\n"
"      --description TEXT --author NAME [--install]\n"
"  sabyos-theme install <folder>       (root) install a theme folder for all users\n"
"  sabyos-theme import <file> [--user] install a .sabytheme package or theme.json\n"
"  sabyos-theme import-url <url> [sha256] (root) install a theme from a URL\n"
"  sabyos-theme export <id> [file]     save a custom theme as a .sabytheme file\n"
"  sabyos-theme remove <id>            (root) remove a custom theme\n";

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------
static void logMsg(const QString &msg) {
    fputs(msg.toLocal8Bit().constData(), stdout);
    fputc('\n', stdout);
    fflush(stdout);
}

static bool isRoot() { return ::geteuid() == 0; }

static QString homeDir() {
    const QString h = qEnvironmentVariable("HOME");
    return !h.isEmpty() ? h : homeDir();
}

static QString rootPath(const QString &rel = QString()) {
    QString r = rel;
    while (r.startsWith('/')) r.remove(0, 1);
    QString base = qEnvironmentVariable("SABYOS_ROOT");
    while (base.endsWith('/')) base.chop(1);
    if (base.isEmpty()) return r.isEmpty() ? QStringLiteral("/") : "/" + r;
    return r.isEmpty() ? base : base + "/" + r;
}

static bool lexists(const QString &path) {
    struct stat st;
    return ::lstat(QFile::encodeName(path).constData(), &st) == 0;
}

static bool isDir(const QString &p) {
    struct stat st;
    return !p.isEmpty() && ::stat(QFile::encodeName(p).constData(), &st) == 0 && S_ISDIR(st.st_mode);
}

static bool isSymlink(const QString &p) {
    struct stat st;
    return ::lstat(QFile::encodeName(p).constData(), &st) == 0 && S_ISLNK(st.st_mode);
}

static bool isFile(const QString &p) {
    struct stat st;
    return !p.isEmpty() && ::stat(QFile::encodeName(p).constData(), &st) == 0 && S_ISREG(st.st_mode);
}

static bool readText(const QString &path, QString *out) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    *out = QString::fromUtf8(f.readAll());
    return true;
}

static QString readTextOr(const QString &path, const QString &def = QString()) {
    QString t;
    return readText(path, &t) ? t : def;
}

static bool readBytes(const QString &path, QByteArray *out) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    *out = f.readAll();
    return true;
}

static bool writeBytes(const QString &path, const QByteArray &data, int mode = 0644,
                       int uid = -1, int gid = -1) {
    const QString dir = QFileInfo(path).absolutePath();
    if (!dir.isEmpty() && !isDir(dir)) QDir().mkpath(dir);
    const QString tmp = path + ".sabyos-tmp";
    QFile f(tmp);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    if (f.write(data) != data.size()) { f.close(); QFile::remove(tmp); return false; }
    f.close();
    ::chmod(QFile::encodeName(tmp).constData(), mode);
    if (uid >= 0) ::chown(QFile::encodeName(tmp).constData(), (uid_t)uid, (gid_t)gid);
    if (::rename(QFile::encodeName(tmp).constData(), QFile::encodeName(path).constData()) != 0) {
        QFile::remove(tmp);
        return false;
    }
    return true;
}

static bool writeText(const QString &path, const QString &text, int mode = 0644,
                      int uid = -1, int gid = -1) {
    return writeBytes(path, text.toUtf8(), mode, uid, gid);
}

static QStringList listNames(const QString &dir) {
    QDir d(dir);
    return d.entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDir::Name);
}

static QStringList listFilesSorted(const QString &dir) {
    QDir d(dir);
    return d.entryList(QDir::Files | QDir::Hidden | QDir::System, QDir::Name);
}

static void removeTree(const QString &path) {
    struct stat st;
    if (::lstat(QFile::encodeName(path).constData(), &st) != 0) return;
    if (!S_ISDIR(st.st_mode) || S_ISLNK(st.st_mode)) {
        ::unlink(QFile::encodeName(path).constData());
        return;
    }
    for (const QString &name : listNames(path)) removeTree(path + "/" + name);
    ::rmdir(QFile::encodeName(path).constData());
}

static void copyTree(const QString &src, const QString &dst) {
    struct stat st;
    if (::lstat(QFile::encodeName(src).constData(), &st) != 0) return;
    if (S_ISLNK(st.st_mode)) {
        char buf[4096];
        ssize_t n = ::readlink(QFile::encodeName(src).constData(), buf, sizeof(buf) - 1);
        if (n >= 0) {
            buf[n] = 0;
            QDir().mkpath(QFileInfo(dst).absolutePath());
            ::symlink(buf, QFile::encodeName(dst).constData());
        }
        return;
    }
    if (S_ISDIR(st.st_mode)) {
        QDir().mkpath(dst);
        for (const QString &name : listNames(src)) copyTree(src + "/" + name, dst + "/" + name);
        ::chmod(QFile::encodeName(dst).constData(), st.st_mode & 07777);
        return;
    }
    if (S_ISREG(st.st_mode)) {
        QDir().mkpath(QFileInfo(dst).absolutePath());
        if (QFile::exists(dst)) QFile::remove(dst);
        if (QFile::copy(src, dst)) {
            ::chmod(QFile::encodeName(dst).constData(), st.st_mode & 07777);
            QFile f(dst);
            f.open(QIODevice::ReadWrite);
            f.setFileTime(QFileInfo(src).lastModified(), QFileDevice::FileModificationTime);
            f.close();
        }
    }
}

static void copyFile(const QString &src, const QString &dst) {
    QDir().mkpath(QFileInfo(dst).absolutePath());
    if (QFile::exists(dst)) QFile::remove(dst);
    QFile::copy(src, dst);
}

static void moveReplace(const QString &tmp, const QString &dst) {
    if (lexists(dst)) removeTree(dst);
    QDir().mkpath(QFileInfo(dst).absolutePath());
    ::rename(QFile::encodeName(tmp).constData(), QFile::encodeName(dst).constData());
}

static QString replaceFirstMatch(const QString &text, const QRegularExpression &re,
                                 const std::function<QString(const QRegularExpressionMatch &)> &fn) {
    auto m = re.match(text);
    if (!m.hasMatch()) return text;
    return text.left(m.capturedStart()) + fn(m) + text.mid(m.capturedEnd());
}

static QString regexReplaceAll(const QString &text, const QRegularExpression &re,
                               const std::function<QString(const QRegularExpressionMatch &)> &fn) {
    QString out;
    int last = 0;
    auto it = re.globalMatch(text);
    while (it.hasNext()) {
        auto m = it.next();
        out += text.mid(last, m.capturedStart() - last);
        out += fn(m);
        last = m.capturedEnd();
    }
    out += text.mid(last);
    return out;
}

static QStringList splitLinesPy(const QString &s) {
    QStringList out;
    QString cur;
    const int n = s.size();
    for (int i = 0; i < n; ++i) {
        const QChar c = s.at(i);
        if (c == '\r') {
            if (i + 1 < n && s.at(i + 1) == '\n') ++i;
            out.append(cur);
            cur.clear();
        } else if (c == '\n') {
            out.append(cur);
            cur.clear();
        } else {
            cur += c;
        }
    }
    if (!cur.isEmpty()) out.append(cur);
    else if (n > 0 && s.at(n - 1) != '\n' && s.at(n - 1) != '\r') out.append(cur);
    return out;
}

static QString rstrips(const QString &s, QChar ch) {
    QString r = s;
    while (r.endsWith(ch)) r.chop(1);
    return r;
}

static QString collapseSpaces(const QString &s) {
    return s.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts).join(' ');
}

static QString sha256File(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return QString();
    QCryptographicHash h(QCryptographicHash::Sha256);
    if (!h.addData(&f)) return QString();
    return QString::fromLatin1(h.result().toHex());
}

static QString sha256Bytes(const QByteArray &data) {
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
}

static QString whichExe(const QString &name) {
    return QStandardPaths::findExecutable(name);
}

// ---------------------------------------------------------------------------
// Theme data
// ---------------------------------------------------------------------------
static QJsonObject objOf(const QJsonObject &o, const QString &key) {
    return o.value(key).toObject();
}

static QString strOf(const QJsonObject &o, const QString &key, const QString &def = QString()) {
    const QJsonValue v = o.value(key);
    if (v.isString()) return v.toString();
    if (v.isUndefined() || v.isNull()) return def;
    return v.toVariant().toString();
}

static void loadBuiltins() {
    QJsonDocument doc = QJsonDocument::fromJson(QByteArray(kThemesJson));
    const QJsonObject all = doc.object();
    gThemes.clear();
    gThemeIds.clear();
    for (const QString &id : BASE_IDS) {
        const QJsonObject t = all.value(id).toObject();
        if (!t.isEmpty()) {
            gThemes.insert(id, t);
            gThemeIds.append(id);
        }
    }
}

static QString normalizeId(const QString &raw) {
    QString value = raw.trimmed().toLower();
    value.replace('_', '-');
    static const QMap<QString, QString> aliases = {
        {"green", "saby-green"}, {"sabyos", "saby-green"}, {"saby", "saby-green"},
        {"default", "saby-green"}, {"saby-dark-green", "saby-green"},
        {"pink", "dex-pink"}, {"dexpink", "dex-pink"}, {"dex", "dex-pink"},
        {"dex-pink", "dex-pink"}
    };
    if (aliases.contains(value)) value = aliases.value(value);
    return gThemes.contains(value) ? value : QStringLiteral("saby-green");
}

static QString currentId() {
    const QString env = qEnvironmentVariable("SABYOS_THEME").trimmed();
    if (!env.isEmpty()) return normalizeId(env);
    QString text;
    if (readText(rootPath("etc/sabyos/theme"), &text)) return normalizeId(text);
    return QStringLiteral("saby-green");
}

static QJsonObject themeInfo(const QString &themeId) {
    return gThemes.value(normalizeId(themeId));
}

static QString themeAsset(const QString &themeId, const QString &sub) {
    return rootPath("usr/share/sabyos/themes/" + normalizeId(themeId) + "/" + sub);
}

// ---------------------------------------------------------------------------
// INI helpers
// ---------------------------------------------------------------------------
struct IniBlock {
    bool hasHeader = false;
    QString header;
    QStringList lines;
};

static QList<IniBlock> parseIni(const QString &text) {
    QList<IniBlock> blocks;
    IniBlock first;
    blocks.append(first);
    for (const QString &line : splitLinesPy(text)) {
        const QString st = line.trimmed();
        if (st.startsWith('[') && st.endsWith(']') && st.size() >= 2) {
            IniBlock b;
            b.hasHeader = true;
            b.header = st.mid(1, st.size() - 2);
            blocks.append(b);
        } else {
            blocks.last().lines.append(line);
        }
    }
    return blocks;
}

static QString dumpIni(const QList<IniBlock> &blocks) {
    QStringList out;
    for (const IniBlock &b : blocks) {
        if (b.hasHeader) out.append("[" + b.header + "]");
        out += b.lines;
    }
    return rstrips(out.join('\n'), '\n') + "\n";
}

struct IniUpdate { QString section, key, value; };

static QString iniSet(const QString &text, const QList<IniUpdate> &updates) {
    QList<IniBlock> blocks = parseIni(text);
    for (const IniUpdate &u : updates) {
        int target = -1;
        for (int i = 0; i < blocks.size(); ++i) {
            if (blocks.at(i).hasHeader && blocks.at(i).header == u.section) { target = i; break; }
        }
        if (target < 0) {
            IniBlock b;
            b.hasHeader = true;
            b.header = u.section;
            blocks.append(b);
            target = blocks.size() - 1;
        }
        const QString prefix = u.key + "=";
        bool found = false;
        for (int i = 0; i < blocks[target].lines.size(); ++i) {
            if (blocks[target].lines.at(i).startsWith(prefix)) {
                blocks[target].lines[i] = prefix + u.value;
                found = true;
            }
        }
        if (!found) blocks[target].lines.append(prefix + u.value);
    }
    return dumpIni(blocks);
}

// ---------------------------------------------------------------------------
// Colors and recoloring
// ---------------------------------------------------------------------------
static int pyRound(double x) {
    if (x >= 0) return (int)std::floor(x + 0.5 - 1e-12);
    return (int)std::ceil(x - 0.5 + 1e-12);
}

static QString rgbToHex(int r, int g, int b) {
    r = qBound(0, r, 255); g = qBound(0, g, 255); b = qBound(0, b, 255);
    return QString::asprintf("#%02x%02x%02x", r, g, b);
}

struct RGB { int r = 0, g = 0, b = 0; };

static RGB hexToRgb(const QString &hx0) {
    QString hx = hx0;
    if (hx.startsWith('#')) hx.remove(0, 1);
    RGB c;
    if (hx.size() < 6) return c;
    bool ok1 = false, ok2 = false, ok3 = false;
    c.r = hx.mid(0, 2).toInt(&ok1, 16);
    c.g = hx.mid(2, 2).toInt(&ok2, 16);
    c.b = hx.mid(4, 2).toInt(&ok3, 16);
    return c;
}

struct HLS { double h = 0, l = 0, s = 0; };

static double wrapUnit(double v);

static HLS rgbToHls(double r, double g, double b) {
    const double maxc = std::max({r, g, b});
    const double minc = std::min({r, g, b});
    const double sumc = maxc + minc;
    const double rangec = maxc - minc;
    HLS out;
    out.l = sumc / 2.0;
    if (minc == maxc) { out.h = 0.0; out.s = 0.0; return out; }
    if (out.l <= 0.5) out.s = rangec / sumc;
    else out.s = rangec / (2.0 - maxc - minc);
    const double rc = (maxc - r) / rangec;
    const double gc = (maxc - g) / rangec;
    const double bc = (maxc - b) / rangec;
    double h;
    if (r == maxc) h = bc - gc;
    else if (g == maxc) h = 2.0 + rc - bc;
    else h = 4.0 + gc - rc;
    h = wrapUnit(h / 6.0);
    out.h = h;
    return out;
}

// Use only subtraction so the binary does not need libm fmod@GLIBC_2.38.
static double wrapUnit(double v) {
    if (v >= 1.0 || v <= -1.0) v -= (double)(long long)v;
    if (v < 0) v += 1.0;
    if (v >= 1.0) v -= 1.0;
    return v;
}

static double hlsV(double m1, double m2, double hue) {
    hue = wrapUnit(hue);
    if (hue < 1.0 / 6.0) return m1 + (m2 - m1) * hue * 6.0;
    if (hue < 0.5) return m2;
    if (hue < 2.0 / 3.0) return m1 + (m2 - m1) * (2.0 / 3.0 - hue) * 6.0;
    return m1;
}

static void hlsToRgb(double h, double l, double s, double *r, double *g, double *b) {
    if (s == 0.0) { *r = *g = *b = l; return; }
    const double m2 = (l <= 0.5) ? l * (1.0 + s) : l + s - l * s;
    const double m1 = 2.0 * l - m2;
    *r = hlsV(m1, m2, h + 1.0 / 3.0);
    *g = hlsV(m1, m2, h);
    *b = hlsV(m1, m2, h - 1.0 / 3.0);
}

static RGB mapRgb(int r, int g, int b, const QJsonObject &theme, double neutralBoost = 0.30,
                  bool keepWhite = true) {
    HLS hls = rgbToHls(r / 255.0, g / 255.0, b / 255.0);
    if (hls.l <= 0.02 || (keepWhite && hls.l >= 0.985 && hls.s < 0.05))
        return {r, g, b};
    const double hue = theme.value("icon_hue").toDouble(145.0) / 360.0;
    double s2, l2;
    if (hls.s < 0.06) {
        s2 = 0.06 + neutralBoost * hls.l * (1.0 - 0.35 * hls.l);
        l2 = hls.l;
    } else {
        s2 = std::max(0.42, std::min(0.96, hls.s * 1.08));
        l2 = hls.l;
    }
    double nr, ng, nb;
    hlsToRgb(hue, l2, s2, &nr, &ng, &nb);
    return {pyRound(nr * 255.0), pyRound(ng * 255.0), pyRound(nb * 255.0)};
}

static QString recolorSvg(const QString &text, const QJsonObject &theme) {
    const QString folder = strOf(theme, "folder_color", "#1f7a4d");
    QRegularExpression re("#[0-9a-fA-F]{6}\\b");
    return regexReplaceAll(text, re, [&](const QRegularExpressionMatch &m) {
        const QString hx = m.captured(0).toLower();
        if (hx == "#87b158" || hx == "#6bab44" || hx == "#5294e2" ||
            hx == "#3d7dbf" || hx == "#4a86cc")
            return folder;
        const RGB c = hexToRgb(hx);
        const RGB n = mapRgb(c.r, c.g, c.b, theme, 0.30, true);
        return rgbToHex(n.r, n.g, n.b);
    });
}

static QString recolorCss(const QString &text0, const QJsonObject &theme) {
    QRegularExpression hexRe("#[0-9a-fA-F]{6}\\b");
    QString text = regexReplaceAll(text0, hexRe, [&](const QRegularExpressionMatch &m) {
        const RGB c = hexToRgb(m.captured(0));
        const RGB n = mapRgb(c.r, c.g, c.b, theme, 0.34, true);
        return rgbToHex(n.r, n.g, n.b);
    });
    QRegularExpression rgbaRe("rgba\\(\\s*(\\d+)\\s*,\\s*(\\d+)\\s*,\\s*(\\d+)\\s*,\\s*([^)]*)\\)");
    return regexReplaceAll(text, rgbaRe, [&](const QRegularExpressionMatch &m) {
        const RGB n = mapRgb(m.captured(1).toInt(), m.captured(2).toInt(), m.captured(3).toInt(),
                             theme, 0.34, true);
        return QString("rgba(%1, %2, %3, %4)").arg(n.r).arg(n.g).arg(n.b).arg(m.captured(4).trimmed());
    });
}

static RGB accentRgb(int r, int g, int b, const QJsonObject &theme) {
    HLS hls = rgbToHls(r / 255.0, g / 255.0, b / 255.0);
    const QString accent = objOf(theme, "colors").value("accent").toString();
    const RGB ac = hexToRgb(accent);
    HLS ahls = rgbToHls(ac.r / 255.0, ac.g / 255.0, ac.b / 255.0);
    const double nl = std::max(0.0, std::min(1.0, hls.l + (ahls.l - 0.576)));
    const double ns = std::max(0.35, std::min(1.0, hls.s * 1.15 + 0.05));
    double nr, ng, nb;
    hlsToRgb(ahls.h, nl, ns, &nr, &ng, &nb);
    return {pyRound(nr * 255.0), pyRound(ng * 255.0), pyRound(nb * 255.0)};
}

static RGB mapPngPx(int r, int g, int b, const QJsonObject &theme) {
    HLS hls = rgbToHls(r / 255.0, g / 255.0, b / 255.0);
    const double deg = hls.h * 360.0;
    if (deg >= 172.0 && deg <= 268.0 && hls.s >= 0.12 && hls.l > 0.04 && hls.l < 0.97)
        return accentRgb(r, g, b, theme);
    if (hls.s < 0.12 && hls.l > 0.02 && hls.l < 0.985)
        return mapRgb(r, g, b, theme, 0.34, true);
    return {r, g, b};
}

static quint32 crc32Bytes(const QByteArray &data) {
    static quint32 table[256];
    static bool ready = false;
    if (!ready) {
        for (quint32 i = 0; i < 256; ++i) {
            quint32 c = i;
            for (int k = 0; k < 8; ++k)
                c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[i] = c;
        }
        ready = true;
    }
    quint32 crc = 0xffffffffu;
    for (int i = 0; i < data.size(); ++i)
        crc = table[(crc ^ (quint8)data.at(i)) & 0xff] ^ (crc >> 8);
    return crc ^ 0xffffffffu;
}

static quint32 be32(const QByteArray &b, int off) {
    if (off + 4 > b.size()) return 0;
    return ((quint32)(quint8)b.at(off) << 24) | ((quint32)(quint8)b.at(off + 1) << 16) |
           ((quint32)(quint8)b.at(off + 2) << 8) | (quint32)(quint8)b.at(off + 3);
}

static void putBe32(QByteArray &b, quint32 v) {
    b.append((char)((v >> 24) & 0xff));
    b.append((char)((v >> 16) & 0xff));
    b.append((char)((v >> 8) & 0xff));
    b.append((char)(v & 0xff));
}

static QByteArray pngChunk(const QByteArray &tag, const QByteArray &data) {
    QByteArray out;
    putBe32(out, (quint32)data.size());
    out += tag;
    out += data;
    putBe32(out, crc32Bytes(tag + data));
    return out;
}

static QByteArray recolorPng(const QByteArray &data, const QJsonObject &theme) {
    static const QByteArray sig("\x89PNG\r\n\x1a\n", 8);
    if (!data.startsWith(sig)) return data;
    int pos = 8;
    QByteArray idat;
    quint32 w = 0, h = 0;
    int bd = -1, ct = -1, inter = -1;
    bool haveIhdr = false;
    while (pos + 8 <= data.size()) {
        const quint32 ln = be32(data, pos);
        const QByteArray typ = data.mid(pos + 4, 4);
        const QByteArray body = data.mid(pos + 8, (int)ln);
        pos += 12 + (int)ln;
        if (typ == "IHDR" && body.size() >= 13) {
            w = be32(body, 0);
            h = be32(body, 4);
            bd = (quint8)body.at(8);
            ct = (quint8)body.at(9);
            inter = (quint8)body.at(12);
            haveIhdr = true;
        } else if (typ == "IDAT") {
            idat += body;
        } else if (typ == "IEND") {
            break;
        }
    }
    if (!haveIhdr || bd != 8 || inter != 0 || (ct != 2 && ct != 6) || w == 0 || h == 0)
        return data;
    const int bpp = (ct == 2) ? 3 : 4;
    const qint64 stride64 = (qint64)w * bpp;
    if (stride64 <= 0 || stride64 > 100000000) return data;
    const int stride = (int)stride64;
    const qint64 expected = (qint64)h * (stride + 1);
    if (expected <= 0 || expected > 400000000) return data;
    QByteArray zpre;
    putBe32(zpre, (quint32)expected);
    zpre += idat;
    QByteArray raw = qUncompress(zpre);
    if (raw.size() < expected) return data;
    QByteArray prev(stride, '\0');
    QByteArray rows;
    rows.reserve((int)expected);
    int i = 0;
    for (quint32 y = 0; y < h; ++y) {
        if (i >= raw.size()) return data;
        const int ft = (quint8)raw.at(i++);
        QByteArray line = raw.mid(i, stride);
        i += stride;
        if (line.size() < stride) return data;
        if (ft == 1) {
            for (int x = bpp; x < stride; ++x)
                line[x] = (char)(((quint8)line.at(x) + (quint8)line.at(x - bpp)) & 255);
        } else if (ft == 2) {
            for (int x = 0; x < stride; ++x)
                line[x] = (char)(((quint8)line.at(x) + (quint8)prev.at(x)) & 255);
        } else if (ft == 3) {
            for (int x = 0; x < stride; ++x) {
                const int a = (x >= bpp) ? (quint8)line.at(x - bpp) : 0;
                line[x] = (char)(((quint8)line.at(x) + ((a + (quint8)prev.at(x)) >> 1)) & 255);
            }
        } else if (ft == 4) {
            for (int x = 0; x < stride; ++x) {
                const int a = (x >= bpp) ? (quint8)line.at(x - bpp) : 0;
                const int b = (quint8)prev.at(x);
                const int c = (x >= bpp) ? (quint8)prev.at(x - bpp) : 0;
                const int p = a + b - c;
                const int pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
                const int pr = (pa <= pb && pa <= pc) ? a : ((pb <= pc) ? b : c);
                line[x] = (char)(((quint8)line.at(x) + pr) & 255);
            }
        }
        QByteArray out(stride, '\0');
        QHash<quint32, quint32> cache;
        for (int x = 0; x < stride; x += bpp) {
            const int r = (quint8)line.at(x), g = (quint8)line.at(x + 1), b = (quint8)line.at(x + 2);
            const quint32 key = ((quint32)r << 16) | ((quint32)g << 8) | (quint32)b;
            quint32 got;
            auto it = cache.find(key);
            if (it == cache.end()) {
                const RGB n = mapPngPx(r, g, b, theme);
                got = ((quint32)qBound(0, n.r, 255) << 16) |
                      ((quint32)qBound(0, n.g, 255) << 8) | (quint32)qBound(0, n.b, 255);
                cache.insert(key, got);
            } else {
                got = it.value();
            }
            out[x] = (char)((got >> 16) & 255);
            out[x + 1] = (char)((got >> 8) & 255);
            out[x + 2] = (char)(got & 255);
            if (bpp == 4) out[x + 3] = line.at(x + 3);
        }
        rows.append('\0');
        rows += out;
        prev = line;
    }
    QByteArray comp = qCompress(rows, 9);
    if (comp.size() > 4) comp = comp.mid(4);
    QByteArray ihdr;
    putBe32(ihdr, w);
    putBe32(ihdr, h);
    ihdr.append((char)8);
    ihdr.append((char)(bpp == 4 ? 6 : 2));
    ihdr.append((char)0);
    ihdr.append((char)0);
    ihdr.append((char)0);
    QByteArray out = sig;
    out += pngChunk("IHDR", ihdr);
    out += pngChunk("IDAT", comp);
    out += pngChunk("IEND", QByteArray());
    return out;
}

static QString recolorWithMap(const QString &text, const QJsonObject &mapping) {
    if (mapping.isEmpty()) return text;
    QStringList keys;
    QHash<QString, QString> low;
    for (auto it = mapping.constBegin(); it != mapping.constEnd(); ++it) {
        keys.append(QRegularExpression::escape(it.key()));
        low.insert(it.key().toLower(), it.value().toString());
    }
    QRegularExpression re(keys.join('|'), QRegularExpression::CaseInsensitiveOption);
    return regexReplaceAll(text, re, [&](const QRegularExpressionMatch &m) {
        const QString k = m.captured(0).toLower();
        return low.value(k, m.captured(0));
    });
}

// ---------------------------------------------------------------------------
// Generated text files
// ---------------------------------------------------------------------------
static QString gtkCss(const QJsonObject &theme) {
    const QJsonObject sc = objOf(theme, "gtk_scheme");
    const QString fg = strOf(sc, "fg_color");
    const QString bg = strOf(sc, "bg_color");
    const QString base = strOf(sc, "base_color");
    const QString accent = strOf(sc, "accent");
    const QString accentText = strOf(sc, "accent_text");
    const QString selBg = strOf(sc, "selected_bg_color");
    const QString selFg = strOf(sc, "selected_fg_color");
    const QString tipBg = strOf(sc, "tooltip_bg_color");
    const QString tipFg = strOf(sc, "tooltip_fg_color");
    const QString link = strOf(sc, "link_color");
    QString body;
    body += "@define-color theme_fg_color " + fg + ";\n";
    body += "@define-color theme_text_color " + fg + ";\n";
    body += "@define-color theme_bg_color " + bg + ";\n";
    body += "@define-color theme_base_color " + base + ";\n";
    body += "@define-color theme_selected_bg_color " + selBg + ";\n";
    body += "@define-color theme_selected_fg_color " + selFg + ";\n";
    body += "@define-color theme_hovering_selected_bg_color " + accent + ";\n";
    body += "@define-color theme_view_active_decoration_color " + accent + ";\n";
    body += "@define-color theme_view_hover_decoration_color " + accent + ";\n";
    body += "@define-color theme_tooltip_bg_color " + tipBg + ";\n";
    body += "@define-color theme_tooltip_fg_color " + tipFg + ";\n";
    body += "@define-color accent_color " + accent + ";\n";
    body += "@define-color accent_bg_color " + accent + ";\n";
    body += "@define-color accent_fg_color " + accentText + ";\n";
    body += "@define-color link_color " + link + ";\n";
    body += "selection, *:selected, treeview.view:selected, iconview:selected {\n";
    body += "    background-color: " + selBg + ";\n";
    body += "    color: " + selFg + ";\n";
    body += "}\n";
    body += "link, *:link { color: " + link + "; }\n";
    body += "entry:focus, spinbutton:focus, combobox:focus { border-color: " + accent + "; }\n";
    body += "button:checked, button:checked:hover, switch:checked, check:checked, radio:checked {\n";
    body += "    background-color: " + accent + ";\n";
    body += "    color: " + accentText + ";\n";
    body += "}\n";
    body += "progressbar progress, levelbar block.filled { background-color: " + accent + "; }\n";
    return "/* sabyOS " + strOf(theme, "name") +
           ": GTK accent colors (generated by sabyos-theme). */\n" + body;
}

static const char *kSplashQml =
"/*\n"
" * sabyOS 1.6.0 boot splash - @@NAME@@ theme (generated by sabyos-theme).\n"
" */\n"
"import QtQuick 2.15\n"
"import QtQuick.Window 2.2\n"
"\n"
"Rectangle {\n"
"    id: root\n"
"    color: \"@@BG@@\"\n"
"    property int stage\n"
"\n"
"    Rectangle {\n"
"        anchors.fill: parent\n"
"        gradient: Gradient {\n"
"            GradientStop { position: 0.0; color: \"@@GRAD_TOP@@\" }\n"
"            GradientStop { position: 0.55; color: \"@@GRAD_MID@@\" }\n"
"            GradientStop { position: 1.0; color: \"@@GRAD_BOTTOM@@\" }\n"
"        }\n"
"    }\n"
"\n"
"    // Theme glow\n"
"    Rectangle {\n"
"        width: parent.width * 0.62\n"
"        height: width\n"
"        radius: width / 2\n"
"        x: parent.width * 0.36\n"
"        y: parent.height * 0.10\n"
"        color: \"@@GLOW@@\"\n"
"        opacity: 0.35\n"
"    }\n"
"\n"
"    Item {\n"
"        id: content\n"
"        anchors.fill: parent\n"
"        opacity: 0\n"
"\n"
"        Image {\n"
"            id: logo\n"
"            width: Math.min(parent.width, parent.height) * 0.20\n"
"            height: width\n"
"            anchors.horizontalCenter: parent.horizontalCenter\n"
"            anchors.verticalCenter: parent.verticalCenter\n"
"            anchors.verticalCenterOffset: -30\n"
"            source: \"file://@@LOGO@@\"\n"
"            sourceSize.width: width\n"
"            sourceSize.height: height\n"
"            smooth: true\n"
"        }\n"
"\n"
"        Text {\n"
"            anchors.top: logo.bottom\n"
"            anchors.topMargin: 26\n"
"            anchors.horizontalCenter: parent.horizontalCenter\n"
"            text: \"sabyOS\"\n"
"            color: \"@@TITLE@@\"\n"
"            font.family: \"Ubuntu\"\n"
"            font.pixelSize: Math.max(30, Math.round(root.height * 0.042))\n"
"            font.weight: Font.Bold\n"
"            font.letterSpacing: 2\n"
"        }\n"
"\n"
"        Text {\n"
"            anchors.top: logo.bottom\n"
"            anchors.topMargin: 86\n"
"            anchors.horizontalCenter: parent.horizontalCenter\n"
"            text: \"@@TAGLINE@@\"\n"
"            color: \"@@TAGLINE_COLOR@@\"\n"
"            font.family: \"Ubuntu\"\n"
"            font.pixelSize: Math.max(11, Math.round(root.height * 0.013))\n"
"            font.letterSpacing: 3\n"
"        }\n"
"\n"
"        Item {\n"
"            id: busyIndicator\n"
"            width: 28\n"
"            height: 28\n"
"            anchors.horizontalCenter: parent.horizontalCenter\n"
"            anchors.bottom: parent.bottom\n"
"            anchors.bottomMargin: Math.round(root.height * 0.16)\n"
"\n"
"            Rectangle {\n"
"                width: 8\n"
"                height: 8\n"
"                radius: 0\n"
"                color: \"@@DOT@@\"\n"
"                x: 10\n"
"                y: 0\n"
"                transform: Rotation {\n"
"                    origin.x: 4\n"
"                    origin.y: 14\n"
"                    angle: timer.angle\n"
"                }\n"
"            }\n"
"            Timer {\n"
"                id: timer\n"
"                interval: 16\n"
"                repeat: true\n"
"                running: true\n"
"                property real angle: 0\n"
"                onTriggered: angle = (angle + 8) % 360\n"
"            }\n"
"        }\n"
"    }\n"
"\n"
"    Text {\n"
"        anchors.horizontalCenter: parent.horizontalCenter\n"
"        anchors.bottom: parent.bottom\n"
"        anchors.bottomMargin: 26\n"
"        text: \"@@FOOTER@@\"\n"
"        color: \"@@FOOTER_COLOR@@\"\n"
"        font.family: \"Ubuntu\"\n"
"        font.pixelSize: 12\n"
"        font.letterSpacing: 1\n"
"    }\n"
"\n"
"    OpacityAnimator {\n"
"        id: introAnimation\n"
"        running: false\n"
"        target: content\n"
"        from: 0\n"
"        to: 1\n"
"        duration: 700\n"
"        easing.type: Easing.InOutQuad\n"
"    }\n"
"\n"
"    onStageChanged: {\n"
"        if (stage == 2) {\n"
"            introAnimation.running = true\n"
"        }\n"
"    }\n"
"\n"
"    Component.onCompleted: introAnimation.running = true\n"
"}\n";

static QString splashQml(const QJsonObject &theme) {
    const QJsonObject sp = objOf(theme, "splash");
    const QString footer = strOf(theme, "footer");
    QString edition;
    if (footer.contains(QChar(0x00b7))) {
        edition = footer.split(QChar(0x00b7)).last().trimmed();
    } else {
        edition = strOf(theme, "name") + " Edition";
    }
    QList<QPair<QString, QString>> values = {
        {"NAME", strOf(theme, "name")},
        {"BG", strOf(sp, "bg")},
        {"GRAD_TOP", strOf(sp, "grad_top")},
        {"GRAD_MID", strOf(sp, "grad_mid")},
        {"GRAD_BOTTOM", strOf(sp, "grad_bottom")},
        {"GLOW", strOf(sp, "glow")},
        {"LOGO", strOf(sp, "logo")},
        {"TITLE", strOf(sp, "title")},
        {"TAGLINE", strOf(theme, "tagline")},
        {"TAGLINE_COLOR", strOf(sp, "tagline")},
        {"DOT", strOf(sp, "dot")},
        {"FOOTER_COLOR", strOf(sp, "footer")},
        {"FOOTER", "Built on Debian 12  " + QString(QChar(0x00b7)) + "  " + edition}
    };
    QString out = QString::fromUtf8(kSplashQml);
    for (const auto &kv : values) out.replace("@@" + kv.first + "@@", kv.second);
    return out;
}

static QString shadeHex(const QString &hx, double factor) {
    const RGB c = hexToRgb(hx);
    return rgbToHex((int)(c.r * factor), (int)(c.g * factor), (int)(c.b * factor));
}

static QString rgbaText(const QString &hx, double alpha) {
    const RGB c = hexToRgb(hx);
    return QString::asprintf("rgba(%d, %d, %d, %.2f)", c.r, c.g, c.b, alpha);
}

static QString welcomeCss(const QJsonObject &theme) {
    const QJsonObject c = objOf(theme, "colors");
    const QString accent = strOf(c, "accent");
    QStringList lines = {
        ":root {",
        "  --text: " + strOf(c, "text") + ";",
        "  --text-bright: " + strOf(c, "text_bright") + ";",
        "  --text-sub: " + strOf(c, "text_sub") + ";",
        "  --text-muted: " + strOf(c, "text_muted") + ";",
        "  --accent: " + accent + ";",
        "  --accent-hover: " + strOf(c, "accent_hover") + ";",
        "  --accent-soft: " + strOf(c, "good") + ";",
        "  --card-bg: " + rgbaText(strOf(c, "bg_card"), 0.90) + ";",
        "  --card-border: " + strOf(c, "border_soft") + ";",
        "  --tile-bg: " + strOf(c, "bg_field") + ";",
        "  --tile-border: " + strOf(c, "border") + ";",
        "  --tile-hover-bg: " + strOf(c, "bg_card_hover") + ";",
        "  --tips-bg: " + strOf(c, "bg") + ";",
        "  --mark-bg: " + strOf(c, "bg_field") + ";",
        "  --glow1: " + rgbaText(accent, 0.32) + ";",
        "  --glow2: " + rgbaText(strOf(c, "bg_header2"), 0.42) + ";",
        "  --bg1: " + shadeHex(strOf(c, "bg"), 0.62) + ";",
        "  --bg2: " + shadeHex(strOf(c, "bg"), 0.45) + ";",
        "  --bg3: " + shadeHex(strOf(c, "bg"), 0.30) + ";",
        "}"
    };
    return "/* sabyOS " + strOf(theme, "name") +
           ": Welcome page colors (generated by sabyos-theme). */\n" +
           lines.join('\n') + "\n";
}

static QString gtkSchemeLine(const QJsonObject &theme) {
    const QJsonObject sc = objOf(theme, "gtk_scheme");
    const QStringList order = {"bg_color", "fg_color", "base_color", "text_color",
                               "selected_bg_color", "selected_fg_color",
                               "tooltip_bg_color", "tooltip_fg_color"};
    QStringList parts;
    for (const QString &k : order) parts.append(k + ":" + strOf(sc, k));
    return parts.join("\\n");
}

// ---------------------------------------------------------------------------
// Per-user config
// ---------------------------------------------------------------------------
static QString applyAppletsrc(const QString &text0, const QJsonObject &theme) {
    const QString wall = "file://" + strOf(theme, "wallpaper_plasma");
    QString text = text0;
    QRegularExpression oldRe("^\\[Containments\\]\\[\\d+\\]\\[Wallpaper\\]\\[org\\.sabyos\\.dexpink\\]\\[General\\]\\n(?:[^\\[\\n][^\\n]*\\n)*\\n?",
                             QRegularExpression::MultilineOption);
    text.replace(oldRe, "");
    QRegularExpression plugRe("^wallpaperplugin=.*$", QRegularExpression::MultilineOption);
    text.replace(plugRe, "wallpaperplugin=org.kde.image");
    QList<IniBlock> blocks = parseIni(text);
    for (IniBlock &b : blocks) {
        if (!b.hasHeader || !b.header.endsWith("][Wallpaper][org.kde.image][General")) continue;
        QStringList lines;
        for (const QString &line : b.lines)
            if (!line.trimmed().startsWith("PreviewImage=")) lines.append(line);
        bool foundImage = false, foundFill = false;
        for (int i = 0; i < lines.size(); ++i) {
            if (lines.at(i).startsWith("Image=")) { lines[i] = "Image=" + wall; foundImage = true; }
            else if (lines.at(i).startsWith("FillMode=")) { lines[i] = "FillMode=2"; foundFill = true; }
        }
        if (!foundImage) lines.insert(0, "Image=" + wall);
        if (!foundFill) lines.insert(1, "FillMode=2");
        b.lines = lines;
    }
    text = dumpIni(blocks);
    QRegularExpression imgRe("^Image=file:///usr/share/(?:wallpapers|backgrounds)/(?:sabyOS|DexPink|sabyos|dex-pink)/.*$",
                             QRegularExpression::MultilineOption);
    text.replace(imgRe, "Image=" + wall);
    return text;
}

static void syncSkelFiles(const QString &home, int uid = -1, int gid = -1) {
    const QString skel = rootPath("etc/skel");
    if (!isDir(skel)) return;
    const QString realHome = QFileInfo(home).canonicalFilePath();
    const QString realSkel = QFileInfo(skel).canonicalFilePath();
    if (!realHome.isEmpty() && realHome == realSkel) return;
    std::function<void(const QString &, const QString &)> walk = [&](const QString &srcBase, const QString &dstBase) {
        if (!isDir(dstBase)) {
            if (!QDir().mkpath(dstBase)) return;
            if (uid >= 0) ::chown(QFile::encodeName(dstBase).constData(), (uid_t)uid, (gid_t)gid);
        }
        QStringList names = listNames(srcBase);
        // Symlinks first (Python copies symlink dirs before recursing).
        for (const QString &name : names) {
            const QString src = srcBase + "/" + name;
            if (!isSymlink(src)) continue;
            const QString dst = dstBase + "/" + name;
            if (lexists(dst)) continue;
            char buf[4096];
            ssize_t n = ::readlink(QFile::encodeName(src).constData(), buf, sizeof(buf) - 1);
            if (n >= 0) {
                buf[n] = 0;
                ::symlink(buf, QFile::encodeName(dst).constData());
            }
        }
        for (const QString &name : names) {
            const QString src = srcBase + "/" + name;
            if (isSymlink(src) || isDir(src)) continue;
            const QString dst = dstBase + "/" + name;
            if (lexists(dst)) continue;
            if (QFile::copy(src, dst)) {
                const uint mode = QFileInfo(src).permissions();
                ::chmod(QFile::encodeName(dst).constData(), mode ? (int)(mode & 0777) : 0644);
                QFile f(dst);
                if (f.open(QIODevice::ReadWrite)) {
                    f.setFileTime(QFileInfo(src).lastModified(), QFileDevice::FileModificationTime);
                    f.close();
                }
                if (uid >= 0) ::chown(QFile::encodeName(dst).constData(), (uid_t)uid, (gid_t)gid);
            }
        }
        for (const QString &name : names) {
            const QString src = srcBase + "/" + name;
            if (isSymlink(src) || !isDir(src)) continue;
            walk(src, dstBase + "/" + name);
        }
    };
    walk(skel, home);
}

static QString updatePcmanfm(const QString &text, const QJsonObject &theme) {
    return iniSet(text, {
        {"desktop", "wallpaper_mode", "crop"},
        {"desktop", "wallpaper", strOf(theme, "wallpaper_lxde")},
        {"desktop", "desktop_bg", strOf(theme, "desktop_bg")},
        {"desktop", "desktop_fg", strOf(theme, "desktop_fg")},
        {"desktop", "desktop_shadow", "#000000"}
    });
}

static QString updateLxpanel(const QString &text0, const QJsonObject &theme) {
    QString text = text0;
    auto replKey = [&](const QString &key, const QString &value) {
        QRegularExpression re("^(\\s*)" + QRegularExpression::escape(key) + "=.*$",
                              QRegularExpression::MultilineOption);
        text.replace(re, "\\1" + value);
    };
    QRegularExpression reTint("^(\\s*)tintcolor=.*$", QRegularExpression::MultilineOption);
    text = regexReplaceAll(text, reTint, [&](const QRegularExpressionMatch &m) {
        return m.captured(1) + "tintcolor=" + strOf(theme, "panel_bg");
    });
    QRegularExpression reFont("^(\\s*)fontcolor=.*$", QRegularExpression::MultilineOption);
    text = regexReplaceAll(text, reFont, [&](const QRegularExpressionMatch &m) {
        return m.captured(1) + "fontcolor=" + strOf(theme, "panel_fg");
    });
    QRegularExpression reTrans("^(\\s*)transparent=.*$", QRegularExpression::MultilineOption);
    text = regexReplaceAll(text, reTrans, [&](const QRegularExpressionMatch &m) {
        return m.captured(1) + "transparent=1";
    });
    QRegularExpression reAlpha("^(\\s*)alpha=.*$", QRegularExpression::MultilineOption);
    text = regexReplaceAll(text, reAlpha, [&](const QRegularExpressionMatch &m) {
        return m.captured(1) + "alpha=255";
    });
    QRegularExpression reUse("^(\\s*)usefontcolor=.*$", QRegularExpression::MultilineOption);
    text = regexReplaceAll(text, reUse, [&](const QRegularExpressionMatch &m) {
        return m.captured(1) + "usefontcolor=1";
    });
    Q_UNUSED(replKey);
    return text;
}

static QString updateLxsession(const QString &text, const QJsonObject &theme) {
    return iniSet(text, {
        {"GTK", "sNet/ThemeName", strOf(theme, "openbox_theme")},
        {"GTK", "sNet/IconThemeName", strOf(theme, "icon_theme")}
    });
}

static QString openboxClickFocusFix(const QString &text) {
    const int start = text.indexOf("<context name=\"Client\">");
    if (start < 0) return text;
    const int blockStart = start + QString("<context name=\"Client\">").size();
    const int end = text.indexOf("</context>", blockStart);
    if (end < 0) return text;
    const QString block = text.mid(blockStart, end - blockStart);
    if (block.contains("<focused>")) return text;
    const QString eol = block.contains("\r\n") ? "\r\n" : "\n";
    QStringList segments = block.split('\n');
    QStringList outSegs;
    const QStringList ifLines = {
        "<action name=\"If\">",
        "  <query>",
        "    <focused>no</focused>",
        "  </query>",
        "  <then>",
        "    <action name=\"Focus\"/>",
        "  </then>",
        "</action>"
    };
    for (const QString &seg : segments) {
        bool cr = seg.endsWith('\r');
        const QString content = cr ? seg.left(seg.size() - 1) : seg;
        auto m = QRegularExpression("^([ \\t]*)<action name=\"Focus\"/>[ \\t]*$").match(content);
        if (m.hasMatch()) {
            const QString indent = m.captured(1);
            QStringList lines;
            for (const QString &l : ifLines) lines.append(indent + l);
            outSegs.append(lines.join(eol) + (cr ? "\r" : ""));
        } else {
            outSegs.append(seg);
        }
    }
    const QString newBlock = outSegs.join('\n');
    return text.left(blockStart) + newBlock + text.mid(end);
}

static QString openboxScreenshotFix(QString text) {
    if (!text.contains("key=\"F10\"") && text.contains("<keyboard>")) {
        const QString binding =
            "  <keybind key=\"F10\">\n"
            "    <action name=\"Execute\">\n"
            "      <command>/usr/local/bin/sabyos-screenshot</command>\n"
            "    </action>\n"
            "  </keybind>\n";
        const int kb = text.indexOf("<keyboard>");
        if (kb >= 0) text.replace(kb, QString("<keyboard>").size(), "<keyboard>\n" + binding);
    }
    if (text.contains("gnome-screenshot")) {
        text.replace("<command>gnome-screenshot -i</command>",
                     "<command>/usr/local/bin/sabyos-screenshot</command>");
    }
    return text;
}

static QString openboxMagnifyFix(QString text) {
    if (!text.contains("<keyboard>")) return text;
    const QList<QPair<QString, QString>> bindings = {
        {"W-equal", "/usr/local/bin/sabyos-magnify --zoom-in"},
        {"W-minus", "/usr/local/bin/sabyos-magnify --zoom-out"},
        {"W-Escape", "/usr/local/bin/sabyos-magnify --close"},
        {"C-A-f", "/usr/local/bin/sabyos-magnify --mode full"},
        {"C-A-l", "/usr/local/bin/sabyos-magnify --mode lens"},
        {"C-A-d", "/usr/local/bin/sabyos-magnify --mode docked"},
        {"C-A-m", "/usr/local/bin/sabyos-magnify --mode"},
        {"C-A-i", "/usr/local/bin/sabyos-magnify --invert"},
        {"C-A-minus", "/usr/local/bin/sabyos-magnify --toggle-zoom"}
    };
    for (const auto &b : bindings) {
        if (text.contains("key=\"" + b.first + "\"")) continue;
        const QString block = "  <keybind key=\"" + b.first + "\">\n"
                              "    <action name=\"Execute\">\n"
                              "      <command>" + b.second + "</command>\n"
                              "    </action>\n"
                              "  </keybind>\n";
        const int pos = text.indexOf("<keyboard>");
        if (pos >= 0) text.replace(pos, QString("<keyboard>").size(), "<keyboard>\n" + block);
    }
    return text;
}

static QString updateOpenbox(const QString &content, const QJsonObject &theme) {
    QString out = content;
    QRegularExpression re("(<theme>.*?<name>)[^<]*(</name>)", QRegularExpression::DotMatchesEverythingOption);
    out = replaceFirstMatch(out, re, [&](const QRegularExpressionMatch &m) {
        return m.captured(1) + strOf(theme, "openbox_theme") + m.captured(2);
    });
    out = openboxScreenshotFix(out);
    out = openboxMagnifyFix(out);
    return openboxClickFocusFix(out);
}

static void applyUserFiles(const QString &home, const QJsonObject &theme, const QString &tid = QString(),
                           int uid = -1, int gid = -1) {
    const QString themeId = tid.isEmpty() ? strOf(theme, "id") : tid;
    const QString cfg = home + "/.config";
    syncSkelFiles(home, uid, gid);
    auto put = [&](const QString &rel, const QString &text, int mode = 0644) {
        writeText(cfg + "/" + rel, text, mode, uid, gid);
    };
    QString text;
    // KDE / Plasma
    text = readTextOr(cfg + "/kdeglobals", "");
    text = iniSet(text, {
        {"General", "ColorScheme", strOf(theme, "color_scheme")},
        {"KDE", "ColorScheme", strOf(theme, "color_scheme")},
        {"UiSettings", "ColorScheme", strOf(theme, "color_scheme")},
        {"Icons", "Theme", strOf(theme, "icon_theme")}
    });
    put("kdeglobals", text);
    text = readTextOr(cfg + "/plasmarc", "");
    put("plasmarc", iniSet(text, {{"Theme", "name", strOf(theme, "plasma_theme")}}));
    put("ksplashrc", "[KSplash]\nEngine=KSplashQML\nTheme=org.sabyos.desktop\n");
    text = readTextOr(cfg + "/kscreenlockerrc", "");
    const QString lock = "file://" + strOf(theme, "wallpaper_plasma_low");
    text = iniSet(text, {
        {"Greeter][Wallpaper][org.kde.image][General", "Image", lock},
        {"Greeter][Wallpaper][org.kde.image][General", "PreviewImage", lock}
    });
    put("kscreenlockerrc", text);
    const QString applets = cfg + "/plasma-org.kde.plasma.desktop-appletsrc";
    if (isFile(applets)) {
        const QString old = readTextOr(applets, "");
        put("plasma-org.kde.plasma.desktop-appletsrc", applyAppletsrc(old, theme));
    }
    // GTK
    for (const QString &ver : QStringList{"gtk-3.0", "gtk-4.0"}) {
        const QString path = cfg + "/" + ver + "/settings.ini";
        QString ini;
        if (!readText(path, &ini)) {
            ini = "[Settings]\ngtk-application-prefer-dark-theme=1\n"
                  "gtk-theme-name=Breeze-Dark\ngtk-icon-theme-name=Papirus-Dark\n"
                  "gtk-font-name=Ubuntu 10\n";
        }
        ini = iniSet(ini, {
            {"Settings", "gtk-theme-name", strOf(theme, "openbox_theme")},
            {"Settings", "gtk-icon-theme-name", strOf(theme, "icon_theme")}
        });
        put(ver + "/settings.ini", ini);
        if (theme.value("custom").toBool()) {
            const QString cssRel = "sabyos/theme-gtk-" + themeId + ".css";
            put(cssRel, gtkCss(theme));
            put(ver + "/gtk.css",
                "@import url(\"file:///usr/share/sabyos/gtk-sharp.css\");\n"
                "@import url(\"file://" + cfg + "/" + cssRel + "\");\n");
        } else {
            put(ver + "/gtk.css",
                "@import url(\"file:///usr/share/sabyos/gtk-sharp.css\");\n"
                "@import url(\"file:///usr/share/sabyos/theme-gtk.css\");\n");
        }
    }
    QString gtkrc;
    if (!readText(cfg + "/gtk-2.0/gtkrc", &gtkrc)) {
        gtkrc = "gtk-theme-name=\"Breeze-Dark\"\ngtk-icon-theme-name=\"Papirus-Dark\"\n"
                "gtk-font-name=\"Ubuntu 10\"\ngtk-application-prefer-dark-theme=1\n";
    }
    QRegularExpression reTheme("^gtk-theme-name=.*$", QRegularExpression::MultilineOption);
    const QString themeLine = "gtk-theme-name=\"" + strOf(theme, "openbox_theme") + "\"";
    gtkrc.replace(reTheme, QString(themeLine).replace('\\', "\\\\"));
    QRegularExpression reIcon("^gtk-icon-theme-name=.*$", QRegularExpression::MultilineOption);
    const QString iconLine = "gtk-icon-theme-name=\"" + strOf(theme, "icon_theme") + "\"";
    gtkrc.replace(reIcon, QString(iconLine).replace('\\', "\\\\"));
    const QString scheme = "gtk_color_scheme = \"" + gtkSchemeLine(theme) + "\"";
    if (QRegularExpression("^gtk_color_scheme\\s*=", QRegularExpression::MultilineOption).match(gtkrc).hasMatch()) {
        QRegularExpression reScheme("^gtk_color_scheme\\s*=.*$", QRegularExpression::MultilineOption);
        gtkrc = regexReplaceAll(gtkrc, reScheme, [&](const QRegularExpressionMatch &) { return scheme; });
    } else {
        gtkrc = rstrips(gtkrc, '\n') + "\n" + scheme + "\n";
    }
    put("gtk-2.0/gtkrc", gtkrc);
    // LXDE user configs
    QString lx;
    if (!readText(cfg + "/pcmanfm/LXDE/pcmanfm.conf", &lx))
        lx = readTextOr(rootPath("etc/xdg/pcmanfm/LXDE/pcmanfm.conf"), "");
    if (!lx.trimmed().isEmpty()) put("pcmanfm/LXDE/pcmanfm.conf", updatePcmanfm(lx, theme));
    if (!readText(cfg + "/lxpanel/LXDE/panels/panel", &lx))
        lx = readTextOr(rootPath("etc/xdg/lxpanel/LXDE/panels/panel"), "");
    if (!lx.trimmed().isEmpty()) put("lxpanel/LXDE/panels/panel", updateLxpanel(lx, theme));
    if (!readText(cfg + "/lxsession/LXDE/desktop.conf", &lx))
        lx = readTextOr(rootPath("etc/xdg/lxsession/LXDE/desktop.conf"), "");
    if (!lx.trimmed().isEmpty()) put("lxsession/LXDE/desktop.conf", updateLxsession(lx, theme));
    if (!readText(cfg + "/openbox/lxde-rc.xml", &lx))
        lx = readTextOr(rootPath("etc/xdg/openbox/LXDE/rc.xml"), "");
    if (!lx.trimmed().isEmpty()) put("openbox/lxde-rc.xml", updateOpenbox(lx, theme));
    put("sabyos/theme", themeId + "\n");
    QFile::remove(home + "/.cache/icon-cache.kcache");
}

// ---------------------------------------------------------------------------
// Generators
// ---------------------------------------------------------------------------
static bool stampMatches(const QString &dir, const QString &name, const QString &stamp) {
    QString text;
    return readText(dir + "/" + name, &text) && text.trimmed() == stamp;
}

static QStringList cmdOutput(const QString &program, const QStringList &args) {
    QProcess p;
    p.start(program, args);
    if (!p.waitForFinished(30000)) { p.kill(); p.waitForFinished(1000); return {}; }
    return QString::fromUtf8(p.readAllStandardOutput()).split('\n', Qt::SkipEmptyParts);
}

static QByteArray cmdFilter(const QString &program, const QStringList &args, const QByteArray &input) {
    QProcess p;
    p.start(program, args);
    if (!p.waitForStarted()) return QByteArray();
    p.write(input);
    p.closeWriteChannel();
    if (!p.waitForFinished(30000)) { p.kill(); p.waitForFinished(1000); return QByteArray(); }
    return p.readAllStandardOutput();
}

static QStringList sortedEntries(const QString &dir, bool dirsOnly = false) {
    QDir d(dir);
    if (dirsOnly) return d.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    return d.entryList(QDir::AllEntries | QDir::NoDotAndDotDot, QDir::Name);
}

static bool generateIconTheme(const QString &tid, bool force = false) {
    const QJsonObject theme = themeInfo(tid);
    const QString name = strOf(theme, "icon_theme");
    const QString src = rootPath("usr/share/icons/Papirus-Dark");
    const QString dst = rootPath("usr/share/icons/" + name);
    const QString stamp = ICON_STAMP + ":" + tid;
    if (!force && stampMatches(dst, ".sabyos-stamp", stamp)) return false;
    if (!isDir(src)) {
        logMsg("  skip icon theme " + name + ": " + src + " is missing");
        return false;
    }
    const QString tmp = dst + ".sabyos-tmp";
    removeTree(tmp);
    copyTree(src, tmp);
    std::function<void(const QString &)> walk = [&](const QString &dirpath) {
        const bool places = QFileInfo(dirpath).fileName() == "places";
        for (const QString &fn : listFilesSorted(dirpath)) {
            if (!fn.endsWith(".svg")) continue;
            const QString p = dirpath + "/" + fn;
            if (isSymlink(p)) continue;
            QString txt;
            if (!readText(p, &txt)) continue;
            const QString nw = recolorSvg(txt, theme);
            if (nw != txt) writeText(p, nw);
        }
        if (places) {
            const QString tpl = dirpath + "/folder-green.svg";
            const QString folder = dirpath + "/folder.svg";
            if (isFile(tpl) && isFile(folder)) {
                QString txt = readTextOr(tpl, "");
                QRegularExpression re("#[0-9a-fA-F]{6}\\b");
                txt = regexReplaceAll(txt, re, [&](const QRegularExpressionMatch &) {
                    return strOf(theme, "folder_color");
                });
                writeText(folder, txt);
            }
        }
        for (const QString &sub : sortedEntries(dirpath, true)) walk(dirpath + "/" + sub);
    };
    walk(tmp);
    // Fallback icons for LXDE panel/menu entries.
    const QString nuove = rootPath("usr/share/icons/nuoveXT2");
    const QList<QPair<QString, QString>> fallbacks = {
        {"applications-accessories", "categories"}, {"applications-development", "categories"},
        {"applications-graphics", "categories"}, {"applications-internet", "categories"},
        {"applications-multimedia", "categories"}, {"applications-office", "categories"},
        {"applications-system", "categories"}, {"applications-utilities", "categories"},
        {"preferences-desktop", "categories"}, {"system-file-manager", "apps"},
        {"system-software-update", "apps"}, {"gnome-logout", "apps"}
    };
    for (const QString &size : QStringList{"16x16", "22x22", "24x24", "32x32", "48x48", "128x128"}) {
        for (const auto &fb : fallbacks) {
            const QString sp = nuove + "/" + size + "/" + fb.second + "/" + fb.first + ".png";
            const QString dp = tmp + "/" + size + "/" + fb.second + "/" + fb.first + ".png";
            if (isFile(sp) && !lexists(dp)) {
                QByteArray raw;
                if (readBytes(sp, &raw)) writeBytes(dp, recolorPng(raw, theme));
            }
        }
    }
    const QString breeze = rootPath("usr/share/icons/breeze");
    {
        const QString sp = breeze + "/categories/32/applications-games.svg";
        const QString dp = tmp + "/32x32/categories/applications-games.svg";
        if (isFile(sp) && !lexists(dp)) writeText(dp, recolorSvg(readTextOr(sp, ""), theme));
    }
    // tinted app icons + extra index.theme directories
    const QString appsSrc = themeAsset(tid, "app-icons");
    QStringList added;
    if (isDir(appsSrc)) {
        for (const QString &size : sortedEntries(appsSrc)) {
            const QString sdir = appsSrc + "/" + size + "/apps";
            if (!isDir(sdir)) continue;
            const QString ddir = tmp + "/" + size + "/apps";
            QDir().mkpath(ddir);
            for (const QString &fn : sortedEntries(sdir)) {
                if (!fn.endsWith(".png")) continue;
                copyFile(sdir + "/" + fn, ddir + "/" + fn);
                ::chmod(QFile::encodeName(ddir + "/" + fn).constData(), 0644);
            }
            added.append(size + "/apps");
        }
    }
    const QString idxPath = tmp + "/index.theme";
    QString idx = readTextOr(idxPath, "");
    QRegularExpression reName("^Name=.*$", QRegularExpression::MultilineOption);
    idx = replaceFirstMatch(idx, reName, [&](const QRegularExpressionMatch &) { return "Name=" + name; });
    QRegularExpression reComment("^Comment=.*$", QRegularExpression::MultilineOption);
    idx = replaceFirstMatch(idx, reComment, [&](const QRegularExpressionMatch &) {
        return "Comment=sabyOS " + strOf(theme, "name") + " icon theme";
    });
    QRegularExpression reInherits("^Inherits=.*$", QRegularExpression::MultilineOption);
    idx = replaceFirstMatch(idx, reInherits, [&](const QRegularExpressionMatch &) {
        return QStringLiteral("Inherits=nuoveXT2,hicolor");
    });
    QRegularExpression reFollows("^FollowsColorScheme=.*$", QRegularExpression::MultilineOption);
    idx = replaceFirstMatch(idx, reFollows, [&](const QRegularExpressionMatch &) {
        return QStringLiteral("FollowsColorScheme=false");
    });
    const QString hicolorIdx = readTextOr(rootPath("usr/share/icons/hicolor/index.theme"), "");
    QMap<QString, QStringList> hblocks;
    for (const IniBlock &b : parseIni(hicolorIdx))
        if (b.hasHeader) hblocks.insert(b.header, b.lines);
    QRegularExpression reDirs("^Directories=(.*)$", QRegularExpression::MultilineOption);
    auto dm = reDirs.match(idx);
    QStringList dirs;
    if (dm.hasMatch()) dirs = dm.captured(1).split(',');
    QStringList extraSections;
    for (const QString &d : added) {
        if (!dirs.contains(d)) dirs.append(d);
        const int size = d.split('x').first().toInt();
        if (!idx.contains("[" + d + "]")) {
            QStringList lines = hblocks.contains(d)
                ? hblocks.value(d)
                : QStringList{QString("Size=%1").arg(size), "Context=Applications", "Type=Fixed"};
            extraSections.append("[" + d + "]\n" + lines.join('\n') + "\n");
        }
    }
    if (dm.hasMatch()) {
        idx = idx.left(dm.capturedStart()) + "Directories=" + dirs.join(',') + idx.mid(dm.capturedEnd());
    }
    if (!extraSections.isEmpty()) idx = rstrips(idx, '\n') + "\n\n" + extraSections.join('\n');
    writeText(idxPath, idx);
    QFile::remove(tmp + "/icon-theme.cache");
    writeText(tmp + "/.sabyos-stamp", stamp + "\n");
    moveReplace(tmp, dst);
    const QString gtkCache = whichExe("gtk-update-icon-cache");
    if (!gtkCache.isEmpty()) {
        QProcess::execute(gtkCache, {"-q", "-f", "-t", dst});
    }
    logMsg("  icon theme " + name + " ready");
    return true;
}

static bool generateGtkTheme(const QString &tid, bool force = false) {
    const QJsonObject theme = themeInfo(tid);
    const QString name = strOf(theme, "openbox_theme");
    const QString src = rootPath("usr/share/themes/Breeze-Dark");
    const QString dst = rootPath("usr/share/themes/" + name);
    const QString stamp = GTK_STAMP + ":" + tid;
    if (!force && stampMatches(dst, ".sabyos-gtk-stamp", stamp)) return false;
    if (!isDir(src)) return false;
    const QString tmp = dst + ".sabyos-gtk-tmp";
    removeTree(tmp);
    if (!QDir().mkpath(tmp)) return false;
    const QString ob = dst + "/openbox-3";
    if (isDir(ob)) copyTree(ob, tmp + "/openbox-3");
    const QString srcAbs = QDir(src).absolutePath();
    std::function<void(const QString &)> walk = [&](const QString &dirpath) {
        const QString rel = QDir(srcAbs).relativeFilePath(dirpath);
        const QString outdir = (rel == ".") ? tmp : tmp + "/" + rel;
        QDir().mkpath(outdir);
        for (const QString &fn : listFilesSorted(dirpath)) {
            const QString sp = dirpath + "/" + fn;
            const QString dp = outdir + "/" + fn;
            if (fn.endsWith(".css") || fn.endsWith(".ini") || fn.endsWith(".rc") ||
                fn.endsWith(".txt") || fn.endsWith(".theme") ||
                rel == "gtk-2.0" || rel.startsWith("gtk-2.0/")) {
                writeText(dp, recolorCss(readTextOr(sp, ""), theme));
            } else if (fn.endsWith(".svg")) {
                writeText(dp, recolorSvg(readTextOr(sp, ""), theme));
            } else if (fn.endsWith(".png")) {
                QByteArray raw;
                if (readBytes(sp, &raw)) writeBytes(dp, recolorPng(raw, theme));
                else copyFile(sp, dp);
            } else {
                copyFile(sp, dp);
            }
            ::chmod(QFile::encodeName(dp).constData(), 0644);
        }
        for (const QString &sub : sortedEntries(dirpath, true)) {
            const QString subRel = QDir(srcAbs).relativeFilePath(dirpath + "/" + sub);
            if (subRel == "gtk-2.0" || subRel.startsWith("gtk-2.0/"))
                walk(dirpath + "/" + sub);
            else
                walk(dirpath + "/" + sub);
        }
    };
    walk(srcAbs);
    writeText(tmp + "/index.theme",
              "[Desktop Entry]\nType=X-GNOME-Metatheme\nName=" + strOf(theme, "name") +
              "\nComment=sabyOS " + strOf(theme, "name") + " GTK theme\n"
              "Encoding=UTF-8\n\n[X-GNOME-Metatheme]\nGtkTheme=" + name +
              "\nIconTheme=" + strOf(theme, "icon_theme") + "\nCursorTheme=breeze_cursors\n");
    writeText(tmp + "/.sabyos-gtk-stamp", stamp + "\n");
    moveReplace(tmp, dst);
    logMsg("  GTK theme " + name + " ready");
    return true;
}

static bool generatePlasmaTheme(const QString &tid, bool force = false) {
    const QJsonObject theme = themeInfo(tid);
    const QString name = strOf(theme, "plasma_theme");
    const QString dst = rootPath("usr/share/plasma/desktoptheme/" + name);
    const QString stamp = PLASMA_STAMP + ":" + tid;
    if (!force && stampMatches(dst, ".sabyos-stamp", stamp)) return false;
    if (!force && isDir(dst) && !isFile(dst + "/.sabyos-stamp")) {
        writeText(dst + "/.sabyos-stamp", stamp + "\n");
        return false;
    }
    const QString src = rootPath("usr/share/plasma/desktoptheme/default");
    if (!isDir(src)) return false;
    const QString tmp = dst + ".sabyos-tmp";
    removeTree(tmp);
    copyTree(src, tmp);
    const QJsonObject mapping = objOf(theme, "plasma_recolor");
    std::function<void(const QString &)> walk = [&](const QString &dirpath) {
        for (const QString &fn : listFilesSorted(dirpath)) {
            const QString p = dirpath + "/" + fn;
            if (isSymlink(p)) continue;
            if (fn.endsWith(".svg")) {
                QString txt;
                if (readText(p, &txt)) writeText(p, recolorWithMap(txt, mapping));
            } else if (fn.endsWith(".svgz")) {
                const QString gz = whichExe("gzip");
                if (gz.isEmpty()) continue;
                QFile f(p);
                if (!f.open(QIODevice::ReadOnly)) continue;
                const QByteArray comp = f.readAll();
                f.close();
                const QByteArray plain = cmdFilter(gz, {"-d", "-c"}, comp);
                if (plain.isEmpty()) continue;
                const QString txt = recolorWithMap(QString::fromUtf8(plain), mapping);
                const QByteArray newComp = cmdFilter(gz, {"-n", "-9", "-c"}, txt.toUtf8());
                if (!newComp.isEmpty()) writeBytes(p, newComp);
            }
        }
        for (const QString &sub : sortedEntries(dirpath, true)) walk(dirpath + "/" + sub);
    };
    walk(tmp);
    writeText(tmp + "/metadata.json",
              "{\n  \"KPlugin\": {\n    \"Authors\": [{\"Name\": \"sabyOS\"}],\n"
              "    \"Description\": \"" + strOf(theme, "plasma_desc") + "\",\n"
              "    \"Id\": \"" + name + "\",\n"
              "    \"License\": \"GPL\",\n"
              "    \"Name\": \"" + strOf(theme, "plasma_name") + "\"\n"
              "  },\n  \"X-Plasma-API\": \"5.0\"\n}\n");
    const QString colors = rootPath("usr/share/color-schemes/" + strOf(theme, "color_scheme") + ".colors");
    if (isFile(colors)) copyFile(colors, tmp + "/colors");
    writeText(tmp + "/.sabyos-stamp", stamp + "\n");
    moveReplace(tmp, dst);
    logMsg("  Plasma theme " + name + " ready");
    return true;
}

static QString mixHex(const QString &c1, const QString &c2, double t) {
    const RGB a = hexToRgb(c1), b = hexToRgb(c2);
    auto mixOne = [&](int x, int y) { return pyRound(x + (y - x) * t); };
    return rgbToHex(mixOne(a.r, b.r), mixOne(a.g, b.g), mixOne(a.b, b.b));
}
static QString lightenHex(const QString &c, double t) { return mixHex(c, "#ffffff", t); }
static QString darkenHex(const QString &c, double t) { return mixHex(c, "#000000", t); }
static double luminanceHex(const QString &c) {
    const RGB rgb = hexToRgb(c);
    return (0.299 * rgb.r + 0.587 * rgb.g + 0.114 * rgb.b) / 255.0;
}

static bool generateCustomColors(const QString &tid) {
    const QJsonObject theme = themeInfo(tid);
    const QString baseId = normalizeId(strOf(theme, "base", "saby-green"));
    if (!gThemes.contains(baseId)) return false;
    const QJsonObject base = gThemes.value(baseId);
    const QString src = rootPath("usr/share/color-schemes/" + strOf(base, "color_scheme") + ".colors");
    QString txt;
    if (!readText(src, &txt)) return false;
    const QJsonObject baseCols = objOf(base, "colors");
    const QJsonObject newCols = objOf(theme, "colors");
    QHash<QString, RGB> mapping;
    for (const QString &token : QStringList{"bg", "bg_card", "bg_header1", "bg_header2", "bg_header3",
                                            "border", "border_soft", "accent", "accent_hover", "text",
                                            "text_bright", "text_sub", "text_muted", "button_bg",
                                            "button_hover_bg", "selection_bg", "list_bg", "good", "warn",
                                            "err", "scroll", "dialog_bg"}) {
        const QString b = strOf(baseCols, token), n = strOf(newCols, token);
        if (b.isEmpty() || n.isEmpty()) continue;
        QRegularExpression valid("^#[0-9a-fA-F]{6}$");
        if (!valid.match(b).hasMatch() || !valid.match(n).hasMatch()) continue;
        const RGB br = hexToRgb(b), nr = hexToRgb(n);
        mapping.insert(QString("%1,%2,%3").arg(br.r).arg(br.g).arg(br.b), nr);
    }
    QRegularExpression lineRe("^([A-Za-z]+)=(\\d+),(\\d+),(\\d+)\\s*$", QRegularExpression::MultilineOption);
    QString out = regexReplaceAll(txt, lineRe, [&](const QRegularExpressionMatch &m) {
        const QString key = m.captured(2) + "," + m.captured(3) + "," + m.captured(4);
        if (!mapping.contains(key)) return m.captured(0);
        const RGB n = mapping.value(key);
        return QString("%1=%2,%3,%4").arg(m.captured(1)).arg(n.r).arg(n.g).arg(n.b);
    });
    QRegularExpression reScheme("^ColorScheme=.*$", QRegularExpression::MultilineOption);
    out = replaceFirstMatch(out, reScheme, [&](const QRegularExpressionMatch &) {
        return "ColorScheme=" + strOf(theme, "color_scheme");
    });
    QRegularExpression reName("^Name=.*$", QRegularExpression::MultilineOption);
    out = replaceFirstMatch(out, reName, [&](const QRegularExpressionMatch &) {
        return "Name=" + strOf(theme, "name");
    });
    writeText(rootPath("usr/share/color-schemes/" + strOf(theme, "color_scheme") + ".colors"), out);
    return true;
}

static void generateCustomAssets(const QString &tid) {
    const QJsonObject theme = themeInfo(tid);
    if (!theme.value("system").toBool()) return;
    const QString name = strOf(theme, "color_scheme");
    const QString schemes = rootPath("usr/share/color-schemes");
    if (isDir(schemes)) {
        for (const QString &fn : sortedEntries(schemes)) {
            if (fn.startsWith("SabyCustom-" + tid + "-") && fn != name + ".colors")
                QFile::remove(schemes + "/" + fn);
        }
    }
    const QString dt = rootPath("usr/share/plasma/desktoptheme");
    if (isDir(dt)) {
        for (const QString &fn : sortedEntries(dt)) {
            if (fn.startsWith("saby-custom-" + tid + "-") && fn != strOf(theme, "plasma_theme"))
                removeTree(dt + "/" + fn);
        }
    }
    generateCustomColors(tid);
    generatePlasmaTheme(tid);
}

static void ensureGenerated(const QString &tid) {
    const QJsonObject theme = themeInfo(tid);
    if (theme.value("custom").toBool()) {
        generateCustomAssets(tid);
        return;
    }
    generateIconTheme(tid);
    generateGtkTheme(tid);
    generatePlasmaTheme(tid);
}

static void generateAll() {
    for (const QString &tid : gThemeIds) ensureGenerated(tid);
    const QJsonObject theme = themeInfo(normalizeId(readTextOr(rootPath("etc/sabyos/theme"), "saby-green")));
    writeText(rootPath("usr/share/sabyos/theme-gtk.css"), gtkCss(theme));
}

// ---------------------------------------------------------------------------
// Wine theme
// ---------------------------------------------------------------------------
static QJsonObject winePalette(const QJsonValue &v, QJsonObject &found) {
    if (v.isObject()) {
        const QJsonObject o = v.toObject();
        if (o.contains("bg") && o.contains("accent") && o.contains("text") && found.isEmpty()) found = o;
        for (auto it = o.constBegin(); it != o.constEnd(); ++it) winePalette(it.value(), found);
    } else if (v.isArray()) {
        for (const QJsonValue &x : v.toArray()) winePalette(x, found);
    }
    return found;
}

static QString wineRgb(const QString &value0) {
    QString value = value0.isEmpty() ? "#000000" : value0;
    if (value.startsWith('#')) value.remove(0, 1);
    if (value.size() != 6) return "0 0 0";
    const RGB c = hexToRgb(value);
    return QString("%1 %2 %3").arg(c.r).arg(c.g).arg(c.b);
}

static QString wineRegText(const QJsonObject &theme) {
    QJsonObject found;
    winePalette(theme, found);
    auto pv = [&](const QString &key, const QString &fallback) {
        if (found.contains(key) && found.value(key).isString() && !found.value(key).toString().isEmpty())
            return found.value(key).toString();
        return fallback;
    };
    const QString bg = wineRgb(pv("bg", strOf(theme, "desktop_bg")));
    const QString card = wineRgb(pv("bg_card", pv("bg", "")));
    const QString field = wineRgb(pv("bg_field", pv("button_bg", pv("bg", ""))));
    const QString button = wineRgb(pv("button_bg", pv("bg_card", "")));
    const QString text = wineRgb(pv("text", pv("text_card_title", "")));
    const QString muted = wineRgb(pv("text_muted", pv("text", "")));
    const QString accent = wineRgb(pv("accent", ""));
    const QString accentText = wineRgb(pv("accent_text", pv("text", "")));
    const QString selBg = wineRgb(pv("selection_bg", pv("accent", pv("bg", ""))));
    const QString selText = wineRgb(pv("selection_text", pv("text", "")));
    const QString hover = wineRgb(pv("button_hover_bg", pv("accent", pv("bg", ""))));
    const QList<QPair<QString, QString>> colors = {
        {"ActiveBorder", bg}, {"ActiveTitle", card}, {"AppWorkSpace", bg},
        {"Background", bg}, {"ButtonAlternateFace", card}, {"ButtonDkShadow", bg},
        {"ButtonFace", button}, {"ButtonHilight", hover}, {"ButtonLight", button},
        {"ButtonShadow", bg}, {"ButtonText", text}, {"GradientActiveTitle", accent},
        {"GradientInactiveTitle", card}, {"GrayText", muted}, {"Hilight", selBg},
        {"HilightText", selText}, {"HotTrackingColor", accent}, {"InactiveBorder", bg},
        {"InactiveTitle", card}, {"InactiveTitleText", muted}, {"InfoText", accentText},
        {"InfoWindow", accent}, {"Menu", card}, {"MenuBar", card}, {"MenuHilight", selBg},
        {"MenuText", text}, {"Scrollbar", button}, {"TitleText", text}, {"Window", field},
        {"WindowFrame", bg}, {"WindowText", text}
    };
    QStringList lines = {"REGEDIT4", "", "[HKCU\\Control Panel\\Colors]"};
    for (const auto &c : colors) lines.append("\"" + c.first + "\"=\"" + c.second + "\"");
    lines << "" << "[HKCU\\Software\\Wine\\Control Panel]" << "\"Theme\"=\"" + strOf(theme, "id") + "\"" << "";
    return lines.join("\r\n");
}

static void applyWineTheme(const QJsonObject &theme) {
    const QString home = homeDir();
    QString prefix = qEnvironmentVariable("WINEPREFIX");
    if (prefix.isEmpty()) prefix = home + "/.wine";
    if (!isDir(prefix)) return;
    const QString out = prefix + "/sabyos-theme.reg";
    if (!writeBytes(out, wineRegText(theme).toUtf8())) return;
    if (!qEnvironmentVariable("SABYOS_WINE_NO_APPLY").isEmpty()) return;
    QString wine = whichExe("wine");
    if (wine.isEmpty()) wine = whichExe("wine64");
    if (wine.isEmpty()) {
        for (const QString &cand : QStringList{"/opt/sabyos-wine/bin/wine", "/usr/lib/wine/wine64"}) {
            if (isFile(cand) && ::access(QFile::encodeName(cand).constData(), X_OK) == 0) {
                wine = cand;
                break;
            }
        }
    }
    if (wine.isEmpty()) return;
    QProcess p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("WINEPREFIX", prefix);
    p.setProcessEnvironment(env);
    p.setProgram(wine);
    p.setArguments({"regedit", "/S", out});
    p.setStandardInputFile(QProcess::nullDevice());
    p.setStandardOutputFile(QProcess::nullDevice());
    p.setStandardErrorFile(QProcess::nullDevice());
    p.startDetached();
}

// ---------------------------------------------------------------------------
// System apply / refresh
// ---------------------------------------------------------------------------
static void applySystemFiles(const QJsonObject &theme, bool touchUsers = true) {
    const QString tid = strOf(theme, "id");
    writeText(rootPath("usr/share/sabyos/theme-gtk.css"), gtkCss(theme));
    // LXDE system defaults
    {
        QString path = rootPath("etc/xdg/lxpanel/LXDE/panels/panel"), txt;
        if (readText(path, &txt)) writeText(path, updateLxpanel(txt, theme));
        path = rootPath("etc/xdg/pcmanfm/LXDE/pcmanfm.conf");
        if (readText(path, &txt)) writeText(path, updatePcmanfm(txt, theme));
        path = rootPath("etc/xdg/lxsession/LXDE/desktop.conf");
        if (readText(path, &txt)) writeText(path, updateLxsession(txt, theme));
        path = rootPath("etc/xdg/openbox/LXDE/rc.xml");
        if (readText(path, &txt)) writeText(path, updateOpenbox(txt, theme));
    }
    // system GTK defaults
    for (const QString &ver : QStringList{"gtk-3.0", "gtk-4.0"}) {
        const QString p = rootPath("etc/" + ver + "/settings.ini");
        QString txt;
        if (readText(p, &txt))
            writeText(p, iniSet(txt, {
                {"Settings", "gtk-theme-name", strOf(theme, "openbox_theme")},
                {"Settings", "gtk-icon-theme-name", strOf(theme, "icon_theme")}
            }));
    }
    {
        const QString p = rootPath("etc/gtk-2.0/gtkrc");
        QString txt;
        if (readText(p, &txt)) {
            QRegularExpression reTheme("^gtk-theme-name=.*$", QRegularExpression::MultilineOption);
            txt = regexReplaceAll(txt, reTheme, [&](const QRegularExpressionMatch &) {
                return "gtk-theme-name=\"" + strOf(theme, "openbox_theme") + "\"";
            });
            QRegularExpression reIcon("^gtk-icon-theme-name=.*$", QRegularExpression::MultilineOption);
            txt = regexReplaceAll(txt, reIcon, [&](const QRegularExpressionMatch &) {
                return "gtk-icon-theme-name=\"" + strOf(theme, "icon_theme") + "\"";
            });
            writeText(p, txt);
        }
    }
    // KDE boot splash and look-and-feel defaults
    const QString splashDir = rootPath("usr/share/plasma/look-and-feel/org.sabyos.desktop/contents/splash");
    if (isDir(splashDir)) writeText(splashDir + "/Splash.qml", splashQml(theme));
    const QString defaultsPath = rootPath("usr/share/plasma/look-and-feel/org.sabyos.desktop/contents/defaults");
    QString defaultsTxt;
    if (readText(defaultsPath, &defaultsTxt)) {
        defaultsTxt = iniSet(defaultsTxt, {
            {"kdeglobals][General", "ColorScheme", strOf(theme, "color_scheme")},
            {"kdeglobals][Icons", "Theme", strOf(theme, "icon_theme")},
            {"kdeglobals][UiSettings", "ColorScheme", strOf(theme, "color_scheme")},
            {"plasmarc][Theme", "name", strOf(theme, "plasma_theme")},
            {"Wallpaper", "Image", strOf(theme, "wallpaper_plasma_low")}
        });
        writeText(defaultsPath, defaultsTxt);
    }
    writeText(rootPath("etc/xdg/ksplashrc"),
              "[KSplash]\nEngine=KSplashQML\nTheme=org.sabyos.desktop\n");
    writeText(rootPath("usr/share/sabyos/welcome-theme.css"), welcomeCss(theme));
    // SDDM theme files
    const QString sddmSrc = themeAsset(tid, "sddm");
    const QString sddmDst = rootPath("usr/share/sddm/themes/sabyos");
    if (isDir(sddmSrc) && isDir(sddmDst)) {
        for (const QString &fn : sortedEntries(sddmSrc)) {
            const QString sp = sddmSrc + "/" + fn;
            if (isFile(sp)) {
                copyFile(sp, sddmDst + "/" + fn);
                ::chmod(QFile::encodeName(sddmDst + "/" + fn).constData(), 0644);
            }
        }
    }
    // Plymouth theme
    const QString confPath = rootPath("etc/plymouth/plymouthd.conf");
    const QString old = readTextOr(confPath, "[Daemon]\n");
    const QString nw = iniSet(old, {{"Daemon", "Theme", strOf(theme, "plymouth_theme")}});
    if (old != nw) {
        writeText(confPath, nw);
        if (isFile(rootPath("etc/sabyos/installed"))) {
            QString upd = whichExe("update-initramfs");
            if (upd.isEmpty()) upd = "/usr/sbin/update-initramfs";
            if (::access(QFile::encodeName(upd).constData(), X_OK) == 0) {
                QProcess p;
                p.setProgram(upd);
                p.setArguments({"-u", "-k", "all"});
                p.setStandardInputFile(QProcess::nullDevice());
                p.setStandardOutputFile(QProcess::nullDevice());
                p.setStandardErrorFile(QProcess::nullDevice());
                p.startDetached();
            }
        }
    }
    // skeleton and existing users; boot ensure keeps the user's own settings
    const QString skel = rootPath("etc/skel");
    if (isDir(skel)) applyUserFiles(skel, theme, tid);
    const QString homedir = rootPath("home");
    if (touchUsers && isDir(homedir)) {
        for (const QString &name : sortedEntries(homedir)) {
            const QString home = homedir + "/" + name;
            if (name == "lost+found" || !isDir(home) || isSymlink(home)) continue;
            struct stat st;
            if (::stat(QFile::encodeName(home).constData(), &st) != 0) continue;
            if (st.st_uid < 1000) continue;
            applyUserFiles(home, theme, tid, (int)st.st_uid, (int)st.st_gid);
        }
    }
    // KDE icon caches
    for (const QString &d : QStringList{"/var/tmp", rootPath("var/tmp"), rootPath("tmp")}) {
        if (!isDir(d)) continue;
        for (const QString &name : sortedEntries(d)) {
            if (!name.startsWith("kdecache-")) continue;
            QFile::remove(d + "/" + name + "/icon-cache.kcache");
        }
    }
}

static void writeUserWineRegs(const QJsonObject &theme) {
    const QByteArray data = wineRegText(theme).toUtf8();
    const QString homedir = rootPath("home");
    if (!isDir(homedir)) return;
    for (const QString &name : sortedEntries(homedir)) {
        const QString home = homedir + "/" + name;
        const QString prefix = home + "/.wine";
        if (name == "lost+found" || !isDir(prefix) || isSymlink(home)) continue;
        struct stat st;
        if (::stat(QFile::encodeName(home).constData(), &st) != 0) continue;
        if (st.st_uid < 1000) continue;
        writeBytes(prefix + "/sabyos-theme.reg", data, 0644, (int)st.st_uid, (int)st.st_gid);
    }
}

static void systemApply(const QString &themeId, bool quiet = false, bool touchUsers = true) {
    if (!isRoot())
        throw Fail("Changing the system theme needs administrator rights. Run it with sudo.");
    const QString tid = normalizeId(themeId);
    const QJsonObject theme = themeInfo(tid);
    if (theme.value("custom").toBool() && !theme.value("system").toBool())
        throw Fail("Theme " + tid + " is only in your own account. Install it for the whole system first: sudo sabyos-theme install <folder>");
    writeText(rootPath("etc/sabyos/theme"), tid + "\n");
    ensureGenerated(tid);
    applySystemFiles(theme, touchUsers);
    if (touchUsers) writeUserWineRegs(theme);
    if (!quiet) logMsg("Theme set to " + strOf(theme, "name") + " (" + tid + ")");
}

static bool runHas(const QString &program, const QStringList &args, const QProcessEnvironment &env) {
    QProcess p;
    p.setProcessEnvironment(env);
    p.setStandardInputFile(QProcess::nullDevice());
    p.setStandardOutputFile(QProcess::nullDevice());
    p.setStandardErrorFile(QProcess::nullDevice());
    p.start(program, args);
    if (!p.waitForFinished(10000)) { p.kill(); p.waitForFinished(1000); return false; }
    return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
}

static void refreshDesktop(const QString &themeId = QString()) {
    const QString tid = themeId.isEmpty() ? currentId() : normalizeId(themeId);
    const QJsonObject theme = themeInfo(tid);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    if (env.value("DISPLAY").isEmpty()) env.insert("DISPLAY", ":0");
    applyWineTheme(theme);
    auto has = [&](const QString &proc) {
        return runHas("pgrep", {"-x", proc}, env);
    };
    QFile::remove(homeDir() + "/.cache/icon-cache.kcache");
    const QString xsetroot = whichExe("xsetroot");
    if (!xsetroot.isEmpty())
        runHas(xsetroot, {"-solid", strOf(theme, "desktop_bg")}, env);
    if (has("plasmashell")) {
        const QList<QPair<QString, QStringList>> cmds = {
            {"plasma-apply-colorscheme", {strOf(theme, "color_scheme")}},
            {"plasma-apply-desktoptheme", {strOf(theme, "plasma_theme")}},
            {"plasma-apply-wallpaperimage", {strOf(theme, "wallpaper_plasma")}}
        };
        for (const auto &c : cmds) {
            const QString exe = whichExe(c.first);
            if (!exe.isEmpty()) runHas(exe, c.second, env);
        }
        if (!whichExe("kbuildsycoca5").isEmpty()) {
            QProcess p;
            p.setProcessEnvironment(env);
            p.setProgram("kbuildsycoca5");
            p.setArguments({"--noincremental"});
            p.setStandardInputFile(QProcess::nullDevice());
            p.setStandardOutputFile(QProcess::nullDevice());
            p.setStandardErrorFile(QProcess::nullDevice());
            p.startDetached();
        }
        runHas("pkill", {"-x", "plasmashell"}, env);
        QThread::msleep(1200);
        if (whichExe("plasmashell") != "") {
            QProcess p;
            p.setProcessEnvironment(env);
            p.setProgram("plasmashell");
            p.setStandardInputFile(QProcess::nullDevice());
            p.setStandardOutputFile(QProcess::nullDevice());
            p.setStandardErrorFile(QProcess::nullDevice());
            p.startDetached();
        }
    }
    if (has("lxpanel") || runHas("pgrep", {"-f", "lxpanel"}, env)) {
        runHas("pkill", {"-x", "lxpanel"}, env);
        QThread::msleep(600);
        if (!whichExe("lxpanel").isEmpty()) {
            QProcess p;
            p.setProcessEnvironment(env);
            p.setProgram("lxpanel");
            p.setArguments({"--profile", "LXDE"});
            p.setStandardInputFile(QProcess::nullDevice());
            p.setStandardOutputFile(QProcess::nullDevice());
            p.setStandardErrorFile(QProcess::nullDevice());
            p.startDetached();
        }
    }
    if (has("openbox") && !whichExe("openbox").isEmpty())
        runHas("openbox", {"--reconfigure"}, env);
    const bool pcmanfmRunning = has("pcmanfm") || runHas("pgrep", {"-f", "pcmanfm --desktop"}, env);
    if (pcmanfmRunning) {
        runHas("pkill", {"-x", "pcmanfm"}, env);
        QThread::msleep(800);
        if (!whichExe("pcmanfm").isEmpty()) {
            QProcess p;
            p.setProcessEnvironment(env);
            p.setProgram("pcmanfm");
            p.setArguments({"--desktop", "--profile", "LXDE"});
            p.setStandardInputFile(QProcess::nullDevice());
            p.setStandardOutputFile(QProcess::nullDevice());
            p.setStandardErrorFile(QProcess::nullDevice());
            p.startDetached();
            QThread::msleep(1000);
            runHas("pcmanfm", {"--set-wallpaper", strOf(theme, "wallpaper_lxde")}, env);
        }
    }
    logMsg("Refreshed: " + strOf(theme, "name"));
}

// ---------------------------------------------------------------------------
// Custom themes
// ---------------------------------------------------------------------------
static QJsonValue normFile(const QJsonValue &value, const QStringList &exts, const QString &label) {
    if (value.isUndefined() || value.isNull()) return QJsonValue();
    if (value.isString() && value.toString().isEmpty()) return QJsonValue();
    if (value.isObject() && value.toObject().isEmpty()) return QJsonValue();
    QJsonObject obj;
    if (value.isString()) {
        obj.insert("file", value.toString());
    } else if (value.isObject()) {
        obj = value.toObject();
    } else {
        throw Fail(label + " must be an object with a file name");
    }
    const QString rawName = obj.value("file").toVariant().toString().trimmed();
    if (rawName.isEmpty() || rawName.contains('/') || rawName.contains('\\') ||
        rawName.contains("..") || rawName.startsWith('.'))
        throw Fail("bad file name: " + rawName);
    const QString lowName = rawName.toLower();
    bool extOk = false;
    for (const QString &ext : exts)
        if (lowName.endsWith(ext)) { extOk = true; break; }
    if (!extOk) throw Fail(label + " file must end with " + exts.join(", "));
    QString sha = obj.value("sha256").toVariant().toString().trimmed().toLower();
    if (!sha.isEmpty() && !QRegularExpression("^[0-9a-f]{64}$").match(sha).hasMatch())
        throw Fail(label + " has a bad sha256 value");
    QJsonObject out;
    out.insert("file", rawName);
    out.insert("sha256", sha);
    return out;
}

static QJsonObject normalizeThemeSpec(const QJsonValue &value) {
    if (!value.isObject()) throw Fail("theme.json must be a JSON object");
    const QJsonObject spec = value.toObject();
    const QString tid = spec.value("id").toVariant().toString().trimmed().toLower();
    if (!QRegularExpression("^[a-z0-9][a-z0-9._+-]{1,48}$").match(tid).hasMatch() ||
        BASE_IDS.contains(tid))
        throw Fail("bad theme id (use lowercase letters, numbers, . _ + -; not a built-in id)");
    const QString name = collapseSpaces(spec.value("name").toVariant().toString());
    if (name.isEmpty() || name.size() > 40)
        throw Fail("theme name must be 1 to 40 characters");
    QString baseId = spec.value("base").toVariant().toString().trimmed().toLower();
    if (baseId.isEmpty()) baseId = "saby-green";
    if (!BASE_IDS.contains(baseId)) throw Fail("base must be saby-green or dex-pink");
    QJsonObject out;
    out.insert("id", tid);
    out.insert("name", name);
    out.insert("base", baseId);
    out.insert("description", collapseSpaces(spec.value("description").toVariant().toString()).left(300));
    QString author = collapseSpaces(spec.value("author").toVariant().toString());
    if (author.isEmpty()) author = "sabyOS user";
    out.insert("author", author.left(60));
    QString version = spec.value("version").toVariant().toString();
    if (version.isEmpty()) version = "1.0";
    out.insert("version", version.left(20));
    const QRegularExpression hexRe("^#[0-9a-fA-F]{6}$");
    for (const QString &key : QStringList{"accent", "background", "text", "panel_bg"}) {
        const QJsonValue v = spec.value(key);
        if (v.isUndefined() || v.isNull() || (v.isString() && v.toString().isEmpty())) continue;
        if (!v.isString() || !hexRe.match(v.toString()).hasMatch())
            throw Fail(key + " must be a color like #2be879");
        out.insert(key, v.toString().toLower());
    }
    QJsonObject colors;
    const QJsonValue rawColors = spec.value("colors");
    if (!rawColors.isUndefined() && !rawColors.isNull()) {
        if (!rawColors.isObject()) throw Fail("colors must be an object of palette tokens");
        const QJsonObject rc = rawColors.toObject();
        for (auto it = rc.constBegin(); it != rc.constEnd(); ++it) {
            const QString key = it.key();
            if (!PALETTE_TOKENS.contains(key)) throw Fail("unknown color token: " + key);
            if (!it.value().isString() || !hexRe.match(it.value().toString()).hasMatch())
                throw Fail("color " + key + " must be like #2be879");
            colors.insert(key, it.value().toString().toLower());
        }
    }
    out.insert("colors", colors);
    out.insert("wallpaper", normFile(spec.value("wallpaper"), WALLPAPER_EXT, "wallpaper"));
    out.insert("preview", normFile(spec.value("preview"), PREVIEW_EXT, "preview"));
    QJsonObject sounds;
    const QJsonValue rawSounds = spec.value("sounds");
    if (!rawSounds.isUndefined() && !rawSounds.isNull()) {
        if (!rawSounds.isObject()) throw Fail("sounds must be an object");
        const QJsonObject rs = rawSounds.toObject();
        for (auto it = rs.constBegin(); it != rs.constEnd(); ++it) {
            const QString key = it.key();
            if (!SOUND_NAMES.contains(key)) throw Fail("unknown sound name: " + key);
            const QJsonValue entry = normFile(it.value(), SOUND_EXT, "sound " + key);
            if (entry.isObject()) sounds.insert(key, entry);
        }
    }
    out.insert("sounds", sounds);
    return out;
}

static QString pyJsonEscape(const QString &s) {
    QString out = "\"";
    for (const QChar ch : s) {
        const ushort u = ch.unicode();
        if (ch == '"') out += "\\\"";
        else if (ch == '\\') out += "\\\\";
        else if (ch == '\b') out += "\\b";
        else if (ch == '\f') out += "\\f";
        else if (ch == '\n') out += "\\n";
        else if (ch == '\r') out += "\\r";
        else if (ch == '\t') out += "\\t";
        else if (u < 0x20 || u > 0x7e) out += QString("\\u%1").arg(u, 4, 16, QChar('0'));
        else out += ch;
    }
    return out + "\"";
}

static QString pyJsonDumpsSorted(const QJsonValue &v) {
    if (v.isUndefined() || v.isNull()) return "null";
    if (v.isBool()) return v.toBool() ? "true" : "false";
    if (v.isString()) return pyJsonEscape(v.toString());
    if (v.isDouble()) {
        const double d = v.toDouble();
        if (d == (double)(qint64)d) return QString::number((qint64)d);
        return QString::number(d, 'g', 17);
    }
    if (v.isArray()) {
        QStringList parts;
        for (const QJsonValue &x : v.toArray()) parts.append(pyJsonDumpsSorted(x));
        return "[" + parts.join(", ") + "]";
    }
    if (v.isObject()) {
        const QJsonObject o = v.toObject();
        QStringList keys = o.keys();
        std::sort(keys.begin(), keys.end());
        QStringList parts;
        for (const QString &k : keys) parts.append(pyJsonEscape(k) + ": " + pyJsonDumpsSorted(o.value(k)));
        return "{" + parts.join(", ") + "}";
    }
    return "null";
}

static QString remapValue(const QString &value, const QJsonObject &baseCols, const QJsonObject &newCols) {
    const QString low = value.toLower();
    const QStringList order = {"accent", "accent_hover", "accent_text", "bg", "bg_card",
                               "bg_card_hover", "bg_log", "bg_field", "bg_header1", "bg_header2",
                               "bg_header3", "border", "border_soft", "border_input", "text",
                               "text_bright", "text_title", "text_sub", "text_muted",
                               "text_disabled", "button_bg", "button_hover_bg", "selection_bg",
                               "list_bg", "dialog_bg", "scroll", "scroll_hover"};
    for (const QString &token : order) {
        if (strOf(baseCols, token).toLower() == low && newCols.contains(token))
            return strOf(newCols, token);
    }
    return value;
}

static bool validHex(const QString &s) {
    return QRegularExpression("^#[0-9a-fA-F]{6}$").match(s).hasMatch();
}

static QJsonObject themeFromSpec(const QJsonObject &spec, const QString &folder, bool system = true) {
    const QJsonObject base = gThemes.value(strOf(spec, "base", "saby-green"));
    QJsonObject theme = base;
    const QString tid = strOf(spec, "id");
    const QString name = strOf(spec, "name");
    const QJsonObject baseCols = objOf(base, "colors");
    QJsonObject cols = baseCols;
    const QString accent = strOf(spec, "accent");
    const QString bg = strOf(spec, "background");
    const QString text = strOf(spec, "text");
    const QString token = QString::fromLatin1(QCryptographicHash::hash(
        pyJsonDumpsSorted(spec).toUtf8(), QCryptographicHash::Sha1).toHex()).left(8);
    const QString baseBg = strOf(baseCols, "bg");
    const QString effBg = bg.isEmpty() ? baseBg : bg;
    if (!bg.isEmpty()) {
        cols.insert("bg", bg);
        cols.insert("bg_card", lightenHex(bg, 0.055));
        cols.insert("bg_card_hover", lightenHex(bg, 0.10));
        cols.insert("bg_log", darkenHex(bg, 0.40));
        cols.insert("bg_field", lightenHex(bg, 0.045));
        cols.insert("bg_header1", lightenHex(bg, 0.11));
        cols.insert("border", lightenHex(bg, 0.16));
        cols.insert("border_soft", lightenHex(bg, 0.21));
        cols.insert("border_input", lightenHex(bg, 0.24));
        cols.insert("border_disabled", lightenHex(bg, 0.09));
        cols.insert("button_bg", lightenHex(bg, 0.07));
        cols.insert("button_hover_bg", lightenHex(bg, 0.13));
        cols.insert("list_bg", lightenHex(bg, 0.035));
        cols.insert("dialog_bg", lightenHex(bg, 0.07));
        cols.insert("toast_bg", bg);
        cols.insert("graph_bg", darkenHex(bg, 0.30));
        cols.insert("graph_grid", lightenHex(bg, 0.13));
        cols.insert("tab_bg", lightenHex(bg, 0.07));
        cols.insert("danger_bg_off", lightenHex(bg, 0.04));
        cols.insert("danger_border_off", lightenHex(bg, 0.15));
    }
    if (!accent.isEmpty()) {
        cols.insert("accent", accent);
        cols.insert("accent_hover", lightenHex(accent, 0.18));
        cols.insert("scroll_hover", accent);
        cols.insert("good", lightenHex(accent, 0.28));
        cols.insert("status_ok", lightenHex(accent, 0.28));
        cols.insert("scroll", mixHex(effBg, accent, 0.38));
        cols.insert("selection_bg", mixHex(effBg, accent, 0.32));
        cols.insert("sel_bg", cols.value("selection_bg"));
        cols.insert("item_selected", mixHex(effBg, accent, 0.24));
        cols.insert("accent_soft", mixHex(effBg, accent, 0.15));
        cols.insert("button_accent", mixHex(accent, effBg, 0.35));
        cols.insert("accent_pressed", mixHex(accent, effBg, 0.18));
        cols.insert("bg_header2", mixHex(effBg, accent, 0.42));
        cols.insert("bg_header3", mixHex(effBg, accent, 0.72));
        cols.insert("accent_text", luminanceHex(accent) > 0.55 ? "#04110b" : "#ffffff");
        if (bg.isEmpty()) cols.insert("border", mixHex(baseBg, accent, 0.30));
    }
    if (!text.isEmpty()) {
        const QString accentOrBase = accent.isEmpty() ? strOf(baseCols, "accent") : accent;
        cols.insert("text", text);
        cols.insert("text_bright", lightenHex(text, 0.22));
        cols.insert("text_title", lightenHex(text, 0.25));
        cols.insert("text_card_title", mixHex(text, accentOrBase, 0.18));
        cols.insert("text_sub", mixHex(text, effBg, 0.14));
        cols.insert("text_muted", mixHex(text, effBg, 0.36));
        cols.insert("text_disabled", mixHex(text, effBg, 0.52));
        cols.insert("text_log", mixHex(text, accentOrBase, 0.14));
        cols.insert("selection_text", lightenHex(text, 0.35));
        cols.insert("sel_text", cols.value("selection_text"));
        cols.insert("item_selected_text", cols.value("selection_text"));
    }
    const QJsonObject specColors = objOf(spec, "colors");
    for (auto it = specColors.constBegin(); it != specColors.constEnd(); ++it)
        if (cols.contains(it.key())) cols.insert(it.key(), it.value());
    theme.insert("colors", cols);
    theme.insert("id", tid);
    theme.insert("name", name);
    theme.insert("short", name.left(14));
    theme.insert("codename", name);
    QString desc = strOf(spec, "description");
    if (desc.isEmpty()) desc = "Custom sabyOS theme based on " + strOf(base, "name") + ".";
    theme.insert("description", desc);
    theme.insert("author", strOf(spec, "author", ""));
    theme.insert("version", strOf(spec, "version", "1.0"));
    theme.insert("base", strOf(spec, "base", "saby-green"));
    theme.insert("custom", true);
    theme.insert("system", system);
    theme.insert("theme_dir", folder);
    theme.insert("theme_dir_rel", "usr/share/sabyos/themes/" + tid);
    theme.insert("tagline", strOf(base, "tagline"));
    theme.insert("footer", "sabyOS custom theme");
    const QString panelBg = strOf(spec, "panel_bg").isEmpty() ? strOf(cols, "bg") : strOf(spec, "panel_bg");
    theme.insert("desktop_bg", strOf(cols, "bg"));
    theme.insert("desktop_fg", strOf(cols, "text"));
    theme.insert("panel_bg", panelBg);
    theme.insert("panel_fg", strOf(cols, "text"));
    QJsonObject gtk = objOf(base, "gtk_scheme");
    gtk.insert("bg_color", strOf(cols, "bg"));
    gtk.insert("fg_color", strOf(cols, "text"));
    gtk.insert("base_color", strOf(cols, "bg_field"));
    gtk.insert("text_color", strOf(cols, "text"));
    gtk.insert("selected_bg_color", strOf(cols, "accent"));
    gtk.insert("selected_fg_color", strOf(cols, "accent_text"));
    gtk.insert("tooltip_bg_color", strOf(cols, "bg_card"));
    gtk.insert("tooltip_fg_color", strOf(cols, "text"));
    gtk.insert("link_color", strOf(cols, "accent"));
    gtk.insert("accent", strOf(cols, "accent"));
    gtk.insert("accent_text", strOf(cols, "accent_text"));
    theme.insert("gtk_scheme", gtk);
    QJsonObject ob = objOf(base, "openbox");
    const QString cBg = strOf(cols, "bg");
    const QString cText = strOf(cols, "text");
    const QString cAccent = strOf(cols, "accent");
    ob.insert("menu_bg", strOf(cols, "bg_card"));
    ob.insert("menu_bg2", strOf(cols, "bg_log"));
    ob.insert("menu_fg", cText);
    ob.insert("menu_disabled", strOf(cols, "text_disabled"));
    ob.insert("title_bg", strOf(cols, "bg_header1"));
    ob.insert("title_bg2", cBg);
    ob.insert("title_inactive", mixHex(cText, cBg, 0.45));
    ob.insert("title_inactive2", mixHex(cText, cBg, 0.60));
    ob.insert("title_fg", strOf(cols, "text_bright"));
    ob.insert("title_inactive_fg", mixHex(cText, cBg, 0.55));
    ob.insert("accent", cAccent);
    ob.insert("accent2", mixHex(cAccent, cBg, 0.25));
    ob.insert("accent_dark", mixHex(cAccent, cBg, 0.42));
    ob.insert("accent_dark2", mixHex(cAccent, cBg, 0.60));
    ob.insert("pressed_fg", strOf(cols, "accent_text"));
    ob.insert("button_fg", cText);
    ob.insert("button_disabled", strOf(cols, "text_disabled"));
    ob.insert("button_inactive", mixHex(cAccent, cBg, 0.50));
    ob.insert("border_active", strOf(cols, "bg_log"));
    ob.insert("border_inactive", mixHex(cAccent, cBg, 0.50));
    ob.insert("client_active", strOf(cols, "bg_log"));
    ob.insert("client_inactive", mixHex(cText, cBg, 0.55));
    ob.insert("menu_active_fg", strOf(cols, "accent_text"));
    ob.insert("osd_bg", strOf(cols, "bg_card"));
    ob.insert("osd_bg2", strOf(cols, "bg_log"));
    theme.insert("openbox", ob);
    QJsonObject splash = objOf(base, "splash");
    splash.insert("bg", strOf(cols, "bg_log"));
    splash.insert("grad_top", cBg);
    splash.insert("grad_mid", mixHex(cBg, strOf(cols, "bg_log"), 0.5));
    splash.insert("grad_bottom", strOf(cols, "bg_log"));
    splash.insert("glow", mixHex(cAccent, strOf(cols, "bg_log"), 0.45));
    splash.insert("title", strOf(cols, "text_bright"));
    splash.insert("tagline", mixHex(cText, cAccent, 0.35));
    splash.insert("dot", cAccent);
    splash.insert("footer", mixHex(cText, cBg, 0.45));
    theme.insert("splash", splash);
    QJsonObject recolor;
    const QJsonObject baseMap = objOf(base, "plasma_recolor");
    for (auto it = baseMap.constBegin(); it != baseMap.constEnd(); ++it)
        recolor.insert(it.key(), remapValue(it.value().toString(), baseCols, cols));
    theme.insert("plasma_recolor", recolor);
    theme.insert("icon_theme", strOf(base, "icon_theme"));
    theme.insert("openbox_theme", strOf(base, "openbox_theme"));
    theme.insert("plymouth_theme", strOf(base, "plymouth_theme"));
    if (system) {
        theme.insert("plasma_theme", "saby-custom-" + tid + "-" + token);
        theme.insert("color_scheme", "SabyCustom-" + tid + "-" + token);
        theme.insert("plasma_name", name);
        theme.insert("plasma_desc", name + " - a custom sabyOS theme");
    } else {
        theme.insert("plasma_theme", strOf(base, "plasma_theme"));
        theme.insert("color_scheme", strOf(base, "color_scheme"));
        theme.insert("plasma_name", strOf(base, "plasma_name"));
        theme.insert("plasma_desc", strOf(base, "plasma_desc"));
    }
    const QJsonValue wp = spec.value("wallpaper");
    if (wp.isObject() && !wp.toObject().value("file").toString().isEmpty()) {
        const QString wpath = folder + "/" + wp.toObject().value("file").toString();
        theme.insert("wallpaper_plasma", wpath);
        theme.insert("wallpaper_plasma_low", wpath);
        theme.insert("wallpaper_lxde", wpath);
    }
    return theme;
}

static void checkThemeFolder(const QJsonObject &spec, const QString &folder) {
    const QString folderReal = QFileInfo(folder).canonicalFilePath();
    auto check = [&](const QJsonValue &entry, qint64 limit, const QString &label) {
        if (!entry.isObject()) return;
        const QString file = entry.toObject().value("file").toString();
        const QString path = folder + "/" + file;
        if (!isFile(path) || isSymlink(path))
            throw Fail(label + " file not found: " + file);
        const QString real = QFileInfo(path).canonicalFilePath();
        if (QFileInfo(real).absolutePath() != folderReal)
            throw Fail("bad " + label + " path");
        const qint64 size = QFileInfo(path).size();
        if (size > limit)
            throw Fail(label + " is too large (limit " + QString::number(limit / (1024 * 1024)) + " MB)");
        const QString sha = entry.toObject().value("sha256").toString();
        if (!sha.isEmpty() && sha256File(path) != sha)
            throw Fail(label + " checksum does not match");
    };
    check(spec.value("wallpaper"), MAX_WALLPAPER, "wallpaper");
    check(spec.value("preview"), MAX_PREVIEW, "preview");
    const QJsonObject sounds = objOf(spec, "sounds");
    for (auto it = sounds.constBegin(); it != sounds.constEnd(); ++it)
        check(it.value(), MAX_SOUND, "sound " + it.key());
}

static QList<QPair<QString, bool>> customThemeDirs() {
    QList<QPair<QString, bool>> found;
    QSet<QString> seen;
    for (const QString &rel : QStringList{"usr/share/sabyos/themes", "usr/local/share/sabyos/themes"}) {
        const QString base = rootPath(rel);
        for (const QString &name : sortedEntries(base)) {
            const QString folder = base + "/" + name;
            if (isFile(folder + "/theme.json") && !seen.contains(folder)) {
                seen.insert(folder);
                found.append({folder, true});
            }
        }
    }
    QString userBase = qEnvironmentVariable("SABYOS_USER_THEMES");
    if (userBase.isEmpty() && qEnvironmentVariable("SABYOS_ROOT").isEmpty())
        userBase = homeDir() + "/.local/share/sabyos/themes";
    if (!userBase.isEmpty()) {
        for (const QString &name : sortedEntries(userBase)) {
            const QString folder = userBase + "/" + name;
            if (isFile(folder + "/theme.json") && !seen.contains(folder)) {
                seen.insert(folder);
                found.append({folder, false});
            }
        }
    }
    return found;
}

static QStringList reloadCustomThemes() {
    const QStringList keys = gThemes.keys();
    for (const QString &key : keys)
        if (!BASE_IDS.contains(key)) gThemes.remove(key);
    QStringList ids = BASE_IDS;
    for (const auto &entry : customThemeDirs()) {
        try {
            QString raw;
            if (!readText(entry.first + "/theme.json", &raw)) continue;
            QJsonParseError err;
            const QJsonDocument doc = QJsonDocument::fromJson(raw.toUtf8(), &err);
            if (err.error != QJsonParseError::NoError) continue;
            const QJsonObject spec = normalizeThemeSpec(doc.isObject() ? QJsonValue(doc.object()) : QJsonValue());
            checkThemeFolder(spec, entry.first);
            const QJsonObject theme = themeFromSpec(spec, entry.first, entry.second);
            const QString id = strOf(theme, "id");
            if (gThemes.contains(id)) continue;
            gThemes.insert(id, theme);
            ids.append(id);
        } catch (const Fail &) {
            continue;
        }
    }
    gThemeIds = ids;
    return ids;
}

static QString userThemesDir() {
    QString base = qEnvironmentVariable("SABYOS_USER_THEMES");
    if (base.isEmpty()) base = homeDir() + "/.local/share/sabyos/themes";
    return base;
}

static void writeThemeJson(const QString &path, const QJsonObject &spec) {
    QByteArray out = QJsonDocument(spec).toJson(QJsonDocument::Indented);
    if (!out.endsWith('\n')) out += '\n';
    writeText(path, QString::fromUtf8(out));
}

static QJsonObject copyThemeFiles(const QString &srcDir, const QString &dstDir, const QJsonObject &spec) {
    checkThemeFolder(spec, srcDir);
    QDir().mkpath(dstDir);
    QStringList names;
    QList<QJsonValue> entries = {spec.value("wallpaper"), spec.value("preview")};
    const QJsonObject sounds = objOf(spec, "sounds");
    for (auto it = sounds.constBegin(); it != sounds.constEnd(); ++it) entries.append(it.value());
    for (const QJsonValue &e : entries) {
        if (!e.isObject()) continue;
        const QString file = e.toObject().value("file").toString();
        if (!names.contains(file)) names.append(file);
    }
    for (const QString &name : names) {
        copyFile(srcDir + "/" + name, dstDir + "/" + name);
        ::chmod(QFile::encodeName(dstDir + "/" + name).constData(), 0644);
    }
    writeThemeJson(dstDir + "/theme.json", spec);
    return spec;
}

static void chmodTree644(const QString &dir) {
    ::chmod(QFile::encodeName(dir).constData(), 0755);
    for (const QString &name : sortedEntries(dir)) {
        const QString p = dir + "/" + name;
        if (isDir(p) && !isSymlink(p)) chmodTree644(p);
        else ::chmod(QFile::encodeName(p).constData(), 0644);
    }
}

static QString installThemeDir(const QString &srcDir0, bool system = true) {
    if (srcDir0.isEmpty()) throw Fail("Usage: sabyos-theme install <theme-folder>");
    if (system && !isRoot())
        throw Fail("Installing a theme for all users needs administrator rights. Run it with sudo, or use: sabyos-theme install-user <folder>");
    const QString srcDir = QFileInfo(srcDir0).absoluteFilePath();
    if (!isFile(srcDir + "/theme.json"))
        throw Fail("theme.json was not found in " + srcDir);
    QJsonObject spec;
    try {
        QString raw;
        readText(srcDir + "/theme.json", &raw);
        QJsonParseError err;
        const QJsonDocument doc = QJsonDocument::fromJson(raw.toUtf8(), &err);
        if (err.error != QJsonParseError::NoError) throw Fail("bad JSON");
        spec = normalizeThemeSpec(doc.isObject() ? QJsonValue(doc.object()) : QJsonValue());
        checkThemeFolder(spec, srcDir);
    } catch (const Fail &f) {
        throw Fail("Bad theme: " + f.message);
    }
    const QString tid = strOf(spec, "id");
    if (system) {
        const QString dst = rootPath(THEME_DIR_SYSTEM + "/" + tid);
        removeTree(dst);
        QDir().mkpath(dst);
        copyThemeFiles(srcDir, dst, spec);
        chmodTree644(dst);
        reloadCustomThemes();
        ensureGenerated(tid);
        logMsg("Theme \"" + strOf(spec, "name") + "\" (" + tid +
               ") is installed for all users. Apply it with: sabyos-theme apply " + tid);
    } else {
        const QString dst = userThemesDir() + "/" + tid;
        removeTree(dst);
        QDir().mkpath(dst);
        copyThemeFiles(srcDir, dst, spec);
        chmodTree644(dst);
        reloadCustomThemes();
        logMsg("Theme \"" + strOf(spec, "name") + "\" (" + tid +
               ") is saved in your account. Apply it with: sabyos-theme user-apply " + tid);
    }
    return tid;
}

static QByteArray httpGet(const QString &url, qint64 limit, const QString &label = QString()) {
    QNetworkAccessManager nam;
    QNetworkRequest req{QUrl(url)};
    req.setHeader(QNetworkRequest::UserAgentHeader, "sabyOS-Theme/1.0");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkReply *reply = nam.get(req);
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QObject::connect(&timer, &QTimer::timeout, reply, &QNetworkReply::abort);
    timer.start(40000);
    loop.exec();
    const QByteArray data = reply->readAll();
    const bool hadError = reply->error() != QNetworkReply::NoError;
    const QString errStr = reply->errorString();
    reply->deleteLater();
    if (hadError) {
        const QString msg = label.isEmpty() ? "Could not download the theme: " + errStr
                                            : "Could not download " + label + ": " + errStr;
        throw Fail(msg);
    }
    if (data.size() > limit) throw Fail("The theme file is too large: " + url);
    return data;
}

static QString urlQuotePath(const QString &name) {
    QByteArray out;
    for (const QChar c : name) {
        const ushort u = c.unicode();
        if ((u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z') || (u >= '0' && u <= '9') ||
            u == '-' || u == '_' || u == '.' || u == '~') {
            out.append((char)u);
        } else {
            const QByteArray utf = QString(c).toUtf8();
            for (char ch : utf) out.append(QString("%%1").arg((quint8)ch, 2, 16, QChar('0')).toLatin1());
        }
    }
    return QString::fromLatin1(out);
}

static QString importThemeUrl(const QString &url0, const QString &sha0, bool system = true) {
    if (system && !isRoot())
        throw Fail("Installing a theme needs administrator rights. Run it with sudo.");
    const QString url = url0.trimmed();
    if (!url.startsWith("https://")) throw Fail("The theme URL must use https://");
    const QString sha = sha0.trimmed().toLower();
    if (!sha.isEmpty() && !QRegularExpression("^[0-9a-f]{64}$").match(sha).hasMatch())
        throw Fail("Bad SHA-256 value");
    const QString tmp = QDir::tempPath() + "/sabyos-theme-url-" + QString::number(::getpid()) + "-" +
                        QString::number(QDateTime::currentMSecsSinceEpoch());
    QDir().mkpath(tmp);
    try {
        const QByteArray raw = httpGet(url, 512 * 1024);
        if (!sha.isEmpty() && sha256Bytes(raw) != sha)
            throw Fail("The theme manifest checksum does not match. The theme was not installed.");
        QJsonParseError err;
        const QJsonDocument doc = QJsonDocument::fromJson(raw, &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject())
            throw Fail("Bad theme manifest: invalid JSON");
        QJsonObject spec;
        try {
            spec = normalizeThemeSpec(QJsonValue(doc.object()));
        } catch (const Fail &f) {
            throw Fail("Bad theme manifest: " + f.message);
        }
        const QString base = url.left(url.lastIndexOf('/') + 1);
        writeThemeJson(tmp + "/theme.json", spec);
        QList<QPair<QJsonObject, qint64>> entries;
        if (spec.value("wallpaper").isObject())
            entries.append({spec.value("wallpaper").toObject(), MAX_WALLPAPER});
        if (spec.value("preview").isObject())
            entries.append({spec.value("preview").toObject(), MAX_PREVIEW});
        const QJsonObject sounds = objOf(spec, "sounds");
        for (auto it = sounds.constBegin(); it != sounds.constEnd(); ++it) {
            if (it.value().isObject()) entries.append({it.value().toObject(), MAX_SOUND});
        }
        for (const auto &e : entries) {
            const QString file = e.first.value("file").toString();
            const QString fileUrl = base + urlQuotePath(file);
            const QByteArray data = httpGet(fileUrl, e.second, file);
            const QString wantSha = e.first.value("sha256").toString();
            if (!wantSha.isEmpty() && sha256Bytes(data) != wantSha)
                throw Fail("Checksum mismatch for " + file + ". The theme was not installed.");
            writeBytes(tmp + "/" + file, data);
        }
        const QString tid = installThemeDir(tmp, system);
        removeTree(tmp);
        return tid;
    } catch (...) {
        removeTree(tmp);
        throw;
    }
}

// ---------------------------------------------------------------------------
// ZIP helpers (store writer + central-directory reader; extract via unzip/7z)
// ---------------------------------------------------------------------------
static void appendLe16(QByteArray &b, quint16 v) {
    b.append((char)(v & 0xff));
    b.append((char)((v >> 8) & 0xff));
}
static void appendLe32(QByteArray &b, quint32 v) {
    b.append((char)(v & 0xff));
    b.append((char)((v >> 8) & 0xff));
    b.append((char)((v >> 16) & 0xff));
    b.append((char)((v >> 24) & 0xff));
}
static quint16 readLe16(const QByteArray &b, int off) {
    if (off + 2 > b.size()) return 0;
    return (quint16)((quint8)b.at(off) | ((quint16)(quint8)b.at(off + 1) << 8));
}
static quint32 readLe32(const QByteArray &b, int off) {
    if (off + 4 > b.size()) return 0;
    return (quint32)(quint8)b.at(off) | ((quint32)(quint8)b.at(off + 1) << 8) |
           ((quint32)(quint8)b.at(off + 2) << 16) | ((quint32)(quint8)b.at(off + 3) << 24);
}

static bool writeZipStored(const QString &outPath, const QList<QPair<QString, QString>> &files) {
    QByteArray zip;
    QByteArray central;
    struct Entry { QString name; quint32 crc; quint32 size; quint32 offset; };
    QList<Entry> entries;
    for (const auto &f : files) {
        QByteArray data;
        if (!readBytes(f.second, &data)) return false;
        const QByteArray name = f.first.toUtf8();
        const quint32 offset = (quint32)zip.size();
        const quint32 crc = crc32Bytes(data);
        appendLe32(zip, 0x04034b50);
        appendLe16(zip, 20);
        appendLe16(zip, 0x0800);
        appendLe16(zip, 0);
        appendLe16(zip, 0);
        appendLe16(zip, 0);
        appendLe32(zip, crc);
        appendLe32(zip, (quint32)data.size());
        appendLe32(zip, (quint32)data.size());
        appendLe16(zip, (quint16)name.size());
        appendLe16(zip, 0);
        zip += name;
        zip += data;
        entries.append({f.first, crc, (quint32)data.size(), offset});
    }
    const quint32 centralStart = (quint32)zip.size();
    for (const Entry &e : entries) {
        const QByteArray name = e.name.toUtf8();
        appendLe32(central, 0x02014b50);
        appendLe16(central, 20);
        appendLe16(central, 20);
        appendLe16(central, 0x0800);
        appendLe16(central, 0);
        appendLe16(central, 0);
        appendLe16(central, 0);
        appendLe32(central, e.crc);
        appendLe32(central, e.size);
        appendLe32(central, e.size);
        appendLe16(central, (quint16)name.size());
        appendLe16(central, 0);
        appendLe16(central, 0);
        appendLe16(central, 0);
        appendLe16(central, 0);
        appendLe32(central, 0);
        appendLe32(central, e.offset);
        central += name;
    }
    QByteArray all = zip + central;
    appendLe32(all, 0x06054b50);
    appendLe16(all, 0);
    appendLe16(all, 0);
    appendLe16(all, (quint16)entries.size());
    appendLe16(all, (quint16)entries.size());
    appendLe32(all, (quint32)central.size());
    appendLe32(all, centralStart);
    appendLe16(all, 0);
    return writeBytes(outPath, all);
}

static bool extractZipEntry(const QString &zipPath, const QString &name, QByteArray *out) {
    QString tool = whichExe("unzip");
    if (!tool.isEmpty()) {
        QProcess p;
        p.start(tool, {"-p", zipPath, name});
        if (p.waitForFinished(30000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) {
            *out = p.readAllStandardOutput();
            return true;
        }
    }
    tool = whichExe("7z");
    if (tool.isEmpty()) tool = whichExe("7za");
    if (!tool.isEmpty()) {
        QProcess p;
        p.start(tool, {"x", "-so", "-y", zipPath, name});
        if (p.waitForFinished(30000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) {
            *out = p.readAllStandardOutput();
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// CLI commands
// ---------------------------------------------------------------------------
static QString titleCase(const QString &s) {
    QString out = s;
    bool start = true;
    for (int i = 0; i < out.size(); ++i) {
        if (out.at(i) == ' ') { start = true; continue; }
        out[i] = start ? out.at(i).toUpper() : out.at(i).toLower();
        start = false;
    }
    return out;
}

static int cliNew(const QStringList &argv) {
    if (argv.isEmpty() || argv.first().startsWith('-'))
        throw Fail("Usage: sabyos-theme new <id> --name NAME [--base saby-green|dex-pink] [--accent #rrggbb] [--background #rrggbb] [--text #rrggbb] [--panel #rrggbb] [--wallpaper FILE] [--startup FILE] [--shutdown FILE] [--preview FILE] [--description TEXT] [--author NAME] [--install]");
    const QString tid = argv.first().trimmed().toLower();
    QMap<QString, QString> opts;
    opts.insert("base", "saby-green");
    bool install = false;
    const QStringList flags = {"--name", "--accent", "--background", "--text", "--panel", "--wallpaper",
                               "--startup", "--shutdown", "--preview", "--description", "--author",
                               "--base", "--version"};
    int i = 1;
    while (i < argv.size()) {
        const QString a = argv.at(i);
        if (a == "--install") { install = true; ++i; continue; }
        if (flags.contains(a)) {
            if (i + 1 >= argv.size()) throw Fail("Missing value for " + a);
            opts.insert(a.mid(2), argv.at(i + 1));
            i += 2;
            continue;
        }
        throw Fail("Unknown option: " + a);
    }
    QJsonObject spec;
    spec.insert("id", tid);
    QString name = opts.value("name");
    if (name.isEmpty()) name = titleCase(QString(tid).replace('-', ' ').replace('_', ' '));
    spec.insert("name", name);
    spec.insert("base", opts.value("base", "saby-green"));
    spec.insert("description", opts.value("description", "A custom sabyOS theme."));
    spec.insert("author", opts.value("author", ""));
    spec.insert("version", opts.value("version", "1.0"));
    spec.insert("colors", QJsonObject());
    if (!opts.value("accent").isEmpty()) spec.insert("accent", opts.value("accent"));
    if (!opts.value("background").isEmpty()) spec.insert("background", opts.value("background"));
    if (!opts.value("text").isEmpty()) spec.insert("text", opts.value("text"));
    if (!opts.value("panel").isEmpty()) spec.insert("panel_bg", opts.value("panel"));
    const QString tmp = QDir::tempPath() + "/sabyos-theme-new-" + QString::number(::getpid()) + "-" +
                        QString::number(QDateTime::currentMSecsSinceEpoch());
    QDir().mkpath(tmp);
    try {
        auto addFile = [&](const QString &path, const QString &kind, const QStringList &exts) -> QJsonValue {
            if (path.isEmpty()) return QJsonValue();
            if (!isFile(path)) throw Fail("File not found: " + path);
            QString base = QFileInfo(path).fileName();
            base.replace(QRegularExpression("[^A-Za-z0-9._-]+"), "-");
            while (base.startsWith('.') || base.startsWith('-')) base.remove(0, 1);
            while (base.endsWith('.') || base.endsWith('-')) base.chop(1);
            if (base.isEmpty()) base = kind + exts.first();
            const int dot = base.lastIndexOf('.');
            const QString ext = dot >= 0 ? base.mid(dot).toLower() : QString();
            if (!exts.contains(ext))
                throw Fail(kind + " file must end with " + exts.join(" or "));
            copyFile(path, tmp + "/" + base);
            ::chmod(QFile::encodeName(tmp + "/" + base).constData(), 0644);
            QJsonObject o;
            o.insert("file", base);
            o.insert("sha256", sha256File(tmp + "/" + base));
            return o;
        };
        const QJsonValue wp = addFile(opts.value("wallpaper"), "wallpaper", WALLPAPER_EXT);
        const QJsonValue pv = addFile(opts.value("preview"), "preview", PREVIEW_EXT);
        if (wp.isObject()) spec.insert("wallpaper", wp);
        if (pv.isObject()) spec.insert("preview", pv);
        QJsonObject snd;
        for (const QString &key : QStringList{"startup", "shutdown"}) {
            const QJsonValue entry = addFile(opts.value(key), "sound", SOUND_EXT);
            if (entry.isObject()) snd.insert(key, entry);
        }
        if (!snd.isEmpty()) spec.insert("sounds", snd);
        QJsonObject clean;
        try {
            clean = normalizeThemeSpec(spec);
        } catch (const Fail &f) {
            throw Fail("Bad theme: " + f.message);
        }
        writeThemeJson(tmp + "/theme.json", clean);
        if (install) {
            installThemeDir(tmp, true);
            removeTree(tmp);
            return 0;
        }
        const QString dst = userThemesDir() + "/" + strOf(clean, "id");
        removeTree(dst);
        QDir().mkpath(dst);
        copyThemeFiles(tmp, dst, clean);
        reloadCustomThemes();
        logMsg("Theme \"" + strOf(clean, "name") + "\" (" + strOf(clean, "id") +
               ") is saved in your account. Apply it with: sabyos-theme user-apply " + strOf(clean, "id"));
        removeTree(tmp);
        return 0;
    } catch (...) {
        removeTree(tmp);
        throw;
    }
}

static void cliImport(const QStringList &argv) {
    if (argv.isEmpty())
        throw Fail("Usage: sabyos-theme import <file.sabytheme|theme.json> [--user]");
    const QString src = argv.first();
    const bool system = !argv.mid(1).contains("--user");
    if (system && !isRoot())
        throw Fail("Installing a theme needs administrator rights. Run it with sudo, or add --user to install it for your account only.");
    if (isDir(src)) {
        installThemeDir(src, system);
        return;
    }
    const QString low = src.toLower();
    if (low.endsWith(".sabytheme") || low.endsWith(".zip")) {
        QByteArray zipData;
        if (!readBytes(src, &zipData)) throw Fail("This is not a valid .sabytheme file.");
        // Locate EOCD.
        int eocd = -1;
        const int minOff = (int)std::max<qsizetype>(0, zipData.size() - 65557);
        for (int i = (int)zipData.size() - 22; i >= minOff; --i) {
            if (readLe32(zipData, i) == 0x06054b50u) { eocd = i; break; }
        }
        if (eocd < 0) throw Fail("This is not a valid .sabytheme file.");
        const quint16 count = readLe16(zipData, eocd + 10);
        const quint32 cdOff = readLe32(zipData, eocd + 16);
        const QString tmp = QDir::tempPath() + "/sabyos-theme-import-" + QString::number(::getpid()) + "-" +
                            QString::number(QDateTime::currentMSecsSinceEpoch());
        QDir().mkpath(tmp);
        try {
            int pos = (int)cdOff;
            quint64 total = 0;
            for (quint16 n = 0; n < count; ++n) {
                if (pos + 46 > zipData.size() || readLe32(zipData, pos) != 0x02014b50u)
                    throw Fail("This is not a valid .sabytheme file.");
                const quint32 uncompSize = readLe32(zipData, pos + 24);
                const quint16 nameLen = readLe16(zipData, pos + 28);
                const quint16 extraLen = readLe16(zipData, pos + 30);
                const quint16 commentLen = readLe16(zipData, pos + 32);
                if (pos + 46 + nameLen > zipData.size())
                    throw Fail("This is not a valid .sabytheme file.");
                const QString name = QString::fromUtf8(zipData.mid(pos + 46, nameLen));
                pos += 46 + nameLen + extraLen + commentLen;
                if (name.endsWith('/')) continue;
                if (name.isEmpty() || name == "." || name == ".." || name.contains('/') ||
                    name.contains('\\') || name.startsWith('.'))
                    throw Fail("Bad file in the theme package: " + name);
                if (uncompSize > 30u * 1024u * 1024u || total + uncompSize > 45u * 1024u * 1024u)
                    throw Fail("The theme package is too large.");
                total += uncompSize;
                QByteArray data;
                if (!extractZipEntry(src, name, &data))
                    throw Fail("Could not read " + name + " from the theme package.");
                if ((quint64)data.size() > 30u * 1024u * 1024u || data.size() > 45u * 1024u * 1024u)
                    throw Fail("The theme package is too large.");
                writeBytes(tmp + "/" + name, data);
            }
            if (!isFile(tmp + "/theme.json"))
                throw Fail("The theme package has no theme.json.");
            const QString tid = installThemeDir(tmp, system);
            Q_UNUSED(tid);
            removeTree(tmp);
            return;
        } catch (...) {
            removeTree(tmp);
            throw;
        }
    }
    if (QFileInfo(src).fileName() == "theme.json" && isFile(src)) {
        installThemeDir(QFileInfo(src).absolutePath(), system);
        return;
    }
    throw Fail("Use a .sabytheme file, a theme.json file or a theme folder.");
}

static int cliExport(const QStringList &argv) {
    if (argv.isEmpty()) throw Fail("Usage: sabyos-theme export <id> [file.sabytheme]");
    const QString tid = normalizeId(argv.first());
    const QJsonObject theme = themeInfo(tid);
    if (!theme.value("custom").toBool())
        throw Fail(tid + " is a built-in theme. Only custom themes can be exported.");
    QString folder = strOf(theme, "theme_dir");
    if (folder.isEmpty()) folder = rootPath(strOf(theme, "theme_dir_rel"));
    QString raw;
    if (!readText(folder + "/theme.json", &raw)) throw Fail("theme.json was not found in " + folder);
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(raw.toUtf8(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        throw Fail("theme.json is not valid");
    const QJsonObject spec = doc.object();
    QString out = argv.size() > 1 ? argv.at(1) : tid + ".sabytheme";
    if (!out.endsWith(".sabytheme")) out += ".sabytheme";
    QStringList names;
    QList<QJsonValue> entries = {spec.value("wallpaper"), spec.value("preview")};
    const QJsonObject sounds = objOf(spec, "sounds");
    for (auto it = sounds.constBegin(); it != sounds.constEnd(); ++it) entries.append(it.value());
    for (const QJsonValue &e : entries) {
        if (!e.isObject()) continue;
        const QString file = e.toObject().value("file").toString();
        if (!names.contains(file)) names.append(file);
    }
    QList<QPair<QString, QString>> files;
    files.append({"theme.json", folder + "/theme.json"});
    for (const QString &name : names) files.append({name, folder + "/" + name});
    if (!writeZipStored(out, files)) throw Fail("Could not write " + out);
    logMsg("Saved " + out);
    return 0;
}

static int cliRemove(const QStringList &argv) {
    if (argv.isEmpty()) throw Fail("Usage: sabyos-theme remove <id>");
    const QString tid = normalizeId(argv.first());
    if (!gThemes.contains(tid) || !gThemes.value(tid).value("custom").toBool())
        throw Fail("Only custom themes can be removed.");
    const QJsonObject theme = gThemes.value(tid);
    const bool system = theme.value("system").toBool();
    if (system && !isRoot())
        throw Fail("Removing a system theme needs administrator rights. Run it with sudo.");
    if (currentId() == tid)
        throw Fail("Theme " + tid + " is active. Apply another theme first, then remove it.");
    const QString folder = strOf(theme, "theme_dir");
    if (!folder.isEmpty() && isDir(folder)) removeTree(folder);
    if (system) {
        const QString schemes = rootPath("usr/share/color-schemes");
        if (isDir(schemes))
            for (const QString &fn : sortedEntries(schemes))
                if (fn.startsWith("SabyCustom-" + tid + "-")) QFile::remove(schemes + "/" + fn);
        const QString dt = rootPath("usr/share/plasma/desktoptheme");
        if (isDir(dt))
            for (const QString &fn : sortedEntries(dt))
                if (fn.startsWith("saby-custom-" + tid + "-")) removeTree(dt + "/" + fn);
    }
    reloadCustomThemes();
    logMsg("Removed theme " + tid + ".");
    return 0;
}

static void cliList() {
    for (const QString &tid : gThemeIds) {
        const QJsonObject theme = gThemes.value(tid);
        QString kind;
        if (BASE_IDS.contains(tid)) kind = "built-in";
        else if (theme.value("system").toBool()) kind = "custom";
        else kind = "custom (user)";
        QString name = strOf(theme, "name").left(20);
        QString line = tid.left(28).leftJustified(28, ' ');
        line = line + " " + name.leftJustified(20, ' ') + " " + kind;
        logMsg(line);
    }
}

int main(int argc, char **argv) {
    QStringList args;
    for (int i = 0; i < argc; ++i) args.append(QString::fromLocal8Bit(argv[i]));
    loadBuiltins();
    reloadCustomThemes();
    try {
        if (args.size() < 2) {
            logMsg(QString::fromUtf8(kDoc).trimmed());
            return 2;
        }
        const QString cmd = args.at(1);
        const QString arg = args.size() > 2 ? args.at(2) : QString();
        if (cmd == "status") {
            logMsg(currentId());
        } else if (cmd == "list") {
            cliList();
        } else if (cmd == "system-apply") {
            systemApply(arg);
        } else if (cmd == "apply") {
            systemApply(arg);
            if (!qEnvironmentVariable("DISPLAY").isEmpty() ||
                !qEnvironmentVariable("WAYLAND_DISPLAY").isEmpty()) {
                try { refreshDesktop(arg); } catch (...) {}
            }
        } else if (cmd == "generate") {
            ensureGenerated(normalizeId(arg));
        } else if (cmd == "generate-all") {
            generateAll();
        } else if (cmd == "ensure") {
            systemApply(currentId(), true, false);
        } else if (cmd == "user-apply") {
            const QString tid = arg.isEmpty() ? currentId() : normalizeId(arg);
            const QJsonObject theme = themeInfo(tid);
            applyUserFiles(homeDir(), theme, tid, (int)::getuid(), (int)::getgid());
            applyWineTheme(theme);
            logMsg("Theme for " + homeDir() + ": " + strOf(theme, "name"));
        } else if (cmd == "refresh") {
            refreshDesktop(arg);
        } else if (cmd == "new") {
            return cliNew(args.mid(2));
        } else if (cmd == "install") {
            installThemeDir(arg, true);
        } else if (cmd == "install-user") {
            installThemeDir(arg, false);
        } else if (cmd == "import") {
            cliImport(args.mid(2));
        } else if (cmd == "import-url") {
            importThemeUrl(arg, args.size() > 3 ? args.at(3) : QString(), true);
        } else if (cmd == "export") {
            return cliExport(args.mid(2));
        } else if (cmd == "remove") {
            return cliRemove(args.mid(2));
        } else if (cmd == "name" || cmd == "label") {
            logMsg(strOf(themeInfo(arg), "name"));
        } else {
            logMsg(QString::fromUtf8(kDoc).trimmed());
            return 2;
        }
        return 0;
    } catch (const Fail &f) {
        fputs((f.message + "\n").toLocal8Bit().constData(), stderr);
        return 1;
    }
}

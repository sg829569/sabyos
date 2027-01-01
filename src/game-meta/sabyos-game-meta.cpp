// sabyOS Game Meta bridge (C++17 / Qt5 Core+Gui + Xlib, no Python).
//
// FNF "fourth wall" mods (for example Myths of Yamaha for FNF Codename
// Engine) call Windows API functions through their NDLLs to move the game
// window, change the wallpaper, hide the taskbar, hide the desktop icons and
// hide all other open windows. This bridge reads the state file written by
// sabyos-meta-agent.exe (which runs in the same Wine prefix as the game) and
// does the matching action on the desktop:
//
//   wallpaper=...   show that image on the X root window (and in PCManFM
//                   when the desktop icons are visible)
//   taskbar=0|1     unmap / map the lxpanel windows
//   icons=0|1       unmap / map the PCManFM desktop window
//   windows=0|1     iconify / restore all other normal windows
//   quit            cleanup and exit
//
// On exit (SIGTERM from the runner, or state-dir/quit) it restores the panel,
// the desktop icons, the other windows and the original wallpaper.
//
// Usage: sabyos-game-meta --state-dir DIR --prefix WINEPREFIX
//                         [--title-hint NAME] [--poll SECONDS]
#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QHash>
#include <QtCore/QSet>
#include <QtCore/QProcess>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtGui/QColor>
#include <QtGui/QImage>
#include <QtGui/QPainter>

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

static void logMsg(const QString &msg) {
    QByteArray b = (QStringLiteral("sabyos-game-meta: ") + msg + QLatin1Char('\n')).toUtf8();
    std::fwrite(b.constData(), 1, (size_t)b.size(), stdout);
    std::fflush(stdout);
}

// ---------------------------------------------------------------- helpers

struct Rgb { int r = 0, g = 0, b = 0; };

static Rgb themeBg() {
    QString name = QString::fromLocal8Bit(qgetenv("SABYOS_META_BG")).trimmed();
    if (name.isEmpty()) {
        QFile f(QStringLiteral("/etc/sabyos/theme"));
        if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
            name = QString::fromUtf8(f.readLine()).trimmed();
        } else {
            name = QStringLiteral("saby-green");
        }
    }
    if (name == QLatin1String("dex-pink"))
        return Rgb{0x2A, 0x0A, 0x1F};
    return Rgb{0x0B, 0x17, 0x11};
}

static QStringList titleTokens(const QString &hint) {
    QStringList out;
    if (hint.isEmpty()) return out;
    QString s = hint;
    s.replace(QLatin1Char('\\'), QLatin1Char('/'));
    const int slash = s.lastIndexOf(QLatin1Char('/'));
    QString base = slash >= 0 ? s.mid(slash + 1) : s;
    base = base.trimmed().toLower();
    const int dot = base.lastIndexOf(QLatin1Char('.'));
    QString stem = dot > 0 ? base.left(dot) : base;
    for (const QString &h : QStringList{base, stem}) {
        if (h.size() >= 3 && !out.contains(h)) out.append(h);
    }
    QString cur;
    auto flush = [&]() {
        if (cur.size() >= 3 && !out.contains(cur)) out.append(cur);
        cur.clear();
    };
    for (const QChar c : stem) {
        if (c.isLetterOrNumber() && c.unicode() < 128) cur += c;
        else flush();
    }
    flush();
    return out;
}

static QString resolveCi(const QString &path, int maxDepth = 20) {
    const QStringList parts = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    QString cur = QStringLiteral("/");
    int n = 0;
    for (const QString &part : parts) {
        if (n++ >= maxDepth) break;
        const QString cand = cur.endsWith(QLatin1Char('/')) ? cur + part : cur + QLatin1Char('/') + part;
        QFileInfo fi(cand);
        if (fi.exists() || fi.isSymLink()) {
            cur = cand;
            continue;
        }
        QDir dir(cur);
        const QStringList entries = dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::System |
                                                  QDir::NoDotAndDotDot);
        QString match;
        const QString low = part.toLower();
        for (const QString &e : entries) {
            if (e.toLower() == low) { match = e; break; }
        }
        if (match.isEmpty()) return QString();
        cur = cur.endsWith(QLatin1Char('/')) ? cur + match : cur + QLatin1Char('/') + match;
    }
    return QFileInfo(cur).isFile() ? cur : QString();
}

static QString windowsPathToLinux(const QString &winPath, const QString &prefix) {
    if (winPath.isEmpty()) return QString();
    QString p = winPath.trimmed();
    while (p.startsWith(QLatin1Char('"'))) p.remove(0, 1);
    while (p.endsWith(QLatin1Char('"'))) p.chop(1);
    p.replace(QLatin1Char('\\'), QLatin1Char('/'));
    if (p.isEmpty()) return QString();
    QString path;
    if (p.size() >= 3 && p.at(1) == QLatin1Char(':') && p.at(2) == QLatin1Char('/') &&
        p.at(0).isLetter()) {
        const QChar drive = p.at(0).toLower();
        const QString rest = p.mid(3);
        if (drive == QLatin1Char('z')) {
            path = QStringLiteral("/") + rest;
        } else {
            const QString link = prefix + QStringLiteral("/dosdevices/") + drive + QLatin1Char(':');
            QString base;
            QFileInfo li(link);
            if (li.exists() || li.isSymLink()) {
                char *rp = realpath(link.toLocal8Bit().constData(), nullptr);
                if (rp) {
                    base = QString::fromLocal8Bit(rp);
                    free(rp);
                }
            }
            if (base.isEmpty() && drive == QLatin1Char('c'))
                base = prefix + QStringLiteral("/drive_c");
            if (base.isEmpty()) return QString();
            path = base + QLatin1Char('/') + rest;
        }
    } else if (p.startsWith(QLatin1Char('/'))) {
        path = p;
    } else {
        return QString();
    }
    path = QDir::cleanPath(path);
    if (QFileInfo(path).isFile()) return path;
    return resolveCi(path);
}

struct MetaState {
    QString wallpaper;
    int taskbar = 1;
    int icons = 1;
    int windows = 1;
    int seq = 0;
};

static std::optional<MetaState> parseState(const QString &text) {
    MetaState data;
    int seen = 0;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (QString line : lines) {
        if (line.endsWith(QLatin1Char('\r'))) line.chop(1);
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq < 0) continue;
        const QString k = line.left(eq).trimmed();
        const QString v = line.mid(eq + 1).trimmed();
        if (k == QLatin1String("wallpaper")) {
            data.wallpaper = v;
            seen |= 1;
        } else if (k == QLatin1String("taskbar") || k == QLatin1String("icons") ||
                   k == QLatin1String("windows")) {
            bool ok = false;
            const int n = v.toInt(&ok);
            if (!ok) return std::nullopt;
            const int val = n != 0 ? 1 : 0;
            if (k == QLatin1String("taskbar")) data.taskbar = val;
            else if (k == QLatin1String("icons")) data.icons = val;
            else data.windows = val;
            seen |= 2;
        } else if (k == QLatin1String("seq")) {
            bool ok = false;
            const int n = v.toInt(&ok);
            data.seq = ok ? n : 0;
        }
    }
    if (seen != 3) return std::nullopt;
    return data;
}

// ---------------------------------------------------------------- X11 backend

static const char *ATOM_NAMES[] = {
    "_NET_CLIENT_LIST", "_NET_CLIENT_LIST_STACKING", "_NET_ACTIVE_WINDOW", "_NET_WM_NAME",
    "UTF8_STRING", "_NET_WM_PID", "_NET_WM_WINDOW_TYPE", "_NET_WM_STATE", "WM_STATE",
    "_NET_WM_STATE_HIDDEN", "_XROOTPMAP_ID", "ESETROOT_PMAP_ID",
    "_NET_WM_WINDOW_TYPE_DESKTOP", "_NET_WM_WINDOW_TYPE_DOCK", "_NET_WM_WINDOW_TYPE_TOOLBAR",
    "_NET_WM_WINDOW_TYPE_MENU", "_NET_WM_WINDOW_TYPE_DROPDOWN_MENU",
    "_NET_WM_WINDOW_TYPE_POPUP_MENU", "_NET_WM_WINDOW_TYPE_TOOLTIP",
    "_NET_WM_WINDOW_TYPE_NOTIFICATION", "_NET_WM_WINDOW_TYPE_COMBO",
    "_NET_WM_WINDOW_TYPE_DND", "_NET_WM_WINDOW_TYPE_SPLASH", "_NET_WM_STATE_SKIP_TASKBAR",
    "_NET_WM_STATE_SKIP_PAGER", "PIXMAP"};

static const QStringList SHELL_TITLES = {QStringLiteral("sabyos taskbar"),
                                         QStringLiteral("program manager"),
                                         QStringLiteral("sabyos meta window")};
static const QStringList SHELL_CLASSES = {QStringLiteral("shell_traywnd"),
                                          QStringLiteral("progman"),
                                          QStringLiteral("shelldll_defview"),
                                          QStringLiteral("syslistview32"),
                                          QStringLiteral("sabyosmetawindow")};
static const QStringList EXCLUDE_TYPES = {
    QStringLiteral("_NET_WM_WINDOW_TYPE_DESKTOP"), QStringLiteral("_NET_WM_WINDOW_TYPE_DOCK"),
    QStringLiteral("_NET_WM_WINDOW_TYPE_TOOLBAR"), QStringLiteral("_NET_WM_WINDOW_TYPE_MENU"),
    QStringLiteral("_NET_WM_WINDOW_TYPE_DROPDOWN_MENU"),
    QStringLiteral("_NET_WM_WINDOW_TYPE_POPUP_MENU"), QStringLiteral("_NET_WM_WINDOW_TYPE_TOOLTIP"),
    QStringLiteral("_NET_WM_WINDOW_TYPE_NOTIFICATION"), QStringLiteral("_NET_WM_WINDOW_TYPE_COMBO"),
    QStringLiteral("_NET_WM_WINDOW_TYPE_DND"), QStringLiteral("_NET_WM_WINDOW_TYPE_SPLASH")};
static const QStringList EXCLUDE_STATES = {QStringLiteral("_NET_WM_STATE_SKIP_TASKBAR"),
                                           QStringLiteral("_NET_WM_STATE_SKIP_PAGER")};

static int onXError(Display *, XErrorEvent *) { return 0; }

struct WindowInfo {
    unsigned long id = 0;
    QString title;
    QString res_name;
    QString res_class;
    long pid = 0;
    QStringList types;
    QStringList states;
    bool mapped = false;
    bool override_redirect = false;
    int width = 0;
    int height = 0;
};

class X11Backend {
public:
    Display *dpy = nullptr;
    int screen = 0;
    Window root = 0;
    Visual *visual = nullptr;
    int depth = 0;
    GC gc = nullptr;
    Colormap colormap = 0;
    int width = 0;
    int height = 0;
    QHash<QString, Atom> atoms;
    Rgb origBg;
    QString pcmanfmConf;
    bool hasOrigConf = false;
    QString origConf;
    QPair<QString, QString> origPcmanfm;
    bool pcmanfmModified = false;
    QVector<unsigned long> rootPixmaps;
    bool rootPixmapActive = false;
    QString modWallpaper;

    X11Backend() {
        XSetErrorHandler(onXError);
        dpy = XOpenDisplay(nullptr);
        if (!dpy) throw std::runtime_error("cannot open X display");
        screen = DefaultScreen(dpy);
        root = RootWindow(dpy, screen);
        visual = DefaultVisual(dpy, screen);
        depth = DefaultDepth(dpy, screen);
        gc = DefaultGC(dpy, screen);
        colormap = DefaultColormap(dpy, screen);
        width = DisplayWidth(dpy, screen);
        height = DisplayHeight(dpy, screen);
        for (const char *n : ATOM_NAMES) atoms.insert(QString::fromLatin1(n), XInternAtom(dpy, n, False));
        origBg = themeBg();
        pcmanfmConf = QDir::homePath() + QStringLiteral("/.config/pcmanfm/LXDE/pcmanfm.conf");
        hasOrigConf = readFile(pcmanfmConf, origConf);
        origPcmanfm = parsePcmanfm(origConf);
    }

    ~X11Backend() { close(); }

    void close() {
        try { restoreWallpaper(); } catch (const std::exception &e) {
            logMsg(QStringLiteral("restore wallpaper on close failed: %1").arg(e.what()));
        }
        if (dpy) { XCloseDisplay(dpy); dpy = nullptr; }
    }

    Atom atom(const QString &name) {
        auto it = atoms.find(name);
        if (it != atoms.end() && it.value()) return it.value();
        const Atom a = XInternAtom(dpy, name.toUtf8().constData(), False);
        atoms.insert(name, a);
        return a;
    }

    QString atomName(Atom a) {
        if (!a) return QString();
        char *p = XGetAtomName(dpy, a);
        if (!p) return QString();
        const QString out = QString::fromUtf8(p);
        XFree(p);
        return out;
    }

    bool getProp8(Window win, const QString &name, QByteArray *out) {
        Atom actualType = 0; int actualFormat = 0; unsigned long nitems = 0, bytesAfter = 0;
        unsigned char *data = nullptr;
        if (XGetWindowProperty(dpy, win, atom(name), 0, 65536, False, AnyPropertyType,
                               &actualType, &actualFormat, &nitems, &bytesAfter, &data) != Success ||
            !data)
            return false;
        bool ok = false;
        if (actualFormat == 8) {
            *out = QByteArray(reinterpret_cast<const char *>(data), (int)nitems);
            ok = true;
        }
        XFree(data);
        return ok;
    }

    bool getProp32(Window win, const QString &name, QVector<unsigned long> *out) {
        Atom actualType = 0; int actualFormat = 0; unsigned long nitems = 0, bytesAfter = 0;
        unsigned char *data = nullptr;
        if (XGetWindowProperty(dpy, win, atom(name), 0, 65536, False, AnyPropertyType,
                               &actualType, &actualFormat, &nitems, &bytesAfter, &data) != Success ||
            !data)
            return false;
        bool ok = false;
        if (actualFormat == 32) {
            out->clear();
            unsigned long *vals = reinterpret_cast<unsigned long *>(data);
            for (unsigned long i = 0; i < nitems; ++i) out->append(vals[i]);
            ok = true;
        }
        XFree(data);
        return ok;
    }

    bool windowExists(Window win) {
        XWindowAttributes a;
        return XGetWindowAttributes(dpy, win, &a) != 0;
    }

    QString windowTitle(Window win) {
        QByteArray raw;
        if (getProp8(win, QStringLiteral("_NET_WM_NAME"), &raw) ||
            getProp8(win, QStringLiteral("WM_NAME"), &raw)) {
            while (raw.endsWith('\0')) raw.chop(1);
            return QString::fromUtf8(raw);
        }
        return QString();
    }

    void classHint(Window win, QString *resName, QString *resClass) {
        resName->clear(); resClass->clear();
        XClassHint ch;
        if (!XGetClassHint(dpy, win, &ch)) return;
        if (ch.res_name) {
            *resName = QString::fromUtf8(ch.res_name);
            XFree(ch.res_name);
        }
        if (ch.res_class) {
            *resClass = QString::fromUtf8(ch.res_class);
            XFree(ch.res_class);
        }
    }

    std::optional<WindowInfo> windowInfo(Window win) {
        XWindowAttributes a;
        if (!XGetWindowAttributes(dpy, win, &a)) return std::nullopt;
        WindowInfo info;
        info.id = win;
        classHint(win, &info.res_name, &info.res_class);
        info.title = windowTitle(win);
        QVector<unsigned long> vals;
        if (getProp32(win, QStringLiteral("_NET_WM_WINDOW_TYPE"), &vals))
            for (unsigned long v : vals) info.types.append(atomName((Atom)v));
        if (getProp32(win, QStringLiteral("_NET_WM_STATE"), &vals))
            for (unsigned long v : vals) info.states.append(atomName((Atom)v));
        if (getProp32(win, QStringLiteral("_NET_WM_PID"), &vals) && !vals.isEmpty())
            info.pid = (long)vals[0];
        info.mapped = (a.map_state == IsViewable);
        info.override_redirect = (a.override_redirect != 0);
        info.width = a.width;
        info.height = a.height;
        return info;
    }

    QVector<Window> queryChildren(Window win) {
        Window r = 0, p = 0;
        Window *children = nullptr;
        unsigned int n = 0;
        QVector<Window> out;
        if (!XQueryTree(dpy, win, &r, &p, &children, &n)) return out;
        for (unsigned int i = 0; i < n; ++i) out.append(children[i]);
        if (children) XFree(children);
        return out;
    }

    QVector<WindowInfo> clientWindows() {
        QVector<unsigned long> ids;
        if (!getProp32(root, QStringLiteral("_NET_CLIENT_LIST_STACKING"), &ids) || ids.isEmpty())
            getProp32(root, QStringLiteral("_NET_CLIENT_LIST"), &ids);
        QVector<WindowInfo> out;
        if (!ids.isEmpty()) {
            for (unsigned long w : ids) {
                auto info = windowInfo((Window)w);
                if (info) out.append(*info);
            }
            return out;
        }
        for (Window w : queryChildren(root)) {
            XWindowAttributes a;
            if (!XGetWindowAttributes(dpy, w, &a)) continue;
            if (a.override_redirect) continue;
            auto info = windowInfo(w);
            if (info) out.append(*info);
        }
        return out;
    }

    QVector<Window> desktopCandidates() {
        QVector<Window> ids;
        QSet<unsigned long> seen;
        for (const WindowInfo &info : clientWindows()) {
            bool desktop = false;
            for (const QString &t : info.types)
                if (t.contains(QLatin1String("DESKTOP"))) { desktop = true; break; }
            if (desktop || info.res_name.toLower().contains(QLatin1String("pcmanfm")) ||
                info.res_class.toLower().contains(QLatin1String("pcmanfm"))) {
                if (!seen.contains(info.id)) { seen.insert(info.id); ids.append(info.id); }
            }
        }
        for (Window w : queryChildren(root)) {
            if (seen.contains(w)) continue;
            auto info = windowInfo(w);
            if (!info) continue;
            for (const QString &t : info->types) {
                if (t.contains(QLatin1String("DESKTOP"))) { seen.insert(w); ids.append(w); break; }
            }
        }
        return ids;
    }

    Window activeWindow() {
        QVector<unsigned long> ids;
        if (getProp32(root, QStringLiteral("_NET_ACTIVE_WINDOW"), &ids) && !ids.isEmpty())
            return (Window)ids[0];
        return 0;
    }

    bool isIconic(Window win) {
        QVector<unsigned long> vals;
        if (getProp32(win, QStringLiteral("_NET_WM_STATE"), &vals)) {
            for (unsigned long v : vals)
                if (atomName((Atom)v) == QLatin1String("_NET_WM_STATE_HIDDEN")) return true;
        }
        if (getProp32(win, QStringLiteral("WM_STATE"), &vals) && !vals.isEmpty())
            return (int)vals[0] == 3;
        return false;
    }

    static bool isShellInfo(const WindowInfo &info) {
        const QString t = info.title.trimmed().toLower();
        const QString c = (info.res_name + QLatin1Char(' ') + info.res_class).toLower();
        if (SHELL_TITLES.contains(t)) return true;
        for (const QString &k : SHELL_CLASSES)
            if (c.contains(k)) return true;
        return false;
    }

    QVector<Window> panelWindows() {
        QVector<Window> out;
        for (const WindowInfo &info : clientWindows()) {
            if (!info.mapped) continue;
            const QString cls = (info.res_class + QLatin1Char(' ') + info.res_name).toLower();
            const QString title = info.title.toLower();
            if (cls.contains(QLatin1String("lxpanel")) || title.startsWith(QLatin1String("lxpanel")))
                out.append(info.id);
        }
        return out;
    }

    QVector<Window> desktopWindows() {
        QVector<Window> out;
        for (Window w : desktopCandidates()) {
            auto info = windowInfo(w);
            if (info && info->mapped && !isShellInfo(*info)) out.append(w);
        }
        if (out.isEmpty()) {
            for (const WindowInfo &info : clientWindows()) {
                if (!info.mapped) continue;
                if (!(info.res_name + info.res_class).toLower().contains(QLatin1String("pcmanfm")))
                    continue;
                const QString title = info.title.toLower();
                if (title == QLatin1String("desktop") || title == QLatin1String("pcmanfm") ||
                    title.isEmpty() || title.contains(QLatin1String("desktop")))
                    out.append(info.id);
            }
        }
        return out;
    }

    void unmapWindow(Window win) { XUnmapWindow(dpy, win); XSync(dpy, False); }
    void mapWindow(Window win) {
        XMapWindow(dpy, win);
        XRaiseWindow(dpy, win);
        XSync(dpy, False);
    }
    void iconify(Window win) { XIconifyWindow(dpy, win, screen); XSync(dpy, False); }
    void activate(Window win) {
        XEvent ev;
        std::memset(&ev, 0, sizeof(ev));
        ev.xclient.type = ClientMessage;
        ev.xclient.window = win;
        ev.xclient.message_type = atom(QStringLiteral("_NET_ACTIVE_WINDOW"));
        ev.xclient.format = 32;
        ev.xclient.data.l[0] = 2;
        ev.xclient.data.l[1] = 0;
        ev.xclient.data.l[2] = 0;
        XSendEvent(dpy, root, False, (1L << 20) | (1L << 19), &ev);
        XSync(dpy, False);
    }

    static bool readFile(const QString &path, QString &out) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) return false;
        out = QString::fromUtf8(f.readAll());
        return true;
    }

    static QPair<QString, QString> parsePcmanfm(const QString &conf) {
        QPair<QString, QString> out{QString(), QString()};
        if (conf.isNull()) return out;
        QString section;
        const QStringList lines = conf.split(QLatin1Char('\n'));
        for (const QString &line : lines) {
            const QString s = line.trimmed();
            if (s.startsWith(QLatin1Char('[')) && s.endsWith(QLatin1Char(']'))) {
                section = s.mid(1, s.size() - 2).trimmed();
            } else if (section == QLatin1String("desktop") && s.contains(QLatin1Char('='))) {
                const int eq = s.indexOf(QLatin1Char('='));
                const QString k = s.left(eq).trimmed();
                const QString v = s.mid(eq + 1).trimmed();
                if (k == QLatin1String("wallpaper")) out.first = v;
                else if (k == QLatin1String("wallpaper_mode")) out.second = v;
            }
        }
        return out;
    }

    static QString setPcmanfmConf(const QString &conf, const QString &path, const QString &mode) {
        const QString base = conf.isNull() ? QStringLiteral("[desktop]\n") : conf;
        QStringList out;
        QString section;
        bool haveWp = false, haveMode = false;
        const QStringList lines = base.split(QLatin1Char('\n'));
        for (const QString &line : lines) {
            const QString s = line.trimmed();
            if (s.startsWith(QLatin1Char('[')) && s.endsWith(QLatin1Char(']'))) {
                if (section == QLatin1String("desktop")) {
                    if (!haveWp) { out.append(QStringLiteral("wallpaper=") + path); haveWp = true; }
                    if (!haveMode) { out.append(QStringLiteral("wallpaper_mode=") + mode); haveMode = true; }
                }
                section = s.mid(1, s.size() - 2).trimmed();
                out.append(line);
                continue;
            }
            if (section == QLatin1String("desktop") && s.contains(QLatin1Char('='))) {
                const QString k = s.left(s.indexOf(QLatin1Char('='))).trimmed();
                if (k == QLatin1String("wallpaper")) {
                    out.append(QStringLiteral("wallpaper=") + path);
                    haveWp = true;
                    continue;
                }
                if (k == QLatin1String("wallpaper_mode")) {
                    out.append(QStringLiteral("wallpaper_mode=") + mode);
                    haveMode = true;
                    continue;
                }
            }
            out.append(line);
        }
        if (section == QLatin1String("desktop")) {
            if (!haveWp) out.append(QStringLiteral("wallpaper=") + path);
            if (!haveMode) out.append(QStringLiteral("wallpaper_mode=") + mode);
        }
        bool hasSection = false;
        for (const QString &l : out) if (l.trimmed() == QLatin1String("[desktop]")) hasSection = true;
        if (!hasSection) {
            QStringList fresh;
            fresh << QStringLiteral("[desktop]") << (QStringLiteral("wallpaper=") + path)
                  << (QStringLiteral("wallpaper_mode=") + mode);
            fresh += out;
            out = fresh;
        }
        return out.join(QLatin1Char('\n')) + QLatin1Char('\n');
    }

    bool pcmanfmRun(const QString &path, const QString &mode) {
        QProcess proc;
        proc.setProgram(QStringLiteral("pcmanfm"));
        proc.setArguments({QStringLiteral("--set-wallpaper=") + path,
                           QStringLiteral("--wallpaper-mode=") + mode});
        proc.setStandardOutputFile(QProcess::nullDevice());
        proc.setStandardErrorFile(QProcess::nullDevice());
        proc.start();
        if (!proc.waitForStarted(2000)) {
            logMsg(QStringLiteral("pcmanfm --set-wallpaper failed: %1").arg(proc.errorString()));
            return false;
        }
        if (!proc.waitForFinished(6000)) {
            proc.kill();
            proc.waitForFinished(1000);
            logMsg(QStringLiteral("pcmanfm --set-wallpaper failed: timed out"));
            return false;
        }
        return true;
    }

    bool pcmanfmApply(const QString &path, const QString &mode = QStringLiteral("crop")) {
        QString conf;
        if (!readFile(pcmanfmConf, conf) || conf.isNull()) {
            conf = hasOrigConf ? origConf : QStringLiteral("[desktop]\n");
        }
        const QString newConf = setPcmanfmConf(conf, path, mode);
        QDir().mkpath(QFileInfo(pcmanfmConf).absolutePath());
        const QString tmp = pcmanfmConf + QStringLiteral(".sabyos-meta.tmp");
        QFile f(tmp);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            f.write(newConf.toUtf8());
            f.close();
            QFile::remove(pcmanfmConf);
            if (!QFile::rename(tmp, pcmanfmConf)) {
                // Fall back to a direct write if rename is not possible.
                QFile direct(pcmanfmConf);
                if (direct.open(QIODevice::WriteOnly | QIODevice::Truncate))
                    direct.write(newConf.toUtf8());
                QFile::remove(tmp);
            }
        } else {
            logMsg(QStringLiteral("cannot write pcmanfm.conf: %1").arg(f.errorString()));
        }
        pcmanfmModified = true;
        return pcmanfmRun(path, mode);
    }

    bool renderBgrx(const QString &path, int w, int h, const Rgb &bg,
                    QByteArray *out) {
        QImage img(path);
        if (img.isNull()) {
            logMsg(QStringLiteral("cannot load wallpaper image %1: cannot read image").arg(path));
            return false;
        }
        const int sw = img.width(), sh = img.height();
        if (sw <= 0 || sh <= 0) {
            logMsg(QStringLiteral("cannot load wallpaper image %1: empty image").arg(path));
            return false;
        }
        const double scale = std::max((double)w / sw, (double)h / sh);
        const int nw = std::max(w, (int)std::llround(sw * scale));
        const int nh = std::max(h, (int)std::llround(sh * scale));
        const QImage scaled = img.scaled(nw, nh, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                                  .convertToFormat(QImage::Format_RGB32);
        QImage canvas(w, h, QImage::Format_RGB32);
        canvas.fill(QColor(bg.r, bg.g, bg.b));
        QPainter painter(&canvas);
        painter.drawImage((w - nw) / 2, (h - nh) / 2, scaled);
        painter.end();
        out->resize(w * h * 4);
        for (int y = 0; y < h; ++y) {
            const QRgb *line = reinterpret_cast<const QRgb *>(canvas.constScanLine(y));
            char *dst = out->data() + (qint64)y * w * 4;
            for (int x = 0; x < w; ++x) {
                const QRgb px = line[x];
                dst[x * 4 + 0] = (char)qBlue(px);
                dst[x * 4 + 1] = (char)qGreen(px);
                dst[x * 4 + 2] = (char)qRed(px);
                dst[x * 4 + 3] = 0;
            }
        }
        return true;
    }

    unsigned long solidPixel(const Rgb &rgb) {
        XColor col;
        std::memset(&col, 0, sizeof(col));
        char hex[16];
        std::snprintf(hex, sizeof(hex), "#%02X%02X%02X", rgb.r, rgb.g, rgb.b);
        if (!XParseColor(dpy, colormap, hex, &col)) return 0;
        if (!XAllocColor(dpy, colormap, &col)) return 0;
        return col.pixel;
    }

    void setPixmapProp(const QString &name, Pixmap pix) {
        unsigned long val = pix;
        XChangeProperty(dpy, root, atom(name), atom(QStringLiteral("PIXMAP")), 32,
                        PropModeReplace, reinterpret_cast<unsigned char *>(&val), 1);
    }

    bool rootPixmap(const QString &path) {
        QByteArray pixels;
        if (!renderBgrx(path, width, height, origBg, &pixels)) return false;
        const int w = width, h = height;
        Pixmap pix = XCreatePixmap(dpy, root, (unsigned)w, (unsigned)h, (unsigned)depth);
        if (!pix) {
            logMsg(QStringLiteral("XCreatePixmap failed"));
            return false;
        }
        XImage *img = XCreateImage(dpy, visual, (unsigned)depth, ZPixmap, 0, pixels.data(),
                                   (unsigned)w, (unsigned)h, 32, 0);
        if (!img) {
            XFreePixmap(dpy, pix);
            logMsg(QStringLiteral("XCreateImage failed"));
            return false;
        }
        bool ok = false;
        if (img->bits_per_pixel == 32 && img->byte_order == LSBFirst &&
            img->red_mask == 0xFF0000 && img->green_mask == 0xFF00 &&
            img->blue_mask == 0xFF && img->bytes_per_line == w * 4 && img->data) {
            XPutImage(dpy, pix, gc, img, 0, 0, 0, 0, (unsigned)w, (unsigned)h);
            ok = true;
        } else {
            logMsg(QStringLiteral("unsupported root visual (bpp=%1 order=%2 masks=%3/%4/%5 "
                                  "stride=%6 data=%7)")
                       .arg(img->bits_per_pixel)
                       .arg(img->byte_order)
                       .arg(img->red_mask, 0, 16)
                       .arg(img->green_mask, 0, 16)
                       .arg(img->blue_mask, 0, 16)
                       .arg(img->bytes_per_line)
                       .arg(img->data ? 1 : 0));
        }
        img->data = nullptr;
        XDestroyImage(img);
        if (!ok) {
            XFreePixmap(dpy, pix);
            return false;
        }
        setPixmapProp(QStringLiteral("_XROOTPMAP_ID"), pix);
        setPixmapProp(QStringLiteral("ESETROOT_PMAP_ID"), pix);
        XSetWindowBackgroundPixmap(dpy, root, pix);
        XClearWindow(dpy, root);
        XSync(dpy, False);
        rootPixmaps.append((unsigned long)pix);
        rootPixmapActive = true;
        return true;
    }

    bool setWallpaper(const QString &path) {
        if (path.isEmpty() || !QFileInfo(path).isFile()) return false;
        bool okRoot = false;
        try { okRoot = rootPixmap(path); } catch (const std::exception &e) {
            logMsg(QStringLiteral("cannot load wallpaper image %1: %2").arg(path, e.what()));
        }
        bool okPc = false;
        if (!desktopWindows().isEmpty()) okPc = pcmanfmApply(path, QStringLiteral("crop"));
        modWallpaper = path;
        return okRoot || okPc;
    }

    void restoreWallpaper() {
        modWallpaper.clear();
        if (pcmanfmModified) {
            if (hasOrigConf) {
                QFile f(pcmanfmConf);
                if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) f.write(origConf.toUtf8());
                else logMsg(QStringLiteral("cannot restore pcmanfm.conf: %1").arg(f.errorString()));
            }
            if (!origPcmanfm.first.isEmpty())
                pcmanfmRun(origPcmanfm.first,
                           origPcmanfm.second.isEmpty() ? QStringLiteral("crop") : origPcmanfm.second);
            pcmanfmModified = false;
        }
        if (rootPixmapActive) {
            try {
                const unsigned long pix = solidPixel(origBg);
                XSetWindowBackground(dpy, root, pix);
                XClearWindow(dpy, root);
                XDeleteProperty(dpy, root, atom(QStringLiteral("_XROOTPMAP_ID")));
                XDeleteProperty(dpy, root, atom(QStringLiteral("ESETROOT_PMAP_ID")));
                for (unsigned long p : rootPixmaps) XFreePixmap(dpy, (Pixmap)p);
                rootPixmaps.clear();
                XSync(dpy, False);
            } catch (const std::exception &e) {
                logMsg(QStringLiteral("root wallpaper restore failed: %1").arg(e.what()));
            }
            rootPixmapActive = false;
        }
    }
};

// ---------------------------------------------------------------- bridge logic

class MetaBridge {
public:
    X11Backend *b;
    QString prefix;
    QStringList hints;
    int prevWallpaperState[3] = {1, 1, 1};
    QString prevWallpaper;
    QVector<Window> hiddenPanel, hiddenDesktop, hiddenWindows;
    Window prevActive = 0;
    QString modWallpaper;
    QString lastWallReq;
    bool active = false;

    MetaBridge(X11Backend *backend, const QString &pref, const QString &titleHint)
        : b(backend), prefix(pref), hints(titleTokens(titleHint)) {}

    QString cmdline(long pid) {
        if (!pid) return QString();
        QFile f(QStringLiteral("/proc/%1/cmdline").arg(pid));
        if (!f.open(QIODevice::ReadOnly)) return QString();
        QByteArray data = f.readAll();
        data.replace('\0', ' ');
        return QString::fromUtf8(data).toLower();
    }

    bool isShell(const WindowInfo &info) {
        const QString t = info.title.trimmed().toLower();
        const QString c = (info.res_name + QLatin1Char(' ') + info.res_class).toLower();
        if (SHELL_TITLES.contains(t)) return true;
        for (const QString &k : SHELL_CLASSES)
            if (c.contains(k)) return true;
        return false;
    }

    bool isGame(const WindowInfo &info) {
        if (hints.isEmpty()) return false;
        const QString hay = (info.title + QLatin1Char(' ') + info.res_name + QLatin1Char(' ') +
                             info.res_class).toLower();
        const QString cmd = cmdline(info.pid);
        for (const QString &h : hints) {
            if (hay.contains(h) || (!cmd.isEmpty() && cmd.contains(h))) return true;
        }
        return false;
    }

    bool shouldMinimize(const WindowInfo &info) {
        if (!info.mapped) return false;
        if (info.override_redirect) return false;
        if (isShell(info) || isGame(info)) return false;
        for (const QString &t : info.types) if (EXCLUDE_TYPES.contains(t)) return false;
        for (const QString &s : info.states) if (EXCLUDE_STATES.contains(s)) return false;
        const QString cls = (info.res_name + QLatin1Char(' ') + info.res_class).toLower();
        if (cls.contains(QLatin1String("lxpanel")) || cls.contains(QLatin1String("xcompmgr")) ||
            cls.contains(QLatin1String("openbox")))
            return false;
        return true;
    }

    void hideTaskbar() {
        if (!hiddenPanel.isEmpty()) return;
        hiddenPanel = b->panelWindows();
        for (Window w : hiddenPanel) b->unmapWindow(w);
        logMsg(QStringLiteral("taskbar hidden (%1 panel window(s))").arg(hiddenPanel.size()));
    }

    void showTaskbar() {
        QVector<Window> wins = hiddenPanel;
        hiddenPanel.clear();
        for (Window w : wins) if (b->windowExists(w)) b->mapWindow(w);
        if (!wins.isEmpty()) logMsg(QStringLiteral("taskbar restored"));
    }

    void hideIcons() {
        if (!hiddenDesktop.isEmpty()) return;
        hiddenDesktop = b->desktopWindows();
        for (Window w : hiddenDesktop) b->unmapWindow(w);
        if (!hiddenDesktop.isEmpty())
            logMsg(QStringLiteral("desktop icons hidden (%1 window(s))").arg(hiddenDesktop.size()));
        else
            logMsg(QStringLiteral("desktop icons: no PCManFM desktop window (light desktop mode)"));
    }

    void showIcons(bool reapplyWallpaper = true) {
        QVector<Window> wins = hiddenDesktop;
        hiddenDesktop.clear();
        for (Window w : wins) if (b->windowExists(w)) b->mapWindow(w);
        if (!wins.isEmpty()) {
            logMsg(QStringLiteral("desktop icons restored"));
            if (reapplyWallpaper && !modWallpaper.isEmpty()) b->setWallpaper(modWallpaper);
        }
    }

    void hideWindows() {
        if (!hiddenWindows.isEmpty()) return;
        prevActive = b->activeWindow();
        QVector<Window> saved;
        for (const WindowInfo &info : b->clientWindows()) {
            if (!shouldMinimize(info)) continue;
            saved.append((Window)info.id);
        }
        for (int i = saved.size() - 1; i >= 0; --i) b->iconify(saved[i]);
        hiddenWindows = saved;
        logMsg(QStringLiteral("other windows minimized (%1)").arg(saved.size()));
    }

    void showWindows() {
        QVector<Window> saved = hiddenWindows;
        hiddenWindows.clear();
        for (Window w : saved) {
            if (b->windowExists(w)) {
                b->activate(w);
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
        }
        if (!saved.isEmpty())
            logMsg(QStringLiteral("other windows restored (%1)").arg(saved.size()));
        if (prevActive && b->windowExists(prevActive)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            b->activate(prevActive);
        }
        prevActive = 0;
    }

    void restoreWallpaper() {
        modWallpaper.clear();
        try { b->restoreWallpaper(); } catch (const std::exception &e) {
            logMsg(QStringLiteral("wallpaper restore failed: %1").arg(e.what()));
        }
    }

    void applyWallpaperRequest(const QString &req) {
        if (req == lastWallReq) return;
        lastWallReq = req;
        if (req.isEmpty()) {
            restoreWallpaper();
            return;
        }
        const QString lpath = windowsPathToLinux(req, prefix);
        if (lpath.isEmpty()) {
            logMsg(QStringLiteral("wallpaper file not found: %1").arg(req));
            return;
        }
        if (b->setWallpaper(lpath)) {
            modWallpaper = lpath;
            logMsg(QStringLiteral("wallpaper applied: %1").arg(lpath));
        } else {
            logMsg(QStringLiteral("wallpaper could not be applied: %1").arg(lpath));
        }
    }

    void applyState(const MetaState &state) {
        const int vals[3] = {state.taskbar, state.icons, state.windows};
        const char *keys[3] = {"taskbar", "icons", "windows"};
        for (int i = 0; i < 3; ++i) {
            const int val = vals[i] ? 1 : 0;
            if (val != prevWallpaperState[i]) {
                if (i == 0) {
                    if (val == 0) hideTaskbar(); else showTaskbar();
                } else if (i == 1) {
                    if (val == 0) hideIcons(); else showIcons();
                } else {
                    if (val == 0) hideWindows(); else showWindows();
                }
                prevWallpaperState[i] = val;
                active = (val == 0) || active;
            }
            Q_UNUSED(keys);
        }
        const QString wall = state.wallpaper;
        if (wall != prevWallpaper) {
            prevWallpaper = wall;
            applyWallpaperRequest(wall);
        }
    }

    void markActive(const MetaState &state) {
        if (state.taskbar == 0 || state.icons == 0 || state.windows == 0 ||
            !state.wallpaper.isEmpty())
            active = true;
    }

    void cleanup() {
        logMsg(QStringLiteral("restoring desktop"));
        try { showWindows(); } catch (const std::exception &e) {
            logMsg(QStringLiteral("window restore failed: %1").arg(e.what()));
        }
        modWallpaper.clear();
        try { restoreWallpaper(); } catch (const std::exception &e) {
            logMsg(QStringLiteral("wallpaper restore failed: %1").arg(e.what()));
        }
        try { showIcons(false); } catch (const std::exception &e) {
            logMsg(QStringLiteral("desktop icons restore failed: %1").arg(e.what()));
        }
        try { showTaskbar(); } catch (const std::exception &e) {
            logMsg(QStringLiteral("taskbar restore failed: %1").arg(e.what()));
        }
        active = false;
    }
};

// ---------------------------------------------------------------- main loop

static volatile sig_atomic_t gStop = 0;
static void onSignal(int) { gStop = 1; }

static std::optional<MetaState> readStateFile(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return std::nullopt;
    return parseState(QString::fromUtf8(f.readAll()));
}

static double nowSeconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

static void runLoop(MetaBridge &bridge, const QString &stateDir, double poll, double maxSeconds) {
    const QString stateFile = stateDir + QStringLiteral("/state.txt");
    const QString quitFile = stateDir + QStringLiteral("/quit");
    const double start = nowSeconds();
    bridge.active = false;
    while (!gStop) {
        if (QFileInfo::exists(quitFile) || !QFileInfo(stateDir).isDir()) break;
        auto st = readStateFile(stateFile);
        if (st) {
            try {
                bridge.applyState(*st);
                bridge.markActive(*st);
            } catch (const std::exception &e) {
                logMsg(QStringLiteral("apply_state error: %1").arg(e.what()));
            }
        }
        if (maxSeconds > 0 && nowSeconds() - start >= maxSeconds) break;
        std::this_thread::sleep_for(std::chrono::duration<double>(poll));
    }
    if (bridge.active || !bridge.hiddenPanel.isEmpty() || !bridge.hiddenDesktop.isEmpty() ||
        !bridge.hiddenWindows.isEmpty() || !bridge.modWallpaper.isEmpty())
        bridge.cleanup();
}

static void printHelp() {
    std::printf(
        "usage: sabyos-game-meta [-h] --state-dir STATE_DIR [--prefix PREFIX]\n"
        "                        [--title-hint TITLE_HINT] [--poll POLL]\n"
        "                        [--max-seconds MAX_SECONDS]\n\n"
        "options:\n"
        "  -h, --help            show this help message and exit\n"
        "  --state-dir STATE_DIR\n"
        "  --prefix PREFIX\n"
        "  --title-hint TITLE_HINT\n"
        "  --poll POLL\n");
}

int main(int argc, char **argv) {
    QString stateDir;
    QString prefix = QString::fromLocal8Bit(qgetenv("WINEPREFIX"));
    if (prefix.isEmpty()) prefix = QDir::homePath() + QStringLiteral("/.wine");
    QString titleHint;
    double poll = 0.08;
    double maxSeconds = 0.0;
    QStringList args;
    for (int i = 1; i < argc; ++i) args << QString::fromLocal8Bit(argv[i]);
    for (int i = 0; i < args.size(); ++i) {
        const QString &a = args[i];
        auto takeVal = [&](const QString &name, QString *out) -> bool {
            if (a == name) {
                if (i + 1 >= args.size()) {
                    std::fprintf(stderr, "sabyos-game-meta: error: argument %s: expected one argument\n",
                                 name.toUtf8().constData());
                    std::exit(2);
                }
                *out = args[++i];
                return true;
            }
            if (a.startsWith(name + QLatin1Char('='))) {
                *out = a.mid(name.size() + 1);
                return true;
            }
            return false;
        };
        QString val;
        if (a == QLatin1String("-h") || a == QLatin1String("--help")) {
            printHelp();
            return 0;
        } else if (takeVal(QStringLiteral("--state-dir"), &val)) {
            stateDir = val;
        } else if (takeVal(QStringLiteral("--prefix"), &val)) {
            prefix = val;
        } else if (takeVal(QStringLiteral("--title-hint"), &val)) {
            titleHint = val;
        } else if (takeVal(QStringLiteral("--poll"), &val)) {
            bool ok = false;
            poll = val.toDouble(&ok);
            if (!ok) {
                std::fprintf(stderr, "sabyos-game-meta: error: argument --poll: invalid float value: '%s'\n",
                             val.toUtf8().constData());
                return 2;
            }
        } else if (takeVal(QStringLiteral("--max-seconds"), &val)) {
            bool ok = false;
            maxSeconds = val.toDouble(&ok);
            if (!ok) {
                std::fprintf(stderr, "sabyos-game-meta: error: argument --max-seconds: invalid float value: '%s'\n",
                             val.toUtf8().constData());
                return 2;
            }
        } else {
            std::fprintf(stderr, "sabyos-game-meta: error: unrecognized arguments: %s\n",
                         a.toUtf8().constData());
            printHelp();
            return 2;
        }
    }
    if (stateDir.isEmpty()) {
        std::fprintf(stderr,
                     "usage: sabyos-game-meta [-h] --state-dir STATE_DIR [--prefix PREFIX]\n"
                     "                        [--title-hint TITLE_HINT] [--poll POLL]\n");
        std::fprintf(stderr, "sabyos-game-meta: error: the following arguments are required: --state-dir\n");
        return 2;
    }

    int qargc = 1;
    char qarg0[] = "sabyos-game-meta";
    char *qargv[] = {qarg0, nullptr};
    QCoreApplication qapp(qargc, qargv);

    std::signal(SIGTERM, onSignal);
    std::signal(SIGINT, onSignal);

    if (!QFileInfo(stateDir).isDir()) {
        logMsg(QStringLiteral("state dir not found: %1").arg(stateDir));
        return 0;
    }
    X11Backend *backend = nullptr;
    try {
        backend = new X11Backend();
    } catch (const std::exception &e) {
        logMsg(QStringLiteral("X11 backend not available: %1").arg(e.what()));
        return 0;
    }
    MetaBridge bridge(backend, prefix, titleHint);
    logMsg(QStringLiteral("started (state dir %1, hints: %2)")
               .arg(stateDir, bridge.hints.isEmpty() ? QStringLiteral("-")
                                                     : bridge.hints.join(QStringLiteral(", "))));
    try {
        runLoop(bridge, stateDir, poll, maxSeconds);
    } catch (...) {
    }
    if (bridge.active || !bridge.hiddenPanel.isEmpty() || !bridge.hiddenDesktop.isEmpty() ||
        !bridge.hiddenWindows.isEmpty() || !bridge.modWallpaper.isEmpty()) {
        try { bridge.cleanup(); } catch (const std::exception &e) {
            logMsg(QStringLiteral("cleanup error: %1").arg(e.what()));
        }
    }
    backend->close();
    logMsg(QStringLiteral("stopped"));
    return 0;
}

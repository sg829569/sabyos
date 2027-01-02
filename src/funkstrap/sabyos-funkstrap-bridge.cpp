// sabyOS Funkstrap bridge for Froststrap and Sober - C++ / Qt5 Core (no Python).
// Hotfix 66: Project: Afternight window mods (move, transparency, borderless
// fullscreen) work with Sober on X11:
//   * identity PNGs are written to old and new Sober asset overlay folders,
//   * window fullscreen/maximized states are removed before move/resize,
//   * transparency acquires the sabyOS compositor (xcompmgr on LXDE) and sets
//     opacity on both the client window and its WM frame,
//   * SetWindow reset, borderless and WM frame handling match Funkstrap.
#include "common.h"
#include <QtCore>
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <sys/file.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>

static const int MAX_LOG = 131072;
static const int MAX_RPC_BYTES = 16384;
static const char *RPC_MARK = "[BloxstrapRPC]";
static const char *JOIN_MARK = "Report game_join_loadtime:";
static const QStringList LEAVE_MARKS = {
    QStringLiteral("[FLog::Network] Time to disconnect replication data:"),
    QStringLiteral("[FLog::SingleSurfaceApp] leaveUGCGameInternal"),
    QStringLiteral("app: lifecycle: will_do_clean_exit"),
    QStringLiteral("\"type\":\"game_left\"")
};
static const QStringList PERMISSION_PIXELS = {
    QStringLiteral("move_window_allowed"), QStringLiteral("title_control_allowed"),
    QStringLiteral("window_transparency_allowed"), QStringLiteral("can_game_change_color"),
    QStringLiteral("wallpaper_control"), QStringLiteral("desktop_control")
};
static const QStringList PERMISSION_COMMANDS = {
    QStringLiteral("StartWindow"), QStringLiteral("StopWindow"), QStringLiteral("ResetWindow"),
    QStringLiteral("SetWindow"), QStringLiteral("SetWindowTransparency"),
    QStringLiteral("SetWindowBorderless")
};

static volatile sig_atomic_t STOP = 0;
static bool VERBOSE = true;

static QString stateDir() {
    const QString env = QString::fromLocal8Bit(qgetenv("SABYOS_FUNKSTRAP_STATE_DIR")).trimmed();
    return env.isEmpty() ? sabyHome() + QStringLiteral("/.local/state/sabyos") : env;
}
static QString logPath() { return stateDir() + QStringLiteral("/funkstrap-bridge.log"); }
static QString lockPath() { return stateDir() + QStringLiteral("/funkstrap-bridge.lock"); }
static QString pidPath() { return stateDir() + QStringLiteral("/funkstrap-bridge.pid"); }
static QString soberData() {
    const QString env = QString::fromLocal8Bit(qgetenv("SABYOS_SOBER_DATA")).trimmed();
    if (!env.isEmpty()) return env;
    const QString home = sabyHome();
    const QString flat = home + QStringLiteral("/.var/app/org.vinegarhq.Sober/data/sober");
    if (QDir(flat).exists()) return flat;
    const QString frost = home + QStringLiteral("/.local/share/Froststrap/Versions/Sober/data/sober");
    if (QDir(frost).exists()) return frost;
    return flat;
}
static QString overlayBloxstrap() { return soberData() + QStringLiteral("/asset_overlay/content/bloxstrap"); }
static QString liveBloxstrap() { return soberData() + QStringLiteral("/assets/content/bloxstrap"); }
static QString mergedBloxstrap() { return soberData() + QStringLiteral("/assets/asset_overlay/content/bloxstrap"); }
static QString soberLog() { return soberData() + QStringLiteral("/sober_logs/latest.log"); }
static QString askHelper() {
    const QString env = QString::fromLocal8Bit(qgetenv("SABYOS_FUNKSTRAP_ASK")).trimmed();
    return env.isEmpty() ? QStringLiteral("/usr/local/bin/sabyos-funkstrap-ask") : env;
}

static void logLine(const QString &message) {
    const QString line = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
                         + QLatin1Char(' ') + message;
    QDir().mkpath(stateDir());
    QFile check(logPath());
    if (check.exists() && check.size() > MAX_LOG) {
        if (check.open(QIODevice::ReadOnly)) {
            const QByteArray old = check.readAll();
            check.close();
            QFile out(logPath());
            if (out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                out.write(old.right(MAX_LOG / 2));
                out.close();
            }
        }
    }
    QFile f(logPath());
    if (f.open(QIODevice::WriteOnly | QIODevice::Append)) {
        f.write((line + QLatin1Char('\n')).toUtf8());
        f.close();
    }
    if (VERBOSE) {
        fprintf(stderr, "%s\n", line.toLocal8Bit().constData());
        fflush(stderr);
    }
}

static QString readText(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return QString();
    return QString::fromUtf8(f.readAll());
}

static bool writeFileAtomic(const QString &path, const QByteArray &data) {
    const QString tmp = path + QStringLiteral(".sabyos-tmp");
    QFile f(tmp);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        logLine(QStringLiteral("could not write %1: %2").arg(path, f.errorString()));
        return false;
    }
    const bool ok = f.write(data) == data.size();
    f.close();
    if (!ok) {
        QFile::remove(tmp);
        logLine(QStringLiteral("could not write %1: short write").arg(path));
        return false;
    }
    ::chmod(QFile::encodeName(tmp).constData(), 0644);
    if (::rename(QFile::encodeName(tmp).constData(), QFile::encodeName(path).constData()) != 0) {
        QFile::remove(tmp);
        logLine(QStringLiteral("could not write %1: %2").arg(path, QString::fromLocal8Bit(strerror(errno))));
        return false;
    }
    return true;
}

static void removeQuiet(const QString &path) { QFile::remove(path); }

// ---------------------------------------------------------------------------
// PNG files (RGBA 8-bit, stored zlib block, exact pixel format Funkstrap reads)
// ---------------------------------------------------------------------------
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
    quint32 c = 0xFFFFFFFFu;
    for (char ch : data) c = table[(c ^ (unsigned char)ch) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

static quint32 adler32Bytes(const QByteArray &data) {
    quint32 a = 1, b = 0;
    for (char ch : data) {
        a = (a + (unsigned char)ch) % 65521;
        b = (b + a) % 65521;
    }
    return (b << 16) | a;
}

static QByteArray zlibStored(const QByteArray &raw) {
    QByteArray out;
    out.append((char)0x78);
    out.append((char)0x01);
    int off = 0;
    const int total = raw.size();
    while (off < total || total == 0) {
        const int len = qMin(65535, total - off);
        const bool final = (off + len >= total);
        out.append((char)(final ? 0x01 : 0x00));
        const quint16 l = (quint16)len;
        const quint16 nl = (quint16)~l;
        out.append((char)(l & 0xFF));
        out.append((char)((l >> 8) & 0xFF));
        out.append((char)(nl & 0xFF));
        out.append((char)((nl >> 8) & 0xFF));
        out.append(raw.constData() + off, len);
        off += len;
        if (total == 0) break;
    }
    const quint32 ad = adler32Bytes(raw);
    out.append((char)((ad >> 24) & 0xFF));
    out.append((char)((ad >> 16) & 0xFF));
    out.append((char)((ad >> 8) & 0xFF));
    out.append((char)(ad & 0xFF));
    return out;
}

static QByteArray pngChunk(const QByteArray &tag, const QByteArray &data) {
    QByteArray out;
    const quint32 len = (quint32)data.size();
    out.append((char)((len >> 24) & 0xFF));
    out.append((char)((len >> 16) & 0xFF));
    out.append((char)((len >> 8) & 0xFF));
    out.append((char)(len & 0xFF));
    out.append(tag);
    out.append(data);
    const quint32 crc = crc32Bytes(tag + data);
    out.append((char)((crc >> 24) & 0xFF));
    out.append((char)((crc >> 16) & 0xFF));
    out.append((char)((crc >> 8) & 0xFF));
    out.append((char)(crc & 0xFF));
    return out;
}

static QByteArray makePng(int width, int height, const QList<QByteArray> &pixels) {
    QByteArray raw;
    for (int y = 0; y < height; ++y) {
        raw.append((char)0);
        for (int x = 0; x < width; ++x) raw.append(pixels.at(y * width + x));
    }
    QByteArray ihdr;
    auto put32 = [&](quint32 v) {
        ihdr.append((char)((v >> 24) & 0xFF));
        ihdr.append((char)((v >> 16) & 0xFF));
        ihdr.append((char)((v >> 8) & 0xFF));
        ihdr.append((char)(v & 0xFF));
    };
    put32((quint32)width);
    put32((quint32)height);
    ihdr.append((char)8);
    ihdr.append((char)6);
    ihdr.append((char)0);
    ihdr.append((char)0);
    ihdr.append((char)0);
    return QByteArray("\x89PNG\r\n\x1a\n", 8)
           + pngChunk("IHDR", ihdr)
           + pngChunk("IDAT", zlibStored(raw))
           + pngChunk("IEND", QByteArray());
}

static QByteArray enabledPng() {
    static const QByteArray png = makePng(1, 1, {QByteArray("\xff\xff\xff\xff", 4)});
    return png;
}

static QByteArray permissionPng(const FunkConfig &cfg) {
    QList<QByteArray> pixels;
    const QList<bool> flags = {
        cfg.move_window_allowed, cfg.title_control_allowed,
        cfg.window_transparency_allowed, cfg.can_game_change_color,
        cfg.wallpaper_control, cfg.desktop_control
    };
    for (bool on : flags) {
        if (on) pixels.append(QByteArray("\xff\xff\xff\xff", 4));
        else pixels.append(QByteArray("\x00\x00\x00\x00", 4));
    }
    return makePng(6, 1, pixels);
}

static QStringList bloxstrapDirs(bool create) {
    QStringList dirs;
    const QStringList all = {overlayBloxstrap(), liveBloxstrap(), mergedBloxstrap()};
    for (const QString &dir : all) {
        if (create) QDir().mkpath(dir);
        if (QFileInfo(dir).isDir() && !dirs.contains(dir)) dirs.append(dir);
    }
    return dirs;
}

static bool universeAllowed(const FunkConfig &cfg, qint64 universe) {
    if (universe <= 0) return false;
    if (cfg.blocked.contains(universe)) return false;
    return cfg.window_allow_all || cfg.allowed.contains(universe);
}

static QSet<qint64> wantedUniverses(const FunkConfig &cfg, qint64 universe, bool active) {
    QSet<qint64> wanted;
    if (!active) return wanted;
    for (qint64 value : cfg.allowed) {
        if (value > 0 && !cfg.blocked.contains(value)) wanted.insert(value);
    }
    if (universe > 0 && universeAllowed(cfg, universe)) wanted.insert(universe);
    return wanted;
}

static bool isOwnPngName(const QString &name) {
    static const QRegularExpression re(QStringLiteral("^[0-9]+\\.png$"));
    return name == QLatin1String("enabled.png") || re.match(name).hasMatch();
}

static bool identityMissing(const FunkConfig &cfg, qint64 universe, bool create) {
    const bool active = cfg.enabled && cfg.use_window_control;
    const QSet<qint64> wanted = wantedUniverses(cfg, universe, active);
    const QStringList dirs = bloxstrapDirs(create && active);
    if (dirs.isEmpty()) return false;
    const QByteArray png = permissionPng(cfg);
    for (const QString &folder : dirs) {
        const QStringList names = QDir(folder).entryList(QDir::Files | QDir::Hidden, QDir::Name);
        QStringList own;
        for (const QString &n : names) if (isOwnPngName(n)) own.append(n);
        if (!active) {
            if (!own.isEmpty()) return true;
            continue;
        }
        QMap<QString, QByteArray> expected;
        expected.insert(QStringLiteral("enabled.png"), enabledPng());
        for (qint64 value : wanted) expected.insert(QStringLiteral("%1.png").arg(value), png);
        QStringList expNames = expected.keys();
        expNames.sort();
        own.sort();
        if (own != expNames) return true;
        for (auto it = expected.constBegin(); it != expected.constEnd(); ++it) {
            QFile f(folder + "/" + it.key());
            if (!f.open(QIODevice::ReadOnly) || f.readAll() != it.value()) return true;
        }
    }
    return false;
}

static QStringList updateExposed(const FunkConfig &cfg, qint64 universe) {
    const bool active = cfg.enabled && cfg.use_window_control;
    const QSet<qint64> wanted = wantedUniverses(cfg, universe, active);
    QSet<QString> wantedNames;
    for (qint64 v : wanted) wantedNames.insert(QStringLiteral("%1.png").arg(v));
    const QStringList dirs = bloxstrapDirs(active);
    if (active) {
        const QByteArray png = permissionPng(cfg);
        for (const QString &folder : dirs) {
            writeFileAtomic(folder + "/enabled.png", enabledPng());
            const QStringList names = QDir(folder).entryList(QDir::Files | QDir::Hidden, QDir::Name);
            for (const QString &name : names) {
                static const QRegularExpression re(QStringLiteral("^[0-9]+\\.png$"));
                if (re.match(name).hasMatch() && !wantedNames.contains(name))
                    removeQuiet(folder + "/" + name);
            }
            for (const QString &name : wantedNames) {
                const QString path = folder + "/" + name;
                QFile f(path);
                if (f.open(QIODevice::ReadOnly)) {
                    const QByteArray have = f.readAll();
                    f.close();
                    if (have == png) continue;
                }
                writeFileAtomic(path, png);
            }
        }
        return dirs;
    }
    for (const QString &folder : dirs) {
        const QStringList names = QDir(folder).entryList(QDir::Files | QDir::Hidden, QDir::Name);
        for (const QString &name : names)
            if (isOwnPngName(name)) removeQuiet(folder + "/" + name);
    }
    return dirs;
}

// ---------------------------------------------------------------------------
// Roblox log parsing
// ---------------------------------------------------------------------------
static QString stripAnsi(const QString &line) {
    static const QRegularExpression re(QStringLiteral("\\x1b\\[[0-9;]*[A-Za-z]"));
    QString out = line;
    out.remove(re);
    return out;
}

static qint64 logUniverse(const QString &line) {
    const QString text = stripAnsi(line);
    if (!text.contains(QLatin1String(JOIN_MARK))) return 0;
    static const QRegularExpression re(QStringLiteral("universeid:(\\d+)"));
    const auto m = re.match(text);
    if (!m.hasMatch()) return 0;
    bool ok = false;
    const qint64 n = m.captured(1).toLongLong(&ok);
    return ok ? n : 0;
}

static bool logGameLeft(const QString &line) {
    const QString text = stripAnsi(line);
    for (const QString &mark : LEAVE_MARKS)
        if (text.contains(mark)) return true;
    return false;
}

static QString stripRichText(const QString &title) {
    static const QRegularExpression re(QStringLiteral("</?font[^>]*>"),
                                       QRegularExpression::CaseInsensitiveOption);
    QString out = title;
    out.remove(re);
    return out;
}

struct RpcMessage {
    bool valid = false;
    QString command;
    QJsonValue data;
};

static RpcMessage parseRpcLine(const QString &line) {
    RpcMessage out;
    const QString text = stripAnsi(line);
    const int index = text.indexOf(QLatin1String(RPC_MARK));
    if (index < 0) return out;
    QString rest = text.mid(index + (int)strlen(RPC_MARK));
    rest = rest.trimmed();
    if (!rest.startsWith(QLatin1Char('{')) || rest.size() > MAX_RPC_BYTES) return out;
    // Take the first JSON object, like Python json.JSONDecoder().raw_decode.
    int depth = 0;
    bool inString = false;
    bool escape = false;
    int end = -1;
    for (int i = 0; i < rest.size(); ++i) {
        const QChar c = rest.at(i);
        if (inString) {
            if (escape) escape = false;
            else if (c == QLatin1Char('\\')) escape = true;
            else if (c == QLatin1Char('"')) inString = false;
            continue;
        }
        if (c == QLatin1Char('"')) { inString = true; continue; }
        if (c == QLatin1Char('{')) ++depth;
        else if (c == QLatin1Char('}')) {
            --depth;
            if (depth == 0) { end = i + 1; break; }
        }
    }
    if (end < 0) return out;
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(rest.left(end).toUtf8(), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) return out;
    const QJsonObject msg = doc.object();
    const QJsonValue cmd = msg.value(QStringLiteral("command"));
    if (!cmd.isString() || cmd.toString().isEmpty()) return out;
    out.command = cmd.toString();
    out.data = msg.value(QStringLiteral("data"));
    out.valid = true;
    return out;
}

class LogTail {
public:
    explicit LogTail(QString path) : m_path(std::move(path)) {}
    QStringList poll() {
        struct stat st;
        if (::stat(QFile::encodeName(m_path).constData(), &st) != 0) {
            m_identValid = false;
            m_offset = 0;
            m_partial.clear();
            return {};
        }
        const QPair<quint64, quint64> ident((quint64)st.st_dev, (quint64)st.st_ino);
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        if (m_first) {
            m_first = false;
            if (st.st_mtime < now - 3) {
                m_ident = ident;
                m_identValid = true;
                m_offset = st.st_size;
                return {};
            }
            m_partial.clear();
        } else if (!m_identValid || ident != m_ident || st.st_size < m_offset) {
            m_partial.clear();
            m_offset = 0;
        }
        m_ident = ident;
        m_identValid = true;
        if (st.st_size <= m_offset) return {};
        QFile f(m_path);
        if (!f.open(QIODevice::ReadOnly) || !f.seek(m_offset)) return {};
        QByteArray data = f.read(1048576);
        f.close();
        if (data.isEmpty()) return {};
        m_offset += data.size();
        data = m_partial + data;
        const QList<QByteArray> lines = data.split('\n');
        QStringList out;
        m_partial = lines.isEmpty() ? QByteArray() : lines.last().right(65536);
        // The last split element is always the (possibly empty) partial line.
        for (int i = 0; i < lines.size() - 1; ++i) {
            QString s = QString::fromUtf8(lines.at(i));
            if (s.endsWith('\r')) s.chop(1);
            out.append(s);
        }
        return out;
    }
private:
    QString m_path;
    QPair<quint64, quint64> m_ident{0, 0};
    bool m_identValid = false;
    qint64 m_offset = 0;
    QByteArray m_partial;
    bool m_first = true;
};

// ---------------------------------------------------------------------------
// X11 window control (Xlib, no extra packages)
// ---------------------------------------------------------------------------
static int ignoreXError(Display *, XErrorEvent *) { return 0; }

struct Geometry { int x = 0, y = 0, w = 0, h = 0; };

static bool procText(int pid, const char *name, QByteArray &out) {
    QFile f(QStringLiteral("/proc/%1/%2").arg(pid).arg(QLatin1String(name)));
    if (!f.open(QIODevice::ReadOnly)) return false;
    out = f.readAll();
    out.replace('\0', ' ');
    return true;
}

static int procPpid(int pid) {
    QByteArray text;
    if (!procText(pid, "stat", text)) return 0;
    const int close = text.lastIndexOf(')');
    if (close < 0) return 0;
    const QByteArray rest = text.mid(close + 2);
    const QList<QByteArray> fields = rest.split(' ');
    if (fields.size() < 2) return 0;
    bool ok = false;
    const int ppid = fields.at(1).trimmed().toInt(&ok);
    return ok ? ppid : 0;
}

static bool isSoberPid(int pid) {
    if (pid <= 1 || pid == (int)getpid()) return false;
    int seen = 0;
    while (pid > 1 && seen < 8) {
        ++seen;
        QByteArray cgroup, comm, cmdline;
        procText(pid, "cgroup", cgroup);
        procText(pid, "comm", comm);
        procText(pid, "cmdline", cmdline);
        const QString cg = QString::fromUtf8(cgroup).toLower();
        const QString cm = QString::fromUtf8(comm).trimmed().toLower();
        const QString cl = QString::fromUtf8(cmdline).toLower();
        if (cg.contains("vinegarhq.sober")) return true;
        if (cm == "sober" || cm == "roblox") return true;
        if (cl.contains("org.vinegarhq.sober")) return true;
        static const QRegularExpression re(QStringLiteral("/sober(\\s|$)"));
        if (re.match(cl).hasMatch()) return true;
        pid = procPpid(pid);
    }
    return false;
}

class X11 {
public:
    X11() {
        if (qEnvironmentVariableIsEmpty("DISPLAY")) return;
        XSetErrorHandler(ignoreXError);
        m_dpy = XOpenDisplay(nullptr);
        if (!m_dpy) m_dpy = openWithAuthority();
        if (!m_dpy) return;
        m_screen = XDefaultScreen(m_dpy);
        m_root = XDefaultRootWindow(m_dpy);
    }
    ~X11() { if (m_dpy) XCloseDisplay(m_dpy); }
    bool ok() const { return m_dpy != nullptr; }

    Atom atom(const QString &name) {
        auto it = m_atoms.find(name);
        if (it != m_atoms.end()) return it.value();
        const Atom a = XInternAtom(m_dpy, name.toUtf8().constData(), False);
        m_atoms.insert(name, a);
        return a;
    }

    bool getProperty(Window w, const QString &name, int &format, QByteArray &bytes,
                     QVector<unsigned long> &nums) {
        Atom actualType = 0;
        int actualFormat = 0;
        unsigned long nitems = 0, bytesAfter = 0;
        unsigned char *prop = nullptr;
        const int rc = XGetWindowProperty(m_dpy, w, atom(name), 0, 4096, False,
                                          AnyPropertyType, &actualType, &actualFormat,
                                          &nitems, &bytesAfter, &prop);
        if (rc != Success || !prop) return false;
        format = actualFormat;
        if (actualFormat == 8) {
            bytes = QByteArray((const char *)prop, (int)nitems);
        } else if (actualFormat == 32) {
            nums.clear();
            const unsigned long *p = (const unsigned long *)prop;
            for (unsigned long i = 0; i < nitems; ++i) nums.append(p[i]);
        } else if (actualFormat == 16) {
            nums.clear();
            const unsigned short *p = (const unsigned short *)prop;
            for (unsigned long i = 0; i < nitems; ++i) nums.append(p[i]);
        }
        XFree(prop);
        return true;
    }

    unsigned long getCardinal(Window w, const QString &name) {
        int format = 0;
        QByteArray bytes;
        QVector<unsigned long> nums;
        if (!getProperty(w, name, format, bytes, nums) || format != 32 || nums.isEmpty())
            return 0;
        return nums.first();
    }

    QString getText(Window w, const QString &name) {
        int format = 0;
        QByteArray bytes;
        QVector<unsigned long> nums;
        if (!getProperty(w, name, format, bytes, nums) || format != 8) return QString();
        const int nul = bytes.indexOf('\0');
        if (nul >= 0) bytes.truncate(nul);
        return QString::fromUtf8(bytes);
    }

    QString windowTitle(Window w) {
        QString t = getText(w, QStringLiteral("_NET_WM_NAME"));
        if (t.isEmpty()) t = getText(w, QStringLiteral("WM_NAME"));
        return t;
    }

    QString wmClass(Window w) { return getText(w, QStringLiteral("WM_CLASS")); }

    QVector<Window> clientWindows() {
        int format = 0;
        QByteArray bytes;
        QVector<unsigned long> nums;
        QVector<Window> out;
        if (getProperty(m_root, QStringLiteral("_NET_CLIENT_LIST"), format, bytes, nums)
            && format == 32 && !nums.isEmpty()) {
            for (unsigned long v : nums) if (v) out.append((Window)v);
            return out;
        }
        Window rootRet = 0, parentRet = 0, *children = nullptr;
        unsigned int count = 0;
        if (!XQueryTree(m_dpy, m_root, &rootRet, &parentRet, &children, &count)) return out;
        for (unsigned int i = 0; i < count; ++i) if (children[i]) out.append(children[i]);
        if (children) XFree(children);
        return out;
    }

    bool geometry(Window w, Geometry &g) {
        Window rootRet = 0;
        int x = 0, y = 0;
        unsigned int width = 0, height = 0, bw = 0, depth = 0;
        if (!XGetGeometry(m_dpy, w, &rootRet, &x, &y, &width, &height, &bw, &depth))
            return false;
        int dx = 0, dy = 0;
        Window child = 0;
        if (!XTranslateCoordinates(m_dpy, w, m_root, 0, 0, &dx, &dy, &child))
            return false;
        g.x = dx; g.y = dy; g.w = (int)width; g.h = (int)height;
        return true;
    }

    QPair<int, int> screenSize() {
        if (!ok()) return {1280, 720};
        const int w = XDisplayWidth(m_dpy, m_screen);
        const int h = XDisplayHeight(m_dpy, m_screen);
        return {w > 0 ? w : 1280, h > 0 ? h : 720};
    }

    void setCardinal(Window w, const QString &name, unsigned long value) {
        unsigned long number = value;
        XChangeProperty(m_dpy, w, atom(name), atom(QStringLiteral("CARDINAL")), 32,
                        PropModeReplace, (unsigned char *)&number, 1);
    }
    void deleteProperty(Window w, const QString &name) {
        XDeleteProperty(m_dpy, w, atom(name));
    }
    void setTitle(Window w, const QString &title) {
        const QByteArray raw = title.toUtf8();
        XStoreName(m_dpy, w, raw.constData());
        XChangeProperty(m_dpy, w, atom(QStringLiteral("_NET_WM_NAME")),
                        atom(QStringLiteral("UTF8_STRING")), 8, PropModeReplace,
                        (const unsigned char *)raw.constData(), raw.size());
    }

    Window frameWindow(Window w) {
        Window cur = w;
        for (int i = 0; i < 16; ++i) {
            Window rootRet = 0, parent = 0, *children = nullptr;
            unsigned int count = 0;
            if (!XQueryTree(m_dpy, cur, &rootRet, &parent, &children, &count)) break;
            if (children) XFree(children);
            if (!parent || parent == m_root) break;
            cur = parent;
        }
        return cur == w ? 0 : cur;
    }

    void setBorderlessWindow(Window w, bool borderless) {
        unsigned long hints[5] = {2, 0, borderless ? 0UL : 1UL, 0, 0};
        XChangeProperty(m_dpy, w, atom(QStringLiteral("_MOTIF_WM_HINTS")),
                        atom(QStringLiteral("_MOTIF_WM_HINTS")), 32, PropModeReplace,
                        (unsigned char *)hints, 5);
    }
    void setBorderless(Window w, bool borderless) {
        setBorderlessWindow(w, borderless);
        const Window frame = frameWindow(w);
        if (frame) setBorderlessWindow(frame, borderless);
    }

    void removeWindowStates(Window w) {
        const Atom state = atom(QStringLiteral("_NET_WM_STATE"));
        auto send = [&](unsigned long a1, unsigned long a2) {
            XEvent ev;
            memset(&ev, 0, sizeof(ev));
            ev.xclient.type = ClientMessage;
            ev.xclient.window = w;
            ev.xclient.message_type = state;
            ev.xclient.format = 32;
            ev.xclient.data.l[0] = 0; // _NET_WM_STATE_REMOVE
            ev.xclient.data.l[1] = (long)a1;
            ev.xclient.data.l[2] = (long)a2;
            ev.xclient.data.l[3] = 1;
            ev.xclient.data.l[4] = 0;
            XSendEvent(m_dpy, m_root, False,
                       SubstructureRedirectMask | SubstructureNotifyMask, &ev);
        };
        send(atom(QStringLiteral("_NET_WM_STATE_FULLSCREEN")), 0);
        send(atom(QStringLiteral("_NET_WM_STATE_MAXIMIZED_VERT")),
             atom(QStringLiteral("_NET_WM_STATE_MAXIMIZED_HORZ")));
    }

    void moveResize(Window w, int x, int y, int width, int height) {
        removeWindowStates(w);
        XMoveResizeWindow(m_dpy, w, x, y,
                          (unsigned int)qMax(1, width), (unsigned int)qMax(1, height));
    }

    void setOpacity(Window w, double alpha) {
        if (alpha >= 0.999) {
            deleteProperty(w, QStringLiteral("_NET_WM_WINDOW_OPACITY"));
            const Window frame = frameWindow(w);
            if (frame) deleteProperty(frame, QStringLiteral("_NET_WM_WINDOW_OPACITY"));
        } else {
            const double clamped = qBound(0.0, alpha, 1.0);
            const unsigned long value = (unsigned long)(clamped * 4294967295.0);
            setCardinal(w, QStringLiteral("_NET_WM_WINDOW_OPACITY"), value);
            const Window frame = frameWindow(w);
            if (frame) setCardinal(frame, QStringLiteral("_NET_WM_WINDOW_OPACITY"), value);
        }
    }

    void flush() { if (m_dpy) XSync(m_dpy, False); }

    Window findWindow() {
        if (!ok()) return 0;
        Window best = 0;
        int bestScore = -1;
        long long bestArea = -1;
        for (Window w : clientWindows()) {
            int score = 0;
            const unsigned long pid = getCardinal(w, QStringLiteral("_NET_WM_PID"));
            if (pid && isSoberPid((int)pid)) score = 100;
            const QString classes = wmClass(w).toLower();
            const QString title = windowTitle(w);
            if (!score) {
                if (classes.contains("vinegar") || classes.contains("sober")) score = 60;
                else if (classes.contains("roblox")) score = 50;
            }
            if (score > 0 && title.toLower().contains("roblox")) score += 5;
            if (score <= 0) continue;
            Geometry geo;
            const long long area = geometry(w, geo) ? (long long)geo.w * geo.h : 0;
            if (score > bestScore || (score == bestScore && area > bestArea)) {
                best = w; bestScore = score; bestArea = area;
            }
        }
        return best;
    }

private:
    Display *openWithAuthority() {
        const uid_t uid = getuid();
        QString runtime = QString::fromLocal8Bit(qgetenv("XDG_RUNTIME_DIR"));
        if (runtime.isEmpty()) runtime = QStringLiteral("/run/user/%1").arg((int)uid);
        QStringList cands;
        const QString old = QString::fromLocal8Bit(qgetenv("XAUTHORITY"));
        if (!old.isEmpty()) cands << old;
        cands << sabyHome() + QStringLiteral("/.Xauthority");
        QDir rd(runtime);
        for (const QString &name : rd.entryList(QDir::Files | QDir::Hidden, QDir::Name))
            if (name.startsWith("xauth_")) cands << runtime + "/" + name;
        cands << runtime + QStringLiteral("/Xauthority");
        QSet<QString> seen;
        for (const QString &path : cands) {
            if (path.isEmpty() || seen.contains(path) || !QFileInfo(path).isFile()) continue;
            seen.insert(path);
            qputenv("XAUTHORITY", QFile::encodeName(path));
            Display *d = XOpenDisplay(nullptr);
            if (d) {
                logLine(QStringLiteral("X11 display opened with XAUTHORITY=%1").arg(path));
                return d;
            }
        }
        if (old.isEmpty()) qunsetenv("XAUTHORITY");
        else qputenv("XAUTHORITY", QFile::encodeName(old));
        return nullptr;
    }
    Display *m_dpy = nullptr;
    Window m_root = 0;
    int m_screen = 0;
    QHash<QString, Atom> m_atoms;
};

// ---------------------------------------------------------------------------
// Window controller (Funkstrap WindowController semantics on X11)
// ---------------------------------------------------------------------------
class WindowController {
public:
    X11 *x11 = nullptr;
    Window window = 0;
    QString originalTitle = QStringLiteral("Roblox");
    bool hasOrigGeom = false;
    Geometry origGeom;
    bool changed = false;
    int lastX = 0, lastY = 0, lastW = 1280, lastH = 720;
    int scaleW = 1280, scaleH = 720;
    double transparency = 1.0;
    bool borderless = false;
    QSet<QString> notes;
    bool leaseAcquired = false;

    explicit WindowController(X11 *x) : x11(x) {}

    void note(const QString &text) {
        if (notes.contains(text)) return;
        notes.insert(text);
        logLine(text);
    }

    void acquireCompositor() {
        if (leaseAcquired) return;
        leaseAcquired = true;
        const QString helper = QStringLiteral("/usr/local/bin/sabyos-compositor");
        if (QFileInfo(helper).isExecutable()) {
            QProcess p;
            p.setStandardInputFile(QProcess::nullDevice());
            p.setStandardOutputFile(QProcess::nullDevice());
            p.setStandardErrorFile(QProcess::nullDevice());
            p.start(helper, {QStringLiteral("acquire"), QStringLiteral("funkstrap-sober")});
            if (!p.waitForFinished(5000)) { p.kill(); p.waitForFinished(500); }
        }
    }

    void releaseCompositor() {
        if (!leaseAcquired) return;
        leaseAcquired = false;
        const QString helper = QStringLiteral("/usr/local/bin/sabyos-compositor");
        if (QFileInfo(helper).isExecutable()) {
            QProcess p;
            p.setStandardInputFile(QProcess::nullDevice());
            p.setStandardOutputFile(QProcess::nullDevice());
            p.setStandardErrorFile(QProcess::nullDevice());
            p.start(helper, {QStringLiteral("release"), QStringLiteral("funkstrap-sober")});
            if (!p.waitForFinished(5000)) { p.kill(); p.waitForFinished(500); }
        }
    }

    Window attach(bool force = false) {
        if (!x11 || !x11->ok()) return 0;
        if (window && !force) return window;
        const Window found = x11->findWindow();
        if (!found) return 0;
        window = found;
        originalTitle = x11->windowTitle(window);
        if (originalTitle.isEmpty()) originalTitle = QStringLiteral("Roblox");
        hasOrigGeom = x11->geometry(window, origGeom);
        changed = false;
        transparency = 1.0;
        borderless = false;
        scaleW = 1280; scaleH = 720;
        if (hasOrigGeom) {
            lastX = origGeom.x; lastY = origGeom.y;
            lastW = origGeom.w; lastH = origGeom.h;
        }
        logLine(QStringLiteral("found Sober window 0x%1 (title=%2, geometry=%3,%4 %5x%6)")
                .arg(window, 0, 16).arg(originalTitle.left(60))
                .arg(origGeom.x).arg(origGeom.y).arg(origGeom.w).arg(origGeom.h));
        return window;
    }

    Window ensureWindow() {
        Window w = attach();
        if (!w && x11 && x11->ok()) {
            for (int i = 0; i < 30 && !w; ++i) {
                usleep(100000);
                w = attach();
            }
        }
        return w;
    }

    void forget() {
        window = 0;
        hasOrigGeom = false;
        changed = false;
        transparency = 1.0;
        borderless = false;
    }

    void resetGeometry() {
        const Window w = attach();
        if (!w || !hasOrigGeom) return;
        x11->moveResize(w, origGeom.x, origGeom.y, origGeom.w, origGeom.h);
        lastX = origGeom.x; lastY = origGeom.y; lastW = origGeom.w; lastH = origGeom.h;
        x11->flush();
    }

    void resetWindow(bool title = true) {
        if (window && x11 && x11->ok()) {
            if (hasOrigGeom) {
                x11->moveResize(window, origGeom.x, origGeom.y, origGeom.w, origGeom.h);
                lastX = origGeom.x; lastY = origGeom.y; lastW = origGeom.w; lastH = origGeom.h;
            }
            x11->setOpacity(window, 1.0);
            x11->setBorderless(window, false);
            if (title) x11->setTitle(window, originalTitle.isEmpty() ? QStringLiteral("Roblox") : originalTitle);
            x11->flush();
        }
        changed = false;
        transparency = 1.0;
        borderless = false;
    }

    bool reconnect() {
        if (x11 && x11->ok()) return true;
        delete x11;
        x11 = new X11();
        if (x11->ok()) {
            logLine(QStringLiteral("X11 window control connected"));
            return true;
        }
        return false;
    }

    static bool jsonNumber(const QJsonValue &v, double &out) {
        if (v.isDouble()) { out = v.toDouble(); return true; }
        if (v.isString()) {
            bool ok = false;
            const double d = v.toString().trimmed().toDouble(&ok);
            if (ok) { out = d; return true; }
        }
        return false;
    }

    void doSetWindow(const QJsonValue &data, const FunkConfig &cfg) {
        if (!cfg.move_window_allowed || !data.isObject()) return;
        const QJsonObject obj = data.toObject();
        if (obj.value(QStringLiteral("reset")).toBool(false)) {
            resetWindow();
            return;
        }
        const Window w = ensureWindow();
        if (!w) { note(QStringLiteral("SetWindow: Sober window not found")); return; }
        if (!changed) {
            Geometry geo;
            if (x11->geometry(w, geo)) {
                origGeom = geo; hasOrigGeom = true;
                lastX = geo.x; lastY = geo.y; lastW = geo.w; lastH = geo.h;
            }
        }
        double val = 0;
        if (jsonNumber(obj.value(QStringLiteral("scaleWidth")), val) && (int)val > 0)
            scaleW = (int)val;
        if (jsonNumber(obj.value(QStringLiteral("scaleHeight")), val) && (int)val > 0)
            scaleH = (int)val;
        const auto scr = x11->screenSize();
        const double scaleX = (double)scr.first / qMax(1, scaleW);
        const double scaleY = (double)scr.second / qMax(1, scaleH);
        if (jsonNumber(obj.value(QStringLiteral("width")), val))
            lastW = (int)(val * scaleX);
        if (jsonNumber(obj.value(QStringLiteral("height")), val))
            lastH = (int)(val * scaleY);
        if (jsonNumber(obj.value(QStringLiteral("x")), val))
            lastX = (int)(val * scaleX);
        if (jsonNumber(obj.value(QStringLiteral("y")), val))
            lastY = (int)(val * scaleY);
        changed = true;
        x11->moveResize(w, lastX, lastY, lastW, lastH);
        x11->flush();
    }

    void doTransparency(const QJsonValue &data, const FunkConfig &cfg) {
        if (!cfg.window_transparency_allowed || !data.isObject()) return;
        const Window w = ensureWindow();
        if (!w) return;
        const QJsonObject obj = data.toObject();
        double val = 0;
        if (jsonNumber(obj.value(QStringLiteral("transparency")), val))
            transparency = qBound(0.0, val, 1.0);
        const QJsonValue useAlpha = obj.value(QStringLiteral("useAlpha"));
        if (useAlpha.isBool() && !useAlpha.toBool()) {
            note(QStringLiteral("SetWindowTransparency: chroma key is not available on X11; using window alpha"));
        }
        if (transparency < 0.999) acquireCompositor();
        x11->setOpacity(w, transparency);
        x11->flush();
        changed = true;
    }

    void doBorderless(const QJsonValue &data) {
        const Window w = ensureWindow();
        if (!w) return;
        bool on = false;
        if (data.isBool()) on = data.toBool();
        else if (data.isDouble()) on = data.toDouble() != 0;
        else if (data.isString()) on = !data.toString().isEmpty() && data.toString() != "false";
        borderless = on;
        x11->removeWindowStates(w);
        x11->setBorderless(w, borderless);
        if (borderless && changed) {
            // Re-apply the last game geometry after the frame change, so a
            // borderless fullscreen request is not lost by the WM.
            x11->moveResize(w, lastX, lastY, lastW, lastH);
        }
        x11->flush();
        changed = true;
    }

    void doNotification(const QJsonValue &data) {
        const QJsonObject obj = data.isObject() ? data.toObject() : QJsonObject();
        QString title = obj.value(QStringLiteral("title")).toVariant().toString();
        if (title.isEmpty()) title = QStringLiteral("Roblox");
        title = title.left(120);
        QString caption = obj.value(QStringLiteral("caption")).toVariant().toString().left(400);
        int duration = 5;
        const QJsonValue dv = obj.value(QStringLiteral("duration"));
        if (dv.isDouble()) duration = qMax(1, (int)dv.toDouble());
        const QString notify = QStandardPaths::findExecutable(QStringLiteral("notify-send"));
        if (!notify.isEmpty()) {
            if (QProcess::startDetached(notify, {QStringLiteral("-a"), QStringLiteral("Funkstrap"),
                                                 QStringLiteral("-i"), QStringLiteral("applications-games"),
                                                 QStringLiteral("-t"), QString::number(duration * 1000),
                                                 title, caption}))
                return;
        }
        const QString kdialog = QStandardPaths::findExecutable(QStringLiteral("kdialog"));
        if (!kdialog.isEmpty()) {
            QProcess::startDetached(kdialog, {QStringLiteral("--title"), title,
                                              QStringLiteral("--passivepopup"), caption,
                                              QString::number(duration)});
        }
    }

    bool handle(const QString &command, const QJsonValue &data, const FunkConfig &cfg, bool allowed) {
        if (!x11 || !x11->ok()) reconnect();
        if (command == QLatin1String("SetWindowTitle")) {
            if (!x11 || !x11->ok()) return true;
            const Window w = ensureWindow();
            if (!w) { note(QStringLiteral("SetWindowTitle: Sober window not found")); return true; }
            QString text = data.isString() ? data.toString() : QStringLiteral("Roblox");
            text = stripRichText(text).left(512);
            if (text.isEmpty()) text = QStringLiteral("Roblox");
            x11->setTitle(w, text);
            x11->flush();
            return true;
        }
        if (PERMISSION_COMMANDS.contains(command)) {
            if (!x11 || !x11->ok()) return true;
            if (!allowed) return true;
            if (command == QLatin1String("StartWindow")) { ensureWindow(); return true; }
            if (command == QLatin1String("StopWindow")) { resetWindow(); return true; }
            if (command == QLatin1String("ResetWindow")) { resetGeometry(); return true; }
            if (command == QLatin1String("SetWindow")) { doSetWindow(data, cfg); return true; }
            if (command == QLatin1String("SetWindowTransparency")) { doTransparency(data, cfg); return true; }
            if (command == QLatin1String("SetWindowBorderless")) { doBorderless(data); return true; }
        }
        if (command == QLatin1String("SetWindowColor")) {
            note(QStringLiteral("SetWindowColor: window color is a Windows-only feature; ignored"));
            return true;
        }
        if (command == QLatin1String("SendNotification")) { doNotification(data); return true; }
        if (command == QLatin1String("SetWallpaper") || command == QLatin1String("CacheWallpaper")
            || command == QLatin1String("ResetWallpaper")
            || command == QLatin1String("SetDesktopVisibility")
            || command == QLatin1String("ResetDesktopVisibility")) {
            note(QStringLiteral("%1: wallpaper/desktop control is Windows-only; ignored").arg(command));
            return true;
        }
        if (command == QLatin1String("SetLaunchData") || command == QLatin1String("SetRichPresence"))
            return true;
        return false;
    }
};

// ---------------------------------------------------------------------------
// Permission requests
// ---------------------------------------------------------------------------
static QString gameName(qint64 universe) {
    QProcess p;
    p.setStandardInputFile(QProcess::nullDevice());
    p.start(QStringLiteral("curl"), {QStringLiteral("-fsSL"), QStringLiteral("--max-time"), QStringLiteral("4"),
                                     QStringLiteral("-A"), QStringLiteral("sabyOS-Funkstrap/1.0"),
                                     QStringLiteral("https://games.roblox.com/v1/games?universeIds=%1").arg(universe)});
    if (p.waitForFinished(5000) && p.exitCode() == 0) {
        const QJsonDocument doc = QJsonDocument::fromJson(p.readAllStandardOutput());
        if (doc.isObject()) {
            const QJsonArray arr = doc.object().value(QStringLiteral("data")).toArray();
            if (!arr.isEmpty() && arr.at(0).isObject()) {
                const QString name = arr.at(0).toObject().value(QStringLiteral("name")).toString().trimmed();
                if (!name.isEmpty()) return name.left(80);
            }
        }
    }
    return QStringLiteral("Game %1").arg(universe);
}

static int askPermission(qint64 universe) {
    const QString helper = askHelper();
    if (!QFileInfo(helper).isExecutable()) {
        logLine(QStringLiteral("permission dialog helper is missing: %1").arg(helper));
        return 1;
    }
    const QString name = gameName(universe);
    QProcess p;
    p.setStandardInputFile(QProcess::nullDevice());
    p.start(helper, {QStringLiteral("--universe"), QString::number(universe),
                     QStringLiteral("--game"), name});
    if (!p.waitForStarted(5000)) return 1;
    if (!p.waitForFinished(600000)) { p.kill(); p.waitForFinished(1000); return 1; }
    if (p.exitStatus() != QProcess::NormalExit) return 1;
    return p.exitCode();
}

// ---------------------------------------------------------------------------
// Background bridge
// ---------------------------------------------------------------------------
static QString configStampKey() {
    struct stat st;
    if (::stat(QFile::encodeName(sabyConfigPath()).constData(), &st) != 0) return QString();
    return QStringLiteral("%1:%2").arg((qlonglong)st.st_mtim.tv_sec * 1000000000LL
                                        + st.st_mtim.tv_nsec).arg((qlonglong)st.st_size);
}

class Bridge {
public:
    FunkConfig cfg;
    QString stamp;
    qint64 universe = 0;
    qint64 lastRequested = 0;
    QSet<QString> seenRpcs;
    WindowController window;
    LogTail tail;

    Bridge() : window(new X11()), tail(soberLog()) {
        cfg = loadConfig();
        stamp = configStampKey();
    }
    ~Bridge() { delete window.x11; window.x11 = nullptr; }

    bool allowed() const { return universeAllowed(cfg, universe); }

    bool refreshConfig() {
        const QString now = configStampKey();
        if (now == stamp) return false;
        stamp = now;
        const bool oldTitle = cfg.title_control_allowed;
        cfg = loadConfig(false);
        logLine(QStringLiteral("settings reloaded (enabled=%1, allow_all=%2, allowed=%3, blocked=%4)")
                .arg(cfg.enabled ? "True" : "False", cfg.window_allow_all ? "True" : "False",
                     listText(cfg.allowed), listText(cfg.blocked)));
        if (!cfg.enabled || !cfg.use_window_control) window.resetWindow();
        updateExposed(cfg, universe);
        if (oldTitle && !cfg.title_control_allowed) window.resetWindow(true);
        return true;
    }

    static QString listText(const QList<qint64> &v) {
        QStringList p;
        for (qint64 n : v) p << QString::number(n);
        return "[" + p.join(", ") + "]";
    }

    void applyIdentity() { updateExposed(cfg, universe); }

    void setUniverse(qint64 u, const QString &source) {
        if (u != universe) {
            if (source == QLatin1String("log")) logLine(QStringLiteral("game join: universe %1").arg(u));
            else logLine(QStringLiteral("game join (%1): universe %2").arg(source).arg(u));
            window.resetWindow();
            window.forget();
            universe = u;
            lastRequested = 0;
            seenRpcs.clear();
        }
        updateExposed(cfg, u);
    }

    qint64 recoverUniverse() {
        QFile f(soberLog());
        if (!f.open(QIODevice::ReadOnly)) return 0;
        const qint64 size = f.size();
        f.seek(qMax<qint64>(0, size - 524288));
        const QByteArray data = f.read(524288);
        f.close();
        qint64 active = 0;
        for (const QString &line : QString::fromUtf8(data).split('\n')) {
            const qint64 found = logUniverse(line);
            if (found) active = found;
            else if (logGameLeft(line)) active = 0;
        }
        if (active) setUniverse(active, QStringLiteral("log tail"));
        return active;
    }

    void requestPermission() {
        const qint64 u = universe;
        if (u <= 0) {
            logLine(QStringLiteral("RequestWindowPermission: no universeid in the Sober log yet; ignored"));
            return;
        }
        if (cfg.blocked.contains(u)) { updateExposed(cfg, u); return; }
        if (universeAllowed(cfg, u)) {
            updateExposed(cfg, u);
            logLine(QStringLiteral("RequestWindowPermission: universe %1 already allowed").arg(u));
            return;
        }
        if (lastRequested == u) return;
        lastRequested = u;
        logLine(QStringLiteral("RequestWindowPermission: asking the user for universe %1").arg(u));
        const int rc = askPermission(u);
        FunkConfig c = loadConfig();
        if (rc == 0) {
            if (!c.allowed.contains(u)) c.allowed.append(u);
            logLine(QStringLiteral("permission allowed for universe %1").arg(u));
        } else if (rc == 20) {
            c.window_allow_all = true;
            logLine(QStringLiteral("permission: allow all games is on"));
        } else if (rc == 10) {
            if (!c.blocked.contains(u)) c.blocked.append(u);
            logLine(QStringLiteral("permission blocked for universe %1").arg(u));
        } else {
            logLine(QStringLiteral("permission request closed without a choice for universe %1").arg(u));
            return;
        }
        saveConfig(c);
        cfg = normalizeConfig(c.toJson());
        stamp = configStampKey();
        updateExposed(cfg, u);
        if (rc == 0 || rc == 20) {
            logLine(QStringLiteral("permission files updated for universe %1").arg(u));
            const QString notify = QStandardPaths::findExecutable(QStringLiteral("notify-send"));
            if (!notify.isEmpty())
                QProcess::startDetached(notify, {QStringLiteral("-a"), QStringLiteral("Funkstrap"),
                                                 QStringLiteral("-i"), QStringLiteral("applications-games"),
                                                 QStringLiteral("-t"), QStringLiteral("6000"),
                                                 QStringLiteral("Funkstrap"),
                                                 QStringLiteral("Window control allowed. If the game does not use it, leave and rejoin the game.")});
        }
    }

    void handleLine(const QString &line) {
        const qint64 u = logUniverse(line);
        if (u) { setUniverse(u, QStringLiteral("log")); return; }
        if (logGameLeft(line)) {
            if (universe) logLine(QStringLiteral("game leave: universe %1").arg(universe));
            window.resetWindow();
            window.forget();
            universe = 0;
            lastRequested = 0;
            seenRpcs.clear();
            return;
        }
        const RpcMessage rpc = parseRpcLine(line);
        if (!rpc.valid) return;
        if (!cfg.enabled || !cfg.use_window_control) return;
        if (!universe) recoverUniverse();
        if (!seenRpcs.contains(rpc.command)) {
            seenRpcs.insert(rpc.command);
            logLine(QStringLiteral("RPC %1 (universe %2, allowed=%3)")
                    .arg(rpc.command).arg(universe).arg(allowed() ? "True" : "False"));
        }
        if (rpc.command == QLatin1String("RequestWindowPermission")) {
            requestPermission();
            return;
        }
        if (rpc.command == QLatin1String("SetWindowTitle") && !allowed()) {
            if (lastRequested != universe)
                logLine(QStringLiteral("RPC SetWindowTitle (universe %1): not allowed; asking the user").arg(universe));
            requestPermission();
            window.handle(rpc.command, rpc.data, cfg, allowed());
            return;
        }
        if (!allowed() && PERMISSION_COMMANDS.contains(rpc.command)) {
            if (lastRequested != universe)
                logLine(QStringLiteral("RPC %1 (universe %2): not allowed; asking the user")
                        .arg(rpc.command).arg(universe));
            requestPermission();
            return;
        }
        window.handle(rpc.command, rpc.data, cfg, allowed());
    }

    int run() {
        QDir().mkpath(stateDir());
        const int lockFd = ::open(QFile::encodeName(lockPath()).constData(), O_WRONLY | O_CREAT, 0644);
        if (lockFd < 0) return 0;
        if (::flock(lockFd, LOCK_EX | LOCK_NB) != 0) { ::close(lockFd); return 0; }
        {
            QFile pf(pidPath());
            if (pf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                pf.write(QString::number(getpid()).toUtf8() + "\n");
                pf.close();
            }
        }
        logLine(QStringLiteral("bridge started (pid=%1 display=%2 x11=%3 config=%4)")
                .arg(getpid()).arg(qEnvironmentVariable("DISPLAY", QStringLiteral("-")))
                .arg(window.x11 && window.x11->ok() ? "True" : "False").arg(sabyConfigPath()));
        qint64 nextX11Try = 0;
        qint64 nextIdentityCheck = 0;
        const QStringList dirs = updateExposed(cfg, 0);
        logLine(QStringLiteral("identity files written at startup (enabled=%1 allowed=%2): %3")
                .arg(cfg.enabled ? "True" : "False", listText(cfg.allowed), dirs.join(", ")));
        recoverUniverse();
        while (!STOP) {
            refreshConfig();
            for (const QString &line : tail.poll()) {
                if (STOP) break;
                handleLine(line);
            }
            const qint64 now = QDateTime::currentSecsSinceEpoch();
            if (now >= nextIdentityCheck) {
                nextIdentityCheck = now + 5;
                if (identityMissing(cfg, universe, true)) {
                    applyIdentity();
                    logLine(QStringLiteral("identity files restored (enabled=%1 allowed=%2)")
                            .arg(cfg.enabled ? "True" : "False", listText(cfg.allowed)));
                }
            }
            if ((!window.x11 || !window.x11->ok()) && now >= nextX11Try) {
                window.reconnect();
                nextX11Try = now + 5;
            }
            usleep(300000);
        }
        window.releaseCompositor();
        logLine(QStringLiteral("bridge stopped"));
        removeQuiet(pidPath());
        ::flock(lockFd, LOCK_UN);
        ::close(lockFd);
        return 0;
    }
};

static void onSignal(int) { STOP = 1; }

static QJsonObject statusJson() {
    const FunkConfig cfg = loadConfig(false);
    int pid = 0;
    QFile pf(pidPath());
    if (pf.open(QIODevice::ReadOnly)) {
        bool ok = false;
        const int p = QString::fromUtf8(pf.readAll()).trimmed().toInt(&ok);
        if (ok) pid = p;
        pf.close();
    }
    bool alive = false;
    if (pid > 1) {
        if (::kill(pid, 0) == 0) alive = true;
        else if (errno == EPERM) alive = true;
    }
    QJsonObject files;
    for (const QString &folder : bloxstrapDirs(false)) {
        QStringList names;
        const QStringList all = QDir(folder).entryList(QDir::Files | QDir::Hidden, QDir::Name);
        for (const QString &n : all) if (isOwnPngName(n)) names.append(n);
        names.sort();
        QJsonArray arr;
        for (const QString &n : names) arr.append(n);
        files.insert(folder, arr);
    }
    X11 x11;
    QJsonObject o;
    o.insert("config", sabyConfigPath());
    o.insert("settings", cfg.toJson());
    o.insert("pid", alive ? pid : 0);
    o.insert("running", alive);
    o.insert("x11", x11.ok());
    o.insert("display", qEnvironmentVariable("DISPLAY"));
    o.insert("sober_log", soberLog());
    o.insert("sober_log_exists", QFileInfo(soberLog()).isFile());
    o.insert("bloxstrap_files", files);
    o.insert("identity_files_ok", !identityMissing(cfg, 0, false));
    return o;
}

static QString docText() {
    return QStringLiteral(
        "sabyOS Funkstrap bridge for Froststrap and Sober (Hotfix 50, 53, 66).\n\n"
        "Funkstrap (Windows) integrates with Roblox games (for example Project:\n"
        "Afternight) through four things:\n"
        "  * rbxasset://bloxstrap/enabled.png tells the game \"Funkstrap is here\",\n"
        "  * rbxasset://bloxstrap/<universeId>.png is a 6 x 1 PNG with six\n"
        "    permission pixels (move, title, transparency, color, wallpaper, desktop),\n"
        "  * print(\"[BloxstrapRPC] {...}\") lines in the Roblox log are commands,\n"
        "  * [FLog::GameJoinLoadTime] ... universeid:<id> in the log names the game.\n\n"
        "This bridge adds the identity files, the permission dialog and the X11 window\n"
        "controls (move/resize, title, transparency, borderless fullscreen) for Sober\n"
        "(Flatpak org.vinegarhq.Sober).\n\n"
        "Settings: ~/.config/sabyos-funkstrap/config.json\n"
        "State:    ~/.local/state/sabyos/funkstrap-bridge.log\n\n"
        "Usage:\n"
        "  sabyos-funkstrap-bridge --daemon [--background]\n"
        "  sabyos-funkstrap-bridge --write-identity\n"
        "  sabyos-funkstrap-bridge --status\n");
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QStringList args;
    for (int i = 1; i < argc; ++i) args.append(QString::fromLocal8Bit(argv[i]));
    if (args.contains(QStringLiteral("--background"))) VERBOSE = false;
    signal(SIGTERM, onSignal);
    signal(SIGINT, onSignal);
    if (args.isEmpty() || args.contains(QStringLiteral("--daemon"))) {
        Bridge bridge;
        return bridge.run();
    }
    if (args.contains(QStringLiteral("--write-identity"))) {
        const FunkConfig cfg = loadConfig();
        const QStringList dirs = updateExposed(cfg, 0);
        if (!args.contains(QStringLiteral("--quiet"))) {
            QTextStream(stdout) << "Funkstrap identity written to: "
                                << (dirs.isEmpty() ? QStringLiteral("no Sober folder") : dirs.join(", ")) << "\n";
        }
        return 0;
    }
    if (args.contains(QStringLiteral("--status"))) {
        QTextStream(stdout) << dumpJson(statusJson()) << "\n";
        return 0;
    }
    if (args.contains(QStringLiteral("--help")) || args.contains(QStringLiteral("-h"))) {
        QTextStream(stdout) << docText();
        return 0;
    }
    QTextStream(stderr) << "Unknown option. Try --help.\n";
    return 2;
}

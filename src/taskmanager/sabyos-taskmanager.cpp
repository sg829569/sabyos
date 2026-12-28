// sabyOS Task Manager - C++ / Qt5 Widgets (no Python)
//
// Pages: Processes, Performance, App history, Startup apps, Users, Details,
// Services. Reads /proc directly (no psutil, no Python). Colors come from the
// active sabyOS desktop theme (/etc/sabyos/theme: saby-green | dex-pink).
//
// Build: see build.sh in this folder.
#include <QtWidgets>
#include <QtGui>
#include <QtCore>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QProcess>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <vector>

#include <dirent.h>
#include <pwd.h>
#include <signal.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>
#include <utmpx.h>

// ---------------------------------------------------------------------------
// Theme palette (same values as /usr/lib/python3/dist-packages/sabyos_theme.py)
// ---------------------------------------------------------------------------

struct Theme {
    QString id;
    QString name;
    QString iconTheme;
    QHash<QString, QString> c;

    static QString root() {
        QByteArray r = qgetenv("SABYOS_ROOT");
        return QString::fromLocal8Bit(r).trimmed();
    }

    static QString normalize(QString value) {
        value = value.trimmed().toLower().replace('_', '-');
        if (value == "dex-pink" || value == "pink" || value == "dexpink") return "dex-pink";
        return "saby-green";
    }

    static QHash<QString, QString> green() {
        return {
            {"bg", "#07110c"}, {"bg_card", "#0c1a13"}, {"bg_card_hover", "#0f2118"},
            {"bg_log", "#050d09"}, {"bg_field", "#0e1e16"}, {"border", "#1e4030"},
            {"border_soft", "#28513c"}, {"border_input", "#2a4d3b"},
            {"accent", "#2be879"}, {"accent_hover", "#54f294"}, {"accent_text", "#04110b"},
            {"text", "#e8f6ee"}, {"text_bright", "#f2fff8"}, {"text_title", "#f2fff8"},
            {"text_card_title", "#d9ffe9"}, {"text_sub", "#b9e6cf"},
            {"text_muted", "#94bfa8"}, {"text_disabled", "#5d7c6b"},
            {"good", "#7cf2ae"}, {"warn", "#ffd27a"}, {"err", "#ff8a97"},
            {"button_bg", "#10241a"}, {"button_hover_bg", "#173b2a"},
            {"scroll", "#2a5942"}, {"selection_bg", "#174a33"},
            {"item_selected", "#2e3d35"}, {"item_selected_text", "#ffffff"},
            {"button_accent", "#1f6f4a"}, {"graph_bg", "#1e1e1e"}, {"graph_grid", "#303030"},
            {"text_disabled_dim", "#777777"},
        };
    }

    static QHash<QString, QString> pink() {
        return {
            {"bg", "#2a0a1f"}, {"bg_card", "#3a1028"}, {"bg_card_hover", "#4a1634"},
            {"bg_log", "#200815"}, {"bg_field", "#320d23"}, {"border", "#6b2550"},
            {"border_soft", "#7e2f5f"}, {"border_input", "#8a3568"},
            {"accent", "#ff529e"}, {"accent_hover", "#ff78b6"}, {"accent_text", "#2a0a1f"},
            {"text", "#ffe0f2"}, {"text_bright", "#fff0f8"}, {"text_title", "#fff0f8"},
            {"text_card_title", "#ffd3ea"}, {"text_sub", "#f5bbd8"},
            {"text_muted", "#d69bbb"}, {"text_disabled", "#8f6480"},
            {"good", "#ff9ccb"}, {"warn", "#ffd27a"}, {"err", "#ff8a97"},
            {"button_bg", "#451433"}, {"button_hover_bg", "#5a1b42"},
            {"scroll", "#7a2f5a"}, {"selection_bg", "#6b1b4a"},
            {"item_selected", "#5a1b42"}, {"item_selected_text", "#fff0f8"},
            {"button_accent", "#8f1f5c"}, {"graph_bg", "#200815"}, {"graph_grid", "#4a1a36"},
            {"text_disabled_dim", "#8f6480"},
        };
    }

    static Theme load() {
        Theme t;
        QString state = QString::fromLocal8Bit(qgetenv("SABYOS_THEME")).trimmed();
        if (state.isEmpty()) {
            QFile f(root() + "/etc/sabyos/theme");
            if (f.open(QIODevice::ReadOnly | QIODevice::Text))
                state = QString::fromUtf8(f.readAll()).trimmed();
        }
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

    QString color(const QString &token) const { return c.value(token, "#ff00ff"); }

    QString qss(QString tpl) const {
        static const QRegularExpression rx("@([a-z_0-9]+)");
        QRegularExpressionMatchIterator it = rx.globalMatch(tpl);
        // Replace from the end so earlier offsets stay valid.
        QVector<QRegularExpressionMatch> matches;
        while (it.hasNext()) matches.append(it.next());
        for (int i = matches.size() - 1; i >= 0; --i) {
            const auto &m = matches.at(i);
            const QString token = m.captured(1);
            if (c.contains(token))
                tpl.replace(m.capturedStart(), m.capturedLength(), c.value(token));
        }
        return tpl;
    }
};

static Theme gTheme;

static QString rootPath(const QString &path) { return Theme::root() + path; }

static QString themedIconPath(const QString &name, int size) {
    const QString base = rootPath("/usr/share/icons/" + gTheme.iconTheme);
    for (int s : {size, 256, 128, 64, 48, 32, 24, 22, 16}) {
        QString p = QString("%1/%2x%2/apps/%3.png").arg(base).arg(s).arg(name);
        if (QFile::exists(p)) return p;
    }
    for (int s : {size, 256, 128, 64, 48, 32, 24}) {
        QString p = QString("%1/usr/share/icons/hicolor/%2x%2/apps/%3.png").arg(Theme::root()).arg(s).arg(name);
        if (QFile::exists(p)) return p;
    }
    return QString();
}

static QIcon appIcon(const QString &name, int size, QStyle::StandardPixmap fallback) {
    QString p = themedIconPath(name, size);
    QIcon icon;
    if (!p.isEmpty()) icon = QIcon(p);
    if (icon.isNull()) icon = QIcon::fromTheme(name);
    if (icon.isNull()) icon = QApplication::style()->standardIcon(fallback);
    return icon;
}

static QString sabyosVersion() {
    QFile f(rootPath("/etc/sabyos-release"));
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        while (!f.atEnd()) {
            QString line = QString::fromUtf8(f.readLine()).trimmed();
            if (line.startsWith("SABYOS_VERSION="))
                return line.mid(14).trimmed().remove('"');
        }
    }
    return QString();
}

static QString fmtBytes(double n) {
    if (!(n >= 0.0)) return "-";
    const char *units[] = {"B", "KB", "MB", "GB", "TB"};
    for (int i = 0; i < 5; ++i) {
        if (n < 1024.0 || i == 4) {
            if (i <= 1) return QString::number(qRound64(n)) + " " + units[i];
            return QString::number(n, 'f', 1) + " " + units[i];
        }
        n /= 1024.0;
    }
    return "-";
}

static QString fmtTime(double seconds) {
    long s = long(seconds);
    if (s < 0) s = 0;
    long h = s / 3600, m = (s % 3600) / 60, sec = s % 60;
    return QString("%1:%2:%3").arg(h).arg(m, 2, 10, QChar('0')).arg(sec, 2, 10, QChar('0'));
}

static QString statusText(QChar st) {
    switch (st.unicode()) {
    case 'R': return "Running";
    case 'S': return "Sleeping";
    case 'D': return "Disk sleep";
    case 'Z': return "Zombie";
    case 'T': return "Stopped";
    case 't': return "Tracing stop";
    case 'W': return "Waking";
    case 'X': case 'x': return "Dead";
    case 'I': return "Idle";
    case 'K': return "Wakekill";
    case 'P': return "Parked";
    case 'L': return "Locked";
    default: return QString(st).toUpper();
    }
}

static QString readFileText(const QString &path, qint64 maxSize = 1 << 20) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return QString();
    return QString::fromLocal8Bit(f.read(maxSize));
}

// ---------------------------------------------------------------------------
// System data (/proc, /sys, statvfs, utmpx)
// ---------------------------------------------------------------------------

struct MemInfo {
    double total = 0, used = 0, available = 0, cached = 0, free = 0;
    double swapTotal = 0, swapUsed = 0;
    int percent = 0, swapPercent = 0;
};

struct DiskInfo {
    bool ok = false;
    double total = 0, used = 0, free = 0;
    int percent = 0;
    QString device = "/";
};

struct NetInfo {
    bool ok = false;
    double sent = 0, recv = 0;       // total bytes since boot
    double sentRate = 0, recvRate = 0; // bytes/s
};

class SystemStats {
public:
    int ncpu = 1;
    quint64 clkTck = 100;
    quint64 prevTotal = 0, prevIdle = 0;
    QVector<quint64> prevCoreTotal, prevCoreIdle;
    QHash<int, quint64> prevProcTicks;
    double lastCpu = 0.0;
    QVector<double> lastPerCore;
    double lastNetTime = 0.0;
    bool haveNet = false;
    double prevNetTx = 0, prevNetRx = 0;
    double lastNetTxRate = 0, lastNetRxRate = 0;
    double lastNetTotalRate = 0;

    SystemStats() {
        ncpu = std::max(1u, std::thread::hardware_concurrency());
        long t = sysconf(_SC_CLK_TCK);
        if (t > 0) clkTck = quint64(t);
        sampleCpu();
    }

    void sampleCpu() {
        QFile f("/proc/stat");
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return;
        bool first = prevTotal == 0;
        QVector<quint64> coreTotal, coreIdle;
        int idx = -1;
        // /proc files report size 0, so QFile::atEnd() is not reliable there:
        // read until readLine() returns an empty line at end of file.
        forever {
            QByteArray line = f.readLine().trimmed();
            if (line.isEmpty()) break;
            if (!line.startsWith("cpu")) continue;
            QList<QByteArray> parts = line.simplified().split(' ');
            if (parts.size() < 5) continue;
            bool isTotal = (parts[0] == "cpu");
            quint64 total = 0, idle = 0;
            for (int i = 1; i < parts.size() && i <= 8; ++i) {
                quint64 v = parts[i].toULongLong();
                if (i == 4 || i == 5) idle += v; // idle + iowait
                total += v;
            }
            if (isTotal) {
                if (!first) {
                    quint64 dt = total > prevTotal ? total - prevTotal : 0;
                    quint64 di = idle > prevIdle ? idle - prevIdle : 0;
                    lastCpu = dt > 0 ? qBound(0.0, double(dt - di) * 100.0 / double(dt), 100.0) : 0.0;
                }
                prevTotal = total;
                prevIdle = idle;
            } else {
                idx++;
                coreTotal.append(total);
                coreIdle.append(idle);
            }
        }
        if (!first && !coreTotal.isEmpty()) {
            QVector<double> per;
            for (int i = 0; i < coreTotal.size(); ++i) {
                double v = 0.0;
                if (i < prevCoreTotal.size()) {
                    quint64 dt = coreTotal[i] > prevCoreTotal[i] ? coreTotal[i] - prevCoreTotal[i] : 0;
                    quint64 di = coreIdle[i] > prevCoreIdle[i] ? coreIdle[i] - prevCoreIdle[i] : 0;
                    if (dt > 0) v = qBound(0.0, double(dt - di) * 100.0 / double(dt), 100.0);
                }
                per.append(v);
            }
            lastPerCore = per;
        }
        prevCoreTotal = coreTotal;
        prevCoreIdle = coreIdle;
    }

    double cpuPercent() {
        sampleCpu();
        return lastCpu;
    }

    QVector<double> perCorePercent() const { return lastPerCore; }

    QString cpuFreqText() {
        QFile f("/proc/cpuinfo");
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return "-";
        double sum = 0.0;
        int n = 0;
        forever {
            QByteArray line = f.readLine();
            if (line.isEmpty()) break;
            if (line.startsWith("cpu MHz")) {
                QByteArray v = line.mid(line.indexOf(':') + 1).trimmed();
                bool ok = false;
                double mhz = v.toDouble(&ok);
                if (ok) { sum += mhz; n++; }
            }
        }
        if (n == 0) return "-";
        return QString::number(sum / n / 1000.0, 'f', 2) + " GHz";
    }

    static MemInfo memory() {
        MemInfo m;
        QFile f("/proc/meminfo");
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return m;
        double mtotal = 0, mfree = 0, mavail = 0, buffers = 0, cached = 0, sreclaim = 0, shmem = 0;
        double stotal = 0, sfree = 0;
        forever {
            QByteArray line = f.readLine();
            if (line.isEmpty()) break;
            int c = line.indexOf(':');
            if (c < 0) continue;
            QByteArray key = line.left(c);
            QList<QByteArray> parts = line.mid(c + 1).simplified().split(' ');
            if (parts.isEmpty()) continue;
            double kb = parts[0].toDouble();
            if (key == "MemTotal") mtotal = kb * 1024.0;
            else if (key == "MemFree") mfree = kb * 1024.0;
            else if (key == "MemAvailable") mavail = kb * 1024.0;
            else if (key == "Buffers") buffers = kb * 1024.0;
            else if (key == "Cached") cached = kb * 1024.0;
            else if (key == "SReclaimable") sreclaim = kb * 1024.0;
            else if (key == "Shmem") shmem = kb * 1024.0;
            else if (key == "SwapTotal") stotal = kb * 1024.0;
            else if (key == "SwapFree") sfree = kb * 1024.0;
        }
        double cache = qMax(0.0, cached + sreclaim - shmem);
        m.total = qMax(0.0, mtotal);
        m.used = qBound(0.0, m.total - mfree - buffers - cache, m.total);
        m.available = qBound(0.0, mavail, m.total);
        m.cached = qMax(0.0, cached + buffers);
        m.free = qMax(0.0, m.total - m.used);
        m.percent = m.total > 0 ? int(std::lround(m.used * 100.0 / m.total)) : 0;
        m.percent = qBound(0, m.percent, 100);
        m.swapTotal = qMax(0.0, stotal);
        m.swapUsed = qBound(0.0, stotal - sfree, m.swapTotal);
        m.swapPercent = m.swapTotal > 0 ? int(std::lround(m.swapUsed * 100.0 / m.swapTotal)) : 0;
        return m;
    }

    static DiskInfo disk() {
        DiskInfo d;
        struct statvfs st;
        if (statvfs("/", &st) != 0) return d;
        double fr = st.f_frsize ? double(st.f_frsize) : 4096.0;
        d.total = double(st.f_blocks) * fr;
        d.free = double(st.f_bavail) * fr;
        double used = double(st.f_blocks - st.f_bfree) * fr;
        d.used = used;
        double denom = used + d.free;
        d.percent = denom > 0 ? int(std::lround(used * 100.0 / denom)) : 0;
        d.percent = qBound(0, d.percent, 100);
        d.ok = true;
        return d;
    }

    NetInfo network() {
        NetInfo n;
        QFile f("/proc/net/dev");
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return n;
        double rx = 0, tx = 0;
        bool any = false;
        forever {
            QByteArray line = f.readLine();
            if (line.isEmpty()) break;
            int c = line.indexOf(':');
            if (c < 0) continue;
            QByteArray name = line.left(c).trimmed();
            if (name == "lo" || name.isEmpty()) continue;
            QList<QByteArray> p = line.mid(c + 1).simplified().split(' ');
            if (p.size() < 9) continue;
            rx += p[0].toDouble();
            tx += p[8].toDouble();
            any = true;
        }
        if (!any) return n;
        n.ok = true;
        n.sent = tx;
        n.recv = rx;
        double now = QDateTime::currentMSecsSinceEpoch() / 1000.0;
        double dt = now - lastNetTime;
        if (haveNet && dt > 0.2) {
            lastNetTxRate = qMax(0.0, tx - prevNetTx) / dt;
            lastNetRxRate = qMax(0.0, rx - prevNetRx) / dt;
        } else if (!haveNet) {
            lastNetTxRate = lastNetRxRate = 0.0;
        }
        if (dt >= 0.2) {
            lastNetTime = now;
            prevNetTx = tx;
            prevNetRx = rx;
            haveNet = true;
        }
        n.sentRate = lastNetTxRate;
        n.recvRate = lastNetRxRate;
        lastNetTotalRate = (lastNetTxRate + lastNetRxRate) / 1024.0;
        return n;
    }

    struct RawProc {
        int pid = 0;
        QString name;
        QChar state = '?';
        quint64 ticks = 0;
        quint64 rss = 0; // bytes
        int threads = 1;
        uid_t uid = 0;
        QString exe;
        double cpu = 0.0;
        double cpuTime = 0.0; // seconds
    };

    QVector<RawProc> scanProcesses(double dtSeconds = 1.5) {
        QVector<RawProc> list;
        DIR *dir = opendir("/proc");
        if (!dir) return list;
        QSet<int> alive;
        struct dirent *ent;
        while ((ent = readdir(dir)) != nullptr) {
            bool ok = false;
            int pid = QByteArray(ent->d_name).toInt(&ok);
            if (!ok || pid <= 0) continue;
            RawProc r;
            r.pid = pid;
            QString statPath = QString("/proc/%1/stat").arg(pid);
            QString stat = readFileText(statPath, 8192);
            if (stat.isEmpty()) continue;
            int open = stat.indexOf('(');
            int close = stat.lastIndexOf(')');
            if (open < 0 || close < 0 || close <= open) continue;
            r.name = stat.mid(open + 1, close - open - 1);
            QList<QString> tok = stat.mid(close + 1).trimmed().split(' ', Qt::SkipEmptyParts);
            if (tok.size() < 22) continue;
            r.state = tok[0].isEmpty() ? QChar('?') : tok[0][0];
            quint64 utime = tok[11].toULongLong();
            quint64 stime = tok[12].toULongLong();
            r.threads = tok[17].toInt();
            r.rss = tok[21].toULongLong() * quint64(sysconf(_SC_PAGESIZE));
            r.ticks = utime + stime;
            r.cpuTime = double(r.ticks) / double(clkTck);
            alive.insert(pid);
            // owning user (read only when the file can be read)
            QFile sf(statPath);
            if (sf.open(QIODevice::ReadOnly)) {
                QByteArray line = sf.readLine();
                close = line.lastIndexOf(')');
                if (close > 0) {
                    QList<QByteArray> t = line.mid(close + 1).trimmed().split(' ');
                    // uid is field 12 of the original stat line (tokens[8] here)
                    int close2 = line.indexOf(')');
                    Q_UNUSED(close2);
                    QList<QByteArray> full = line.trimmed().split(' ');
                    Q_UNUSED(full);
                    if (t.size() > 9) r.uid = uid_t(t[8].toUInt());
                }
            }
            if (r.uid == 0) {
                // fall back to the owner of /proc/<pid>
                QFileInfo fi(statPath);
                r.uid = fi.ownerId();
            }
            r.exe = QFile::symLinkTarget(QString("/proc/%1/exe").arg(pid));
            list.append(r);
        }
        closedir(dir);
        // forget dead pids
        for (auto it = prevProcTicks.begin(); it != prevProcTicks.end();) {
            if (!alive.contains(it.key())) it = prevProcTicks.erase(it);
            else ++it;
        }
        double denom = qMax(0.05, dtSeconds) * double(clkTck) * double(ncpu) / 100.0;
        for (RawProc &r : list) {
            auto it = prevProcTicks.constFind(r.pid);
            if (it != prevProcTicks.constEnd()) {
                quint64 delta = r.ticks >= it.value() ? r.ticks - it.value() : 0;
                r.cpu = delta > 0 ? double(delta) / denom : 0.0;
            }
        }
        for (const RawProc &r : list) prevProcTicks.insert(r.pid, r.ticks);
        return list;
    }
};

static QString userNameForUid(uid_t uid) {
    struct passwd *pw = getpwuid(uid);
    if (pw && pw->pw_name) return QString::fromLocal8Bit(pw->pw_name);
    return QString::number(uid);
}

// ---------------------------------------------------------------------------
// Sparkline chart
// ---------------------------------------------------------------------------

class Sparkline : public QWidget {
public:
    explicit Sparkline(const QString &colorToken = "accent", bool autoScale = false)
        : QWidget(nullptr), mColorToken(colorToken), mAuto(autoScale), mValues(60, 0.0) {
        setMinimumHeight(170);
    }

    void push(double value) {
        mValues.pop_front();
        mValues.push_back(value > 0.0 ? value : 0.0);
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const int w = width(), h = height();
        p.fillRect(rect(), QColor(gTheme.color("graph_bg")));
        p.setPen(QPen(QColor(gTheme.color("graph_grid")), 1));
        for (int i = 1; i < 5; ++i) {
            int y = int(h * i / 5);
            p.drawLine(0, y, w, y);
        }
        double top = 100.0;
        if (mAuto) {
            top = 100.0;
            for (double v : mValues) top = qMax(top, v);
        }
        const int n = mValues.size();
        if (n > 1) {
            QVector<QPointF> pts;
            pts.reserve(n);
            for (int i = 0; i < n; ++i) {
                double v = qMin(mValues[i], top);
                pts.append(QPointF(i * double(w) / double(n - 1),
                                   h - 4 - (v / top) * (h - 12)));
            }
            QPainterPath fill;
            fill.moveTo(0, h);
            fill.lineTo(pts[0]);
            for (int i = 1; i < pts.size(); ++i) fill.lineTo(pts[i]);
            fill.lineTo(w, h);
            fill.closeSubpath();
            QColor col(gTheme.color(mColorToken));
            col.setAlpha(55);
            p.fillPath(fill, col);
            QPainterPath line;
            line.moveTo(pts[0]);
            for (int i = 1; i < pts.size(); ++i) line.lineTo(pts[i]);
            p.setPen(QPen(QColor(gTheme.color(mColorToken)), 2));
            p.drawPath(line);
        }
    }

private:
    QString mColorToken;
    bool mAuto;
    std::deque<double> mValues;
};

// ---------------------------------------------------------------------------
// QSS template (tokens come from Theme::qss)
// ---------------------------------------------------------------------------

static const char *STYLE = R"QSS(
* { font-family: "Ubuntu", "DejaVu Sans", sans-serif; font-size: 10pt; }
QMainWindow, QWidget#root { background: @bg; color: @text; }
QFrame#sidebar { background: @bg_card; border-right: 1px solid @border; }
QLabel#appTitle { font-size: 15pt; font-weight: 600; color: @text_title; padding: 4px 2px; }
QLabel#brand { color: @text_muted; font-size: 8pt; padding: 4px 4px; }
QListWidget#nav { background: transparent; border: none; outline: none; }
QListWidget#nav::item { padding: 10px 12px; margin: 2px 8px; border-radius: 6px; color: @text; }
QListWidget#nav::item:selected { background: @item_selected; color: @item_selected_text; border-left: 3px solid @accent; }
QListWidget#nav::item:hover:!selected { background: @button_bg; }
QListWidget#subnav { background: transparent; border: none; outline: none; }
QListWidget#subnav::item { padding: 8px 10px; margin: 2px 6px; border-radius: 6px; color: @text_sub; }
QListWidget#subnav::item:selected { background: @item_selected; color: @item_selected_text; }
QLabel#pageTitle { font-size: 19pt; font-weight: 600; color: @text_bright; }
QLabel#bigValue { font-size: 30pt; font-weight: 600; color: @text_bright; }
QLabel#subtle { color: @text_muted; }
QLabel#statLabel { color: @text_sub; }
QLineEdit, QPushButton, QComboBox {
    background: @bg_field; color: @text; border: 1px solid @border_input;
    border-radius: 6px; padding: 6px 10px;
}
QLineEdit:focus { border: 1px solid @accent; }
QPushButton:hover { background: @button_hover_bg; border-color: @border_soft; }
QPushButton#accent { background: @button_accent; border-color: @accent; }
QPushButton#accent:hover { background: @accent_hover; }
QPushButton:disabled { color: @text_disabled_dim; }
QTreeWidget, QTableWidget {
    background: @bg_card; alternate-background-color: @bg_card_hover; color: @text;
    border: 1px solid @graph_grid; border-radius: 6px; gridline-color: @border;
    selection-background-color: @selection_bg; selection-color: @item_selected_text;
}
QHeaderView::section {
    background: @button_bg; color: @text_sub; border: none;
    border-bottom: 1px solid @border_soft; padding: 7px 8px; font-weight: 600;
}
QTableCornerButton::section { background: @button_bg; border: none; }
QScrollBar:vertical { background: @bg; width: 10px; }
QScrollBar::handle:vertical { background: @scroll; border-radius: 4px; min-height: 24px; }
QScrollBar::add-line, QScrollBar::sub-line { height: 0; width: 0; }
QFrame#card { background: @bg_card; border: 1px solid @graph_grid; border-radius: 8px; }
QStatusBar { background: @bg_card; color: @text_muted; }
)QSS";

// ---------------------------------------------------------------------------
// Processes page
// ---------------------------------------------------------------------------

class ProcessesPage : public QWidget {
public:
    explicit ProcessesPage(SystemStats *stats) : QWidget(nullptr), mStats(stats) {
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(18, 16, 18, 14);
        layout->setSpacing(10);
        auto *head = new QHBoxLayout();
        auto *title = new QLabel("Processes");
        title->setObjectName("pageTitle");
        head->addWidget(title);
        head->addStretch(1);
        mSearch = new QLineEdit();
        mSearch->setPlaceholderText("Search name or PID");
        mSearch->setFixedWidth(240);
        head->addWidget(mSearch);
        mEndBtn = new QPushButton("End task");
        mEndBtn->setObjectName("accent");
        mEndBtn->setEnabled(false);
        head->addWidget(mEndBtn);
        layout->addLayout(head);

        mTable = new QTreeWidget();
        mTable->setColumnCount(5);
        mTable->setHeaderLabels({"Name", "PID", "Status", "CPU", "Memory"});
        mTable->setRootIsDecorated(false);
        mTable->setAlternatingRowColors(true);
        mTable->setSelectionMode(QAbstractItemView::SingleSelection);
        mTable->setSelectionBehavior(QAbstractItemView::SelectRows);
        mTable->setUniformRowHeights(true);
        auto *hdr = mTable->header();
        hdr->setSectionResizeMode(0, QHeaderView::Stretch);
        for (int col = 1; col < 5; ++col)
            hdr->setSectionResizeMode(col, QHeaderView::ResizeToContents);
        layout->addWidget(mTable, 1);

        mSummary = new QLabel("Loading...");
        mSummary->setObjectName("subtle");
        layout->addWidget(mSummary);

        connect(mSearch, &QLineEdit::textChanged, this, [this](const QString &) { refresh(); });
        connect(mTable, &QTreeWidget::itemSelectionChanged, this, [this] { selectionChanged(); });
        connect(mEndBtn, &QPushButton::clicked, this, [this] { endTask(); });
        mIcon = appIcon("application-x-executable", 16, QStyle::SP_FileIcon);
        refresh();
    }

    void selectionChanged() {
        // Hotfix 43: refresh() clears and rebuilds the table every 1.5 s.
        // clear() emits itemSelectionChanged with no selected items, which
        // used to set mSelectedPid = -1. The highlight then vanished after
        // one refresh and the End task button was disabled. Ignore the
        // signals that come from our own rebuild.
        if (mRefreshing) return;
        auto items = mTable->selectedItems();
        bool ok = false;
        mSelectedPid = -1;
        if (!items.isEmpty()) {
            int pid = items.first()->text(1).toInt(&ok);
            if (ok) mSelectedPid = pid;
        }
        mEndBtn->setEnabled(mSelectedPid > 0 && !mEnding);
    }

    void refresh() {
        if (!isVisible()) return;
        const QString query = mSearch->text().trimmed().toLower();
        QVector<SystemStats::RawProc> procs = mStats->scanProcesses(1.5);
        struct Row { QString name; int pid; QString status; double cpu; quint64 rss; };
        QVector<Row> rows;
        int totalPids = 0;
        for (const auto &p : procs) {
            totalPids++;
            if (!query.isEmpty()) {
                if (!p.name.toLower().contains(query) && query != QString::number(p.pid))
                    continue;
            }
            rows.append({p.name.isEmpty() ? QString("?") : p.name, p.pid,
                         statusText(p.state), p.cpu, p.rss});
        }
        std::sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) {
            if (a.cpu != b.cpu) return a.cpu > b.cpu;
            return a.rss > b.rss;
        });
        if (rows.size() > 200) rows.resize(200);
        int scroll = mTable->verticalScrollBar()->value();
        mRefreshing = true;
        mTable->setUpdatesEnabled(false);
        mTable->clear();
        bool restored = false;
        for (const Row &r : rows) {
            auto *item = new QTreeWidgetItem(mTable);
            item->setText(0, r.name);
            item->setText(1, QString::number(r.pid));
            item->setText(2, r.status);
            item->setText(3, QString::number(r.cpu, 'f', 1) + "%");
            item->setText(4, QString::number(r.rss / 1048576.0, 'f', 1) + " MB");
            if (!mIcon.isNull()) item->setIcon(0, mIcon);
            item->setTextAlignment(3, Qt::AlignRight | Qt::AlignVCenter);
            item->setTextAlignment(4, Qt::AlignRight | Qt::AlignVCenter);
            if (mSelectedPid == r.pid) {
                mTable->setCurrentItem(item);
                item->setSelected(true);
                restored = true;
            }
        }
        if (!restored) mSelectedPid = -1;
        mRefreshing = false;
        mTable->setUpdatesEnabled(true);
        mTable->verticalScrollBar()->setValue(scroll);
        mEndBtn->setEnabled(mSelectedPid > 0 && !mEnding);
        MemInfo mem = SystemStats::memory();
        mSummary->setText(QString("%1 processes (showing %2)   \u2022   CPU %3%   \u2022   Memory %4% (%5 of %6)")
                              .arg(totalPids).arg(rows.size()).arg(int(mStats->lastCpu))
                              .arg(mem.percent).arg(fmtBytes(mem.used), fmtBytes(mem.total)));
    }

    void endTask() {
        if (mSelectedPid <= 0 || mEnding) return;
        mEndingPid = mSelectedPid;
        mEndingName = readFileText(QString("/proc/%1/comm").arg(mEndingPid)).trimmed();
        if (mEndingName.isEmpty()) mEndingName = QString("PID %1").arg(mEndingPid);
        mEnding = true;
        mEndBtn->setEnabled(false);
        mSummary->setText(QString("Ending %1 (PID %2)...").arg(mEndingName).arg(mEndingPid));
        // Hotfix 43: run the helper asynchronously, so the window does not
        // freeze for 2 s. The helper also stops systemd services (for example
        // ollama.service), ends child processes and uses administrator rights
        // through sabyos-admin-run when the process belongs to root.
        QProcess *proc = new QProcess(this);
        mKillProc = proc;
        connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                [this](int code, QProcess::ExitStatus status) { finishKill(code, status); });
        connect(proc, &QProcess::errorOccurred, this,
                [this](QProcess::ProcessError err) {
                    if (err == QProcess::FailedToStart && mKillProc)
                        finishKill(-1, QProcess::CrashExit);
                });
        proc->start("/usr/local/bin/sabyos-kill",
                    QStringList() << QString::number(mEndingPid) << "--json");
    }

    void finishKill(int code, QProcess::ExitStatus status) {
        if (!mKillProc) return;
        QProcess *proc = mKillProc;
        mKillProc = nullptr;
        QByteArray out = proc->readAllStandardOutput();
        QByteArray errOut = proc->readAllStandardError();
        proc->deleteLater();
        bool ok = false;
        QString msg, err;
        const QList<QByteArray> lines = out.split('\n');
        for (int i = lines.size() - 1; i >= 0; --i) {
            QByteArray line = lines.at(i).trimmed();
            if (!line.startsWith('{')) continue;
            QJsonParseError pe;
            QJsonDocument doc = QJsonDocument::fromJson(line, &pe);
            if (pe.error != QJsonParseError::NoError || !doc.isObject()) continue;
            QJsonObject obj = doc.object();
            ok = obj.value("ok").toBool(false);
            msg = obj.value("message").toString();
            err = obj.value("error").toString();
            break;
        }
        if (msg.isEmpty() && err.isEmpty()) {
            if (status == QProcess::CrashExit && out.isEmpty() && errOut.isEmpty())
                err = "the helper /usr/local/bin/sabyos-kill could not be started";
            else
                err = QString::fromLocal8Bit(errOut).trimmed();
            if (err.isEmpty()) err = QString("the helper failed (exit code %1)").arg(code);
        }
        int pid = mEndingPid;
        QString name = mEndingName;
        mEnding = false;
        if (ok) {
            if (msg.isEmpty()) msg = QString("Ended %1 (PID %2).").arg(name).arg(pid);
            mSummary->setText(msg);
            if (mSelectedPid == pid) mSelectedPid = -1;
            mEndBtn->setEnabled(false);
        } else {
            mSummary->setText(QString("Could not end %1 (PID %2): %3").arg(name).arg(pid).arg(err));
            mEndBtn->setEnabled(mSelectedPid > 0);
        }
        refresh();
    }

private:
    SystemStats *mStats;
    QLineEdit *mSearch;
    QPushButton *mEndBtn;
    QTreeWidget *mTable;
    QLabel *mSummary;
    QIcon mIcon;
    int mSelectedPid = -1;
    bool mRefreshing = false;
    bool mEnding = false;
    int mEndingPid = -1;
    QString mEndingName;
    QProcess *mKillProc = nullptr;
};

// ---------------------------------------------------------------------------
// Performance page
// ---------------------------------------------------------------------------

class PerformancePage : public QWidget {
public:
    explicit PerformancePage(SystemStats *stats) : QWidget(nullptr), mStats(stats) {
        mLastTime = QDateTime::currentMSecsSinceEpoch() / 1000.0;
        mCpuPercent = mStats->cpuPercent();
        auto *layout = new QHBoxLayout(this);
        layout->setContentsMargins(18, 16, 18, 14);
        layout->setSpacing(14);

        mSubnav = new QListWidget();
        mSubnav->setObjectName("subnav");
        mSubnav->setFixedWidth(140);
        mSubnav->addItems({"CPU", "Memory", "Disk", "Network"});
        mSubnav->setCurrentRow(0);
        layout->addWidget(mSubnav);

        auto *right = new QVBoxLayout();
        right->setSpacing(10);
        mTitle = new QLabel("CPU");
        mTitle->setObjectName("pageTitle");
        right->addWidget(mTitle);
        mBig = new QLabel("0%");
        mBig->setObjectName("bigValue");
        right->addWidget(mBig);
        mSubtitle = new QLabel("");
        mSubtitle->setObjectName("subtle");
        right->addWidget(mSubtitle);

        mChartStack = new QStackedWidget();
        const char *metrics[] = {"CPU", "Memory", "Disk", "Network"};
        for (const char *m : metrics) {
            QString key(m);
            auto *chart = new Sparkline("accent", key == "Network");
            mCharts.insert(key, chart);
            mChartStack->addWidget(chart);
        }
        right->addWidget(mChartStack, 1);
        mStatsLabel = new QLabel("");
        mStatsLabel->setObjectName("statLabel");
        mStatsLabel->setWordWrap(true);
        right->addWidget(mStatsLabel);
        layout->addLayout(right, 1);

        connect(mSubnav, &QListWidget::currentRowChanged, this, [this](int row) { showMetric(row); });
        showMetric(0);
    }

    void showMetric(int index) {
        index = qBound(0, index, 3);
        const QString metric = mMetrics.value(index);
        mTitle->setText(metric);
        mChartStack->setCurrentWidget(mCharts.value(metric));
        updateText(metric, -1.0, false);
    }

    void sample() {
        double now = QDateTime::currentMSecsSinceEpoch() / 1000.0;
        double dt = qMax(0.2, now - mLastTime);
        mLastTime = now;
        double cpu = mStats->cpuPercent();
        mCpuPercent = cpu;
        mCharts.value("CPU")->push(cpu);
        MemInfo vm = SystemStats::memory();
        mCharts.value("Memory")->push(vm.percent);
        DiskInfo du = SystemStats::disk();
        if (du.ok) mCharts.value("Disk")->push(du.percent);
        NetInfo io = mStats->network();
        mNetHistory.pop_front();
        mNetHistory.push_back(mStats->lastNetTotalRate);
        mCharts.value("Network")->push(mStats->lastNetTotalRate);
        Q_UNUSED(dt);
        const QString metric = mMetrics.value(mSubnav->currentRow());
        updateText(metric, cpu, true, &vm, &du, &io);
    }

    void updateText(const QString &metric, double cpu = -1.0, bool haveSample = false,
                    const MemInfo *vmIn = nullptr, const DiskInfo *duIn = nullptr,
                    const NetInfo *ioIn = nullptr) {
        if (cpu < 0.0) cpu = mStats->cpuPercent();
        MemInfo vmLocal;
        if (!vmIn) { vmLocal = SystemStats::memory(); vmIn = &vmLocal; }
        DiskInfo duLocal;
        if (!duIn) { duLocal = SystemStats::disk(); duIn = &duLocal; }
        NetInfo ioLocal;
        if (!ioIn) {
            // read-only net totals (no rate update)
            QFile f("/proc/net/dev");
            if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
                double rx = 0, tx = 0; bool any = false;
                forever {
                    QByteArray line = f.readLine();
                    if (line.isEmpty()) break;
                    int c = line.indexOf(':');
                    if (c < 0) continue;
                    QByteArray name = line.left(c).trimmed();
                    if (name == "lo" || name.isEmpty()) continue;
                    QList<QByteArray> p = line.mid(c + 1).simplified().split(' ');
                    if (p.size() < 9) continue;
                    rx += p[0].toDouble(); tx += p[8].toDouble(); any = true;
                }
                if (any) { ioLocal.ok = true; ioLocal.sent = tx; ioLocal.recv = rx; }
            }
            ioIn = &ioLocal;
        }
        if (metric == "CPU") {
            mBig->setText(QString("%1%").arg(int(cpu)));
            mSubtitle->setText(QString("%1 logical processors  \u2022  %2")
                                   .arg(mStats->ncpu).arg(mStats->cpuFreqText()));
            QStringList cores;
            const auto per = mStats->perCorePercent();
            for (int i = 0; i < per.size(); ++i)
                cores << QString("%1: %2%").arg(i + 1).arg(int(per[i]));
            int threads = 0;
            const auto procs = mStats->scanProcesses(1.5);
            for (const auto &p : procs) threads += p.threads;
            mStatsLabel->setText(QString("Utilization: %1%    Processes: %2    Threads: %3\nPer core: %4")
                                     .arg(int(cpu)).arg(procs.size()).arg(threads)
                                     .arg(cores.isEmpty() ? QString("-") : cores.join("   ")));
        } else if (metric == "Memory") {
            mBig->setText(QString("%1%").arg(vmIn->percent));
            mSubtitle->setText(QString("%1 in use  \u2022  %2 free")
                                   .arg(fmtBytes(vmIn->used), fmtBytes(vmIn->free)));
            mStatsLabel->setText(QString(
                "Total usable: %1    In use: %2    Free: %3    Cached (reusable): %4\n"
                "Available for new apps: %5    Swap: %6 of %7 (%8%)")
                .arg(fmtBytes(vmIn->total), fmtBytes(vmIn->used), fmtBytes(vmIn->free),
                     fmtBytes(vmIn->cached), fmtBytes(vmIn->available),
                     fmtBytes(vmIn->swapUsed), fmtBytes(vmIn->swapTotal)).arg(vmIn->swapPercent));
        } else if (metric == "Disk") {
            mBig->setText(QString("%1%").arg(duIn->ok ? duIn->percent : 0));
            mSubtitle->setText(QString("Disk 0 (/)  \u2022  %1 free of %2")
                                   .arg(duIn->ok ? fmtBytes(duIn->free) : QString("-"),
                                        duIn->ok ? fmtBytes(duIn->total) : QString("-")));
            mStatsLabel->setText(QString("File system: %1\nCapacity: %2    Free: %3    Used: %4")
                                     .arg(duIn->device,
                                          duIn->ok ? fmtBytes(duIn->total) : QString("-"),
                                          duIn->ok ? fmtBytes(duIn->free) : QString("-"),
                                          duIn->ok ? fmtBytes(duIn->used) : QString("-")));
        } else {
            double sentK = ioIn->sentRate / 1024.0;
            double recvK = ioIn->recvRate / 1024.0;
            mBig->setText(QString("%1 KB/s").arg(sentK + recvK, 0, 'f', 0));
            mSubtitle->setText(QString("Send: %1 KB/s  \u2022  Receive: %2 KB/s")
                                   .arg(sentK, 0, 'f', 1).arg(recvK, 0, 'f', 1));
            if (ioIn->ok) {
                mStatsLabel->setText(QString("Sent: %1    Received: %2\nAdapter traffic since boot.")
                                         .arg(fmtBytes(ioIn->sent), fmtBytes(ioIn->recv)));
            } else {
                mStatsLabel->setText("No network adapter found.");
            }
        }
        Q_UNUSED(haveSample);
    }

private:
    SystemStats *mStats;
    QListWidget *mSubnav;
    QLabel *mTitle;
    QLabel *mBig;
    QLabel *mSubtitle;
    QLabel *mStatsLabel;
    QStackedWidget *mChartStack;
    QHash<QString, Sparkline *> mCharts;
    QStringList mMetrics = {"CPU", "Memory", "Disk", "Network"};
    std::deque<double> mNetHistory = std::deque<double>(60, 0.0);
    double mLastTime = 0.0;
    double mCpuPercent = 0.0;
};

// ---------------------------------------------------------------------------
// App history page
// ---------------------------------------------------------------------------

class AppHistoryPage : public QWidget {
public:
    explicit AppHistoryPage(SystemStats *stats) : QWidget(nullptr), mStats(stats) {
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(18, 16, 18, 14);
        auto *title = new QLabel("App history");
        title->setObjectName("pageTitle");
        layout->addWidget(title);
        auto *note = new QLabel("CPU time used by running apps since they started (this boot).");
        note->setObjectName("subtle");
        layout->addWidget(note);
        mTable = new QTableWidget(0, 3);
        mTable->setHorizontalHeaderLabels({"Name", "CPU time", "Memory"});
        mTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        mTable->verticalHeader()->setVisible(false);
        mTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        mTable->setAlternatingRowColors(true);
        layout->addWidget(mTable, 1);
    }

    void refresh() {
        if (!isVisible()) return;
        struct Agg { double cpu = 0.0; quint64 rss = 0; };
        QMap<QString, Agg> apps;
        const auto procs = mStats->scanProcesses(1.5);
        for (const auto &p : procs) {
            const QString name = p.name.isEmpty() ? QString("?") : p.name;
            Agg &a = apps[name];
            a.cpu += p.cpuTime;
            a.rss += p.rss;
        }
        QVector<QPair<QString, Agg>> rows;
        for (auto it = apps.constBegin(); it != apps.constEnd(); ++it)
            rows.append({it.key(), it.value()});
        std::sort(rows.begin(), rows.end(), [](const QPair<QString, Agg> &a, const QPair<QString, Agg> &b) {
            return a.second.cpu > b.second.cpu;
        });
        if (rows.size() > 80) rows.resize(80);
        mTable->setUpdatesEnabled(false);
        mTable->setRowCount(rows.size());
        for (int r = 0; r < rows.size(); ++r) {
            mTable->setItem(r, 0, new QTableWidgetItem(rows[r].first));
            mTable->setItem(r, 1, new QTableWidgetItem(fmtTime(rows[r].second.cpu)));
            mTable->setItem(r, 2, new QTableWidgetItem(
                QString::number(rows[r].second.rss / 1048576.0, 'f', 1) + " MB"));
        }
        mTable->setUpdatesEnabled(true);
    }

private:
    SystemStats *mStats;
    QTableWidget *mTable;
};

// ---------------------------------------------------------------------------
// Startup apps page
// ---------------------------------------------------------------------------

class StartupPage : public QWidget {
public:
    StartupPage() : QWidget(nullptr) {
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(18, 16, 18, 14);
        auto *head = new QHBoxLayout();
        auto *title = new QLabel("Startup apps");
        title->setObjectName("pageTitle");
        head->addWidget(title);
        head->addStretch(1);
        auto *openBtn = new QPushButton("Open startup folder");
        head->addWidget(openBtn);
        layout->addLayout(head);
        mTable = new QTableWidget(0, 3);
        mTable->setHorizontalHeaderLabels({"Name", "Status", "File"});
        mTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
        mTable->verticalHeader()->setVisible(false);
        mTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        mTable->setAlternatingRowColors(true);
        layout->addWidget(mTable, 1);
        auto *note = new QLabel("Move a .desktop file out of the folder to stop it from starting at login.");
        note->setObjectName("subtle");
        layout->addWidget(note);
        connect(openBtn, &QPushButton::clicked, this, [this] {
            QString folder = QDir::homePath() + "/.config/autostart";
            QDir().mkpath(folder);
            QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
        });
        refresh();
    }

    void refresh() {
        struct Entry { QString title; QString status; QString path; };
        QMap<QString, Entry> seen;
        // system entries first, then the user folder (user files override system ones)
        const QStringList folders = {"/etc/xdg/autostart", QDir::homePath() + "/.config/autostart"};
        for (const QString &folder : folders) {
            QDir dir(folder);
            if (!dir.exists()) continue;
            const QStringList names = dir.entryList({"*.desktop"}, QDir::Files, QDir::Name);
            for (const QString &name : names) {
                const QString path = dir.filePath(name);
                QString title = name.left(name.size() - 8);
                bool hidden = false;
                QFile f(path);
                if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
                    bool titleSet = false;
                    while (!f.atEnd()) {
                        QString line = QString::fromUtf8(f.readLine()).trimmed();
                        if (line.startsWith("Name=") && !titleSet) {
                            title = line.mid(5).trimmed();
                            titleSet = true;
                        }
                        if (line == "Hidden=true" || line == "X-GNOME-Autostart-enabled=false")
                            hidden = true;
                    }
                }
                seen.insert(name, {title, hidden ? "Off" : "On", path});
            }
        }
        mTable->setRowCount(seen.size());
        int r = 0;
        for (auto it = seen.constBegin(); it != seen.constEnd(); ++it, ++r) {
            mTable->setItem(r, 0, new QTableWidgetItem(it.value().title));
            mTable->setItem(r, 1, new QTableWidgetItem(it.value().status));
            mTable->setItem(r, 2, new QTableWidgetItem(it.value().path));
        }
    }

private:
    QTableWidget *mTable;
};

// ---------------------------------------------------------------------------
// Users page
// ---------------------------------------------------------------------------

class UsersPage : public QWidget {
public:
    UsersPage() : QWidget(nullptr) {
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(18, 16, 18, 14);
        auto *title = new QLabel("Users");
        title->setObjectName("pageTitle");
        layout->addWidget(title);
        mTable = new QTableWidget(0, 3);
        mTable->setHorizontalHeaderLabels({"User", "Terminal", "Login time"});
        mTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        mTable->verticalHeader()->setVisible(false);
        mTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        mTable->setAlternatingRowColors(true);
        layout->addWidget(mTable, 1);
    }

    void refresh() {
        if (!isVisible()) return;
        struct UserRow { QString name; QString terminal; QString started; };
        QVector<UserRow> users;
        setutxent();
        struct utmpx *u;
        while ((u = getutxent()) != nullptr) {
            if (u->ut_type != USER_PROCESS) continue;
            QString name = QString::fromLocal8Bit(u->ut_user);
            if (name.isEmpty()) continue;
            QString term = QString::fromLocal8Bit(u->ut_line);
            if (term.isEmpty()) term = "Graphical session";
            time_t t = time_t(u->ut_tv.tv_sec);
            struct tm tmv;
            localtime_r(&t, &tmv);
            char buf[32];
            strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", &tmv);
            users.append({name, term, QString::fromLocal8Bit(buf)});
        }
        endutxent();
        mTable->setRowCount(users.size());
        for (int r = 0; r < users.size(); ++r) {
            mTable->setItem(r, 0, new QTableWidgetItem(users[r].name));
            mTable->setItem(r, 1, new QTableWidgetItem(users[r].terminal));
            mTable->setItem(r, 2, new QTableWidgetItem(users[r].started));
        }
    }

private:
    QTableWidget *mTable;
};

// ---------------------------------------------------------------------------
// Details page
// ---------------------------------------------------------------------------

class DetailsPage : public QWidget {
public:
    explicit DetailsPage(SystemStats *stats) : QWidget(nullptr), mStats(stats) {
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(18, 16, 18, 14);
        auto *title = new QLabel("Details");
        title->setObjectName("pageTitle");
        layout->addWidget(title);
        mTable = new QTreeWidget();
        mTable->setColumnCount(8);
        mTable->setHeaderLabels({"Name", "PID", "User", "Status", "CPU", "Memory", "Threads", "Path"});
        mTable->setRootIsDecorated(false);
        mTable->setAlternatingRowColors(true);
        mTable->setUniformRowHeights(true);
        auto *hdr = mTable->header();
        hdr->setSectionResizeMode(7, QHeaderView::Stretch);
        for (int col = 0; col < 7; ++col)
            hdr->setSectionResizeMode(col, QHeaderView::ResizeToContents);
        layout->addWidget(mTable, 1);
        refresh();
    }

    void refresh() {
        if (!isVisible()) return;
        QVector<SystemStats::RawProc> rows = mStats->scanProcesses(1.5);
        std::sort(rows.begin(), rows.end(), [](const SystemStats::RawProc &a, const SystemStats::RawProc &b) {
            return a.cpu > b.cpu;
        });
        if (rows.size() > 250) rows.resize(250);
        mTable->setUpdatesEnabled(false);
        mTable->clear();
        for (const auto &p : rows) {
            auto *item = new QTreeWidgetItem(mTable);
            item->setText(0, p.name.isEmpty() ? QString("?") : p.name);
            item->setText(1, QString::number(p.pid));
            item->setText(2, userNameForUid(p.uid));
            item->setText(3, statusText(p.state));
            item->setText(4, QString::number(p.cpu, 'f', 1) + "%");
            item->setText(5, QString::number(p.rss / 1048576.0, 'f', 1) + " MB");
            item->setText(6, QString::number(p.threads));
            item->setText(7, p.exe);
        }
        mTable->setUpdatesEnabled(true);
    }

private:
    SystemStats *mStats;
    QTreeWidget *mTable;
};

// ---------------------------------------------------------------------------
// Services page
// ---------------------------------------------------------------------------

class ServicesPage : public QWidget {
public:
    ServicesPage() : QWidget(nullptr) {
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(18, 16, 18, 14);
        auto *head = new QHBoxLayout();
        auto *title = new QLabel("Services");
        title->setObjectName("pageTitle");
        head->addWidget(title);
        head->addStretch(1);
        auto *refreshBtn = new QPushButton("Refresh");
        head->addWidget(refreshBtn);
        layout->addLayout(head);
        mTable = new QTableWidget(0, 5);
        mTable->setHorizontalHeaderLabels({"Service", "Load", "Active", "Sub", "Description"});
        mTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
        mTable->verticalHeader()->setVisible(false);
        mTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        mTable->setAlternatingRowColors(true);
        layout->addWidget(mTable, 1);
        connect(refreshBtn, &QPushButton::clicked, this, [this] { refresh(); });
    }

    void refresh() {
        QVector<QStringList> rows;
        QProcess proc;
        proc.start("systemctl", {"list-units", "--type=service", "--all", "--no-pager",
                                 "--plain", "--no-legend", "--no-color"});
        if (proc.waitForFinished(8000)) {
            const QString out = QString::fromUtf8(proc.readAllStandardOutput());
            for (const QString &raw : out.split('\n')) {
                QString line = raw;
                line.replace(QChar(0x25CF), ' ');
                line = line.trimmed();
                if (line.isEmpty()) continue;
                const QStringList parts = line.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
                if (parts.size() < 4) continue;
                QStringList row;
                for (int i = 0; i < 4; ++i) row << parts[i];
                row << (parts.size() > 4 ? parts.mid(4).join(" ") : QString());
                rows.append(row);
            }
        }
        mTable->setRowCount(rows.size());
        for (int r = 0; r < rows.size(); ++r)
            for (int c = 0; c < 5 && c < rows[r].size(); ++c)
                mTable->setItem(r, c, new QTableWidgetItem(rows[r][c]));
    }

private:
    QTableWidget *mTable;
};

// ---------------------------------------------------------------------------
// Main window
// ---------------------------------------------------------------------------

class MainWindow : public QMainWindow {
public:
    MainWindow() : QMainWindow(nullptr) {
        setWindowTitle("Task Manager");
        resize(1080, 700);
        setMinimumSize(820, 540);
        QIcon icon = appIcon("sabyos", 256, QStyle::SP_ComputerIcon);
        if (!icon.isNull()) setWindowIcon(icon);
        setStyleSheet(gTheme.qss(QString::fromLatin1(STYLE)));

        auto *root = new QWidget();
        root->setObjectName("root");
        setCentralWidget(root);
        auto *layout = new QHBoxLayout(root);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);

        auto *sidebar = new QFrame();
        sidebar->setObjectName("sidebar");
        sidebar->setFixedWidth(210);
        auto *side = new QVBoxLayout(sidebar);
        side->setContentsMargins(4, 14, 4, 10);
        side->setSpacing(4);
        auto *title = new QLabel("Task Manager");
        title->setObjectName("appTitle");
        title->setAlignment(Qt::AlignCenter);
        side->addWidget(title);

        mNav = new QListWidget();
        mNav->setObjectName("nav");
        mNav->setIconSize(QSize(20, 20));
        struct PageDef { const char *name; const char *icon; QStyle::StandardPixmap fallback; };
        const PageDef pages[] = {
            {"Processes", "utilities-system-monitor", QStyle::SP_ComputerIcon},
            {"Performance", "utilities-system-monitor", QStyle::SP_DriveHDIcon},
            {"App history", "document-open-recent", QStyle::SP_FileDialogDetailedView},
            {"Startup apps", "system-run", QStyle::SP_MediaPlay},
            {"Users", "system-users", QStyle::SP_DirHomeIcon},
            {"Details", "view-list-details", QStyle::SP_FileDialogListView},
            {"Services", "emblem-system", QStyle::SP_BrowserReload},
        };
        for (const PageDef &p : pages) {
            auto *item = new QListWidgetItem(appIcon(p.icon, 20, p.fallback), p.name);
            mNav->addItem(item);
        }
        side->addWidget(mNav, 1);
        const QString version = sabyosVersion();
        auto *brand = new QLabel((version.isEmpty() ? QString("sabyOS  ") : QString("sabyOS %1  ").arg(version)) + "\u2022  Ubuntu font");
        brand->setObjectName("brand");
        brand->setAlignment(Qt::AlignCenter);
        side->addWidget(brand);
        layout->addWidget(sidebar);

        mStack = new QStackedWidget();
        layout->addWidget(mStack, 1);
        mProcesses = new ProcessesPage(&mStats);
        mPerformance = new PerformancePage(&mStats);
        mHistory = new AppHistoryPage(&mStats);
        mStartup = new StartupPage();
        mUsers = new UsersPage();
        mDetails = new DetailsPage(&mStats);
        mServices = new ServicesPage();
        mPages = {mProcesses, mPerformance, mHistory, mStartup, mUsers, mDetails, mServices};
        for (QWidget *p : mPages) mStack->addWidget(p);
        connect(mNav, &QListWidget::currentRowChanged, this, [this](int row) { switchPage(row); });
        mNav->setCurrentRow(0);

        statusBar()->showMessage("sabyOS Task Manager");

        mTimer = new QTimer(this);
        connect(mTimer, &QTimer::timeout, this, [this] { tick(); });
        mTimer->start(1500);

        mPerfTimer = new QTimer(this);
        connect(mPerfTimer, &QTimer::timeout, this, [this] { mPerformance->sample(); });
        mPerfTimer->start(1000);
        mPerformance->sample();
    }

    void switchPage(int row) {
        if (row < 0 || row >= mPages.size()) return;
        mStack->setCurrentIndex(row);
        QWidget *page = mPages[row];
        if (page == mProcesses) mProcesses->refresh();
        else if (page == mHistory) mHistory->refresh();
        else if (page == mStartup) mStartup->refresh();
        else if (page == mUsers) mUsers->refresh();
        else if (page == mDetails) mDetails->refresh();
        else if (page == mPerformance) mPerformance->sample();
        else if (page == mServices) mServices->refresh();
    }

    void tick() {
        QWidget *page = mStack->currentWidget();
        if (page == mProcesses) mProcesses->refresh();
        else if (page == mDetails) mDetails->refresh();
        else if (page == mHistory) mHistory->refresh();
        else if (page == mUsers) mUsers->refresh();
        statusBar()->showMessage(QString("Updated %1   \u2022   sabyOS Task Manager")
                                     .arg(QTime::currentTime().toString("HH:mm:ss")));
    }

private:
    SystemStats mStats;
    QListWidget *mNav = nullptr;
    QStackedWidget *mStack = nullptr;
    ProcessesPage *mProcesses = nullptr;
    PerformancePage *mPerformance = nullptr;
    AppHistoryPage *mHistory = nullptr;
    StartupPage *mStartup = nullptr;
    UsersPage *mUsers = nullptr;
    DetailsPage *mDetails = nullptr;
    ServicesPage *mServices = nullptr;
    QVector<QWidget *> mPages;
    QTimer *mTimer = nullptr;
    QTimer *mPerfTimer = nullptr;
};

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    gTheme = Theme::load();
    QIcon::setThemeName(gTheme.iconTheme);
    app.setApplicationName("sabyOS Task Manager");
    app.setFont(QFont("Ubuntu", 10));
    MainWindow window;
    window.show();
    QString shot;
    const QStringList args = app.arguments();
    int idx = args.indexOf("--screenshot");
    if (idx >= 0) {
        shot = (idx + 1 < args.size()) ? args.at(idx + 1) : "/tmp/taskmanager.png";
        QTimer::singleShot(3200, &app, [&window, &app, shot]() {
            window.grab().save(shot);
            app.quit();
        });
    }
    return app.exec();
}

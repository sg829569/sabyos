// sabyOS update notification toast - C++ / Qt5 Widgets (no Python)
//
// Reads the update result JSON (login check cache or the boot check result)
// and shows a top-right Windows 11 style toast in KDE Plasma and LXDE.
#include <QtWidgets>
#include <QtGui>
#include <QtCore>
#include <sys/stat.h>
#include <unistd.h>

struct Theme {
    QHash<QString, QString> c;

    static QString root() {
        QString r = QString::fromLocal8Bit(qgetenv("SABYOS_ROOT")).trimmed();
        while (r.endsWith('/')) r.chop(1);
        return r;
    }
    static QString normalize(QString v) {
        v = v.trimmed().toLower().replace('_', '-');
        if (v == "pink" || v == "dexpink" || v == "dex" || v == "dex-pink") return "dex-pink";
        return "saby-green";
    }
    static QHash<QString, QString> green() {
        return {
            {"bg", "#07110c"}, {"bg_card", "#0c1a13"}, {"bg_card_hover", "#0f2118"},
            {"bg_log", "#050d09"}, {"bg_header1", "#0d2c1d"}, {"bg_header2", "#145a38"},
            {"bg_header3", "#1f8f58"}, {"border", "#1e4030"}, {"border_soft", "#28513c"},
            {"accent", "#2be879"}, {"accent_hover", "#54f294"}, {"accent_text", "#04110b"},
            {"text", "#e8f6ee"}, {"text_bright", "#f2fff8"}, {"text_card_title", "#d9ffe9"},
            {"text_sub", "#b9e6cf"}, {"text_muted", "#94bfa8"}, {"text_disabled", "#5d7c6b"},
            {"text_log", "#c8efd9"}, {"good", "#7cf2ae"}, {"err", "#ff8a97"},
            {"button_bg", "#10241a"}, {"button_hover_bg", "#173b2a"},
            {"selection_bg", "#174a33"}, {"item_selected_text", "#ffffff"},
        };
    }
    static QHash<QString, QString> pink() {
        return {
            {"bg", "#2a0a1f"}, {"bg_card", "#3a1028"}, {"bg_card_hover", "#4a1634"},
            {"bg_log", "#200815"}, {"bg_header1", "#47112f"}, {"bg_header2", "#8f1f5c"},
            {"bg_header3", "#e23f8c"}, {"border", "#6b2550"}, {"border_soft", "#7e2f5f"},
            {"accent", "#ff529e"}, {"accent_hover", "#ff78b6"}, {"accent_text", "#2a0a1f"},
            {"text", "#ffe0f2"}, {"text_bright", "#fff0f8"}, {"text_card_title", "#ffd3ea"},
            {"text_sub", "#f5bbd8"}, {"text_muted", "#d69bbb"}, {"text_disabled", "#8f6480"},
            {"text_log", "#ffd6ea"}, {"good", "#ff9ccb"}, {"err", "#ff8a97"},
            {"button_bg", "#451433"}, {"button_hover_bg", "#5a1b42"},
            {"selection_bg", "#6b1b4a"}, {"item_selected_text", "#fff0f8"},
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
        t.c = (normalize(state) == "dex-pink") ? pink() : green();
        return t;
    }
    QString qss(QString tpl) const {
        static const QRegularExpression re("\\@([a-z_0-9]+)");
        auto it = re.globalMatch(tpl);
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

static QString envStr(const char *n) {
    return QString::fromLocal8Bit(qgetenv(n));
}

static QString rootPath(const QString &relIn) {
    QString rel = relIn;
    while (rel.startsWith('/')) rel.remove(0, 1);
    QString r = envStr("SABYOS_ROOT").trimmed();
    while (r.endsWith('/')) r.chop(1);
    return r.isEmpty() ? "/" + rel : r + "/" + rel;
}

static QString homeDir() {
    QString h = envStr("HOME");
    return h.isEmpty() ? QDir::homePath() : h;
}

static QString notifiedFile() { return homeDir() + "/.cache/sabyos/update-notified"; }
static QString lockFile() { return homeDir() + "/.cache/sabyos/update-notify.lock"; }

static QString defaultUserCache() {
    QString base = envStr("XDG_CACHE_HOME");
    if (base.isEmpty()) base = homeDir() + "/.cache";
    return base + "/sabyos/update-check.json";
}
static QString bootResult() { return rootPath("/var/lib/sabyos-updates/available.json"); }

static QString updateApp() {
    const QString b = envStr("SABYOS_UPDATE_GUI_BIN").trimmed();
    return b.isEmpty() ? QStringLiteral("/usr/local/bin/sabyos-update-gui") : b;
}
static QString updateBin() {
    const QString b = envStr("SABYOS_UPDATE_BIN").trimmed();
    return b.isEmpty() ? QStringLiteral("/usr/local/bin/sabyos-update") : b;
}

static QString iconPath(const QString &name, int size) {
    const QStringList sizes = {QString::number(size), "256", "128", "64", "48", "32", "24", "16"};
    for (const QString &s : sizes) {
        const QString p = QStringLiteral("/usr/share/icons/hicolor/%1x%1/apps/%2.png").arg(s, name);
        if (QFileInfo::exists(p)) return p;
    }
    return QString();
}

static QString currentVersion() {
    QFile f(rootPath("/etc/sabyos-release"));
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return QString();
    for (QString line : QString::fromUtf8(f.readAll()).split('\n')) {
        if (line.endsWith('\r')) line.chop(1);
        if (line.startsWith("SABYOS_VERSION=")) {
            QString v = line.mid(QStringLiteral("SABYOS_VERSION=").size()).trimmed();
            while (v.size() >= 2 && ((v.startsWith('"') && v.endsWith('"')) ||
                                     (v.startsWith('\'') && v.endsWith('\''))))
                v = v.mid(1, v.size() - 2).trimmed();
            return v;
        }
    }
    return QString();
}

static QString notifiedVersion() {
    QFile f(notifiedFile());
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return QString();
    return QString::fromUtf8(f.readAll()).trimmed();
}

static void markNotified(const QString &version) {
    const QString path = notifiedFile();
    const QString dir = QFileInfo(path).absolutePath();
    if (!QDir().mkpath(dir)) return;
    QString tmpl = dir + "/.sabyos-notified-XXXXXX";
    QByteArray t = QFile::encodeName(tmpl);
    int fd = ::mkstemp(t.data());
    if (fd >= 0) {
        const QString tmp = QFile::decodeName(t);
        QFile f(tmp);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            f.write((version + "\n").toUtf8());
            f.close();
            ::chmod(QFile::encodeName(tmp).constData(), 0644);
            ::rename(QFile::encodeName(tmp).constData(), QFile::encodeName(path).constData());
        } else {
            ::unlink(QFile::encodeName(tmp).constData());
        }
    }
}

static QJsonObject loadResult(const QString &path) {
    const QStringList candidates = {path, defaultUserCache(), bootResult()};
    for (const QString &candidate : candidates) {
        if (candidate.isEmpty()) continue;
        QFile f(candidate);
        if (!f.open(QIODevice::ReadOnly)) continue;
        QJsonParseError pe;
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
        if (pe.error != QJsonParseError::NoError || !doc.isObject()) continue;
        const QJsonObject o = doc.object();
        if (o.value("available").toBool()) return o;
    }
    return QJsonObject();
}

static const char *TOAST_STYLE = R"QSS(
QWidget#toast {
    background-color: @bg_card;
    border: 1px solid @accent;
    border-radius: 8px;
}
QLabel { background: transparent; color: @text; font-family: "Ubuntu"; }
QLabel#toastTitle { color: @text_bright; font-size: 11.5pt; font-weight: 700; }
QLabel#toastMeta { color: @text_muted; font-size: 8.5pt; }
QLabel#toastBody { color: @text_sub; font-size: 9.5pt; }
QPushButton#openBtn {
    background-color: @accent; color: @accent_text; border: 1px solid @accent;
    border-radius: 4px; padding: 7px 14px; font-weight: 600;
}
QPushButton#openBtn:hover { background-color: @accent_hover; }
QPushButton#laterBtn {
    background-color: @button_bg; color: @text; border: 1px solid @border_soft;
    border-radius: 4px; padding: 7px 14px;
}
QPushButton#laterBtn:hover { border-color: @accent; }
QPushButton#closeBtn {
    background: transparent; color: @text_muted; border: none;
    font-size: 14pt; padding: 0px 4px;
}
QPushButton#closeBtn:hover { color: @item_selected_text; }
)QSS";

class UpdateToast : public QWidget {
public:
    explicit UpdateToast(const QJsonObject &data) : mData(data) {
        mVersion = data.value("latest").toString();
        setWindowTitle("sabyOS Update");
        setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool);
        setAttribute(Qt::WA_ShowWithoutActivating, true);
        setAttribute(Qt::WA_DeleteOnClose, true);
        setFixedWidth(390);
        setObjectName("toast");
        setStyleSheet(gTheme.qss(QString::fromLatin1(TOAST_STYLE)));
        auto *outer = new QVBoxLayout(this);
        outer->setContentsMargins(16, 12, 12, 14);
        outer->setSpacing(8);

        auto *top = new QHBoxLayout();
        top->setSpacing(10);
        auto *icon = new QLabel();
        icon->setFixedSize(38, 38);
        QString pixPath = iconPath("sabyos-update", 64);
        if (pixPath.isEmpty()) pixPath = iconPath("sabyos", 64);
        if (!pixPath.isEmpty())
            icon->setPixmap(QPixmap(pixPath).scaled(38, 38, Qt::KeepAspectRatio,
                                                    Qt::SmoothTransformation));
        top->addWidget(icon);
        auto *titles = new QVBoxLayout();
        titles->setSpacing(0);
        auto *title = new QLabel("sabyOS Update");
        title->setObjectName("toastTitle");
        titles->addWidget(title);
        auto *meta = new QLabel("System update notification");
        meta->setObjectName("toastMeta");
        titles->addWidget(meta);
        top->addLayout(titles, 1);
        auto *closeBtn = new QPushButton("\u2715");
        closeBtn->setObjectName("closeBtn");
        closeBtn->setFixedSize(24, 24);
        closeBtn->setCursor(Qt::PointingHandCursor);
        top->addWidget(closeBtn, 0, Qt::AlignTop);
        outer->addLayout(top);

        const QString installed = data.value("installed").toString().isEmpty()
            ? (currentVersion().isEmpty() ? QStringLiteral("an older version") : currentVersion())
            : data.value("installed").toString();
        const QString channel = data.value("channel").toString().isEmpty()
            ? QStringLiteral("stable") : data.value("channel").toString();
        const QString codename = data.value("codename").toString();
        QString line = QStringLiteral("sabyOS %1 is ready to install").arg(mVersion);
        if (!codename.isEmpty()) line += QStringLiteral(" (%1)").arg(codename);
        auto *body = new QLabel(line + ".");
        body->setObjectName("toastBody");
        body->setWordWrap(true);
        outer->addWidget(body);
        auto *meta2 = new QLabel(QStringLiteral("You have %1  \u00b7  %2 channel").arg(installed, channel));
        meta2->setObjectName("toastMeta");
        outer->addWidget(meta2);

        auto *buttons = new QHBoxLayout();
        buttons->addStretch(1);
        auto *later = new QPushButton("Later");
        later->setObjectName("laterBtn");
        later->setCursor(Qt::PointingHandCursor);
        auto *openBtn = new QPushButton("Open sabyOS Update");
        openBtn->setObjectName("openBtn");
        openBtn->setCursor(Qt::PointingHandCursor);
        buttons->addWidget(later);
        buttons->addWidget(openBtn);
        outer->addLayout(buttons);
        connect(closeBtn, &QPushButton::clicked, this, [this] { dismiss(); });
        connect(later, &QPushButton::clicked, this, [this] { dismiss(); });
        connect(openBtn, &QPushButton::clicked, this, [this] { openUpdate(); });

        position();
        mFade = new QPropertyAnimation(this, "windowOpacity", this);
        mFade->setDuration(180);
        mFade->setStartValue(0.0);
        mFade->setEndValue(1.0);
        mFade->start();
        QTimer::singleShot(30000, this, [this] { dismiss(); });
    }

private:
    QJsonObject mData;
    QString mVersion;
    bool mClosing = false;
    QPropertyAnimation *mFade = nullptr;

    void position() {
        QScreen *screen = QGuiApplication::primaryScreen();
        if (!screen) return;
        const QRect geo = screen->availableGeometry();
        adjustSize();
        const int x = geo.right() - width() - 16 + 1;
        const int y = geo.top() + 16;
        move(qMax(geo.left(), x), qMax(geo.top(), y));
    }

    void dismiss() {
        if (mClosing) return;
        mClosing = true;
        markNotified(mVersion);
        close();
    }

    void openUpdate() {
        if (mClosing) return;
        mClosing = true;
        markNotified(mVersion);
        if (QFileInfo(updateApp()).isFile()) {
            qint64 pid = 0;
            QProcess::startDetached(updateApp(), QStringList(), QString(), &pid);
        } else {
            qint64 pid = 0;
            QProcess::startDetached(updateBin(), QStringList{"--check"}, QString(), &pid);
        }
        close();
    }
};

static void fallbackNotify(const QJsonObject &data) {
    const QString version = data.value("latest").toString();
    const QString text = QStringLiteral("sabyOS %1 is available. Open sabyOS Update to install it.").arg(version);
    qint64 pid = 0;
    QProcess::startDetached("notify-send", QStringList{"-a", "sabyOS Update", "sabyOS Update", text}, QString(), &pid);
    if (QStandardPaths::findExecutable("kdialog").isEmpty()) return;
    QProcess::startDetached("kdialog", QStringList{"--title", "sabyOS Update", "--passivepopup", text, "15"}, QString(), &pid);
}

int main(int argc, char **argv) {
    QStringList args;
    for (int i = 1; i < argc; ++i) args.append(QString::fromLocal8Bit(argv[i]));
    QString path, shot;
    const bool force = args.contains("--force");
    const int fi = args.indexOf("--file");
    if (fi >= 0 && fi + 1 < args.size()) path = args.at(fi + 1);
    const int si = args.indexOf("--screenshot");
    if (si >= 0 && si + 1 < args.size()) shot = args.at(si + 1);
    const QJsonObject data = loadResult(path);
    if (data.isEmpty()) return 0;
    const QString latest = data.value("latest").toString();
    const QString current = currentVersion();
    if (!force && shot.isEmpty()) {
        if (!current.isEmpty() && !latest.isEmpty() && current == latest) return 0;
        if (!latest.isEmpty() && notifiedVersion() == latest) return 0;
    }
    if (envStr("DISPLAY").isEmpty() && envStr("WAYLAND_DISPLAY").isEmpty() &&
        envStr("QT_QPA_PLATFORM").isEmpty())
        return 0;
    const QString lockPath = lockFile();
    QDir().mkpath(QFileInfo(lockPath).absolutePath());
    QLockFile lock(lockPath);
    lock.setStaleLockTime(0);
    if (!force && shot.isEmpty() && !lock.tryLock(100)) return 0;
    QApplication app(argc, argv);
    gTheme = Theme::load();
    app.setApplicationName("sabyOS Update Notification");
    app.setQuitOnLastWindowClosed(true);
    UpdateToast *toast = nullptr;
    try {
        toast = new UpdateToast(data);
        toast->show();
    } catch (...) {
        fallbackNotify(data);
        return 0;
    }
    if (!shot.isEmpty()) {
        QTimer::singleShot(500, toast, [toast, shot, &app] {
            toast->grab().save(shot);
            app.quit();
        });
    } else {
        markNotified(latest);
    }
    return app.exec();
}

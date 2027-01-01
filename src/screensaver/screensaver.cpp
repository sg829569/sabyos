// sabyOS Screensaver - C++ / Qt5 Widgets (no Python)
//
// Settings window and screensaver window for Bubbles, Mystify, Green Rain
// and Blank. Settings are saved in ~/.config/sabyos-screensaver.conf.
// The light background daemon (sabyos-screensaver-daemon) starts this
// program with --saver-only <saver> after the idle time.
//
// Hotfix 65: the screensaver window never grabs the keyboard. A keyboard
// grab kept keys away from the KDE lock screen.
#include <QtWidgets>
#include <QtGui>
#include <QtCore>
#include <algorithm>
#include <functional>
#include <random>

// ---------------------------------------------------------------------------
// Theme (Saby Green / Dex Pink), same colors as sabyos_theme.py
// ---------------------------------------------------------------------------
struct Theme {
    QString id;
    QString iconTheme;
    QHash<QString, QString> colors;

    static QString root() {
        return QString::fromLocal8Bit(qgetenv("SABYOS_ROOT")).trimmed();
    }

    static QString normalize(QString value) {
        value = value.trimmed().toLower();
        if (value == "dex-pink" || value == "pink" || value == "dex" || value == "dexpink")
            return "dex-pink";
        return "saby-green";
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
            t.iconTheme = "DexPink";
            t.colors = {
                {"bg", "#2a0a1f"}, {"bg_card", "#3a1028"}, {"bg_card_hover", "#4a1634"},
                {"bg_log", "#200815"}, {"bg_field", "#320d23"}, {"bg_header1", "#47112f"},
                {"bg_header2", "#8f1f5c"}, {"bg_header3", "#e23f8c"}, {"border", "#6b2550"},
                {"border_soft", "#7e2f5f"}, {"border_disabled", "#4a1a36"},
                {"accent", "#ff529e"}, {"accent_hover", "#ff78b6"}, {"accent_text", "#2a0a1f"},
                {"text", "#ffe0f2"}, {"text_bright", "#fff0f8"}, {"text_title", "#fff0f8"},
                {"text_card_title", "#ffd3ea"}, {"text_sub", "#f5bbd8"},
                {"text_muted", "#d69bbb"}, {"text_disabled", "#8f6480"},
                {"text_log", "#ffd6ea"}, {"good", "#ff9ccb"}, {"warn", "#ffd27a"},
                {"err", "#ff8a97"}, {"button_bg", "#451433"},
                {"button_hover_bg", "#5a1b42"}, {"selection_bg", "#6b1b4a"},
                {"selection_text", "#fff0f8"}, {"list_bg", "#320d23"},
            };
        } else {
            t.iconTheme = "SabyGreen";
            t.colors = {
                {"bg", "#07110c"}, {"bg_card", "#0c1a13"}, {"bg_card_hover", "#0f2118"},
                {"bg_log", "#050d09"}, {"bg_field", "#0e1e16"}, {"bg_header1", "#0d2c1d"},
                {"bg_header2", "#145a38"}, {"bg_header3", "#1f8f58"}, {"border", "#1e4030"},
                {"border_soft", "#28513c"}, {"border_disabled", "#173023"},
                {"accent", "#2be879"}, {"accent_hover", "#54f294"}, {"accent_text", "#04110b"},
                {"text", "#e8f6ee"}, {"text_bright", "#f2fff8"}, {"text_title", "#f2fff8"},
                {"text_card_title", "#d9ffe9"}, {"text_sub", "#b9e6cf"},
                {"text_muted", "#94bfa8"}, {"text_disabled", "#5d7c6b"},
                {"text_log", "#c8efd9"}, {"good", "#7cf2ae"}, {"warn", "#ffd27a"},
                {"err", "#ff8a97"}, {"button_bg", "#10241a"},
                {"button_hover_bg", "#173b2a"}, {"selection_bg", "#174a33"},
                {"selection_text", "#f4fff9"}, {"list_bg", "#0d1813"},
            };
        }
        return t;
    }

    QString qss(const QString &templ) const {
        static const QRegularExpression re(QStringLiteral("@([a-z_0-9]+)"));
        QString out;
        int last = 0;
        auto it = re.globalMatch(templ);
        while (it.hasNext()) {
            const auto m = it.next();
            out += templ.mid(last, m.capturedStart() - last);
            const QString key = m.captured(1);
            out += colors.value(key, m.captured(0));
            last = m.capturedEnd();
        }
        out += templ.mid(last);
        return out;
    }

    QString iconPath(const QString &name, int size) const {
        const QString base = root() + "/usr/share/icons/" + iconTheme;
        const int sizes[] = {size, 256, 128, 64, 48, 32, 24, 22, 16};
        for (int s : sizes) {
            if (!s) continue;
            const QString p = QStringLiteral("%1/%2x%2/apps/%3.png").arg(base).arg(s).arg(name);
            if (QFileInfo::exists(p)) return p;
        }
        const QString svg = base + "/scalable/apps/" + name + ".svg";
        if (QFileInfo::exists(svg)) return svg;
        const int hs[] = {size, 256, 128, 64, 48, 32, 24};
        for (int s : hs) {
            if (!s) continue;
            const QString p = QStringLiteral("%1/usr/share/icons/hicolor/%2x%2/apps/%3.png")
                                  .arg(root()).arg(s).arg(name);
            if (QFileInfo::exists(p)) return p;
        }
        return root() + "/usr/share/icons/hicolor/64x64/apps/sabyos.png";
    }
};

static const char *STYLE = R"QSS(
* { font-family: "Ubuntu", sans-serif; font-size: 10pt; }
QMainWindow, QWidget#root { background: @bg; color: @text; }
QFrame#header {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:0,
        stop:0 @bg_header1, stop:0.55 @bg_header2, stop:1 @bg_header3);
    border-bottom: 1px solid @accent;
}
QLabel#title { font-size: 20pt; font-weight: 600; color: @text_bright; }
QLabel#subtitle { color: @text_sub; font-size: 10pt; }
QFrame#card {
    background: @bg_card; border: 1px solid @border; border-radius: 8px;
}
QLabel#cardTitle { font-size: 12pt; font-weight: 600; color: @text_card_title; }
QLabel#muted { color: @text_muted; }
QLabel#statusGood { font-size: 11pt; font-weight: 600; color: @good; }
QListWidget {
    background: @list_bg; color: @text; border: 1px solid @border_soft;
    border-radius: 6px; outline: none; padding: 4px;
}
QListWidget::item { padding: 9px 10px; border-radius: 5px; margin: 2px; }
QListWidget::item:selected {
    background: @selection_bg; color: @selection_text; border-left: 3px solid @accent;
}
QListWidget::item:hover:!selected { background: @bg_card_hover; }
QSpinBox {
    background: @button_bg; color: @text; border: 1px solid @border_soft;
    border-radius: 4px; padding: 6px;
}
QPushButton {
    background: @button_bg; color: @text; border: 1px solid @border_soft;
    border-radius: 5px; padding: 9px 18px;
}
QPushButton:hover { background: @button_hover_bg; border-color: @accent; }
QPushButton#primary {
    background: @accent; color: @accent_text; border: 1px solid @accent;
    font-weight: 600;
}
QPushButton#primary:hover { background: @accent_hover; }
QPushButton:disabled { color: @text_disabled; background: @bg_log; border-color: @border_disabled; }
QPlainTextEdit {
    background: @bg_log; color: @text_log; border: 1px solid @border;
    border-radius: 5px;
}
)QSS";

// ---------------------------------------------------------------------------
// Config and saver list
// ---------------------------------------------------------------------------
struct SaverInfo {
    const char *key;
    const char *name;
    const char *desc;
};

static const QVector<SaverInfo> SAVERS = {
    {"bubbles", "Bubbles", "Windows-style bubbles floating and bouncing on a dark background."},
    {"mystify", "Mystify", "Two glowing trails bounce around and draw moving lines."},
    {"matrix", "Green Rain", "Falling green characters on a black screen."},
    {"blank", "Blank", "A simple black screen."},
    {"off", "Off", "Do not start a screensaver."},
};

static const QString DEFAULT_SAVER = QStringLiteral("bubbles");
static const int DEFAULT_MINUTES = 5;

static QString configFile() {
    const QString env = QString::fromLocal8Bit(qgetenv("SABYOS_SCREENSAVER_CONFIG")).trimmed();
    if (!env.isEmpty()) return env;
    return QDir::homePath() + "/.config/sabyos-screensaver.conf";
}

static bool isSaverKey(const QString &key) {
    for (const SaverInfo &s : SAVERS)
        if (key == QLatin1String(s.key)) return true;
    return false;
}

static QString saverName(const QString &key) {
    for (const SaverInfo &s : SAVERS)
        if (key == QLatin1String(s.key)) return QString::fromUtf8(s.name);
    return key;
}

struct Config {
    QString saver = DEFAULT_SAVER;
    int idleMinutes = DEFAULT_MINUTES;
};

static Config loadConfig() {
    Config cfg;
    QFile f(configFile());
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return cfg;
    const QStringList lines = QString::fromUtf8(f.readAll()).split('\n');
    bool general = false;
    for (QString line : lines) {
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith('#')) continue;
        if (line.startsWith('[') && line.endsWith(']')) {
            general = (line.mid(1, line.size() - 2).trimmed().compare("General", Qt::CaseInsensitive) == 0);
            continue;
        }
        if (!general) continue;
        const int eq = line.indexOf('=');
        if (eq < 0) continue;
        const QString key = line.left(eq).trimmed().toLower();
        const QString val = line.mid(eq + 1).trimmed();
        if (key == "saver") {
            cfg.saver = val.toLower();
        } else if (key == "idle_minutes") {
            bool ok = false;
            const int m = val.toInt(&ok);
            if (ok) cfg.idleMinutes = m;
        }
    }
    if (!isSaverKey(cfg.saver)) cfg.saver = DEFAULT_SAVER;
    cfg.idleMinutes = qBound(1, cfg.idleMinutes, 120);
    return cfg;
}

static bool saveConfig(const QString &saver, int minutes) {
    const QString path = configFile();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) return false;
    QTextStream out(&f);
    out << "# sabyOS Screensaver settings\n[General]\n";
    out << "saver=" << saver << "\n";
    out << "idle_minutes=" << qBound(1, minutes, 120) << "\n";
    out.flush();
    if (!f.commit()) return false;
    QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner |
                                    QFile::ReadGroup | QFile::ReadOther);
    return true;
}

// ---------------------------------------------------------------------------
// Screensaver window
// ---------------------------------------------------------------------------
class ScreensaverWindow : public QWidget {
public:
    ScreensaverWindow(const QString &saver, int previewSeconds, QWidget *parent = nullptr)
        : QWidget(parent) {
        this->saver = isSaverKey(saver) ? saver : DEFAULT_SAVER;
        this->previewSeconds = previewSeconds;
        finished = false;
        rng.seed(std::random_device{}());
        setWindowTitle(QStringLiteral("sabyOS Screensaver"));
        setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
        setAttribute(Qt::WA_DeleteOnClose, false);
        setStyleSheet(QStringLiteral("background-color: #000000;"));
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::BlankCursor);
        connect(&timer, &QTimer::timeout, this, [this]() { tick(); });
        clockSeconds = 0.0;
        lastTime.start();
        initScene();
        if (QScreen *screen = QGuiApplication::primaryScreen())
            setGeometry(screen->geometry());
        resize(1280, 800);
        timer.start(this->saver == "blank" ? 200 : 30);
    }

    std::function<void()> onClosed;

    void closeSaver() {
        if (finished) return;
        finished = true;
        timer.stop();
        unsetCursor();
        setCursor(Qt::ArrowCursor);
        close();
        if (onClosed) onClosed();
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const int w = width(), h = height();
        if (saver == "blank" || saver == "off") {
            p.fillRect(0, 0, w, h, Qt::black);
            return;
        }
        QRadialGradient grad(w * 0.5, h * 0.45, qMax(w, h) * 0.75);
        grad.setColorAt(0.0, QColor(10, 34, 22));
        grad.setColorAt(0.6, QColor(4, 14, 9));
        grad.setColorAt(1.0, Qt::black);
        p.fillRect(0, 0, w, h, QBrush(grad));
        if (saver == "bubbles") {
            QVector<int> order;
            order.reserve(bubbles.size());
            for (int i = 0; i < bubbles.size(); ++i) order.append(i);
            std::stable_sort(order.begin(), order.end(), [this](int a, int b) {
                return bubbles[a].r < bubbles[b].r;
            });
            for (int idx : order) {
                const Bubble &b = bubbles[idx];
                const double r = b.r, cx = b.x, cy = b.y;
                QRadialGradient g(cx - r * 0.35, cy - r * 0.4, r * 1.25);
                QColor col = b.color;
                QColor c0 = col; c0.setAlpha(190);
                QColor c1 = col; c1.setAlpha(95);
                QColor c2 = col; c2.setAlpha(18);
                g.setColorAt(0.0, c0);
                g.setColorAt(0.55, c1);
                g.setColorAt(1.0, c2);
                p.setBrush(QBrush(g));
                p.setPen(QPen(QColor(210, 255, 230, 140), 2));
                p.drawEllipse(QPointF(cx, cy), r, r);
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(255, 255, 255, 170));
                p.drawEllipse(QPointF(cx - r * 0.35, cy - r * 0.4), r * 0.16, r * 0.09);
            }
        } else if (saver == "mystify") {
            for (const Trail &trail : trails) {
                const int n = trail.points.size();
                for (int step = 1; step < 18; ++step) {
                    const double t = step / 18.0;
                    const int alpha = int(255 * (1.0 - t) * 0.85);
                    p.setPen(QPen(QColor(trail.color.red(), trail.color.green(),
                                         trail.color.blue(), alpha), 2));
                    for (int i = 0; i < n; ++i) {
                        const QPointF &a = trail.points[i];
                        const QPointF &b = trail.points[(i + 1) % n];
                        const double x1 = a.x() + (b.x() - a.x()) * (1 - t);
                        const double y1 = a.y() + (b.y() - a.y()) * (1 - t);
                        p.drawLine(QPointF(a.x(), a.y()), QPointF(x1, y1));
                    }
                }
            }
        } else if (saver == "matrix") {
            p.setFont(QFont(QStringLiteral("Ubuntu Mono"), 14));
            for (const RainCol &col : rain) {
                const double y = col.y;
                for (int i = 0; i < col.chars.size(); ++i) {
                    const double yy = y - i * 20;
                    if (yy < -20 || yy > h + 20) continue;
                    const int alpha = (i == 0) ? 255 : qMax(20, 220 - i * 9);
                    p.setPen(QColor(i == 0 ? 155 : 43, i == 0 ? 255 : 232,
                                    i == 0 ? 110 : 121, alpha));
                    p.drawText(int(col.x), int(yy), QString(col.chars.at(i)));
                }
            }
        }
    }

    void keyPressEvent(QKeyEvent *) override { closeSaver(); }
    void mousePressEvent(QMouseEvent *) override { closeSaver(); }
    void mouseMoveEvent(QMouseEvent *) override { closeSaver(); }
    void wheelEvent(QWheelEvent *) override { closeSaver(); }

    void showEvent(QShowEvent *event) override {
        QWidget::showEvent(event);
        raise();
        activateWindow();
        setFocus();
        // Hotfix 65: do not grab the keyboard. A keyboard grab kept keys
        // away from the KDE lock screen, so the password box could not be
        // typed in. The window closes on its own key and mouse events.
    }

private:
    struct Bubble { double x, y, dx, dy, r; QColor color; };
    struct Trail { QVector<QPointF> points; QVector<QPointF> vel; QColor color; };
    struct RainCol { double x, y, speed; QString chars; };

    QString saver;
    int previewSeconds = 0;
    bool finished = false;
    QTimer timer;
    double clockSeconds = 0.0;
    QElapsedTimer lastTime;
    QVector<Bubble> bubbles;
    QVector<Trail> trails;
    QVector<RainCol> rain;
    std::mt19937 rng;

    int randInt(int lo, int hi) {
        std::uniform_int_distribution<int> d(lo, hi);
        return d(rng);
    }
    double randDouble(double lo, double hi) {
        std::uniform_real_distribution<double> d(lo, hi);
        return d(rng);
    }
    double nonZero(double v, double fallback) { return v == 0.0 ? fallback : v; }

    void initScene() {
        const int w = 1280, h = 800;
        if (saver == "bubbles") {
            const QVector<QColor> palette = {
                QColor(43, 232, 121), QColor(124, 242, 174), QColor(70, 190, 255),
                QColor(150, 255, 210), QColor(255, 255, 255), QColor(100, 220, 160),
                QColor(230, 210, 120), QColor(120, 170, 255),
            };
            for (int i = 0; i < 30; ++i) {
                Bubble b;
                b.r = randInt(18, 78);
                b.x = randDouble(b.r, w - b.r);
                b.y = randDouble(b.r, h - b.r);
                b.dx = nonZero(randDouble(-1.8, 1.8), 1.0);
                b.dy = nonZero(randDouble(-1.5, 1.5), -1.0);
                b.color = palette.at(randInt(0, palette.size() - 1));
                bubbles.append(b);
            }
        } else if (saver == "mystify") {
            const QVector<QColor> palette = {
                QColor(43, 232, 121), QColor(70, 190, 255), QColor(155, 240, 11),
            };
            for (int t = 0; t < 2; ++t) {
                Trail trail;
                for (int i = 0; i < 4; ++i) {
                    trail.points.append(QPointF(randDouble(0, w), randDouble(0, h)));
                    trail.vel.append(QPointF(nonZero(randDouble(-4, 4), 2),
                                             nonZero(randDouble(-4, 4), 2)));
                }
                trail.color = palette.at(randInt(0, palette.size() - 1));
                trails.append(trail);
            }
        } else if (saver == "matrix") {
            const QString chars = QString::fromUtf8(
                "01ｱｲｳｴｵｶｷｸｹｺｻｼｽｾｿﾀﾁﾂﾃﾄﾅﾆﾇﾈﾉﾊﾋﾌﾍﾎﾏﾐﾑﾒﾓﾔﾕﾖﾗﾘﾙﾚﾛﾜﾝ$#%&@");
            for (int x = 0; x < w; x += 22) {
                RainCol col;
                col.x = x;
                col.y = randDouble(-h, 0);
                col.speed = randDouble(2.5, 7.5);
                for (int i = 0; i < 28; ++i)
                    col.chars.append(chars.at(randInt(0, chars.size() - 1)));
                rain.append(col);
            }
        }
    }

    void tick() {
        const double dt = qMax(1.0, double(lastTime.restart()) / 30.0);
        clockSeconds += dt;
        if (previewSeconds && clockSeconds / 33.0 > previewSeconds) {
            closeSaver();
            return;
        }
        const int w = qMax(1, width()), h = qMax(1, height());
        if (saver == "bubbles") {
            for (Bubble &b : bubbles) {
                b.x += b.dx * dt * 1.7;
                b.y += b.dy * dt * 1.7;
                const double r = b.r;
                if (b.x - r < 0) { b.x = r; b.dx = qAbs(b.dx); }
                else if (b.x + r > w) { b.x = w - r; b.dx = -qAbs(b.dx); }
                if (b.y - r < 0) { b.y = r; b.dy = qAbs(b.dy); }
                else if (b.y + r > h) { b.y = h - r; b.dy = -qAbs(b.dy); }
            }
        } else if (saver == "mystify") {
            for (Trail &trail : trails) {
                for (int i = 0; i < trail.points.size(); ++i) {
                    QPointF p = trail.points[i];
                    QPointF v = trail.vel[i];
                    double x = p.x() + v.x() * dt;
                    double y = p.y() + v.y() * dt;
                    if (x < 0 || x > w) {
                        v.setX(-v.x());
                        x = qBound(0.0, x, double(w));
                    }
                    if (y < 0 || y > h) {
                        v.setY(-v.y());
                        y = qBound(0.0, y, double(h));
                    }
                    trail.points[i] = QPointF(x, y);
                    trail.vel[i] = v;
                }
            }
        } else if (saver == "matrix") {
            for (RainCol &col : rain) {
                col.y += col.speed * dt;
                if (col.y > h + 400) {
                    col.y = randDouble(-600, -100);
                    for (int i = col.chars.size() - 1; i > 0; --i) {
                        const int j = randInt(0, i);
                        const QChar a = col.chars.at(i);
                        const QChar b = col.chars.at(j);
                        col.chars[i] = b;
                        col.chars[j] = a;
                    }
                }
            }
        }
        update();
    }
};

// ---------------------------------------------------------------------------
// Settings window
// ---------------------------------------------------------------------------
class ScreensaverSettings : public QMainWindow {
public:
    ScreensaverSettings() {
        theme = Theme::load();
        setWindowTitle(QStringLiteral("sabyOS Screensaver"));
        resize(720, 640);
        setMinimumSize(620, 560);
        const QString iconFile = theme.iconPath("sabyos", 256);
        if (QFileInfo::exists(iconFile)) {
            QIcon icon(iconFile);
            if (!icon.isNull()) setWindowIcon(icon);
        }
        setStyleSheet(theme.qss(QString::fromUtf8(STYLE)));
        config = loadConfig();

        auto *root = new QWidget();
        root->setObjectName("root");
        setCentralWidget(root);
        auto *outer = new QVBoxLayout(root);
        outer->setContentsMargins(0, 0, 0, 0);
        outer->setSpacing(0);

        auto *header = new QFrame();
        header->setObjectName("header");
        auto *hl = new QHBoxLayout(header);
        hl->setContentsMargins(22, 16, 22, 16);
        auto *logo = new QLabel();
        const QString logoFile = theme.iconPath("sabyos", 64);
        if (QFileInfo::exists(logoFile)) {
            QPixmap pix(logoFile);
            if (!pix.isNull())
                logo->setPixmap(pix.scaled(44, 44, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        }
        hl->addWidget(logo);
        auto *titles = new QVBoxLayout();
        titles->setSpacing(0);
        auto *title = new QLabel(QStringLiteral("sabyOS Screensaver"));
        title->setObjectName("title");
        titles->addWidget(title);
        auto *sub = new QLabel(QStringLiteral("Choose a screensaver, like Windows Bubbles"));
        sub->setObjectName("subtitle");
        titles->addWidget(sub);
        hl->addLayout(titles, 1);
        outer->addWidget(header);

        auto *body = new QVBoxLayout();
        body->setContentsMargins(20, 16, 20, 16);
        body->setSpacing(12);
        outer->addLayout(body, 1);

        auto *card = new QFrame();
        card->setObjectName("card");
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(16, 14, 16, 14);
        cl->setSpacing(8);
        auto *ct = new QLabel(QStringLiteral("Screensaver"));
        ct->setObjectName("cardTitle");
        cl->addWidget(ct);

        list = new QListWidget();
        list->setMinimumHeight(210);
        for (const SaverInfo &s : SAVERS) {
            const QString key = QString::fromUtf8(s.key);
            auto *item = new QListWidgetItem(
                QStringLiteral("%1  -  %2").arg(QString::fromUtf8(s.name), QString::fromUtf8(s.desc)));
            item->setData(Qt::UserRole, key);
            list->addItem(item);
            if (key == config.saver) list->setCurrentItem(item);
        }
        connect(list, &QListWidget::currentRowChanged, this, [this]() { selectionChanged(); });
        cl->addWidget(list);

        auto *row = new QHBoxLayout();
        auto *waitLabel = new QLabel(QStringLiteral("Start after"));
        waitLabel->setObjectName("muted");
        row->addWidget(waitLabel);
        minutes = new QSpinBox();
        minutes->setRange(1, 120);
        minutes->setSuffix(QStringLiteral(" minutes"));
        minutes->setValue(config.idleMinutes);
        connect(minutes, QOverload<int>::of(&QSpinBox::valueChanged), this,
                [this]() { selectionChanged(); });
        row->addWidget(minutes);
        row->addWidget(new QLabel(QStringLiteral("without keyboard or mouse activity")));
        row->addStretch(1);
        cl->addLayout(row);

        status = new QLabel();
        status->setObjectName("statusGood");
        cl->addWidget(status);

        auto *buttons = new QHBoxLayout();
        previewBtn = new QPushButton(QStringLiteral("Preview"));
        connect(previewBtn, &QPushButton::clicked, this, [this]() { preview(); });
        buttons->addWidget(previewBtn);
        buttons->addStretch(1);
        saveBtn = new QPushButton(QStringLiteral("Save"));
        saveBtn->setObjectName("primary");
        connect(saveBtn, &QPushButton::clicked, this, [this]() { save(); });
        buttons->addWidget(saveBtn);
        auto *closeBtn = new QPushButton(QStringLiteral("Close"));
        connect(closeBtn, &QPushButton::clicked, this, [this]() { close(); });
        buttons->addWidget(closeBtn);
        cl->addLayout(buttons);
        body->addWidget(card);

        auto *note = new QLabel(QStringLiteral(
            "The sabyOS screensaver daemon starts with the desktop. Press any key or move "
            "the mouse to close the screensaver. The desktop lock screen still protects "
            "your computer after a longer idle time."));
        note->setObjectName("muted");
        note->setWordWrap(true);
        body->addWidget(note);

        log = new QPlainTextEdit();
        log->setReadOnly(true);
        log->setMaximumHeight(70);
        body->addWidget(log);
        selectionChanged();
    }

private:
    Theme theme;
    Config config;
    QListWidget *list = nullptr;
    QSpinBox *minutes = nullptr;
    QLabel *status = nullptr;
    QPushButton *previewBtn = nullptr;
    QPushButton *saveBtn = nullptr;
    QPlainTextEdit *log = nullptr;
    ScreensaverWindow *previewWindow = nullptr;

    QString selectedSaver() const {
        const QListWidgetItem *item = list->currentItem();
        return item ? item->data(Qt::UserRole).toString() : QStringLiteral("off");
    }

    void selectionChanged() {
        const QString saver = selectedSaver();
        previewBtn->setEnabled(saver != "off");
        const bool changed = (saver != config.saver ||
                              minutes->value() != config.idleMinutes);
        saveBtn->setEnabled(changed);
        if (saver == "off") {
            status->setText(QStringLiteral("Screensaver is off."));
        } else {
            status->setText(QStringLiteral("Selected: %1, after %2 minutes.")
                                .arg(saverName(saver)).arg(minutes->value()));
        }
    }

    void preview() {
        const QString saver = selectedSaver();
        if (saver == "off") return;
        if (previewWindow) {
            previewWindow->onClosed = nullptr;
            previewWindow->closeSaver();
            previewWindow = nullptr;
        }
        previewWindow = new ScreensaverWindow(saver, 8);
        previewWindow->setAttribute(Qt::WA_DeleteOnClose, true);
        previewWindow->onClosed = [this]() {
            previewWindow = nullptr;
            appendLog(QStringLiteral("Preview closed."));
        };
        previewWindow->showFullScreen();
        appendLog(QStringLiteral("Previewing %1. Press any key or move the mouse to stop.")
                      .arg(saver));
    }

    void appendLog(const QString &text) { log->appendPlainText(text); }

    void save() {
        const QString saver = selectedSaver();
        const int mins = minutes->value();
        if (!saveConfig(saver, mins)) {
            QMessageBox::warning(this, QStringLiteral("sabyOS Screensaver"),
                                 QStringLiteral("Could not save the settings: %1")
                                     .arg(configFile()));
            return;
        }
        config.saver = saver;
        config.idleMinutes = mins;
        selectionChanged();
        saveBtn->setEnabled(false);
        appendLog(QStringLiteral("Saved: %1 after %2 minutes.").arg(saver).arg(mins));
    }
};

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("sabyOS Screensaver"));
    app.setFont(QFont(QStringLiteral("Ubuntu"), 10));
    QStringList args;
    for (int i = 1; i < argc; ++i) args.append(QString::fromLocal8Bit(argv[i]));

    auto argAfter = [&args](const QString &flag, const QString &fallback) -> QString {
        const int idx = args.indexOf(flag);
        if (idx < 0) return fallback;
        return (idx + 1 < args.size()) ? args.at(idx + 1) : fallback;
    };

    if (args.contains("--saver-only")) {
        QString saver = argAfter("--saver-only", QStringLiteral("bubbles"));
        if (!isSaverKey(saver) || saver == "off") saver = QStringLiteral("bubbles");
        auto *win = new ScreensaverWindow(saver, 0);
        win->setAttribute(Qt::WA_DeleteOnClose, true);
        win->onClosed = [&app]() { app.quit(); };
        win->showFullScreen();
        return app.exec();
    }
    if (args.contains("--preview-only")) {
        QString saver = argAfter("--preview-only", QStringLiteral("bubbles"));
        if (!isSaverKey(saver) || saver == "off") saver = QStringLiteral("bubbles");
        auto *win = new ScreensaverWindow(saver, 6);
        win->setAttribute(Qt::WA_DeleteOnClose, true);
        win->onClosed = [&app]() { app.quit(); };
        win->showFullScreen();
        return app.exec();
    }
    if (args.contains("--help") || args.contains("-h")) {
        QTextStream(stdout) << "sabyOS Screensaver\n"
                            << "  sabyos-screensaver                  open settings\n"
                            << "  sabyos-screensaver --saver-only SAVER\n"
                            << "  sabyos-screensaver --preview-only SAVER\n"
                            << "  sabyos-screensaver --screenshot FILE\n";
        return 0;
    }
    auto *window = new ScreensaverSettings();
    window->setAttribute(Qt::WA_DeleteOnClose, true);
    window->show();
    if (args.contains("--screenshot")) {
        const QString shot = argAfter("--screenshot", QStringLiteral("/tmp/screensaver.png"));
        QTimer::singleShot(2200, &app, [window, &app, shot]() {
            window->grab().save(shot);
            app.quit();
        });
    }
    return app.exec();
}

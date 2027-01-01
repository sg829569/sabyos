// sabyOS Crazy Error - C++ / Qt5 Widgets (no Python)
//
// Fake sabyOS error windows over the real Linux desktop in time with an
// original fast chiptune tune. Every window is fake and no files are changed.
// Click OK or close a window to remove it. Press Esc, click the Stop pill or
// use the tray icon to stop the joke.
#include <QtWidgets>
#include <QtGui>
#include <QtCore>
#include <functional>

static const QString SOUND_FILE = QStringLiteral("/usr/share/sounds/sabyos-longhorn/crazy-error.ogg");
static const int BEAT_MS = 165;
static const int MAX_WINDOWS = 42;

// ---------------------------------------------------------------------------
// Theme (Saby Green / Dex Pink)
// ---------------------------------------------------------------------------
struct Theme {
    QString id;
    QString iconTheme;
    QHash<QString, QString> c;

    static QString root() {
        return QString::fromLocal8Bit(qgetenv("SABYOS_ROOT")).trimmed();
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
            QFile f(root() + "/etc/sabyos/theme");
            if (f.open(QIODevice::ReadOnly | QIODevice::Text))
                state = QString::fromUtf8(f.readAll()).trimmed();
        }
        t.id = normalize(state);
        if (t.id == "dex-pink") {
            t.iconTheme = "DexPink";
            t.c = {
                {"bg", "#2a0a1f"}, {"bg_card", "#3a1028"}, {"bg_card_hover", "#4a1634"},
                {"bg_header1", "#47112f"}, {"bg_header2", "#8f1f5c"}, {"bg_header3", "#e23f8c"},
                {"border", "#6b2550"}, {"border_soft", "#7e2f5f"}, {"accent", "#ff529e"},
                {"accent_hover", "#ff78b6"}, {"accent_text", "#2a0a1f"}, {"text", "#ffe0f2"},
                {"text_bright", "#fff0f8"}, {"text_sub", "#f5bbd8"}, {"text_muted", "#d69bbb"},
                {"err", "#ff8a97"}, {"err_border", "#ff5c7a"}, {"err_dark", "#ff5c7a"},
                {"button_bg", "#451433"}, {"button_hover_bg", "#5a1b42"},
            };
        } else {
            t.iconTheme = "SabyGreen";
            t.c = {
                {"bg", "#07110c"}, {"bg_card", "#0c1a13"}, {"bg_card_hover", "#0f2118"},
                {"bg_header1", "#0d2c1d"}, {"bg_header2", "#145a38"}, {"bg_header3", "#1f8f58"},
                {"border", "#1e4030"}, {"border_soft", "#28513c"}, {"accent", "#2be879"},
                {"accent_hover", "#54f294"}, {"accent_text", "#04110b"}, {"text", "#e8f6ee"},
                {"text_bright", "#f2fff8"}, {"text_sub", "#b9e6cf"}, {"text_muted", "#94bfa8"},
                {"err", "#ff8a97"}, {"err_border", "#ff6b7a"}, {"err_dark", "#e84855"},
                {"button_bg", "#10241a"}, {"button_hover_bg", "#173b2a"},
            };
        }
        return t;
    }

    QString qss(QString tpl) const {
        static const QRegularExpression rx(QStringLiteral("@([a-z_0-9]+)"));
        QRegularExpressionMatchIterator it = rx.globalMatch(tpl);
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

    QString remap(const QString &value) const {
        if (!value.startsWith('#') || (value.size() != 7 && value.size() != 9)) return value;
        const QString key = value.toLower();
        if (key == "#e84855") return c.value("err_dark", value);
        return value;
    }
};

static Theme gTheme;

static const char *DIALOG_STYLE = R"QSS(
QDialog#fakeError { background: @bg_card; }
QLabel#fakeErrorText { color: @text; font-family: "Ubuntu"; font-size: 10.5pt; }
QPushButton#okButton {
    background: @accent; color: @accent_text; border: 1px solid @accent;
    border-radius: 4px; font-family: "Ubuntu"; font-weight: 600;
    padding: 5px 22px; min-width: 64px;
}
QPushButton#okButton:hover { background: @accent_hover; }
)QSS";

static const char *PILL_STYLE = R"QSS(
QWidget#stopPill { background: @bg; border: 1px solid @accent; border-radius: 8px; }
QPushButton#stopButton {
    background: @button_bg; color: @text; border: 1px solid @border_soft;
    border-radius: 5px; font-family: "Ubuntu"; font-size: 9.5pt;
    padding: 5px 10px;
}
QPushButton#stopButton:hover { background: @bg_card_hover; border-color: @err_border; color: @err; }
)QSS";

static const QStringList MESSAGES = {
    QStringLiteral("The operation completed successfully... maybe."),
    QStringLiteral("Error 0x5ABY: Too many perfect green pixels."),
    QStringLiteral("Task Manager is looking back at you."),
    QStringLiteral("Firefox says two tabs are enough for today."),
    QStringLiteral("RAM went to get a glass of water. It will be right back."),
    QStringLiteral("The old version was not deleted. It is hiding in /dev/fun."),
    QStringLiteral("Portal: First Slice requests one more library."),
    QStringLiteral("Steam is thinking about a sale."),
    QStringLiteral("Your cursor has left the screen. Please call it back."),
    QStringLiteral("Longhorn called. It wants its echo back."),
    QStringLiteral("Cannot open file: everything_is_fine.txt"),
    QStringLiteral("Unexpected success detected. Please remain calm."),
    QStringLiteral("The desktop is 100 percent organic, free-range pixels."),
    QStringLiteral("Warning: warning dialog could not be loaded."),
    QStringLiteral("This error dialog has encountered an error dialog."),
    QStringLiteral("Keyboard not found. Press the green button to continue."),
    QStringLiteral("No swap is ready. It is always ready."),
    QStringLiteral("System Settings wants to turn it off and on again."),
    QStringLiteral("The VM says 4 GB is plenty for this party."),
    QStringLiteral("A wild update appeared! It used confusion."),
    QStringLiteral("The green button was pressed too many times."),
    QStringLiteral("Error: error message is missing. Continue anyway."),
    QStringLiteral("SabyOS Update checked for updates and found more errors."),
    QStringLiteral("Your computer is 29 percent memory and 71 percent chaos."),
    QStringLiteral("The window manager lost this window. Please hold on."),
    QStringLiteral("Fatal joke: nothing is broken. Keep using sabyOS."),
};

static const QStringList TITLES = {
    QStringLiteral("sabyOS Error"), QStringLiteral("sabyOS Warning"),
    QStringLiteral("Task Manager"), QStringLiteral("sabyOS Update"),
    QStringLiteral("Steam Helper"), QStringLiteral("Portal Fix"),
    QStringLiteral("Longhorn Sound Service"), QStringLiteral("System Settings"),
    QStringLiteral("Firefox Memory Saver"), QStringLiteral("Desktop"),
};

static int randInt(int lo, int hi) {
    if (hi <= lo) return lo;
    return lo + int(QRandomGenerator::global()->bounded(hi - lo + 1));
}

// Shift + mouse wheel side scrolling for Qt apps (was sabyos_shift_wheel.py).
class ShiftWheelFilter : public QObject {
public:
    explicit ShiftWheelFilter(QObject *parent = nullptr) : QObject(parent) {}

protected:
    bool eventFilter(QObject *obj, QEvent *event) override {
        if (event->type() != QEvent::Wheel) return false;
        auto *we = static_cast<QWheelEvent *>(event);
        const QPoint delta = we->angleDelta();
        int horizontal = delta.x();
        if ((we->modifiers() & Qt::ShiftModifier) && delta.y() != 0) horizontal = delta.y();
        else if (horizontal == 0) return false;
        QWidget *widget = qobject_cast<QWidget *>(obj);
        if (!widget) widget = QApplication::widgetAt(QCursor::pos());
        while (widget) {
            if (auto *area = qobject_cast<QAbstractScrollArea *>(widget)) {
                QScrollBar *bar = area->horizontalScrollBar();
                if (bar && bar->maximum() > bar->minimum()) {
                    int step = int(horizontal * 0.45);
                    if (step == 0) step = horizontal > 0 ? 120 : -120;
                    bar->setValue(bar->value() - step);
                    event->accept();
                    return true;
                }
            }
            widget = widget->parentWidget();
        }
        return false;
    }
};

// ---------------------------------------------------------------------------
// Fake error icon
// ---------------------------------------------------------------------------
static QIcon makeErrorIcon() {
    QPixmap pm(48, 48);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(gTheme.remap("#e84855")));
    p.drawEllipse(2, 2, 44, 44);
    QPen pen(QColor(gTheme.remap("#ffffff")), 6);
    pen.setCapStyle(Qt::RoundCap);
    p.setPen(pen);
    p.drawLine(15, 15, 33, 33);
    p.drawLine(33, 15, 15, 33);
    p.end();
    return QIcon(pm);
}

// ---------------------------------------------------------------------------
// Fake error dialog window
// ---------------------------------------------------------------------------
class FakeErrorDialog : public QDialog {
public:
    FakeErrorDialog(const QString &title, const QString &message, const QIcon &icon)
        : QDialog(nullptr) {
        setObjectName("fakeError");
        setWindowTitle(title);
        setWindowIcon(icon);
        setWindowModality(Qt::NonModal);
        setModal(false);
        setAttribute(Qt::WA_DeleteOnClose, true);
        setAttribute(Qt::WA_ShowWithoutActivating, true);
        setFixedSize(randInt(340, 440), randInt(150, 190));

        auto *outer = new QVBoxLayout(this);
        outer->setContentsMargins(16, 14, 16, 12);
        outer->setSpacing(10);
        auto *row = new QHBoxLayout();
        row->setSpacing(14);
        auto *iconLabel = new QLabel();
        iconLabel->setPixmap(icon.pixmap(44, 44));
        iconLabel->setFixedSize(44, 44);
        row->addWidget(iconLabel, 0, Qt::AlignTop);
        auto *text = new QLabel(message);
        text->setObjectName("fakeErrorText");
        text->setWordWrap(true);
        text->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
        row->addWidget(text, 1);
        outer->addLayout(row, 1);
        auto *buttons = new QHBoxLayout();
        buttons->addStretch(1);
        auto *ok = new QPushButton(QStringLiteral("OK"));
        ok->setObjectName("okButton");
        ok->setDefault(true);
        QObject::connect(ok, &QPushButton::clicked, this, [this]() { close(); });
        buttons->addWidget(ok);
        outer->addLayout(buttons);
        setStyleSheet(gTheme.qss(QString::fromUtf8(DIALOG_STYLE)));
    }

    std::function<void(FakeErrorDialog *)> onClosed;

protected:
    void closeEvent(QCloseEvent *event) override {
        if (onClosed) onClosed(this);
        QDialog::closeEvent(event);
    }
};

// ---------------------------------------------------------------------------
// Stop pill
// ---------------------------------------------------------------------------
class StopPill : public QWidget {
public:
    StopPill() : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint) {
        setObjectName("stopPill");
        setAttribute(Qt::WA_QuitOnClose, false);
        setFixedSize(232, 42);
        auto *layout = new QHBoxLayout(this);
        layout->setContentsMargins(5, 5, 5, 5);
        button = new QPushButton(QStringLiteral("Crazy Error  \u00b7  Stop (Esc)"));
        button->setObjectName("stopButton");
        button->setFocusPolicy(Qt::StrongFocus);
        layout->addWidget(button);
        setStyleSheet(gTheme.qss(QString::fromUtf8(PILL_STYLE)));
    }

    QPushButton *button = nullptr;
    std::function<void()> stopCb;
    std::function<bool()> runningCb;

protected:
    void keyPressEvent(QKeyEvent *event) override {
        if (event->key() == Qt::Key_Escape) {
            if (stopCb) stopCb();
            return;
        }
        QWidget::keyPressEvent(event);
    }

    void closeEvent(QCloseEvent *event) override {
        if (runningCb && runningCb()) {
            if (stopCb) stopCb();
            event->ignore();
            return;
        }
        QWidget::closeEvent(event);
    }
};

// ---------------------------------------------------------------------------
// Controller
// ---------------------------------------------------------------------------
class CrazyErrorController : public QObject {
public:
    explicit CrazyErrorController(bool muted, QObject *parent = nullptr) : QObject(parent) {
        muted_ = muted || qgetenv("SABYOS_CRAZY_ERROR_MUTE") == "1";
        icon_ = makeErrorIcon();
        musicCmd_ = findMusicPlayer();
        music_ = new QProcess(this);
        QObject::connect(music_, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                         this, [this](int, QProcess::ExitStatus) { musicFinished(); });
        timer_ = new QTimer(this);
        QObject::connect(timer_, &QTimer::timeout, this, [this]() { beat(); });
        pill_ = new StopPill();
        pill_->stopCb = [this]() { stop(); };
        pill_->runningCb = [this]() { return running_; };
        QObject::connect(pill_->button, &QPushButton::clicked, this, [this]() { stop(); });
        if (QSystemTrayIcon::isSystemTrayAvailable()) {
            tray_ = new QSystemTrayIcon(icon_, this);
            menu_ = new QMenu();
            QAction *stopAction = menu_->addAction(QStringLiteral("Stop Crazy Error"));
            QObject::connect(stopAction, &QAction::triggered, this, [this]() { stop(); });
            tray_->setContextMenu(menu_);
            tray_->setToolTip(QStringLiteral("Crazy Error - click to stop"));
            QObject::connect(tray_, &QSystemTrayIcon::activated, this,
                             [this](QSystemTrayIcon::ActivationReason reason) {
                                 if (reason == QSystemTrayIcon::Trigger) stop();
                             });
        }
        QCoreApplication::instance()->installEventFilter(this);
    }

    ~CrazyErrorController() override {
        delete menu_;
        delete pill_;
    }

    void start() {
        if (running_) return;
        running_ = true;
        errorCount_ = 0;
        placePill();
        pill_->show();
        pill_->raise();
        pill_->activateWindow();
        pill_->button->setFocus();
        if (tray_) {
            tray_->show();
            tray_->setToolTip(QStringLiteral("Crazy Error is running - click Stop to end"));
        }
        timer_->start(BEAT_MS);
        startMusic();
        beat();
        beat();
    }

    void stop(bool quitApp = true) {
        if (!running_) return;
        running_ = false;
        timer_->stop();
        music_->kill();
        const QList<FakeErrorDialog *> copy = dialogs_;
        for (FakeErrorDialog *dialog : copy) {
            if (dialog) dialog->close();
        }
        dialogs_.clear();
        if (tray_) tray_->hide();
        pill_->close();
        if (quitApp) QCoreApplication::quit();
    }

protected:
    bool eventFilter(QObject *obj, QEvent *event) override {
        if (running_ && event->type() == QEvent::KeyPress) {
            auto *ke = static_cast<QKeyEvent *>(event);
            if (ke->key() == Qt::Key_Escape) {
                stop();
                return true;
            }
        }
        return QObject::eventFilter(obj, event);
    }

private:
    QStringList findMusicPlayer() const {
        if (muted_) return {};
        if (!QFileInfo::exists(SOUND_FILE)) return {};
        struct Cand { const char *name; QStringList args; };
        const QList<Cand> cands = {
            {"paplay", {SOUND_FILE}},
            {"pw-play", {SOUND_FILE}},
            {"ffplay", {"-nodisp", "-autoexit", "-loglevel", "quiet", "-loop", "0", SOUND_FILE}},
        };
        for (const Cand &c : cands) {
            const QString path = QStandardPaths::findExecutable(QString::fromLatin1(c.name));
            if (!path.isEmpty()) {
                QStringList cmd{path};
                cmd += c.args;
                return cmd;
            }
        }
        return {};
    }

    void placePill() {
        QScreen *screen = QGuiApplication::primaryScreen();
        const QRect area = screen ? screen->availableGeometry() : QRect(0, 0, 1280, 800);
        const int x = qMax(area.left(), area.right() - pill_->width() - 16);
        const int y = area.top() + 16;
        pill_->move(x, y);
    }

    void startMusic() {
        if (muted_ || musicCmd_.isEmpty()) return;
        playMusic();
    }

    void playMusic() {
        if (!running_ || muted_ || musicCmd_.isEmpty()) return;
        if (music_->state() == QProcess::NotRunning)
            music_->start(musicCmd_.first(), musicCmd_.mid(1));
    }

    void musicFinished() {
        if (running_ && !muted_ && !musicCmd_.isEmpty())
            QTimer::singleShot(35, this, [this]() { playMusic(); });
    }

    void beat() {
        if (!running_) return;
        ++errorCount_;
        if (tray_) {
            tray_->setToolTip(QStringLiteral("Crazy Error: %1 fake errors - click to stop")
                                  .arg(errorCount_));
        }
        int spawnCount = 1;
        if (errorCount_ % 8 == 0) spawnCount = 3;
        else if (errorCount_ % 4 == 0) spawnCount = 2;
        for (int i = 0; i < spawnCount; ++i) {
            if (dialogs_.size() >= MAX_WINDOWS && !dialogs_.isEmpty())
                dialogs_.first()->close();
            spawnOne();
        }
    }

    void spawnOne() {
        const QString title = TITLES.at(randInt(0, TITLES.size() - 1));
        const QString message = MESSAGES.at(randInt(0, MESSAGES.size() - 1));
        auto *dialog = new FakeErrorDialog(title, message, icon_);
        dialog->onClosed = [this](FakeErrorDialog *d) { removeDialog(d); };
        QScreen *screen = QGuiApplication::primaryScreen();
        const QRect area = screen ? screen->availableGeometry() : QRect(0, 0, 1280, 800);
        const int margin = 20;
        const int minY = area.top() + 56;
        const int maxX = qMax(area.left(), area.right() - dialog->width() - margin + 1);
        const int maxY = qMax(minY, area.bottom() - dialog->height() - margin + 1);
        const int x = maxX > area.left() + margin
                          ? randInt(area.left() + margin, maxX) : area.left();
        const int y = maxY > minY ? randInt(minY, maxY) : minY;
        dialog->move(x, y);
        dialogs_.append(dialog);
        dialog->show();
    }

    void removeDialog(FakeErrorDialog *dialog) {
        dialogs_.removeAll(dialog);
    }

    bool running_ = false;
    int errorCount_ = 0;
    QList<FakeErrorDialog *> dialogs_;
    bool muted_ = false;
    QIcon icon_;
    QStringList musicCmd_;
    QProcess *music_ = nullptr;
    QTimer *timer_ = nullptr;
    StopPill *pill_ = nullptr;
    QSystemTrayIcon *tray_ = nullptr;
    QMenu *menu_ = nullptr;
};

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("sabyOS Crazy Error"));
    app.setFont(QFont(QStringLiteral("Ubuntu"), 10));
    app.setQuitOnLastWindowClosed(false);
    gTheme = Theme::load();
    QIcon::setThemeName(gTheme.iconTheme);
    ShiftWheelFilter shiftWheel(&app);
    app.installEventFilter(&shiftWheel);
    bool muted = false;
    for (int i = 1; i < argc; ++i) {
        if (QString::fromLocal8Bit(argv[i]) == "--mute") muted = true;
    }
    CrazyErrorController controller(muted);
    controller.start();
    return app.exec();
}

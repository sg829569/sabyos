// sabyOS Settings - C++ / Qt5 Widgets (no Python)
//
// Windows 11 style layout: left sidebar with search and categories, right
// stacked pages. Pages: Accounts, Network & Wi-Fi, Personalization, Apps,
// System, Mouse & Touchpad, Fingerprint, Update & security, About, Log, Debug.
// Supports the Saby Green and Dex Pink themes and follows the active theme
// in /etc/sabyos/theme.
//
// The helper commands are the same as in the old Python app:
//   sabyos-sudo-password status|on|off
//   sabyos-theme status|system-apply ID|refresh
//   ~/.config/sabyos/windows-runner
//   sabyos-swap status|set none|set file
//   sabyos-click-mode status|double|single
//   sabyos-update-autocheck status|set login=.. boot=.. startup=..
//   sabyos-network-setup status|scan|connect|wifi|install-support
//   sabyos-touchpad status|set tap=on scroll=on reverse=on dwt=on
//   sabyos-fingerprint status|enroll FINGER|delete FINGER|login on|off
//   sabyos-boot-debug status|on|off|boot-log
//   sabyos-app-debug list|env
//
// Build: see build.sh in this folder.
// Test:  --screenshot FILE [--page N] [--theme saby-green|dex-pink]
#include <QtWidgets>
#include <QtGui>
#include <QtCore>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>

#include <functional>
#include <algorithm>

#include <pwd.h>
#include <unistd.h>
#include <signal.h>

// ---------------------------------------------------------------------------
// Theme palette (same values as sabyos_theme.py)
// ---------------------------------------------------------------------------

struct Theme {
    QString id;
    QString name;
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

    static QHash<QString, QString> green() {
        return {
            {"bg", "#07110c"}, {"side_bg", "#050d09"}, {"card_bg", "#0c1a13"},
            {"card_title", "#d9ffe9"}, {"item_selected_text", "#f4fff9"},
            {"card_border", "#1e4030"}, {"border_soft", "#28513c"},
            {"field_bg", "#0e1e16"}, {"accent", "#2be879"}, {"accent_hover", "#54f294"},
            {"accent_text", "#04110b"}, {"text", "#e8f6ee"}, {"text_bright", "#f2fff8"},
            {"text_sub", "#b9e6cf"}, {"text_muted", "#94bfa8"}, {"text_disabled", "#5d7c6b"},
            {"good", "#7cf2ae"}, {"warn", "#ffd27a"},
            {"button_bg", "#10241a"}, {"button_hover", "#173b2a"},
            {"item_hover", "#0f2118"}, {"item_selected", "#174a33"},
            {"log_bg", "#050d09"}, {"log_text", "#c8efd9"}, {"scroll", "#2a5942"},
        };
    }

    static QHash<QString, QString> pink() {
        return {
            {"bg", "#2a0a1f"}, {"side_bg", "#200815"}, {"card_bg", "#3a1028"},
            {"card_title", "#ffd3ea"}, {"item_selected_text", "#fff0f8"},
            {"card_border", "#6b2550"}, {"border_soft", "#7e2f5f"},
            {"field_bg", "#320d23"}, {"accent", "#ff529e"}, {"accent_hover", "#ff78b6"},
            {"accent_text", "#2a0a1f"}, {"text", "#ffe0f2"}, {"text_bright", "#fff0f8"},
            {"text_sub", "#f5bbd8"}, {"text_muted", "#d69bbb"}, {"text_disabled", "#8f6480"},
            {"good", "#ff9ccb"}, {"warn", "#ffd27a"},
            {"button_bg", "#451433"}, {"button_hover", "#5a1b42"},
            {"item_hover", "#4a1634"}, {"item_selected", "#6b1b4a"},
            {"log_bg", "#200815"}, {"log_text", "#ffd6ea"}, {"scroll", "#7a2f5a"},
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

    QString qss(QString tpl) const {
        static const QRegularExpression rx("@([a-z_0-9]+)");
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
};

static Theme gTheme;

static const char *STYLE = R"QSS(
* { font-family: "Ubuntu", "DejaVu Sans", sans-serif; font-size: 10pt; }
QMainWindow, QWidget#root { background: @bg; }
QFrame#sidebar { background: @side_bg; border-right: 1px solid @card_border; }
QLabel#brand { font-size: 16pt; font-weight: 700; color: @text_bright; padding: 2px 6px; }
QLabel#who { font-size: 9pt; color: @text_muted; padding: 0 6px 4px 6px; }
QLineEdit#search, QLineEdit#netInput, QLineEdit#appSearch {
    background: @field_bg; border: 1px solid @card_border; border-radius: 5px;
    padding: 7px 10px; color: @text; selection-background-color: @accent;
    selection-color: @accent_text;
}
QLineEdit#search:focus, QLineEdit#netInput:focus, QLineEdit#appSearch:focus { border-color: @accent; }
QLineEdit#netInput:disabled { color: @text_disabled; background: @field_bg; }
QComboBox {
    background: @field_bg; border: 1px solid @card_border; border-radius: 5px;
    padding: 6px 10px; color: @text; min-height: 22px;
}
QComboBox:hover { border-color: @accent; }
QComboBox QAbstractItemView {
    background: @field_bg; color: @text; border: 1px solid @border_soft;
    selection-background-color: @item_selected; selection-color: @item_selected_text;
}
QListWidget#appsList {
    background: @field_bg; border: 1px solid @card_border; border-radius: 6px;
    color: @text; outline: 0; padding: 2px;
}
QListWidget#appsList::item { border-bottom: 1px solid @card_border; }
QListWidget#appsList::item:last { border-bottom: none; }
QFrame#appRow { background: transparent; }
QFrame#appRow:hover { background: @item_hover; }
QLabel#appName { color: @text_bright; font-weight: 600; }
QLabel#appMeta { color: @text_muted; font-size: 9pt; }
QPushButton#uninstallBtn { padding: 5px 14px; }
QListWidget#nav { background: transparent; border: none; color: @text; outline: 0; }
QListWidget#nav::item { padding: 9px 10px; border-radius: 5px; margin: 1px 0; }
QListWidget#nav::item:hover { background: @item_hover; }
QListWidget#nav::item:selected { background: @item_selected; color: @item_selected_text; }
QListWidget#netList {
    background: @field_bg; border: 1px solid @card_border; border-radius: 6px;
    color: @text; outline: 0; padding: 4px;
}
QListWidget#netList::item { padding: 7px 8px; border-radius: 4px; }
QListWidget#netList::item:hover { background: @item_hover; }
QListWidget#netList::item:selected { background: @item_selected; color: @item_selected_text; }
QStackedWidget, QWidget#page { background: @bg; }
QScrollArea { background: @bg; border: none; }
QScrollArea > QWidget > QWidget { background: @bg; }
QLabel#pageHead { font-size: 18pt; font-weight: 700; color: @text_bright; }
QLabel#pageSub { font-size: 9.5pt; color: @text_sub; }
QFrame#card { background: @card_bg; border: 1px solid @card_border; border-radius: 8px; }
QLabel#cardTitle { font-size: 12.5pt; font-weight: 600; color: @card_title; }
QLabel#statusGood { font-size: 11.5pt; font-weight: 600; color: @good; }
QLabel#muted { color: @text_muted; }
QLabel#fieldValue { color: @text_bright; }
QRadioButton, QCheckBox { color: @text; spacing: 8px; padding: 3px 0; }
QRadioButton::indicator {
    width: 18px; height: 18px; border-radius: 10px;
    border: 1.5px solid @text_muted; background: @field_bg;
}
QRadioButton::indicator:checked { border: 5px solid @accent; background: @field_bg; }
QRadioButton::indicator:disabled { border-color: @text_disabled; }
QCheckBox::indicator {
    width: 18px; height: 18px; border-radius: 4px;
    border: 1.5px solid @text_muted; background: @field_bg;
}
QCheckBox::indicator:checked { background: @accent; border-color: @accent; }
QPushButton {
    background: @button_bg; color: @text; border: 1px solid @border_soft;
    border-radius: 5px; padding: 8px 18px;
}
QPushButton:hover { background: @button_hover; border-color: @accent; }
QPushButton:disabled { color: @text_disabled; background: @field_bg; border-color: @card_border; }
QPushButton#primary {
    background: @accent; color: @accent_text; border: 1px solid @accent;
    font-weight: 600;
}
QPushButton#primary:hover { background: @accent_hover; }
QPushButton#primary:disabled { background: @field_bg; color: @text_disabled; border-color: @card_border; }
QPlainTextEdit {
    background: @log_bg; color: @log_text; border: 1px solid @card_border;
    border-radius: 6px;
}
QScrollBar:vertical { background: transparent; width: 10px; margin: 0; }
QScrollBar::handle:vertical { background: @scroll; border-radius: 4px; min-height: 28px; }
QScrollBar::handle:vertical:hover { background: @accent; }
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }
)QSS";

// ---------------------------------------------------------------------------
// small helpers
// ---------------------------------------------------------------------------

static QString rootPath(const QString &path) { return Theme::root() + path; }

static QString helperPath(const QString &name) {
    QString rooted = rootPath("/usr/local/bin/" + name);
    if (QFile::exists(rooted)) return rooted;
    return "/usr/local/bin/" + name;
}

static QString readText(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return QString();
    return QString::fromUtf8(f.readAll());
}

static QString sabyosVersion() {
    for (const QString &line : readText(rootPath("/etc/sabyos-release")).split('\n')) {
        QString s = line.trimmed();
        if (s.startsWith("SABYOS_VERSION="))
            return s.section('=', 1).trimmed().remove('"').remove('\'');
    }
    return QString();
}

static QString userName() {
    struct passwd *pw = getpwuid(getuid());
    if (pw && pw->pw_name) return QString::fromLocal8Bit(pw->pw_name);
    return qEnvironmentVariable("USER", "user");
}

static QString stateDir() {
    QString base = qEnvironmentVariable("XDG_STATE_HOME");
    if (base.isEmpty()) base = QDir::homePath() + "/.local/state";
    return base + "/sabyos";
}

static QString runSync(const QStringList &args, int timeoutMs = 8000) {
    if (args.isEmpty()) return QString();
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(args.first(), args.mid(1));
    if (!p.waitForStarted(3000)) return QString();
    if (!p.waitForFinished(timeoutMs)) {
        p.kill();
        p.waitForFinished(500);
    }
    return QString::fromUtf8(p.readAll()).trimmed();
}

static QJsonObject lastJson(const QString &text) {
    // Use the last JSON object line, so sudo messages before it do not matter.
    QJsonObject result;
    for (const QString &raw : text.split('\n')) {
        QString line = raw.trimmed();
        if (!line.startsWith('{')) continue;
        QJsonDocument doc = QJsonDocument::fromJson(line.toUtf8());
        if (doc.isObject()) result = doc.object();
    }
    return result;
}

static QString sudoPath() {
    for (const char *p : {"/usr/bin/sudo", "/bin/sudo"}) {
        QFileInfo fi(QString::fromLatin1(p));
        if (fi.exists() && fi.isExecutable()) return fi.absoluteFilePath();
    }
    return QStandardPaths::findExecutable("sudo");
}

static int gSudoNoPasswdCache = -1;

static void resetSudoNoPasswdCache() {
    // Call this after the sudo password setting or the sudoers files change,
    // so the next admin change uses the new rules and not a saved answer.
    gSudoNoPasswdCache = -1;
}

static bool sudoNoPasswd() {
    if (gSudoNoPasswdCache >= 0) return gSudoNoPasswdCache == 1;
    QString sudo = sudoPath();
    if (sudo.isEmpty()) {
        gSudoNoPasswdCache = 0;
        return false;
    }
    QProcess p;
    p.start(sudo, {"-n", "true"});
    bool ok = p.waitForStarted(2000) && p.waitForFinished(4000) && p.exitCode() == 0;
    gSudoNoPasswdCache = ok ? 1 : 0;
    return ok;
}

static QIcon navIcon(const QString &name, QStyle::StandardPixmap fallback) {
    QIcon icon = QIcon::fromTheme(name);
    if (icon.isNull()) icon = QApplication::style()->standardIcon(fallback);
    return icon;
}

static QLabel *hintLabel(const QString &text) {
    auto *l = new QLabel(text);
    l->setObjectName("muted");
    l->setWordWrap(true);
    return l;
}

static QLabel *statusLabel(const QString &text) {
    auto *l = new QLabel(text);
    l->setObjectName("statusGood");
    l->setWordWrap(true);
    return l;
}

static QHBoxLayout *applyRow(QPushButton *btn) {
    auto *row = new QHBoxLayout();
    row->addStretch(1);
    btn->setObjectName("primary");
    row->addWidget(btn);
    return row;
}

// ---------------------------------------------------------------------------
// Settings window
// ---------------------------------------------------------------------------

struct InstalledApp {
    QString id;
    QString name;
    QString comment;
    QString icon;
    QString kind;
    QString owner;
    QString package;
    QString size;
    qint64 sizeKb = 0;
    bool isProtected = false;
    QString source;
};

class SettingsWindow : public QMainWindow {
public:
    SettingsWindow() : QMainWindow(nullptr) {
        setWindowTitle("sabyOS Settings");
        resize(1060, 720);
        setMinimumSize(880, 600);
        QString iconPath = rootPath("/usr/share/icons/" + gTheme.iconTheme + "/256x256/apps/sabyos.png");
        if (!QFile::exists(iconPath))
            iconPath = rootPath("/usr/share/icons/hicolor/256x256/apps/sabyos.png");
        if (QFile::exists(iconPath)) setWindowIcon(QIcon(iconPath));
        applyStyle();

        auto *root = new QWidget();
        root->setObjectName("root");
        setCentralWidget(root);
        auto *outer = new QHBoxLayout(root);
        outer->setContentsMargins(0, 0, 0, 0);
        outer->setSpacing(0);

        // --- sidebar ---
        auto *side = new QFrame();
        side->setObjectName("sidebar");
        side->setFixedWidth(236);
        auto *sl = new QVBoxLayout(side);
        sl->setContentsMargins(10, 16, 10, 12);
        sl->setSpacing(8);
        auto *brand = new QLabel("Settings");
        brand->setObjectName("brand");
        sl->addWidget(brand);
        auto *who = new QLabel(userName() + "@" + QSysInfo::machineHostName());
        who->setObjectName("who");
        sl->addWidget(who);
        mSearch = new QLineEdit();
        mSearch->setObjectName("search");
        mSearch->setPlaceholderText("Find a setting");
        mSearch->setClearButtonEnabled(true);
        sl->addWidget(mSearch);
        mNav = new QListWidget();
        mNav->setObjectName("nav");
        mNav->setFrameShape(QFrame::NoFrame);
        mNav->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        mNav->setIconSize(QSize(18, 18));
        struct NavDef { const char *name; const char *icon; QStyle::StandardPixmap fb; };
        const NavDef navDefs[] = {
            {"Accounts", "system-users", QStyle::SP_DirHomeIcon},
            {"Network & Wi-Fi", "network-wireless", QStyle::SP_DriveNetIcon},
            {"Bluetooth", "bluetooth", QStyle::SP_ComputerIcon},
            {"Personalization", "preferences-desktop-theme", QStyle::SP_DesktopIcon},
            {"Apps", "system-run", QStyle::SP_ComputerIcon},
            {"System", "preferences-system", QStyle::SP_DriveHDIcon},
            {"Mouse", "input-mouse", QStyle::SP_FileDialogDetailedView},
            {"Fingerprint", "fingerprint", QStyle::SP_DialogApplyButton},
            {"Update & security", "system-software-update", QStyle::SP_BrowserReload},
            {"About", "help-about", QStyle::SP_MessageBoxInformation},
            {"Log", "text-x-generic", QStyle::SP_FileDialogListView},
            {"Debug", "utilities-system-monitor", QStyle::SP_FileDialogInfoView},
        };
        for (const NavDef &d : navDefs)
            mNav->addItem(new QListWidgetItem(navIcon(QString::fromLatin1(d.icon), d.fb),
                                              QString::fromLatin1(d.name)));
        sl->addWidget(mNav, 1);
        outer->addWidget(side);

        // --- pages ---
        mStack = new QStackedWidget();
        outer->addWidget(mStack, 1);
        mStack->addWidget(buildAccountsPage());
        mStack->addWidget(buildNetworkPage());
        mStack->addWidget(buildBluetoothPage());
        mStack->addWidget(buildPersonalizationPage());
        mStack->addWidget(buildAppsPage());
        mStack->addWidget(buildSystemPage());
        mStack->addWidget(buildMousePage());
        mStack->addWidget(buildFingerprintPage());
        mStack->addWidget(buildUpdatePage());
        mStack->addWidget(buildAboutPage());
        mStack->addWidget(buildLogPage());
        mStack->addWidget(buildDebugPage());

        connect(mNav, &QListWidget::currentRowChanged, this, [this](int row) {
            if (row < 0) return;
            mStack->setCurrentIndex(row);
            if (row == 1) refreshNetwork();
            if (row == 2) refreshBluetooth();
            if (row == 4) refreshApps();
            if (row == 6) refreshTouchpad();
            if (row == 7) refreshFingerprint();
            if (row == 9) updateAbout();
            if (row == 11) refreshDebug();
        });
        connect(mSearch, &QLineEdit::textChanged, this, [this](const QString &text) {
            const QString needle = text.trimmed().toLower();
            for (int i = 0; i < mNav->count(); ++i) {
                QListWidgetItem *item = mNav->item(i);
                item->setHidden(!needle.isEmpty() && !item->text().trimmed().toLower().contains(needle));
            }
        });
        mNav->setCurrentRow(0);
        refreshAll();
    }

    void selectPage(int row) {
        if (row >= 0 && row < mNav->count()) mNav->setCurrentRow(row);
    }

private:
    // ---- common ----
    void applyStyle() {
        setStyleSheet(gTheme.qss(QString::fromLatin1(STYLE)));
    }

    QWidget *makePage(const QString &title, const QString &sub, QVBoxLayout *&body) {
        auto *scroll = new QScrollArea();
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        auto *inner = new QWidget();
        inner->setObjectName("page");
        auto *pl = new QVBoxLayout(inner);
        pl->setContentsMargins(34, 26, 34, 26);
        pl->setSpacing(12);
        auto *head = new QLabel(title);
        head->setObjectName("pageHead");
        pl->addWidget(head);
        auto *subL = new QLabel(sub);
        subL->setObjectName("pageSub");
        subL->setWordWrap(true);
        pl->addWidget(subL);
        scroll->setWidget(inner);
        body = pl;
        return scroll;
    }

    QFrame *makeCard(const QString &title, QVBoxLayout *&content) {
        auto *card = new QFrame();
        card->setObjectName("card");
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(20, 16, 20, 16);
        cl->setSpacing(8);
        if (!title.isEmpty()) {
            auto *t = new QLabel(title);
            t->setObjectName("cardTitle");
            cl->addWidget(t);
        }
        content = cl;
        return card;
    }

    void appendLog(const QString &text) {
        const QString clean = text.trimmed();
        if (clean.isEmpty()) return;
        if (mLog) mLog->appendPlainText(clean);
    }

    void startCommand(const QStringList &cmd, const QByteArray &stdinData,
                      std::function<void(int, const QString &)> done) {
        if (cmd.isEmpty() || cmd.first().isEmpty()) {
            done(-1, "Could not start the helper.");
            return;
        }
        QProcess *proc = new QProcess(this);
        proc->setProcessChannelMode(QProcess::MergedChannels);
        connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                [proc, done](int code, QProcess::ExitStatus) {
                    if (proc->property("handled").toBool()) return;
                    proc->setProperty("handled", true);
                    QByteArray out = proc->readAll();
                    proc->deleteLater();
                    done(code, QString::fromUtf8(out).trimmed());
                });
        connect(proc, &QProcess::errorOccurred, this, [proc, done](QProcess::ProcessError err) {
            if (err != QProcess::FailedToStart) return;
            if (proc->property("handled").toBool()) return;
            proc->setProperty("handled", true);
            proc->deleteLater();
            done(-1, "Could not start the helper.");
        });
        proc->start(cmd.first(), cmd.mid(1));
        if (!stdinData.isEmpty() && proc->waitForStarted(2000)) {
            proc->write(stdinData);
            proc->closeWriteChannel();
        }
    }

    bool buildPrivileged(const QStringList &args, const QString &title, const QString &label,
                         QStringList &cmd, QByteArray &stdinData) {
        QString sudo = sudoPath();
        if (sudo.isEmpty()) {
            appendLog("sudo is not installed. Run: sabyos-user-mode root");
            return false;
        }
        if (sudoNoPasswd()) {
            cmd = QStringList{sudo, "-n"} + args;
            stdinData.clear();
            return true;
        }
        bool ok = false;
        QString password = QInputDialog::getText(this, title, label.arg(userName()),
                                                 QLineEdit::Password, QString(), &ok);
        if (!ok || password.isEmpty()) {
            appendLog("Cancelled. The setting was not changed.");
            return false;
        }
        cmd = QStringList{sudo, "-S", "-p", ""} + args;
        stdinData = (password + "\n").toUtf8();
        return true;
    }

    QString cleanSudoOutput(const QString &data) {
        QStringList shown;
        for (const QString &raw : data.split('\n')) {
            QString line = raw.trimmed();
            if (line.isEmpty()) continue;
            QString low = line.toLower();
            if (low.contains("incorrect password") || low.startsWith("sudo: ")) continue;
            shown.append(line);
        }
        while (shown.size() > 12) shown.removeFirst();
        return shown.join("\n");
    }

    void refreshAll() {
        refreshSudo();
        refreshTheme();
        refreshRunner();
        refreshExpert();
        refreshSwap();
        refreshClickMode();
        refreshTouchpad();
        refreshNetwork();
        refreshFingerprint();
        refreshUpdate();
        updateAbout();
        refreshDebug();
    }

    // ---- Accounts: sudo password ----
    QWidget *buildAccountsPage() {
        QVBoxLayout *body = nullptr;
        QWidget *page = makePage("Accounts", "Sudo password and administrator rights", body);
        QVBoxLayout *cl = nullptr;
        QFrame *card = makeCard("Sudo password", cl);
        mSudoStatus = statusLabel("Checking current setting...");
        cl->addWidget(mSudoStatus);
        mSudoAsk = new QRadioButton("Ask for my password (recommended)");
        mSudoAsk->setToolTip("sudo, pkexec and admin apps ask for your password each time.");
        mSudoNo = new QRadioButton("No sudo password (allow sudo and admin apps without a password)");
        mSudoNo->setToolTip("Members of the sudo group can run sudo, pkexec and admin apps without a password.");
        cl->addWidget(mSudoAsk);
        cl->addWidget(hintLabel("Keeps your computer safer. sudo, pkexec and admin apps ask for your password."));
        cl->addSpacing(4);
        cl->addWidget(mSudoNo);
        cl->addWidget(hintLabel("Convenient, but less safe. Anyone at your unlocked desktop can run admin "
                                "commands and change system files without a password."));
        cl->addSpacing(4);
        mSudoApply = new QPushButton("Apply");
        mSudoApply->setEnabled(false);
        cl->addLayout(applyRow(mSudoApply));
        body->addWidget(card);
        body->addWidget(hintLabel("Your choice is saved and applied again at every boot. On the live USB, "
                                  "\"Ask for my password\" also turns off the live user's password-free admin rights."));
        body->addStretch(1);
        connect(mSudoAsk, &QRadioButton::toggled, this, [this](bool) { sudoSelectionChanged(); });
        connect(mSudoNo, &QRadioButton::toggled, this, [this](bool) { sudoSelectionChanged(); });
        connect(mSudoApply, &QPushButton::clicked, this, [this] { applySudo(); });
        return page;
    }

    void refreshSudo() {
        QString mode = runSync({helperPath("sabyos-sudo-password"), "status"}).section('\n', -1).trimmed();
        if (mode != "on" && mode != "off") mode = "on";
        mSudoMode = mode;
        QSignalBlocker b1(mSudoAsk), b2(mSudoNo);
        if (mode == "off") {
            mSudoNo->setChecked(true);
            mSudoStatus->setText("Current setting: No sudo password");
        } else {
            mSudoAsk->setChecked(true);
            mSudoStatus->setText("Current setting: Ask for my password");
        }
        mSudoApply->setEnabled(false);
    }

    QString selectedSudo() { return mSudoNo->isChecked() ? "off" : "on"; }

    void sudoSelectionChanged() {
        mSudoApply->setEnabled(!mBusy && selectedSudo() != mSudoMode);
    }

    void applySudo() {
        if (mBusy) return;
        QString want = selectedSudo();
        if (want == mSudoMode) return;
        QString label = want == "off" ? "No sudo password" : "Ask for my password";
        if (QMessageBox::question(this, "Change sudo password setting",
                                  QString("Change the setting to \"%1\"?\n\n"
                                          "You may need to enter your current password to apply this change.")
                                      .arg(label),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
            refreshSudo();
            return;
        }
        QString helper = helperPath("sabyos-sudo-password");
        QStringList cmd;
        QByteArray stdinData;
        if (!buildPrivileged({helper, want}, "Administrator password",
                             "Enter the password for %1\nto change this setting:", cmd, stdinData)) {
            refreshSudo();
            return;
        }
        mBusy = true;
        mSudoApply->setEnabled(false);
        mSudoStatus->setText("Applying...");
        appendLog("$ sudo sabyos-sudo-password " + want);
        startCommand(cmd, stdinData, [this, want](int code, const QString &out) {
            mBusy = false;
            // Forget the old "sudo needs no password" answer: the next admin
            // change must use the rules that are now on disk.
            resetSudoNoPasswdCache();
            QString cleaned = cleanSudoOutput(out);
            if (!cleaned.isEmpty()) appendLog(cleaned);
            appendLog(code == 0 ? "Setting saved." : "The change was not applied.");
            refreshSudo();
            if (code != 0) {
                QString why = cleaned.isEmpty() ? QString("unknown error") : cleaned;
                QMessageBox::warning(this, "Sudo password setting",
                                     "The new sudo password setting was not saved.\n\n" + why +
                                         "\n\nThe setting stays as it was. Try again, or run this "
                                         "command in a terminal:\n  sudo sabyos-sudo-password " + want);
            }
        });
    }

    // ---- Personalization: desktop theme ----
    QWidget *buildPersonalizationPage() {
        QVBoxLayout *body = nullptr;
        QWidget *page = makePage("Personalization", "Desktop theme (Saby Green / Dex Pink)", body);
        QVBoxLayout *cl = nullptr;
        QFrame *card = makeCard("Desktop theme", cl);
        mThemeStatus = statusLabel("Current theme: Saby Green");
        cl->addWidget(mThemeStatus);
        mGreenRadio = new QRadioButton("Saby Green - green icons, green wallpaper");
        mPinkRadio = new QRadioButton("Dex Pink - DexPatch pink style: pink icons, animated GIF wallpaper and apps");
        mGreenRadio->setToolTip("Classic sabyOS green desktop: green and dark green icons, green apps and the green wallpaper.");
        mPinkRadio->setToolTip("Dex Pink: plum and hot pink desktop, pink icons, the supplied animated GIF wallpaper, "
                               "pink login screen, boot splash and pink sabyOS apps.");
        cl->addWidget(mGreenRadio);
        cl->addWidget(mPinkRadio);
        cl->addWidget(hintLabel(
            "Works on KDE Plasma and LXDE: window colors, panel, icons, wallpaper, lock screen, login screen, "
            "boot splash, GTK apps, neofetch, Wine windows and sabyOS apps. The default KDE Plasma desktop plays "
            "the animated Dex Pink GIF wallpaper. The lightweight LXDE desktop uses a flat image instead."));
        cl->addSpacing(4);
        mThemeApply = new QPushButton("Apply theme");
        mThemeApply->setEnabled(false);
        cl->addLayout(applyRow(mThemeApply));
        body->addWidget(card);
        body->addStretch(1);
        connect(mGreenRadio, &QRadioButton::toggled, this, [this](bool) { themeSelectionChanged(); });
        connect(mPinkRadio, &QRadioButton::toggled, this, [this](bool) { themeSelectionChanged(); });
        connect(mThemeApply, &QPushButton::clicked, this, [this] { applyTheme(); });
        return page;
    }

    void refreshTheme() {
        gTheme = Theme::load();
        mCurrentTheme = gTheme.id;
        {
            QSignalBlocker b1(mGreenRadio), b2(mPinkRadio);
            if (gTheme.id == "dex-pink") mPinkRadio->setChecked(true);
            else mGreenRadio->setChecked(true);
        }
        mThemeStatus->setText("Current theme: " + gTheme.name);
        mThemeApply->setEnabled(false);
    }

    QString selectedTheme() { return mPinkRadio->isChecked() ? "dex-pink" : "saby-green"; }

    void themeSelectionChanged() {
        mThemeApply->setEnabled(!mBusy && selectedTheme() != mCurrentTheme);
    }

    void reloadTheme() {
        gTheme = Theme::load();
        QIcon::setThemeName(gTheme.iconTheme);
        applyStyle();
        refreshTheme();
        if (mAboutValues.contains("Desktop theme"))
            mAboutValues["Desktop theme"]->setText(gTheme.name + " (" + gTheme.id + ")");
    }

    void applyTheme() {
        if (mBusy) return;
        QString want = selectedTheme();
        if (want == mCurrentTheme) return;
        QString label = want == "dex-pink" ? "Dex Pink" : "Saby Green";
        if (QMessageBox::question(this, "Change desktop theme",
                                  QString("Change the desktop theme to %1?\n\n"
                                          "KDE Plasma and LXDE, the icons, wallpaper, login screen, boot splash "
                                          "and sabyOS apps will use the new theme. You may need to enter your "
                                          "password.").arg(label),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
            refreshTheme();
            return;
        }
        QString helper = helperPath("sabyos-theme");
        if (!QFile::exists(helper)) {
            appendLog("The theme helper /usr/local/bin/sabyos-theme is missing. Run sabyos-update.");
            refreshTheme();
            return;
        }
        QStringList cmd;
        QByteArray stdinData;
        if (!buildPrivileged({helper, "system-apply", want}, "Administrator password",
                             "Enter the password for %1\nto change the desktop theme:", cmd, stdinData)) {
            refreshTheme();
            return;
        }
        mBusy = true;
        mThemeApply->setEnabled(false);
        mThemeStatus->setText("Applying theme... This can take a few seconds.");
        appendLog("$ sudo sabyos-theme system-apply " + want);
        startCommand(cmd, stdinData, [this, want, helper](int code, const QString &out) {
            mBusy = false;
            QString cleaned = cleanSudoOutput(out);
            if (!cleaned.isEmpty()) appendLog(cleaned);
            if (code == 0) {
                mCurrentTheme = want;
                reloadTheme();
                appendLog("Theme applied. Reloading the desktop...");
                // Reload Plasma / LXDE in the background as the normal user.
                QProcess *rp = new QProcess(this);
                rp->setProcessChannelMode(QProcess::MergedChannels);
                connect(rp, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), rp,
                        &QObject::deleteLater);
                rp->start(helper, {"refresh"});
            } else {
                appendLog("The theme was not changed.");
                refreshTheme();
            }
        });
    }

    // ---- Apps: installed apps (Hotfix 69) + Windows runner ----
    QWidget *buildAppsPage() {
        QVBoxLayout *body = nullptr;
        QWidget *page = makePage("Apps", "Installed apps and Windows app settings", body);

        // Installed apps card, like Windows 11 Settings > Apps > Installed apps.
        QVBoxLayout *al = nullptr;
        QFrame *appsCard = makeCard("Installed apps", al);
        mAppsStatus = statusLabel("Open this page to load the installed apps.");
        al->addWidget(mAppsStatus);
        mAppsSearch = new QLineEdit();
        mAppsSearch->setObjectName("appSearch");
        mAppsSearch->setPlaceholderText("Search apps");
        mAppsSearch->setClearButtonEnabled(true);
        mAppsSearch->setMinimumWidth(120);
        al->addWidget(mAppsSearch);
        QHBoxLayout *appTools = new QHBoxLayout();
        appTools->setSpacing(8);
        mAppsFilter = new QComboBox();
        mAppsFilter->addItems({"All apps", "Desktop apps", "Flatpak apps", "sabyOS Community", "System apps"});
        mAppsFilter->setToolTip("Show all apps, desktop apps, Flatpak apps, sabyOS Community apps, or system components.");
        mAppsFilter->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        mAppsFilter->setMinimumContentsLength(8);
        mAppsSort = new QComboBox();
        mAppsSort->addItems({"Sort by name", "Sort by size"});
        mAppsSort->setToolTip("Sort the app list by name or by size.");
        mAppsSort->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        mAppsSort->setMinimumContentsLength(7);
        mAppsRefresh = new QPushButton("Refresh");
        mAppsRefresh->setToolTip("Load the installed apps again.");
        appTools->addWidget(mAppsFilter);
        appTools->addWidget(mAppsSort);
        appTools->addStretch(1);
        appTools->addWidget(mAppsRefresh);
        al->addLayout(appTools);
        mAppsList = new QListWidget();
        mAppsList->setObjectName("appsList");
        mAppsList->setSelectionMode(QAbstractItemView::NoSelection);
        mAppsList->setFocusPolicy(Qt::NoFocus);
        mAppsList->setMinimumHeight(320);
        al->addWidget(mAppsList);
        al->addWidget(hintLabel("Click Uninstall to remove an app. The list shows the apps you can remove; personal files stay on the computer."));
        body->addWidget(appsCard);
        connect(mAppsSearch, &QLineEdit::textChanged, this, [this](const QString &) { applyAppsFilter(); });
        connect(mAppsFilter, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) { applyAppsFilter(); });
        connect(mAppsSort, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) { applyAppsFilter(); });
        connect(mAppsRefresh, &QPushButton::clicked, this, [this] { refreshApps(); });

        QVBoxLayout *cl = nullptr;
        QFrame *card = makeCard("Run Windows apps with", cl);
        mRunnerStatus = statusLabel("Current runner: Standard Wine");
        cl->addWidget(mRunnerStatus);
        mWineRadio = new QRadioButton("Standard Wine (clean profile in ~/.wine)");
        mSabyWineRadio = new QRadioButton("sabyWine - our modified Wine, own layer (profile in ~/.wine-sabywine)");
        mCompatRadio = new QRadioButton("sabyOS Compatibility Layer - combined layer (profile in ~/.wine-sabyos)");
        mProtonRadio = new QRadioButton("Proton layer - GE-Proton / Proton with umu-launcher (profile in ~/.wine-proton)");
        mWineRadio->setToolTip("Use the normal Wine prefix for Windows apps and installers.");
        mSabyWineRadio->setToolTip("sabyWine: our modified Wine with DXVK support, Microsoft DirectX tools "
                                   "and sabyOS tuning in its own profile.");
        mCompatRadio->setToolTip("Combined layer: sabyWine when installed, plus GE-Proton, Proton and LiberNT engines.");
        mProtonRadio->setToolTip("Start Windows programs with GE-Proton or Proton (UMU-Proton) using umu-launcher.");
        cl->addWidget(mWineRadio);
        cl->addWidget(hintLabel("Standard Wine setup. It uses Wine 11 (stable) or Wine 12 (unstable) if you "
                                "installed it from sabyOS Store or the installer."));
        cl->addWidget(mSabyWineRadio);
        cl->addWidget(hintLabel("sabyWine is our modified Wine (Wine 11.0 base + sabyOS tuning + Microsoft "
                                "DirectX-Headers and DXC). It works here as its own layer and as the Wine engine "
                                "inside the combined sabyOS Compatibility Layer. Install it in Store > Extensions > "
                                "Windows Compatibility Layer."));
        cl->addWidget(mCompatRadio);
        cl->addWidget(hintLabel("Combined layer for modern apps and games. It uses sabyWine when installed and "
                                "falls back to the selected Wine. When Vulkan works, sabyOS adds its bundled DXVK "
                                "graphics layer; without a real Vulkan device (for example in some VMware setups) "
                                "it uses WineD3D instead. GE-Proton, Proton (UMU-Proton) with umu-launcher and "
                                "LiberNT NT mode are part of this layer (sabyos-win-layer run --engine ge-proton "
                                "-- app.exe)."));
        cl->addWidget(mProtonRadio);
        cl->addWidget(hintLabel("Uses GE-Proton (or Proton / UMU-Proton when GE-Proton is missing) through "
                                "umu-launcher. Install them in Store > Extensions > Windows Compatibility Layer. "
                                ".msi and .bat files use the Wine engine instead."));
        cl->addSpacing(4);
        mRunnerApply = new QPushButton("Apply");
        mRunnerApply->setEnabled(false);
        cl->addLayout(applyRow(mRunnerApply));
        body->addWidget(card);
        body->addStretch(1);
        for (QRadioButton *r : {mWineRadio, mSabyWineRadio, mCompatRadio, mProtonRadio})
            connect(r, &QRadioButton::toggled, this, [this](bool) { runnerSelectionChanged(); });
        connect(mRunnerApply, &QPushButton::clicked, this, [this] { applyRunner(); });
        return page;
    }

    QString runnerFile() const {
        return QDir::homePath() + "/.config/sabyos/windows-runner";
    }

    void refreshRunner() {
        QString runner = "wine";
        QString value = readText(runnerFile()).trimmed().toLower();
        if (value == "wine" || value == "sabywine" || value == "compat" || value == "proton")
            runner = value;
        mCurrentRunner = runner;
        {
            QSignalBlocker b1(mWineRadio), b2(mSabyWineRadio), b3(mCompatRadio), b4(mProtonRadio);
            if (runner == "compat") mCompatRadio->setChecked(true);
            else if (runner == "sabywine") mSabyWineRadio->setChecked(true);
            else if (runner == "proton") mProtonRadio->setChecked(true);
            else mWineRadio->setChecked(true);
        }
        QString wineLabel = "Standard Wine";
        QString ver = runSync({helperPath("sabyos-wine-version"), "status"}, 4000);
        if (!ver.isEmpty()) wineLabel = "Standard " + ver;
        if (runner == "compat") mRunnerStatus->setText("Current runner: sabyOS Compatibility Layer");
        else if (runner == "sabywine") mRunnerStatus->setText("Current runner: sabyWine (own layer)");
        else if (runner == "proton") mRunnerStatus->setText("Current runner: GE-Proton / Proton (umu-launcher)");
        else mRunnerStatus->setText("Current runner: " + wineLabel);
        mRunnerApply->setEnabled(false);
    }

    QString selectedRunner() {
        if (mSabyWineRadio->isChecked()) return "sabywine";
        if (mCompatRadio->isChecked()) return "compat";
        if (mProtonRadio->isChecked()) return "proton";
        return "wine";
    }

    void runnerSelectionChanged() {
        if (mRunnerApply) mRunnerApply->setEnabled(selectedRunner() != mCurrentRunner);
    }

    void applyRunner() {
        QString want = selectedRunner();
        QDir().mkpath(QFileInfo(runnerFile()).absolutePath());
        QFile f(runnerFile());
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            QMessageBox::warning(this, "sabyOS Settings",
                                 "Could not save the runner setting: " + f.errorString());
            return;
        }
        f.write((want + "\n").toUtf8());
        f.close();
        QString label = "Standard Wine";
        if (want == "compat") label = "sabyOS Compatibility Layer";
        else if (want == "sabywine") label = "sabyWine (own layer)";
        else if (want == "proton") label = "GE-Proton / Proton (umu-launcher)";
        appendLog("Windows app runner saved: " + label);
        refreshRunner();
    }

    // ---- Apps: installed app list and safe uninstall (Hotfix 69) ----
    QString formatAppSize(const InstalledApp &a) const {
        if (!a.size.isEmpty()) return a.size;
        if (a.sizeKb <= 0) return QString();
        if (a.sizeKb >= 1048576)
            return QString::number(a.sizeKb / 1048576.0, 'f', 1) + " GB";
        if (a.sizeKb >= 1024)
            return QString::number(a.sizeKb / 1024.0, 'f', 0) + " MB";
        return QString::number(a.sizeKb) + " KB";
    }

    void refreshApps() {
        if (!mAppsList || mAppsBusy) return;
        mAppsBusy = true;
        if (mAppsRefresh) mAppsRefresh->setEnabled(false);
        if (mAppsStatus) mAppsStatus->setText("Loading installed apps...");
        appendLog("$ sabyos-app-manager list");
        startCommand({helperPath("sabyos-app-manager"), "list"}, QByteArray(),
                     [this](int code, const QString &out) {
            mAppsBusy = false;
            if (mAppsRefresh) mAppsRefresh->setEnabled(true);
            QJsonDocument doc = QJsonDocument::fromJson(out.toUtf8());
            if (code != 0 || !doc.isArray()) {
                mInstalledApps.clear();
                applyAppsFilter();
                if (mAppsStatus) {
                    if (!QFile::exists(helperPath("sabyos-app-manager")))
                        mAppsStatus->setText("Apps helper is missing. Install the latest sabyOS update.");
                    else
                        mAppsStatus->setText("Could not read the installed apps. Click Refresh to try again.");
                }
                return;
            }
            mInstalledApps.clear();
            for (const QJsonValue &v : doc.array()) {
                QJsonObject o = v.toObject();
                InstalledApp a;
                a.id = o.value("id").toString();
                a.name = o.value("name").toString();
                if (a.name.isEmpty()) a.name = o.value("owner").toString();
                a.comment = o.value("comment").toString();
                a.icon = o.value("icon").toString();
                a.kind = o.value("kind").toString();
                a.owner = o.value("owner").toString();
                a.package = o.value("package").toString();
                a.size = o.value("size").toString();
                a.sizeKb = static_cast<qint64>(o.value("size_kb").toDouble(0));
                a.isProtected = o.value("protected").toBool(false);
                a.source = o.value("source").toString();
                mInstalledApps.append(a);
            }
            appendLog(QString("Installed apps: %1").arg(mInstalledApps.size()));
            applyAppsFilter();
        });
    }

    void applyAppsFilter() {
        if (!mAppsList) return;
        mAppsList->clear();
        const QString needle = mAppsSearch ? mAppsSearch->text().trimmed().toLower() : QString();
        const QString filter = mAppsFilter ? mAppsFilter->currentText() : QStringLiteral("All apps");
        const bool bySize = mAppsSort && mAppsSort->currentText().contains("size", Qt::CaseInsensitive);
        QList<InstalledApp> shown;
        for (const InstalledApp &a : mInstalledApps) {
            bool keep = false;
            if (filter == "All apps") keep = !a.isProtected;
            else if (filter == "Desktop apps") keep = !a.isProtected && a.kind == "apt";
            else if (filter == "Flatpak apps") keep = !a.isProtected && a.kind == "flatpak";
            else if (filter == "sabyOS Community") keep = !a.isProtected && a.kind.startsWith("community");
            else if (filter == "System apps") keep = a.isProtected;
            if (!keep) continue;
            if (!needle.isEmpty()) {
                const QString hay = (a.name + " " + a.owner + " " + a.package + " " +
                                     a.comment + " " + a.source).toLower();
                if (!hay.contains(needle)) continue;
            }
            shown.append(a);
        }
        std::sort(shown.begin(), shown.end(), [bySize](const InstalledApp &x, const InstalledApp &y) {
            if (bySize && x.sizeKb != y.sizeKb) return x.sizeKb > y.sizeKb;
            return QString::localeAwareCompare(x.name, y.name) < 0;
        });
        for (const InstalledApp &a : shown) {
            auto *item = new QListWidgetItem();
            item->setSizeHint(QSize(0, 62));
            mAppsList->addItem(item);
            auto *row = new QFrame();
            row->setObjectName("appRow");
            auto *rl = new QHBoxLayout(row);
            rl->setContentsMargins(10, 6, 10, 6);
            rl->setSpacing(12);
            auto *iconLbl = new QLabel();
            iconLbl->setFixedSize(36, 36);
            iconLbl->setAlignment(Qt::AlignCenter);
            QIcon ic = a.icon.isEmpty() ? QIcon() : QIcon::fromTheme(a.icon);
            if (ic.isNull())
                ic = style()->standardIcon(a.isProtected ? QStyle::SP_ComputerIcon : QStyle::SP_FileDialogDetailedView);
            iconLbl->setPixmap(ic.pixmap(32, 32));
            rl->addWidget(iconLbl);
            auto *textCol = new QVBoxLayout();
            textCol->setContentsMargins(0, 0, 0, 0);
            textCol->setSpacing(1);
            auto *nameLbl = new QLabel(a.name);
            nameLbl->setObjectName("appName");
            textCol->addWidget(nameLbl);
            QStringList meta;
            if (!a.source.isEmpty()) meta.append(a.source);
            const QString idText = !a.package.isEmpty() ? a.package : a.owner;
            if (!idText.isEmpty()) meta.append(idText);
            const QString size = formatAppSize(a);
            if (!size.isEmpty()) meta.append(size);
            auto *metaLbl = new QLabel(meta.join(QStringLiteral("  \u2022  ")));
            metaLbl->setObjectName("appMeta");
            textCol->addWidget(metaLbl);
            rl->addLayout(textCol, 1);
            if (!a.comment.isEmpty()) {
                row->setToolTip(a.comment);
                nameLbl->setToolTip(a.comment);
            }
            if (a.isProtected) {
                auto *sysLbl = new QLabel("System app");
                sysLbl->setObjectName("muted");
                rl->addWidget(sysLbl);
            } else {
                auto *btn = new QPushButton("Uninstall");
                btn->setObjectName("uninstallBtn");
                btn->setToolTip("Uninstall " + a.name + " (needs administrator rights).");
                connect(btn, &QPushButton::clicked, this, [this, a] { uninstallApp(a); });
                rl->addWidget(btn);
            }
            mAppsList->setItemWidget(item, row);
        }
        if (mAppsStatus) {
            if (mInstalledApps.isEmpty()) mAppsStatus->setText("No installed apps were found.");
            else if (shown.isEmpty()) mAppsStatus->setText("No apps match the search or filter.");
            else if (filter == "All apps" && needle.isEmpty())
                mAppsStatus->setText(QString("%1 apps").arg(shown.size()));
            else
                mAppsStatus->setText(QString("%1 of %2 apps").arg(shown.size()).arg(mInstalledApps.size()));
        }
    }

    void uninstallApp(const InstalledApp &a) {
        if (mAppsBusy) return;
        const QString what = !a.package.isEmpty() ? a.package : a.owner;
        const QString text = QStringLiteral("Uninstall \"%1\"?\n\n"
                                            "This removes %2 from the computer. Other apps that need it may "
                                            "also stop working. Your personal files stay.")
                                 .arg(a.name, what);
        if (QMessageBox::question(this, "Uninstall app", text,
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        QStringList cmd;
        QByteArray stdinData;
        if (!buildPrivileged({helperPath("sabyos-app-manager"), "uninstall", a.kind, a.owner},
                             "Uninstall app",
                             "Enter the password for %1\nto uninstall " + a.name + ":", cmd, stdinData))
            return;
        mAppsBusy = true;
        if (mAppsRefresh) mAppsRefresh->setEnabled(false);
        if (mAppsStatus) mAppsStatus->setText("Uninstalling " + a.name + "... This can take a moment.");
        if (mAppsList) mAppsList->setEnabled(false);
        appendLog("$ sudo sabyos-app-manager uninstall " + a.kind + " " + a.owner);
        startCommand(cmd, stdinData, [this, a](int code, const QString &out) {
            mAppsBusy = false;
            if (mAppsList) mAppsList->setEnabled(true);
            const QString cleaned = cleanSudoOutput(out);
            if (!cleaned.isEmpty()) appendLog(cleaned);
            if (code == 0) {
                appendLog("Uninstalled " + a.name + ".");
            } else {
                appendLog("Could not uninstall " + a.name + ".");
                QMessageBox::warning(this, "Uninstall app",
                                     "Could not uninstall " + a.name + ".\n\n" +
                                         (cleaned.isEmpty() ? QString("Check the system and try again.") : cleaned));
            }
            refreshApps();
        });
    }

    // ---- System: Expert Linux and swap memory ----
    QWidget *buildSystemPage() {
        QVBoxLayout *body = nullptr;
        QWidget *page = makePage("System", "Expert Linux, swap memory (8 GB PCs and games)", body);
        // Hotfix 60: simple mode (the default) has no terminal. Expert Linux
        // turns the terminal and the Linux tools on for this user.
        QVBoxLayout *el = nullptr;
        QFrame *expertCard = makeCard("Expert Linux (terminal)", el);
        mExpertStatus = statusLabel("Checking Expert Linux...");
        el->addWidget(mExpertStatus);
        mExpertCheck = new QCheckBox("Show the terminal and Linux tools (Expert Linux)");
        mExpertCheck->setToolTip("Off (simple mode): no terminal. Terminal programs show a friendly message. "
                                 "On: sabyOS Terminal, Konsole, LXTerminal and the Linux tools are back.");
        el->addWidget(mExpertCheck);
        el->addWidget(hintLabel(
            "sabyOS is simple by default: there is no terminal and no terminal commands. "
            "Turn on Expert Linux if you want the terminal, Konsole, LXTerminal and the other Linux tools."));
        el->addSpacing(4);
        mExpertApply = new QPushButton("Apply");
        mExpertApply->setObjectName("primary");
        mExpertApply->setEnabled(false);
        el->addLayout(applyRow(mExpertApply));
        body->addWidget(expertCard);
        QVBoxLayout *cl = nullptr;
        QFrame *card = makeCard("Swap memory (8 GB PCs and games)", cl);
        mSwapStatus = statusLabel("Current setting: No swap");
        cl->addWidget(mSwapStatus);
        mSwapNone = new QRadioButton("No swap (uses no RAM and no disk)");
        mSwapFile = new QRadioButton("Swap file on disk (4 GB; uses storage only, not RAM)");
        mSwapNone->setToolTip("No zram and no swap file. RAM stays free for Windows apps, games and Firefox.");
        mSwapFile->setToolTip("Creates /swapfile on the installed disk. It uses disk space, not RAM swap.");
        cl->addWidget(mSwapNone);
        cl->addWidget(mSwapFile);
        cl->addWidget(hintLabel(
            "sabyOS does not use zram swap in RAM. Installed PCs with 8 GB RAM or less use a 4 GB disk swap file "
            "by default so games have a safety buffer. It needs free disk space. The live USB runs from RAM, so "
            "disk swap is only available after sabyOS is installed."));
        cl->addSpacing(4);
        mSwapApply = new QPushButton("Apply");
        mSwapApply->setEnabled(false);
        cl->addLayout(applyRow(mSwapApply));
        body->addWidget(card);
        body->addStretch(1);
        connect(mExpertCheck, &QCheckBox::toggled, this, [this](bool) { expertSelectionChanged(); });
        connect(mExpertApply, &QPushButton::clicked, this, [this] { applyExpert(); });
        connect(mSwapNone, &QRadioButton::toggled, this, [this](bool) { swapSelectionChanged(); });
        connect(mSwapFile, &QRadioButton::toggled, this, [this](bool) { swapSelectionChanged(); });
        connect(mSwapApply, &QPushButton::clicked, this, [this] { applySwap(); });
        return page;
    }

    void refreshExpert() {
        bool on = true;
        QString out = runSync({helperPath("sabyos-expert-linux"), "status"}, 8000);
        QStringList lines;
        for (const QString &raw : out.split('\n')) {
            QString line = raw.trimmed();
            if (!line.isEmpty()) lines.append(line);
        }
        if (!lines.isEmpty()) {
            QString last = lines.last().toLower();
            if (last == "on" || last == "off") {
                on = (last == "on");
                mExpertStatus->setText(lines.first());
            }
        }
        mExpertOn = on;
        {
            QSignalBlocker b(mExpertCheck);
            mExpertCheck->setChecked(on);
        }
        mExpertApply->setEnabled(false);
        // Terminal command hints are for Expert Linux only.
        for (QWidget *w : mExpertOnlyHints) {
            if (w) w->setVisible(on);
        }
    }

    void expertSelectionChanged() {
        mExpertApply->setEnabled(mExpertCheck->isChecked() != mExpertOn);
    }

    void applyExpert() {
        const bool want = mExpertCheck->isChecked();
        mExpertApply->setEnabled(false);
        mExpertStatus->setText("Applying...");
        QString helper = helperPath("sabyos-expert-linux");
        QProcess proc;
        proc.start(helper, {"set", want ? "on" : "off"});
        if (!proc.waitForFinished(8000) || proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
            proc.kill();
            refreshExpert();
            mExpertStatus->setText("Could not change the Expert Linux setting.");
            return;
        }
        refreshExpert();
    }

    void refreshSwap() {
        QString mode = "none";
        QString detail = "No swap (no RAM swap, no disk swap)";
        QString out = runSync({helperPath("sabyos-swap"), "status"}, 10000);
        QStringList lines;
        for (const QString &raw : out.split('\n')) {
            QString line = raw.trimmed();
            if (!line.isEmpty()) lines.append(line);
        }
        if (!lines.isEmpty()) {
            QString last = lines.last().toLower();
            if (last == "none" || last == "file") {
                mode = last;
                detail = lines.first();
                if (detail.startsWith("Swap: ")) detail = detail.mid(6);
            }
        }
        mSwapMode = mode;
        {
            QSignalBlocker b1(mSwapNone), b2(mSwapFile);
            if (mode == "file") mSwapFile->setChecked(true);
            else mSwapNone->setChecked(true);
        }
        mSwapStatus->setText("Current setting: " + detail);
        mSwapApply->setEnabled(false);
    }

    QString selectedSwap() { return mSwapFile->isChecked() ? "file" : "none"; }

    void swapSelectionChanged() {
        mSwapApply->setEnabled(!mBusy && selectedSwap() != mSwapMode);
    }

    void applySwap() {
        if (mBusy) return;
        QString want = selectedSwap();
        if (want == mSwapMode) return;
        QString label = want == "file" ? "Swap file on disk (4 GB)" : "No swap";
        if (QMessageBox::question(this, "Change swap setting",
                                  QString("Change the swap setting to \"%1\"?\n\n"
                                          "Disk swap needs free disk space and only works on an installed system. "
                                          "sabyOS does not use zram in RAM.").arg(label),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
            refreshSwap();
            return;
        }
        QString helper = helperPath("sabyos-swap");
        QStringList cmd;
        QByteArray stdinData;
        if (!buildPrivileged({helper, "set", want}, "Administrator password",
                             "Enter the password for %1\nto change the swap setting:", cmd, stdinData)) {
            refreshSwap();
            return;
        }
        mBusy = true;
        mSwapApply->setEnabled(false);
        mSwapStatus->setText("Applying swap setting...");
        appendLog("$ sudo sabyos-swap set " + want);
        startCommand(cmd, stdinData, [this](int code, const QString &out) {
            mBusy = false;
            if (!out.isEmpty()) appendLog(out);
            appendLog(code == 0 ? "Swap setting saved." : "The swap setting was not changed.");
            refreshSwap();
        });
    }

    // ---- Mouse: desktop click mode and touchpad ----
    QWidget *buildMousePage() {
        QVBoxLayout *body = nullptr;
        QWidget *page = makePage("Mouse & Touchpad", "Desktop clicks, touchpad tapping, smooth and reverse scrolling", body);
        QVBoxLayout *cl = nullptr;
        QFrame *card = makeCard("Open apps and icons on the desktop", cl);
        mClickStatus = statusLabel("Current mode: Two clicks to open");
        cl->addWidget(mClickStatus);
        mDoubleRadio = new QRadioButton("Open with two clicks (default)");
        mSingleRadio = new QRadioButton("Open with one click");
        mDoubleRadio->setToolTip("Click once to select. Click again (double-click) to open a desktop icon.");
        mSingleRadio->setToolTip("Click a desktop icon once to open it.");
        cl->addWidget(mDoubleRadio);
        cl->addWidget(mSingleRadio);
        cl->addWidget(hintLabel("Two clicks is the default for desktop icons, files and folders, like Windows. "
                                "The Start menu app launcher always opens apps with one click."));
        cl->addSpacing(4);
        mClickApply = new QPushButton("Apply");
        mClickApply->setEnabled(false);
        cl->addLayout(applyRow(mClickApply));
        body->addWidget(card);

        QVBoxLayout *tl = nullptr;
        QFrame *touchCard = makeCard("Touchpad", tl);
        mTouchStatus = statusLabel("Checking for a touchpad...");
        tl->addWidget(mTouchStatus);
        mTouchTap = new QCheckBox("Tap to click");
        mTouchTap->setToolTip("Tap the touchpad once for a click and two fingers for a right click.");
        mTouchScroll = new QCheckBox("Two-finger scrolling");
        mTouchScroll->setToolTip("Move two fingers on the touchpad to scroll.");
        mTouchNatural = new QCheckBox("Reverse scrolling (natural: move the page with your fingers)");
        mTouchNatural->setToolTip("Swipe down with two fingers to move the page down, like Windows and phones. Clear this box for mouse-wheel direction.");
        mTouchDwt = new QCheckBox("Disable the touchpad while typing");
        mTouchDwt->setToolTip("Stops palm touches from clicking or moving the pointer while you type.");
        tl->addWidget(mTouchTap);
        tl->addWidget(mTouchScroll);
        tl->addWidget(mTouchNatural);
        tl->addWidget(mTouchDwt);
        mTouchHint = hintLabel("Tap to click, smooth two-finger scrolling, reverse scrolling and typing protection are on by default on "
                               "KDE Plasma and LXDE. After a change, log out and sign in again to use it. "
                               "On KDE Plasma, System Settings > Input Devices > Touchpad can also change the touchpad.");
        tl->addWidget(mTouchHint);
        mTouchApply = new QPushButton("Apply touchpad settings");
        mTouchApply->setEnabled(false);
        tl->addLayout(applyRow(mTouchApply));
        body->addWidget(touchCard);
        body->addStretch(1);
        connect(mDoubleRadio, &QRadioButton::toggled, this, [this](bool) { clickSelectionChanged(); });
        connect(mSingleRadio, &QRadioButton::toggled, this, [this](bool) { clickSelectionChanged(); });
        connect(mClickApply, &QPushButton::clicked, this, [this] { applyClickMode(); });
        for (QCheckBox *c : {mTouchTap, mTouchScroll, mTouchNatural, mTouchDwt})
            connect(c, &QCheckBox::toggled, this, [this](bool) { touchSelectionChanged(); });
        connect(mTouchApply, &QPushButton::clicked, this, [this] { applyTouchpad(); });
        return page;
    }

    void refreshClickMode() {
        QString mode = "double";
        QString value = runSync({helperPath("sabyos-click-mode"), "status"}, 4000).trimmed().toLower();
        if (value == "single" || value == "double") mode = value;
        mClickMode = mode;
        {
            QSignalBlocker b1(mDoubleRadio), b2(mSingleRadio);
            if (mode == "single") mSingleRadio->setChecked(true);
            else mDoubleRadio->setChecked(true);
        }
        mClickStatus->setText(mode == "single" ? "Current mode: One click to open"
                                               : "Current mode: Two clicks to open");
        mClickApply->setEnabled(false);
    }

    QString selectedClick() { return mSingleRadio->isChecked() ? "single" : "double"; }

    void clickSelectionChanged() {
        mClickApply->setEnabled(selectedClick() != mClickMode);
    }

    void applyClickMode() {
        QString want = selectedClick();
        QString helper = helperPath("sabyos-click-mode");
        appendLog("$ sabyos-click-mode " + want);
        startCommand({helper, want}, QByteArray(), [this](int code, const QString &out) {
            if (!out.isEmpty()) appendLog(out);
            if (code != 0) {
                QMessageBox::warning(this, "sabyOS Settings",
                                     "Could not change the click mode: " +
                                         (out.isEmpty() ? QString("unknown error") : out));
            }
            refreshClickMode();
        });
    }

    QString selectedTouch() {
        return QString("%1,%2,%3,%4")
            .arg(mTouchTap->isChecked() ? 1 : 0).arg(mTouchScroll->isChecked() ? 1 : 0)
            .arg(mTouchNatural->isChecked() ? 1 : 0).arg(mTouchDwt->isChecked() ? 1 : 0);
    }

    void refreshTouchpad() {
        if (!mTouchTap) return;
        QString out = runSync({helperPath("sabyos-touchpad"), "status"}, 5000);
        QJsonObject o = lastJson(out);
        QStringList pads;
        for (const QJsonValue &v : o.value("touchpads").toArray()) pads.append(v.toString());
        QJsonObject s = o.value("settings").toObject();
        bool tap = s.value("tap").toBool(true);
        bool scroll = s.value("scroll").toBool(true);
        bool natural = s.value("natural").toBool(false);
        bool dwt = s.value("dwt").toBool(true);
        mTouchCur = QString("%1,%2,%3,%4").arg(tap ? 1 : 0).arg(scroll ? 1 : 0)
                        .arg(natural ? 1 : 0).arg(dwt ? 1 : 0);
        {
            QSignalBlocker b1(mTouchTap), b2(mTouchScroll), b3(mTouchNatural), b4(mTouchDwt);
            mTouchTap->setChecked(tap);
            mTouchScroll->setChecked(scroll);
            mTouchNatural->setChecked(natural);
            mTouchDwt->setChecked(dwt);
        }
        QStringList mods;
        for (const QJsonValue &v : o.value("modules").toArray()) mods.append(v.toString());
        if (!pads.isEmpty())
            mTouchStatus->setText("Touchpad detected: " + pads.join(", "));
        else
            mTouchStatus->setText("No touchpad was detected. If this laptop has a touchpad, restart the computer "
                                  "after the update and check again.");
        mTouchHint->setText((mods.isEmpty() ? QString() : "Loaded touchpad modules: " + mods.join(", ") + ". ") +
                            "Tap to click, smooth two-finger scrolling, reverse scrolling and typing protection are on by default. "
                            "Log out and sign in again after a change. On KDE Plasma, System Settings > "
                            "Input Devices > Touchpad can also change these options.");
        mTouchApply->setEnabled(false);
    }

    void touchSelectionChanged() {
        if (mTouchApply) mTouchApply->setEnabled(!mBusy && selectedTouch() != mTouchCur);
    }

    void applyTouchpad() {
        if (mBusy || !mTouchTap) return;
        if (selectedTouch() == mTouchCur) return;
        QStringList args = {helperPath("sabyos-touchpad"), "set",
                            QString("tap=") + (mTouchTap->isChecked() ? "on" : "off"),
                            QString("scroll=") + (mTouchScroll->isChecked() ? "on" : "off"),
                            QString("natural=") + (mTouchNatural->isChecked() ? "on" : "off"),
                            QString("dwt=") + (mTouchDwt->isChecked() ? "on" : "off")};
        QStringList cmd;
        QByteArray stdinData;
        if (!buildPrivileged(args, "Administrator password",
                             "Enter the password for %1\nto change touchpad settings:", cmd, stdinData)) {
            refreshTouchpad();
            return;
        }
        mBusy = true;
        mTouchApply->setEnabled(false);
        mTouchStatus->setText("Saving touchpad settings...");
        appendLog("$ sudo sabyos-touchpad set " + args.mid(2).join(" "));
        startCommand(cmd, stdinData, [this](int code, const QString &out) {
            mBusy = false;
            QJsonObject o = lastJson(out);
            bool ok = code == 0 && o.value("ok").toBool(false);
            if (ok) {
                appendLog(o.value("note").toString("Touchpad settings saved."));
            } else {
                QString err = o.value("error").toString();
                if (err.isEmpty()) err = cleanSudoOutput(out);
                if (err.isEmpty()) err = "Unknown error.";
                appendLog("Could not save the touchpad settings: " + err);
                QMessageBox::warning(this, "Touchpad", "Could not save the touchpad settings.\n\n" + err);
            }
            refreshTouchpad();
        });
    }

    // ---- Network & Wi-Fi ----
    QWidget *buildNetworkPage() {
        QVBoxLayout *body = nullptr;
        QWidget *page = makePage("Network & Wi-Fi", "Wi-Fi and Ethernet connections", body);

        QVBoxLayout *cl = nullptr;
        QFrame *wifiCard = makeCard("Wi-Fi", cl);
        mWifiStatus = statusLabel("Checking Wi-Fi...");
        cl->addWidget(mWifiStatus);
        mWifiEnable = new QCheckBox("Use Wi-Fi");
        mWifiEnable->setToolTip("Turn the Wi-Fi radio on or off.");
        cl->addWidget(mWifiEnable);
        cl->addWidget(hintLabel("Turn Wi-Fi on, pick a network from the list, type its password, and click Connect. "
                                "sabyOS saves the password, so the next time you only click Connect. "
                                "Open networks do not need a password."));
        auto *refreshRow = new QHBoxLayout();
        mWifiRefresh = new QPushButton("Refresh networks");
        mWifiQr = new QPushButton("Scan Wi-Fi QR code");
        mWifiQr->setObjectName("primary");
        mWifiQr->setToolTip("Open the Wi-Fi QR code scanner. Point the camera at a Wi-Fi QR code "
                            "or choose a picture of the QR code, then connect.");
        refreshRow->addWidget(mWifiRefresh);
        refreshRow->addWidget(mWifiQr);
        refreshRow->addStretch(1);
        cl->addLayout(refreshRow);
        mWifiList = new QListWidget();
        mWifiList->setObjectName("netList");
        mWifiList->setMinimumHeight(150);
        mWifiList->setMaximumHeight(220);
        mWifiList->setSelectionMode(QAbstractItemView::SingleSelection);
        cl->addWidget(mWifiList);
        mWifiHint = hintLabel("Select a network to connect.");
        cl->addWidget(mWifiHint);
        auto *pwRow = new QHBoxLayout();
        mWifiPassword = new QLineEdit();
        mWifiPassword->setObjectName("netInput");
        mWifiPassword->setEchoMode(QLineEdit::Password);
        mWifiPassword->setPlaceholderText("Wi-Fi password");
        mWifiShow = new QCheckBox("Show");
        mWifiShow->setToolTip("Show the Wi-Fi password while you type it.");
        mWifiConnect = new QPushButton("Connect");
        mWifiConnect->setObjectName("primary");
        mWifiConnect->setEnabled(false);
        pwRow->addWidget(mWifiPassword, 1);
        pwRow->addWidget(mWifiShow);
        pwRow->addWidget(mWifiConnect);
        cl->addLayout(pwRow);
        body->addWidget(wifiCard);

        QVBoxLayout *ml = nullptr;
        QFrame *macCard = makeCard("Private MAC address", ml);
        mMacRandom = new QCheckBox("Use a private MAC address for Wi-Fi");
        mMacRandom->setToolTip("Wi-Fi connections use a private hardware (MAC) address for each Wi-Fi "
                               "network instead of the real address of this computer. The same "
                               "network always gets the same private address, so your router does "
                               "not see the computer as a new device. This makes it harder to "
                               "track the computer in public Wi-Fi networks.");
        ml->addWidget(mMacRandom);
        ml->addWidget(hintLabel(
            "When this is on, Wi-Fi uses one private MAC address that stays the same each time "
            "the computer joins the same Wi-Fi network. Routers such as the Xfinity gateway then "
            "show this computer as one device, not as a new device after every connection. Some "
            "Wi-Fi networks with access rules (for example hotel or office networks) may not let "
            "the computer join with a private address. Turn it off to use the real MAC address. "
            "Disconnect and reconnect Wi-Fi after a change."));
        mMacStatus = hintLabel("Checking the MAC address setting...");
        ml->addWidget(mMacStatus);
        mMacApply = new QPushButton("Apply");
        mMacApply->setEnabled(false);
        ml->addLayout(applyRow(mMacApply));
        body->addWidget(macCard);

        QVBoxLayout *nl = nullptr;
        QFrame *netCard = makeCard("Network status", nl);
        mNetSummary = new QLabel("Checking network status...");
        mNetSummary->setObjectName("fieldValue");
        mNetSummary->setWordWrap(true);
        mNetSummary->setTextInteractionFlags(Qt::TextSelectableByMouse);
        nl->addWidget(mNetSummary);
        body->addWidget(netCard);

        QVBoxLayout *sl = nullptr;
        QFrame *supportCard = makeCard("Wi-Fi support", sl);
        mNetSupportStatus = hintLabel("Checking Wi-Fi support...");
        sl->addWidget(mNetSupportStatus);
        auto *supportRow = new QHBoxLayout();
        supportRow->addStretch(1);
        mNetSupportBtn = new QPushButton("Install Wi-Fi support");
        mNetSupportBtn->setObjectName("primary");
        mNetSupportBtn->setEnabled(false);
        supportRow->addWidget(mNetSupportBtn);
        sl->addLayout(supportRow);
        body->addWidget(supportCard);
        mExpertOnlyHints.append(hintLabel("Terminal commands: sabyos-network-setup status, nmcli device wifi list, "
                                          "sudo sabyos-network-setup install-support, sabyos-wifi-qr, "
                                          "sabyos-network-setup random-mac status."));
        body->addWidget(mExpertOnlyHints.last());
        body->addStretch(1);

        connect(mWifiEnable, &QCheckBox::toggled, this, [this](bool on) {
            if (mNetBusy || mNetScanning || on == mNetWifiEnabled) return;
            setWifiRadio(on);
        });
        connect(mWifiRefresh, &QPushButton::clicked, this, [this] { refreshNetwork(); });
        connect(mWifiQr, &QPushButton::clicked, this, [this] { openQrScanner(); });
        connect(mMacRandom, &QCheckBox::toggled, this, [this](bool) { updateMacApply(); });
        connect(mMacApply, &QPushButton::clicked, this, [this] { applyRandomMac(); });
        connect(mWifiList, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *, QListWidgetItem *) {
            updateWifiSelection();
        });
        connect(mWifiShow, &QCheckBox::toggled, this, [this](bool on) {
            mWifiPassword->setEchoMode(on ? QLineEdit::Normal : QLineEdit::Password);
        });
        connect(mWifiPassword, &QLineEdit::returnPressed, this, [this] { connectWifi(); });
        connect(mWifiConnect, &QPushButton::clicked, this, [this] { connectWifi(); });
        connect(mNetSupportBtn, &QPushButton::clicked, this, [this] { installNetworkSupport(); });
        return page;
    }

    // ---- Bluetooth (Hotfix 61, 63: own tab with scan and pair) ----
    QWidget *buildBluetoothPage() {
        QVBoxLayout *body = nullptr;
        QWidget *page = makePage("Bluetooth", "Add and scan Bluetooth devices", body);

        QVBoxLayout *st = nullptr;
        QFrame *statusCard = makeCard("Bluetooth", st);
        mBluetoothStatus = statusLabel("Checking Bluetooth...");
        st->addWidget(mBluetoothStatus);
        mBluetoothHint = hintLabel("Paired devices: none");
        st->addWidget(mBluetoothHint);
        auto *btnRow = new QHBoxLayout();
        mBluetoothOn = new QPushButton("Turn Bluetooth on");
        mBluetoothOn->setObjectName("primary");
        mBluetoothOn->setToolTip("Turn Bluetooth on or off. Needs administrator rights.");
        mBluetoothOn->setEnabled(false);
        mBluetoothOpen = new QPushButton("Open Bluetooth devices");
        mBluetoothOpen->setToolTip("Open the Bluetooth pairing window (for PIN and passkey devices).");
        mBluetoothOpen->setEnabled(false);
        mBluetoothInstall = new QPushButton("Install Bluetooth support");
        mBluetoothInstall->setToolTip("Install BlueZ and the KDE Bluetooth pairing window (needs Internet).");
        mBluetoothInstall->setEnabled(false);
        btnRow->addWidget(mBluetoothOn);
        btnRow->addWidget(mBluetoothOpen);
        btnRow->addWidget(mBluetoothInstall);
        btnRow->addStretch(1);
        st->addLayout(btnRow);
        body->addWidget(statusCard);

        QVBoxLayout *dl = nullptr;
        QFrame *devCard = makeCard("Devices", dl);
        dl->addWidget(hintLabel("Put the device in pairing mode, click Scan for devices, select it in the list "
                                "and click Pair. For a device that needs a PIN or passkey, click Open Bluetooth devices."));
        auto *scanRow = new QHBoxLayout();
        mBluetoothScan = new QPushButton("Scan for devices");
        mBluetoothScan->setObjectName("primary");
        mBluetoothScan->setToolTip("Search for nearby Bluetooth devices (about 10 seconds).");
        mBluetoothScan->setEnabled(false);
        scanRow->addWidget(mBluetoothScan);
        scanRow->addStretch(1);
        dl->addLayout(scanRow);
        mBluetoothList = new QListWidget();
        mBluetoothList->setObjectName("list");
        mBluetoothList->setMinimumHeight(220);
        dl->addWidget(mBluetoothList);
        auto *actRow = new QHBoxLayout();
        mBluetoothPair = new QPushButton("Pair");
        mBluetoothPair->setToolTip("Pair the selected device.");
        mBluetoothConnect = new QPushButton("Connect");
        mBluetoothConnect->setToolTip("Connect the selected paired device.");
        mBluetoothDisconnect = new QPushButton("Disconnect");
        mBluetoothDisconnect->setToolTip("Disconnect the selected device.");
        mBluetoothForget = new QPushButton("Forget");
        mBluetoothForget->setToolTip("Remove the selected paired device.");
        for (QPushButton *b : {mBluetoothPair, mBluetoothConnect, mBluetoothDisconnect, mBluetoothForget})
            b->setEnabled(false);
        actRow->addWidget(mBluetoothPair);
        actRow->addWidget(mBluetoothConnect);
        actRow->addWidget(mBluetoothDisconnect);
        actRow->addWidget(mBluetoothForget);
        actRow->addStretch(1);
        dl->addLayout(actRow);
        mBluetoothScanHint = hintLabel("Click Scan for devices to find nearby Bluetooth devices.");
        dl->addWidget(mBluetoothScanHint);
        body->addWidget(devCard);
        body->addStretch(1);

        connect(mBluetoothScan, &QPushButton::clicked, this, [this] { scanBluetooth(); });
        connect(mBluetoothPair, &QPushButton::clicked, this, [this] { pairBluetooth(); });
        connect(mBluetoothConnect, &QPushButton::clicked, this, [this] { bluetoothAction("connect", "Connecting..."); });
        connect(mBluetoothDisconnect, &QPushButton::clicked, this, [this] { bluetoothAction("disconnect", "Disconnecting..."); });
        connect(mBluetoothForget, &QPushButton::clicked, this, [this] { bluetoothAction("forget", "Removing the device..."); });
        connect(mBluetoothList, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *, QListWidgetItem *) {
            updateBluetoothButtons();
        });
        connect(mBluetoothOpen, &QPushButton::clicked, this, [this] { openBluetooth(); });
        connect(mBluetoothInstall, &QPushButton::clicked, this, [this] { installBluetoothSupport(); });
        connect(mBluetoothOn, &QPushButton::clicked, this, [this] { toggleBluetooth(); });
        return page;
    }

    void fillBluetoothList(const QJsonArray &devices) {
        mBluetoothList->blockSignals(true);
        QString keep;
        if (mBluetoothList->currentItem())
            keep = mBluetoothList->currentItem()->data(Qt::UserRole).toString();
        mBluetoothList->clear();
        int selectRow = -1;
        for (const QJsonValue &v : devices) {
            QJsonObject d = v.toObject();
            QString mac = d.value("mac").toString();
            QString name = d.value("name").toString();
            if (name.isEmpty()) name = mac;
            bool paired = d.value("paired").toBool(false);
            bool connected = d.value("connected").toBool(false);
            bool trusted = d.value("trusted").toBool(false);
            QString text = name + " (" + mac + ")";
            QStringList tags;
            if (connected) tags.append("connected");
            if (paired) tags.append("paired");
            if (trusted) tags.append("trusted");
            if (!tags.isEmpty()) text += "  [" + tags.join(", ") + "]";
            auto *item = new QListWidgetItem(text);
            item->setData(Qt::UserRole, mac);
            item->setData(Qt::UserRole + 1, paired);
            item->setData(Qt::UserRole + 2, connected);
            item->setData(Qt::UserRole + 3, trusted);
            mBluetoothList->addItem(item);
            if (!keep.isEmpty() && mac == keep) selectRow = mBluetoothList->count() - 1;
        }
        if (selectRow < 0 && mBluetoothList->count() > 0) selectRow = 0;
        if (selectRow >= 0) mBluetoothList->setCurrentRow(selectRow);
        mBluetoothList->blockSignals(false);
        updateBluetoothButtons();
    }

    void updateBluetoothButtons() {
        if (!mBluetoothList) return;
        QListWidgetItem *it = mBluetoothList->currentItem();
        bool has = it != nullptr;
        bool paired = has && it->data(Qt::UserRole + 1).toBool();
        bool connected = has && it->data(Qt::UserRole + 2).toBool();
        bool ready = mBluetoothOk && mBluetoothAdapter && !mBluetoothBusy && !mBluetoothScanning;
        if (mBluetoothOpen)
            mBluetoothOpen->setEnabled(mBluetoothOk && mBluetoothAdapter && mBluetoothDialog && !mBluetoothBusy);
        if (mBluetoothInstall) {
            const bool showInstall = !mBluetoothOk || mBluetoothDialogMissing;
            mBluetoothInstall->setVisible(showInstall);
            mBluetoothInstall->setEnabled(showInstall && !mBluetoothBusy);
            mBluetoothInstall->setText(mBluetoothOk ? "Install pairing window" : "Install Bluetooth support");
        }
        if (mBluetoothOn) {
            mBluetoothOn->setVisible(mBluetoothOk && mBluetoothAdapter);
            mBluetoothOn->setEnabled(mBluetoothOk && mBluetoothAdapter && !mBluetoothBusy && !mBluetoothScanning);
            mBluetoothOn->setText(mBluetoothPowered == "on" ? "Turn Bluetooth off" : "Turn Bluetooth on");
        }
        if (mBluetoothScan) mBluetoothScan->setEnabled(ready);
        if (mBluetoothPair) mBluetoothPair->setEnabled(ready && has && !paired);
        if (mBluetoothConnect) mBluetoothConnect->setEnabled(ready && has && paired && !connected);
        if (mBluetoothDisconnect) mBluetoothDisconnect->setEnabled(ready && has && connected);
        if (mBluetoothForget) mBluetoothForget->setEnabled(ready && has && paired);
    }

    void refreshBluetooth() {
        if (!mBluetoothStatus || mBluetoothBusy || mBluetoothScanning) return;
        // Hotfix 69: bluetoothctl can wait for D-Bus when the service is down.
        // 7 seconds was too short and looked like a missing helper. The helper
        // now skips bluetoothctl when the service is stopped, and this timeout
        // gives slow firmware and USB adapters enough time.
        const bool helperExists = QFile::exists(helperPath("sabyos-bluetooth"));
        QString out = runSync({helperPath("sabyos-bluetooth"), "status", "--json"}, 30000);
        QJsonObject o = lastJson(out);
        if (out.isEmpty() || o.isEmpty()) {
            mBluetoothOk = false;
            mBluetoothAdapter = false;
            mBluetoothDialog = false;
            mBluetoothDialogMissing = false;
            if (!helperExists)
                mBluetoothStatus->setText("Bluetooth helper is missing. Install the latest sabyOS update.");
            else if (!out.trimmed().isEmpty())
                mBluetoothStatus->setText("Bluetooth status failed. Select Bluetooth again to retry.");
            else
                mBluetoothStatus->setText("Bluetooth did not answer in time. Select Bluetooth again to retry.");
            mBluetoothHint->setText("Paired devices: none");
            fillBluetoothList(QJsonArray());
            updateBluetoothButtons();
            return;
        }
        // BlueZ is the Bluetooth service. The KDE pairing window is optional:
        // scan and Pair work in Settings with BlueZ alone.
        mBluetoothOk = o.contains("bluez") ? o.value("bluez").toBool(false)
                                           : o.value("ok").toBool(false);
        mBluetoothAdapter = o.value("adapter").toBool(false);
        mBluetoothDialog = o.value("dialog").toBool(false);
        mBluetoothDialogMissing = o.value("dialog_missing").toBool(false);
        if (mBluetoothOk && !mBluetoothDialog && o.value("gui").toString() == "none")
            mBluetoothDialogMissing = true;
        mBluetoothPowered = o.value("powered").toString("unknown");
        QString service = o.value("service").toString("unknown");
        if (!mBluetoothOk) {
            mBluetoothStatus->setText("Bluetooth support is not installed (BlueZ is missing).");
            mBluetoothHint->setText("Click Install Bluetooth support to add BlueZ, the Linux Bluetooth service. "
                                    "This needs Internet (Wi-Fi or Ethernet).");
            fillBluetoothList(QJsonArray());
            updateBluetoothButtons();
            return;
        }
        if (!mBluetoothAdapter) {
            mBluetoothStatus->setText("No Bluetooth adapter was found.");
            mBluetoothHint->setText("Check that Bluetooth is on in the BIOS, or plug in a USB Bluetooth adapter. "
                                    "Paired devices: none");
            fillBluetoothList(QJsonArray());
            updateBluetoothButtons();
            return;
        }
        if (mBluetoothPowered == "off" || service != "active")
            mBluetoothStatus->setText("Bluetooth is off. Click Turn Bluetooth on to use it.");
        else if (mBluetoothPowered == "unknown")
            mBluetoothStatus->setText("Bluetooth adapter found.");
        else
            mBluetoothStatus->setText("Bluetooth is on.");
        QStringList paired;
        for (const QJsonValue &v : o.value("paired").toArray()) {
            QJsonObject d = v.toObject();
            QString name = d.value("name").toString();
            QString mac = d.value("mac").toString();
            if (name.isEmpty()) name = mac;
            paired.append(name + (mac.isEmpty() ? QString() : " (" + mac + ")"));
        }
        QStringList connected;
        for (const QJsonValue &v : o.value("connected").toArray()) {
            QJsonObject d = v.toObject();
            QString name = d.value("name").toString();
            if (name.isEmpty()) name = d.value("mac").toString();
            connected.append(name);
        }
        QString hint = paired.isEmpty() ? "Paired devices: none" : "Paired devices: " + paired.join(", ");
        if (!connected.isEmpty()) hint += ". Connected: " + connected.join(", ");
        if (mBluetoothDialogMissing)
            hint += ". Built-in pairing works; click Install pairing window for PIN or passkey devices.";
        mBluetoothHint->setText(hint);
        fillBluetoothList(o.value("devices").toArray());
        if (mBluetoothList->count() == 0)
            mBluetoothScanHint->setText("Click Scan for devices to find nearby Bluetooth devices.");
        appendLog("Bluetooth: adapter found, service " + (service.isEmpty() ? QString("unknown") : service) +
                  ", power " + mBluetoothPowered + ".");
    }

    void scanBluetooth() {
        if (mBluetoothBusy || mBluetoothScanning || !mBluetoothOk || !mBluetoothAdapter) return;
        mBluetoothScanning = true;
        mBluetoothScanHint->setText("Scanning for nearby Bluetooth devices... (about 10 seconds). "
                                    "Put your device in pairing mode.");
        updateBluetoothButtons();
        appendLog("$ sabyos-bluetooth scan --json 8");
        startCommand({helperPath("sabyos-bluetooth"), "scan", "--json", "8"}, QByteArray(),
                     [this](int code, const QString &out) {
            Q_UNUSED(code);
            mBluetoothScanning = false;
            QJsonObject o = lastJson(out);
            if (o.isEmpty()) {
                const QString cleaned = cleanSudoOutput(out);
                mBluetoothScanHint->setText("The Bluetooth scan failed. " + cleaned);
                appendLog(cleaned);
                updateBluetoothButtons();
                return;
            }
            if (!o.value("ok").toBool(false)) {
                QString err = o.value("error").toString();
                if (err.isEmpty()) err = "Could not scan for Bluetooth devices.";
                mBluetoothScanHint->setText(err);
                appendLog(err);
                updateBluetoothButtons();
                return;
            }
            const QJsonArray devices = o.value("devices").toArray();
            fillBluetoothList(devices);
            if (devices.isEmpty()) {
                mBluetoothScanHint->setText("No Bluetooth devices were found. Put your device in pairing mode "
                                            "and click Scan for devices again.");
                appendLog("Bluetooth scan: no devices found.");
            } else {
                mBluetoothScanHint->setText(QString("%1 Bluetooth device(s) found. Select a device and click Pair, "
                                                    "or click Open Bluetooth devices for a PIN or passkey.")
                                                .arg(devices.size()));
                appendLog(QString("Bluetooth scan: %1 device(s) found.").arg(devices.size()));
            }
            updateBluetoothButtons();
        });
    }

    void bluetoothAction(const QString &verb, const QString &what) {
        if (mBluetoothBusy || mBluetoothScanning) return;
        QListWidgetItem *it = mBluetoothList->currentItem();
        if (!it) return;
        const QString mac = it->data(Qt::UserRole).toString();
        const QString name = it->text();
        if (mac.isEmpty()) return;
        QStringList cmd;
        QByteArray stdinData;
        if (verb == "forget" || verb == "trust") {
            if (!buildPrivileged({helperPath("sabyos-bluetooth"), verb, mac}, "Administrator password",
                                 "Enter the password for %1\nto change this Bluetooth device:", cmd, stdinData))
                return;
        } else {
            cmd = QStringList{helperPath("sabyos-bluetooth"), verb, mac};
        }
        mBluetoothBusy = true;
        mBluetoothStatus->setText(what);
        updateBluetoothButtons();
        appendLog("$ sabyos-bluetooth " + verb + " " + mac);
        startCommand(cmd, stdinData, [this, verb, name](int code, const QString &out) {
            mBluetoothBusy = false;
            const QString cleaned = cleanSudoOutput(out);
            if (!cleaned.isEmpty()) appendLog(cleaned);
            if (code == 0) {
                appendLog("Bluetooth " + verb + " done.");
                mBluetoothScanHint->setText(verb == "connect" ? "Connected: " + name
                                             : verb == "disconnect" ? "Disconnected: " + name
                                             : verb == "forget" ? "Removed: " + name
                                             : "Bluetooth device updated.");
            } else {
                appendLog("Bluetooth " + verb + " failed.");
                mBluetoothScanHint->setText("Could not " + verb + " the device. " +
                                            (cleaned.isEmpty() ? QString("Try Open Bluetooth devices.") : cleaned));
            }
            refreshBluetooth();
        });
    }

    void pairBluetooth() {
        if (mBluetoothBusy || mBluetoothScanning) return;
        QListWidgetItem *it = mBluetoothList->currentItem();
        if (!it) return;
        const QString mac = it->data(Qt::UserRole).toString();
        const QString name = it->text();
        if (mac.isEmpty()) return;
        mBluetoothBusy = true;
        mBluetoothStatus->setText("Pairing with " + name + "...");
        updateBluetoothButtons();
        appendLog("$ sabyos-bluetooth pair " + mac);
        startCommand({helperPath("sabyos-bluetooth"), "pair", mac}, QByteArray(),
                     [this, name](int code, const QString &out) {
            mBluetoothBusy = false;
            const QString cleaned = cleanSudoOutput(out);
            if (!cleaned.isEmpty()) appendLog(cleaned);
            if (code == 0) {
                mBluetoothScanHint->setText("Paired: " + name + ". Click Connect to use it.");
                appendLog("Bluetooth pair done.");
            } else {
                mBluetoothScanHint->setText("Pairing did not finish. Devices that need a PIN or passkey: "
                                            "click Open Bluetooth devices. " + cleaned);
                appendLog("Bluetooth pair failed.");
            }
            refreshBluetooth();
        });
    }

    void toggleBluetooth() {
        if (mBluetoothBusy || mBluetoothScanning || !mBluetoothOk || !mBluetoothAdapter) return;
        const QString want = mBluetoothPowered == "on" ? "off" : "on";
        QStringList cmd;
        QByteArray stdinData;
        if (!buildPrivileged({helperPath("sabyos-bluetooth"), want}, "Administrator password",
                             "Enter the password for %1\nto turn Bluetooth " + want + ":", cmd, stdinData))
            return;
        mBluetoothBusy = true;
        mBluetoothStatus->setText(want == "on" ? "Turning Bluetooth on..." : "Turning Bluetooth off...");
        updateBluetoothButtons();
        appendLog("$ sudo sabyos-bluetooth " + want);
        startCommand(cmd, stdinData, [this](int code, const QString &out) {
            mBluetoothBusy = false;
            const QString cleaned = cleanSudoOutput(out);
            if (!cleaned.isEmpty()) appendLog(cleaned);
            if (code != 0) {
                appendLog("Bluetooth power change failed.");
                QMessageBox::warning(this, "Bluetooth",
                                     "Bluetooth did not change.\n\n" +
                                         (cleaned.isEmpty() ? QString("Try again.") : cleaned));
            }
            refreshBluetooth();
        });
    }

    void openBluetooth() {
        appendLog("Opening Bluetooth devices...");
        if (!QProcess::startDetached(helperPath("sabyos-bluetooth"), {"gui"})) {
            QMessageBox::warning(this, "Bluetooth",
                                 "Could not open the Bluetooth window. Install the latest sabyOS update and try again.");
            return;
        }
        QTimer::singleShot(3000, this, [this] { refreshBluetooth(); });
    }

    void installBluetoothSupport() {
        if (mBluetoothBusy) return;
        const QString question = (mBluetoothOk && mBluetoothDialogMissing)
            ? QStringLiteral("Install the Bluetooth pairing window?\n\n"
                             "This adds the KDE Bluetooth pairing window for devices that need a PIN or passkey. "
                             "Scan and Pair in Settings already work with BlueZ alone.\n\n"
                             "This needs Internet (Wi-Fi or Ethernet).")
            : QStringLiteral("Install Bluetooth support?\n\n"
                             "BlueZ is the Linux Bluetooth service. The KDE Bluetooth pairing window helps with "
                             "PIN and passkey devices; scan and Pair here work with BlueZ alone.\n\n"
                             "This needs Internet (Wi-Fi or Ethernet).");
        if (QMessageBox::question(this, "Install Bluetooth support", question,
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes) != QMessageBox::Yes)
            return;
        QStringList cmd;
        QByteArray stdinData;
        if (!buildPrivileged({helperPath("sabyos-bluetooth"), "install-support"},
                             "Administrator password",
                             "Enter the password for %1\nto install Bluetooth support:", cmd, stdinData)) {
            return;
        }
        mBluetoothBusy = true;
        mBluetoothStatus->setText("Installing Bluetooth support... This can take a few minutes.");
        mBluetoothOpen->setEnabled(false);
        mBluetoothInstall->setEnabled(false);
        appendLog("$ sudo sabyos-bluetooth install-support");
        startCommand(cmd, stdinData, [this](int code, const QString &out) {
            mBluetoothBusy = false;
            QString cleaned = cleanSudoOutput(out);
            if (!cleaned.isEmpty()) appendLog(cleaned);
            if (code == 0) {
                appendLog("Bluetooth support installed.");
            } else {
                appendLog("Bluetooth support was not installed.");
                QMessageBox::warning(this, "Bluetooth support",
                                     "Bluetooth support was not installed.\n\n" +
                                         (cleaned.isEmpty() ? "Check the Internet connection and try again." : cleaned));
            }
            refreshBluetooth();
        });
    }

    void updateNetworkButtons() {
        if (!mWifiConnect) return;
        QListWidgetItem *it = mWifiList->currentItem();
        bool has = it && !mNetBusy && !mNetScanning && mNetWifiHw && mNetWifiEnabled;
        bool open = false;
        if (it) {
            QString sec = it->data(Qt::UserRole + 1).toString().trimmed();
            open = sec.isEmpty() || sec == "--";
        }
        mWifiEnable->setEnabled(!mNetBusy && !mNetScanning && mNetWifiHw);
        mWifiRefresh->setEnabled(!mNetBusy && !mNetScanning && mNetWifiHw && mNetWifiEnabled);
        mWifiList->setEnabled(!mNetBusy && !mNetScanning);
        mWifiPassword->setEnabled(has && !open);
        mWifiShow->setEnabled(has && !open);
        mWifiConnect->setEnabled(has);
        mNetSupportBtn->setEnabled(!mNetBusy && !mNetScanning && !mNetSupportOk);
    }

    void updateWifiSelection() {
        if (!mWifiConnect) return;
        QListWidgetItem *it = mWifiList->currentItem();
        if (!it) {
            if (!mNetScanning && !mNetBusy)
                mWifiHint->setText(mNetWifiHw && mNetWifiEnabled
                                      ? "No network selected. Select a network from the list."
                                      : (mNetWifiHw ? "Turn on Wi-Fi to see networks."
                                                    : "No Wi-Fi adapter was detected."));
            updateNetworkButtons();
            return;
        }
        QString sec = it->data(Qt::UserRole + 1).toString().trimmed();
        bool open = sec.isEmpty() || sec == "--";
        bool saved = it->data(Qt::UserRole + 2).toBool();
        mWifiPassword->clear();
        if (open) {
            mWifiPassword->setPlaceholderText("Open network - no password needed");
            if (mWifiShow->isChecked()) mWifiShow->setChecked(false);
            mWifiPassword->setEchoMode(QLineEdit::Password);
            mWifiHint->setText("This network is open. Click Connect to join.");
        } else if (saved) {
            mWifiPassword->setPlaceholderText("Saved password - leave empty to connect");
            mWifiHint->setText("The password for this network is saved. Click Connect. "
                              "Type a new password only if the password changed.");
        } else {
            mWifiPassword->setPlaceholderText("Wi-Fi password");
            mWifiHint->setText("Type the Wi-Fi password, then click Connect. sabyOS saves it for next time.");
        }
        updateNetworkButtons();
    }

    void openQrScanner() {
        QString scanner = helperPath("sabyos-wifi-qr");
        appendLog("Opening the Wi-Fi QR code scanner...");
        if (!QFile::exists(scanner) || !QProcess::startDetached(scanner, QStringList())) {
            QMessageBox::warning(this, "Wi-Fi QR code",
                                 "Could not start the Wi-Fi QR code scanner.\n\n"
                                 "Use the terminal command: sabyos-wifi-qr");
        }
    }

    void refreshRandomMac() {
        if (!mMacRandom) return;
        QString out = runSync({helperPath("sabyos-network-setup"), "random-mac", "status"}, 5000);
        QJsonObject o = QJsonDocument::fromJson(out.toUtf8()).object();
        bool on = o.value("enabled").toBool(false);
        mMacRandomCur = on;
        {
            QSignalBlocker b(mMacRandom);
            mMacRandom->setChecked(on);
        }
        mMacStatus->setText(on ? "Current setting: Wi-Fi uses a private MAC address (stable for each network)"
                               : "Current setting: Wi-Fi uses the real MAC address of this computer");
        mMacApply->setEnabled(false);
    }

    void updateMacApply() {
        if (!mMacApply) return;
        mMacApply->setEnabled(!mMacBusy && mMacRandom->isChecked() != mMacRandomCur);
    }

    void applyRandomMac() {
        if (mMacBusy) return;
        bool want = mMacRandom->isChecked();
        if (want == mMacRandomCur) return;
        QStringList cmd;
        QByteArray stdinData;
        if (!buildPrivileged({helperPath("sabyos-network-setup"), "random-mac", want ? "on" : "off"},
                             "Administrator password",
                             "Enter the password for %1\nto change the Wi-Fi MAC address setting:",
                             cmd, stdinData)) {
            refreshRandomMac();
            return;
        }
        mMacBusy = true;
        mMacApply->setEnabled(false);
        mMacStatus->setText("Applying...");
        appendLog(QString("$ sudo sabyos-network-setup random-mac ") + (want ? "on" : "off"));
        startCommand(cmd, stdinData, [this](int code, const QString &out) {
            mMacBusy = false;
            QJsonObject o = QJsonDocument::fromJson(out.toUtf8()).object();
            bool ok = o.value("ok").toBool(false) || code == 0;
            if (ok) {
                QString note = o.value("note").toString();
                appendLog(note.isEmpty() ? "MAC address setting saved." : note);
            } else {
                QString err = o.value("error").toString();
                if (err.isEmpty()) err = cleanSudoOutput(out);
                if (err.isEmpty()) err = "Unknown error.";
                appendLog("Could not change the MAC address setting: " + err);
                QMessageBox::warning(this, "Private MAC address",
                                     "Could not change the MAC address setting.\n\n" + err);
            }
            refreshRandomMac();
        });
    }

    void refreshNetwork() {
        if (!mWifiStatus || mNetBusy) return;
        refreshRandomMac();
        refreshBluetooth();
        mWifiRefresh->setEnabled(false);
        mWifiRefresh->setText("Checking...");
        QString out = runSync({helperPath("sabyos-network-setup"), "status"}, 9000);
        QJsonObject o = QJsonDocument::fromJson(out.toUtf8()).object();
        bool nmOk = o.value("nm").toBool(false);
        bool wifiHw = o.value("wifi_hw").toBool(false);
        bool wifiEnabled = o.value("wifi_enabled").toBool(false);
        QString wifiState = o.value("wifi_state").toString();
        QString ssid = o.value("wifi_ssid").toString();
        mNetWifiHw = wifiHw;
        mNetWifiEnabled = wifiEnabled;
        {
            QSignalBlocker b(mWifiEnable);
            mWifiEnable->setChecked(wifiEnabled);
        }
        if (!nmOk) {
            mWifiStatus->setText("NetworkManager is not running.");
        } else if (!wifiHw) {
            mWifiStatus->setText("No Wi-Fi adapter was detected.");
        } else if (!wifiEnabled) {
            mWifiStatus->setText("Wi-Fi is off. Turn on Use Wi-Fi to see networks.");
        } else if (wifiState == "connected") {
            mWifiStatus->setText("Connected to " + (ssid.isEmpty() ? QString("Wi-Fi network") : ssid));
        } else {
            mWifiStatus->setText("Wi-Fi is on. Select a network to connect.");
        }

        QStringList activeLines;
        const QJsonArray active = o.value("active").toArray();
        for (const QJsonValue &v : active) {
            QJsonObject c = v.toObject();
            QString type = c.value("type").toString();
            QString typeName = type == "wifi" ? "Wi-Fi"
                             : type == "ethernet" ? "Ethernet"
                             : type == "bluetooth" ? "Bluetooth"
                             : type == "wwan" ? "Mobile" : type;
            QString line = typeName + ": " + c.value("name").toString()
                           + " (" + c.value("device").toString() + ")";
            QString ip4 = c.value("ip4").toString();
            if (!ip4.isEmpty()) line += "\n    IPv4: " + ip4;
            activeLines.append(line);
        }
        if (!nmOk) {
            mNetSummary->setText("NetworkManager is not running.");
        } else if (activeLines.isEmpty()) {
            mNetSummary->setText("No active network connection.\nConnect an Ethernet cable or join a Wi-Fi network above.");
        } else {
            mNetSummary->setText("Active connection" + QString(activeLines.size() > 1 ? "s" : "")
                                 + ":\n  " + activeLines.join("\n  "));
        }

        QStringList missing;
        for (const QJsonValue &v : o.value("support_missing").toArray())
            missing.append(v.toString());
        mNetSupportOk = nmOk && missing.isEmpty();
        mNetSupportMissing = missing.join(", ");
        if (mNetSupportOk) {
            mNetSupportStatus->setText("Wi-Fi support is installed: wpa_supplicant, iw, rfkill and Wi-Fi firmware "
                                       "for Atheros, Intel, Realtek, MediaTek and Broadcom cards.");
            mNetSupportBtn->setText("Wi-Fi support is installed");
        } else if (!nmOk) {
            mNetSupportStatus->setText("NetworkManager is not running. Click Install Wi-Fi support to repair "
                                       "the network packages.");
            mNetSupportBtn->setText("Install Wi-Fi support");
        } else {
            mNetSupportStatus->setText("Missing Wi-Fi support: " + mNetSupportMissing +
                                       ". Click Install Wi-Fi support. On an installed system without Wi-Fi, "
                                       "connect an Ethernet cable or phone USB tethering first.");
            mNetSupportBtn->setText("Install Wi-Fi support");
        }
        mWifiRefresh->setText("Refresh networks");
        updateNetworkButtons();
        updateWifiSelection();
        scanNetworks();
    }

    void scanNetworks() {
        if (!mWifiList) return;
        if (mNetScanning || mNetBusy) return;
        if (!mNetWifiHw || !mNetWifiEnabled) {
            mWifiList->clear();
            mWifiHint->setText(mNetWifiHw ? "Turn on Wi-Fi to see networks."
                                          : (mNetSupportOk
                                                 ? "No Wi-Fi adapter was detected."
                                                 : "No Wi-Fi adapter was detected. Install Wi-Fi support below."));
            updateNetworkButtons();
            return;
        }
        QString keep = mWifiList->currentItem()
                           ? mWifiList->currentItem()->data(Qt::UserRole).toString() : QString();
        mNetScanning = true;
        mWifiRefresh->setText("Scanning...");
        mWifiHint->setText("Scanning for Wi-Fi networks...");
        updateNetworkButtons();
        QString helper = helperPath("sabyos-network-setup");
        startCommand({helper, "scan"}, QByteArray(), [this, keep](int, const QString &out) {
            mNetScanning = false;
            if (!mWifiRefresh) return;
            mWifiRefresh->setText("Refresh networks");
            QJsonObject o = QJsonDocument::fromJson(out.toUtf8()).object();
            bool ok = o.value("ok").toBool(false);
            mWifiList->clear();
            if (!ok) {
                QString err = o.value("error").toString();
                if (err.isEmpty()) err = cleanSudoOutput(out);
                mWifiHint->setText(err.isEmpty() ? "Could not scan for Wi-Fi networks."
                                                : "Scan failed: " + err);
            } else {
                const QJsonArray nets = o.value("networks").toArray();
                int selectRow = -1;
                for (int i = 0; i < nets.size(); ++i) {
                    QJsonObject n = nets.at(i).toObject();
                    QString ssid = n.value("ssid").toString();
                    if (ssid.isEmpty()) continue;
                    int signal = n.value("signal").toInt();
                    QString sec = n.value("security").toString();
                    bool inUse = n.value("in_use").toBool();
                    bool open = sec.isEmpty() || sec == "--";
                    bool saved = n.value("saved").toBool() && (open || n.value("has_password").toBool());
                    QString text = ssid;
                    if (inUse) text += "  [connected]";
                    if (saved && !open) text += "  [saved]";
                    text += QString("  -  %1%").arg(signal);
                    text += sec.isEmpty() ? "  Open" : ("  " + sec);
                    auto *item = new QListWidgetItem(text, mWifiList);
                    item->setData(Qt::UserRole, ssid);
                    item->setData(Qt::UserRole + 1, sec);
                    item->setData(Qt::UserRole + 2, saved && !open);
                    item->setToolTip(sec.isEmpty() ? (ssid + " - open network")
                                                   : (ssid + " - " + sec + (saved ? " - password saved" : "")));
                    if (ssid == keep) selectRow = mWifiList->count() - 1;
                }
                if (mWifiList->count() == 0) {
                    mWifiHint->setText("No Wi-Fi networks found. Click Refresh networks to scan again.");
                } else if (selectRow < 0) {
                    mWifiList->setCurrentRow(0);
                } else {
                    mWifiList->setCurrentRow(selectRow);
                }
            }
            if (mWifiList->currentItem()) updateWifiSelection();
            else { updateNetworkButtons(); }
        });
    }

    void connectWifi() {
        if (mNetBusy || mNetScanning) return;
        QListWidgetItem *it = mWifiList->currentItem();
        if (!it) return;
        QString ssid = it->data(Qt::UserRole).toString();
        QString sec = it->data(Qt::UserRole + 1).toString().trimmed();
        bool open = sec.isEmpty() || sec == "--";
        bool saved = it->data(Qt::UserRole + 2).toBool();
        QString pw = mWifiPassword->text();
        if (!open && !saved && pw.isEmpty()) {
            QMessageBox::information(this, "Wi-Fi password",
                                     "Type the Wi-Fi password for \"" + ssid + "\".\n\n"
                                     "sabyOS saves it, so you do not need to type it again.");
            mWifiPassword->setFocus();
            return;
        }
        if (!mNetSupportOk) {
            if (QMessageBox::question(this, "Wi-Fi support",
                                      "Wi-Fi support files are missing. Install them now?",
                                      QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes) == QMessageBox::Yes)
                installNetworkSupport();
            return;
        }
        QStringList cmd;
        QByteArray stdinData;
        if (!buildPrivileged({helperPath("sabyos-network-setup"), "connect", ssid},
                             "Administrator password",
                             "Enter the password for %1\nto connect to Wi-Fi:", cmd, stdinData)) {
            return;
        }
        // An empty password field is fine when the password is saved: the
        // helper then uses the password that is stored in the profile.
        stdinData += pw.isEmpty() ? QByteArray("\n") : (pw.toUtf8() + "\n");
        mNetBusy = true;
        mWifiStatus->setText("Connecting to " + ssid + "...");
        mWifiHint->setText("Connecting to " + ssid + "... Please wait.");
        updateNetworkButtons();
        appendLog("Connect to Wi-Fi: " + ssid);
        startCommand(cmd, stdinData, [this, ssid](int code, const QString &out) {
            mNetBusy = false;
            QJsonObject o = QJsonDocument::fromJson(out.toUtf8()).object();
            bool ok = o.value("ok").toBool(false) || code == 0;
            if (ok) {
                mWifiPassword->clear();
                appendLog("Connected to Wi-Fi: " + ssid);
            } else {
                QString err = o.value("error").toString();
                if (err.isEmpty()) err = cleanSudoOutput(out);
                if (err.isEmpty()) err = "Check the password and try again.";
                appendLog("Wi-Fi connection failed: " + err);
                QMessageBox::warning(this, "Wi-Fi connection",
                                     "Could not connect to \"" + ssid + "\".\n\n" + err);
                if (o.value("need_password").toBool()) {
                    mWifiPassword->setFocus();
                    mWifiPassword->setPlaceholderText("Type the Wi-Fi password once");
                }
            }
            refreshNetwork();
        });
    }

    void setWifiRadio(bool on) {
        if (mNetBusy) return;
        QStringList cmd;
        QByteArray stdinData;
        if (!buildPrivileged({helperPath("sabyos-network-setup"), "wifi", on ? "on" : "off"},
                             "Administrator password",
                             "Enter the password for %1\nto change Wi-Fi:", cmd, stdinData)) {
            refreshNetwork();
            return;
        }
        mNetBusy = true;
        mWifiStatus->setText(on ? "Turning Wi-Fi on..." : "Turning Wi-Fi off...");
        updateNetworkButtons();
        appendLog(QString("$ sudo sabyos-network-setup wifi ") + (on ? "on" : "off"));
        startCommand(cmd, stdinData, [this, on](int code, const QString &out) {
            mNetBusy = false;
            if (code == 0) {
                appendLog(QString("Wi-Fi turned ") + (on ? "on" : "off") + ".");
            } else {
                QJsonObject o = QJsonDocument::fromJson(out.toUtf8()).object();
                QString err = o.value("error").toString();
                if (err.isEmpty()) err = cleanSudoOutput(out);
                if (!err.isEmpty()) appendLog(err);
                QMessageBox::warning(this, "Wi-Fi", "Could not change the Wi-Fi radio.\n\n" + err);
            }
            refreshNetwork();
        });
    }

    void installNetworkSupport() {
        if (mNetBusy || mNetScanning) return;
        if (QMessageBox::question(this, "Install Wi-Fi support",
                                  "Install or repair Wi-Fi support (wpa_supplicant, iw, rfkill and Wi-Fi firmware)?\n\n"
                                  "On the live USB this uses the files in RAM. On an installed system it may need "
                                  "the Internet. If Wi-Fi does not work, connect an Ethernet cable first.",
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes) != QMessageBox::Yes)
            return;
        QStringList cmd;
        QByteArray stdinData;
        if (!buildPrivileged({helperPath("sabyos-network-setup"), "install-support"},
                             "Administrator password",
                             "Enter the password for %1\nto install Wi-Fi support:", cmd, stdinData)) {
            return;
        }
        mNetBusy = true;
        mNetSupportStatus->setText("Installing Wi-Fi support... This can take a few minutes.");
        updateNetworkButtons();
        appendLog("$ sudo sabyos-network-setup install-support");
        startCommand(cmd, stdinData, [this](int code, const QString &out) {
            mNetBusy = false;
            QString cleaned = cleanSudoOutput(out);
            if (!cleaned.isEmpty()) appendLog(cleaned);
            if (code == 0) {
                appendLog("Wi-Fi support installed.");
            } else {
                appendLog("Wi-Fi support was not fully installed.");
                QMessageBox::warning(this, "Wi-Fi support",
                                     "Wi-Fi support was not fully installed.\n\n" +
                                         (cleaned.isEmpty() ? "Check the Internet connection and try again." : cleaned));
            }
            refreshNetwork();
        });
    }

    // ---- Fingerprint ----
    static QString fingerLabel(const QString &name) {
        QStringList parts = name.split('-', Qt::SkipEmptyParts);
        if (!parts.isEmpty()) parts[0][0] = parts[0][0].toUpper();
        return parts.join(' ');
    }

    QWidget *buildFingerprintPage() {
        QVBoxLayout *body = nullptr;
        QWidget *page = makePage("Fingerprint", "Fingerprint reader for sign-in, screen unlock and sudo", body);

        QVBoxLayout *rl = nullptr;
        QFrame *readerCard = makeCard("Fingerprint reader", rl);
        mFingerStatus = statusLabel("Checking for a fingerprint reader...");
        rl->addWidget(mFingerStatus);
        mFingerReaderHint = hintLabel("");
        rl->addWidget(mFingerReaderHint);
        mFingerInstallBtn = new QPushButton("Install fingerprint support");
        mFingerInstallBtn->setEnabled(false);
        mFingerInstallBtn->setVisible(false);
        rl->addLayout(applyRow(mFingerInstallBtn));
        body->addWidget(readerCard);

        QVBoxLayout *fl = nullptr;
        QFrame *printsCard = makeCard("Saved fingerprints", fl);
        mFingerChoice = new QComboBox();
        for (const char *f : {"right-index-finger", "left-index-finger", "right-middle-finger", "left-middle-finger",
                              "right-ring-finger", "left-ring-finger", "right-little-finger", "left-little-finger",
                              "right-thumb", "left-thumb"})
            mFingerChoice->addItem(fingerLabel(QString::fromLatin1(f)), QString::fromLatin1(f));
        auto *addRow = new QHBoxLayout();
        addRow->addWidget(new QLabel("Finger:"));
        addRow->addWidget(mFingerChoice, 1);
        mFingerAdd = new QPushButton("Add fingerprint");
        mFingerAdd->setObjectName("primary");
        addRow->addWidget(mFingerAdd);
        fl->addLayout(addRow);
        mFingerList = new QListWidget();
        mFingerList->setObjectName("netList");
        mFingerList->setMinimumHeight(96);
        mFingerList->setMaximumHeight(150);
        fl->addWidget(mFingerList);
        auto *delRow = new QHBoxLayout();
        mFingerRemove = new QPushButton("Remove selected");
        mFingerRemoveAll = new QPushButton("Remove all");
        delRow->addWidget(mFingerRemove);
        delRow->addWidget(mFingerRemoveAll);
        delRow->addStretch(1);
        fl->addLayout(delRow);
        fl->addWidget(hintLabel("To add a fingerprint, click Add fingerprint and touch and lift your finger on the "
                                "reader about 5 times. Some fingerprint readers are not supported by Linux; sabyOS "
                                "shows the reader name and USB ID when it finds the hardware."));
        body->addWidget(printsCard);

        QVBoxLayout *ll = nullptr;
        QFrame *loginCard = makeCard("Fingerprint sign-in", ll);
        mFingerLogin = new QCheckBox("Use the fingerprint reader for sign-in, the lock screen and sudo");
        ll->addWidget(mFingerLogin);
        ll->addWidget(hintLabel(
            "Login screen: type your password as usual, or press Enter with an empty password and then touch the "
            "reader. KDE lock screen: press Enter and touch the reader. sudo: type your password, or press Enter "
            "with no password and touch the reader. Password sign-in always keeps working. Other administrator "
            "password prompts still ask for the password."));
        mFingerLoginHint = hintLabel("Checking the sign-in setting...");
        ll->addWidget(mFingerLoginHint);
        mFingerLoginApply = new QPushButton("Apply");
        mFingerLoginApply->setEnabled(false);
        ll->addLayout(applyRow(mFingerLoginApply));
        body->addWidget(loginCard);
        mExpertOnlyHints.append(hintLabel("Terminal commands: sabyos-fingerprint status, sabyos-fingerprint detect, "
                                          "sudo sabyos-fingerprint prepare, sudo sabyos-fingerprint login on|off, "
                                          "sudo sabyos-fingerprint install-support."));
        body->addWidget(mExpertOnlyHints.last());
        body->addStretch(1);

        connect(mFingerAdd, &QPushButton::clicked, this, [this] { addFingerprint(); });
        connect(mFingerRemove, &QPushButton::clicked, this, [this] { deleteFingerprint(false); });
        connect(mFingerRemoveAll, &QPushButton::clicked, this, [this] { deleteFingerprint(true); });
        connect(mFingerLogin, &QCheckBox::toggled, this, [this](bool) { updateFingerButtons(); });
        connect(mFingerLoginApply, &QPushButton::clicked, this, [this] { applyFingerprintLogin(mFingerLogin->isChecked()); });
        connect(mFingerInstallBtn, &QPushButton::clicked, this, [this] { installFingerprintSupport(); });
        connect(mFingerList, &QListWidget::currentRowChanged, this, [this](int) { updateFingerButtons(); });
        return page;
    }

    void updateFingerButtons() {
        if (!mFingerAdd) return;
        bool ready = mFingerInstalled && !mFingerBusy;
        mFingerInstallBtn->setVisible(!mFingerInstalled);
        mFingerInstallBtn->setEnabled(!mFingerBusy);
        mFingerChoice->setEnabled(ready && mFingerHasReader);
        mFingerAdd->setEnabled(ready && mFingerHasReader);
        mFingerList->setEnabled(ready);
        QListWidgetItem *it = mFingerList->currentItem();
        bool hasSel = it && !it->data(Qt::UserRole).toString().isEmpty();
        mFingerRemove->setEnabled(ready && hasSel);
        mFingerRemoveAll->setEnabled(ready && !mFingerEnrolled.isEmpty());
        mFingerLogin->setEnabled(ready);
        mFingerLoginApply->setEnabled(ready && mFingerLogin->isChecked() != mFingerLoginCur);
    }

    void refreshFingerprint() {
        if (!mFingerStatus || mFingerBusy) return;
        QString out = runSync({helperPath("sabyos-fingerprint"), "status"}, 9000);
        QJsonObject o = lastJson(out);
        mFingerInstalled = o.value("installed").toBool(false);
        mFingerHasReader = o.value("reader_available").toBool(false);
        mFingerLoginCur = o.value("login_enabled").toBool(false);
        bool dbusOk = o.value("dbus_ok").toBool(false);
        QStringList readers, usbReaders, builtinReaders, builtinNotes, enrolled, shown;
        bool builtinSupported = false, builtinUnprepared = false;
        for (const QJsonValue &v : o.value("readers").toArray()) readers.append(v.toString());
        for (const QJsonValue &v : o.value("usb_readers").toArray()) {
            QJsonObject d = v.toObject();
            // Hotfix 33: built-in readers are listed in builtin_readers with
            // full details; skip them here so they are not shown twice.
            if (d.value("built_in").toBool(false)) continue;
            QString name = d.value("name").toString().trimmed();
            QString id = d.value("id").toString().trimmed();
            if (name.isEmpty()) name = "Fingerprint reader";
            if (!id.isEmpty()) name += " (USB " + id + ")";
            usbReaders.append(name);
        }
        for (const QJsonValue &v : o.value("builtin_readers").toArray()) {
            QJsonObject d = v.toObject();
            QString name = d.value("name").toString().trimmed();
            if (name.isEmpty()) name = "Built-in fingerprint reader";
            QString note = d.value("note").toString().trimmed();
            if (!note.isEmpty()) builtinNotes.append(note);
            if (d.value("support").toString() == "supported") {
                builtinSupported = true;
                if (!d.value("driver_ready").toBool(false)) builtinUnprepared = true;
            }
            builtinReaders.append(name);
        }
        for (const QJsonValue &v : o.value("enrolled").toArray()) enrolled.append(v.toString());
        mFingerEnrolled = enrolled;
        for (const QString &f : enrolled) shown.append(fingerLabel(f));
        {
            QSignalBlocker b(mFingerLogin);
            mFingerLogin->setChecked(mFingerLoginCur);
        }
        {
            QSignalBlocker b(mFingerList);
            mFingerList->clear();
            for (const QString &f : enrolled) {
                auto *it = new QListWidgetItem(fingerLabel(f), mFingerList);
                it->setData(Qt::UserRole, f);
            }
            if (!enrolled.isEmpty()) mFingerList->setCurrentRow(0);
        }
        const QString usbText = usbReaders.join(", ");
        const QStringList hwFound = usbReaders + builtinReaders;
        const QString allText = hwFound.join(", ");
        if (!mFingerInstalled) {
            mFingerStatus->setText(hwFound.isEmpty()
                ? QString("Fingerprint support is not installed.")
                : ("Fingerprint hardware found: " + allText + ". Fingerprint support is not installed."));
            mFingerReaderHint->setText((hwFound.isEmpty() ? QString() :
                                        "Fingerprint hardware found: " + allText + ". ") +
                                       "Click Install fingerprint support to add fprintd and libpam-fprintd. "
                                       "On an installed system without Wi-Fi, connect an Ethernet cable or phone USB "
                                       "tethering first.");
        } else if (!readers.isEmpty()) {
            mFingerStatus->setText("Fingerprint reader found: " + readers.join(", "));
            mFingerReaderHint->setText(enrolled.isEmpty()
                ? QString("No fingerprint is saved for this user yet. Choose a finger and click Add fingerprint.")
                : ("Saved fingerprints for " + userName() + ": " + shown.join(", ") + "."));
        } else if (!dbusOk) {
            mFingerStatus->setText("Fingerprint support is installed, but the reader service did not answer.");
            mFingerReaderHint->setText((hwFound.isEmpty() ? QString() :
                                        "Fingerprint hardware found: " + allText + ". ") +
                                       "Restart the computer and try again. If it still does not answer, run "
                                       "sabyos-fingerprint status in a terminal.");
        } else if (!builtinReaders.isEmpty()) {
            mFingerStatus->setText("Fingerprint hardware found: " + allText + ".");
            QString hint;
            if (builtinSupported && !builtinUnprepared) {
                hint = "The Linux fingerprint service (fprintd) does not list this built-in sensor yet. "
                       "Run 'sudo sabyos-fingerprint prepare' in a terminal, then restart the computer. "
                       "If it still does not appear, run 'sabyos-fingerprint detect' in a terminal.";
            } else if (builtinSupported) {
                hint = "This built-in sensor model is supported by libfprint 1.94.5, but it needs the "
                       "spidev driver. Run 'sudo sabyos-fingerprint prepare' in a terminal, then restart "
                       "the computer.";
            } else {
                hint = "The Linux fingerprint service (libfprint 1.94.5) does not support this built-in "
                       "reader model yet, so Settings cannot add a fingerprint for it. Run "
                       "'sabyos-fingerprint detect' in a terminal and send the output to the sabyOS team. "
                       "A supported USB reader can be used instead.";
            }
            if (!builtinNotes.isEmpty()) hint += "\n\n" + builtinNotes.join("\n");
            if (!usbReaders.isEmpty()) {
                hint += "\n\nThe USB reader " + usbText + " is not supported by fprintd yet either.";
            }
            mFingerReaderHint->setText(hint);
        } else if (!usbReaders.isEmpty()) {
            mFingerStatus->setText("Fingerprint hardware found: " + allText + ".");
            mFingerReaderHint->setText("The Linux fingerprint service (fprintd) does not support this reader yet, "
                                       "so Settings cannot add a fingerprint for it. Run sabyos-fingerprint status "
                                       "in a terminal and send the USB ID to the sabyOS team. A supported USB "
                                       "reader can be used instead.");
        } else {
            mFingerStatus->setText("No fingerprint reader was found.");
            mFingerReaderHint->setText("Check that the reader is turned on in the BIOS. Some fingerprint readers are "
                                       "not supported by Linux (libfprint); a supported USB reader can be used instead.");
        }
        mFingerLoginHint->setText(mFingerLoginCur
            ? QString("Current setting: Fingerprint sign-in is on.")
            : QString("Current setting: Fingerprint sign-in is off."));
        updateFingerButtons();
    }

    void addFingerprint() {
        if (mFingerBusy || !mFingerAdd) return;
        if (!mFingerHasReader) {
            QMessageBox::information(this, "Fingerprint", "No fingerprint reader was found.");
            return;
        }
        const QString finger = mFingerChoice->currentData().toString();
        if (finger.isEmpty()) return;
        if (QMessageBox::question(this, "Add fingerprint",
                                  QString("Add the %1?\n\nTouch and lift your finger on the reader when it asks. "
                                          "You will do this about 5 times.\n\nsabyOS turns on fingerprint sign-in "
                                          "after the fingerprint is saved.").arg(fingerLabel(finger)),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes) != QMessageBox::Yes)
            return;
        QStringList cmd;
        QByteArray stdinData;
        if (!buildPrivileged({helperPath("sabyos-fingerprint"), "enroll", finger, userName()},
                             "Administrator password",
                             "Enter the password for %1\nto add a fingerprint:", cmd, stdinData)) {
            return;
        }
        mFingerBusy = true;
        mFingerStatus->setText("Touch and lift your finger on the reader about 5 times. Please wait...");
        updateFingerButtons();
        appendLog("$ sudo sabyos-fingerprint enroll " + finger + " " + userName());
        startCommand(cmd, stdinData, [this, finger](int code, const QString &out) {
            mFingerBusy = false;
            QJsonObject o = lastJson(out);
            bool ok = code == 0 && o.value("ok").toBool(false);
            if (ok) {
                QString note = o.value("note").toString("Fingerprint saved.");
                appendLog(note);
                QMessageBox::information(this, "Fingerprint", fingerLabel(finger) + " saved.\n\n" + note);
            } else {
                QString err = o.value("error").toString();
                if (err.isEmpty()) err = cleanSudoOutput(out);
                if (err.isEmpty()) err = "The fingerprint was not saved.";
                appendLog(err);
                QMessageBox::warning(this, "Fingerprint", err);
            }
            refreshFingerprint();
        });
    }

    void deleteFingerprint(bool all) {
        if (mFingerBusy || !mFingerList) return;
        QString finger = "all";
        QString label = "all fingerprints";
        if (!all) {
            QListWidgetItem *it = mFingerList->currentItem();
            if (!it || it->data(Qt::UserRole).toString().isEmpty()) return;
            finger = it->data(Qt::UserRole).toString();
            label = fingerLabel(finger);
        }
        if (QMessageBox::question(this, "Remove fingerprint",
                                  "Remove " + label + " for " + userName() + "?",
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        QStringList cmd;
        QByteArray stdinData;
        if (!buildPrivileged({helperPath("sabyos-fingerprint"), "delete", finger, userName()},
                             "Administrator password",
                             "Enter the password for %1\nto remove a fingerprint:", cmd, stdinData)) {
            return;
        }
        mFingerBusy = true;
        mFingerStatus->setText("Removing fingerprint...");
        updateFingerButtons();
        appendLog("$ sudo sabyos-fingerprint delete " + finger + " " + userName());
        startCommand(cmd, stdinData, [this](int code, const QString &out) {
            mFingerBusy = false;
            QJsonObject o = lastJson(out);
            bool ok = code == 0 && o.value("ok").toBool(false);
            if (ok) {
                QString note = o.value("note").toString();
                if (note.isEmpty()) {
                    QStringList removed;
                    for (const QJsonValue &v : o.value("deleted").toArray())
                        removed.append(fingerLabel(v.toString()));
                    note = removed.isEmpty() ? QString("Fingerprint removed.")
                                             : ("Removed: " + removed.join(", ") + ".");
                }
                appendLog(note);
            } else {
                QString err = o.value("error").toString();
                if (err.isEmpty()) err = cleanSudoOutput(out);
                if (err.isEmpty()) err = "Unknown error.";
                appendLog("Could not remove the fingerprint: " + err);
                QMessageBox::warning(this, "Fingerprint", "Could not remove the fingerprint.\n\n" + err);
            }
            refreshFingerprint();
        });
    }

    void applyFingerprintLogin(bool want) {
        if (mFingerBusy || !mFingerLogin) return;
        if (want == mFingerLoginCur) return;
        if (want && mFingerEnrolled.isEmpty()) {
            QMessageBox::information(this, "Fingerprint",
                                     "Add a fingerprint first. Fingerprint sign-in needs at least one saved fingerprint.");
            refreshFingerprint();
            return;
        }
        QStringList cmd;
        QByteArray stdinData;
        if (!buildPrivileged({helperPath("sabyos-fingerprint"), "login", want ? "on" : "off"},
                             "Administrator password",
                             "Enter the password for %1\nto change fingerprint sign-in:", cmd, stdinData)) {
            refreshFingerprint();
            return;
        }
        mFingerBusy = true;
        mFingerStatus->setText("Saving fingerprint sign-in...");
        updateFingerButtons();
        appendLog(QString("$ sudo sabyos-fingerprint login ") + (want ? "on" : "off"));
        startCommand(cmd, stdinData, [this](int code, const QString &out) {
            mFingerBusy = false;
            QJsonObject o = lastJson(out);
            bool ok = code == 0 && o.value("ok").toBool(false);
            if (ok) {
                appendLog(o.value("note").toString("Fingerprint sign-in saved."));
            } else {
                QString err = o.value("error").toString();
                if (err.isEmpty()) err = cleanSudoOutput(out);
                if (err.isEmpty()) err = "Unknown error.";
                appendLog("Could not change fingerprint sign-in: " + err);
                QMessageBox::warning(this, "Fingerprint", "Could not change fingerprint sign-in.\n\n" + err);
            }
            refreshFingerprint();
        });
    }

    void installFingerprintSupport() {
        if (mFingerBusy) return;
        if (QMessageBox::question(this, "Install fingerprint support",
                                  "Install fingerprint support (fprintd and libpam-fprintd)?\n\n"
                                  "On the live USB this uses the files in RAM. On an installed system it may need "
                                  "the Internet. If Wi-Fi does not work, connect an Ethernet cable first.",
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes) != QMessageBox::Yes)
            return;
        QStringList cmd;
        QByteArray stdinData;
        if (!buildPrivileged({helperPath("sabyos-fingerprint"), "install-support"},
                             "Administrator password",
                             "Enter the password for %1\nto install fingerprint support:", cmd, stdinData)) {
            return;
        }
        mFingerBusy = true;
        mFingerStatus->setText("Installing fingerprint support... This can take a few minutes.");
        updateFingerButtons();
        appendLog("$ sudo sabyos-fingerprint install-support");
        startCommand(cmd, stdinData, [this](int code, const QString &out) {
            mFingerBusy = false;
            QJsonObject o = lastJson(out);
            bool ok = code == 0 && o.value("ok").toBool(false);
            if (ok) {
                appendLog(o.value("note").toString("Fingerprint support installed."));
            } else {
                QString err = o.value("error").toString();
                if (err.isEmpty()) err = cleanSudoOutput(out);
                if (err.isEmpty()) err = "Fingerprint support was not installed.";
                appendLog(err);
                QMessageBox::warning(this, "Fingerprint support", err);
            }
            refreshFingerprint();
        });
    }

    // ---- Update & security ----
    QWidget *buildUpdatePage() {
        QVBoxLayout *body = nullptr;
        QWidget *page = makePage("Update & security", "Updates and notifications", body);
        QVBoxLayout *cl = nullptr;
        QFrame *card = makeCard("Updates and notifications", cl);
        mUpdateStatus = statusLabel("Current setting: Sign in on, boot on");
        cl->addWidget(mUpdateStatus);
        mUpdateLogin = new QCheckBox("Search for updates when I sign in");
        mUpdateBoot = new QCheckBox("Search for updates when the computer starts (boot)");
        mUpdateLogin->setToolTip("Check the update channel after sign in. A notification opens when an update is found.");
        mUpdateBoot->setToolTip("Check the update channel in the background when the PC starts.");
        mUpdateStartup = new QCheckBox("Update on startup (download and install updates when the computer starts)");
        mUpdateStartup->setToolTip("At boot, sabyOS checks for updates and installs them without asking. "
                                   "Use this to keep the computer up to date without checking each time.");
        cl->addWidget(mUpdateLogin);
        cl->addWidget(mUpdateBoot);
        cl->addWidget(mUpdateStartup);
        cl->addWidget(hintLabel(
            "When an update is found, sabyOS shows a notification at the top right (like Windows 11). Click "
            "Open sabyOS Update to download and install it. The live USB does not check for updates."));
        cl->addSpacing(4);
        mUpdateApply = new QPushButton("Apply");
        mUpdateApply->setEnabled(false);
        cl->addLayout(applyRow(mUpdateApply));
        body->addWidget(card);
        body->addStretch(1);
        for (QCheckBox *c : {mUpdateLogin, mUpdateBoot, mUpdateStartup})
            connect(c, &QCheckBox::toggled, this, [this](bool) { updateSelectionChanged(); });
        connect(mUpdateApply, &QPushButton::clicked, this, [this] { applyUpdateSetting(); });
        return page;
    }

    static bool flagValue(const QString &value) {
        const QString v = value.trimmed().toLower();
        return !(v == "0" || v == "off" || v == "false" || v == "no" || v.isEmpty());
    }

    void refreshUpdate() {
        bool login = true, boot = true, startup = false;
        QString out = runSync({helperPath("sabyos-update-autocheck"), "status"}, 6000);
        for (const QString &raw : out.split('\n')) {
            QString line = raw.trimmed().toLower();
            if (line.startsWith("login=")) login = flagValue(line.mid(6));
            else if (line.startsWith("boot=")) boot = flagValue(line.mid(5));
            else if (line.startsWith("startup=")) startup = flagValue(line.mid(8));
        }
        mUpdateLoginCur = login;
        mUpdateBootCur = boot;
        mUpdateStartupCur = startup;
        {
            QSignalBlocker b1(mUpdateLogin), b2(mUpdateBoot), b3(mUpdateStartup);
            mUpdateLogin->setChecked(login);
            mUpdateBoot->setChecked(boot);
            mUpdateStartup->setChecked(startup);
        }
        QStringList parts;
        if (login) parts.append("sign in");
        if (boot) parts.append("boot");
        if (startup) parts.append("update on startup");
        mUpdateStatus->setText("Current setting: " + (parts.isEmpty() ? QString("Off") : parts.join(" and ")));
        mUpdateApply->setEnabled(false);
    }

    void updateSelectionChanged() {
        bool changed = mUpdateLogin->isChecked() != mUpdateLoginCur ||
                       mUpdateBoot->isChecked() != mUpdateBootCur ||
                       mUpdateStartup->isChecked() != mUpdateStartupCur;
        mUpdateApply->setEnabled(!mBusy && changed);
    }

    void applyUpdateSetting() {
        if (mBusy) return;
        bool wantLogin = mUpdateLogin->isChecked();
        bool wantBoot = mUpdateBoot->isChecked();
        bool wantStartup = mUpdateStartup->isChecked();
        if (wantLogin == mUpdateLoginCur && wantBoot == mUpdateBootCur && wantStartup == mUpdateStartupCur)
            return;
        QStringList parts;
        if (wantLogin) parts.append("when I sign in");
        if (wantBoot) parts.append("when the computer starts");
        QString label = parts.isEmpty() ? QString("Off") : parts.join(" and ");
        QString extra = wantStartup ? "\n\nUpdate on startup: sabyOS will download and install updates by itself "
                                      "when the computer starts." : QString();
        if (QMessageBox::question(this, "Change update setting",
                                  QString("Search for sabyOS updates %1?\n\n"
                                          "A notification opens when an update is found.%2").arg(label, extra),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
            refreshUpdate();
            return;
        }
        QString helper = helperPath("sabyos-update-autocheck");
        QString want = QString("login=%1 boot=%2 startup=%3")
                           .arg(wantLogin ? "on" : "off", wantBoot ? "on" : "off",
                                wantStartup ? "on" : "off");
        QStringList cmd;
        QByteArray stdinData;
        if (!buildPrivileged({helper, "set", "login=" + QString(wantLogin ? "on" : "off"),
                              "boot=" + QString(wantBoot ? "on" : "off"),
                              "startup=" + QString(wantStartup ? "on" : "off")},
                             "Administrator password",
                             "Enter the password for %1\nto change update checks:", cmd, stdinData)) {
            refreshUpdate();
            return;
        }
        mBusy = true;
        mUpdateApply->setEnabled(false);
        mUpdateStatus->setText("Applying update check setting...");
        appendLog("$ sabyos-update-autocheck set " + want);
        startCommand(cmd, stdinData, [this](int code, const QString &out) {
            mBusy = false;
            if (!out.isEmpty()) appendLog(out);
            appendLog(code == 0 ? "Update check setting saved." : "The update check setting was not changed.");
            refreshUpdate();
        });
    }

    // ---- About ----
    QWidget *buildAboutPage() {
        QVBoxLayout *body = nullptr;
        QWidget *page = makePage("About", "sabyOS version and system information", body);
        QVBoxLayout *cl = nullptr;
        QFrame *card = makeCard("sabyOS", cl);
        auto *grid = new QGridLayout();
        grid->setHorizontalSpacing(26);
        grid->setVerticalSpacing(8);
        const QStringList keys = {"sabyOS version", "Edition", "Base", "Desktop theme", "Desktop",
                                  "Kernel", "Hostname", "User"};
        int row = 0;
        for (const QString &key : keys) {
            auto *k = new QLabel(key);
            k->setObjectName("muted");
            auto *v = new QLabel("-");
            v->setObjectName("fieldValue");
            v->setTextInteractionFlags(Qt::TextSelectableByMouse);
            grid->addWidget(k, row, 0, Qt::AlignTop | Qt::AlignLeft);
            grid->addWidget(v, row, 1, Qt::AlignTop | Qt::AlignLeft);
            mAboutValues.insert(key, v);
            ++row;
        }
        grid->setColumnStretch(1, 1);
        cl->addLayout(grid);
        cl->addSpacing(4);
        cl->addWidget(hintLabel(
            "The sabyOS version is baked into the desktop background wallpaper (bottom right). "
            "No separate version badge app runs."));
        body->addWidget(card);
        body->addStretch(1);
        return page;
    }

    void updateAbout() {
        if (mAboutValues.isEmpty()) return;
        QString version = sabyosVersion();
        if (version.isEmpty()) version = "1.6.0.9";
        mAboutValues["sabyOS version"]->setText(version);
        mAboutValues["Edition"]->setText("Green Bloom");
        mAboutValues["Base"]->setText("Debian 12 (bookworm)");
        mAboutValues["Desktop theme"]->setText(gTheme.name + " (" + gTheme.id + ")");
        QString desktop = qEnvironmentVariable("XDG_CURRENT_DESKTOP");
        if (desktop.isEmpty()) desktop = "KDE Plasma / LXDE";
        mAboutValues["Desktop"]->setText(desktop);
        mAboutValues["Kernel"]->setText(QSysInfo::kernelType() + " " + QSysInfo::kernelVersion());
        mAboutValues["Hostname"]->setText(QSysInfo::machineHostName());
        mAboutValues["User"]->setText(userName());
    }

    // ---- Log ----
    QWidget *buildLogPage() {
        auto *page = new QWidget();
        page->setObjectName("page");
        auto *pl = new QVBoxLayout(page);
        pl->setContentsMargins(34, 26, 34, 26);
        pl->setSpacing(12);
        auto *head = new QLabel("Log");
        head->setObjectName("pageHead");
        pl->addWidget(head);
        auto *sub = new QLabel("Changes made in this window");
        sub->setObjectName("pageSub");
        pl->addWidget(sub);
        mLog = new QPlainTextEdit();
        mLog->setReadOnly(true);
        mLog->setPlaceholderText("Settings changes and helper output appear here.");
        pl->addWidget(mLog, 1);
        pl->addWidget(hintLabel(
            "You can also change these options in a terminal:\n"
            "  sudo sabyos-sudo-password on    sudo sabyos-sudo-password off\n"
            "  sudo sabyos-swap set file       sudo sabyos-swap set none\n"
            "  sabyos-theme system-apply dex-pink    sabyos-theme system-apply saby-green\n"
            "  sabyos-update-autocheck status  sudo sabyos-update-autocheck set login=on boot=on startup=on\n"
            "  sabyos-click-mode double        sabyos-click-mode single\n"
            "  sabyos-touchpad status          sudo sabyos-touchpad set tap=on scroll=on reverse=on dwt=on\n"
            "  sabyos-fingerprint status       sudo sabyos-fingerprint login on|off\n"
            "  sabyos-network-setup status     sudo sabyos-network-setup install-support\n"
            "  sudo sabyos-boot-debug on|off   sabyos-boot-debug status   sabyos-boot-debug boot-log\n"
            "  sabyos-app-debug list           sabyos-wine-powershell status"));
        return page;
    }

    // ---- Debug ----
    QWidget *buildDebugPage() {
        QVBoxLayout *body = nullptr;
        QWidget *page = makePage("Debug", "See boot debug text and the debug log of any app", body);

        QVBoxLayout *cl = nullptr;
        QFrame *bootCard = makeCard("Boot debug text", cl);
        mBootDebugStatus = statusLabel("Boot debug text: off");
        cl->addWidget(mBootDebugStatus);
        mBootDebugCheck = new QCheckBox("Show kernel and service messages at startup (debug text)");
        mBootDebugCheck->setToolTip("Removes quiet and splash from GRUB and adds debug. It makes startup slower.");
        cl->addWidget(mBootDebugCheck);
        cl->addWidget(hintLabel(
            "When this is on, sabyOS shows the kernel and service messages on a black screen while "
            "it starts. This helps to find problems with the login screen, Plasma, drivers or disks. "
            "Turn it off again after the problem is found: startup is slower with debug text. "
            "An installed system needs a restart after the change. The live USB cannot keep this setting."));
        auto *bootRow = new QHBoxLayout();
        mBootDebugView = new QPushButton("View boot debug text");
        mBootDebugView->setToolTip("Shows the kernel and service messages from this start.");
        bootRow->addWidget(mBootDebugView);
        bootRow->addStretch(1);
        mBootDebugApply = new QPushButton("Apply");
        mBootDebugApply->setObjectName("primary");
        mBootDebugApply->setEnabled(false);
        bootRow->addWidget(mBootDebugApply);
        cl->addLayout(bootRow);
        body->addWidget(bootCard);

        QFrame *appCard = makeCard("Debug log from any app", cl);
        cl->addWidget(hintLabel(
            "Pick an app to start it with debug output on. sabyOS shows the output of the app, "
            "Qt, GTK, Electron, Mesa and, for Windows apps, the Wine log, in a new window. "
            "Close the app or click Stop to end it. The log is also saved in "
            "~/.local/state/sabyos/app-debug/."));
        auto *appRow = new QHBoxLayout();
        mAppDebugPick = new QPushButton("Choose app and show debug log...");
        mAppDebugPick->setObjectName("primary");
        appRow->addWidget(mAppDebugPick);
        appRow->addStretch(1);
        cl->addLayout(appRow);
        body->addWidget(appCard);
        body->addStretch(1);

        connect(mBootDebugCheck, &QCheckBox::toggled, this, [this](bool) { debugSelectionChanged(); });
        connect(mBootDebugApply, &QPushButton::clicked, this, [this] { applyBootDebug(); });
        connect(mBootDebugView, &QPushButton::clicked, this, [this] { showBootDebugLog(); });
        connect(mAppDebugPick, &QPushButton::clicked, this, [this] { pickAppForDebug(); });
        return page;
    }

    void refreshDebug() {
        if (!mBootDebugStatus || !mBootDebugCheck) return;
        QJsonObject st = lastJson(runSync({helperPath("sabyos-boot-debug"), "status"}, 4000));
        mBootDebugLive = st.value("live").toBool();
        mBootDebugCur = st.value("enabled").toBool();
        mBootDebugCheck->setEnabled(!mBootDebugLive);
        {
            QSignalBlocker b(mBootDebugCheck);
            mBootDebugCheck->setChecked(mBootDebugCur && !mBootDebugLive);
        }
        if (mBootDebugLive)
            mBootDebugStatus->setText("Boot debug text: not available on the live USB. Install sabyOS first.");
        else if (mBootDebugCur)
            mBootDebugStatus->setText("Boot debug text: on (messages show at startup)");
        else
            mBootDebugStatus->setText("Boot debug text: off");
        if (mBootDebugApply) mBootDebugApply->setEnabled(false);
    }

    void debugSelectionChanged() {
        if (!mBootDebugApply || !mBootDebugCheck) return;
        mBootDebugApply->setEnabled(!mBootDebugLive && mBootDebugCheck->isChecked() != mBootDebugCur);
    }

    void applyBootDebug() {
        QString want = mBootDebugCheck->isChecked() ? "on" : "off";
        QStringList cmd;
        QByteArray stdinData;
        QStringList args = {helperPath("sabyos-boot-debug"), want};
        if (!buildPrivileged(args,
                             "Boot debug text",
                             "Enter the password for %1 to change the boot setting:",
                             cmd, stdinData))
            return;
        mBootDebugApply->setEnabled(false);
        mBootDebugStatus->setText(want == "on" ? "Turning boot debug text on..."
                                                : "Turning boot debug text off...");
        appendLog("$ sudo sabyos-boot-debug " + want);
        startCommand(cmd, stdinData, [this](int code, const QString &out) {
            QString cleaned = cleanSudoOutput(out);
            if (!cleaned.isEmpty()) appendLog(cleaned);
            refreshDebug();
            if (code == 0)
                mBootDebugStatus->setText(mBootDebugStatus->text() + "  Restart to apply.");
        });
    }

    void showBootDebugLog() {
        QDialog *dlg = new QDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->setWindowTitle("Boot debug text");
        dlg->resize(920, 620);
        auto *lay = new QVBoxLayout(dlg);
        auto *title = new QLabel("Kernel and service messages from this start");
        title->setObjectName("cardTitle");
        lay->addWidget(title);
        auto *view = new QPlainTextEdit();
        view->setReadOnly(true);
        view->setLineWrapMode(QPlainTextEdit::NoWrap);
        view->setMaximumBlockCount(20000);
        view->setPlaceholderText("Loading boot log...");
        lay->addWidget(view, 1);
        auto *status = new QLabel("Loading boot log...");
        status->setObjectName("muted");
        lay->addWidget(status);
        auto *row = new QHBoxLayout();
        auto *refresh = new QPushButton("Refresh");
        auto *close = new QPushButton("Close");
        row->addWidget(refresh);
        row->addStretch(1);
        row->addWidget(close);
        lay->addLayout(row);
        auto load = [this, view, status]() {
            status->setText("Loading boot log...");
            QProcess p;
            p.setProcessChannelMode(QProcess::MergedChannels);
            p.start(helperPath("sabyos-boot-debug"), {"boot-log"});
            if (!p.waitForStarted(3000) || !p.waitForFinished(15000)) {
                p.kill();
                status->setText("Could not read the boot log.");
                return;
            }
            QString out = QString::fromUtf8(p.readAll());
            if (p.exitCode() == 0) {
                view->setPlainText(out);
                view->moveCursor(QTextCursor::End);
                status->setText("Boot log loaded (last 500 lines).");
            } else {
                status->setText(out.trimmed().isEmpty() ? "Could not read the boot log." : out.trimmed());
            }
        };
        connect(refresh, &QPushButton::clicked, dlg, load);
        connect(close, &QPushButton::clicked, dlg, &QDialog::close);
        dlg->show();
        load();
    }

    void pickAppForDebug() {
        QString raw = runSync({helperPath("sabyos-app-debug"), "list"}, 8000);
        QJsonDocument doc = QJsonDocument::fromJson(raw.toUtf8());
        QJsonArray apps = doc.array();
        if (apps.isEmpty()) {
            QMessageBox::information(this, "Debug log from any app",
                                     "No apps were found in the application menu.");
            return;
        }
        QDialog dlg(this);
        dlg.setWindowTitle("Debug log from any app");
        dlg.resize(580, 540);
        auto *lay = new QVBoxLayout(&dlg);
        auto *head = new QLabel("Choose an app to start with debug output on:");
        head->setObjectName("cardTitle");
        lay->addWidget(head);
        auto *search = new QLineEdit();
        search->setObjectName("netInput");
        search->setPlaceholderText("Find an app");
        search->setClearButtonEnabled(true);
        lay->addWidget(search);
        auto *list = new QListWidget();
        list->setObjectName("netList");
        for (int i = 0; i < apps.size(); ++i) {
            QJsonObject app = apps.at(i).toObject();
            QString label = app.value("name").toString();
            if (app.value("wine").toBool()) label += "  (Windows app)";
            auto *item = new QListWidgetItem(label, list);
            item->setData(Qt::UserRole, i);
            item->setToolTip(app.value("comment").toString());
        }
        lay->addWidget(list, 1);
        auto *status = new QLabel(QString("%1 apps").arg(apps.size()));
        status->setObjectName("muted");
        lay->addWidget(status);
        auto *row = new QHBoxLayout();
        auto *start = new QPushButton("Start debug log");
        start->setObjectName("primary");
        start->setEnabled(false);
        auto *cancel = new QPushButton("Cancel");
        row->addStretch(1);
        row->addWidget(start);
        row->addWidget(cancel);
        lay->addLayout(row);
        connect(search, &QLineEdit::textChanged, &dlg, [list, status](const QString &text) {
            QString needle = text.trimmed().toLower();
            int shown = 0;
            for (int i = 0; i < list->count(); ++i) {
                QListWidgetItem *it = list->item(i);
                bool hide = !needle.isEmpty() && !it->text().toLower().contains(needle);
                it->setHidden(hide);
                if (!hide) ++shown;
            }
            status->setText(QString("%1 of %2 apps").arg(shown).arg(list->count()));
        });
        connect(list, &QListWidget::currentRowChanged, &dlg, [list, start](int) {
            QListWidgetItem *it = list->currentItem();
            start->setEnabled(it && !it->isHidden());
        });
        connect(list, &QListWidget::itemDoubleClicked, &dlg, [&dlg](QListWidgetItem *it) {
            if (it && !it->isHidden()) dlg.accept();
        });
        connect(start, &QPushButton::clicked, &dlg, &QDialog::accept);
        connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);
        if (dlg.exec() != QDialog::Accepted) return;
        QListWidgetItem *it = list->currentItem();
        if (!it || it->isHidden()) return;
        int idx = it->data(Qt::UserRole).toInt();
        if (idx < 0 || idx >= apps.size()) return;
        startAppDebug(apps.at(idx).toObject());
    }

    void startAppDebug(const QJsonObject &app) {
        QStringList command;
        for (const QJsonValue &v : app.value("command").toArray()) {
            QString s = v.toString();
            if (!s.isEmpty()) command.append(s);
        }
        if (command.isEmpty()) return;
        const QString name = app.value("name").toString();
        const QString id = app.value("id").toString().remove(".desktop");
        const bool wine = app.value("wine").toBool();
        const QString folder = stateDir() + "/app-debug";
        QDir().mkpath(folder);
        const QString outPath = folder + "/" + (id.isEmpty() ? QString("app") : id) + ".log";

        QDialog *dlg = new QDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->setWindowTitle("Debug log - " + name);
        dlg->resize(960, 640);
        auto *lay = new QVBoxLayout(dlg);
        auto *title = new QLabel(name + "  -  debug log");
        title->setObjectName("cardTitle");
        lay->addWidget(title);
        auto *view = new QPlainTextEdit();
        view->setReadOnly(true);
        view->setLineWrapMode(QPlainTextEdit::NoWrap);
        view->setMaximumBlockCount(20000);
        lay->addWidget(view, 1);
        auto *status = new QLabel("Starting...");
        status->setObjectName("muted");
        status->setWordWrap(true);
        lay->addWidget(status);
        auto *row = new QHBoxLayout();
        auto *stop = new QPushButton("Stop app");
        auto *close = new QPushButton("Close");
        row->addWidget(stop);
        row->addStretch(1);
        row->addWidget(close);
        lay->addLayout(row);

        QFile *logFile = new QFile(outPath, dlg);
        logFile->open(QIODevice::WriteOnly | QIODevice::Truncate);
        auto appendText = [view, logFile](const QString &text) {
            if (text.isEmpty()) return;
            view->moveCursor(QTextCursor::End);
            view->insertPlainText(text);
            view->moveCursor(QTextCursor::End);
            if (logFile && logFile->isOpen()) {
                logFile->write(text.toUtf8());
                logFile->flush();
            }
        };
        appendText(QString("sabyOS app debug log\nApp: %1\nCommand: %2\nStarted: %3\n\n")
                       .arg(name, command.join(" "),
                            QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss")));

        QProcess *proc = new QProcess(dlg);
        proc->setProcessChannelMode(QProcess::MergedChannels);
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        QJsonObject extra = lastJson(runSync({helperPath("sabyos-app-debug"), "env"}, 3000));
        for (auto it = extra.begin(); it != extra.end(); ++it)
            env.insert(it.key(), it.value().toString());
        proc->setProcessEnvironment(env);
        proc->setWorkingDirectory(QDir::homePath());
        if (QFileInfo::exists("/usr/bin/setsid"))
            proc->start("/usr/bin/setsid", QStringList{command.first()} + command.mid(1));
        else
            proc->start(command.first(), command.mid(1));

        auto stopProc = [proc]() {
            if (proc->state() == QProcess::NotRunning) return;
            qint64 pid = proc->processId();
            if (!(pid > 0 && ::kill(-(pid_t)pid, SIGTERM) == 0))
                proc->terminate();
            QTimer::singleShot(2500, proc, [proc]() {
                if (proc->state() == QProcess::NotRunning) return;
                qint64 p = proc->processId();
                if (!(p > 0 && ::kill(-(pid_t)p, SIGKILL) == 0))
                    proc->kill();
            });
        };

        QTimer *wineTimer = nullptr;
        QFile *wineFile = nullptr;
        if (wine) {
            const QString wineLog = stateDir() + "/wine.log";
            QFile clear(wineLog);
            if (clear.open(QIODevice::WriteOnly | QIODevice::Truncate)) clear.close();
            wineFile = new QFile(wineLog, dlg);
            wineFile->setProperty("offset", 0);
            wineTimer = new QTimer(dlg);
            connect(wineTimer, &QTimer::timeout, dlg, [wineFile, appendText]() {
                if (!wineFile->isOpen() && !wineFile->open(QIODevice::ReadOnly)) return;
                qint64 offset = wineFile->property("offset").toLongLong();
                if (wineFile->size() <= offset) return;
                wineFile->seek(offset);
                QByteArray data = wineFile->readAll();
                wineFile->setProperty("offset", wineFile->pos());
                appendText(QString::fromUtf8(data));
            });
            wineTimer->start(400);
        }
        connect(proc, &QProcess::started, dlg, [status, outPath]() {
            status->setText("App is running. The debug log is also saved in " + outPath);
        });
        connect(proc, &QProcess::errorOccurred, dlg,
                [proc, status, appendText](QProcess::ProcessError err) {
                    if (err == QProcess::FailedToStart) {
                        QString msg = "Could not start the app: " + proc->errorString();
                        status->setText(msg);
                        appendText("\n" + msg + "\n");
                    }
                });
        connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), dlg,
                [status, appendText, wineTimer](int code, QProcess::ExitStatus) {
                    if (wineTimer) wineTimer->stop();
                    appendText(QString("\n=== app exit code: %1 ===\n").arg(code));
                    status->setText(QString("App closed (exit code %1). Log saved.").arg(code));
                });
        connect(stop, &QPushButton::clicked, dlg, [stopProc, status]() {
            status->setText("Stopping the app...");
            stopProc();
        });
        connect(close, &QPushButton::clicked, dlg, &QDialog::close);
        connect(dlg, &QDialog::finished, dlg, [stopProc]() { stopProc(); });
        dlg->show();
    }

    // ---- widgets and state ----
    QLineEdit *mSearch = nullptr;
    QListWidget *mNav = nullptr;
    QStackedWidget *mStack = nullptr;
    QPlainTextEdit *mLog = nullptr;
    bool mBusy = false;

    QString mSudoMode = "on";
    QLabel *mSudoStatus = nullptr;
    QRadioButton *mSudoAsk = nullptr;
    QRadioButton *mSudoNo = nullptr;
    QPushButton *mSudoApply = nullptr;

    QString mCurrentTheme = "saby-green";
    QLabel *mThemeStatus = nullptr;
    QRadioButton *mGreenRadio = nullptr;
    QRadioButton *mPinkRadio = nullptr;
    QPushButton *mThemeApply = nullptr;

    QString mCurrentRunner = "wine";
    QLabel *mRunnerStatus = nullptr;
    QRadioButton *mWineRadio = nullptr;
    QRadioButton *mSabyWineRadio = nullptr;
    QRadioButton *mCompatRadio = nullptr;
    QRadioButton *mProtonRadio = nullptr;
    QPushButton *mRunnerApply = nullptr;

    bool mAppsBusy = false;
    QLabel *mAppsStatus = nullptr;
    QLineEdit *mAppsSearch = nullptr;
    QComboBox *mAppsFilter = nullptr;
    QComboBox *mAppsSort = nullptr;
    QPushButton *mAppsRefresh = nullptr;
    QListWidget *mAppsList = nullptr;
    QList<InstalledApp> mInstalledApps;

    bool mExpertOn = false;
    QLabel *mExpertStatus = nullptr;
    QCheckBox *mExpertCheck = nullptr;
    QPushButton *mExpertApply = nullptr;
    QList<QWidget *> mExpertOnlyHints;
    QString mSwapMode = "none";
    QLabel *mSwapStatus = nullptr;
    QRadioButton *mSwapNone = nullptr;
    QRadioButton *mSwapFile = nullptr;
    QPushButton *mSwapApply = nullptr;

    QString mClickMode = "double";
    QLabel *mClickStatus = nullptr;
    QRadioButton *mDoubleRadio = nullptr;
    QRadioButton *mSingleRadio = nullptr;
    QPushButton *mClickApply = nullptr;

    QString mTouchCur;
    QLabel *mTouchStatus = nullptr;
    QCheckBox *mTouchTap = nullptr;
    QCheckBox *mTouchScroll = nullptr;
    QCheckBox *mTouchNatural = nullptr;
    QCheckBox *mTouchDwt = nullptr;
    QLabel *mTouchHint = nullptr;
    QPushButton *mTouchApply = nullptr;

    bool mFingerInstalled = false;
    bool mFingerHasReader = false;
    bool mFingerBusy = false;
    bool mFingerLoginCur = false;
    QStringList mFingerEnrolled;
    QLabel *mFingerStatus = nullptr;
    QLabel *mFingerReaderHint = nullptr;
    QPushButton *mFingerInstallBtn = nullptr;
    QComboBox *mFingerChoice = nullptr;
    QPushButton *mFingerAdd = nullptr;
    QListWidget *mFingerList = nullptr;
    QPushButton *mFingerRemove = nullptr;
    QPushButton *mFingerRemoveAll = nullptr;
    QCheckBox *mFingerLogin = nullptr;
    QLabel *mFingerLoginHint = nullptr;
    QPushButton *mFingerLoginApply = nullptr;

    bool mNetBusy = false;
    bool mNetScanning = false;
    bool mNetWifiHw = false;
    bool mNetWifiEnabled = false;
    bool mNetSupportOk = true;
    QString mNetSupportMissing;
    QLabel *mWifiStatus = nullptr;
    QCheckBox *mWifiEnable = nullptr;
    QPushButton *mWifiRefresh = nullptr;
    QListWidget *mWifiList = nullptr;
    QLabel *mWifiHint = nullptr;
    QLineEdit *mWifiPassword = nullptr;
    QCheckBox *mWifiShow = nullptr;
    QPushButton *mWifiConnect = nullptr;
    QPushButton *mWifiQr = nullptr;
    bool mMacRandomCur = false;
    bool mMacBusy = false;
    QCheckBox *mMacRandom = nullptr;
    QLabel *mMacStatus = nullptr;
    QPushButton *mMacApply = nullptr;
    QLabel *mNetSummary = nullptr;
    QLabel *mNetSupportStatus = nullptr;
    QPushButton *mNetSupportBtn = nullptr;
    bool mBluetoothBusy = false;
    bool mBluetoothScanning = false;
    bool mBluetoothOk = false;
    bool mBluetoothAdapter = false;
    bool mBluetoothDialog = false;
    bool mBluetoothDialogMissing = false;
    QString mBluetoothPowered = "unknown";
    QLabel *mBluetoothStatus = nullptr;
    QLabel *mBluetoothHint = nullptr;
    QPushButton *mBluetoothOpen = nullptr;
    QPushButton *mBluetoothInstall = nullptr;
    QPushButton *mBluetoothOn = nullptr;
    QPushButton *mBluetoothScan = nullptr;
    QListWidget *mBluetoothList = nullptr;
    QLabel *mBluetoothScanHint = nullptr;
    QPushButton *mBluetoothPair = nullptr;
    QPushButton *mBluetoothConnect = nullptr;
    QPushButton *mBluetoothDisconnect = nullptr;
    QPushButton *mBluetoothForget = nullptr;

    bool mUpdateLoginCur = true;
    bool mUpdateBootCur = true;
    bool mUpdateStartupCur = false;
    QLabel *mUpdateStatus = nullptr;
    QCheckBox *mUpdateLogin = nullptr;
    QCheckBox *mUpdateBoot = nullptr;
    QCheckBox *mUpdateStartup = nullptr;
    QPushButton *mUpdateApply = nullptr;

    QHash<QString, QLabel *> mAboutValues;

    bool mBootDebugCur = false;
    bool mBootDebugLive = false;
    QLabel *mBootDebugStatus = nullptr;
    QCheckBox *mBootDebugCheck = nullptr;
    QPushButton *mBootDebugApply = nullptr;
    QPushButton *mBootDebugView = nullptr;
    QPushButton *mAppDebugPick = nullptr;
};

int main(int argc, char **argv) {
    QStringList args;
    for (int i = 1; i < argc; ++i) args.append(QString::fromLocal8Bit(argv[i]));
    int themeIdx = args.indexOf("--theme");
    if (themeIdx >= 0 && themeIdx + 1 < args.size())
        qputenv("SABYOS_THEME", args.at(themeIdx + 1).toLocal8Bit());

    QApplication app(argc, argv);
    gTheme = Theme::load();
    QIcon::setThemeName(gTheme.iconTheme);
    app.setApplicationName("sabyOS Settings");
    app.setFont(QFont("Ubuntu", 10));
    SettingsWindow window;
    int pageIdx = args.indexOf("--page");
    if (pageIdx >= 0 && pageIdx + 1 < args.size()) {
        bool ok = false;
        int row = args.at(pageIdx + 1).toInt(&ok);
        if (ok) window.selectPage(row);
    }
    window.show();

    int shotIdx = args.indexOf("--screenshot");
    if (shotIdx >= 0) {
        QString shot = shotIdx + 1 < args.size() ? args.at(shotIdx + 1) : "/tmp/sabyos-settings.png";
        QTimer::singleShot(1400, &app, [&window, &app, shot]() {
            window.grab().save(shot);
            app.quit();
        });
    }
    return app.exec();
}

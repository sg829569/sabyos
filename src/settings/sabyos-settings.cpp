// sabyOS Settings - C++ / Qt5 Widgets (no Python)
//
// Windows 11 style layout: left sidebar with search and categories, right
// stacked pages. Pages: Accounts, Personalization, Apps, System, Mouse,
// Update & security, About, Log.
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
//
// Build: see build.sh in this folder.
// Test:  --screenshot FILE [--page N] [--theme saby-green|dex-pink]
#include <QtWidgets>
#include <QtGui>
#include <QtCore>

#include <functional>

#include <pwd.h>
#include <unistd.h>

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
QLineEdit#search {
    background: @field_bg; border: 1px solid @card_border; border-radius: 5px;
    padding: 7px 10px; color: @text; selection-background-color: @accent;
    selection-color: @accent_text;
}
QLineEdit#search:focus { border-color: @accent; }
QListWidget#nav { background: transparent; border: none; color: @text; outline: 0; }
QListWidget#nav::item { padding: 9px 10px; border-radius: 5px; margin: 1px 0; }
QListWidget#nav::item:hover { background: @item_hover; }
QListWidget#nav::item:selected { background: @item_selected; color: @item_selected_text; }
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
            return s.mid(14).trimmed().remove('"').remove('\'');
    }
    return QString();
}

static QString userName() {
    struct passwd *pw = getpwuid(getuid());
    if (pw && pw->pw_name) return QString::fromLocal8Bit(pw->pw_name);
    return qEnvironmentVariable("USER", "user");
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

static QString sudoPath() {
    for (const char *p : {"/usr/bin/sudo", "/bin/sudo"}) {
        QFileInfo fi(QString::fromLatin1(p));
        if (fi.exists() && fi.isExecutable()) return fi.absoluteFilePath();
    }
    return QStandardPaths::findExecutable("sudo");
}

static bool sudoNoPasswd() {
    static int cached = -1;
    if (cached >= 0) return cached == 1;
    QString sudo = sudoPath();
    if (sudo.isEmpty()) {
        cached = 0;
        return false;
    }
    QProcess p;
    p.start(sudo, {"-n", "true"});
    bool ok = p.waitForStarted(2000) && p.waitForFinished(4000) && p.exitCode() == 0;
    cached = ok ? 1 : 0;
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
            {"Personalization", "preferences-desktop-theme", QStyle::SP_DesktopIcon},
            {"Apps", "system-run", QStyle::SP_ComputerIcon},
            {"System", "preferences-system", QStyle::SP_DriveHDIcon},
            {"Mouse", "input-mouse", QStyle::SP_FileDialogDetailedView},
            {"Update & security", "system-software-update", QStyle::SP_BrowserReload},
            {"About", "help-about", QStyle::SP_MessageBoxInformation},
            {"Log", "text-x-generic", QStyle::SP_FileDialogListView},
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
        mStack->addWidget(buildPersonalizationPage());
        mStack->addWidget(buildAppsPage());
        mStack->addWidget(buildSystemPage());
        mStack->addWidget(buildMousePage());
        mStack->addWidget(buildUpdatePage());
        mStack->addWidget(buildAboutPage());
        mStack->addWidget(buildLogPage());

        connect(mNav, &QListWidget::currentRowChanged, this, [this](int row) {
            if (row < 0) return;
            mStack->setCurrentIndex(row);
            if (row == 6) updateAbout();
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
        refreshSwap();
        refreshClickMode();
        refreshUpdate();
        updateAbout();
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
        body->addWidget(hintLabel("Sudo password changes apply to installed sabyOS. On the live USB the live "
                                  "user already has password-free admin rights."));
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
        startCommand(cmd, stdinData, [this](int code, const QString &out) {
            mBusy = false;
            if (!out.isEmpty()) appendLog(out);
            appendLog(code == 0 ? "Setting saved." : "The change was not applied.");
            refreshSudo();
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

    // ---- Apps: Windows runner ----
    QWidget *buildAppsPage() {
        QVBoxLayout *body = nullptr;
        QWidget *page = makePage("Apps", "Run Windows apps with", body);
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

    // ---- System: swap memory ----
    QWidget *buildSystemPage() {
        QVBoxLayout *body = nullptr;
        QWidget *page = makePage("System", "Swap memory (4 GB PCs and games)", body);
        QVBoxLayout *cl = nullptr;
        QFrame *card = makeCard("Swap memory (4 GB PCs and games)", cl);
        mSwapStatus = statusLabel("Current setting: No swap");
        cl->addWidget(mSwapStatus);
        mSwapNone = new QRadioButton("No swap (uses no RAM and no disk)");
        mSwapFile = new QRadioButton("Swap file on disk (2 GB; uses storage only, not RAM)");
        mSwapNone->setToolTip("No zram and no swap file. RAM stays free for Windows apps, games and Firefox.");
        mSwapFile->setToolTip("Creates /swapfile on the installed disk. It uses disk space, not RAM swap.");
        cl->addWidget(mSwapNone);
        cl->addWidget(mSwapFile);
        cl->addWidget(hintLabel(
            "sabyOS does not use zram swap in RAM. Installed PCs with 4 GB RAM or less use a 2 GB disk swap file "
            "by default so games have a safety buffer. It needs free disk space. The live USB runs from RAM, so "
            "disk swap is only available after sabyOS is installed."));
        cl->addSpacing(4);
        mSwapApply = new QPushButton("Apply");
        mSwapApply->setEnabled(false);
        cl->addLayout(applyRow(mSwapApply));
        body->addWidget(card);
        body->addStretch(1);
        connect(mSwapNone, &QRadioButton::toggled, this, [this](bool) { swapSelectionChanged(); });
        connect(mSwapFile, &QRadioButton::toggled, this, [this](bool) { swapSelectionChanged(); });
        connect(mSwapApply, &QPushButton::clicked, this, [this] { applySwap(); });
        return page;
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
        QString label = want == "file" ? "Swap file on disk (2 GB)" : "No swap";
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

    // ---- Mouse: desktop click mode ----
    QWidget *buildMousePage() {
        QVBoxLayout *body = nullptr;
        QWidget *page = makePage("Mouse", "Open apps and icons on the desktop", body);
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
        body->addStretch(1);
        connect(mDoubleRadio, &QRadioButton::toggled, this, [this](bool) { clickSelectionChanged(); });
        connect(mSingleRadio, &QRadioButton::toggled, this, [this](bool) { clickSelectionChanged(); });
        connect(mClickApply, &QPushButton::clicked, this, [this] { applyClickMode(); });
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
        if (version.isEmpty()) version = "1.6.0.7";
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
            "  sabyos-click-mode double        sabyos-click-mode single"));
        return page;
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

    bool mUpdateLoginCur = true;
    bool mUpdateBootCur = true;
    bool mUpdateStartupCur = false;
    QLabel *mUpdateStatus = nullptr;
    QCheckBox *mUpdateLogin = nullptr;
    QCheckBox *mUpdateBoot = nullptr;
    QCheckBox *mUpdateStartup = nullptr;
    QPushButton *mUpdateApply = nullptr;

    QHash<QString, QLabel *> mAboutValues;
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

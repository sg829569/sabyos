// sabyOS Update app - C++ / Qt5 Widgets (no Python)
//
// Themed window for update channels, updates and rollback. It uses the same
// sabyos-update engine as the command line.
#include <QtWidgets>
#include <QtGui>
#include <QtCore>
#include <functional>
#include <optional>
#include <pwd.h>
#include <unistd.h>

// ---------------------------------------------------------------------------
// Theme palette (same values as sabyos_theme.py / sabyos-settings)
// ---------------------------------------------------------------------------
struct Theme {
    QString id;
    QHash<QString, QString> c;

    static QString root() {
        QString r = QString::fromLocal8Bit(qgetenv("SABYOS_ROOT")).trimmed();
        while (r.endsWith('/')) r.chop(1);
        return r;
    }
    static QString normalize(QString v) {
        v = v.trimmed().toLower().replace('_', '-');
        if (v == "green" || v == "sabyos" || v == "saby" || v == "default" ||
            v == "saby-dark-green") return "saby-green";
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
            {"selection_bg", "#174a33"}, {"err_border", "#ff6b7a"},
            {"border_danger", "#6b3a3a"}, {"item_selected_text", "#ffffff"},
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
            {"selection_bg", "#6b1b4a"}, {"err_border", "#ff5c7a"},
            {"border_danger", "#7e2f5f"}, {"item_selected_text", "#fff0f8"},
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
        t.c = (t.id == "dex-pink") ? pink() : green();
        return t;
    }
    QString qss(QString tpl) const {
        static const QRegularExpression rx(" @([a-z_0-9]+)");
        Q_UNUSED(rx);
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

static QString iconPath(const QString &name, int size) {
    const QStringList sizes = {QString::number(size), "256", "128", "64", "48", "32", "24", "16"};
    for (const QString &s : sizes) {
        const QString p = QStringLiteral("/usr/share/icons/hicolor/%1x%1/apps/%2.png").arg(s, name);
        if (QFileInfo::exists(p)) return p;
    }
    return QString();
}

static QString updateBin() {
    const QString b = QString::fromLocal8Bit(qgetenv("SABYOS_UPDATE_BIN")).trimmed();
    return b.isEmpty() ? QStringLiteral("/usr/local/bin/sabyos-update") : b;
}

static QString formatBytes(qint64 num) {
    if (num < 0) num = 0;
    if (num >= 1024LL * 1024 * 1024)
        return QString::number(num / double(1024LL * 1024 * 1024), 'f', 1) + " GB";
    if (num >= 1024LL * 1024)
        return QString::number(num / double(1024LL * 1024), 'f', 1) + " MB";
    if (num >= 1024) return QString::number(num / double(1024), 'f', 1) + " KB";
    return QString::number(num) + " B";
}

static bool isExecFile(const QString &p) {
    QFileInfo fi(p);
    return fi.exists() && fi.isFile() && fi.isExecutable();
}

static QString sudoNoPasswd() {
    QStringList paths = QStringList{"/usr/bin/sudo", "/bin/sudo"};
    QString sudo;
    for (const QString &p : paths) {
        if (!isExecFile(p)) continue;
        QProcess t;
        t.start(p, QStringList{"-n", "true"});
        if (t.waitForStarted(3000) && t.waitForFinished(5000) &&
            t.exitStatus() == QProcess::NormalExit && t.exitCode() == 0)
            return p;
        return QString();
    }
    sudo = QStandardPaths::findExecutable("sudo");
    if (!sudo.isEmpty()) {
        QProcess t;
        t.start(sudo, QStringList{"-n", "true"});
        if (t.waitForStarted(3000) && t.waitForFinished(5000) &&
            t.exitStatus() == QProcess::NormalExit && t.exitCode() == 0)
            return sudo;
    }
    return QString();
}

static QString sudoPath() {
    for (const QString &p : QStringList{"/usr/bin/sudo", "/bin/sudo"})
        if (isExecFile(p)) return p;
    return QStandardPaths::findExecutable("sudo");
}

static const char *STYLE = R"QSS(
* { font-family: "Ubuntu", sans-serif; font-size: 10pt; }
QMainWindow, QWidget#root { background: @bg; color: @text; }
QFrame#header {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:0,
        stop:0 @bg_header1, stop:0.55 @bg_header2, stop:1 @bg_header3);
    border-bottom: 1px solid @accent;
}
QLabel#title { font-size: 21pt; font-weight: 600; color: @text_bright; }
QLabel#subtitle { color: @text_sub; font-size: 10pt; }
QLabel#versionChip {
    background: @bg; color: @good; border: 1px solid @accent;
    border-radius: 12px; padding: 5px 12px; font-weight: 600;
}
QFrame#card {
    background: @bg_card; border: 1px solid @border; border-radius: 6px;
}
QLabel#cardTitle { font-size: 12pt; font-weight: 600; color: @text_card_title; }
QLabel#muted { color: @text_muted; }
QLabel#bigStatus { font-size: 14pt; font-weight: 600; color: @good; }
QComboBox, QLineEdit {
    background: @button_bg; color: @text; border: 1px solid @border_soft;
    border-radius: 4px; padding: 7px 9px;
}
QComboBox:focus, QLineEdit:focus { border-color: @accent; }
QComboBox::drop-down { border: none; width: 24px; }
QComboBox QAbstractItemView {
    background: @button_bg; color: @text; border: 1px solid @accent;
    selection-background-color: @selection_bg; outline: none;
}
QPushButton {
    background: @button_bg; color: @text; border: 1px solid @border_soft;
    border-radius: 4px; padding: 8px 16px;
}
QPushButton:hover { background: @button_hover_bg; border-color: @accent; }
QPushButton:pressed { background: @selection_bg; }
QPushButton#primary {
    background: @accent; color: @accent_text; border: 1px solid @accent;
    font-weight: 600;
}
QPushButton#primary:hover { background: @accent_hover; }
QPushButton#danger { border-color: @border_danger; color: @err; }
QPushButton#danger:hover { background: @bg_card_hover; border-color: @err_border; }
QPushButton:disabled { color: @text_disabled; background: @bg_log; border-color: @border_disabled; }
QTextEdit, QPlainTextEdit {
    background: @bg_log; color: @text_log; border: 1px solid @border;
    border-radius: 4px; selection-background-color: @accent;
    selection-color: @accent_text;
}
QProgressBar {
    background: @bg_log; border: 1px solid @border_soft; border-radius: 4px;
    text-align: center; height: 18px; color: @text;
}
QProgressBar::chunk { background: @accent; border-radius: 3px; }
QScrollBar:vertical { background: @bg; width: 10px; }
QScrollBar::handle:vertical { background: @border_soft; border-radius: 4px; min-height: 24px; }
QScrollBar::handle:vertical:hover { background: @accent; }
QScrollBar::add-line, QScrollBar::sub-line { height: 0; width: 0; }
)QSS";

static QString channelHelp(const QString &ch) {
    if (ch == "beta")
        return "Hotfixes and test updates first, before they reach stable.";
    return "Tested releases for normal use. Recommended for every PC.";
}

class UpdateWindow : public QMainWindow {
public:
    UpdateWindow() {
        setWindowTitle("sabyOS Update");
        resize(820, 730);
        setMinimumSize(700, 620);
        const QString icon = iconPath("sabyos", 256);
        if (!icon.isEmpty()) setWindowIcon(QIcon(icon));
        setStyleSheet(gTheme.qss(QString::fromLatin1(STYLE)));
        buildUi();
        refreshState();
    }

    void screenshot(const QString &file) {
        grab().save(file);
    }

private:
    QJsonObject mInfo;
    QJsonArray mHistory;
    qint64 mBackupBytes = 0;
    bool mBusy = false;
    bool mCommandActive = false;
    std::function<void(int)> mPendingCallback;
    QProcess *mRefreshProc = nullptr;
    std::function<void(const QJsonObject &, const QString &)> mRefreshHandler;
    QTimer *mRefreshTimer = nullptr;
    QString mShownResultTs;
    QLabel *mVersionChip = nullptr;
    QComboBox *mChannelCombo = nullptr;
    QPushButton *mSaveChannel = nullptr;
    QLabel *mChannelHelp = nullptr;
    QLabel *mStatus = nullptr;
    QPlainTextEdit *mNotes = nullptr;
    QProgressBar *mProgress = nullptr;
    QPushButton *mCheckBtn = nullptr;
    QPushButton *mInstallBtn = nullptr;
    QPushButton *mFullBtn = nullptr;
    QComboBox *mRollbackCombo = nullptr;
    QPushButton *mRollbackBtn = nullptr;
    QPushButton *mDeleteBtn = nullptr;
    QLabel *mOldVersions = nullptr;
    QPlainTextEdit *mLog = nullptr;

    void buildUi() {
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
        const QString logoSrc = iconPath("sabyos", 64);
        if (!logoSrc.isEmpty())
            logo->setPixmap(QPixmap(logoSrc).scaled(46, 46, Qt::KeepAspectRatio,
                                                    Qt::SmoothTransformation));
        hl->addWidget(logo);
        auto *titles = new QVBoxLayout();
        titles->setSpacing(0);
        auto *t = new QLabel("sabyOS Update");
        t->setObjectName("title");
        titles->addWidget(t);
        auto *s = new QLabel("Updates, channels and rollback");
        s->setObjectName("subtitle");
        titles->addWidget(s);
        hl->addLayout(titles);
        hl->addStretch(1);
        mVersionChip = new QLabel("sabyOS");
        mVersionChip->setObjectName("versionChip");
        hl->addWidget(mVersionChip);
        outer->addWidget(header);

        auto *body = new QVBoxLayout();
        body->setContentsMargins(20, 16, 20, 16);
        body->setSpacing(12);
        outer->addLayout(body, 1);

        // Channel card.
        auto *channelCard = new QFrame();
        channelCard->setObjectName("card");
        auto *cl = new QVBoxLayout(channelCard);
        cl->setContentsMargins(16, 12, 16, 12);
        cl->setSpacing(6);
        auto *row = new QHBoxLayout();
        auto *ct = new QLabel("Update channel");
        ct->setObjectName("cardTitle");
        row->addWidget(ct);
        row->addStretch(1);
        mChannelCombo = new QComboBox();
        mChannelCombo->addItem("Stable - normal releases", "stable");
        mChannelCombo->addItem("Beta - hotfixes and testing", "beta");
        mChannelCombo->setMinimumWidth(240);
        row->addWidget(mChannelCombo);
        mSaveChannel = new QPushButton("Save channel");
        row->addWidget(mSaveChannel);
        cl->addLayout(row);
        mChannelHelp = new QLabel(channelHelp("stable"));
        mChannelHelp->setObjectName("muted");
        mChannelHelp->setWordWrap(true);
        cl->addWidget(mChannelHelp);
        connect(mChannelCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
                this, [this](int) {
                    mChannelHelp->setText(channelHelp(mChannelCombo->currentData().toString()));
                });
        connect(mSaveChannel, &QPushButton::clicked, this, [this] { saveChannel(); });
        body->addWidget(channelCard);

        // Update card.
        auto *updateCard = new QFrame();
        updateCard->setObjectName("card");
        auto *ul = new QVBoxLayout(updateCard);
        ul->setContentsMargins(16, 12, 16, 12);
        ul->setSpacing(8);
        mStatus = new QLabel("Checking for updates...");
        mStatus->setObjectName("bigStatus");
        mStatus->setWordWrap(true);
        ul->addWidget(mStatus);
        mNotes = new QPlainTextEdit();
        mNotes->setReadOnly(true);
        mNotes->setMinimumHeight(120);
        ul->addWidget(mNotes);
        mProgress = new QProgressBar();
        mProgress->setRange(0, 0);
        mProgress->setVisible(false);
        ul->addWidget(mProgress);
        auto *btnRow = new QHBoxLayout();
        mCheckBtn = new QPushButton("Check for updates");
        mCheckBtn->setToolTip("Refresh the update status from the server now");
        btnRow->addWidget(mCheckBtn);
        mInstallBtn = new QPushButton("Install update");
        mInstallBtn->setObjectName("primary");
        mInstallBtn->setEnabled(false);
        btnRow->addWidget(mInstallBtn);
        btnRow->addStretch(1);
        mFullBtn = new QPushButton("System packages (Debian)...");
        btnRow->addWidget(mFullBtn);
        ul->addLayout(btnRow);
        connect(mCheckBtn, &QPushButton::clicked, this, [this] { checkUpdates(); });
        connect(mInstallBtn, &QPushButton::clicked, this, [this] { installUpdate(); });
        connect(mFullBtn, &QPushButton::clicked, this, [this] { systemPackages(); });
        body->addWidget(updateCard);

        // Rollback card.
        auto *rollbackCard = new QFrame();
        rollbackCard->setObjectName("card");
        auto *rl = new QVBoxLayout(rollbackCard);
        rl->setContentsMargins(16, 12, 16, 12);
        rl->setSpacing(6);
        auto *rt = new QLabel("Uninstall last update (rollback)");
        rt->setObjectName("cardTitle");
        rl->addWidget(rt);
        auto *rrow = new QHBoxLayout();
        mRollbackCombo = new QComboBox();
        mRollbackCombo->setMinimumWidth(260);
        rrow->addWidget(mRollbackCombo, 1);
        mRollbackBtn = new QPushButton("Uninstall last update");
        mRollbackBtn->setObjectName("danger");
        rrow->addWidget(mRollbackBtn);
        mDeleteBtn = new QPushButton("Delete old versions");
        mDeleteBtn->setObjectName("danger");
        mDeleteBtn->setToolTip("Delete saved old system files to free disk space. "
                               "Rollback will not be possible after this.");
        rrow->addWidget(mDeleteBtn);
        rl->addLayout(rrow);
        mOldVersions = new QLabel("Saved old versions: none");
        mOldVersions->setObjectName("muted");
        rl->addWidget(mOldVersions);
        auto *note = new QLabel(
            "Uninstall last update puts back the system files from before your "
            "last sabyOS update and removes files and empty folders that the "
            "update added and the old version does not need. Your personal files, "
            "apps, settings and important system files are not removed. "
            "Saved old versions use disk space; Delete old versions frees it.");
        note->setObjectName("muted");
        note->setWordWrap(true);
        rl->addWidget(note);
        connect(mRollbackBtn, &QPushButton::clicked, this, [this] { rollback(); });
        connect(mDeleteBtn, &QPushButton::clicked, this, [this] { deleteOldVersions(); });
        body->addWidget(rollbackCard);

        auto *logTitle = new QLabel("Activity");
        logTitle->setObjectName("muted");
        body->addWidget(logTitle);
        mLog = new QPlainTextEdit();
        mLog->setReadOnly(true);
        mLog->setMaximumHeight(130);
        body->addWidget(mLog);
    }

    void appendLog(const QString &textIn) {
        const QString text = textIn.trimmed();
        if (text.isEmpty()) return;
        mLog->appendPlainText(text);
        mLog->verticalScrollBar()->setValue(mLog->verticalScrollBar()->maximum());
    }

    void runPrivileged(const QStringList &extra, const QString &label,
                       std::function<void(int)> callback) {
        const QString sudo = sudoNoPasswd();
        if (!sudo.isEmpty()) {
            QStringList args{sudo, "-n", updateBin()};
            args += extra;
            runCommand(args, label, callback);
            return;
        }
        const QString sudo2 = sudoPath();
        if (sudo2.isEmpty()) {
            appendLog("sudo is not installed. Run: sabyos-user-mode root");
            return;
        }
        QString user;
        struct passwd *pw = ::getpwuid(::getuid());
        if (pw && pw->pw_name) user = QString::fromLocal8Bit(pw->pw_name);
        if (user.isEmpty()) user = QString::fromLocal8Bit(qgetenv("USER"));
        if (user.isEmpty()) user = "your user";
        bool ok = false;
        const QString password = QInputDialog::getText(
            this, "Administrator password",
            QStringLiteral("Enter the password for %1\nso sabyOS can install updates:").arg(user),
            QLineEdit::Password, QString(), &ok);
        if (!ok) {
            appendLog("Cancelled. No changes were made.");
            return;
        }
        if (password.isEmpty()) {
            appendLog("No password was entered. Click the button again.");
            return;
        }
        QStringList args{sudo2, "-S", "-p", "", updateBin()};
        args += extra;
        runCommand(args, label, callback, password + "\n");
    }

    void runCommand(const QStringList &args, const QString &label,
                    std::function<void(int)> callback, const QString &stdinData = QString()) {
        Q_UNUSED(label);
        if (mBusy || args.isEmpty()) return;
        mBusy = true;
        mCommandActive = true;
        setControls(false);
        mProgress->setVisible(true);
        appendLog("$ " + args.join(' '));
        mPendingCallback = callback;
        auto *proc = new QProcess(this);
        proc->setProcessChannelMode(QProcess::MergedChannels);
        connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                this, [this, proc](int code, QProcess::ExitStatus) {
                    if (!mCommandActive) return;
                    appendLog(QString::fromUtf8(proc->readAllStandardOutput()));
                    proc->deleteLater();
                    finishCommand(code);
                });
        connect(proc, &QProcess::errorOccurred, this, [this, proc](QProcess::ProcessError err) {
            if (err != QProcess::FailedToStart || !mCommandActive) return;
            appendLog("Could not start: " + proc->program());
            proc->deleteLater();
            finishCommand(-1);
        });
        proc->start(args.first(), args.mid(1));
        if (!stdinData.isEmpty()) {
            if (proc->waitForStarted(2000)) {
                proc->write(stdinData.toUtf8());
                proc->closeWriteChannel();
            }
        }
    }

    void finishCommand(int code) {
        mCommandActive = false;
        mBusy = false;
        mProgress->setVisible(false);
        setControls(true);
        auto cb = mPendingCallback;
        mPendingCallback = nullptr;
        if (cb) cb(code);
    }

    bool isRepair() const {
        return mInfo.value("status").toString() == "repair_available";
    }

    QString buttonMode() const {
        const QJsonObject pending = mInfo.value("pending").toObject();
        const QString status = mInfo.value("status").toString();
        const bool available = mInfo.value("available").toBool() &&
                               (status == "update_available" || status == "repair_available");
        if (!pending.isEmpty()) return "restart";
        if (available) return mInfo.value("staged_updater").toBool() ? "download" : "install";
        return "none";
    }

    void setControls(bool enabled) {
        const QString mode = buttonMode();
        const bool repair = isRepair();
        mCheckBtn->setEnabled(enabled);
        mInstallBtn->setEnabled(enabled && mode != "none");
        if (mode == "restart") mInstallBtn->setText("Restart and install");
        else if (mode == "download") mInstallBtn->setText(repair ? "Download repair" : "Download update");
        else if (mode == "install") mInstallBtn->setText(repair ? "Install repair" : "Install update");
        else mInstallBtn->setText("Up to date");
        mRollbackBtn->setEnabled(enabled && !mRollbackCombo->currentData().toString().isEmpty());
        mDeleteBtn->setEnabled(enabled && !mHistory.isEmpty());
        mSaveChannel->setEnabled(enabled);
        mFullBtn->setEnabled(enabled);
        mChannelCombo->setEnabled(enabled);
        mRollbackCombo->setEnabled(enabled);
    }

    void refreshState() {
        if (mBusy) return;
        mBusy = true;
        setControls(false);
        mStatus->setText("Checking for updates...");
        mProgress->setVisible(true);
        mNotes->setPlainText("Checking the update server...");
        startCapture({updateBin(), "--history", "--json"},
                     [this](const QJsonObject &d, const QString &e) { gotHistory(d, e); });
    }

    void startCapture(const QStringList &args,
                      std::function<void(const QJsonObject &, const QString &)> callback) {
        mRefreshHandler = callback;
        auto *proc = new QProcess(this);
        mRefreshProc = proc;
        proc->setProcessChannelMode(QProcess::MergedChannels);
        connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                this, [this, proc](int code, QProcess::ExitStatus) {
                    if (mRefreshProc != proc) return;
                    const QString output = QString::fromUtf8(proc->readAllStandardOutput());
                    QString err;
                    if (code != 0 && output.trimmed().isEmpty())
                        err = QStringLiteral("The update helper stopped with code %1.").arg(code);
                    captureDeliver(output, err, code);
                });
        connect(proc, &QProcess::errorOccurred, this, [this, proc](QProcess::ProcessError err) {
            if (mRefreshProc != proc) return;
            if (err != QProcess::FailedToStart) return;
            captureDeliver(std::nullopt, "Could not start the update helper.", 0);
        });
        proc->start(args.first(), args.mid(1));
        if (!mRefreshTimer) {
            mRefreshTimer = new QTimer(this);
            mRefreshTimer->setSingleShot(true);
            connect(mRefreshTimer, &QTimer::timeout, this, [this] {
                if (mRefreshProc && mRefreshProc->state() != QProcess::NotRunning)
                    mRefreshProc->kill();
            });
        }
        mRefreshTimer->start(45000);
    }

    void captureDeliver(const std::optional<QString> &output, const QString &err, int code) {
        Q_UNUSED(code);
        QProcess *proc = mRefreshProc;
        mRefreshProc = nullptr;
        if (mRefreshTimer) mRefreshTimer->stop();
        if (proc) proc->deleteLater();
        auto callback = mRefreshHandler;
        mRefreshHandler = nullptr;
        if (!callback) return;
        QJsonObject data;
        if (output.has_value()) {
            const QString text = output->trimmed();
            if (text.isEmpty()) {
                if (!err.isEmpty()) {
                    data.insert("ok", false);
                    data.insert("error", err);
                }
            } else {
                QJsonParseError pe;
                const QJsonDocument doc = QJsonDocument::fromJson(text.toUtf8(), &pe);
                if (pe.error == QJsonParseError::NoError && doc.isObject())
                    data = doc.object();
                else {
                    data.insert("ok", false);
                    data.insert("error", text);
                }
                if (data.isEmpty() && !err.isEmpty()) {
                    data.insert("ok", false);
                    data.insert("error", err);
                }
            }
        } else {
            data.insert("ok", false);
            data.insert("error", err.isEmpty() ? "The check failed." : err);
        }
        callback(data, err);
    }

    void finishRefresh() {
        mBusy = false;
        mProgress->setVisible(false);
        setControls(true);
    }

    void gotHistory(const QJsonObject &dataIn, const QString &err) {
        QJsonObject data = dataIn;
        if (data.isEmpty()) data.insert("history", QJsonArray());
        mHistory = data.value("history").toArray();
        mBackupBytes = qint64(data.value("backup_bytes").toDouble());
        mRollbackCombo->clear();
        QStringList seen;
        for (int i = mHistory.size() - 1; i >= 0; --i) {
            const QJsonObject r = mHistory.at(i).toObject();
            const QString fromV = r.value("from_version").toString();
            const QString toV = r.value("to_version").toString();
            if (!fromV.isEmpty() && fromV != toV && !seen.contains(fromV)) {
                seen.append(fromV);
                mRollbackCombo->addItem(QStringLiteral("%1  (undo %2)").arg(fromV, toV), fromV);
            }
        }
        if (seen.isEmpty()) {
            mRollbackCombo->addItem("No rollback snapshot saved yet", "");
            mRollbackBtn->setEnabled(false);
        }
        if (!mHistory.isEmpty()) {
            if (mBackupBytes)
                mOldVersions->setText(QStringLiteral("Saved old versions: %1  (%2)")
                                          .arg(mHistory.size()).arg(formatBytes(mBackupBytes)));
            else
                mOldVersions->setText(QStringLiteral("Saved old versions: %1").arg(mHistory.size()));
        } else {
            mOldVersions->setText("Saved old versions: none");
            mDeleteBtn->setEnabled(false);
        }
        Q_UNUSED(err);
        startCapture({updateBin(), "--check", "--json"},
                     [this](const QJsonObject &d, const QString &e) { gotCheck(d, e); });
    }

    void gotCheck(const QJsonObject &data, const QString &err) {
        Q_UNUSED(err);
        if (data.isEmpty() || !data.value("ok").toBool()) {
            QString msg = data.value("error").toString();
            if (msg.isEmpty()) msg = "Cannot check for updates.";
            mInfo = QJsonObject();
            mInfo.insert("ok", false);
            mStatus->setText("Could not check for updates");
            mNotes->setPlainText(msg);
            finishRefresh();
            return;
        }
        mInfo = data;
        const QString installed = data.value("installed").toString("?");
        const QString channel = data.value("channel").toString("stable");
        const QString latest = data.value("latest").toString("?");
        mVersionChip->setText(QStringLiteral("sabyOS %1  \u2022  %2 channel").arg(installed, channel));
        const int idx = mChannelCombo->findData(channel);
        if (idx >= 0 && mChannelCombo->currentIndex() != idx) {
            mChannelCombo->blockSignals(true);
            mChannelCombo->setCurrentIndex(idx);
            mChannelCombo->blockSignals(false);
            mChannelHelp->setText(channelHelp(channel));
        }
        const QJsonValue lastResult = data.value("last_result");
        if (lastResult.isObject()) {
            const QJsonObject lr = lastResult.toObject();
            const QString ts = lr.value("timestamp").toString();
            if (ts != mShownResultTs) {
                mShownResultTs = ts;
                if (lr.value("ok").toBool()) {
                    QString v = lr.value("installed").toString();
                    if (v.isEmpty()) v = lr.value("version").toString("?");
                    appendLog(QStringLiteral("Last restart install: sabyOS %1 installed in the updater screen.").arg(v));
                } else {
                    QString e = lr.value("error").toString();
                    if (e.isEmpty()) e = "unknown error";
                    appendLog(QStringLiteral("Last restart install did not finish: %1").arg(e));
                }
            }
        }
        const QJsonObject pending = data.value("pending").toObject();
        const bool staged = data.value("staged_updater").toBool();
        const QString status = data.value("status").toString();
        const bool repair = status == "repair_available";
        const bool available = data.value("available").toBool() &&
                               (status == "update_available" || repair);
        const QString notes = data.value("notes").toString();
        QStringList missed;
        for (const QJsonValue &v : data.value("missed_versions").toArray())
            missed << v.toString();
        QStringList fixes;
        for (const QJsonValue &v : data.value("repair_fixes").toArray())
            fixes << v.toString();
        QString text;
        if (!pending.isEmpty()) {
            QString pver = pending.value("version").toString();
            if (pver.isEmpty()) pver = latest;
            const bool prepair = pending.value("repair").toBool() ||
                                 (status == "repair_available");
            if (prepair) {
                mStatus->setText(QStringLiteral("Repair for sabyOS %1 is downloaded and ready to install.").arg(pver));
                text = "Click Restart and install. sabyOS will restart, show the small updater "
                       "screen before the login screen, install the missing files from old "
                       "updates and old update fixes, then restart again.\n\n" + notes;
            } else {
                mStatus->setText(QStringLiteral("sabyOS %1 is downloaded and ready to install (you have %2).").arg(pver, installed));
                text = "Click Restart and install. sabyOS will restart, show the small updater "
                       "screen before the login screen, install the downloaded update, then "
                       "restart again. Your old files are saved for rollback.\n\n" + notes;
            }
        } else if (repair) {
            QStringList reasons;
            const int missingFiles = data.value("repair_files").toInt();
            if (missingFiles > 0)
                reasons << QStringLiteral("%1 files from old updates are missing").arg(missingFiles);
            if (!fixes.isEmpty())
                reasons << QStringLiteral("old update fixes are not applied: %1").arg(fixes.join(", "));
            const QString why = reasons.isEmpty() ? QStringLiteral("some old update files are missing")
                                                  : reasons.join("; ");
            if (staged) {
                mStatus->setText(QStringLiteral("Old update repair for sabyOS %1 is ready to download.").arg(installed));
                text = "Click Download repair. When the download finishes, click Restart and "
                       "install. sabyOS then installs the missing files from old updates and "
                       "the old update fixes. Existing files and your settings are kept.\n\n" + why;
            } else {
                mStatus->setText(QStringLiteral("Old update repair for sabyOS %1 is ready to install.").arg(installed));
                text = "Click Install repair. sabyOS installs the missing files from old updates "
                       "and the old update fixes. Existing files and your settings are kept.\n\n" + why;
            }
        } else if (available) {
            QString extra;
            if (!missed.isEmpty())
                extra = QStringLiteral("Old updates that were not installed: %1. They are included "
                                       "in sabyOS %2 and are installed with it.\n\n")
                            .arg(missed.join(", "), latest);
            if (staged) {
                mStatus->setText(QStringLiteral("Update sabyOS %1 is ready to download (you have %2).").arg(latest, installed));
                text = extra + "Click Download update. When the download finishes, click Restart and "
                       "install. sabyOS then installs it in a small updater screen before the "
                       "login screen, like a system update.\n\n" +
                       (notes.isEmpty() ? QStringLiteral("A new update is available.") : notes);
            } else {
                mStatus->setText(QStringLiteral("Update sabyOS %1 is ready to install (you have %2).").arg(latest, installed));
                text = extra + (notes.isEmpty() ? QStringLiteral("A new update is available.") : notes);
            }
        } else {
            if (status == "newer_than_channel") {
                mStatus->setText(QStringLiteral("You have sabyOS %1. It is newer than the %2 channel (%3). No update needed.")
                                     .arg(installed, channel, latest));
            } else {
                mStatus->setText(QStringLiteral("You are on the latest version: sabyOS %1 (%2 channel).")
                                     .arg(installed, channel));
            }
            text = "No update is needed. You already have the newest version on this channel. "
                   "All files and fixes from old updates are installed.";
            if (!notes.isEmpty()) text += "\n\nLatest release notes:\n" + notes;
        }
        QStringList meta;
        meta << QStringLiteral("Installed: %1").arg(installed)
             << QStringLiteral("Latest: %1").arg(latest);
        if (!data.value("released").toString().isEmpty())
            meta << "Released: " + data.value("released").toString();
        if (!data.value("codename").toString().isEmpty())
            meta << "Codename: " + data.value("codename").toString();
        if (repair && data.value("repair_files").toInt() > 0)
            meta << QStringLiteral("Files from old updates missing: %1").arg(data.value("repair_files").toInt());
        if (!missed.isEmpty())
            meta << "Old updates not installed: " + missed.join(", ");
        if (available && data.value("files").toInt() > 0)
            meta << QStringLiteral("Files in this update: %1").arg(data.value("files").toInt());
        QStringList all = meta;
        all << "";
        all << text;
        mNotes->setPlainText(all.join('\n').trimmed());
        finishRefresh();
    }

    void checkUpdates() {
        if (mBusy) return;
        refreshState();
    }

    void saveChannel() {
        const QString channel = mChannelCombo->currentData().toString();
        runPrivileged({"--set-channel", channel.isEmpty() ? QStringLiteral("stable") : channel},
                      "set channel", [this](int code) {
            if (code == 0) refreshState();
            else appendLog("Channel was not changed.");
        });
    }

    void installUpdate() {
        const QString mode = buttonMode();
        if (mode == "none") {
            appendLog("No update is needed. You are on the latest version.");
            return;
        }
        const QString channel = mInfo.value("channel").toString("stable");
        QString latest = mInfo.value("latest").toString("new version");
        const QString installed = mInfo.value("installed").toString("?");
        const bool repair = isRepair();
        if (mode == "restart") {
            const QJsonObject pending = mInfo.value("pending").toObject();
            QString pver = pending.value("version").toString();
            if (pver.isEmpty()) pver = latest;
            const auto answer = QMessageBox::question(
                this, "Restart and install",
                QStringLiteral("Install sabyOS %1 now?\n\n"
                               "sabyOS will restart. Before the login screen, the small updater "
                               "screen installs the downloaded update, then sabyOS restarts again.\n"
                               "The old files are saved so you can roll back.").arg(pver),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
            if (answer != QMessageBox::Yes) return;
            runPrivileged({"--restart"}, "restart and install", [this](int code) {
                if (code == 0) {
                    appendLog("Restart requested. The update installs before the login screen.");
                    return;
                }
                appendLog("Restart was not started.");
                refreshState();
            });
            return;
        }
        if (mode == "download") {
            const auto answer = QMessageBox::question(
                this, repair ? "Download old update repair" : "Download sabyOS update",
                repair ? QStringLiteral("Download the old update repair for sabyOS %1 now?\n\n"
                                        "The repair is checked and saved first. It is installed after "
                                        "you click Restart and install. Existing files and your "
                                        "settings are kept.").arg(installed)
                       : QStringLiteral("Download sabyOS %1 from the %2 channel now?\nYou have sabyOS %3.\n\n"
                                        "The update is checked and saved first. It is installed after you "
                                        "click Restart and install.").arg(latest, channel, installed),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
            if (answer != QMessageBox::Yes) return;
            runPrivileged({"--stage", "--channel", channel},
                          repair ? "download repair" : "download update", [this, repair](int code) {
                if (code == 0)
                    appendLog(repair ? "Repair downloaded. Click Restart and install to finish."
                                     : "Update downloaded. Click Restart and install to finish.");
                else appendLog(repair ? "The repair was not downloaded." : "The update was not downloaded.");
                refreshState();
            });
            return;
        }
        const auto answer = QMessageBox::question(
            this, repair ? "Install old update repair" : "Install sabyOS update",
            repair ? QStringLiteral("Install the old update repair for sabyOS %1 now?\n\n"
                                    "The updater installs missing files from old updates and old update "
                                    "fixes. Existing files and your settings are kept.").arg(installed)
                   : QStringLiteral("Install sabyOS %1 from the %2 channel now?\nYou have sabyOS %3.\n\n"
                                    "This older updater installs the update directly. The old files are "
                                    "saved so you can roll back. After this update, later updates use "
                                    "the small updater screen at restart.").arg(latest, channel, installed),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
        if (answer != QMessageBox::Yes) return;
        runPrivileged({"--apply", "--channel", channel},
                      repair ? "install repair" : "install update", [this, repair](int code) {
            if (code == 0)
                appendLog(repair ? "Old update repair installed. Reboot to be sure every change is active."
                                 : "Update installed. You can uninstall it from this window at any time.");
            refreshState();
        });
    }

    void rollback() {
        const QString target = mRollbackCombo->currentData().toString();
        if (target.isEmpty()) return;
        const auto answer = QMessageBox::question(
            this, "Uninstall last update",
            QStringLiteral("Uninstall the last update and go back to sabyOS %1?\n\n"
                           "Files added by the update are removed. System files changed by the "
                           "update are put back to their older versions. Your personal files, "
                           "apps, settings and important system files are not removed.").arg(target),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer != QMessageBox::Yes) return;
        QStringList args{"--rollback"};
        args << target;
        runPrivileged(args, "rollback", [this](int code) {
            if (code == 0)
                appendLog("Uninstall finished. Reboot to be sure every change is reversed.");
            refreshState();
        });
    }

    void deleteOldVersions() {
        if (mHistory.isEmpty()) {
            appendLog("There are no saved old versions to delete.");
            return;
        }
        const QString sizeText = mBackupBytes ? formatBytes(mBackupBytes)
                                              : QStringLiteral("the saved files");
        const auto answer = QMessageBox::question(
            this, "Delete old versions",
            QStringLiteral("Delete all saved old versions of sabyOS?\n\n"
                           "This frees about %1 of disk space.\n"
                           "You cannot roll back after this. Your installed sabyOS, apps and "
                           "personal files are not removed.").arg(sizeText),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer != QMessageBox::Yes) return;
        runPrivileged({"--delete-backups"}, "delete old versions", [this](int code) {
            if (code == 0) appendLog("Old versions deleted.");
            refreshState();
        });
    }

    void systemPackages() {
        const auto answer = QMessageBox::question(
            this, "System packages",
            "Install Debian system package updates now?\n\n"
            "This uses apt-get update and apt-get upgrade. It can take a few minutes.",
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer != QMessageBox::Yes) return;
        runPrivileged({"--full"}, "system packages", [this](int code) {
            Q_UNUSED(code);
            appendLog("System package update finished.");
        });
    }
};

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    gTheme = Theme::load();
    app.setApplicationName("sabyOS Update");
    app.setFont(QFont("Ubuntu", 10));
    QString shot;
    for (int i = 1; i < argc; ++i) {
        const QString a = QString::fromLocal8Bit(argv[i]);
        if (a == "--theme" && i + 1 < argc) {
            qputenv("SABYOS_THEME", argv[++i]);
            gTheme = Theme::load();
        } else if (a == "--screenshot" && i + 1 < argc) {
            shot = QString::fromLocal8Bit(argv[++i]);
        }
    }
    UpdateWindow window;
    window.show();
    if (!shot.isEmpty()) {
        QTimer::singleShot(3500, &window, [&] {
            window.screenshot(shot);
            app.quit();
        });
    }
    return app.exec();
}

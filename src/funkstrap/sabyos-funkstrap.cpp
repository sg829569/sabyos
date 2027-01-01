// sabyOS Funkstrap settings - C++ / Qt5 Widgets (no Python).
// Window control settings that work on Linux with Froststrap + Sober.
// Settings: ~/.config/sabyos-funkstrap/config.json
#include "common.h"
#include <QtWidgets>
#include <QtCore>

static const QString BRIDGE = QStringLiteral("/usr/local/bin/sabyos-funkstrap-bridge");

struct BridgeStatus {
    bool valid = false;
    bool running = false;
    int pid = 0;
    bool x11 = false;
    bool soberLogExists = false;
    QStringList files;
};

static BridgeStatus bridgeStatus() {
    BridgeStatus info;
    if (!QFileInfo(BRIDGE).isExecutable()) return info;
    QProcess p;
    p.setStandardInputFile(QProcess::nullDevice());
    p.setStandardErrorFile(QProcess::nullDevice());
    p.start(BRIDGE, {QStringLiteral("--status")});
    if (!p.waitForStarted(3000)) return info;
    if (!p.waitForFinished(8000)) { p.kill(); p.waitForFinished(500); return info; }
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) return info;
    const QJsonDocument doc = QJsonDocument::fromJson(p.readAllStandardOutput());
    if (!doc.isObject()) return info;
    const QJsonObject o = doc.object();
    info.valid = true;
    info.running = o.value(QStringLiteral("running")).toBool();
    info.pid = o.value(QStringLiteral("pid")).toInt();
    info.x11 = o.value(QStringLiteral("x11")).toBool();
    info.soberLogExists = o.value(QStringLiteral("sober_log_exists")).toBool();
    const QJsonObject filesObj = o.value(QStringLiteral("bloxstrap_files")).toObject();
    for (auto it = filesObj.constBegin(); it != filesObj.constEnd(); ++it) {
        for (const QJsonValue &v : it.value().toArray()) info.files.append(v.toString());
    }
    info.files.sort();
    return info;
}

static QString idsText(const QList<qint64> &ids) {
    QStringList out;
    for (qint64 v : ids) out << QString::number(v);
    return out.join('\n');
}

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Funkstrap settings"));
    FunkConfig cfg = loadConfig();

    QWidget win;
    win.setWindowTitle(QStringLiteral("Funkstrap settings - sabyOS"));
    win.setMinimumWidth(620);
    auto *outer = new QVBoxLayout(&win);

    auto *head = new QLabel(QStringLiteral(
        "Funkstrap window control for Roblox (Froststrap + Sober)\n"
        "These settings let Roblox games such as Project: Afternight find "
        "Funkstrap and ask to move or change the Roblox window."));
    head->setWordWrap(true);
    outer->addWidget(head);

    auto *enabledBox = new QCheckBox(QStringLiteral("Enable Funkstrap integration in Roblox (Froststrap bridge)"));
    outer->addWidget(enabledBox);

    auto *group = new QGroupBox(QStringLiteral("Window permissions"));
    auto *grid = new QVBoxLayout(group);
    auto *moveBox = new QCheckBox(QStringLiteral("Let games move and resize the Roblox window"));
    auto *titleBox = new QCheckBox(QStringLiteral("Let games change the Roblox window title"));
    auto *alphaBox = new QCheckBox(QStringLiteral("Let games change the Roblox window transparency"));
    grid->addWidget(moveBox);
    grid->addWidget(titleBox);
    grid->addWidget(alphaBox);
    for (const QString &text : QStringList{
             QStringLiteral("Let games change the window color (Windows only)"),
             QStringLiteral("Let games change the wallpaper (Windows only)"),
             QStringLiteral("Let games hide the desktop and taskbar (Windows only)")}) {
        auto *box = new QCheckBox(text);
        box->setEnabled(false);
        grid->addWidget(box);
    }
    outer->addWidget(group);

    auto *games = new QGroupBox(QStringLiteral("Games"));
    auto *gamesLayout = new QVBoxLayout(games);
    auto *allowAllBox = new QCheckBox(
        QStringLiteral("Allow all games without asking (not recommended for unknown games)"));
    gamesLayout->addWidget(allowAllBox);
    auto *note = new QLabel(QStringLiteral(
        "The first time a game sends a window request, sabyOS asks you. "
        "You can also add game universe IDs here, one per line. "
        "Allowed games get their permission file before Roblox starts. "
        "If a game does not see a new permission, leave and rejoin the game."));
    note->setWordWrap(true);
    gamesLayout->addWidget(note);
    auto *columns = new QHBoxLayout();
    auto *allowedEdit = new QPlainTextEdit();
    allowedEdit->setPlaceholderText(QStringLiteral("Allowed game IDs"));
    allowedEdit->setFixedHeight(84);
    auto *blockedEdit = new QPlainTextEdit();
    blockedEdit->setPlaceholderText(QStringLiteral("Blocked game IDs"));
    blockedEdit->setFixedHeight(84);
    auto *colA = new QVBoxLayout();
    colA->addWidget(new QLabel(QStringLiteral("Allowed game IDs")));
    colA->addWidget(allowedEdit);
    auto *colB = new QVBoxLayout();
    colB->addWidget(new QLabel(QStringLiteral("Blocked game IDs")));
    colB->addWidget(blockedEdit);
    columns->addLayout(colA);
    columns->addLayout(colB);
    gamesLayout->addLayout(columns);
    outer->addWidget(games);

    auto *status = new QLabel(QStringLiteral(""));
    status->setWordWrap(true);
    status->setStyleSheet(QStringLiteral("color: #555;"));
    outer->addWidget(status);

    auto *buttons = new QHBoxLayout();
    auto *saveBtn = new QPushButton(QStringLiteral("Save"));
    auto *reloadBtn = new QPushButton(QStringLiteral("Reload"));
    buttons->addWidget(saveBtn);
    buttons->addWidget(reloadBtn);
    buttons->addStretch(1);
    auto *closeBtn = new QPushButton(QStringLiteral("Close"));
    buttons->addWidget(closeBtn);
    outer->addLayout(buttons);

    auto *message = new QLabel(QStringLiteral(""));
    outer->addWidget(message);

    auto setWidgets = [&](const FunkConfig &data) {
        enabledBox->setChecked(data.enabled);
        moveBox->setChecked(data.move_window_allowed);
        titleBox->setChecked(data.title_control_allowed);
        alphaBox->setChecked(data.window_transparency_allowed);
        allowAllBox->setChecked(data.window_allow_all);
        allowedEdit->setPlainText(idsText(data.allowed));
        blockedEdit->setPlainText(idsText(data.blocked));
    };

    auto refreshStatus = [&]() {
        const BridgeStatus info = bridgeStatus();
        if (!info.valid) { status->setText(QStringLiteral("Bridge: not available")); return; }
        const bool identity = info.files.contains(QStringLiteral("enabled.png"));
        QStringList gamesPng;
        for (const QString &n : info.files) if (n != QLatin1String("enabled.png")) gamesPng.append(n);
        gamesPng.removeDuplicates();
        gamesPng.sort();
        const QString bridgeText = info.running
            ? QStringLiteral("running (PID %1)").arg(info.pid)
            : QStringLiteral("not running");
        const QString identityText = identity ? QStringLiteral("yes") : QStringLiteral("no");
        const QString gamesText = gamesPng.isEmpty()
            ? QString() : QStringLiteral(" (%1)").arg(gamesPng.join(QStringLiteral(", ")));
        status->setText(QStringLiteral("Bridge: %1   |   Funkstrap identity (enabled.png): %2%3   |   "
                                       "Sober log: %4   |   X11 window control: %5")
                        .arg(bridgeText, identityText, gamesText,
                             info.soberLogExists ? QStringLiteral("found") : QStringLiteral("not found yet"),
                             info.x11 ? QStringLiteral("ready") : QStringLiteral("no display")));
    };

    auto save = [&]() {
        FunkConfig data = cfg;
        data.enabled = enabledBox->isChecked();
        data.use_window_control = true;
        data.move_window_allowed = moveBox->isChecked();
        data.title_control_allowed = titleBox->isChecked();
        data.window_transparency_allowed = alphaBox->isChecked();
        data.window_allow_all = allowAllBox->isChecked();
        data.allowed = cleanIdsText(allowedEdit->toPlainText());
        data.blocked = cleanIdsText(blockedEdit->toPlainText());
        QString err;
        if (!saveConfig(data, &err)) {
            message->setText(QStringLiteral("Could not save the settings: %1").arg(err));
            return;
        }
        cfg = normalizeConfig(data.toJson());
        message->setText(QStringLiteral("Saved. New permissions are written for the next game start. "
                                        "If a game does not see a change, leave and rejoin the game."));
        refreshStatus();
    };

    auto reload = [&]() {
        cfg = loadConfig();
        setWidgets(cfg);
        message->setText(QStringLiteral("Settings loaded from disk."));
        refreshStatus();
    };

    auto *timer = new QTimer(&win);
    QObject::connect(timer, &QTimer::timeout, &win, refreshStatus);
    timer->start(2000);
    QObject::connect(saveBtn, &QPushButton::clicked, &win, save);
    QObject::connect(reloadBtn, &QPushButton::clicked, &win, reload);
    QObject::connect(closeBtn, &QPushButton::clicked, &win, &QWidget::close);

    setWidgets(cfg);
    refreshStatus();
    win.show();
    return app.exec();
}

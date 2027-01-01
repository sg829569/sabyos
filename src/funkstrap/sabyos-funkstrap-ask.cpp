// sabyOS Funkstrap permission dialog - C++ / Qt5 Widgets (no Python).
// Called by sabyos-funkstrap-bridge on a RequestWindowPermission message.
// Exit codes: 0 = allow this game, 10 = block this game,
// 20 = allow all games, 1 = closed without a choice.
#include <QtWidgets>
#include <QtCore>
#include <unistd.h>

static QString collapseWhitespace(const QString &s) {
    return s.simplified();
}

static int fallback(const QString &game) {
    const QString text = QStringLiteral("Allow \"%1\" to move, resize and change the Roblox window?").arg(game);
    const QString kdialog = QStandardPaths::findExecutable(QStringLiteral("kdialog"));
    if (!kdialog.isEmpty()) {
        QProcess p;
        p.setStandardInputFile(QProcess::nullDevice());
        p.start(kdialog, {QStringLiteral("--title"), QStringLiteral("Funkstrap"),
                          QStringLiteral("--yesno"),
                          text + QStringLiteral("\n\nYes = allow this game, No = block this game.")});
        if (p.waitForFinished(600000) && p.exitStatus() == QProcess::NormalExit) {
            if (p.exitCode() == 0) return 0;
            if (p.exitCode() == 1) return 10;
        }
        return 1;
    }
    const QString zenity = QStandardPaths::findExecutable(QStringLiteral("zenity"));
    if (!zenity.isEmpty()) {
        QProcess p;
        p.setStandardInputFile(QProcess::nullDevice());
        p.start(zenity, {QStringLiteral("--question"), QStringLiteral("--title"), QStringLiteral("Funkstrap"),
                         QStringLiteral("--ok-label"), QStringLiteral("Allow this game"),
                         QStringLiteral("--cancel-label"), QStringLiteral("Block this game"),
                         QStringLiteral("--text"), text});
        if (p.waitForFinished(600000) && p.exitStatus() == QProcess::NormalExit) {
            if (p.exitCode() == 0) return 0;
            if (p.exitCode() == 1) return 10;
        }
        return 1;
    }
    return 1;
}

int main(int argc, char **argv) {
    QString universe = QStringLiteral("0");
    QString game = QStringLiteral("Roblox game");
    for (int i = 1; i < argc; ++i) {
        const QString a = QString::fromLocal8Bit(argv[i]);
        if (a == QLatin1String("--universe") && i + 1 < argc) universe = QString::fromLocal8Bit(argv[++i]);
        else if (a.startsWith(QLatin1String("--universe="))) universe = a.mid(11);
        else if (a == QLatin1String("--game") && i + 1 < argc) game = QString::fromLocal8Bit(argv[++i]);
        else if (a.startsWith(QLatin1String("--game="))) game = a.mid(7);
    }
    game = collapseWhitespace(game).left(80);
    if (game.isEmpty()) game = QStringLiteral("Game %1").arg(universe);

    if (qEnvironmentVariableIsEmpty("DISPLAY") && qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY"))
        return fallback(game);

    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Funkstrap"));
    QMessageBox box;
    box.setWindowTitle(QStringLiteral("Funkstrap window control"));
    box.setIcon(QMessageBox::Question);
    box.setTextFormat(Qt::RichText);
    QString escaped = game;
    escaped.replace('<', QStringLiteral("&lt;")).replace('>', QStringLiteral("&gt;"));
    box.setText(QStringLiteral("<b>%1</b> wants to control the Roblox window.").arg(escaped));
    box.setInformativeText(QStringLiteral(
        "Funkstrap on sabyOS can let this game move and resize the Roblox window, "
        "change its title and change its transparency.\n\n"
        "Universe ID: %1\n"
        "You can change this later in Funkstrap settings.").arg(universe));
    QPushButton *allow = box.addButton(QStringLiteral("Allow this game"), QMessageBox::AcceptRole);
    QPushButton *always = box.addButton(QStringLiteral("Always allow all games"), QMessageBox::ActionRole);
    QPushButton *block = box.addButton(QStringLiteral("Block this game"), QMessageBox::DestructiveRole);
    QPushButton *later = box.addButton(QStringLiteral("Not now"), QMessageBox::RejectRole);
    box.setDefaultButton(allow);
    box.exec();
    QAbstractButton *clicked = box.clickedButton();
    if (clicked == allow) return 0;
    if (clicked == always) return 20;
    if (clicked == block) return 10;
    Q_UNUSED(later);
    return 1;
}

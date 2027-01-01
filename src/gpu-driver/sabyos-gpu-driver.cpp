// sabyOS GPU Driver: choose the Vulkan driver mode without a terminal.
// Hotfix 66: C++/Qt5 only (the old version was Python/PyQt5).
#include <QtCore>
#include <QtGui>
#include <QtWidgets>
#include <cstdlib>

static const char *ADMIN = "/usr/local/bin/sabyos-admin-run";

static QString helperPath()
{
    const QString forced = qEnvironmentVariable("SABYOS_GPU_FIX_BIN").trimmed();
    return forced.isEmpty() ? QStringLiteral("/usr/local/bin/sabyos-gpu-fix") : forced;
}

static const char *STYLE = R"QSS(
QWidget { background: #17191f; color: #f2f4f8; font-size: 14px; }
QLabel#title { font-size: 22px; font-weight: 600; }
QLabel#sub { color: #aeb6c4; }
QFrame#card { background: #222630; border: 1px solid #343a48; border-radius: 10px; }
QLabel#cardTitle { font-size: 16px; font-weight: 600; }
QLabel#cardText { color: #b8c0ce; }
QLabel#ok { color: #8ee08e; font-weight: 600; }
QPushButton { background: #2f6fde; border: none; border-radius: 8px; padding: 10px 16px; font-weight: 600; }
QPushButton:hover { background: #3e7ff0; }
QPushButton:disabled { background: #3a4150; color: #8a93a3; }
QTextEdit { background: #101217; border: 1px solid #2d3340; border-radius: 8px; }
)QSS";

static bool pyTruthy(const QJsonValue &v)
{
    if (v.isUndefined() || v.isNull()) return false;
    if (v.isBool()) return v.toBool();
    if (v.isString()) return !v.toString().isEmpty();
    if (v.isDouble()) return v.toDouble() != 0.0;
    if (v.isArray()) return !v.toArray().isEmpty();
    if (v.isObject()) return !v.toObject().isEmpty();
    return true;
}

static QString strField(const QJsonObject &o, const char *key)
{
    const QJsonValue v = o.value(QLatin1String(key));
    return v.isString() ? v.toString() : QString();
}

static QJsonObject runStatus()
{
    QProcess p;
    p.setStandardInputFile(QProcess::nullDevice());
    p.setProcessChannelMode(QProcess::SeparateChannels);
    p.start(helperPath(), {QStringLiteral("status")});
    if (!p.waitForStarted(3000)) return QJsonObject();
    if (!p.waitForFinished(15000)) {
        p.kill();
        p.waitForFinished(1000);
        return QJsonObject();
    }
    const QByteArray data = p.readAllStandardOutput();
    const QJsonDocument doc = QJsonDocument::fromJson(data);
    if (!doc.isObject()) return QJsonObject();
    return doc.object();
}

class DriverWindow : public QWidget {
public:
    DriverWindow() : QWidget(nullptr)
    {
        info = QJsonObject();
        proc = nullptr;
        setWindowTitle(QStringLiteral("sabyOS GPU Driver"));
        setMinimumSize(680, 560);
        setStyleSheet(QString::fromLatin1(STYLE));

        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(24, 22, 24, 22);
        layout->setSpacing(14);

        auto *title = new QLabel(QStringLiteral("GPU Driver"));
        title->setObjectName(QStringLiteral("title"));
        layout->addWidget(title);
        auto *sub = new QLabel(QStringLiteral(
            "Choose the Vulkan driver for AMD graphics. Close Steam before you switch."));
        sub->setObjectName(QStringLiteral("sub"));
        sub->setWordWrap(true);
        layout->addWidget(sub);

        statusLabel = new QLabel(QStringLiteral("Checking the driver..."));
        statusLabel->setObjectName(QStringLiteral("ok"));
        statusLabel->setWordWrap(true);
        layout->addWidget(statusLabel);

        auto *stableCard = new QFrame();
        stableCard->setObjectName(QStringLiteral("card"));
        auto *sl = new QVBoxLayout(stableCard);
        sl->setContentsMargins(18, 16, 18, 16);
        auto *st = new QLabel(QStringLiteral("Stable driver (recommended)"));
        st->setObjectName(QStringLiteral("cardTitle"));
        sl->addWidget(st);
        auto *sd = new QLabel(QStringLiteral(
            "Mesa 22.3 from Debian 12. This is the driver that sabyOS shipped "
            "with. It does not stutter in LOCKDOWN Protocol with native Vulkan."));
        sd->setObjectName(QStringLiteral("cardText"));
        sd->setWordWrap(true);
        sl->addWidget(sd);
        stableBtn = new QPushButton(QStringLiteral("Use the stable driver"));
        connect(stableBtn, &QPushButton::clicked, this, [this]() { switchMode(QStringLiteral("stable")); });
        sl->addWidget(stableBtn);
        layout->addWidget(stableCard);

        auto *newCard = new QFrame();
        newCard->setObjectName(QStringLiteral("card"));
        auto *nl = new QVBoxLayout(newCard);
        nl->setContentsMargins(18, 16, 18, 16);
        auto *nt = new QLabel(QStringLiteral("New Vulkan driver (Mesa 25.0)"));
        nt->setObjectName(QStringLiteral("cardTitle"));
        nl->addWidget(nt);
        auto *nd = new QLabel(QStringLiteral(
            "Mesa 25.0 from Debian backports. Newer Steam and Proton games "
            "that use DXVK 3.x may need it. On this laptop it caused graphics "
            "and sound stutter after about 5 minutes in LOCKDOWN Protocol."));
        nd->setObjectName(QStringLiteral("cardText"));
        nd->setWordWrap(true);
        nl->addWidget(nd);
        newBtn = new QPushButton(QStringLiteral("Use the new Vulkan driver"));
        connect(newBtn, &QPushButton::clicked, this, [this]() { switchMode(QStringLiteral("new")); });
        nl->addWidget(newBtn);
        layout->addWidget(newCard);

        log = new QTextEdit();
        log->setReadOnly(true);
        log->setMinimumHeight(120);
        log->setPlainText(QStringLiteral("Ready."));
        layout->addWidget(log, 1);

        auto *buttons = new QHBoxLayout();
        buttons->addStretch(1);
        auto *refreshBtn = new QPushButton(QStringLiteral("Refresh"));
        connect(refreshBtn, &QPushButton::clicked, this, [this]() { refresh(); });
        buttons->addWidget(refreshBtn);
        auto *closeBtn = new QPushButton(QStringLiteral("Close"));
        connect(closeBtn, &QPushButton::clicked, this, [this]() { close(); });
        buttons->addWidget(closeBtn);
        layout->addLayout(buttons);

        refresh();
    }

    void refresh()
    {
        info = runStatus();
        if (!pyTruthy(info.value(QStringLiteral("ok")))) {
            statusLabel->setText(QStringLiteral("Could not read the GPU driver status."));
            return;
        }
        const QString mode = info.contains(QStringLiteral("mode"))
            ? strField(info, "mode") : QStringLiteral("stable");
        if (pyTruthy(info.value(QStringLiteral("amd_gpu")))) {
            const QString modeText = mode == QStringLiteral("stable")
                ? QStringLiteral("Stable (Mesa 22.3)") : QStringLiteral("New (Mesa 25.0)");
            QString state;
            if (!pyTruthy(info.value(QStringLiteral("driver_ok"))))
                state = QStringLiteral("amdgpu is not active");
            else if (pyTruthy(info.value(QStringLiteral("mesa_vulkan")))) {
                state = QStringLiteral("Mesa %1").arg(strField(info, "mesa_vulkan"));
                if (pyTruthy(info.value(QStringLiteral("mesa_vulkan_i386"))))
                    state += QStringLiteral(" / 32-bit Mesa %1").arg(strField(info, "mesa_vulkan_i386"));
            } else {
                state = QStringLiteral("Mesa not found");
            }
            const QString driver = pyTruthy(info.value(QStringLiteral("driver")))
                ? strField(info, "driver") : QStringLiteral("none");
            statusLabel->setText(QStringLiteral("Selected mode: %1  |  %2  |  GPU: %3")
                                 .arg(modeText, state, driver));
        } else {
            statusLabel->setText(QStringLiteral(
                "No AMD graphics card was found. These options are only for AMD graphics."));
        }
        const bool amd = pyTruthy(info.value(QStringLiteral("amd_gpu")));
        stableBtn->setEnabled(amd && proc == nullptr);
        newBtn->setEnabled(amd && proc == nullptr);
    }

private:
    void switchMode(const QString &mode)
    {
        if (proc != nullptr) return;
        stableBtn->setEnabled(false);
        newBtn->setEnabled(false);
        const QString text = mode == QStringLiteral("stable")
            ? QStringLiteral("Switching to the stable Vulkan driver (Mesa 22.3 from Debian 12).\n"
                             "It can download about 30 MB. Please wait...\n")
            : QStringLiteral("Switching to the new Vulkan driver (Mesa 25.0 from backports).\n"
                             "It can download about 30 MB. Please wait...\n");
        log->setPlainText(text);
        proc = new QProcess(this);
        proc->setProcessChannelMode(QProcess::MergedChannels);
        connect(proc, &QProcess::readyReadStandardOutput, this, [this]() { readOutput(); });
        connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                [this](int code, QProcess::ExitStatus) {
                    QTimer::singleShot(300, this, [this, code]() { afterFinish(code); });
                });
        connect(proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart && proc != nullptr) {
                log->append(QStringLiteral("\nCould not start the admin helper (%1).")
                                .arg(QString::fromLatin1(ADMIN)));
                proc->deleteLater();
                proc = nullptr;
                refresh();
            }
        });
        proc->start(QString::fromLatin1(ADMIN), {helperPath(), mode});
    }

    void readOutput()
    {
        if (proc == nullptr) return;
        const QString data = QString::fromUtf8(proc->readAllStandardOutput());
        if (!data.isEmpty()) {
            log->moveCursor(QTextCursor::End);
            log->insertPlainText(data);
            log->moveCursor(QTextCursor::End);
        }
    }

    void afterFinish(int code)
    {
        log->append(QStringLiteral("\nDone (exit code %1).").arg(code));
        log->append(QStringLiteral("Close Steam completely, then start Steam and the game again."));
        if (proc != nullptr) {
            proc->deleteLater();
            proc = nullptr;
        }
        refresh();
    }

    QJsonObject info;
    QProcess *proc = nullptr;
    QLabel *statusLabel = nullptr;
    QPushButton *stableBtn = nullptr;
    QPushButton *newBtn = nullptr;
    QTextEdit *log = nullptr;
};

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; ++i) {
        if (QString::fromLocal8Bit(argv[i]) == QLatin1String("--text")) {
            QJsonObject info = runStatus();
            if (info.isEmpty() && !QFile::exists(helperPath())) {
                QTextStream(stdout) << "{}\n";
                return 0;
            }
            // Re-emit the helper status. The helper already prints sorted keys
            // with two-space indentation like json.dumps(indent=2, sort_keys=True).
            QProcess p;
            p.start(helperPath(), {QStringLiteral("status")});
            QByteArray raw;
            if (p.waitForStarted(3000) && p.waitForFinished(15000)) {
                raw = p.readAllStandardOutput();
            } else {
                p.kill();
                p.waitForFinished(500);
            }
            if (!QJsonDocument::fromJson(raw).isObject()) {
                QTextStream(stdout) << "{}\n";
                return 0;
            }
            QTextStream(stdout) << QString::fromUtf8(raw).trimmed() << "\n";
            return 0;
        }
    }
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("sabyOS GPU Driver"));
    DriverWindow win;
    win.show();
    return app.exec();
}

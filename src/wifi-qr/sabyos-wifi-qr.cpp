// sabyOS Wi-Fi QR Scanner (C++ / Qt5 Widgets port of sabyos-wifi-qr).
// No Python. Uses the shared C++ QR reader netqr.h (libzbar0 via dlopen,
// ffmpeg for pictures and camera frames).
#include <QtWidgets>
#include <QtCore>
#include <QtGui>
#include <memory>
#include <unistd.h>
#include <pwd.h>
#include "netqr.h"

using namespace netqr;

static const QString APP_NAME = QStringLiteral("sabyOS Wi-Fi QR Scanner");

static QString helperPath() {
    QString setup = QStringLiteral("/usr/local/bin/sabyos-network-setup");
    if (QFileInfo::exists(setup)) return setup;
    QString local = QCoreApplication::applicationDirPath() + "/sabyos-network-setup";
    if (QFileInfo::exists(local)) return local;
    return setup;
}

static bool isPinkTheme() {
    QString id = qEnvironmentVariable("SABYOS_THEME").trimmed();
    if (id.isEmpty()) {
        QFile f("/etc/sabyos/theme");
        if (f.open(QIODevice::ReadOnly)) id = QString::fromUtf8(f.readAll()).trimmed();
    }
    return id.contains("dex-pink", Qt::CaseInsensitive) || id == "pink";
}

static QString qss(const QString &style) {
    const bool pink = isPinkTheme();
    QMap<QString, QString> t;
    if (pink) {
        t = {{"bg", "#2a0a1f"}, {"bg_card", "#3a1028"}, {"bg_log", "#200815"}, {"bg_field", "#320d23"},
             {"border", "#6b2550"}, {"border_soft", "#7e2f5f"}, {"text", "#ffe0f2"}, {"text_title", "#ffd3ea"},
             {"text_sub", "#f5bbd8"}, {"text_muted", "#d69bbb"}, {"text_disabled", "#8f6480"},
             {"accent", "#ff529e"}, {"accent_hover", "#ff78b6"}, {"accent_text", "#2a0a1f"},
             {"button_bg", "#451433"}, {"button_hover_bg", "#5a1b42"}};
    } else {
        t = {{"bg", "#07110c"}, {"bg_card", "#0c1a13"}, {"bg_log", "#050d09"}, {"bg_field", "#0e1e16"},
             {"border", "#1e4030"}, {"border_soft", "#28513c"}, {"text", "#e8f6ee"}, {"text_title", "#d9ffe9"},
             {"text_sub", "#b9e6cf"}, {"text_muted", "#94bfa8"}, {"text_disabled", "#5d7c6b"},
             {"accent", "#2be879"}, {"accent_hover", "#54f294"}, {"accent_text", "#04110b"},
             {"button_bg", "#10241a"}, {"button_hover_bg", "#173b2a"}};
    }
    QString out = style;
    QStringList keys = t.keys();
    std::sort(keys.begin(), keys.end(), [](const QString &a, const QString &b) { return a.size() > b.size(); });
    for (const QString &k : keys) out.replace("@" + k, t.value(k));
    return out;
}

static const char *STYLE = R"QSS(
* { font-family: "Ubuntu", "DejaVu Sans", sans-serif; font-size: 10pt; }
QMainWindow, QWidget#root, QDialog { background: @bg; }
QLabel#title { font-size: 16pt; font-weight: 700; color: @text_title; }
QLabel#subtitle { color: @text_sub; }
QLabel#preview {
    background: @bg_log; border: 1px solid @border; border-radius: 8px;
    color: @text_muted; font-size: 11pt;
}
QLabel#status { color: @text; font-size: 10.5pt; }
QLabel#hint { color: @text_muted; }
QPushButton {
    background: @button_bg; color: @text; border: 1px solid @border_soft;
    border-radius: 5px; padding: 8px 18px;
}
QPushButton:hover { background: @button_hover_bg; border-color: @accent; }
QPushButton:disabled { color: @text_disabled; background: @bg_field; border-color: @border; }
QPushButton#primary {
    background: @accent; color: @accent_text; border: 1px solid @accent;
    font-weight: 600;
}
QPushButton#primary:hover { background: @accent_hover; }
QProgressDialog { background: @bg_card; }
QProgressBar {
    background: @bg_field; border: 1px solid @border; border-radius: 4px;
    text-align: center; color: @text;
}
QProgressBar::chunk { background: @accent; border-radius: 4px; }
QMessageBox, QInputDialog { background: @bg_card; }
QMessageBox QLabel, QInputDialog QLabel { color: @text; }
QLineEdit {
    background: @bg_field; border: 1px solid @border; border-radius: 5px;
    padding: 7px 10px; color: @text; selection-background-color: @accent;
    selection-color: @accent_text;
}
)QSS";

struct SyncResult {
    int code = -1;
    QString out;
};

static SyncResult runSync(const QStringList &args, const QByteArray &stdinData = QByteArray(), int timeoutMs = 60000) {
    SyncResult r;
    if (args.isEmpty()) return r;
    QProcess proc;
    proc.setProcessChannelMode(QProcess::MergedChannels);
    proc.start(args.first(), args.mid(1));
    if (!proc.waitForStarted(3000)) {
        r.code = 127;
        r.out = QStringLiteral("The program was not found: %1").arg(args.first());
        return r;
    }
    if (!stdinData.isEmpty()) proc.write(stdinData);
    proc.closeWriteChannel();
    if (!proc.waitForFinished(timeoutMs)) {
        proc.kill();
        proc.waitForFinished(500);
        r.code = -1;
        r.out = QStringLiteral("The command took too long.");
        return r;
    }
    r.code = proc.exitCode();
    r.out = QString::fromUtf8(proc.readAll());
    return r;
}

static QJsonObject parseJsonText(const QString &text) {
    QString s = text.trimmed();
    if (s.isEmpty()) return QJsonObject();
    QStringList candidates;
    candidates << s;
    QStringList lines = s.split('\n');
    for (int i = lines.size() - 1; i >= 0; --i) {
        QString ln = lines.at(i).trimmed();
        if (ln.startsWith('{')) candidates << ln;
    }
    for (const QString &c : candidates) {
        QJsonDocument d = QJsonDocument::fromJson(c.toUtf8());
        if (d.isObject()) return d.object();
    }
    return QJsonObject();
}

static QString cleanOutput(const QString &text) {
    QStringList shown;
    for (const QString &raw : text.split('\n')) {
        QString line = raw.trimmed();
        if (line.isEmpty()) continue;
        QString low = line.toLower();
        if (low.startsWith('{') || low.startsWith("sudo: ") || low.startsWith("sorry, try again")) continue;
        shown << line;
    }
    while (shown.size() > 6) shown.removeFirst();
    return shown.join('\n');
}

static QString sudoPath() {
    QString found = QStandardPaths::findExecutable("sudo");
    if (!found.isEmpty()) return found;
    for (const QString &p : {QString("/usr/bin/sudo"), QString("/bin/sudo")})
        if (QFileInfo(p).isFile() && QFileInfo(p).isExecutable()) return p;
    return QString();
}

static bool sudoNoPasswd(const QString &sudo) {
    if (sudo.isEmpty()) return false;
    return runSync({sudo, "-n", "true"}, QByteArray(), 8000).code == 0;
}

class QrWindow : public QMainWindow {
public:
    QrWindow(const QString &imagePath, bool noConnect) : imagePath_(imagePath), noConnect_(noConnect) {
        setWindowTitle(APP_NAME);
        resize(760, 720);
        setMinimumSize(620, 600);
        QIcon icon(QStringLiteral("/usr/share/icons/hicolor/256x256/apps/sabyos.png"));
        if (icon.isNull()) icon = QIcon::fromTheme("network-wireless");
        if (!icon.isNull()) setWindowIcon(icon);
        setStyleSheet(qss(QString::fromLatin1(STYLE)));

        auto *root = new QWidget(this);
        root->setObjectName("root");
        setCentralWidget(root);
        auto *outer = new QVBoxLayout(root);
        outer->setContentsMargins(22, 18, 22, 18);
        outer->setSpacing(10);

        auto *title = new QLabel("Scan a Wi-Fi QR code");
        title->setObjectName("title");
        outer->addWidget(title);
        auto *subtitle = new QLabel(
            "Point the camera at a Wi-Fi QR code (for example on a phone, a card or a "
            "router label). You can also choose a picture of the QR code. sabyOS reads "
            "the network name and password, then connects.");
        subtitle->setObjectName("subtitle");
        subtitle->setWordWrap(true);
        outer->addWidget(subtitle);

        preview_ = new QLabel("Starting the camera...");
        preview_->setObjectName("preview");
        preview_->setAlignment(Qt::AlignCenter);
        preview_->setMinimumSize(560, 380);
        preview_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        outer->addWidget(preview_, 1);

        status_ = new QLabel("");
        status_->setObjectName("status");
        status_->setWordWrap(true);
        outer->addWidget(status_);

        auto *row = new QHBoxLayout();
        btnPicture_ = new QPushButton("Choose picture...");
        btnPicture_->setToolTip("Scan a Wi-Fi QR code from a picture file (PNG, JPEG, ...).");
        auto *btnClose = new QPushButton("Close");
        row->addWidget(btnPicture_);
        row->addStretch(1);
        row->addWidget(btnClose);
        outer->addLayout(row);

        auto *hint = new QLabel(
            "Tips: hold the QR code 10-25 cm from the camera. Good light helps. On a new "
            "sabyOS image the QR reader (libzbar0) is already installed.");
        hint->setObjectName("hint");
        hint->setWordWrap(true);
        outer->addWidget(hint);

        connect(btnPicture_, &QPushButton::clicked, this, [this] { choosePicture(); });
        connect(btnClose, &QPushButton::clicked, this, [this] { close(); });
        camTimer_ = new QTimer(this);
        camTimer_->setInterval(40);
        connect(camTimer_, &QTimer::timeout, this, [this] { pollCamera(); });
        QTimer::singleShot(50, this, [this] { start(); });
    }

    ~QrWindow() override { closing_ = true; stopCamera(); }

protected:
    void closeEvent(QCloseEvent *event) override {
        closing_ = true;
        stopCamera();
        event->accept();
    }

private:
    void setStatus(const QString &text) { status_->setText(text); }

    void refreshSupport() {
        SyncResult r = runSync({helperPath(), "qr-support"}, QByteArray(), 20000);
        support_ = parseJsonText(r.out);
        if (support_.isEmpty()) {
            support_ = QJsonObject();
            support_["ok"] = false;
            support_["zbar"] = false;
            support_["ffmpeg"] = "";
            support_["cameras"] = QJsonArray();
            support_["zbar_error"] = "The network helper did not answer.";
        }
    }

    QPair<int, QString> runProcess(const QStringList &cmdIn, const QByteArray &stdinData,
                                   const QString &progressText, int timeoutMs) {
        QStringList cmd = cmdIn;
        QProcess proc;
        proc.setProcessChannelMode(QProcess::MergedChannels);
        QProgressDialog *dialog = nullptr;
        if (!progressText.isEmpty()) {
            dialog = new QProgressDialog(progressText, QString(), 0, 0, this);
            dialog->setWindowTitle(APP_NAME);
            dialog->setCancelButton(nullptr);
            dialog->setWindowModality(Qt::WindowModal);
            dialog->setMinimumDuration(0);
            dialog->setAutoClose(false);
            dialog->setAutoReset(false);
            dialog->show();
        }
        proc.start(cmd.first(), cmd.mid(1));
        if (!proc.waitForStarted(4000)) {
            if (dialog) { dialog->close(); dialog->deleteLater(); }
            return {-1, "The program could not be started."};
        }
        if (!stdinData.isEmpty()) proc.write(stdinData);
        proc.closeWriteChannel();
        QElapsedTimer timer;
        timer.start();
        while (!proc.waitForFinished(100)) {
            QCoreApplication::processEvents();
            if (timer.elapsed() >= timeoutMs) {
                proc.kill();
                proc.waitForFinished(500);
                if (dialog) { dialog->close(); dialog->deleteLater(); }
                return {-1, "The command took too long."};
            }
            if (!dialog) break;
        }
        if (dialog) { dialog->close(); dialog->deleteLater(); }
        return {proc.exitCode(), QString::fromUtf8(proc.readAll())};
    }

    void start() {
        refreshSupport();
        if (support_.value("zbar").isBool() && !support_.value("zbar").toBool()) {
            auto answer = QMessageBox::question(
                this, APP_NAME,
                "Wi-Fi QR scanning needs a small package: libzbar0 (about 0.2 MB).\n\n"
                "Install it now? This needs the Internet and the administrator password.",
                QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
            if (answer != QMessageBox::Yes) {
                preview_->setText("QR reader not installed");
                setStatus("QR scanning is not available. Install libzbar0 with: sudo apt install libzbar0");
                return;
            }
            if (!installZbar()) return;
            refreshSupport();
            if (!support_.value("zbar").toBool()) {
                preview_->setText("QR reader not installed");
                QString err = support_.value("zbar_error").toString();
                setStatus(err.isEmpty() ? "The QR reader could not be installed." : err);
                return;
            }
        }
        if (support_.value("ffmpeg").toString().isEmpty()) {
            preview_->setText("ffmpeg missing");
            setStatus("ffmpeg is not installed. QR scanning needs ffmpeg to read pictures and camera frames.");
            return;
        }
        cameras_ = support_.value("cameras").toArray();
        if (!imagePath_.isEmpty()) {
            QString path = imagePath_;
            imagePath_.clear();
            QTimer::singleShot(80, this, [this, path] { scanPictureFile(path); });
            return;
        }
        if (cameras_.isEmpty()) {
            preview_->setText("No camera was found");
            setStatus("No camera was found. Click Choose picture... to scan a Wi-Fi QR code from a picture file.");
            return;
        }
        resumeScanning();
    }

    bool installZbar() {
        QString sudo = sudoPath();
        if (sudo.isEmpty()) {
            QMessageBox::warning(this, APP_NAME, "sudo is not installed, so sabyOS cannot change network settings.");
            return false;
        }
        if (sudoOk_ < 0) sudoOk_ = sudoNoPasswd(sudo) ? 1 : 0;
        QStringList cmd;
        if (sudoOk_ == 1) {
            cmd.clear(); cmd << sudo << "-n" << helperPath() << "install-qr-support";
        } else {
            QString user = qEnvironmentVariable("USER", "user");
            if (struct passwd *pw = ::getpwuid(::getuid())) user = QString::fromLocal8Bit(pw->pw_name);
            bool ok = false;
            QString password = QInputDialog::getText(
                this, "Install the QR code reader",
                QString("Enter the password for %1\nto install the QR code reader (libzbar0):").arg(user),
                QLineEdit::Password, QString(), &ok);
            if (!ok || password.isEmpty()) return false;
            SyncResult vr = runSync({sudo, "-S", "-p", "", "-v"}, password.toUtf8() + "\n", 15000);
            if (vr.code != 0) {
                QMessageBox::warning(this, "Install the QR code reader", "The administrator password is not correct.");
                sudoOk_ = -1;
                return false;
            }
            sudoOk_ = 0;
            cmd.clear(); cmd << sudo << "-n" << helperPath() << "install-qr-support";
        }
        setStatus("Installing the QR code reader (libzbar0)... Please wait.");
        QApplication::setOverrideCursor(Qt::WaitCursor);
        QApplication::processEvents();
        auto res = runProcess(cmd, QByteArray(), "Installing the QR code reader (libzbar0)...", 300000);
        QApplication::restoreOverrideCursor();
        if (res.first != 0) {
            QString detail = cleanOutput(res.second);
            if (detail.isEmpty()) detail = "Check the Internet connection and try again.";
            QMessageBox::warning(this, APP_NAME, "The QR code reader was not installed.\n\n" + detail);
            return false;
        }
        return true;
    }

    void resumeScanning() {
        if (closing_) return;
        paused_ = false;
        if (!cameras_.isEmpty()) {
            setStatus("Looking for a Wi-Fi QR code...");
            startCamera();
        } else {
            setStatus("Click Choose picture... to scan a Wi-Fi QR code from a picture file.");
        }
    }

    void stopCamera() {
        camTimer_->stop();
        if (stream_) {
            stream_->stop();
            stream_.reset();
        }
        streamName_.clear();
    }

    void startCamera() {
        if (closing_ || paused_ || busyConnect_ || cameras_.isEmpty()) return;
        stopCamera();
        QJsonObject dev = cameras_.at(camIndex_ % cameras_.size()).toObject();
        camera_ = dev.value("device").toString();
        streamName_ = dev.value("name").toString();
        if (streamName_.isEmpty()) streamName_ = camera_;
        stream_ = std::make_unique<CameraStream>(camera_.toStdString());
        if (!stream_->start()) {
            QString err = QString::fromStdString(stream_->error());
            stream_.reset();
            onCameraError(err.isEmpty() ? "The camera did not start." : err);
            return;
        }
        lastSeq_ = 0;
        framesSeen_ = 0;
        lastStatusMs_ = 0;
        camTimer_->start();
    }

    void pollCamera() {
        if (closing_ || paused_ || busyConnect_ || !stream_) return;
        auto wf = stream_->waitFrame(lastSeq_, 0.0);
        lastSeq_ = wf.first;
        if (wf.second.empty()) {
            if (stream_->ended()) {
                QString err = QString::fromStdString(stream_->error());
                onCameraError(err.isEmpty() ? "The camera did not send a picture." : err);
            }
            return;
        }
        camFails_ = 0;
        ++framesSeen_;
        QImage img(wf.second.data(), CAM_W, CAM_H, CAM_W * 3, QImage::Format_RGB888);
        if (preview_->width() > 40)
            preview_->setPixmap(QPixmap::fromImage(img.scaled(preview_->size(), Qt::KeepAspectRatio, Qt::FastTransformation)));
        if (framesSeen_ < 4) return;
        std::vector<uint8_t> gray((size_t)CAM_W * CAM_H);
        for (size_t i = 0; i < gray.size() && i * 3 + 1 < wf.second.size(); ++i) gray[i] = wf.second[i * 3 + 1];
        std::vector<std::string> texts = decodeGray(CAM_W, CAM_H, gray.data(), gray.size());
        for (const std::string &item : texts) {
            WifiQr w = parseWifiQr(item);
            if (w.ok) {
                handleFound(w, QPixmap());
                return;
            }
        }
        qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (now - lastStatusMs_ < 1000) return;
        lastStatusMs_ = now;
        if (!texts.empty())
            setStatus("This QR code is not a Wi-Fi QR code. Look for a QR code with the text WIFI: in it.");
        else
            setStatus(QString("Looking for a Wi-Fi QR code... (%1)").arg(streamName_));
    }

    void onCameraError(const QString &message) {
        if (closing_ || paused_ || busyConnect_) return;
        QString name = streamName_.isEmpty() ? "camera" : streamName_;
        stopCamera();
        ++camFails_;
        QString low = message.toLower();
        if (low.contains("in use")) {
            setStatus("The camera is in use by another app. Waiting for the camera...");
        } else if (low.contains("permission")) {
            setStatus("No permission to use the camera.");
        } else if (camFails_ >= 8) {
            setStatus(QString("The camera did not work (%1). Click Choose picture... to use a picture of the QR code.").arg(name));
            if (cameras_.size() > 1) {
                camFails_ = 0;
                ++camIndex_;
                QTimer::singleShot(600, this, [this] { startCamera(); });
            }
            return;
        } else {
            setStatus("Waiting for the camera...");
        }
        if (cameras_.size() > 1 && camFails_ % 4 == 0) ++camIndex_;
        QTimer::singleShot(900, this, [this] { startCamera(); });
    }

    void choosePicture() {
        if (busyConnect_) return;
        QString start = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
        if (start.isEmpty() || !QDir(start).exists()) start = QDir::homePath();
        QString path = QFileDialog::getOpenFileName(
            this, "Choose a Wi-Fi QR code picture", start,
            "Pictures (*.png *.jpg *.jpeg *.jfif *.webp *.bmp *.gif *.ppm *.pgm *.pnm);;All files (*)",
            nullptr, QFileDialog::DontUseNativeDialog);
        if (!path.isEmpty()) scanPictureFile(path);
    }

    void afterPictureProblem(const QString &message) {
        if (!cameras_.isEmpty() && !closing_) {
            resumeScanning();
        } else {
            setStatus(message + (cameras_.isEmpty() ? "" : " Click Choose picture... to try again."));
        }
    }

    void scanPictureFile(const QString &path) {
        if (busyConnect_) return;
        paused_ = true;
        stopCamera();
        preview_->setText("Reading the picture...");
        setStatus("Reading the picture...");
        QApplication::setOverrideCursor(Qt::WaitCursor);
        QApplication::processEvents();
        ScanResult result = scanPicture(path.toStdString());
        QApplication::restoreOverrideCursor();
        if (!result.ok) {
            QString err = QString::fromStdString(result.error);
            QMessageBox::warning(this, APP_NAME, err.isEmpty() ? "The picture could not be read." : err);
            afterPictureProblem("The picture could not be read. Choose another picture.");
            return;
        }
        QPixmap pix(path);
        if (result.found && result.wifi.ok) {
            if (!pix.isNull() && preview_->width() > 40)
                preview_->setPixmap(pix.scaled(preview_->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
            handleFound(result.wifi, pix);
            return;
        }
        if (result.found) {
            QString err = QString::fromStdString(result.wifi.error);
            if (err.isEmpty()) err = "This QR code is not a Wi-Fi QR code.";
            QMessageBox::information(this, APP_NAME, err);
            afterPictureProblem("This QR code is not a Wi-Fi QR code.");
            return;
        }
        QMessageBox::information(this, APP_NAME, "No QR code was found in this picture.\n\nUse a clear, sharp picture of the Wi-Fi QR code.");
        afterPictureProblem("No QR code was found in the picture. Choose another picture.");
    }

    void handleFound(const WifiQr &wifi, const QPixmap &pix) {
        if (closing_ || busyConnect_) return;
        paused_ = true;
        stopCamera();
        QString ssid = QString::fromStdString(wifi.ssid);
        QString security = wifi.security.empty() ? "Open" : QString::fromStdString(wifi.security);
        setStatus(QString("Found Wi-Fi network: \"%1\"").arg(ssid));
        if (!pix.isNull() && preview_->width() > 40)
            preview_->setPixmap(pix.scaled(preview_->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        if (noConnect_) {
            QMessageBox::information(this, APP_NAME,
                QString("Wi-Fi network: \"%1\"\nSecurity: %2\nPassword: %3")
                    .arg(ssid, security, wifi.password.empty() ? "(none)" : QString::fromStdString(wifi.password)));
            afterPictureProblem("Scan the next QR code.");
            return;
        }
        auto answer = QMessageBox::question(
            this, APP_NAME,
            QString("Found Wi-Fi network: \"%1\"\nSecurity: %2\n\nConnect to this network now?").arg(ssid, security),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
        if (answer != QMessageBox::Yes) {
            afterPictureProblem("Scan the QR code when you are ready.");
            return;
        }
        connectWifi(wifi);
    }

    void connectWifi(const WifiQr &wifi) {
        QString ssid = QString::fromStdString(wifi.ssid);
        QString password = QString::fromStdString(wifi.password);
        QStringList args = {helperPath(), "connect", ssid};
        if (wifi.hidden) args << "hidden";
        const QString sudo = sudoPath();
        if (sudo.isEmpty()) {
            QMessageBox::warning(this, APP_NAME, "sudo is not installed, so sabyOS cannot change network settings.");
            afterPictureProblem("Cancelled. The Wi-Fi connection was not changed.");
            return;
        }
        if (sudoOk_ < 0) sudoOk_ = sudoNoPasswd(sudo) ? 1 : 0;
        QStringList cmd;
        if (sudoOk_ == 1) {
            cmd.clear(); cmd << sudo << "-n"; cmd += args;
        } else {
            QString user = qEnvironmentVariable("USER", "user");
            if (struct passwd *pw = ::getpwuid(::getuid())) user = QString::fromLocal8Bit(pw->pw_name);
            bool ok = false;
            QString admin = QInputDialog::getText(
                this, "Administrator password",
                QString("Enter the password for %1\nto connect to Wi-Fi:").arg(user),
                QLineEdit::Password, QString(), &ok);
            if (!ok || admin.isEmpty()) {
                afterPictureProblem("Cancelled. The Wi-Fi connection was not changed.");
                return;
            }
            SyncResult vr = runSync({sudo, "-S", "-p", "", "-v"}, admin.toUtf8() + "\n", 15000);
            if (vr.code != 0) {
                QString low = vr.out.toLower();
                QString detail = "The administrator password is not correct.";
                if (low.contains("not in the sudoers")) detail = "This user cannot use sudo on this computer.";
                QMessageBox::warning(this, "Administrator password", detail);
                sudoOk_ = -1;
                afterPictureProblem("Cancelled. The Wi-Fi connection was not changed.");
                return;
            }
            sudoOk_ = 0;
            cmd.clear(); cmd << sudo << "-n"; cmd += args;
        }
        QByteArray stdinData;
        if (wifi.open || password.isEmpty()) stdinData = "\n";
        else stdinData = password.toUtf8() + "\n";
        busyConnect_ = true;
        btnPicture_->setEnabled(false);
        setStatus(QString("Connecting to \"%1\"... Please wait.").arg(ssid));
        auto res = runProcess(cmd, stdinData, QString("Connecting to \"%1\"...").arg(ssid), 300000);
        busyConnect_ = false;
        btnPicture_->setEnabled(true);
        if (closing_) return;
        QJsonObject data = parseJsonText(res.second);
        bool ok = data.value("ok").toBool() || (res.first == 0 && !data.contains("ok"));
        if (ok) {
            setStatus(QString("Connected to \"%1\".").arg(ssid));
            QMessageBox::information(this, APP_NAME, QString("Connected to \"%1\".").arg(ssid));
            close();
            return;
        }
        QString err = data.value("error").toString();
        if (err.isEmpty()) err = cleanOutput(res.second);
        if (err.isEmpty()) err = "Check the Wi-Fi password and try again.";
        QString report = data.value("report").toString();
        if (!report.isEmpty()) {
            QString shown = report;
            QString home = QDir::homePath();
            if (!home.isEmpty() && shown.startsWith(home + "/")) shown = "~/" + shown.mid(home.size() + 1);
            err += "\n\nDetails are saved in:\n" + shown;
        }
        QMessageBox::warning(this, APP_NAME, QString("Could not connect to \"%1\".\n\n%2").arg(ssid, err));
        afterPictureProblem("Could not connect. Scan the QR code again or choose another picture.");
    }

    QString imagePath_;
    bool noConnect_ = false;
    QJsonObject support_;
    QJsonArray cameras_;
    int camIndex_ = 0;
    int camFails_ = 0;
    std::unique_ptr<CameraStream> stream_;
    QString camera_;
    QString streamName_;
    QTimer *camTimer_ = nullptr;
    int lastSeq_ = 0;
    int framesSeen_ = 0;
    qint64 lastStatusMs_ = 0;
    bool paused_ = true;
    bool closing_ = false;
    bool busyConnect_ = false;
    int sudoOk_ = -1;
    QLabel *preview_ = nullptr;
    QLabel *status_ = nullptr;
    QPushButton *btnPicture_ = nullptr;
};

static QString helpText() {
    return QStringLiteral(
        "sabyOS Wi-Fi QR Scanner.\n\n"
        "Point the camera at a Wi-Fi QR code (on a phone, card or router label) or\n"
        "choose a picture of the QR code. The app reads the network name (SSID) and\n"
        "password, then connects with NetworkManager.\n\n"
        "Usage:\n"
        "  sabyos-wifi-qr                  scan with the camera\n"
        "  sabyos-wifi-qr --image FILE     scan a picture file\n"
        "  sabyos-wifi-qr --no-connect     only show the Wi-Fi details from the QR code\n\n"
        "Needs: ffmpeg (installed), libzbar0 (installed on new sabyOS images, or\n"
        "installed on demand from this app).");
}

int main(int argc, char **argv) {
    QString imagePath;
    bool noConnect = false;
    for (int i = 1; i < argc; ++i) {
        QString a = QString::fromLocal8Bit(argv[i]);
        if (a == "--image" && i + 1 < argc) {
            imagePath = QString::fromLocal8Bit(argv[++i]);
        } else if (a == "--no-connect") {
            noConnect = true;
        } else if (a == "-h" || a == "--help") {
            std::printf("%s\n", helpText().toLocal8Bit().constData());
            return 0;
        }
    }
    QApplication app(argc, argv);
    app.setApplicationName(APP_NAME);
    app.setFont(QFont("Ubuntu", 10));
    QrWindow win(imagePath, noConnect);
    win.show();
    return app.exec();
}

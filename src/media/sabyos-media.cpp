// sabyOS Media: a light viewer for pictures, music and videos.
//
// C++ / Qt5 Widgets rewrite of the PyQt5 viewer (no Python).
// Pictures are drawn by Qt (PNG, JPEG, GIF, BMP, WebP, TIFF, ICO, SVG).
// Audio and video files play with ffplay (FFmpeg). Video tries to show
// inside the window; if the graphics driver does not let it, the video opens
// in its own small window.
//
// Usage:
//   sabyos-media [FILE ...]     open the viewer with the first file
//   sabyos-media --info FILE    print details about a media file (no window)
//   sabyos-media --help         show this help
#include <QtCore>
#include <QtGui>
#include <QtWidgets>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <signal.h>
#include <sys/types.h>

static const QString APP_NAME = QStringLiteral("sabyOS Media");

static const QStringList IMAGE_EXT = {
    "png", "jpg", "jpeg", "jpe", "jfif", "bmp", "gif", "webp", "tif", "tiff",
    "ico", "ppm", "pgm", "pbm", "svg", "svgz", "xpm"};
static const QStringList AUDIO_EXT = {
    "mp3", "ogg", "oga", "opus", "flac", "wav", "m4a", "aac", "wma", "mka",
    "mid", "midi", "aif", "aiff", "amr", "ape", "wv"};
static const QStringList VIDEO_EXT = {
    "mp4", "m4v", "mkv", "webm", "avi", "mov", "wmv", "flv", "mpg", "mpeg",
    "3gp", "ogv", "ts", "m2ts", "vob", "divx", "rm", "rmvb", "asf", "mts"};

static double nowSeconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

static QString findTool(const QString &name) {
    const QString found = QStandardPaths::findExecutable(name);
    if (!found.isEmpty()) return found;
    for (const QString &folder : QStringList{"/usr/bin", "/usr/local/bin", "/bin", "/snap/bin"}) {
        const QString path = folder + QLatin1Char('/') + name;
        QFileInfo fi(path);
        if (fi.isFile() && fi.isExecutable()) return path;
    }
    return QString();
}

static QString mediaKind(const QString &path) {
    const QString ext = QFileInfo(path).suffix().toLower();
    if (IMAGE_EXT.contains(ext)) return QStringLiteral("image");
    if (AUDIO_EXT.contains(ext)) return QStringLiteral("audio");
    if (VIDEO_EXT.contains(ext)) return QStringLiteral("video");
    return QStringLiteral("unknown");
}

static QString humanSize(qint64 bytes) {
    double num = (double)bytes;
    const char *units[] = {"B", "KB", "MB", "GB"};
    for (int i = 0; i < 4; ++i) {
        if (num < 1024.0 || i == 3) {
            if (i == 0) return QStringLiteral("%1 B").arg((qint64)num);
            return QStringLiteral("%1 %2").arg(QString::number(num, 'f', 1), QString::fromLatin1(units[i]));
        }
        num /= 1024.0;
    }
    return QStringLiteral("?");
}

static QString humanTime(double seconds) {
    if (!std::isfinite(seconds)) return QStringLiteral("0:00");
    const long total = (long)seconds;
    const long hours = total / 3600;
    const long rest = total % 3600;
    const long minutes = rest / 60;
    const long secs = rest % 60;
    if (hours > 0)
        return QStringLiteral("%1:%2:%3")
            .arg(hours)
            .arg(minutes, 2, 10, QLatin1Char('0'))
            .arg(secs, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2").arg(minutes).arg(secs, 2, 10, QLatin1Char('0'));
}

struct MediaInfo {
    double duration = 0.0;
    QString title, artist, codec, type;
    int width = 0;
    int height = 0;
};

static MediaInfo probe(const QString &path) {
    MediaInfo info;
    info.type = mediaKind(path);
    const QString ffprobe = findTool(QStringLiteral("ffprobe"));
    if (ffprobe.isEmpty()) return info;
    QProcess proc;
    proc.setProgram(ffprobe);
    proc.setArguments({QStringLiteral("-v"), QStringLiteral("error"),
                       QStringLiteral("-show_entries"),
                       QStringLiteral("format=duration:format_tags=title,artist:stream=codec_type,codec_name,width,height"),
                       QStringLiteral("-of"), QStringLiteral("json"), path});
    proc.setStandardInputFile(QProcess::nullDevice());
    proc.setStandardErrorFile(QProcess::nullDevice());
    proc.start();
    if (!proc.waitForStarted(3000)) return info;
    if (!proc.waitForFinished(20000)) {
        proc.kill();
        proc.waitForFinished(1000);
        return info;
    }
    const QByteArray out = proc.readAllStandardOutput();
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(out, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return info;
    const QJsonObject root = doc.object();
    const QJsonObject fmt = root.value(QStringLiteral("format")).toObject();
    const QJsonObject tags = fmt.value(QStringLiteral("tags")).toObject();
    info.duration = fmt.value(QStringLiteral("duration")).toVariant().toDouble();
    QString title = tags.value(QStringLiteral("title")).toString();
    if (title.isEmpty()) title = tags.value(QStringLiteral("TITLE")).toString();
    QString artist = tags.value(QStringLiteral("artist")).toString();
    if (artist.isEmpty()) artist = tags.value(QStringLiteral("ARTIST")).toString();
    info.title = title;
    info.artist = artist;
    bool hasVideo = false;
    const QJsonArray streams = root.value(QStringLiteral("streams")).toArray();
    for (const QJsonValue &sv : streams) {
        const QJsonObject stream = sv.toObject();
        const QString codecType = stream.value(QStringLiteral("codec_type")).toString();
        if (codecType == QLatin1String("video") && !hasVideo) {
            hasVideo = true;
            info.width = stream.value(QStringLiteral("width")).toInt();
            info.height = stream.value(QStringLiteral("height")).toInt();
            info.codec = stream.value(QStringLiteral("codec_name")).toString();
        } else if (codecType == QLatin1String("audio") && info.codec.isEmpty()) {
            info.codec = stream.value(QStringLiteral("codec_name")).toString();
        }
    }
    if (hasVideo && info.type != QLatin1String("image"))
        info.type = QStringLiteral("video");
    else if (info.duration != 0.0 && info.type != QLatin1String("image") &&
             info.type != QLatin1String("video"))
        info.type = QStringLiteral("audio");
    return info;
}

static int printInfo(const QString &path) {
    QFileInfo fi(path);
    if (!fi.isFile()) {
        std::printf("File not found: %s\n", path.toLocal8Bit().constData());
        return 1;
    }
    const MediaInfo info = probe(path);
    std::printf("File:      %s\n", fi.fileName().toLocal8Bit().constData());
    std::printf("Type:      %s\n", info.type.toLocal8Bit().constData());
    std::printf("Size:      %s\n", humanSize(fi.size()).toLocal8Bit().constData());
    if (info.width && info.height)
        std::printf("Size (px): %dx%d\n", info.width, info.height);
    if (info.duration != 0.0)
        std::printf("Length:    %s\n", humanTime(info.duration).toLocal8Bit().constData());
    if (!info.codec.isEmpty())
        std::printf("Codec:     %s\n", info.codec.toLocal8Bit().constData());
    if (!info.title.isEmpty())
        std::printf("Title:     %s\n", info.title.toLocal8Bit().constData());
    if (!info.artist.isEmpty())
        std::printf("Artist:    %s\n", info.artist.toLocal8Bit().constData());
    if ((info.type == QLatin1String("audio") || info.type == QLatin1String("video")) &&
        findTool(QStringLiteral("ffplay")).isEmpty())
        std::printf("Note:      ffplay (FFmpeg) is not installed, so this file cannot play.\n");
    return 0;
}

// ---------------------------------------------------------------------------
// GUI
// ---------------------------------------------------------------------------

class MediaWindow : public QMainWindow {
public:
    MediaWindow() {
        setWindowTitle(APP_NAME);
        resize(1000, 700);
        setMinimumSize(640, 420);
        setAcceptDrops(true);
        buildUi();
        timer_ = new QTimer(this);
        timer_->setInterval(250);
        connect(timer_, &QTimer::timeout, this, [this]() { tick(); });
    }

    ~MediaWindow() override { stopMedia(); }

    void setFiles(const QStringList &pathsIn, int playIndex = 0) {
        QStringList paths;
        for (const QString &p : pathsIn) {
            QFileInfo fi(p);
            if (fi.isFile()) paths.append(fi.absoluteFilePath());
        }
        files_ = paths;
        list_->clear();
        for (const QString &p : paths) list_->addItem(QFileInfo(p).fileName());
        if (!paths.isEmpty()) {
            openIndex(std::min(playIndex, (int)paths.size() - 1));
        } else {
            status_->showMessage(QStringLiteral("No media files found."));
        }
    }

    void setFolder(const QString &folder, const QString &playPath = QString()) {
        QDir dir(folder);
        QStringList names = dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::System |
                                              QDir::NoDotAndDotDot,
                                          QDir::Name);
        names.sort();
        QStringList paths;
        for (const QString &name : names) {
            const QString full = dir.filePath(name);
            QFileInfo fi(full);
            if (!fi.isFile()) continue;
            if (!IMAGE_EXT.contains(fi.suffix().toLower()) &&
                !AUDIO_EXT.contains(fi.suffix().toLower()) &&
                !VIDEO_EXT.contains(fi.suffix().toLower()))
                continue;
            paths.append(full);
        }
        if (paths.isEmpty()) {
            status_->showMessage(QStringLiteral("No pictures, music or videos in this folder."));
            return;
        }
        int index = 0;
        if (!playPath.isEmpty()) {
            const QString target = QFileInfo(playPath).absoluteFilePath();
            QStringList abs;
            for (const QString &p : paths) abs.append(QFileInfo(p).absoluteFilePath());
            const int found = abs.indexOf(target);
            if (found >= 0) index = found;
            else paths.prepend(target);
        }
        setFiles(paths, index);
    }

protected:
    void closeEvent(QCloseEvent *event) override {
        stopMedia();
        QMainWindow::closeEvent(event);
    }
    void dragEnterEvent(QDragEnterEvent *event) override {
        if (event->mimeData()->hasUrls()) event->acceptProposedAction();
    }
    void dropEvent(QDropEvent *event) override {
        QStringList paths;
        for (const QUrl &u : event->mimeData()->urls())
            if (u.isLocalFile()) paths.append(u.toLocalFile());
        if (paths.isEmpty()) return;
        if (paths.size() == 1 && QFileInfo(paths.first()).isDir())
            setFolder(paths.first());
        else
            setFolder(QFileInfo(paths.first()).absolutePath(), paths.first());
    }
    bool eventFilter(QObject *obj, QEvent *event) override {
        if (obj == imageLabel_ && mode_ == QLatin1String("image")) {
            if (event->type() == QEvent::Resize) drawImage();
            if (event->type() == QEvent::Wheel) {
                auto *we = static_cast<QWheelEvent *>(event);
                setZoom(we->angleDelta().y() > 0 ? 1.15 : 0.85);
                return true;
            }
        }
        return QMainWindow::eventFilter(obj, event);
    }

private:
    QStringList files_;
    int index_ = -1;
    QString mode_ = QStringLiteral("none");
    QImage image_;
    QImage origImage_;
    double zoom_ = 0.0;
    QProcess *proc_ = nullptr;
    bool embedded_ = false;
    bool paused_ = false;
    double startOffset_ = 0.0;
    double startTime_ = 0.0;
    double pauseTime_ = 0.0;
    double duration_ = 0.0;
    MediaInfo info_;
    QTimer *timer_ = nullptr;

    QStackedWidget *stack_ = nullptr;
    QLabel *imageLabel_ = nullptr;
    QWidget *playerPage_ = nullptr;
    QWidget *videoHolder_ = nullptr;
    QFrame *videoFrame_ = nullptr;
    QWidget *audioCard_ = nullptr;
    QLabel *audioTitle_ = nullptr;
    QLabel *audioMeta_ = nullptr;
    QPushButton *prevBtn_ = nullptr;
    QPushButton *nextBtn_ = nullptr;
    QPushButton *playBtn_ = nullptr;
    QPushButton *stopBtn_ = nullptr;
    QPushButton *fitBtn_ = nullptr;
    QPushButton *zoomInBtn_ = nullptr;
    QPushButton *zoomOutBtn_ = nullptr;
    QPushButton *rotateBtn_ = nullptr;
    QLabel *timeLabel_ = nullptr;
    QSlider *slider_ = nullptr;
    QListWidget *list_ = nullptr;
    QStatusBar *status_ = nullptr;

    void buildUi() {
        QWidget *central = new QWidget(this);
        setCentralWidget(central);
        QVBoxLayout *root = new QVBoxLayout(central);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(0);

        stack_ = new QStackedWidget();
        root->addWidget(stack_, 1);

        imageLabel_ = new QLabel();
        imageLabel_->setAlignment(Qt::AlignCenter);
        imageLabel_->setMinimumSize(200, 150);
        imageLabel_->setStyleSheet(QStringLiteral("background-color: #06100b; color: #9fc7b0;"));
        imageLabel_->setText(QStringLiteral("Open a picture, music file or video.\n\nFile > Open, or drag a file here."));
        imageLabel_->installEventFilter(this);
        stack_->addWidget(imageLabel_);

        playerPage_ = new QWidget();
        QVBoxLayout *pl = new QVBoxLayout(playerPage_);
        pl->setContentsMargins(0, 0, 0, 0);
        pl->setSpacing(0);
        videoHolder_ = new QWidget();
        QVBoxLayout *vh = new QVBoxLayout(videoHolder_);
        vh->setContentsMargins(0, 0, 0, 0);
        videoFrame_ = new QFrame();
        videoFrame_->setStyleSheet(QStringLiteral("background-color: #000000;"));
        videoFrame_->setMinimumHeight(240);
        vh->addWidget(videoFrame_);
        pl->addWidget(videoHolder_, 1);
        audioCard_ = new QWidget();
        QVBoxLayout *ac = new QVBoxLayout(audioCard_);
        ac->setAlignment(Qt::AlignCenter);
        ac->setSpacing(8);
        audioTitle_ = new QLabel();
        audioTitle_->setAlignment(Qt::AlignCenter);
        audioTitle_->setStyleSheet(QStringLiteral("font-size: 16pt; font-weight: 600;"));
        audioMeta_ = new QLabel();
        audioMeta_->setAlignment(Qt::AlignCenter);
        ac->addWidget(audioTitle_);
        ac->addWidget(audioMeta_);
        pl->addWidget(audioCard_, 1);
        stack_->addWidget(playerPage_);

        QHBoxLayout *controls = new QHBoxLayout();
        controls->setContentsMargins(10, 6, 10, 6);
        controls->setSpacing(6);
        prevBtn_ = new QPushButton(QStringLiteral("Previous"));
        nextBtn_ = new QPushButton(QStringLiteral("Next"));
        playBtn_ = new QPushButton(QStringLiteral("Pause"));
        stopBtn_ = new QPushButton(QStringLiteral("Stop"));
        fitBtn_ = new QPushButton(QStringLiteral("Fit window"));
        zoomInBtn_ = new QPushButton(QStringLiteral("Zoom +"));
        zoomOutBtn_ = new QPushButton(QStringLiteral("Zoom -"));
        rotateBtn_ = new QPushButton(QStringLiteral("Rotate"));
        timeLabel_ = new QLabel();
        slider_ = new QSlider(Qt::Horizontal);
        slider_->setRange(0, 1000);
        slider_->setMaximumWidth(320);
        connect(slider_, &QSlider::sliderReleased, this, [this]() { seek(); });
        connect(prevBtn_, &QPushButton::clicked, this, [this]() { step(-1); });
        connect(nextBtn_, &QPushButton::clicked, this, [this]() { step(1); });
        connect(playBtn_, &QPushButton::clicked, this, [this]() { togglePause(); });
        connect(stopBtn_, &QPushButton::clicked, this, [this]() { stopMedia(); });
        connect(fitBtn_, &QPushButton::clicked, this, [this]() { fitImage(); });
        connect(zoomInBtn_, &QPushButton::clicked, this, [this]() { setZoom(1.25); });
        connect(zoomOutBtn_, &QPushButton::clicked, this, [this]() { setZoom(0.8); });
        connect(rotateBtn_, &QPushButton::clicked, this, [this]() { rotateImage(); });
        for (QWidget *w : QList<QWidget *>{prevBtn_, nextBtn_, playBtn_, stopBtn_, timeLabel_,
                                           (QWidget *)slider_, fitBtn_, zoomInBtn_, zoomOutBtn_,
                                           rotateBtn_})
            controls->addWidget(w);
        controls->addStretch(1);
        root->addLayout(controls);

        list_ = new QListWidget();
        list_->setMaximumHeight(118);
        connect(list_, &QListWidget::itemActivated, this,
                [this](QListWidgetItem *item) { listActivated(item); });
        connect(list_, &QListWidget::itemClicked, this,
                [this](QListWidgetItem *item) { listActivated(item); });
        root->addWidget(list_);

        status_ = statusBar();
        status_->showMessage(QStringLiteral("Ready"));

        QMenu *fileMenu = menuBar()->addMenu(QStringLiteral("&File"));
        QAction *actOpen = new QAction(QStringLiteral("&Open file..."), this);
        actOpen->setShortcut(QKeySequence(QStringLiteral("Ctrl+O")));
        connect(actOpen, &QAction::triggered, this, [this]() { openDialog(); });
        fileMenu->addAction(actOpen);
        QAction *actFolder = new QAction(QStringLiteral("Open &folder..."), this);
        connect(actFolder, &QAction::triggered, this, [this]() { openFolderDialog(); });
        fileMenu->addAction(actFolder);
        fileMenu->addSeparator();
        QAction *actQuit = new QAction(QStringLiteral("&Quit"), this);
        actQuit->setShortcut(QKeySequence(QStringLiteral("Ctrl+Q")));
        connect(actQuit, &QAction::triggered, this, [this]() { close(); });
        fileMenu->addAction(actQuit);

        QMenu *viewMenu = menuBar()->addMenu(QStringLiteral("&View"));
        struct ViewItem { const char *label; const char *key; std::function<void()> slot; };
        const QVector<QPair<QString, QPair<QString, std::function<void()>>>> viewItems = {
            {QStringLiteral("Zoom in"), {QStringLiteral("Ctrl++"), [this]() { setZoom(1.25); }}},
            {QStringLiteral("Zoom out"), {QStringLiteral("Ctrl+-"), [this]() { setZoom(0.8); }}},
            {QStringLiteral("Fit to window"), {QStringLiteral("Ctrl+0"), [this]() { fitImage(); }}},
            {QStringLiteral("Rotate right"), {QStringLiteral("Ctrl+R"), [this]() { rotateImage(); }}},
            {QStringLiteral("Next file"), {QStringLiteral("Right"), [this]() { step(1); }}},
            {QStringLiteral("Previous file"), {QStringLiteral("Left"), [this]() { step(-1); }}}};
        for (const auto &entry : viewItems) {
            QAction *act = new QAction(entry.first, this);
            act->setShortcut(QKeySequence(entry.second.first));
            auto slot = entry.second.second;
            connect(act, &QAction::triggered, this, [slot]() { slot(); });
            viewMenu->addAction(act);
        }

        QMenu *helpMenu = menuBar()->addMenu(QStringLiteral("&Help"));
        QAction *about = new QAction(QStringLiteral("&About sabyOS Media"), this);
        connect(about, &QAction::triggered, this, [this]() { showAbout(); });
        helpMenu->addAction(about);

        showControls();
    }

    void showControls() {
        const bool isImage = (mode_ == QLatin1String("image"));
        for (QWidget *w : QList<QWidget *>{fitBtn_, zoomInBtn_, zoomOutBtn_, rotateBtn_})
            w->setVisible(isImage);
        const bool isMedia = (mode_ == QLatin1String("audio") || mode_ == QLatin1String("video"));
        for (QWidget *w : QList<QWidget *>{playBtn_, stopBtn_, (QWidget *)slider_, timeLabel_})
            w->setVisible(isMedia);
        playBtn_->setText(paused_ ? QStringLiteral("Resume") : QStringLiteral("Pause"));
    }

    void openDialog() {
        const QString filter = QStringLiteral(
            "Media files (*.png *.jpg *.jpeg *.gif *.webp *.bmp *.svg *.ico *.tif *.tiff "
            "*.mp3 *.ogg *.opus *.flac *.wav *.m4a *.aac *.mp4 *.mkv *.webm *.avi *.mov *.wmv *.flv *.ogv);;"
            "Pictures (*.png *.jpg *.jpeg *.gif *.webp *.bmp *.svg *.ico *.tif *.tiff);;"
            "Audio (*.mp3 *.ogg *.opus *.flac *.wav *.m4a *.aac);;"
            "Video (*.mp4 *.mkv *.webm *.avi *.mov *.wmv *.flv *.ogv);;All files (*)");
        const QString path = QFileDialog::getOpenFileName(
            this, QStringLiteral("Open a picture, music file or video"),
            QDir::homePath(), filter, nullptr, QFileDialog::DontUseNativeDialog);
        if (!path.isEmpty()) setFolder(QFileInfo(path).absolutePath(), path);
    }

    void openFolderDialog() {
        const QString folder = QFileDialog::getExistingDirectory(
            this, QStringLiteral("Open a folder"), QDir::homePath(),
            QFileDialog::ShowDirsOnly | QFileDialog::DontUseNativeDialog);
        if (!folder.isEmpty()) setFolder(folder);
    }

    void listActivated(QListWidgetItem *item) {
        if (!item) return;
        const int row = list_->row(item);
        if (row >= 0 && row < files_.size() && row != index_) openIndex(row);
    }

    void step(int delta) {
        if (files_.isEmpty()) return;
        const int n = files_.size();
        openIndex(((index_ + delta) % n + n) % n);
    }

    void openIndex(int index) {
        stopMedia();
        index_ = index;
        list_->setCurrentRow(index_);
        if (index_ < 0 || index_ >= files_.size()) return;
        const QString path = files_.at(index_);
        QString kind = mediaKind(path);
        setWindowTitle(QFileInfo(path).fileName() + QStringLiteral(" - ") + APP_NAME);
        if (kind == QLatin1String("unknown") || kind == QLatin1String("image")) {
            if (showImage(path)) return;
            kind = findTool(QStringLiteral("ffplay")).isEmpty() ? QStringLiteral("image")
                                                                : QStringLiteral("video");
        }
        if (kind == QLatin1String("audio") || kind == QLatin1String("video")) {
            if (findTool(QStringLiteral("ffplay")).isEmpty()) {
                QMessageBox::warning(
                    this, APP_NAME,
                    QStringLiteral("ffplay (FFmpeg) is not installed.\n\nPictures still work. "
                                   "To play music and videos, install FFmpeg:\n    sudo apt-get install ffmpeg"));
                mode_ = QStringLiteral("none");
                showControls();
                return;
            }
            playMedia(path, kind);
        }
    }

    bool showImage(const QString &path) {
        QImageReader reader(path);
        reader.setAutoTransform(true);
        const QImage image = reader.read();
        if (image.isNull()) return false;
        image_ = image;
        mode_ = QStringLiteral("image");
        zoom_ = 0.0;
        origImage_ = image;
        stack_->setCurrentIndex(0);
        showControls();
        drawImage();
        status_->showMessage(QStringLiteral("%1  \u2022  %2x%3  \u2022  %4")
                                 .arg(QFileInfo(path).fileName())
                                 .arg(image.width())
                                 .arg(image.height())
                                 .arg(humanSize(QFileInfo(path).size())));
        return true;
    }

    void drawImage() {
        if (image_.isNull()) return;
        const QSize target = imageLabel_->size();
        QPixmap pix;
        if (zoom_ <= 0.0) {
            pix = QPixmap::fromImage(image_).scaled(target, Qt::KeepAspectRatio,
                                                    Qt::SmoothTransformation);
        } else {
            const int w = std::max(1, (int)(image_.width() * zoom_));
            const int h = std::max(1, (int)(image_.height() * zoom_));
            pix = QPixmap::fromImage(image_).scaled(w, h, Qt::KeepAspectRatio,
                                                    Qt::SmoothTransformation);
        }
        imageLabel_->setPixmap(pix);
    }

    void fitImage() {
        zoom_ = 0.0;
        drawImage();
    }

    void setZoom(double factor) {
        if (mode_ != QLatin1String("image") || image_.isNull()) return;
        if (zoom_ <= 0.0) {
            const double base = std::min(imageLabel_->width() / (double)std::max(1, image_.width()),
                                         imageLabel_->height() / (double)std::max(1, image_.height()));
            zoom_ = std::max(0.05, base);
        }
        zoom_ = std::max(0.05, std::min(20.0, zoom_ * factor));
        drawImage();
    }

    void rotateImage() {
        if (mode_ != QLatin1String("image") || image_.isNull()) return;
        QTransform transform;
        transform.rotate(90);
        image_ = image_.transformed(transform);
        drawImage();
    }

    void playMedia(const QString &path, const QString &kind, double start = 0.0, bool embedded = true) {
        stopMedia();
        const QString ffplay = findTool(QStringLiteral("ffplay"));
        if (ffplay.isEmpty()) {
            QMessageBox::warning(this, APP_NAME,
                                 QStringLiteral("ffplay (FFmpeg) is not installed."));
            return;
        }
        info_ = probe(path);
        duration_ = info_.duration;
        mode_ = kind;
        paused_ = false;
        audioTitle_->setText(info_.title.isEmpty() ? QFileInfo(path).fileName() : info_.title);
        QString meta = QFileInfo(path).fileName();
        if (!info_.artist.isEmpty()) meta += QStringLiteral("  \u2022  ") + info_.artist;
        if (info_.duration != 0.0) meta += QStringLiteral("  \u2022  ") + humanTime(info_.duration);
        if (info_.width && kind == QLatin1String("video"))
            meta += QStringLiteral("  \u2022  %1x%2").arg(info_.width).arg(info_.height);
        audioMeta_->setText(meta);
        stack_->setCurrentIndex(1);
        const bool isVideo = (kind == QLatin1String("video"));
        videoHolder_->setVisible(isVideo);
        audioCard_->setVisible(!isVideo);
        showControls();
        QStringList args;
        args << QStringLiteral("-autoexit") << QStringLiteral("-loglevel") << QStringLiteral("error");
        if (!isVideo) args << QStringLiteral("-nodisp");
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        embedded_ = false;
        if (isVideo && embedded) {
            videoFrame_->setAttribute(Qt::WA_NativeWindow);
            videoFrame_->show();
            QApplication::processEvents();
            const WId wid = videoFrame_->winId();
            const int w = std::max(320, videoFrame_->width());
            const int h = std::max(240, videoFrame_->height());
            args << QStringLiteral("-x") << QString::number(w) << QStringLiteral("-y") << QString::number(h);
            env.insert(QStringLiteral("SDL_VIDEODRIVER"), QStringLiteral("x11"));
            env.insert(QStringLiteral("SDL_WINDOWID"), QString::number((qulonglong)wid));
            embedded_ = true;
        }
        if (start > 0.0)
            args << QStringLiteral("-ss") << QString::number(start, 'f', 2);
        args << path;
        videoHolder_->setVisible(isVideo);
        QProcess *p = new QProcess(this);
        p->setProcessEnvironment(env);
        p->setProgram(ffplay);
        p->setArguments(args);
        p->setStandardInputFile(QProcess::nullDevice());
        p->setStandardOutputFile(QProcess::nullDevice());
        p->setStandardErrorFile(QProcess::nullDevice());
        p->start();
        if (!p->waitForStarted(3000)) {
            const QString err = p->errorString();
            delete p;
            QMessageBox::warning(this, APP_NAME,
                                 QStringLiteral("Could not start ffplay: %1").arg(err));
            return;
        }
        proc_ = p;
        startOffset_ = start;
        startTime_ = nowSeconds();
        pauseTime_ = 0.0;
        timer_->start();
        if (embedded_) {
            QPointer<QProcess> guard(p);
            QTimer::singleShot(1300, this, [this, guard, path, kind, start]() {
                if (proc_ && proc_ == guard && guard &&
                    guard->state() == QProcess::NotRunning &&
                    guard->exitStatus() == QProcess::NormalExit && guard->exitCode() != 0)
                    playMedia(path, kind, start, false);
            });
        }
        status_->showMessage(QStringLiteral("Playing %1").arg(QFileInfo(path).fileName()));
    }

    double elapsed() const {
        if (paused_) return startOffset_ + pauseTime_;
        return startOffset_ + (nowSeconds() - startTime_);
    }

    void tick() {
        if (!proc_) return;
        if (proc_->state() == QProcess::NotRunning) {
            const int code = proc_->exitCode();
            proc_->deleteLater();
            proc_ = nullptr;
            timer_->stop();
            if (paused_) return;
            if (code == 1 && embedded_ && mode_ == QLatin1String("video")) {
                const QString path = (index_ >= 0 && index_ < files_.size()) ? files_.at(index_) : QString();
                if (!path.isEmpty()) playMedia(path, mode_, 0.0, false);
                return;
            }
            timeLabel_->clear();
            if (duration_ > 0.0) slider_->setValue(slider_->maximum());
            const QString name = (index_ >= 0 && index_ < files_.size())
                                     ? QFileInfo(files_.at(index_)).fileName() : QString();
            status_->showMessage(QStringLiteral("Finished: %1").arg(name));
            return;
        }
        const double el = elapsed();
        if (paused_) return;
        if (duration_ > 0.0) {
            timeLabel_->setText(humanTime(el) + QStringLiteral(" / ") + humanTime(duration_));
            if (!slider_->isSliderDown())
                slider_->setValue((int)(std::min(1.0, el / duration_) * slider_->maximum()));
        } else {
            timeLabel_->setText(humanTime(el));
        }
    }

    void togglePause() {
        if (!proc_) return;
        const qint64 pid = proc_->processId();
        if (pid <= 0) return;
        if (paused_) {
            ::kill((pid_t)pid, SIGCONT);
            paused_ = false;
            startTime_ = nowSeconds();
        } else {
            pauseTime_ = elapsed() - startOffset_;
            ::kill((pid_t)pid, SIGSTOP);
            paused_ = true;
        }
        playBtn_->setText(paused_ ? QStringLiteral("Resume") : QStringLiteral("Pause"));
    }

    void seek() {
        if ((mode_ != QLatin1String("audio") && mode_ != QLatin1String("video")) ||
            files_.isEmpty() || index_ < 0 || index_ >= files_.size())
            return;
        if (duration_ <= 0.0) return;
        const double target = slider_->value() / (double)slider_->maximum() * duration_;
        playMedia(files_.at(index_), mode_, std::max(0.0, target - 0.3), true);
    }

    void stopMedia() {
        if (timer_) timer_->stop();
        if (proc_) {
            paused_ = false;
            const qint64 pid = proc_->processId();
            if (pid > 0) ::kill((pid_t)pid, SIGCONT);
            proc_->terminate();
            if (!proc_->waitForFinished(1500)) {
                proc_->kill();
                proc_->waitForFinished(500);
            }
            proc_->deleteLater();
            proc_ = nullptr;
        }
        if (slider_) slider_->setValue(0);
        if (timeLabel_) timeLabel_->clear();
    }

    void showAbout() {
        QMessageBox::information(
            this, QStringLiteral("About ") + APP_NAME,
            QStringLiteral("sabyOS Media\n\nA light viewer for pictures, music and videos.\n"
                           "Pictures: PNG, JPEG, GIF, WebP, BMP, TIFF, SVG and more (Qt).\n"
                           "Audio and video: FFmpeg (ffplay).\n\n"
                           "Open a file with File > Open, or drag it into this window.\n"
                           "Keys: Left/Right = previous/next, Ctrl+O = open, Ctrl+0 = fit, "
                           "Ctrl+ + / - = zoom, Ctrl+R = rotate."));
    }
};

static void printHelp() {
    std::printf(
        "usage: sabyos-media [-h] [--info FILE] [files ...]\n\n"
        "sabyOS Media: a light viewer for pictures, music and videos.\n\n"
        "positional arguments:\n"
        "  files       media files to open\n\n"
        "options:\n"
        "  -h, --help  show this help message and exit\n"
        "  --info FILE print details about a media file (no window)\n");
}

static int usageError(const QString &msg) {
    std::fprintf(stderr, "usage: sabyos-media [-h] [--info FILE] [files ...]\n");
    std::fprintf(stderr, "sabyos-media: error: %s\n", msg.toLocal8Bit().constData());
    return 2;
}

int main(int argc, char **argv) {
    QStringList raw;
    for (int i = 1; i < argc; ++i) raw << QString::fromLocal8Bit(argv[i]);
    QString infoPath;
    QStringList inputFiles;
    for (int i = 0; i < raw.size(); ++i) {
        const QString &a = raw[i];
        if (a == QLatin1String("-h") || a == QLatin1String("--help")) {
            printHelp();
            return 0;
        }
        if (a == QLatin1String("--info")) {
            if (i + 1 >= raw.size()) return usageError(QStringLiteral("argument --info: expected one argument"));
            infoPath = raw[++i];
            continue;
        }
        if (a.startsWith(QLatin1String("--info="))) {
            infoPath = a.mid(7);
            continue;
        }
        if (a == QLatin1String("--")) {
            for (int j = i + 1; j < raw.size(); ++j) inputFiles << raw[j];
            break;
        }
        if (a.startsWith(QLatin1Char('-'))) return usageError(QStringLiteral("unrecognized arguments: ") + a);
        inputFiles << a;
    }
    if (!infoPath.isEmpty()) return printInfo(infoPath);

    QStringList files;
    bool anyInput = !inputFiles.isEmpty();
    for (const QString &f : inputFiles) {
        if (QFileInfo::exists(f)) {
            if (QFileInfo(f).isFile()) files << QFileInfo(f).absoluteFilePath();
        } else {
            std::fprintf(stderr, "File not found: %s\n", f.toLocal8Bit().constData());
        }
    }
    if (files.isEmpty() && anyInput) return 1;

    int qargc = 1;
    char qarg0[] = "sabyos-media";
    char *qargv[] = {qarg0, nullptr};
    QApplication app(qargc, qargv);
    app.setApplicationName(QStringLiteral("sabyos-media"));
    MediaWindow win;
    if (!files.isEmpty()) {
        if (files.size() == 1)
            win.setFolder(QFileInfo(files.first()).absolutePath(), files.first());
        else
            win.setFiles(files, 0);
    }
    win.show();
    return app.exec();
}

// sabyOS wallpaper builder (C++/Qt5 port of tools/make-wallpaper.py).
// Builds the classic green wallpaper files from artwork/wallpaper.jpg.
#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QString>
#include <cmath>
#include <cstdio>
#include <vector>

static QString gRoot;

struct FontChoice { QString family; int weight; };

static void loadFonts() {
    const QStringList files = {
        "/usr/share/fonts/truetype/ubuntu/Ubuntu-B.ttf",
        "/usr/share/fonts/truetype/ubuntu/Ubuntu-Bold.ttf",
        "/usr/share/fonts/truetype/ubuntu/Ubuntu-R.ttf",
        "/usr/share/fonts/truetype/ubuntu/Ubuntu-Regular.ttf",
        "/tmp/saby-build/rootfs/usr/share/fonts/truetype/ubuntu/Ubuntu-B.ttf",
        "/tmp/saby-build/rootfs/usr/share/fonts/truetype/ubuntu/Ubuntu-R.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"};
    for (const QString &f : files) {
        if (QFileInfo::exists(f)) QFontDatabase::addApplicationFont(f);
    }
}

static QFont pickFont(bool bold, int px) {
    QFont font;
    const QStringList families = QFontDatabase().families();
    auto has = [&](const QString &name) { return families.contains(name, Qt::CaseInsensitive); };
    if (bold) {
        if (has("Ubuntu")) font.setFamily("Ubuntu");
        else if (has("DejaVu Sans")) font.setFamily("DejaVu Sans");
        font.setBold(true);
    } else {
        if (has("Ubuntu")) font.setFamily("Ubuntu");
        else if (has("DejaVu Sans")) font.setFamily("DejaVu Sans");
    }
    font.setPixelSize(px);
    return font;
}

static QImage blur5(const QImage &src) {
    // Small separable Gaussian blur, radius 1.2 px: kernel [1,4,6,4,1]/16.
    const int w = src.width(), h = src.height();
    QImage tmp(w, h, QImage::Format_ARGB32);
    QImage out(w, h, QImage::Format_ARGB32);
    static const int k[5] = {1, 4, 6, 4, 1};
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            int a = 0, r = 0, g = 0, b = 0;
            for (int i = -2; i <= 2; ++i) {
                const QRgb p = src.pixel(qBound(0, x + i, w - 1), y);
                const int wgt = k[i + 2];
                a += qAlpha(p) * wgt; r += qRed(p) * wgt; g += qGreen(p) * wgt; b += qBlue(p) * wgt;
            }
            tmp.setPixel(x, y, qRgba(r / 16, g / 16, b / 16, a / 16));
        }
    }
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            int a = 0, r = 0, g = 0, b = 0;
            for (int i = -2; i <= 2; ++i) {
                const QRgb p = tmp.pixel(x, qBound(0, y + i, h - 1));
                const int wgt = k[i + 2];
                a += qAlpha(p) * wgt; r += qRed(p) * wgt; g += qGreen(p) * wgt; b += qBlue(p) * wgt;
            }
            out.setPixel(x, y, qRgba(r / 16, g / 16, b / 16, a / 16));
        }
    }
    return out;
}

static QImage makeBg(const QImage &src, int width, int height) {
    const int cw = int(std::lround(double(height) * src.width() / src.height()));
    QImage center = src.scaled(cw, height, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                        .convertToFormat(QImage::Format_ARGB32);
    // Unsharp mask (radius ~1.2, percent 70, threshold 2).
    const QImage blurred = blur5(center);
    QImage sharpened(cw, height, QImage::Format_ARGB32);
    for (int y = 0; y < height; ++y) {
        const QRgb *s = reinterpret_cast<const QRgb *>(center.constScanLine(y));
        const QRgb *bl = reinterpret_cast<const QRgb *>(blurred.constScanLine(y));
        QRgb *d = reinterpret_cast<QRgb *>(sharpened.scanLine(y));
        for (int x = 0; x < cw; ++x) {
            auto adj = [](int a, int b) {
                const int diff = a - b;
                if (std::abs(diff) <= 2) return a;
                const int v = int(std::lround(a + 0.7 * diff));
                return qBound(0, v, 255);
            };
            d[x] = qRgba(adj(qRed(s[x]), qRed(bl[x])), adj(qGreen(s[x]), qGreen(bl[x])),
                         adj(qBlue(s[x]), qBlue(bl[x])), 255);
        }
    }
    QImage canvas(width, height, QImage::Format_ARGB32);
    canvas.fill(Qt::black);
    const int left = (width - cw) / 2;
    const int right = width - cw - left;
    QPainter p(&canvas);
    if (left > 0) {
        const QImage edge = sharpened.copy(0, 0, 1, height);
        p.drawImage(QRect(0, 0, left, height), edge);
    }
    if (right > 0) {
        const QImage edge = sharpened.copy(cw - 1, 0, 1, height);
        p.drawImage(QRect(left + cw, 0, right, height), edge);
    }
    p.drawImage(left, 0, sharpened);
    p.end();
    return canvas.convertToFormat(QImage::Format_RGB32);
}

static QImage cropCover(const QImage &img, int tw, int th, double focus_x = 0.5) {
    const double scale = std::max(double(tw) / img.width(), double(th) / img.height());
    const int nw = int(std::lround(img.width() * scale));
    const int nh = int(std::lround(img.height() * scale));
    const QImage r = img.scaled(nw, nh, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    const int x = int(std::lround((nw - tw) * focus_x));
    const int y = int(std::lround((nh - th) * 0.5));
    return r.copy(x, y, tw, th);
}

static void savePng(const QImage &img, const QString &rel) {
    const QString path = gRoot + "/" + rel;
    QDir().mkpath(QFileInfo(path).absolutePath());
    if (!img.save(path, "PNG"))
        std::fprintf(stderr, "could not write %s\n", path.toUtf8().constData());
}

static void drawTextTop(QPainter &p, double x, double y, const QString &text, const QFont &font, const QColor &color) {
    p.setFont(font);
    p.setPen(color);
    const QFontMetricsF fm(font);
    p.drawText(QPointF(x, y + fm.ascent()), text);
}

int main(int argc, char **argv) {
    if (!qEnvironmentVariableIsSet("DISPLAY") && !qEnvironmentVariableIsSet("WAYLAND_DISPLAY") &&
        !qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }
    QGuiApplication app(argc, argv);
    const QString envRoot = qEnvironmentVariable("SABYOS_TOOLS_ROOT");
    if (!envRoot.isEmpty()) {
        gRoot = envRoot;
    } else {
        QString exe = QFileInfo(QStringLiteral("/proc/self/exe")).canonicalFilePath();
        if (exe.isEmpty()) exe = QFileInfo(QString::fromLocal8Bit(argv[0])).absoluteFilePath();
        gRoot = QDir(QDir(exe).absolutePath()).absoluteFilePath("..");
    }
    gRoot = QDir(gRoot).absolutePath();
    loadFonts();

    QImage src(gRoot + "/artwork/wallpaper.jpg");
    if (src.isNull()) {
        std::fprintf(stderr, "missing %s/artwork/wallpaper.jpg\n", gRoot.toUtf8().constData());
        return 1;
    }
    src = src.convertToFormat(QImage::Format_RGB32);

    const QImage bg1920 = makeBg(src, 1920, 1080);
    const QImage bg3840 = makeBg(src, 3840, 2160);
    savePng(bg1920, "overlay/usr/share/wallpapers/sabyOS/contents/images/1920x1080.png");
    savePng(bg3840, "overlay/usr/share/wallpapers/sabyOS/contents/images/3840x2160.png");
    savePng(bg1920, "overlay/usr/share/backgrounds/sabyos/wallpaper-1920.png");
    savePng(bg1920, "overlay/usr/share/sddm/themes/sabyos/background.png");

    const QImage preview = bg3840.scaled(480, 270, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    savePng(bg1920.scaled(480, 270, Qt::IgnoreAspectRatio, Qt::SmoothTransformation),
            "overlay/usr/share/wallpapers/sabyOS/contents/previews/preview.png");
    savePng(bg1920.scaled(480, 270, Qt::IgnoreAspectRatio, Qt::SmoothTransformation),
            "overlay/usr/share/plasma/look-and-feel/org.sabyos.desktop/contents/previews/preview.png");
    Q_UNUSED(preview);

    // GRUB background: dim picture with a soft dark panel on the left.
    QImage grub(1920, 1080, QImage::Format_RGB32);
    for (int y = 0; y < 1080; ++y) {
        const QRgb *s = reinterpret_cast<const QRgb *>(bg1920.constScanLine(y));
        QRgb *d = reinterpret_cast<QRgb *>(grub.scanLine(y));
        for (int x = 0; x < 1920; ++x) {
            double r = qRed(s[x]) * 0.72 + 4 * 0.28;
            double g = qGreen(s[x]) * 0.72 + 16 * 0.28;
            double b = qBlue(s[x]) * 0.72 + 9 * 0.28;
            int mask = 0;
            if (x < 950) mask = 150;
            else if (x < 1350) mask = int(150.0 * (1350 - x) / 400);
            const double m = mask / 255.0;
            r = r * (1.0 - m) + 3 * m;
            g = g * (1.0 - m) + 14 * m;
            b = b * (1.0 - m) + 8 * m;
            d[x] = qRgb(qBound(0, int(r), 255), qBound(0, int(g), 255), qBound(0, int(b), 255));
        }
    }
    savePng(grub, "iso/boot/grub/theme/sabyos/background.png");

    const QImage slide = cropCover(bg1920, 934, 560, 0.35);
    for (int n = 1; n <= 3; ++n)
        savePng(slide, QStringLiteral("overlay/etc/calamares/branding/sabyos/slide%1.png").arg(n));

    // Calamares welcome card: picture with dark green panel and text.
    const int w = 914, h = 600;
    QImage welcome = cropCover(bg1920, w, h, 0.30).convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < h; ++y) {
        QRgb *d = reinterpret_cast<QRgb *>(welcome.scanLine(y));
        int mask = 0;
        if (y < 290) mask = 0;
        else if (y < 420) mask = int(170.0 * (y - 290) / 130);
        else mask = 170;
        const double m = mask / 255.0;
        for (int x = 0; x < w; ++x) {
            const double sr = qRed(d[x]), sg = qGreen(d[x]), sb = qBlue(d[x]);
            // First the 135/255 dark overlay, then the gradient mask toward opaque.
            const double br = sr * (1 - 135.0 / 255) + 4 * (135.0 / 255);
            const double bg = sg * (1 - 135.0 / 255) + 18 * (135.0 / 255);
            const double bb = sb * (1 - 135.0 / 255) + 10 * (135.0 / 255);
            const double fr = br * (1 - m) + 4 * m;
            const double fg = bg * (1 - m) + 18 * m;
            const double fb = bb * (1 - m) + 10 * m;
            d[x] = qRgba(qBound(0, int(fr), 255), qBound(0, int(fg), 255),
                         qBound(0, int(fb), 255), 255);
        }
    }
    QPainter p(&welcome);
    p.setRenderHint(QPainter::Antialiasing);
    drawTextTop(p, 54, 332, "sabyOS", pickFont(true, 86), QColor(240, 252, 245));
    drawTextTop(p, 59, 438, QString::fromUtf8("VERSION 1.0.0  \u00b7  CLASSIC GREEN"),
                pickFont(false, 22), QColor(124, 242, 174));
    drawTextTop(p, 59, 484, QString::fromUtf8("Classic green desktop  \u00b7  Built on Debian 12"),
                pickFont(false, 21), QColor(201, 229, 215));
    drawTextTop(p, 59, 528, QString::fromUtf8("VMware ready  \u00b7  Windows apps and games"),
                pickFont(false, 21), QColor(160, 200, 179));
    p.end();
    savePng(welcome.convertToFormat(QImage::Format_RGB32),
            "overlay/etc/calamares/branding/sabyos/welcome.png");
    std::printf("Wallpaper assets written to %s\n", gRoot.toUtf8().constData());
    return 0;
}

// sabyOS Xbox 360 style installer artwork builder (C++/Qt5 port of
// tools/make-xbox-installer.py).
#include <QColor>
#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QImage>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPolygonF>
#include <QRadialGradient>
#include <QStringList>
#include <cmath>
#include <cstdio>

static QString gRoot;

static const QColor CARBON_DARK(7, 11, 9);
static const QColor CARBON_LIGHT(22, 32, 27);
static const QColor SILVER(214, 222, 219);
static const QColor SILVER_DIM(142, 156, 149);
static const QColor GREEN(155, 240, 11);
static const QColor GREEN_LIGHT(214, 255, 98);
static const QColor GREEN_DARK(15, 90, 26);
static const QColor WHITE(244, 252, 247);

static QString gFontBold, gFontRegular;

static void loadFonts() {
    const QStringList dirs = {"/tmp/saby-build/rootfs/usr/share/fonts/truetype/ubuntu",
                              "/usr/share/fonts/truetype/ubuntu",
                              "/usr/share/fonts/truetype/dejavu"};
    const QStringList files = {"Ubuntu-B.ttf", "Ubuntu-Bold.ttf", "Ubuntu-R.ttf",
                               "Ubuntu-Regular.ttf", "DejaVuSans-Bold.ttf", "DejaVuSans.ttf"};
    for (const QString &d : dirs) {
        for (const QString &name : files) {
            const QString path = d + "/" + name;
            if (QFileInfo::exists(path)) {
                const int id = QFontDatabase::addApplicationFont(path);
                const QStringList fam = QFontDatabase::applicationFontFamilies(id);
                if (!fam.isEmpty()) {
                    if (name.contains("Bold") || name.contains("-B.")) gFontBold = fam.first();
                    else gFontRegular = fam.first();
                }
            }
        }
    }
    if (gFontBold.isEmpty()) gFontBold = "DejaVu Sans";
    if (gFontRegular.isEmpty()) gFontRegular = "DejaVu Sans";
}

static QFont font(bool bold, int px) {
    QFont f(bold ? gFontBold : gFontRegular);
    f.setBold(bold);
    f.setPixelSize(px);
    return f;
}

// Draw PIL-style anchored text: anchor "la" (left ascender), "ra" (right
// ascender), "lm" (left middle).
static void drawText(QPainter &p, double x, double y, const QString &value, const QFont &f,
                     const QColor &fill, const QString &anchor = "la") {
    p.setFont(f);
    p.setPen(fill);
    const QFontMetricsF fm(f);
    const double w = fm.horizontalAdvance(value);
    double dx = x, dy = y + fm.ascent();
    if (anchor == "ra") dx = x - w;
    else if (anchor == "lm") dy = y + (fm.ascent() - fm.descent()) / 2.0;
    p.drawText(QPointF(dx, dy), value);
}

static QImage gaussianBlur(const QImage &src, int radius) {
    if (radius < 1) return src;
    const int w = src.width(), h = src.height();
    QImage tmp(w, h, QImage::Format_ARGB32), out(w, h, QImage::Format_ARGB32);
    auto blurPass = [&](const QImage &in, QImage &dst, bool horizontal) {
        const int r = radius;
        const int len = horizontal ? w : h;
        const int other = horizontal ? h : w;
        for (int o = 0; o < other; ++o) {
            std::vector<double> pre(len + 1, 0.0);
            auto acc = [&](int channel) {
                std::vector<double> pref(len + 1, 0.0);
                for (int i = 0; i < len; ++i) {
                    const QRgb px = horizontal ? in.pixel(i, o) : in.pixel(o, i);
                    int v = channel == 0 ? qRed(px) : channel == 1 ? qGreen(px)
                          : channel == 2 ? qBlue(px) : qAlpha(px);
                    pref[i + 1] = pref[i] + v;
                }
                return pref;
            };
            auto pr = acc(0), pg = acc(1), pb = acc(2), pa = acc(3);
            for (int i = 0; i < len; ++i) {
                const int lo = std::max(0, i - r), hi = std::min(len - 1, i + r);
                const double n = hi - lo + 1;
                const int R = int((pr[hi + 1] - pr[lo]) / n + 0.5);
                const int G = int((pg[hi + 1] - pg[lo]) / n + 0.5);
                const int B = int((pb[hi + 1] - pb[lo]) / n + 0.5);
                const int A = int((pa[hi + 1] - pa[lo]) / n + 0.5);
                if (horizontal) dst.setPixel(i, o, qRgba(R, G, B, A));
                else dst.setPixel(o, i, qRgba(R, G, B, A));
            }
        }
    };
    // Three box blur passes approximate a Gaussian blur.
    QImage cur = src;
    for (int pass = 0; pass < 3; ++pass) {
        blurPass(cur, tmp, true);
        blurPass(tmp, out, false);
        cur = out;
    }
    Q_UNUSED(w); Q_UNUSED(h);
    return cur;
}

static QImage drawOrb(int size, bool arrow = false) {
    const int s = size * 3;
    QImage img(s, s, QImage::Format_ARGB32);
    img.fill(Qt::transparent);
    const double cx = s / 2.0, cy = s / 2.0, radius = s * 0.455;
    const QColor mid(22, 140, 42);
    for (int y = 0; y < s; ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(img.scanLine(y));
        const double dy = (y - cy) / radius;
        for (int x = 0; x < s; ++x) {
            const double dx = (x - cx) / radius;
            const double d = std::sqrt(dx * dx + dy * dy);
            if (d > 1.0) continue;
            double light = std::max(0.0, 0.82 - 0.52 * std::sqrt((dx + 0.35) * (dx + 0.35) + (dy + 0.42) * (dy + 0.42)));
            light += 0.28 * std::max(0.0, -dy);
            light = std::max(0.0, std::min(1.0, light));
            int col[3];
            if (light < 0.45) {
                const double t = light / 0.45;
                col[0] = int(GREEN_DARK.red() + (mid.red() - GREEN_DARK.red()) * t);
                col[1] = int(GREEN_DARK.green() + (mid.green() - GREEN_DARK.green()) * t);
                col[2] = int(GREEN_DARK.blue() + (mid.blue() - GREEN_DARK.blue()) * t);
            } else {
                const double t = (light - 0.45) / 0.55;
                col[0] = int(mid.red() + (GREEN_LIGHT.red() - mid.red()) * t);
                col[1] = int(mid.green() + (GREEN_LIGHT.green() - mid.green()) * t);
                col[2] = int(mid.blue() + (GREEN_LIGHT.blue() - mid.blue()) * t);
            }
            double edge = 1.0;
            if (d > 0.965) edge = std::max(0.0, (1.0 - d) / 0.035);
            line[x] = qRgba(qBound(0, col[0], 255), qBound(0, col[1], 255),
                            qBound(0, col[2], 255), int(255 * edge));
        }
    }
    {
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing);
        const int ring = std::max(3, int(s * 0.040));
        p.setPen(QPen(QColor(226, 234, 229, 255), ring));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QRectF(s * 0.035, s * 0.035, s * 0.93, s * 0.93));
        p.setPen(QPen(QColor(10, 26, 17, 235), std::max(2, int(s * 0.018))));
        p.drawEllipse(QRectF(s * 0.060, s * 0.060, s * 0.88, s * 0.88));
    }
    // Glossy top highlight.
    {
        QImage gloss(s, s, QImage::Format_ARGB32);
        gloss.fill(Qt::transparent);
        QPainter gp(&gloss);
        gp.setRenderHint(QPainter::Antialiasing);
        gp.setPen(Qt::NoPen);
        gp.setBrush(QColor(255, 255, 255, 72));
        gp.drawEllipse(QRectF(s * 0.20, s * 0.13, s * 0.52, s * 0.27));
        gp.end();
        gloss = gaussianBlur(gloss, std::max(1, int(s * 0.018)));
        QPainter ip(&img);
        ip.setCompositionMode(QPainter::CompositionMode_SourceOver);
        ip.drawImage(0, 0, gloss);
    }
    {
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing);
        const QFont f = font(true, int(s * 0.56));
        const QFontMetricsF fm(f);
        const QRectF br = fm.boundingRect(QStringLiteral("S"));
        const double tw = fm.horizontalAdvance(QStringLiteral("S"));
        const double tx = (s - tw) / 2.0;
        const double ty = (s - fm.height()) / 2.0;
        Q_UNUSED(br);
        p.setFont(f);
        p.setPen(QColor(4, 22, 11, 170));
        p.drawText(QPointF(tx + s * 0.016, ty + fm.ascent() + s * 0.024), QStringLiteral("S"));
        p.setPen(QColor(WHITE.red(), WHITE.green(), WHITE.blue(), 255));
        p.drawText(QPointF(tx, ty + fm.ascent() - s * 0.015), QStringLiteral("S"));
        if (arrow) {
            const double r = s * 0.17;
            const double bx = s * 0.77, by = s * 0.77;
            p.setPen(QPen(QColor(GREEN_LIGHT.red(), GREEN_LIGHT.green(), GREEN_LIGHT.blue(), 255),
                          std::max(2, int(s * 0.018))));
            p.setBrush(QColor(10, 18, 14, 250));
            p.drawEllipse(QPointF(bx, by), r, r);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(WHITE.red(), WHITE.green(), WHITE.blue(), 255));
            const double aw = r * 0.42;
            p.drawRect(QRectF(bx - aw * 0.30, by - aw * 1.15, aw * 0.60, aw * 1.30));
            QPolygonF tri;
            tri << QPointF(bx - aw * 0.95, by + aw * 0.05)
                << QPointF(bx + aw * 0.95, by + aw * 0.05)
                << QPointF(bx, by + aw * 1.25);
            p.drawPolygon(tri);
        }
    }
    return img.scaled(size, size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

static QImage carbonCanvas(int w, int h, bool glow = true) {
    QImage bg(w, h, QImage::Format_ARGB32);
    for (int y = 0; y < h; ++y) {
        const double t = h > 1 ? double(y) / (h - 1) : 0.0;
        const int r = int(CARBON_DARK.red() + (CARBON_LIGHT.red() - CARBON_DARK.red()) * t);
        const int g = int(CARBON_DARK.green() + (CARBON_LIGHT.green() - CARBON_DARK.green()) * t);
        const int b = int(CARBON_DARK.blue() + (CARBON_LIGHT.blue() - CARBON_DARK.blue()) * t);
        QRgb *line = reinterpret_cast<QRgb *>(bg.scanLine(y));
        for (int x = 0; x < w; ++x) line[x] = qRgba(r, g, b, 255);
    }
    {
        QPainter p(&bg);
        p.setRenderHint(QPainter::Antialiasing);
        const int step = std::max(34, int(std::min(w, h) * 0.075));
        p.setPen(QPen(QColor(150, 180, 160, 11), 3));
        for (int offset = -h; offset < w + h; offset += step)
            p.drawLine(offset, h, offset + h, 0);
    }
    if (glow) {
        QImage glowImg(w, h, QImage::Format_ARGB32);
        glowImg.fill(Qt::transparent);
        {
            QPainter gp(&glowImg);
            gp.setRenderHint(QPainter::Antialiasing);
            const int radius = int(std::max(w, h) * 0.62);
            const double gx = w * 0.78, gy = h * 0.18;
            gp.setPen(Qt::NoPen);
            gp.setBrush(QColor(32, 150, 66, 95));
            gp.drawEllipse(QPointF(gx, gy), radius, radius);
        }
        glowImg = gaussianBlur(glowImg, std::max(40, w / 12));
        QPainter p(&bg);
        p.drawImage(0, 0, glowImg);
    }
    return bg;
}

static void rounded(QPainter &p, const QRectF &box, double radius, const QColor &fill,
                    const QColor &outline, double width) {
    p.setPen(QPen(outline, width));
    p.setBrush(fill);
    p.drawRoundedRect(box, radius, radius);
}

static QImage drawBlade(QImage img, int w, int h, double width_ratio, const QColor &color) {
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    const double x = w * width_ratio;
    QPolygonF poly;
    poly << QPointF(0, 0) << QPointF(x, 0) << QPointF(x * 0.55, h) << QPointF(0, h);
    p.setPen(Qt::NoPen);
    p.setBrush(color);
    p.drawPolygon(poly);
    p.setPen(QPen(QColor(226, 234, 229, 160), 3));
    p.drawLine(QPointF(x, 0), QPointF(x * 0.55, h));
    p.setPen(QPen(QColor(155, 240, 11, 140), 2));
    p.drawLine(QPointF(x * 0.78, 0), QPointF(x * 0.78, h));
    return img;
}

static QImage makeWelcome() {
    const int w = 914, h = 600;
    QImage img = carbonCanvas(w, h);
    img = drawBlade(img, w, h, 0.085, QColor(155, 240, 11, 55));
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    drawText(p, w - 42, 36, "XBOX 360 EDITION", font(true, 16), GREEN, "ra");
    p.setPen(QPen(QColor(214, 222, 219, 120), 2));
    p.drawLine(QPointF(w - 320, 64), QPointF(w - 42, 64));
    const QImage orb = drawOrb(170);
    p.drawImage(52, 86, orb);
    drawText(p, 252, 82, "sabyOS", font(true, 94), WHITE);
    drawText(p, 256, 200, "XBOX 360 STYLE INSTALLER", font(true, 24), GREEN_LIGHT);
    p.setPen(QPen(QColor(214, 222, 219, 170), 2));
    p.drawLine(QPointF(256, 245), QPointF(w - 52, 245));
    drawText(p, 256, 264, QString::fromUtf8("Install sabyOS 1.6.0  \u2022  Fast, small and green"),
             font(false, 21), QColor(205, 226, 214));
    struct Chip { const char *label; double x; };
    const Chip chips[] = {{"800 MB RAM OK", 250}, {"STABLE + BETA UPDATES", 438}, {"ROLLBACK INCLUDED", 684}};
    const int cy = 338;
    for (const Chip &c : chips) {
        const QFont f = font(true, 14);
        const QFontMetricsF fm(f);
        const double tw = fm.horizontalAdvance(QString::fromLatin1(c.label));
        rounded(p, QRectF(c.x - 14, cy, tw + 28, 42), 21, QColor(10, 20, 15, 210),
                QColor(155, 240, 11, 220), 2);
        drawText(p, c.x, cy + 21, QString::fromLatin1(c.label), f, GREEN_LIGHT, "lm");
    }
    {
        QPainterPath panelPath;
        panelPath.addRoundedRect(QRectF(52, 420, w - 104, 112), 14, 14);
        p.setPen(QPen(QColor(214, 222, 219, 90), 1));
        p.setBrush(QColor(7, 14, 11, 210));
        p.drawPath(panelPath);
    }
    struct Step { const char *num, *title, *sub; };
    const Step steps[] = {{"01", "Choose disk", "Erase a disk or install next to Windows"},
                          {"02", "Make your account", "Pick your own name and password"},
                          {"03", "Choose apps", "Keep sabyOS small or add extras"}};
    const double col_w = (w - 104) / 3.0;
    for (int i = 0; i < 3; ++i) {
        const double x = 68 + i * col_w;
        drawText(p, x, 438, steps[i].num, font(true, 24), GREEN);
        drawText(p, x + 52, 440, steps[i].title, font(true, 16), WHITE);
        drawText(p, x + 52, 468, steps[i].sub, font(false, 13), SILVER_DIM);
    }
    drawText(p, 52, 562, QString::fromUtf8("Ubuntu font  \u2022  Debian 12 base  \u2022  KDE Plasma + LXDE"),
             font(false, 15), SILVER_DIM);
    drawText(p, w - 52, 562, "sabyOS 1.6.0", font(true, 15), GREEN, "ra");
    p.end();
    return img.convertToFormat(QImage::Format_RGB32);
}

static QImage makeSlide(int number) {
    const int w = 934, h = 560;
    QImage img = carbonCanvas(w, h);
    img = drawBlade(img, w, h, 0.125, QColor(155, 240, 11, 65));
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    drawText(p, w - 38, 30, "sabyOS INSTALLER  //  XBOX 360 EDITION", font(true, 14), GREEN, "ra");
    p.setPen(QPen(QColor(214, 222, 219, 110), 2));
    p.drawLine(QPointF(w - 490, 58), QPointF(w - 38, 58));
    const QImage orb = drawOrb(108);
    p.drawImage(74, 78, orb);
    struct Slide { const char *title, *lead; const char *bullets[3]; };
    const Slide slides[4] = {
        {"", "", {"", "", ""}},
        {"A green Xbox 360 style setup",
         "The sabyOS installer has a new carbon, silver and green blade look.",
         {"Blade menu and glossy green buttons", "Ubuntu font on every installer screen",
          "BIOS and UEFI boot in one small ISO"}},
        {"Runs on very low RAM",
         "The installer starts with only 800 MB of RAM (under 1 GB minus 200 MB).",
         {"800 MB memory is enough to install", "KDE Plasma or LXDE for low-end gaming on 8 GB or less",
          "Pick only the apps you need to keep disk use small"}},
        {"Store, updates and rollback", "Everything you need after install is already in sabyOS 1.6.0.",
         {"sabyOS Store with the Green Bloom look", "Stable and beta update channels",
          "One-click rollback to the version before an update"}}};
    const Slide &sl = slides[number >= 1 && number <= 3 ? number : 1];
    drawText(p, 204, 86, "sabyOS 1.6.0", font(true, 22), GREEN_LIGHT);
    drawText(p, 204, 120, "GREEN BLOOM", font(true, 14), SILVER_DIM);
    double y = 222;
    const QFont fTitle = font(true, 42);
    p.setFont(fTitle);
    const QFontMetricsF fm(fTitle);
    const QString title = QString::fromLatin1(sl.title);
    QStringList lines, words = title.split(' ');
    QString current;
    for (const QString &word : words) {
        const QString trial = (current + " " + word).trimmed();
        if (fm.horizontalAdvance(trial) > w - 170) {
            lines.append(current);
            current = word;
        } else {
            current = trial;
        }
    }
    if (!current.isEmpty()) lines.append(current);
    for (const QString &line : lines) {
        drawText(p, 74, y, line, fTitle, WHITE);
        y += 54;
    }
    y += 8;
    drawText(p, 76, y, sl.lead, font(false, 19), QColor(190, 220, 204));
    y += 58;
    for (int i = 0; i < 3; ++i) {
        p.setPen(Qt::NoPen);
        p.setBrush(GREEN);
        p.drawEllipse(QRectF(78, y + 4, 20, 20));
        p.setPen(QPen(QColor(6, 20, 10), 3));
        p.drawLine(QPointF(83, y + 14), QPointF(88, y + 19));
        p.drawLine(QPointF(88, y + 19), QPointF(95, y + 9));
        drawText(p, 116, y, sl.bullets[i], font(false, 19), QColor(226, 240, 232));
        y += 46;
    }
    p.setPen(QPen(QColor(214, 222, 219, 80), 1));
    p.drawLine(QPointF(74, 514), QPointF(w - 38, 514));
    drawText(p, 74, 526, QString::fromUtf8("sabyOS  \u2022  Green Bloom  \u2022  Ubuntu font"),
             font(false, 14), SILVER_DIM);
    p.end();
    return img.convertToFormat(QImage::Format_RGB32);
}

static bool saveImg(const QImage &img, const QString &rel) {
    const QString path = gRoot + "/" + rel;
    QDir().mkpath(QFileInfo(path).absolutePath());
    if (!img.save(path, "PNG")) {
        std::fprintf(stderr, "could not write %s\n", path.toUtf8().constData());
        return false;
    }
    std::printf("wrote %s (%d, %d)\n", rel.toUtf8().constData(), img.width(), img.height());
    return true;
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
    const QString brand = "overlay/etc/calamares/branding/sabyos";
    bool ok = true;
    ok = saveImg(drawOrb(256), brand + "/sabyos-logo.png") && ok;
    ok = saveImg(makeWelcome(), brand + "/welcome.png") && ok;
    for (int n = 1; n <= 3; ++n)
        ok = saveImg(makeSlide(n), QStringLiteral("%1/slide%2.png").arg(brand).arg(n)) && ok;
    for (int size : {32, 48, 64, 128, 256, 512})
        ok = saveImg(drawOrb(size, true),
                     QStringLiteral("overlay/usr/share/icons/hicolor/%1x%1/apps/sabyos-installer.png").arg(size)) && ok;
    return ok ? 0 : 1;
}

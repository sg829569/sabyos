// sabyOS Screenshot - C++ / Qt5 Widgets (no Python)
//
// Take a screenshot like in Windows 11:
//   * Full screen  - the whole desktop (all monitors)
//   * Region       - drag a rectangle with the mouse
//   * Window       - click a window
//   * Free draw    - draw around the area you want
//
// Command line:
//   sabyos-screenshot --grab OUT.png          save a full screenshot and exit
//   sabyos-screenshot --screenshot OUT.png    save a picture of the main window
//   sabyos-screenshot --test-preview IN.png --screenshot OUT.png
#include <QtWidgets>
#include <QtGui>
#include <QtCore>
#include <X11/Xlib.h>
#include <functional>
#include <cmath>

static const QString APP_NAME = QStringLiteral("sabyOS Screenshot");

// ---------------------------------------------------------------------------
// Theme (Saby Green / Dex Pink), same state file as the Python sabyos_theme
// ---------------------------------------------------------------------------
struct Theme {
    QString id;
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
            t.iconTheme = "DexPink";
            t.c = {
                {"bg", "#2a0a1f"}, {"bg_card", "#3a1028"}, {"bg_card_hover", "#4a1634"},
                {"bg_log", "#200815"}, {"bg_field", "#320d23"}, {"bg_header1", "#47112f"},
                {"bg_header2", "#8f1f5c"}, {"bg_header3", "#e23f8c"}, {"border", "#6b2550"},
                {"border_soft", "#7e2f5f"}, {"border_input", "#8a3568"},
                {"accent", "#ff529e"}, {"accent_hover", "#ff78b6"}, {"accent_text", "#2a0a1f"},
                {"text", "#ffe0f2"}, {"text_bright", "#fff0f8"}, {"text_sub", "#f5bbd8"},
                {"text_muted", "#d69bbb"}, {"good", "#ff9ccb"}, {"warn", "#ffd27a"},
                {"err", "#ff8a97"}, {"err_border", "#ff5c7a"}, {"err_dark", "#ff5c7a"},
                {"button_bg", "#451433"}, {"button_hover_bg", "#5a1b42"},
                {"selection_bg", "#6b1b4a"}, {"selection_text", "#fff0f8"},
                {"list_bg", "#320d23"},
            };
        } else {
            t.iconTheme = "SabyGreen";
            t.c = {
                {"bg", "#07110c"}, {"bg_card", "#0c1a13"}, {"bg_card_hover", "#0f2118"},
                {"bg_log", "#050d09"}, {"bg_field", "#0e1e16"}, {"bg_header1", "#0d2c1d"},
                {"bg_header2", "#145a38"}, {"bg_header3", "#1f8f58"}, {"border", "#1e4030"},
                {"border_soft", "#28513c"}, {"border_input", "#2a4d3b"},
                {"accent", "#2be879"}, {"accent_hover", "#54f294"}, {"accent_text", "#04110b"},
                {"text", "#e8f6ee"}, {"text_bright", "#f2fff8"}, {"text_sub", "#b9e6cf"},
                {"text_muted", "#94bfa8"}, {"good", "#7cf2ae"}, {"warn", "#ffd27a"},
                {"err", "#ff8a97"}, {"err_border", "#ff6b7a"}, {"err_dark", "#e84855"},
                {"button_bg", "#10241a"}, {"button_hover_bg", "#173b2a"},
                {"selection_bg", "#174a33"}, {"selection_text", "#f4fff9"},
                {"list_bg", "#0d1813"},
            };
        }
        return t;
    }

    QString color(const QString &key, const QString &fallback = QString()) const {
        return c.value(key, fallback);
    }

    QString qss(QString tpl) const {
        static const QRegularExpression rx(QStringLiteral("@([a-z_0-9]+)"));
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

    QString iconPath(const QString &name, int size = 64) const {
        const QList<int> sizes = {size, 256, 128, 64, 48, 32, 24};
        for (int s : sizes) {
            if (s <= 0) continue;
            const QString cand = root() + QStringLiteral("/usr/share/icons/hicolor/%1x%1/apps/%2.png")
                                           .arg(s).arg(name);
            if (QFileInfo::exists(cand)) return cand;
        }
        return root() + QStringLiteral("/usr/share/icons/hicolor/64x64/apps/sabyos.png");
    }

    QIcon appIcon(const QString &name, int size = 64) const {
        QIcon icon(iconPath(name, size));
        if (icon.isNull()) icon = QIcon::fromTheme(name);
        return icon;
    }
};

static Theme gTheme;

static const char *STYLE = R"QSS(
* { font-family: "Ubuntu", sans-serif; font-size: 10pt; }
QMainWindow, QWidget#root { background: @bg; color: @text; }
QFrame#header {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:0,
        stop:0 @bg_header1, stop:0.55 @bg_header2, stop:1 @bg_header3);
    border-bottom: 1px solid @accent;
}
QLabel#title { font-size: 20pt; font-weight: 600; color: @text_bright; }
QLabel#subtitle { color: @text_bright; font-size: 10pt; }
QLabel#step { font-size: 12pt; font-weight: 600; color: @text_bright; }
QLabel#status { color: @text_muted; }
QLabel#info { color: @text_sub; }
QPushButton#modeButton {
    background: @bg_card; color: @text; border: 1px solid @border;
    border-radius: 10px; padding: 12px; font-size: 11pt; font-weight: 600;
}
QPushButton#modeButton:hover { background: @bg_card_hover; border: 2px solid @accent; }
QPushButton#modeButton:pressed { background: @selection_bg; }
QPushButton {
    background: @button_bg; color: @text; border: 1px solid @border_soft;
    border-radius: 5px; padding: 9px 18px;
}
QPushButton:hover { background: @button_hover_bg; border-color: @accent; }
QPushButton#primary {
    background: @accent; color: @accent_text; border: 1px solid @accent;
    font-weight: 600;
}
QPushButton#primary:hover { background: @accent_hover; }
QLabel#preview {
    background: @bg_log; color: @text_muted; border: 1px solid @border;
    border-radius: 6px;
}
)QSS";

// ---------------------------------------------------------------------------
// Pure helpers
// ---------------------------------------------------------------------------
static QString screenshotDir() {
    return QDir::homePath() + "/Pictures/Screenshots";
}

static QString defaultFilename() {
    return QStringLiteral("Screenshot_%1.png")
        .arg(QDateTime::currentDateTime().toString("yyyy-MM-dd_HH-mm-ss"));
}

static QString uniquePath(const QString &path) {
    if (!QFileInfo::exists(path)) return path;
    const QFileInfo fi(path);
    const QString folder = fi.absolutePath();
    const QString name = fi.fileName();
    const int dot = name.lastIndexOf('.');
    const QString stem = dot > 0 ? name.left(dot) : name;
    const QString ext = dot > 0 ? name.mid(dot) : QString();
    for (int n = 2;; ++n) {
        const QString cand = folder + "/" + stem + "_" + QString::number(n) + ext;
        if (!QFileInfo::exists(cand)) return cand;
    }
}

static QRect mapRect(const QRect &rect, const QSize &widgetSize, const QSize &imageSize) {
    const int ww = widgetSize.width(), wh = widgetSize.height();
    const int iw = imageSize.width(), ih = imageSize.height();
    if (ww <= 0 || wh <= 0 || iw <= 0 || ih <= 0) return QRect(0, 0, 0, 0);
    const double sx = double(iw) / double(ww);
    const double sy = double(ih) / double(wh);
    int x = qRound(rect.x() * sx);
    int y = qRound(rect.y() * sy);
    int w = qMax(1, qRound(rect.width() * sx));
    int h = qMax(1, qRound(rect.height() * sy));
    x = qMax(0, qMin(x, iw - 1));
    y = qMax(0, qMin(y, ih - 1));
    w = qMax(1, qMin(w, iw - x));
    h = qMax(1, qMin(h, ih - y));
    return QRect(x, y, w, h);
}

static QPointF polygonCenterBoundsPoint(const QVector<QPointF> &points, QRectF *bounds) {
    if (points.isEmpty()) return QPointF();
    double x0 = points[0].x(), x1 = points[0].x();
    double y0 = points[0].y(), y1 = points[0].y();
    for (const QPointF &p : points) {
        x0 = qMin(x0, p.x()); x1 = qMax(x1, p.x());
        y0 = qMin(y0, p.y()); y1 = qMax(y1, p.y());
    }
    if (bounds) *bounds = QRectF(QPointF(x0, y0), QPointF(x1, y1));
    return QPointF(x0, y0);
}

static QPixmap cropPolygon(const QPixmap &frozen, const QVector<QPointF> &points,
                            const QSize &widgetSize) {
    QRectF bounds;
    polygonCenterBoundsPoint(points, &bounds);
    if (points.isEmpty() || frozen.isNull() || widgetSize.width() <= 0 ||
        widgetSize.height() <= 0)
        return QPixmap();
    const int iw = frozen.width(), ih = frozen.height();
    const double sx = double(iw) / double(widgetSize.width());
    const double sy = double(ih) / double(widgetSize.height());
    QVector<QPointF> imgPts;
    for (const QPointF &p : points) imgPts.append(QPointF(p.x() * sx, p.y() * sy));
    QRectF ib;
    polygonCenterBoundsPoint(imgPts, &ib);
    const int x0 = qMax(0, qMin(iw - 1, int(std::floor(ib.left()))));
    const int y0 = qMax(0, qMin(ih - 1, int(std::floor(ib.top()))));
    const int x1 = qMax(0, qMin(iw - 1, int(std::ceil(ib.right()))));
    const int y1 = qMax(0, qMin(ih - 1, int(std::ceil(ib.bottom()))));
    const int w = qMax(1, x1 - x0 + 1);
    const int h = qMax(1, y1 - y0 + 1);
    const QPixmap base = frozen.copy(x0, y0, w, h);
    QPixmap out(w, h);
    out.fill(Qt::transparent);
    QPolygonF poly;
    for (const QPointF &p : imgPts) poly << QPointF(p.x() - x0, p.y() - y0);
    QPainterPath path;
    path.addPolygon(poly);
    path.closeSubpath();
    QPainter painter(&out);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setClipPath(path);
    painter.drawPixmap(0, 0, base);
    painter.end();
    return out;
}

// ---------------------------------------------------------------------------
// X11 window list (used by the "Window" mode)
// ---------------------------------------------------------------------------
struct WinInfo {
    unsigned long id = 0;
    QString title;
    int x = 0, y = 0, w = 0, h = 0;
    long pid = 0;
};

static const WinInfo *pickWindowAt(const QVector<WinInfo> &windows, int x, int y) {
    for (int i = windows.size() - 1; i >= 0; --i) {
        const WinInfo &win = windows.at(i);
        if (win.w < 4 || win.h < 4) continue;
        if (win.x <= x && x < win.x + win.w && win.y <= y && y < win.y + win.h)
            return &win;
    }
    return nullptr;
}

struct X11Prop {
    QByteArray data;
    int format = 0;
    unsigned long nitems = 0;
    bool ok = false;
};

static X11Prop getX11Prop(Display *dpy, Window win, Atom atom) {
    X11Prop out;
    Atom actualType = 0;
    int actualFormat = 0;
    unsigned long nitems = 0, bytesAfter = 0;
    unsigned char *prop = nullptr;
    const int status = XGetWindowProperty(dpy, win, atom, 0, 65536, False, AnyPropertyType,
                                          &actualType, &actualFormat, &nitems,
                                          &bytesAfter, &prop);
    if (status != Success || !prop || nitems == 0 || actualFormat == 0) {
        if (prop) XFree(prop);
        return out;
    }
    const int size = nitems * (actualFormat / 8);
    out.data = QByteArray(reinterpret_cast<const char *>(prop), size);
    out.format = actualFormat;
    out.nitems = nitems;
    out.ok = true;
    XFree(prop);
    return out;
}

static QVector<unsigned long> x11Ulongs(const X11Prop &prop) {
    QVector<unsigned long> out;
    if (!prop.ok || prop.format != 32) return out;
    const int size = prop.data.size() / int(prop.nitems);
    for (unsigned long i = 0; i < prop.nitems; ++i) {
        const QByteArray chunk = prop.data.mid(int(i) * size, size);
        if (chunk.size() < 4) break;
        unsigned long v = 0;
        memcpy(&v, chunk.constData(), size >= int(sizeof(unsigned long)) ? sizeof(unsigned long) : 4);
        out.append(v & 0xffffffffUL);
    }
    return out;
}

static QString x11Text(const X11Prop &prop) {
    if (!prop.ok || prop.format != 8) return QString();
    QByteArray raw = prop.data;
    const int nul = raw.indexOf('\0');
    if (nul >= 0) raw.truncate(nul);
    return QString::fromUtf8(raw).trimmed();
}

static QVector<WinInfo> x11Windows() {
    QVector<WinInfo> out;
    Display *dpy = XOpenDisplay(nullptr);
    if (!dpy) return out;
    const Window root = DefaultRootWindow(dpy);
    auto atom = [dpy](const char *name) { return XInternAtom(dpy, name, False); };
    const Atom aList = atom("_NET_CLIENT_LIST_STACKING");
    const Atom aList2 = atom("_NET_CLIENT_LIST");
    const Atom aPid = atom("_NET_WM_PID");
    const Atom aName = atom("_NET_WM_NAME");
    const Atom aWname = atom("WM_NAME");
    const Atom aType = atom("_NET_WM_WINDOW_TYPE");
    const QVector<Atom> skipTypes = {atom("_NET_WM_WINDOW_TYPE_DESKTOP"),
                                     atom("_NET_WM_WINDOW_TYPE_DOCK"),
                                     atom("_NET_WM_WINDOW_TYPE_TOOLTIP")};
    X11Prop raw = getX11Prop(dpy, root, aList);
    if (!raw.ok) raw = getX11Prop(dpy, root, aList2);
    if (!raw.ok) { XCloseDisplay(dpy); return out; }
    const QVector<unsigned long> ids = x11Ulongs(raw);
    const long me = QCoreApplication::applicationPid();
    for (unsigned long win : ids) {
        XWindowAttributes attrs;
        if (!XGetWindowAttributes(dpy, Window(win), &attrs)) continue;
        if (attrs.map_state != IsViewable || attrs.override_redirect) continue;
        if (attrs.width < 8 || attrs.height < 8) continue;
        const X11Prop wtype = getX11Prop(dpy, Window(win), aType);
        if (wtype.ok && wtype.format == 32) {
            bool skip = false;
            for (unsigned long t : x11Ulongs(wtype)) if (skipTypes.contains(t)) { skip = true; break; }
            if (skip) continue;
        }
        long pid = 0;
        const X11Prop praw = getX11Prop(dpy, Window(win), aPid);
        if (praw.ok && praw.format == 32) {
            const auto vals = x11Ulongs(praw);
            if (!vals.isEmpty()) pid = long(vals.at(0));
        }
        if (pid == me) continue;
        QString title;
        for (Atom key : {aName, aWname}) {
            const X11Prop traw = getX11Prop(dpy, Window(win), key);
            if (traw.ok) {
                title = x11Text(traw);
                if (!title.isEmpty()) break;
            }
        }
        int rx = 0, ry = 0;
        Window child = 0;
        if (!XTranslateCoordinates(dpy, Window(win), root, 0, 0, &rx, &ry, &child))
            continue;
        WinInfo info;
        info.id = win;
        info.title = title.isEmpty() ? QStringLiteral("Window") : title;
        info.x = rx; info.y = ry;
        info.w = attrs.width; info.h = attrs.height;
        info.pid = pid;
        out.append(info);
    }
    XCloseDisplay(dpy);
    return out;
}

// ---------------------------------------------------------------------------
// Screen grab helpers
// ---------------------------------------------------------------------------
static QPixmap grabScreenPixmap(QScreen *screen) {
    if (!screen) return QPixmap();
    return screen->grabWindow(0);
}

static QPixmap grabVirtualDesktop() {
    const QList<QScreen *> screens = QGuiApplication::screens();
    if (screens.isEmpty()) return QPixmap();
    if (screens.size() == 1) return grabScreenPixmap(screens.first());
    QRect unionRect;
    for (QScreen *s : screens) unionRect = unionRect.united(s->geometry());
    QPixmap out(unionRect.size());
    out.fill(Qt::black);
    QPainter painter(&out);
    for (QScreen *s : screens) {
        const QPixmap shot = grabScreenPixmap(s);
        if (shot.isNull()) continue;
        const QRect g = s->geometry();
        const QRect target(g.topLeft() - unionRect.topLeft(), g.size());
        painter.drawPixmap(target, shot);
    }
    painter.end();
    return out;
}

// ---------------------------------------------------------------------------
// Capture overlay (region / free draw / window pick)
// ---------------------------------------------------------------------------
class CaptureOverlay : public QWidget {
public:
    CaptureOverlay(QScreen *screen, const QPixmap &frozen, const QString &mode,
                   const QVector<WinInfo> &windows, const Theme &theme)
        : QWidget(nullptr, Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool),
          m_screen(screen), m_frozen(frozen), m_mode(mode), m_windows(windows) {
        m_accent = QColor(theme.color("accent", "#2be879"));
        m_textBright = QColor(theme.color("text_bright", "#f2fff8"));
        setMouseTracking(true);
        setCursor(Qt::CrossCursor);
        setGeometry(screen->geometry());
        setWindowTitle(QStringLiteral("sabyOS Screenshot"));
    }

    std::function<void(const QPixmap &)> onSelected;

    void showEvent(QShowEvent *event) override {
        QWidget::showEvent(event);
        raise();
        activateWindow();
        setFocus(Qt::OtherFocusReason);
    }

    void closeEvent(QCloseEvent *event) override {
        QWidget::closeEvent(event);
    }

protected:
    void keyPressEvent(QKeyEvent *event) override {
        if (event->key() == Qt::Key_Escape) { cancel(); return; }
        QWidget::keyPressEvent(event);
    }

    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() == Qt::RightButton) { cancel(); return; }
        if (event->button() != Qt::LeftButton) return;
        const QPoint pos = event->pos();
        if (m_mode == "region") {
            m_dragging = true;
            m_anchor = pos;
            m_sel = QRect(pos, pos);
            update();
        } else if (m_mode == "free") {
            m_dragging = true;
            m_points = {QPointF(pos)};
            update();
        } else if (m_mode == "window") {
            const QPoint g = event->globalPos();
            const WinInfo *win = pickWindowAt(m_windows, g.x(), g.y());
            if (!win) return;
            const QRect local = windowLocalRect(*win);
            const QRect imgRect = toImageRect(local);
            if (imgRect.isNull() || imgRect.width() < 2 || imgRect.height() < 2) return;
            finish(m_frozen.copy(imgRect));
        }
    }

    void mouseMoveEvent(QMouseEvent *event) override {
        const QPoint pos = event->pos();
        if (m_mode == "region" && m_dragging) {
            m_sel = QRect(m_anchor, pos).normalized();
            update();
        } else if (m_mode == "free" && m_dragging) {
            if (m_points.isEmpty()) m_points.append(QPointF(pos));
            else {
                const QPointF last = m_points.last();
                if (qAbs(pos.x() - last.x()) + qAbs(pos.y() - last.y()) >= 3)
                    m_points.append(QPointF(pos));
            }
            update();
        } else if (m_mode == "window") {
            const QPoint g = event->globalPos();
            const WinInfo *win = pickWindowAt(m_windows, g.x(), g.y());
            int idx = -1;
            if (win) idx = int(win - m_windows.constData());
            if (idx != m_hover) { m_hover = idx; update(); }
        }
    }

    void mouseReleaseEvent(QMouseEvent *event) override {
        if (event->button() != Qt::LeftButton) return;
        const QPoint pos = event->pos();
        if (m_mode == "region" && m_dragging) {
            m_dragging = false;
            m_sel = QRect(m_anchor, pos).normalized();
            if (m_sel.width() >= 4 && m_sel.height() >= 4) {
                const QRect imgRect = toImageRect(m_sel);
                if (imgRect.width() >= 1 && imgRect.height() >= 1 && !m_frozen.isNull()) {
                    finish(m_frozen.copy(imgRect));
                    return;
                }
            }
            m_sel = QRect();
            update();
        } else if (m_mode == "free" && m_dragging) {
            m_dragging = false;
            QRectF bounds;
            polygonCenterBoundsPoint(m_points, &bounds);
            if (!m_points.isEmpty() && m_points.size() >= 3 &&
                bounds.width() >= 4 && bounds.height() >= 4) {
                const QPixmap pixmap = cropPolygon(m_frozen, m_points,
                                                   QSize(qMax(1, width()), qMax(1, height())));
                if (!pixmap.isNull()) { finish(pixmap); return; }
            }
            m_points.clear();
            update();
        }
    }

    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        const QRect rect = this->rect();
        if (!m_frozen.isNull()) painter.drawPixmap(rect, m_frozen);
        else painter.fillRect(rect, QColor("#07110c"));

        const QColor dim(0, 0, 0, 120);
        const QPen accentPen(m_accent, 2);

        if (m_mode == "region") {
            painter.fillRect(rect, dim);
            if (m_dragging && !m_sel.isNull()) {
                const QRect imgRect = toImageRect(m_sel);
                if (!imgRect.isNull()) painter.drawPixmap(m_sel, m_frozen, imgRect);
                painter.setPen(accentPen);
                painter.setBrush(Qt::NoBrush);
                painter.drawRect(m_sel.adjusted(0, 0, -1, -1));
                painter.setPen(QPen(m_accent, 1, Qt::DashLine));
                for (const QPoint &corner : {m_sel.topLeft(), m_sel.topRight(),
                                             m_sel.bottomLeft(), m_sel.bottomRight()}) {
                    painter.drawLine(corner.x() - 10, corner.y(), corner.x() + 10, corner.y());
                    painter.drawLine(corner.x(), corner.y() - 10, corner.x(), corner.y() + 10);
                }
                drawSizeLabel(&painter, m_sel);
            }
        } else if (m_mode == "free") {
            painter.fillRect(rect, dim);
            if (!m_points.isEmpty()) {
                QPolygonF poly;
                for (const QPointF &p : m_points) poly << p;
                QPainterPath outer;
                outer.addRect(QRectF(rect));
                QPainterPath inner;
                inner.addPolygon(poly);
                if (m_points.size() >= 3) inner.closeSubpath();
                outer.addPath(inner);
                outer.setFillRule(Qt::OddEvenFill);
                painter.fillPath(outer, dim);
                if (m_points.size() >= 3) {
                    painter.save();
                    painter.setClipPath(inner);
                    painter.drawPixmap(rect, m_frozen);
                    painter.restore();
                }
                QPen pen(m_accent, 2);
                pen.setJoinStyle(Qt::RoundJoin);
                pen.setCapStyle(Qt::RoundCap);
                painter.setPen(pen);
                painter.setBrush(Qt::NoBrush);
                if (m_points.size() >= 3) painter.drawPolygon(poly);
                else painter.drawPolyline(poly);
            }
        } else if (m_mode == "window") {
            painter.fillRect(rect, dim);
            if (m_hover >= 0 && m_hover < m_windows.size()) {
                const WinInfo &win = m_windows.at(m_hover);
                const QRect local = windowLocalRect(win);
                if (local.width() >= 2 && local.height() >= 2) {
                    const QRect imgRect = toImageRect(local);
                    if (!imgRect.isNull()) painter.drawPixmap(local, m_frozen, imgRect);
                    painter.setPen(QPen(m_accent, 3));
                    painter.setBrush(Qt::NoBrush);
                    painter.drawRect(local.adjusted(1, 1, -2, -2));
                    QString title = win.title.isEmpty() ? QStringLiteral("Window") : win.title;
                    QFont font(QStringLiteral("Ubuntu"), 10);
                    font.setWeight(QFont::DemiBold);
                    painter.setFont(font);
                    const QFontMetrics fm = painter.fontMetrics();
                    title = fm.elidedText(title, Qt::ElideRight, qMax(120, local.width() - 20));
                    const int tw = fm.horizontalAdvance(title);
                    const int th = fm.height();
                    int ly = local.top() - th - 14;
                    if (ly < 4) ly = local.top() + 6;
                    const QRectF lr(local.left(), ly, tw + 20, th + 10);
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(QColor(7, 17, 12, 225));
                    painter.drawRoundedRect(lr, 5, 5);
                    painter.setPen(m_accent);
                    painter.drawText(lr, Qt::AlignCenter, title);
                }
            }
        }
        drawHint(&painter, hintText());
        painter.end();
    }

private:
    QRect toImageRect(const QRect &rect) const {
        if (m_frozen.isNull() || rect.isNull()) return QRect();
        return mapRect(rect, QSize(qMax(1, width()), qMax(1, height())),
                       QSize(m_frozen.width(), m_frozen.height()));
    }

    void finish(const QPixmap &pixmap) {
        if (m_done) return;
        m_done = true;
        if (onSelected) onSelected(pixmap);
        close();
    }

    void cancel() { finish(QPixmap()); }

    QString hintText() const {
        if (m_mode == "region") return QStringLiteral("Drag to select an area  \u00b7  Esc cancels");
        if (m_mode == "free") return QStringLiteral("Draw around the area you want  \u00b7  Esc cancels");
        if (m_mode == "window") {
            if (m_windows.isEmpty()) return QStringLiteral("No windows found to pick  \u00b7  Esc cancels");
            return QStringLiteral("Click a window  \u00b7  Esc cancels");
        }
        return QStringLiteral("Esc cancels");
    }

    void drawHint(QPainter *painter, const QString &text) {
        QFont font(QStringLiteral("Ubuntu"), 11);
        font.setWeight(QFont::DemiBold);
        painter->setFont(font);
        const QFontMetrics fm = painter->fontMetrics();
        const int tw = fm.horizontalAdvance(text);
        const int th = fm.height();
        const QRectF r(width() / 2.0 - tw / 2.0 - 18, 22, tw + 36, th + 16);
        painter->setPen(Qt::NoPen);
        painter->setBrush(QColor(7, 17, 12, 215));
        painter->drawRoundedRect(r, 8, 8);
        painter->setPen(m_textBright);
        painter->drawText(r, Qt::AlignCenter, text);
    }

    void drawSizeLabel(QPainter *painter, const QRect &rect) {
        const QString text = QStringLiteral("%1 \u00d7 %2").arg(rect.width()).arg(rect.height());
        QFont font(QStringLiteral("Ubuntu"), 10);
        font.setWeight(QFont::DemiBold);
        painter->setFont(font);
        const QFontMetrics fm = painter->fontMetrics();
        const int tw = fm.horizontalAdvance(text);
        const int th = fm.height();
        const int x = qMin(qMax(4, rect.right() - tw - 14), width() - tw - 18);
        int y = rect.bottom() + 8;
        if (y + th + 10 > height()) y = qMax(4, rect.top() - th - 14);
        const QRectF r(x, y, tw + 16, th + 10);
        painter->setPen(Qt::NoPen);
        painter->setBrush(QColor(7, 17, 12, 215));
        painter->drawRoundedRect(r, 5, 5);
        painter->setPen(m_textBright);
        painter->drawText(r, Qt::AlignCenter, text);
    }

    QRect windowLocalRect(const WinInfo &win) const {
        const QPoint origin = mapToGlobal(QPoint(0, 0));
        const QRect r(win.x - origin.x(), win.y - origin.y(), win.w, win.h);
        return r.intersected(rect());
    }

    QScreen *m_screen = nullptr;
    QPixmap m_frozen;
    QString m_mode;
    QVector<WinInfo> m_windows;
    QColor m_accent;
    QColor m_textBright;
    QVector<QPointF> m_points;
    QRect m_sel;
    QPoint m_anchor;
    int m_hover = -1;
    bool m_done = false;
    bool m_dragging = false;
};

// ---------------------------------------------------------------------------
// Mode icons (drawn with QPainter, no image files)
// ---------------------------------------------------------------------------
static QIcon makeModeIcon(const QString &kind, const Theme &theme, int size = 56) {
    const QColor accent(theme.color("accent", "#2be879"));
    const QColor soft(theme.color("text_sub", "#b9e6ce"));
    QPixmap pix(size, size);
    pix.fill(Qt::transparent);
    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing, true);
    const double s = double(size);
    QPen pen(soft, qMax(2.0, s * 0.05));
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    QPen accentPen(accent, qMax(2.0, s * 0.055));
    accentPen.setCapStyle(Qt::RoundCap);
    accentPen.setJoinStyle(Qt::RoundJoin);
    if (kind == "full") {
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        const QRectF r(s * 0.10, s * 0.14, s * 0.80, s * 0.56);
        p.drawRoundedRect(r, s * 0.06, s * 0.06);
        p.setBrush(QColor(accent.red(), accent.green(), accent.blue(), 70));
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(r.adjusted(s * 0.08, s * 0.08, -s * 0.08, -s * 0.08),
                          s * 0.03, s * 0.03);
        p.setPen(pen);
        p.drawLine(QPointF(s * 0.5, s * 0.70), QPointF(s * 0.5, s * 0.84));
        p.drawLine(QPointF(s * 0.30, s * 0.86), QPointF(s * 0.70, s * 0.86));
    } else if (kind == "region") {
        p.setPen(accentPen);
        p.setBrush(Qt::NoBrush);
        const QRectF r(s * 0.16, s * 0.18, s * 0.68, s * 0.64);
        p.drawLine(r.topLeft(), r.topLeft() + QPointF(s * 0.26, 0));
        p.drawLine(r.topLeft(), r.topLeft() + QPointF(0, s * 0.26));
        p.drawLine(r.topRight(), r.topRight() - QPointF(s * 0.26, 0));
        p.drawLine(r.topRight(), r.topRight() + QPointF(0, s * 0.26));
        p.drawLine(r.bottomLeft(), r.bottomLeft() + QPointF(s * 0.26, 0));
        p.drawLine(r.bottomLeft(), r.bottomLeft() - QPointF(0, s * 0.26));
        p.drawLine(r.bottomRight(), r.bottomRight() - QPointF(s * 0.26, 0));
        p.drawLine(r.bottomRight(), r.bottomRight() - QPointF(0, s * 0.26));
        QPen dash(soft, qMax(1.5, s * 0.035), Qt::DashLine);
        p.setPen(dash);
        p.drawLine(r.topLeft() + QPointF(s * 0.12, s * 0.06),
                   r.bottomRight() - QPointF(s * 0.12, s * 0.06));
        p.setPen(accentPen);
        p.drawLine(r.topLeft() + QPointF(s * 0.44, s * 0.12),
                   r.bottomRight() - QPointF(s * 0.44, s * 0.12));
    } else if (kind == "window") {
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(s * 0.12, s * 0.14, s * 0.58, s * 0.50), s * 0.05, s * 0.05);
        p.setBrush(QColor(theme.color("bg", "#0b1711")));
        p.setPen(accentPen);
        p.drawRoundedRect(QRectF(s * 0.30, s * 0.36, s * 0.58, s * 0.50), s * 0.05, s * 0.05);
        p.setPen(soft);
        p.drawLine(QPointF(s * 0.38, s * 0.49), QPointF(s * 0.80, s * 0.49));
    } else if (kind == "free") {
        QPainterPath path;
        path.moveTo(s * 0.16, s * 0.62);
        path.cubicTo(s * 0.26, s * 0.14, s * 0.38, s * 0.86, s * 0.50, s * 0.40);
        path.cubicTo(s * 0.58, s * 0.10, s * 0.66, s * 0.78, s * 0.84, s * 0.30);
        p.setPen(accentPen);
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(accent.red(), accent.green(), accent.blue(), 90));
        QPolygonF poly;
        poly << QPointF(s * 0.16, s * 0.62) << QPointF(s * 0.84, s * 0.30)
             << QPointF(s * 0.74, s * 0.78) << QPointF(s * 0.30, s * 0.84);
        p.drawPolygon(poly);
    }
    p.end();
    return QIcon(pix);
}

// ---------------------------------------------------------------------------
// Preview image widget
// ---------------------------------------------------------------------------
class PreviewLabel : public QLabel {
public:
    PreviewLabel() {
        setObjectName("preview");
        setAlignment(Qt::AlignCenter);
        setMinimumSize(420, 260);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        setText(QStringLiteral("No screenshot yet"));
    }

    void setImage(const QPixmap &pixmap) {
        m_pixmap = pixmap;
        rescale();
    }

    void clearImage() {
        m_pixmap = QPixmap();
        setText(QStringLiteral("No screenshot yet"));
    }

protected:
    void resizeEvent(QResizeEvent *event) override {
        QLabel::resizeEvent(event);
        rescale();
    }

private:
    void rescale() {
        if (m_pixmap.isNull()) return;
        QSize size = contentsRect().size() - QSize(16, 16);
        if (size.width() < 16 || size.height() < 16) return;
        setPixmap(m_pixmap.scaled(size, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }

    QPixmap m_pixmap;
};

// ---------------------------------------------------------------------------
// Main window
// ---------------------------------------------------------------------------
class ScreenshotWindow : public QMainWindow {
public:
    ScreenshotWindow() {
        setWindowTitle(APP_NAME);
        const QIcon icon = gTheme.appIcon("sabyos-screenshot", 64);
        if (!icon.isNull()) setWindowIcon(icon);
        m_lastDir = screenshotDir();
        buildUi();
        resize(660, 440);
        setMinimumSize(560, 380);
        setStyleSheet(gTheme.qss(QString::fromUtf8(STYLE)));
    }

    void showPreview(const QPixmap &pixmap) {
        m_shot = pixmap;
        m_preview->setImage(pixmap);
        m_infoLabel->setText(QStringLiteral("%1 \u00d7 %2 pixels")
                                 .arg(pixmap.width()).arg(pixmap.height()));
        m_statusLabel->clear();
        m_stack->setCurrentIndex(1);
        if (width() < 900 || height() < 620) resize(920, 640);
        show();
        raise();
        activateWindow();
        copyToClipboard();
    }

private:
    struct ModeDef { QString id, label, tip; };

    void buildUi() {
        m_stack = new QStackedWidget();
        setCentralWidget(m_stack);

        // Page 0: mode chooser
        auto *chooser = new QWidget();
        chooser->setObjectName("root");
        auto *cl = new QVBoxLayout(chooser);
        cl->setContentsMargins(0, 0, 0, 0);
        cl->setSpacing(0);
        auto *header = new QFrame();
        header->setObjectName("header");
        auto *hl = new QVBoxLayout(header);
        hl->setContentsMargins(22, 16, 22, 16);
        hl->setSpacing(2);
        auto *title = new QLabel(APP_NAME);
        title->setObjectName("title");
        auto *subtitle = new QLabel(QStringLiteral("Take a screenshot: choose what you want to capture."));
        subtitle->setObjectName("subtitle");
        hl->addWidget(title);
        hl->addWidget(subtitle);
        cl->addWidget(header);

        auto *body = new QWidget();
        auto *bl = new QVBoxLayout(body);
        bl->setContentsMargins(20, 18, 20, 14);
        bl->setSpacing(12);
        auto *step = new QLabel(QStringLiteral("What do you want to capture?"));
        step->setObjectName("step");
        bl->addWidget(step);
        auto *grid = new QGridLayout();
        grid->setSpacing(12);
        const QList<ModeDef> modes = {
            {QStringLiteral("full"), QStringLiteral("Full screen"), QStringLiteral("The whole desktop")},
            {QStringLiteral("region"), QStringLiteral("Region"), QStringLiteral("Drag a rectangle with the mouse")},
            {QStringLiteral("window"), QStringLiteral("Window"), QStringLiteral("Click a window to capture it")},
            {QStringLiteral("free"), QStringLiteral("Free draw"), QStringLiteral("Draw around the area with the mouse")},
        };
        for (int idx = 0; idx < modes.size(); ++idx) {
            const ModeDef &m = modes.at(idx);
            auto *btn = new QPushButton(m.label);
            btn->setObjectName("modeButton");
            btn->setIcon(makeModeIcon(m.id, gTheme, 56));
            btn->setIconSize(QSize(56, 56));
            btn->setToolTip(m.tip);
            btn->setMinimumHeight(118);
            btn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
            btn->setCursor(Qt::PointingHandCursor);
            const QString id = m.id;
            QObject::connect(btn, &QPushButton::clicked, this, [this, id]() { startCapture(id); });
            grid->addWidget(btn, idx / 2, idx % 2);
        }
        bl->addLayout(grid, 1);
        m_chooserStatus = new QLabel(QStringLiteral("Press F10 in any app to open this window."));
        m_chooserStatus->setObjectName("status");
        bl->addWidget(m_chooserStatus);
        cl->addWidget(body, 1);
        m_stack->addWidget(chooser);

        // Page 1: preview
        auto *previewPage = new QWidget();
        previewPage->setObjectName("root");
        auto *pl = new QVBoxLayout(previewPage);
        pl->setContentsMargins(0, 0, 0, 0);
        pl->setSpacing(0);
        auto *pheader = new QFrame();
        pheader->setObjectName("header");
        auto *phl = new QVBoxLayout(pheader);
        phl->setContentsMargins(22, 16, 22, 16);
        phl->setSpacing(2);
        auto *ptitle = new QLabel(QStringLiteral("Screenshot ready"));
        ptitle->setObjectName("title");
        m_infoLabel = new QLabel(QString());
        m_infoLabel->setObjectName("subtitle");
        phl->addWidget(ptitle);
        phl->addWidget(m_infoLabel);
        pl->addWidget(pheader);
        auto *pbody = new QVBoxLayout();
        pbody->setContentsMargins(18, 16, 18, 14);
        pbody->setSpacing(12);
        m_preview = new PreviewLabel();
        pbody->addWidget(m_preview, 1);
        auto *row = new QHBoxLayout();
        row->setSpacing(10);
        m_statusLabel = new QLabel(QString());
        m_statusLabel->setObjectName("status");
        m_statusLabel->setWordWrap(true);
        row->addWidget(m_statusLabel, 1);
        auto *newBtn = new QPushButton(QStringLiteral("New"));
        newBtn->setToolTip(QStringLiteral("Take another screenshot"));
        auto *saveasBtn = new QPushButton(QStringLiteral("Save as..."));
        m_saveBtn = new QPushButton(QStringLiteral("Save"));
        m_saveBtn->setToolTip(QStringLiteral("Save to ~/Pictures/Screenshots"));
        auto *copyBtn = new QPushButton(QStringLiteral("Copy"));
        copyBtn->setObjectName("primary");
        copyBtn->setToolTip(QStringLiteral("Copy the screenshot to the clipboard"));
        for (QPushButton *b : {newBtn, saveasBtn, m_saveBtn, copyBtn}) {
            b->setCursor(Qt::PointingHandCursor);
            row->addWidget(b);
        }
        QObject::connect(newBtn, &QPushButton::clicked, this, [this]() { newCapture(); });
        QObject::connect(saveasBtn, &QPushButton::clicked, this, [this]() { saveAs(); });
        QObject::connect(m_saveBtn, &QPushButton::clicked, this, [this]() { saveDefault(); });
        QObject::connect(copyBtn, &QPushButton::clicked, this, [this]() { copyToClipboard(); });
        pbody->addLayout(row);
        pl->addLayout(pbody, 1);
        m_stack->addWidget(previewPage);

        auto *esc = new QShortcut(QKeySequence(Qt::Key_Escape), this);
        QObject::connect(esc, &QShortcut::activated, this, [this]() { onEscape(); });
    }

    void onEscape() {
        if (m_stack->currentIndex() == 0) close();
        else newCapture();
    }

    void newCapture() {
        m_stack->setCurrentIndex(0);
        m_shot = QPixmap();
        m_preview->clearImage();
        m_statusLabel->clear();
        resize(660, 440);
        m_chooserStatus->setText(QStringLiteral("Press F10 in any app to open this window."));
        show();
        raise();
        activateWindow();
    }

    void backToChooser(const QString &message) {
        newCapture();
        if (!message.isEmpty()) m_chooserStatus->setText(message);
    }

    void startCapture(const QString &mode) {
        m_pendingMode = mode;
        m_chooserStatus->setText(QStringLiteral("Preparing the screenshot..."));
        hide();
        QTimer::singleShot(220, this, [this]() { doCapture(); });
    }

    void doCapture() {
        const QString mode = m_pendingMode;
        m_pendingMode.clear();
        if (mode == "full") {
            const QPixmap pixmap = grabVirtualDesktop();
            if (pixmap.isNull()) {
                backToChooser(QStringLiteral("Could not capture the screen. Try again."));
                return;
            }
            showPreview(pixmap);
            return;
        }
        closeOverlays();
        const QVector<WinInfo> windows = mode == "window" ? x11Windows() : QVector<WinInfo>();
        const QList<QScreen *> screens = QGuiApplication::screens();
        int made = 0;
        for (QScreen *screen : screens) {
            const QPixmap frozen = grabScreenPixmap(screen);
            if (frozen.isNull()) continue;
            auto *overlay = new CaptureOverlay(screen, frozen, mode, windows, gTheme);
            overlay->onSelected = [this](const QPixmap &p) { overlayResult(p); };
            overlay->setAttribute(Qt::WA_DeleteOnClose, true);
            m_overlays.append(overlay);
            ++made;
        }
        if (made == 0) {
            backToChooser(QStringLiteral("Could not capture the screen. Try again."));
            return;
        }
        for (CaptureOverlay *overlay : m_overlays) overlay->showFullScreen();
        for (CaptureOverlay *overlay : m_overlays) overlay->raise();
    }

    void closeOverlays() {
        const QList<CaptureOverlay *> list = m_overlays;
        m_overlays.clear();
        for (CaptureOverlay *overlay : list) {
            if (!overlay) continue;
            overlay->onSelected = nullptr;
            overlay->close();
        }
    }

    void overlayResult(const QPixmap &pixmap) {
        closeOverlays();
        if (pixmap.isNull()) {
            backToChooser(QString());
            return;
        }
        showPreview(pixmap);
    }

    void copyToClipboard() {
        if (m_shot.isNull()) return;
        QApplication::clipboard()->setPixmap(m_shot);
        m_statusLabel->setText(QStringLiteral("Copied to clipboard."));
    }

    QString defaultSavePath() const {
        QDir().mkpath(screenshotDir());
        return uniquePath(screenshotDir() + "/" + defaultFilename());
    }

    bool saveTo(QString path, const QString &label = QStringLiteral("Saved to")) {
        if (m_shot.isNull() || path.isEmpty()) return false;
        const QString base = QFileInfo(path).fileName();
        if (!path.toLower().endsWith(".png") && !base.contains('.')) path += ".png";
        const QString folder = QFileInfo(path).absolutePath();
        QDir().mkpath(folder);
        if (!m_shot.save(path, "PNG")) {
            m_statusLabel->setText(QStringLiteral("Could not save the screenshot to ") + path);
            return false;
        }
        m_lastDir = folder;
        m_statusLabel->setText(label + " " + path);
        return true;
    }

    void saveDefault() {
        if (saveTo(defaultSavePath())) m_saveBtn->setText(QStringLiteral("Saved"));
    }

    void saveAs() {
        if (m_shot.isNull()) return;
        const QString startDir = QDir(m_lastDir).exists() ? m_lastDir : screenshotDir();
        const QString start = startDir + "/" + defaultFilename();
        const QString path = QFileDialog::getSaveFileName(
            this, QStringLiteral("Save screenshot"), start,
            QStringLiteral("PNG image (*.png);;All files (*)"),
            nullptr, QFileDialog::DontUseNativeDialog);
        if (!path.isEmpty() && saveTo(path)) m_saveBtn->setText(QStringLiteral("Saved"));
    }

    void closeEvent(QCloseEvent *event) override {
        closeOverlays();
        QMainWindow::closeEvent(event);
    }

    QStackedWidget *m_stack = nullptr;
    PreviewLabel *m_preview = nullptr;
    QLabel *m_infoLabel = nullptr;
    QLabel *m_statusLabel = nullptr;
    QLabel *m_chooserStatus = nullptr;
    QPushButton *m_saveBtn = nullptr;
    QPixmap m_shot;
    QString m_lastDir;
    QList<CaptureOverlay *> m_overlays;
    QString m_pendingMode;
};

// ---------------------------------------------------------------------------
// main
// ---------------------------------------------------------------------------
static QString argValue(const QStringList &args, const QString &name) {
    const int idx = args.indexOf(name);
    if (idx >= 0 && idx + 1 < args.size()) return args.at(idx + 1);
    return QString();
}

int main(int argc, char **argv) {
    QStringList args;
    for (int i = 1; i < argc; ++i) args.append(QString::fromLocal8Bit(argv[i]));
    const QString grabOut = argValue(args, "--grab");
    const QString shotOut = argValue(args, "--screenshot");
    const QString previewFile = argValue(args, "--test-preview");

    QApplication app(argc, argv);
    app.setApplicationName(APP_NAME);
    app.setFont(QFont(QStringLiteral("Ubuntu"), 10));
    gTheme = Theme::load();
    QIcon::setThemeName(gTheme.iconTheme);

    ScreenshotWindow window;

    if (!grabOut.isEmpty()) {
        window.hide();
        QTimer::singleShot(300, &app, [&]() {
            const QPixmap pixmap = grabVirtualDesktop();
            const bool ok = !pixmap.isNull() && pixmap.save(grabOut, "PNG");
            QTextStream(stdout) << (ok ? "Saved " : "Failed to save ") << grabOut << "\n";
            QCoreApplication::exit(ok ? 0 : 1);
        });
        return app.exec();
    }

    if (!previewFile.isEmpty()) {
        QPixmap pixmap(previewFile);
        if (pixmap.isNull()) {
            pixmap = QPixmap(800, 500);
            pixmap.fill(QColor(gTheme.color("bg_card", "#0f2119")));
        }
        window.showPreview(pixmap);
        // showPreview copies to the clipboard; keep the original status text.
        // (Same visible result as the Python app.)
    } else {
        window.show();
    }

    if (!shotOut.isEmpty()) {
        QTimer::singleShot(800, &app, [&]() {
            window.grab().save(shotOut, "PNG");
            QTextStream(stdout) << "Saved window picture " << shotOut << "\n";
            QCoreApplication::quit();
        });
    }
    return app.exec();
}

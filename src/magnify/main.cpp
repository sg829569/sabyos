// sabyOS Magnifier - C++17 / Qt5 Widgets + X11
//
// A screen magnifier with four view modes:
//   Full   - zooms the whole desktop in a full-screen layer.  Like Windows 11,
//            the view stays still while the cursor is in the middle of the
//            screen.  It pans only when the cursor comes near a screen edge,
//            toward that edge, and the speed grows as the cursor gets closer
//            to the edge (Hotfix 60).  Zoom changes keep the view center.
//            Only the small top-center control bar takes mouse input; the rest
//            of the screen passes clicks and keys through to the apps below.
//   Pane   - floating 560x360 window with a title bar; drag it by the bar.
//   Lens   - small input-transparent window that follows the mouse.
//   Docked - 200px high strip at the top of the screen (_NET_WM_STRUT_PARTIAL).
//
// The app is single-instance (QLocalServer).  Extra starts forward commands:
//   sabyos-magnify --zoom-in | --zoom-out | --reset | --invert
//   sabyos-magnify --mode [full|pane|lens|docked]
//   sabyos-magnify --close | --toggle
//
// Capture: on X11 the desktop is composited from the redirected window
// pixmaps (XCompositeNameWindowPixmap) so the magnifier never captures its
// own window.  When no compositor is running we redirect top-level windows
// in XComposite Automatic mode (the screen keeps drawing normally) and
// unredirect them on exit.  XShmGetImage (MIT-SHM) is the fast root grab,
// with QScreen::grabWindow as the last fallback.
//
// Build: see build.sh in this folder.
#include <QtWidgets>
#include <QtNetwork/QLocalServer>
#include <QtNetwork/QLocalSocket>
#include <QtGui/QGuiApplication>
#include <QtGui/QScreen>
#include <QtGui/QCursor>
#include <QHash>

#include <cmath>
#include <csignal>
#include <cstdio>
#include <unistd.h>
#include <sys/ipc.h>
#include <sys/shm.h>

#ifdef Q_OS_LINUX
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/extensions/XShm.h>
#include <X11/extensions/Xcomposite.h>
#include <X11/extensions/shape.h>
#endif

static const char *kSocketName = "sabyos-magnify-ipc";
static const int kBarH = 34;
// Windows 11 Magnifier range: 100% to 1600%, 200% at start, 25% steps.
static const double kZoomMin = 1.0;
static const double kZoomMax = 16.0;
static const double kZoomStep = 0.25;
static const double kZoomDefault = 2.0;

static volatile sig_atomic_t g_stop = 0;

static void stopHandler(int) {
    g_stop = 1;
}

// ---------------------------------------------------------------------------
// Theme palette (/etc/sabyos/theme: saby-green | dex-pink)
// ---------------------------------------------------------------------------

struct Palette {
    QString id;
    QString bg;
    QString bar;
    QString border;
    QString text;
    QString accent;
    QString button;
};

static QString sabyosRoot() {
    return QString::fromLocal8Bit(qgetenv("SABYOS_ROOT")).trimmed();
}

static Palette loadPalette() {
    QString id = "saby-green";
    QFile f(sabyosRoot() + "/etc/sabyos/theme");
    if (f.open(QIODevice::ReadOnly)) {
        QString value = QString::fromUtf8(f.readAll()).trimmed().toLower();
        if (value.contains("dex-pink") || value.contains("pink")) {
            id = "dex-pink";
        }
    }
    if (id == "dex-pink") {
        return {id, "#2b1626", "#20101c", "#4a2540", "#f6e8f1", "#ff66b2", "#3a1c30"};
    }
    return {id, "#0f2417", "#0b1c12", "#1e4030", "#e8f6ee", "#2ecc71", "#143322"};
}

// ---------------------------------------------------------------------------
// Modes
// ---------------------------------------------------------------------------

enum class MagMode { Full, Pane, Lens, Docked };

static QString modeName(MagMode m) {
    switch (m) {
    case MagMode::Full: return QStringLiteral("Full");
    case MagMode::Pane: return QStringLiteral("Pane");
    case MagMode::Lens: return QStringLiteral("Lens");
    case MagMode::Docked: return QStringLiteral("Docked");
    }
    return QStringLiteral("Full");
}

static bool parseMode(const QString &name, MagMode &out) {
    const QString s = name.trimmed().toLower();
    if (s == "full" || s == "fullscreen" || s == "full-screen") { out = MagMode::Full; return true; }
    if (s == "pane" || s == "window") { out = MagMode::Pane; return true; }
    if (s == "lens") { out = MagMode::Lens; return true; }
    if (s == "docked" || s == "dock") { out = MagMode::Docked; return true; }
    return false;
}

static MagMode nextMode(MagMode m) {
    switch (m) {
    case MagMode::Full: return MagMode::Pane;
    case MagMode::Pane: return MagMode::Lens;
    case MagMode::Lens: return MagMode::Docked;
    case MagMode::Docked: return MagMode::Full;
    }
    return MagMode::Full;
}

// ---------------------------------------------------------------------------
// X11 capture: composite of redirected windows (self-free), MIT-SHM root
// grab, and Qt grabWindow as the final fallback.
// ---------------------------------------------------------------------------

#ifdef Q_OS_LINUX
static int g_xerror = 0;
static int xErrorHandler(Display *, XErrorEvent *ev) {
    g_xerror = ev ? ev->error_code : 1;
    return 0;
}
#endif

class CaptureX11 {
public:
    Display *dpy = nullptr;
    Window root = 0;
    int screenW = 0;
    int screenH = 0;
    QColor rootBg = QColor("#0b1711");
    bool hasShmExt = false;
    XImage *shmImg = nullptr;
    XShmSegmentInfo shmInfo{};
    bool shmTried = false;
    bool shmBad = false;
    bool shmAttached = false;
    bool redirectedByUs = false;

    bool init() {
#ifdef Q_OS_LINUX
        if (QGuiApplication::platformName() != QLatin1String("xcb")) return false;
        dpy = XOpenDisplay(nullptr);
        if (!dpy) return false;
        XSetErrorHandler(xErrorHandler);
        const int scr = DefaultScreen(dpy);
        root = RootWindow(dpy, scr);
        screenW = DisplayWidth(dpy, scr);
        screenH = DisplayHeight(dpy, scr);
        hasShmExt = XShmQueryExtension(dpy) ? true : false;
        // Read the desktop background colour so the composited view matches
        // the screen where no window is present.  Sample a grid of the root
        // image (before redirection) and take the most common colour: a single
        // pixel can belong to an app window or its frame at start.
        g_xerror = 0;
        XImage *rootShot = XGetImage(dpy, root, 0, 0, (unsigned int)screenW,
                                     (unsigned int)screenH, AllPlanes, ZPixmap);
        if (rootShot && !g_xerror) {
            QHash<unsigned long, int> counts;
            for (int y = 0; y < screenH; y += 32) {
                for (int x = 0; x < screenW; x += 32) {
                    counts[XGetPixel(rootShot, x, y)]++;
                }
            }
            unsigned long best = 0;
            int bestN = -1;
            for (auto it = counts.constBegin(); it != counts.constEnd(); ++it) {
                if (it.value() > bestN) { bestN = it.value(); best = it.key(); }
            }
            if (bestN > 0) {
                rootBg = QColor((int)((best >> 16) & 0xff), (int)((best >> 8) & 0xff), (int)(best & 0xff));
            }
        }
        if (rootShot) XDestroyImage(rootShot);
        if (qEnvironmentVariableIsSet("SABYOS_MAGNIFY_DEBUG")) {
            std::fprintf(stderr, "magnify: rootBg=%s\n", rootBg.name().toLatin1().constData());
        }
        // If no compositor owns the screen, redirect top-level windows in
        // Automatic mode ourselves.  The X server keeps drawing them normally
        // while also giving us self-free window pixmaps.  When a compositor
        // (KWin, xcompmgr) is already active it has done the redirection and
        // we only read its pixmaps.
        const QByteArray cmName = "_NET_WM_CM_S" + QByteArray::number(scr);
        const Window cmOwner = XGetSelectionOwner(dpy, XInternAtom(dpy, cmName.constData(), False));
        if (!cmOwner) {
            g_xerror = 0;
            XCompositeRedirectSubwindows(dpy, root, CompositeRedirectAutomatic);
            XSync(dpy, False);
            if (!g_xerror) redirectedByUs = true;
        }
        return true;
#else
        return false;
#endif
    }

    void cleanup() {
#ifdef Q_OS_LINUX
        if (dpy && redirectedByUs) {
            XCompositeUnredirectSubwindows(dpy, root, CompositeRedirectAutomatic);
            XSync(dpy, False);
            redirectedByUs = false;
        }
        destroyShm();
        if (dpy) {
            XCloseDisplay(dpy);
            dpy = nullptr;
        }
#endif
    }

    Window topAncestor(Window w) {
#ifdef Q_OS_LINUX
        if (!dpy || !w) return 0;
        Window cur = w;
        for (int i = 0; i < 32; i++) {
            Window rr = 0, parent = 0, *children = nullptr;
            unsigned int n = 0;
            g_xerror = 0;
            Status ok = XQueryTree(dpy, cur, &rr, &parent, &children, &n);
            if (children) XFree(children);
            if (!ok || g_xerror || !parent || parent == root) break;
            cur = parent;
        }
        return cur;
#else
        Q_UNUSED(w);
        return 0;
#endif
    }

    // Capture a rectangle of the desktop by painting the redirected pixmaps
    // of all top-level windows except our own window.  Returns false when a
    // visible window cannot be read (caller then uses the root fallback).
    bool composite(int sx, int sy, int w, int h, Window selfWin, QImage &out) {
#ifdef Q_OS_LINUX
        if (!dpy || w <= 0 || h <= 0) return false;
        const Window selfTop = topAncestor(selfWin);
        Window rr = 0, pr = 0, *children = nullptr;
        unsigned int n = 0;
        g_xerror = 0;
        if (!XQueryTree(dpy, root, &rr, &pr, &children, &n) || g_xerror) {
            if (children) XFree(children);
            return false;
        }
        QImage img(w, h, QImage::Format_RGB32);
        img.fill(rootBg);
        QPainter painter(&img);
        bool anyFail = false;
        const bool debug = qEnvironmentVariableIsSet("SABYOS_MAGNIFY_DEBUG");
        if (debug) std::fprintf(stderr, "magnify: composite self=0x%lx top=0x%lx kids=%u\n",
                               (unsigned long)selfWin, (unsigned long)selfTop, n);
        const QRect viewRect(sx, sy, w, h);
        for (unsigned int i = 0; i < n; i++) {
            const Window win = children[i];
            if (!win || win == selfTop) continue;
            XWindowAttributes attr;
            g_xerror = 0;
            if (!XGetWindowAttributes(dpy, win, &attr) || g_xerror) continue;
            if (attr.map_state != IsViewable || attr.c_class == InputOnly) continue;
            if (attr.width <= 0 || attr.height <= 0) continue;
            int ax = 0, ay = 0;
            Window childRet = 0;
            g_xerror = 0;
            if (!XTranslateCoordinates(dpy, win, root, 0, 0, &ax, &ay, &childRet) || g_xerror) continue;
            const QRect vis = QRect(ax, ay, attr.width, attr.height).intersected(viewRect);
            if (vis.isEmpty()) continue;
            // Tiny helper windows (Qt selection owners, 1x1 windows) can have
            // empty pixmaps; only real app windows make the composite fail.
            const bool realWindow = attr.width >= 32 && attr.height >= 32;
            g_xerror = 0;
            const Pixmap pm = XCompositeNameWindowPixmap(dpy, win);
            XSync(dpy, False);
            if (!pm || g_xerror) {
                if (debug) std::fprintf(stderr, "  fail pm win=0x%lx %dx%d err=%d pm=0x%lx\n",
                                        (unsigned long)win, attr.width, attr.height, g_xerror, (unsigned long)pm);
                if (realWindow) anyFail = true;
                continue;
            }
            int gx = 0, gy = 0;
            unsigned int gw = 0, gh = 0, gb = 0, gd = 0;
            Window gr = 0;
            g_xerror = 0;
            XGetGeometry(dpy, pm, &gr, &gx, &gy, &gw, &gh, &gb, &gd);
            XSync(dpy, False);
            if (debug) std::fprintf(stderr, "  win=0x%lx %dx%d+%d+%d pm=0x%lx geo=%ux%u err=%d\n",
                                    (unsigned long)win, attr.width, attr.height, ax, ay,
                                    (unsigned long)pm, gw, gh, g_xerror);
            if (g_xerror || gw == 0 || gh == 0) {
                if (realWindow) anyFail = true;
                XFreePixmap(dpy, pm);
                continue;
            }
            const QRect pvis = vis.intersected(QRect(ax, ay, (int)gw, (int)gh));
            if (pvis.isEmpty()) {
                XFreePixmap(dpy, pm);
                continue;
            }
            const int rx = pvis.x() - ax;
            const int ry = pvis.y() - ay;
            g_xerror = 0;
            XImage *xi = XGetImage(dpy, pm, rx, ry, (unsigned int)pvis.width(),
                                   (unsigned int)pvis.height(), AllPlanes, ZPixmap);
            if (!xi || g_xerror) {
                if (realWindow) anyFail = true;
                if (xi) XDestroyImage(xi);
                XFreePixmap(dpy, pm);
                continue;
            }
            if (xi->bits_per_pixel == 32 && xi->byte_order == LSBFirst) {
                QImage wi(reinterpret_cast<const uchar *>(xi->data), pvis.width(), pvis.height(),
                          xi->bytes_per_line, QImage::Format_RGB32);
                painter.drawImage(pvis.x() - sx, pvis.y() - sy, wi);
            } else {
                QImage wi(pvis.width(), pvis.height(), QImage::Format_RGB32);
                for (int yy = 0; yy < pvis.height(); yy++) {
                    for (int xx = 0; xx < pvis.width(); xx++) {
                        const unsigned long px = XGetPixel(xi, xx, yy);
                        wi.setPixel(xx, yy, qRgb((px >> 16) & 0xff, (px >> 8) & 0xff, px & 0xff));
                    }
                }
                painter.drawImage(pvis.x() - sx, pvis.y() - sy, wi);
            }
            XDestroyImage(xi);
            XFreePixmap(dpy, pm);
        }
        if (children) XFree(children);
        painter.end();
        if (debug) std::fprintf(stderr, "magnify: composite done anyFail=%d\n", anyFail ? 1 : 0);
        if (anyFail) return false;
        out = img;
        return true;
#else
        Q_UNUSED(sx); Q_UNUSED(sy); Q_UNUSED(w); Q_UNUSED(h); Q_UNUSED(selfWin); Q_UNUSED(out);
        return false;
#endif
    }

    void destroyShm() {
#ifdef Q_OS_LINUX
        if (!shmImg) return;
        if (dpy && shmAttached) {
            XShmDetach(dpy, &shmInfo);
            XSync(dpy, False);
            shmAttached = false;
        }
        XDestroyImage(shmImg);
        shmImg = nullptr;
        if (shmInfo.shmaddr && shmInfo.shmaddr != (char *)-1) {
            shmdt(shmInfo.shmaddr);
        }
        shmInfo.shmaddr = nullptr;
        shmInfo.shmid = -1;
#endif
    }

    // MIT-SHM full-screen grab, cropped to the requested rectangle.
    bool shmGrab(int sx, int sy, int w, int h, QImage &out) {
#ifdef Q_OS_LINUX
        if (!dpy || shmBad || !hasShmExt || w <= 0 || h <= 0) return false;
        if (!shmTried) {
            shmTried = true;
            const int scr = DefaultScreen(dpy);
            shmImg = XShmCreateImage(dpy, DefaultVisual(dpy, scr),
                                     (unsigned int)DefaultDepth(dpy, scr), ZPixmap,
                                     nullptr, &shmInfo,
                                     (unsigned int)screenW, (unsigned int)screenH);
            if (!shmImg) { shmBad = true; return false; }
            shmInfo.shmid = shmget(IPC_PRIVATE,
                                   (size_t)shmImg->bytes_per_line * (size_t)shmImg->height,
                                   IPC_CREAT | 0600);
            if (shmInfo.shmid < 0) {
                shmImg->data = nullptr;
                XDestroyImage(shmImg);
                shmImg = nullptr;
                shmBad = true;
                return false;
            }
            shmInfo.shmaddr = shmImg->data = static_cast<char *>(shmat(shmInfo.shmid, nullptr, 0));
            if (shmInfo.shmaddr == reinterpret_cast<char *>(-1)) {
                shmInfo.shmaddr = nullptr;
                shmImg->data = nullptr;
                XDestroyImage(shmImg);
                shmImg = nullptr;
                shmctl(shmInfo.shmid, IPC_RMID, nullptr);
                shmBad = true;
                return false;
            }
            shmInfo.readOnly = False;
            g_xerror = 0;
            XShmAttach(dpy, &shmInfo);
            XSync(dpy, False);
            if (g_xerror) {
                shmdt(shmInfo.shmaddr);
                shmImg->data = nullptr;
                XDestroyImage(shmImg);
                shmImg = nullptr;
                shmctl(shmInfo.shmid, IPC_RMID, nullptr);
                shmInfo.shmaddr = nullptr;
                shmBad = true;
                return false;
            }
            shmAttached = true;
            shmctl(shmInfo.shmid, IPC_RMID, nullptr);
        }
        if (!shmImg) return false;
        g_xerror = 0;
        const Bool ok = XShmGetImage(dpy, root, shmImg, 0, 0, AllPlanes);
        XSync(dpy, False);
        if (qEnvironmentVariableIsSet("SABYOS_MAGNIFY_DEBUG")) {
            std::fprintf(stderr, "magnify: shmGrab ok=%d err=%d bpp=%d order=%d\\n",
                         ok ? 1 : 0, g_xerror, shmImg ? shmImg->bits_per_pixel : -1,
                         shmImg ? shmImg->byte_order : -1);
        }
        if (!ok || g_xerror) return false;
        if (shmImg->bits_per_pixel != 32 || shmImg->byte_order != LSBFirst) return false;
        const QImage full(reinterpret_cast<const uchar *>(shmImg->data), screenW, screenH,
                          shmImg->bytes_per_line, QImage::Format_RGB32);
        const QRect r = QRect(sx, sy, w, h).intersected(QRect(0, 0, screenW, screenH));
        if (r.isEmpty()) return false;
        out = full.copy(r);
        return !out.isNull();
#else
        Q_UNUSED(sx); Q_UNUSED(sy); Q_UNUSED(w); Q_UNUSED(h); Q_UNUSED(out);
        return false;
#endif
    }

    bool grab(int sx, int sy, int w, int h, Window selfWin, QScreen *screen, QImage &out) {
        if (w <= 0 || h <= 0) return false;
        const bool debug = qEnvironmentVariableIsSet("SABYOS_MAGNIFY_DEBUG");
        if (dpy) {
            if (!qEnvironmentVariableIsSet("SABYOS_MAGNIFY_FALLBACK") &&
                composite(sx, sy, w, h, selfWin, out)) {
                if (debug) std::fprintf(stderr, "magnify: capture composite %dx%d\n", w, h);
                return true;
            }
            if (shmGrab(sx, sy, w, h, out)) {
                if (debug) std::fprintf(stderr, "magnify: capture shm %dx%d\n", w, h);
                return true;
            }
        }
        if (screen) {
            const QPixmap pm = screen->grabWindow(0, sx, sy, w, h);
            if (!pm.isNull()) {
                QImage im = pm.toImage().convertToFormat(QImage::Format_RGB32);
                if (!im.isNull() && im.width() == w && im.height() == h) {
                    if (debug) std::fprintf(stderr, "magnify: capture grabWindow %dx%d\n", w, h);
                    out = im;
                    return true;
                }
            }
        }
        if (debug) std::fprintf(stderr, "magnify: capture FAILED %dx%d\n", w, h);
        return false;
    }
};

// ---------------------------------------------------------------------------
// Magnifier widget
// ---------------------------------------------------------------------------

class Magnifier : public QWidget {
public:
    Magnifier(MagMode mode, bool invert, const Palette &pal)
        : pal_(pal), mode_(mode), invert_(invert) {
        setWindowTitle(QStringLiteral("sabyOS Magnifier"));
        setAttribute(Qt::WA_QuitOnClose, true);
        isX11_ = (QGuiApplication::platformName() == QLatin1String("xcb"));
        if (isX11_) {
            cap_.init();
        }
        setupBar();
        applyMode();
        connect(&timer_, &QTimer::timeout, this, [this]() { tick(); });
        timer_.start(33);
        connect(&signalTimer_, &QTimer::timeout, this, [this]() {
            if (g_stop) quitApp();
        });
        signalTimer_.start(150);
    }

    ~Magnifier() override {
        cleanup();
    }

    void start() {
        started_ = true;
        show();
        raise();
        nativeBypass_ = (mode_ == MagMode::Full);
        if (qEnvironmentVariableIsSet("SABYOS_MAGNIFY_DEBUG")) {
            std::fprintf(stderr, "magnify: start winId=0x%lx internal=0x%lx handle=0x%lx\n",
                         (unsigned long)winId(), (unsigned long)internalWinId(),
                         (unsigned long)(windowHandle() ? windowHandle()->winId() : 0));
        }
        if (mode_ != MagMode::Lens && mode_ != MagMode::Full) activateWindow();
        QTimer::singleShot(0, this, [this]() { afterShow(); });
        QTimer::singleShot(80, this, [this]() { afterShow(); });
        tick();
    }

    void handleCommand(const QString &raw) {
        const QStringList parts = raw.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (parts.isEmpty()) return;
        const QString c = parts.first().toLower();
        if (c == QLatin1String("--zoom-in")) {
            zoomBy(kZoomStep);
        } else if (c == QLatin1String("--zoom-out")) {
            zoomBy(-kZoomStep);
        } else if (c == QLatin1String("--reset")) {
            setZoom(kZoomDefault);
            afterChange();
        } else if (c == QLatin1String("--toggle-zoom")) {
            // Ctrl+Alt+Minus in Windows 11: switch between 100% and the set zoom.
            if (zoom_ > kZoomMin + 1e-6) {
                lastZoom_ = zoom_;
                zoom_ = kZoomMin;
            } else {
                zoom_ = lastZoom_;
            }
            afterChange();
        } else if (c == QLatin1String("--invert")) {
            invert_ = !invert_;
            afterChange();
        } else if (c == QLatin1String("--mode")) {
            MagMode m;
            if (parts.size() > 1 && parseMode(parts[1], m)) {
                setMode(m);
            } else {
                cycleMode();
            }
        } else if (c == QLatin1String("--close") || c == QLatin1String("--quit") ||
                   c == QLatin1String("--toggle")) {
            quitApp();
        } else if (c == QLatin1String("--zoom") && parts.size() > 1) {
            bool ok = false;
            const double v = parts[1].toDouble(&ok);
            if (ok) {
                setZoom(v > 4.0 ? v / 100.0 : v);
                afterChange();
            }
        }
    }

    void quitApp() {
        if (quitting_) return;
        quitting_ = true;
        cleanup();
        QCoreApplication::quit();
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.fillRect(rect(), QColor(pal_.bg));
        if (frameValid_ && !frame_.isNull()) {
            const QRect vr = viewRect();
            p.setRenderHint(QPainter::SmoothPixmapTransform, true);
            p.drawImage(vr, frame_);
            p.setRenderHint(QPainter::SmoothPixmapTransform, false);
        }
        p.setPen(QPen(QColor(pal_.accent), 2));
        p.drawRect(rect().adjusted(1, 1, -1, -1));
        if (mode_ == MagMode::Lens) {
            // Hotfix 59: Lens has no toolbar, so draw its own Exit button in
            // the top-right corner.  Only this small rectangle takes mouse
            // input (see applyInputShape); the rest of the lens lets clicks
            // pass through to the window below.
            const QRect er = exitRect();
            const bool hot = er.contains(mapFromGlobal(QCursor::pos()));
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setPen(QPen(QColor(pal_.accent), 1));
            p.setBrush(QColor(hot ? pal_.accent : pal_.bar));
            p.drawRoundedRect(QRectF(er).adjusted(0.5, 0.5, -0.5, -0.5), 5, 5);
            p.setPen(QColor(hot ? pal_.bg : pal_.text));
            QFont f = p.font();
            f.setPixelSize(12);
            f.setBold(true);
            p.setFont(f);
            p.drawText(er, Qt::AlignCenter, QStringLiteral("Exit"));
            p.setRenderHint(QPainter::Antialiasing, false);
        }
    }

    // The Exit button of Lens mode (inside the lens window, top-right).
    QRect exitRect() const {
        const int w = 66, h = 26;
        return QRect(qMax(4, width() - w - 8), 8, w, h);
    }

    void resizeEvent(QResizeEvent *e) override {
        QWidget::resizeEvent(e);
        if (!bar_) return;
        if (mode_ == MagMode::Full) {
            bar_->setGeometry((width() - barWidth_) / 2, 0, barWidth_, kBarH);
        } else {
            bar_->setGeometry(0, 0, width(), kBarH);
        }
        if (isX11_ && started_ && (mode_ == MagMode::Full || mode_ == MagMode::Lens)) {
            QTimer::singleShot(0, this, [this]() { applyInputShape(); });
        }
    }

    void mousePressEvent(QMouseEvent *e) override {
        // Hotfix 59: the Lens Exit button is the only part of the lens that
        // takes mouse input.
        if (mode_ == MagMode::Lens && e->button() == Qt::LeftButton &&
            exitRect().contains(e->pos())) {
            e->accept();
            return;
        }
        if (e->button() == Qt::LeftButton && mode_ == MagMode::Pane && e->pos().y() <= kBarH) {
            dragging_ = true;
            dragOffset_ = e->globalPos() - frameGeometry().topLeft();
            e->accept();
            return;
        }
        QWidget::mousePressEvent(e);
    }

    void mouseMoveEvent(QMouseEvent *e) override {
        if (dragging_ && (e->buttons() & Qt::LeftButton)) {
            move(e->globalPos() - dragOffset_);
            paneGeo_ = geometry();
            e->accept();
            return;
        }
        QWidget::mouseMoveEvent(e);
    }

    void mouseReleaseEvent(QMouseEvent *e) override {
        if (mode_ == MagMode::Lens && e->button() == Qt::LeftButton) {
            if (exitRect().contains(e->pos())) quitApp();
            e->accept();
            return;
        }
        if (e->button() == Qt::LeftButton && dragging_) {
            dragging_ = false;
            paneGeo_ = geometry();
            e->accept();
            return;
        }
        QWidget::mouseReleaseEvent(e);
    }

    void wheelEvent(QWheelEvent *e) override {
        if (e->angleDelta().y() > 0) zoomBy(kZoomStep);
        else if (e->angleDelta().y() < 0) zoomBy(-kZoomStep);
        e->accept();
    }

    void keyPressEvent(QKeyEvent *e) override {
        switch (e->key()) {
        case Qt::Key_Escape:
        case Qt::Key_Q:
            quitApp();
            return;
        case Qt::Key_Plus:
        case Qt::Key_Equal:
            zoomBy(kZoomStep);
            return;
        case Qt::Key_Minus:
        case Qt::Key_Underscore:
            zoomBy(-kZoomStep);
            return;
        case Qt::Key_0:
            setZoom(kZoomDefault);
            afterChange();
            return;
        case Qt::Key_I:
            invert_ = !invert_;
            afterChange();
            return;
        case Qt::Key_M:
            cycleMode();
            return;
        case Qt::Key_F:
            setMode(MagMode::Full);
            return;
        case Qt::Key_P:
            setMode(MagMode::Pane);
            return;
        case Qt::Key_L:
            setMode(MagMode::Lens);
            return;
        case Qt::Key_D:
            setMode(MagMode::Docked);
            return;
        default:
            break;
        }
        QWidget::keyPressEvent(e);
    }

    void closeEvent(QCloseEvent *e) override {
        cleanup();
        e->accept();
        QCoreApplication::quit();
    }

private:
    QRect viewRect() const {
        if (mode_ == MagMode::Pane || mode_ == MagMode::Docked) {
            return QRect(0, kBarH, width(), qMax(1, height() - kBarH));
        }
        return rect();
    }

    QScreen *screenFor(const QPoint &pos) const {
        QScreen *s = QGuiApplication::screenAt(pos);
        if (!s) s = QGuiApplication::primaryScreen();
        return s;
    }

    void setupBar() {
        bar_ = new QWidget(this);
        bar_->setObjectName(QStringLiteral("magbar"));
        bar_->setAttribute(Qt::WA_StyledBackground, true);
        auto *lay = new QHBoxLayout(bar_);
        lay->setContentsMargins(8, 0, 4, 0);
        lay->setSpacing(4);

        titleLabel_ = new QLabel(QStringLiteral("Magnifier"), bar_);
        titleLabel_->setObjectName(QStringLiteral("magtitle"));
        zoomLabel_ = new QLabel(QStringLiteral("200%"), bar_);
        zoomLabel_->setObjectName(QStringLiteral("magzoom"));
        zoomLabel_->setAlignment(Qt::AlignCenter);
        zoomLabel_->setMinimumWidth(44);
        auto *sep = new QLabel(QStringLiteral("|"), bar_);
        sep->setObjectName(QStringLiteral("magsep"));

        btnOut_ = makeButton(QStringLiteral("-"), QStringLiteral("Zoom out (-)"));
        btnIn_ = makeButton(QStringLiteral("+"), QStringLiteral("Zoom in (+)"));
        btnInv_ = makeButton(QStringLiteral("Invert"), QStringLiteral("Invert colors (I)"));
        btnInv_->setCheckable(true);
        btnMode_ = makeButton(QStringLiteral("Full"), QStringLiteral("Change mode (M)"));
        btnClose_ = makeButton(QStringLiteral("X"), QStringLiteral("Close (Esc)"));

        connect(btnOut_, &QPushButton::clicked, this, [this]() { zoomBy(-kZoomStep); });
        connect(btnIn_, &QPushButton::clicked, this, [this]() { zoomBy(kZoomStep); });
        connect(btnInv_, &QPushButton::clicked, this, [this]() { invert_ = !invert_; afterChange(); });
        connect(btnMode_, &QPushButton::clicked, this, [this]() { cycleMode(); });
        connect(btnClose_, &QPushButton::clicked, this, [this]() { quitApp(); });

        lay->addWidget(titleLabel_);
        lay->addStretch(1);
        lay->addWidget(btnOut_);
        lay->addWidget(zoomLabel_);
        lay->addWidget(btnIn_);
        lay->addWidget(sep);
        lay->addWidget(btnMode_);
        lay->addWidget(btnInv_);
        lay->addWidget(btnClose_);

        bar_->setStyleSheet(QString(
            "QWidget#magbar { background: %1; border-bottom: 1px solid %2; }"
            "QLabel { color: %3; font-size: 12px; }"
            "QLabel#magtitle { font-weight: bold; }"
            "QLabel#magzoom { color: %2; font-weight: bold; }"
            "QLabel#magsep { color: %2; }"
            "QPushButton { background: %4; border: 1px solid %2; color: %3;"
            " border-radius: 3px; padding: 0px 5px; font-size: 12px; min-height: 20px; }"
            "QPushButton:hover { background: %2; color: #04110b; }"
            "QPushButton:checked { background: %2; color: #04110b; }")
            .arg(pal_.bar, pal_.accent, pal_.text, pal_.button));
        bar_->setFixedHeight(kBarH);
    }

    QPushButton *makeButton(const QString &text, const QString &tip) {
        auto *b = new QPushButton(text, bar_);
        b->setToolTip(tip);
        b->setFocusPolicy(Qt::NoFocus);
        b->setCursor(Qt::PointingHandCursor);
        if (text.size() <= 1) b->setFixedWidth(26);
        else if (text == QLatin1String("Invert")) b->setFixedWidth(52);
        else b->setFixedWidth(64);
        return b;
    }

    void updateBar() {
        if (!bar_) return;
        zoomLabel_->setText(QString::number(qRound(zoom_ * 100.0)) + QStringLiteral("%"));
        btnInv_->setChecked(invert_);
        btnMode_->setText(modeName(mode_));
    }

    void applyMode() {
        clearStrut();
        frameValid_ = false;
        dragging_ = false;
        Qt::WindowFlags flags = Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool;
        // Hotfix 59: Lens no longer uses Qt::WindowTransparentForInput.  Its
        // input shape is empty except for the Exit button (applyInputShape).
        // Full is an override-redirect layer (Hotfix 58).  With a window
        // manager, changing modes remaps the window and the manager restores
        // its old maximized geometry (for example 1280x800 on a 1280x800
        // screen).  The clicks-through layer then covered the whole screen
        // and swallowed all clicks.  Without a manager there is no stale
        // geometry to restore.
        const bool wantBypass = (mode_ == MagMode::Full);
        if (wantBypass) flags |= Qt::X11BypassWindowManagerHint;
        if (mode_ == MagMode::Lens || mode_ == MagMode::Full) flags |= Qt::WindowDoesNotAcceptFocus;
        if (started_ && windowHandle() && nativeBypass_ != wantBypass) {
            // Never change override-redirect on a window that the window
            // manager already knows.  KWin can keep such a window unmapped
            // or put it below other windows after the mode switch.  Destroy
            // the native window; show() below creates a fresh X window with
            // the flags of the new mode.
            destroy();
        }
        setWindowFlags(flags);
        setAttribute(Qt::WA_ShowWithoutActivating, mode_ == MagMode::Lens || mode_ == MagMode::Full);
        setFocusPolicy(mode_ == MagMode::Pane || mode_ == MagMode::Docked ? Qt::StrongFocus : Qt::NoFocus);
        bar_->setVisible(mode_ != MagMode::Lens);
        titleLabel_->setVisible(true);
        placeWindow();
        updateBar();
        if (started_) {
            show();
            raise();
            nativeBypass_ = wantBypass;
            if (mode_ == MagMode::Pane || mode_ == MagMode::Docked) activateWindow();
            QTimer::singleShot(0, this, [this]() { afterShow(); });
            QTimer::singleShot(80, this, [this]() { afterShow(); });
        }
    }

    // Put the window at the geometry for the current mode.  Called before
    // show and again after show: a window manager can move or resize a window
    // when it maps it (for example after a mode switch remaps the window).
    void placeWindow() {
        QScreen *scr = (mode_ == MagMode::Full) ? QGuiApplication::primaryScreen()
                                                : screenFor(QCursor::pos());
        if (!scr) scr = QGuiApplication::primaryScreen();
        if (!scr) return;
        const QRect sg = scr->geometry();
        if (mode_ == MagMode::Full) {
            barWidth_ = qMin(380, sg.width());
            if (geometry() != sg) setGeometry(sg);
            bar_->setGeometry((sg.width() - barWidth_) / 2, 0, barWidth_, kBarH);
        } else if (mode_ == MagMode::Docked) {
            const int h = 200;
            if (geometry() != QRect(sg.x(), sg.y(), sg.width(), h))
                setGeometry(sg.x(), sg.y(), sg.width(), h);
            bar_->setGeometry(0, 0, sg.width(), kBarH);
        } else if (mode_ == MagMode::Lens) {
            const int w = 360, h = 240;
            const QPoint pos = QCursor::pos();
            const QRect target(qBound(sg.x(), pos.x() - w / 2, sg.x() + sg.width() - w),
                               qBound(sg.y(), pos.y() - h / 2, sg.y() + sg.height() - h),
                               w, h);
            if (geometry() != target) setGeometry(target);
        } else {
            if (!paneGeo_.isValid()) {
                const int w = 560, h = 360;
                paneGeo_ = QRect(sg.x() + sg.width() - w - 24, sg.y() + 24, w, h);
            }
            if (geometry() != paneGeo_) setGeometry(paneGeo_);
            bar_->setGeometry(0, 0, width(), kBarH);
        }
    }

    void afterShow() {
        placeWindow();
        if (mode_ == MagMode::Docked) applyTopStrut(height());
        if (isX11_) applyInputShape();
        if (mode_ == MagMode::Full) raiseFull();
    }

    // Full is an override-redirect overlay.  Keep it above normal windows:
    // the window manager can put a new or activated window above an
    // unmanaged window, which would hide the Full toolbar.
    void raiseFull() {
#ifdef Q_OS_LINUX
        if (!isX11_ || !cap_.dpy) return;
        const Window w = xid();
        if (!w) return;
        XRaiseWindow(cap_.dpy, w);
        XFlush(cap_.dpy);
#endif
    }

    // The real X11 window id.  QWidget::winId() can keep an old id after the
    // window flags were changed; the QWindow's id is always the live window.
    Window xid() const {
        QWindow *wh = windowHandle();
        return wh ? static_cast<Window>(wh->winId()) : 0;
    }

    void applyInputShape() {
#ifdef Q_OS_LINUX
        if (!isX11_ || !cap_.dpy) return;
        const Window w = xid();
        if (!w) return;
        if (mode_ == MagMode::Full) {
            const QRect br = bar_ ? bar_->geometry()
                                  : QRect((width() - 380) / 2, 0, 380, kBarH);
            XRectangle r;
            r.x = static_cast<short>(qMax(0, br.x()));
            r.y = static_cast<short>(qMax(0, br.y()));
            r.width = static_cast<unsigned short>(qMax(0, br.width()));
            r.height = static_cast<unsigned short>(qMax(0, br.height()));
            XShapeCombineRectangles(cap_.dpy, w, ShapeInput, 0, 0, &r, 1, ShapeSet, Unsorted);
        } else if (mode_ == MagMode::Lens) {
            // Lens passes mouse input through, except for the Exit button in
            // the top-right corner (Hotfix 59).  Only that rectangle takes
            // input, so the user can close the lens with the mouse.
            const QRect er = exitRect();
            XRectangle r;
            r.x = static_cast<short>(qMax(0, er.x()));
            r.y = static_cast<short>(qMax(0, er.y()));
            r.width = static_cast<unsigned short>(qMax(0, er.width()));
            r.height = static_cast<unsigned short>(qMax(0, er.height()));
            XShapeCombineRectangles(cap_.dpy, w, ShapeInput, 0, 0, &r, 1,
                                    ShapeSet, Unsorted);
        } else {
            // Pane and Docked take all mouse input.  Passing None removes
            // any old input shape, so the window rectangle applies again.
            XShapeCombineMask(cap_.dpy, w, ShapeInput, 0, 0, None, ShapeSet);
        }
        XFlush(cap_.dpy);
#endif
    }

    void applyTopStrut(int h) {
#ifdef Q_OS_LINUX
        if (!isX11_ || !cap_.dpy) return;
        const Window w = xid();
        if (!w) return;
        const Atom partial = XInternAtom(cap_.dpy, "_NET_WM_STRUT_PARTIAL", False);
        const Atom strut = XInternAtom(cap_.dpy, "_NET_WM_STRUT", False);
        unsigned long data[12] = {0};
        data[2] = static_cast<unsigned long>(qMax(0, h));   // top
        data[8] = 0;                                         // top_start_x
        data[9] = static_cast<unsigned long>(qMax(0, width() - 1)); // top_end_x
        XChangeProperty(cap_.dpy, w, partial, XA_CARDINAL, 32, PropModeReplace,
                        reinterpret_cast<unsigned char *>(data), 12);
        unsigned long simple[4] = {0, 0, static_cast<unsigned long>(qMax(0, h)), 0};
        XChangeProperty(cap_.dpy, w, strut, XA_CARDINAL, 32, PropModeReplace,
                        reinterpret_cast<unsigned char *>(simple), 4);
        XFlush(cap_.dpy);
#endif
    }

    void clearStrut() {
#ifdef Q_OS_LINUX
        if (!isX11_ || !cap_.dpy) return;
        const Window w = xid();
        if (!w) return;
        const Atom partial = XInternAtom(cap_.dpy, "_NET_WM_STRUT_PARTIAL", False);
        const Atom strut = XInternAtom(cap_.dpy, "_NET_WM_STRUT", False);
        XDeleteProperty(cap_.dpy, w, partial);
        XDeleteProperty(cap_.dpy, w, strut);
        XFlush(cap_.dpy);
#endif
    }

    void setZoom(double z) {
        const double old = zoom_;
        zoom_ = qBound(kZoomMin, z, kZoomMax);
        if (zoom_ > kZoomMin + 1e-6) lastZoom_ = zoom_;
        // Full mode: keep the same desktop point at the view center when the
        // zoom changes, so the picture does not jump.
        if (mode_ == MagMode::Full && fullInit_ && std::fabs(zoom_ - old) > 1e-9) {
            const double vw = qMax(1, width()), vh = qMax(1, height());
            const double cx = fullSrcX_ + (vw / old) / 2.0;
            const double cy = fullSrcY_ + (vh / old) / 2.0;
            fullSrcX_ = cx - (vw / zoom_) / 2.0;
            fullSrcY_ = cy - (vh / zoom_) / 2.0;
        }
    }

    void zoomBy(double delta) {
        setZoom(zoom_ + delta);
        afterChange();
    }

    void afterChange() {
        updateBar();
        frameValid_ = false;
        tick();
    }

    void cycleMode() {
        setMode(nextMode(mode_));
    }

    void setMode(MagMode m) {
        if (mode_ == MagMode::Pane && isVisible()) paneGeo_ = geometry();
        const bool enteringFull = (m == MagMode::Full && mode_ != MagMode::Full);
        mode_ = m;
        if (enteringFull) fullInit_ = false;  // start centered on the cursor
        applyMode();
        if (started_) tick();
    }

    void captureInto(const QRect &src, QScreen *scr) {
        if (src.width() <= 0 || src.height() <= 0) return;
        QImage img;
        if (!cap_.grab(src.x(), src.y(), src.width(), src.height(),
                       xid(), scr, img)) {
            return;
        }
        if (img.width() != src.width() || img.height() != src.height()) {
            img = img.scaled(src.size(), Qt::IgnoreAspectRatio, Qt::FastTransformation);
        }
        if (invert_) img.invertPixels();
        frame_ = img;
        lastSrc_ = src;
        frameValid_ = true;
        update();
    }

    void tick() {
        if (quitting_ || !isVisible()) return;
        const QPoint pos = QCursor::pos();

        if (mode_ == MagMode::Full) {
            raiseFull();
            QScreen *scr = QGuiApplication::primaryScreen();
            if (!scr) return;
            const QRect sg = scr->geometry();
            const int vw = width(), vh = height();
            const int sw = qMax(1, static_cast<int>(std::lround(vw / zoom_)));
            const int sh = qMax(1, static_cast<int>(std::lround(vh / zoom_)));
            const QRect barScreen(bar_->mapToGlobal(QPoint(0, 0)), bar_->size());
            const double minX = sg.x();
            const double minY = sg.y();
            const double maxX = qMax(minX, static_cast<double>(sg.x() + sg.width() - sw));
            const double maxY = qMax(minY, static_cast<double>(sg.y() + sg.height() - sh));
            if (!fullInit_) {
                // Hotfix 60: Full mode starts with the cursor at the center of
                // the view (like Windows 11). After that the view stays still
                // while the cursor is in the middle of the screen.
                fullSrcX_ = pos.x() - sw / 2.0;
                fullSrcY_ = pos.y() - sh / 2.0;
                fullInit_ = true;
            }
            // Windows 11 style edge pan: only when the cursor comes into the
            // border zone does the view move, and then toward that border.
            // The speed grows with how far the cursor is inside the zone (up
            // to maxStep screen pixels per tick). The toolbar does not pan.
            const int margin = qBound(24, qMin(sg.width(), sg.height()) / 24, 48);
            const double maxStep = 20.0;
            if (!barScreen.contains(pos)) {
                auto panAxis = [&](double &src, int cursor, double low, double high,
                                   double loEdge, double hiEdge) {
                    double dir = 0.0, depth = 0.0;
                    if (cursor < loEdge + margin) {
                        dir = -1.0;
                        depth = (loEdge + margin) - cursor;
                    } else if (cursor > hiEdge - margin) {
                        dir = 1.0;
                        depth = cursor - (hiEdge - margin);
                    }
                    if (dir != 0.0 && depth > 0.0) {
                        const double pen = qMin(1.0, depth / margin);
                        src += dir * (maxStep * pen / zoom_);
                    }
                    src = qBound(low, src, high);
                };
                panAxis(fullSrcX_, pos.x(), minX, maxX, sg.x(), sg.x() + sg.width() - 1);
                panAxis(fullSrcY_, pos.y(), minY, maxY, sg.y(), sg.y() + sg.height() - 1);
            }
            fullSrcX_ = qBound(minX, fullSrcX_, maxX);
            fullSrcY_ = qBound(minY, fullSrcY_, maxY);
            const int sx = static_cast<int>(std::lround(fullSrcX_));
            const int sy = static_cast<int>(std::lround(fullSrcY_));
            if (qEnvironmentVariableIsSet("SABYOS_MAGNIFY_DEBUG")) {
                std::fprintf(stderr, "magnify: tick full pos=%d,%d src=%.2f,%.2f (%d,%d) %dx%d z=%.1f\n",
                             pos.x(), pos.y(), fullSrcX_, fullSrcY_, sx, sy, sw, sh, zoom_);
            }
            captureInto(QRect(sx, sy, sw, sh), scr);
            return;
        }

        if (mode_ == MagMode::Pane || mode_ == MagMode::Docked) {
            QScreen *scr = screenFor(pos);
            if (!scr) return;
            const QRect sg = scr->geometry();
            const bool inside = geometry().contains(pos);
            QPoint fp = pos;
            if (inside) {
                // Keep following the last outside point while the cursor is on
                // our window, so the buttons stay easy to click.
                if (hasFollow_ && !geometry().contains(lastFollowPos_)) fp = lastFollowPos_;
                else fp = sg.center();
            } else {
                lastFollowPos_ = pos;
                hasFollow_ = true;
            }
            const QRect vr = viewRect();
            const int sw = qMax(1, static_cast<int>(std::lround(vr.width() / zoom_)));
            const int sh = qMax(1, static_cast<int>(std::lround(vr.height() / zoom_)));
            const int sx = qBound(sg.x(), fp.x() - sw / 2, sg.x() + sg.width() - sw);
            const int sy = qBound(sg.y(), fp.y() - sh / 2, sg.y() + sg.height() - sh);
            if (qEnvironmentVariableIsSet("SABYOS_MAGNIFY_DEBUG")) {
                std::fprintf(stderr, "magnify: tick pane pos=%d,%d inside=%d fp=%d,%d last=%d,%d has=%d src=%d,%d %dx%d z=%.1f\n",
                             pos.x(), pos.y(), inside ? 1 : 0, fp.x(), fp.y(),
                             lastFollowPos_.x(), lastFollowPos_.y(), hasFollow_ ? 1 : 0,
                             sx, sy, sw, sh, zoom_);
            }
            captureInto(QRect(sx, sy, sw, sh), scr);
            return;
        }

        // Lens: the lens stays under the cursor, but does not move while
        // the cursor is inside the lens window.  That lets the cursor reach
        // the Exit button in the corner (Hotfix 59); moving the cursor out
        // of the lens makes the lens follow it again.  Other clicks pass
        // through to the window below (applyInputShape).
        QScreen *scr = screenFor(pos);
        if (!scr) return;
        const QRect sg = scr->geometry();
        const int w = width(), h = height();
        if (!geometry().contains(pos)) {
            const int nx = qBound(sg.x(), pos.x() - w / 2, sg.x() + sg.width() - w);
            const int ny = qBound(sg.y(), pos.y() - h / 2, sg.y() + sg.height() - h);
            if (x() != nx || y() != ny) move(nx, ny);
        }
        setCursor(exitRect().contains(mapFromGlobal(pos)) ? Qt::PointingHandCursor
                                                           : Qt::ArrowCursor);
        const int sw = qMax(1, static_cast<int>(std::lround(w / zoom_)));
        const int sh = qMax(1, static_cast<int>(std::lround(h / zoom_)));
        const int sx = qBound(sg.x(), pos.x() - sw / 2, sg.x() + sg.width() - sw);
        const int sy = qBound(sg.y(), pos.y() - sh / 2, sg.y() + sg.height() - sh);
        captureInto(QRect(sx, sy, sw, sh), scr);
    }

    void cleanup() {
        if (cleaned_) return;
        cleaned_ = true;
        timer_.stop();
        signalTimer_.stop();
        clearStrut();
        cap_.cleanup();
    }

    Palette pal_;
    MagMode mode_ = MagMode::Full;
    double zoom_ = kZoomDefault;
    double lastZoom_ = kZoomDefault;
    double fullSrcX_ = 0.0;
    double fullSrcY_ = 0.0;
    bool fullInit_ = false;
    bool invert_ = false;
    bool isX11_ = false;
    bool started_ = false;
    bool nativeBypass_ = false;
    bool cleaned_ = false;
    bool quitting_ = false;
    bool frameValid_ = false;
    bool dragging_ = false;
    QPoint dragOffset_;
    QPoint lastFollowPos_;
    bool hasFollow_ = false;
    QRect paneGeo_;
    QRect lastSrc_;
    QImage frame_;
    QTimer timer_;
    QTimer signalTimer_;
    QWidget *bar_ = nullptr;
    QLabel *titleLabel_ = nullptr;
    QLabel *zoomLabel_ = nullptr;
    QPushButton *btnOut_ = nullptr;
    QPushButton *btnIn_ = nullptr;
    QPushButton *btnInv_ = nullptr;
    QPushButton *btnMode_ = nullptr;
    QPushButton *btnClose_ = nullptr;
    int barWidth_ = 400;
    CaptureX11 cap_;
};

// ---------------------------------------------------------------------------
// main: single instance + CLI forwarding
// ---------------------------------------------------------------------------

static void printHelp() {
    std::printf(
        "sabyOS Magnifier (C++17 / Qt5)\n"
        "Usage: sabyos-magnify [OPTION]\n"
        "\n"
        "The first start opens the magnifier in Full mode.  Later calls send the\n"
        "option to the running window.\n"
        "\n"
        "  --zoom-in           zoom in (+25%%, 100%% to 1600%%)\n"
        "  --zoom-out          zoom out (-25%%)\n"
        "  --reset             reset zoom to 200%%\n"
        "  --toggle-zoom       switch between 100%% and the set zoom\n"
        "  --zoom LEVEL        set zoom level (2.0 or 200)\n"
        "  --invert            toggle color inversion\n"
        "  --mode [MODE]       cycle mode, or set full | pane | lens | docked\n"
        "  --close             close the magnifier\n"
        "  --toggle            close it if open, otherwise open it\n"
        "  --help, --version   show this help / the version\n"
        "\n"
        "Keys in Pane/Docked mode: +/- zoom, 0 reset, I invert, M mode,\n"
        "F/P/L/D select Full/Pane/Lens/Docked, Esc or Q close.\n"
        "Global shortcuts: Meta+Plus (zoom in), Meta+Minus (zoom out),\n"
        "Meta+Escape (close).\n");
}

int main(int argc, char *argv[]) {
    QStringList args;
    for (int i = 1; i < argc; i++) args << QString::fromLocal8Bit(argv[i]);
    const QString first = args.value(0).toLower();
    if (first == QLatin1String("--help") || first == QLatin1String("-h")) {
        printHelp();
        return 0;
    }
    if (first == QLatin1String("--version") || first == QLatin1String("-v")) {
        std::printf("sabyOS Magnifier 1.6.0.60 (C++17 / Qt5)\n");
        return 0;
    }

    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("sabyos-magnify"));
    app.setQuitOnLastWindowClosed(true);

    // Single instance: forward the command to the running magnifier.
    {
        QLocalSocket probe;
        probe.connectToServer(QString::fromLatin1(kSocketName));
        if (probe.waitForConnected(150)) {
            QByteArray cmd = args.join(QLatin1Char(' ')).toUtf8();
            if (cmd.isEmpty()) cmd = "--toggle";
            probe.write(cmd);
            probe.waitForBytesWritten(200);
            return 0;
        }
    }
    if (first == QLatin1String("--close") || first == QLatin1String("--quit")) {
        return 0;
    }

    // Initial state on the first start (ignore --zoom-in/--zoom-out here so
    // the first Meta+Plus press opens the magnifier at the default zoom).
    MagMode initialMode = MagMode::Full;
    bool initialInvert = false;
    for (int i = 0; i < args.size(); i++) {
        const QString a = args[i].toLower();
        if (a == QLatin1String("--invert")) {
            initialInvert = !initialInvert;
        } else if (a == QLatin1String("--mode") && i + 1 < args.size()) {
            MagMode m;
            if (parseMode(args[i + 1], m)) {
                initialMode = m;
                i++;
            }
        }
    }

    QLocalServer::removeServer(QString::fromLatin1(kSocketName));
    QLocalServer server;
    server.listen(QString::fromLatin1(kSocketName));

    const Palette pal = loadPalette();
    Magnifier win(initialMode, initialInvert, pal);

    QObject::connect(&server, &QLocalServer::newConnection, &app, [&server, &win]() {
        while (QLocalSocket *client = server.nextPendingConnection()) {
            QObject::connect(client, &QLocalSocket::readyRead, &win, [&win, client]() {
                const QString cmd = QString::fromUtf8(client->readAll()).trimmed();
                if (!cmd.isEmpty()) win.handleCommand(cmd);
                client->disconnectFromServer();
            });
            QObject::connect(client, &QLocalSocket::disconnected, client, &QObject::deleteLater);
        }
    });

    std::signal(SIGTERM, stopHandler);
    std::signal(SIGINT, stopHandler);
    std::signal(SIGHUP, stopHandler);

    win.start();
    return app.exec();
}

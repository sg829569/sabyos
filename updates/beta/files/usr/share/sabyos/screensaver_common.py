#!/usr/bin/python3
"""Shared code for the sabyOS screensaver app and its background daemon."""
import configparser
import ctypes
import ctypes.util
import math
import os
import random

from PyQt5 import QtCore, QtGui, QtWidgets
from PyQt5.QtCore import Qt

CONFIG_FILE = os.path.join(os.path.expanduser("~"), ".config", "sabyos-screensaver.conf")
SAVERS = [
    ("bubbles", "Bubbles", "Windows-style bubbles floating and bouncing on a dark background."),
    ("mystify", "Mystify", "Two glowing trails bounce around and draw moving lines."),
    ("matrix", "Green Rain", "Falling green characters on a black screen."),
    ("blank", "Blank", "A simple black screen."),
    ("off", "Off", "Do not start a screensaver."),
]
DEFAULT_SAVER = "bubbles"
DEFAULT_MINUTES = 5


def load_config():
    saver = DEFAULT_SAVER
    minutes = DEFAULT_MINUTES
    cp = configparser.ConfigParser()
    try:
        cp.read(CONFIG_FILE, encoding="utf-8")
        saver = cp.get("General", "saver", fallback=saver).strip().lower()
        minutes = cp.getint("General", "idle_minutes", fallback=minutes)
    except Exception:
        pass
    if saver not in [s[0] for s in SAVERS]:
        saver = DEFAULT_SAVER
    minutes = max(1, min(120, int(minutes)))
    return {"saver": saver, "idle_minutes": minutes}


def save_config(saver, minutes):
    os.makedirs(os.path.dirname(CONFIG_FILE), exist_ok=True)
    with open(CONFIG_FILE, "w", encoding="utf-8") as fh:
        fh.write("# sabyOS Screensaver settings\n[General]\n")
        fh.write("saver=%s\n" % saver)
        fh.write("idle_minutes=%d\n" % int(minutes))


# ------------------------- X11 idle time -------------------------

class _XScreenSaverInfo(ctypes.Structure):
    _fields_ = [
        ("window", ctypes.c_ulong),
        ("state", ctypes.c_int),
        ("kind", ctypes.c_int),
        ("til_or_since", ctypes.c_ulong),
        ("idle", ctypes.c_ulong),
        ("eventMask", ctypes.c_ulong),
    ]


class IdleMonitor:
    """Read the X11 idle time with libXss (works on the Plasma X11 session)."""

    def __init__(self):
        self.display = None
        self.root = None
        self.info = None
        self.xss = None
        try:
            x11 = ctypes.CDLL("libX11.so.6")
            self.xss = ctypes.CDLL("libXss.so.1")
            x11.XOpenDisplay.restype = ctypes.c_void_p
            x11.XOpenDisplay.argtypes = [ctypes.c_char_p]
            x11.XDefaultRootWindow.restype = ctypes.c_ulong
            x11.XDefaultRootWindow.argtypes = [ctypes.c_void_p]
            x11.XCloseDisplay.argtypes = [ctypes.c_void_p]
            self.xss.XScreenSaverAllocInfo.restype = ctypes.POINTER(_XScreenSaverInfo)
            self.xss.XScreenSaverQueryInfo.argtypes = [
                ctypes.c_void_p, ctypes.c_ulong, ctypes.POINTER(_XScreenSaverInfo)]
            self.xss.XScreenSaverQueryInfo.restype = ctypes.c_int
            self.xss.XResetScreenSaver.argtypes = [ctypes.c_void_p]
            self.display = x11.XOpenDisplay(None)
            if self.display:
                self.root = x11.XDefaultRootWindow(self.display)
                self.info = self.xss.XScreenSaverAllocInfo()
        except Exception:
            self.display = None

    def idle_ms(self):
        if not self.display or not self.info:
            return 0
        try:
            ok = self.xss.XScreenSaverQueryInfo(self.display, self.root, self.info)
            if ok:
                return int(self.info.contents.idle)
        except Exception:
            pass
        return 0

    def reset(self):
        if self.display:
            try:
                self.xss.XResetScreenSaver(self.display)
            except Exception:
                pass


# ------------------------- screensaver window -------------------------

class ScreensaverWindow(QtWidgets.QWidget):
    closed = QtCore.pyqtSignal()

    def __init__(self, saver="bubbles", preview_seconds=0, parent=None):
        super().__init__(parent)
        self.saver = saver if saver in [s[0] for s in SAVERS] else DEFAULT_SAVER
        self.preview_seconds = preview_seconds
        self.finished = False
        self.setWindowTitle("sabyOS Screensaver")
        self.setWindowFlags(Qt.Window | Qt.FramelessWindowHint)
        self.setAttribute(Qt.WA_DeleteOnClose, False)
        self.setStyleSheet("background-color: #000000;")
        self.setMouseTracking(True)
        self.setFocusPolicy(Qt.StrongFocus)
        self.setCursor(Qt.BlankCursor)
        self.timer = QtCore.QTimer(self)
        self.timer.timeout.connect(self._tick)
        self.clock = 0.0
        self.last_time = QtCore.QElapsedTimer()
        self.last_time.start()
        self._init_scene()
        screen = QtWidgets.QApplication.primaryScreen()
        if screen is not None:
            self.setGeometry(screen.geometry())
        self.resize(1280, 800)
        self.timer.start(30 if self.saver != "blank" else 200)

    def _init_scene(self):
        self.bubbles = []
        self.trails = []
        self.rain = []
        w, h = 1280, 800
        if self.saver == "bubbles":
            palette = [
                (43, 232, 121), (124, 242, 174), (70, 190, 255), (150, 255, 210),
                (255, 255, 255), (100, 220, 160), (230, 210, 120), (120, 170, 255),
            ]
            for _ in range(30):
                r = random.randint(18, 78)
                self.bubbles.append({
                    "x": random.uniform(r, w - r), "y": random.uniform(r, h - r),
                    "dx": random.uniform(-1.8, 1.8) or 1.0,
                    "dy": random.uniform(-1.5, 1.5) or -1.0,
                    "r": r, "color": random.choice(palette),
                })
        elif self.saver == "mystify":
            for _ in range(2):
                self.trails.append({
                    "points": [[random.uniform(0, w), random.uniform(0, h)] for _ in range(4)],
                    "vel": [[random.uniform(-4, 4) or 2, random.uniform(-4, 4) or 2] for _ in range(4)],
                    "color": random.choice([(43, 232, 121), (70, 190, 255), (155, 240, 11)]),
                })
        elif self.saver == "matrix":
            chars = "01ｱｲｳｴｵｶｷｸｹｺｻｼｽｾｿﾀﾁﾂﾃﾄﾅﾆﾇﾈﾉﾊﾋﾌﾍﾎﾏﾐﾑﾒﾓﾔﾕﾖﾗﾘﾙﾚﾛﾜﾝ$#%&@"
            for x in range(0, w, 22):
                self.rain.append({
                    "x": x, "y": random.uniform(-h, 0),
                    "speed": random.uniform(2.5, 7.5),
                    "chars": [random.choice(chars) for _ in range(28)],
                })

    def _tick(self):
        dt = max(1.0, self.last_time.restart() / 30.0)
        self.clock += dt
        if self.preview_seconds and self.clock / 33.0 > self.preview_seconds:
            self.close_saver()
            return
        w, h = max(1, self.width()), max(1, self.height())
        if self.saver == "bubbles":
            for b in self.bubbles:
                b["x"] += b["dx"] * dt * 1.7
                b["y"] += b["dy"] * dt * 1.7
                r = b["r"]
                if b["x"] - r < 0:
                    b["x"] = r
                    b["dx"] = abs(b["dx"])
                elif b["x"] + r > w:
                    b["x"] = w - r
                    b["dx"] = -abs(b["dx"])
                if b["y"] - r < 0:
                    b["y"] = r
                    b["dy"] = abs(b["dy"])
                elif b["y"] + r > h:
                    b["y"] = h - r
                    b["dy"] = -abs(b["dy"])
        elif self.saver == "mystify":
            for trail in self.trails:
                for i, (x, y) in enumerate(trail["points"]):
                    vx, vy = trail["vel"][i]
                    x += vx * dt
                    y += vy * dt
                    if x < 0 or x > w:
                        vx = -vx
                        x = max(0, min(w, x))
                    if y < 0 or y > h:
                        vy = -vy
                        y = max(0, min(h, y))
                    trail["points"][i] = [x, y]
                    trail["vel"][i] = [vx, vy]
        elif self.saver == "matrix":
            for col in self.rain:
                col["y"] += col["speed"] * dt
                if col["y"] > h + 400:
                    col["y"] = random.uniform(-600, -100)
                    random.shuffle(col["chars"])
        self.update()

    def paintEvent(self, _event):
        p = QtGui.QPainter(self)
        p.setRenderHint(QtGui.QPainter.Antialiasing, True)
        w, h = self.width(), self.height()
        if self.saver == "blank" or self.saver == "off":
            p.fillRect(0, 0, w, h, Qt.black)
            return
        # Deep dark background with a subtle green vignette.
        grad = QtGui.QRadialGradient(w * 0.5, h * 0.45, max(w, h) * 0.75)
        grad.setColorAt(0.0, QtGui.QColor(10, 34, 22))
        grad.setColorAt(0.6, QtGui.QColor(4, 14, 9))
        grad.setColorAt(1.0, Qt.black)
        p.fillRect(0, 0, w, h, QtGui.QBrush(grad))
        if self.saver == "bubbles":
            for b in sorted(self.bubbles, key=lambda item: item["r"]):
                r = b["r"]
                cx, cy = b["x"], b["y"]
                g = QtGui.QRadialGradient(cx - r * 0.35, cy - r * 0.4, r * 1.25)
                col = QtGui.QColor(*b["color"])
                c0 = QtGui.QColor(col)
                c0.setAlpha(190)
                c1 = QtGui.QColor(col)
                c1.setAlpha(95)
                c2 = QtGui.QColor(col)
                c2.setAlpha(18)
                g.setColorAt(0.0, c0)
                g.setColorAt(0.55, c1)
                g.setColorAt(1.0, c2)
                p.setBrush(QtGui.QBrush(g))
                p.setPen(QtGui.QPen(QtGui.QColor(210, 255, 230, 140), 2))
                p.drawEllipse(QtCore.QPointF(cx, cy), r, r)
                # Small white window-style highlight.
                hl = QtGui.QColor(255, 255, 255, 170)
                p.setPen(Qt.NoPen)
                p.setBrush(hl)
                p.drawEllipse(QtCore.QPointF(cx - r * 0.35, cy - r * 0.4), r * 0.16, r * 0.09)
        elif self.saver == "mystify":
            for trail in self.trails:
                pts = trail["points"]
                n = len(pts)
                for step in range(1, 18):
                    t = step / 18.0
                    alpha = int(255 * (1.0 - t) * 0.85)
                    pen = QtGui.QPen(QtGui.QColor(trail["color"][0], trail["color"][1],
                                                  trail["color"][2], alpha), 2)
                    p.setPen(pen)
                    for i in range(n):
                        a = pts[i]
                        b = pts[(i + 1) % n]
                        x1 = a[0] + (b[0] - a[0]) * (1 - t)
                        y1 = a[1] + (b[1] - a[1]) * (1 - t)
                        p.drawLine(QtCore.QPointF(a[0], a[1]), QtCore.QPointF(x1, y1))
        elif self.saver == "matrix":
            p.setFont(QtGui.QFont("Ubuntu Mono", 14))
            for col in self.rain:
                y = col["y"]
                for i, ch in enumerate(col["chars"]):
                    yy = y - i * 20
                    if yy < -20 or yy > h + 20:
                        continue
                    alpha = 255 if i == 0 else max(20, 220 - i * 9)
                    p.setPen(QtGui.QColor(155 if i == 0 else 43,
                                          255 if i == 0 else 232,
                                          110 if i == 0 else 121, alpha))
                    p.drawText(int(col["x"]), int(yy), ch)

    def _show_cursor(self):
        self.unsetCursor()
        self.setCursor(Qt.ArrowCursor)

    def close_saver(self):
        if self.finished:
            return
        self.finished = True
        self.timer.stop()
        self._show_cursor()
        try:
            self.releaseKeyboard()
        except Exception:
            pass
        self.close()
        self.closed.emit()

    def keyPressEvent(self, event):
        if event.key() in (Qt.Key_Escape, Qt.Key_Space, Qt.Key_Return, Qt.Key_Enter) or True:
            self.close_saver()

    def mousePressEvent(self, event):
        self.close_saver()

    def mouseMoveEvent(self, event):
        self.close_saver()

    def wheelEvent(self, event):
        self.close_saver()

    def showEvent(self, event):
        super().showEvent(event)
        self.raise_()
        self.activateWindow()
        self.setFocus()
        # Hotfix 65: do not grab the keyboard. A keyboard grab kept keys
        # away from the KDE lock screen, so the password box could not be
        # typed in. The window closes on its own key and mouse events.

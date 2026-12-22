#!/usr/bin/python3
"""sabyOS desktop themes: Saby Green and Dex Pink.

Shared palette and helpers for the sabyOS apps. The active theme is stored in
/etc/sabyos/theme. Set SABYOS_THEME=saby-green|dex-pink to override it (tests),
and SABYOS_ROOT=/path to read/write files under another root (build/tests).
"""
import os
import re

STATE_REL = "etc/sabyos/theme"
DEFAULT_ID = "saby-green"
THEME_IDS = ("saby-green", "dex-pink")


def root(rel=""):
    base = os.environ.get("SABYOS_ROOT", "").rstrip("/")
    rel = rel.lstrip("/")
    if not base:
        return "/" + rel if rel else "/"
    return os.path.join(base, rel) if rel else base


THEMES = {
    "saby-green": {
        "id": "saby-green",
        "name": "Saby Green",
        "short": "Green",
        "codename": "Green Bloom",
        "description": "Classic sabyOS green with dark green icons and the green wallpaper.",
        "tagline": "VERSION 1.6.0  \u00b7  GREEN BLOOM",
        "footer": "Debian 12 base  \u00b7  Dark Green Edition",
        "icon_theme": "SabyGreen",
        "plasma_theme": "saby-dark-green",
        "plasma_name": "Saby Dark Green",
        "plasma_desc": "Saby Dark Green - the sabyOS Plasma style",
        "color_scheme": "SabyDarkGreen",
        "openbox_theme": "SabyGreen",
        "lightdm_footer": "Dark Green Edition",
        "icon_hue": 145.0,
        "icon_dark": (12, 42, 28),
        "icon_light": (124, 242, 174),
        "folder_dark": (31, 122, 77),
        "folder_light": (84, 242, 148),
        "folder_variant": "folder-green.svg",
        "folder_color": "#1f7a4d",
        "plasma_recolor": {
            "#3daee9": "#2be879", "#3daee6": "#2be879", "#2980b9": "#21c66b",
            "#1d99f3": "#2be879", "#1e92ff": "#27d86c", "#93cee9": "#7cf2ae",
            "#31363b": "#0d1a14", "#232629": "#07110c", "#eff0f1": "#e8f6ee",
            "#fcfcfc": "#f0faf4", "#e4e6e8": "#cfe6da", "#7b7c7e": "#6f8f7e",
            "#1b1e20": "#07110c",
        },
        "gtk_scheme": {
            "bg_color": "#0b1711", "fg_color": "#e8f6ee", "base_color": "#07110c",
            "text_color": "#e8f6ee", "selected_bg_color": "#2be879",
            "selected_fg_color": "#04110b", "tooltip_bg_color": "#0f2119",
            "tooltip_fg_color": "#e8f6ee", "link_color": "#2be879",
            "accent": "#2be879", "accent_text": "#04110b",
        },
        "wallpaper_plasma": "/usr/share/wallpapers/sabyOS/contents/images/3840x2160.png",
        "wallpaper_plasma_low": "/usr/share/wallpapers/sabyOS/contents/images/1920x1080.png",
        "wallpaper_lxde": "/usr/share/backgrounds/sabyos/wallpaper-1920.png",
        "desktop_bg": "#0B1711",
        "desktop_fg": "#E6F7EE",
        "panel_bg": "#0B1711",
        "panel_fg": "#D8EFE2",
        "openbox": {
            "menu_bg": "#0f2119", "menu_bg2": "#07110c", "menu_fg": "#e8f6ee",
            "menu_disabled": "#5d7c6b", "title_bg": "#0d2419", "title_bg2": "#07110c",
            "title_inactive": "#b9e6ce", "title_inactive2": "#9fceb5",
            "title_fg": "#f2fff8", "title_inactive_fg": "#2a5a42",
            "accent": "#2be879", "accent2": "#1f9e5c", "accent_dark": "#176b41",
            "accent_dark2": "#0f4a2c", "pressed_fg": "#04110b",
            "button_fg": "#e8f6ee", "button_disabled": "#5d7c6b",
            "button_inactive": "#3c7257", "border_active": "#0a1710",
            "border_inactive": "#3a6b52", "client_active": "#0a1710",
            "client_inactive": "#8fb9a3", "menu_active_fg": "#04110b",
            "osd_bg": "#0f2119", "osd_bg2": "#07110c",
        },
        "plymouth_theme": "sabyos",
        "splash": {
            "bg": "#050A08", "grad_top": "#081812", "grad_mid": "#050C09",
            "grad_bottom": "#020504", "glow": "#1C6B45", "title": "#ECFBF2",
            "tagline": "#7FC9A2", "dot": "#43F08A", "footer": "#5D8B73",
            "logo": "/usr/share/pixmaps/sabyos-logo.png",
        },
        # App palette tokens (green defaults, same values as 1.6.0 apps).
        "colors": {
            "bg": "#07110c", "bg_card": "#0c1a13", "bg_card_hover": "#0f2118",
            "bg_log": "#050d09", "bg_field": "#0e1e16", "bg_header1": "#0d2c1d",
            "bg_header2": "#145a38", "bg_header3": "#1f8f58",
            "border": "#1e4030", "border_soft": "#28513c", "border_input": "#2a4d3b",
            "border_disabled": "#173023", "accent": "#2be879",
            "accent_hover": "#54f294", "accent_text": "#04110b",
            "text": "#e8f6ee", "text_bright": "#f2fff8", "text_title": "#f2fff8",
            "text_card_title": "#d9ffe9", "text_sub": "#b9e6cf", "text_muted": "#94bfa8",
            "text_disabled": "#5d7c6b", "text_log": "#c8efd9",
            "good": "#7cf2ae", "warn": "#ffd27a", "err": "#ff8a97",
            "button_bg": "#10241a", "button_hover_bg": "#173b2a",
            "scroll": "#2a5942", "scroll_hover": "#2be879",
            "selection_bg": "#174a33", "selection_text": "#f4fff9",
            "sel_bg": "#174a33", "sel_text": "#f4fff9",
            "list_bg": "#0d1813", "status_ok": "#7cf2ae",
            "accent_soft": "#0f2119", "tab_bg": "#10241a", "item_selected": "#2e3d35",
            "accent_pressed": "#20b85f", "err_border": "#ff6b7a",
            "err_dark": "#e84855", "border_danger": "#6b3a3a",
            "danger_bg": "#3a1218", "danger_fg": "#ffb3bd",
            "danger_border": "#7a2634", "danger_bg_hover": "#561a24",
            "danger_fg_hover": "#ffd7dd", "danger_bg_off": "#1b1013",
            "danger_fg_off": "#8a5c64", "danger_border_off": "#3a2228",
            "item_selected_text": "#ffffff", "button_accent": "#1f6f4a",
            "graph_bg": "#1e1e1e", "graph_grid": "#303030",
            "dialog_bg": "#0c1a13", "toast_bg": "#07110c",
        },
    },
    "dex-pink": {
        "id": "dex-pink",
        "name": "Dex Pink",
        "short": "Pink",
        "codename": "Dex Pink",
        "description": "DexPatch style pink: plum dark panels, hot pink accents, pink icons and the pink wallpaper.",
        "tagline": "VERSION 1.6.0  \u00b7  DEX PINK",
        "footer": "Debian 12 base  \u00b7  Dex Pink Edition",
        "icon_theme": "DexPink",
        "plasma_theme": "dex-pink",
        "plasma_name": "Dex Pink",
        "plasma_desc": "Dex Pink - pink Plasma style for sabyOS",
        "color_scheme": "DexPink",
        "openbox_theme": "DexPink",
        "lightdm_footer": "Dex Pink Edition",
        "icon_hue": 332.0,
        "icon_dark": (58, 16, 40),
        "icon_light": (255, 156, 204),
        "folder_dark": (255, 82, 158),
        "folder_light": (255, 156, 204),
        "folder_variant": "folder-pink.svg",
        "folder_color": "#ff529e",
        "plasma_recolor": {
            "#3daee9": "#ff529e", "#3daee6": "#ff529e", "#2980b9": "#e23f8c",
            "#1d99f3": "#ff529e", "#1e92ff": "#ff78b6", "#93cee9": "#ffb3d6",
            "#31363b": "#2a0a1f", "#232629": "#1b0714", "#eff0f1": "#ffe0f2",
            "#fcfcfc": "#fff0f8", "#e4e6e8": "#f3cfe2", "#7b7c7e": "#c79ab5",
            "#1b1e20": "#1b0714",
        },
        "gtk_scheme": {
            "bg_color": "#2a0a1f", "fg_color": "#ffe0f2", "base_color": "#200815",
            "text_color": "#ffe0f2", "selected_bg_color": "#ff529e",
            "selected_fg_color": "#2a0a1f", "tooltip_bg_color": "#3a1028",
            "tooltip_fg_color": "#ffe0f2", "link_color": "#ff78b6",
            "accent": "#ff529e", "accent_text": "#2a0a1f",
        },
        "wallpaper_plasma": "/usr/share/wallpapers/DexPink/contents/images/dexpink-animated.gif",
        "wallpaper_plasma_low": "/usr/share/wallpapers/DexPink/contents/images/1920x1080.jpg",
        "wallpaper_animated": "/usr/share/wallpapers/DexPink/contents/images/dexpink-animated.gif",
        "wallpaper_lxde": "/usr/share/backgrounds/dex-pink/wallpaper-1920.jpg",
        "desktop_bg": "#2A0A1F",
        "desktop_fg": "#FFE0F2",
        "panel_bg": "#2E0B24",
        "panel_fg": "#FFE0F2",
        "openbox": {
            "menu_bg": "#3a1028", "menu_bg2": "#200815", "menu_fg": "#ffe0f2",
            "menu_disabled": "#8f6480", "title_bg": "#5a1240", "title_bg2": "#2a0a1f",
            "title_inactive": "#d9a3c4", "title_inactive2": "#c58aa9",
            "title_fg": "#fff0f8", "title_inactive_fg": "#5c2a47",
            "accent": "#ff529e", "accent2": "#c72f78", "accent_dark": "#a02562",
            "accent_dark2": "#6d1742", "pressed_fg": "#2a0a1f",
            "button_fg": "#ffe0f2", "button_disabled": "#8f6480",
            "button_inactive": "#8a3568", "border_active": "#1b0714",
            "border_inactive": "#7e2f5f", "client_active": "#1b0714",
            "client_inactive": "#c58aa9", "menu_active_fg": "#2a0a1f",
            "osd_bg": "#3a1028", "osd_bg2": "#200815",
        },
        "plymouth_theme": "dex-pink",
        "splash": {
            "bg": "#120310", "grad_top": "#2A0A1F", "grad_mid": "#180512",
            "grad_bottom": "#0B0209", "glow": "#8A1F5E", "title": "#FFF0F8",
            "tagline": "#F5BBD8", "dot": "#FF529E", "footer": "#C088A8",
            "logo": "/usr/share/sabyos/themes/dex-pink/sddm/logo-dexpink.png",
        },
        # App palette tokens (DexPatch pink).
        "colors": {
            "bg": "#2a0a1f", "bg_card": "#3a1028", "bg_card_hover": "#4a1634",
            "bg_log": "#200815", "bg_field": "#320d23", "bg_header1": "#47112f",
            "bg_header2": "#8f1f5c", "bg_header3": "#e23f8c",
            "border": "#6b2550", "border_soft": "#7e2f5f", "border_input": "#8a3568",
            "border_disabled": "#4a1a36", "accent": "#ff529e",
            "accent_hover": "#ff78b6", "accent_text": "#2a0a1f",
            "text": "#ffe0f2", "text_bright": "#fff0f8", "text_title": "#fff0f8",
            "text_card_title": "#ffd3ea", "text_sub": "#f5bbd8", "text_muted": "#d69bbb",
            "text_disabled": "#8f6480", "text_log": "#ffd6ea",
            "good": "#ff9ccb", "warn": "#ffd27a", "err": "#ff8a97",
            "button_bg": "#451433", "button_hover_bg": "#5a1b42",
            "scroll": "#7a2f5a", "scroll_hover": "#ff529e",
            "selection_bg": "#6b1b4a", "selection_text": "#fff0f8",
            "sel_bg": "#6b1b4a", "sel_text": "#fff0f8",
            "list_bg": "#320d23", "status_ok": "#ff9ccb",
            "accent_soft": "#4a1634", "tab_bg": "#451433", "item_selected": "#5a1b42",
            "accent_pressed": "#e23f8c", "err_border": "#ff5c7a",
            "err_dark": "#ff5c7a", "border_danger": "#7e2f5f",
            "danger_bg": "#5a1630", "danger_fg": "#ffc2cf",
            "danger_border": "#a8324f", "danger_bg_hover": "#7a2040",
            "danger_fg_hover": "#ffe0e8", "danger_bg_off": "#3a1526",
            "danger_fg_off": "#8f6480", "danger_border_off": "#5c2438",
            "item_selected_text": "#fff0f8", "button_accent": "#8f1f5c",
            "graph_bg": "#200815", "graph_grid": "#4a1a36",
            "dialog_bg": "#3a1028", "toast_bg": "#2a0a1f",
        },
    },
}


def normalize(theme_id):
    value = (theme_id or "").strip().lower().replace("_", "-")
    aliases = {
        "green": "saby-green", "sabyos": "saby-green", "saby": "saby-green",
        "default": "saby-green", "saby-dark-green": "saby-green",
        "pink": "dex-pink", "dexpink": "dex-pink", "dex": "dex-pink",
        "dex-pink": "dex-pink",
    }
    value = aliases.get(value, value)
    return value if value in THEMES else DEFAULT_ID


def state_path():
    return root(STATE_REL)


def current_id():
    env = os.environ.get("SABYOS_THEME", "").strip()
    if env:
        return normalize(env)
    try:
        with open(state_path(), encoding="utf-8", errors="replace") as fh:
            return normalize(fh.read())
    except OSError:
        return DEFAULT_ID


def get(theme_id=None):
    return THEMES[normalize(theme_id) if theme_id else current_id()]


def current():
    return get()


def colors(theme_id=None):
    return dict(get(theme_id)["colors"])


_TOKEN = re.compile(r"@([a-z_0-9]+)")


def qss(template, theme_id=None):
    """Replace @token placeholders in a QSS template with theme colors."""
    pal = colors(theme_id)

    def repl(match):
        return pal.get(match.group(1), match.group(0))

    return _TOKEN.sub(repl, template)


def theme_asset(theme_id, *parts):
    return root(os.path.join("usr/share/sabyos/themes", normalize(theme_id), *parts))


def icon_path(name, size=64, theme_id=None):
    """Path of an app icon in the active theme, with hicolor as fallback."""
    theme = get(theme_id)
    base = root("/usr/share/icons/" + theme["icon_theme"])
    for s in (size, 256, 128, 64, 48, 32, 24, 22, 16):
        if not s:
            continue
        cand = os.path.join(base, "%dx%d" % (s, s), "apps", name + ".png")
        if os.path.isfile(cand):
            return cand
    cand = os.path.join(base, "scalable", "apps", name + ".svg")
    if os.path.isfile(cand):
        return cand
    for s in (size, 256, 128, 64, 48, 32, 24):
        if not s:
            continue
        cand = root("/usr/share/icons/hicolor/%dx%d/apps/%s.png" % (s, s, name))
        if os.path.isfile(cand):
            return cand
    return root("/usr/share/icons/hicolor/64x64/apps/sabyos.png")


def remap(value, theme_id=None):
    """Map a Saby Green color literal (e.g. '#2be879') to the active theme color."""
    if not isinstance(value, str) or not value.startswith("#") or len(value) not in (7, 9):
        return value
    pal = colors(theme_id)
    key = value.lower()
    for token, green in THEMES[DEFAULT_ID]["colors"].items():
        if green.lower() == key:
            return pal.get(token, value)
    return value


def app_icon(name, size=64, theme_id=None):
    """Return a QIcon for a sabyOS app icon in the active theme (if Qt is loaded)."""
    from PyQt5 import QtGui
    path = icon_path(name, size, theme_id)
    icon = QtGui.QIcon(path)
    if icon.isNull():
        try:
            icon = QtGui.QIcon.fromTheme(name)
        except Exception:
            pass
    return icon


def app_pixmap(name, size=64, theme_id=None):
    from PyQt5 import QtGui
    from PyQt5.QtCore import Qt
    icon = app_icon(name, size, theme_id)
    if icon.isNull():
        return QtGui.QPixmap()
    return icon.pixmap(size, size)


def apply_qt_icon_theme(theme_id=None):
    """Tell Qt which icon theme to use for QIcon.fromTheme lookups."""
    try:
        from PyQt5 import QtGui
        theme = get(theme_id)
        QtGui.QIcon.setThemeName(theme["icon_theme"])
    except Exception:
        pass


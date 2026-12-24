#!/usr/bin/python3
"""sabyOS desktop themes: Saby Green and Dex Pink.

Shared palette and helpers for the sabyOS apps. The active theme is stored in
/etc/sabyos/theme. Set SABYOS_THEME=saby-green|dex-pink to override it (tests),
and SABYOS_ROOT=/path to read/write files under another root (build/tests).
"""
import copy
import hashlib
import json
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


# ---------------------------------------------------------------------------
# Custom themes (version 1.6.0.19)
#
# Any user can make a theme: a folder with theme.json, a wallpaper and
# optional sounds. System themes live in /usr/share/sabyos/themes/<id>/
# (installed from sabyOS Store or with: sudo sabyos-theme install <dir>).
# User themes live in ~/.local/share/sabyos/themes/<id>/ (no root needed).
# A custom theme sets its own palette, wallpaper and sounds on top of the
# Saby Green or Dex Pink base. Nothing is locked: any colors, any wallpaper.
# ---------------------------------------------------------------------------

CUSTOM_BASE_IDS = ("saby-green", "dex-pink")
THEME_ID_RE = re.compile(r"^[a-z0-9][a-z0-9._+-]{1,48}$")
_HEX_RE = re.compile(r"^#[0-9a-fA-F]{6}$")
WALLPAPER_EXT = (".png", ".jpg", ".jpeg", ".webp")
PREVIEW_EXT = (".png", ".jpg", ".jpeg", ".webp")
SOUND_EXT = (".ogg", ".oga")
SOUND_NAMES = ("startup", "shutdown", "logoff", "logon")
PALETTE_TOKENS = (
    "bg", "bg_card", "bg_card_hover", "bg_log", "bg_field", "bg_header1",
    "bg_header2", "bg_header3", "border", "border_soft", "border_input",
    "border_disabled", "accent", "accent_hover", "accent_text", "text",
    "text_bright", "text_title", "text_card_title", "text_sub", "text_muted",
    "text_disabled", "text_log", "good", "warn", "err", "button_bg",
    "button_hover_bg", "scroll", "scroll_hover", "selection_bg",
    "selection_text", "sel_bg", "sel_text", "list_bg", "status_ok",
    "accent_soft", "tab_bg", "item_selected", "accent_pressed", "err_border",
    "err_dark", "border_danger", "danger_bg", "danger_fg", "danger_border",
    "danger_bg_hover", "danger_fg_hover", "danger_bg_off", "danger_fg_off",
    "danger_border_off", "item_selected_text", "button_accent", "graph_bg",
    "graph_grid", "dialog_bg", "toast_bg",
)
MAX_WALLPAPER = 25 * 1024 * 1024
MAX_SOUND = 8 * 1024 * 1024
MAX_PREVIEW = 4 * 1024 * 1024


def _rgb(hx):
    hx = (hx or "").strip().lstrip("#")
    if len(hx) == 3:
        hx = "".join(ch * 2 for ch in hx)
    if len(hx) != 6 or not re.match(r"^[0-9a-fA-F]{6}$", hx):
        raise ValueError("bad color: %r" % (hx,))
    return (int(hx[0:2], 16), int(hx[2:4], 16), int(hx[4:6], 16))


def _hex(rgb):
    return "#%02x%02x%02x" % tuple(max(0, min(255, int(round(v)))) for v in rgb)


def mix(c1, c2, t):
    a, b = _rgb(c1), _rgb(c2)
    return _hex(tuple(a[i] + (b[i] - a[i]) * t for i in range(3)))


def lighten(c, t):
    return mix(c, "#ffffff", t)


def darken(c, t):
    return mix(c, "#000000", t)


def luminance(c):
    r, g, b = _rgb(c)
    return (0.299 * r + 0.587 * g + 0.114 * b) / 255.0


def sha256_file(path):
    digest = hashlib.sha256()
    with open(path, "rb") as fh:
        for chunk in iter(lambda: fh.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def _safe_name(name):
    name = str(name or "").strip()
    if not name or "/" in name or "\\" in name or ".." in name or name.startswith("."):
        raise ValueError("bad file name: %r" % (name,))
    return name


def _norm_file(value, exts, label):
    """Normalise a manifest file entry (dict or text) to {file, sha256}."""
    if value in (None, "", {}):
        return None
    if isinstance(value, str):
        value = {"file": value}
    if not isinstance(value, dict):
        raise ValueError("%s must be an object with a file name" % label)
    name = _safe_name(value.get("file"))
    if not name.lower().endswith(exts):
        raise ValueError("%s file must end with %s" % (label, ", ".join(exts)))
    sha = str(value.get("sha256") or "").strip().lower()
    if sha and not re.match(r"^[0-9a-f]{64}$", sha):
        raise ValueError("%s has a bad sha256 value" % label)
    return {"file": name, "sha256": sha}


def normalize_theme_spec(spec):
    """Validate a theme.json dict and return a clean copy (raises ValueError)."""
    if not isinstance(spec, dict):
        raise ValueError("theme.json must be a JSON object")
    tid = str(spec.get("id") or "").strip().lower()
    if not THEME_ID_RE.match(tid) or tid in CUSTOM_BASE_IDS:
        raise ValueError("bad theme id (use lowercase letters, numbers, . _ + -; not a built-in id)")
    name = " ".join(str(spec.get("name") or "").split())
    if not name or len(name) > 40:
        raise ValueError("theme name must be 1 to 40 characters")
    base_id = str(spec.get("base") or "saby-green").strip().lower()
    if base_id not in CUSTOM_BASE_IDS:
        raise ValueError("base must be saby-green or dex-pink")
    out = {"id": tid, "name": name, "base": base_id}
    out["description"] = " ".join(str(spec.get("description") or "").split())[:300]
    out["author"] = " ".join(str(spec.get("author") or "sabyOS user").split())[:60]
    out["version"] = str(spec.get("version") or "1.0")[:20]
    for key in ("accent", "background", "text", "panel_bg"):
        val = spec.get(key)
        if val not in (None, ""):
            if not isinstance(val, str) or not _HEX_RE.match(val):
                raise ValueError("%s must be a color like #2be879" % key)
            out[key] = val.lower()
    colors = {}
    raw_colors = spec.get("colors")
    if raw_colors is not None:
        if not isinstance(raw_colors, dict):
            raise ValueError("colors must be an object of palette tokens")
        for key, val in raw_colors.items():
            key = str(key)
            if key not in PALETTE_TOKENS:
                raise ValueError("unknown color token: " + key)
            if not isinstance(val, str) or not _HEX_RE.match(val):
                raise ValueError("color %s must be like #2be879" % key)
            colors[key] = val.lower()
    out["colors"] = colors
    out["wallpaper"] = _norm_file(spec.get("wallpaper"), WALLPAPER_EXT, "wallpaper")
    out["preview"] = _norm_file(spec.get("preview"), PREVIEW_EXT, "preview")
    sounds = {}
    raw_sounds = spec.get("sounds") or {}
    if not isinstance(raw_sounds, dict):
        raise ValueError("sounds must be an object")
    for key, val in raw_sounds.items():
        if key not in SOUND_NAMES:
            raise ValueError("unknown sound name: %s" % key)
        entry = _norm_file(val, SOUND_EXT, "sound " + key)
        if entry:
            sounds[key] = entry
    out["sounds"] = sounds
    return out


def check_theme_folder(spec, folder):
    """Check the files named in a clean theme spec exist in folder (and sha256)."""
    def check(entry, limit, label):
        if not entry:
            return
        path = os.path.join(folder, entry["file"])
        if not os.path.isfile(path) or os.path.islink(path):
            raise ValueError("%s file not found: %s" % (label, entry["file"]))
        if os.path.dirname(os.path.realpath(path)) != os.path.realpath(folder):
            raise ValueError("bad %s path" % label)
        size = os.path.getsize(path)
        if size > limit:
            raise ValueError("%s is too large (limit %d MB)" % (label, limit // (1024 * 1024)))
        if entry["sha256"]:
            if sha256_file(path) != entry["sha256"]:
                raise ValueError("%s checksum does not match" % label)

    check(spec.get("wallpaper"), MAX_WALLPAPER, "wallpaper")
    check(spec.get("preview"), MAX_PREVIEW, "preview")
    for key, entry in (spec.get("sounds") or {}).items():
        check(entry, MAX_SOUND, "sound " + key)


def _remap_value(value, base_cols, new_cols):
    """Map a base palette color to the same role in the new palette."""
    low = (value or "").lower()
    order = ("accent", "accent_hover", "accent_text", "bg", "bg_card",
             "bg_card_hover", "bg_log", "bg_field", "bg_header1", "bg_header2",
             "bg_header3", "border", "border_soft", "border_input", "text",
             "text_bright", "text_title", "text_sub", "text_muted",
             "text_disabled", "button_bg", "button_hover_bg", "selection_bg",
             "list_bg", "dialog_bg", "scroll", "scroll_hover")
    for token in order:
        if (base_cols.get(token) or "").lower() == low and token in new_cols:
            return new_cols[token]
    return value


def theme_from_spec(spec, folder, system=True):
    """Build a full sabyOS theme dict from a clean spec (normalize_theme_spec)."""
    base = THEMES[spec["base"]]
    theme = copy.deepcopy(base)
    tid = spec["id"]
    name = spec["name"]
    base_cols = dict(base["colors"])
    cols = dict(base_cols)
    accent = spec.get("accent")
    bg = spec.get("background")
    text = spec.get("text")
    token = hashlib.sha1(json.dumps(spec, sort_keys=True).encode("utf-8")).hexdigest()[:8]
    if bg:
        cols["bg"] = bg
        cols["bg_card"] = lighten(bg, 0.055)
        cols["bg_card_hover"] = lighten(bg, 0.10)
        cols["bg_log"] = darken(bg, 0.40)
        cols["bg_field"] = lighten(bg, 0.045)
        cols["bg_header1"] = lighten(bg, 0.11)
        cols["border"] = lighten(bg, 0.16)
        cols["border_soft"] = lighten(bg, 0.21)
        cols["border_input"] = lighten(bg, 0.24)
        cols["border_disabled"] = lighten(bg, 0.09)
        cols["button_bg"] = lighten(bg, 0.07)
        cols["button_hover_bg"] = lighten(bg, 0.13)
        cols["list_bg"] = lighten(bg, 0.035)
        cols["dialog_bg"] = lighten(bg, 0.07)
        cols["toast_bg"] = bg
        cols["graph_bg"] = darken(bg, 0.30)
        cols["graph_grid"] = lighten(bg, 0.13)
        cols["tab_bg"] = lighten(bg, 0.07)
        cols["danger_bg_off"] = lighten(bg, 0.04)
        cols["danger_border_off"] = lighten(bg, 0.15)
    if accent:
        cols["accent"] = accent
        cols["accent_hover"] = lighten(accent, 0.18)
        cols["scroll_hover"] = accent
        cols["good"] = lighten(accent, 0.28)
        cols["status_ok"] = lighten(accent, 0.28)
        cols["scroll"] = mix(bg or base_cols["bg"], accent, 0.38)
        cols["selection_bg"] = mix(bg or base_cols["bg"], accent, 0.32)
        cols["sel_bg"] = cols["selection_bg"]
        cols["item_selected"] = mix(bg or base_cols["bg"], accent, 0.24)
        cols["accent_soft"] = mix(bg or base_cols["bg"], accent, 0.15)
        cols["button_accent"] = mix(accent, bg or base_cols["bg"], 0.35)
        cols["accent_pressed"] = mix(accent, bg or base_cols["bg"], 0.18)
        cols["bg_header2"] = mix(bg or base_cols["bg"], accent, 0.42)
        cols["bg_header3"] = mix(bg or base_cols["bg"], accent, 0.72)
        cols["accent_text"] = "#04110b" if luminance(accent) > 0.55 else "#ffffff"
        if not bg:
            cols["border"] = mix(base_cols["bg"], accent, 0.30)
    if text:
        cols["text"] = text
        cols["text_bright"] = lighten(text, 0.22)
        cols["text_title"] = lighten(text, 0.25)
        cols["text_card_title"] = mix(text, accent or base_cols["accent"], 0.18)
        cols["text_sub"] = mix(text, bg or base_cols["bg"], 0.14)
        cols["text_muted"] = mix(text, bg or base_cols["bg"], 0.36)
        cols["text_disabled"] = mix(text, bg or base_cols["bg"], 0.52)
        cols["text_log"] = mix(text, accent or base_cols["accent"], 0.14)
        cols["selection_text"] = lighten(text, 0.35)
        cols["sel_text"] = cols["selection_text"]
        cols["item_selected_text"] = cols["selection_text"]
    for key, val in (spec.get("colors") or {}).items():
        if key in cols:
            cols[key] = val
    theme["colors"] = cols
    theme["id"] = tid
    theme["name"] = name
    theme["short"] = name[:14]
    theme["codename"] = name
    theme["description"] = spec.get("description") or ("Custom sabyOS theme based on " + base["name"] + ".")
    theme["author"] = spec.get("author", "")
    theme["version"] = spec.get("version", "1.0")
    theme["base"] = spec["base"]
    theme["custom"] = True
    theme["system"] = bool(system)
    theme["theme_dir"] = folder
    theme["theme_dir_rel"] = "usr/share/sabyos/themes/" + tid
    theme["tagline"] = base.get("tagline", "")
    theme["footer"] = "sabyOS custom theme"
    panel_bg = spec.get("panel_bg") or cols["bg"]
    theme["desktop_bg"] = cols["bg"]
    theme["desktop_fg"] = cols["text"]
    theme["panel_bg"] = panel_bg
    theme["panel_fg"] = cols["text"]
    gtk = dict(base["gtk_scheme"])
    gtk.update({
        "bg_color": cols["bg"], "fg_color": cols["text"], "base_color": cols["bg_field"],
        "text_color": cols["text"], "selected_bg_color": cols["accent"],
        "selected_fg_color": cols["accent_text"], "tooltip_bg_color": cols["bg_card"],
        "tooltip_fg_color": cols["text"], "link_color": cols["accent"],
        "accent": cols["accent"], "accent_text": cols["accent_text"],
    })
    theme["gtk_scheme"] = gtk
    ob = dict(base["openbox"])
    ob.update({
        "menu_bg": cols["bg_card"], "menu_bg2": cols["bg_log"], "menu_fg": cols["text"],
        "menu_disabled": cols["text_disabled"],
        "title_bg": cols["bg_header1"], "title_bg2": cols["bg"],
        "title_inactive": mix(cols["text"], cols["bg"], 0.45),
        "title_inactive2": mix(cols["text"], cols["bg"], 0.60),
        "title_fg": cols["text_bright"],
        "title_inactive_fg": mix(cols["text"], cols["bg"], 0.55),
        "accent": cols["accent"], "accent2": mix(cols["accent"], cols["bg"], 0.25),
        "accent_dark": mix(cols["accent"], cols["bg"], 0.42),
        "accent_dark2": mix(cols["accent"], cols["bg"], 0.60),
        "pressed_fg": cols["accent_text"], "button_fg": cols["text"],
        "button_disabled": cols["text_disabled"],
        "button_inactive": mix(cols["accent"], cols["bg"], 0.50),
        "border_active": cols["bg_log"],
        "border_inactive": mix(cols["accent"], cols["bg"], 0.50),
        "client_active": cols["bg_log"],
        "client_inactive": mix(cols["text"], cols["bg"], 0.55),
        "menu_active_fg": cols["accent_text"], "osd_bg": cols["bg_card"],
        "osd_bg2": cols["bg_log"],
    })
    theme["openbox"] = ob
    splash = dict(base["splash"])
    splash.update({
        "bg": cols["bg_log"], "grad_top": cols["bg"],
        "grad_mid": mix(cols["bg"], cols["bg_log"], 0.5),
        "grad_bottom": cols["bg_log"],
        "glow": mix(cols["accent"], cols["bg_log"], 0.45),
        "title": cols["text_bright"],
        "tagline": mix(cols["text"], cols["accent"], 0.35),
        "dot": cols["accent"],
        "footer": mix(cols["text"], cols["bg"], 0.45),
    })
    theme["splash"] = splash
    theme["plasma_recolor"] = {k: _remap_value(v, base_cols, cols)
                               for k, v in base["plasma_recolor"].items()}
    # Reuse the generated base icon, GTK and Plymouth assets (small, fast).
    theme["icon_theme"] = base["icon_theme"]
    theme["openbox_theme"] = base["openbox_theme"]
    theme["plymouth_theme"] = base["plymouth_theme"]
    if system:
        theme["plasma_theme"] = "saby-custom-%s-%s" % (tid, token)
        theme["color_scheme"] = "SabyCustom-%s-%s" % (tid, token)
        theme["plasma_name"] = name
        theme["plasma_desc"] = "%s - a custom sabyOS theme" % name
    else:
        theme["plasma_theme"] = base["plasma_theme"]
        theme["color_scheme"] = base["color_scheme"]
        theme["plasma_name"] = base["plasma_name"]
        theme["plasma_desc"] = base["plasma_desc"]
    wp = (spec.get("wallpaper") or {}).get("file")
    if wp:
        wpath = os.path.join(folder, wp)
        theme["wallpaper_plasma"] = wpath
        theme["wallpaper_plasma_low"] = wpath
        theme["wallpaper_lxde"] = wpath
    return theme


def custom_theme_dirs():
    """Return [(folder, system_flag)] for every theme folder with theme.json."""
    found = []
    seen = set()
    for rel in ("usr/share/sabyos/themes", "usr/local/share/sabyos/themes"):
        base = root(rel)
        try:
            names = sorted(os.listdir(base))
        except OSError:
            continue
        for name in names:
            folder = os.path.join(base, name)
            if os.path.isfile(os.path.join(folder, "theme.json")) and folder not in seen:
                seen.add(folder)
                found.append((folder, True))
    user_base = os.environ.get("SABYOS_USER_THEMES", "")
    if not user_base and not os.environ.get("SABYOS_ROOT"):
        user_base = os.path.join(os.path.expanduser("~"), ".local/share/sabyos/themes")
    if user_base:
        try:
            names = sorted(os.listdir(user_base))
        except OSError:
            names = []
        for name in names:
            folder = os.path.join(user_base, name)
            if os.path.isfile(os.path.join(folder, "theme.json")) and folder not in seen:
                seen.add(folder)
                found.append((folder, False))
    return found


def reload_custom_themes():
    """Reload the custom themes from disk into THEMES and THEME_IDS."""
    global THEME_IDS
    for key in list(THEMES.keys()):
        if key not in CUSTOM_BASE_IDS:
            del THEMES[key]
    ids = list(CUSTOM_BASE_IDS)
    for folder, system in custom_theme_dirs():
        try:
            with open(os.path.join(folder, "theme.json"), encoding="utf-8") as fh:
                spec = normalize_theme_spec(json.load(fh))
            check_theme_folder(spec, folder)
            theme = theme_from_spec(spec, folder, system=system)
        except Exception:
            continue
        if theme["id"] in THEMES:
            # A system theme with the same id wins over a user copy.
            continue
        THEMES[theme["id"]] = theme
        ids.append(theme["id"])
    THEME_IDS = tuple(ids)
    return ids


reload_custom_themes()


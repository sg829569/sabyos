#!/usr/bin/env python3
"""Build the Xbox 360 style installer artwork for sabyOS.

Run from anywhere:
    python3 tools/make-xbox-installer.py

Outputs:
  overlay/etc/calamares/branding/sabyos/sabyos-logo.png
  overlay/etc/calamares/branding/sabyos/welcome.png
  overlay/etc/calamares/branding/sabyos/slide{1,2,3}.png
  overlay/usr/share/icons/hicolor/<size>/apps/sabyos-installer.png

The style is an original sabyOS take on the Xbox 360 dashboard: carbon black,
brushed silver, glossy Xbox green, and a green glass orb with the sabyOS "S".
It uses the Ubuntu fonts (from the root filesystem or the system) and Pillow.
"""
import math
import os
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parent.parent
FONT_DIRS = [
    Path("/tmp/saby-build/rootfs/usr/share/fonts/truetype/ubuntu"),
    Path("/usr/share/fonts/truetype/ubuntu"),
]
FONT_FILES = {
    "bold": ("Ubuntu-B.ttf", "Ubuntu-Bold.ttf"),
    "regular": ("Ubuntu-R.ttf", "Ubuntu-Regular.ttf"),
    "light": ("Ubuntu-L.ttf", "Ubuntu-Light.ttf"),
    "mono": ("UbuntuMono-R.ttf", "DejaVuSansMono.ttf"),
}

CARBON_DARK = (7, 11, 9)
CARBON_LIGHT = (22, 32, 27)
SILVER = (214, 222, 219)
SILVER_DIM = (142, 156, 149)
GREEN = (155, 240, 11)
GREEN_LIGHT = (214, 255, 98)
GREEN_DARK = (15, 90, 26)
WHITE = (244, 252, 247)


def font(kind, size):
    for folder in FONT_DIRS:
        for name in FONT_FILES[kind]:
            path = folder / name
            if path.exists():
                return ImageFont.truetype(str(path), size)
    for name in ("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
                 "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"):
        if Path(name).exists():
            return ImageFont.truetype(name, size)
    return ImageFont.load_default()


def draw_orb(size, arrow=False):
    """Draw the glossy green Xbox-style orb with a white sabyOS S."""
    s = size * 3
    img = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    px = img.load()
    cx = cy = s / 2.0
    radius = s * 0.455
    for y in range(s):
        dy = (y - cy) / radius
        for x in range(s):
            dx = (x - cx) / radius
            d = math.sqrt(dx * dx + dy * dy)
            if d > 1.0:
                continue
            # Light from the upper left gives the orb a glassy 3D look.
            light = max(0.0, 0.82 - 0.52 * math.sqrt((dx + 0.35) ** 2 + (dy + 0.42) ** 2))
            light += 0.28 * max(0.0, -dy)
            light = max(0.0, min(1.0, light))
            if light < 0.45:
                t = light / 0.45
                col = tuple(int(GREEN_DARK[i] + (22, 140, 42)[i] * t) for i in range(3))
            else:
                t = (light - 0.45) / 0.55
                col = tuple(int((22, 140, 42)[i] + (GREEN_LIGHT[i] - (22, 140, 42)[i]) * t)
                            for i in range(3))
            edge = 1.0
            if d > 0.965:
                edge = max(0.0, (1.0 - d) / 0.035)
            px[x, y] = col + (int(255 * edge),)

    d = ImageDraw.Draw(img)
    # Silver outer ring and dark inner rim.
    ring = max(3, int(s * 0.040))
    d.ellipse([s * 0.035, s * 0.035, s * 0.965, s * 0.965],
              outline=(226, 234, 229, 255), width=ring)
    d.ellipse([s * 0.060, s * 0.060, s * 0.940, s * 0.940],
              outline=(10, 26, 17, 235), width=max(2, int(s * 0.018)))
    # Glossy top highlight.
    gloss = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    gd = ImageDraw.Draw(gloss)
    gd.ellipse([s * 0.20, s * 0.13, s * 0.72, s * 0.40], fill=(255, 255, 255, 72))
    gloss = gloss.filter(ImageFilter.GaussianBlur(s * 0.018))
    img = Image.alpha_composite(img, gloss)

    # Big white S with a soft shadow.
    d = ImageDraw.Draw(img)
    f = font("bold", int(s * 0.56))
    box = d.textbbox((0, 0), "S", font=f)
    tw, th = box[2] - box[0], box[3] - box[1]
    tx = (s - tw) / 2 - box[0]
    ty = (s - th) / 2 - box[1] - s * 0.015
    d.text((tx + s * 0.016, ty + s * 0.024), "S", font=f, fill=(4, 22, 11, 170))
    d.text((tx, ty), "S", font=f, fill=WHITE + (255,))
    if arrow:
        # Small glossy download arrow badge for the installer icon.
        r = s * 0.17
        bx, by = s * 0.77, s * 0.77
        d.ellipse([bx - r, by - r, bx + r, by + r], fill=(10, 18, 14, 250),
                  outline=GREEN_LIGHT + (255,), width=max(2, int(s * 0.018)))
        aw = r * 0.42
        d.rectangle([bx - aw * 0.30, by - aw * 1.15, bx + aw * 0.30, by + aw * 0.15],
                    fill=WHITE + (255,))
        d.polygon([(bx - aw * 0.95, by + aw * 0.05),
                   (bx + aw * 0.95, by + aw * 0.05),
                   (bx, by + aw * 1.25)], fill=WHITE + (255,))

    return img.resize((size, size), Image.LANCZOS)


def carbon_canvas(w, h, glow=True):
    grad = Image.linear_gradient("L").resize((w, h))
    from PIL import ImageOps
    bg = ImageOps.colorize(grad, black=CARBON_DARK, white=CARBON_LIGHT).convert("RGBA")
    # Subtle brushed diagonal lines.
    lines = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    ld = ImageDraw.Draw(lines)
    step = max(34, int(min(w, h) * 0.075))
    for offset in range(-h, w + h, step):
        ld.line([(offset, h), (offset + h, 0)], fill=(150, 180, 160, 11), width=3)
    bg = Image.alpha_composite(bg, lines)
    if glow:
        glow_img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
        gd = ImageDraw.Draw(glow_img)
        radius = int(max(w, h) * 0.62)
        gx, gy = int(w * 0.78), int(h * 0.18)
        gd.ellipse([gx - radius, gy - radius, gx + radius, gy + radius],
                   fill=(32, 150, 66, 95))
        glow_img = glow_img.filter(ImageFilter.GaussianBlur(max(40, w // 12)))
        bg = Image.alpha_composite(bg, glow_img)
    return bg


def rounded(draw, box, radius, fill=None, outline=None, width=1):
    draw.rounded_rectangle(box, radius=radius, fill=fill, outline=outline, width=width)


def draw_blade(img, w, h, width_ratio=0.115, color=(155, 240, 11, 70)):
    layer = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(layer)
    x = int(w * width_ratio)
    d.polygon([(0, 0), (x, 0), (int(x * 0.55), h), (0, h)], fill=color)
    d.line([(x, 0), (int(x * 0.55), h)], fill=(226, 234, 229, 160), width=3)
    d.line([(int(x * 0.78), 0), (int(x * 0.78), h)], fill=(155, 240, 11, 140), width=2)
    return Image.alpha_composite(img, layer)


def text(draw, xy, value, f, fill, anchor="la"):
    draw.text(xy, value, font=f, fill=fill, anchor=anchor)


def make_welcome():
    w, h = 914, 600
    img = carbon_canvas(w, h)
    img = draw_blade(img, w, h, 0.085, (155, 240, 11, 55))
    d = ImageDraw.Draw(img)

    # Top branding strip.
    text(d, (w - 42, 36), "XBOX 360 EDITION", font("bold", 16), GREEN, "ra")
    d.line([(w - 320, 64), (w - 42, 64)], fill=(214, 222, 219, 120), width=2)

    orb = draw_orb(170)
    img.alpha_composite(orb, (52, 86))
    d = ImageDraw.Draw(img)
    text(d, (252, 82), "sabyOS", font("bold", 94), WHITE)
    text(d, (256, 200), "XBOX 360 STYLE INSTALLER", font("bold", 24), GREEN_LIGHT)
    d.line([(256, 245), (w - 52, 245)], fill=(214, 222, 219, 170), width=2)
    text(d, (256, 264), "Install sabyOS 1.3.10  \u2022  Fast, small and green",
         font("regular", 21), (205, 226, 214))

    # Feature chips.
    chips = [("800 MB RAM OK", 250), ("STABLE + BETA UPDATES", 438),
             ("ROLLBACK INCLUDED", 684)]
    cy = 338
    for label, x in chips:
        tw = d.textlength(label, font=font("bold", 14))
        rounded(d, [x - 14, cy, x + tw + 14, cy + 42], 21,
                fill=(10, 20, 15, 210), outline=(155, 240, 11, 220), width=2)
        text(d, (x, cy + 21), label, font("bold", 14), GREEN_LIGHT, "lm")

    # Lower panel with the steps.
    panel = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    pd = ImageDraw.Draw(panel)
    rounded(pd, [52, 420, w - 52, 532], 14,
            fill=(7, 14, 11, 210), outline=(214, 222, 219, 90), width=1)
    img = Image.alpha_composite(img, panel)
    d = ImageDraw.Draw(img)
    steps = [
        ("01", "Choose disk", "Erase a disk or install next to Windows"),
        ("02", "Make your account", "Pick your own name and password"),
        ("03", "Choose apps", "Keep sabyOS small or add extras"),
    ]
    col_w = (w - 104) / 3
    for i, (num, title, sub) in enumerate(steps):
        x = 68 + i * col_w
        text(d, (x, 438), num, font("bold", 24), GREEN)
        text(d, (x + 52, 440), title, font("bold", 16), WHITE)
        text(d, (x + 52, 468), sub, font("regular", 13), SILVER_DIM)
    text(d, (52, 562), "Ubuntu font  \u2022  Debian 12 base  \u2022  KDE Plasma 5.27",
         font("regular", 15), SILVER_DIM)
    text(d, (w - 52, 562), "sabyOS 1.3.10", font("bold", 15), GREEN, "ra")
    return img.convert("RGB")


def make_slide(number):
    w, h = 934, 560
    img = carbon_canvas(w, h)
    img = draw_blade(img, w, h, 0.125, (155, 240, 11, 65))
    d = ImageDraw.Draw(img)
    text(d, (w - 38, 30), "sabyOS INSTALLER  //  XBOX 360 EDITION",
         font("bold", 14), GREEN, "ra")
    d.line([(w - 490, 58), (w - 38, 58)], fill=(214, 222, 219, 110), width=2)

    orb = draw_orb(108)
    img.alpha_composite(orb, (74, 78))
    d = ImageDraw.Draw(img)

    slides = {
        1: (
            "A green Xbox 360 style setup",
            "The sabyOS installer has a new carbon, silver and green blade look.",
            ["Blade menu and glossy green buttons",
             "Ubuntu font on every installer screen",
             "BIOS and UEFI boot in one small ISO"],
        ),
        2: (
            "Runs on very low RAM",
            "The installer starts with only 800 MB of RAM (under 1 GB minus 200 MB).",
            ["800 MB memory is enough to install",
             "light desktop mode starts at boot and no RAM swap is used",
             "Pick only the apps you need to keep disk use small"],
        ),
        3: (
            "Store, updates and rollback",
            "Everything you need after install is already in sabyOS 1.3.10.",
            ["sabyOS Store with the Green Bloom look",
             "Stable and beta update channels",
             "One-click rollback to the version before an update"],
        ),
    }
    title, lead, bullets = slides[number]
    text(d, (204, 86), "sabyOS 1.3.10", font("bold", 22), GREEN_LIGHT)
    text(d, (204, 120), "GREEN BLOOM", font("bold", 14), SILVER_DIM)

    # Text block starts below the orb.
    y = 222
    f_title = font("bold", 42)
    # Wrap the title if it is too wide.
    words = title.split()
    lines, current = [], ""
    for word in words:
        trial = (current + " " + word).strip()
        if d.textlength(trial, font=f_title) > w - 170:
            lines.append(current)
            current = word
        else:
            current = trial
    if current:
        lines.append(current)
    for line in lines:
        text(d, (74, y), line, f_title, WHITE)
        y += 54
    y += 8
    text(d, (76, y), lead, font("regular", 19), (190, 220, 204))
    y += 58
    for bullet in bullets:
        d.ellipse([78, y + 4, 98, y + 24], fill=GREEN)
        d.line([(83, y + 14), (88, y + 19), (95, y + 9)],
               fill=(6, 20, 10), width=3)
        text(d, (116, y), bullet, font("regular", 19), (226, 240, 232))
        y += 46
    d.line([(74, 514), (w - 38, 514)], fill=(214, 222, 219, 80), width=1)
    text(d, (74, 526), "sabyOS  \u2022  Green Bloom  \u2022  Ubuntu font",
         font("regular", 14), SILVER_DIM)
    return img.convert("RGB")


def save(img, rel):
    path = ROOT / rel
    path.parent.mkdir(parents=True, exist_ok=True)
    img.save(path, optimize=True)
    print("wrote", rel, img.size)


def main():
    brand = "overlay/etc/calamares/branding/sabyos"
    save(draw_orb(256), brand + "/sabyos-logo.png")
    save(make_welcome(), brand + "/welcome.png")
    for n in (1, 2, 3):
        save(make_slide(n), brand + "/slide%d.png" % n)
    for size in (32, 48, 64, 128, 256, 512):
        icon = draw_orb(size, arrow=True)
        save(icon, "overlay/usr/share/icons/hicolor/%dx%d/apps/sabyos-installer.png"
             % (size, size))


if __name__ == "__main__":
    main()

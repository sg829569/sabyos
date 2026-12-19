#!/usr/bin/env python3
"""Build the sabyOS classic green wallpaper from artwork/wallpaper.jpg.

The 640x480 source is kept in full and the sides are extended with the source
edge colour, so the logo and the square lines are never cropped. Outputs:

  overlay/usr/share/wallpapers/sabyOS/contents/images/{1920x1080,3840x2160}.png
  overlay/usr/share/wallpapers/sabyOS/contents/previews/preview.png
  overlay/usr/share/backgrounds/sabyos/wallpaper-1920.png
  overlay/usr/share/plasma/look-and-feel/org.sabyos.desktop/contents/previews/preview.png
  overlay/usr/share/sddm/themes/sabyos/background.png
  overlay/etc/calamares/branding/sabyos/{welcome,slide1,slide2,slide3}.png
  iso/boot/grub/theme/sabyos/background.png

Run from anywhere: python3 tools/make-wallpaper.py
Needs Pillow (python3-pil).
"""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parent.parent
SRC = Image.open(ROOT / 'artwork/wallpaper.jpg').convert('RGB')

FONT_CANDIDATES = {
    'bold': [
        '/usr/share/fonts/truetype/ubuntu/Ubuntu-B.ttf',
        '/usr/share/fonts/truetype/ubuntu/Ubuntu-Bold.ttf',
        '/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf',
    ],
    'regular': [
        '/usr/share/fonts/truetype/ubuntu/Ubuntu-R.ttf',
        '/usr/share/fonts/truetype/ubuntu/Ubuntu-Regular.ttf',
        '/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf',
    ],
}


def font(kind, size):
    for path in FONT_CANDIDATES[kind]:
        if Path(path).exists():
            return ImageFont.truetype(path, size)
    return ImageFont.load_default()


def make_bg(width, height):
    ch = height
    cw = int(round(height * SRC.width / SRC.height))
    center = SRC.resize((cw, ch), Image.LANCZOS)
    center = center.filter(ImageFilter.UnsharpMask(radius=1.2, percent=70, threshold=2))
    canvas = Image.new('RGB', (width, height))
    left = (width - cw) // 2
    right = width - cw - left
    if left > 0:
        canvas.paste(center.crop((0, 0, 1, ch)).resize((left, ch), Image.NEAREST), (0, 0))
    if right > 0:
        canvas.paste(center.crop((cw - 1, 0, cw, ch)).resize((right, ch), Image.NEAREST), (left + cw, 0))
    canvas.paste(center, (left, 0))
    return canvas


def crop_cover(img, tw, th, focus_x=0.5):
    iw, ih = img.size
    scale = max(tw / iw, th / ih)
    nw, nh = int(round(iw * scale)), int(round(ih * scale))
    r = img.resize((nw, nh), Image.LANCZOS)
    x = int(round((nw - tw) * focus_x))
    y = int(round((nh - th) * 0.5))
    return r.crop((x, y, x + tw, y + th))


def save(img, rel, **kwargs):
    path = ROOT / rel
    path.parent.mkdir(parents=True, exist_ok=True)
    img.save(path, **kwargs)


bg1920 = make_bg(1920, 1080)
bg3840 = make_bg(3840, 2160)
for rel, img in [
    ('overlay/usr/share/wallpapers/sabyOS/contents/images/1920x1080.png', bg1920),
    ('overlay/usr/share/wallpapers/sabyOS/contents/images/3840x2160.png', bg3840),
    ('overlay/usr/share/backgrounds/sabyos/wallpaper-1920.png', bg1920),
    ('overlay/usr/share/sddm/themes/sabyos/background.png', bg1920),
]:
    save(img, rel, optimize=True)

preview = bg1920.resize((480, 270), Image.LANCZOS)
save(preview, 'overlay/usr/share/wallpapers/sabyOS/contents/previews/preview.png', optimize=True)
save(preview, 'overlay/usr/share/plasma/look-and-feel/org.sabyos.desktop/contents/previews/preview.png', optimize=True)

# GRUB background: same picture, dimmed, with a soft dark panel on the left so
# the boot menu and labels stay readable.
grub = Image.blend(bg1920, Image.new('RGB', bg1920.size, (4, 16, 9)), 0.28)
grad = Image.new('L', (1920, 1))
for x in range(1920):
    if x < 950:
        grad.putpixel((x, 0), 150)
    elif x < 1350:
        grad.putpixel((x, 0), int(150 * (1350 - x) / 400))
    else:
        grad.putpixel((x, 0), 0)
grub = Image.composite(Image.new('RGB', grub.size, (3, 14, 8)), grub, grad.resize((1920, 1080)))
save(grub, 'iso/boot/grub/theme/sabyos/background.png', optimize=True)

slide = crop_cover(bg1920, 934, 560, 0.35)
for n in (1, 2, 3):
    save(slide, f'overlay/etc/calamares/branding/sabyos/slide{n}.png', optimize=True)

# Calamares welcome card: the picture with a dark green panel and text.
w, h = 914, 600
welcome = crop_cover(bg1920, w, h, 0.30).convert('RGBA')
welcome = Image.alpha_composite(welcome, Image.new('RGBA', (w, h), (4, 18, 10, 135)))
grad = Image.new('L', (1, h))
for y in range(h):
    if y < 290:
        grad.putpixel((0, y), 0)
    elif y < 420:
        grad.putpixel((0, y), int(170 * (y - 290) / 130))
    else:
        grad.putpixel((0, y), 170)
welcome = Image.composite(Image.new('RGBA', (w, h), (4, 18, 10, 255)), welcome, grad.resize((w, h)))
d = ImageDraw.Draw(welcome)
d.text((54, 332), 'sabyOS', font=font('bold', 86), fill=(240, 252, 245, 255))
d.text((59, 438), 'VERSION 1.0.0  \u00b7  CLASSIC GREEN', font=font('regular', 22), fill=(124, 242, 174, 255))
d.text((59, 484), 'Classic green desktop  \u00b7  Built on Debian 12', font=font('regular', 21), fill=(201, 229, 215, 255))
d.text((59, 528), 'VMware ready  \u00b7  Windows apps and games', font=font('regular', 21), fill=(160, 200, 179, 255))
save(welcome.convert('RGB'), 'overlay/etc/calamares/branding/sabyos/welcome.png', optimize=True)

print('Wallpaper assets written to', ROOT)

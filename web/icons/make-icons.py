"""Renders the home-screen / favicon icons in this folder.

An original chunky, slab-serifed "W" in beveled steel on the site's
stone-brown palette (see the theme tokens in web/shell.html) -- a nod to
the retro title-screen look, not a copy of the actual Wolfenstein logo.
Drawn at 1024px with supersampling, then downscaled to each output size.

    python web/icons/make-icons.py
"""
import os
from PIL import Image, ImageDraw, ImageChops, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
S = 1024
u = S / 100.0  # design units: 0..100 across the icon


def pts(seq):
    return [(x * u, y * u) for x, y in seq]


def vgradient(size, stops):
    """Vertical gradient image from [(pos 0..1, (r,g,b)), ...]."""
    w, h = size
    img = Image.new("RGB", size)
    px = img.load()
    for y in range(h):
        t = y / (h - 1)
        for i in range(len(stops) - 1):
            p0, c0 = stops[i]
            p1, c1 = stops[i + 1]
            if p0 <= t <= p1:
                f = (t - p0) / (p1 - p0) if p1 > p0 else 0
                c = tuple(round(c0[k] + (c1[k] - c0[k]) * f) for k in range(3))
                break
        for x in range(w):
            px[x, y] = c
    return img


def shift(mask, dx, dy):
    return ImageChops.offset(mask, round(dx), round(dy))


# ---- Background: stone gradient. No frame or border: iOS rounds the
# icon's corners itself and would clip one. ----
bg = vgradient((S, S), [(0, (0x4a, 0x38, 0x24)), (0.55, (0x2c, 0x22, 0x16)), (1, (0x14, 0x0f, 0x09))])
# A dark red band behind the letter, the one hot color in the palette.
d = ImageDraw.Draw(bg)
d.rectangle([0, 44 * u, S, 62 * u], fill=(0x6e, 0x14, 0x10))
d.line([(0, 44 * u), (S, 44 * u)], fill=(0x9a, 0x2a, 0x20), width=round(0.8 * u))
d.line([(0, 62 * u), (S, 62 * u)], fill=(0x3a, 0x0a, 0x08), width=round(0.8 * u))

# ---- The W: one polygon plus slab serifs ----
W = Image.new("L", (S, S), 0)
wd = ImageDraw.Draw(W)
wd.polygon(pts([(14, 24), (33, 24), (40.5, 57), (46, 36), (54, 36), (59.5, 57),
                (67, 24), (86, 24), (71, 82), (56, 82), (50, 61), (44, 82), (29, 82)]), fill=255)
for x0, x1, y0, y1 in [(9, 38, 18, 25), (62, 91, 18, 25), (42, 58, 31, 37)]:
    wd.rectangle([x0 * u, y0 * u, x1 * u, y1 * u], fill=255)

# Drop shadow, then a dark outline, then the steel fill with a bevel.
shadow = shift(W, 1.6 * u, 2.2 * u).filter(ImageFilter.GaussianBlur(1.4 * u))
bg.paste((0, 0, 0), mask=shadow.point(lambda v: v * 0.75))
outline = W.filter(ImageFilter.MaxFilter(int(2.2 * u) | 1))
bg.paste((0x0c, 0x0a, 0x08), mask=outline)

steel = vgradient((S, S), [(0, (0xf2, 0xf0, 0xe8)), (0.3, (0xc4, 0xcb, 0xd2)), (0.52, (0x86, 0x95, 0xa4)),
                          (0.56, (0x5a, 0x6b, 0x7c)), (0.82, (0x9a, 0xa8, 0xb5)), (1, (0x3a, 0x46, 0x54))])
bg.paste(steel, mask=W)
b = 1.3 * u
light = ImageChops.subtract(W, shift(W, b, b))   # top/left edges
dark = ImageChops.subtract(W, shift(W, -b, -b))  # bottom/right edges
bg.paste((0xff, 0xff, 0xf6), mask=light.point(lambda v: v * 0.8))
bg.paste((0x1e, 0x26, 0x30), mask=dark.point(lambda v: v * 0.85))

for name, size in [("apple-touch-icon.png", 180), ("icon-512.png", 512), ("favicon-32.png", 32)]:
    bg.resize((size, size), Image.LANCZOS).save(os.path.join(HERE, name), optimize=True)
print("wrote icons to", HERE)

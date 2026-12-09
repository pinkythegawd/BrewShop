#!/usr/bin/env python3
# BrewShop - generates meta/banner.png, the 256x128 Home Menu banner image
# used (via bannertool -> banner.bnr) when packaging the .cia.
#
# Modern design: gradient backdrop with soft glows and vignette, "BrewShop"
# wordmark in Inter Bold (two-tone), accent bar, letterspaced tagline, tab
# pills, and a tilted app-card stack with soft shadows plus a floating
# download button. Rendered at 4x, downsampled with Lanczos.
#
# All layout coordinates are LOGICAL banner pixels (256x128); they are
# multiplied by S when drawing. Fonts: .github/fonts/Inter-Variable.ttf (OFL)
# is committed for CI; falls back to Segoe UI on Windows if missing.
#
# Copyright (c) 2026 MikePinku (pinkythegawd)
# SPDX-License-Identifier: MIT

import os
import struct
import zlib

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

W, H = 256, 128
S = 4
HW, HH = W * S, H * S

BG_TOP = (26, 29, 41)
BG_BOT = (11, 13, 19)
CARD = (31, 35, 49)
TILE = (38, 43, 60)
PINK = (255, 62, 138)
PINKD = (138, 36, 84)
MINT = (46, 229, 157)
AMBER = (255, 176, 32)
WHITE = (244, 246, 250)
SUBTLE = (150, 158, 178)


def find_font():
    here = os.path.dirname(os.path.abspath(__file__))
    cand = os.path.join(here, "fonts", "Inter-Variable.ttf")
    if os.path.exists(cand):
        return cand
    for p in ("C:/Windows/Fonts/segoeuib.ttf", "C:/Windows/Fonts/segoeui.ttf",
              "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"):
        if os.path.exists(p):
            return p
    raise SystemExit("no usable font found")


FONT_PATH = find_font()


def load_font(size, weight=700):
    f = ImageFont.truetype(FONT_PATH, int(size * S))
    try:
        f.set_variation_by_axes([32, weight])
    except Exception:
        pass
    return f


def overlay_sized(w, h):
    return Image.new("RGBA", (w, h), (0, 0, 0, 0))


def base_gradient():
    t = np.linspace(0.0, 1.0, HH, dtype=np.float32)[:, None, None]
    top = np.array(BG_TOP, dtype=np.float32)[None, None, :]
    bot = np.array(BG_BOT, dtype=np.float32)[None, None, :]
    return np.repeat(top + (bot - top) * t, HW, axis=1)


def add_glow(arr, cx, cy, r, color, strength):
    ys, xs = np.mgrid[0:HH, 0:HW].astype(np.float32)
    d = np.sqrt((xs - cx) ** 2 + (ys - cy) ** 2)
    mask = np.clip(1.0 - d / r, 0.0, 1.0) ** 2 * strength
    arr += mask[:, :, None] * np.array(color, dtype=np.float32)[None, None, :]
    return arr


def vignette(arr, strength):
    ys, xs = np.mgrid[0:HH, 0:HW].astype(np.float32)
    d = np.sqrt(((xs - HW / 2) / (HW / 2)) ** 2 + ((ys - HH / 2) / (HH / 2)) ** 2)
    mask = np.clip(d - 0.55, 0.0, 1.0) / 0.45 * strength
    arr *= (1.0 - mask)[:, :, None]
    return arr


def text_tracked(d, x, y, text, font, fill, tracking):
    for ch in text:
        d.text((x, y), ch, font=font, fill=fill)
        x += d.textlength(ch, font=font) + tracking
    return x


# ---- background -------------------------------------------------------------

arr = base_gradient()
arr = add_glow(arr, 40 * S, 14 * S, 66 * S, PINK, 0.20)
arr = add_glow(arr, 230 * S, 114 * S, 56 * S, MINT, 0.10)
arr = vignette(arr, 0.22)
arr = np.clip(arr, 0, 255).astype(np.uint8)
img = Image.fromarray(arr, "RGB").convert("RGBA")

# ---- wordmark + tagline -----------------------------------------------------

wm = overlay_sized(HW, HH)
wd = ImageDraw.Draw(wm)
f_word = load_font(27, 800)
x0, y0 = 20 * S, 30 * S  # baseline
wd.text((x0 + 1.0 * S, y0 + 1.4 * S), "Brew", font=f_word,
        fill=PINKD + (120,), anchor="ls")
w_brew = wd.textlength("Brew", font=f_word)
wd.text((x0, y0), "Brew", font=f_word, fill=WHITE + (255,), anchor="ls")
wd.text((x0 + w_brew + 1.0 * S, y0 + 1.4 * S), "Shop", font=f_word,
        fill=PINKD + (120,), anchor="ls")
wd.text((x0 + w_brew, y0), "Shop", font=f_word, fill=PINK + (255,), anchor="ls")
img.alpha_composite(wm)

# accent bar under the wordmark
bar = overlay_sized(HW, HH)
bd = ImageDraw.Draw(bar)
bd.rounded_rectangle([21 * S, 36 * S, 21 * S + 46 * S, 36 * S + 2.8 * S],
                     radius=1.4 * S, fill=PINK + (255,))
bd.rounded_rectangle([21 * S + 49 * S, 36 * S, 21 * S + 61 * S, 36 * S + 2.8 * S],
                     radius=1.4 * S, fill=MINT + (235,))
img.alpha_composite(bar)

# letterspaced tagline
f_tag = load_font(7.5, 550)
tag = overlay_sized(HW, HH)
td = ImageDraw.Draw(tag)
text_tracked(td, 21 * S, 44 * S, "HOMEBREW STORE · 3DS", f_tag,
             SUBTLE + (210,), 1.4 * S)
img.alpha_composite(tag)

# ---- tab pills ---------------------------------------------------------------

pills = overlay_sized(HW, HH)
pd = ImageDraw.Draw(pills)
f_pill = load_font(7.5, 700)
PILL_H = 8.5


def pill_at_left(left, cy, label, filled):
    """Draw a pill whose left edge is at `left` (hi-res); returns right edge."""
    twd = pd.textlength(label, font=f_pill)
    ph = PILL_H * S
    x0 = left
    x1 = left + twd + 8.0 * S
    y0 = cy - ph / 2
    y1 = cy + ph / 2
    if filled:
        pd.rounded_rectangle([x0, y0, x1, y1], radius=ph / 2,
                             fill=PINK + (255,))
        pd.text(((x0 + x1) / 2, cy - 0.5 * S), label, font=f_pill,
                fill=(255, 255, 255, 255), anchor="mm")
    else:
        pd.rounded_rectangle([x0, y0, x1, y1], radius=ph / 2,
                             outline=(255, 255, 255, 40), width=1)
        pd.text(((x0 + x1) / 2, cy - 0.5 * S), label, font=f_pill,
                fill=SUBTLE + (235,), anchor="mm")
    return x1


end = pill_at_left(21 * S, 62 * S, "Discover", True)
end = pill_at_left(end + 4.5 * S, 62 * S, "Games", False)
end = pill_at_left(end + 4.5 * S, 62 * S, "Tools", False)

# subtle trust line in the lower-left corner
f_fine = load_font(6.5, 550)
text_tracked(pd, 21.5 * S, 104 * S, "FREE · OPEN SOURCE", f_fine,
             SUBTLE + (120,), 1.2 * S)
img.alpha_composite(pills)

# ---- tilted card stack (right side) -----------------------------------------


def make_card(w, h, radius, rot_deg, contents_draw):
    """Card + soft shadow on its own layer, rotated. Sizes are hi-res px."""
    pad = 36
    lw, lh = w + pad * 2, h + pad * 2
    layer = overlay_sized(lw, lh)

    shadow = overlay_sized(lw, lh)
    ImageDraw.Draw(shadow).rounded_rectangle(
        [pad, pad + 10, pad + w, pad + h + 10], radius=radius,
        fill=(0, 0, 0, 140))
    shadow = shadow.filter(ImageFilter.GaussianBlur(7))
    layer.alpha_composite(shadow)

    card = overlay_sized(lw, lh)
    cd = ImageDraw.Draw(card)
    cd.rounded_rectangle([pad, pad, pad + w, pad + h], radius=radius,
                         fill=CARD + (255,))
    cd.rounded_rectangle([pad, pad, pad + w, pad + h], radius=radius,
                         outline=(255, 255, 255, 18), width=1)
    contents_draw(cd, pad)
    layer.alpha_composite(card)
    return layer.rotate(rot_deg, expand=True, resample=Image.BICUBIC)


def paste_center(layer, cx, cy):
    img.alpha_composite(layer, (int(cx - layer.width / 2),
                                int(cy - layer.height / 2)))


def card_a(cd, pad):
    # 74x52 logical = 296x208 hi-res
    cd.rounded_rectangle([pad + 10, pad + 12, pad + 54, pad + 56],
                         radius=8, fill=TILE + (255,))
    cd.ellipse([pad + 22, pad + 24, pad + 42, pad + 44], fill=PINK + (255,))
    cd.ellipse([pad + 35, pad + 26, pad + 40, pad + 31],
               fill=(255, 255, 255, 190))
    cd.rounded_rectangle([pad + 62, pad + 16, pad + 250, pad + 31],
                         radius=6, fill=(255, 255, 255, 160))
    cd.rounded_rectangle([pad + 62, pad + 39, pad + 196, pad + 50],
                         radius=4, fill=SUBTLE + (105,))
    cd.rounded_rectangle([pad + 62, pad + 60, pad + 232, pad + 70],
                         radius=5, fill=(255, 255, 255, 26))
    cd.rounded_rectangle([pad + 62, pad + 60, pad + 160, pad + 70],
                         radius=5, fill=MINT + (235,))
    cd.ellipse([pad + 62, pad + 80, pad + 72, pad + 90], fill=AMBER + (225,))
    cd.rounded_rectangle([pad + 78, pad + 83, pad + 128, pad + 89],
                         radius=3, fill=SUBTLE + (85,))


def card_b(cd, pad):
    # 58x40 logical = 232x160 hi-res
    cd.rounded_rectangle([pad + 8, pad + 10, pad + 40, pad + 42],
                         radius=6, fill=TILE + (255,))
    cd.ellipse([pad + 16, pad + 18, pad + 32, pad + 34], fill=MINT + (240,))
    cd.rounded_rectangle([pad + 48, pad + 12, pad + 196, pad + 23],
                         radius=4, fill=(255, 255, 255, 125))
    cd.rounded_rectangle([pad + 48, pad + 31, pad + 144, pad + 40],
                         radius=3, fill=SUBTLE + (80,))
    cd.rounded_rectangle([pad + 48, pad + 48, pad + 116, pad + 56],
                         radius=3, fill=PINK + (140,))


paste_center(make_card(58 * S, 40 * S, 2.5 * S, 5, card_b), 194 * S, 92 * S)
paste_center(make_card(74 * S, 52 * S, 3 * S, -6, card_a), 213 * S, 40 * S)

# ---- floating action button --------------------------------------------------

fab_glow = overlay_sized(HW, HH)
ImageDraw.Draw(fab_glow).ellipse(
    [228 * S - 24 * S, 102 * S - 24 * S, 228 * S + 24 * S, 102 * S + 24 * S],
    fill=PINK + (70,))
fab_glow = fab_glow.filter(ImageFilter.GaussianBlur(5 * S))
img.alpha_composite(fab_glow)

fab = overlay_sized(HW, HH)
fd = ImageDraw.Draw(fab)
fd.ellipse([228 * S - 11.5 * S, 102 * S - 11.5 * S,
            228 * S + 11.5 * S, 102 * S + 11.5 * S], fill=PINK + (255,))
fd.rounded_rectangle([228 * S - 1.2 * S, 102 * S - 5.8 * S,
                      228 * S + 1.2 * S, 102 * S + 2.8 * S], radius=1.2 * S,
                     fill=(255, 255, 255, 255))
fd.polygon([(228 * S - 3.8 * S, 102 * S + 1.0 * S),
            (228 * S + 3.8 * S, 102 * S + 1.0 * S),
            (228 * S, 102 * S + 5.0 * S)], fill=(255, 255, 255, 255))
fd.rounded_rectangle([228 * S - 5.8 * S, 102 * S + 6.2 * S,
                      228 * S + 5.8 * S, 102 * S + 7.6 * S], radius=0.7 * S,
                     fill=(255, 255, 255, 235))
img.alpha_composite(fab)

# ---- hairline border ---------------------------------------------------------

border = overlay_sized(HW, HH)
ImageDraw.Draw(border).rounded_rectangle(
    [1.5 * S, 1.5 * S, HW - 1.5 * S - 1, HH - 1.5 * S - 1],
    radius=8 * S, outline=(255, 255, 255, 16), width=1)
img.alpha_composite(border)

# ---- downsample + encode ------------------------------------------------------

final = img.convert("RGB").resize((W, H), Image.LANCZOS)
rows = []
px = final.load()
for y in range(H):
    row = bytearray()
    row.append(0)
    for x in range(W):
        row += bytes(px[x, y])
    rows.append(bytes(row))
raw = b"".join(rows)


def chunk(tag, data):
    return (struct.pack(">I", len(data)) + tag + data
            + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF))


ihdr = struct.pack(">IIBBBBB", W, H, 8, 2, 0, 0, 0)
png = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr)
       + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))

with open("meta/banner.png", "wb") as fh:
    fh.write(png)

print("meta/banner.png written (%d bytes)" % len(png))

# NOTE: meta/banner.wav (the Home Menu jingle) is generated separately by
# .github/gen_audio.py - bannertool needs it to pack the full banner payload.

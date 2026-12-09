#!/usr/bin/env python3
# BrewShop - generates the 48x48 storefront icon (meta/icon.png) required by
# the SMDH and the makerom CIA packaging step.
#
# Modern design: gradient obsidian tile with soft pink/mint glows, a scalloped
# awning mark, and the "B" wordmark set in Inter Bold with a pink depth layer.
# Rendered at 4x and downsampled with Lanczos for clean anti-aliasing.
#
# Fonts: .github/fonts/Inter-Variable.ttf (OFL) is committed for CI; falls
# back to Segoe UI on Windows if missing.
#
# Copyright (c) 2026 MikePinku (pinkythegawd)
# SPDX-License-Identifier: MIT

import math
import os
import struct
import zlib

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

W = H = 48
S = 4
HW, HH = W * S, H * S

PINK = (255, 62, 138)
PINKD = (138, 36, 84)
MINT = (46, 229, 157)
WHITE = (244, 246, 250)
BG_TOP = (27, 30, 43)
BG_BOT = (11, 13, 20)


def find_font():
    here = os.path.dirname(os.path.abspath(__file__))
    cand = os.path.join(here, "fonts", "Inter-Variable.ttf")
    if os.path.exists(cand):
        return cand
    for p in ("C:/Windows/Fonts/segoeuib.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"):
        if os.path.exists(p):
            return p
    raise SystemExit("no usable font found")


FONT_PATH = find_font()


def load_font(size, weight=700):
    f = ImageFont.truetype(FONT_PATH, size)
    try:
        f.set_variation_by_axes([32, weight])  # opsz, wght
    except Exception:
        pass
    return f


def base_gradient():
    t = np.linspace(0.0, 1.0, HH, dtype=np.float32)[:, None, None]
    top = np.array(BG_TOP, dtype=np.float32)[None, None, :]
    bot = np.array(BG_BOT, dtype=np.float32)[None, None, :]
    arr = top + (bot - top) * t
    return np.repeat(arr, HW, axis=1)


def add_glow(arr, cx, cy, r, color, strength):
    ys, xs = np.mgrid[0:HH, 0:HW].astype(np.float32)
    d = np.sqrt((xs - cx) ** 2 + (ys - cy) ** 2)
    mask = np.clip(1.0 - d / r, 0.0, 1.0) ** 2 * strength
    arr += mask[:, :, None] * np.array(color, dtype=np.float32)[None, None, :]
    return arr


def overlay_layer():
    return Image.new("RGBA", (HW, HH), (0, 0, 0, 0))


def paste(base_img, layer):
    base_img.alpha_composite(layer)


# ---- background -------------------------------------------------------------

arr = base_gradient()
arr = add_glow(arr, 12 * S, 8 * S, 40 * S, PINK, 0.32)
arr = add_glow(arr, 42 * S, 44 * S, 34 * S, MINT, 0.16)
arr = np.clip(arr, 0, 255).astype(np.uint8)
img = Image.fromarray(arr, "RGB").convert("RGBA")

# ---- awning -----------------------------------------------------------------

awning = overlay_layer()
ad = ImageDraw.Draw(awning)
# soft shadow under the awning
sh = overlay_layer()
ImageDraw.Draw(sh).rounded_rectangle(
    [8 * S, 6 * S, 40 * S, 11 * S], radius=2 * S, fill=(0, 0, 0, 110))
sh = sh.filter(ImageFilter.GaussianBlur(2.5 * S))
paste(img, sh)

ad.rounded_rectangle([8 * S, 5 * S, 40 * S, 9.2 * S],
                     radius=1.8 * S, fill=PINK + (255,))
# scallops
n_sc = 4
sc_w = 32 * S / n_sc
for i in range(n_sc):
    cx = 8 * S + sc_w * (i + 0.5)
    col = PINK if i % 2 == 0 else (214, 48, 110)
    ad.ellipse([cx - sc_w * 0.52, 7.6 * S, cx + sc_w * 0.52, 11.6 * S],
               fill=col + (255,))
# top highlight
ad.rounded_rectangle([8.6 * S, 5.4 * S, 39.4 * S, 6.1 * S],
                     radius=0.7 * S, fill=(255, 255, 255, 70))
paste(img, awning)

# ---- wordmark ---------------------------------------------------------------

font = load_font(34 * S, 800)
txt = overlay_layer()
td = ImageDraw.Draw(txt)
cx, cy = 24 * S, 28.2 * S
# pink depth layer, offset down
td.text((cx, cy + 1.6 * S), "B", font=font, fill=PINKD + (200,),
        anchor="mm")
td.text((cx, cy), "B", font=font, fill=WHITE + (255,), anchor="mm")
paste(img, txt)

# mint status dot with a dark ring so it separates from the B
dot = overlay_layer()
dd = ImageDraw.Draw(dot)
dd.ellipse([33.2 * S - 4.6 * S, 35.4 * S - 4.6 * S,
            33.2 * S + 4.6 * S, 35.4 * S + 4.6 * S], fill=(13, 15, 21, 255))
dd.ellipse([33.2 * S - 3.4 * S, 35.4 * S - 3.4 * S,
            33.2 * S + 3.4 * S, 35.4 * S + 3.4 * S], fill=MINT + (255,))
paste(img, dot)

# hairline border on top
border = overlay_layer()
ImageDraw.Draw(border).rounded_rectangle(
    [1.5 * S, 1.5 * S, HW - 1.5 * S - 1, HH - 1.5 * S - 1],
    radius=9 * S, outline=(255, 255, 255, 22), width=1)
paste(img, border)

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

with open("meta/icon.png", "wb") as fh:
    fh.write(png)

print("meta/icon.png written (%d bytes)" % len(png))

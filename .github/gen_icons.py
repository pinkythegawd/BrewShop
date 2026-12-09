#!/usr/bin/env python3
# BrewShop - generates romfs/gfx/icons.png, the UI chrome spritesheet.
#
# Layout: 128x128 PNG, RGBA, 16x16 cells, 8 columns. Every glyph is drawn in
# plain white with an alpha channel so the app can recolor it at draw time
# with a citro2d image tint (C2D_PlainImageTint).
#
# Cell order matches IconId in include/icon_sheet.hpp - keep both in sync!
#
# Copyright (c) 2026 MikePinku (pinkythegawd)
# SPDX-License-Identifier: MIT

import math
import struct
import zlib

CELL = 16
COLS = 8
ROWS = 8
W, H = CELL * COLS, CELL * ROWS

WHITE = (255, 255, 255, 255)
CLEAR = (0, 0, 0, 0)

px = [CLEAR] * (W * H)


# ---- cell-local drawing helpers -------------------------------------------

def dot(cx, x, y, c=WHITE):
    if 0 <= x < CELL and 0 <= y < CELL:
        px[(cy_cell + y) * W + (cx_cell + x)] = c


def hline(cx, x0, x1, y, c=WHITE, thick=1):
    for x in range(min(x0, x1), max(x0, x1) + 1):
        for t in range(thick):
            dot(cx, x, y + t, c)


def vline(cx, x, y0, y1, c=WHITE, thick=1):
    for y in range(min(y0, y1), max(y0, y1) + 1):
        for t in range(thick):
            dot(cx, x + t, y, c)


def line(cx, x0, y0, x1, y1, c=WHITE, thick=1):
    # Bresenham with optional thickness (square brush).
    dx, dy = abs(x1 - x0), abs(y1 - y0)
    sx = 1 if x0 < x1 else -1
    sy = 1 if y0 < y1 else -1
    err = dx - dy
    x, y = x0, y0
    while True:
        for tx in range(thick):
            for ty in range(thick):
                dot(cx, x + tx, y + ty, c)
        if x == x1 and y == y1:
            break
        e2 = 2 * err
        if e2 > -dy:
            err -= dy
            x += sx
        if e2 < dx:
            err += dx
            y += sy


def rect(cx, x0, y0, x1, y1, c=WHITE):
    hline(cx, x0, x1, y0, c)
    hline(cx, x0, x1, y1, c)
    vline(cx, x0, y0, y1, c)
    vline(cx, x1, y0, y1, c)


def frect(cx, x0, y0, x1, y1, c=WHITE):
    for y in range(y0, y1 + 1):
        hline(cx, x0, x1, y, c)


def circle(cx, ccx, ccy, r, c=WHITE, thick=1):
    steps = max(24, r * 12)
    for i in range(steps):
        a = 2 * math.pi * i / steps
        for t in range(thick):
            x = int(round(ccx + (r - t) * math.cos(a)))
            y = int(round(ccy + (r - t) * math.sin(a)))
            dot(cx, x, y, c)


def polygon(cx, pts, c=WHITE):
    # Scanline fill (even-odd rule).
    ys = [p[1] for p in pts]
    for y in range(int(min(ys)), int(max(ys)) + 1):
        xs = []
        n = len(pts)
        for i in range(n):
            x0, y0 = pts[i]
            x1, y1 = pts[(i + 1) % n]
            if (y0 <= y < y1) or (y1 <= y < y0):
                xs.append(x0 + (y - y0) * (x1 - x0) / (y1 - y0))
        xs.sort()
        for i in range(0, len(xs) - 1, 2):
            for x in range(int(round(xs[i])), int(round(xs[i + 1])) + 1):
                dot(cx, x, y, c)


# ---- glyph definitions ------------------------------------------------------

def g_discover(cx):  # storefront
    for i in range(2, 14):
        if (i - 2) % 3 != 2:
            vline(cx, i, 3, 5)
    hline(cx, 2, 13, 2)
    hline(cx, 2, 13, 6)
    rect(cx, 4, 7, 11, 13)
    frect(cx, 7, 10, 8, 13)


def g_games(cx):  # gamepad
    frect(cx, 2, 5, 13, 10)
    dot(cx, 2, 4); dot(cx, 13, 4); dot(cx, 2, 11); dot(cx, 13, 11)
    vline(cx, 5, 6, 8); hline(cx, 4, 6, 7)
    dot(cx, 10, 6); dot(cx, 11, 8); dot(cx, 12, 6)


def g_emulators(cx):  # chip
    rect(cx, 4, 4, 11, 11)
    frect(cx, 6, 6, 9, 9)
    for x in (5, 8, 10):
        vline(cx, x, 2, 3)
        vline(cx, x, 12, 13)


def g_tools(cx):  # wrench
    line(cx, 3, 12, 9, 6, thick=2)
    circle(cx, 11, 4, 3)
    for dx, dy in ((0, 0), (1, 0), (0, 1), (1, 1)):
        dot(cx, 11 + dx, 4 + dy, CLEAR)


def g_installed(cx):  # check mark
    line(cx, 3, 8, 6, 11, thick=2)
    line(cx, 6, 11, 13, 3, thick=2)


def g_search(cx):  # magnifier
    circle(cx, 7, 7, 4)
    line(cx, 10, 10, 13, 13, thick=2)


def g_sort(cx):  # up + down arrows
    vline(cx, 5, 4, 12)
    line(cx, 3, 6, 5, 4)
    line(cx, 7, 6, 5, 4)
    vline(cx, 10, 4, 12)
    line(cx, 8, 10, 10, 12)
    line(cx, 12, 10, 10, 12)


def g_refresh(cx):  # circular arrow
    steps = 40
    for i in range(steps):
        a = 2 * math.pi * i / steps
        # skip the 300 deg..360 deg sector for the arrow gap
        deg = (math.degrees(a)) % 360
        if deg >= 300:
            continue
        x = int(round(8 + 4.5 * math.cos(a)))
        y = int(round(8 + 4.5 * math.sin(a)))
        dot(cx, x, y)
    line(cx, 11, 2, 11, 4)
    line(cx, 11, 2, 13, 2)


def g_star(cx):
    pts = []
    for i in range(10):
        a = -math.pi / 2 + i * math.pi / 5
        r = 7 if i % 2 == 0 else 3
        pts.append((8 + r * math.cos(a), 8 + r * math.sin(a)))
    polygon(cx, pts)


def g_cia(cx):  # 3D box
    rect(cx, 3, 6, 9, 13)
    line(cx, 3, 6, 6, 3)
    hline(cx, 6, 12, 3)
    line(cx, 9, 6, 12, 3)
    line(cx, 12, 3, 12, 10)
    line(cx, 9, 13, 12, 10)


def g_smdx(cx):  # SD card
    rect(cx, 3, 3, 12, 13)
    line(cx, 10, 3, 12, 5)
    for x in (5, 7, 9):
        vline(cx, x, 4, 6)


def g_wifi0(cx):  # offline (prohibition)
    circle(cx, 8, 8, 6)
    line(cx, 4, 12, 12, 4, thick=2)


def g_wifi1(cx):
    frect(cx, 5, 10, 6, 12)
    dot(cx, 5, 13); dot(cx, 6, 13)


def g_wifi2(cx):
    frect(cx, 5, 10, 6, 13)
    frect(cx, 8, 7, 9, 13)


def g_wifi3(cx):
    frect(cx, 5, 10, 6, 13)
    frect(cx, 8, 7, 9, 13)
    frect(cx, 11, 4, 12, 13)


def g_update(cx):  # up arrow in circle
    circle(cx, 8, 8, 6)
    vline(cx, 8, 5, 11)
    line(cx, 6, 7, 8, 5)
    line(cx, 10, 7, 8, 5)


def g_back(cx):  # arrow left
    hline(cx, 3, 13, 8, thick=2)
    line(cx, 3, 8, 7, 4, thick=2)
    line(cx, 3, 8, 7, 12, thick=2)


def g_download(cx):  # arrow into tray
    vline(cx, 8, 3, 9, thick=2)
    line(cx, 6, 7, 8, 9, thick=2)
    line(cx, 10, 7, 8, 9, thick=2)
    hline(cx, 4, 12, 12, thick=2)
    vline(cx, 4, 11, 12)
    vline(cx, 12, 11, 12)


def g_cancel(cx):  # X
    line(cx, 4, 4, 12, 12, thick=2)
    line(cx, 12, 4, 4, 12, thick=2)


def g_placeholder(cx):  # little home
    line(cx, 2, 8, 8, 3)
    line(cx, 8, 3, 14, 8)
    rect(cx, 4, 8, 12, 13)
    frect(cx, 7, 10, 9, 13)


def g_folder(cx):
    frect(cx, 2, 4, 6, 5)
    rect(cx, 2, 6, 13, 12)
    hline(cx, 2, 13, 6)


GLYPHS = [
    g_discover, g_games, g_emulators, g_tools, g_installed,
    g_search, g_sort, g_refresh,          # row 0
    g_star, g_cia, g_smdx, g_wifi0, g_wifi1, g_wifi2, g_wifi3, g_update,  # row 1
    g_back, g_download, g_cancel, g_placeholder, g_folder,  # row 2
]

# ---- paint -------------------------------------------------------------------

for i, fn in enumerate(GLYPHS):
    global cy_cell, cx_cell
    cx_cell = (i % COLS) * CELL
    cy_cell = (i // COLS) * CELL
    fn(i % COLS)

# ---- encode ------------------------------------------------------------------

rows = []
for y in range(H):
    row = bytearray()
    row.append(0)  # filter type 0
    for x in range(W):
        row += bytes(px[y * W + x])
    rows.append(bytes(row))
raw = b"".join(rows)


def chunk(tag, data):
    return (struct.pack(">I", len(data)) + tag + data
            + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF))


# color type 6 = RGBA8
ihdr = struct.pack(">IIBBBBB", W, H, 8, 6, 0, 0, 0)
png = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr)
       + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))

with open("romfs/gfx/icons.png", "wb") as fh:
    fh.write(png)

print("romfs/gfx/icons.png written (%d bytes, %d glyphs)" % (len(png), len(GLYPHS)))

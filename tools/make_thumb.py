#!/usr/bin/env python3
"""Write thumbs/lint.png or thumbs/chroma.png: the effect's tile on Open Field's install page, in the style of the others.

    python3 tools/make_thumb.py lint|chroma

Line art on a transparent background, 300 x 240 (5:4), dark lines for light mode (the install page inverts lightness
in dark mode), as Nexus's tile: for Lint, its spring tank, three springs between two rails, over its four sections' plates; for Chroma,
a prism splitting a beam into four rays. The accents are the OP-1 Field's four knob colours. Needs numpy.
"""
import os
import struct
import sys
import zlib

import numpy as np

W, H, SS = 300, 240, 4
INK = (26, 26, 26)
PAPER = (255, 255, 255)
KNOBS = [(61, 106, 155), (201, 138, 43), (138, 144, 153), (224, 80, 42)]   # blue, gold, grey, orange
EFFECT = sys.argv[1] if len(sys.argv) > 1 else ""
if EFFECT not in ("lint", "chroma"):
    sys.exit("usage: make_thumb.py lint|chroma")
OUT = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "thumbs", EFFECT + ".png")

ys, xs = np.mgrid[0:H * SS, 0:W * SS]
sx, sy = (xs + 0.5) / SS, (ys + 0.5) / SS
rgb = np.zeros((H, W, 3))
alpha = np.zeros((H, W))


def put(inside, colour):
    global rgb, alpha
    cov = inside.astype(np.float64).reshape(H, SS, W, SS).mean(axis=(1, 3))
    rgb = rgb * (1 - cov[..., None]) + np.array(colour) * cov[..., None]
    alpha = alpha * (1 - cov) + cov


def polygon(pts):
    pts = np.array(pts, dtype=np.float64)
    c = np.zeros(sx.shape, dtype=bool)
    for i in range(len(pts)):
        (xa, ya), (xb, yb) = pts[i], pts[(i + 1) % len(pts)]
        if ya == yb:
            continue
        cond = (ya > sy) != (yb > sy)
        c ^= cond & (sx < xa + (sy - ya) * (xb - xa) / (yb - ya))
    return c


def lines(pts, width, closed=False):
    m = np.zeros(sx.shape, dtype=bool)
    seq = list(pts) + ([pts[0]] if closed else [])
    for (xa, ya), (xb, yb) in zip(seq, seq[1:]):
        dx, dy = xb - xa, yb - ya
        L = dx * dx + dy * dy or 1e-9
        t = np.clip(((sx - xa) * dx + (sy - ya) * dy) / L, 0, 1)
        m |= (sx - xa - t * dx) ** 2 + (sy - ya - t * dy) ** 2 <= (width / 2) ** 2
    return m


def disc(cx, cy, r):
    return (sx - cx) ** 2 + (sy - cy) ** 2 <= r * r


LW = 6.0


def rounded(x0, y0, x1, y1, r):
    """A rounded rectangle's outline as points."""
    pts = []
    for cx, cy, a0 in ((x1 - r, y0 + r, -90), (x1 - r, y1 - r, 0), (x0 + r, y1 - r, 90), (x0 + r, y0 + r, 180)):
        for k in range(7):
            a = np.radians(a0 + 15 * k)
            pts.append((cx + r * np.cos(a), cy + r * np.sin(a)))
    return pts


def lint():
    # the tank: a box with two rails, three springs across it, and its four sections' plates beneath
    box = rounded(40, 40, 260, 172, 14)
    put(polygon(box), PAPER)
    put(lines(box, LW, closed=True), INK)
    put(lines([(70, 60), (70, 152)], LW), INK)
    put(lines([(230, 60), (230, 152)], LW), INK)
    for row, y in enumerate((74, 106, 138)):
        coil = [(70, y)]
        x = 82
        up = True
        while x < 218:
            coil.append((x, y - 9 if up else y + 9))
            up = not up
            x += 8
        coil.append((218, y))
        coil.append((230, y))
        put(lines([(70, y), (82, y)], 4.0), INK)
        put(lines(coil[1:], 3.6), KNOBS[3] if row == 1 else INK)
    for k in range(4):
        x = 70 + k * 53
        put(polygon(rounded(x - 4, 188, x + 38, 202, 5)), KNOBS[k])


def chroma():
    # a beam from the left into a prism, four rays out of it on the right
    apex, left, right = (138, 52), (88, 178), (188, 178)
    entry = (113, 115)
    put(lines([(24, 128), entry], LW), INK)
    exit_ = (166, 120)
    for k, end in enumerate([(276, 70), (282, 106), (282, 142), (276, 178)]):
        put(lines([exit_, end], 5.0), KNOBS[k])
    put(polygon([apex, right, left]), PAPER)
    put(lines([apex, right, left], LW, closed=True), INK)
    put(lines([entry, exit_], 4.0), INK)
    put(lines([(60, 204), (240, 204)], LW), INK)


lint() if EFFECT == "lint" else chroma()

a = np.clip(alpha, 0, 1)
col = np.where(a[..., None] > 0, rgb / np.maximum(a[..., None], 1e-6), 0)
img = np.dstack([np.clip(col, 0, 255), a * 255]).round().astype(np.uint8)
raw = b"".join(b"\x00" + img[y].tobytes() for y in range(H))
chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
os.makedirs(os.path.dirname(OUT), exist_ok=True)
with open(OUT, "wb") as f:
    f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))
print("wrote", OUT, os.path.getsize(OUT), "bytes")

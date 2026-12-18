#!/usr/bin/env python3
"""Generates the app icons in web/ (PNG without dependencies + SVG favicon).

Design: rounded blue square, white lightning bolt (electricity) and a
water drop. Run again after changing the shapes: python3 tools/make_icons.py
"""
import math
import os
import struct
import zlib

WEB = os.path.join(os.path.dirname(__file__), "..", "web")
BG = (47, 111, 222)
BG2 = (30, 78, 170)
WHITE = (255, 255, 255)
DROP = (44, 197, 173)

# shapes in a 0..1 square
BOLT = [(0.47, 0.16), (0.24, 0.55), (0.42, 0.55), (0.34, 0.84), (0.60, 0.42), (0.43, 0.42), (0.53, 0.16)]


def in_poly(x, y, poly):
    inside = False
    j = len(poly) - 1
    for i in range(len(poly)):
        xi, yi = poly[i]
        xj, yj = poly[j]
        if (yi > y) != (yj > y) and x < (xj - xi) * (y - yi) / (yj - yi) + xi:
            inside = not inside
        j = i
    return inside


DROP_C = (0.70, 0.64, 0.14)                    # round bottom: centre, radius
DROP_TOP = 0.28                                # tip


def in_drop(x, y):
    cx, cy, r = DROP_C
    if (x - cx) ** 2 + (y - cy) ** 2 <= r * r:
        return True
    d = cy - DROP_TOP                          # sides tangent to the circle
    y_t = DROP_TOP + (d * d - r * r) / d
    if DROP_TOP <= y <= y_t:
        return abs(x - cx) <= (y - DROP_TOP) * r / math.sqrt(d * d - r * r)
    return False


def in_round_rect(x, y, rad=0.22, full=False):
    if full:                                 # maskable icon: full bleed
        return True
    dx = max(rad - x, 0, x - (1 - rad))
    dy = max(rad - y, 0, y - (1 - rad))
    return dx * dx + dy * dy <= rad * rad


def pixel(x, y, full):
    if not in_round_rect(x, y, full=full):
        return None
    if in_drop(x, y):
        return DROP + (255,)
    if in_poly(x, y, BOLT):
        return WHITE + (255,)
    t = y
    return tuple(int(BG[k] * (1 - t) + BG2[k] * t) for k in range(3)) + (255,)


def render(size, full=False, ss=3):
    rows = []
    for py in range(size):
        row = bytearray([0])
        for px in range(size):
            acc = [0, 0, 0, 0]
            for sy in range(ss):
                for sx in range(ss):
                    x = (px + (sx + 0.5) / ss) / size
                    y = (py + (sy + 0.5) / ss) / size
                    if full:                 # keep the content inside the maskable safe zone
                        x, y = 0.5 + (x - 0.5) / 0.8, 0.5 + (y - 0.5) / 0.8
                        c = pixel(min(max(x, 0), 1), min(max(y, 0), 1), True)
                    else:
                        c = pixel(x, y, False)
                    if c:
                        for k in range(4):
                            acc[k] += c[k]
            n = ss * ss
            a = acc[3] / n
            row += bytes([int(acc[k] / max(1, acc[3] / 255)) if a else 0 for k in range(3)] + [int(a)])
        rows.append(bytes(row))
    raw = b"".join(rows)

    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)

    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def drop_path():
    cx, cy, r = (v * 100 for v in DROP_C)
    top = DROP_TOP * 100
    d = cy - top
    yt = top + (d * d - r * r) / d
    xt = (yt - top) * r / math.sqrt(d * d - r * r)
    return f"M{cx:.1f} {top:.1f} L{cx + xt:.1f} {yt:.1f} A{r:.1f} {r:.1f} 0 1 1 {cx - xt:.1f} {yt:.1f} Z"


def svg():
    pts = " ".join(f"{x * 100:.1f},{y * 100:.1f}" for x, y in BOLT)
    return f'''<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 100 100">
<defs><linearGradient id="g" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#2f6fde"/><stop offset="1" stop-color="#1e4eaa"/></linearGradient></defs>
<rect width="100" height="100" rx="22" fill="url(#g)"/>
<polygon points="{pts}" fill="#fff"/>
<path d="{drop_path()}" fill="#2cc5ad"/>
</svg>
'''


if __name__ == "__main__":
    for name, size, full in (("icon-192.png", 192, False), ("icon-512.png", 512, False),
                             ("icon-maskable.png", 512, True), ("apple-touch-icon.png", 180, True)):
        with open(os.path.join(WEB, name), "wb") as f:
            f.write(render(size, full, ss=2 if size > 200 else 3))
        print("wrote", name)
    with open(os.path.join(WEB, "icon.svg"), "w") as f:
        f.write(svg())
    print("wrote icon.svg")

# Draws the launcher icon (android/res/mipmap-*/ic_launcher.png): the airliner outline of the design
# map, yellow on the DOS-CAD blue, over a cyan runway. Plain Python, no libraries: python make_icon.py
import os
import struct
import zlib

# the outline of the stand ghost in cad.cpp (nose +x, half the wing in +y), mirrored for the other side
HALF = [(0.50, 0), (0.44, 0.045), (0.14, 0.05), (-0.06, 0.50), (-0.14, 0.50), (-0.04, 0.05), (-0.36, 0.04),
        (-0.46, 0.19), (-0.50, 0.19), (-0.47, 0)]
PLANE = HALF + [(x, -y) for x, y in reversed(HALF)]


def inside(px, py, poly):
    c = False
    j = len(poly) - 1
    for i in range(len(poly)):
        xi, yi = poly[i]
        xj, yj = poly[j]
        if (yi > py) != (yj > py) and px < (xj - xi) * (py - yi) / (yj - yi) + xi:
            c = not c
        j = i
    return c


def icon(n):
    blue, cyan, yel, dark = (0, 0, 168), (85, 255, 255), (255, 255, 85), (0, 0, 90)
    # the plane points up and a little right, nose at the top
    plane = [(0.5 + 0.40 * y, 0.5 - 0.40 * x) for x, y in PLANE]
    rows = []
    ss = 3   # samples per pixel side
    for py in range(n):
        row = bytearray([0])
        for px in range(n):
            acc = [0, 0, 0]
            for sy in range(ss):
                for sx in range(ss):
                    u = (px + (sx + 0.5) / ss) / n
                    v = (py + (sy + 0.5) / ss) / n
                    c = blue
                    if abs((u - 0.5) + (v - 0.5) * 0.0) < 0.11 and 0.04 < v < 0.96:   # the runway, top to bottom
                        c = dark
                        if abs(u - 0.5) > 0.095:
                            c = cyan
                        elif abs(u - 0.5) < 0.008 and int(v * 14) % 2 == 0:
                            c = cyan
                    if inside(u, v, plane):
                        c = yel
                    for k in range(3):
                        acc[k] += c[k]
            row += bytes(int(a / (ss * ss) + 0.5) for a in acc)
        rows.append(bytes(row))
    raw = b"".join(rows)

    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)

    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", n, n, 8, 2, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


here = os.path.dirname(os.path.abspath(__file__))
for name, size in [("mdpi", 48), ("hdpi", 72), ("xhdpi", 96), ("xxhdpi", 144), ("xxxhdpi", 192)]:
    d = os.path.join(here, "res", "mipmap-" + name)
    os.makedirs(d, exist_ok=True)
    with open(os.path.join(d, "ic_launcher.png"), "wb") as f:
        f.write(icon(size))
print("icons written")

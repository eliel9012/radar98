"""Gera RADAR98.ICO (32x32 e 16x16, 24 bits + máscara) sem bibliotecas externas: tela de radar com um avião."""
import math
import struct


def inside(poly, x, y):
    c = False
    for i in range(len(poly)):
        (x1, y1), (x2, y2) = poly[i], poly[i - 1]
        if (y1 > y) != (y2 > y) and x < (x2 - x1) * (y - y1) / (y2 - y1) + x1:
            c = not c
    return c


# avião apontando para nordeste, em coordenadas 0..1
PLANE = [(0, -7), (1, -4), (1, -1), (6, 2), (6, 3), (1, 1), (1, 4), (3, 6), (3, 7), (0, 6),
         (-3, 7), (-3, 6), (-1, 4), (-1, 1), (-6, 3), (-6, 2), (-1, -1), (-1, -4)]
ANG = math.radians(45)
PLANE = [(0.60 + (x * math.cos(ANG) - y * math.sin(ANG)) * 0.040,
          0.40 + (x * math.sin(ANG) + y * math.cos(ANG)) * 0.040) for x, y in PLANE]


def color(u, v, n):
    dx, dy = u - .5, v - .5
    r = math.hypot(dx, dy)
    if inside(PLANE, u, v):
        return (0xFF, 0xD8, 0x40)
    if r > .47:
        return (0x9A, 0xB4, 0xA8)                       # aro
    base = (0x0B, 0x2A, 0x22)
    ang = (math.degrees(math.atan2(dx, -dy)) + 360) % 360
    if 270 <= ang <= 360 and r < .46:                   # varredura
        k = (ang - 270) / 90
        base = tuple(int(b + (g - b) * k * .8) for b, g in zip(base, (0x2E, 0xC0, 0x7A)))
    width = 1.2 / n
    for ring in (.15, .30, .45):
        if abs(r - ring) < width:
            return (0x3C, 0xD0, 0x8A)
    if (abs(dx) < width * .6 or abs(dy) < width * .6) and n >= 32:
        return (0x2A, 0x8E, 0x62)
    return base


def render(n):
    s = 4
    px, mask = [], []
    for y in range(n):
        row, mrow = [], []
        for x in range(n):
            acc = [0, 0, 0]
            cover = 0
            for sy in range(s):
                for sx in range(s):
                    u = (x + (sx + .5) / s) / n
                    v = (y + (sy + .5) / s) / n
                    if (u - .5) ** 2 + (v - .5) ** 2 <= .25:
                        cover += 1
                        col = color(u, v, n)
                        for k in range(3):
                            acc[k] += col[k]
            if cover * 2 >= s * s:
                row.append(tuple(a // cover for a in acc))
                mrow.append(0)
            else:
                row.append((0, 0, 0))
                mrow.append(1)
        px.append(row)
        mask.append(mrow)
    return px, mask


def bitmap(n):
    px, mask = render(n)
    xor = b""
    for row in reversed(px):
        line = b"".join(bytes((b, g, r)) for r, g, b in row)
        xor += line + b"\0" * ((4 - len(line) % 4) % 4)
    andm = b""
    for mrow in reversed(mask):
        bits = 0
        line = b""
        for i, m in enumerate(mrow):
            bits = bits << 1 | m
            if i % 8 == 7:
                line += bytes([bits])
                bits = 0
        andm += line + b"\0" * ((4 - len(line) % 4) % 4)
    head = struct.pack("<IiiHHIIiiII", 40, n, n * 2, 1, 24, 0, len(xor) + len(andm), 0, 0, 0, 0)
    return head + xor + andm


imgs = [bitmap(32), bitmap(16)]
out = struct.pack("<HHH", 0, 1, len(imgs))
off = 6 + 16 * len(imgs)
for n, b in zip((32, 16), imgs):
    out += struct.pack("<BBBBHHII", n, n, 0, 0, 1, 24, len(b), off)
    off += len(b)
open("RADAR98.ICO", "wb").write(out + b"".join(imgs))

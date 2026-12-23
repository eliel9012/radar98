"""Gera RADAR98.ICO sem bibliotecas externas: tela de radar com varredura e um avião branco por cima.

48x48, 32x32 e 16x16, cada um em 256 e em 16 cores (o Windows 95 escolhe pela configuração do vídeo).
Cada pixel tem uma cor inteira, sem suavizar a borda, para ficar nítido sobre qualquer fundo."""
import math
import struct
import sys

SYS16 = [(0, 0, 0), (128, 0, 0), (0, 128, 0), (128, 128, 0), (0, 0, 128), (128, 0, 128), (0, 128, 128), (192, 192, 192),
         (128, 128, 128), (255, 0, 0), (0, 255, 0), (255, 255, 0), (0, 0, 255), (255, 0, 255), (0, 255, 255), (255, 255, 255)]
WHITE, SHADE, INK = (255, 255, 255), (192, 200, 212), (4, 16, 14)
RIM_HI, RIM_LO = (214, 226, 220), (104, 124, 116)
BACK, GRID, RING = (8, 44, 34), (20, 92, 66), (48, 168, 112)
SWEEP = (120, 232, 150)
HOT = (255, 144, 32)

# metade direita do avião apontando para cima; a outra metade é o espelho
HALF = [(0, -10), (1.1, -8.6), (1.5, -6.5), (1.5, -3.2), (9.2, 2.6), (9.2, 4.6), (1.5, 2.2), (1.2, 6.2), (4.2, 8.6), (4.2, 10), (0, 8.9)]
PLANE = HALF + [(-x, y) for x, y in reversed(HALF)]

# em 16x16 não sobra pixel para calcular: desenhado à mão (# avião, + sombra)
PLANE16 = ["................",
           "................",
           "............##..",
           "...........###..",
           "..........##+...",
           "...########+....",
           ".....#####+.....",
           ".......##+#.....",
           "......##+##.....",
           ".....##+.##.....",
           "..####+..##.....",
           "....##....#.....",
           ".....#....#.....",
           ".....#..........",
           "................",
           "................"]


def inside(poly, x, y):
    c = False
    for i in range(len(poly)):
        (x1, y1), (x2, y2) = poly[i], poly[i - 1]
        if (y1 > y) != (y2 > y) and x < (x2 - x1) * (y - y1) / (y2 - y1) + x1:
            c = not c
    return c


def plane(n):
    """mapa n x n: 0 nada, 1 avião, 2 sombra da asa de baixo"""
    if n == 16:
        return [[".#+".index(c) for c in row] for row in PLANE16]
    out = [[0] * n for _ in range(n)]
    k = n / 27.0
    for y in range(n):
        for x in range(n):
            u, v = (x + .5 - n * .53) / k, (y + .5 - n * .47) / k
            a, b = (u + v) * math.sqrt(.5), (v - u) * math.sqrt(.5)     # nariz para nordeste
            if inside(PLANE, a, b):
                out[y][x] = 2 if 0.1 < a < 1.5 or (a >= 1.5 and inside(PLANE, a, b + 1.1) is False) else 1
    return out


def render(n, colors):
    """linhas de (r, g, b) ou None onde é transparente"""
    c, R = n / 2, n / 2 - .1
    rim = 1.0 if n < 48 else 1.6
    pl = plane(n)
    rings = {16: (4.4,), 32: (5.2, 10.4), 48: (7.6, 15.2)}[n]
    out = []
    for y in range(n):
        row = []
        for x in range(n):
            dx, dy = x + .5 - c, y + .5 - c
            r = math.hypot(dx, dy)
            near = [pl[j][i] for j in range(y - 1, y + 2) for i in range(x - 1, x + 2) if 0 <= i < n and 0 <= j < n and (i == x or j == y)]
            if pl[y][x]:
                col = WHITE if pl[y][x] == 1 else SHADE
            elif any(near) and r <= R:
                col = INK
            elif r > R:
                col = None
            elif r > R - rim:
                col = RIM_HI if dx + dy < 0 else RIM_LO
            else:
                ang = (math.degrees(math.atan2(dx, -dy)) + 360) % 360
                k = (ang - 235) / 125 if ang >= 235 else 0              # varredura: clareia até o norte
                on_ring = any(abs(r - q) < .5 for q in rings)
                axis = n > 16 and (int(x) == n // 2 or int(y) == n // 2)
                if colors == 16:
                    lit = k > .66 or (k > .3 and (x + y) % 2)
                    col = SYS16[10] if on_ring and k > .3 else SYS16[2] if on_ring or lit or axis else INK
                else:
                    base = RING if on_ring else GRID if axis else BACK
                    col = tuple(int(p + (q - p) * k * .72) for p, q in zip(base, SWEEP))
                bx, by = n * .79, n * .62                               # um contato laranja no canto livre
                if n > 16 and math.hypot(x + .5 - bx, y + .5 - by) < n / 21:
                    col = HOT
            row.append(col)
        out.append(row)
    return out


def nearest16(c):
    named = {INK: 0, WHITE: 15, SHADE: 7, RIM_HI: 7, RIM_LO: 8, HOT: 11}
    return named.get(c, SYS16.index(c) if c in SYS16 else 0)


def bitmap(n, colors):
    px = render(n, colors)
    if colors == 16:
        pal, bits, index = SYS16, 4, nearest16
    else:
        pal = sorted({c for row in px for c in row if c} | {(0, 0, 0)})
        assert len(pal) <= 256, len(pal)
        bits, index = 8, pal.index
        pal = pal + [(0, 0, 0)] * (256 - len(pal))

    def rows(values, width):
        out = b""
        for row in reversed(values):
            acc = 0
            for v in row:
                acc = acc << width | v
            line = acc.to_bytes(n * width // 8, "big")
            out += line + b"\0" * (-len(line) % 4)
        return out
    xor = rows([[index(c) if c else 0 for c in row] for row in px], bits)
    mask = rows([[0 if c else 1 for c in row] for row in px], 1)
    head = struct.pack("<IiiHHIIiiII", 40, n, n * 2, 1, bits, 0, len(xor) + len(mask), 0, 0, 0 if bits == 8 else 16, 0)
    return n, colors, bits, head + b"".join(bytes((b, g, r, 0)) for r, g, b in pal) + xor + mask


if __name__ == "__main__":
    images = [bitmap(n, c) for c in (16, 256) for n in (32, 16, 48)]
    out, off = struct.pack("<HHH", 0, 1, len(images)), 6 + 16 * len(images)
    for n, c, bits, data in images:
        out += struct.pack("<BBBBHHII", n, n, c & 255, 0, 1, bits, len(data), off)
        off += len(data)
    open(sys.argv[1] if len(sys.argv) > 1 else "RADAR98.ICO", "wb").write(out + b"".join(d[3] for d in images))

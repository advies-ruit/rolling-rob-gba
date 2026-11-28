#!/usr/bin/env python3
"""The title screen's logo: "ROLLING ROB" as 4bpp BG tiles for the title
screen in src/main.c (the SNES port's tools/logo.py, there 2bpp).

    python3 -I tools/logo.py [OUT_DIR]

The text is drawn with Arial Black (macOS) by tools/logo.swift at 4x, then
squeezed, slanted and sampled down to 240 x 40 pixels: colour 1 outline and
shadow, then per tile row r the fill (2 + 2r) and a highlight along the top
edges (3 + 2r), so the fill runs from yellow to orange in steps of 8 pixels,
all in one palette. Writes:
  logo.bin     4bpp tiles (map entries count from 1; main.c adds the base)
  logomap.bin  5 rows of 32 map words (palette LOGO_PAL)
  logopal.bin  that palette
"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, '..', 'gfx')
W, H = 240, 40          # 30 x 5 tiles
LOGO_PAL = 14           # BG palette
BOX = (6, 5, 230, 31)   # where the glyphs go (x0, y0, x1, y1), before the slant
SLANT = 0.22            # pixels to the right per pixel up
RW, RH = 1400, 200      # render size (4x of the text before the squeeze)


def render():
    raw = subprocess.run(['swift', os.path.join(HERE, 'logo.swift'), 'Arial Black', '150', str(RW), str(RH),
                          'ROLLING ROB'], check=True, capture_output=True).stdout
    assert len(raw) == RW * RH
    return raw


def main():
    m = render()
    ys = [y for y in range(RH) if any(m[y * RW + x] > 127 for x in range(0, RW, 2))]
    xs = [x for x in range(RW) if any(m[y * RW + x] > 127 for y in range(ys[0], ys[-1] + 1, 2))]
    bx0, bx1, by0, by1 = xs[0], xs[-1] + 1, ys[0], ys[-1] + 1
    x0, y0, x1, y1 = BOX
    fill = [[0] * W for _ in range(H)]
    for y in range(H):
        for x in range(W):
            n = 0
            for v in range(4):
                for u in range(4):
                    py, px = y + (v + 0.5) / 4, x + (u + 0.5) / 4
                    px -= SLANT * (y1 - py)
                    sx = bx0 + (px - x0) / (x1 - x0) * (bx1 - bx0)
                    sy = by0 + (py - y0) / (y1 - y0) * (by1 - by0)
                    if bx0 <= sx < bx1 and by0 <= sy < by1 and m[int(sy) * RW + int(sx)] > 127:
                        n += 1
            fill[y][x] = n >= 8

    def at(g, x, y):
        return 0 <= x < W and 0 <= y < H and g[y][x]
    # outline: 2 pixels around the fill (rounded), shadow: the fill moved
    # 2 down and 2 right, outlined too
    pix = [[0] * W for _ in range(H)]
    for y in range(H):
        for x in range(W):
            if fill[y][x]:
                up = at(fill, x, y - 1) and at(fill, x, y - 2)
                pix[y][x] = 2 if up else 3
                continue
            near = any(at(fill, x + dx, y + dy) for dx in (-2, -1, 0, 1, 2) for dy in (-2, -1, 0, 1, 2)
                       if dx * dx + dy * dy <= 5)
            shadow = any(at(fill, x - 2 + dx, y - 3 + dy) for dx in (-2, -1, 0, 1, 2) for dy in (-2, -1, 0, 1, 2)
                         if dx * dx + dy * dy <= 5)
            if near or shadow:
                pix[y][x] = 1
    # 4bpp, one palette (LOGO_PAL): per tile row r the fill is colour
    # 2 + 2r and the highlight 3 + 2r, so the gradient runs down the rows
    tiles, seen, words = [], {bytes(32): 0}, []
    for ty in range(H // 8):
        row = []
        for tx in range(W // 8):
            b = bytearray(32)
            for y in range(8):
                for x in range(8):
                    v = pix[ty * 8 + y][tx * 8 + x]
                    c = 0 if v == 0 else 1 if v == 1 else (2 if v == 2 else 3) + 2 * ty
                    b[y * 4 + x // 2] |= c << (4 * (x & 1))
            b = bytes(b)
            if b not in seen:
                seen[b] = len(tiles) + 1
                tiles.append(b)
            row.append(seen[b] | (LOGO_PAL << 12) if seen[b] else 0)
        words += row + [0, 0]

    def c555(r, g, b):
        return (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10)
    pal = [0, c555(40, 16, 56)]
    top, bot = (255, 236, 72), (248, 88, 24)
    for r in range(5):
        k = r / 4
        f = tuple(int(top[i] + (bot[i] - top[i]) * k) for i in range(3))
        hi = tuple(min(255, int(v + (255 - v) * 0.6)) for v in f)
        pal += [c555(*f), c555(*hi)]
    pal += [0] * (16 - len(pal))
    os.makedirs(OUT, exist_ok=True)
    open(os.path.join(OUT, 'logo.bin'), 'wb').write(b''.join(tiles))
    open(os.path.join(OUT, 'logomap.bin'), 'wb').write(b''.join(w.to_bytes(2, 'little') for w in words))
    open(os.path.join(OUT, 'logopal.bin'), 'wb').write(b''.join(w.to_bytes(2, 'little') for w in pal))
    print(f'logo: {len(tiles)} tiles')
    if '--preview' in sys.argv:
        cols = {0: '.', 1: '#', 2: 'o', 3: '+'}
        for y in range(H):
            print(''.join(cols[v] for v in pix[y]))


if __name__ == '__main__':
    main()

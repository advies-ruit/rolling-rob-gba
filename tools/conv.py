#!/usr/bin/env python3
"""Converts the Rolling Rob art (the art/ folder of the rolling-rob repo) to GBA data,
at 1 pixel = 5 world units (the SNES port's tools/conv.py used 4).

    python3 -I tools/conv.py [ART_DIR]

Pure Python plus ffmpeg (decoding and scaling). Writes gfx/*.bin and
src/assets.s (the files as labelled .incbin data) and src/assets.h:
  sky-N     sky picture per theme: tiles (4bpp), 64x32 map, 8 palettes
  tex-N     ground texture: 16 tiles, 1 palette (12 colours + 3 surface)
  mon-N     the theme's monster: 4 OBJ tiles + palette
  obj       the other sprites (OBJ tiles from 0, see OBJ_* in assets.h)
  objpal    OBJ palettes 0..7 (palette 1, the monster, per level)
  font      8x8 font, 96 characters, 4bpp (colour 1 text, 2 shadow)
  logo      title logo tiles + 5x32 map words (tools/logo.py)
"""
import os, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, '..')
ART = sys.argv[1] if len(sys.argv) > 1 else os.path.join(
    ROOT, '..', 'rolling-rob', 'art')
OUT = os.path.join(ROOT, 'gfx')
os.makedirs(OUT, exist_ok=True)

SKY_W, SKY_H = 256, 160      # picture rows 12..31 of the 32-row map
SKY_PAL0, SKY_NPAL = 4, 8    # BG palettes 4..11
TEX_PAL = 12


def decode(path, w, h, vf_extra=''):
    vf = f'scale={w}:{h}:flags=lanczos' + (',' + vf_extra if vf_extra else '')
    raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', path, '-vf', vf, '-frames:v', '1',
                          '-f', 'rawvideo', '-pix_fmt', 'rgba', '-'],
                         check=True, capture_output=True).stdout
    assert len(raw) == w * h * 4, (path, len(raw))
    return [[tuple(raw[(y * w + x) * 4:(y * w + x) * 4 + 4]) for x in range(w)] for y in range(h)]


def to555(c):
    r, g, b = c[:3]
    return (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10)


def median_cut(colors, n):
    boxes = [colors]
    while len(boxes) < n:
        best = None
        for i, b in enumerate(boxes):
            if len(b) < 2:
                continue
            rng = [max(c[k] for c in b) - min(c[k] for c in b) for k in range(3)]
            score = max(rng) * len(b) ** 0.5
            if best is None or score > best[0]:
                best = (score, i, rng.index(max(rng)))
        if best is None or best[0] == 0:
            break
        _, i, k = best
        b = sorted(boxes.pop(i), key=lambda c: c[k])
        m = len(b) // 2
        boxes += [b[:m], b[m:]]
    return [tuple(sum(c[k] for c in b) // len(b) for k in range(3)) for b in boxes if b]


def nearest(pal, c):
    best, bi = None, 0
    for i, p in enumerate(pal):
        d = (p[0] - c[0]) ** 2 * 3 + (p[1] - c[1]) ** 2 * 4 + (p[2] - c[2]) ** 2 * 2
        if best is None or d < best:
            best, bi = d, i
    return bi


def tile4(idx):
    """8 rows of 8 colour indices -> 32 bytes GBA 4bpp (low nibble = left)."""
    out = bytearray(32)
    for y in range(8):
        for x in range(8):
            out[y * 4 + x // 2] |= (idx[y][x] & 15) << (4 * (x & 1))
    return bytes(out)


def palbytes(pal, n=16, first=0):
    """first colour (0 = transparent) then pal, padded to n."""
    cols = [first] + [to555(c) for c in pal]
    cols += [0] * (n - len(cols))
    return b''.join(c.to_bytes(2, 'little') for c in cols[:n])


def kmeans(points, k, iters=12):
    pts = sorted(points)
    cent = [pts[int((i + 0.5) * len(pts) / k)] for i in range(k)]
    for _ in range(iters):
        groups = [[] for _ in range(k)]
        for p in points:
            j = min(range(k), key=lambda j: sum((p[t] - cent[j][t]) ** 2 for t in range(3)))
            groups[j].append(p)
        cent = [tuple(sum(p[t] for p in g) / len(g) for t in range(3)) if g else cent[j]
                for j, g in enumerate(groups)]
    return cent


def write(name, data):
    open(os.path.join(OUT, name + '.bin'), 'wb').write(data)


def convert_sky(n):
    """SKY_W x SKY_H picture, SKY_NPAL palettes of 15 colours, deduplicated
    tiles, 64x32 map: rows 0..11 a flat sky (the picture's top colour), then
    the picture; the right half mirrored."""
    px = decode(os.path.join(ART, f'bg-{n}.jpg'), SKY_W, SKY_H)
    tw, th = SKY_W // 8, SKY_H // 8
    tiles = [[[px[ty * 8 + y][tx * 8 + x][:3] for x in range(8)] for y in range(8)]
             for ty in range(th) for tx in range(tw)]
    means = [tuple(sum(c[k] for row in t for c in row) / 64 for k in range(3)) for t in tiles]
    cent = kmeans(means, SKY_NPAL)
    assign = [min(range(SKY_NPAL), key=lambda j: sum((m[t] - cent[j][t]) ** 2 for t in range(3))) for m in means]
    pals = []
    for j in range(SKY_NPAL):
        cols = [c for t, a in zip(tiles, assign) if a == j for row in t for c in row]
        p = median_cut(cols, 15) if cols else [(0, 0, 0)]
        pals.append([tuple(v & 0xF8 for v in c) for c in p])
    cache = {}

    def idx(j, c):
        if (j, c) not in cache:
            cache[(j, c)] = nearest(pals[j], c)
        return cache[(j, c)]
    data, seen, tmap = [bytes(32)], {bytes(32): 0}, []
    for t in tiles:
        best = None
        for j in range(SKY_NPAL):
            err = 0
            for row in t:
                for c in row:
                    p = pals[j][idx(j, c)]
                    err += sum((p[k] - c[k]) ** 2 for k in range(3))
            if best is None or err < best[0]:
                best = (err, j)
        j = best[1]
        d = tile4([[idx(j, c) + 1 for c in row] for row in t])
        if d not in seen:
            seen[d] = len(data)
            data.append(d)
        tmap.append(seen[d] | ((SKY_PAL0 + j) << 12))
    top = px[0][SKY_W // 2][:3]
    j = assign[tw // 2]
    flat = tile4([[idx(j, top) + 1] * 8 for _ in range(8)])
    if flat not in seen:
        seen[flat] = len(data)
        data.append(flat)
    flatword = seen[flat] | ((SKY_PAL0 + j) << 12)
    pad = 32 - th
    words = []
    for r in range(32):
        row = [flatword if r < pad else tmap[(r - pad) * tw + c] for c in range(32)]
        words += row + [x ^ 0x0400 for x in reversed(row)]
    left = [words[r * 64 + c] for r in range(32) for c in range(32)]
    right = [words[r * 64 + 32 + c] for r in range(32) for c in range(32)]
    assert len(data) <= 896, len(data)
    write(f'sky-{n}', b''.join(data))
    write(f'skymap-{n}', b''.join(x.to_bytes(2, 'little') for x in left + right))
    write(f'skypal-{n}', b''.join(palbytes(p) for p in pals))
    return len(data)


LEVEL_GROUND = [0x8B7355, 0xD2691E, 0xE0E0E0, 0x654321, 0x556B2F, 0x4a4a4a, 0xDDA0DD, 0x2F2F4F, 0x4d0000, 0xFF69B4]
GRASS = [0x4CAF50, 0xE8C070, 0xFFFFFF, 0xFF6A00, 0x2E8B2E, 0x9090B0, 0xFF8AC8, 0x00E5FF, 0xFF2020, 0xFFD700]


def rgb(h):
    return ((h >> 16) & 255, (h >> 8) & 255, h & 255)


def mix(a, b, t):
    return tuple(int(a[k] + (b[k] - a[k]) * t) for k in range(3))


def convert_tex(n):
    """Ground: 32x32 texture (16 tiles, colours 1..12) and 3 surface colours
    13..15 (top to bottom)."""
    px = decode(os.path.join(ART, f'tex-{n}.jpg'), 32, 32)
    g = rgb(LEVEL_GROUND[n])
    cols = [mix(p[:3], g, 0.35) for row in px for p in row]
    pal = [tuple(v & 0xF8 for v in c) for c in median_cut(cols, 12)]
    while len(pal) < 12:
        pal.append(pal[-1])
    top = rgb(GRASS[n])
    pal += [mix(top, (255, 255, 255), 0.25), top, mix(top, (0, 0, 0), 0.35)]
    pal = [tuple(v & 0xF8 for v in c) for c in pal]
    cache, tiles = {}, []
    for ty in range(4):
        for tx in range(4):
            t = []
            for y in range(8):
                row = []
                for x in range(8):
                    c = mix(px[ty * 8 + y][tx * 8 + x][:3], g, 0.35)
                    if c not in cache:
                        cache[c] = nearest(pal[:12], c) + 1
                    row.append(cache[c])
                t.append(row)
            tiles.append(tile4(t))
    write(f'tex-{n}', b''.join(tiles))
    write(f'texpal-{n}', palbytes(pal))


# ---------------- sprites ----------------

def blank(w, h=None):
    return [[(0, 0, 0, 0)] * w for _ in range(h or w)]


def place(src, w, h, size, rotate_deg=None):
    """`src` scaled to size x size, centred in a w x h frame."""
    vf = f'rotate={rotate_deg}*PI/180:c=none' if rotate_deg is not None else ''
    px = decode(src, size, size, vf)
    fr = blank(w, h)
    ox, oy = (w - size) // 2, (h - size) // 2
    for y in range(size):
        for x in range(size):
            fr[y + oy][x + ox] = px[y][x]
    return fr


def circle(w, r, col, edge=None):
    fr = blank(w)
    c = w / 2
    for y in range(w):
        for x in range(w):
            d = ((x + .5 - c) ** 2 + (y + .5 - c) ** 2) ** .5
            if d <= r:
                v = col(d / r) if callable(col) else col
                if edge and d > r - 1.2:
                    v = edge
                fr[y][x] = v + (255,)
    return fr


def quantize(frames, n=15):
    cols = [p[:3] for fr in frames for row in fr for p in row if p[3] >= 128]
    pal = [tuple(v & 0xF8 for v in c) for c in median_cut(cols, n)] if cols else [(0, 0, 0)]
    return pal


def tiles_of(fr, pal, cache=None):
    """frame (w x h, multiples of 8) -> 4bpp tiles in 1D OBJ order."""
    cache = {} if cache is None else cache
    h, w = len(fr), len(fr[0])
    out = []
    for ty in range(h // 8):
        for tx in range(w // 8):
            t = []
            for y in range(8):
                row = []
                for x in range(8):
                    p = fr[ty * 8 + y][tx * 8 + x]
                    if p[3] < 128:
                        row.append(0)
                    else:
                        key = (id(pal), p[:3])
                        if key not in cache:
                            cache[key] = nearest(pal, p[:3]) + 1
                        row.append(cache[key])
                t.append(row)
            out.append(tile4(t))
    return out


def checkpoint(active):
    """16 x 32: a grey pole 20 px high (100 world) with the flag at the top,
    grey foot; red, green when reached (drawCheckpoints)."""
    flag = (0, 220, 0) if active else (230, 0, 0)
    fr = blank(16, 32)
    for y in range(20):
        fr[y][2] = (200, 200, 200, 255)
    for y in range(1, 8):
        for x in range(3, 3 + (8 - abs(y - 4) * 2)):
            fr[y][x] = flag + (255,)
    for x in range(0, 7):
        fr[19][x] = (90, 90, 90, 255)
    return fr


GOLD = (255, 215, 0)
MINI = {'F': ['###', '#..', '##.', '#..', '#..'], 'I': ['###', '.#.', '.#.', '.#.', '###'],
        'N': ['#.#', '###', '###', '###', '#.#'], 'S': ['###', '#..', '###', '..#', '###'],
        'H': ['#.#', '#.#', '###', '#.#', '#.#']}


def finish_label():
    """drawFinishLine's label: gold FINISH (3x5 letters), a dark shadow."""
    fr = blank(32, 8)
    for i, ch in enumerate('FINISH'):
        for y, row in enumerate(MINI[ch]):
            for x, c in enumerate(row):
                if c == '#':
                    px = 1 + i * 4 + x
                    if fr[y + 2][px + 1][3] == 0:
                        fr[y + 2][px + 1] = (40, 30, 0, 255)
                    fr[y + 1][px] = GOLD + (255,)
    return fr


def finish_dash():
    """8 x 16 of the dashed gold line (dashes 2 of every 4 px at x 3) over a
    faint glow column."""
    fr = blank(8, 16)
    for y in range(16):
        if y % 4 < 2:
            fr[y][3] = GOLD + (255,)
        elif y % 2:
            fr[y][3] = (150, 125, 30, 255)
        if y % 2 == 0:
            fr[y][2] = fr[y][4] = (150, 125, 30, 255)
    return fr


CONF = [(255, 60, 60), (255, 200, 0), (60, 220, 60), (60, 160, 255), (220, 80, 255), (255, 255, 255)]


def sprites():
    """All sprites but the monster. Returns (tile bytes, palettes, layout)."""
    sheet, lay, pals = [], {}, [None] * 8
    cache = {}

    def add(name, frames, pal_i, pal=None):
        pal = pal or quantize(frames)
        if pals[pal_i] is None:
            pals[pal_i] = pal
        lay[name] = len(sheet)
        for fr in frames:
            sheet.extend(tiles_of(fr, pals[pal_i], cache))
    add('ROB', [place(os.path.join(ART, 'rob.png'), 16, 16, 13)], 0)
    mine = place(os.path.join(ART, 'mine.png'), 16, 16, 10)
    fire = [circle(8, 3.6, lambda t: mix((255, 255, 120), (255, 80, 0), t), (200, 30, 0)),
            circle(8, 2.8, lambda t: mix((255, 240, 160), (255, 120, 0), t), (220, 50, 0))]
    mf = quantize([mine] + fire)
    add('MINE', [mine], 2, mf)
    add('FIRE', fire, 2, mf)
    add('UFO', [place(os.path.join(ART, 'ufo.png'), 16, 16, 13)], 3)
    add('BOSS', [place(os.path.join(ART, 'boss.png'), 32, 32, 26)], 4)
    fl = [checkpoint(False), checkpoint(True), finish_label(), finish_dash()]
    flp = quantize(fl)
    add('CP', fl[:2], 5, flp)
    add('FINISH', [fl[2]], 5, flp)
    add('DASH', [fl[3]], 5, flp)
    ex = [circle(16, r, lambda t: mix((255, 255, 200), (255, 69, 0), t)) for r in (5.2, 4, 2.8, 1.6)]
    add('EXPL', ex, 6)
    conf = []
    for c in CONF[:4]:
        fr = blank(8)
        for y in range(3, 6):
            for x in range(2, 7):
                fr[y][x] = c + (255,)
        conf.append(fr)
    fw = []
    for c in CONF:
        for r in (1.4, 0.8):
            fr = blank(8)
            for y in range(8):
                for x in range(8):
                    if (x - 3.5) ** 2 + (y - 3.5) ** 2 <= r * r + 0.5:
                        fr[y][x] = c + (255,)
            fw.append(fr)
    cfp = quantize(conf + fw)
    add('CONF', conf, 7, cfp)
    add('FW', fw, 7, cfp)
    return b''.join(sheet), pals, lay


def font():
    """PVSnesLib's 8x8 font (96 chars): colour 1 the letter, 2 a shadow down
    and to the right."""
    fpx = decode(os.path.join(ROOT, 'assets', 'pvsneslibfont.bmp'), 768, 8)
    out = []
    for ch in range(96):
        on = [[fpx[y][ch * 8 + x][1] > 128 for x in range(8)] for y in range(8)]
        t = []
        for y in range(8):
            row = []
            for x in range(8):
                if on[y][x]:
                    row.append(1)
                elif (y > 0 and x > 0 and on[y - 1][x - 1]) or (x > 0 and on[y][x - 1]) or (y > 0 and on[y - 1][x]):
                    row.append(2)
                else:
                    row.append(0)
            t.append(row)
        out.append(tile4(t))
    return b''.join(out)


def main():
    files = []
    for n in range(10):
        k = convert_sky(n)
        convert_tex(n)
        mon = place(os.path.join(ART, f'enemy-{n}.png'), 16, 16, 13)
        pal = quantize([mon])
        write(f'mon-{n}', b''.join(tiles_of(mon, pal)))
        write(f'monpal-{n}', palbytes(pal))
        files += [f'sky-{n}', f'skymap-{n}', f'skypal-{n}', f'tex-{n}', f'texpal-{n}', f'mon-{n}', f'monpal-{n}']
        print(f'level {n}: sky {k} tiles')
    sheet, pals, lay = sprites()
    write('obj', sheet)
    write('objpal', b''.join(palbytes(p) if p else bytes(32) for p in pals))
    write('font', font())
    subprocess.run([sys.executable, '-I', os.path.join(HERE, 'logo.py'), OUT], check=True)
    files += ['obj', 'objpal', 'font', 'logo', 'logomap', 'logopal']
    s = ['@ generated by tools/conv.py', '    .section .rodata', '    .align 2']
    h = ['/* generated by tools/conv.py */', '#ifndef ASSETS_H', '#define ASSETS_H', '#include "gba.h"']
    for f in files:
        lab = f.replace('-', '_')
        s += [f'    .global {lab}, {lab}_end', '    .align 2', f'{lab}:', f'    .incbin "gfx/{f}.bin"', f'{lab}_end:']
        h.append(f'extern const u8 {lab}[], {lab}_end[];')
    s += ['    .align 2', '    .global lv_assets', 'lv_assets:']
    for n in range(10):
        s.append(f'    .word sky_{n}, sky_{n}_end, skymap_{n}, skypal_{n}, tex_{n}, texpal_{n}, mon_{n}, monpal_{n}')
    h.append('typedef struct { const u8 *sky, *sky_end, *skymap, *skypal, *tex, *texpal, *mon, *monpal; } lv_assets_t;')
    h.append('extern const lv_assets_t lv_assets[10];')
    h.append('/* OBJ tile numbers (32-byte units from 0x06010000); the monster goes at OBJ_MON */')
    h.append(f'#define OBJ_MON {len(sheet) // 32}')
    for k, v in lay.items():
        h.append(f'#define OBJ_{k} {v}')
    h.append('#endif')
    open(os.path.join(ROOT, 'src', 'assets.s'), 'w').write('\n'.join(s) + '\n')
    open(os.path.join(ROOT, 'src', 'assets.h'), 'w').write('\n'.join(h) + '\n')
    print(f'obj {len(sheet) // 32} tiles', lay)


if __name__ == '__main__':
    main()

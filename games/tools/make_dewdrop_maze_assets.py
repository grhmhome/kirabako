#!/usr/bin/env python3
"""Builds the assets of the Dewdrop Maze example cartridge (original mazes and art, made here):
  assets/maze1.txt .. maze3.txt   mazes as text (see the legend below), checked: symmetric, connected, no dead ends
  assets/sprites.png              8x8 sprite sheet, indexed PNG: slots 0..4, slot 5 transparent
  icon.png                        16x16 library icon
Maze legend: '#' hedge, '.' dewdrop, 'o' lantern, ' ' open path, 'T' tunnel (no dew; moths slow down),
             '-' nest door, 'n' nest, 'P' firefly start.
Run: python3 games/tools/make_dewdrop_maze_assets.py"""
import os, struct, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
CART = os.path.join(HERE, '..', 'cartridges', 'dewdrop-maze')
W, H = 28, 26

def build(segs, lanterns, start, nest=(10, 10)):
    """Carve corridors (left half; mirrored), then the nest, lanterns, tunnels and the start."""
    g = [['#'] * W for _ in range(H)]
    def put(x, y, c):
        g[y][x] = c
        g[y][W - 1 - x] = c
    for s in segs:
        if s[0] == 'H':
            _, y, x0, x1 = s
            for x in range(x0, x1 + 1): put(x, y, '.')
        else:
            _, x, y0, y1 = s
            for y in range(y0, y1 + 1): put(x, y, '.')
    top, x0 = nest
    for x in range(x0, 14):
        put(x, top, '#'); put(x, top + 3, '#')
    put(13, top, '-')
    for y in (top + 1, top + 2):
        put(x0, y, '#')
        for x in range(x0 + 1, 14): put(x, y, 'n')
    for y in range(top - 1, top + 5):          # the ring around the nest has no dewdrops
        for x in range(x0 - 1, 14):
            if g[y][x] == '.': put(x, y, ' ')
    for x, y in lanterns: put(x, y, 'o')
    for y in range(H):                          # tunnels on rows that reach the edge
        if g[y][0] != '#':
            for x in range(0, 6):
                if g[y][x] == '.': put(x, y, 'T')
    sx, sy = start
    g[sy][sx] = 'P'
    return [''.join(r) for r in g]

def check(rows):
    passable = lambda c: c != '#'
    def nb(x, y):
        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            ny = y + dy
            if 0 <= ny < H: yield (x + dx) % W, ny
    cells = [(x, y) for y in range(H) for x in range(W) if passable(rows[y][x]) and rows[y][x] not in 'n-']
    for x, y in cells:
        n = sum(1 for a, b in nb(x, y) if passable(rows[b][a]) and rows[b][a] not in 'n-')
        assert n >= 2, 'dead end at %d,%d' % (x, y)
    seen, st = {cells[0]}, [cells[0]]
    while st:
        x, y = st.pop()
        for a, b in nb(x, y):
            if passable(rows[b][a]) and rows[b][a] not in 'n-' and (a, b) not in seen:
                seen.add((a, b)); st.append((a, b))
    assert len(seen) == len(cells), 'maze not connected'
    for r in rows: assert r[:14] == r[14:][::-1].replace('P', '.') or 'P' in r, 'not symmetric'

MAZES = [
    # 1: Lantern Court
    ([('H', 1, 1, 13), ('H', 3, 3, 5), ('V', 5, 1, 3), ('H', 3, 8, 11), ('H', 6, 1, 13), ('H', 9, 3, 13), ('H', 11, 0, 3),
      ('H', 11, 3, 9), ('H', 14, 9, 13), ('H', 14, 1, 3), ('H', 16, 3, 9), ('H', 18, 1, 13), ('H', 21, 1, 3), ('H', 21, 6, 13),
      ('H', 24, 1, 13), ('V', 1, 1, 6), ('V', 3, 1, 24), ('V', 8, 1, 3), ('V', 11, 1, 3), ('V', 6, 6, 9), ('V', 9, 9, 18),
      ('V', 1, 14, 18), ('V', 6, 18, 21), ('V', 1, 21, 24), ('V', 11, 21, 24), ('V', 11, 6, 9)],
     [(1, 4), (1, 23)], (13, 18)),
    # 2: Pond Path
    ([('H', 1, 1, 6), ('H', 1, 10, 13), ('H', 3, 6, 10), ('H', 5, 1, 13), ('H', 8, 1, 4), ('H', 8, 7, 9), ('H', 9, 9, 13),
      ('H', 11, 0, 9), ('H', 14, 9, 13), ('H', 14, 4, 9), ('H', 17, 1, 13), ('H', 20, 1, 4), ('H', 20, 7, 10), ('H', 22, 10, 13),
      ('H', 24, 1, 13), ('H', 20, 4, 7), ('V', 1, 1, 8), ('V', 1, 17, 24), ('V', 4, 5, 8), ('V', 4, 14, 17), ('V', 6, 1, 3),
      ('V', 10, 1, 3), ('V', 7, 5, 24), ('V', 9, 8, 14), ('V', 10, 17, 22), ('V', 13, 5, 9), ('V', 4, 20, 24)],
     [(1, 3), (1, 22)], (13, 17)),
    # 3: Moss Steps
    ([('H', 1, 1, 13), ('V', 1, 1, 4), ('H', 4, 1, 7), ('V', 7, 1, 7), ('H', 7, 7, 13), ('V', 4, 4, 9), ('H', 9, 4, 13),
      ('V', 11, 1, 4), ('H', 4, 11, 13), ('H', 11, 0, 9), ('V', 9, 9, 16), ('V', 4, 9, 16), ('H', 14, 4, 13), ('H', 16, 1, 9),
      ('V', 1, 16, 24), ('V', 6, 16, 21), ('H', 19, 6, 13), ('H', 21, 1, 6), ('V', 9, 16, 24), ('H', 24, 1, 13),
      ('V', 11, 19, 24), ('H', 21, 9, 11)],
     [(1, 3), (1, 22)], (13, 19)),
]

# ---------------------------------------------------------------- sprites (8x8, 16 per row)
def hedge(mask):
    """mask bit set = that neighbour is hedge too (N=1, E=2, S=4, W=8). Edges facing the path get a light
    rim; outer corners are rounded; a few leaves speckle the middle."""
    n, e, s, w = mask & 1, mask & 2, mask & 4, mask & 8
    t = [['1'] * 8 for _ in range(8)]
    for i in range(8):
        if not n: t[0][i] = '2'
        if not s: t[7][i] = '2'
        if not w: t[i][0] = '2'
        if not e: t[i][7] = '2'
    for (cy, cx, a, b) in ((0, 0, n, w), (0, 7, n, e), (7, 0, s, w), (7, 7, s, e)):
        if not a and not b:
            t[cy][cx] = '.'
            t[cy][1 if cx == 0 else 6] = '2'
            t[1 if cy == 0 else 6][cx] = '2'
    for (y, x) in ((2, 3), (4, 5), (5, 2)):
        t[y][x] = '2'
    return [''.join(r) for r in t]

S = {k: hedge(k) for k in range(16)}
S[16] = ["........", "........", "........", "...3....", "..343...", "...3....", "........", "........"]   # dewdrop
S[17] = ["...00...", "..0440..", ".043340.", ".034430.", ".043340.", ".034430.", "..0440..", "...00..."]   # lantern a
S[18] = ["...00...", "..0330..", ".034430.", ".043340.", ".034430.", ".043340.", "..0330..", "...00..."]   # lantern b
S[19] = ["..4.4...", ".43434..", "..434...", ".43434..", "..4.4...", "...2....", "..22....", "...2...."]   # bonus flower
S[20] = ["........", "........", "........", "33333333", "33333333", "........", "........", "........"]   # nest door
S[21] = ["..2..2..", ".242242.", ".244442.", "..3333..", ".334433.", "..3443..", "...33...", "........"]   # firefly a
S[22] = ["........", "22.22.22", "24434442", ".3333...", ".334433.", "..3443..", "...33...", "........"]   # firefly b
# four moths (two frames each): Dusk, Sneak, Wobble, Fuzz — told apart by their wing marks
def moth(mark_a, mark_b):
    a = ["4......4", "44.44.44", "4" + mark_a + "4", "44444444", ".444444.", "..4..4..", ".4....4.", "........"]
    b = ["........", "4......4", "44.44.44", "4" + mark_b + "4", "44444444", ".4.44.4.", "4......4", "........"]
    return a, b
for i, (ma, mb) in enumerate((("2244422", "2244422"), ("2424242", "2424242"), ("4224224", "4224224"), ("2222222", "2222222"))):
    a, b = moth(ma[:6], mb[:6])
    S[32 + i * 2], S[33 + i * 2] = a, b
S[40] = ["2......2", "22.22.22", "2.2..2.2", "22222222", ".2.22.2.", "..2..2..", ".2....2.", "........"]   # scared a
S[41] = ["........", "2......2", "22.22.22", "2.2..2.2", "22222222", ".2.22.2.", "2......2", "........"]   # scared b
S[42] = ["........", "........", ".44..44.", ".40..40.", ".44..44.", "........", "........", "........"]   # going home
S[43] = ["4......4", "44.44.44", "4.4..4.4", "44444444", ".4.44.4.", "..4..4..", ".4....4.", "........"]   # scared flash
S[48] = ["..2..2..", ".2.22.2.", "..3333..", ".334433.", "..3333..", "........", "........", "........"]   # life icon
for k in range(64):
    S.setdefault(k, ["........"] * 8)

def write_indexed_png(path, rows):
    h, w = len(rows), len(rows[0])
    pal = [(16, 16, 16), (70, 70, 70), (130, 130, 130), (195, 195, 195), (250, 250, 250), (255, 0, 255)]
    raw = b''.join(b'\x00' + bytes(5 if c == '.' else int(c) for c in r) for r in rows)
    def chunk(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    open(path, 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 3, 0, 0, 0))
                           + chunk(b'PLTE', bytes(sum(pal, ()))) + chunk(b'tRNS', bytes([255] * 5 + [0]))
                           + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))

ICON = [
    "1111111111111111",
    "1222222222222221",
    "12............21",
    "12.3..3..3..3.21",
    "12....2222....21",
    "12.3.243342.3.21",
    "12...233332...21",
    "12...234432...21",
    "12....3443....21",
    "12.3...33...3.21",
    "12............21",
    "12.3..3..3..3.21",
    "12............21",
    "1222222222222221",
    "1111111111111111",
    "................",
]

def main():
    a = os.path.join(CART, 'assets')
    os.makedirs(a, exist_ok=True)
    for i, (segs, lan, st) in enumerate(MAZES):
        rows = build(segs, lan, st)
        check(rows)
        open(os.path.join(a, 'maze%d.txt' % (i + 1)), 'w').write('\n'.join(rows) + '\n')
    sheet = [''.join(S[r * 16 + c][y] for c in range(16)) for r in range(4) for y in range(8)]
    write_indexed_png(os.path.join(a, 'sprites.png'), sheet)
    write_indexed_png(os.path.join(CART, 'icon.png'), ICON)
    print('assets written to', os.path.normpath(CART))

if __name__ == '__main__':
    main()

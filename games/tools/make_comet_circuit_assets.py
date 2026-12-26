#!/usr/bin/env python3
"""Builds the assets of the Comet Circuit example cartridge (original art and music, made here):
  assets/sprites.png   16x16 sprite sheet: trees, bush, signs, sparks, dust (slots 0..4, slot 5 transparent)
  assets/road.png      32x16 road with kerbs and a dashed centre line      assets/curb.png  8x8 kerb stripes
  assets/grass.png     16x16 mown grass stripes             assets/check.png 16x16 chequered banner
  icon.png             16x16 library icon
  assets/music.ogg     race music (synthesised, encoded with ffmpeg + libvorbis)
Run: python3 games/tools/make_comet_circuit_assets.py"""
import math, os, random, struct, subprocess, tempfile, wave, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
CART = os.path.join(HERE, '..', 'cartridges', 'comet-circuit')

def write_indexed_png(path, rows):
    h, w = len(rows), len(rows[0])
    pal = [(16, 16, 16), (70, 70, 70), (130, 130, 130), (195, 195, 195), (250, 250, 250), (255, 0, 255)]
    raw = b''.join(b'\x00' + bytes(5 if c == '.' else int(c) for c in r) for r in rows)
    def chunk(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    open(path, 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 3, 0, 0, 0))
                           + chunk(b'PLTE', bytes(sum(pal, ()))) + chunk(b'tRNS', bytes([255] * 5 + [0]))
                           + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))

rnd = random.Random(11)

def blank(n=16): return [['.'] * n for _ in range(n)]
def rows(g): return [''.join(r) for r in g]

def tree(kind):
    # dark foliage with a light edge on the sunny side and a dark outline, so trees read against the grass
    g = blank()
    if kind == 0:   # round tree
        for y in range(12):
            for x in range(16):
                d = (x - 7.5) ** 2 + (y - 6) ** 2
                if d < 42: g[y][x] = '0'
                if d < 30: g[y][x] = '1' if (x * 3 + y * 5) % 7 else '0'
                if d < 30 and (x - 5) ** 2 + (y - 3.5) ** 2 < 8: g[y][x] = '2'
        for y in range(11, 16): g[y][7] = g[y][8] = '0'
    elif kind == 1: # pine
        for y in range(14):
            half = y // 2 + 1
            for x in range(8 - half, 8 + half):
                edge = x in (8 - half, 8 + half - 1)
                g[y][x] = '0' if edge or y % 4 == 3 else ('2' if x < 8 - half + 2 else '1')
        for y in range(14, 16): g[y][7] = g[y][8] = '0'
    else:           # bush with flowers
        for y in range(8, 16):
            for x in range(16):
                d = (x - 7.5) ** 2 / 2.2 + (y - 13) ** 2
                if d < 12: g[y][x] = '0'
                if d < 8: g[y][x] = '1' if rnd.random() > 0.25 else '2'
        g[10][5] = g[11][10] = g[12][7] = '4'
    return rows(g)

def sign(right):
    g = blank()
    for y in range(3, 12):
        for x in range(1, 15): g[y][x] = '4'
    for x in range(1, 15): g[3][x] = g[11][x] = '0'
    for y in range(3, 12): g[y][1] = g[y][14] = '0'
    # chevrons
    for k in range(3):
        cx = 4 + k * 4
        for i in range(3):
            if right:
                g[5 + i][cx + i] = '0'; g[9 - i][cx + i] = '0'
            else:
                g[5 + i][cx + 2 - i] = '0'; g[9 - i][cx + 2 - i] = '0'
    for y in range(12, 16): g[y][3] = g[y][12] = '1'
    return rows(g)

def spark():
    g = blank()
    for (x, y, c) in ((8, 3, '4'), (8, 4, '4'), (8, 5, '3'), (3, 8, '4'), (4, 8, '4'), (5, 8, '3'), (11, 8, '3'), (12, 8, '4'),
                      (8, 11, '3'), (8, 12, '4'), (7, 7, '4'), (8, 7, '4'), (7, 8, '4'), (8, 8, '4'), (9, 9, '3'), (6, 6, '3')):
        g[y][x] = c
    return rows(g)

def puff():
    g = blank()
    for y in range(16):
        for x in range(16):
            d = (x - 7.5) ** 2 + (y - 7.5) ** 2
            if d < 30 and (x * 3 + y * 5) % 4: g[y][x] = '3' if d < 12 else '2'
    return rows(g)

def balloon():
    g = blank()
    for y in range(11):
        for x in range(16):
            if (x - 7.5) ** 2 / 1.4 + (y - 5) ** 2 < 22: g[y][x] = '4' if (x // 3) % 2 else '3'
    for y in range(11, 16): g[y][7] = '1'
    g[15][6] = g[15][7] = g[15][8] = '0'
    return rows(g)

SPR = [tree(0), tree(1), tree(2), sign(False), sign(True), spark(), puff(), balloon()]

def tile(fn, n=16): return [''.join(fn(x, y) for x in range(n)) for y in range(n)]

def main():
    a = os.path.join(CART, 'assets')
    os.makedirs(a, exist_ok=True)
    sheet = [''.join(SPR[c][y] for c in range(8)) for y in range(16)]
    write_indexed_png(os.path.join(a, 'sprites.png'), sheet)
    r2 = random.Random(5)
    noise = [[r2.random() for _ in range(16)] for _ in range(16)]
    # the road across its whole width, kerbs included: 32 texels over 11 units, 16 texels over 4 units
    def road(x, y):
        if x < 3 or x > 28: return '4' if y < 8 else '0'          # kerbs
        if x == 16 and y < 8: return '3'                         # dashed centre line
        return '1' if noise[y][x % 16] < 0.04 else '0'
    write_indexed_png(os.path.join(a, 'road.png'), [''.join(road(x, y) for x in range(32)) for y in range(16)])
    write_indexed_png(os.path.join(a, 'curb.png'), tile(lambda x, y: '4' if y < 4 else '0', 8))
    write_indexed_png(os.path.join(a, 'grass.png'), tile(lambda x, y:
        ('2' if y < 8 else '1') if noise[y][x] > 0.12 else ('1' if y < 8 else '2')))
    write_indexed_png(os.path.join(a, 'check.png'), tile(lambda x, y: '4' if ((x // 4) + (y // 4)) % 2 else '0'))
    write_indexed_png(os.path.join(CART, 'icon.png'), [
        "................",
        "..........44....",
        ".........4334...",
        "........43..34..",
        "...4444433..34..",
        "..433333333.34..",
        ".4300000033334..",
        ".43033330333334.",
        ".4300000033334..",
        "..433333333.....",
        "...00....00.....",
        "..0110..0110....",
        "..0110..0110....",
        "...00....00.....",
        "2222222222222222",
        "1111111111111111"])
    # music: an original 16-bar loop in D major, 150 bpm: driving bass, off-beat chords, a lead hook
    RATE = 22050
    beat = 60 / 150
    total = int(RATE * beat * 64)
    out = [0.0] * total
    def hz(semi): return 293.66 * 2 ** (semi / 12)   # D4 = 0
    prog = [0, 0, 5, 5, -3, -3, 7, 7, 0, 0, 5, 5, -2, -2, 7, 7]   # D D G G B- B- A A ...
    lead = [12, 14, 16, 19, 16, 14, 12, 9, 12, 14, 16, 21, 19, 16, 14, 16]
    def add(t0, dur, f, vol, shape):
        n = int(RATE * dur); ph = 0
        for i in range(n):
            if t0 + i >= total: break
            ph += f / RATE
            e = min(1, i / 60) * max(0.0, 1 - i / n) ** 1.2
            if shape == 'tri': s = 4 * abs((ph % 1) - 0.5) - 1
            elif shape == 'pulse': s = 1 if (ph % 1) < 0.3 else -1
            else: s = 1 if (ph % 1) < 0.5 else -1
            out[t0 + i] += vol * s * e
    for bar in range(16):
        root = prog[bar]
        for k in range(4):
            t0 = int(RATE * beat * (bar * 4 + k))
            add(t0, beat * 0.9, hz(root - 24), 0.22, 'tri')
            add(int(t0 + RATE * beat / 2), beat * 0.4, hz(root + 4), 0.06, 'pulse')
            add(int(t0 + RATE * beat / 2), beat * 0.4, hz(root + 7), 0.06, 'pulse')
        add(int(RATE * beat * bar * 4), beat * 1.8, hz(lead[bar] + root % 12 - (12 if root > 6 else 0)), 0.10, 'sq')
        add(int(RATE * beat * (bar * 4 + 2)), beat * 1.6, hz(lead[(bar + 3) % 16] - 5), 0.08, 'sq')
    with tempfile.TemporaryDirectory() as td:
        wav = os.path.join(td, 'music.wav')
        with wave.open(wav, 'wb') as w:
            w.setnchannels(1); w.setsampwidth(2); w.setframerate(RATE)
            w.writeframes(b''.join(struct.pack('<h', max(-32767, min(32767, int(s * 32767)))) for s in out))
        subprocess.run(['ffmpeg', '-hide_banner', '-loglevel', 'error', '-y', '-i', wav, '-c:a', 'libvorbis', '-q:a', '1',
                        os.path.join(a, 'music.ogg')], check=True)
    print('assets written to', os.path.normpath(CART))

if __name__ == '__main__':
    main()

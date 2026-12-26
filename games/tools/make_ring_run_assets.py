#!/usr/bin/env python3
"""Builds the assets of the Ring Run example cartridge (original models, art and music, made here):
  assets/glider.obj   the player's glider (hand-placed vertices, quads and triangles)
  assets/rock.obj     a lumpy rock: an icosphere with deterministic jitter, no normals (the console computes them)
  assets/sprites.png  8x8 sprite sheet (indexed PNG, slots 0..4, slot 5 transparent)
  icon.png            16x16 library icon
  assets/music.ogg    background loop (synthesised, encoded with ffmpeg + libvorbis)
Run: python3 games/tools/make_ring_run_assets.py"""
import math, os, struct, subprocess, tempfile, wave, zlib, random

HERE = os.path.dirname(os.path.abspath(__file__))
CART = os.path.join(HERE, '..', 'cartridges', 'ring-run')

def chunk(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)

def write_indexed_png(path, rows):
    h, w = len(rows), len(rows[0])
    pal = [(16, 16, 16), (70, 70, 70), (130, 130, 130), (195, 195, 195), (250, 250, 250), (255, 0, 255)]
    raw = b''.join(b'\x00' + bytes(5 if c == '.' else int(c) for c in r) for r in rows)
    open(path, 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 3, 0, 0, 0))
                           + chunk(b'PLTE', bytes(sum(pal, ()))) + chunk(b'tRNS', bytes([255] * 5 + [0]))
                           + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))

# ---- glider: nose towards -z, wings along x; written as polygons (the loader triangulates) ----
GLIDER = """# Ring Run glider (original). Nose points to -z.
o glider
v  0.00  0.00 -1.10
v -0.25  0.10  0.30
v  0.25  0.10  0.30
v  0.00  0.28  0.10
v  0.00 -0.12  0.35
v -1.30  0.05  0.45
v  1.30  0.05  0.45
v -0.45  0.08  0.55
v  0.45  0.08  0.55
v  0.00  0.55  0.55
v  0.00  0.10  0.60
vt 0.5 0.0
vt 0.0 1.0
vt 1.0 1.0
# body
f 1 4 2
f 1 3 4
f 1 2 5
f 1 5 3
f 2 4 11
f 4 3 11
f 2 11 5
f 3 5 11
# wings (two-sided in the game)
f 2 6 8
f 3 9 7
# tail fin
f 4 10 11
"""

def rock(seed=3, subdiv=2):
    t = (1 + 5 ** 0.5) / 2
    V = [(-1, t, 0), (1, t, 0), (-1, -t, 0), (1, -t, 0), (0, -1, t), (0, 1, t), (0, -1, -t), (0, 1, -t),
         (t, 0, -1), (t, 0, 1), (-t, 0, -1), (-t, 0, 1)]
    F = [(0, 11, 5), (0, 5, 1), (0, 1, 7), (0, 7, 10), (0, 10, 11), (1, 5, 9), (5, 11, 4), (11, 10, 2), (10, 7, 6), (7, 1, 8),
         (3, 9, 4), (3, 4, 2), (3, 2, 6), (3, 6, 8), (3, 8, 9), (4, 9, 5), (2, 4, 11), (6, 2, 10), (8, 6, 7), (9, 8, 1)]
    V = [tuple(c / math.sqrt(sum(x * x for x in v)) for c in v) for v in V]
    for _ in range(subdiv):
        mid = {}
        def m(a, b):
            k = (min(a, b), max(a, b))
            if k not in mid:
                p = [(V[a][i] + V[b][i]) / 2 for i in range(3)]
                l = math.sqrt(sum(x * x for x in p))
                V.append(tuple(x / l for x in p))
                mid[k] = len(V) - 1
            return mid[k]
        NF = []
        for a, b, c in F:
            ab, bc, ca = m(a, b), m(b, c), m(c, a)
            NF += [(a, ab, ca), (b, bc, ab), (c, ca, bc), (ab, bc, ca)]
        F = NF
    rnd = random.Random(seed)
    V = [tuple(x * (0.8 + 0.35 * rnd.random()) for x in v) for v in V]
    lines = ["# Ring Run rock (original): a jittered icosphere. No normals: Kirabako computes smooth ones."]
    lines += ["v %.4f %.4f %.4f" % v for v in V]
    lines += ["f %d %d %d" % (a + 1, b + 1, c + 1) for a, b, c in F]
    return "\n".join(lines) + "\n"

S = {}
S[0] = ["........", "...4....", "...4....", ".44444..", "...4....", "...4....", "........", "........"]   # star
S[1] = ["........", "........", "...3....", "..343...", "...3....", "........", "........", "........"]   # small star
S[2] = ["..4.4...", ".4.3.4..", "4.343.4.", ".43434..", "4.343.4.", ".4.3.4..", "..4.4...", "........"]   # burst
S[3] = ["..0000..", ".034430.", "03444430", "03444430", "03444430", ".034430.", "..0000..", "........"]   # shield pip
S[4] = ["..1111..", ".1.....1", "1......1", "1......1", "1......1", ".1....1.", "..1111..", "........"]   # empty pip
S[5] = ["4......4", ".4....4.", "..4..4..", "...44...", "...44...", "..4..4..", ".4....4.", "4......4"]   # miss mark
S[6] = ["........"] * 8
S[7] = ["........"] * 8

def sheet():
    return [''.join(S[c][y] for c in range(8)) for y in range(8)]

ICON = [
    "................",
    ".....444444.....",
    "...44......44...",
    "..4..........4..",
    ".4............4.",
    ".4.....33.....4.",
    "4.....3443.....4",
    "4...33344333...4",
    "4..2222222222..4",
    "4.....2112.....4",
    ".4.....22.....4.",
    ".4............4.",
    "..4..........4..",
    "...44......44...",
    ".....444444.....",
    "................",
]

RATE = 22050
def write_wav(path, samples):
    with wave.open(path, 'wb') as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(RATE)
        w.writeframes(b''.join(struct.pack('<h', max(-32767, min(32767, int(s * 32767)))) for s in samples))

def music():
    # an original driving loop in A minor: pulsing bass, arpeggio, 132 bpm, 8 bars
    beat = 60 / 132
    total = int(RATE * beat * 32)
    out = [0.0] * total
    def hz(semi): return 220 * 2 ** (semi / 12)
    chords = [(0, 3, 7), (-4, 0, 3), (-2, 2, 5), (-5, -1, 2)] * 2   # Am, F, G, E-ish
    for bar, ch in enumerate(chords):
        for step in range(8):   # eighth notes
            t0 = int(RATE * beat * (bar * 4 + step / 2))
            n = int(RATE * beat / 2)
            fb = hz(ch[0] - 12)
            fa = hz(ch[step % 3] + (12 if step >= 4 else 0))
            pb = pa = 0
            for i in range(n):
                if t0 + i >= total: break
                pb += fb / RATE; pa += fa / RATE
                e = min(1, i / 80) * max(0, 1 - i / n) ** 1.5
                out[t0 + i] += 0.20 * (4 * abs((pb % 1) - 0.5) - 1) * e
                out[t0 + i] += 0.10 * (1 if (pa % 1) < 0.25 else -1) * e
    return out

def main():
    a = os.path.join(CART, 'assets')
    os.makedirs(a, exist_ok=True)
    open(os.path.join(a, 'glider.obj'), 'w').write(GLIDER)
    open(os.path.join(a, 'rock.obj'), 'w').write(rock())
    write_indexed_png(os.path.join(a, 'sprites.png'), sheet())
    write_indexed_png(os.path.join(CART, 'icon.png'), ICON)
    with tempfile.TemporaryDirectory() as td:
        wav = os.path.join(td, 'music.wav')
        write_wav(wav, music())
        subprocess.run(['ffmpeg', '-hide_banner', '-loglevel', 'error', '-y', '-i', wav, '-c:a', 'libvorbis', '-q:a', '1',
                        os.path.join(a, 'music.ogg')], check=True)
    print('assets written to', os.path.normpath(CART))

if __name__ == '__main__':
    main()

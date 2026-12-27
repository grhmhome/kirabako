#!/usr/bin/env python3
"""Builds the assets of the Lantern Hop example cartridge (original art and sounds, made here):
  assets/sprites.png  8x8 sprite sheet, indexed PNG: slots 0..4 are Kirabako colours, slot 5 transparent
  icon.png            16x16 library icon
  assets/level1.csv, assets/level2.csv  tile maps
  assets/jump.wav, assets/spark.wav, assets/hurt.wav   sound effects (synthesised)
  assets/music.ogg    background loop (synthesised, encoded with ffmpeg + libvorbis)
Run from anywhere: python3 games/tools/make_lantern_hop_assets.py"""
import math, os, struct, subprocess, tempfile, wave, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
CART = os.path.join(HERE, '..', 'cartridges', 'lantern-hop')

def chunk(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)

def write_indexed_png(path, rows):
    """rows: list of strings using '0'..'4' and '.' (transparent)."""
    h, w = len(rows), len(rows[0])
    pal = [(16, 16, 16), (70, 70, 70), (130, 130, 130), (195, 195, 195), (250, 250, 250), (255, 0, 255)]
    raw = b''.join(b'\x00' + bytes(5 if c == '.' else int(c) for c in r) for r in rows)
    data = (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 3, 0, 0, 0))
            + chunk(b'PLTE', bytes(sum(pal, ()))) + chunk(b'tRNS', bytes([255] * 5 + [0]))
            + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))
    open(path, 'wb').write(data)

# ---- 8x8 sprites (index = position in the sheet, 8 per row) ----
S = {}
S[0] = ["33333333", "34444443", "22222222", "21212121", "12121212", "21212121", "12121212", "11111111"]   # grass top
S[1] = ["21212121", "12121212", "21212121", "12121212", "21212121", "12121212", "21212121", "12121212"]   # earth
S[2] = ["44444444", "43333332", "32222221", "11111111", "........", "........", "........", "........"]   # thin platform
S[3] = ["........", "...4....", "...3....", "..434...", "..323...", ".43234..", ".32123..", "21111112"]   # thorns
S[4] = ["........", "...4....", "..444...", ".44344..", "..444...", "...4....", "........", "........"]   # spark a
S[5] = ["........", "........", "...4....", "..434...", "...4....", "........", "........", "........"]   # spark b
S[6] = ["...00...", "..0440..", ".043340.", ".043340.", ".042240.", "..0000..", "..0..0..", "........"]   # lantern stand
S[7] = ["...00...", "..0440..", ".043340.", ".043340.", ".042240.", "..0000..", ".0....0.", "........"]   # lantern step
S[8] = ["...00...", "..0440..", ".043340.", ".043340.", ".042240.", ".00000..", "0......0", "........"]   # lantern jump
S[9] = ["...00...", "...04...", "...0440.", "...04440", "...0440.", "...04...", "...0....", "..000..."]   # goal flag
S[10] = ["........", "........", "..3333..", ".344443.", "34444443", ".333333.", "........", "........"]  # cloud
S[11] = ["2.2.2.2.", ".2.2.2.2", "2.2.2.2.", ".2.2.2.2", "2.2.2.2.", ".2.2.2.2", "2.2.2.2.", ".2.2.2.2"]  # far hills
S[12] = ["11111111", "13333331", "13111131", "13144131", "13144131", "13111131", "13333331", "11111111"]  # crate
for k in range(13, 16):
    S[k] = ["........"] * 8

def sheet():
    rows = []
    for r in range(2):
        for y in range(8):
            rows.append(''.join(S[r * 8 + c][y] for c in range(8)))
    return rows

ICON = [
    "................",
    "......0000......",
    ".....044440.....",
    "....04444440....",
    "...0443333440...",
    "...0433443340...",
    "...0434444340...",
    "...0434444340...",
    "...0433443340...",
    "...0443333440...",
    "....04222240....",
    ".....000000.....",
    ".....0....0.....",
    "....00....00....",
    "..3333333333333.",
    "..2222222222222.",
]

# ---- levels: '.' empty, '=' grass, '#' earth, '-' platform, '^' thorns, '*' spark, 'F' goal, 'B' crate, 'P' start ----
LEVELS = [
    [
        "..............................................................",
        "..............................................................",
        "..............................................................",
        "..............................................................",
        "..............................................................",
        "..............................................................",
        "..............................................................",
        "..............................................................",
        "..............................................................",
        "..............................................................",
        "..............................................................",
        "..............................................................",
        "..........................*.*.*...............................",
        ".........................------..........*.*..................",
        "................*.*.................----------...........F.....",
        "...............-----...........................*.*.*.....=====",
        "...................................................-------#####",
        ".........*.*...........B.....................................##",
        "P.......-----.........BB.........*.*.*..........................",
        "=======..........=======.......=========....^^^^...======..^^^.",
        "#######^^^^^^^^^^#######^^^^^^^#########====####===######==###=",
        "###############################################################",
    ],
    [
        "..............................................................",
        "..............................................................",
        "..............................................................",
        "..............................................................",
        "..............................................................",
        "..............................................................",
        "..............................................................",
        "..............................................................",
        "...................................*.*.*......................",
        "..................................-------.....................",
        ".........................*.*.......................*.*.......F",
        "........................-----.....................-----...====",
        "...............*.*.......................^^^..................#",
        "..............-----...............B.....=====.................#",
        ".....*.*.*.......................BB....................B.....##",
        "....-------..........*.*........BBB....................B*.*..##",
        ".......................................................---...##",
        "P.................=====..........====..........................",
        "======.........^^^#####^^^^.....######.....^^^^^^...........===",
        "######==========##########=====#########===######===========###",
        "###############################################################",
        "###############################################################",
    ],
]
TILE = {'.': -1, '=': 0, '#': 1, '-': 2, '^': 3, '*': 4, 'F': 9, 'B': 12, 'P': -1}

def write_level(path, rows):
    w = max(len(r) for r in rows)
    lines = ["# Lantern Hop level: -1 empty, 0 grass, 1 earth, 2 platform, 3 thorns, 4 spark, 9 goal, 12 crate",
             "# the player starts at the cell marked 99 (replaced by -1 when loaded)"]
    for r in rows:
        r = r.ljust(w, '.')
        lines.append(','.join('99' if c == 'P' else str(TILE[c]) for c in r))
    open(path, 'w').write('\n'.join(lines) + '\n')

# ---- sounds ----
RATE = 22050
def write_wav(path, samples):
    with wave.open(path, 'wb') as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(RATE)
        w.writeframes(b''.join(struct.pack('<h', max(-32767, min(32767, int(s * 32767)))) for s in samples))

def env(i, n, attack=0.01, release=0.3):
    t = i / n
    a = min(1.0, t / attack) if attack > 0 else 1.0
    r = min(1.0, (1 - t) / release) if release > 0 else 1.0
    return a * r

def square(phase): return 1.0 if (phase % 1.0) < 0.5 else -1.0

def jump():
    n = int(RATE * 0.16); out = []; ph = 0
    for i in range(n):
        f = 300 + 500 * i / n; ph += f / RATE
        out.append(0.35 * square(ph) * env(i, n, 0.02, 0.5))
    return out

def spark():
    out = []; ph = 0
    for f, d in ((988, 0.05), (1319, 0.12)):
        n = int(RATE * d)
        for i in range(n):
            ph += f / RATE
            out.append(0.3 * square(ph) * env(i, n, 0.05, 0.6))
    return out

def hurt():
    import random
    rnd = random.Random(7); n = int(RATE * 0.35); out = []; v = 0; ph = 0
    for i in range(n):
        f = 220 - 160 * i / n; ph += f / RATE
        if i % 3 == 0: v = rnd.uniform(-1, 1)
        out.append((0.25 * v + 0.2 * square(ph)) * env(i, n, 0.005, 0.7))
    return out

def music():
    # an original 8-bar tune in C major, square lead + triangle bass, 112 bpm, loops cleanly
    beat = 60 / 112
    lead = [("E5", 1), ("G5", 1), ("C6", 2), ("B5", 1), ("G5", 1), ("A5", 2),
            ("F5", 1), ("A5", 1), ("G5", 1), ("E5", 1), ("D5", 2), ("G4", 2),
            ("E5", 1), ("G5", 1), ("C6", 2), ("D6", 1), ("C6", 1), ("A5", 2),
            ("F5", 1), ("E5", 1), ("D5", 1), ("B4", 1), ("C5", 4)]
    bass = [("C3", 4), ("F3", 4), ("D3", 4), ("G3", 4), ("C3", 4), ("F3", 4), ("G3", 4), ("C3", 4)]
    def hz(n):
        names = {'C': -9, 'D': -7, 'E': -5, 'F': -4, 'G': -2, 'A': 0, 'B': 2}
        return 440 * 2 ** ((names[n[0]] + 12 * (int(n[1]) - 4)) / 12)
    total = int(RATE * beat * 32)
    out = [0.0] * total
    for part, vol, shape in ((lead, 0.16, 'sq'), (bass, 0.22, 'tri')):
        t = 0
        for note, beats in part:
            n = int(RATE * beat * beats); f = hz(note); ph = 0
            for i in range(n):
                if t + i >= total: break
                ph += f / RATE
                s = square(ph) if shape == 'sq' else (4 * abs((ph % 1.0) - 0.5) - 1)
                out[t + i] += vol * s * env(i, n, 0.01, 0.15)
            t += n
    return out

def main():
    a = os.path.join(CART, 'assets')
    os.makedirs(a, exist_ok=True)
    write_indexed_png(os.path.join(a, 'sprites.png'), sheet())
    write_indexed_png(os.path.join(CART, 'icon.png'), ICON)
    for i, lv in enumerate(LEVELS):
        write_level(os.path.join(a, 'level%d.csv' % (i + 1)), lv)
    write_wav(os.path.join(a, 'jump.wav'), jump())
    write_wav(os.path.join(a, 'spark.wav'), spark())
    write_wav(os.path.join(a, 'hurt.wav'), hurt())
    with tempfile.TemporaryDirectory() as td:
        wav = os.path.join(td, 'music.wav')
        write_wav(wav, music())
        subprocess.run(['ffmpeg', '-hide_banner', '-loglevel', 'error', '-y', '-i', wav, '-c:a', 'libvorbis', '-q:a', '1',
                        os.path.join(a, 'music.ogg')], check=True)
    print('assets written to', os.path.normpath(CART))

if __name__ == '__main__':
    main()

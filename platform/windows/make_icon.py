#!/usr/bin/env python3
"""Draws platform/windows/kirabako.ico: Kirabako's box with a sparkle, 16 x 16 in five colours, at six sizes.
Every picture is a 32-bit bitmap, not a PNG: the Studio finds these bytes in kirabako-run.exe and puts a game's own
icon there (st_standalone.c, st_make_windows). Run it only to change the icon."""
import os, struct
PAL = ["#1a122c", "#592a82", "#e0568f", "#ffb8c9", "#fff7e0"]
ART = """
.......44.......
.......44.......
......4444......
....44444444....
......4444......
.0000..44..0000.
0333330440333330
0322233003322230
0000000000000000
0122222332222210
0122222332222210
0122222332222210
0122222332222210
0111111331111110
0111111331111110
.00000000000000.
""".split()
assert len(ART) == 16 and all(len(r) == 16 for r in ART)
def dib(side):
    k = side // 16
    px = bytearray()
    for y in range(side - 1, -1, -1):
        for x in range(side):
            c = ART[y // k][x // k]
            if c == ".": px += b"\0\0\0\0"
            else:
                r, g, b = bytes.fromhex(PAL[int(c)][1:])
                px += bytes((b, g, r, 255))
    row = (side + 31) // 32 * 4
    mask = bytearray()
    for y in range(side - 1, -1, -1):
        bits = bytearray(row)
        for x in range(side):
            if ART[y // k][x // k] == ".": bits[x // 8] |= 0x80 >> (x % 8)
        mask += bits
    return struct.pack("<IiiHHIIiiII", 40, side, side * 2, 1, 32, 0, len(px) + len(mask), 0, 0, 0, 0) + px + mask
sizes = [16, 32, 48, 64, 128, 256]
pics = [dib(s) for s in sizes]
out, off = struct.pack("<HHH", 0, 1, len(sizes)), 6 + 16 * len(sizes)
for s, p in zip(sizes, pics):
    out += struct.pack("<BBBBHHII", s % 256, s % 256, 0, 0, 1, 32, len(p), off)
    off += len(p)
open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "kirabako.ico"), "wb").write(out + b"".join(pics))

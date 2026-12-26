#!/usr/bin/env python3
"""Writes the small audio files test_studio imports: tone.mod and tone.xm (tracker modules made here, byte by byte)
and, with ffmpeg (--mp3, --flac): tone.mp3 (a 440 Hz sine, half a second), tone.flac (the same, 16-bit mono at
22,050 Hz) and chord.flac (stereo at 44,100 Hz: 330 Hz on the left, 440 Hz on the right, a second). They are kept in the repository, so the tests do
not need this script or ffmpeg.

Each module plays one looped 32-sample sine cycle for 32 rows, then 32 silent rows (to be trimmed on import)."""
import math, os, struct, subprocess, sys

here = os.path.dirname(os.path.abspath(__file__))
CYCLE = [int(round(100 * math.sin(2 * math.pi * i / 32))) for i in range(32)]   # signed 8-bit

def mod():
    out = bytearray(b"kirabako test tone".ljust(20, b"\0"))
    # sample 1: 32 bytes (16 words), volume 64, looped from 0 for 16 words; samples 2..31 empty
    out += b"tone".ljust(22, b"\0") + struct.pack(">HBBHH", 16, 0, 64, 0, 16)
    for _ in range(30):
        out += bytes(22) + struct.pack(">HBBHH", 0, 0, 0, 0, 1)
    out += bytes([1, 127]) + bytes(128)           # one position: pattern 0
    out += b"M.K."
    rows = []
    for r in range(64):
        cells = [bytes(4)] * 4
        if r == 0:      # C-2 in ProTracker (period 214), sample 1
            cells[0] = bytes([0x00 | (214 >> 8), 214 & 0xFF, 0x10, 0x00])
        if r == 32:     # set volume to 0 (effect C00)
            cells[0] = bytes([0, 0, 0x0C, 0x00])
        rows.append(b"".join(cells))
    out += b"".join(rows)
    out += bytes(v & 0xFF for v in CYCLE)
    return bytes(out)

def xm():
    out = bytearray(b"Extended Module: ")
    out += b"kirabako test tone".ljust(20, b"\0") + b"\x1a" + b"kirabako".ljust(20, b"\0") + struct.pack("<H", 0x0104)
    order = bytes(256)
    # header size 276; song length 1, restart 0, 1 channel... XM wants an even channel count: 2
    out += struct.pack("<IHHHHHHHH", 276, 1, 0, 2, 1, 1, 1, 6, 125) + order
    # pattern 0: 64 rows, unpacked (5 bytes a cell, 2 channels)
    data = bytearray()
    for r in range(64):
        if r == 0:
            data += bytes([49, 1, 0, 0, 0])     # C-4, instrument 1
        elif r == 32:
            data += bytes([97, 0, 0, 0, 0])     # note off
        else:
            data += bytes(5)
        data += bytes(5)
    out += struct.pack("<IBHH", 9, 0, 64, len(data)) + data
    # instrument 1 with one sample
    inst = bytearray()
    inst += b"tone".ljust(22, b"\0") + bytes([0]) + struct.pack("<H", 1)
    inst += struct.pack("<I", 40)                 # sample header size
    inst += bytes(96)                              # every note uses sample 0
    inst += bytes(48) + bytes(48)                  # envelopes (off)
    inst += bytes([0, 0, 0, 0, 0, 0, 0, 0])        # points, sustain, loops
    inst += bytes([0, 0])                          # envelope types: off
    inst += bytes([0, 0, 0, 0])                    # vibrato
    inst += struct.pack("<H", 0) + bytes(22)       # fade-out, reserved
    out += struct.pack("<I", 4 + len(inst)) + inst
    samp = struct.pack("<IIIBbBBbB", 32, 0, 32, 64, 0, 1, 128, 0, 0) + b"tone".ljust(22, b"\0")
    out += samp
    prev = 0
    for v in CYCLE:                                # 8-bit, stored as differences
        out.append((v - prev) & 0xFF)
        prev = v
    return bytes(out)

with open(os.path.join(here, "tone.mod"), "wb") as f: f.write(mod())
with open(os.path.join(here, "tone.xm"), "wb") as f: f.write(xm())
if "--mp3" in sys.argv:
    subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-f", "lavfi", "-i", "sine=frequency=440:duration=0.5",
                    "-ac", "1", "-ar", "22050", "-b:a", "32k", os.path.join(here, "tone.mp3")], check=True)
if "--flac" in sys.argv:
    subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-f", "lavfi", "-i", "sine=frequency=440:duration=0.5",
                    "-ac", "1", "-ar", "22050", "-sample_fmt", "s16", os.path.join(here, "tone.flac")], check=True)
    subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-f", "lavfi", "-i", "sine=frequency=330:duration=1",
                    "-f", "lavfi", "-i", "sine=frequency=440:duration=1", "-filter_complex", "[0][1]join=inputs=2:channel_layout=stereo",
                    "-ar", "44100", "-sample_fmt", "s16", os.path.join(here, "chord.flac")], check=True)

"""Puts the pictures that make-screenshots.sh took into docs/images."""
import glob
import os
import sys

from PIL import Image

src, out = sys.argv[1:3]
os.makedirs(out, exist_ok=True)
GAP = 12


def frame(folder, n):
    f = sorted(glob.glob(os.path.join(src, folder, "*.png")))
    return Image.open(f[min(n, len(f) - 1)]).convert("RGB")


def save(im, name, big=1):
    if big > 1:
        im = im.resize((im.width * big, im.height * big), Image.NEAREST)
    n = len(im.getcolors(1 << 20) or [])
    if 0 < n <= 256:   # exact colours, small files
        im = im.quantize(n, dither=Image.Dither.NONE)
    im.save(os.path.join(out, name))


def row(pics):
    w = Image.new("RGB", (sum(p.width for p in pics) + GAP * (len(pics) - 1), pics[0].height), (13, 17, 23))
    x = 0
    for p in pics:
        w.paste(p, (x, 0))
        x += p.width + GAP
    return w


# the moving picture at the top: four games side by side, six seconds, 15 pictures a second
movie = [row([frame("comet", 50 + i), frame("ring", 22 + i), frame("maze", 30 + i), frame("hop", 16 + i % 56)]) for i in range(90)]
seen = {}
for m in movie:
    for _, c in m.getcolors(1 << 20):
        seen.setdefault(c, len(seen))
pal = Image.new("P", (1, 1))
pal.putpalette([v for c in seen for v in c] + [0] * (768 - 3 * len(seen)))
movie = [m.quantize(palette=pal, dither=Image.Dither.NONE) for m in movie]
movie[0].save(os.path.join(out, "kirabako.gif"), save_all=True, append_images=movie[1:], duration=67, loop=0, optimize=False)

for name, folder, n in [("comet-circuit", "comet", 70), ("ring-run", "ring", 40), ("dewdrop-maze", "maze", 90), ("lantern-hop", "hop", 44)]:
    save(frame(folder, n), "game-%s.png" % name, 2)
for name, shot in [("blockfall", "blockfall-1"), ("mochi-quest", "quest-3"), ("deep-delve", "delve-5"), ("bunker-9", "bunker-3")]:
    save(Image.open(os.path.join(src, "built", shot + ".png")).convert("RGB"), "game-%s.png" % name, 2)
save(row([Image.open(os.path.join(src, "built", s + ".png")).convert("RGB") for s in ("plasma-1", "tunnel-1", "teapot-3", "rings-1")]), "demos.png")
osp = lambda s: Image.open(os.path.join(src, "os-%s.png" % s)).convert("RGB")
save(row([osp("home"), osp("games"), osp("theme-2"), osp("theme-3")]), "os.png")
for t in ("start", "art", "world", "sound", "scripts", "objects"):
    Image.open(os.path.join(src, "studio-%s.png" % t)).convert("RGB").save(os.path.join(out, "studio-%s.png" % t), optimize=True)

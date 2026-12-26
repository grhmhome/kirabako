#!/bin/sh
# Makes the pictures on the project's pages again (docs/images), from the real programs, without a window.
#   scripts/make-screenshots.sh BUILD_FOLDER          needs python3 with Pillow
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
B="$(cd "${1:?usage: make-screenshots.sh BUILD_FOLDER}" && pwd)"
cmake --build "$B" --target kirabako-doc-shots kirabako-shots kirabako-run > /dev/null
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
cd "$T"
mkdir comet ring maze hop built
play() {   # folder, cartridge, frames, buttons
    "$B/kirabako-run" --headless --seed 7 --frames "$3" --every 4 --shots "$1" --press "$4" "$ROOT/games/cartridges/$2" > /dev/null 2>&1
}
play comet comet-circuit 1200 "A@600-602,A@800-1200"
play ring ring-run 640 "START@20-22,A@60-62,UP@200-230,RIGHT@300-330,LEFT@420-470"
play maze dewdrop-maze 640 "START@20-22,A@50-52,LEFT@120-200,DOWN@200-300,RIGHT@300-460,UP@460-600"
play hop lantern-hop 640 "START@20-22,RIGHT@60-330,A@104-120,A@150-166,A@235-251,A@290-306"
"$B/kirabako-shots" built > /dev/null 2>&1
"$B/kirabako-doc-shots" . "$ROOT" > /dev/null 2>&1
python3 "$ROOT/scripts/make_screenshots.py" "$T" "$ROOT/docs/images"

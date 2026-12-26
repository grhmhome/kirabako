#!/usr/bin/env bash
# Makes a ready-to-flash Kirabako SD-card image for the Anbernic RG CubeXX.
#
#   platform/rg-cubexx/make-sd-image.sh [knulli-image.img(.gz)] [output.img.gz]
#
# It starts from the official KNULLI image for the RG CubeXX (downloaded and checked if you don't give one),
# which supplies the bootloader, the Linux kernel and every driver, and adds Kirabako to it as a KNULLI
# overlay (dist/overlay, made by build-overlay.sh). Flash the result with balenaEtcher or Raspberry Pi
# Imager ("Use custom"), put the card in the left slot (TF1) and switch the console on.
#
# Runs on macOS and Linux. Needs: curl, gzip, python3, mtools
#   macOS: brew install mtools        Debian/Ubuntu: sudo apt install mtools
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
DIST="$HERE/dist"
KNULLI_URL="https://github.com/knulli-cfw/knulli-linux/releases/download/20260511/knulli-h700-rg-cubexx-scarab-20260511.img.gz"
KNULLI_SHA256="a1f9a0bfff5639ab2415db7ca3d173a523a61fff368617d62111c599db517ef0"
IN="${1:-}"
OUT="${2:-$PWD/kirabako-rg-cubexx.img.gz}"

for t in gzip python3 mcopy mdir; do
    command -v "$t" >/dev/null || { echo "missing '$t'. macOS: brew install mtools   Linux: sudo apt install mtools"; exit 1; }
done
[ -f "$DIST/overlay" ] || { echo "missing $DIST/overlay (run build-overlay.sh on Linux first)"; exit 1; }
sha() { if command -v sha256sum >/dev/null; then sha256sum "$1" | cut -d' ' -f1; else shasum -a 256 "$1" | cut -d' ' -f1; fi; }

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

if [ -z "$IN" ]; then
    IN="$PWD/$(basename "$KNULLI_URL")"
    if [ ! -f "$IN" ]; then
        echo "Downloading KNULLI for the RG CubeXX (about 2 GB)..."
        curl -fL --progress-bar -o "$IN.part" "$KNULLI_URL"
        mv "$IN.part" "$IN"
    fi
    echo "Checking the download..."
    [ "$(sha "$IN")" = "$KNULLI_SHA256" ] || { echo "checksum mismatch for $IN (delete it and try again)"; exit 1; }
fi

IMG="$WORK/sd.img"
case "$IN" in
    *.gz) echo "Unpacking $(basename "$IN")..."; gzip -dc "$IN" > "$IMG" ;;
    *) cp "$IN" "$IMG" ;;
esac

# Find the FAT partition KNULLI boots from (GPT name "boot-resource", holds boot/knulli)
OFFSET="$(python3 - "$IMG" <<'PY'
import struct, sys
f = open(sys.argv[1], 'rb')
f.seek(512)
h = f.read(92)
if h[:8] != b'EFI PART':
    sys.exit('not a GPT disk image')
lba, n, size = struct.unpack('<QII', h[72:88])
f.seek(lba * 512)
for i in range(n):
    e = f.read(size)
    if e[:16] == b'\0' * 16:
        continue
    first = struct.unpack('<Q', e[32:40])[0]
    name = e[56:128].decode('utf-16-le').rstrip('\0')
    if name == 'boot-resource':
        print(first * 512)
        sys.exit(0)
sys.exit('no boot-resource partition: is this a KNULLI H700 image?')
PY
)"
export MTOOLSRC="$WORK/mtoolsrc"
printf 'drive k: file="%s" offset=%s\nmtools_skip_check=1\n' "$IMG" "$OFFSET" > "$MTOOLSRC"
mdir -b k:/boot/knulli >/dev/null || { echo "the KNULLI system file is missing from the image"; exit 1; }
BOARD="$(mtype k:/boot/knulli.board 2>/dev/null | tr -d '\r\n ' || true)"
[ "$BOARD" = "rg-cubexx" ] || echo "note: this image is for '$BOARD', not rg-cubexx; Kirabako will still be added"

echo "Adding Kirabako..."
mcopy -o "$DIST/overlay" k:/boot/overlay
cat > "$WORK/KIRABAKO.txt" <<'EOF'
This card boots Kirabako OS (on top of KNULLI, which provides the drivers).
To use KNULLI's own menu instead: Settings > Device > Open KNULLI (until the next restart),
or create the file /userdata/system/kirabako/use-knulli (always).
To remove Kirabako completely: delete boot/overlay from this partition.
Log file: /userdata/system/logs/kirabako.log
EOF
mcopy -o "$WORK/KIRABAKO.txt" k:/KIRABAKO.txt
[ "$(mtype k:/boot/overlay | wc -c | tr -d ' ')" = "$(wc -c < "$DIST/overlay" | tr -d ' ')" ] || { echo "copy check failed"; exit 1; }

echo "Compressing $(basename "$OUT")..."
gzip -c -1 "$IMG" > "$OUT"
echo "Done: $OUT"
echo "sha256 $(sha "$OUT")"
echo "Flash it with balenaEtcher (or Raspberry Pi Imager > Use custom), put the card in the left slot and power on."

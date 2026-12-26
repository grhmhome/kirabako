#!/usr/bin/env bash
# Builds the Kirabako-only SD card for the Anbernic RG CubeXX: a flashable image that starts straight into Kirabako,
# and the update file (.kbu) that brings a card made earlier to the same version.
#
#   platform/rg-cubexx/image/build-image.sh [OUTDIR] [GAME.kbx ...]
#
#   OUTDIR/kirabako-rg-cubexx.img.gz              flash with balenaEtcher or Raspberry Pi Imager
#   OUTDIR/kirabako-update-VERSION.kbu            drop into the card's Update folder
#
# The console's boot loader, Linux kernel, C library, ALSA library, amixer and fsck.fat are KNULLI's, unchanged; they
# are kept in knulli-base.tar.xz. To take them again from the original download (see README.md):
#   kbimage.py base knulli-h700-rg-cubexx-scarab-20260511.img.gz knulli-base.tar.xz <its unpacked squashfs>
#
# Linux only. Needs: gcc-aarch64-linux-gnu, make, git, python3, dosfstools, mtools
#   KB_VERSION=2026.12.23   version name (default: today)      KB_BUSYBOX=<file>   a BusyBox built before
#   KB_CARD_MB=1024         size of the drive on the card      KB_KEEP=<folder>    keep the working files there
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="${1:-$PWD}"; [ $# -gt 0 ] && shift
VERSION="${KB_VERSION:-$(date +%Y.%m.%d)}"
CARD_MB="${KB_CARD_MB:-1024}"
CC=aarch64-linux-gnu-gcc
BUSYBOX_TAG=1_36_1
for t in $CC make python3 mkfs.vfat mcopy; do command -v "$t" >/dev/null || { echo "missing $t"; exit 1; }; done
mkdir -p "$OUT"
W="${KB_KEEP:-$(mktemp -d)}"; mkdir -p "$W"
[ -n "${KB_KEEP:-}" ] || trap 'rm -rf "$W"' EXIT
export MTOOLS_SKIP_CHECK=1

echo "== parts kept from KNULLI"
[ -f "$HERE/knulli-base.tar.xz" ] || { echo "knulli-base.tar.xz is missing: README.md in platform/rg-cubexx, \"Build it\", says how to get it"; exit 1; }
tar xJf "$HERE/knulli-base.tar.xz" -C "$W"

echo "== BusyBox"
if [ -z "${KB_BUSYBOX:-}" ]; then
    [ -d "$W/busybox" ] || git clone -q --depth 1 -b $BUSYBOX_TAG https://github.com/mirror/busybox "$W/busybox"
    cp "$HERE/busybox.config" "$W/busybox/.config"
    ( cd "$W/busybox" && yes "" | make oldconfig ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- >/dev/null 2>&1 || true
      make -j"$(nproc)" ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- >/dev/null 2>&1 )
    KB_BUSYBOX="$W/busybox/busybox"
fi

echo "== Kirabako"
"$HERE/../../handheld/build-arm64.sh" "$W/kb" | grep built
$CC -std=gnu11 -Os -mcpu=cortex-a53 -Wall -Wextra -Werror -s -I"$HERE/../../../engine/graphics" -o "$W/kbsys" "$HERE/kbsys.c"

echo "== system $VERSION"
R="$W/root"; rm -rf "$R"; mkdir -p "$R"/{bin,sbin,lib,usr/bin,usr/lib,etc}
cp -r "$HERE/root/." "$R/"
sed 's/$/\r/' "$HERE/card-README.txt" > "$R/etc/kirabako/README.txt"   # an update brings the card's README up to date, too
cp "$HERE/init" "$R/init"
cp "$W"/base/lib/* "$R/lib/"
ln -s lib "$R/lib64"      # where this C library looks
cp "$W"/base/bin/* "$W/kbsys" "$W/kb/kirabako" "$R/usr/bin/"
cp "$KB_BUSYBOX" "$R/bin/busybox"
echo "$VERSION" > "$R/etc/kirabako/version"
chmod 755 "$R/init" "$R"/usr/bin/* "$R"/bin/busybox "$R"/lib/ld-linux-aarch64.so.1
# one name for every BusyBox tool
while read -r a; do [ "$a" = busybox ] || ln -sf busybox "$R/bin/$a"; done < "$HERE/busybox.applets"

python3 "$HERE/kbimage.py" cpio "$R" "$W/ramdisk.gz"
python3 "$HERE/kbimage.py" boot "$W/base/boot.img" "$W/ramdisk.gz" "$W/boot.img"

echo "== card"
C="$W/card"; rm -rf "$C"; mkdir -p "$C"/{Games,Update,Palettes,Kirabako}
sed 's/$/\r/' "$HERE/card-README.txt" > "$C/README.txt"
sed 's/$/\r/' "$HERE/../pad.cfg.example" > "$C/Kirabako/pad.cfg.example"
sed 's/$/\r/' "$HERE/card-LICENSES.txt" > "$C/Kirabako/LICENSES.txt"
python3 "$HERE/kbimage.py" logo "$C/bootlogo.bmp"
: > "$C/.metadata_never_index"      # macOS: do not fill the card with a search index
cp "$W"/kb/cartridges/*.kbx "$C/Games/"
for g in "$@"; do cp "$g" "$C/Games/"; done
F="$W/fat.img"; rm -f "$F"; truncate -s "${CARD_MB}M" "$F"
mkfs.vfat -F 32 -s 8 -n KIRABAKO -i 4B495241 "$F" >/dev/null
( cd "$C" && mcopy -s -i "$F" .metadata_never_index README.txt bootlogo.bmp Games Update Palettes Kirabako ::/ )
python3 "$HERE/kbimage.py" disk "$W/base" "$W/boot.img" "$F" "$W/kirabako-rg-cubexx.img"
python3 "$HERE/kbimage.py" check "$W/kirabako-rg-cubexx.img"
gzip -9nc "$W/kirabako-rg-cubexx.img" > "$OUT/kirabako-rg-cubexx.img.gz"

echo "== update file"
U="$W/update"; rm -rf "$U"; mkdir -p "$U/etc" "$U/usr/bin"
cp -r "$R/etc/." "$U/etc/"; rm -f "$U/etc/kirabako/version"
cp "$R/usr/bin/kirabako" "$R/usr/bin/kbsys" "$U/usr/bin/"
python3 "$HERE/kbimage.py" kbu "$U" "$VERSION" "$OUT/kirabako-update-$VERSION.kbu"
( cd "$OUT" && sha256sum kirabako-rg-cubexx.img.gz "kirabako-update-$VERSION.kbu" )

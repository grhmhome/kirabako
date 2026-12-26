#!/usr/bin/env bash
# Builds the Kirabako overlay for KNULLI on the Anbernic RG CubeXX (and other KNULLI H700 handhelds).
#
#   platform/rg-cubexx/build-overlay.sh [outdir]
#
# Output (default platform/rg-cubexx/dist/):
#   kirabako           the aarch64 program (Linux, glibc ≥ 2.38 when built on a current Ubuntu, no SDL needed)
#   overlay            an ext4 image in KNULLI's overlay format: copy it to the SD card as /boot/overlay
#                      on the KNULLI partition (make-sd-image.sh does this for you)
#   SHA256SUMS
#
# Needs a Linux machine (or VM) with an aarch64 cross compiler and e2fsprogs:
#   Debian/Ubuntu: sudo apt install gcc-aarch64-linux-gnu e2fsprogs
# On an arm64 Linux machine the native compiler works too: CC=gcc platform/rg-cubexx/build-overlay.sh
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
OUT="${1:-$HERE/dist}"
CC="${CC:-aarch64-linux-gnu-gcc}"
command -v "$CC" >/dev/null || { echo "need $CC (sudo apt install gcc-aarch64-linux-gnu)"; exit 1; }
command -v mkfs.ext4 >/dev/null || command -v /sbin/mkfs.ext4 >/dev/null || { echo "need mkfs.ext4 (e2fsprogs)"; exit 1; }
MKFS="$(command -v mkfs.ext4 || echo /sbin/mkfs.ext4)"
ARCH="$("$CC" -dumpmachine)"
case "$ARCH" in aarch64*) ;; *) echo "$CC builds for $ARCH, not aarch64"; exit 1;; esac

mkdir -p "$OUT"
BUILD="$(mktemp -d)"
CC="$CC" "$ROOT/platform/handheld/build-arm64.sh" "$BUILD"
cp "$BUILD/kirabako" "$OUT/kirabako"

# overlay tree: files land in KNULLI's root filesystem (in RAM) at every boot
STAGE="$(mktemp -d)"
trap 'rm -rf "$STAGE" "$STAGE.conf" "$BUILD"' EXIT
cp -a "$HERE/overlay/." "$STAGE/"
mkdir -p "$STAGE/usr/bin" "$STAGE/usr/share/kirabako"
install -m 0755 "$OUT/kirabako" "$STAGE/usr/bin/kirabako"
chmod 0755 "$STAGE/etc/init.d/S31emulationstation"
cp "$ROOT/README.md" "$HERE/README.md" "$STAGE/usr/share/kirabako/" 2>/dev/null || true
# the example cartridges (packed by build-arm64.sh)
mkdir -p "$STAGE/usr/share/kirabako/cartridges"
cp "$BUILD"/cartridges/*.kbx "$STAGE/usr/share/kirabako/cartridges/"
printf '%s\n' "$(git -C "$ROOT" describe --always --dirty 2>/dev/null || echo 'Kirabako') built $(date -u '+%Y-%m-%d %H:%M UTC')" \
    > "$STAGE/usr/share/kirabako/VERSION"
# files must belong to root inside the image (cp -p keeps owners when KNULLI copies them into place)
if [ "$(id -u)" = 0 ]; then chown -R 0:0 "$STAGE"; fi
rm -f "$OUT/overlay"
truncate -s 16M "$OUT/overlay"
# 16 MB is plenty. Only ext4 features that the H700's Linux 4.9 kernel understands (no metadata_csum_seed,
# orphan_file, 64bit...), so KNULLI's initrd can mount it and knulli-save-overlay can still write to it.
printf "[defaults]\n" > "$STAGE.conf"
MKE2FS_CONFIG="$STAGE.conf" "$MKFS" -q -F -t ext4 -L overlay -b 4096 -I 256 \
    -O none,ext_attr,resize_inode,dir_index,filetype,extent,flex_bg,sparse_super,large_file,dir_nlink,extra_isize \
    -E root_owner=0:0 -d "$STAGE" "$OUT/overlay"
( cd "$OUT" && sha256sum kirabako overlay > SHA256SUMS )
echo "built $OUT/overlay"
cat "$OUT/SHA256SUMS"

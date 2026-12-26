#!/usr/bin/env bash
# Builds the Raspberry Pi bundle: platform/raspberry-pi/dist/kirabako-pi/ and kirabako-pi.tar.gz
#   bin/kirabako        the console program (64-bit ARM, Cortex-A53, glibc >= 2.38)
#   cartridges/*.kbx    the example cartridges
#   files/              the systemd service, start script, USB card helper, udev rule, sudo rule
#   install.sh, uninstall.sh, README.md, VERSION
# Needs Linux with an aarch64 cross compiler (sudo apt install gcc-aarch64-linux-gnu), or run it on the Pi itself
# with CC=gcc (sudo apt install gcc).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
OUT="${1:-$HERE/dist}"
B="$OUT/kirabako-pi"
rm -rf "$B"
mkdir -p "$B/bin" "$B/files"
BUILD="$(mktemp -d)"
trap 'rm -rf "$BUILD"' EXIT
"$ROOT/platform/handheld/build-arm64.sh" "$BUILD"
cp "$BUILD/kirabako" "$B/bin/kirabako"
cp -r "$BUILD/cartridges" "$B/cartridges"
cp "$HERE"/files/* "$B/files/"
cp "$HERE/install.sh" "$HERE/uninstall.sh" "$HERE/README.md" "$B/"
chmod 0755 "$B/bin/kirabako" "$B/install.sh" "$B/uninstall.sh" "$B"/files/kirabako-start "$B"/files/kirabako-after \
           "$B"/files/kirabako-copylog "$B"/files/kirabako-card "$B"/files/kirabako-zram
printf '%s\n' "$(git -C "$ROOT" describe --always --dirty 2>/dev/null || echo 'Kirabako') built $(date -u '+%Y-%m-%d %H:%M UTC')" > "$B/VERSION"
chmod 0644 "$B"/files/*.service "$B"/files/*.rules "$B"/files/*.sudoers
( cd "$OUT" && tar -czf kirabako-pi.tar.gz kirabako-pi && sha256sum kirabako-pi.tar.gz > SHA256SUMS )
echo "built $B and $OUT/kirabako-pi.tar.gz"
cat "$OUT/SHA256SUMS"

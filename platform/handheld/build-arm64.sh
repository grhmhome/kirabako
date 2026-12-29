#!/usr/bin/env bash
# Builds the Kirabako console program for 64-bit ARM Linux devices (Cortex-A53: RG CubeXX, Raspberry Pi 3B) and
# packs the example cartridges. Used by platform/rg-cubexx/build-overlay.sh and platform/raspberry-pi/build.sh.
#
#   platform/handheld/build-arm64.sh OUTDIR
#
# Output: OUTDIR/kirabako (stripped, needs glibc >= 2.38) and OUTDIR/cartridges/*.kbx
# Needs an aarch64 cross compiler (Debian/Ubuntu: sudo apt install gcc-aarch64-linux-gnu) or, on an arm64 Linux
# machine (a Raspberry Pi included), the native one: CC=gcc platform/handheld/build-arm64.sh OUTDIR
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
OUT="${1:?usage: build-arm64.sh OUTDIR}"
CC="${CC:-aarch64-linux-gnu-gcc}"
command -v "$CC" >/dev/null || { echo "need $CC (sudo apt install gcc-aarch64-linux-gnu)"; exit 1; }
ARCH="$("$CC" -dumpmachine)"
case "$ARCH" in aarch64*) ;; *) echo "$CC builds for $ARCH, not aarch64"; exit 1;; esac

mkdir -p "$OUT/cartridges"
SRC=("$ROOT/engine/core/kb_core.c" "$ROOT/engine/core/kb_png.c" "$ROOT/engine/core/kb_platform.c" "$ROOT/engine/core/kb_device.c"
     "$ROOT/engine/audio/kb_audio.c" "$ROOT/engine/audio/kb_song.c" "$ROOT/engine/renderer3d/kb_3d.c" "$ROOT/engine/renderer3d/kb_obj.c" "$ROOT/engine/core/kb_math.c" "$ROOT/engine/palette/kb_palette.c"
     "$ROOT/engine/graphics/kb_surface.c" "$ROOT/engine/graphics/kb_gfx2d.c" "$ROOT/engine/debug/kb_debug.c"
     "$ROOT/engine/input/kb_input.c" "$ROOT/engine/hal/hal_common.c" "$ROOT/engine/hal/hal_headless.c"
     "$ROOT/engine/hal/kb_handheld.c" "$ROOT/engine/hal/hal_linuxdev.c"
     "$ROOT/engine/core/kb_json.c" "$ROOT/engine/core/kb_cart.c" "$ROOT/engine/graphics/kb_image.c" "$ROOT/engine/graphics/kb_png_write.c"
     "$ROOT/engine/game/kb_game.c" "$ROOT/engine/audio/kb_vorbis.c"
     "$ROOT/runtime/kb_runtime.c" "$ROOT/runtime/kb_lua.c" "$ROOT/runtime/kb_native.c" "$ROOT/runtime/kb_rt_assets.c" "$ROOT/runtime/kb_mark.c"
     "$ROOT/os/os.c" "$ROOT/os/os_ui.c" "$ROOT/os/os_library.c" "$ROOT/os/os_settings.c" "$ROOT/os/os_carts.c" "$ROOT/os/os_themes.c" "$ROOT/os/os_bench.c"
     "$ROOT/os/apps/palette_lab.c" "$ROOT/os/apps/palette_studio.c" "$ROOT/os/apps/mini_apps.c" "$ROOT/os/apps/game_util.c" "$ROOT/os/apps/demos.c"
     "$ROOT/os/apps/game_blockfall.c" "$ROOT/os/apps/game_quest.c" "$ROOT/os/apps/game_delve.c" "$ROOT/os/apps/game_bunker.c"
     "$ROOT/platform/handheld/handheld_main.c" "$ROOT/platform/handheld/input_test.c")
# vendored code (Lua 5.4, stb_vorbis) is compiled on its own, without -Werror
VOBJ="$(mktemp -d)"
trap 'rm -rf "$VOBJ"' EXIT
VENDOR=("$ROOT/engine/audio/stb_vorbis_impl.c" "$ROOT"/third_party/lua-5.4.7/*.c)
i=0
for f in "${VENDOR[@]}"; do "$CC" -std=c11 -O2 -mcpu=cortex-a53 -ffp-contract=off -w -I"$ROOT/engine/include" -include "$ROOT/runtime/kb_lua_config.h" -c "$f" -o "$VOBJ/v$i.o"; i=$((i+1)); done
# Cortex-A53 tuning; -ffp-contract=off keeps the pixels identical to the simulator's
"$CC" -std=c11 -O2 -mcpu=cortex-a53 -ffp-contract=off -Wall -Wextra -Werror -Wno-unused-parameter \
      -I"$ROOT/engine/include" -I"$ROOT/engine/graphics" -I"$ROOT/engine/renderer3d" -I"$ROOT/os" -I"$ROOT/os/apps" \
      -I"$ROOT/runtime" -I"$ROOT/third_party/lua-5.4.7" \
      '-DKIRABAKO_PLATFORM="linux"' '-DKIRABAKO_ARCH="arm64"' \
      -o "$OUT/kirabako" "${SRC[@]}" "$VOBJ"/*.o -lm -lpthread -ldl
STRIP="${CC%gcc}strip"
command -v "$STRIP" >/dev/null && "$STRIP" "$OUT/kirabako" || strip "$OUT/kirabako" 2>/dev/null || true
echo "built $OUT/kirabako ($(wc -c < "$OUT/kirabako") bytes)"

# the example cartridges, packed with the host's kirabako-pack (built on the fly)
PACK="$(mktemp -d)"
trap 'rm -rf "$VOBJ" "$PACK"' EXIT
HOSTCC="${HOSTCC:-cc}"
"$HOSTCC" -std=c11 -O1 -w -I"$ROOT/engine/include" '-DKIRABAKO_PLATFORM="linux"' '-DKIRABAKO_ARCH="host"' -o "$PACK/kirabako-pack" \
    "$ROOT/tools/kirabako_pack.c" "$ROOT/engine/core/kb_json.c" "$ROOT/engine/core/kb_cart.c" "$ROOT/engine/graphics/kb_image.c" "$ROOT/engine/graphics/kb_png_write.c" \
    "$ROOT"/runtime/*.c "$ROOT"/third_party/lua-5.4.7/*.c -I"$ROOT/runtime" -I"$ROOT/third_party/lua-5.4.7" -include "$ROOT/runtime/kb_lua_config.h" \
    "$ROOT/engine/game/kb_game.c" "$ROOT/engine/audio/kb_vorbis.c" "$ROOT/engine/audio/stb_vorbis_impl.c" \
    "$ROOT"/engine/core/kb_core.c "$ROOT"/engine/core/kb_png.c "$ROOT"/engine/core/kb_platform.c "$ROOT"/engine/core/kb_device.c \
    "$ROOT"/engine/audio/kb_audio.c "$ROOT"/engine/audio/kb_song.c "$ROOT"/engine/renderer3d/kb_3d.c "$ROOT"/engine/renderer3d/kb_obj.c "$ROOT"/engine/core/kb_math.c "$ROOT"/engine/palette/kb_palette.c \
    "$ROOT"/engine/graphics/kb_surface.c "$ROOT"/engine/graphics/kb_gfx2d.c "$ROOT"/engine/debug/kb_debug.c \
    "$ROOT"/engine/input/kb_input.c "$ROOT"/engine/hal/hal_common.c "$ROOT"/engine/hal/hal_headless.c "$ROOT"/engine/hal/kb_handheld.c \
    -I"$ROOT/engine/graphics" -I"$ROOT/engine/renderer3d" -lm -lpthread -ldl
for c in lantern-hop ring-run dewdrop-maze comet-circuit; do
    "$PACK/kirabako-pack" pack "$ROOT/games/cartridges/$c" "$OUT/cartridges/$c.kbx" > /dev/null
done
echo "packed $(ls "$OUT/cartridges" | wc -l) cartridges into $OUT/cartridges"

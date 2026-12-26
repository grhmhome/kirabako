#!/usr/bin/env bash
# Build the headless engine + tests + simulator + bench with only a C compiler (no CMake, no SDL2),
# then run every test. Useful on minimal Linux/ARM boxes. Paths with spaces are fine.
# Usage: scripts/build-nocmake.sh [outdir]
# Cross-testing: CC=aarch64-linux-gnu-gcc RUNNER="qemu-aarch64 -L /usr/aarch64-linux-gnu" TARGET_ARCH=arm64 scripts/build-nocmake.sh
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:-$ROOT/build-nocmake}"
CC="${CC:-cc}"
RUN=(); [ -n "${RUNNER:-}" ] && read -r -a RUN <<< "$RUNNER"
ARCH="${TARGET_ARCH:-$(uname -m)}"; case "$ARCH" in aarch64|arm64) ARCH=arm64;; armv7l|armhf) ARCH=armhf;; esac
OS="$(uname -s | tr 'A-Z' 'a-z')"; [ "$OS" = darwin ] && OS=macos
CFLAGS=(-std=c11 -O2 -g -ffp-contract=off -Wall -Wextra -Werror -Wno-unused-parameter
        -I"$ROOT/engine/include" -I"$ROOT/engine/graphics" -I"$ROOT/engine/renderer3d" -I"$ROOT/tests" -I"$ROOT/emulator" -I"$ROOT/os" -I"$ROOT/os/apps"
        -I"$ROOT/runtime" -I"$ROOT/third_party/lua-5.4.7"
        "-DKIRABAKO_PLATFORM=\"$OS\"" "-DKIRABAKO_ARCH=\"$ARCH\"")
VENDOR_CFLAGS=(-std=c11 -O2 -g -ffp-contract=off -w -fPIC -I"$ROOT/engine/include" -include "$ROOT/runtime/kb_lua_config.h")
ENGINE=("$ROOT/engine/core/kb_core.c" "$ROOT/engine/core/kb_png.c" "$ROOT/engine/core/kb_platform.c"
        "$ROOT/engine/audio/kb_audio.c" "$ROOT/engine/audio/kb_song.c" "$ROOT/engine/renderer3d/kb_3d.c" "$ROOT/engine/renderer3d/kb_obj.c" "$ROOT/engine/core/kb_math.c" "$ROOT/engine/palette/kb_palette.c"
        "$ROOT/engine/graphics/kb_surface.c" "$ROOT/engine/graphics/kb_gfx2d.c" "$ROOT/engine/debug/kb_debug.c"
        "$ROOT/engine/input/kb_input.c" "$ROOT/engine/hal/hal_common.c" "$ROOT/engine/hal/hal_headless.c"
        "$ROOT/engine/hal/kb_handheld.c" "$ROOT/engine/core/kb_device.c"
        "$ROOT/engine/core/kb_json.c" "$ROOT/engine/core/kb_cart.c" "$ROOT/engine/core/kb_cart_check.c" "$ROOT/engine/graphics/kb_image.c" "$ROOT/engine/graphics/kb_png_write.c"
        "$ROOT/engine/game/kb_game.c" "$ROOT/engine/audio/kb_vorbis.c"
        "$ROOT/runtime/kb_runtime.c" "$ROOT/runtime/kb_lua.c" "$ROOT/runtime/kb_native.c" "$ROOT/runtime/kb_rt_assets.c" "$ROOT/runtime/kb_mark.c")
[ "$OS" = linux ] && ENGINE+=("$ROOT/engine/hal/hal_linuxdev.c")
ENGINE+=("$ROOT/os/os.c" "$ROOT/os/os_ui.c" "$ROOT/os/os_library.c" "$ROOT/os/os_settings.c" "$ROOT/os/os_carts.c" "$ROOT/os/os_themes.c" "$ROOT/os/os_bench.c"
         "$ROOT/os/apps/palette_lab.c" "$ROOT/os/apps/palette_studio.c" "$ROOT/os/apps/mini_apps.c"
         "$ROOT/os/apps/game_util.c" "$ROOT/os/apps/demos.c" "$ROOT/os/apps/game_blockfall.c" "$ROOT/os/apps/game_quest.c"
         "$ROOT/os/apps/game_delve.c" "$ROOT/os/apps/game_bunker.c")
VENDOR=("$ROOT/engine/audio/stb_vorbis_impl.c")
for f in "$ROOT"/third_party/lua-5.4.7/*.c; do VENDOR+=("$f"); done
TESTS=(test_palette test_gfx2d test_enforcement test_input test_core test_audio test_song test_sim test_os test_display test_3d test_games test_handheld
       test_cart test_runtime test_os_carts test_math test_golden test_sdk test_docs)
SIMSRC=("$ROOT/emulator/sim_panel.c")
LIBS=(-lm); [ "$OS" = linux ] && LIBS+=(-lpthread -ldl)
mkdir -p "$OUT/obj"
echo "compiler: $("$CC" --version | head -1)  target: $OS-$ARCH"
# one library for everything (each file compiled once)
OBJS=()
i=0
for f in "${ENGINE[@]}"; do o="$OUT/obj/e$i.o"; "$CC" "${CFLAGS[@]}" -c "$f" -o "$o"; OBJS+=("$o"); i=$((i+1)); done
for f in "${VENDOR[@]}"; do o="$OUT/obj/v$i.o"; "$CC" "${VENDOR_CFLAGS[@]}" -c "$f" -o "$o"; OBJS+=("$o"); i=$((i+1)); done
rm -f "$OUT/libkirabako.a"
"${AR:-ar}" rcs "$OUT/libkirabako.a" "${OBJS[@]}"
LIB=("$OUT/libkirabako.a")
# the native test cartridge (a shared library that only sees the kb_native_api table)
EXT=so; [ "$OS" = macos ] && EXT=dylib
"$CC" "${CFLAGS[@]}" -fPIC -shared -fvisibility=hidden -o "$OUT/kb_test_native_cart.$EXT" "$ROOT/tests/native_cart.c"
for t in "${TESTS[@]}"; do
  extra=(); [ "$t" = test_sim ] && extra=("${SIMSRC[@]}")
  defs=("-DKB_TEST_DATA_DIR=\"$ROOT/tests/data\"" "-DKB_TEST_NATIVE_CART=\"$OUT/kb_test_native_cart.$EXT\"" "-DKB_SOURCE_DIR=\"$ROOT\"")
  "$CC" "${CFLAGS[@]}" "${defs[@]}" -o "$OUT/$t" "$ROOT/tests/$t.c" ${extra[@]+"${extra[@]}"} "${LIB[@]}" "${LIBS[@]}"
done
"$CC" "${CFLAGS[@]}" "-DKB_SOURCE_DIR=\"$ROOT\"" -o "$OUT/kirabako-bench" "$ROOT/tests/bench_frame.c" "${LIB[@]}" "${LIBS[@]}"
"$CC" "${CFLAGS[@]}" -o "$OUT/kirabako-shots" "$ROOT/tests/shots.c" "${LIB[@]}" "${LIBS[@]}"
"$CC" "${CFLAGS[@]}" -o "$OUT/kirabako-sim" "$ROOT/emulator/sim_main.c" "${SIMSRC[@]}" "${LIB[@]}" "${LIBS[@]}"
"$CC" "${CFLAGS[@]}" -o "$OUT/kirabako" "$ROOT/platform/handheld/handheld_main.c" "$ROOT/platform/handheld/input_test.c" "${LIB[@]}" "${LIBS[@]}"
"$CC" "${CFLAGS[@]}" -o "$OUT/kirabako-run" "$ROOT/tools/kirabako_run.c" "${LIB[@]}" "${LIBS[@]}"
"$CC" "${CFLAGS[@]}" -o "$OUT/kirabako-pack" "$ROOT/tools/kirabako_pack.c" "${LIB[@]}" "${LIBS[@]}"
"$CC" "${CFLAGS[@]}" -o "$OUT/kirabako-convert" "$ROOT/tools/kirabako_convert.c" "${LIB[@]}" "${LIBS[@]}"
"$CC" "${CFLAGS[@]}" "-DKB_SOURCE_DIR=\"$ROOT\"" -o "$OUT/kirabako-new" "$ROOT/tools/kirabako_new.c" "${LIB[@]}" "${LIBS[@]}"
fail=0
cd "$OUT"
for t in "${TESTS[@]}"; do ${RUN[@]+"${RUN[@]}"} "./$t" || fail=1; done
${RUN[@]+"${RUN[@]}"} ./kirabako-sim --headless --frames 300 --validate-every-frame --screenshot "$OUT/sim_smoke.png" || fail=1
${RUN[@]+"${RUN[@]}"} ./kirabako-sim --headless --lab --frames 300 --validate-every-frame --screenshot "$OUT/lab_smoke.png" || fail=1
${RUN[@]+"${RUN[@]}"} ./kirabako-pack check "$ROOT/games/cartridges/lantern-hop" > /dev/null || fail=1
${RUN[@]+"${RUN[@]}"} ./kirabako-run --headless --seed 7 --frames 600 --validate-every-frame \
  --press "START@20-22,RIGHT@60-580,A@90-100,A@150-160,A@230-240,A@300-310,A@380-392,A@460-470" "$ROOT/games/cartridges/lantern-hop" || fail=1
${RUN[@]+"${RUN[@]}"} ./kirabako-run --headless --seed 9 --frames 900 --validate-every-frame \
  --press "A@400-401,A@630-900,RIGHT@700-720" "$ROOT/games/cartridges/comet-circuit" > /dev/null || fail=1
[ ${#RUN[@]} -eq 0 ] && { sh "$ROOT/tests/test_sdk_tools.sh" "$OUT" "$ROOT" || fail=1; }
if [ "$fail" = 0 ]; then echo "ALL TESTS PASSED ($OS-$ARCH)"; else echo "TESTS FAILED"; exit 1; fi

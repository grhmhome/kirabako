#!/usr/bin/env bash
# Builds Kirabako's command-line tools for any x86_64 Linux (nothing to install: the programs are static and need no
# display) and packs them with the documentation and examples: dist/kirabako-linux-x86_64.zip
# Usage: scripts/package-linux.sh [build folder]
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
B="${1:-$ROOT/build-linux}"
TOOLS="kirabako-run kirabako-pack kirabako-new kirabako-convert kirabako-sim kirabako-project"
cmake -S "$ROOT" -B "$B" -DCMAKE_BUILD_TYPE=Release -DKIRABAKO_PORTABLE=ON -DKIRABAKO_WITH_SDL2=OFF -DKIRABAKO_BUILD_TESTS=OFF \
      -DCMAKE_EXE_LINKER_FLAGS=-static >/dev/null
cmake --build "$B" -j"$(nproc)" --target $TOOLS
NAME=kirabako-linux-x86_64
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
D="$OUT/$NAME"
mkdir -p "$D/bin" "$D/docs" "$D/licenses" "$D/sdk" "$D/projects"
for p in $TOOLS; do strip -o "$D/bin/$p" "$B/$p"; done
cp "$ROOT/platform/linux/README.md" "$D/README.md"
cp -R "$ROOT/sdk/template" "$ROOT/sdk/template-3d" "$D/sdk/"
cp -R "$ROOT/games/cartridges" "$ROOT/palettes" "$D/"
cp -R "$ROOT/studio/assets/templates" "$ROOT/studio/assets/examples" "$D/projects/"
for f in CHEATSHEET LUA_API SDK_GUIDE 3D CARTRIDGES LEARN_LUA STUDIO_FILES STUDIO_EVENTS STUDIO_EXAMPLE STUDIO_DEMOS STUDIO_TUTORIAL; do cp "$ROOT/docs/$f.md" "$D/docs/"; done
[ ! -d "$ROOT/docs/images" ] || cp -R "$ROOT/docs/images" "$D/docs/"
cp "$ROOT/studio/st_project.h" "$D/docs/"
cp "$ROOT/LICENSE" "$ROOT/THIRD_PARTY.md" "$D/licenses/"
cp "$ROOT/third_party/lua-5.4.7/LICENSE.txt" "$D/licenses/Lua.txt"
cat "$ROOT/third_party/xiph/ogg/COPYING" "$ROOT/third_party/xiph/vorbis/COPYING" > "$D/licenses/libogg-libvorbis.txt"
mkdir -p "$ROOT/dist"
ZIP="$ROOT/dist/$NAME.zip"
rm -f "$ZIP"
(cd "$OUT" && zip -qr -X "$ZIP" "$NAME")
echo "wrote $ZIP"

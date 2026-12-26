#!/usr/bin/env bash
# Builds Kirabako for Windows (x86_64) with MinGW-w64 and packs it: dist/kirabako-windows-x86_64.zip
# Usage: scripts/package-windows.sh [build folder]      (SDL2_MINGW=folder uses an unpacked SDL2-devel-*-mingw)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
B="${1:-$ROOT/build-windows}"
SDL_VERSION=2.30.9
SDL_SHA256=b188d165dc4a0372042bff3d0c18e9bb90772581e92a7b8b47b521b47714f75c
SDL="${SDL2_MINGW:-$B/deps/SDL2-$SDL_VERSION}"
if [ ! -d "$SDL/x86_64-w64-mingw32" ]; then
  mkdir -p "$B/deps"
  curl -fL -o "$B/deps/sdl2.tar.gz" "https://github.com/libsdl-org/SDL/releases/download/release-$SDL_VERSION/SDL2-devel-$SDL_VERSION-mingw.tar.gz"
  got="$( (sha256sum "$B/deps/sdl2.tar.gz" 2>/dev/null || shasum -a 256 "$B/deps/sdl2.tar.gz") | cut -d' ' -f1)"
  [ "$got" = "$SDL_SHA256" ] || { echo "SDL2's download is not the file expected ($got)"; exit 1; }
  tar -xzf "$B/deps/sdl2.tar.gz" -C "$B/deps"
fi
cmake -S "$ROOT" -B "$B" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$ROOT/cmake/mingw-w64-x86_64.cmake" -DCMAKE_BUILD_TYPE=Release \
      -DKIRABAKO_PORTABLE=ON -DKIRABAKO_BUILD_TESTS=OFF -DSDL2_DIR="$SDL/x86_64-w64-mingw32/lib/cmake/SDL2"
cmake --build "$B"
NAME=kirabako-windows-x86_64
OUT="$(mktemp -d)"
D="$OUT/$NAME"
mkdir -p "$D/engine" "$D/licenses"
for p in "Kirabako Studio" "Kirabako Simulator" kirabako-sim kirabako-run kirabako-pack kirabako-new kirabako-convert; do
  x86_64-w64-mingw32-strip -o "$D/$p.exe" "$B/$p.exe"
done
cp -R "$ROOT/studio/assets/fonts" "$ROOT/studio/assets/examples" "$ROOT/studio/assets/templates" "$ROOT/sdk" "$ROOT/docs" "$ROOT/palettes" "$D/"
cp -R "$ROOT/engine/include" "$D/engine/"
mkdir -p "$D/games" "$D/studio"
cp -R "$ROOT/games/cartridges" "$D/games/"
cp "$ROOT/studio/README.md" "$D/studio/"
if [ -e "$ROOT/platform/rg-cubexx/dist/overlay" ]; then mkdir -p "$D/rg-cubexx"; cp "$ROOT/platform/rg-cubexx/dist/overlay" "$D/rg-cubexx/"; fi
cp "$ROOT/LICENSE" "$ROOT/THIRD_PARTY.md" "$D/licenses/"
cp "$SDL/LICENSE.txt" "$D/licenses/SDL2.txt"
cp "$ROOT/third_party/lua-5.4.7/LICENSE.txt" "$D/licenses/Lua.txt"
cp "$ROOT/third_party/microui/LICENSE" "$D/licenses/microui.txt"
cp "$ROOT/third_party/dr_libs/LICENSE" "$D/licenses/dr_libs.txt"
cp "$ROOT/third_party/jar/LICENSE" "$D/licenses/jar.txt"
cat "$ROOT/third_party/xiph/ogg/COPYING" "$ROOT/third_party/xiph/vorbis/COPYING" > "$D/licenses/libogg-libvorbis.txt"
for f in /usr/share/doc/mingw-w64-common/copyright /usr/share/doc/mingw-w64-x86-64-dev/copyright; do
  if [ -e "$f" ]; then cp "$f" "$D/licenses/MinGW-w64.txt"; break; fi
done
sed 's/$/\r/' "$ROOT/platform/windows/READ ME.txt" > "$D/READ ME.txt"
mkdir -p "$ROOT/dist"
ZIP="$ROOT/dist/$NAME.zip"
[ ! -e "$ZIP" ] || rm "$ZIP"
(cd "$OUT" && zip -qr -X "$ZIP" "$NAME")
echo "wrote $ZIP"

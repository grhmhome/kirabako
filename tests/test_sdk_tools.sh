#!/bin/sh
# The SDK tools end to end: kirabako-new (all three templates), kirabako-convert (image, sheet, tiled, audio,
# palette), and the results opened, checked and played the way the console does.
# usage: tests/test_sdk_tools.sh BUILD_DIR SOURCE_DIR
set -eu
B=$1
SRC=$2
KB_EMU=${KB_EMU:-}   # Wine, for the Windows programs on another system
KB_EXE=${KB_EXE:-}
T="$B/sdk-tools-test"
rm -rf "$T"
mkdir -p "$T"
fail() { echo "FAIL: $*" >&2; exit 1; }

# --- kirabako-new
$KB_EMU "$B/kirabako-new$KB_EXE" --sdk "$SRC/sdk" --developer "Test Person" "$T/star-dash" > /dev/null
grep -q '"id": "com.example.star-dash"' "$T/star-dash/manifest.json" || fail "default id"
grep -q '"name": "Star Dash"' "$T/star-dash/manifest.json" || fail "name from folder"
grep -q '"developer": "Test Person"' "$T/star-dash/manifest.json" || fail "developer"
grep -q 'Star Dash' "$T/star-dash/game/main.lua" || fail "name in main.lua"
$KB_EMU "$B/kirabako-pack$KB_EXE" check "$T/star-dash" > /dev/null
$KB_EMU "$B/kirabako-run$KB_EXE" --headless --frames 120 --validate-every-frame --press "RIGHT@5-100" "$T/star-dash" > /dev/null
$KB_EMU "$B/kirabako-new$KB_EXE" --sdk "$SRC/sdk" --template 3d --name "Rover \"Rally\"" --id dev.test.rover --palette Midnight "$T/rover" > /dev/null
grep -q '"name": "Rover \\"Rally\\""' "$T/rover/manifest.json" || fail "quoted name"
grep -q '"palette": "Midnight"' "$T/rover/manifest.json" || fail "theme palette"
$KB_EMU "$B/kirabako-run$KB_EXE" --headless --frames 120 --validate-every-frame --press "A@5-100,LEFT@20-60" "$T/rover" > /dev/null
$KB_EMU "$B/kirabako-new$KB_EXE" --sdk "$SRC/sdk" --template native --palette "#000000,#222222,#444444,#888888,#ffffff" "$T/nat" > /dev/null
grep -q 'nat.kbx' "$T/nat/Makefile" || fail "native kbx name"
grep -q "KIRABAKO ?= .*/" "$T/nat/Makefile" || fail "native: absolute engine path"
if $KB_EMU "$B/kirabako-new$KB_EXE" --sdk "$SRC/sdk" "$T/rover" > /dev/null 2>&1; then fail "overwrote a folder"; fi
if $KB_EMU "$B/kirabako-new$KB_EXE" --sdk "$SRC/sdk" --id "Bad Id" "$T/bad" > /dev/null 2>&1; then fail "accepted a bad id"; fi
$KB_EMU "$B/kirabako-new$KB_EXE" --sdk "$SRC/sdk" --palette "#000000,#222222,#444444,#888888,#ffffff" "$T/five" > /dev/null
grep -q '"palette": \["#000000", "#222222", "#444444", "#888888", "#ffffff"\]' "$T/five/manifest.json" || fail "five-colour palette"
$KB_EMU "$B/kirabako-pack$KB_EXE" check "$T/five" > /dev/null

# --- kirabako-convert: a full-colour screenshot becomes cartridge art
$KB_EMU "$B/kirabako-run$KB_EXE" --headless --frames 60 --screenshot "$T/photo.png" "$SRC/games/cartridges/ring-run" > /dev/null
mkdir -p "$T/five/art"
for d in none ordered diffuse; do
  $KB_EMU "$B/kirabako-convert$KB_EXE" image "$T/photo.png" "$T/five/art/$d.png" --dither $d --palette "$T/five/manifest.json" > /dev/null
done
$KB_EMU "$B/kirabako-convert$KB_EXE" image "$T/photo.png" "$T/five/art/small.png" --map brightness --size 60x60 > /dev/null
$KB_EMU "$B/kirabako-convert$KB_EXE" sheet "$T/five/art/sheet.png" --cell 16x16 --size 16x16 "$T/photo.png" "$SRC/sdk/template/icon.png" "$SRC/sdk/template-3d/icon.png" > /dev/null
cat > "$T/map.json" <<'JSON'
{"width":3,"height":2,"infinite":false,"tilewidth":8,"tileheight":8,
 "layers":[{"type":"objectgroup","name":"things"},{"type":"tilelayer","name":"floor","width":3,"height":2,"data":[1,0,3,2147483650,5,1]}],
 "tilesets":[{"firstgid":1,"source":"tiles.tsx"}]}
JSON
$KB_EMU "$B/kirabako-convert$KB_EXE" tiled "$T/map.json" "$T/five/art/map.csv" > /dev/null
printf '0,-1,2\n1,4,0\n' > "$T/want.csv"
grep -v '^#' "$T/five/art/map.csv" | cmp -s - "$T/want.csv" || fail "tiled csv"
# a long input path (the header line once overflowed the buffer with one)
LONG="$T/a folder with a rather long name/and another folder with an even longer name/and one more for luck"
mkdir -p "$LONG"
cp "$T/map.json" "$LONG/a-map-with-a-long-file-name-too.json"
$KB_EMU "$B/kirabako-convert$KB_EXE" tiled "$LONG/a-map-with-a-long-file-name-too.json" "$T/long.csv" > /dev/null
grep -v '^#' "$T/long.csv" | cmp -s - "$T/want.csv" || fail "tiled csv from a long path"
$KB_EMU "$B/kirabako-convert$KB_EXE" palette Midnight | grep -q '"palette": \["#' || fail "palette snippet"
# audio: a WAV written by Python-free means — make one with the engine's own tone through kirabako-run is not
# possible, so build a tiny 16-bit stereo WAV by hand (44 header bytes + 4 frames)
printf 'RIFF\064\000\000\000WAVEfmt \020\000\000\000\001\000\002\000\104\254\000\000\020\261\002\000\004\000\020\000data\020\000\000\000\000\020\000\360\000\040\000\340\000\020\000\360\000\040\000\340' > "$T/in.wav"
$KB_EMU "$B/kirabako-convert$KB_EXE" audio "$T/in.wav" "$T/five/art/out.wav" --rate 22050 --mono > /dev/null
[ "$(wc -c < "$T/five/art/out.wav" | tr -d ' ')" -eq 48 ] || fail "audio size"
$KB_EMU "$B/kirabako-pack$KB_EXE" check "$T/five" > /dev/null || fail "converted assets do not check"
if $KB_EMU "$B/kirabako-convert$KB_EXE" image "$T/photo.png" "$T/x.png" --palette NoSuchTheme > /dev/null 2>&1; then fail "accepted a bad palette"; fi

# --- the names the tools print are the ones a cartridge uses, from wherever they run
mkdir -p "$T/star-dash/assets"
$KB_EMU "$B/kirabako-convert$KB_EXE" tiled "$T/map.json" "$T/star-dash/assets/m.csv" | grep -q 'kb.map("assets/m.csv", 8, 8)' || fail "kb.map line"
$KB_EMU "$B/kirabako-convert$KB_EXE" sheet "$T/star-dash/assets/s.png" --cell 16x16 "$SRC/sdk/template/icon.png" | grep -q 'kb.sheet("assets/s.png", 16, 16)' || fail "kb.sheet line"
if [ -z "$KB_EMU" ]; then
  (cd "$T/star-dash/assets" && "$B/kirabako-convert" tiled "$T/map.json" m.csv) | grep -q 'kb.map("assets/m.csv", 8, 8)' || fail "kb.map line from inside assets"
  # on the PATH, with nothing beside it but a copy of the SDK (a download): the templates are still found
  mkdir -p "$T/dl/bin"
  cp "$B/kirabako-new" "$T/dl/bin/"
  cp -R "$SRC/sdk" "$T/dl/"
  (cd "$T" && unset KIRABAKO_SDK && PATH="$T/dl/bin:$PATH" && kirabako-new --template native from-path > /dev/null) || fail "kirabako-new on the PATH"
  grep -q "^KIRABAKO ?= .*/sdk-tools-test/dl\$" "$T/from-path/Makefile" || fail "kirabako-new on the PATH used another SDK"
  grep -q "^KB_BUILD ?= .*/sdk-tools-test/dl/bin\$" "$T/from-path/Makefile" || fail "the Makefile does not know where the programs are"
fi
$KB_EMU "$B/kirabako-new$KB_EXE" --sdk "$SRC/sdk" "$T/my_Space game" > "$T/out"
grep -q '"name": "My Space Game"' "$T/my_Space game/manifest.json" || fail "name from a folder with a space"
grep -q "kirabako-run --watch \".*my_Space game\"" "$T/out" || fail "a path with a space is not in quotes"

# --- kirabako-run: what went wrong and what to do
says() { want=$1; shift; "$@" > "$T/out" 2>&1 && fail "$* should fail"; grep -q -- "$want" "$T/out" || { cat "$T/out" >&2; fail "$*: does not say: $want"; }; }
RUN="$B/kirabako-run$KB_EXE"
says 'run its folder: kirabako-run ".*star-dash"' $KB_EMU "$RUN" --headless "$T/star-dash/game/main.lua"
mkdir -p "$T/dl"
says 'a folder with a manifest.json' $KB_EMU "$RUN" --headless "$T/dl"
says '"A20-30" is not BUTTON@FROM-TO' $KB_EMU "$RUN" --headless --press "UP@1-2,A20-30" "$T/star-dash"
says 'need --headless' $KB_EMU "$RUN" --press "A@1-2" "$T/star-dash"
says 'one cartridge at a time' $KB_EMU "$RUN" --headless "$T/star-dash" "$T/five"
says 'no command called "chekc"' $KB_EMU "$B/kirabako-pack$KB_EXE" chekc "$T/five"

# --- saves: a folder that is not there yet is made; without one a headless run keeps nothing
cat > "$T/star-dash/game/main.lua" <<'LUA'
function init()
  kb.log("before: " .. tostring(kb.load()) .. ", saved: " .. tostring(kb.save("hi")))
end
function draw() kb.cls(1) end
LUA
$KB_EMU "$RUN" --headless --frames 5 --save-dir "$T/new/save folder" "$T/star-dash" > "$T/out" 2>&1   # not into a pipe: grep -q would end it in the middle of saving
grep -q "before: nil, saved: true" "$T/out" || fail "save into a new folder"
$KB_EMU "$RUN" --headless --frames 5 --save-dir "$T/new/save folder" "$T/star-dash" > "$T/out" 2>&1   # not into a pipe: grep -q would end it in the middle of saving
grep -q "before: hi, saved: true" "$T/out" || fail "load"
$KB_EMU "$RUN" --headless --frames 5 "$T/star-dash" 2>&1 | grep -q "before: nil, saved: false" || fail "headless keeps nothing"

# --- kirabako-run --watch: a saved file starts the game again, also after an error and with a broken manifest
if [ -z "$KB_EMU" ]; then
  W="$T/star-dash"
  "$RUN" --headless --watch --frames 2000000000 --save-dir "$W/saves" "$W" > "$W/watch.txt" 2>&1 &   # nor are its messages
  pid=$!
  trap 'kill $pid 2>/dev/null || true' EXIT
  waits() { n=0; until grep -q -- "$1" "$W/watch.txt"; do n=$((n + 1)); [ $n -lt 100 ] || { tail -5 "$W/watch.txt" >&2; fail "--watch: $1"; }; sleep 0.1; done; }
  waits "saved: true"          # the game's own save, inside the folder, is not a change
  cp "$W/manifest.json" "$T/good.json"
  # each file in one step: without a window --watch looks thousands of times a second and would see it half written
  save() { cat > "$T/saving" && mv -f "$T/saving" "$1"; }
  echo 'function draw() kb.oops() end' | save "$W/game/main.lua"
  waits "attempt to call a nil value (field 'oops')"
  echo '{' | save "$W/manifest.json"
  waits "manifest.json line 2"
  save "$W/manifest.json" < "$T/good.json"
  echo 'kb.log("fixed") function draw() kb.cls(2) end' | save "$W/game/main.lua"
  waits "fixed"
  [ "$(grep -c 'starting again' "$W/watch.txt")" -le 5 ] || fail "--watch: starts again without a change"
  if grep -q "removed" "$W/watch.txt"; then fail "--watch: a saved manifest looked like a pulled card"; fi
  kill $pid
fi

# --- numbers that are not: refused at once, not a game that never ends
for bad in -5 abc 0 3x ""; do
  if $KB_EMU "$B/kirabako-run$KB_EXE" --headless --frames "$bad" "$SRC/games/cartridges/ring-run" > /dev/null 2> "$T/err"; then fail "--frames '$bad' was accepted"; fi
  grep -q "whole number" "$T/err" || fail "--frames '$bad': does not say why"
done

# --- kirabako-pack unpack: a .kbx becomes the folder it was made from, and packs to the same bytes again
U="$T/un pack"   # a space in the path
mkdir -p "$U"
$KB_EMU "$B/kirabako-pack$KB_EXE" pack "$T/five" "$U/five.kbx" > /dev/null
$KB_EMU "$B/kirabako-pack$KB_EXE" unpack "$U/five.kbx" > /dev/null || fail "unpack"
diff -r "$T/five" "$U/five" || fail "unpacked files differ"
$KB_EMU "$B/kirabako-pack$KB_EXE" pack "$U/five" "$U/again.kbx" > /dev/null
cmp "$U/five.kbx" "$U/again.kbx" || fail "packing the unpacked folder gives another file"
mkdir "$U/empty"
$KB_EMU "$B/kirabako-pack$KB_EXE" unpack "$U/five.kbx" "$U/empty" > /dev/null || fail "unpack into an empty folder"
echo mine > "$U/five/manifest.json"
if $KB_EMU "$B/kirabako-pack$KB_EXE" unpack "$U/five.kbx" > /dev/null 2>&1; then fail "unpacked over a folder"; fi
[ "$(cat "$U/five/manifest.json")" = mine ] || fail "unpack changed a folder it refused"
if $KB_EMU "$B/kirabako-pack$KB_EXE" unpack "$T/five" "$U/x" > /dev/null 2>&1; then fail "unpacked a folder"; fi
# one wrong byte in the last file: the checksum catches it and nothing is written
size=$(wc -c < "$U/five.kbx" | tr -d ' ')
head -c $((size - 1)) "$U/five.kbx" > "$U/bad.kbx"
printf '\001' >> "$U/bad.kbx"
cmp -s "$U/five.kbx" "$U/bad.kbx" && fail "the damaged copy is not damaged"
if $KB_EMU "$B/kirabako-pack$KB_EXE" unpack "$U/bad.kbx" > /dev/null 2> "$U/err"; then fail "unpacked a damaged .kbx"; fi
grep -q "checksum" "$U/err" || fail "damaged .kbx: does not say checksum"
[ ! -e "$U/bad" ] || fail "a damaged .kbx left files behind"
# a name that climbs out of the folder ("manifest.json" is as long as "../evil.jsonx")
LC_ALL=C sed 's#manifest\.json#../evil.jsonx#' "$U/five.kbx" > "$U/evil.kbx"
if $KB_EMU "$B/kirabako-pack$KB_EXE" unpack "$U/evil.kbx" > /dev/null 2>&1; then fail "unpacked an unsafe path"; fi
[ ! -e "$U/evil.jsonx" ] && [ ! -e "$T/evil.jsonx" ] || fail "wrote outside the folder"
echo "SDK tools: OK"

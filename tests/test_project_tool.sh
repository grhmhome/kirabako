#!/bin/sh
# kirabako-project (Studio projects from the command line) and kirabako-run's ways of looking at a game without a window.
# Usage: tests/test_project_tool.sh BUILD-DIR
set -u
R="$(cd "$(dirname "$0")/.." && pwd)"; B="$1"; T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
fails=0
check() { if eval "$2"; then echo "  ok   $1"; else echo "  FAIL $1"; fails=$((fails + 1)); fi; }
P="$B/kirabako-project"
warned=""; differ=""; failed=""
for d in "$R"/studio/assets/templates/*.kbproj "$R"/studio/assets/examples/*.kbproj; do
    "$P" info "$d" | grep -q warning && warned="$warned $d"
    "$P" tidy "$d" "$T/t.kbproj" >/dev/null && sh "$R/tests/same_files.sh" "$d" "$T/t.kbproj" >/dev/null 2>&1 || differ="$differ $d"
    rm -rf "$T/t.kbproj"
    "$P" export "$d" "$T/out" >/dev/null || failed="$failed $d"
done
check "no warnings for the shipped projects$warned" '[ -z "$warned" ]'
check "saving again gives the same files$differ" '[ -z "$differ" ]'
check "all export$failed" '[ -z "$failed" ] && [ "$(ls "$T"/out/*.kbx | wc -l)" -eq 13 ]'

# what that comparison sees: a missing empty folder is fine, a missing or changed file is not
mkdir -p "$T/c1/art" "$T/c1/empty/er" "$T/c2/art"; echo 1 > "$T/c1/art/x"; echo 1 > "$T/c2/art/x"
check "empty folders do not count" 'sh "$R/tests/same_files.sh" "$T/c1" "$T/c2" && sh "$R/tests/same_files.sh" "$T/c2" "$T/c1"'
echo 2 > "$T/c1/empty/y"; check "a missing file does" '! sh "$R/tests/same_files.sh" "$T/c1" "$T/c2" >/dev/null 2>&1'
rm "$T/c1/empty/y"; echo 2 > "$T/c2/art/x"; check "and a changed one" '! sh "$R/tests/same_files.sh" "$T/c1" "$T/c2" >/dev/null 2>&1'

M="$T/m.kbproj"; cp -r "$R/studio/assets/templates/Platformer.kbproj" "$M"; chmod -R u+w "$M"
hero="$(grep -o '\[0, [0-9]*, [0-9]*\]' "$M"/maps/level-1.json | head -n 1)"; y="$(echo "$hero" | sed 's/.*, \([0-9]*\)\]/\1/')"
sed -i.bak "s/$(echo "$hero" | sed 's/[][]/\\&/g')/$(echo "$hero" | sed "s/$y\]/$((y + 1))]/")/" "$M/maps/level-1.json"
sed -i.bak '0,/"idle": "[^"]*"/s//"idle": "nope"/; s/"ref": "[^"]*"/"ref": "nowhere"/' "$M/project.json"
"$P" info "$M" > "$T/i"
check "an object one pixel inside the floor: says so, and where it should be" 'grep -q "starts inside a solid tile.*y $y is clear" "$T/i"'
check "an animation that is not there" 'grep -q "no animation \"nope\"" "$T/i"'
"$P" export "$M" "$T/o2" > "$T/e"; rc=$?
check "warnings do not stop an export" '[ $rc = 0 ] && grep -q "but see the warnings" "$T/e"'
echo '{' > "$M/project.json"
"$P" info "$M" 2>"$T/err"; rc=$?
check "a broken file: status 1 and which file" '[ $rc = 1 ] && grep -q "project.json" "$T/err"'
"$P" nonsense x 2>/dev/null; check "unknown command: status 2" '[ $? = 2 ]'
"$P" eject "$R/studio/assets/templates/Puzzle.kbproj" "$T/ej" >/dev/null
check "eject" '[ -s "$T/ej/puzzle-code/main.lua" ]'

"$B/kirabako-run" --headless --seed 1 --frames 300 --press "A@60-61,RIGHT@120-280,A@200-215" --sheet "$T/s.png" --shots "$T/shots" --every 50 \
    --wav "$T/a.wav" --report --screenshot "$T/last.png" "$R/games/cartridges/lantern-hop" > "$T/r" 2>/dev/null
check "a sheet" '[ -s "$T/s.png" ]'
check "six pictures, the last the same as the screenshot" '[ "$(ls "$T/shots" | wc -l)" -eq 6 ] && cmp -s "$T/shots/frame-000300.png" "$T/last.png"'
check "five seconds of sound" '[ "$(wc -c < "$T/a.wav")" -eq $((44 + 300 * 735 * 4)) ] && [ "$(head -c 4 "$T/a.wav")" = RIFF ]'
check "a report, with sound in it" 'grep -q "^frames=300  time per frame: average" "$T/r" && ! grep -q "loudest sound: 0%" "$T/r"'
"$B/kirabako-run" --sheet x.png "$R/games/cartridges/lantern-hop" 2>/dev/null; check "a sheet needs --headless" '[ $? = 2 ]'
silent="$(grep -rnE "(then|do|else|function\(\)) *kb\.(tone|sweep)\([^()]*\) *(\$|end|--)" "$R/studio" "$R/games" "$R/sdk" "$R/docs" --include=*.lua --include=*.txt --include=*.md)"
check "no sound that is made and never played$silent" '[ -z "$silent" ]'
if command -v git >/dev/null 2>&1 && git init -q "$T/git" 2>/dev/null; then
    cp "$R/.gitignore" "$T/git/"
    left_out="$(cd "$R" && find games sdk studio docs -type f ! -name .DS_Store ! -path "sdk/native-template/bin/*" | git -C "$T/git" check-ignore --stdin)"
    check "git keeps every picture and source file$left_out" '[ -z "$left_out" ]'
fi
echo "$fails failures"
[ $fails -eq 0 ]

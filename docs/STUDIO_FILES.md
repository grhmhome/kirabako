# Kirabako Studio: the project files

A Studio project is a folder, `My Game.kbproj/`, of JSON, PNG, Lua and WAV files. The Studio makes them, but any program
can: this page says what is in them. Working projects to copy from are in `studio/assets/templates` and
`studio/assets/examples` (in the Linux package: `projects/`).

```sh
kirabako-project info   "My Game.kbproj"                 # what is in it, with the numbers used below
kirabako-project tidy   "My Game.kbproj" /tmp/t.kbproj   # load and save again as the Studio would
kirabako-project export "My Game.kbproj" out             # out/my-game.kbx, checked
kirabako-run --headless --sheet s.png out/my-game.kbx    # play it
```

**Unknown names and values are not errors**: the Studio leaves them out or uses a default. So after writing files by hand,
run `tidy` and compare the two `project.json` files as JSON: whatever is missing or different in the new one was not understood.
`info` and `export` also warn about names that lead nowhere, objects that start inside walls, and maps without a player.

## The folder

| File | |
|---|---|
| `project.json` | everything that is not a file of its own; the lists below say which files belong to the project, in order |
| `sprites/<file>.json` + `.png` | a sprite's settings and its frames |
| `tilesets/<file>.json` + `.png` | a tile set's settings and its tiles |
| `maps/<file>.json` | a map |
| `scripts/<file>.lua` | a Lua script |
| `songs/<file>.json` | a song (the format is in LUA_API.md, *Songs*) |
| `sounds/<file>.wav` | imported audio: 16-bit, mono, 22,050 Hz |
| `models/<file>.obj` | a 3D model |

File names: 1 to 40 of `a-z 0-9 - _`. The names people see are inside the files (at most 47 bytes).
**Numbers that point at things** (a sprite, palette, tile set, map or object type) are positions in the lists of
`project.json`, from 0; `-1` is none. **Names** (`ref`, `music`, `script`, `idle` ...) must match exactly.

## Pictures

An indexed PNG: entries 0 to 4 are the five palette slots (0 darkest, 4 lightest), entry 5 is see-through. Full-colour PNGs
load too, by brightness.

- **Sprite:** frames of `width` × `height` side by side, left to right (a new row only when the picture would be wider than 2048).
- **Tile set:** 16 tiles in a row. The PNG is 16 × `tile_size` wide even with fewer tiles; its height is as many full rows as are needed.

```python
from PIL import Image                                   # rows: strings of "0".."4", "." is see-through
def save(rows, path):
    im = Image.new("P", (len(rows[0]), len(rows)))
    im.putpalette([0x4a,0x10,0x28, 0xc8,0x20,0x3c, 0xf0,0x60,0x9a, 0xff,0xb8,0xd4, 0xff,0xf6,0xfa, 0,0,0] + [0,0,0] * 250)
    im.putdata([5 if c == "." else int(c) for r in rows for c in r])
    im.save(path, transparency=5)
```

## sprites/\<file\>.json

```json
{ "name": "ship", "width": 16, "height": 16, "frames": 2, "palette": 0,
  "origin": [8, 15], "hitbox": [5, 4, 6, 9],
  "animations": [ { "name": "play", "first": 0, "count": 2, "fps": 12, "loop": true } ] }
```

`origin` is the point that sits at the object's x, y (usually the middle of the feet); `hitbox` is x, y, width, height inside
a frame. At most 128 sprites, 64 frames, 16 animations.

## tilesets/\<file\>.json

```json
{ "name": "meadow", "tile_size": 16, "tiles": 32, "palette": 0,
  "solid": "1,1,0,0, ...one 0 or 1 for each tile...",
  "flags": { "2": ["one-way"], "3": ["ladder"], "4": ["water"] },
  "autotiles": [16],
  "animated": [ { "width": 1, "fps": 2, "frames": [4, 15] } ] }
```

- Built-in flags: `one-way` (stand on it, jump up through it; not solid), `ladder`, `water`, `hazard`, `slippery`, `bouncy`, `breakable`, `goal`
  (touching it finishes the map). The project's own are in `project.json` → `flags`: `{ "name": "hint", "script": "hint" }`.
- `autotiles`: the first tile of each set of 16. In a set, tile *first + m* is the one for a cell whose neighbours in the same
  set are m = up 1 + right 2 + down 4 + left 8. (`{ "first": 32, "tiles": 47 }` is a set that looks at corners too.) Files
  hold the finished tiles, so a program that writes maps chooses the shape itself.

## maps/\<file\>.json

```json
{ "name": "Meadow", "width": 30, "height": 15, "tileset": 0, "palette": 0, "background": 4,
  "music": "Theme", "show_name": true,
  "transition": { "kind": "fade", "colour": 0, "time": 4 },
  "script": "",
  "layers": { "back": ["0,0,0,..."], "main": ["2,2,0,..."], "front": ["0,0,0,..."] },
  "objects": [ [0, 40, 207], [3, 200, 175] ] }
```

- A **cell** is 0 for empty, otherwise **the tile's number + 1**. Each layer has `height` strings of `width` numbers; a layer that
  is left out is empty. Only `main` stops things.
- `objects`: `[object type, x, y]`, x and y in map pixels, where the sprite's origin goes. **To stand on a tile whose top
  edge is at pixel Y, an object goes at y = Y - 1** (with the origin on the sprite's last row, as in the example above): for a floor in
  row 13 of 16-pixel tiles, 13 × 16 - 1 = 207. An object that starts inside a solid tile falls through it.
- `background`: the palette slot behind everything. Transition kinds: `none fade dither wipe iris`; `time` in tenths of a second.
- Optional: `"areas": [{ "name": "gate", "at": [10, 4], "size": [3, 2] }]` in cells (for the trigger `reach`), `"particles": "rain"`
  (weather), and `"backgrounds"`: pictures behind the map, each
  `{ "sprite": 5, "at": [0, 40], "move": [30, 0], "drift": [-6, 0], "repeat": [true, false], "front": false }` (`move`: percent of the camera's).
- A **3D map** has `world` instead of layers: `size` [across, deep, high], `blocks` (one list of rows for each height, `.` is
  empty, letters are materials), things, sky, camera. See `Pebble Cup.kbproj` and `3D garden.kbproj`.

The screen shows 240 × 240 pixels: 15 × 15 tiles of 16. The camera follows the player.

## project.json

| Key | |
|---|---|
| `format`, `format_version` | `"kirabako-studio-project"`, `1` |
| `name`, `id`, `developer`, `version`, `description` | `id` like `com.yourname.game`, `version` like `1.0.0` |
| `type` | `game`, `app` or `demo` |
| `icon` | `{ "palette": 0, "rows": [16 strings of 16: "." or "0".."4"] }` |
| `defaults` | sizes that new things start with in the Studio |
| `palettes` | `{ "name": "...", "colors": [five "#rrggbb", dark to light] }`, up to 16 |
| `sprites`, `tilesets`, `maps`, `songs` | file names without the ending. **The game plays the maps in this order** |
| `scripts` | `{ "name": "ship", "file": "ship" }` |
| `flags`, `objects`, `sfx`, `audio`, `tunes`, `variables`, `events` | below |
| `title`, `ending` | the title and end screens: `on`, `title`, `line`, `prompt`, `sprite`, `anim`, `scale`, `size`, `palette`, `background`, `ink`, `music`, `score` |
| `menus` | `pause`, `lives` (0 = no lives), `title_menu`, `saves`, `autosave`, `title_items` |
| `dialogues`, `look`, `particles`, `hud`, `cutscenes`, `materials3d`, `models`, `player_settings`, `language` | copy from the examples |

Words on screens and in messages can hold `{score}` and `{variable name}`.

### objects

```json
{ "name": "hero", "sprite": 0, "behaviour": "platformer", "speed": 90, "jump": 52, "gravity": 60,
  "value": 0, "range": 0, "idle": "idle", "move": "walk", "script": "" }
```

| `behaviour` | | Uses |
|---|---|---|
| `platformer` | the player: walks, jumps with A, climbs, swims | `speed` (pixels a second), `jump` (pixels high), `gravity` (tenths of pixels a second²) |
| `topdown` | the player: walks in eight directions | `speed` |
| `patrol` | an enemy that walks to and fro | `speed`, `gravity`, `health` |
| `chaser` | an enemy that comes when it sees the player | `speed`, `range` (pixels), `health` |
| `collectible` | is collected when touched | `value` (score) |
| `hazard` | hurts when touched | |
| `lift` | carries whoever stands on it | `speed`, `range`, `way`: 0 across, 1 up and down, 2 in a circle |
| `shot` | flies until it hits | `speed`, `range`, `way`: 0 hurts enemies, 1 the player, 2 both |
| `checkpoint` | the player starts again from here | |
| `none` | scenery, or anything a script moves | |

`idle` and `move` are animation names of the sprite. A map needs one player object to be playable with these behaviours
(a script on a `none` object can do without).

### events

```json
{ "for": "object", "index": 4, "when": "touch", "param": 0,
  "if": { "var": "keys", "op": ">=", "value": 1 },
  "do": [ { "do": "sound", "ref": "win" }, { "do": "message", "a": 20, "text": "Open!" }, { "do": "next_map" } ] }
```

`for`: `game` (index 0), `map` (its number), `object` (its type's number). `if` is optional; `var` may be `score`; `op`: `= ~= < > <= >=`.
What each does is in [STUDIO_EVENTS.md](STUDIO_EVENTS.md).

| `when` | `param` |
|---|---|
| `start`, `frame`, `touch`, `talk`, `becomes` (needs `if`), `removed` | 0 |
| `timer` | tenths of a second between runs |
| `button` | 0 A, 1 B, 2 UP, 3 DOWN, 4 LEFT, 5 RIGHT, 6 START, 7 SELECT |
| `reach` (maps) | the number of the area |
| `none_left` (game, maps) | the object type's number |

| `do` | |
|---|---|
| `score` | `a` points |
| `set_var`, `add_var` | `ref` the variable, `a` the number |
| `message` | `text`, `a` tenths of a second |
| `sound` | `ref` the name of one of the project's sounds; or no `ref` and `a` a built-in one: 0 jump, 1 coin, 2 hit, 3 power-up, 4 explosion, 5 blip, 6 door, 7 thunder |
| `music` | `ref` a tune, song or audio file (empty: stop) |
| `move`, `teleport`, `speed` | `a`, `b`: by so many pixels, to that place, pixels a second |
| `spawn` | `ref` the object type, `a`, `b` the offset |
| `remove`, `hurt`, `next_map`, `win`, `save`, `checkpoint` | |
| `go_map` | `ref` the map's name |
| `set_tile` | `a`, `b` the cell, `c` the tile's number (-1 empty) |
| `wait`, `shake` | `a` tenths of a second |
| `flash` | `a` the slot, `b` tenths of a second |
| `fade` | `a` 0 out, 1 back in; `b` the slot; `c` tenths |
| `cycle` | slots `a` to `b`, `c` frames a step (0 stops) |
| `particles`, `stop_particles` | `ref`; `a`, `b` the offset |
| `dialogue`, `cutscene` | `ref` its name |
| `shoot` | `ref` an object with the behaviour `shot`; `a` 0 facing, 1 at the player, 2 up, 3 down, 4 left, 5 right; `b` at most so many at once |
| `else` | the actions after it run when `if` is not true |
| `lua` | `text`: one line of Lua |

### Sounds

```json
"sfx":   [ { "name": "zap", "wave": "saw", "freq": [900, 700], "envelope": [0, 20, 60], "duty": 50,
             "vibrato": [50, 300], "arp": [0, 0], "volume": 25 } ],
"tunes": [ { "name": "Theme", "bpm": 120, "steps": 32, "channels": [
             { "wave": "square", "volume": 45, "decay": 0, "notes": "67,1,70,0,...", "effects": "0:vibrato" }, ...4 in all... ] } ]
```

Waves: `square triangle saw sine noise`. `freq` start and end in Hz; `envelope` milliseconds of fade in, hold, fade out; `arp` semitones,
after so many milliseconds. A tune has four channels of `steps` numbers (four steps to a beat, at most 256): 0 rest, 1 the note before
goes on, 24 to 96 a MIDI note (60 is middle C).

`variables`: `{ "name": "keys", "value": 0, "show": true }`.

## Scripts

A script belongs to an object, a map or a tile flag: functions `on_start(self)`, `on_update(self)`, `on_touch(self, player)` and others, with
`self.x`, `self.vx`, `game.player`, `game.add_score(...)`, and all of `kb.*`. The list is the cheat sheet at the end of
[LEARN_LUA.md](LEARN_LUA.md); the examples' `scripts/` folders show it in use. `kirabako-project eject` writes a project out as a plain Lua
cartridge, with the game runtime to read.

## Every field

`studio/st_project.h` (in the Linux package: `docs/st_project.h`) has every limit and what each value means, as comments.

# Lua API

Kirabako cartridges are written in **Lua 5.4**. Everything the console offers is in the global table `kb`. The same
functions on one page, for looking something up: [CHEATSHEET.md](CHEATSHEET.md).
The example cartridge `games/cartridges/lantern-hop/` uses most of it; `sdk/template/` is a minimal start.
New to Lua? Start with [LEARN_LUA.md](LEARN_LUA.md): lessons for people who have never written code.

```lua
local x = 120

function init()               -- once, after the script has loaded
  kb.palette("Kawaii")
end

function update()             -- 60 times a second
  if kb.btn("LEFT") then x = x - 1 end
  if kb.btn("RIGHT") then x = x + 1 end
end

function draw()               -- once per frame
  kb.cls(0)
  kb.circfill(x, 120, 10, 4)
  kb.text("HELLO", 4, 4, 3)
end
```

The screen is **240 × 240** (`kb.W`, `kb.H`). Colours are palette slots **0 to 4**; `-1` (`kb.TRANSPARENT`) means
"see-through" where that makes sense. Coordinates may be fractional; they are rounded down. Any wrong argument (a
colour 7, an unknown button, a missing file, a setting that does not exist such as `colour` for `colors`) stops the cartridge with an error screen that names the file and line.
Drawing outside the screen, or a sheet cell that does not exist, is not an error: nothing is drawn.

In the tables, `[...]` marks what may be left out: `kb.text(s, x, y [, c [, scale]])` can be called with three, four or
five arguments. Functions of the console are called with a dot (`kb.cls(0)`), those of a thing you made with a colon
(`img:draw(x, y)`).

## Game loop and scenes

| | |
|---|---|
| `init()` | Called once after the entry script ran. |
| `update()` | 60 times a second. |
| `draw()` | Once per frame. Write it exactly like this: Lua tells `draw` and `Draw` apart, and without it the screen stays empty. |

Scenes are an optional way to organise screens. Once a scene is active, its functions are used instead of the global
`update` and `draw`.

| | |
|---|---|
| `kb.scene.add(name, scene)` | `scene` is a table with any of `enter`, `update`, `draw`, `leave` (each receives the scene table). |
| `kb.scene.go(name [, opts])` | Switch scene (asking again for the scene already being switched to changes nothing). `opts.transition`: `"dither"` (default), `"wipe"`, `"iris"` or `"none"`; `opts.frames` (default 16) per half; `opts.color` (default 0). The first `go` switches at once. |
| `kb.scene.current()` | Name of the active scene, or `nil`. |
| `kb.transition(kind, t [, color])` | Draw a transition covering amount `t` (0..1) yourself; `kind` as in `opts.transition`, `color` default 0. |

## Drawing

| | |
|---|---|
| `kb.cls([c])` | Clear (inside the clip rectangle) to colour `c` (default 0). |
| `kb.pset(x, y, c)` / `kb.pget(x, y)` | Set / read one pixel (`pget` returns -1 outside the screen or for see-through). |
| `kb.line(x0, y0, x1, y1, c)` | Line. |
| `kb.rect(x, y, w, h, c)` / `kb.rectfill(x, y, w, h, c)` | Rectangle outline / filled. |
| `kb.circ(x, y, r, c)` / `kb.circfill(x, y, r, c)` | Circle outline / filled. |
| `kb.tri(x0, y0, x1, y1, x2, y2, c)` | Filled triangle. |
| `kb.text(s, x, y [, c [, scale]])` | Text in the built-in 5×7 font (cell 6×8; `scale` 1..8; default colour 4). Text is UTF-8: besides ASCII the font has the accented letters of the languages written in Latin letters (é ñ ß Ø ł ő ş ...) and signs like « » “ ” € ¿ ¡; anything else shows as ?. Returns the width. |
| `kb.textc(s, cx, y [, c [, scale]])` | Text centred on `cx`. |
| `kb.textwidth(s [, scale])` | Width of `s` in pixels. |
| `kb.camera([x, y])` | Offset subtracted from everything drawn (no arguments: reset). |
| `kb.clip([x, y, w, h])` | Only draw inside this rectangle (no arguments: whole screen). |
| `kb.pal([from, to])` | Draw colour `from` as `to` (`to` may be -1 to hide it). No arguments: reset. |
| `kb.fillp([pattern [, alt]])` | 4×4 fill pattern for shapes: set bits draw `alt` (default see-through). No arguments: off. |
| `kb.dither(level)` | A pattern for `fillp`: level 0 (none) .. 16 (all). |

## Palette

| | |
|---|---|
| `kb.palette(name)` | Use a built-in theme (`"Kawaii"`, `"Midnight"`, ...). |
| `kb.palette({"#RRGGBB", ...})` | Use your own five colours. |
| `kb.get_palette()` | The five colours in use, as `{"#rrggbb", ...}`: a theme's too. Needs engine 0.1.1. |
| `kb.cycle(first, last, frames [, dir])` | Rotate slots `first..last` every `frames` frames. Returns a handle (up to 4 at once). |
| `kb.cycle_stop([handle])` | Stop one cycle (its colours stay where they turned to), or all (every colour back in its slot). |
| `kb.backdrop(c)` | Slot shown wherever the final picture is see-through (default 0). |

The manifest's `palette` is applied before `init()`. Whatever you do, the screen can never show a sixth colour.

## Pictures, sprite sheets and animation

| | |
|---|---|
| `kb.image(path)` | Load a PNG from the cartridge (see *Pictures* below). |
| `kb.new_image(w, h)` | A blank (see-through) image, up to 1024 × 1024. |
| `kb.target([img])` | Draw into `img` instead of the screen; no argument: back to the screen. Resets after every `update`/`draw`. |
| `img:width()`, `img:height()` | Size. |
| `img:draw(x, y [, flip])` | Draw it (see-through pixels skipped). `flip`: `kb.FLIP_H`, `kb.FLIP_V`, both (3), or `true` for horizontal. |
| `img:region(sx, sy, sw, sh, x, y [, flip])` | Draw part of it. |
| `img:scaled(sx, sy, sw, sh, x, y, w, h [, flip])` | Draw part of it stretched to `w × h` (nearest pixel). |
| `img:rotated(cx, cy, angle [, scale [, flip]])` | Draw it rotated (radians, clockwise) around its centre, placed at `cx, cy`; `scale` up to 16 (default 1). |
| `img:pget(x, y)`, `img:pset(x, y, c)` | Read / write one pixel of the image. |
| `kb.sheet(img_or_path, w, h)` | Cut a picture into `w × h` cells, numbered left to right, top to bottom from 0. |
| `sheet:draw(n, x, y [, flip [, wc, hc]])` | Draw cell `n` (or a block of `wc × hc` cells starting there). |
| `kb.spr(sheet, n, x, y [, flip [, wc, hc]])` | Same as `sheet:draw`. |
| `sheet:count()`, `sheet:cell_size()` | Number of cells; cell width and height. |
| `kb.anim(frames [, ticks [, loop]])` | An animation over cell numbers (1 to 64 of them), each shown for `ticks` updates (default 8), e.g. `kb.anim({6, 7}, 6)`; `loop` defaults to `true`. |
| `anim:update()` | Advance one tick (call it in `update`). |
| `anim:frame()`, `anim:done()`, `anim:reset()` | Current cell; finished (non-looping only); restart. |
| `anim:draw(sheet, x, y [, flip])` | Draw the current cell. |

### Pictures

PNG files of any kind work (up to 2048 × 2048). Colours become slots in one of two ways:

- **Indexed PNG whose pixels only use palette entries 0–4:** the entry number *is* the Kirabako slot. Draw with a
  5-colour palette in your art program (plus a fully transparent entry if you like) and you are in exact control.
- **Anything else:** brightness picks the slot (black 0, dark 1, middle 2, light 3, white 4), so art drawn in five
  greys maps exactly and other art still works.

Pixels with alpha below 128 are see-through.

## Tile maps and collision

| | |
|---|---|
| `kb.map(path [, tw [, th]])` | Load a CSV map. `tw` and `th` are the size of a tile in pixels: default 8, and `th` the same as `tw`. |
| `kb.new_map(w, h [, tw [, th]])` | An empty map (all -1), up to 1024 × 1024 cells; tiles as in `kb.map`. |
| `map:get(cx, cy)`, `map:set(cx, cy, v)` | Read / change a cell (-1 = empty; tiles 0..1023). |
| `map:size()`, `map:tile_size()` | Size in cells; cell size in pixels. |
| `map:draw(sheet [, x, y [, cx, cy, cw, ch]])` | Draw cells with the sheet (tile *n* = sheet cell *n*). Only visible cells are drawn. |
| `map:solid(tile_or_list [, on])` | Mark tile numbers as solid (walls, floors). |
| `map:show(tile [, as])` | Draw every cell that holds `tile` as tile `as` from now on (`-1`: not at all; nothing: as itself again). The cells keep their number, so what is solid stays solid. For animated tiles: `map:show(12, 12 + kb.frame() // 10 % 4)`. |
| `map:edges(on)` | Does the outside of the map count as solid? (default `true`). |
| `map:solid_at(px, py)` | Is that map pixel solid? |
| `map:hits(x, y, w, h)` | Does the box touch anything solid? |
| `map:move(x, y, w, h, dx, dy)` | Move a box through the map, sliding along walls: returns `x, y, hit_x, hit_y`. Moves X first, then Y, and stops flush against walls. |
| `kb.overlap(ax, ay, aw, ah, bx, by, bw, bh)` | Do two boxes overlap? |
| `kb.circles(ax, ay, ar, bx, by, br)` | Do two circles overlap? |
| `kb.inside(px, py, x, y, w, h)` | Is a point in a box? |

CSV maps: one row per line, numbers separated by commas; an empty field or -1 is an empty cell; lines starting with
`#` are comments.

## Particles

```lua
local fx = kb.particles(256)      -- up to 256 at once
function update()
  if kb.btnp("A") then
    fx:emit(120, 120, 20, { colors = {4, 3, 2}, speed_min = 0.5, speed_max = 2, gravity = 0.05, life = 30 })
  end
  fx:update()
end
function draw()
  kb.cls(0)
  fx:draw()
end
```

`emit` settings (all optional): `angle` (radians) and `spread` (how far to either side of it; default pi, so all
directions), `speed_min` and `speed_max` (pixels per tick, default 0.5 and 2; `speed` sets both), `gravity` (default 0.05),
`drag` (0..1, default 0.02), `life_min` and `life_max` (ticks, default 20 and 40; `life` sets both), `size` (1..8,
default 1), `jitter` (random start offset, default 0), `colors` (1–4 slots, shown in order over each particle's life;
default `{4, 3, 2}`).

| | |
|---|---|
| `kb.particles([max])` | A particle system holding up to `max` particles at once (1..8192, default 256). |
| `fx:emit(x, y [, n [, settings]])` | Starts `n` particles (default 10) at `x, y` with the settings above. Returns how many there was room for. |
| `fx:update()`, `fx:draw()` | Move them one tick (in `update`); draw them (in `draw`). |
| `fx:sheet(sheet [, frames])` | Draw every particle of this system as a picture: the sheet's cells `0` to `frames - 1`, one after another over its life, centred on it (nothing: coloured squares again). |
| `fx:count()`, `fx:clear()` | How many are flying; take them all away. |

## 3D

The full guide, with how shading through five colours works and what to expect, is [3D.md](3D.md).

| | |
|---|---|
| `kb.d3.camera(ex, ey, ez, tx, ty, tz [, ux, uy, uz])` | Where the camera is and what it looks at (up defaults to +y). |
| `kb.d3.perspective([fov [, near [, far]]])` | Field of view in **degrees** (default 60, 0.1, 100). |
| `kb.d3.ortho([height [, near, far]])` | Parallel projection showing `height` units. |
| `kb.d3.light(dx, dy, dz [, ambient [, diffuse]])` | Direction *towards* the light; defaults 0.25 and 0.75. |
| `kb.d3.fog([start, end])` | Darken with distance: normal light up to `start`, none (each material's darkest level) at `end`. No arguments: off. |
| `kb.d3.viewport(x, y, w, h)` | Draw the next pass into part of the target. |
| `kb.d3.begin()` | Start a pass into the current target (screen or `kb.target` image); clears depth. Needed before drawing, once per `draw`. |
| `kb.d3.draw(mesh, material [, t])` | `t` is a `kb.mat4()` or a table `{x, y, z, rx, ry, rz, s / sx, sy, sz}` (radians). |
| `kb.d3.billboard(x, y, z, w, h, sheet, n [, brightness [, bottom]])` | A camera-facing sprite (cell `n`), depth-tested and fogged; `brightness` default 1; `bottom` true: `x, y, z` is the middle of its lower edge, not of the picture. Also `(..., image [, brightness [, bottom]])`. |
| `kb.d3.project(x, y, z)` | Screen position and distance of a point, or `nil` if it is behind the camera. |
| `kb.d3.stats()` | `{triangles, culled, pixels}` drawn since `begin`. |
| `kb.shape.cube([size])` | A cube (default 1). |
| `kb.shape.sphere([r [, segments [, rings]]])` | A sphere (defaults 0.5, 16, 12). |
| `kb.shape.torus([R [, r [, segments [, sides]]]])` | A ring: `R` to the middle of the tube, `r` the tube (defaults 1, 0.3, 24, 12). |
| `kb.shape.plane([w [, d [, repeat]]])` | A floor facing up (defaults 1, `w`, 1); `repeat` is how often a texture repeats along it. |
| `kb.shape.teapot([detail])` | The Utah teapot (detail 2..10, default 6). |
| `kb.model(path)` | Load an OBJ model from the cartridge. |
| `kb.new_mesh(vertices, triangles)` | Vertices `{x, y, z [, u, v]}` (or named fields, with `nx, ny, nz` for normals); triangles `{a, b, c}` (1-based, counter-clockwise front). |
| `mesh:counts()`, `mesh:bounds()` | Vertices and triangles; min x, y, z, max x, y, z. |
| `kb.material([settings])` | How a surface is coloured: `kb.material({ colors = {1, 4} })`. Settings: `colors = {lo, hi}` (default `{1, 4}`) or `color = c`; `texture = img` with `steps` (0..8, default 3) and `floor` (default 0); `flat`, `two_sided`, `unlit` (`true`: on), `dither = false`; `lut = {...}` (see 3D.md). |
| `kb.mat4()` | A matrix that changes nothing yet. |
| `kb.transform([x, y, z [, rx, ry, rz [, s]]])` | A matrix that scales, turns and then moves, like the table in `kb.d3.draw`. |
| `m:translate(x, y, z)`, `m:rotate_x(a)`, `m:rotate_y(a)`, `m:rotate_z(a)`, `m:scale(s [, sy, sz])` | Add a step in the matrix's own space (this changes `m`) and return `m`, so they can be chained. |
| `m:reset()`, `m:copy()` | Back to changing nothing; a second matrix like it. |
| `m:mul(other)` | A new matrix: `other` first, then `m`. |
| `m:point(x, y, z)` | Where a point ends up: returns `x, y, z`. |

Meshes count towards the cartridge's memory limit like pictures and sounds.

## Buttons

`"UP" "DOWN" "LEFT" "RIGHT" "A" "B" "C" "L" "R" "START" "SELECT"` (also as constants: `kb.A`, `kb.LEFT`, ...).

| | |
|---|---|
| `kb.btn(b)` | Held. |
| `kb.btnp(b)` | Pressed this frame. |
| `kb.btnr(b)` | Released this frame. |
| `kb.btnrep(b)` | Pressed, or repeating while held (for menus). |

Holding **START + SELECT** for a second always returns to the OS; the cartridge cannot block it.

## Sound

| | |
|---|---|
| `kb.sound(path)` | Load a WAV (8- or 16-bit PCM, mono or stereo) or an Ogg Vorbis file (more than two channels are mixed to stereo). |
| `snd:play([volume [, pan [, loop]]])` | Play it on the effects bus. Returns a voice number. `volume` 0..1 (default 1), `pan` -1..1 (default 0), `loop` `true` to repeat it. |
| `snd:length()` | Seconds. |
| `snd:loop(from [, to])` / `snd:loop()` | When it loops (`snd:play(v, p, true)` or `kb.music(snd)`), repeat only the part from `from` to `to` seconds, after playing what comes before it once: an intro, then the loop. With no arguments it loops the whole sound again. |
| `kb.music(snd [, volume])` / `kb.music()` | Loop a sound on the music bus (`volume` default 1) / stop the music. |
| `kb.stop([voice])` | Stop one voice, or all sound effects. |
| `kb.playing(voice)` | Is it still playing? |
| `kb.tone(wave, hz, seconds [, volume])` | Make a sound (it is **not played yet**: `kb.tone("square", 440, 0.1):play()`, or keep it and play it many times). `wave` is `"square"`, `"triangle"`, `"saw"`, `"sine"` or `"noise"`; `hz` 20..20000, up to 10 seconds, `volume` default 0.5. |
| `kb.sweep(wave, hz_from, hz_to, seconds [, volume])` | A sliding tone; also needs `:play()`. |

Sixteen voices play at once; music and effects have separate volume settings in the OS.

## Songs

A song is notes, not recorded sound: the engine's synthesiser plays them as the music, so a song costs a few
kilobytes. Kirabako Studio's music editor (Sound tab → Songs) makes them; any program can write the file below.

| | |
|---|---|
| `kb.song(path)` | Load a song (a JSON file, below; its samples are loaded from the cartridge too). |
| `song:play([volume [, beat]])` | Play it as the music (one music at a time: it replaces `kb.music`'s), from a beat (0: the start). |
| `song:length()` / `song:seconds([beat])` / `song:bpm()` | Its length in beats / in seconds at its own tempo (with a beat: the time from the start to there; tempo changes are counted) / the tempo it starts with. |
| `song:marker(name)` | The beat of a named marker (`"chorus"`), or nil. |
| `song:tracks()` | How many tracks it has. |
| `song:notes(track)` | Every note of a track (its number, or its name), in order: a list of `{ beat, length, pitch, vel }` (beats; MIDI pitch, 60 is middle C). Nil if there is no such track. A muted track is a good place for a music game's chart. |
| `kb.song_beat()` | Where the playing song is, in beats from the start (a number with a fraction), or nil when none plays. This is the clock for a music game: compare it with the beats your notes are on. |
| `kb.song_playing()` | Is a song playing? A song without a loop stops after its last note. |
| `kb.song_stop()` | Stop it (`kb.music()` stops it too). |
| `kb.song_tempo([bpm])` | The tempo now; with a number (20..400) changes it while playing (0: back to the song's). A song with tempo changes keeps them, all faster or slower alike. |
| `kb.song_mute(track [, on])` | Mute (default) or unmute (`false`) a track (1..8) while playing — music that changes with the game. |
| `kb.song_jump(to)` | Go to a beat (a number) or a marker (its name; returns false for a marker that does not exist). |
| `kb.song_volume([v])` | The song's volume, 0..1 (default 1). |

```lua
local music = kb.song("songs/level.json")
local danger, hits = false, 0
function init() music:play() end
function update()
  if danger then kb.song_mute(4, false) else kb.song_mute(4, true) end   -- drums only in danger
  local b = kb.song_beat()
  if b and kb.btnp("A") and math.abs(b - math.floor(b + 0.5)) < 0.1 then hits = hits + 1 end   -- on the beat
end
```

**The song file** (`"kirabako_song": 1`; the Studio writes and reads the same): `bpm` (20..400), `beats_per_bar`
(1..16), `length` (ticks; 48 ticks a beat), `loop` (true/false), `loop_start` and `loop_end` (ticks; `loop_end` 0 is
the end), `markers` (a list of `{ "name", "tick" }`, up to 16), `tempos` (optional: tempo changes inside the song, a list
of `{ "tick", "bpm" }`, up to 32) and `tracks` (up to 8), each:

```json
{ "name": "Lead", "volume": 0.8, "pan": 0, "mute": false,
  "instrument": { "wave": "square", "pulse": 0.5, "attack": 0.005, "decay": 0.12, "sustain": 0.7, "release": 0.12,
                  "slide": 0, "slide_time": 0, "vibrato": 0, "vibrato_hz": 5, "vibrato_delay": 0 },
  "notes": "0 24 60 100  24 24 64 100  48 48 67 110" }
```

`wave` is `square` (with `pulse`, the high part of each wave, 0.05..0.95), `triangle`, `saw`, `sine`, `noise` or
`sample` (then `"sample": "sounds/kick.wav"`, a WAV or Ogg file in the cartridge, `root`: the MIDI note it plays at its
own speed, and `loop_start` / `loop_end` in sample frames for held notes). Times are in seconds, `sustain` is a level
(0..1; 0 makes a sound that fades by itself, like a drum), `slide` starts each note that many semitones away and
`vibrato` is in semitones. `notes` is four numbers per note: start and length in ticks, MIDI note (60 is middle C),
velocity (1..127). Every track sounds up to eight notes at once (chords). Numbers out of range are limited; a file
that is not a song is an error with the line.

## Files, saving and the rest

| | |
|---|---|
| `kb.read(path)` | A file from the cartridge, as a string. |
| `kb.exists(path)` | Is there such a file in the cartridge? |
| `kb.save(string)` | Keep up to 64 KB for next time (per cartridge id). Returns `true` if it was written, `false` if not (a full card, or a test run with `kirabako-run --headless`, which keeps nothing without `--save-dir`). |
| `kb.load()` | What was saved, or `nil`. |
| `kb.rnd([n])` | Random number 0 ≤ r < n (default 1). |
| `kb.rndi(a, b)` | Random whole number from a to b. |
| `kb.seed(n)` | Make the random numbers repeatable. |
| `kb.frame()`, `kb.time()` | Updates since start; seconds since start. |
| `kb.perf()` | `{fps, frame_ms, avg_ms, dropped}`: frames per second, milliseconds the last frame took (update + draw), the average over the last second, and update ticks dropped because the console fell behind. Show it, or let the player choose a detail level with it; do not let it change the game itself (it differs between machines). |
| `kb.info()` | `{id, name, version, developer, engine}`. |
| `kb.log(...)` / `print(...)` | Write to the console log (simulator: the terminal and the F2 panel). |
| `kb.quit()` | Back to the OS. |

`require("name")` loads `name.lua` from the entry script's folder (`require("enemies.bat")` loads
`enemies/bat.lua`); results are cached like standard Lua.

## Deterministic maths

`math.sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `exp`, `log` and the `^` operator use Kirabako's own maths, so a
cartridge computes exactly the same numbers on every console (the C library's versions can differ in the last bit
between macOS and Linux). They are accurate to within a few units in the last place (`^` with a fractional exponent
to within about 50). `math.random` is seeded by the console; `kb.seed(n)` / `math.randomseed(n)` make it repeatable.

## The sandbox

Each cartridge runs in its own Lua state with the `string`, `table`, `math`, `utf8` and `coroutine` libraries and
the basic functions. It has **no** `io`, `os`, `package` or `debug` library, no `dofile`/`loadfile`/`string.dump`,
`load` accepts text only (never precompiled bytecode), and `collectgarbage` only offers `"collect"`, `"count"`,
`"step"` and `"isrunning"`. A cartridge can read its own files and its own save, and nothing else on the console.

Limits (an error screen appears when one is hit; the console keeps running):

- **Memory:** 64 MB per cartridge, counting Lua data *and* the pictures, sounds, maps and particle pools it loads.
- **Time:** each call to `init`, `update` or `draw` may run about 20 million Lua instructions (`init` and the
  loading of the script ten times that). An endless loop becomes *"took too long ..."*; a `pcall` cannot hide it.
  Long-running C functions (one huge `string.rep` or pattern match) are bounded by memory rather than by this count.

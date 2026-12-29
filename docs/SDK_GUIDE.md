# Kirabako SDK guide

Everything you need to go from an empty folder to a cartridge running on a Kirabako: the tools, the workflow, the
asset pipeline and how to keep a game fast and correct on small hardware. Every function on one page:
[CHEATSHEET.md](CHEATSHEET.md). The reference pages are
[LUA_API.md](LUA_API.md) (every `kb.*` function), [3D.md](3D.md) (the renderer) and [CARTRIDGES.md](CARTRIDGES.md)
(the format, SD cards, installing).

## 1. The tools

Build the project once (see [BUILDING.md](BUILDING.md)); the tools land in `build/`:

| Tool | What it does |
|---|---|
| `kirabako-new` | Starts a cartridge from a template: Lua, Lua + 3D, or native C. |
| `kirabako-run` | Plays a cartridge folder or `.kbx` in a window, or headless for tests and screenshots. Given no cartridge, it plays `game.kbx` (or a `game` folder) beside it, or in `../Resources` inside a Mac app, with saving on: that is how Kirabako Studio's standalone games work. |
| `kirabako-sim` | The whole console: the OS, the Library and the SD card slot (`--card` puts your cartridge in it). |
| `kirabako-pack` | `check` validates a cartridge (manifest, every asset decoded); `pack` makes the `.kbx`; `unpack` turns one back into a folder; `info` describes one. |
| `kirabako-project` | Kirabako Studio projects without the Studio: `info`, `export` to a `.kbx`, `tidy`, `eject` to a Lua cartridge. |
| `kirabako-convert` | Turns ordinary assets into cartridge-ready ones: pictures, sprite sheets, Tiled maps, WAV audio, palettes. |
| **Palette Studio** | An app on the console itself (Library → Applications): design a five-colour palette and export it. |

Put `build/` on your `PATH`, or call the tools with their path (`./build/kirabako-new`). The examples below assume they are
on the path; for this terminal window, from Kirabako's folder:

```sh
export PATH="$PWD/build:$PATH"
```

## 2. A new cartridge in one minute

```sh
kirabako-new star-dash                        # a Lua game in ./star-dash
kirabako-run --watch star-dash                # play it (arrows, Z = A, X = B, Return = START)
```

Leave the window open, change something in `star-dash/game/main.lua` (the 1 in `kb.cls(1)` is the background's colour) and
save: the game starts again with the change.

`kirabako-new` fills in the manifest for you:

```sh
kirabako-new --template 3d --name "Rover Rally" --id com.yourname.rover-rally \
             --developer "Your Name" --palette Midnight rover-rally
kirabako-new --template native my-demo        # C, with a Makefile (not sandboxed: see CARTRIDGES.md)
```

| Option | |
|---|---|
| `--template` | `lua` (default, a 2D game), `3d` (a small `kb.d3` scene to build on) or `native` |
| `--name` | Shown in the Library. Default: from the folder name (`star-dash` → "Star Dash") |
| `--id` | Reverse-domain id, unique per game: `com.yourname.game`. Saves are kept per id |
| `--developer` | You |
| `--palette` | A built-in theme name, or five colours `"#1a1c2c,#3b5d38,#7ba05b,#a7d8ef,#fff1d0"` |
| `--sdk DIR` | Where the templates are, if the tool cannot find them next to itself or in the source tree |

The new folder is opened the way the console opens cartridges before the tool finishes, so it always starts valid.

A Lua cartridge looks like this:

```
star-dash/
  manifest.json        id, name, palette, controls ... (CARTRIDGES.md has every field)
  icon.png             16 × 16, shown in the Library
  game/main.lua        init(), update(), draw() — or scenes with kb.scene
  game/*.lua           more code: require("enemies") loads game/enemies.lua
  assets/              pictures, sounds, maps, models (make this folder when you have the first one)
```

## 3. The loop: edit, run, check

1. Keep `kirabako-run --watch star-dash` open and edit: it starts the game again whenever a file in the folder is saved
   (Lua, pictures, maps, the manifest, a C library that `make` has built), with the same random numbers as before, so what
   changes is what you changed. Without `--watch`, **F5** in the window does the
   same. Errors appear on the console screen and in the terminal with the file and line; `kb.log(...)` / `print(...)` go to
   the terminal.
2. `kirabako-pack check star-dash` before you share anything: it decodes every picture, sound, map, song and model,
   compiles every Lua file without running it, and reports problems with names.
3. Try it inside the real OS: `kirabako-sim --card star-dash` puts it in the simulator's SD card slot (Cmd/Ctrl + I
   inserts and removes the card). Launching asks for confirmation, and pulling the card closes the game, like on a
   device.

### Testing without a window

`kirabako-run` can play scripted input and check every frame:

```sh
kirabako-run --headless --frames 600 --validate-every-frame --press "A@20-21,RIGHT@60-400" star-dash
kirabako-run --headless --frames 300 --screenshot shot.png star-dash
kirabako-run --headless --press-file inputs.txt --frames 2000 star-dash
```

Without `--frames` it stops after 300. Such a run keeps no saved games, so it is the same every time; `--save-dir DIR` gives
it a folder for them.

`--sheet FILE` makes one picture of the game every `--every N` frames (default 60), `--shots DIR` the same as separate files,
`--wav FILE` records the sound, and `--report` prints the time a frame takes. `kirabako-project` does the same service for Studio
projects: see [STUDIO_FILES.md](STUDIO_FILES.md).

`--press` holds buttons over frame ranges (`BUTTON@FROM-TO`, inclusive; the first frame is 0, when `kb.frame()` is 1, so
`A@10-12` is down while `kb.frame()` is 11 to 13); `--press-file` reads the same list from a
file (commas, spaces or new lines), handy for long recorded runs. `--validate-every-frame` fails if any frame breaks
the five-colour rule; `--seed N` makes `kb.rnd` repeatable. With the same seed and input, a cartridge draws the
same pixels on every Kirabako (the maths is deterministic), so a screenshot or a checksum makes a good regression
test.

## 4. Pictures

The console shows palette **slots** 0–4. A PNG becomes slots in one of two ways: an indexed PNG whose pixels use
entries 0–4 maps exactly; anything else maps by brightness (black 0 … white 4). `kirabako-convert image` turns any
picture into an exact indexed PNG for your palette. The examples from here on are run inside the cartridge's folder, and
the folder for the results has to be there:

```sh
cd star-dash
mkdir -p assets
kirabako-convert image photo.png assets/title.png --palette manifest.json --size 240x240 --dither ordered
kirabako-convert image hero.png assets/hero.png --palette Kawaii
kirabako-convert image logo.png assets/logo.png --map brightness
```

| Option | |
|---|---|
| `--palette` | A theme name, five colours, or a `manifest.json` (uses that cartridge's palette) |
| `--map nearest` | Each pixel becomes the closest palette colour (default). Best when your art already uses the palette's hues |
| `--map brightness` | Dark → slot 0 … light → slot 4, whatever the hues. Best for art that must work in **any** palette (cartridges that let the player change themes) |
| `--dither none` | Flat areas (default): pixel art, logos |
| `--dither ordered` | A fixed 4 × 4 pattern, the console's own look: gradients and photos that stay calm when they move |
| `--dither diffuse` | Error diffusion: the most detail for still pictures, but it shimmers if the picture scrolls or animates |
| `--size WxH` | Resize first (averaging when shrinking) |
| `--alpha N` | Pixels with alpha below N become see-through (default 128) |

The output's palette entries are your five colours plus a see-through sixth, so it opens correctly in any art
program and you can keep editing it there.

**Sprite sheets.** Draw frames as separate files and pack them into one sheet of fixed-size cells:

```sh
kirabako-convert sheet assets/sprites.png --cell 16x16 --palette manifest.json walk1.png walk2.png jump.png
```

Cells are numbered left to right, top to bottom from 0, in the order you list the files (the tool prints them).
Load the sheet with `kb.sheet("assets/sprites.png", 16, 16)` and draw cell 2 with `sheet:draw(2, x, y)`.

**Tips for five colours**

- Keep slot 0 the darkest and slot 4 the lightest. Built-in themes do, players' themes do, and 3D shading assumes it.
- Outline sprites in slot 0 or 1 so they read against busy backgrounds.
- Two neighbouring slots dithered 50/50 make a sixth "colour"; `kb.fillp(kb.dither(8))` does it in code.

## 5. Palettes and Palette Studio

A cartridge names its palette in `manifest.json`: `"palette": "Kawaii"` (a built-in theme) or five colours
`"palette": ["#1a1c2c", "#3b5d38", "#7ba05b", "#a7d8ef", "#fff1d0"]`. `kb.palette(...)` can change it while the game
runs.

**Palette Studio** (Library → Applications, on the simulator and on devices) is the place to design one. The whole
screen is drawn in the palette you are editing, so you see it live on real menus, a scene, a shaded ball and every
50/50 mix of two slots.

| Button | |
|---|---|
| Left / Right | Choose a slot |
| Up / Down | Choose red, green or blue |
| A / B | More / less (hold to speed up) |
| L / R | Start from the previous / next built-in theme |
| C | Next preview |
| START | Menu: save, load, use as system theme, sort dark → light, export, delete |
| SELECT (hold) | Show the console's own theme, to compare (or to rescue an unreadable palette) |

It warns when the slots are not in dark → light order and shows the contrast of slot-4 text on slot 0 (4.5:1 or
more reads comfortably). **Export** shows the manifest line on screen and writes it to `palette-<name>.json` in the
console's data folder (on the simulator, the folder shown in Settings → About; on the RG CubeXX,
`Kirabako` on the Kirabako card, `/userdata/system/kirabako/` with KNULLI). Saved palettes are kept in `palettes.txt` there, up to a hundred.

**As the console's own look:** the menu line *Use as system theme* does it at once, and Settings → Theme lists your saved
palettes before the built-in themes (marked Y). So are palette files (`.hex`, `.gpl`, `.pal`, `.txt`, `.json`) in the folder `palettes` in the console's data folder; on the Kirabako card for the RG CubeXX it is `Palettes`, next
to `Games`. Every palette is
taken: the colours are ordered dark → light for the menus, of more than five the console uses five (darkest, lightest and
three between), and of fewer some twice. **C** in the theme list renames one, on the card too. If a theme makes the menus
impossible to read, delete `settings.cfg` in the data folder: the standard settings and colours are back, palettes stay.

`kirabako-convert palette NAME` prints any palette and its manifest line on your computer.

## 6. Maps

Draw levels in [Tiled](https://www.mapeditor.org) (free): an orthogonal map, **Tile Layer Format: CSV**, not
infinite, with a tileset whose image is your sprite sheet. Save as JSON, then:

```sh
kirabako-convert tiled level1.json assets/level1.csv              # the first tile layer
kirabako-convert tiled level1.json assets/walls.csv --layer walls
```

Tile *n* in the CSV is cell *n* of your sheet (Tiled's numbers minus the tileset's `firstgid`); empty cells become
-1. Flipped tiles are stored unflipped (the console's maps do not flip tiles) and the tool says how many. Load with
`kb.map("assets/level1.csv", 16, 16)`, mark walls with `map:solid({1, 2, 3})` and move with `map:move(...)`.

## 7. Sound

Cartridges play WAV (8/16-bit PCM) and Ogg Vorbis. Use **OGG for music** (small) and WAV for short effects.
`kirabako-convert audio` makes WAVs smaller and simpler:

```sh
kirabako-convert audio jump.wav assets/jump.wav --rate 22050 --mono
kirabako-convert audio loud.wav assets/hit.wav --gain 0.6
```

It reads PCM 8/16/24/32-bit and 32-bit float WAV with up to 8 channels and writes 16-bit PCM. Effects at 22,050 Hz
mono are a quarter of the size of CD-quality stereo and sound the same through a handheld speaker.

You can also make sounds in code with no files at all: `kb.tone("square", 880, 0.1)` and
`kb.sweep("saw", 200, 900, 0.35)` make one, `:play()` plays it (Comet Circuit's engine notes and Ring Run's chimes are made this way).

## 8. 3D

Start from `kirabako-new --template 3d`, then read [3D.md](3D.md). The short version:

- `kb.d3.camera`, `kb.d3.perspective`, `kb.d3.light`, `kb.d3.fog`, then `kb.d3.begin()` and `kb.d3.draw(mesh,
  material, transform)` every frame.
- Meshes: built-in shapes, OBJ files from Blender and friends (`kb.model`), or your own with `kb.new_mesh` —
  Comet Circuit builds its whole track from a spline this way.
- Materials say which slots a surface shades through: `{colors = {1, 4}}`, a texture, or a custom shade table.
- Two passes are fine: a far pass (sky, mountains) with a long range and no fog, then `kb.d3.begin()` again for the
  world (it clears the depth buffer). Comet Circuit does exactly this.

## 9. Making it fast

Games should run well on both consoles. The Raspberry Pi 3B is the slower one:

| | Raspberry Pi 3B | RG CubeXX |
|---|---|---|
| Processor | 4 × Cortex-A53, 1.2 GHz | 4 × Cortex-A53, 1.5 GHz |
| Memory | 1 GB (64 MB for a game) | the same |
| Screen | HDMI | 720 × 720, 60 Hz, the picture at 3× |
| Controls | a gamepad or keyboard | D-pad, A B C, L R, START, SELECT |

A game runs on **one** of those cores, many times slower than a desktop's. Measured on a real RG CubeXX: Bunker 9
takes 5.4 ms a frame and Ring Garden 8.7 ms, ten to eleven times as long as on the development PC. On the Pi they take 6.1 and
10.4 ms. A frame has 16.7 ms, and showing the picture takes some of that.

- **Kirabako Studio** estimates this for you: play the game, open **Speed**. It starts with the Raspberry Pi 3B.
- On a fast desktop, aim for **0.8 ms per frame or less** (`kb.perf()`, or `kirabako-bench` for the built-in titles).
- On an RG CubeXX, the log says how long a frame took after every game (`speed: ... ms a picture`): aim for **8 ms or less** and
  the game has room on the Pi too.
- Press **SELECT** in Comet Circuit to see an overlay, and copy the idea: `kb.perf()` gives frames per second and
  milliseconds per frame; `kb.d3.stats()` gives triangles drawn and culled and pixels written by the last pass.
- **Pixels cost more than triangles.** Draw near things first so the depth buffer rejects what is hidden behind
  them; replace big, mostly hidden polygons with 2D (Comet Circuit fills the distant ground with one `rectfill`
  instead of a ground plane); use `flat = true` for small objects.
- **Cull before you draw.** Split big worlds into chunks and only draw those in front of the camera and within
  range (Comet Circuit splits its track into 30 chunks and draws only the nearby ones in front of the camera),
  and leave out thin details far away.
- **Give players a choice.** Comet Circuit has a DETAIL setting (draw distance, mountains, clouds) on its title
  screen. Do not change detail automatically from `kb.perf()`: timing differs between machines, so the game would
  behave differently on each.
- If a frame takes too long the console still runs `update` 60 times a second and draws less often, so the game
  stays fair; it only looks less smooth.
- Lua: avoid creating tables every frame in hot loops, keep per-frame work proportional to what is on screen, and
  precompute (Comet Circuit builds its meshes, racing line and scenery once in `init`).

## 10. Saving

`kb.save(string)` keeps up to 64 KB per cartridge id; `kb.load()` returns it (or `nil`). Strings can hold any
bytes, so `string.pack` makes compact binary saves — Comet Circuit stores its records and a whole time-trial ghost
(three laps of positions) this way. Version your format (a short header like `"CCS1"`) so a newer game can read old
saves or ignore them safely.

While you develop, `kirabako-run` keeps saves where a shared game does and says where when it starts (delete the file
`<id>.sav` to begin afresh). `--save-dir DIR` puts them somewhere else, `--no-save` turns them off; with `--headless` they are
off unless you give a folder, and `kb.save` returns `false`.

## 11. Sharing and installing

```sh
kirabako-pack check star-dash
kirabako-pack pack star-dash star-dash.kbx
kirabako-pack unpack star-dash.kbx star-dash-copy     # the other way, into a new or empty folder
```

The `.kbx` is one file with checksums for everything inside. To play it:

- **Simulator:** `kirabako-sim --card star-dash.kbx`, or copy it into the simulator's cartridges folder to find it in
  the Library.
- **SD card:** put `.kbx` files (or cartridge folders) on a FAT32 or exFAT card; insert it and the console offers to
  launch them. See [CARTRIDGES.md](CARTRIDGES.md#the-sd-card-slot).
- **Installed:** copy into the console's games folder (RG CubeXX: `Games` on the card's KIRABAKO drive, or
  `kirabako` on KNULLI's SHARE drive) and it appears in the Library under its type.

## 12. Native cartridges

`kirabako-new --template native` gives you C with a Makefile that builds a shared library for the machine you are
on (`make`), runs it (`make run`) and packs it (`make kbx`); cross-compile for the RG CubeXX with
`make CC=aarch64-linux-gnu-gcc TARGET=linux-arm64`. Consoles run C cartridges out of the box, like Lua ones; native
code is **not sandboxed**, though, so share it only with people who trust you (developer mode → Cartridges, or
`--no-native` / `KIRABAKO_ALLOW_NATIVE=0`, turns it off). Prefer Lua unless you need C.

The Makefile remembers where Kirabako was when the project was made; if you move Kirabako, change its `KIRABAKO` and
`KB_BUILD` lines (or `make KIRABAKO=... KB_BUILD=...`).

Everything a native cartridge may call is in the `kb_native_api` table (`kirabako/kb_native.h`; one line for each in the
[cheat sheet](CHEATSHEET.md#c)). The table
only ever grows at its end, so the ABI number stays 1 and older cartridges keep working. Entries added after
the first release must be checked before use, because a console with older software has a shorter table:

```c
if (KB_NATIVE_HAS(kb, save_write)) kb->save_write(buf, len);
```

| Added | Entries | Notes |
|---|---|---|
| Saves | `save_write(data, len)`, `save_read(&data, &len)` | The same per-cartridge save file Lua's `kb.save`/`kb.load` use, up to `KB_NATIVE_SAVE_MAX` (64 KB). Free what `save_read` gives you with `kb->free`. |
| Songs | `song_load(path)`, `song_free`, `song_play(song, volume, from_beat)`, `song_stop`, `song_playing`, `song_beat`, `song_mute(track, on)`, `song_volume`, `song_jump_marker(name)` | Song JSON from the cartridge (format in LUA_API.md). Keep the song loaded while it plays; it stops when the cartridge closes. |
| Voices | `voice_playing(v)`, `voice_volume(v, vol)`, `voice_pitch(v, ratio)`, `bus_volume(bus, vol)` | For fades, ambience and volume settings. |

Check the table in `kirabako_native_start` with `KB_NATIVE_HAS(api, project3d)` (the first table's end), not
`api->size < sizeof(kb_native_api)`: that would refuse older consoles even when the cartridge doesn't use the
newer entries.

## 13. Troubleshooting

| Symptom | |
|---|---|
| "attempt to call a nil value (field 'circfil')" | There is no `kb.circfil`: a typing mistake (`kb.circfill`). The [cheat sheet](CHEATSHEET.md) has every name. |
| "attempt to index a nil value (local 'p')" | `p` has no value there: never given one, or given one later or in another function. `kb.log(p)` shows what it is. |
| "kb.Sheet expected, got nil" | The sheet was not loaded: `sheet = kb.sheet("assets/sprites.png", 16, 16)` in `init`, with the same name, and `local sheet` above both functions. |
| "bad argument #1 to 'play' (kb.Sound expected, got no value)" | A dot where a colon belongs: `snd:play()`, not `snd.play()`. |
| "assets/Hero.png: not in the cartridge" | Paths start at the cartridge's folder (the one with `manifest.json`), and capital letters count: `Hero.png` is not `hero.png`. |
| "manifest.json line 16: expected a string" | Usually a comma too many at the end of the line before. "expected ',' or '}'" is one missing there. |
| The screen stays empty, without an error | There is no function called exactly `draw` (not `Draw`), or a scene is active without a `draw`. |
| A sprite does not appear | Its cell number is past the end of the sheet (cells count from 0), or it is outside the screen or behind something drawn later. |
| "took too long" | A loop never ends, or `update`/`draw` does a lot of work in one go (about 20 million Lua instructions per call). Spread big jobs over frames or move them to `init`. |
| "out of memory" | 64 MB per cartridge counts Lua data **and** pictures, sounds and maps. Look for tables or images created every frame. |
| A picture looks wrong | Run `kirabako-pack check`; convert it with `kirabako-convert image` so its colours are exact slots. |
| Faces missing in 3D | Triangles are counter-clockwise seen from the front. Swap two corners, or use `two_sided = true`. |
| The palette looks inverted on a theme | Keep slot 0 darkest and slot 4 lightest (Palette Studio's Sort does it). |
| `kirabako-new` cannot find templates | Pass `--sdk path/to/kirabako/sdk` or set `KIRABAKO_SDK`. |

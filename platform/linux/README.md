# Kirabako for Linux (x86_64)

Tools, documentation and examples for making games for Kirabako, a console with a **240 × 240 screen, five colours at a time and
60 frames a second**. Everything here runs in a terminal: no window, no sound card, no internet, nothing to install.

```sh
chmod +x bin/*                       # some unzip programs drop this
export PATH="$PWD/bin:$PATH"
```

## Two ways to make a game

| | You write | The result |
|---|---|---|
| **A cartridge** | a folder with `manifest.json`, `game/main.lua` and `assets/` | a `.kbx` file for the console. Full control: any kind of game, 2D or 3D |
| **A Studio project** | a `.kbproj` folder of JSON, PNG and Lua | opens in **Kirabako Studio** for more work by hand, and exports to the same `.kbx`. Best for platformers, top-down games and anything with maps, enemies, dialogue and events |

## A cartridge

```sh
kirabako-new --name "Star Dash" --id com.example.star-dash --palette Midnight star-dash     # or --template 3d
kirabako-run --headless --frames 600 --seed 1 --press "A@30-32,RIGHT@60-300" \
             --validate-every-frame --report --sheet sheet.png star-dash
kirabako-pack check star-dash
kirabako-pack pack star-dash star-dash.kbx
```

- `docs/LUA_API.md` is every function (`kb.*`), `docs/SDK_GUIDE.md` the workflow and assets, `docs/3D.md` the 3D renderer,
  `docs/CARTRIDGES.md` the manifest, `docs/LEARN_LUA.md` Lua from the beginning.
- `cartridges/` has the source of four complete games to read: **lantern-hop** (platformer), **dewdrop-maze** (maze chase), **ring-run** (3D),
  **comet-circuit** (3D racing, the largest).
- C cartridges (`kirabako-new --template native`) are not part of this package: these programs run Lua cartridges only.

## A Studio project

```sh
cp -r "projects/templates/Platformer.kbproj" "My Game.kbproj"     # then edit its files
kirabako-project info   "My Game.kbproj"
kirabako-project export "My Game.kbproj" out                      # out/<name>.kbx
kirabako-run --headless --frames 600 --press "A@30-32,RIGHT@60-300" --sheet sheet.png out/<name>.kbx
```

- `docs/STUDIO_FILES.md` says what is in every file, `docs/STUDIO_EVENTS.md` what every event does.
- `projects/templates/` has five starting points, `projects/examples/` eight finished games. `docs/STUDIO_EXAMPLE.md` and
  `docs/STUDIO_DEMOS.md` explain how they are made.

## Seeing, hearing and testing a game

`kirabako-run --headless` plays a game without a window, much faster than real time:

| Option | |
|---|---|
| `--frames N` | how long; 60 frames are a second (default 300) |
| `--press LIST` or `--press-file FILE` | buttons held over frame ranges: `A@30-32,RIGHT@60-300`. Buttons: `UP DOWN LEFT RIGHT A B C L R START SELECT` |
| `--sheet FILE.png`, `--every N` | one picture showing the game every N frames (default 60), 4 in a row |
| `--shots DIR` | the same pictures as separate files |
| `--screenshot FILE.png` | the last frame |
| `--wav FILE.wav` | the sound it made |
| `--report` | milliseconds for each frame, and how loud it got |
| `--validate-every-frame` | fails if a frame has more than five colours |
| `--seed N` | the same random numbers every time |
| `--save-dir DIR` | where `kb.save` writes; without it nothing is saved |

Exit status 0 is good; 3 means the game stopped with an error, printed with its file and line. `kb.log("...")` in Lua prints to the terminal.
START + SELECT held for a second ends the game, as on the console.

`kirabako-convert` turns pictures, sprite frames, Tiled maps and WAV files into what the console reads.
`kirabako-sim --headless` is the console's own menu: `kirabako-sim --headless --frames 200 --card star-dash.kbx --screenshot card.png`.

## What a finished game needs

- 240 × 240 pixels, palette slots 0 (darkest) to 4 (lightest). The `palettes/` folder has the built-in themes.
- Playable with a D-pad, A, B, C, L, R, START and SELECT. A title screen that says the controls helps.
- An `id` of its own (saves are kept under it), a name, a version, and an `icon.png` of 16 × 16.
- The consoles are a Raspberry Pi 3B and a handheld with the same kind of processor, roughly ten times slower than a PC: aim for
  an average under 1 ms in `--report`.
- Its own art, names and music.

To hand over: the `.kbx`, and the source folder (the cartridge, or the `.kbproj`). The `.kbx` goes into the console card's `Games` folder.

Licences: `licenses/`. Kirabako is under the MIT licence.

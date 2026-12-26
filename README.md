<h1 align="center">♥ Kirabako</h1>

<p align="center">
  <b>A homebrew game console with five colours, eight buttons and SD-card cartridges.</b><br>
  <i>キラ箱, "sparkle box"</i>
</p>

<p align="center">
  <img src="docs/images/kirabako.gif" alt="Four Kirabako games running: Comet Circuit, Ring Run, Dewdrop Maze and Lantern Hop" width="996">
</p>

<p align="center">
  <a href="#try-it">Try it</a> ·
  <a href="#make-a-game">Make a game</a> ·
  <a href="#kirabako-studio-no-code-needed">Studio</a> ·
  <a href="#run-it-on-hardware">Hardware</a> ·
  <a href="docs/CHEATSHEET.md">Cheat sheet</a> ·
  <a href="docs/SDK_GUIDE.md">SDK guide</a>
</p>

Kirabako is a whole small console: its operating system, 2D and 3D engine, developer kit, desktop simulator and a game maker
that needs no code. It runs on an **Anbernic RG CubeXX** handheld and a **Raspberry Pi 3B**, and on **Mac, Linux and Windows**.

| | |
|---|---|
| **Screen** | 240 × 240 pixels, five colours at a time, 60 pictures a second. Scaled to any display |
| **Buttons** | D-pad, A, B, C, L, R, START, SELECT |
| **Games** | Lua 5.4 or C, on cartridges (`.kbx` files or folders) that can be pulled out at any time |
| **Sound** | 16 voices, a synthesiser, songs with up to 8 tracks, WAV and Ogg |
| **3D** | Software renderer with shading, dithering, textures, fog and OBJ models |

The five-colour limit is real, not a guideline. The screen stores only palette numbers, and one place in the engine turns them into
colours. Automated tests throw random drawing at it to prove that a sixth colour never appears.

## What's in the box

<table>
  <tr>
    <td align="center"><img src="docs/images/game-comet-circuit.png" width="220" alt=""><br><b>Comet Circuit</b><br>3D kart racer</td>
    <td align="center"><img src="docs/images/game-ring-run.png" width="220" alt=""><br><b>Ring Run</b><br>3D flying</td>
    <td align="center"><img src="docs/images/game-lantern-hop.png" width="220" alt=""><br><b>Lantern Hop</b><br>Platformer</td>
    <td align="center"><img src="docs/images/game-dewdrop-maze.png" width="220" alt=""><br><b>Dewdrop Maze</b><br>Maze chase</td>
  </tr>
  <tr>
    <td align="center"><img src="docs/images/game-blockfall.png" width="220" alt=""><br><b>Blockfall</b><br>Falling blocks</td>
    <td align="center"><img src="docs/images/game-mochi-quest.png" width="220" alt=""><br><b>Mochi Quest</b><br>Top-down adventure</td>
    <td align="center"><img src="docs/images/game-deep-delve.png" width="220" alt=""><br><b>Deep Delve</b><br>First-person dungeon</td>
    <td align="center"><img src="docs/images/game-bunker-9.png" width="220" alt=""><br><b>Bunker 9</b><br>First-person shooter</td>
  </tr>
</table>

The first row are Lua cartridges with their full source in [`games/cartridges`](games/cartridges), made to be read and taken apart.
The second row is built into the console, along with Star Catcher, Sketch Pad, Palette Studio and five graphics demos:

<p align="center"><img src="docs/images/demos.png" width="996" alt="Dither Plasma, Star Tunnel, Utah Teapot and Ring Garden"></p>

**Kirabako OS** has a library with folders, an SD card slot, a controller tester and 36 colour themes. Any palette of your own works as
a theme, too.

<p align="center"><img src="docs/images/os.png" width="996" alt="Kirabako OS: home, games, and two of the 36 themes"></p>

## Try it

**Mac**

```sh
brew install cmake sdl2
cmake -S . -B build
cmake --build build -j8
./build/kirabako-sim
```

**Linux** (Debian, Ubuntu, Raspberry Pi OS): the same after `sudo apt install build-essential cmake libsdl2-dev`.
**Windows:** see [docs/WINDOWS.md](docs/WINDOWS.md).

| On the keyboard | |
|---|---|
| Arrows | D-pad |
| Z, X, C | A, B, C |
| A, S | L, R |
| Return, Right Shift | START, SELECT |
| Hold START + SELECT | back to the home screen |
| F2, F4, F5 | debugger, change the keys, reset |

Game controllers work too. To check the build, run `ctest --test-dir build` (a few minutes). More in [docs/BUILDING.md](docs/BUILDING.md).

## Make a game

```sh
./build/kirabako-new my-game              # or --template 3d, or --template native for C
./build/kirabako-run --watch my-game      # play it; it starts again each time you save a file
```

This is a whole game:

```lua
-- my-game/game/main.lua
local x = 120

function update()
  if kb.btn("LEFT") then x = x - 1 end
  if kb.btn("RIGHT") then x = x + 1 end
end

function draw()
  kb.cls(0)
  kb.circfill(x, 120, 10, 4)
  kb.textc("hello, kirabako", 120, 180, 3)
end
```

Misspell something and the console tells you: `did you mean kb.circfill?`

When it's ready, pack it into one file that runs on every Kirabako:

```sh
./build/kirabako-pack pack my-game my-game.kbx
```

| Read this | for |
|---|---|
| [Cheat sheet](docs/CHEATSHEET.md) | every function on one page |
| [SDK guide](docs/SDK_GUIDE.md) | the whole way from an idea to a cartridge |
| [Learn Lua](docs/LEARN_LUA.md) | twenty short lessons, if you have never written code |
| [Lua reference](docs/LUA_API.md) and [3D](docs/3D.md) | every function in detail |
| [Cartridges](docs/CARTRIDGES.md) | the file format, SD cards, saving |
| [C template](sdk/native-template) | games in C |

## Kirabako Studio: no code needed

```sh
open "build/Kirabako Studio.app"     # Mac
./build/kirabako-studio              # Linux
```

Draw sprites and tiles, paint maps, make sounds and songs, set up events, and press **Play**. It comes with an hour-long tutorial, five
templates and eight finished example games. Lua is there when you want more.

<table>
  <tr>
    <td><img src="docs/images/studio-world.png" alt="Painting a map"></td>
    <td><img src="docs/images/studio-art.png" alt="Drawing a sprite"></td>
  </tr>
  <tr>
    <td><img src="docs/images/studio-sound.png" alt="Making a sound effect"></td>
    <td><img src="docs/images/studio-scripts.png" alt="The Lua editor"></td>
  </tr>
</table>

Start with the [tutorial](docs/STUDIO_TUTORIAL.md). Then: [events](docs/STUDIO_EVENTS.md), [the examples](docs/STUDIO_DEMOS.md),
[how Lantern Meadow is made](docs/STUDIO_EXAMPLE.md), [all of the Studio](studio/README.md).

## Run it on hardware

| Device | How | State |
|---|---|---|
| **Anbernic RG CubeXX** | an SD card that starts straight into Kirabako: [guide](platform/rg-cubexx/README.md) | runs on the real console |
| **Raspberry Pi 3B** | installs on Raspberry Pi OS Lite, starts in 8 to 10 seconds: [guide](platform/raspberry-pi/README.md) | runs on the real board |
| **Kirabako's own handheld** | a Compute Module 0 design: [parts and pins](platform/raspberry-pi/handheld/README.md) | designed, not built |

The files for the devices are built on Linux: `platform/raspberry-pi/build.sh` and `platform/rg-cubexx/image/build-image.sh`.
[PROJECT_STATUS.md](PROJECT_STATUS.md) says what has been tested where.

## Using the engine from C

```c
#include "kirabako/kirabako.h"

static void draw(void *u) {
    kb_cls(0);
    kb_circfill(120, 120, 40, 3);
    kb_text_centered("hello, kirabako \x7f", 120, 180, 4);
}

int main(void) {
    kb_app app = { "hello", NULL, NULL, NULL, draw, NULL };
    kb_config cfg = kb_config_default(kb_hal_sdl2());
    return kb_run(&app, &cfg);
}
```

## Finding your way around

| Folder | |
|---|---|
| `engine/` | main loop, palette, 2D and 3D drawing, input, sound. The public C API is in `engine/include/kirabako/` |
| `os/` | Kirabako OS and the built-in software |
| `runtime/` | cartridges: the sandboxed Lua API and the loader for C games |
| `studio/` | Kirabako Studio, its templates and examples |
| `games/` | the example cartridges, and the scripts that make their art and music |
| `sdk/`, `tools/` | project templates; `kirabako-new`, `-run`, `-pack`, `-convert` |
| `emulator/` | the desktop simulator and its debugger |
| `platform/` | RG CubeXX, Raspberry Pi, handheld, Linux and Windows |
| `tests/` | the tests. Golden frames check that every platform draws exactly the same pixels |

How it all fits together: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Good to know

- **Lua cartridges run in a sandbox. C cartridges do not**: they are programs with full access, so only run C games you trust.
  `--no-native` refuses them, and the console has a setting for it.
- Kirabako is not connected to Anbernic, Raspberry Pi or any other maker of the devices it runs on.

## Contributing

Games, bug reports and code are all welcome: see [CONTRIBUTING.md](CONTRIBUTING.md).

## Licence

Kirabako is [MIT licensed](LICENSE). **The games you make with it are yours**, under any licence you like.
The few libraries inside, such as Lua, stb and Ogg Vorbis, have their own permissive licences, listed in [THIRD_PARTY.md](THIRD_PARTY.md).

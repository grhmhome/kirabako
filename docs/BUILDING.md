# Building Kirabako

## macOS (Apple Silicon — Mac mini M4) — simulator + tests

```sh
xcode-select --install            # Apple clang, if not already installed
brew install cmake sdl2
cd ~/Documents/Kirabako      # your checkout folder (it may still be called "Project Kawaii")
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
./build/kirabako-sim                # opens the 720×720 simulator window
open "build/Kirabako Simulator.app"  # same simulator as a double-clickable Mac app
```

The `.app` links against Homebrew's SDL2 in place, so it runs on your Mac but is not yet a
self-contained bundle you can hand to someone else (that is a packaging task for later).

The simulator boots Kirabako OS.

**Other displays:** the picture is always square and centred with black borders. Try `--display 1280x720` (uConsole),
`--display 1920x1080`, `--display 800x480` or `--display 480x800` (portrait) to simulate a screen, and `--fullscreen` on your Mac.
Inside the OS, **Settings > Display** picks *Pixel-perfect* (whole-number scaling) or *Fill screen* (largest square) and rotation,
and shows the detected screen size; F6 / F8 also toggle these in the simulator.

Useful options (`./build/kirabako-sim --help`): `--dev` (developer mode),
`--data-dir DIR`, `--lab` (Palette Lab only; `--theme Sakura` picks its theme), `--list-themes`, `--scale 4`, `--fullscreen`,
`--hud`, `--panel`, `--effect crt`, `--mute`, `--no-audio`, `--input-config input.cfg` (see `input.cfg.example`).

Simulator hotkeys:

| Key | Action | Key | Action |
|---|---|---|---|
| F1 | console HUD (drawn inside the 5 colours) | F7 | effect: none → scanlines → CRT |
| F2 | debugger panel | F8 | rotate display 0/90/180/270 |
| F3 | next debugger page (stats, controller, log, help) | F9 | pause |
| F4 | rebind keys (press a key per button, Esc cancels) | F10 | power off / on |
| F5 | reset | F11, Alt/Cmd+Enter | fullscreen |
| F6 | scale: pixel-perfect / fill (always square) | F12 | screenshot (Mac: `~/Pictures/Kirabako/`) |
| Cmd/Ctrl+M | mute | Cmd/Ctrl+I | take the virtual SD card out / put it back |

**Cartridges:** `--card PATH` boots with a cartridge (folder or `.kbx`, or a folder of several) in the SD card slot;
`--play` with it starts the game at once (the Studio's **In the simulator** button does this);
dropping a folder or `.kbx` onto the window inserts it. `--games-dir DIR` adds installed cartridges to the Library
(default: `cartridges/` in the data folder). Native (compiled C, unsandboxed) cartridges run by default; `--no-native` refuses them.
`./build/kirabako-run CART` plays one cartridge without the OS; `./build/kirabako-pack check|pack|unpack|info` validates and
packs them. See [CARTRIDGES.md](CARTRIDGES.md) and [LUA_API.md](LUA_API.md).

On Mac keyboards the F-keys may need the **fn** key. Rebound keys are saved to
`~/Library/Application Support/Kirabako/input.cfg` (Linux: `~/.config/kirabako/input.cfg`) and loaded
automatically next time. `--input-config FILE` uses a different file.

Default controller keys: arrows = D-pad · Z = A · X = B · C = C · A = L · S = R · Return = Start · Right Shift = Select.
USB/Bluetooth game controllers are picked up automatically (SDL GameController mapping:
south = A, east = B, west/north = C, shoulders/triggers = L/R, Start, Back = Select, left stick = D-pad).

## Linux (Raspberry Pi OS 64-bit, Debian/Ubuntu, arm64 or x86_64)

```sh
sudo apt install build-essential cmake libsdl2-dev
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
ctest --test-dir build --output-on-failure
./build/kirabako-sim
```

On a Pi console without a desktop, SDL picks the KMSDRM video driver automatically
(`SDL_VIDEODRIVER=kmsdrm ./build/kirabako-sim --fullscreen`). To boot straight into Kirabako, see
[platform/raspberry-pi/README.md](../platform/raspberry-pi/README.md).

## Windows (x86_64)

See [WINDOWS.md](WINDOWS.md): built with MinGW-w64, usually from Linux with `scripts/package-windows.sh`.

## No CMake / no SDL2 (headless engine + tests only)

```sh
scripts/build-nocmake.sh            # any C11 compiler; builds into build-nocmake/ and runs all tests
```

## CMake options

| Option | Default | Meaning |
|---|---|---|
| `KIRABAKO_WITH_SDL2` | ON | SDL2 HAL + windowed simulator (falls back to headless if SDL2 is missing) |
| `KIRABAKO_BUILD_TESTS` | ON | test executables + CTest |
| `KIRABAKO_WERROR` | OFF | warnings are errors (CI turns this on) |
| `KIRABAKO_SANITIZE` | OFF | AddressSanitizer + UBSan |
| `KIRABAKO_PORTABLE` | OFF | for a download: the programs look only beside themselves, never in the source folder |

Other targets: `cmake --build build --target export-palettes` rewrites `palettes/*.hex`;
`./build/kirabako-bench` prints CPU cost per frame, including every built-in demo and game (run it on the Pi for real numbers).
`./build/kirabako-shots DIR` renders 30 review screenshots of the demos and games into DIR (headless, every frame validated).

## Testing the real window without a display

`KIRABAKO_WINDOW_DUMP=/tmp/window.png SDL_VIDEODRIVER=offscreen ./build/kirabako-sim --frames 60 --panel --effect crt`
writes the final window contents (console + effects + panel) to a PNG. `SDL_AUDIODRIVER=disk SDL_DISKAUDIOFILE=/tmp/a.raw`
captures the mixed audio stream.

## Regenerating the font

`python3 tools/font/gen_font.py` regenerates `engine/graphics/kb_font_data.h` from `tools/font/kirabako_mono_5x7.txt`.

## A package of the tools for any Linux PC

`scripts/package-linux.sh` makes `dist/kirabako-linux-x86_64.zip`: the command-line tools as static programs (no SDL2, no display
needed), the documentation and the example sources, for making games where nothing can be installed. Its start page is
`platform/linux/README.md`.

## Linux handhelds (Anbernic RG CubeXX and other KNULLI H700 devices)

`kirabako` (built by CMake on any Linux, and by `scripts/build-nocmake.sh`) is the OS for handhelds: it draws to
`/dev/fb0`, reads pads through evdev and plays sound through ALSA, with no SDL and no GPU.

**The Kirabako card for the RG CubeXX** (starts straight into Kirabako) is made on Linux by
`platform/rg-cubexx/image/build-image.sh OUTDIR`; `image/vm/test-image.py` tests the result in QEMU. See
[platform/rg-cubexx/README.md](../platform/rg-cubexx/README.md). Kirabako inside KNULLI:

```sh
# on Linux (or a Linux VM): cross-compile and pack the KNULLI overlay
sudo apt install gcc-aarch64-linux-gnu e2fsprogs
platform/rg-cubexx/build-overlay.sh          # → platform/rg-cubexx/dist/{kirabako,overlay}
# on macOS or Linux: make the SD-card image (downloads KNULLI, checks its SHA-256)
platform/rg-cubexx/make-sd-image.sh          # → kirabako-rg-cubexx.img.gz
```

A prebuilt `dist/` is included, so on the Mac only the second step is needed. Testing without a device:
`KIRABAKO_FBDEV=mem:720x720 ./build/kirabako --frames 300 --validate-every-frame` runs the OS through the
framebuffer backend into memory.

# Kirabako on Windows

Windows 10 (1903 or later) and Windows 11, x86_64. The whole of Kirabako is there: the Studio, the simulator, the
player and the SDK tools. The same cartridges run, and frames are the same to the pixel (`test_golden`).

**To use it**, unpack `kirabako-windows-x86_64.zip` and read its `READ ME.txt`. SDL2 is inside the programs, so there is
nothing to install.

## What is different

| | macOS and Linux | Windows |
|---|---|---|
| Studio projects | `~/Documents/Kirabako Projects` | the same, wherever Windows keeps Documents (OneDrive too) |
| Settings, Library | `~/Library/Application Support/Kirabako`, `~/.config/kirabako` | `%APPDATA%\Kirabako` |
| Saves of a shared game | (see studio/README.md) | `%APPDATA%\Kirabako\saves` |
| Shortcuts | Cmd on a Mac | Ctrl |
| Cards in **Copy to a card** | mounted cards and drives | drives, by name and letter: `SHARE (E:)`. The Windows drive is left out. |
| C cartridges | `.dylib`, `.so` | `.dll`, target `windows-x86_64` |

Paths can be written with `/` or `\`; Kirabako shows `/`. In the Studio's file boxes, a path from Explorer's **Copy as
path** can be pasted as it is. Windows does not care about capital letters in file names, but the consoles do: a cartridge
folder that asks for `hero.png` when the file is `Hero.png` is refused on Windows as well.

## Making C cartridges

Any MinGW-w64 GCC works. The shortest way is [w64devkit](https://github.com/skeeto/w64devkit) (one zip, no installer) or
[MSYS2](https://www.msys2.org) (`pacman -S mingw-w64-ucrt-x86_64-gcc make`). In its terminal:

```sh
kirabako-new --template native my-game
cd my-game && make && make run
```

The `.dll` must not need other DLLs: the template's Makefile links with `-static`.

## Building Kirabako for Windows

**From Linux** (this is how the download is made):

```sh
sudo apt install cmake ninja-build mingw-w64 zip
scripts/package-windows.sh            # downloads SDL2, builds, and writes dist/kirabako-windows-x86_64.zip
```

**From a Mac** the same script should work after `brew install cmake ninja mingw-w64` (not tried yet).

**On Windows** with MSYS2's UCRT64 terminal (not tried yet):

```sh
pacman -S mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,SDL2}
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build && ctest --test-dir build
```

Visual Studio's compiler is not supported.

**Tests from Linux:** with Wine installed, `ctest` in the Windows build folder runs every test as a Windows program. If
Wine stops at once with `free(): invalid pointer`, start it from a clean environment (`env -i PATH="$PATH" HOME="$HOME" LANG=C.UTF-8 ctest`; without a UTF-8 `LANG`, names with accents fail).

## How the port is made

`platform/windows/include/kb_win.h` is put in front of each of our C files and gives them the file functions they use on
macOS and Linux, with UTF-8 paths; `platform/windows/kb_win.c` has them, on Windows' own functions. The few places that
really differ (which folder settings go in, starting a game, drives) say `#ifdef _WIN32` where they are.
`kirabako.ico` is drawn by `make_icon.py`; **Make for sharing** looks for it in `kirabako-run.exe` and puts a game's
icon there, which works on every system, so a Mac can make Windows games.

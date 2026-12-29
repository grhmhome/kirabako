# Cartridges

A Kirabako **cartridge** is one piece of software: a game, an application or a demo. The same format is used for
cartridges on an SD card in the slot and for software installed on the console's own card.

## What a cartridge looks like

A cartridge is either a **folder** or a single **`.kbx` file** with the same contents:

```
LANTERN-HOP/
  manifest.json        what it is and how to run it (below)
  game/main.lua        the entry point (Lua cartridges)
  game/hud.lua         more Lua, loaded with require("hud")
  assets/sprites.png   pictures (PNG)
  assets/level1.csv    tile maps (CSV)
  assets/jump.wav      sounds (WAV or Ogg Vorbis)
  assets/music.ogg
  assets/ship.obj      3D models (Wavefront OBJ)
  icon.png             optional 16 × 16 icon for the Library and SD Card screens
```

Folders are handy while you develop; `.kbx` files are handy to copy around. Make one with:

```sh
kirabako-pack check games/cartridges/lantern-hop     # checks the manifest, every asset and every song, and compiles every Lua file
kirabako-pack pack  games/cartridges/lantern-hop     # writes games/cartridges/lantern-hop.kbx
kirabako-pack unpack lantern-hop.kbx my-copy         # a .kbx as a folder again (default: lantern-hop beside it)
kirabako-run        games/cartridges/lantern-hop     # plays it straight away, without the OS
```

`unpack` checks every file's checksum first, writes nothing if one is wrong, and never writes into a folder that
already has something in it.

### File names

Names inside a cartridge may use letters, digits, `.`, `_` and `-`, with `/` between folders, at most 127 characters
in all. Hidden files (starting with `.`, such as `.DS_Store`) and `.kbx` files (cartridges packed earlier) are left out when
packing. Links are not allowed.
Upper and lower case are different (`Hero.png` is not `hero.png`), the same on every console.

## manifest.json

```json
{
  "kirabako": 1,
  "id": "dev.kirabako.lantern-hop",
  "name": "Lantern Hop",
  "developer": "Kirabako",
  "version": "1.0.0",
  "description": "A little lantern hops across two short levels collecting sparks.",
  "type": "game",
  "runtime": "lua",
  "entry": "game/main.lua",
  "engine": "0.1.0",
  "palette": ["#1b1a2e", "#3f3d6b", "#8a6fb0", "#f2b880", "#fff4d6"],
  "controls": ["LEFT", "RIGHT", "A", "START"],
  "audio": true,
  "icon": "icon.png"
}
```

| Field | Required | Meaning |
|---|---|---|
| `kirabako` | yes | Cartridge format number. This console reads format **1**; a higher number is shown as "can't run here". |
| `id` | yes | Unique, stable identity, reverse-domain style. `a-z 0-9 . - _`, up to 63 characters. Saves and Library positions are kept by id. |
| `name` | yes | Up to 39 characters (the Library shows the first 20). |
| `developer` | yes | Up to 39 characters. |
| `version` | yes | Your version, shown to players (up to 23 characters). |
| `description` | no | Up to 255 characters, shown on the Info screen. |
| `type` | yes | `game`, `app` or `demo`; decides the Library folder it first appears in. |
| `runtime` | yes | `lua` (sandboxed) or `native` (compiled C, **not** sandboxed — see below). |
| `entry` | Lua | Path of the first Lua file. |
| `native` | native | Table of target → library path, e.g. `{"linux-arm64": "bin/game.so", "macos-arm64": "bin/game.dylib"}`. |
| `engine` | yes | Oldest engine version that can run it, e.g. `0.1.0`. A newer number than the console has → "can't run here". |
| `palette` | no | A built-in theme name (`"Kawaii"`, see `kirabako-sim --list-themes`) or five `"#RRGGBB"` colours. Set before `init()` runs; the game can change it later. |
| `controls` | no | Buttons the software uses (`UP DOWN LEFT RIGHT A B C L R START SELECT`); informational. |
| `audio` | no | `true` if it makes sound; informational. |
| `icon` | no | Path of a PNG, scaled to 16 × 16. |

The file must be strict JSON (no comments, no trailing commas), UTF-8, at most 64 KB. Unknown fields are ignored, so
later formats can add fields.

### Targets for native cartridges

`linux-arm64` (RG CubeXX, Raspberry Pi with a 64-bit OS), `linux-armhf`, `linux-x86_64`, `macos-arm64`
(Apple Silicon Macs), `macos-x86_64`, `windows-x86_64` (a `.dll`). The console picks the entry for itself; if there is none, the cartridge is
listed but marked "can't run here".

## How the console treats cartridges

Cartridges are **untrusted input**. Opening or scanning one never runs any of its code; it only reads the manifest
and the icon. Everything read is checked:

- manifest size, JSON syntax, every field's type, length and characters;
- file paths (no absolute paths, no `..`, no odd characters, nothing reached through a link that points outside
  the cartridge folder);
- file sizes (16 MB per file, 256 MB per `.kbx`, 4096 files);
- `.kbx` structure (every directory entry in bounds, no duplicates) and a **CRC-32 of every file**, checked each
  time it is read;
- pictures (PNG chunk CRCs, zlib structure, sizes up to 2048 × 2048), sounds (WAV structure; Ogg Vorbis via
  stb_vorbis, length capped at 10 minutes) and 3D models (OBJ: 8 MB, 65,535 vertices, every index checked).

These parsers are fuzzed in the test suite (`tests/test_cart.c`, `tests/test_runtime.c`) under AddressSanitizer.

### The SD card slot

(Kirabako Studio's **Export** page makes the `.kbx` and copies it to a card, an RG CubeXX's KIRABAKO (or SHARE) drive or the
simulator's Library for you, following the rules below.)


| State | What it means |
|---|---|
| No card | Nothing in the slot. |
| Card inserted → Scanning... | A card appeared; its cartridges are being read. |
| Ready to play | At least one cartridge was found. With several, ← → picks one. |
| Not a Kirabako card | Nothing usable on it (damaged cartridges are counted). |
| Unsupported format | The card's file system can't be read (use FAT32 or exFAT). Linux only. |
| Read error | The card is there but could not be read. |
| Safe to remove | You pressed SELECT (eject). Optional: the card can be pulled out without ejecting whenever nothing from it is running. |

The console looks for cartridges at the top of the card, and if there are none there, in a `kirabako` folder on it.
A card can also *be* a single cartridge (its manifest at the top).

**A** asks *"Play Lantern Hop?"* first, and only starts the software when you choose YES. The question is the same for
native (C) software; what that means is [below](#native-cartridges).

**You can take the card out at any time**, like a game card. When nothing from it is running, the console has no
files open on it (scanning reads the manifest and icon and closes them again), so the slot simply goes back to
*No card*. Ejecting with SELECT first is optional; it is there for peace of mind.

If the card is pulled out while software from it is running, the software is closed straight away (its code is not
called again) and the console says *"The software was closed because the SD card was removed."* It checks every 30
frames (half a second) that the cartridge it is running is still there and still the same file. Saved games live on
the console's own card, never on the cartridge card, so pulling a cartridge cannot damage a save.

### Installed software

Cartridges in the games folders appear in the **Library**, filed by `type` (Games, Applications, Demos). Rename and
move them like built-in software; delete the file or folder to remove them (the Library notices the next time you
open it). Saved games live in the console's data folder under `saves/<id>.sav`.

| Where | Games folders |
|---|---|
| Simulator | `<data dir>/cartridges` (default `~/Library/Application Support/Kirabako/cartridges` on a Mac), or `--games-dir DIR` |
| RG CubeXX, the Kirabako card | the `Games` folder of the drive KIRABAKO |
| RG CubeXX, inside KNULLI | `/userdata/kirabako` (the SHARE partition: copy files there from a computer), `/userdata/system/kirabako/cartridges`, and the built-in example in `/usr/share/kirabako/cartridges` |
| Any Linux handheld | `--games-dir DIRS` or `KIRABAKO_GAMES_DIRS`, `:`-separated |

**Autostart.** A games folder may hold `autostart.txt` with a cartridge's ID on its first line (Kirabako Studio's
**Make for sharing → Starts at switch-on** writes one). When the console is switched on it starts that cartridge
straight away, without asking; holding START + SELECT comes back to the Kirabako menu, and it is not started again
until the next switch-on. Holding START + SELECT while switching on (developer mode) skips it; an ID that no
installed cartridge has, a damaged one or a native one (while native is off) is only logged. The first games folder
with an `autostart.txt` wins. Delete the file to stop it.

### The simulator's virtual SD card

```sh
kirabako-sim --card games/cartridges/lantern-hop       # boots with that cartridge in the slot
```

- **Drop** a cartridge folder, a `.kbx`, or a folder holding several onto the window to insert it.
- **Cmd+I** (Ctrl+I) takes the card out and puts it back.
- The debugger panel (F2) shows what is in the slot.

On a handheld the slot is a real card: `--card-dirs` / `KIRABAKO_CARD_DIRS` (default `/media/*:/mnt/sdcard2`; an
entry ending in `/*` means "the first mounted, non-empty folder in there").

## Native cartridges

A native cartridge is a shared library compiled for one machine. It does **not** link against the engine: every
call goes through the `kb_native_api` table it receives (`engine/include/kirabako/kb_native.h`), so it keeps working
across engine updates with the same ABI number. A complete example is in `sdk/native-template/`.

**C and Lua cartridges both run out of the box**: the console, the simulator, `kirabako-run` and Kirabako Studio
start a native cartridge like any other ("Play …?"), with no extra warning. A crash in one ends the console program it runs
in: the console starts again by itself and says which game it was; the simulator and `kirabako-run` close.

> **Native code is not sandboxed.** It runs with the same rights as the console itself and can read or delete files,
> use the network, or crash the console. Only run native cartridges from people you trust; Lua cartridges are the
> safe choice. To allow Lua only: on the console, developer mode → **CARTRIDGES** → **A** (press A again, and answer
> the warning, to allow native software again; the choice is saved); `kirabako-sim --no-native`,
> `kirabako-run --no-native`, or `KIRABAKO_ALLOW_NATIVE=0` (which wins over the setting; `=1` forces it on).

Before loading, the console checks that the library is an ELF (Linux) or Mach-O (macOS) shared library for its own
CPU, copies the checked bytes to a private temporary folder, loads that copy, and checks the ABI number the library
reports.

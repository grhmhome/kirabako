# Kirabako OS

The console shell. It is an ordinary `kb_app` running on the engine. Software it launches runs inside it, with
its own palette; the OS theme comes back on exit.

## Using it

| Where | Controls |
|---|---|
| Switching on | Opens straight on the home screen (no splash, no chime). Hold **START+SELECT** while switching on (¾ s) → **developer mode**; or **Settings → About**, hold **L+R** (1½ s) |
| Main menu | ↑↓ choose **Library / SD Card / Settings**, A open |
| Library (folders) | A open folder, **C** folder menu (Open, Rename, Delete, New folder), **SELECT** sort (A-Z / type / recent), B back. The last row is **+ New folder**. |
| Folder (software) | A play, **C** menu (Launch, Info, Rename, Move to…, Restore name), SELECT sort, B back |
| Inside software | hold **START+SELECT** for one second to return home |
| On-screen keyboard | D-pad move, A type, B delete (B on empty text cancels), START done, SELECT upper/lower case |
| Settings | Controller tester (exit: hold START+SELECT), Sound (master/music/effects, mute, test), Theme (36 themes; the screen previews the highlighted one; A applies, B cancels), About |

Rules the library enforces:

- **Deleting a folder never deletes software.** Its contents move to **Unsorted**, which can't be renamed or deleted.
- Names are 1–20 printable characters. Folder names are unique (case-insensitive).
- The last folder and cursor position are remembered across boots.
- Software that is taken off the card is forgotten only on the screen: when it comes back it is in its folder again, under
  the name you gave it.
- Two files with the same cartridge ID in one folder: the newer version is used.
- Accented letters in a cartridge's name lose their accent in the Library ("Pokémon" is "Pokemon").

## Files

| File | Contents |
|---|---|
| `<data dir>/settings.cfg` | every setting, with explanations; delete it for the standard settings |
| `<data dir>/library.cfg` | folders (in order), each item's folder / custom name / last played, sort mode, last location |
| `<data dir>/input.cfg` | simulator key bindings (written by F4 rebinding in the simulator) |

The data dir is `~/Library/Application Support/Kirabako` on macOS and `~/.config/kirabako` on Linux. You can
override it with `kirabako-sim --data-dir DIR` or `$KIRABAKO_CONFIG_DIR`. Unknown or corrupt lines are ignored, and loading can
never remove software from the library (fuzz-tested).

## Code

| File | Role |
|---|---|
| `os.c` | scenes (main, library, folder, info, SD card, settings, tester, sound, theme, about, developer), modals, software and cartridge runner, SD card slot, persistence |
| `os_ui.c` | widgets: background, header, hints, rounded panels, lists, menu, keyboard, confirm, sliders, controller art, UI sounds |
| `os_library.c` | library model (pure logic, unit-tested) |
| `os_settings.c` | settings model |
| `os_carts.c` | finding cartridges: scanning a card or games folder, card presence, mount points, file-system check |
| `os_builtins.h`, `apps/` | built-in software registry (`mini_apps.c`, with 16×16 icons). Games: Blockfall (`game_blockfall.c`), Mochi Quest (`game_quest.c`), Deep Delve (`game_delve.c`), Bunker 9 (`game_bunker.c`), Star Catcher. Demos (`demos.c`): Dither Plasma, Star Tunnel, Utah Teapot, Ring Garden, plus Palette Lab. Application: Sketch Pad (uses `kb_os_palette()`). Shared game helpers: `game_util.c` (RNG, procedural textures, grid walls, line of sight, chiptune player) |

Colour roles: built-in themes are ordered dark → light, so the UI uses slot 0 as ink, 4 as paper, and 1–3 as
dark / mid / light. `ui_ink_on()` picks ink or paper for text on the mid tone, depending on the theme. For any other
text use `UI_SOFT`, `UI_FAINT`, `UI_ON_LIGHT`, `UI_ON_DARK`, ... instead of a bare slot: `ui_tone()` moves to a tone that
can be read when a theme's colours lie too close together.

## Not yet (see PROJECT_STATUS.md)

Nested folders and a "Move folder" action are not implemented; folders are one level deep.

## Cartridges

Installed cartridges (from the games folders) appear in the Library next to the built-in software; the **SD CARD**
tile watches the cartridge slot (simulator: `--card PATH`, drag-and-drop, Cmd/Ctrl+I). Starting a cartridge always
asks first; START+SELECT brings you home; SELECT on the SD Card screen ejects the card. A card or a games folder can
hold 512 cartridges (L/R on the SD Card screen: ten on, ten back). A damaged one is left out; why is in the log
(developer mode, ERROR LOG, UP/DOWN to scroll). Details:
[docs/CARTRIDGES.md](../docs/CARTRIDGES.md).

## Settings → Device (handhelds only)

Shown when the OS runs on a handheld (the launcher sets `KIRABAKO_DEVICE_MODEL`; see `kirabako/kb_device.h`):
brightness, sleep, restart, power off (with confirmation), battery level and charging, Wi-Fi status, screen
mode, and **Open KNULLI** (hand over to the base system's own menu until the next restart). The main menu header
shows the battery. On a desktop the Settings list is unchanged.

## Built-in games and demos: controls

| Title | Controls |
|---|---|
| Blockfall | Left/Right move, A/B rotate, Down soft drop, Up hard drop, C hold, START pause, A restarts after game over |
| Mochi Quest | D-pad walk, A sword (and open chests / gates in front of you), C map, START pause |
| Deep Delve | Up/Down step, Left/Right turn 90°, L/R strafe, A attack or use (doors, chests, gem, stairs; walking into them works too), B potion, C automap, START pause |
| Bunker 9 | Up/Down move, Left/Right turn, L/R strafe, A fire (hold), B run, START pause. Doors open as you approach; the security door needs the red keycard |
| Dither Plasma | A dithering on/off, B palette cycling, C pattern, Up/Down speed, L/R theme |
| Star Tunnel | D-pad steer, A dithering on/off, L/R theme |
| Utah Teapot | D-pad orbit, L/R zoom, A dithering, B perspective/orthographic, C smooth/flat/textured, START auto-spin |
| Ring Garden | A dithering on/off, B fog on/off, L/R theme |

Every title: hold START+SELECT for one second to return to the OS.

# Changelog

## 0.1.1, December 2026: fixes

### Kirabako OS
- A game's progress or a drawing that does not reach the memory card (full, write-protected) is reported instead of lost without a word.
- Games written in C: half a file (a copy to the card that was interrupted) is refused instead of crashing the console. They start on a full card. After a crash the console names the game.
- Up to 512 games keep their name and folder while their card is out (was 256). Renaming a palette no longer shortens a long `palettes.txt`.

### RG CubeXX and Raspberry Pi
- CubeXX updates: a power cut at the wrong moment, or the same update twice, no longer loses the version to go back to. This part is in the card image, not in update files.
- CubeXX: a C game that crashes three times no longer counts as Kirabako not starting.
- Raspberry Pi installer: `config.txt` and `cmdline.txt` are changed in one step, also when `config.txt` does not end in a new line. `KIRABAKO_ARGS` stays when you install again.

### Making games
- Endless loops the limit missed are stopped: finalizers, `table.move` and others with huge lengths, text patterns and searches.
- A game can no longer stop the console by using up all its memory, by a strict `_G`, or by drawing with a picture that was already collected. Pictures, sounds and maps collected deep inside nested calls are freed.
- Things drawn, placed or checked against a map very far away no longer freeze or draw nonsense.
- High notes of samples with a very short loop hold.
- `kirabako-pack` keeps the old `.kbx` when the disk is full. `kirabako-convert` says why it cannot write a file.
- `kirabako-pack check` compiles every Lua file, loads every song and looks at every library of a C game: what passes also starts.
- A cartridge packed inside its own folder (`make kbx`) is no longer packed into the next one.
- A setting that does not exist (`colour` for `colors`) in `fx:emit`, `kb.material` or `kb.scene.go` stops the game and names the right one, as
  the guide always said.
- `kirabako-run --frames -5` and other numbers that are none are refused.
- `kb.get_palette()` tells the five colours in use.
- The guides say what C games really do: they start like any other, without a warning, and a crash in one ends the console program.
- A new test, `test_fuzz_lua`, calls the whole Lua API with nonsense.

### Kirabako Studio
- Text and number boxes have a cursor and a selection: a click selects a name or number, and the arrows, Home, End, Tab, double click, dragging, cut and copy work.
- Objects and World always open from their tabs, also when an events page was left open there.
- Long menus stay inside the window and scroll; Escape closes them. Music lists show songs and tunes first.
- A renamed script stays with the maps that use it, and the Scripts page says which maps those are.
- The player's high contrast stays on when a script changes the colours.
- *Try again* and *Restart this map* give back the score and the variables the player came with, so nothing counts twice.
- The Variables page and Find show where lives and the Game over are (Menus & text).
- Menus & text no longer stops the Studio when the title menu has a Settings item, as in every template.
- Projects with many sprites save quickly. Similar names ("hero", "hero 2") never share a file.
- A number typed into a box always goes to the object it was typed for.
- Games with very large maps, or without a tile set, export and start.
- Damaged XM and MOD files are refused. MOD files with 10 to 32 channels, and very long sounds, are handled.
- Sprites are at most 256 pixels on a side, which is what the console draws.

### Games
- Lantern Hop: a way out of the pit before the last goal.
- Dewdrop Maze: A always starts a game, also just before the demo.
- Star Catcher: every star can be caught.
- Mochi Quest: the winning time fits its box.

## 0.1.0, December 2026: first public version

### Engine and speed
- Lines, shapes, 3D models outside the view and calls from Lua cost much less. Every picture is bit for bit the same as before.
- `kb.save()` no longer stops the game while the memory card writes. The old save stays whole until the new one is safely there.
- A card pulled while a game was reading from it closes the game instead of leaving an error on the screen.

### Kirabako OS
- Up to 512 cartridges, in alphabetical order. Icons always belong to the right game.
- Any five colours are readable as a theme.
- Damaged cartridges are named, with the file and the reason. The error log shows whole messages.
- Settings, library and palettes are written safely, and a full or write-protected card is reported.

### Making games
- `kirabako-run --watch` starts a game again each time you save a file. F5 starts it again by hand. Games played in a window now save.
- `kirabako-pack unpack` opens a `.kbx` into a folder. `check` reads every file.
- A [cheat sheet](docs/CHEATSHEET.md). A test compares it and the Lua reference with the real functions.
- Friendlier errors: `did you mean kb.circfill?`, a word when a game has no `draw()`, the unknown button or palette by name.

### Kirabako Studio
- More than 64 pictures, very large maps, big projects and accented names work. A failed save never leaves half a project.
- Drop files onto the window, paste pictures, close without saving.

### Games
- Comet Circuit: rivals that race you, kinder steering, drifts that hold.
- Lantern Hop, Ring Run, Dewdrop Maze: pause, quick restart, fairer rules.
- Blockfall, Star Catcher, Mochi Quest, Deep Delve, Bunker 9: best scores or times are kept. Sketch Pad keeps your drawing.

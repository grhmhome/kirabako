# Changelog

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

# Kirabako Studio

A desktop app for making Kirabako games without writing code: sprites and tiles, maps and 3D maps, objects with ready-made
behaviours, events (rules without code), sounds, songs, dialogue, menus, cutscenes and languages, then a cartridge, or a game that
runs on its own on a Mac, Linux or the RG CubeXX. Lua is there when you want it, with twenty lessons for people who have never
written code. **Play** runs the game inside the Studio and starts it again when you change the project.

![Painting a map in Kirabako Studio](../docs/images/studio-world.png)

## Running it

Build Kirabako as usual (see [docs/BUILDING.md](../docs/BUILDING.md)). With SDL2 installed, CMake also builds the
Studio:

| System | What you get | Start it |
|---|---|---|
| macOS | `build/Kirabako Studio.app` (fonts inside the app) | double-click it, or `open "build/Kirabako Studio.app"` |
| Linux | `build/kirabako-studio` | `./build/kirabako-studio` (finds its fonts in `studio/assets/fonts`) |

`kirabako-studio path/to/MyGame.kbproj` opens a project directly. New projects go to
`~/Documents/Kirabako Projects/`.

## Your first game: the tutorial

Never used the Studio? Open a new project and press **Tutorial** (bottom right), or Game tab → Start here →
**Start the tutorial**. It makes a small platform game with you from nothing in about an hour — tiles, a hero who
runs and jumps, berries, a slime, two levels, a sound, a berry counter (a variable and an event), a title screen and
the cartridge. Its window stays open while you work: each step says what to do, **Show me** opens the page, a
glowing box shows the button to press (the window moves out of its way), and the step is ticked off by itself when
the project has it. The same steps are in [docs/STUDIO_TUTORIAL.md](../docs/STUDIO_TUTORIAL.md).

## Event reference

Every trigger, the condition and every action, what it does, its settings, an example, and the Lua the Studio
writes for it: **Reference** on any Events page (with Find), or [docs/STUDIO_EVENTS.md](../docs/STUDIO_EVENTS.md).

## Templates

To start a game of your own from something that already works: on the start screen type a name, choose
**Start from**, and click **Create**. **Empty** is a blank project; the five templates are small finished games,
copied into your projects folder with your name and an ID of their own (so exporting never replaces another game):

- **Platformer** — two levels: run, jump (hold A to jump higher), climb ladders, collect coins, stomp slimes, keep
  away from the bat and the spikes, reach the flag. Three lives, saving at each level. Behaviours and events only.
  Change the hero's speed and jump on the Objects tab, draw new levels on the World tab. Each coin gives a sparkle
  (Art tab → Particles) and level 2 opens in a circle (its Map settings → Arriving). B throws stars, two planks move, a
  flag is a checkpoint, hills move behind the levels, every coin of a level gives a bonus, and the best scores are kept. Its HUD (Game tab → HUD) has
  a heart for each life, the score in six digits and the coins left on the level.
- **Top-down adventure** — a village and a cave: talk to the elder, find the key, open the gate, take the stairs
  down, collect gems, avoid the beetles, reach the treasure. Behaviours and events only: see how the lock uses two
  events with conditions on the variable `key` (Objects tab → lock → Events). The stairs fade through black, the gate
  opens in a puff of dust, and specks of dust drift up in the cave (its Map settings → Particles). Picking up the
  key plays a cutscene: the camera glides to the gate and back (Game tab → Cutscenes → The gate).
- **Shoot-'em-up** — a ship that fires lasers at saucers coming in waves, faster as the score grows. Four short
  scripts (Scripts tab): `ship` (firing), `laser` (flying and hitting), `saucer` (drifting in a wave), `waves`
  (sending them); every line has a note. Stars rush past (the map's Particles) and every hit explodes
  (`game.particles` in the laser's script).
- **Puzzle** — push every crate onto a spot, three puzzles. One script, `pusher`, does it all; draw new puzzles
  on the World tab with walls, crates, spots and the player.
- **3D garden** — a walled garden built from blocks, seen from behind the player: gems to find, trees, thorns that
  hurt, a sign, a trigger at the foot of the tower whose map event speaks once, and a ring at the top of the tower
  that ends the game. No code: open the map on the World tab to build on it (see [3D maps](#3d-maps)).

Each has a title menu with How to play, music and a "How to play" dialogue you can rewrite. The templates are made
by `kirabako-studio-templates` (source: `studio/examples/templates.c`) into `studio/assets/templates`.

## Start with the example

On the start screen, under **Examples**, click **Lantern Meadow**: a finished four-level game that uses every part
of the Studio. It opens as your own copy, so change anything. [docs/STUDIO_EXAMPLE.md](../docs/STUDIO_EXAMPLE.md)
walks through it tab by tab.

Seven quick examples show other kinds of game, each made mostly with short scripts: **Pebble Cup** (a 3D kart racer),
**Lantern Parade** (a rhythm game),
**Block Drop** (falling blocks), **Star Patrol** (a space shooter), **The Locked Study** (point and click),
**Hero of the Glade** (a sword adventure seen from above) and **Crystal Quest** (a turn-based role-playing game).
[docs/STUDIO_DEMOS.md](../docs/STUDIO_DEMOS.md) says how to play each and how it is made.

## How to use it (the short version)

The tabs along the top are the order you make a game in, left to right. Each tab's own things are listed on the
left; the big area on the right edits the one you picked. Every page starts with a purple **How this works** box
(**Help: on/off**, top right, hides them).

1. **Game** — *Start here* is a checklist for a first game, with a **Go** button for each step. *Game settings*
   has the name and the sizes new things start with. *Title & end screens* are the screens before the first map
   and after the last one. *Variables* are numbers the game remembers (coins, keys, stars; for lives see *Menus & text*). *Game events* are rules
   for the whole game. *Tile flags* is where you make your own flags. *Colours* are the palettes (five colours
   each).
2. **Art** — **Sprites** are pictures of things that move (player, enemies, coins). **Tile sets** are the squares
   levels are built from. Type a size on the left, press **+ Sprite** or **+ Tile set**, then draw. On a tile, turn
   **Collision** on to make it solid, and use **+ Flag** for ladders, water, hazards and so on.
3. **Sound** — **Sound effects** are made from settings: press a ready-made kind (Jump, Coin, ...) and change it.
   **Tunes** are music written on a grid of notes; **Songs** are music on a piano roll (up to eight tracks, each its
   own instrument). **Import audio** brings in a WAV, Ogg, MP3 or FLAC file (or a MIDI file, as a song). Name an effect
   *jump*, *collect*, *hurt* (and so on) and the game uses it in place of its own beep.
4. **World** — **Maps** are levels. Type a size in tiles, press **+ Map**. On the right, **Paint with** shows your
   tiles and your objects together: click a tile and paint the map, or click an object and click the map to place
   it. **Map settings** (next to it) has the name, size, tile set, colours, background and music.
5. **Objects** — the things in the game. **+ Object** (the first is your player), then choose a sprite and a
   behaviour: Player (platformer or top-down), Enemy (patrol or chaser), Collectible, Hazard or Scenery. Type the
   speeds and values. Optionally give it **events** (rules without code) or a **script** (Lua).
6. **Scripts** — Lua code, only for what the behaviours do not do. Scripts are used by objects (on_start,
   on_update, on_touch) and by your tile flags (on_touch, on_stand, on_leave).

Press **Play** (top left) whenever you like: the game runs in a window over the editor (Play in editor, below),
and keeps running while you change things. In the World tab, **Play here** starts on the map you are looking at. **Save**, **Undo** and **Redo** are
next to the tabs; the line at the bottom says whether the project is saved and shows messages.

Text boxes work as anywhere: a click on a name or a number selects it, so typing replaces it; a second click puts
the cursor there; the arrows, Home, End, double click, dragging, Shift, cut, copy and paste do what you expect, and
Tab goes on to the next box. Numbers count when you press Return or Tab or click somewhere else. A number out of
range is brought into range (the bottom line says so); anything that is not a number puts the old value back.

## What it does

- **Start screen:** create a project by name, empty or from a **template** (see [Templates](#templates)), open an
  **example** (copied into the projects folder first), or open
  one of your projects (or any folder path).
- **Top bar:** Play, Play here (World tab), the six tabs, Save, Undo, Redo, **Recover** (when a project has autosaved changes newer than
  its last save, after a crash for example), Help on/off and Close. The bottom line shows the project's name,
  whether it is saved, and messages.
- **Find** (⌘K, Ctrl+K, or the button in the top bar): type a part of a name to open any page, sprite, tile set, map, area,
  object, sound, song, cutscene, variable, dialogue or script. It also finds words inside dialogue, lines of scripts, and
  events (type a variable's name to see every event that uses it). Up, Down and Enter choose; Esc closes.
- **Undo and redo** for every change. A drag (a stroke, a slider) or one session of typing in a text field is one
  step; a typed number is one step. Shortcuts: ⌘Z / ⌘⇧Z (Ctrl on Linux), ⌘S to save.
- **Autosave** every 30 seconds while there are unsaved changes, into the project's `.autosave` folder. Saving
  clears it.
- **Sizes have no limit of the Studio's own.** Sprites, tiles and maps are any size you type; each project keeps
  its own default sizes (Game settings) that new ones start with (16×16 sprites, 16-pixel tiles and 30×15-tile
  maps in a new project). The ceilings are the console engine's: a sprite (all its frames together) and a tile set
  are each one picture of at most 2048×2048 pixels, sprites are up to 256×256 and tiles 1 to 256 pixels square, and maps are up to 1024×1024
  tiles. Frames and tiles wrap into rows in the picture, so a sprite can have as many frames as fit in it (up to
  64) and a tile set as many tiles as fit (up to 1024). Big sprites are shrunk to fit the canvas while you draw.
- **Game settings:** name, ID, developer, version, and the default sizes.
- **Palette editor:** five slots with red/green/blue sliders and a hex field, checks for text contrast (slot 4 on
  slot 0), dark-to-light order and duplicate colours, "Sort dark to light", and the 36 built-in themes as starting
  points. A project can have up to 16 palettes, and the editor shows every sprite in the palette being edited.
- **Several palettes:** sprites store palette slots (0 dark … 4 light), not colours, so every sprite works in every
  palette. Each sprite, tile set and map has its own palette, chosen with its **Palette** menu.
- **Sprite editor:** pencil, eraser, line, rectangle, filled rectangle, ellipse, fill and colour picker, in the
  five colours or transparent; flip, rotate 90° (square sprites), clear; grid; onion skin; frames (add, duplicate,
  delete, reorder); origin and hit box (drawn on the canvas); named animations (first frame, frame count, speed,
  loop) with a live preview; **Size** + **Resize** (every frame keeps its top-left part).
- **Tile sets:** tiles drawn with the same tools (a 3×3 "Repeated" preview shows whether edges meet).
  **Add from sprite** cuts a sprite of the project into tiles. **Import tiles** slices a PNG, mapping its colours
  to the nearest of the five. **Make auto-tiles** turns the selected tile into a set of 16 that shapes itself to its
  neighbours when painted.
- **Collision and flags (any genre):** each tile's collision is **on or off**. Separately, a tile can have any
  number of optional **flags** (**+ Flag**, removed with **×**): the built-in one-way, ladder, water, hazard,
  slippery, bouncy, breakable and goal, or the project's own **custom flags**, each with a Lua script
  (`on_touch`, `on_stand`, `on_leave`). Custom flags are made from a tile's + Flag menu or on Game → Tile flags.
- **Maps:** three layers (back, main, front), a tile set, a palette and a background colour each. Tools: paint,
  erase, fill, box and pick. The view zooms 1×/2×/4×, scrolls with the wheel or a right-drag, and shows the
  console's 240×240 screens, a grid and the main layer's collision. A mini-map moves the view when clicked. Size is
  typed (in tiles) and applied with **Resize** (the top-left part is kept). Map settings also has **Arriving**: how
  the screen changes as the game comes to this map (at once, **Fade**, **Dissolve**, **Wipe** or **Circle**, in one
  of the palette's colours, a time each way; the game waits meanwhile, and the first map opens that way too), and
  **Particles**: an effect that runs all the time on this map (rain, snow, dust...).
- **3D maps** (World tab → **+ 3D map**): see [3D maps](#3d-maps) below.
- **Particles** (Art tab → **+ Particles**): effects made of many tiny dots, played by the console's own particles.
  Start from **Sparkle, Explosion, Dust, Smoke, Fire, Rain, Snow, Confetti, Bubbles** or **Magic trail**, then
  change: what it is (**a burst** all at once, **a stream** that keeps going at its place for a time or until
  stopped, following the object it was started on, or **weather** across the whole screen from the edge the
  particles move away from), how many (at once, or a second), direction and spread, speed, gravity (less than 0
  rises), slowing, how long each lives, size, start spread, and up to four colours one after another as each gets
  older. **Mutate** makes it a little different. The preview runs the effect with the very numbers the game gets;
  click it to move where the particles start, and choose its background. Use them with the event action **Show
  particles**, a map's **Particles**, or `game.particles` in a script. Renaming one renames it everywhere; deleting
  one clears what used it. Streams, weather and colour cycles stop when the map changes.
- **Objects:** a sprite (with optional "still" and "moving" animations) and a ready-made **behaviour**: scenery;
  player (platformer: run, jump, climb ladders, swim; or top-down: eight directions); enemy (patrol, or chaser
  within its sight); collectible (adds its value to the score); hazard. The built-in tile flags work for players.
  Enemies hurt the player, who goes back to where it started; a platformer player can land on them.
- **Title and end screens** (Game → Title & end screens): the title screen comes before the first map and waits
  for A; the end screen comes after the last map's goal (or a *Win the game* action), shows the score, and A goes
  back to the title. Each has a picture (any sprite, with an animation, up to eight times bigger), a big title, a
  line, a blinking prompt, a palette and its background and text colours, with a live preview of the console's
  screen. `{score}` and `{name of a variable}` in a text show their values. Either can be switched off; new projects
  have both.
- **Sound effects** (Sound tab): made by a small synthesiser from settings, so they are tiny in the project: a wave
  (square, triangle, saw, sine or noise), a pitch that can slide from start to end, attack / hold / decay times,
  pulse width (square), vibrato, a pitch jump partway through (a coin's ding) and volume. Ready-made kinds start
  you off (Jump, Coin, Hit, Power-up, Explosion, Laser, Blip, Random), **Mutate** makes a small random change, and
  every change plays the sound so you hear it. The page shows the sound's wave and length.
- **Tunes** (Sound tab): four channels (melody, bass, chords, drums), each with its own wave, volume and fade. A
  grid of notes (two octaves at a time, **Higher** / **Lower**) by steps (32 at a time, **<** / **>**; up to 256
  steps; four steps a beat): click a square for a note (and hear it), click a note to take it away, and **drag a
  note's right end** to make it longer or shorter (a note can't run into the next one: it ends where you let go).
  Right-click still makes the note before go on one step. **Effects** for single notes: pick one and click notes
  to give it to them (again: take it off) — **Trill** (with the note above, 16 times a second), **Vibrato**,
  **Slide up** / **Slide down** (an octave over the note), **Bend in** (from a tone below), **Major chord** /
  **Minor chord** (played very fast, like old consoles), **Short** (cut after 60 ms) and **Echo** (struck again
  every half step, softer each time); a small mark on the note shows it. Tempo in beats a minute. **Play** plays
  it with a moving line.
- **Songs** (Sound tab → **+ Song**): the music editor, a piano roll like a DAW's. Up to **8 tracks**; each has an
  **instrument** — a waveform (**Square** with a pulse width, **Triangle**, **Sawtooth**, **Sine**, **Noise**) or a
  **Sample** (one of your audio files, with the note it was recorded at and an optional loop for held notes) — with
  an envelope (attack, decay, sustain, release), a **slide in** (each note starts some semitones away) and
  **vibrato**, plus its volume and pan, **M**ute and **S**olo. The roll shows the chosen track's notes bright and
  the others faint: **click and drag** to draw a note as long as the drag (a click alone gives the last length),
  **drag a note** to move it (the selected ones together), **drag its right end** to resize it, **right-click** to
  delete; **Shift-click** or **Shift-drag** selects. The **velocity lane** below sets each note's loudness. The
  **Grid** (beat, 1/8, 1/16, 1/32, triplets, free) is what notes snap to; **Zoom** and **Rows** size the roll; the
  wheel scrolls. The **ruler**: a click puts the **cursor** there (Play starts from it, Paste puts notes there), a
  drag sets the **loop**. The **strip** above shows the whole song: a click goes there, a drag across bars chooses
  them for **Copy bars**, **Paste bars** (at the cursor's bar, every track, the song growing if needed) and **Clear
  bars**. **Markers** name places (scripts jump to them). Tempo, bars, beats in a bar and Loop at the top;
  **Play**/**Stop**, **From the start**, **Metronome**, **Follow** (the roll follows the playhead). Once the roll is
  clicked: **Space** plays and stops, **Delete** deletes, the **arrows** move the selection a grid step or a
  semitone (Shift: an octave), **Cmd+A / C / X / V** select all, copy, cut and paste. **Keys: on** makes the computer
  keyboard a piano (Z S X D C V G B H N J M , for one octave, Q 2 W 3 E R 5 T 6 Y 7 U I for the next; **Oct -** / **Oct
  +**), and **Record** writes what is played: at the playhead while playing (snapped to the grid, as long as the key
  is held) or at the cursor a grid step at a time while stopped (keys held together make a chord). Edits while it
  plays are heard straight away. The song plays on the console's own song player, so what you hear is what the game
  plays; a song costs kilobytes in the cartridge. A tune can become a song with **Make a song from this tune** (its
  page). Songs are music for maps, screens and **Play music** like tunes; scripts have `kb.song_beat()` (where the
  music is, in beats), `kb.song_mute`, `kb.song_jump`, `kb.song_tempo` ([docs/LUA_API.md](../docs/LUA_API.md#songs)).
  Notes are recorded from the computer keyboard (a USB MIDI keyboard is not planned).
- **Audio files** (Sound tab → Import audio): type the path of a WAV, Ogg Vorbis, MP3 or **FLAC** file, or of an **XM or MOD
  tracker module** (played through once and recorded; a song that loops is cut where it starts again, and one
  that never ends at ten minutes); it is made mono at 22,050
  samples a second, quiet ends trimmed and made as loud as it can be (both optional), and copied into the project's
  `sounds` folder. Play it, rename it, delete it. Its page shows the whole file as a picture: **drag across it** to
  choose a part, then **Use only this part** (a trim: the rest stays in the file, dimmed, and **Use it all** brings it
  back) or **Loop this part** (shown green: music and looped sounds play the start once, then repeat that part; **Play
  looped** hears it, **No loop** ends it). **Its note** is the pitch it was recorded at, found when it is imported
  (**Find the note** looks again; drums and noise have none), so a song's sample instrument plays it in tune; choosing
  it as a sample takes its note and loop. The game gets only the part used, and the loop as `snd:loop()`.
- **MIDI files** (the same import box, a `.mid` file): become a **song**, not audio. Each channel with notes is a track
  (up to eight: those with the most notes), its instrument chosen from the General MIDI program (pianos a soft square
  wave, basses a triangle, strings a sawtooth, ...); channel 10, the drums, is a noise track with kicks low, snares in
  the middle and cymbals high. The tempo with its changes and the first time signature are kept; what is simplified (very many small
  tempo changes, extra instruments, notes past bar 999) is said when it is imported. Formats 0 and 1, timed in beats (nearly every file).
- **Music:** a map's **Music** (Map settings) loops a song, tune or audio file while that map is played; a map with the
  same music carries it on, and one with none leaves what was playing. The title and end screens have their own
  music, and events have **Play music** (or no music). Renaming a sound renames it everywhere it is used.
- **The game's own sounds:** an effect called `jump`, `collect`, `hurt`, `stomp`, `bounce`, `break`, `next map`,
  `win` or `start` is played at that moment in place of the console's beep.
- **Variables** (Game → Variables): named whole numbers with a start value, optionally shown on screen under the
  score. Renaming one renames it in the events that use it. Events and scripts read and change them.
- **Dialogue** (Game → Dialogue): conversations by name. Each has up to 16 lines: who speaks, a portrait (any
  sprite, shown up to 32×32) and the words (`{variables}` filled in; long words go on over more boxes). The last
  line can offer up to four **choices** (Up/Down, then A); a choice can set a variable and go on to another
  dialogue. Lines are added (the same speaker goes on), moved and deleted; renaming a dialogue renames it in
  choices, events and How to play. The preview is drawn the way the game draws it (the test compares them pixel
  for pixel), with a chosen choice. In the game the words are typed out (A or B shows the rest of the box, then
  the next box); the game waits while a dialogue is open.
- **Menus & text** (Game → Menus & text): the **font** — Kirabako Mono (the console's own), Sans (each letter only
  as wide as it is), Bold, Tall (twice as tall) or Tiny (an original 3×5 font in capitals) — the **box** (plain,
  rounded, double, with a shadow, **no box** at all (the words alone), or a **picture**: a sprite you draw, cut in
  nine — its corners, a third of its width and height each, stay as drawn and its edges and middle repeat to fill
  any size; see-through pixels show the game behind), its colours (inside, edge, words, the chosen item), the **typing speed** (letters
  a second, 0 at once), dialogue at the bottom or the top, and a **letter sound**. The **ready-made menus**: a
  **pause menu** on START (Continue, Restart this map, Save the game when there are save slots, Quit to the title;
  on for new projects), and **lives** (0: no limit; otherwise LIVES on screen and, when they run out, a **Game
  over** menu: Try again or Quit; the sound `game over` plays if the project has one). *Try again* and *Restart this map*
  give back the score and the variables the player came into the map with, so nothing there counts twice. **Saved games:** 0 to 4
  **save slots**; with more than one, a new game first asks which slot to use (each shows its map and score);
  **Save at each map** saves whenever a map starts; the pause menu's Save and the event action **Save the game**
  save at any time. A save keeps the map, where the player is, the score, deaths, every variable and what scripts
  keep in `game.data`; it is the cartridge's one save (`kb.save`), so the console keeps it per game. The **title
  menu** (optional) replaces the title's prompt with your own items, top to bottom, each with its own words
  (`{variables}` filled in) and what it does: **Start a new game**, **Continue the last game** (only shown once
  there is a save), **Choose a saved game**, **Show a dialogue** (How to play, the story so far, credits), **Run
  Lua** (one line: an option such as `game.set_var("hard", 1 - game.var("hard"))` with the words `Hard: {hard}`;
  variables set on the title are kept into the new game), or **Quit** (back to the console's Library). Items are
  added (up to 8), moved and deleted. A preview shows the dialogue box, the pause menu, Game over and the title
  with its menu.
- **HUD** (Game tab → HUD): what stays on the screen while the game is played. Until you make your own, the game
  shows the automatic one (the score once there is one, lives, the variables marked "on screen"). **Make my own
  HUD** starts from exactly that; then add **Words**, **Numbers** (the score, lives left, a variable, seconds on this
  map or in the game, things left to collect; with 0s in front, or as a clock for timers), **Bars** (full at a
  number you choose; filled, empty and edge colours), **Icons** (a sprite for each — hearts for lives — and another
  for the empty places), **Pictures** and a **Mini-map** (the main layer's solid tiles and the player as a dot).
  Drag items on the preview (the first map's screen as the game starts, drawn by the game's own steps) or type
  where they go; each has colours, a shadow, the console's font (1–4 times as big) or the game's, and **Shown**:
  always, or only when the score, lives or a variable is something (a key icon only once the key is found). **Try**
  shows another value in the preview without changing the project; items hidden now are marked in the list. With
  your own HUD, a variable's **On the HUD** button adds or takes away an item showing it. In scripts:
  `game.hud_show(name, false)` hides an item and `game.hud_show(name, true)` shows it again.
- **Cutscenes** (Game tab → **+ Cutscene**): little films on one map while the game stands still. The **timeline**
  has a row for the camera, one for each object it moves (up to six; one not on the map is made there), and one for
  **cues**: show dialogue (the cutscene waits for the talk), a message, a sound, music, wait for A, set a variable, a
  shake, a flash, particles, a line of Lua. Click or drag along the top to move the playhead and see that moment in
  the preview; **+ Camera key**, **+ Object** and **+ Cue** add at the playhead; drag keys and cues along their rows
  to retime them; drag on the preview to move the chosen key (an object follows the mouse; for the camera the map
  does); **Smooth** eases into a key. **Play** runs it in the preview. Settings: its map, its length, dark **bars**
  top and bottom, **START skips** (the rest of its variables are still set and everything ends where it would
  have), and the **HUD** hidden or shown. Play one with the event action **Play a cutscene** (the event waits until
  it is over) or `game.cutscene(name)`. Renaming it renames it in actions; deleting it clears them.
- **A map's name** (Map settings → Name on screen) is shown for two seconds as the map starts only when you switch
  it on (off for new maps).
- **Visual events** — rules without code, for the whole game (Game → Game events), a map (Map settings → Events for
  this map) or an object (its page → Edit events). Each event is: **when** (when the game / map starts or the
  object appears, every frame, every few seconds, when a button is pressed, when the player touches the object,
  **when the player talks to it** — A next to it, within 6 pixels; that A does not also jump),
  optionally **only if** a variable or the score *is / is not / is less than / is more than / is at most / is at
  least* a number, then **actions** done in order: add to the score, set or add to a variable, show a message
  (with `{variables}`), play a sound (the project's sounds, or the built-in jump, coin, hit, power-up, explosion,
  blip, door and thunder), play music (or stop it), move, set speed,
  put at a place, make an object, remove this object, hurt the player, go to the next map or a map by name, win the
  game, change a tile, **wait**, shake the screen, run one line of Lua, **show dialogue** (the event waits until
  the talk is over, so the next actions can check what was chosen), **save the game** (into the slot being
  played; needs save slots), **show particles** (on this object or the player, or at a place on the map) or **stop
  particles**, **flash the screen** (a colour fading away), **fade the screen** (out to a colour, or back in: it
  stays faded, even on another map, until faded back) and **cycle colours** (palette slots turned round, one step
  every few frames, for water and lava; 0 stops). Events and actions move up and down and
  are deleted with their buttons. **Reference** opens the event reference beside them. **Show as Lua** shows the same events as the commented Lua the game runs
  (`events.lua` in the exported cartridge), to learn from. An event's map or object going (deleted) takes its
  events with it.
- **Object scripts (optional):** an object can have a Lua script. **New script for this object** makes one from a
  template and chooses it; **Edit this script** opens it. The game calls `on_start(self)` when the object appears,
  `on_update(self)` every frame after its behaviour, and `on_touch(self, player)` when the player starts touching
  it. Three more are for scripts that draw or run whole parts of a game: `on_draw(self)` draws with the map (map
  pixels, after the object's picture), `on_hud(self)` draws over everything (screen pixels: a score, a menu, a
  battle), and the player's `on_hurt(self)` decides what being hurt does (return `true` to stay where it is:
  hearts, lives). An object with no picture whose script draws shows no box. `self` has `x`, `y`, `vx`, `vy`,
  `face`, `look_x` / `look_y` (the way a top-down player last walked), `ox`, `oy` (its picture's origin), `alive`
  (false removes it), `hidden` (true: not drawn, still there; for an object that only runs things) and `type`; keep your own values (even functions) on `self`. One script can serve several objects; renaming a script keeps objects and flags pointing at it.
- **The game API for scripts (and events):** `game.player`, `game.score()`, `game.add_score(n)`,
  `game.var(name)`, `game.set_var(name, n)`, `game.add_var(name, n)` (variables; `"score"` is the score),
  `game.fill(text)` (fills in `{name}`), `game.hurt(object)`, `game.message(text [, seconds])`,
  `game.sound(name)` (a project sound, or a built-in one), `game.music(name)` (loops it; `nil` stops the music),
  `game.shake([seconds])`, `game.particles(name, x, y)` or `game.particles(name, object [, dx, dy])` (particles
  from Art → Particles, at a place or following an object; it returns them), `game.stop_particles([name or what
  game.particles returned])`, `game.flash(colour, seconds)`, `game.fade_out(seconds [, colour])` and
  `game.fade_in(seconds)` (the palette fades to a colour and stays so, even on another map, until faded back),
  `game.cycle(first, last, frames)` / `game.cycle_stop()` (palette slots turned round; they stop when the map
  changes), `game.hud_show(name, on)` (an item of the project's own HUD hidden or shown again),
  `game.cutscene(name)` (plays a cutscene; a script that can wait waits until it is over), `game.in_cutscene()`,
  `game.spawn(name, x, y)` (a new object of that type; it returns
  it), `game.objects([name])` (the objects still there), `game.get_tile(x, y [, layer])`,
  `game.set_tile(x, y, id [, layer])`, `game.find_tile(id [, layer])`, `game.next_map()`, `game.go_map(name)`,
  `game.win()`, `game.end_game()` (the end screen without the win sound: game over), `game.remove(object)`,
  `game.touching(a, b)`, `game.freeze(on)` / `game.frozen()` (stops the behaviours, the player being hurt and
  things being collected while a script shows its own screen), `game.draw_sprite(name, animation or frame, x, y
  [, flip [, scale]])`, `game.data` (a table every script shares, emptied for a new game), `game.log(text)` (a
  line in the log when testing), `game.deaths()`, `game.map_name()`, `game.wait(seconds)` (events only),
  `game.dialogue(name [, done])` (in an event it waits and returns the choice's number; in a script it returns at
  once and calls `done(choice)` at the end), `game.say(text [, who [, portrait sprite]])` (one box of words),
  `game.talking()`, `game.text(text, x, y [, colour])` and `game.text_width(text)` (the project's font),
  `game.box(x, y, w, h)` (a box in the project's style), `game.save([slot])`, `game.load(slot)`,
  `game.saved(slot)` (`{ map, score, deaths }` or nil), `game.last_save()`, `game.delete_save(slot)`; an object's script can have `on_talk(self, player)`
  (A next to it), plus the console's `kb` functions ([docs/LUA_API.md](../docs/LUA_API.md)). A script error is
  shown at the bottom of the game screen, naming the object or flag, and the game goes on.
- **Learn Lua** (Scripts tab → Lessons): twenty short lessons for absolute beginners. Part 1, *Your first Lua*:
  showing words, variables, moving with the buttons, if, loops, functions, tables, random numbers and time, sounds,
  and things touching. Part 2, *Scripts for your Studio game*: an object's own script, on_touch, following the
  player, shared variables, making new objects, talking. Part 3, *A whole game, step by step*: "Catch the stars" in
  four steps, each marking what is new. Every lesson has a few short paragraphs in plain words, **what it is for**
  in a game, an example with a note on every line, the buttons it uses, and **Try this** changes to make. The
  example runs on a little screen beside it — part 1 and 3 as a small program, part 2 as the script of an object in
  a small game with a player — and runs again by itself half a second after the code changes (only when it is
  valid Lua; otherwise the mistake is shown with what it means in plain words, and the old version keeps running).
  Click the screen to use the keyboard there (Esc gives it back). **Reset code**, **Copy the code**, **Use in my
  game** (part 2: the code becomes a script of your project), Back and Next. Edits to each lesson are kept while
  the Studio is open. The example stops when you leave the page, and waits while Play runs a game (one game at a
  time). The lessons are written in `studio/learn/lessons.txt` and also make the guide
  [docs/LEARN_LUA.md](../docs/LEARN_LUA.md).
- **Lua cheat sheet** (the button at the bottom right, from any page; also Scripts tab → Cheat sheet): a window over
  the editor with about a hundred lines of Lua, each with what it means: the basics, choosing and repeating,
  functions, tables, maths, a whole program, drawing, buttons, sound/random/time, an object's script, the game's
  helpers, and common mistakes (what Lua's error messages mean). **Find** filters it; clicking a line copies it.
- **Scripts and the Lua editor:** **+ Script**, or **Import .lua** to copy a file in (tabs become four spaces).
  Line numbers, Lua colouring, selection with the mouse and Shift+arrows, Tab, Return keeping the indentation,
  ⌘A/⌘C/⌘X/⌘V and undo. The engine's own Lua checks the script as you type ("Lua syntax OK" or the error and its
  line). The page says which objects and flags use the script. **Autocomplete:** typing `kb.`, `game.`, `self.`,
  `math.`, a method after `:` or any two letters of a name lists what matches (eight at a time) with how the chosen
  one is written and what it does; Up and Down choose, Tab or Return puts it in (with its `(`), Esc closes the list.
  The list comes from docs/LUA_API.md (every `kb.*` function, checked by a test) and studio/learn/api_game.txt (every
  `game.*` function of the runtime, also checked, `self`'s fields, the hooks and some of Lua's own). **The help
  line** under the code says what the call the cursor is in takes and does, or the mistake on that line.
  **Markers** in the margin: red for a mistake in the Lua, or for an error the script hit when it last ran in Play
  in editor (the line its message names); yellow for a `kb.` or `game.` name that is not Kirabako's ("did you mean
  kb.rectfill?"); comments, strings, `game.data` and your own fields are left alone.
- **Export** (Game tab): what the console shows about the game — name, a description (the console's Info
  screen), the kind (Game, App or Demo: the Library folder it goes in), developer, version, ID — and a **16×16
  icon** for the Library and SD card screens (draw it with Pencil, Fill, Line and Box, or **Start from a sprite**,
  which shrinks the sprite to fit). **Export** writes the cartridge folder and the same thing as one `.kbx` file
  into a folder you choose (`Exports` next to your projects at first), replacing an earlier export of the game,
  then checks every file the way the console reads it (the same check as `kirabako-pack check`); problems are
  listed by file and nothing is packed until they are fixed. **Show the file** opens it in the Finder (or Explorer). **Eject to
  code** makes `<name>-code` next to the export: the game as a normal SDK cartridge folder (the runtime as `main.lua`,
  the data as `game.lua`, the events as commented `events.lua`, scripts, pictures and sounds) with a README saying
  what each file is and how to run, check and pack it with the SDK's tools. It is checked like an export; the
  Studio project stays as it is, and a folder already there is never written over.
  **Copy to a card**: every card or drive this computer has mounted is listed (looked at every two seconds) with
  where the file will go — on an **RG CubeXX's card** (its SHARE partition, recognised by its name or its `roms`
  and `system` folders) into `kirabako/`, where its Library finds it; on any **other card** into `kirabako/`, or
  at the top if the card already has cartridges there (the console looks at the top first, then in `kirabako/`).
  **Add to the Simulator Library** puts it in the simulator's games folder. A copy is written under a temporary
  name, renamed, and read back as the console would; eject the card before taking it out.
  **Make for sharing** (under Copy to a card) is for people without a Kirabako, from the last export, next to it:
  - **Mac app**: `<name>-macos-arm64/<Name>.app` with the player (`kirabako-run`) inside as the app's program, the
    game as `Resources/game.kbx`, an icon made from the game's icon (PNG at 128 to 1024 pixels, kept square), and
    a `READ ME.txt` saying how to open it the first time. On a Mac the Studio also copies the libraries the player
    needs that are not part of macOS (SDL2) into `Contents/Frameworks`, points the player at them
    (`install_name_tool`) and signs everything ad hoc (`codesign -s -`, from the Xcode command line tools), so the
    app runs on a Mac that has never had Homebrew. There is no Apple developer account, so it is **not notarised**:
    the first time, people Control-click → Open (macOS 15: System Settings → Privacy & Security → Open Anyway).
  - **Linux**: `<name>-linux-<kind>/` with the player as `<name>`, `game.kbx`, a 128-pixel `icon.png` and a READ ME
    (it needs SDL2, which most Linux desktops have; the READ ME says how to install it).
  - **Windows**: `<name>-windows-x86_64/` with the player as `<Name>.exe`, `game.kbx` and a READ ME. The program has the
    game's icon and opens no console window, and needs nothing installed (SDL2 is inside it). It can be made on every
    system: on a Mac, put `kirabako-run.exe` from the Windows download in the Players folder.
  - **RG CubeXX card folder**: `<name>-rg-cubexx/` with `SHARE/kirabako/<name>.kbx` for the card's SHARE drive and,
    with **With Kirabako**, `KNULLI/boot/overlay` (Kirabako itself, for a KNULLI card that does not have it yet).
    **Starts at switch-on** adds `SHARE/kirabako/autostart.txt`: the console starts that game when it is switched
    on (hold START + SELECT for the Kirabako menu). With a CubeXX card in the computer, **Put it on SHARE** copies
    the game (read back) and the autostart file there.
  The players: the one Play uses on this computer, plus any you put in **`Kirabako Projects/Players`** — for
  example a `kirabako-run` built on a Raspberry Pi (`cmake -B build && cmake --build build` there) gives a **Linux
  (64-bit ARM)** button on the Mac, and one from the Mac gives a Mac app button on Linux. Each is recognised from its
  first bytes (Mach-O, ELF or Windows PE, and the processor), whatever its name; one button per kind. A folder made here is
  replaced when made again; a folder of the same name that the Studio did not make is left alone. The player starts
  the game beside it when given none (`Resources/game.kbx` in an app, `game.kbx` next to it otherwise) and keeps
  saved games in the user's folder (`~/Library/Application Support/Kirabako/saves`, `~/.local/share/kirabako/saves`, `%APPDATA%\Kirabako\saves`).
- **Play in editor.** **Play** makes the project into a debug cartridge in the project's `.play` folder and runs it
  inside the Studio, on the engine the console uses, at the console's 60 ticks a second. The game starts with the
  title screen (if it is on), then the first map; **Play here** (World tab) skips the title and starts on the
  map being edited with the player in the middle of the view (moved to the nearest free place if that is inside a
  wall). The game's window floats over the editor; drag it by its title. In it:
  - **Click the game** to play it with your keys (arrows; Z is A, X is B, C; A and S are L and R; Return is Start;
    right Shift is Select). While it has the keys they do not type into the editor; **Esc** or a click outside the
    game window gives them back.
  - **Pause**, **Step** (one tick at a time), **Restart**, **Stop**, and 1×, 2×, 3× sizes. Or **drag the window's bottom right corner** to any size: the
    game stays square and as large as fits. (The tutorial, the event reference and the Lua cheat sheet can be resized
    the same way.)
  - **Boxes** draws the collision boxes on the game: corners on solid tiles, a box round each object's hit box and
    a double box round the player's.
  - **Reload: on** (the default): change anything (a map, a sprite, a script, a variable) and half a second after
    you stop, the game is made again and starts where you were: the same map, the player in the same place, the
    score, deaths and variables as they were. Things only a running game knows (where enemies had walked to,
    `game.data`, timers) start again. Turn it off to try several changes at once, then press Restart.
  - **Watch**: the mode (title screen, playing, frozen, won), the map, score, deaths, collected, time and the
    player's position; every variable; and what scripts keep in `game.data`. Four times a second.
  - **Objects**: every object on the map with its position (the player marked, removed ones marked "gone"); click
    one to see everything about it (`x`, `vx`, `on_ground`, `face`, its timers, the fields its script set, ...).
  - **Log**: `game.log("text")` and `print(...)` from scripts, script errors (the game goes on), and the Studio's
    own notes (a reload, what the game was made with). It keeps its lines across reloads.
  - **The frame-time meter**: a bar a frame for update and draw together, with a line at the console's 16.7 ms.
    It measures this computer, which is much faster than a Raspberry Pi 3B or an RG CubeXX: use it to find frames
    that stand out, and try the game on the console for its real speed.
  - **Own window** runs the game in a window of its own with `kirabako-run`, as Play did before. That window can be any
    size, and the picture fills it (F6: whole pixels only; F11: full screen).
  - **In the simulator** (also on the Export page) starts the simulator, the whole console, with the game in its card
    slot and already running; hold START and SELECT there for the console's menu. The Studio looks for the simulator
    beside itself (`KIRABAKO_SIM` names another one); without one the button is not shown.
  A game that stops with an error shows the console's error screen and the error beside it; fix it and it
  reloads. The debugger exists only in these debug cartridges: a game made with **Export** has none of it.

## Moving pictures, places and rules (2026-12-23)

- **Moving backgrounds** (a 2D map's Map settings): up to six pictures behind the map or in front of it. **Ready-made** draws
  stars, clouds, hills, a city at night, a forest, the sea or a cave as two sprites in the map's own colours, to use as they
  are or to change; **+ From a sprite** takes any of yours (an animated one plays). Each follows the map by a percentage (0%
  stands still like the sky, 100% moves with the ground), can drift by itself and repeat across and down.
- **Animated tiles** (tile set editor → **Animate this tile**): up to eight frames, 1 to 30 a second. A tile of an auto-tile
  set animates the whole set. The map view moves too (**Moving** switches that off).
- **47 auto-tiles**: like the 16, with the corners inside a bend.
- **Particles drawn as a sprite** (Art → Particles → **Drawn as**): its frames play once over each particle's life.
- **Transitions for the title and end screens** (**Arriving**), as maps have.
- **Areas** (map editor, the **Areas** layer): drag to mark a place, name it, **+ Event here**. The map event *When the player gets
  to a place* runs once each time they come in. (On 3D maps the places are the trigger things.)
- **Behaviours**: **Moving platform** (across, up and down or round; carries whoever stands on it; a raft for a player seen
  from above), **Shot** (with the action **Shoot**: the way it faces, at the player, up, down, left, right, so many at once),
  **Checkpoint**. Enemies have **Hits it takes**.
- **Events**: the action **Otherwise** splits an event with an Only if in two; new triggers *The moment something is true*,
  *When it is gone* (objects) and *When the last one is gone*; the actions **Shoot** and **Start again from here**. Renaming an object
  or a map now changes the actions that name it.
- **Best scores** (Title & end screens → End screen): after the end screen, the five best with three letters each, kept with
  the saved games. Scripts read them with `game.best_scores()`.
- **Tempo changes** inside a song (song editor, under Markers): up to 32. `kb.song_tempo(bpm)` keeps them in proportion.
- **Small audio** (an audio file's page → **In the game**): a finished game gets it as Ogg Vorbis, about a sixth of the size. On by
  itself for anything over 4 seconds you import; the project keeps the WAV, Play uses the WAV, and so does a song's sample.

A game with animated tiles or sprite particles needs this version of the console's program (or a newer one) on a Pi or a
CubeXX: an older one stops it with an error, and plays a song with tempo changes at its first tempo.

## 3D maps

A 3D map is played in 3D by the console's own 3D renderer: a grid of **blocks** (up to 64 across, 64 deep and 16
high), **things** put on it, the player's **start**, the sky, light, fog and a camera that follows the player. It
needs no tiles, sprites or objects: World tab → **+ 3D map** makes one (the W and H boxes give its width and depth)
with a floor of grass, and the first one gives the project six **materials** to build with.

- **The picture** is the console's 240×240 screen, drawn by the engine with the meshes and materials the game uses,
  so what you see is the game. **Right-drag** turns the view round, the **wheel** goes nearer and farther (sideways
  on a trackpad turns), **middle-drag** slides it; the buttons above it do the same (Turn, Higher, Lower, Nearer,
  Farther, Whole map). **Game view** shows it through the game's camera from the start.
- **Build page:** **Build** adds a block of the chosen material on the side of the block you click, or on the
  dotted grid where there is none (− and + move the grid's **layer** up and down); **Remove** takes one away;
  **Paint** gives one another material; **Put things** puts a shape (Block, Ball, Gem, Spike, Ring, Tree, Person,
  Teapot) or one of your models there, in the middle of the cell, as **scenery** (solid or not), a **pickup**
  (adds its worth to the score; spins), the **goal** (the map is done: the next map, or the end), a **hazard**
  (hurts: back to the start, a life lost), a **sign** (its words show when the player walks into it) or a
  **trigger** (invisible in the game: the map's events *When the player gets to a place* run as the player goes
  in); **Choose** picks a thing to change (its outline is drawn) and drags it; **Start** sets where the player
  starts (the arrow is the way it faces); **Shape ground** makes hills (below). The page counts the blocks, the things and the triangles the view draws.
- **The player drives** (World page): a car instead of someone on foot, with no script. Left and Right steer, A (or Up)
  is the gas, B (or Down) brakes and backs up; holding L or R in a bend drifts, and a long drift ends in a burst of
  speed. Set its top speed and how fast it picks up, and choose the material that is **the road**: everywhere else it does
  less than half its speed. The camera stays behind the car. Sound effects named *turbo* and *bump* replace the built-in ones.
  Scripts can read `game.player.v` and `game.player.offroad`, and set `game.player.boost` (seconds of extra speed).
- **Shaped ground** (Build page → Shape ground → **Make shaped ground**): hills and slopes in place of the bottom
  layer of blocks (their materials are kept; blocks above stay). Hold the button over it to **Raise**, **Lower**,
  **Level** (as high as where you press) or **Smooth** it; the brush is 1 to 12 blocks across. A stroke is one Undo.
  Things and the start standing on it go up and down with it. Paint gives a cell another material, Remove makes a
  hole, Paint through the grid fills it. The player walks up slopes of up to 1.5 blocks for each block along;
  steeper ground is a wall. **Back to flat blocks** undoes it all.
- **Things' events** (Thing page → **Events for this thing**): each thing can have its own, like an object's on a
  2D map — when it appears, every frame, every few seconds, a button, when the player touches it, when the player
  talks to it (A, close and facing it). Move, Set speed and Put at are in blocks: across, deep and up. A thing with a
  speed goes on until a block, the map's edge or the player is in its way, follows shaped ground it stands on, and
  carries the player standing on it (a lift, a raft). Set speed in a map's event pushes the player, or throws it up.
  Copying a thing copies its events.
- **Thing page:** the chosen thing's name, shape or model, material, role, worth or words, place (in tenths of a
  block), turn, size, whether it spins; Copy and Delete.
- **World page:** the size (Resize keeps what fits); the **sky** — one colour, fading to the horizon, hills on the
  horizon, or night with stars — **clouds** (a few, some or many, their colour and how fast they drift), its colours and the ground's beyond the map, a sun (a moon at night) where the
  light comes from; the light's direction, height and how much reaches the shadows; **fog** from and to (blocks);
  the **camera**: behind the player (Left and Right turn, Up and Down walk), around the player (the arrows walk
  away from and across the camera; hold B with Left or Right to turn it), standing still (put it where the view
  is), or through the player's eyes, with its distance, height and field of view; the **player**: its shape or
  model, material, size, speed, jump and gravity, and the way it faces at the start. A is jump in every camera.
- **Map page:** the map's name, palette, music, name on screen, how it arrives, particles and its events, as for
  any map.
- **3D materials** (World tab, under the maps): how surfaces are coloured — shaded from a dark slot in shadow to a
  light one in full light, one colour, glowing (never darker than its dimmest colour), hard cartoon bands, or a
  sprite's first frame drawn on every face (with how many colours shadow takes off and the darkest it goes); flat
  faces (a cut-gem look), dithering or hard bands between colours, ignoring the light, back faces drawn. Its page
  turns a ball, a block or a teapot under the light. Deleting one takes its blocks away.
- **3D models** (World tab → Import model): an OBJ file from Blender, MagicaVoxel or another 3D tool (up to 1 MB),
  checked as it is imported. It stands on its base, centred (or keeps the place it was made at), is turned up if it
  was made with z up, and starts at a size (its longest side, in tenths of a block); things made from it can be
  bigger or smaller each. Only its shape is used: its colours are the material of each thing made from it.
- **In the game** (`world3d.lua`, written into games with 3D maps): the blocks become one mesh per material for
  each 16×16 columns, with the faces two blocks share left out; what is behind the camera or past the fog's end is
  not drawn. The player walks and jumps in the blocks (the edges of the map are walls; falling off the bottom
  hurts), solid scenery stops it, and the camera is kept in front of walls. Events, variables, the HUD, messages,
  sounds, music, particles, fades and transitions work as on 2D maps; actions about tiles and 2D objects do
  nothing there. Scripts get `game.player` (the 3D player: `x`, `y`, `z` in blocks, `turn`), `game.things([name])`
  and `game.thing(name)` (the things still there: `x`, `y`, `z`, `turn`, `vx`, `vy`, `vz` its speed, `s` its size,
  `alive`, `hidden`), `game.ground_at(x, z)` and `game.flat()` (true on 2D maps). A game event that moves the player by
  pixels does so on 2D maps only.

## Map scripts

A map (2D or 3D) can have a script of its own: World tab, the map's settings, **New script for this map**. `on_start()` runs as the
map begins, `on_update()` every frame, `on_draw()` with the map (2D maps) and `on_hud()` over the game. That is the place
for the rules of a whole level, such as a race's laps, or for a game that has no player object. For music games,
`game.song_notes("song", "track")` gives the notes of a track drawn in the music editor (a muted one, for the steps) and
`kb.song_beat()` says where the song is. Pebble Cup and Lantern Parade are each made with one map script.

## Player settings: a game more people can play

Game tab → **Player settings**. Games can have a **Settings** menu for the person playing. It opens from the pause
menu, from a title menu item (**Open the settings**), with SELECT on a title screen without a menu, or from a script
(`game.settings()`). You choose what it offers:

- **Speed**: 100, 75 or 50 percent. Everything in the game slows down together, scripts included; menus, dialogue and
  music keep their speed. A button pressed in a frame that is skipped still counts.
- **Other buttons**: the player picks something a button does, then presses the button that should do it. The two
  change places, so no button is ever lost. Write what each button does in your game (Jump, Map, ...) and the menu
  uses your words. Scripts need no changes: `kb.btn("A")` is whatever button the player gave A's job to.
- **Less flashing**: no flashes or shaking, colour cycles never faster than twice a second, a hurt player blinks slowly.
- **Reading help**: words shown at once instead of typed out; messages that stay two and a half times as long.
- **High contrast**: each palette's five colours are spread evenly from black to white, keeping their hue and which is
  lighter than which, so any two differ by at least 2 to 1. Or choose one of your own palettes for it.

What the player chooses is kept next to the saved games. New projects have the menu; projects from before have it off.

## Languages

Game tab → **Languages** lists every text of the game by itself: dialogue and names, choices, messages from events and
cutscenes, signs, map names, the title, end screen and title menu, the HUD, plain texts in scripts
(`game.message("...")`, `game.say("...")`, `game.fill("...")`, `game.tr("...")`), and the ready-made menus' words. **+ Language**
adds French, German, Spanish, Italian or Portuguese with the menus' words already written (have a speaker check them),
or any other language by its name, up to eight. Write each text under the original; what is empty is shown in the
project's own language. A translation belongs to the words, so the same words are written once; if you change the original, its
translation waits under "words the game no longer has". The page warns about a `{value}` left out, a letter the fonts
lack, and one-line texts wider than the screen.

- The player chooses in Settings (always there when a game has languages), and a new game can ask first.
- **Play in ...** tries the game in the language you are writing.
- **Save the table** writes `translations.tsv`, a line a text and a column a language, for a translator to fill in with
  any spreadsheet; **Read it back** takes it in. Keep the first line and the original words as they are.
- The fonts have the letters of the languages written in Latin letters. The Tiny font has no accents (E for É). There
  is no Greek, Cyrillic, Chinese, Japanese, Korean, Arabic or Hebrew yet.

## How fast will it run?

In Play in editor, the **Speed** tab times each screen of the game as you visit it (the title, each map) and works out
how long a frame takes on an **RG CubeXX** or a **Raspberry Pi 3B**: the logic, the drawing and showing the picture,
against the 16.7 ms a frame has. It also counts pixels drawn (in screens), 3D triangles, drawings, Lua steps and
memory, and says what to do about a screen that is too slow.

**The consoles' speeds are guesses until you measure them.** On the console run developer mode → BENCHMARK; when it is
done it shows three numbers "FOR KIRABAKO STUDIO". Type them into the Speed tab (**Use these**): they are kept for all
your projects in `Kirabako Projects/device-speeds.txt`. Even then a time is an estimate: it scales what was timed on
this computer.

## Project files

A project is a folder, `MyGame.kbproj/`:

| File | What it holds |
|---|---|
| `project.json` | name, ID, developer, version, default sizes, palettes (five `#rrggbb` colours each), the sprite list |
| `sprites/<name>.json` | size, frame count, the sprite's palette (its number in the project), origin, hit box, animations |
| `sprites/<name>.png` | the frames side by side (wrapping into more rows when a row would pass 2048 pixels), as an indexed PNG: entries 0–4 are the palette slots (in the colours of the sprite's palette), entry 5 is transparent |
| `tilesets/<name>.json` | tile size, tile count, palette, collision per tile (`"solid": "0,1,1,…"`), flags by name for the tiles that have any (`"flags": { "3": ["ladder", "teleport"] }`), the first tile of each auto-tile set |
| `tilesets/<name>.png` | the tiles, 16 to a row (fewer for tiles over 128 pixels, so a row stays within 2048), as an indexed PNG like the sprites |
| `scripts/<name>.lua` | the project's Lua scripts, as plain files; `project.json` lists them and the custom flags (name and script) |
| `maps/<name>.json` | size, tile set, palette, background slot, each layer as rows of comma-separated cells (0 empty, otherwise tile number + 1), and the placed objects as `[type, x, y]` |
| `project.json` (also) | the object types (name, sprite, behaviour, speed, jump, gravity, value, range, animations, script) |
| `project.json` (also) | `title` and `ending` (the two screens, with their `music`), `variables` (name, start value, shown on screen), `events` (for the game, a map or an object by its number: `when`, `param`, an optional `if`, and the `do` list of actions) |
| `project.json` (also) | `description`, `type` (game, app or demo) and `icon` (its palette and 16 rows: `.` see-through, `0`-`4` the slots) |
| `project.json` (also) | `sfx` (each effect's settings), `tunes` (tempo, length, each channel's wave, volume and fade, and its notes as MIDI numbers, 0 nothing and 1 hold), `audio` (name, file, length; `trim` [first, end) frames, `loop` [start, end) frames from the trim, `root` its note, each only when set) |
| `sounds/<file>.wav` | imported audio, 16-bit mono at 22,050 Hz; a map's `music` is in its own file |
| `maps/<name>.json` (3D) | a 3D map also has `world`: `size` [across, deep, high], `blocks` (a list per height of rows of letters, `a` the first material, `.` empty), `ground` when it is shaped (`heights`, a row of numbers for each line of corners, in tenths; `cells`, letters as in `blocks`), `clouds`, `things` (shape or model, material, `at` in tenths, turn, size, role, value, spin, solid, text), `start`, `sky`, `fog`, `light`, `camera` and `player`; it has no tile layers |
| `project.json` (also) | `materials3d` (kind, `colours` [dark, light], sprite, steps, floor and the four switches) and `models` (name, file, z up, as made, size), each only when there are some |
| `models/<name>.obj` | an imported model, as imported |
| `songs/<name>.json` | a song, in the engine's song format (the same file goes into the cartridge; see docs/LUA_API.md), plus `name`, `bars`, each track's `solo` and a sample's `sample_name` (the project audio) for the Studio |

Everything is plain text or PNG, so projects work with git and the PNGs open in any image editor. A PNG edited
elsewhere in full colour is read back by brightness into the five slots. Saving the same project twice gives the
same bytes, and damaged or hand-edited files are refused with a reason, never half-loaded.

## How it is built

The Studio runs on the engine's own code (palettes, themes, JSON, PNG) plus two small third-party pieces:
[microui](https://github.com/rxi/microui) for layout and widgets and stb_truetype for text, with Fira Sans as the
interface font and DejaVu Sans Mono for code (licences in [THIRD_PARTY.md](../THIRD_PARTY.md)). The whole window is drawn in software into one
canvas at the screen's real pixel size (sharp on Retina), and SDL only shows it, so the entire app also runs
without a window. `tests/test_studio.c` uses that to click through the real interface by button name.

| File | Role |
|---|---|
| `st_canvas.c` | the software canvas: rectangles, blending, glyph masks, palette images |
| `st_font.c` | TrueType text through stb_truetype, glyphs cached as they are first used |
| `st_ui.c` | microui glue: theme, Retina scaling, palette images, the button register used by tests |
| `st_project.c` | the project model, its files, undo/redo |
| `st_app.c` | the app: start screen, tabs, left lists, help boxes, Start here, Game settings, palette and sprite editors, typed number boxes, the shared drawing tools |
| `st_maped.c` | the tile set, map and object editors |
| `st_code.c` | the Lua code editor (autocomplete, the help line, markers) |
| `st_api.c` | what Lua can call, read from docs/LUA_API.md and studio/learn/api_game.txt: completing, call help, name checks |
| `st_export.c` | the project as a cartridge: `manifest.json`, `main.lua` (the runtime), `game.lua` (the game as data), `events.lua`, and every sound as a WAV file in `sounds/` |
| `st_audio.c` | the synthesiser (effects and tunes made into samples), WAV writing, and audio import (decoded by the engine) |
| `st_sound_ui.c` | the Sound tab: the effect designer, the tune grid, audio import, and the sound menus other pages use |
| `st_song.c` | songs: tracks, instruments and notes, the song file (the engine's JSON), a tune made into a song, problems |
| `st_scene.c` | cutscenes: keys, cues, the sums for where things are at a time (shared with the game), renames |
| `st_scene_ui.c` | the cutscene editor: the preview, the timeline, the chosen key or cue |
| `st_hud.c` | the HUD: its items, their values, and drawing them as the game does (the editor's preview) |
| `st_hud_ui.c` | the HUD editor: the preview to drag on, the items and their settings |
| `st_world.h`, `st_world.c` | 3D: maps of blocks and things, materials, models, the built-in shapes, the meshes the game draws (blocks in chunks with hidden faces left out, shapes, fitted models), OBJ writing, rays, the JSON |
| `st_world_ui.c` | the 3D map editor (its picture drawn by the engine, the tools, the Build / Thing / World / Map pages), the materials and models pages and their previews |
| `runtime/world3d.lua` | the game's 3D part, written into games with 3D maps: the player in the blocks, the cameras, things' roles, triggers, the sky, culling |
| `st_fx.c` | particle effects: the presets, ranges, renames, and the engine's settings and timing (shared with the game) |
| `st_fx_ui.c` | the particle designer and its preview |
| `st_song_ui.c` | the music editor: the piano roll, velocities, ruler, arrangement strip, tracks and instruments, playing on the engine's song player, the keyboard piano and recording |
| `st_events.c` | visual events turned into commented Lua (for `events.lua` and Show as Lua) |
| `st_events_ui.c` | the events page, the variables page and the title / end screens page (with its preview, drawn by the engine) |
| `runtime/main.lua` | the game runtime every Studio game runs: behaviours, tile flags, custom flag and object scripts, events (with waits), variables, the title and end screens, camera, score (built into the Studio) |
| `st_main_sdl.c` | the window (SDL2): input in, canvas out, the speakers (the engine's mixer) for sound previews, Show the file (Finder) |
| `st_publish.c` | Export: the cartridge folder, the console's check (`kb_cart_check`), the `.kbx`, the cards and drives mounted, copying to them |
| `st_export_ui.c` | the Export page: the manifest's fields, the icon editor, export results, Copy to a card, Make for sharing |
| `st_standalone.c` | Make for sharing: what kind of program a player is, the Mac app (Info.plist, `.icns`, libraries put inside and signing with macOS's tools), the Linux folder, the CubeXX card folder and putting it on SHARE |
| `examples/make_lantern_meadow.c` | writes the example project `assets/examples/Lantern Meadow.kbproj` (`kirabako-studio-example`) |
| `examples/make_demos.c`, `demo_*.c`, `ex_kit.h` | write the five quick examples into `assets/examples` (`kirabako-studio-demos`; test `example_demos`) |
| `examples/make_templates.c`, `templates.c`, `tpl_art.h` | write the five templates into `assets/templates` (`kirabako-studio-templates`; test `template_projects`) |
| `st_decode.c` | MP3 (dr_mp3), FLAC (dr_flac), XM (jar_xm) and MOD (jar_mod) decoding for audio import; the decoders are in `third_party/` |
| `st_midi.c` | MIDI files (Standard MIDI File, format 0 or 1) made into songs |
| `st_play.c` | Play in editor's engine side: runs a cartridge in the Studio (`kb_session`), 60 ticks a second, pause and step, frame times, questions to the game (`kb_session_call` → the runtime's `studio_debug`), the log |
| `st_fonts.c` | the five dialogue fonts: the console's 5×7 font, Sans, Bold and Tall made from it, and the original Tiny 3×5; the picture of 96 characters a cartridge gets |
| `st_talk.c` | dialogue boxes, choices and menus drawn as the game draws them (for the previews), and word wrapping |
| `st_talk_ui.c` | the Dialogue page and the Menus & text page |
| `st_learn.c` | Learn Lua: reads the lessons and the cheat sheet (`learn/lessons.txt`, `learn/cheatsheet.txt`, built into the Studio), makes each example into a little cartridge, explains Lua's errors, writes the guide |
| `st_learn_ui.c` | the Learn Lua page (lesson, editor, the example running) and the cheat sheet window |
| `st_tutorial.c`, `learn/tutorial.txt` | the first-game tutorial: its steps (built into the Studio), the check that ticks each off, the Markdown |
| `st_evref.c` | the event reference: what each trigger and action does, its Lua made by the events compiler, the Markdown |
| `st_guides_ui.c` | the Tutorial window (and its glowing box) and the Event reference window |
| `learn/make_guides.c` | `kirabako-studio-guides`: writes `docs/STUDIO_TUTORIAL.md` and `docs/STUDIO_EVENTS.md` (test `studio_guides`) |
| `learn/make_guide.c` | `kirabako-studio-learn`: writes `docs/LEARN_LUA.md` from the lessons (test `learn_guide`) |
| `st_play_ui.c` | Play in editor's window: the game, its controls, Watch, Objects, Log, the meter, keyboard focus, reloading on change |

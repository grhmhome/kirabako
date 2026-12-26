# Kirabako Studio: the quick example games

Besides **Lantern Meadow** (the complete example, [STUDIO_EXAMPLE.md](STUDIO_EXAMPLE.md)), the Studio's start screen
has seven small games. Each shows a different kind of game, made mostly with short, commented object scripts on top
of the Studio's maps, objects and sounds. Click one under **Examples** to open your own copy, press **Play** to try
it, then open the **Scripts** tab to see how it works. They are demonstrations: each is a few minutes long.

All seven are written by `studio/examples/make_demos.c` and the `demo_*.c` files next to it (the program
`kirabako-studio-demos`), through the Studio's own project code. The test `example_demos` checks the shipped copies
in `studio/assets/examples` are exactly what the program writes, and `test_studio` plays each one in the real
engine with fixed button presses (Block Drop to a game over and a four-row clear, Star Patrol through its waves and
the mothership, the whole Locked Study puzzle, the Glade's cave, seal, shrine and guardian, and Crystal Quest's
battles up to the Shadow Knight, both of Pebble Cup's circuits, and a song of Lantern Parade without a miss).

## Block Drop (falling blocks)

**Play:** LEFT and RIGHT move the falling block, A and B turn it, DOWN drops it faster, UP drops it straight down.
Fill a row from side to side to clear it; every ten rows the blocks fall faster and the colours change. The game
ends when a new block has no room.

**How it is made:** the map is only a background. One object called **game**, with no picture, carries the script
`blocks`, which is the whole game: `on_start` makes an empty board, `on_update` moves the block and clears rows,
`on_hud` draws the board, the next block and the score over the map. Shapes come in shuffled sets of seven. Rows
cleared are kept in the variable *lines*, shown on the end screen; the end screen comes from `game.end_game()`.

**Colours for each level:** near the top of the `blocks` script, the list `LEVEL_COLOURS` names a palette for each
level from 2 on (level 1 uses the map's own palette); `colours_for(level)` switches with `kb.palette(...)` when a
new level starts, and starts the list again after the last one. Change the names to any of the console's themes
(listed in [LUA_API.md](LUA_API.md)), or write five colours of your own, darkest first, as
`{ "#11131f", "#3b4a7a", "#d8664f", "#5fc4b0", "#f6efdc" }`. The comments in the script say the same.

**Music:** *Late Night Blocks*, smooth jazz in F: sixteen bars (A A' B A) with a triangle melody (vibrato, bends, a
trill), a walking bass, soft chords off the beat and a brushed ride cymbal — about 40 seconds before it repeats.

## Star Patrol (a space shooter)

**Play:** the arrows fly the ship, hold A to fire. Three waves of drones (weaving, swooping, then diving and
shooting back), then the mothership. Three lives.

**How it is made:** the ship is a **top-down player** with a script that fires (`game.spawn("laser", ...)`) and an
`on_hurt` that takes a life instead of sending the ship back to the start. Lasers, drones, enemy shots, sparks and
the mothership are objects whose scripts move them (the music, *Patrol*, has four parts: the theme, a soaring middle,
a breakdown, the theme again); the enemies use the **hazard** behaviour so touching them hurts.
The **command** object (no picture) sends the waves, draws the moving stars behind everything (`on_draw`) and the
score, lives and the mothership's strength over it (`on_hud`). The mothership flashes when hit by being drawn
again with its colours swapped (`kb.pal`).

## The Locked Study (point and click)

**Play:** the arrows move the pointer. **B** changes what you do — EXAMINE, TAKE, USE, and then USE ... ON with
each item you carry (the sentence along the top shows it, and the item in use is framed) — and **A** does it to the
thing under the pointer. Find a way out of the room.

**How it is made:** the pointer is a **top-down player** with a tiny hit box at its tip. Every thing in the room
(fern, desk, clock, bookshelf, rug, painting, safe, door) is an object with a picture and a few lines of script
that put it on a shared list, `game.data.spots`, with its name and what each verb does (`examine`, `take`,
`use(item)`; a verb it leaves out gets the room's usual answer, like "You can't take that."). The **room** object
keeps the chosen verb, finds the thing under the pointer, shows the sentence, calls the thing's verb on A, and draws the items you carry, the talk box (the words appear a
few at a time) and the safe's code lock — which uses `game.freeze` so the pointer stays still while you choose
numbers. The pointer is a top-down player, which would turn to face the way it moves; its own little script puts it
back facing right every frame. The items are variables (*small key*, *note*, *brass key*); the end screen shows how many clicks it took.

## Hero of the Glade (a sword adventure seen from above)

**Play:** the arrows walk, A swings the sword (it cuts bushes and hits monsters). Find the key in the cave, open the
seal in front of the shrine, and beat the guardian inside. Bushes and monsters sometimes leave hearts.

**How it is made:** three maps (Glade, Cave, Shrine), each with its own palette and music. The hero is a top-down
player; its script spawns a **slash** object in front of it (`look_x`, `look_y` say which way it last walked) and
draws the hearts (`on_hud`); `on_hurt` takes a heart and pushes the hero back, and with no hearts left the hero
faints: everything stops (`game.freeze`) and a moment later the hero wakes at the start of the glade with three
hearts (`game.go_map("Glade")`), keeping the key and the open gate. Slimes, bats and the guardian are
**chasers** sharing one script, `enemy`, which gives them strength and keeps a function on each one,
`self.on_sword`, that the slash calls — bushes have one too. Stairs change maps with `game.go_map`; the cave's
stairs remember where they are, so coming back up puts the hero beside them. The variables *key* and *gate open*
last across maps, so the chest stays open and the seal's script removes the gate tiles again when you come back.

## Crystal Quest (a turn-based role-playing game)

**Play:** walk with the arrows; walking into a monster starts a battle. In a battle, UP and DOWN choose, A picks,
B goes back. Ren attacks; Mio also has magic (Fire hurts one monster, Heal mends one hero). Potions heal, Run
sometimes works (never against the Shadow Knight). Winning gives experience and gold; every so often the party
gains a level. The inn heals everyone. Beat the Shadow Knight at the top right.

**How it is made:** the map is ordinary: a top-down player (the party, whose script says monsters on the map
never hurt it, and remembers its last place clear of them for running away), chasers for the slime and wolf packs, the
knight standing still, and an inn. Each monster's script only calls `game.data.start_battle(self)` when touched.
The **battle** object's script does the rest: it freezes the map (`game.freeze`), switches the music, runs the
menus and the turns in `on_update`, and draws the whole battle screen over the map in `on_hud`, with the monsters
and heroes drawn larger by `game.draw_sprite(..., scale)`. The party (hit points, magic, potions, gold, level) is a
table in `game.data`, so it lasts from battle to battle; the variable *level* is shown on the end screen.

## Pebble Cup (a 3D kart racer)

**Play:** Left and Right steer, A is the gas, B the brake. Hold L or R in a bend to drift; let go after a long drift for
a burst of speed. The glowing patches are turbos, the grass is slow. Two circuits of three laps against three rivals:
10, 7, 5 and 3 points.

**How it is made:** two **3D maps** of shaped, painted ground. On the World page the player **drives**, and *Road* is its
road. The kart is an **OBJ model**, in four materials. Each turbo patch is painted ground with an invisible trigger
over it and an event (*When the player gets to a place*: Run Lua `game.player.boost = 1.2`, Play a sound). The race
itself is one **map script**, `race`, used by both circuits: the countdown, the rivals, laps, places, the little map and the result.

**Make your own circuit:** the middle of the road is marked with invisible triggers named *way 1*, *way 2*, and so on, about
four blocks apart; *way 1* is the start line. The rivals drive along them and laps are counted with them. Paint a new road, move the
markers onto it, and move the start. How fast the rivals are is in the list `RIVALS` at the top of the script.

**Two-colour shading:** the materials are of the kind *Glow* with two colours far apart, so a surface goes from its shadow
straight to its own colour, not through the colours between them in the palette.

## Lantern Parade (a rhythm game)

**Play:** lanterns come down four lanes: Left, Down, B and A. Press the button as its lantern reaches the line. Two songs,
Easy and Hard. If the beat feels early or late on your screen, change the timing with L and R when you choose a song.

**How it is made:** both songs are made in the **music editor**, and so are the steps: each has two muted tracks, *Easy* and
*Hard*, whose notes C5, D5, E5 and F5 are the four lanes. Draw, move or delete notes there and the game changes with them. The map
is one picture and one **map script**, `parade`, which reads the notes (`game.song_notes`), follows the song
(`kb.song_beat`) and draws everything else.

**Your own song:** make it on the Sound tab, add the tracks *Easy* and *Hard* (muted) with its steps, and add its name to `SONGS` at
the top of the script. Set `AUTO = true` there to hear and see your steps played perfectly.

**Two settings it changes:** the ready-made pause menu is off, because the song has to stop as well (the script has its own
pause), and Player settings does not offer a slower speed, because a song cannot wait for the game.

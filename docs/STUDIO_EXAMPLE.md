# Lantern Meadow: the Kirabako Studio example, start to finish

Lantern Meadow is a complete small game made with Kirabako Studio. It uses every part of the Studio, so you can
open it, play it, and look at how each piece is made. It is four levels long and takes about a minute to finish.

## Open it

Start Kirabako Studio. On the start screen, under **Examples**, click **Lantern Meadow**. The Studio copies it into
your projects folder (`~/Documents/Kirabako Projects/Lantern Meadow.kbproj`) and opens the copy, so you can change
anything: the original stays as it is, and clicking it again makes a fresh copy ("Lantern Meadow 2").

Press **Play** to try it. It opens on the title screen: press A to start. The controls are the console's: arrows
(d-pad) to move, A to jump, and SELECT shows your score and lanterns. After the last level the end screen shows your
score and how many lanterns you lit; A goes back to the title.

## The game

1. **Meadow**: run right, jump the pits, hop over the slime (or land on it), pick up seeds, light the lanterns,
   and reach the door. Signposts give hints as you pass them.
2. **Moonlit Pond**: wade through a pond (tap A to swim up), jump the thorn, cross slippery ice, bounce off the
   mushroom onto a high ledge, and drop down past the spikes to the door. A bat swoops at you on the ice.
3. **Lantern Tower**: climb ladders up three floors. A bat nest lets bats out. The door at the top is behind a
   gate that only opens once you have picked up every seed in the tower.
4. **Lantern Garden**: the same hero, seen from above, walking in any direction. Reach the door to win.

## What it uses, tab by tab

### 1 Game

- **Game settings**: the name, ID (`studio.lantern-meadow`), developer and version.
- **Colours**: three palettes, one for each mood: *Meadow* (day), *Moonlit Pond* (night; the garden uses it too)
  and *Lantern Tower* (warm). Each map chooses its palette in **Map settings**, so the same sprites and tiles look
  different on every level.
- **Title & end screens**: the title screen has an animated picture (the sprite *title picture*, with its
  "flicker" animation), "LANTERN MEADOW" and "Light the way home"; the end screen has its own picture, "HOME AT
  LAST!", the score and the line "You lit {lanterns} lanterns" — `{lanterns}` is filled in with the variable.
  The title screen plays the tune *Lantern Theme*; the end screen plays *Home at Last*.
  **Best scores** is on: after the end screen come the five best, with three letters each.
- **Variables**: one, **lanterns** (shown on screen under the score). The lantern script adds 1 to it.
- **Game events** (rules for the whole game, made without code):
  - *When the game starts*: show the message "Light every lantern!".
  - *When a button is pressed (SELECT)*: show "So far: {score} points, {lanterns} lanterns". It has no sound on
    purpose: with one, it seemed that pressing the button had won something.
- **Tile flags**: one custom flag, **hint**, whose script shows the signposts' messages.

### 2 Art

- **Sprites** (sixteen): *hero* (4 frames: two still, two running; animations "still" and "run"), *slime*
  ("wobble"), *bat* ("flap"), *seed* ("glint", 8×8), *lantern* ("dark" and "lit"), *thorn*, *nest*, *totem*,
  *plank* (32×16; only its upper half is drawn, so it lies level with a ledge), *lamp post* ("out" and "burning"), four
  pictures for the moving backgrounds (made with **Ready-made** in Map settings) and
  the 64×48 *title picture* and *end picture* (two frames each, "flicker"), used by the title and end screens.
  Look at each sprite's **hit box** (the pink box): the hero's is narrower than its picture, so it fits through
  gaps and does not get hurt by a thorn it only just brushes.
- **Tile set** *meadow* (16×16 pixel tiles):

  | Tile | Collision | Flag | What it does |
  |---|---|---|---|
  | ground (and its 16 auto-tiles) | on | — | solid ground that shapes itself to its neighbours |
  | brick | on | — | the tower's walls |
  | plank | off | one-way | stand on it from above, jump up through it from below |
  | ladder | off | ladder | hold Up or Down to climb |
  | water | off | water | slows you; tap A to swim. It is animated: two frames, two a second |
  | spikes | off | hazard | sends you back to the start of the level |
  | ice | on | slippery | you slide |
  | mushroom | on | bouncy | launches you high |
  | crate | on | breakable | jump up into it from below and it breaks |
  | door | off | goal | the next level (after the last one: you win) |
  | gate | on | — | removed by the totem's script |
  | sign | off | hint (custom) | shows a hint |
  | grass, flower, stone | off | — | decoration, on the back layer |

  The ground was drawn once and turned into a set of 16 with **Make auto-tiles**; the water got its second frame with
  **Animate this tile**.

### 3 Sound

- **Sound effects** (twelve, each a handful of settings): seven are named after the game's own moments, so the
  game plays them in place of its beeps — *jump*, *collect* (a seed), *hurt*, *stomp* (landing on an enemy),
  *next map*, *win* and *start* (A on the title screen). Four are played by scripts and events:
  *lantern* (a soft sine ding with a jump up, from the lantern script), *gate* (the totem script), *thunder*
  (noise sliding down, from the pond's event), *squelch* (a wobbling saw, the slime's event). The last,
  *chime*, waits for you (see "Make your own changes"). Click one and press **Play**, or try a ready-made kind and **Mutate** — then **Undo** to get it back.
- **Tunes** (four): *Lantern Theme* (the title; triangle melody, bass, soft sine chords), *Meadow Song* (a bouncy
  64-step tune with drums: the meadow, the pond and the garden), *Night Tower* (low and creeping, for the tower)
  and *Home at Last* (the end screen). Open one and press **Play** to watch the line move over the notes;
  **2 Bass**, **3 Chords** and **4 Drums** show the other channels (the drums' low notes are the kick, the high ones
  the hi-hat).

### 4 World

Four maps. Each uses all three layers: **Back** for decoration and signs (drawn behind everything), **Main** for
the ground, walls, ladders and the rest (collision happens here), and objects on top. Look at:

- **Meadow** (48×15 tiles, three screens wide): the camera follows the hero sideways.
- **Moonlit Pond** (50×15): water, ice, the mushroom and its high ledge, spikes.
- **Lantern Tower** (20×21): taller than the screen, so the camera follows the hero up. The stone wall behind is on
  the Back layer.
- **Lantern Garden** (15×15, exactly one screen): its player object is the top-down hero.

The meadow has clouds that drift and the pond has stars: **Map settings → Moving backgrounds**. Choose one in the list and
change how much it follows the map (0% stands still like the sky, 100% moves with the ground).

Each map's **Map settings** has its **Music**: the meadow, the pond and the garden play *Meadow Song* (going from
the meadow to the pond, the same music carries on instead of starting again) and the tower plays *Night Tower*.

Maps have events too (World tab → a map → **Map settings** → **Events for this map**):

- **Moonlit Pond**: *every 7 seconds*, shake the screen and play "thunder" (a storm in the distance).
- **Lantern Tower**: *when the map starts*, **wait** 2.5 seconds, then show "Bats! Keep moving".
- **Lantern Garden**: *when the map starts*, show "{lanterns} lanterns lit"; and a second event, *only if lanterns
  is at least 5*, adds 10 to the score, plays "win" and switches the music to *Lantern Theme* — a bonus for
  lighting five or more.

### 5 Objects

Every ready-made behaviour is used but one (**Shot**: open the Platformer template for that):

| Object | Behaviour | Settings worth looking at |
|---|---|---|
| hero | Player: platformer | jump height 52 pixels; Still "still", Moving "run" |
| hero (top-down) | Player: top-down | the same sprite; used only in the garden |
| seed | Collectible | value 1 |
| slime | Enemy: patrol | speed 24: walks and turns at walls and ledges |
| bat | Enemy: chaser | speed 22, sight 56: flies at you when you come close |
| thorn | Hazard | — |
| lantern | Scenery + script | lights up when touched, and adds 1 to the *lanterns* variable |
| bat nest | Scenery + script | lets out bats |
| totem | Scenery + script | opens the tower gate |
| plank | Moving platform | goes 136 pixels across and back, high over the meadow |
| lamp post | Checkpoint | at the pond: from here on you start again at the post; Moving "burning" |

The **slime** also has an event (its page → **Edit events**): *when the player touches it*, play "squelch".

### 6 Scripts

Four short Lua scripts, each with comments explaining every line:

- **hint** (used by the custom tile flag *hint*): `on_touch(actor, tile)` looks up a message by the map's name and the
  sign's column (`tile.x`) and shows it with `game.message`.
- **lantern** (object script): `on_touch` lights it, adds 5 points, adds 1 to the *lanterns* variable with
  `game.add_var` and plays the *lantern* sound with `game.sound`; `on_update` sets `self.moving` so the sprite shows its "lit" animation (the object's Moving
  animation).
- **bat nest** (object script): `on_update` counts down a timer and calls `game.spawn("bat", x, y)` while
  `#game.objects("bat")` is below two.
- **totem** (object script): `on_update` waits until `#game.objects("seed")` is 0, then removes every gate tile with
  `game.find_tile` and `game.set_tile`, shows "The gate is open!" and plays *gate*.

## Make your own changes

Some ideas to try in your copy:

- On any events page, press **Show as Lua** to see the same rules written in Lua.
- Give the seed an event: *when the player touches it*, play "chime".
- Make your own jump: Sound tab → **jump** → press **Laser** or change the pitch, then Play the game.
- Write a tune for the tower: open *Night Tower*, click some notes, press Play.
- Import a WAV or Ogg file of your own (Sound → Import audio) and choose it as a map's Music.
- Change the end screen's line (Game → Title & end screens) and watch the preview.
- Change a palette's colours on the Game tab and press Play: every level using it changes.
- Make the hero jump higher (Objects → hero → Jump height) and see which jumps get easier.
- Paint a new row of auto-tile ground on a map and watch the edges shape themselves.
- Add a fifth map with **+ Map** (World tab) and put a door at the end of the garden instead of winning there.
- In the **lantern** script, change `game.add_score(5)` to `game.add_score(50)`.

## How it is made

The project is written by `studio/examples/make_lantern_meadow.c` (built as `kirabako-studio-example`) through the
Studio's own project code, so it is exactly what the Studio would save. The test `example_project` checks that the
shipped copy (`studio/assets/examples/Lantern Meadow.kbproj`) is what the program writes, and `test_studio` plays
the exported game from the title screen to the end screen in the real engine with one fixed set of button presses,
checking that the music changes at the right places. The sound effects and tunes are written in that file as
settings and as notes (`C5 - . E5`: a note, held, nothing), the same things the Sound tab edits.

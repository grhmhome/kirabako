# Kirabako Studio: your first game

Make a small platform game from nothing, in about 67 minutes: tiles, a hero who runs and jumps, berries, a slime, two levels, a sound, a berry counter, a title screen, and a cartridge for the console.

This is the same tutorial as the Studio's **Tutorial** window (bottom right of the Studio, or Game tab → Start here → Start the tutorial). There it ticks each step off as you do it and points at the button to press. Made by `kirabako-studio-guides` from `studio/learn/tutorial.txt` (the test `studio_guides` checks they match).

## Contents

1. [Getting ready](#chapter-1) — What you will make, and the game's name. (about 5 minutes)
2. [Tiles: what levels are made of](#chapter-2) — Squares to build the ground with, and a flag for the end of a level. (about 9 minutes)
3. [Sprites: pictures of things that move](#chapter-3) — The hero, a berry and a slime, and a little walking animation. (about 13 minutes)
4. [Objects: what things do](#chapter-4) — The hero is a player, the berry is collected, the slime walks to and fro. (about 6 minutes)
5. [Your first level](#chapter-5) — A map: ground, the hero, berries, a slime and the flag. (about 14 minutes)
6. [Sound, words and a rule of your own](#chapter-6) — A sound for collecting, a berry counter and an event. (about 10 minutes)
7. [Finishing touches](#chapter-7) — A second level, a title screen, and a cartridge. (about 10 minutes)

<a id="chapter-1"></a>
## 1. Getting ready

*What you will make, and the game's name.*

### Step 1: What you will make

*Where: Game tab → Start here · about 2 minutes*

In about an hour you will make a small platform game from nothing: a hero who runs and jumps, berries to collect, a slime to stomp on, a flag at the end of each level, sounds and a title screen. At the end you will have a cartridge that plays on the Kirabako console.

This window stays open while you work: drag it by its top when it is in the way. Each step says what to do. Show me opens the right page, and a glowing box shows which button to press. When you have done a step, it is ticked off by itself. Next goes on.

You can close this window at any time (your game is kept) and open it again with Tutorial at the bottom right. Save often: Save is at the top, or press Cmd+S.

### Step 2: Give your game a name

*Where: Game tab → Game settings · about 1 minute*

Every game needs a name. Open Game settings (Show me) and type a name into the Name box, for example Berry Hop. The console's Library shows it under your game's icon.

Leave the ID as it is for now. It is how the console tells games apart.

### Step 3: Choose colours (you can skip this)

*Where: Game tab → Colours · about 2 minutes*

A Kirabako game has five colours. The Colours page (Show me) shows them: click one and change it with the sliders, or try another set from the list. The pictures you draw use the five places, not the colours themselves, so you can change the colours later and everything follows.

Nothing to tick here: press Next when you are happy.

<a id="chapter-2"></a>
## 2. Tiles: what levels are made of

*Squares to build the ground with, and a flag for the end of a level.*

### Step 4: Make a tile set

*Where: Art tab → Tile sets · about 1 minute*

Levels are built from tiles: small squares you paint the map with, like a mosaic. Go to the Art tab (Show me). Under Tile sets, the Tile size box says 16: that is a good size. Press + Tile set.

A tile set appears with one empty tile, and a big drawing canvas.

### Step 5: Draw the ground

*Where: Art tab → Tile sets · about 4 minutes*

Draw a tile of ground on the big canvas: choose a colour from the five at the side and click or drag on the squares. Earth at the bottom and a line of grass at the top looks good, but anything works.

Then press the button under the tiles that says collision: off, so that it says on. Collision on means the tile is solid: the hero can stand on it and cannot walk through it.

### Step 6: Draw a flag that ends the level

*Where: Art tab → Tile sets · about 4 minutes*

Press + Tile to add a second tile, and draw a flag on a pole on it. Leave its collision off, so the hero can walk into it.

Now give it the goal flag: press + Flag and choose goal. Flags tell the game what a tile does. Touching a tile with the goal flag finishes the map.

<a id="chapter-3"></a>
## 3. Sprites: pictures of things that move

*The hero, a berry and a slime, and a little walking animation.*

### Step 7: Draw your hero

*Where: Art tab → Sprites · about 5 minutes*

Sprites are the pictures of things that move: the hero, enemies, things to pick up. On the Art tab, under Sprites, the boxes say 16 and 16: the size in pixels. Press + Sprite.

Draw your hero on the canvas. Clear squares are see-through. Make it fill most of the square: big eyes and a clear shape read well on a small screen.

In the Sprite name box beside the canvas, type hero.

### Step 8: Make it walk

*Where: Art tab → Sprites · about 4 minutes*

An animation is a few pictures shown one after another. Press Duplicate (under the canvas, by the frames): a copy of your hero appears as frame 2. Change its legs a little, as if it is taking a step.

A sprite starts with one animation, idle: its first frame, for standing still. Press + Animation for a second one. It plays all the frames (First 0, count 2) eight times a second. In its Animation box, change its name to walk. The game shows walk while the hero moves. Onion shows the frame before, faintly, to help you draw.

### Step 9: Draw a berry

*Where: Art tab → Sprites · about 2 minutes*

Press + Sprite again and draw a berry (or a coin, or a star: anything to collect). Call it berry. It can be smaller than the square: draw it in the middle.

### Step 10: Draw a slime

*Where: Art tab → Sprites · about 2 minutes*

One more: press + Sprite and draw an enemy, a round slime with two eyes for example. Call it slime.

<a id="chapter-4"></a>
## 4. Objects: what things do

*The hero is a player, the berry is collected, the slime walks to and fro.*

### Step 11: Make the player

*Where: Objects tab · about 2 minutes*

A sprite is only a picture. An object is a thing in the game: a picture plus a behaviour, which says how it moves and what it does. Go to the Objects tab (Show me) and press + Object.

The first object is the player, already set to Player: platformer (seen from the side: it runs and jumps). Check that its sprite is your hero (the Sprite button), and choose walk for Moving.

### Step 12: Make the berry

*Where: Objects tab · about 2 minutes*

Press + Object again. Call this one berry, choose your berry sprite with the Sprite button, and choose the behaviour Collectible. Collectibles disappear when the player touches them and add their Score value to the score.

### Step 13: Make the slime

*Where: Objects tab · about 2 minutes*

Press + Object once more. Call it slime, choose your slime sprite and the behaviour Enemy: patrol. A patrol enemy walks to and fro and turns at walls and edges. Touching it hurts the player, but jumping on it from above stomps it.

<a id="chapter-5"></a>
## 5. Your first level

*A map: ground, the hero, berries, a slime and the flag.*

### Step 14: Make a map

*Where: World tab · about 1 minute*

Maps are your levels. Go to the World tab (Show me). The size boxes say how many tiles wide and high a new map is: 30 by 15, two screens wide, so the level scrolls (15 by 15 is exactly one screen). Press + Map.

### Step 15: Paint the ground

*Where: World tab · about 4 minutes*

On the right, click your ground tile. Then click and drag on the map to paint. Paint a floor along the bottom, two or three rows deep. Leave a gap or two to jump over, and paint some floating blocks to jump onto.

Erase (above the map) takes tiles away; Paint goes back to painting. The hero can jump about two tiles high.

### Step 16: Put the hero on the map

*Where: World tab · about 1 minute*

Under Objects on the right, click player. Then click the map, on the left, just above the floor. That is where the hero starts.

### Step 17: Berries and a slime

*Where: World tab · about 3 minutes*

Click berry on the right and click the map in a few places: put at least three berries, some on the floating blocks. Then click slime and put one on the floor, away from where the hero starts.

### Step 18: Put the flag at the end

*Where: World tab · about 1 minute*

Hold the right mouse button and drag the map to the left, to see its other end. Click your flag tile on the right and paint it once at the far right end of the level, standing on the floor. Reaching it finishes the level.

### Step 19: Play it!

*Where: World tab · about 4 minutes*

Press Play at the top. Your game runs in a window over the Studio. Click the game, then use the arrow keys to run and Z to jump (X is the other button). Collect the berries, jump on the slime, reach the flag.

Too hard or too easy? Stop the game and change things: on the Objects tab, the player's Speed and Jump height; on the map, the gaps. Press Play again any time. While the game runs, changes you make are put into it by themselves.

<a id="chapter-6"></a>
## 6. Sound, words and a rule of your own

*A sound for collecting, a berry counter and an event.*

### Step 20: A sound for the berries

*Where: Sound tab → Sound effects · about 3 minutes*

Go to the Sound tab (Show me) and press + Sound effect. Press Coin for a ready-made coin sound (press it again for another one, or Mutate to change it a little). Play plays it.

Now name it collect in the Sound name box. A project sound with the same name as one of the game's own sounds plays instead of it: collect is the sound for picking things up.

### Step 21: A berry counter

*Where: Game tab → Variables · about 2 minutes*

A variable is a number the game remembers. On the Game tab, open Variables (Show me) and press + Variable. Name it berries, leave Starts at as 0, and press its On screen button so it says yes. Now BERRIES 0 shows in the corner while you play.

### Step 22: Count the berries with an event

*Where: Objects tab · about 5 minutes*

Events are rules, with no code: when something happens, do something. On the Objects tab click berry, then Edit events.

Press + Event and choose When the player touches it. Then press + Action and choose Add to a variable. Choose berries and leave 1. That reads: when the player touches a berry, add 1 to berries.

Play the game and watch the counter go up. Show as Lua shows the same rule as Lua code, if you are curious.

<a id="chapter-7"></a>
## 7. Finishing touches

*A second level, a title screen, and a cartridge.*

### Step 23: A second level

*Where: World tab · about 5 minutes*

Press + Map again on the World tab to make map 2. Paint it with ground, put the hero on it (every map needs the player), add berries, slimes and a flag at the end. Make it a little harder than the first.

When the flag is reached on map 1, the game goes on to map 2. After the last map comes the end screen.

### Step 24: A title screen

*Where: Game tab → Title & end screens · about 2 minutes*

On the Game tab open Title & end screens (Show me). The title screen shows before the game starts. Change the line under the title if you like, then choose your hero as its picture (the Picture button) and make it 4 times bigger. The preview shows what you will see.

### Step 25: Make the cartridge

*Where: Game tab → Export · about 2 minutes*

On the Game tab open Export (Show me). Type a short description, and press Start from a sprite for the icon if you like. Then press Export.

The Studio checks the game and makes a .kbx cartridge file. Copy it to a Kirabako SD card or to the simulator's Library, and your game is on the console.

### Step 26: Well done!

*Where: Game tab → Start here · about 1 minute*

You made a game: tiles, sprites, objects, maps, a sound, a variable and an event. Everything else in the Studio is more of the same ideas.

Ideas for what next: a second enemy that chases (Enemy: chaser); spikes (a tile with the hazard flag); a sign that talks (a dialogue, and an event When the player talks to it); music (Sound tab, + Tune); more levels. The event reference (Events page, Reference) explains every event, and Learn Lua (Scripts tab) is there when you want to write code.

## See also

- [STUDIO_EVENTS.md](STUDIO_EVENTS.md): every event trigger and action.
- [STUDIO_EXAMPLE.md](STUDIO_EXAMPLE.md): Lantern Meadow, a bigger game that uses every part of the Studio.
- [studio/README.md](../studio/README.md): the whole Studio, and its templates (games to start from).
- [LEARN_LUA.md](LEARN_LUA.md): when you want to write code.

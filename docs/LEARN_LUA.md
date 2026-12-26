# Learn Lua with Kirabako

<!-- Made from studio/learn/lessons.txt and cheatsheet.txt by kirabako-studio-learn (test: learn_guide). Change those files, not this one. -->

A first guide to Lua for people who have never written code. The same lessons are in Kirabako Studio (Scripts tab, **Learn Lua**), where every example runs on a little screen beside it and runs again as you change it. The full list of the console's functions is [LUA_API.md](LUA_API.md).

## 1. Your first Lua

### 1. Hello, screen

Lua is the language Kirabako games are written in. You give the console instructions, one per line, and it does them in order, from the top down.

In the Studio, a little screen beside the lesson runs the code. Change the code and the screen runs it again by itself. You cannot break anything: Reset code puts the lesson back the way it was.

draw() is a function the console calls 60 times every second. Whatever you put between "function draw()" and "end" is drawn each time. kb.cls clears the screen and kb.text writes words. The numbers after the words are where they go: x (from the left) and y (from the top), then a colour from 0 to 4.

Lines starting with -- are notes for people. The console skips them. The examples use them to explain each line.

**What it is for:** Showing words on the screen: the name of your game, the score, a message.

```lua
-- Lines that start with two dashes are notes for people.
-- The console skips them.

-- draw() runs 60 times every second.
-- Everything you see is drawn in here.
function draw()
  kb.cls(0)                          -- paint the whole screen colour 0
  kb.text("Hello!", 10, 10, 4)       -- words at x 10, y 10, colour 4
  kb.text("I am learning Lua", 10, 30, 3)
  -- textc puts the words in the middle of an x
  kb.textc("x goes right, y goes down", 120, 110, 2)
end
```

**Buttons:** nothing to press yet

**Try this:**

- Change "Hello!" to your own name.
- Change the 4 in the first kb.text line to 1, 2 or 3 and see the colour change.
- Move the words: change 10, 10 to 50, 100.

### 2. Variables: things the game remembers

A variable is a name for a value. "local score = 0" makes a variable called score and puts 0 in it. Later, "score = score + 1" means: take the score, add one, and keep the answer in score.

update() is called 60 times a second too, just before draw(). The usual way is: change things in update(), show them in draw().

Text in quotes is called a string. Two dots (..) join strings together, and numbers too: "Score: " .. score shows Score: 12. Two slashes (//) divide and drop what is after the point, so score // 60 is whole seconds.

**What it is for:** Anything that changes while you play: the score, lives, time, the player's name.

```lua
-- A variable is a name for a value the game remembers.
local score = 0         -- "score" starts at 0
local name = "Mika"     -- text goes between quotes

-- update() also runs 60 times a second, just before draw().
-- Change things here; draw them in draw().
function update()
  score = score + 1     -- take the score, add 1, keep it
end

function draw()
  kb.cls(0)
  kb.text("Player: " .. name, 10, 10, 4)          -- .. joins text
  kb.text("Score: " .. score, 10, 30, 3)
  kb.text("Seconds: " .. score // 60, 10, 50, 2)  -- // divides, no fractions
end
```

**Buttons:** nothing to press

**Try this:**

- Make the score go up by 10 each frame instead of 1.
- Change name to your name (keep the quotes).
- Add a variable "lives" set to 3 and show it with kb.text.

### 3. Moving with the buttons

kb.btn("RIGHT") asks the console a question: is the Right button held down right now? The answer is true or false. "if ... then ... end" does what is in the middle only when the answer is true.

x and y are variables, so changing them moves the square. Bigger x is further right; bigger y is further down (y counts from the top of the screen).

Click the little screen first, so your keyboard goes to it. On a computer the console's buttons are: the arrows, Z for A, X for B, and Return for Start.

**What it is for:** Moving the player, a cursor, a spaceship.

```lua
local x = 110    -- where the square is, across
local y = 110    -- and down
local speed = 2  -- pixels each frame

function update()
  -- kb.btn("RIGHT") is true while Right is held down
  if kb.btn("RIGHT") then x = x + speed end
  if kb.btn("LEFT")  then x = x - speed end
  if kb.btn("DOWN")  then y = y + speed end   -- down is a bigger y
  if kb.btn("UP")    then y = y - speed end
end

function draw()
  kb.cls(0)
  kb.rectfill(x, y, 16, 16, 4)   -- a filled box: x, y, width, height, colour
  kb.text("Use the arrows", 4, 4, 2)
end
```

**Buttons:** arrows: move the square (click the screen first)

**Try this:**

- Make it faster: change speed to 4.
- Make the square bigger: change the two 16s to 32.
- Draw a second, smaller square that stays still.

### 4. If this, then that

"if" checks a question. If it is true, the lines up to "end" run. You can add "else": those lines run when the question was false. "elseif" asks another question.

Questions compare things: > more than, < less than, >= at least, <= at most, == is the same as, ~= is not the same as. Careful: one = puts a value in a variable; two == asks whether two things are equal.

kb.btnp (with a p) is true only in the moment the button is pressed, not while it is held. Use it for things that should happen once per press.

**What it is for:** The rules of a game: walls, winning, losing, doors that need a key.

```lua
local x = 0
local colour = 4

function update()
  x = x + 1
  -- if ... then ... end: only when the question is true
  if x > 240 then
    x = -16             -- off the right side: back on the left
  end
  -- == asks "is it the same?" (one = would put a value in)
  if kb.btnp("A") then            -- btnp: pressed just now
    if colour == 4 then
      colour = 2
    else                          -- else: when the question was false
      colour = 4
    end
  end
end

function draw()
  kb.cls(0)
  kb.rectfill(x, 112, 16, 16, colour)
  kb.text("A changes the colour", 4, 4, 3)
  if x > 120 then kb.text("past the middle!", 4, 20, 2) end
end
```

**Buttons:** A (the Z key): change the colour

**Try this:**

- Make the square stop at the right edge instead of coming back: x = 224.
- Use B (the X key) for another colour: kb.btnp("B").
- Add a message when x is less than 60.

### 5. Loops: doing something many times

A loop repeats lines. "for i = 1, 10 do ... end" runs the middle ten times. The first time i is 1, then 2, then 3, up to 10. Using i inside the loop makes each time a little different: here it moves each circle further right.

A loop can go inside another loop. The outer one counts rows, the inner one counts columns: that is a grid.

% gives what is left over after dividing. (row + col) % 2 is 0, 1, 0, 1 ... which makes a chessboard.

**What it is for:** Drawing rows of things, a grid of tiles, checking every enemy at once.

```lua
function draw()
  kb.cls(0)
  -- for i = 1, 10 do ... end repeats with i = 1, 2, 3 ... 10
  for i = 1, 10 do
    kb.circfill(i * 22, 60, 8, 3)        -- ten circles in a row
  end
  -- a loop inside a loop: rows and columns, like a grid of tiles
  for row = 0, 4 do
    for col = 0, 9 do
      local c = (row + col) % 2 + 1      -- % is what is left over: 0 or 1
      kb.rectfill(col * 24, 110 + row * 24, 24, 24, c)
    end
  end
  kb.text("Ten circles and a chessboard", 4, 4, 4)
end
```

**Buttons:** nothing to press

**Try this:**

- Draw 20 circles instead of 10 (make them smaller so they fit).
- Change the grid's 4 to 2 and see what happens.
- Use a different colour for the circles.

### 6. Functions: names for steps

A function is a name for some steps. You write the steps once, then use the name as often as you like. That is called calling the function: tree(40, 100).

The names in brackets after the function's name are its parameters. Each call gives them values: the first tree gets x = 40 and y = 100, the second gets 120 and 140.

A function can also give an answer back with "return". double(21) gives back 42.

You have been calling functions since the first lesson: kb.text is a function the console gives you.

**What it is for:** Not writing the same lines again: drawing every enemy, a sound you use often, a score rule.

```lua
-- A function is a name for some steps.
-- x and y are its parameters: it gets them each time it is used.
local function tree(x, y)
  kb.rectfill(x - 2, y, 4, 12, 1)      -- the trunk
  kb.circfill(x, y - 4, 10, 3)         -- the leaves
end

-- A function can give an answer back with return.
local function double(n)
  return n * 2
end

function draw()
  kb.cls(0)
  tree(40, 100)        -- three trees from one function
  tree(120, 140)
  tree(200, 90)
  kb.text("double(21) = " .. double(21), 4, 4, 4)
end
```

**Buttons:** nothing to press

**Try this:**

- Plant a fourth tree.
- Give tree() a third parameter for the leaves' colour.
- Write a function "triple(n)" that gives back n * 3 and show it.

### 7. Tables: lists of things

A table holds many values at once. "{ }" makes one. A list is a table with things in order: coins[1] is the first, coins[2] the second. Lists in Lua start at 1. #coins is how many there are.

A table can also have named parts: { x = 40, y = 60 } is a coin with an x and a y. c.x reads its x.

"for i, c in ipairs(coins) do" goes through the list from the start: each time, i is the number and c is that coin. table.insert adds to the end of a list.

**What it is for:** Many enemies, bullets, the items in a bag, high scores.

```lua
-- A list of coins; each coin is a small table with an x and a y.
local coins = {
  { x = 40,  y = 60 },
  { x = 120, y = 100 },
  { x = 200, y = 60 },
}

function update()
  if kb.btnp("A") then
    -- add a coin at the end of the list, somewhere random
    table.insert(coins, { x = kb.rndi(10, 230), y = kb.rndi(30, 230) })
  end
end

function draw()
  kb.cls(0)
  -- ipairs goes through the list: i is 1, 2, 3 ... and c is that coin
  for i, c in ipairs(coins) do
    kb.circfill(c.x, c.y, 6, 4)
    kb.text(i, c.x - 2, c.y + 10, 2)
  end
  kb.text("Coins: " .. #coins, 4, 4, 3)   -- # counts a list
end
```

**Buttons:** A (the Z key): add a coin

**Try this:**

- Start with a fourth coin in the list.
- Make the coins bigger.
- Press B to take the last coin away: table.remove(coins).

### 8. Random numbers and time

kb.rnd() gives a random number between 0 and 1 (never quite 1). "if kb.rnd() < 0.1" is true about one time in ten. kb.rndi(1, 4) gives a whole number from 1 to 4.

kb.time() is how many seconds have passed since the game started. math.floor drops what is after the point: 3.7 becomes 3.

The drops are in a list. When a drop falls off the bottom, it is taken out of the list. The loop that takes them out counts backwards (from #drops down to 1, step -1) so that taking one out does not make it skip the next.

**What it is for:** Surprises: where enemies appear, what a chest holds, rain, stars, timers.

```lua
local drops = {}

function update()
  -- kb.rnd() is a number from 0 to almost 1: here, one time in ten
  if kb.rnd() < 0.1 then
    table.insert(drops, { x = kb.rndi(0, 239), y = 0, speed = kb.rndi(1, 4) })
  end
  for _, d in ipairs(drops) do
    d.y = d.y + d.speed               -- each drop falls at its own speed
  end
  -- take out the drops that left the screen (backwards is safe)
  for i = #drops, 1, -1 do
    if drops[i].y > 240 then table.remove(drops, i) end
  end
end

function draw()
  kb.cls(0)
  for _, d in ipairs(drops) do kb.line(d.x, d.y, d.x, d.y + 4, 3) end
  -- kb.time() is how many seconds have passed
  kb.text(math.floor(kb.time()) .. " seconds", 4, 4, 4)
  if math.floor(kb.time()) % 2 == 0 then
    kb.text("tick", 200, 4, 2)
  else
    kb.text("tock", 200, 4, 2)
  end
end
```

**Buttons:** nothing to press

**Try this:**

- Make it rain harder: change 0.1 to 0.5.
- Make the drops fall faster.
- Show "tick" and "tock" in other colours.

### 9. Making sounds

kb.tone makes a sound and :play() plays it: the kind of wave, the pitch (bigger is higher), how many seconds, and how loud (0 to 1). The waves are "square", "triangle", "saw", "sine" and "noise".

kb.sweep slides from one pitch to another: going up sounds like a jump or a coin, going down like falling.

In your Studio games you can also design sounds on the Sound tab and play them by name with game.sound("name").

**What it is for:** Jumping, coins, hits, explosions: sound tells the player something happened.

```lua
function update()
  -- kb.tone(wave, pitch, seconds, loudness):play()
  if kb.btnp("A") then kb.tone("square", 440, 0.2, 0.4):play() end           -- A: a beep
  -- kb.sweep slides from one pitch to another
  if kb.btnp("B") then kb.sweep("square", 300, 700, 0.15, 0.4):play() end    -- a jump
  if kb.btnp("UP") then kb.sweep("triangle", 880, 1760, 0.1, 0.4):play() end -- a coin
  if kb.btnp("DOWN") then kb.tone("noise", 120, 0.4, 0.5):play() end         -- a crash
end

function draw()
  kb.cls(0)
  kb.text("A: beep    B: jump", 4, 4, 4)
  kb.text("Up: coin   Down: crash", 4, 20, 4)
  kb.text("Bigger numbers sound higher.", 4, 60, 2)
end
```

**Buttons:** A, B, Up, Down: four sounds (the Z, X and arrow keys)

**Try this:**

- Change 440 to 880 (higher) or 220 (lower).
- Make the beep longer: 0.2 seconds to 1.
- Change "square" to "sine" or "saw" and listen.

### 10. Touching: when two things meet

kb.overlap asks: do two boxes touch? Each box is x, y, width and height, so it takes eight numbers. It answers true or false.

"not" turns true into false and false into true. "not coin.got" means: the coin has not been taken yet. "and" needs both sides to be true.

After the coin is picked up, got is true, so it is not drawn and cannot be picked up again.

**What it is for:** Picking things up, getting hurt, reaching a door, bullets hitting.

```lua
local px, py = 20, 110                -- the player (two variables at once)
local coin = { x = 180, y = 114, got = false }
local score = 0

function update()
  if kb.btn("RIGHT") then px = px + 2 end
  if kb.btn("LEFT") then px = px - 2 end
  if kb.btn("UP") then py = py - 2 end
  if kb.btn("DOWN") then py = py + 2 end
  -- kb.overlap: do these boxes touch? (x, y, width, height of each)
  if not coin.got and kb.overlap(px, py, 16, 16, coin.x, coin.y, 8, 8) then
    coin.got = true
    score = score + 1
    kb.sweep("triangle", 880, 1760, 0.1, 0.4):play()
  end
end

function draw()
  kb.cls(0)
  if not coin.got then kb.rectfill(coin.x, coin.y, 8, 8, 3) end
  kb.rectfill(px, py, 16, 16, 4)
  kb.text("Score " .. score, 4, 4, 4)
end
```

**Buttons:** arrows: move; walk into the coin

**Try this:**

- Move the coin somewhere else.
- When it is picked up, put it somewhere new instead: coin.x = kb.rndi(0, 230).
- Take a point away when you touch the left edge.

## 2. Scripts for your Studio game

### 11. An object's own script

In your own game you do not write update() and draw(): the Studio's game does that. You write a script for an object (on the Objects tab, its page, Script), and the game calls your functions for every copy of that object on the map.

on_start(self) runs once when the object appears. on_update(self) runs every frame. "self" is the object the function is working on: self.x and self.y are where it is. You can keep your own values on self too, like self.home_y here.

math.sin swings smoothly between -1 and 1 as the time goes on, which makes a gentle up-and-down.

**What it is for:** Giving an object your own way of moving when the ready-made behaviours are not enough.

*This is a script for an object (here, a ghost) in a Studio game.*

```lua
-- This script belongs to an object (here, a ghost).
-- The game calls these functions for every ghost on the map.

-- on_start runs once, when the ghost appears.
function on_start(self)
  self.home_y = self.y     -- remember where it started (your own value on self)
end

-- on_update runs every frame (60 times a second).
function on_update(self)
  -- math.sin swings between -1 and 1 as time goes on: up and down
  self.y = self.home_y + math.sin(kb.time() * 3) * 12
end
```

**Buttons:** arrows: walk around

**Try this:**

- Make the ghosts bob faster: change 3 to 6.
- Make them bob further: change 12 to 30.
- Make them drift sideways with self.x instead.

### 12. When the player touches it

on_touch(self, player) runs when the player starts touching the object. "player" is the player object, in case you need it.

The game gives scripts a set of helpers that all start with game. : game.add_score adds points, game.sound plays a sound (a built-in one or one you made on the Sound tab), game.message shows words at the bottom, and game.remove takes an object off the map.

The Lua cheat sheet (the button at the bottom right of the Studio) lists every game. helper.

**What it is for:** Coins, keys, traps, doors, signs: anything that does something when you walk into it.

*This is a script for an object (here, a coin) in a Studio game.*

```lua
-- A coin: on_touch runs when the player starts touching it.
function on_touch(self, player)
  game.add_score(10)                              -- 10 points
  game.sound("coin")                              -- a built-in sound
  game.message("Score: " .. game.score(), 1)      -- words for 1 second
  game.remove(self)                               -- the coin is gone
end
```

**Buttons:** arrows: walk into the coins

**Try this:**

- Give 50 points instead of 10.
- Do not remove it: delete the game.remove line and touch it again and again.
- Play another sound: "power-up" or "explosion".

### 13. Following the player

game.player is the player object. Its x and y say where it is, just like self.x and self.y say where the bee is.

The difference dx = p.x - self.x is how far to the right the player is (negative means to the left). Dividing by the distance makes a step of the same size whichever way the player is: that is how the bee always moves at the same speed.

"if not p then return end" leaves the function early when there is no player, so the script never breaks on a map without one.

**What it is for:** Enemies that chase, a pet that follows, a camera helper.

*This is a script for an object (here, a bee) in a Studio game.*

```lua
-- A bee that follows the player, slowly.
function on_update(self)
  local p = game.player          -- the player object
  if not p then return end       -- no player: do nothing
  local dx = p.x - self.x        -- how far right the player is
  local dy = p.y - self.y        -- how far down
  local far = math.sqrt(dx * dx + dy * dy)   -- the distance
  if far > 20 then               -- not too close
    self.x = self.x + dx / far * 0.8   -- a small step towards the player
    self.y = self.y + dy / far * 0.8
  end
  if dx < 0 then self.face = -1 else self.face = 1 end   -- look that way
end
```

**Buttons:** arrows: walk; the bee follows

**Try this:**

- Make the bee faster: change 0.8 to 1.5.
- Make it keep further away: change 20 to 60.
- Make it run away instead: subtract the steps.

### 14. Variables every script can read

game.var("visits") reads a variable and game.add_var("visits", 1) adds to it. Variables made on Game → Variables can be shown on screen and used by events; scripts can also use names the Studio does not know yet (they start at 0).

Variables like these are shared by every script and every event in the game, and they are kept when the map changes. A value on self belongs to one object only.

The words change with "if ... elseif ... else": the first question that is true wins.

**What it is for:** Keys collected, doors opened, how many times something happened, a choice the player made.

*This is a script for an object (here, a sign) in a Studio game.*

```lua
-- A sign that counts its visitors, in a variable every script can read.
function on_touch(self, player)
  game.add_var("visits", 1)              -- variables start at 0
  local n = game.var("visits")
  if n == 1 then
    game.message("Welcome, first visitor!", 2)
  elseif n == 2 then
    game.message("You came back!", 2)
  else
    game.message("Visitor number " .. n, 2)
  end
end
```

**Buttons:** arrows: walk into the sign, step away, walk in again

**Try this:**

- Say something special on the third visit.
- Give a point on every visit with game.add_score(1).
- Make a second variable, "steps", and count something else.

### 15. Making new objects

game.spawn("ball", x, y) makes a new object of the type called "ball" (the name on the Objects tab) and gives it back, so the script can keep it in a list and move it.

self.next_shot remembers the time of the next shot. When kb.time() reaches it, the cannon fires and sets the next one 2 seconds later. This is the usual way to do something every few seconds.

Balls that roll off the left are removed with game.remove, so they do not pile up.

**What it is for:** Bullets, falling rocks, enemies arriving in waves, sparkles.

*This is a script for an object (here, a cannon) in a Studio game.*

```lua
-- A cannon that makes a ball every 2 seconds and rolls it to the left.
function on_start(self)
  self.next_shot = kb.time() + 2   -- when to fire next
  self.balls = {}                  -- the balls it made
end

function on_update(self)
  if kb.time() >= self.next_shot then
    -- game.spawn makes a new object of a type (by its name) at x, y
    local ball = game.spawn("ball", self.x - 12, self.y)
    if ball then table.insert(self.balls, ball) end
    self.next_shot = kb.time() + 2
    game.sound("blip")
  end
  for _, b in ipairs(self.balls) do
    b.x = b.x - 1                  -- every ball rolls left
    if b.x < 0 then game.remove(b) end
  end
end
```

**Buttons:** arrows: walk; keep away from the balls (they only roll)

**Try this:**

- Fire every second instead of every 2.
- Make the balls roll faster.
- Make the cannon fire to the right: self.x + 12 and b.x + 1.

### 16. Talking

on_talk(self, player) runs when the player stands next to the object and presses A. game.say shows one box of words with a name above it. The game waits while the box is open.

"(self.chats or 0)" means: self.chats, or 0 if there is nothing there yet. The first time the cat is talked to, self.chats does not exist, so it starts at 0.

For longer talks with portraits and choices, write them on Game → Dialogue and show them with game.dialogue("name"), or with an event (When the player talks to it → Show dialogue), no code at all.

**What it is for:** People and animals to talk to, shopkeepers, signs that tell a story.

*This is a script for an object (here, a cat) in a Studio game.*

```lua
-- A cat you can talk to: stand next to it and press A.
function on_talk(self, player)
  self.chats = (self.chats or 0) + 1   -- "or 0": start at 0 the first time
  if self.chats == 1 then
    game.say("Meow. I have never seen you here.", "Cat")
  elseif self.chats < 4 then
    game.say("Meow! That is " .. self.chats .. " times now.", "Cat")
  else
    game.say("Purr...", "Cat")
  end
end
```

**Buttons:** arrows: walk up to the cat; A (the Z key) to talk; A again to close

**Try this:**

- Change what the cat says.
- Add a fourth thing it says on the tenth chat.
- Use a dialogue you wrote on Game → Dialogue: game.dialogue("its name").

## 3. A whole game, step by step

### 17. Catch the stars 1: a basket

These four lessons make a whole small game. Each step adds a few lines to the one before; the new lines say -- NEW.

The basket is a table with its place and size. math.max and math.min keep a number between two others: here, the basket's x stays between 0 and the right edge minus its width, so it can never leave the screen.

**What it is for:** The start of every game: one thing the player controls.

```lua
-- Catch the stars, step 1 of 4: a basket you move along the bottom.
local basket = { x = 104, y = 220, w = 32, h = 8 }

function update()
  if kb.btn("LEFT") then basket.x = basket.x - 3 end
  if kb.btn("RIGHT") then basket.x = basket.x + 3 end
  -- keep it on the screen: max picks the bigger number, min the smaller
  basket.x = math.max(0, math.min(240 - basket.w, basket.x))
end

function draw()
  kb.cls(0)
  kb.rectfill(basket.x, basket.y, basket.w, basket.h, 4)
end
```

**Buttons:** Left and Right: move the basket

**Try this:**

- Make the basket wider: w = 48.
- Move it with Up and Down too (and keep it on the screen).
- Give it a handle: a line above it.

### 18. Catch the stars 2: a falling star

NEW: a star with its own x, y and speed. Every frame it falls by its speed. When it passes the bottom, it goes back to the top at a random x.

The star's code does not know about the basket yet: it falls straight through it. That is the next step.

**What it is for:** Things that move by themselves: falling, flying, rolling.

```lua
-- Catch the stars, step 2 of 4: a star falls from the top.
local basket = { x = 104, y = 220, w = 32, h = 8 }
local star = { x = 120, y = 0, speed = 1.5 }        -- NEW

function update()
  if kb.btn("LEFT") then basket.x = basket.x - 3 end
  if kb.btn("RIGHT") then basket.x = basket.x + 3 end
  basket.x = math.max(0, math.min(240 - basket.w, basket.x))
  star.y = star.y + star.speed                      -- NEW: it falls
  if star.y > 240 then                              -- NEW: off the bottom
    star.y = 0
    star.x = kb.rndi(10, 230)                       -- NEW: a new place
  end
end

function draw()
  kb.cls(0)
  kb.rectfill(basket.x, basket.y, basket.w, basket.h, 4)
  kb.rectfill(star.x - 3, star.y - 3, 7, 7, 3)      -- NEW
end
```

**Buttons:** Left and Right: move the basket

**Try this:**

- Make the star fall faster.
- Make it fall from the middle every time.
- Draw it as a circle with kb.circfill.

### 19. Catch the stars 3: catching

NEW: when the star touches the basket (kb.overlap), the score goes up, a sound plays and the star starts again at the top.

A function, new_star(), moves the star back to the top. It is used in two places (caught, and missed), so it is written once.

**What it is for:** The moment that makes it a game: a rule, and points for following it.

```lua
-- Catch the stars, step 3 of 4: catch it for a point.
local basket = { x = 104, y = 220, w = 32, h = 8 }
local star = { x = 120, y = 0, speed = 1.5 }
local score = 0                                     -- NEW

local function new_star()                           -- NEW: used twice below
  star.y = 0
  star.x = kb.rndi(10, 230)
end

function update()
  if kb.btn("LEFT") then basket.x = basket.x - 3 end
  if kb.btn("RIGHT") then basket.x = basket.x + 3 end
  basket.x = math.max(0, math.min(240 - basket.w, basket.x))
  star.y = star.y + star.speed
  if kb.overlap(star.x - 3, star.y - 3, 7, 7, basket.x, basket.y, basket.w, basket.h) then   -- NEW
    score = score + 1
    kb.sweep("triangle", 880, 1760, 0.1, 0.4):play()
    new_star()
  end
  if star.y > 240 then new_star() end
end

function draw()
  kb.cls(0)
  kb.rectfill(basket.x, basket.y, basket.w, basket.h, 4)
  kb.rectfill(star.x - 3, star.y - 3, 7, 7, 3)
  kb.text("Score " .. score, 4, 4, 4)               -- NEW
end
```

**Buttons:** Left and Right: catch the star

**Try this:**

- Give 5 points a star.
- Make each caught star fall a little faster: star.speed = star.speed + 0.2.
- Play a different sound.

### 20. Catch the stars 4: a whole game

NEW: many stars in a list, a new one every second (and faster as the score grows), three misses allowed, a game over screen and A to play again.

reset() puts every variable back to how a game starts. It is called once at the beginning and again when you press A after a game over.

The game has two modes: playing, and over. update() and draw() check "if over then" and do something different. This is how title screens, pause screens and game overs work in every game.

That is a whole game in under 60 lines. Everything in it is in the lessons before: variables, if, loops, functions, tables, random, sound and touching.

**What it is for:** Putting it all together: many things at once, losing, and starting again.

```lua
-- Catch the stars, step 4 of 4: a whole game.
local basket, stars, score, missed, next_star, over

local function reset()                               -- NEW: a fresh game
  basket = { x = 104, y = 220, w = 32, h = 8 }
  stars = {}
  score, missed, over = 0, 0, false
  next_star = kb.time()
end

function init()                                      -- NEW: runs once at the start
  reset()
end

function update()
  if over then                                       -- NEW: game over
    if kb.btnp("A") then reset() end
    return
  end
  if kb.btn("LEFT") then basket.x = basket.x - 3 end
  if kb.btn("RIGHT") then basket.x = basket.x + 3 end
  basket.x = math.max(0, math.min(240 - basket.w, basket.x))
  if kb.time() >= next_star then                     -- NEW: stars keep coming
    table.insert(stars, { x = kb.rndi(10, 230), y = 0, speed = 1 + kb.rnd() + score * 0.05 })
    next_star = kb.time() + math.max(0.4, 1 - score * 0.02)
  end
  for i = #stars, 1, -1 do                           -- NEW: every star
    local s = stars[i]
    s.y = s.y + s.speed
    if kb.overlap(s.x - 3, s.y - 3, 7, 7, basket.x, basket.y, basket.w, basket.h) then
      score = score + 1
      kb.sweep("triangle", 880, 1760, 0.1, 0.4):play()
      table.remove(stars, i)
    elseif s.y > 240 then
      missed = missed + 1
      kb.tone("noise", 150, 0.2, 0.4):play()
      table.remove(stars, i)
      if missed >= 3 then over = true end
    end
  end
end

function draw()
  kb.cls(0)
  for _, s in ipairs(stars) do kb.rectfill(s.x - 3, s.y - 3, 7, 7, 3) end
  kb.rectfill(basket.x, basket.y, basket.w, basket.h, 4)
  kb.text("Score " .. score, 4, 4, 4)
  kb.text("Missed " .. missed .. "/3", 170, 4, 2)
  if over then
    kb.textc("GAME OVER", 120, 100, 4, 2)
    kb.textc("Press A to play again", 120, 130, 3)
  end
end
```

**Buttons:** Left and Right: catch; A (the Z key): play again

**Try this:**

- Give the player 5 misses instead of 3.
- Make a new star appear more often.
- Show the best score: keep it in a variable when the game ends.

## Cheat sheet

### The basics

| Lua | What it means |
|---|---|
| `-- a note` | Words for people. The console skips everything after -- on the line. |
| `local lives = 3` | A variable: a name that remembers a value. local keeps it to this file. |
| `lives = lives - 1` | Change a variable: take its value, subtract 1, keep the answer. |
| `"hello"` | Text (a string) goes between quotes: "double" or 'single'. |
| `"Score: " .. score` | Two dots join text (and numbers) together. |
| `true   false` | Yes and no. Questions (x > 3) give one of these. |
| `nil` | Nothing: a variable or field that was never given a value. |
| `+  -  *  /` | Add, subtract, multiply, divide (7 / 2 is 3.5). |
| `//   %` | Divide without the fraction (7 // 2 is 3); what is left over (7 % 2 is 1). |
| `==  ~=  <  >  <=  >=` | Is the same, is not the same, less, more, at most, at least. |
| `and   or   not` | Both must be true; one is enough; the opposite. |
| `x = x or 0` | x, or 0 when x is nil (a starting value). |

### Choosing and repeating

| Lua | What it means |
|---|---|
| `if x > 10 then ... end` | Do the middle only when the question is true. |
| `if a then ... elseif b then ... else ... end` | The first question that is true wins; else when none is. |
| `for i = 1, 10 do ... end` | Repeat ten times, with i = 1, 2, 3 ... 10. |
| `for i = 10, 1, -1 do ... end` | Count backwards (step -1). |
| `while x < 100 do ... end` | Repeat for as long as the question is true. |
| `break` | Leave the loop now. |
| `return` | Leave the function now (return value gives an answer back). |

### Functions

| Lua | What it means |
|---|---|
| `function hello() ... end` | A function: a name for some steps. |
| `local function add(a, b) return a + b end` | Parameters (a, b) go in; return gives the answer back. |
| `add(2, 3)` | Use (call) a function: here it gives 5. |

### Tables (lists and things with parts)

| Lua | What it means |
|---|---|
| `local bag = {}` | A new, empty table. |
| `local list = { "sword", "key", "gem" }` | A list: list[1] is "sword". Lists start at 1. |
| `table.insert(list, "map")` | Add to the end of the list. |
| `table.remove(list, 1)` | Take out the first one (the rest move up). |
| `local coin = { x = 40, y = 60 }` | A table with named parts. |
| `coin.x = coin.x + 1` | Read or change a named part. |
| `for i, v in ipairs(list) do ... end` | Go through a list in order: i is the number, v the thing. |
| `for k, v in pairs(t) do ... end` | Go through every part of a table (in no special order). |

### Maths

| Lua | What it means |
|---|---|
| `math.floor(3.7)` | Drop the fraction: 3. |
| `math.abs(-5)` | Without the minus: 5. |
| `math.min(a, b)   math.max(a, b)` | The smaller / the bigger of two numbers. |
| `math.sqrt(n)` | Square root (for distances: math.sqrt(dx*dx + dy*dy)). |
| `math.sin(t)   math.cos(t)` | Smooth swings between -1 and 1 (bobbing, circles). |
| `math.pi` | 3.14159...: half a turn. |
| `tostring(12)   tonumber("12")` | A number as text; text as a number. |

### A whole program (Learn Lua's screen, SDK games)

| Lua | What it means |
|---|---|
| `function init() ... end` | Runs once, when the game starts. |
| `function update() ... end` | Runs 60 times a second: change things here. |
| `function draw() ... end` | Runs 60 times a second after update: draw everything here. |

### Drawing (kb)

| Lua | What it means |
|---|---|
| `kb.cls(0)` | Clear the screen to colour 0. Colours are 0 to 4 (the palette's five). |
| `kb.text("Hi", x, y, colour)` | Words. kb.textc("Hi", x, y) centres them on x. |
| `kb.text("BIG", x, y, colour, 2)` | Words twice as big (up to 8). |
| `kb.rectfill(x, y, w, h, colour)` | A filled box (kb.rect: just its outline). |
| `kb.circfill(x, y, r, colour)` | A filled circle of radius r (kb.circ: outline). |
| `kb.line(x1, y1, x2, y2, colour)` | A line. |
| `kb.pset(x, y, colour)` | One pixel. |
| `x, y` | x counts from the left (0 to 239), y from the top (0 to 239). |

### Buttons (kb)

| Lua | What it means |
|---|---|
| `kb.btn("A")` | True while A is held. Buttons: A B C L R UP DOWN LEFT RIGHT START SELECT. |
| `kb.btnp("A")` | True only in the moment A is pressed (once per press). |
| `Z   X   arrows   Return` | On a computer: Z is A, X is B, the arrows are the D-pad, Return is Start. |

### Sound, random and time (kb)

| Lua | What it means |
|---|---|
| `kb.tone("square", 440, 0.2, 0.5):play()` | A sound: wave, pitch, seconds, loudness; :play() plays it. Waves: square triangle saw sine noise. |
| `kb.sweep("square", 300, 700, 0.15):play()` | A sound sliding from one pitch to another (jumps, coins). |
| `kb.song_beat()` | Where the music (a song from the Studio's music editor) is, in beats: a music game's clock. |
| `kb.song_mute(2, true)` | Mute track 2 of the playing song (and false to bring it back): music that follows the game. |
| `kb.rnd()` | A random number from 0 to almost 1. kb.rnd(10): from 0 to almost 10. |
| `kb.rndi(1, 6)` | A random whole number from 1 to 6 (a dice). |
| `kb.time()` | Seconds since the game started. |
| `kb.overlap(ax, ay, aw, ah, bx, by, bw, bh)` | Do two boxes touch? True or false. |

### An object's script (Studio games)

| Lua | What it means |
|---|---|
| `function on_start(self) ... end` | When the object appears on the map. |
| `function on_update(self) ... end` | Every frame, for every copy of the object. |
| `function on_touch(self, player) ... end` | When the player starts touching it. |
| `function on_talk(self, player) ... end` | When the player stands next to it and presses A. |
| `function on_hurt(self) ... end` | The player's script: being hurt (return true: you handled it). |
| `function on_draw(self) ... end` | Draw extra things with the map (map pixels). |
| `function on_hud(self) ... end` | Draw over everything (screen pixels): a health bar, a menu. |
| `self.x   self.y` | Where the object is (its sprite's origin, in map pixels). |
| `self.vx   self.vy` | Its speed (pixels a second), for objects with a behaviour. |
| `self.face` | 1 looks right, -1 looks left. |
| `self.alive` | false when it has been removed. |
| `self.hidden = true` | Not drawn, but still there (an object that only runs things). |
| `self.anything = 5` | Keep your own values on self: each copy has its own. |

### The game (Studio games)

| Lua | What it means |
|---|---|
| `game.player` | The player object (or nil on a map without one). |
| `game.add_score(10)   game.score()` | Add points; read the score. |
| `game.var("keys")   game.set_var("keys", 2)   game.add_var("keys", 1)` | Variables every script and event share. |
| `game.message("Hello!", 2)` | Words at the bottom for 2 seconds. |
| `game.say("Hi!", "Name")` | A box of words with a name (the game waits). |
| `game.dialogue("Shop")` | Show a dialogue written on Game → Dialogue. |
| `game.sound("coin")` | Play a sound: one you made, or jump coin hit power-up explosion blip door thunder. |
| `game.music("Theme")   game.music(nil)` | Loop a tune; stop the music. |
| `game.spawn("ball", x, y)` | Make a new object of that type; it gives the new object back. |
| `game.remove(obj)` | Take an object off the map. |
| `game.objects("coin")` | A list of the coins still on the map (game.objects(): every object). |
| `game.touching(a, b)` | Do two objects touch? |
| `game.shoot("star", self, "facing", 3)` | This object shoots a "star" (an object with the behaviour Shot), at most 3 at once; also "player", "up", "down", "left", "right". |
| `game.count("bat")` | How many bats are on the map. |
| `game.checkpoint()` | The player starts again from here from now on. |
| `game.hurt(game.player)` | Hurt the player. |
| `game.go_map("Cave")   game.next_map()   game.win()` | Change map; next map; win the game. |
| `game.shake(0.3)` | Shake the screen. |
| `game.particles("sparkle", self, 0, -8)` | Particles from Art → Particles, on an object (or at x, y: game.particles("sparkle", x, y)). |
| `game.flash(4, 0.2)   game.fade_out(1, 0)   game.fade_in(1)` | Flash the screen in a colour; fade the colours away and back. |
| `game.cycle(1, 3, 8)   game.cycle_stop()` | Turn colours 1 to 3 round every 8 frames (water, lava); stop. |
| `game.hud_show("key icon", false)` | Hide an item of the game's own HUD (Game → HUD); true shows it again. |
| `game.cutscene("Intro")` | Play a cutscene from Game → Cutscenes; an event waits until it is over. |
| `game.save()   game.load(1)` | Save the game being played; carry on the game in slot 1. |
| `game.text("Hi", x, y, colour)   game.box(x, y, w, h)` | Words and boxes in your game's own font and style. |
| `game.data.anything = "x"` | A table every script shares, for things that are not numbers. |

### Common mistakes

| Lua | What it means |
|---|---|
| `if x = 3 then` | Wrong: one = puts a value in. Ask with two: if x == 3 then |
| `x != 3` | Lua writes "is not" as ~= (x ~= 3). |
| `'end' expected` | Every function, if, for and while needs its own end. |
| `attempt to index a nil value` | Something before a dot does not exist: check its name and that it was set. |
| `attempt to call a nil value` | A function name is spelt wrong, or the function does not exist. |
| `attempt to perform arithmetic on a nil value` | A variable used in a sum was never given a number. |
| `Score vs score` | Names care about capitals: Score and score are two different things. |
| `list[0]` | Lists start at 1 in Lua: the first is list[1]. |

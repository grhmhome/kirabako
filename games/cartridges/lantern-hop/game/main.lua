-- Lantern Hop — an example Kirabako cartridge.
-- A little lantern hops across two short levels collecting sparks.
-- Shows: sprite sheets + animation, CSV tile maps with collision, particles,
-- WAV sound effects, OGG music, scenes with transitions, and save data.

local hud = require("hud")

local W, H = kb.W, kb.H
local TILE = 8
local MAP_Y = 64                      -- the map is drawn below a strip of sky
local LEVELS = { "assets/level1.csv", "assets/level2.csv" }
local SPARK, THORNS, GOAL, START = 4, 3, 9, 99

local sheet, sfx, music, fx
local best = 0

-- ---------------------------------------------------------------- the player
local P = {}

local function load_level(n)
  local map = kb.map(LEVELS[n], TILE, TILE)
  map:solid({ 0, 1, 2, 12 })          -- grass, earth, platforms and crates are solid
  map:edges(false)                    -- you can fall off the bottom of the world
  local w, h = map:size()
  local sx, sy, sparks = 1, 1, 0
  for y = 0, h - 1 do
    for x = 0, w - 1 do
      local t = map:get(x, y)
      if t == START then sx, sy = x, y; map:set(x, y, -1) end
      if t == SPARK then sparks = sparks + 1 end
    end
  end
  return map, sx * TILE + 1, sy * TILE, sparks
end

local game = { level = 1, score = 0, lives = 3 }

local function reset_player()
  P.x, P.y = game.sx, game.sy
  P.vx, P.vy = 0, 0
  P.ground, P.face, P.coyote, P.buffer, P.hurt = false, 0, 0, 0, 0
end

local function start_level(n)
  game.level = n
  game.map, game.sx, game.sy, game.sparks_total = load_level(n)
  game.sparks = 0
  game.camx, game.shake = 0, 0
  game.leaving, game.paused, game.all_t = false, false, 0
  fx:clear()
  reset_player()
end

-- ---------------------------------------------------------------- scenes
kb.scene.add("title", {
  enter = function()
    kb.music(music, 0.5)
    local saved = kb.load()
    best = saved and tonumber(saved:match("best=(%d+)")) or best
  end,
  update = function()
    fx:update()
    if kb.frame() % 6 == 0 then
      fx:emit(kb.rnd(W), H + 2, 1, { angle = -math.pi / 2, spread = 0.3, speed_min = 0.3, speed_max = 0.8,
                                     gravity = 0, drag = 0, life_min = 120, life_max = 200, colors = { 4, 3, 2 } })
    end
    if kb.btnp("A") or kb.btnp("START") then
      game.score, game.lives, game.next = 0, 3, 1
      kb.scene.go("play", { transition = "iris", frames = 20 })
    end
  end,
  draw = function()
    kb.cls(1)
    fx:draw()
    local bob = math.floor(math.sin(kb.frame() * 0.08) * 3)
    sheet:draw(6, W / 2 - 16, 70 + bob, 0, 1, 1)
    kb.textc("LANTERN HOP", W / 2, 110, 4, 2)
    kb.textc("Collect the sparks, mind the thorns", W / 2, 134, 3)
    if (kb.frame() // 30) % 2 == 0 then kb.textc("PRESS A", W / 2, 170, 4) end
    if best > 0 then kb.textc("BEST " .. best, W / 2, 196, 3) end
    kb.textc("D-PAD MOVE  A JUMP  START PAUSE", W / 2, 222, 3)
  end,
})

local function die()
  sfx.hurt:play(0.8)
  fx:emit(P.x + 3, P.y - game.camy + 3, 30, { colors = { 4, 2, 1 }, speed_min = 0.5, speed_max = 2.5, life_min = 20, life_max = 40 })
  game.lives = game.lives - 1
  game.shake = 10
  if game.lives <= 0 then
    game.leaving = true               -- the scene keeps running while the screen fades: lose only one life
    kb.scene.go("over", { transition = "dither", frames = 24, color = 0 })
  else
    reset_player()
    P.hurt = 60
  end
end

local function collect(cx, cy)
  game.map:set(cx, cy, -1)
  game.sparks = game.sparks + 1
  game.score = game.score + 10
  sfx.spark:play(0.6, (cx * TILE - game.camx) / W * 2 - 1)
  fx:emit(cx * TILE + 4 - game.camx, cy * TILE + 4 + MAP_Y, 14,
          { colors = { 4, 3 }, speed_min = 0.4, speed_max = 1.6, gravity = 0.02, life_min = 12, life_max = 24 })
  if game.sparks == game.sparks_total then
    game.score = game.score + 100
    game.all_t = 120
    kb.sweep("square", 660, 1320, 0.35, 0.25):play()
  end
end

-- a little dust at the lantern's feet
local function dust(n)
  fx:emit(P.x + 3 - math.floor(game.camx), P.y + 7 + MAP_Y, n,
          { colors = { 4, 1 }, angle = -math.pi / 2, spread = 2.4, speed_min = 0.2, speed_max = 0.8, life_min = 8, life_max = 16 })
end

local function touching(tile)
  local x0, x1 = (P.x) // TILE, (P.x + 5) // TILE
  local y0, y1 = (P.y) // TILE, (P.y + 6) // TILE
  for cy = y0, y1 do
    for cx = x0, x1 do
      if game.map:get(cx, cy) == tile then return cx, cy end
    end
  end
end

kb.scene.add("play", {
  enter = function() start_level(game.next) end,
  update = function()
    if game.leaving then fx:update() return end
    if kb.btnp("START") then game.paused = not game.paused; sfx.jump:play(0.2) end
    if game.paused then return end
    local map = game.map
    if game.shake > 0 then game.shake = game.shake - 1 end
    if game.all_t > 0 then game.all_t = game.all_t - 1 end
    -- run
    local dir = (kb.btn("RIGHT") and 1 or 0) - (kb.btn("LEFT") and 1 or 0)
    if dir ~= 0 then P.face = dir < 0 and kb.FLIP_H or 0 end
    P.vx = P.vx * 0.75 + dir * 0.45
    -- jump (with a few frames of grace after leaving a ledge)
    P.coyote = P.ground and 6 or math.max(0, P.coyote - 1)
    -- and a press just before landing still counts
    P.buffer = kb.btnp("A") and 6 or math.max(0, P.buffer - 1)
    if P.buffer > 0 and P.coyote > 0 then
      P.vy, P.coyote, P.buffer = -4.1, 0, 0
      sfx.jump:play(0.5)
      dust(5)
    end
    if not kb.btn("A") and P.vy < -1.5 then P.vy = -1.5 end   -- short hop when A is released early
    P.vy = math.min(P.vy + 0.24, 4)
    local hitx, hity
    local falling = P.vy
    P.x, P.y, hitx, hity = map:move(P.x, P.y, 6, 7, P.vx, P.vy)
    if hitx then P.vx = 0 end
    if hity and P.vy > 0 and not P.ground and falling > 2.5 then dust(6) end
    P.ground = hity and P.vy > 0
    if hity then P.vy = 0 end
    local mw, mh = map:size()
    P.x = math.max(0, math.min(P.x, mw * TILE - 6))
    -- what are we touching?
    local cx, cy = touching(SPARK)
    while cx do collect(cx, cy); cx, cy = touching(SPARK) end
    if P.hurt > 0 then P.hurt = P.hurt - 1 elseif touching(THORNS) then die() return end
    if P.y > mh * TILE + 16 then die() return end
    if touching(GOAL) then
      game.score = game.score + 50 * game.lives
      game.leaving = true               -- count the bonus once
      kb.scene.go("clear", { transition = "wipe", frames = 18, color = 4 })
      return
    end
    -- camera follows smoothly
    local target = math.max(0, math.min(P.x - W / 2 + 3, mw * TILE - W))
    game.camx = game.camx + (target - game.camx) * 0.15
    game.camy = 0
    fx:update()
  end,
  draw = function()
    local camx = math.floor(game.camx)
    kb.cls(3)
    -- parallax sky: clouds and far hills
    for i = 0, 6 do
      local x = (i * 47 - camx // 4) % (W + 32) - 16
      sheet:draw(10, x, 18 + (i * 13) % 30)
    end
    -- rolling hills far away (they scroll at a third of the speed)
    kb.fillp(kb.dither(6), 3)
    for i = 0, 5 do
      local x = (i * 70 - camx // 3) % (W + 120) - 60
      kb.circfill(x, MAP_Y + 150, 52 + (i % 3) * 10, 2)
    end
    kb.fillp()
    kb.camera(camx + (game.shake > 0 and (game.shake // 2 % 2 * 4 - 2) or 0), -MAP_Y)
    game.map:draw(sheet, 0, 0)
    -- sparks twinkle: redraw them with the second frame now and then
    if (kb.frame() // 10) % 2 == 1 then kb.pal(4, 3) end
    kb.pal()
    if P.hurt == 0 or (P.hurt // 4) % 2 == 0 then
      local frame = not P.ground and 8 or (math.abs(P.vx) > 0.3 and (6 + (kb.frame() // 6) % 2) or 6)
      sheet:draw(frame, math.floor(P.x) - 1, math.floor(P.y) - 1, P.face)
    end
    kb.camera()
    fx:draw()
    hud.draw(game)
    if game.all_t > 0 then
      kb.rectfill(58, 28, 124, 13, 0)
      kb.textc("ALL SPARKS! +100", W / 2, 31, 4)
    end
    if game.paused then
      kb.rectfill(70, 100, 100, 32, 0)
      kb.rect(70, 100, 100, 32, 4)
      kb.textc("PAUSED", W / 2, 106, 4)
      kb.textc("START: GO ON", W / 2, 119, 3)
    end
  end,
})

kb.scene.add("clear", {
  enter = function() sfx.spark:play(0.8) end,
  update = function()
    if game.leaving and (kb.btnp("A") or kb.btnp("START")) then
      game.leaving = false             -- a second press during the fade does not skip a level
      if game.level < #LEVELS then
        game.next = game.level + 1
        kb.scene.go("play", { transition = "iris", frames = 20 })
      else
        kb.scene.go("over", { transition = "dither", frames = 20, color = 4 })
      end
    end
  end,
  draw = function()
    kb.cls(4)
    kb.textc(game.level < #LEVELS and "LEVEL CLEAR!" or "ALL CLEAR!", W / 2, 90, 0, 2)
    kb.textc(("SPARKS %d / %d"):format(game.sparks, game.sparks_total), W / 2, 124, 1)
    kb.textc("SCORE " .. game.score, W / 2, 140, 1)
    kb.textc("PRESS A", W / 2, 180, 2)
  end,
})

kb.scene.add("over", {
  enter = function()
    game.new_best = game.score > best
    if game.new_best then
      best = game.score
      kb.save("best=" .. best)
    end
  end,
  update = function()
    if kb.btnp("A") or kb.btnp("START") then kb.scene.go("title", { transition = "dither", frames = 20 }) end
  end,
  draw = function()
    kb.cls(0)
    kb.textc(game.lives > 0 and "WELL DONE" or "GAME OVER", W / 2, 90, 4, 2)
    kb.textc("SCORE " .. game.score, W / 2, 124, 3)
    kb.textc(game.new_best and "NEW BEST!" or "BEST " .. best, W / 2, 140, game.new_best and 4 or 3)
    kb.textc("PRESS A", W / 2, 180, 3)
  end,
})

-- ---------------------------------------------------------------- start
function init()
  sheet = kb.sheet("assets/sprites.png", 8, 8)
  sfx = { jump = kb.sound("assets/jump.wav"), spark = kb.sound("assets/spark.wav"), hurt = kb.sound("assets/hurt.wav") }
  music = kb.sound("assets/music.ogg")
  fx = kb.particles(512)
  kb.scene.go("title")
end

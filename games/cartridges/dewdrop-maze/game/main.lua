-- Dewdrop Maze — the example maze-chase cartridge.
-- Pip the firefly gathers the dewdrops of a hedge garden at night while four moths chase her.
-- A lantern makes the moths scared for a while: catch them then for points.
-- Shows: kb.new_map with auto-tiled hedges, grid movement with buffered turns, four chaser
-- personalities, path finding (breadth-first search) for an attract-mode autopilot,
-- scenes, synthesised sound and a saved high score.

local maze = require("maze")
local W, H, TILE = maze.W, maze.H, maze.TILE
local DX, DY, REV = maze.DX, maze.DY, maze.REVERSE
local OX, OY = 8, 28                    -- where the maze sits on the 240×240 screen

local sheet
local snd = {}
local hi = 0

-- ---------------------------------------------------------------- tunes (a tiny note player)
local tune, tune_t
local function play_tune(notes) tune, tune_t = notes, 0 end
local function tick_tune()
  if not tune then return end
  for _, n in ipairs(tune) do
    if n[1] == tune_t then kb.tone(n[2] or "square", n[3], n[4] or 0.1, 0.35):play() end
  end
  tune_t = tune_t + 1
  if tune_t > tune[#tune][1] + 30 then tune = nil end
end
local START_TUNE = { { 0, "square", 523 }, { 8, "square", 659 }, { 16, "square", 784 }, { 24, "square", 659 },
                     { 32, "square", 784 }, { 40, "triangle", 1047, 0.3 } }
local CLEAR_TUNE = { { 0, "triangle", 784 }, { 6, "triangle", 988 }, { 12, "triangle", 1175 }, { 18, "triangle", 1568, 0.3 } }

-- ---------------------------------------------------------------- the game
local G           -- everything about the current game
local z           -- the current maze

local MOTHS = {
  { name = "Dusk",   corner = { W - 3, -2 } },     -- chases you directly
  { name = "Sneak",  corner = { 2, -2 } },         -- aims four tiles ahead of you
  { name = "Wobble", corner = { W - 1, H + 1 } },  -- half the time chases, half the time wanders
  { name = "Fuzz",   corner = { 0, H + 1 } },      -- chases from afar, turns shy up close
}
local MODE_PLAN = { { "wander", 7 * 60 }, { "hunt", 20 * 60 }, { "wander", 7 * 60 }, { "hunt", 20 * 60 }, { "wander", 5 * 60 }, { "hunt", math.huge } }

local function centre(tx, ty) return tx * TILE + TILE // 2, ty * TILE + TILE // 2 end
local function tile_of(a) return (a.x // TILE) % W, a.y // TILE end
local function at_centre(a) return a.x % TILE == TILE // 2 and a.y % TILE == TILE // 2 end

local function level_speed(base, per_level, max)
  return math.min(max, base + per_level * (G.level - 1))
end

local function place_actors()
  local p = G.pip
  p.x, p.y = centre(z.start.x, z.start.y)
  p.x = p.x + TILE // 2                -- Pip starts between two tiles, like the moths' nest
  p.dir, p.want, p.acc, p.moving = 2, 2, 0, false
  for i, m in ipairs(G.moths) do
    m.acc, m.frame = 0, 0
    if i == 1 then
      m.x, m.y = centre(z.exit.x, z.exit.y)
      m.state, m.dir, m.descending = "out", 2, false
    else
      local nx = z.door_x - 2 + (i - 2) * 2
      m.x, m.y = centre(nx, z.inside.y)
      m.base_y = m.y
      m.state, m.dir, m.bob, m.descending = "nest", 1, (i - 2) * 9, false
    end
  end
  G.mode_i, G.mode_t = 1, 0
  G.fright = 0
  G.t, G.life_dews = 0, G.eaten        -- the moths leave the nest one by one again, on every life
end

local function new_level()
  z = maze.load(("assets/maze%d.txt"):format((G.level - 1) % 3 + 1))
  G.left = z.dews
  G.eaten = 0
  G.flower, G.flowers_shown = 0, 0
  place_actors()
end

local function new_game(demo)
  G = { level = 1, score = 0, lives = 3, extra_given = false, demo = demo, t = 0,
        pip = {}, moths = {}, wait = 0, state = "ready", chain = 0, popups = {} }
  for i = 1, 4 do G.moths[i] = { kind = i } end
  new_level()
  G.wait = demo and 60 or 150
  if not demo then play_tune(START_TUNE) end
end

local function save_hi()
  if G.demo or G.score <= hi then return false end
  hi = G.score
  kb.save("hi=" .. hi)
  return true
end

local function add_score(n, x, y)
  if G.demo then return end
  G.score = G.score + n
  if not G.extra_given and G.score >= 10000 then
    G.extra_given = true
    G.lives = G.lives + 1
    kb.sweep("square", 600, 1200, 0.4, 0.3):play()
    G.popups[#G.popups + 1] = { x = G.pip.x, y = G.pip.y - 10, n = "EXTRA LIFE", t = 90 }
  end
  if x then G.popups[#G.popups + 1] = { x = x, y = y, n = n, t = 60 } end
end

-- ---------------------------------------------------------------- moving
local function step(a, through_door)
  a.x = a.x + DX[a.dir]
  a.y = a.y + DY[a.dir]
  if a.x < 0 then a.x = a.x + W * TILE elseif a.x >= W * TILE then a.x = a.x - W * TILE end
end

local function can_go(a, d, through_door)
  local tx, ty = tile_of(a)
  return maze.open(z, tx + DX[d], ty + DY[d], through_door)
end

-- ---- Pip ----
local function autopilot()
  -- the attract mode: head for the nearest dewdrop (or a scared moth), keeping clear of hunting moths
  local p = G.pip
  local px, py = tile_of(p)
  local danger = {}
  local scared_near = false
  for _, m in ipairs(G.moths) do
    if m.state == "out" and G.fright == 0 then
      local mx, my = tile_of(m)
      for dy = -2, 2 do for dx = -2, 2 do
        if math.abs(dx) + math.abs(dy) <= 2 then danger[maze.wrap(mx + dx) + (my + dy) * W] = true end
      end end
    elseif m.state == "out" then scared_near = true end
  end
  local blocked = function(x, y) return danger[y * W + x] end
  local goal
  if scared_near and G.fright > 90 then
    goal = function(x, y)
      for _, m in ipairs(G.moths) do
        local mx, my = tile_of(m)
        if m.state == "out" and mx == x and my == y then return true end
      end
      return false
    end
  else
    goal = function(x, y) return z.items[y * W + x] ~= nil end
  end
  local d = maze.path(z, px, py, goal, blocked) or maze.path(z, px, py, goal)
  return d or p.dir
end

local function update_pip()
  local p = G.pip
  if G.demo then
    if at_centre(p) then p.want = autopilot() end
  else
    if kb.btn("UP") then p.want = 1 elseif kb.btn("LEFT") then p.want = 2
    elseif kb.btn("DOWN") then p.want = 3 elseif kb.btn("RIGHT") then p.want = 4 end
  end
  p.acc = p.acc + (G.fright > 0 and level_speed(1.05, 0.03, 1.2) or level_speed(0.95, 0.03, 1.12))
  p.moving = false
  while p.acc >= 1 do
    p.acc = p.acc - 1
    if p.want == REV[p.dir] then p.dir = p.want end      -- turning back works at any moment
    if at_centre(p) then
      if p.want ~= p.dir and can_go(p, p.want) then p.dir = p.want end
      if not can_go(p, p.dir) then break end
    end
    step(p)
    p.moving = true
    -- dewdrops and lanterns
    if at_centre(p) then
      local tx, ty = tile_of(p)
      local i = ty * W + tx
      local item = z.items[i]
      if item then
        z.items[i] = nil
        G.left = G.left - 1
        G.eaten = G.eaten + 1
        if item == 1 then
          add_score(10)
          if not G.demo then (G.eaten % 2 == 0 and snd.munch1 or snd.munch2):play(0.5) end
        else
          add_score(50)
          G.fright = math.max(120, 420 - (G.level - 1) * 60)
          G.chain = 0
          if not G.demo then snd.lantern:play(0.6) end
          for _, m in ipairs(G.moths) do
            if m.state == "out" then m.dir = REV[m.dir]; m.scared = true end
          end
        end
        if (G.eaten == 70 or G.eaten == 170) and G.flower == 0 then G.flower = 9 * 60 end
      end
      if G.flower > 0 and tx == z.start.x and ty == z.start.y then
        G.flower = 0
        add_score(100 * G.level, centre(tx, ty))
        if not G.demo then snd.flower:play(0.6) end
      end
    end
  end
end

-- ---- moths ----
local function target_for(i, m)
  local p = G.pip
  local px, py = tile_of(p)
  local mx, my = tile_of(m)
  local mode = MODE_PLAN[G.mode_i][1]
  if mode == "wander" then return MOTHS[i].corner[1], MOTHS[i].corner[2] end
  if i == 1 then return px, py end
  if i == 2 then return px + DX[p.dir] * 4, py + DY[p.dir] * 4 end
  if i == 3 then
    if kb.rnd() < 0.5 then return px, py end
    return mx + kb.rndi(-6, 6), my + kb.rndi(-6, 6)
  end
  local far = (mx - px) ^ 2 + (my - py) ^ 2 > 64
  if far then return px, py end
  return MOTHS[i].corner[1], MOTHS[i].corner[2]
end

local function choose(m, tx, ty, through_door)
  local best, bd
  local mx, my = tile_of(m)
  for d = 1, 4 do
    if d ~= REV[m.dir] and maze.open(z, mx + DX[d], my + DY[d], through_door) then
      local nx, ny = mx + DX[d], my + DY[d]
      local dist = (nx - tx) ^ 2 + (ny - ty) ^ 2
      if not bd or dist < bd then best, bd = d, dist end
    end
  end
  return best or REV[m.dir]
end

local function choose_random(m)
  local opts = {}
  local mx, my = tile_of(m)
  for d = 1, 4 do
    if d ~= REV[m.dir] and maze.open(z, mx + DX[d], my + DY[d], false) then opts[#opts + 1] = d end
  end
  return #opts > 0 and opts[kb.rndi(1, #opts)] or REV[m.dir]
end

local function release_due(i)
  local eaten = G.eaten - G.life_dews
  if i == 2 then return G.t > 60 or eaten > 0 end
  if i == 3 then return eaten >= 30 or G.t > 8 * 60 end
  return eaten >= 60 or G.t > 14 * 60
end

local function update_moth(i, m)
  local tx, ty = tile_of(m)
  local speed
  if m.state == "home" then speed = 2
  elseif m.state == "nest" or m.state == "leaving" then speed = 0.6
  elseif z.tunnel[ty * W + tx] then speed = 0.45
  elseif m.scared and G.fright > 0 then speed = 0.55
  else speed = level_speed(0.88, 0.04, 1.08) end
  m.acc = m.acc + speed
  m.frame = m.frame + 1
  while m.acc >= 1 do
    m.acc = m.acc - 1
    if m.state == "nest" then
      -- bob up and down until it is time to come out
      m.bob = (m.bob + 1) % 32
      m.y = m.base_y + (m.bob < 8 and -1 or m.bob < 16 and 0 or m.bob < 24 and 1 or 0)
      if release_due(i) then m.state = "leaving" end
    elseif m.state == "leaving" then
      local ex, ey = centre(z.exit.x, z.exit.y)
      if m.x ~= ex then m.x = m.x + (ex > m.x and 1 or -1)
      elseif m.y ~= ey then m.y = m.y - 1
      else m.state, m.dir, m.scared = "out", 2, false end
    elseif m.state == "home" then
      local ex, ey = centre(z.exit.x, z.exit.y)
      if m.x == ex and m.y == ey then m.descending = true end
      if m.descending then
        local ix, iy = centre(z.inside.x, z.inside.y)
        if m.y < iy then m.y = m.y + 1 else m.state, m.scared, m.descending = "leaving", false, false end
      else
        if at_centre(m) then m.dir = choose(m, z.exit.x, z.exit.y, false) end
        step(m)
      end
    else
      if at_centre(m) then
        if m.scared and G.fright > 0 then m.dir = choose_random(m)
        else m.dir = choose(m, target_for(i, m)) end
      end
      step(m)
    end
  end
end

local function lose_life()
  G.state, G.wait = "caught", 100
  kb.stop()
  if not G.demo then snd.caught:play(0.7) end
end

local function check_touch()
  local p = G.pip
  for i, m in ipairs(G.moths) do
    if m.state == "out" then
      local dx = math.abs(m.x - p.x); if dx > W * TILE / 2 then dx = W * TILE - dx end
      if dx + math.abs(m.y - p.y) < 6 then
        if m.scared and G.fright > 0 then
          G.chain = G.chain + 1
          local pts = 100 * 2 ^ G.chain          -- 200, 400, 800, 1600
          add_score(math.floor(pts), m.x, m.y)
          m.state, m.scared = "home", false
          if not G.demo then kb.sweep("square", 300, 1400, 0.25, 0.4):play() end
          G.freeze = 30
        else
          lose_life()
          return
        end
      end
    end
  end
end

local function update_game()
  if G.freeze and G.freeze > 0 then G.freeze = G.freeze - 1; return end
  if G.state == "ready" then
    G.wait = G.wait - 1
    if G.wait <= 0 then G.state = "play" end
    return
  elseif G.state == "caught" then
    G.wait = G.wait - 1
    if G.wait <= 0 then
      G.lives = G.lives - 1
      if G.lives <= 0 or G.demo then
        if G.demo then kb.scene.go("title", { transition = "dither" }) else kb.scene.go("over", { transition = "dither", frames = 24 }) end
        return
      end
      place_actors()
      G.state, G.wait = "ready", 90
    end
    return
  elseif G.state == "clear" then
    G.wait = G.wait - 1
    if G.wait <= 0 then
      G.level = G.level + 1
      new_level()
      G.state, G.wait = "ready", 90
    end
    return
  end
  G.t = G.t + 1
  -- wander / hunt timetable (paused while the moths are scared)
  if G.fright > 0 then
    G.fright = G.fright - 1
    if G.fright == 0 then for _, m in ipairs(G.moths) do m.scared = false end end
  else
    G.mode_t = G.mode_t + 1
    if G.mode_t >= MODE_PLAN[G.mode_i][2] then
      G.mode_i, G.mode_t = math.min(#MODE_PLAN, G.mode_i + 1), 0
      for _, m in ipairs(G.moths) do if m.state == "out" then m.dir = REV[m.dir] end end
    end
  end
  if G.flower > 0 then G.flower = G.flower - 1 end
  update_pip()
  check_touch()
  if G.state ~= "play" then return end
  for i, m in ipairs(G.moths) do update_moth(i, m) end
  check_touch()
  if G.state == "play" and G.left == 0 then
    kb.log("level " .. G.level .. " cleared, score " .. G.score)
    G.state, G.wait = "clear", 130
    if G.score > hi then G.beat_hi = save_hi() or G.beat_hi end
    if not G.demo then play_tune(CLEAR_TUNE) end
  end
end

-- ---------------------------------------------------------------- drawing
local function draw_maze()
  if G.state == "clear" and (G.wait // 10) % 2 == 0 then kb.pal(1, 3); kb.pal(2, 4) end
  z.map:draw(sheet, OX, OY)
  kb.pal()
  local blink = (kb.frame() // 15) % 2
  for i, item in pairs(z.items) do
    local x, y = OX + (i % W) * TILE, OY + (i // W) * TILE
    if item == 1 then sheet:draw(16, x, y) else sheet:draw(17 + blink, x, y) end
  end
  if G.flower > 0 then sheet:draw(19, OX + z.start.x * TILE, OY + z.start.y * TILE) end
end

local function draw_actor(n, x, y, flip)
  sheet:draw(n, OX + x - 4, OY + y - 4, flip)
  -- across a tunnel, draw the wrapped copy too
  if x < 4 then sheet:draw(n, OX + x - 4 + W * TILE, OY + y - 4, flip) end
  if x > W * TILE - 4 then sheet:draw(n, OX + x - 4 - W * TILE, OY + y - 4, flip) end
end

local function draw_game()
  kb.cls(0)
  kb.clip(OX, OY, W * TILE, H * TILE)
  draw_maze()
  local p = G.pip
  -- Pip's glow
  kb.fillp(kb.dither(11), -1)
  kb.circfill(OX + p.x, OY + p.y, 9, 1)
  kb.fillp()
  if G.state == "caught" and G.wait < 70 then
    local r = math.max(0, G.wait // 10)
    kb.circfill(OX + p.x, OY + p.y, r, 3)
  else
    local fr = (p.moving and (kb.frame() // 5) % 2 == 1) and 22 or 21
    draw_actor(fr, p.x, p.y, p.dir == 2 and kb.FLIP_H or 0)
  end
  if G.state ~= "caught" or G.wait > 70 then
    for i, m in ipairs(G.moths) do
      local n
      if m.state == "home" then n = 42
      elseif m.scared and G.fright > 0 then
        n = (G.fright < 120 and (G.fright // 8) % 2 == 0) and 43 or (40 + (m.frame // 8) % 2)
      else n = 32 + (i - 1) * 2 + (m.frame // 8) % 2 end
      draw_actor(n, m.x, m.y, 0)
    end
  end
  for k = #G.popups, 1, -1 do
    local pu = G.popups[k]
    kb.textc(tostring(pu.n), OX + pu.x, OY + pu.y - 12 + pu.t // 10, 4)
    pu.t = pu.t - 1
    if pu.t <= 0 then table.remove(G.popups, k) end
  end
  kb.clip()
  -- the status bar
  kb.text("SCORE", 8, 3, 2)
  kb.text(tostring(G.score), 8, 13, 4)
  kb.textc("HI", 120, 3, 2)
  kb.textc(tostring(math.max(hi, G.score)), 120, 13, 4)
  for i = 1, math.min(G.lives - 1, 5) do sheet:draw(48, 232 - i * 10, 4) end
  kb.text("LV" .. G.level, 188, 14, 3)
  if G.state == "ready" then kb.textc(G.demo and "DEMO" or "GET SET", OX + 14 * TILE, OY + 14 * TILE + 1, 3) end
  if G.demo then
    kb.rectfill(100, 12, 40, 10, 0)
    kb.textc((kb.frame() // 40) % 2 == 0 and "DEMO" or "PRESS A", 120, 13, 4)
  end
end

-- ---------------------------------------------------------------- scenes
local title_t = 0
local leaving                            -- "game" or "demo" once the title is fading out: it runs until it has gone
local again = false

kb.scene.add("title", {
  enter = function()
    title_t, leaving = 0, nil
    local s = kb.load()
    hi = s and tonumber(s:match("hi=(%d+)")) or hi
  end,
  update = function()
    title_t = title_t + 1
    if leaving == "game" then return end
    if kb.btnp("A") or kb.btnp("START") then
      leaving = "game"                   -- also in the last moment before the demo
      new_game(false)
      kb.scene.go("play", { transition = "iris", frames = 18 })
    elseif title_t > 6 * 60 and not leaving then
      leaving = "demo"
      new_game(true)
      kb.scene.go("play", { transition = "dither", frames = 12 })
    end
  end,
  draw = function()
    kb.cls(0)
    kb.textc("DEWDROP", 120, 34, 3, 3)
    kb.textc("MAZE", 120, 60, 4, 3)
    local y = 104
    sheet:draw(21 + (title_t // 6) % 2, 76, y)
    kb.text("PIP THE FIREFLY", 92, y, 4)
    for i, mo in ipairs(MOTHS) do
      sheet:draw(32 + (i - 1) * 2 + (title_t // 8) % 2, 76, y + 14 * i)
      kb.text(mo.name:upper(), 92, y + 14 * i, 3)
    end
    sheet:draw(16, 76, 182); kb.text("10", 92, 182, 2)
    sheet:draw(17, 120, 182); kb.text("50", 136, 182, 2)
    if hi > 0 then kb.textc("HI " .. hi, 120, 88, 3) end
    kb.textc("Gather the dew. Lanterns scare moths", 120, 198, 3)
    if (title_t // 30) % 2 == 0 then kb.textc("PRESS A", 120, 212, 4) end
    kb.textc("D-PAD MOVE   START PAUSE", 120, 228, 3)
  end,
})

kb.scene.add("play", {
  enter = function()
    if again then again = false; new_game(false) end     -- straight from the results
  end,
  update = function()
    tick_tune()
    if G.demo then
      if kb.btnp("A") or kb.btnp("START") or kb.btnp("B") then kb.scene.go("title", { transition = "none" }); return end
    elseif kb.btnp("START") then
      G.paused = not G.paused
    end
    if G.paused then return end
    update_game()
  end,
  draw = function()
    draw_game()
    if G.paused then
      kb.rectfill(70, 112, 100, 18, 0)
      kb.rect(70, 112, 100, 18, 3)
      kb.textc("PAUSED", 120, 118, 4)
    end
  end,
})

kb.scene.add("over", {
  enter = function()
    G.beat_hi = save_hi() or G.beat_hi
  end,
  update = function()
    if again then return end
    if kb.btnp("A") or kb.btnp("START") then
      again = true
      kb.scene.go("play", { transition = "iris", frames = 18 })
    elseif kb.btnp("B") then kb.scene.go("title", { transition = "dither", frames = 20 }) end
  end,
  draw = function()
    kb.cls(0)
    kb.textc("GAME OVER", 120, 90, 4, 2)
    kb.textc("SCORE " .. G.score, 120, 124, 3)
    kb.textc(G.beat_hi and "NEW HIGH SCORE!" or "HI " .. hi, 120, 140, G.beat_hi and 4 or 3)
    kb.textc("A: PLAY AGAIN   B: TITLE", 120, 180, 3)
  end,
})

function init()
  sheet = kb.sheet("assets/sprites.png", 8, 8)
  snd.munch1 = kb.tone("square", 520, 0.05, 0.3)
  snd.munch2 = kb.tone("square", 620, 0.05, 0.3)
  snd.lantern = kb.sweep("triangle", 200, 900, 0.5, 0.5)
  snd.flower = kb.sweep("square", 800, 1600, 0.2, 0.4)
  snd.caught = kb.sweep("triangle", 900, 90, 1.2, 0.6)
  kb.scene.go("title")
end

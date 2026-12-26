-- Ring Run — the example 3D cartridge.
-- Fly a little glider through glowing rings and keep clear of the rocks.
-- Shows: kb.d3 (camera, light, fog, meshes, billboards), OBJ models loaded from the
-- cartridge, built-in shapes, a custom shade table (glowing rings), a textured floor,
-- particles, sound and a saved high score.

local W, H = kb.W, kb.H

local glider, rock, ring, ground, sheet, music
local m_glider, m_rock, m_ring, m_ring_done, m_ground
local fx
local best = 0

-- ---------------------------------------------------------------- the floor texture
local function make_floor()
  local img = kb.new_image(16, 16)
  kb.target(img)
  kb.cls(1)
  kb.rectfill(0, 0, 16, 1, 2)
  kb.rectfill(0, 0, 1, 16, 2)
  kb.pset(8, 8, 2)
  kb.target()
  return img
end

-- ---------------------------------------------------------------- game state
local G

local function new_game()
  G = {
    x = 0, y = 2, z = 0,           -- glider position (flies towards -z)
    vx = 0, vy = 0, roll = 0,
    speed = 0.32,
    rings = {}, rocks = {},
    next_ring = -30, next_rock = -45,
    score = 0, streak = 0, shields = 3, misses = 0,
    hit_flash = 0, t = 0, shake = 0, note = nil, note_t = 0,
    paused = false, over = false, thrown = 0,
  }
end

local function spawn(z)
  local x, y = kb.rnd(10) - 5, 1 + kb.rnd(4)
  return { x = x, y = y, z = z, spin = kb.rnd(6.28), done = false }
end

local function burst(sx, sy, colors, n)
  fx:emit(sx, sy, n or 24, { colors = colors, speed_min = 0.6, speed_max = 2.4, life_min = 14, life_max = 30, gravity = 0.02 })
end

-- ---------------------------------------------------------------- scenes
kb.scene.add("title", {
  enter = function()
    kb.music(music, 0.45)
    local s = kb.load()
    best = s and tonumber(s:match("best=(%d+)")) or best
    new_game()
  end,
  update = function()
    G.t = G.t + 1
    if kb.btnp("A") or kb.btnp("START") then
      new_game()
      kb.scene.go("play", { transition = "iris", frames = 18 })
    end
  end,
  draw = function()
    kb.cls(0)
    local a = G.t * 0.02
    kb.d3.camera(math.sin(a) * 4, 1.2, math.cos(a) * 4, 0, 0.2, 0)
    kb.d3.perspective(55)
    kb.d3.light(0.3, 1, 0.5, 0.3, 0.8)
    kb.d3.fog()
    kb.d3.begin()
    kb.d3.draw(ring, m_ring, { y = 0.3, ry = a * 2, rx = math.pi / 2, s = 1.4 })
    kb.d3.draw(glider, m_glider, { y = 0.3 + math.sin(G.t * 0.05) * 0.1, ry = -a * 1.5, rz = math.sin(G.t * 0.03) * 0.3 })
    kb.rectfill(0, 0, W, 64, 0)          -- dark bands keep the words readable when the ring swings past
    kb.rectfill(0, 184, W, H - 184, 0)
    kb.textc("RING RUN", W / 2, 24, 4, 3)
    if best > 0 then kb.textc("BEST " .. best, W / 2, 54, 3) end
    kb.textc("Fly through the rings, miss the rocks", W / 2, 190, 3)
    if (G.t // 30) % 2 == 0 then kb.textc("PRESS A", W / 2, 204, 4) end
    kb.textc("D-PAD STEER  A FASTER  START PAUSE", W / 2, 224, 3)
  end,
})

local function note(text, t) G.note, G.note_t = text, t end

local function lose_shield()
  if G.streak >= 3 then note("STREAK LOST", 50) end
  G.shields = G.shields - 1
  G.hit_flash = 20
  G.shake = 12
  G.streak = 0
  kb.sweep("noise", 400, 80, 0.4, 0.6):play()
  if G.shields <= 0 then
    G.over = true          -- the scene keeps running during the fade: nothing scores or hits any more
    kb.scene.go("over", { transition = "dither", frames = 30, color = 0 })
  end
end

kb.scene.add("play", {
  enter = function()
    if G.again then new_game() end       -- straight from the results
    fx:clear()
  end,
  update = function()
    if G.over then fx:update() return end
    if kb.btnp("START") then G.paused = not G.paused; kb.tone("square", G.paused and 440 or 660, 0.05, 0.3):play() end
    if G.paused then return end
    G.t = G.t + 1
    if G.shake > 0 then G.shake = G.shake - 1 end
    if G.note_t > 0 then G.note_t = G.note_t - 1 end
    -- steering, with a little inertia and banking
    local ax = (kb.btn("RIGHT") and 1 or 0) - (kb.btn("LEFT") and 1 or 0)
    local ay = (kb.btn("UP") and 1 or 0) - (kb.btn("DOWN") and 1 or 0)
    G.vx = G.vx * 0.86 + ax * 0.035
    G.vy = G.vy * 0.86 + ay * 0.03
    G.x = math.max(-6, math.min(6, G.x + G.vx))
    G.y = math.max(0.6, math.min(6, G.y + G.vy))
    G.roll = G.roll * 0.85 - ax * 0.08
    if G.speed < 0.75 then G.speed = G.speed + 0.00012 end
    if kb.btn("A") then G.speed = math.min(0.9, G.speed + 0.004) end
    G.z = G.z - G.speed
    if G.hit_flash > 0 then G.hit_flash = G.hit_flash - 1 end

    -- new rings and rocks appear far ahead
    while G.next_ring > G.z - 90 do
      G.rings[#G.rings + 1] = spawn(G.next_ring)
      G.next_ring = G.next_ring - (14 + kb.rnd(10))
    end
    while G.next_rock > G.z - 90 do
      local k = spawn(G.next_rock)
      -- after a while every third rock heads for where you are now, so no corner of the sky stays safe
      G.thrown = G.thrown + 1
      if G.t > 900 and G.thrown % 3 == 0 then k.x, k.y = G.x, G.y end
      G.rocks[#G.rocks + 1] = k
      G.next_rock = G.next_rock - math.max(6, 16 - G.t / 600) - kb.rnd(8)
    end

    -- rings: pass through the middle to score
    for i = #G.rings, 1, -1 do
      local r = G.rings[i]
      if not r.done and r.z > G.z then
        r.done = true
        local d = math.sqrt((r.x - G.x) ^ 2 + (r.y - G.y) ^ 2)
        local sx, sy = kb.d3.project(r.x, r.y, r.z)
        if d < 1.1 then
          G.streak = G.streak + 1
          G.score = G.score + 10 * math.min(G.streak, 5)
          kb.tone("square", 660 + 60 * math.min(G.streak, 8), 0.12, 0.4):play()
          if sx then burst(sx, sy, { 4, 3 }, 30) end
          if G.streak % 10 == 0 and G.shields < 3 then     -- ten rings in a row mend a shield
            G.shields = G.shields + 1
            note("SHIELD MENDED!", 80)
            kb.sweep("triangle", 520, 1560, 0.35, 0.5):play()
          elseif G.streak <= 5 then note("+" .. 10 * G.streak, 30)
          elseif G.streak % 5 == 0 then note(G.streak .. " IN A ROW!", 60) end
        else
          G.streak = 0
          G.misses = G.misses + 1
          kb.tone("triangle", 180, 0.2, 0.4):play()
        end
      end
      if r.z > G.z + 8 then table.remove(G.rings, i) end
    end
    -- rocks: touching one costs a shield
    for i = #G.rocks, 1, -1 do
      local k = G.rocks[i]
      k.spin = k.spin + 0.02
      if not k.done and math.abs(k.z - G.z) < 0.9 and (k.x - G.x) ^ 2 + (k.y - G.y) ^ 2 < 1.0 then
        k.done = true
        local sx, sy = kb.d3.project(k.x, k.y, k.z)
        if sx then burst(sx, sy, { 4, 2, 1 }, 40) end
        lose_shield()
      end
      if k.z > G.z + 8 then table.remove(G.rocks, i) end
    end
    fx:update()
  end,
  draw = function()
    kb.cls(0)
    -- distant stars, drawn first (no depth)
    for i = 0, 40 do
      local sx = (i * 53 + math.floor(G.x * -3)) % W
      local sy = (i * 29) % 90
      kb.pset(sx, sy, i % 3 == 0 and 3 or 2)
    end
    -- the camera rides behind and a little above the glider
    local jolt = G.shake > 0 and (G.shake // 2 % 2 - 0.5) * G.shake * 0.03 or 0
    kb.d3.camera(G.x * 0.85 + jolt, G.y + 1.3 - jolt, G.z + 4.5, G.x, G.y, G.z - 6)
    kb.d3.perspective(62, 0.1, 80)
    kb.d3.light(0.4, 1, 0.6, 0.25, 0.85)
    kb.d3.fog(18, 70)
    kb.d3.begin()
    -- the floor follows the glider, snapped to its tile size so the pattern does not swim
    local gz = math.floor(G.z / 8) * 8
    kb.d3.draw(ground, m_ground, { x = math.floor(G.x / 8) * 8, y = 0, z = gz - 40 })
    for _, k in ipairs(G.rocks) do
      kb.d3.draw(rock, m_rock, { x = k.x, y = k.y, z = k.z, rx = k.spin, ry = k.spin * 0.7, s = 0.7 })
    end
    for _, r in ipairs(G.rings) do
      kb.d3.draw(ring, r.done and m_ring_done or m_ring, { x = r.x, y = r.y, z = r.z, rx = math.pi / 2 })
      kb.d3.billboard(r.x, r.y, r.z, 0.5, 0.5, sheet, 0, 1)
    end
    if G.hit_flash == 0 or (G.hit_flash // 3) % 2 == 0 then
      kb.d3.draw(glider, m_glider, { x = G.x, y = G.y, z = G.z, rz = G.roll, rx = -G.vy * 2 })
    end
    fx:draw()
    -- status bar
    kb.rectfill(0, 0, W, 12, 0)
    kb.text(("%06d"):format(G.score), 4, 2, 4)
    if G.streak > 1 then kb.text("x" .. math.min(G.streak, 5), 52, 2, 3) end
    for i = 1, 3 do sheet:draw(i <= G.shields and 3 or 4, W - 10 * i - 2, 2) end
    local spd = math.floor((G.speed - 0.3) / 0.6 * 60)
    kb.rect(80, 3, 62, 6, 2)
    kb.rectfill(81, 4, math.max(0, spd), 4, 3)
    if G.note_t > 0 then
      kb.textc(G.note, W / 2 + 1, 45, 0, 2)
      kb.textc(G.note, W / 2, 44, 4, 2)
    end
    if G.t < 240 and not G.paused then kb.textc("3 SHIELDS  10 IN A ROW MENDS ONE", W / 2, 224, 4) end
    if G.paused then
      kb.rectfill(70, 100, 100, 32, 0)
      kb.rect(70, 100, 100, 32, 4)
      kb.textc("PAUSED", W / 2, 106, 4)
      kb.textc("START: GO ON", W / 2, 119, 3)
    end
  end,
})

kb.scene.add("over", {
  enter = function()
    G.new_best = G.score > best
    if G.new_best then best = G.score; kb.save("best=" .. best) end
  end,
  update = function()
    if G.again then return end
    if kb.btnp("A") or kb.btnp("START") then
      G.again = true
      kb.scene.go("play", { transition = "iris", frames = 18 })
    elseif kb.btnp("B") then kb.scene.go("title", { transition = "dither", frames = 20 }) end
  end,
  draw = function()
    kb.cls(0)
    kb.textc("GAME OVER", W / 2, 84, 4, 2)
    kb.textc("SCORE " .. G.score, W / 2, 118, 3)
    kb.textc(G.new_best and "NEW BEST!" or "BEST " .. best, W / 2, 134, G.new_best and 4 or 3)
    kb.textc("A: FLY AGAIN   B: TITLE", W / 2, 180, 3)
  end,
})

-- ---------------------------------------------------------------- start
function init()
  glider = kb.model("assets/glider.obj")
  rock = kb.model("assets/rock.obj")
  ring = kb.shape.torus(1.3, 0.16, 28, 8)
  ground = kb.shape.plane(160, 160, 20)
  sheet = kb.sheet("assets/sprites.png", 8, 8)
  music = kb.sound("assets/music.ogg")
  m_glider = kb.material({ colors = { 2, 4 }, two_sided = true })
  m_rock = kb.material({ colors = { 1, 3 }, flat = true })
  -- rings glow: a custom shade table that never goes darker than colour 3
  m_ring = kb.material({ color = 4, lut = { 3, 3, 4, 4 } })
  m_ring_done = kb.material({ color = 2, lut = { 1, 2 }, flat = true })
  m_ground = kb.material({ texture = make_floor(), steps = 2, unlit = true })
  fx = kb.particles(400)
  kb.scene.go("title")
end

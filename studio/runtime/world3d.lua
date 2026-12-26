-- Kirabako Studio: 3D maps. main.lua loads this file (require "world3d") when the game has 3D maps; the Studio
-- writes it into every game that does. A 3D map is a grid of blocks (drawn from the meshes the Studio made, one per
-- material and 16 × 16 columns), things placed on it (scenery, pickups, a goal, hazards, signs, invisible triggers),
-- the player's start, the sky, fog and light, and how the camera follows the player. One block is one unit.
--
-- A player that drives: Left / Right steer, A or Up the gas, B or Down the brake (then backwards), L or R drifts.
-- Buttons on foot: Left / Right turn (behind the player and through its eyes) or move sideways (the other cameras), Up / Down
-- walk, A jumps. Around the player: hold B and press Left / Right to turn the camera.

local W = {}
local H                 -- what main.lua gives: G, game, img, message, cue, finish, hurt, reach, log
local mats = {}         -- material index -> kb.material
local meshes = {}       -- path -> mesh (loaded once)
local M                 -- the map being played (its definition, the blocks, the things, the player, the camera)

local function mesh(path)
  if not meshes[path] then meshes[path] = kb.model(path) end
  return meshes[path]
end

local function material(i)
  local defs = H.G.materials3d or {}
  if not defs[i] then i = 1 end
  if not mats[i] then
    local d = defs[i]
    if not d then
      mats[i] = kb.material { colors = { 1, 4 } }
    else
      local t = { flat = d.flat, two_sided = d.two_sided, unlit = d.unlit, dither = d.dither, steps = d.steps, floor = d.floor, lut = d.lut }
      if d.color then t.color = d.color else t.colors = d.colors end
      if d.texture then t.texture = H.img(d.texture) end
      mats[i] = kb.material(t)
    end
  end
  return mats[i]
end

function W.setup(helpers) H = helpers end

-- ---------------------------------------------------------------- the blocks
local function solid_block(x, y, z)
  if x < 0 or z < 0 or x >= M.w or z >= M.d then return true end   -- the edges of the map are walls
  if y < 0 or y >= M.h then return false end
  local row = M.rows[y * M.d + z + 1]
  return row:byte(x + 1) ~= 46   -- "."
end

-- the shaped ground's height at a place (nil: none there). Each cell is two triangles, split from (x, z) to
-- (x + 1, z + 1), as the Studio draws it
local function ground_at(x, z)
  local gh = M.gh
  if not gh then return nil end
  local cx, cz = math.floor(x), math.floor(z)
  if cx < 0 or cz < 0 or cx >= M.w or cz >= M.d or M.cells[cz + 1]:byte(cx + 1) == 46 then return nil end
  local fx, fz = x - cx, z - cz
  local a, b = gh[cz + 1], gh[cz + 2]
  local h00, h10, h01, h11 = a[cx + 1], a[cx + 2], b[cx + 1], b[cx + 2]
  if fx >= fz then return h00 + fx * (h10 - h00) + fz * (h11 - h10) end
  return h00 + fz * (h01 - h00) + fx * (h11 - h01)
end
W.ground_at = function(x, z) return M and ground_at(x, z) end

-- does a box (a column x ± r, z ± r from height y to y + h) meet a block or a solid thing?
local function blocked(x, y, z, r, h, but)
  local e = 0.0001
  for cy = math.floor(y + e), math.floor(y + h - e) do
    for cz = math.floor(z - r + e), math.floor(z + r - e) do
      for cx = math.floor(x - r + e), math.floor(x + r - e) do
        if solid_block(cx, cy, cz) then return true end
      end
    end
  end
  for _, t in ipairs(M.things) do
    if t.solid and t.alive and t ~= but then
      local hr = 0.4 * t.s
      if math.abs(x - t.x) < r + hr and math.abs(z - t.z) < r + hr and y < t.y + t.s and y + h > t.y then return true end
    end
  end
  return false
end

-- ---------------------------------------------------------------- starting a map
function W.load(m)
  local w = m.w3
  M = { def = w, w = w.w, d = w.d, h = w.h, rows = w.blocks, things = {}, chunks = {} }
  for _, c in ipairs(w.chunks) do   -- each covers 16 × 16 columns from (x, z): its middle, for culling
    M.chunks[#M.chunks + 1] = { mesh = mesh(c.file), mat = material(c.mat), cx = c.x + 8, cz = c.z + 8 }
  end
  if w.ground then
    M.gh, M.cells = {}, w.ground_cells
    for z, row in ipairs(w.ground) do
      local r = {}
      for v in row:gmatch("%d+") do r[#r + 1] = tonumber(v) / 10 end
      M.gh[z] = r
    end
  end
  for i, t in ipairs(w.things) do
    M.things[i] = {
      index = i, name = t.name, role = t.role, value = t.value, text = t.text, spin = t.spin, solid = t.solid and t.role == "scenery",
      x = t.x, y = t.y, z = t.z, turn = t.turn, s = t.size, alive = true, hidden = t.role == "trigger", inside = false,
      mesh = t.mesh and mesh(t.mesh), mat = material(t.mat), vx = 0, vy = 0, vz = 0, timers = {},
    }
  end
  local pl = w.player
  local s = pl.size
  local p = {
    x = w.start[1], y = w.start[2], z = w.start[3], turn = w.start[4], vy = 0, on_ground = false, s = s,
    r = 0.3 * s, h = 0.9 * s, mesh = pl.mesh and mesh(pl.mesh), mat = material(pl.mat),
    speed = pl.speed, jump = math.sqrt(2 * pl.gravity * pl.jump), gravity = pl.gravity, safe_until = 0, vx = 0, vz = 0,
    drives = pl.drive, accel = pl.accel, road = pl.road and pl.road:byte(), dx = 0, dz = 0, lean = 0, drift = 0, boost = 0,
  }
  M.player = p
  M.start = { p.x, p.y, p.z, p.turn }
  M.cam_turn = p.turn
  M.light = { math.cos(w.light.up) * math.sin(w.light.turn), math.sin(w.light.up), math.cos(w.light.up) * math.cos(w.light.turn) }
  return p
end

function W.player() return M and M.player end

-- the things by name ("" or nil: every one), for scripts: each has x, y, z (cells), turn, alive, hidden
function W.things(name)
  local out = {}
  if not M then return out end
  for _, t in ipairs(M.things) do if t.alive and (not name or name == "" or t.name == name) then out[#out + 1] = t end end
  return out
end
function W.thing(name) return W.things(name)[1] end
function W.all() return M and M.things or {} end   -- (removed ones too)

-- where something with x, y, z is on the screen (nil: behind the camera)
function W.screen(t)
  if not M or not M.drawn then return nil end
  return kb.d3.project(t.x, t.y + 0.5 * (t.s or 1), t.z)
end

-- back to the start (after being hurt or falling off)
local function respawn()
  local p = M.player
  p.x, p.y, p.z, p.turn, p.vy, p.vx, p.vz = M.start[1], M.start[2], M.start[3], M.start[4], 0, 0, 0
  p.dx, p.dz, p.lean, p.drift, p.boost = 0, 0, 0, 0, 0
  M.cam_turn = p.turn
end

W.respawn = function() M.player.safe_until = kb.time() + 1 respawn() end

-- ---------------------------------------------------------------- moving
local SLOPE = 1.5        -- the steepest ground that can be walked up: blocks up for each block along
local SMALL = 0.02

-- moves the player along to (nx, nz) if nothing is in the way, up and down the ground's slopes
local function step(p, nx, nz)
  local y = p.y
  local g = ground_at(nx, nz)
  if g and g > y then
    local along = math.abs(nx - p.x) + math.abs(nz - p.z)
    if g - y > SLOPE * along + SMALL then return false end   -- too steep
    y = g
  end
  if blocked(nx, y, nz, p.r, p.h) then return false end
  if g and p.on_ground and p.vy <= 0 and y > g and y - g < 0.15 then   -- down a slope: keep the feet on it
    if not blocked(nx, g, nz, p.r, p.h) then y = g end
  end
  p.x, p.y, p.z = nx, y, nz
  return true
end

-- a thing with a speed (vx, vy, vz: blocks a second, set by events and scripts) moves until a block, the map's edge or
-- the player is in the way; one on the ground follows it; the player standing on a solid one goes with it
local function move_thing(t, p)
  if t.vx == 0 and t.vy == 0 and t.vz == 0 then return end
  local dx, dy, dz = t.vx / 60, t.vy / 60, t.vz / 60
  local r, h = 0.4 * t.s, t.s
  local nx, ny, nz = t.x + dx, t.y + dy, t.z + dz
  local g = ground_at(t.x, t.z)
  local ng = ground_at(nx, nz)
  if g and ng and t.vy == 0 and math.abs(t.y - g) < 0.12 then ny = ng end
  local rides = t.solid and p.on_ground and math.abs(p.y - (t.y + h)) < 0.05 and math.abs(p.x - t.x) < p.r + r and math.abs(p.z - t.z) < p.r + r
  -- (a box a little smaller and higher than the thing, so the floor under it is not in the way)
  local hit = t.role ~= "trigger" and blocked(nx, ny + 0.02, nz, r * 0.95, h * 0.95, t)
  if not hit and t.solid and not rides and math.abs(p.x - nx) < p.r + r and math.abs(p.z - nz) < p.r + r and p.y < ny + h and p.y + p.h > ny then hit = true end
  if hit then t.vx, t.vy, t.vz = 0, 0, 0 return end
  local oy = t.y
  t.x, t.y, t.z = nx, ny, nz
  if rides then
    if not blocked(p.x + dx, p.y + (ny - oy), p.z + dz, p.r, p.h, t) then p.x, p.y, p.z = p.x + dx, p.y + (ny - oy), p.z + dz end
  end
end

-- A next to a thing with talk events, facing it: they run, and A does not jump
local function try_talk(p)
  if not kb.btnp("A") or not p.on_ground then return false end
  local fx, fz = math.sin(p.turn), math.cos(p.turn)
  for _, t in ipairs(M.things) do
    if t.alive and H.has_event(t, "talk") then
      local dx, dz = t.x - p.x, t.z - p.z
      local l = math.sqrt(dx * dx + dz * dz)
      if l < p.r + 0.4 * t.s + 0.7 and p.y < t.y + t.s and p.y + p.h > t.y and (l < 0.01 or (dx * fx + dz * fz) / l > 0.5) then
        return true, H.thing_event(t, "talk")
      end
    end
  end
  return false
end

local function forward(a) return math.sin(a), math.cos(a) end

-- the material under a place: a letter of the ground's or the blocks' rows (nil: nothing there)
local function floor_at(x, y, z)
  local cx, cz = math.floor(x), math.floor(z)
  if cx < 0 or cz < 0 or cx >= M.w or cz >= M.d then return nil end
  local c
  if M.cells then
    c = M.cells[cz + 1]:byte(cx + 1)
    if c ~= 46 and math.abs(y - (ground_at(x, z) or -9)) < 0.3 then return c end
  end
  local cy = math.floor(y - 0.05)
  if cy < 0 or cy >= M.h then return nil end
  c = M.rows[cy * M.d + cz + 1]:byte(cx + 1)
  return c ~= 46 and c or nil
end

-- a player that drives. Its speed (dx, dz: blocks a second) has a part along the car and a part across it: the tyres
-- take the across part away, quickly when they grip and slowly in a drift. Scripts can read p.v (the speed along the
-- car) and p.offroad, and set p.boost (seconds of extra speed left).
local DRIFT_MIN = 0.6   -- seconds of drifting before letting go gives a burst of speed
local function drive(p, frozen, dt)
  local gas = not frozen and (kb.btn("A") or kb.btn("UP"))
  local brake = not frozen and (kb.btn("B") or kb.btn("DOWN"))
  local steer = frozen and 0 or (kb.btn("LEFT") and 1 or 0) - (kb.btn("RIGHT") and 1 or 0)
  local slide = not frozen and (kb.btn("L") or kb.btn("R"))
  local fx, fz = forward(p.turn)
  local v, side = p.dx * fx + p.dz * fz, p.dx * fz - p.dz * fx
  if p.on_ground then
    local under = floor_at(p.x, p.y, p.z)
    p.offroad = p.road ~= nil and under ~= p.road
    local drifting = slide and steer ~= 0 and v > p.speed * 0.4
    if drifting then
      p.drift = p.drift + dt
    else
      if p.drift >= DRIFT_MIN and not slide then
        p.boost = math.max(p.boost, 0.8)
        H.cue("turbo", function() kb.sweep("square", 220, 880, 0.2, 0.25):play() end)
      end
      if not slide then p.drift = 0 end
    end
    local rate = 2.1 * math.min(1, math.abs(v) / 3) * (drifting and 1.3 or 1)
    p.turn = p.turn + steer * rate * dt * (v < 0 and -1 or 1)
    local top = p.speed * (p.offroad and 0.45 or 1)
    if p.boost > 0 then top = p.speed * 1.3 end
    if brake and not gas then
      v = v > 0 and math.max(0, v - p.accel * 2.2 * dt) or math.max(-p.speed * 0.3, v - p.accel * 0.6 * dt)
    elseif gas and v < top then
      v = math.min(top, v + p.accel * (p.boost > 0 and 3 or 1) * dt)
    elseif not gas then
      v = math.abs(v) < 0.05 and 0 or v * (1 - 0.7 * dt)
    end
    if v > top then v = math.max(top, v - (v - top) * 4 * dt - 0.02) end
    side = side * (drifting and 0.965 or 0.82)
    if math.abs(side) < 0.01 then side = 0 end
    local nfx, nfz = forward(p.turn)
    if drifting then   -- the car turns under its own speed: some of it goes sideways
      local was_x, was_z = fx * v + fz * side, fz * v - fx * side
      p.dx, p.dz = nfx * v * 0.1 + was_x * 0.9, nfz * v * 0.1 + was_z * 0.9
      local along = p.dx * nfx + p.dz * nfz
      p.dx, p.dz = p.dx + nfx * (v - along), p.dz + nfz * (v - along)
    else
      p.dx, p.dz = nfx * v + nfz * side, nfz * v - nfx * side
    end
    local want = drifting and steer * 0.35 or steer * 0.08
    p.lean = p.lean + (want - p.lean) * 0.15
  end
  p.boost = math.max(0, p.boost - dt)
  p.v = v
  M.cam_turn = M.cam_turn + (p.turn - M.cam_turn) * 0.13   -- the camera swings round after the car
end

function W.update(frozen)
  local p = M.player
  local cam = M.def.camera
  local turn_speed, dt = 2.6 / 60, 1 / 60
  local mx, mz = 0, 0   -- the way the player walks this frame (cells a second)
  if p.drives then
    drive(p, frozen, dt)
    mx, mz = p.dx, p.dz
  elseif not frozen then
    local up, down, left, right = kb.btn("UP"), kb.btn("DOWN"), kb.btn("LEFT"), kb.btn("RIGHT")
    if cam.kind == "follow" or cam.kind == "first" then
      if left then p.turn = p.turn + turn_speed end
      if right then p.turn = p.turn - turn_speed end
      local fx, fz = forward(p.turn)
      local f = (up and 1 or 0) - (down and 1 or 0)
      mx, mz = fx * f * p.speed, fz * f * p.speed
      M.cam_turn = p.turn
    else
      if cam.kind == "orbit" and kb.btn("B") then   -- B and Left / Right turn the camera round the player
        if left then M.cam_turn = M.cam_turn + turn_speed end
        if right then M.cam_turn = M.cam_turn - turn_speed end
        left, right = false, false
      end
      -- Up walks away from the camera, Left to its left
      local fx, fz
      if cam.kind == "fixed" then
        fx, fz = p.x - cam.x, p.z - cam.z
        local l = math.sqrt(fx * fx + fz * fz)
        if l < 0.001 then fx, fz = 0, 1 else fx, fz = fx / l, fz / l end
      else
        fx, fz = forward(M.cam_turn)
      end
      local ix = (right and 1 or 0) - (left and 1 or 0)
      local iz = (up and 1 or 0) - (down and 1 or 0)
      local rx, rz = -fz, fx   -- to the right of the way the camera looks (+x is to the left of +z)
      mx, mz = fx * iz + rx * ix, fz * iz + rz * ix
      local l = math.sqrt(mx * mx + mz * mz)
      if l > 0.001 then
        mx, mz = mx / l * p.speed, mz / l * p.speed
        local want = math.atan(mx, mz)
        local d = (want - p.turn + math.pi) % (2 * math.pi) - math.pi   -- turn the short way to face where it walks
        p.turn = p.turn + math.max(-0.2, math.min(0.2, d))
      end
    end
    local talked, moved_on = try_talk(p)
    if moved_on then return end
    if talked then
      mx, mz = 0, 0
    elseif kb.btnp("A") and p.on_ground and not H.ate_a() then
      p.vy = p.jump
      H.cue("jump", function() kb.sweep("square", 300, 600, 0.1, 0.3):play() end)
    end
  end
  for _, t in ipairs(M.things) do if t.alive and not frozen then move_thing(t, p) end end
  -- across, then along, then up and down, each stopped by blocks, solid things and steep ground. vx and vz (an
  -- event's Set its speed) push the player; the push dies away on the ground
  mx, mz = mx + p.vx, mz + p.vz
  if p.on_ground then
    p.vx, p.vz = p.vx * 0.85, p.vz * 0.85
    if math.abs(p.vx) + math.abs(p.vz) < 0.05 then p.vx, p.vz = 0, 0 end
  end
  local hit = false   -- (a car bounces off what it runs into)
  if mx ~= 0 and not step(p, p.x + mx * dt, p.z) then p.vx = 0 hit = math.abs(p.dx) > 1.5 p.dx = -p.dx * 0.35 end
  if mz ~= 0 and not step(p, p.x, p.z + mz * dt) then p.vz = 0 hit = hit or math.abs(p.dz) > 1.5 p.dz = -p.dz * 0.35 end
  if hit then H.cue("bump", function() kb.tone("noise", 120, 0.08, 0.35):play() end) end
  p.vy = p.vy - p.gravity * dt
  local ny = p.y + p.vy * dt
  p.on_ground = false
  local g = ground_at(p.x, p.z)
  if g and ny <= g and p.y >= g - 0.5 and p.vy <= 0 and not blocked(p.x, g, p.z, p.r, p.h) then   -- landed on (or standing on) the ground
    p.y, p.vy, p.on_ground = g, 0, true
  elseif blocked(p.x, ny, p.z, p.r, p.h) then
    -- as far as it can go: halve the gap between where it was (free) and where it would be (blocked)
    local free, hit = p.y, ny
    for _ = 1, 10 do
      local mid = (free + hit) / 2
      if blocked(p.x, mid, p.z, p.r, p.h) then hit = mid else free = mid end
    end
    local snap = math.floor(free + 0.5)
    if math.abs(free - snap) < 0.01 and not blocked(p.x, snap, p.z, p.r, p.h) then free = snap end   -- on a block's top
    p.y = free
    if p.vy < 0 then p.on_ground = true end
    p.vy = 0
  else
    p.y = ny
  end
  if p.y < -4 then   -- off the edge of the world
    if H.hurt() then p.safe_until = kb.time() + 1 end
    respawn()
    return
  end
  -- the things the player is in
  for _, t in ipairs(M.things) do
    if t.alive then
      local reach = p.r + 0.35 * t.s
      local inside = math.abs(p.x - t.x) < reach and math.abs(p.z - t.z) < reach and p.y < t.y + t.s and p.y + p.h > t.y
      if t.role == "scenery" then inside = false end
      -- touching: in it, or against it when it is solid
      local near = p.r + 0.4 * t.s + 0.08
      local touching = inside or (math.abs(p.x - t.x) < near and math.abs(p.z - t.z) < near and p.y < t.y + t.s + 0.08 and p.y + p.h > t.y - 0.08)
      if touching and not t.touching and not frozen then
        t.touching = true
        if H.thing_event(t, "touch") then return end
      end
      t.touching = touching
      if inside and not t.inside and not frozen and t.alive then
        t.inside = true
        if t.role == "pickup" then
          t.alive = false
          H.add_score(t.value)
          H.cue("collect", function() kb.tone("triangle", 1046, 0.08, 0.3):play() end)
        elseif t.role == "goal" then
          H.finish()
          return
        elseif t.role == "hazard" then
          if H.hurt() then p.safe_until = kb.time() + 1 respawn() return end
        elseif t.role == "sign" then
          H.message(t.text, 3)
        elseif t.role == "trigger" then
          if H.reach(t.index) then return end   -- (the events moved on to another map)
        end
      end
      t.inside = inside
    end
    if t.spin then t.turn = t.turn + 0.03 end
  end
end

-- ---------------------------------------------------------------- the camera and drawing
local function clear_line(tx, ty, tz, ex, ey, ez)   -- pulls the camera in front of a wall between it and the player
  local dx, dy, dz = ex - tx, ey - ty, ez - tz
  local l = math.sqrt(dx * dx + dy * dy + dz * dz)
  local n = math.max(1, math.floor(l * 10))
  for i = 1, n do
    local f = i / n
    local x, y, z = tx + dx * f, ty + dy * f, tz + dz * f
    local g = ground_at(x, z)
    if (g and y < g + 0.1) or (y >= 0 and solid_block(math.floor(x), math.floor(y), math.floor(z)) and x >= 0 and z >= 0 and x < M.w and z < M.d) then
      f = math.max(0, (i - 2) / n)
      return tx + dx * f, ty + dy * f, tz + dz * f
    end
  end
  return ex, ey, ez
end

local function camera()
  local p, cam = M.player, M.def.camera
  local tx, ty, tz = p.x, p.y + 0.6 * p.s, p.z
  if cam.kind == "first" then
    local fx, fz = forward(p.turn)
    local ey = p.y + 0.85 * p.s
    return p.x, ey, p.z, p.x + fx, ey, p.z + fz
  elseif cam.kind == "fixed" then
    return cam.x, cam.y, cam.z, tx, ty, tz
  end
  local fx, fz = forward(M.cam_turn)
  local ex, ey, ez = tx - fx * cam.dist, ty + cam.height, tz - fz * cam.dist
  ex, ey, ez = clear_line(tx, ty, tz, ex, ey, ez)
  -- back against a wall: the camera is so near that the player would fill the screen, so it looks past them
  local dx, dy, dz = ex - tx, ey - ty, ez - tz
  M.too_near = dx * dx + dy * dy + dz * dz < (1.6 * p.s) ^ 2
  return ex, ey, ez, tx, ty, tz
end

-- the sky: the same drawing as the Studio's 3D map editor (st_world_ui.c, draw_sky)
local function sky(sk, hz, yaw, fov)
  local top, low = sk.top, sk.low
  local ground = sk.ground >= 0 and sk.ground or low
  hz = math.max(-1, math.min(240, math.floor(hz)))
  if sk.kind == "plain" or sk.kind == "stars" then
    kb.cls(top)
  else
    for k = 0, 16 do   -- 17 bands from the top colour to the horizon's
      local y0, y1 = math.ceil(k * hz / 17), math.ceil((k + 1) * hz / 17)
      if y1 > y0 then
        kb.fillp(kb.dither(k), low)
        kb.rectfill(0, y0, 240, y1 - y0, top)
      end
    end
    kb.fillp()
  end
  -- the sky turns with the camera: `round` pixels are all the way round, so it meets itself
  local round = math.floor(2 * math.pi * 240 / fov)
  local shift = math.floor(yaw * 240 / fov)
  if sk.kind == "stars" then
    for i = 0, 59 do
      local sx = (i * 97 + (i * i) % 53 * 7 + i * round // 60 + shift) % round
      local sy = (i * 61 + i * i * 3) % 1000 * hz // 1000
      if sx < 240 and sy < hz then kb.pset(sx, sy, low) end
    end
  end
  if sk.kind == "hills" then
    kb.fillp(kb.dither(8), low)
    for x = 0, 239 do
      local u = (x + shift) * 2 * math.pi / round
      local hh = 7 + math.floor(5 * math.sin(u * 10) + 3 * math.sin(u * 26))
      kb.rectfill(x, hz - hh, 1, hh, ground)
    end
    kb.fillp()
  end
  if hz < 240 then kb.rectfill(0, math.max(0, hz), 240, 240 - math.max(0, hz), ground) end
end

-- clouds: each three rounded lumps on a flat, shaded bottom, drifting round the sky
local function clouds(sk, hz, yaw, fov)
  local n = (sk.clouds or 0) * 5
  if n == 0 then return end
  hz = math.max(-1, math.min(240, math.floor(hz)))
  local round = math.floor(2 * math.pi * 240 / fov)
  local shift = math.floor(yaw * 240 / fov) + math.floor(kb.time() * sk.cloud_speed / 10)
  for i = 0, n - 1 do
    local u = (i * round // n + i * i * 37 % 60 + shift) % round - 40
    local base, r = hz - 26 - i * 47 % 80, 8 + i * 5 % 6
    if u < 280 and base > 0 then
      for k = 0, 2 do
        local cx = u + (k - 1) * (r + 2)
        local rr = k == 1 and r or k == 0 and r * 2 // 3 or r * 3 // 4
        for yy = 0, rr - 1 do
          local half = math.floor(math.sqrt(rr * rr - yy * yy))
          kb.rectfill(cx - half, base - yy, 2 * half + 1, 1, sk.cloud)
        end
      end
      kb.fillp(kb.dither(8), sk.low)
      kb.rectfill(u - 2 * r, base - 1, 4 * r, 2, sk.cloud)
      kb.fillp()
    end
  end
end

function W.draw()
  local p, w = M.player, M.def
  local ex, ey, ez, tx, ty, tz = camera()
  local fov = w.camera.fov
  kb.d3.perspective(fov, 0.05, math.max(40, (w.fog[2] > 0 and w.fog[2] or 60) + 10))
  kb.d3.camera(ex, ey, ez, tx, ty, tz)
  -- the horizon: far along the way the camera looks, at its height
  local fx, fz = tx - ex, tz - ez
  local l = math.sqrt(fx * fx + fz * fz)
  if l < 0.001 then fx, fz, l = 0, 1, 1 end
  fx, fz = fx / l, fz / l
  local _, hz = kb.d3.project(ex + fx * 1000, ey, ez + fz * 1000)
  if not hz then hz = (ty > ey) and 240 or -1 end
  local yaw = math.atan(fx, fz)
  sky(w.sky, hz, -yaw, fov * math.pi / 180)
  if w.sky.sun then   -- the sun (a moon at night), where the light comes from
    local sx, sy = kb.d3.project(ex + M.light[1] * 1000, ey + M.light[2] * 1000, ez + M.light[3] * 1000)
    if sx and sy < hz then
      kb.circfill(math.floor(sx), math.floor(sy), w.sky.kind == "stars" and 5 or 7, 4)
      if w.sky.kind == "stars" then kb.circfill(math.floor(sx) + 2, math.floor(sy) - 1, 4, w.sky.top) end
    end
  end
  clouds(w.sky, hz, -yaw, fov * math.pi / 180)
  local amb = w.light.ambient
  kb.d3.light(M.light[1], M.light[2], M.light[3], amb, 1 - amb)
  if w.fog[2] > 0 then kb.d3.fog(w.fog[1], w.fog[2]) else kb.d3.fog() end
  kb.d3.begin()
  -- what is behind the camera, or past the fog's end, is not drawn (a chunk is up to 12 blocks from its middle)
  local far = w.fog[2] > 0 and w.fog[2] or 1e9
  local function seen(x, z, radius)
    local dx, dz = x - ex, z - ez
    if dx * fx + dz * fz < -radius then return false end
    return dx * dx + dz * dz < (far + radius) * (far + radius)
  end
  for _, c in ipairs(M.chunks) do if seen(c.cx, c.cz, 12) then kb.d3.draw(c.mesh, c.mat) end end
  for _, t in ipairs(M.things) do
    if t.alive and not t.hidden and t.mesh and seen(t.x, t.z, t.s + 1) then
      kb.d3.draw(t.mesh, t.mat, { x = t.x, y = t.y, z = t.z, ry = t.turn, s = t.s })
    end
  end
  if w.camera.kind ~= "first" and p.mesh and not (M.too_near and w.camera.kind ~= "fixed") then
    local blink = p.safe_until > kb.time() and H.blinks()   -- just hurt: it blinks
    if not blink then kb.d3.draw(p.mesh, p.mat, { x = p.x, y = p.y, z = p.z, ry = p.turn + p.lean, s = p.s }) end
  end
end

-- (after a draw the camera is set, so W.screen can tell where things are)
local draw = W.draw
function W.draw() draw() M.drawn = true end

function W.debug_line()
  local p = M.player
  return string.format("x %.1f y %.1f z %.1f", p.x, p.y, p.z)
end

return W

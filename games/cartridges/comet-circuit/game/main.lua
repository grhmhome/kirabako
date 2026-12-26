-- Comet Circuit — a 3D kart racer, the showcase cartridge.
-- Six karts on a 1.4 km hilly circuit with banked corners, drifting with mini-boosts, boost pads, rivals that
-- follow a racing line, a time trial against your own ghost, and a two-pass renderer: far mountains, clouds and
-- sun first (no fog, long range), then the track in chunks with fog, trees as billboards and screen particles.
-- All of it is Lua on top of kb.d3; the meshes are built at start-up from the track spline.

local track = require("track")
local K = require("kart")
local W, H = kb.W, kb.H

local LAPS = 3
local FAR = 190
local GHOST_EVERY = 4
local NAMES = { "YOU", "PIP", "NOVA", "BOLT", "MIKA", "JUNO" }
local SKILL = { 1.0, 0.975, 0.962, 0.95, 0.938, 0.925 }
local PLACES = { "1st", "2nd", "3rd", "4th", "5th", "6th" }

-- assets
local sheet, music, kart_mesh, kart_dark, m_dark, mount_far, mount_near, start_mesh, gantry_mesh
local m_road, m_grass, m_fence, m_far, m_near, m_check, m_ghost
local pads = {}           -- { mesh, s, d }
local m_pad = {}
local kart_mats = {}
local cloud_img, sun_img
local fx
local snd = {}
local clouds = {}

-- records
local rec = { total = 0, lap = 0, gp = 0, low = 0, ghost = nil }   -- low: the LOW detail setting

-- the race in progress (also the attract-mode race behind the title)
local R
local show_perf = false

-- ---------------------------------------------------------------- helpers
local function fmt_time(frames)
  if not frames or frames <= 0 then return "-:--.--" end
  local cs = frames * 100 // 60
  return ("%d:%02d.%02d"):format(cs // 6000, (cs // 100) % 60, cs % 100)
end

local function otext(s, x, y, c, scale)
  kb.text(s, x + 1, y + 1, 0, scale)
  return kb.text(s, x, y, c, scale)
end
local function otextc(s, cx, y, c, scale)
  kb.textc(s, cx + 1, y + 1, 0, scale)
  kb.textc(s, cx, y, c, scale)
end

-- a rectangle covering `cover` sixteenths of its pixels with colour c (ordered dither)
local function shade_rect(x, y, w, h, c, cover)
  if cover <= 0 then return end
  kb.fillp(kb.dither(16 - math.min(16, cover)))
  kb.rectfill(x, y, w, h, c)
  kb.fillp()
end

-- ---------------------------------------------------------------- records (binary save via string.pack)
local function load_records()
  local d = kb.load()
  if not d or #d < 18 or d:sub(1, 4) ~= "CCS1" then return end
  local total, lap, gp, low, n, pos = string.unpack("<I4I4I1I1I4", d, 5)
  if #d < pos - 1 + n * 12 then return end
  rec.total, rec.lap, rec.gp, rec.low = total, lap, gp, low
  if n > 0 then
    local g = {}
    for i = 1, n do
      local s, dd, a
      s, dd, a, pos = string.unpack("<fff", d, pos)
      g[i] = { s, dd, a }
    end
    rec.ghost = g
  end
end

local function save_records()
  local parts = { "CCS1", string.pack("<I4I4I1I1I4", rec.total, rec.lap, rec.gp, rec.low, rec.ghost and #rec.ghost or 0) }
  if rec.ghost then
    for _, g in ipairs(rec.ghost) do parts[#parts + 1] = string.pack("<fff", g[1], g[2], g[3]) end
  end
  kb.save(table.concat(parts))
end

-- ---------------------------------------------------------------- building the world
-- an axis-aligned box in a local frame (origin o, unit vectors r, u, f), into vertex / triangle lists
local function add_box(v, t, o, r, u, f, x0, y0, z0, x1, y1, z1, uv)
  local b = #v
  local function P(x, y, z, tu, tv)
    v[#v + 1] = { o[1] + r[1] * x + u[1] * y + f[1] * z, o[2] + r[2] * x + u[2] * y + f[2] * z,
                  o[3] + r[3] * x + u[3] * y + f[3] * z, tu, tv }
  end
  uv = uv or 1
  -- six faces, four corners each (so every face gets its own texture coordinates)
  local faces = {
    { { x0, y0, z1 }, { x1, y0, z1 }, { x1, y1, z1 }, { x0, y1, z1 } },
    { { x1, y0, z0 }, { x0, y0, z0 }, { x0, y1, z0 }, { x1, y1, z0 } },
    { { x0, y1, z1 }, { x1, y1, z1 }, { x1, y1, z0 }, { x0, y1, z0 } },
    { { x0, y0, z0 }, { x1, y0, z0 }, { x1, y0, z1 }, { x0, y0, z1 } },
    { { x1, y0, z1 }, { x1, y0, z0 }, { x1, y1, z0 }, { x1, y1, z1 } },
    { { x0, y0, z0 }, { x0, y0, z1 }, { x0, y1, z1 }, { x0, y1, z0 } },
  }
  for _, fc in ipairs(faces) do
    local q = #v
    local w = math.abs(fc[2][1] - fc[1][1]) + math.abs(fc[2][3] - fc[1][3])
    local h = math.abs(fc[3][2] - fc[2][2]) + math.abs(fc[3][3] - fc[2][3])
    P(fc[1][1], fc[1][2], fc[1][3], 0, h * uv)
    P(fc[2][1], fc[2][2], fc[2][3], w * uv, h * uv)
    P(fc[3][1], fc[3][2], fc[3][3], w * uv, 0)
    P(fc[4][1], fc[4][2], fc[4][3], 0, 0)
    t[#t + 1] = { q + 1, q + 2, q + 3 }
    t[#t + 1] = { q + 1, q + 3, q + 4 }
  end
  return b
end

local function frame_at(s)
  local x, y, z = track.at(s, 0)
  local tx, tz = track.dir(s)
  return { x, y, z }, { -tz, 0, tx }, { 0, 1, 0 }, { tx, 0, tz }
end

local function build_start()
  -- chequered line across the road at s = 0, and a gantry with a chequered banner
  local v, t = {}, {}
  local o, r, u, f = frame_at(0)
  local hw = track.HALF + track.CURB
  for _, p in ipairs({ { -hw, -1 }, { hw, -1 }, { hw, 1 }, { -hw, 1 } }) do
    v[#v + 1] = { o[1] + r[1] * p[1] + f[1] * p[2], o[2] + 0.04, o[3] + r[3] * p[1] + f[3] * p[2], (p[1] + hw) / 2, (p[2] + 1) / 2 }
  end
  t[1] = { 1, 2, 3 }; t[2] = { 1, 3, 4 }
  start_mesh = kb.new_mesh(v, t)
  local gv, gt = {}, {}
  add_box(gv, gt, o, r, u, f, -hw - 1.0, 0, -0.3, -hw - 0.4, 5.4, 0.3, 0.5)
  add_box(gv, gt, o, r, u, f, hw + 0.4, 0, -0.3, hw + 1.0, 5.4, 0.3, 0.5)
  add_box(gv, gt, o, r, u, f, -hw - 1.0, 4.2, -0.25, hw + 1.0, 5.4, 0.25, 0.5)
  gantry_mesh = kb.new_mesh(gv, gt)
end

local function build_pads(tex_a, tex_b)
  for _, b in ipairs(track.boosts) do
    local v = {}
    for _, p in ipairs({ { -1.4, -2.5 }, { 1.4, -2.5 }, { 1.4, 2.5 }, { -1.4, 2.5 } }) do
      local x, y, z = track.at(b.s + p[2], b.d + p[1])
      v[#v + 1] = { x, y + 0.05, z, (p[1] + 1.4) / 2.8, (2.5 - p[2]) / 5 }
    end
    pads[#pads + 1] = { mesh = kb.new_mesh(v, { { 1, 2, 3 }, { 1, 3, 4 } }), s = b.s, d = b.d }
  end
  m_pad[1] = kb.material({ texture = tex_a, unlit = true, two_sided = true })
  m_pad[2] = kb.material({ texture = tex_b, unlit = true, two_sided = true })
end

-- a deterministic hash for the scenery shapes (does not touch the game's random numbers)
local function hash(n) return ((n * 1103515245 + 12345) % 2147483648) / 2147483648 end

-- a jagged ring of mountains around the camera; peaks lean inwards so their faces catch the light
local function mountain_ring(radius, segs, hmin, hmax, seed)
  local v, t = {}, {}
  local n = segs * 2
  for j = 0, n - 1 do
    local ang = j / n * 2 * math.pi
    local peak = j % 2 == 0
    local h = peak and (hmin + (hmax - hmin) * hash(seed + j)) or (hmin * 0.35 + hmin * 0.4 * hash(seed + j * 7))
    local rt = radius * (peak and 0.93 or 0.98)
    local c, s = math.cos(ang), math.sin(ang)
    v[#v + 1] = { c * radius, -12, s * radius }    -- the foot sits just below the horizon
    v[#v + 1] = { c * rt, h, s * rt }
  end
  for j = 0, n - 1 do
    local a, b = j * 2 + 1, ((j + 1) % n) * 2 + 1
    t[#t + 1] = { a, b, a + 1 }
    t[#t + 1] = { a + 1, b, b + 1 }
  end
  return kb.new_mesh(v, t)
end

local function make_textures()
  local function img(w, h, f)
    local im = kb.new_image(w, h)
    kb.target(im)
    kb.cls(-1)
    f()
    kb.target()
    return im
  end
  cloud_img = img(48, 20, function()
    kb.circfill(14, 12, 7, 4); kb.circfill(25, 9, 9, 4); kb.circfill(36, 12, 7, 4)
    kb.rectfill(8, 13, 34, 6, 4)
    kb.fillp(kb.dither(8)); kb.rectfill(6, 16, 38, 4, 3); kb.fillp()
  end)
  sun_img = img(32, 32, function()
    kb.fillp(kb.dither(10)); kb.circfill(15, 15, 15, 4); kb.fillp()
    kb.circfill(15, 15, 10, 4)
  end)
  local function chev(shift)
    return img(16, 16, function()
      kb.cls(3)
      for k = 0, 1 do
        local y0 = (k * 8 + shift) % 16
        for i = 0, 5 do
          kb.rectfill(2 + i, (y0 + i) % 16, 2, 2, 4)
          kb.rectfill(12 - i, (y0 + i) % 16, 2, 2, 4)
        end
      end
    end)
  end
  return chev(0), chev(8)
end

-- ---------------------------------------------------------------- races
local function grid_slot(i)
  local row, col = (i - 1) // 2, (i - 1) % 2
  return -5 - row * 5 - col * 1.5, col == 0 and -2.2 or 2.2
end

-- mode: "gp" (you against five rivals), "tt" (you alone, and your ghost), "demo" (six rivals, behind the title)
local function new_race(mode)
  R = { mode = mode, karts = {}, t = mode == "demo" and 0 or -200, finished = 0, msg = nil, msg_t = 0,
        rec = {}, cam = {}, cam_mode = 1, cam_t = 0, paused = false, pause_sel = 1, rocket = false }
  if mode == "tt" then
    local s, d = grid_slot(1)
    R.player = K.new(NAMES[1], s, 0, 1.0)
    R.player.mat = kart_mats[1]
    R.karts[1] = R.player
    R.ghost = rec.ghost
  else
    -- in a Grand Prix you start fourth on the grid
    local order = mode == "gp" and { 2, 3, 4, 1, 5, 6 } or { 2, 3, 4, 5, 6, 1 }
    for slot, who in ipairs(order) do
      local s, d = grid_slot(slot)
      local k = K.new(NAMES[who], s, d, SKILL[who])
      k.mat = kart_mats[who]
      k.lane = ({ -0.9, 0.9, -0.3, 0.3, 0.6, -0.6 })[slot]
      if mode == "gp" and who == 1 then R.player = k; k.skill = 1.0 else k.ai = true end
      if mode == "demo" then k.ai = true; k.skill = 0.92 + who * 0.012 end
      R.karts[#R.karts + 1] = k
    end
  end
  for _, k in ipairs(R.karts) do k.lap = 0; k.lap_start = 0 end
end

local function say(text, frames)
  R.msg, R.msg_t = text, frames or 90
end

local function player_input()
  local steer = (kb.btn("RIGHT") and 1 or 0) - (kb.btn("LEFT") and 1 or 0)
  return { throttle = (kb.btn("A") or kb.btn("UP")) and 1 or 0, brake = kb.btn("B") or kb.btn("DOWN"), steer = steer,
           drift = kb.btn("R") or kb.btn("L") or kb.btn("C") }
end

local function burst_at(x, y, z, n, colors, speed)
  local sx, sy = kb.d3.project(x, y, z)
  if sx then fx:emit(sx, sy, n, { colors = colors, speed_min = 0.2, speed_max = speed or 1.2, life_min = 8, life_max = 18, gravity = 0.04 }) end
end

local function rank()
  local order = {}
  for i, k in ipairs(R.karts) do order[i] = k end
  table.sort(order, function(p, q)
    if p.finished ~= q.finished then return p.finished end
    if p.finished then return p.finish_t < q.finish_t end
    if p.s ~= q.s then return p.s > q.s end
    return p.name < q.name
  end)
  for i, k in ipairs(order) do k.place = i end
  R.order = order
end

local function engine_sound(k)
  if kb.frame() % 5 ~= 0 then return end
  local b = math.max(0, math.min(#snd.engine - 1, math.floor(math.abs(k.v) / K.VMAX * (#snd.engine - 1) + 0.5)))
  snd.engine[b + 1]:play(k.boost > 0 and 0.5 or 0.32)
end

local function update_race()
  if kb.btnp("SELECT") then show_perf = not show_perf end
  local P = R.player
  if R.t < 0 then
    -- countdown: 3, 2, 1 every 60 ticks; press A on "GO" (not before) for a rocket start
    if R.t % 60 == 0 and R.t >= -180 then (R.t == 0 and snd.go or snd.beep):play(0.6) end
    if P and kb.btnp("A") then R.rocket = R.t >= -14 end
  end
  R.t = R.t + 1
  if R.t == 0 then
    if P and R.rocket then P.boost = 60; snd.boost:play(0.6); say("ROCKET START!", 60) end
    if R.mode ~= "demo" then kb.music(music, 0.4); kb.log(("%s race started at frame %d"):format(R.mode, kb.frame())) end
  end
  local racing = R.t > 0
  local still = { throttle = 0, brake = false, steer = 0, drift = false }
  for _, k in ipairs(R.karts) do
    local input
    if not racing then input = still
    elseif k == P and not k.finished then input = player_input()
    else input = K.ai(k, (P and not P.finished) and track.delta(P.s, k.s) or nil) end
    local had_boost, had_charge = k.boost, k.charge
    K.step(k, input)
    -- boost pads
    for _, pd in ipairs(pads) do
      local ds = track.delta(pd.s, k.s)
      if ds > -2.5 and ds < 2.5 and math.abs(k.d - pd.d) < 1.6 and k.boost < 50 then
        k.boost = 75
        if k == P then snd.pad:play(0.6) end
      end
    end
    if k == P then
      if k.boost > 0 and had_boost == 0 and had_charge > 45 then snd.boost:play(0.5) end
      if k.charge == 46 or k.charge == 101 then snd.charged:play(0.3) end
      if k.bump == 11 then snd.bump:play(0.4) end
    end
    -- laps and the finish
    if racing and not k.finished then
      local lap = math.floor(k.s / track.L) + 1
      if lap > k.lap then
        if k.lap >= 1 then
          local t = R.t - k.lap_start
          k.laps[#k.laps + 1] = t
          k.lap_start = R.t
          if k == P then
            if lap == LAPS then say("FINAL LAP", 90) else say("LAP " .. (lap - 1) .. "  " .. fmt_time(t), 90) end
            snd.lap:play(0.5)
          end
        end
        k.lap = lap
        if lap > LAPS and R.mode ~= "demo" then
          k.finished = true
          k.finish_t = R.t
          R.finished = R.finished + 1
          k.result = R.finished
        end
      end
    end
  end
  K.collide(R.karts)
  rank()
  if P then engine_sound(P) end
  -- the ghost recording (time trial)
  if R.mode == "tt" and racing and not P.finished and R.t % GHOST_EVERY == 0 then
    R.rec[#R.rec + 1] = { P.s, P.d, P.a }
  end
  -- effects (screen-space particles at projected points; uses the camera from the last frame)
  for _, k in ipairs(R.karts) do
    local x, y, z, yaw, bank, fxd, fzd = K.pose(k)
    if k.drift ~= 0 and kb.frame() % 2 == 0 then
      local col = k.charge > 100 and { 4 } or (k.charge > 45 and { 4, 3 } or { 2, 1 })
      for side = -1, 1, 2 do
        burst_at(x - fxd * 0.7 - fzd * 0.6 * side, y + 0.1, z - fzd * 0.7 + fxd * 0.6 * side, 1, col, 1.0)
      end
    end
    if k.off and math.abs(k.v) > 0.15 and kb.frame() % 4 == 0 then burst_at(x - fxd, y + 0.2, z - fzd, 2, { 2, 1 }, 0.6) end
    if k.boost > 0 and kb.frame() % 2 == 0 then burst_at(x - fxd * 1.1, y + 0.35, z - fzd * 1.1, 2, { 4, 3, 2 }, 1.4) end
  end
  fx:update()
  if R.msg_t > 0 then R.msg_t = R.msg_t - 1 end
end

-- ---------------------------------------------------------------- cameras
local function chase_cam(k, snap)
  local c = R.cam
  local x, y, z, yaw, bank, fxd, fzd = K.pose(k)
  -- follow the kart's heading, but only partly while drifting, and smoothly
  local tx, tz = track.dir(k.s)
  local hx, hz = tx + (fxd - tx) * 0.6, tz + (fzd - tz) * 0.6
  if snap or not c.fx then c.fx, c.fz, c.y = hx, hz, y end
  c.fx, c.fz = c.fx + (hx - c.fx) * 0.15, c.fz + (hz - c.fz) * 0.15
  local l = math.sqrt(c.fx * c.fx + c.fz * c.fz)
  c.fx, c.fz = c.fx / l, c.fz / l
  c.y = c.y + (y - c.y) * 0.25
  local back = 4.6 + math.max(0, k.v) * 1.5
  c.ex, c.ey, c.ez = x - c.fx * back, c.y + 2.0, z - c.fz * back
  c.tx, c.ty, c.tz = x + c.fx * 3, c.y + 0.7, z + c.fz * 3
  c.fov = 58 + math.max(0, k.v) * 10 + (k.boost > 0 and 6 or 0)
  if k.bump > 6 then c.ey = c.ey + (k.bump % 2) * 0.12 end
end

-- the title's cameras: chase the leader, watch from the trackside, or hover high behind
local function demo_cam()
  local c = R.cam
  local lead = R.order[1]
  R.cam_t = R.cam_t - 1
  if R.cam_t <= 0 then
    R.cam_mode = R.cam_mode % 3 + 1
    R.cam_t = 360
    R.side_s = lead.s + 45
    R.side_d = (R.cam_mode == 2 and hash(kb.frame()) < 0.5) and -9 or 9
    c.fx = nil
  end
  if R.cam_mode == 1 then
    chase_cam(lead)
  elseif R.cam_mode == 2 then
    if track.delta(R.side_s, lead.s) > 18 then R.side_s = lead.s + 50 end
    local x, y, z = track.surface(R.side_s, R.side_d)
    local kx, ky, kz = K.pose(lead)
    c.ex, c.ey, c.ez = x, y + 2.2, z
    c.tx, c.ty, c.tz = kx, ky + 0.6, kz
    c.fov = 40
  else
    chase_cam(lead)
    local kx, ky, kz = K.pose(lead)
    c.ex, c.ey, c.ez = kx - c.fx * 16, c.ey + 9, kz - c.fz * 16
    c.tx, c.ty, c.tz = kx + c.fx * 6, ky, kz + c.fz * 6
    c.fov = 55
  end
end

-- ---------------------------------------------------------------- drawing the world
local chunk_list = {}

local function draw_world()
  local c = R.cam
  if not c.tx then kb.cls(3); return end   -- no camera yet (cannot happen once a frame has been updated)
  local low = rec.low == 1
  local far = low and 130 or FAR
  local vx, vz = c.tx - c.ex, c.tz - c.ez
  local vl = math.sqrt(vx * vx + vz * vz)
  vx, vz = vx / vl, vz / vl
  -- pass 1: sky, sun, clouds and mountains, far away and unfogged
  kb.cls(3)
  kb.d3.camera(c.ex, c.ey, c.ez, c.tx, c.ty, c.tz)
  kb.d3.perspective(c.fov, 1, 2600)
  kb.d3.light(0.5, 0.8, -0.4, 0.3, 0.8)
  kb.d3.fog()
  kb.d3.begin()
  local _, hy = kb.d3.project(c.ex + vx * 2000, c.ey, c.ez + vz * 2000)
  hy = hy and math.floor(hy) or H // 2
  for b = 0, 3 do shade_rect(0, hy - 36 + b * 9, W, 9, 4, 2 + b * 3) end
  -- distant fields below the horizon: a flat 2D fill (much cheaper than a ground polygon that would be
  -- almost entirely hidden by the track and its embankments)
  if hy < H then
    kb.rectfill(0, hy, W, H - hy, 1)
    shade_rect(0, hy, W, H - hy, 2, 6)
  end
  kb.d3.billboard(c.ex - 1500, c.ey + 520, c.ez + 900, 160, 160, sun_img)
  if not low then
    for _, cl in ipairs(clouds) do
      kb.d3.billboard(c.ex + cl.x, c.ey + cl.y, c.ez + cl.z, cl.w, cl.w * 0.42, cloud_img)
    end
  end
  kb.d3.draw(mount_near, m_near, { x = c.ex, y = track.ground, z = c.ez })
  if not low then kb.d3.draw(mount_far, m_far, { x = c.ex, y = track.ground, z = c.ez, ry = 0.3 }) end
  -- pass 2: the circuit
  kb.d3.perspective(c.fov, 0.3, far)
  kb.d3.light(0.35, 1, 0.45, 0.45, 0.65)
  kb.d3.fog(70, 330)
  kb.d3.begin()
  -- karts first: they are near, so the track behind them is rejected by the depth buffer
  local P = R.player
  for _, k in ipairs(R.karts) do
    local x, y, z, yaw, bank = K.pose(k)
    local dx, dz = x - c.ex, z - c.ez
    if dx * dx + dz * dz < far * far and dx * vx + dz * vz > -3 then
      local skid = k.drift * 0.3
      local tf = { x = x, y = y + (k.bump > 0 and (k.bump % 3) * 0.04 or 0), z = z, ry = yaw - skid,
                   rx = math.atan(track.slope(k.s)) * math.cos(k.a), rz = bank * math.cos(k.a) }
      kb.d3.draw(kart_mesh, k.mat, tf)
      kb.d3.draw(kart_dark, m_dark, tf)
    end
  end
  if R.ghost and P and R.t > 0 and kb.frame() % 2 == 0 then
    local f = R.t / GHOST_EVERY + 1
    local i = math.floor(f)
    local g1, g2 = R.ghost[i], R.ghost[i + 1]
    if g1 and g2 then
      local u = f - i
      local gk = { s = g1[1] + (g2[1] - g1[1]) * u, d = g1[2] + (g2[2] - g1[2]) * u, a = g1[3] + (g2[3] - g1[3]) * u }
      local x, y, z, yaw, bank = K.pose(gk)
      kb.d3.draw(kart_mesh, m_ghost, { x = x, y = y, z = z, ry = yaw, rz = bank })
    end
  end
  -- track chunks in range and in front, nearest first
  local n = 0
  for _, ch in ipairs(track.chunks) do
    local dx, dz = ch.cx - c.ex, ch.cz - c.ez
    local d2 = dx * dx + dz * dz
    if d2 < (far + 40) ^ 2 and dx * vx + dz * vz > -45 then
      n = n + 1
      chunk_list[n] = ch
      ch.d2 = d2
    end
  end
  for i = n + 1, #chunk_list do chunk_list[i] = nil end
  table.sort(chunk_list, function(p, q) return p.d2 < q.d2 end)
  for _, ch in ipairs(chunk_list) do kb.d3.draw(ch.road, m_road) end
  for _, pd in ipairs(pads) do kb.d3.draw(pd.mesh, m_pad[(kb.frame() // 4) % 2 + 1]) end
  kb.d3.draw(start_mesh, m_check)
  kb.d3.draw(gantry_mesh, m_check)
  for _, ch in ipairs(chunk_list) do
    kb.d3.draw(ch.grass, m_grass)
    if ch.d2 < (low and 3600 or 12100) then kb.d3.draw(ch.fence, m_fence) end   -- thin, far barriers are left out
  end
  -- trees and signs
  for _, p in ipairs(track.props) do
    local dx, dz = p.x - c.ex, p.z - c.ez
    if dx * dx + dz * dz < far * far and dx * vx + dz * vz > 0 then
      kb.d3.billboard(p.x, p.y, p.z, p.size, p.size, sheet, p.kind, 1, true)
    end
  end
  -- balloons over the start
  for i = 0, 3 do
    local bx, by, bz = track.at(-6 + i * 4, (i % 2 == 0) and -16 or 16)
    kb.d3.billboard(bx, by + 9 + math.sin(kb.frame() * 0.03 + i) * 0.6, bz, 3, 3, sheet, 7, 1, true)
  end
  fx:draw()
end

-- ---------------------------------------------------------------- the HUD
local function draw_minimap(x, y)
  shade_rect(x - 2, y - 2, 60, 60, 0, 8)
  track.map_img:draw(x, y)
  local sx, sy = track.map_xy(track.at(0, 0))
  kb.pset(x + sx, y + sy, 4)
  for _, k in ipairs(R.karts) do
    if k ~= R.player then
      local wx, _, wz = track.at(k.s, k.d)
      local mx, my = track.map_xy(wx, wz)
      kb.circfill(x + mx, y + my, 1, 2)
    end
  end
  if R.player then
    local wx, _, wz = track.at(R.player.s, R.player.d)
    local mx, my = track.map_xy(wx, wz)
    kb.circfill(x + mx, y + my, 2, (kb.frame() // 8) % 2 == 0 and 4 or 0)
  end
end

local function draw_hud()
  local P = R.player
  local t = math.max(0, R.t)
  -- position (Grand Prix) or best time (time trial)
  if R.mode == "gp" then
    otext(PLACES[P.place], 6, 6, 4, 3)
    otext("/6", 6 + kb.textwidth(PLACES[P.place], 3) + 2, 18, 3)
  else
    otext("BEST " .. fmt_time(rec.total), 6, 6, 3)
    otext("LAP  " .. fmt_time(rec.lap), 6, 16, 3)
  end
  local lap = math.max(1, math.min(LAPS, P.lap))
  local lt = P.finished and P.finish_t or t
  otext(("LAP %d/%d"):format(lap, LAPS), W - 64, 6, 4)
  otext(fmt_time(lt), W - 64, 16, 4)
  if #P.laps > 0 and not P.finished then otext(fmt_time(P.laps[#P.laps]), W - 64, 26, 2) end
  -- speed and drift charge
  local seg = math.floor(math.max(0, P.v) / (K.VMAX * 1.35) * 12 + 0.5)
  shade_rect(4, H - 22, 66, 18, 0, 8)
  for i = 0, 11 do
    local h = 3 + i // 2
    kb.rectfill(8 + i * 5, H - 8 - h, 4, h, i < seg and (P.boost > 0 and 4 or 3) or 1)
  end
  local kmh = tostring(math.floor(math.max(0, P.v) * 60 * 3.6 * 0.5))
  otext(kmh, 36 - kb.textwidth(kmh, 2), H - 40, 4, 2)
  otext("km/h", 38, H - 33, 3)
  if P.charge > 0 then
    local cc = P.charge > 100 and 4 or (P.charge > 45 and 3 or 2)
    kb.rect(8, H - 50, 50, 6, 0)
    kb.rectfill(9, H - 49, math.min(48, P.charge * 48 // 150), 4, cc)
  end
  draw_minimap(W - 60, H - 60)
  -- countdown and messages
  if R.t < 0 then
    local n = (-R.t + 59) // 60
    if n <= 3 then otextc(tostring(n), W / 2, 70, 4, 6) end
    kb.rectfill(8, 38, W - 16, 26, 0)
    kb.textc("A drive  B brake  R + turn: drift", W / 2, 42, 4)
    kb.textc("Press A just before GO: rocket start", W / 2, 53, 3)
  elseif R.t < 50 then
    otextc("GO!", W / 2, 70, 4, 6)
  end
  if R.msg_t > 0 and R.t >= 50 and not P.finished then otextc(R.msg, W / 2, 60, 4, 2) end
  if P.off and R.t > 0 then otextc("OFF ROAD", W / 2, 84, 4) end
  if P.finished then otextc("FINISH!", W / 2, 76, 4, 4) end
end

-- SELECT: frame rate and what the track pass drew (triangles drawn / culled, pixels written)
local function draw_perf()
  local st = kb.d3.stats()
  local p = kb.perf()
  kb.rectfill(0, 36, 118, 32, 0)
  kb.text(("%2d fps %5.2f ms"):format(math.floor(p.fps + 0.5), p.avg_ms), 3, 39, 4)
  kb.text(("tris %d/%d"):format(st.triangles, st.culled), 3, 49, 3)
  kb.text(("px %d  %s"):format(st.pixels, rec.low == 1 and "LOW" or "HIGH"), 3, 59, 3)
end

-- ---------------------------------------------------------------- scenes
local menu = { sel = 1 }
local function menu_items() return { "GRAND PRIX", "TIME TRIAL", rec.low == 1 and "DETAIL: LOW" or "DETAIL: HIGH" } end

kb.scene.add("title", {
  enter = function()
    new_race("demo")
    rank()
    fx:clear()
    R.cam_t = 0
    demo_cam()                -- the camera is ready before the first draw
    kb.music(music, 0.4)
  end,
  update = function()
    update_race()
    demo_cam()
    if kb.btnrep("UP") then menu.sel = (menu.sel + 1) % 3 + 1; snd.tick:play(0.4) end
    if kb.btnrep("DOWN") then menu.sel = menu.sel % 3 + 1; snd.tick:play(0.4) end
    if kb.btnp("A") or kb.btnp("START") then
      snd.select:play(0.5)
      if menu.sel == 3 then
        rec.low = 1 - rec.low     -- LOW: shorter draw distance, one mountain ring, no clouds
        save_records()
      else
        kb.scene.go(menu.sel == 1 and "race_gp" or "race_tt", { transition = "iris", frames = 18 })
      end
    end
  end,
  draw = function()
    draw_world()
    -- logo
    shade_rect(0, 14, W, 44, 0, 10)
    otextc("COMET", W / 2, 18, 4, 3)
    otextc("CIRCUIT", W / 2, 38, 3, 2)
    shade_rect(60, 62, 120, 46, 0, 10)
    for i, it in ipairs(menu_items()) do
      local y = 66 + (i - 1) * 14
      local on = i == menu.sel
      otextc((on and "> " or "  ") .. it .. (on and " <" or "  "), W / 2, y, on and 4 or 3)
    end
    shade_rect(0, 206, W, 34, 0, 10)
    otextc("BEST " .. fmt_time(rec.total) .. "   LAP " .. fmt_time(rec.lap), W / 2, 210, 3)
    if rec.gp > 0 then otextc("GRAND PRIX BEST: " .. PLACES[rec.gp], W / 2, 220, 3)
    else otextc("A drive  B brake  R drift", W / 2, 220, 2) end
    if show_perf then draw_perf() end
  end,
})

local function race_scene(mode, restart_as)
  return {
    enter = function()
      new_race(mode)
      rank()
      fx:clear()
      chase_cam(R.player, true)
      kb.music()
    end,
    update = function()
      if R.paused then
        if kb.btnrep("UP") then R.pause_sel = (R.pause_sel + 1) % 3 + 1; snd.tick:play(0.4) end
        if kb.btnrep("DOWN") then R.pause_sel = R.pause_sel % 3 + 1; snd.tick:play(0.4) end
        if kb.btnp("START") or kb.btnp("B") then R.paused = false end
        if kb.btnp("A") then
          snd.select:play(0.5)
          if R.pause_sel == 1 then R.paused = false
          elseif R.pause_sel == 2 then kb.scene.go(restart_as, { transition = "dither", frames = 12 })
          else kb.scene.go("title", { transition = "dither", frames = 16 }) end
        end
        return
      end
      if kb.btnp("START") and not R.player.finished then R.paused = true; R.pause_sel = 1; return end
      update_race()
      chase_cam(R.player)
      local P = R.player
      if P.finished then
        R.after = (R.after or 0) + 1
        if R.after == 1 then
          snd.finish:play(0.6)
          if mode == "tt" then
            R.new_record = rec.total == 0 or P.finish_t < rec.total
            if R.new_record then rec.total, rec.ghost = P.finish_t, R.rec end
          else
            if rec.gp == 0 or P.result < rec.gp then rec.gp = P.result end
          end
          for _, l in ipairs(P.laps) do if rec.lap == 0 or l < rec.lap then rec.lap = l; R.new_lap = true end end
          save_records()
        end
        if R.after > 150 or (R.after > 30 and kb.btnp("A")) then kb.scene.go("results", { transition = "wipe", frames = 16 }) end
      end
    end,
    draw = function()
      draw_world()
      draw_hud()
      if R.paused then
        shade_rect(0, 0, W, H, 0, 8)
        kb.rectfill(60, 80, 120, 72, 0)
        otextc("PAUSED", W / 2, 88, 4, 2)
        for i, it in ipairs({ "CONTINUE", "RESTART", "QUIT" }) do
          otextc((i == R.pause_sel and "> " or "") .. it, W / 2, 110 + (i - 1) * 13, i == R.pause_sel and 4 or 3)
        end
      end
      if show_perf then draw_perf() end
    end,
  }
end
-- each race scene has a twin to restart into, because asking for the scene already running does nothing
kb.scene.add("race_gp", race_scene("gp", "race_gp2"))
kb.scene.add("race_gp2", race_scene("gp", "race_gp"))
kb.scene.add("race_tt", race_scene("tt", "race_tt2"))
kb.scene.add("race_tt2", race_scene("tt", "race_tt"))

kb.scene.add("results", {
  enter = function() kb.music(music, 0.3) end,
  update = function()
    -- the race carries on behind the results, with the rivals finishing
    update_race()
    R.cam.fx = nil
    if R.order then
      local lead = R.player
      chase_cam(lead)
      local kx, ky, kz = K.pose(lead)
      local a = kb.frame() * 0.01
      R.cam.ex, R.cam.ey, R.cam.ez = kx + math.sin(a) * 9, ky + 4, kz + math.cos(a) * 9
      R.cam.tx, R.cam.ty, R.cam.tz = kx, ky + 0.5, kz
    end
    if R.leaving then return end
    if kb.btnp("A") or kb.btnp("START") then
      R.leaving = true
      kb.scene.go(R.mode == "gp" and "race_gp" or "race_tt", { transition = "iris", frames = 18 })
    elseif kb.btnp("B") then
      R.leaving = true
      kb.scene.go("title", { transition = "dither", frames = 18 })
    end
  end,
  draw = function()
    draw_world()
    kb.rectfill(16, 16, W - 32, H - 40, 0)
    kb.rect(16, 16, W - 32, H - 40, 2)
    local P = R.player
    if R.mode == "gp" then
      otextc("RESULTS", W / 2, 24, 4, 2)
      for i, k in ipairs(R.order) do
        local y = 50 + (i - 1) * 16
        local me = k == P
        if me then shade_rect(24, y - 3, W - 48, 13, 3, 4) end
        otext(PLACES[i], 30, y, me and 4 or 3)
        otext(k.name, 64, y, me and 4 or 3)
        otext(k.finished and fmt_time(k.finish_t) or "racing", 140, y, me and 4 or 2)
      end
      local msg = ({ "YOU WIN!", "SO CLOSE!", "ON THE PODIUM!" })[P.result] or "KEEP PRACTISING!"
      otextc(msg, W / 2, 152, 4, 2)
    else
      otextc(R.new_record and "NEW RECORD!" or "TIME TRIAL", W / 2, 24, 4, 2)
      for i, l in ipairs(P.laps) do
        otext(("LAP %d"):format(i), 48, 54 + (i - 1) * 14, 3)
        otext(fmt_time(l), 120, 54 + (i - 1) * 14, l == rec.lap and 4 or 3)
      end
      otext("TOTAL", 48, 104, 4)
      otext(fmt_time(P.finish_t), 120, 104, 4)
      otext("BEST", 48, 122, 3)
      otext(fmt_time(rec.total), 120, 122, 3)
      otextc("Race your ghost next time", W / 2, 152, 2)
    end
    if R.new_lap then otextc("NEW LAP RECORD " .. fmt_time(rec.lap), W / 2, 176, 4) end
    otextc("A: RACE AGAIN   B: TITLE", W / 2, 196, (kb.frame() // 30) % 2 == 0 and 4 or 3)
  end,
})

-- ---------------------------------------------------------------- start
function init()
  track.build()
  track.make_meshes()
  track.place_scenery()
  track.minimap(56)
  sheet = kb.sheet("assets/sprites.png", 16, 16)
  music = kb.sound("assets/music.ogg")
  kart_mesh, kart_dark = K.make_mesh()
  build_start()
  local pad_a, pad_b = make_textures()
  build_pads(pad_a, pad_b)
  mount_far = mountain_ring(1500, 40, 180, 340, 17)
  mount_near = mountain_ring(950, 28, 70, 170, 91)
  for i = 0, 9 do
    local a = i / 10 * 2 * math.pi + hash(i + 3)
    clouds[#clouds + 1] = { x = math.cos(a) * 1900, y = 260 + hash(i + 40) * 220, z = math.sin(a) * 1900, w = 260 + hash(i + 9) * 200 }
  end

  m_road = kb.material({ texture = kb.image("assets/road.png"), steps = 1, floor = 0 })
  m_grass = kb.material({ texture = kb.image("assets/grass.png"), steps = 1, floor = 1 })
  m_fence = kb.material({ texture = kb.image("assets/curb.png"), steps = 1, two_sided = true })
  m_check = kb.material({ texture = kb.image("assets/check.png"), steps = 1, two_sided = true })
  m_far = kb.material({ lut = { 2, 2, 3 }, flat = true, two_sided = true })
  m_near = kb.material({ lut = { 1, 1, 2, 2 }, flat = true, two_sided = true })
  m_ghost = kb.material({ color = 3, flat = true })
  m_dark = kb.material({ colors = { 0, 1 }, flat = true })
  kart_mats = {
    kb.material({ lut = { 3, 3, 4, 4 }, flat = true }),   -- you: the brightest kart
    kb.material({ colors = { 1, 3 }, flat = true }),
    kb.material({ lut = { 0, 2, 2 }, flat = true }),
    kb.material({ lut = { 2, 2, 4, 4 }, flat = true }),
    kb.material({ lut = { 1, 1, 3 }, flat = true }),
    kb.material({ lut = { 0, 1, 2, 3 }, flat = true }),
  }

  snd.engine = {}
  for i = 0, 11 do snd.engine[i + 1] = kb.tone("saw", 64 + i * 12, 0.1, 0.25) end
  snd.beep = kb.tone("square", 440, 0.18, 0.5)
  snd.go = kb.tone("square", 880, 0.45, 0.5)
  snd.boost = kb.sweep("saw", 200, 900, 0.35, 0.5)
  snd.pad = kb.sweep("square", 500, 1400, 0.2, 0.4)
  snd.charged = kb.tone("triangle", 1320, 0.08, 0.5)
  snd.bump = kb.sweep("noise", 300, 60, 0.15, 0.5)
  snd.lap = kb.sweep("triangle", 660, 990, 0.25, 0.5)
  snd.finish = kb.sweep("square", 523, 1046, 0.6, 0.5)
  snd.tick = kb.tone("square", 1200, 0.03, 0.3)
  snd.select = kb.sweep("triangle", 600, 1200, 0.12, 0.5)
  fx = kb.particles(500)
  load_records()
  kb.scene.go("title")
end

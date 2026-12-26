-- Comet Circuit: karts. Physics runs in "track space" — distance along the track (s), distance from the
-- centre line (d) and heading relative to the track (a) — which keeps hills, banking and walls simple.
local track = require("track")
local K = {}

K.VMAX = 0.80          -- units per tick at full throttle (48 units a second)
K.ACCEL = 0.0105
K.BRAKE = 0.03
K.OFFROAD_MAX = 0.36
K.SETTLE = 0.93        -- how much of the angle to the road is left each tick without steering

-- ---------------------------------------------------------------- the model (built from Lua tables)
-- Two meshes: the body (drawn in each kart's colours) and the dark parts (wheels, seat, wing struts).
-- Forward is -z, up is +y, right is +x; faces are counter-clockwise seen from outside.
function K.make_mesh()
  local function builder()
    local v, t = {}, {}
    local function box(x0, y0, z0, x1, y1, z1, taper)
      local b = #v
      taper = taper or 0
      local c = {
        { x0, y0, z0 }, { x1, y0, z0 }, { x1, y0, z1 }, { x0, y0, z1 },
        { x0 + taper, y1, z0 }, { x1 - taper, y1, z0 }, { x1, y1, z1 }, { x0, y1, z1 },
      }
      for _, p in ipairs(c) do v[#v + 1] = { p[1], p[2], p[3] } end
      local faces = { { 1, 2, 3, 4 }, { 8, 7, 6, 5 }, { 1, 5, 6, 2 }, { 2, 6, 7, 3 }, { 3, 7, 8, 4 }, { 4, 8, 5, 1 } }
      for _, f in ipairs(faces) do
        t[#t + 1] = { b + f[1], b + f[2], b + f[3] }
        t[#t + 1] = { b + f[1], b + f[3], b + f[4] }
      end
    end
    return box, function() return kb.new_mesh(v, t) end
  end
  local box, done = builder()
  box(-0.6, 0.15, -1.15, 0.6, 0.36, 0.9)              -- floor pan
  box(-0.45, 0.36, -1.15, 0.45, 0.52, -0.3, 0.2)      -- nose, narrowing to the front
  box(-0.68, 0.3, -0.25, -0.4, 0.55, 0.6)             -- side pods
  box(0.4, 0.3, -0.25, 0.68, 0.55, 0.6)
  box(-0.36, 0.36, 0.1, 0.36, 0.72, 0.85)             -- engine cover
  box(-0.17, 0.72, -0.05, 0.17, 1.0, 0.25)            -- helmet
  box(-0.75, 0.78, 0.72, 0.75, 0.88, 1.0)             -- rear wing
  local body = done()
  box, done = builder()
  box(-0.82, 0.0, -0.98, -0.56, 0.38, -0.58)          -- front wheels
  box(0.56, 0.0, -0.98, 0.82, 0.38, -0.58)
  box(-0.88, 0.0, 0.35, -0.56, 0.46, 0.85)            -- rear wheels
  box(0.56, 0.0, 0.35, 0.88, 0.46, 0.85)
  box(-0.28, 0.36, -0.3, 0.28, 0.6, 0.1)              -- seat
  box(-0.45, 0.6, 0.78, -0.37, 0.78, 0.9)             -- wing struts
  box(0.37, 0.6, 0.78, 0.45, 0.78, 0.9)
  box(-0.3, 0.2, 0.85, 0.3, 0.34, 1.02)               -- exhaust
  return body, done()
end

-- ---------------------------------------------------------------- karts
function K.new(name, s, d, skill)
  return { name = name, s = s, d = d, a = 0, v = 0, skill = skill or 1, steer = 0,
           drift = 0, charge = 0, boost = 0, lap = 0, finished = false, place = 0, laps = {}, lap_start = 0,
           off = false, bump = 0 }
end

-- one tick. input: { throttle = 0..1, brake = bool, steer = -1..1, drift = bool }
function K.step(k, input)
  local off = math.abs(k.d) > track.HALF + track.CURB
  k.off = off
  -- speed
  local vmax = K.VMAX * (k.skill or 1) * (k.pace or 1)
  if off then vmax = math.min(vmax, K.OFFROAD_MAX) end
  if k.boost > 0 then vmax = vmax * 1.35; k.boost = k.boost - 1 end
  if input.brake then k.v = k.v - K.BRAKE
  elseif input.throttle > 0 then k.v = k.v + K.ACCEL * input.throttle * (k.boost > 0 and 2 or 1) end
  k.v = k.v * (off and 0.975 or 0.996)
  if k.v > vmax then k.v = k.v - (k.v - vmax) * 0.08 end
  if k.v < -0.15 then k.v = -0.15 end
  -- steering; drifting turns tighter and charges a mini boost. A drift starts with a direction held and then lasts as
  -- long as the drift button does: steer into it to tighten the line, let go to widen it, steer against it to run wide
  local grip = math.min(1, math.abs(k.v) / 0.25)
  k.steer = k.steer + (input.steer - k.steer) * 0.35
  local rate, turn = 0.032 * grip, k.steer
  if input.drift and k.v > 0.35 and (k.drift ~= 0 or math.abs(input.steer) > 0.1) then
    if k.drift == 0 then k.drift = input.steer > 0 and 1 or -1 end
    rate = rate * 1.35
    turn = k.drift * (0.6 + 0.4 * k.steer * k.drift)
    k.charge = math.min(150, k.charge + 1)
  else
    if k.drift ~= 0 and k.charge > 45 then k.boost = math.min(70, k.charge // 2) end
    k.drift, k.charge = 0, 0
  end
  k.a = k.a + turn * rate * (k.v < 0 and -1 or 1)
  -- hands off the wheel: the kart settles along the road, so a small correction does not end in a weave
  if input.steer == 0 and k.drift == 0 and not k.ai then k.a = k.a * K.SETTLE end
  -- move along the track; the track turning under the kart changes its relative heading
  local ds = k.v * math.cos(k.a)
  k.s = k.s + ds
  k.d = k.d + k.v * math.sin(k.a)
  k.a = k.a - track.curv(k.s) * ds
  if k.a > 1.45 then k.a = 1.45 elseif k.a < -1.45 then k.a = -1.45 end
  -- walls at the foot of the embankments
  if math.abs(k.d) > track.WALL then
    local side = k.d > 0 and 1 or -1
    k.d = side * track.WALL
    local impact = math.abs(math.sin(k.a))
    k.v = k.v * (1 - math.min(0.6, impact * 2.5))
    if k.a * side > 0 then k.a = -k.a * 0.3 end   -- bounce away from the barrier
    if impact > 0.04 then k.bump = 12 end
  end
  if k.bump > 0 then k.bump = k.bump - 1 end
end

-- the rivals: follow the racing line, slow down for what is coming
function K.ai(k, rank_gap)
  local look = 6 + k.v * 14
  local target_d = track.line_at(k.s + look) + (k.lane or 0)
  local want_a = math.atan(target_d - k.d, look)
  local steer = math.max(-1, math.min(1, (want_a - k.a) * 5))
  local sharp = track.ahead_at(k.s + k.v * 20)
  -- flat out on the straights (a kart at full throttle settles a tenth above VMAX, as yours does), slower
  -- where the bend is too sharp to steer through at that speed
  local vt = K.VMAX * 1.12 * k.skill * math.max(0.86, math.min(1, 0.055 / (sharp * K.VMAX + 1e-6)))
  -- a rubber band: rivals far ahead of the player ease off, rivals behind try a little harder
  k.pace = rank_gap and math.max(0.72, math.min(1.10, 1 - rank_gap / 450)) or 1
  vt = vt * k.pace
  return { throttle = k.v < vt and 1 or 0, brake = k.v > vt + 0.08, steer = steer, drift = false }
end

-- karts bumping into each other
function K.collide(karts)
  for i = 1, #karts do
    for j = i + 1, #karts do
      local p, q = karts[i], karts[j]
      if not p.ghost and not q.ghost then
        local ds = track.delta(p.s, q.s)
        local dd = q.d - p.d
        if math.abs(ds) < 1.9 and math.abs(dd) < 1.35 then
          local push = (1.35 - math.abs(dd)) * 0.5 * (dd >= 0 and 1 or -1)
          p.d, q.d = p.d - push, q.d + push
          local rear = ds > 0 and p or q
          rear.v = rear.v * 0.96
          p.bump, q.bump = 10, 10
        end
      end
    end
  end
end

-- world position and the angle for drawing
function K.pose(k)
  local x, y, z, bank = track.at(k.s, k.d)
  local tx, tz = track.dir(k.s)
  local rx, rz = -tz, tx
  local c, s = math.cos(k.a), math.sin(k.a)
  local fx, fz = tx * c + rx * s, tz * c + rz * s
  local yaw = math.atan(-fx, -fz)
  return x, y, z, yaw, bank, fx, fz
end

return K

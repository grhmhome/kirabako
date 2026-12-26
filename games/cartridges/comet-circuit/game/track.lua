-- Comet Circuit: the track. A closed Catmull-Rom spline through hand-placed points is resampled every
-- 2 units into a ribbon with hills and banked corners, then built into meshes (road, kerbs, grass
-- embankments, barriers) in chunks so only the stretch in front of the camera is drawn.
local T = {}

T.STEP = 2.0          -- units between samples
T.HALF = 4.5          -- half the road width
T.CURB = 1.0          -- kerb width
T.BANK = 13.0         -- embankment width beyond the kerb
T.WALL = T.HALF + T.CURB + 6.0   -- karts cannot go further from the centre line than this
T.CHUNK = 24          -- samples per mesh chunk

-- control points: x, height, z
local POINTS = {
  { 0, 0, 40 }, { 0, 0, -90 }, { 15, 3, -170 }, { 70, 8, -215 }, { 140, 12, -205 }, { 175, 8, -150 }, { 150, 3, -95 },
  { 165, 0, -45 }, { 215, 2, -15 }, { 240, 6, 60 }, { 200, 12, 130 }, { 120, 9, 150 }, { 70, 4, 110 }, { 30, 2, 150 },
  { -40, 5, 175 }, { -110, 9, 140 }, { -130, 6, 60 }, { -85, 2, 25 }, { -40, 0, 80 },
}

local function catmull(p0, p1, p2, p3, t)
  local t2, t3 = t * t, t * t * t
  local r = {}
  for k = 1, 3 do
    r[k] = 0.5 * ((2 * p1[k]) + (-p0[k] + p2[k]) * t + (2 * p0[k] - 5 * p1[k] + 4 * p2[k] - p3[k]) * t2 + (-p0[k] + 3 * p1[k] - 3 * p2[k] + p3[k]) * t3)
  end
  return r
end

function T.build()
  local P, n = POINTS, #POINTS
  -- 1. dense samples along the spline, with their running length
  local dense, len = {}, { 0 }
  for i = 1, n do
    for k = 0, 47 do
      dense[#dense + 1] = catmull(P[(i - 2) % n + 1], P[i], P[i % n + 1], P[(i + 1) % n + 1], k / 48)
    end
  end
  for i = 2, #dense + 1 do
    local a, b = dense[i - 1], dense[(i - 1) % #dense + 1]
    len[i] = len[i - 1] + math.sqrt((b[1] - a[1]) ^ 2 + (b[3] - a[3]) ^ 2)
  end
  local total = len[#dense + 1]
  local N = math.floor(total / T.STEP)
  T.N, T.L = N, N * T.STEP
  local scale = total / T.L
  -- 2. resample at even spacing
  T.x, T.y, T.z = {}, {}, {}
  local j = 1
  for i = 0, N - 1 do
    local want = i * T.STEP * scale
    while len[j + 1] < want do j = j + 1 end
    local a, b = dense[j], dense[j % #dense + 1]
    local f = (want - len[j]) / math.max(1e-6, len[j + 1] - len[j])
    T.x[i] = a[1] + (b[1] - a[1]) * f
    T.y[i] = a[2] + (b[2] - a[2]) * f
    T.z[i] = a[3] + (b[3] - a[3]) * f
  end
  -- 3. directions, curvature (positive = turning right), banking
  T.tx, T.tz, T.rx, T.rz, T.k, T.bank = {}, {}, {}, {}, {}, {}
  for i = 0, N - 1 do
    local a, b = (i - 1) % N, (i + 1) % N
    local dx, dz = T.x[b] - T.x[a], T.z[b] - T.z[a]
    local l = math.sqrt(dx * dx + dz * dz)
    T.tx[i], T.tz[i] = dx / l, dz / l
    T.rx[i], T.rz[i] = -T.tz[i], T.tx[i]
  end
  local raw = {}
  for i = 0, N - 1 do
    local b = (i + 1) % N
    raw[i] = ((T.tx[b] - T.tx[i]) * T.rx[i] + (T.tz[b] - T.tz[i]) * T.rz[i]) / T.STEP
  end
  for i = 0, N - 1 do      -- smooth over ±4 samples
    local s = 0
    for o = -4, 4 do s = s + raw[(i + o) % N] end
    T.k[i] = s / 9
    T.bank[i] = math.max(-0.22, math.min(0.22, -T.k[i] * 9))  -- the inside of a corner is lower
  end
  T.ground = math.huge
  for i = 0, N - 1 do T.ground = math.min(T.ground, T.y[i]) end
  T.ground = T.ground - 1.0
  -- 4. the racing line the rivals follow: towards the inside of corners, looking ahead
  T.line = {}
  for i = 0, N - 1 do
    local s = 0
    for o = -6, 18 do s = s + T.k[(i + o) % N] end
    s = s / 25
    T.line[i] = math.max(-1, math.min(1, s / 0.03)) * T.HALF * 0.65
  end
  -- how sharp the next stretch is (for the rivals' braking and the corner signs)
  T.ahead = {}
  for i = 0, N - 1 do
    local m = 0
    for o = 0, 30 do m = math.max(m, math.abs(T.k[(i + o) % N])) end
    T.ahead[i] = m
  end
end

-- ---------------------------------------------------------------- queries
local function idx(s)
  local u = (s % T.L) / T.STEP
  local i = math.floor(u)
  return i % T.N, (i + 1) % T.N, u - i
end
T.idx = idx

function T.at(s, d)
  local i, j, f = idx(s)
  local function lerp(t) return t[i] + (t[j] - t[i]) * f end
  local bank = lerp(T.bank)
  local cx, cy, cz = lerp(T.x), lerp(T.y), lerp(T.z)
  local rx, rz = lerp(T.rx), lerp(T.rz)
  local c, sn = math.cos(bank), math.sin(bank)
  return cx + rx * d * c, cy + d * sn, cz + rz * d * c, bank
end

-- the surface a kart drives on: the road and kerbs follow the bank; beyond them the grass embankment slopes
-- down to the ground
function T.surface(s, d)
  local x, y, z, bank = T.at(s, d)
  local edge = T.HALF + T.CURB
  local ad = math.abs(d)
  if ad > edge then
    local _, ey = T.at(s, d > 0 and edge or -edge)
    y = ey + (T.ground - ey) * math.min(1, (ad - edge) / T.BANK)
    bank = 0
  end
  return x, y, z, bank
end

function T.slope(s)
  local i, j = idx(s)
  return (T.y[j] - T.y[i]) / T.STEP
end

function T.dir(s)
  local i, j, f = idx(s)
  local tx = T.tx[i] + (T.tx[j] - T.tx[i]) * f
  local tz = T.tz[i] + (T.tz[j] - T.tz[i]) * f
  local l = math.sqrt(tx * tx + tz * tz)
  return tx / l, tz / l
end

function T.curv(s) local i = idx(s); return T.k[i] end
function T.line_at(s) local i, j, f = idx(s); return T.line[i] + (T.line[j] - T.line[i]) * f end
function T.ahead_at(s) local i = idx(s); return T.ahead[i] end

-- shortest signed distance along the track from a to b
function T.delta(a, b)
  local d = (b - a) % T.L
  if d > T.L / 2 then d = d - T.L end
  return d
end

-- ---------------------------------------------------------------- meshes
local function point(i, d)
  local b = T.bank[i]
  return T.x[i] + T.rx[i] * d * math.cos(b), T.y[i] + d * math.sin(b), T.z[i] + T.rz[i] * d * math.cos(b)
end

-- a strip between lateral offsets d0 and d1 over samples a..b; u runs across, v along
local function strip(verts, tris, a, b, d0, d1, uscale, vscale, outer_to_ground)
  local base = #verts
  for i = a, b do
    local ii = i % T.N
    local s = i * T.STEP
    for k, d in ipairs({ d0, d1 }) do
      local x, y, z = point(ii, d)
      if outer_to_ground and k == outer_to_ground then y = T.ground end
      verts[#verts + 1] = { x, y, z, (k - 1) * uscale, s * vscale }
    end
  end
  for i = 0, b - a - 1 do
    local p = base + i * 2 + 1
    -- counter-clockwise seen from above
    if d1 > d0 then
      tris[#tris + 1] = { p, p + 1, p + 2 }
      tris[#tris + 1] = { p + 1, p + 3, p + 2 }
    else
      tris[#tris + 1] = { p, p + 2, p + 1 }
      tris[#tris + 1] = { p + 1, p + 2, p + 3 }
    end
  end
end

-- a low barrier standing on the embankment at lateral offset d (drawn two-sided)
local function fence(verts, tris, a, b, d)
  local base = #verts
  for i = a, b do
    local ii = i % T.N
    local x, y, z = T.surface(ii * T.STEP, d)
    verts[#verts + 1] = { x, y, z, 0, i * T.STEP / 4 }
    verts[#verts + 1] = { x, y + 0.9, z, 1, i * T.STEP / 4 }
  end
  for i = 0, b - a - 1 do
    local p = base + i * 2 + 1
    tris[#tris + 1] = { p, p + 2, p + 1 }
    tris[#tris + 1] = { p + 1, p + 2, p + 3 }
  end
end

function T.make_meshes()
  T.chunks = {}
  local H, C, B = T.HALF, T.CURB, T.BANK
  for c = 0, math.ceil(T.N / T.CHUNK) - 1 do
    local a = c * T.CHUNK
    local b = math.min(a + T.CHUNK, T.N)
    local rv, rt, gv, gt = {}, {}, {}, {}
    strip(rv, rt, a, b, -H - C, H + C, 1, 1 / 4)   -- road and kerbs in one strip (one texture across)
    strip(gv, gt, a, b, -H - C - B, -H - C, 2, 1 / 8, 1)
    strip(gv, gt, a, b, H + C, H + C + B, 2, 1 / 8, 2)
    local fv, ft = {}, {}
    fence(fv, ft, a, b, -T.WALL - 0.5)
    fence(fv, ft, a, b, T.WALL + 0.5)
    local mid = (a + (b - a) // 2) % T.N
    T.chunks[#T.chunks + 1] = {
      s = (a + b) / 2 * T.STEP, cx = T.x[mid], cy = T.y[mid], cz = T.z[mid],
      road = kb.new_mesh(rv, rt), grass = kb.new_mesh(gv, gt), fence = kb.new_mesh(fv, ft),
    }
  end
end

-- ---------------------------------------------------------------- scenery
-- Trees on the embankments, well away from any other part of the track; chevron signs before sharp corners.
function T.place_scenery()
  T.props = {}
  kb.seed(2024)
  local function clear_of_track(x, z, own)
    for i = 0, T.N - 1, 3 do
      if math.abs(T.delta(own, i * T.STEP)) > 40 then
        if (T.x[i] - x) ^ 2 + (T.z[i] - z) ^ 2 < (T.WALL + 2) ^ 2 then return false end
      end
    end
    return true
  end
  for i = 0, T.N - 1, 4 do
    for side = -1, 1, 2 do
      if kb.rnd() < 0.55 then
        local d = side * (T.WALL + 1.6 + kb.rnd(7))          -- beyond the barrier
        local x, y, z = T.surface(i * T.STEP, d)
        if clear_of_track(x, z, i * T.STEP) then
          T.props[#T.props + 1] = { s = i * T.STEP, x = x, y = y, z = z, kind = kb.rndi(0, 2), size = 2.6 + kb.rnd(1.6) }
        end
      end
    end
  end
  -- signs: where a sharp corner starts, on the outside
  local last = -100
  for i = 0, T.N - 1 do
    if math.abs(T.k[i]) > 0.022 and i - last > 30 then
      local j = (i - 10) % T.N
      local side = T.k[i] > 0 and -1 or 1
      local x, y, z = T.surface(j * T.STEP, side * (T.WALL + 0.9))
      T.props[#T.props + 1] = { s = j * T.STEP, x = x, y = y, z = z, kind = T.k[i] > 0 and 4 or 3, size = 1.8 }
      last = i
    end
  end
  table.sort(T.props, function(p, q) return p.s < q.s end)
  -- boost pads: one in each quarter of the lap, on its straightest stretch
  T.boosts = {}
  local q = T.N // 4
  for part = 0, 3 do
    local best, best_i = math.huge, nil
    for i = part * q + 15, part * q + q - 30 do
      local m = 0
      for o = -8, 24 do m = math.max(m, math.abs(T.k[(i + o) % T.N])) end
      if m < best then best, best_i = m, i end
    end
    T.boosts[#T.boosts + 1] = { s = best_i * T.STEP, d = (part % 2 == 0) and -1.8 or 1.8 }
  end
end

-- a 2D outline for the minimap
function T.minimap(size)
  local minx, maxx, minz, maxz = math.huge, -math.huge, math.huge, -math.huge
  for i = 0, T.N - 1 do
    minx, maxx = math.min(minx, T.x[i]), math.max(maxx, T.x[i])
    minz, maxz = math.min(minz, T.z[i]), math.max(maxz, T.z[i])
  end
  local sc = (size - 4) / math.max(maxx - minx, maxz - minz)
  local ox, oz = (size - (maxx - minx) * sc) / 2, (size - (maxz - minz) * sc) / 2
  local img = kb.new_image(size, size)
  kb.target(img)
  kb.cls(-1)
  local px, pz
  for i = 0, T.N, 3 do
    local ii = i % T.N
    local x, z = ox + (T.x[ii] - minx) * sc, oz + (T.z[ii] - minz) * sc
    if px then kb.line(px, pz, x, z, 3) end
    px, pz = x, z
  end
  kb.target()
  T.map_img = img
  T.map_xy = function(wx, wz) return ox + (wx - minx) * sc, oz + (wz - minz) * sc end
end

return T

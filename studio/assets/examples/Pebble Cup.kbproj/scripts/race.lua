-- The race: both circuits use this script (World tab, the map's settings, Script).
-- The road is marked by invisible triggers called "way 1", "way 2", ... Move them to change where the rivals drive
-- and how laps are counted; the first one is the start line.
local LAPS = 3
local POINTS = { 10, 7, 5, 3 }        -- for finishing 1st, 2nd, 3rd, 4th
local ORDINAL = { "1ST", "2ND", "3RD", "4TH" }
-- how fast each rival is (1 is your top speed) and how far from the middle of the road it drives, in blocks
local RIVALS = { { pace = 0.98, side = 0.9 }, { pace = 0.94, side = -1.0 }, { pace = 0.90, side = 0.1 } }

local way, karts, me, state, clock, results

local function wrap(i) return (i - 1) % #way + 1 end

-- a smooth line through the markers: the place `u` markers round the circuit (1 is the first), `side` blocks off it
local function road(u, side)
  local i = math.floor(u)
  local t = u - i
  local a, b, c, d = way[wrap(i - 1)], way[wrap(i)], way[wrap(i + 1)], way[wrap(i + 2)]
  local function mix(k)
    local p0, p1, p2, p3 = a[k], b[k], c[k], d[k]
    local v = p1 + 0.5 * t * (p2 - p0 + t * (2 * p0 - 5 * p1 + 4 * p2 - p3 + t * (3 * (p1 - p2) + p3 - p0)))
    local slope = 0.5 * (p2 - p0) + t * (2 * p0 - 5 * p1 + 4 * p2 - p3) + 1.5 * t * t * (3 * (p1 - p2) + p3 - p0)
    return v, slope
  end
  local x, sx = mix("x")
  local z, sz = mix("z")
  local l = math.max(0.01, math.sqrt(sx * sx + sz * sz))   -- blocks from one marker to the next here
  return x + sz / l * side, z - sx / l * side, math.atan(sx, sz), l
end

local function turn_towards(from, to, part)
  local d = (to - from + math.pi) % (2 * math.pi) - math.pi
  return from + d * part
end

function on_start()
  way, karts, results = {}, {}, {}
  while game.thing("way " .. #way + 1) do
    local t = game.thing("way " .. #way + 1)
    way[#way + 1] = { x = t.x, z = t.z }
  end
  me = { player = true, u = #way + 1 - 0.6, best = 1, name = "YOU" }
  karts[1] = me
  for i, r in ipairs(RIVALS) do
    local t = game.thing("rival " .. i)
    if t then
      karts[#karts + 1] = { thing = t, u = #way + 1 - 0.6 - (i > 1 and 0.5 or 0) , pace = r.pace, side = r.side, v = 0, bumped = 0, name = "KART " .. i }
    end
  end
  for _, k in ipairs(karts) do k.lap, k.start_u = 0, k.u end
  me.lap_time, me.best_lap = 0, nil
  state, clock = "ready", 0
  place_rivals(0)
  game.freeze(true)                   -- nobody drives until GO
  game.log("race: " .. game.map_name() .. ", " .. #way .. " markers")
end

-- moves the rivals along the road, `dt` seconds
function place_rivals(dt)
  local p = game.player
  for i, k in ipairs(karts) do
    if k.thing then
      local x, z, heading, l = road(k.u, k.side)
      -- slower where the road bends; a little faster behind you and slower ahead of you, to keep the race close
      local _, _, ahead = road(k.u + 1.5, k.side)
      local bend = math.abs((ahead - heading + math.pi) % (2 * math.pi) - math.pi)
      local gap = math.max(-1, math.min(1, (me.u - k.u) / 6))
      local want = p.speed * k.pace * (1 - math.min(0.22, bend * 0.22)) * (1 + gap * 0.1)
      if k.done then want = want * 0.6 end
      if k.bumped > 0 then k.bumped, want = k.bumped - dt, want * 0.5 end
      k.v = k.v + math.max(-14 * dt, math.min(5 * dt, want - k.v))
      k.u = k.u + k.v * dt / l
      x, z, heading = road(k.u, k.side)
      local t = k.thing
      t.x, t.z, t.y = x, z, game.ground_at(x, z) or t.y
      t.turn = turn_towards(t.turn, heading, dt == 0 and 1 or 0.2)
      -- karts that meet push each other apart
      local dx, dz = p.x - x, p.z - z
      local d = math.sqrt(dx * dx + dz * dz)
      if dt > 0 and d < 0.8 and math.abs(p.y - t.y) < 0.8 then
        d = math.max(d, 0.05)
        p.dx, p.dz = p.dx + dx / d * 1.6, p.dz + dz / d * 1.6
        if k.bumped <= 0 then game.sound("bump") end
        k.bumped = 0.4
      end
    end
  end
end

-- where you are on the road: only markers near the last one count, so a lap has to go all the way round
local function follow_player(dt)
  local p = game.player
  local at, best = math.floor(me.u), nil
  for i = at - 2, at + 3 do
    local a, b = way[wrap(i)], way[wrap(i + 1)]
    local sx, sz = b.x - a.x, b.z - a.z
    local t = math.max(0, math.min(1, ((p.x - a.x) * sx + (p.z - a.z) * sz) / (sx * sx + sz * sz)))
    local dx, dz = p.x - a.x - sx * t, p.z - a.z - sz * t
    local d = dx * dx + dz * dz
    if not best or d < best then best, me.u = d, i + t end
  end
  me.off = math.sqrt(best)
  local _, _, heading = road(me.u, 0)
  me.wrong = (p.v or 0) > 2 and math.cos(p.turn - heading) < -0.3
  -- far from the road for two seconds (a short cut, or lost): put back on it
  me.lost = me.off > 6 and (me.lost or 0) + dt or 0
  if me.lost > 2 then
    local x, z, h = road(me.u, 0)
    p.x, p.z, p.turn, p.dx, p.dz = x, z, h, 0, 0
    p.y = (game.ground_at(x, z) or p.y) + 0.05
    me.lost = 0
    game.message("Back on the road!", 1.5)
  end
end

local function count_laps(k)
  local lap = math.floor((k.u - 1) / #way)
  if lap > k.lap then
    k.lap = lap
    if k == me and lap > 1 then
      if not me.best_lap or me.lap_time < me.best_lap then me.best_lap = me.lap_time end
      game.log(string.format("race: lap %d in %.2f", lap - 1, me.lap_time))
      if lap <= LAPS then game.sound("lap") game.message(lap == LAPS and "LAST LAP!" or "LAP " .. lap, 1.5) end
    end
    if k == me then me.lap_time = 0 end
    if lap > LAPS and not k.done then
      k.done = true
      results[#results + 1] = k
      k.place, k.time = #results, clock
    end
  end
end

local function places()
  local order = {}
  for _, k in ipairs(karts) do order[#order + 1] = k end
  table.sort(order, function(a, b)
    if a.place or b.place then return (a.place or 99) < (b.place or 99) end
    return a.u > b.u
  end)
  return order
end

function on_update()
  local dt = 1 / 60
  local before = clock
  clock = clock + dt
  if state == "ready" then           -- 3, 2, 1
    if math.floor(clock) ~= math.floor(before) and clock < 3.9 then kb.tone("square", 440, 0.12, 0.3):play() end
    if clock >= 4 then
      kb.tone("square", 880, 0.4, 0.35):play()
      state, clock = "race", 0
      game.freeze(false)
      game.log("race: go")
    end
    return
  end
  place_rivals(dt)
  follow_player(dt)
  if state == "race" then me.lap_time = me.lap_time + dt end
  for _, k in ipairs(karts) do count_laps(k) end
  if state == "race" then
    me.order = places()
    for i, k in ipairs(me.order) do if k == me then me.now = i end end
    if me.done then
      state, clock = "over", 0
      game.freeze(true)               -- the kart rolls to a stop
      game.add_score(POINTS[me.place] or 0)
      game.set_var("place", me.place)
      game.sound(me.place == 1 and "fanfare" or "lap")
      game.log("race: finished " .. ORDINAL[me.place])
    end
  elseif clock > 1.5 and kb.btnp("A") then
    game.freeze(false)
    game.next_map()
  end
end

-- ---------------------------------------------------------------- what is drawn over the race
local function shadowed(text, x, y, c, scale)
  kb.text(text, x + 1, y + 1, 0, scale)
  kb.text(text, x, y, c, scale)
end
local function middle(text, y, c, scale) shadowed(text, 120 - kb.textwidth(text, scale) // 2, y, c, scale) end
local function seconds(t) return string.format("%d:%05.2f", t // 60, t % 60) end

local function little_map(x, y, size)
  local s = size / 48                -- (both circuits are 48 blocks across)
  for i = 1, #way do
    local a, b = way[i], way[wrap(i + 1)]
    -- (the map is seen from above, the way you first drive going up)
    kb.line(x + size - math.floor(a.x * s), y + size - math.floor(a.z * s), x + size - math.floor(b.x * s), y + size - math.floor(b.z * s), 4)
  end
  for i = #karts, 1, -1 do
    local k = karts[i]
    local t = k.thing or game.player
    local kx, ky = x + size - math.floor(t.x * s), y + size - math.floor(t.z * s)
    kb.rectfill(kx - 2, ky - 2, 5, 5, 0)
    kb.rectfill(kx - 1, ky - 1, 3, 3, k == me and 3 or 2)
  end
end

function on_hud()
  if not me then return end
  if state == "ready" then
    middle(game.map_name(), 60, 4, 2)
    local n = 4 - math.floor(clock)
    if n <= 3 and n >= 1 then middle(tostring(n), 90, 3, 4) end
    return
  end
  if state == "over" then
    game.box(40, 50, 160, 130)
    kb.textc(ORDINAL[me.place] .. " PLACE!", 120, 60, 3, 2)
    for i, k in ipairs(places()) do
      kb.text(ORDINAL[i] .. "  " .. k.name, 56, 72 + i * 12, k == me and 3 or 4)
      kb.text("+" .. POINTS[i], 160, 72 + i * 12, k == me and 3 or 4)
    end
    kb.textc("BEST LAP " .. seconds(me.best_lap or me.lap_time), 120, 140, 4)
    if clock > 1.5 then kb.textc("PRESS A", 120, 160, 3) end
    return
  end
  shadowed("LAP " .. math.max(1, math.min(LAPS, me.lap)) .. "/" .. LAPS, 6, 6, 4)
  shadowed(seconds(clock), 180, 6, 4)
  shadowed(ORDINAL[me.now or 4], 6, 18, 3, 2)
  if clock < 1 then middle("GO!", 84, 3, 4) end
  if me.wrong then middle("WRONG WAY", 70, 3, 2) end
  little_map(178, 176, 56)
  -- how fast
  local p = game.player
  local w = math.floor(math.max(0, math.min(1.3, (p.v or 0) / p.speed)) * 50)
  kb.rectfill(6, 226, 67, 6, 0)
  kb.rectfill(7, 227, w, 4, p.boost > 0 and 3 or 4)
end

-- The "command" object runs the battle: it sends the waves, draws the stars behind
-- everything (on_draw) and the score, lives and banners over it (on_hud). It has no
-- picture of its own. game.spawn makes new objects; their own scripts move them.

local stars, t, wave, queue, banner, banner_t, boss, won_t

-- each wave: how many drones, how they fly (1 weave, 2 swoop, 3 dive), seconds between them, do they shoot
local WAVES = {
  { count = 6,  path = 1, gap = 0.7, shoot = false },
  { count = 8,  path = 2, gap = 0.5, shoot = false },
  { count = 10, path = 3, gap = 0.45, shoot = true },
}

function on_start(self)
  stars = {}
  for i = 1, 40 do stars[i] = { x = kb.rnd(240), y = kb.rnd(240), speed = 20 + kb.rnd(60) } end
  t, wave, queue, boss, won_t = 0, 0, {}, nil, nil
  game.set_var("lives", 3)
  game.data.boss_down = false
end

local function start_wave(n)
  wave = n
  banner, banner_t = n <= #WAVES and ("WAVE " .. n) or "WARNING: MOTHERSHIP", 2
  game.sound("alert")
  game.log("patrol: " .. banner)
  if n <= #WAVES then
    local w = WAVES[n]
    for i = 1, w.count do
      queue[#queue + 1] = { at = t + 1.5 + i * w.gap, path = w.path, shoot = w.shoot, side = i % 2 }
    end
  else
    queue[#queue + 1] = { at = t + 2.5, boss = true }
  end
end

function on_update(self)
  t = t + 1 / 60
  for _, s in ipairs(stars) do
    s.y = s.y + s.speed / 60
    if s.y > 240 then s.y, s.x = 0, kb.rnd(240) end
  end
  if banner_t then banner_t = banner_t - 1 / 60 if banner_t <= 0 then banner_t = nil end end
  -- send what is due
  local i = 1
  while i <= #queue do
    local q = queue[i]
    if t >= q.at then
      table.remove(queue, i)
      if q.boss then
        boss = game.spawn("mothership", 120, -10)
      else
        local x = q.path == 2 and (q.side == 0 and 20 or 220) or 40 + kb.rnd(160)
        local d = game.spawn("drone", x, -12)
        d.path, d.shoot, d.x0, d.side = q.path, q.shoot, x, q.side
      end
    else
      i = i + 1
    end
  end
  -- the next wave when this one is gone
  if #queue == 0 and #game.objects("drone") == 0 and wave <= #WAVES then start_wave(wave + 1) end
  if game.data.boss_down and not won_t then won_t = t game.music(nil) end
  if won_t and t - won_t > 2 then game.win() end
end

function on_draw(self)
  for _, s in ipairs(stars) do
    kb.pset(math.floor(s.x), math.floor(s.y), s.speed > 60 and 4 or (s.speed > 40 and 3 or 1))
  end
end

function on_hud(self)
  kb.text(string.format("%06d", game.score()), 4, 4, 4)
  for i = 1, game.var("lives") do game.draw_sprite("life", 0, 240 - i * 10, 3) end
  if banner_t and math.floor(banner_t * 4) % 2 == 0 then kb.textc(banner, 120, 100, 4, #banner > 8 and 1 or 2) end
  if boss and boss.alive then                           -- the mothership's strength
    kb.rect(60, 14, 120, 5, 1)
    kb.rectfill(61, 15, math.floor(118 * boss.hp / 30), 3, 2)
  end
  if won_t then kb.textc("MOTHERSHIP DOWN!", 120, 110, 4) end
end

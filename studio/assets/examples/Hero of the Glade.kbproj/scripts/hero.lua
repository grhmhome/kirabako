-- The hero walks by itself (top-down player). A swings the sword: a "slash" object
-- appears in front of the hero (look_x, look_y: the way the hero last walked).
-- on_hurt: one heart fewer and pushed back. With no hearts left the hero faints: a moment
-- later, back at the start of the glade with three hearts (the key and the gate are kept).
-- on_hud: the hearts and the key, drawn over everything.

local cooldown = 0

function on_update(self)
  if self.fainted then                      -- fainting: everything waits, then the glade's start
    self.fainted = self.fainted - 1 / 60
    if self.fainted <= 0 then
      game.set_var("hearts", 3)
      game.freeze(false)
      game.go_map("Glade")                  -- a new map: a new hero at the start
      game.message("You wake up at the edge of the glade.", 3)
    end
    return
  end
  cooldown = cooldown - 1 / 60
  if kb.btnp("A") and cooldown <= 0 then
    local s = game.spawn("slash", self.x + self.look_x * 12, self.y + self.look_y * 12 - 4)
    s.owner = self
    game.sound("swing")
    cooldown = 0.3
  end
end

function on_hurt(self)
  game.add_var("hearts", -1)
  -- pushed away from the nearest enemy (the walking slows it down again)
  local near, best = nil, 1e9
  for _, name in ipairs({ "slime", "bat", "guardian" }) do
    for _, e in ipairs(game.objects(name)) do
      local d = (e.x - self.x) ^ 2 + (e.y - self.y) ^ 2
      if d < best then near, best = e, d end
    end
  end
  if near then
    local dx, dy = self.x - near.x, self.y - near.y
    local len = math.max(1, math.sqrt(dx * dx + dy * dy))
    self.vx, self.vy = dx / len * 260, dy / len * 260
  end
  if game.var("hearts") <= 0 then
    self.fainted = 1.5
    self.vx, self.vy = 0, 0
    game.freeze(true)                   -- enemies stop; nothing can hurt the hero again
    game.music(nil)
    game.message("You faint...", 1.5)
    game.log("glade: fainted")
  end
  return true                          -- stay here (no going back to this map's start)
end

function on_hud(self)
  for i = 1, 3 do
    game.draw_sprite(i <= game.var("hearts") and "heart" or "heart empty", 0, 4 + (i - 1) * 10, 4)
  end
  if game.var("key") > 0 and game.var("gate open") == 0 then game.draw_sprite("key", 0, 38, 4) end
end

-- Every enemy uses this script (slimes, bats and the guardian): the chasing is their
-- behaviour; this adds strength, flashing when hit, being knocked back, and what
-- they leave behind. on_sword is a function kept on the object: the sword calls it.
local STRENGTH = { slime = 2, bat = 1, guardian = 12 }

function on_start(self)
  self.hp = STRENGTH[self.type] or 1
  self.on_sword = function(dx, dy)
    self.hp = self.hp - 1
    self.flash = 0.15
    self.vx, self.vy = 0, 0
    local push = self.type == "guardian" and 6 or 14
    self.kx, self.ky = dx * push, dy * push
    if self.hp > 0 then game.sound("hit") return end
    game.remove(self)
    game.spawn("poof", self.x, self.y)
    game.sound("poof")
    game.add_score(self.type == "guardian" and 100 or 10)
    game.log("glade: " .. self.type .. " defeated")
    if self.type == "guardian" then
      game.data.guardian_down = 0
      game.music(nil)
    elseif kb.rnd() < 0.35 then
      game.spawn("heart pickup", self.x, self.y)
    end
  end
end

function on_update(self)
  if self.kx then                     -- knocked back over a few frames
    self.x, self.y = self.x + self.kx / 4, self.y + self.ky / 4
    self.kx, self.ky = self.kx * 0.75, self.ky * 0.75
    if math.abs(self.kx) + math.abs(self.ky) < 0.5 then self.kx = nil end
  end
  if self.flash then self.flash = self.flash - 1 / 60 if self.flash <= 0 then self.flash = nil end end
  -- the guardian charges now and then
  if self.type == "guardian" then
    self.t = (self.t or 0) + 1 / 60
    self.def.speed = (self.t % 4 > 3) and 90 or 28
  end
end

-- flashing: drawn again in the lightest colour
function on_draw(self)
  if self.flash and math.floor(self.flash * 30) % 2 == 0 then
    for c = 0, 3 do kb.pal(c, 4) end
    game.draw_sprite(self.type, 0, self.x - self.ox, self.y - self.oy, self.face < 0)
    kb.pal()
  end
end

-- The mothership: comes down, slides from side to side, and fires fans of shots.
function on_start(self) self.hp, self.t, self.reload = 30, 0, 2 end

function on_update(self)
  self.t = self.t + 1 / 60
  if self.y < 56 then self.y = self.y + 0.5
  else self.x = 120 + math.sin(self.t * 0.9) * 80 end
  self.reload = self.reload - 1 / 60
  if self.reload <= 0 then
    local n = self.hp < 15 and 5 or 3                -- angrier when hurt
    for i = 1, n do
      local a = math.pi / 2 + (i - (n + 1) / 2) * 0.35
      local z = game.spawn("zap", self.x, self.y + 4)
      z.vx, z.vy = math.cos(a) * 1.8, math.sin(a) * 1.8
    end
    game.sound("zap")
    self.reload = self.hp < 15 and 0.9 or 1.4
  end
  if self.flash then self.flash = self.flash - 1 / 60 if self.flash <= 0 then self.flash = nil end end
end

-- when hit it flashes: drawn again in the lightest colour over its picture
function on_draw(self)
  if self.flash then
    for c = 1, 3 do kb.pal(c, 4) end
    game.draw_sprite("mothership", 0, self.x - self.ox, self.y - self.oy)
    kb.pal()
  end
end

function on_touch(self, player) game.hurt(player) end

-- A drone flies down the screen on one of three paths; some shoot at the ship.
function on_start(self) self.hp, self.t, self.path = 1, 0, 1 end

function on_update(self)
  self.t = self.t + 1 / 60
  local t = self.t
  if self.path == 1 then                          -- weaving
    self.y = self.y + 0.7
    self.x = self.x0 + math.sin(t * 2.5) * 30
  elseif self.path == 2 then                      -- swooping in from a side
    local dir = self.side == 0 and 1 or -1
    self.x = self.x + dir * 1.3
    self.y = self.y + 0.6 + math.sin(t * 3) * 0.8
  else                                            -- dropping, then diving at the ship
    if t < 1.2 then self.y = self.y + 1.0
    else
      local p = game.player
      if p and p.alive then self.x = self.x + (p.x > self.x and 0.6 or -0.6) end
      self.y = self.y + 1.8
    end
  end
  if self.shoot and t > 0.8 and kb.rnd() < 0.008 then
    local z = game.spawn("zap", self.x, self.y + 6)
    z.vx, z.vy = 0, 2.2
    game.sound("zap")
  end
  if self.y > 260 or self.x < -20 or self.x > 260 then game.remove(self) end
end

-- flying into the ship hurts it, and the drone is gone
function on_touch(self, player)
  game.hurt(player)
  game.remove(self)
  game.spawn("spark", self.x, self.y)
end

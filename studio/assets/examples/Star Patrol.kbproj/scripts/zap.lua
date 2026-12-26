-- An enemy shot: it flies in a straight line (vx, vy: pixels a frame).
function on_update(self)
  self.x = self.x + (self.vx or 0)
  self.y = self.y + (self.vy or 2)
  if self.y > 250 or self.y < -10 or self.x < -10 or self.x > 250 then game.remove(self) end
end
function on_touch(self, player)
  game.hurt(player)
  game.remove(self)
end

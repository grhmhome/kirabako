-- An enemy. It hurts the player on touch (its behaviour: Hazard) and drifts down in a wave.
function on_start(self)
  self.home_x = self.x
  self.t = kb.rnd(6)        -- each one starts its wave at a different place
  self.fall = 0.6 + kb.rnd(0.8) + game.score() / 400   -- faster as the score grows
end

function on_update(self)
  self.t = self.t + 1 / 60
  self.y = self.y + self.fall
  self.x = self.home_x + math.sin(self.t * 2) * 30
  if self.y > 260 then game.remove(self) end
end

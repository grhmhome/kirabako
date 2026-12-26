-- A spark where an enemy was hit: it shows for a moment, then goes.
function on_start(self) self.left = 0.25 end
function on_update(self)
  self.left = self.left - 1 / 60
  if self.left <= 0 then game.remove(self) end
end

-- An explosion: its animation plays once, then it goes.
function on_start(self) self.t = 0 end
function on_update(self)
  self.t = self.t + 1 / 60
  if self.t > 0.3 then game.remove(self) end
end

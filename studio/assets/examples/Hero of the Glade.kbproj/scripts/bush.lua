-- A bush: the sword cuts it, and sometimes a heart is under it.
function on_start(self)
  self.on_sword = function()
    game.remove(self)
    game.spawn("poof", self.x, self.y)
    game.sound("cut")
    if kb.rnd() < 0.25 then game.spawn("heart pickup", self.x, self.y) end
  end
end

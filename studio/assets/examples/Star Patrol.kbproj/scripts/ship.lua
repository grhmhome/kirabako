-- The ship moves by itself (it is a top-down player). This script fires: hold A.
-- on_hurt: hit by something - one life fewer; returning true keeps the ship where it is.
local cooldown = 0

function on_update(self)
  cooldown = cooldown - 1 / 60
  if kb.btn("A") and cooldown <= 0 then
    game.spawn("laser", self.x - 4, self.y - 12)
    game.spawn("laser", self.x + 4, self.y - 12)
    game.sound("laser")
    cooldown = 0.16
  end
end

function on_hurt(self)
  game.add_var("lives", -1)
  game.spawn("spark", self.x, self.y)
  game.shake(0.3)
  if game.var("lives") <= 0 then
    self.alive = false
    game.log("patrol: ship lost")
    game.end_game()
  end
  return true
end

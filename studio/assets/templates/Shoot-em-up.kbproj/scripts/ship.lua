-- The player's ship. It moves by itself (top-down player: the arrows).
-- A fires a laser: a new "laser" object just above the ship. A short wait between shots.
local wait = 0

function on_update(self)
  wait = wait - 1 / 60
  if kb.btn("A") and wait <= 0 then
    game.spawn("laser", self.x, self.y - 14)
    game.sound("shot")
    wait = 0.18            -- seconds between shots: smaller fires faster
  end
end

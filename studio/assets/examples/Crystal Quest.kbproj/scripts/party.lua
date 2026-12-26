-- The party on the map. Monsters here only start battles, so being "hurt" by one does
-- nothing (on_hurt returns true: no going back to the start). The party remembers its last
-- place clear of monsters: running from a battle puts it back there.
local MONSTERS = { "slime pack", "wolf pack", "knight" }

function on_update(self)
  if game.frozen() then return end
  for _, name in ipairs(MONSTERS) do
    for _, m in ipairs(game.objects(name)) do
      if game.touching(self, m) then return end
    end
  end
  game.data.safe_x, game.data.safe_y = self.x, self.y
end

function on_hurt(self) return true end

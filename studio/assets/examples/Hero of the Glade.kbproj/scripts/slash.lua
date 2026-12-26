-- The sword's swing: it stays in front of the hero for a moment and hits what it touches,
-- once each: anything with an on_sword function (enemies, bushes) gets it called.
function on_start(self) self.t, self.hit = 0, {} end

function on_update(self)
  self.t = self.t + 1 / 60
  local o = self.owner
  if o then self.x, self.y = o.x + o.look_x * 12, o.y + o.look_y * 12 - 4 end
  if self.t > 0.18 then game.remove(self) return end
  for _, e in ipairs(game.objects()) do
    if e.on_sword and not self.hit[e] and game.touching(self, e) then
      self.hit[e] = true
      e.on_sword(o and o.look_x or 0, o and o.look_y or 1)
    end
  end
end

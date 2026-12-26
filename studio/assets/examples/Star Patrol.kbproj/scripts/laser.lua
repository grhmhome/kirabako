-- A laser flies up; it hits the first drone or mothership it touches.
function on_update(self)
  self.y = self.y - 5
  if self.y < -10 then game.remove(self) return end
  for _, name in ipairs({ "drone", "mothership" }) do
    for _, e in ipairs(game.objects(name)) do
      if game.touching(self, e) then
        game.remove(self)
        e.hp = e.hp - 1
        e.flash = 0.08
        if e.hp <= 0 then
          game.remove(e)
          game.spawn("spark", e.x, e.y)
          game.sound("boom")
          if name == "mothership" then
            game.add_score(500)
            game.data.boss_down = true
            for k = 1, 6 do game.spawn("spark", e.x - 20 + kb.rnd(40), e.y - 12 + kb.rnd(14)) end
          else
            game.add_score(10)
          end
        else
          game.sound("hit")
        end
        return
      end
    end
  end
end

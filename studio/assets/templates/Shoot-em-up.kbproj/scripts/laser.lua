-- A laser flies up. If it touches an enemy, both go, a spark shows and the score goes up.
function on_update(self)
  self.y = self.y - 5      -- pixels each frame
  if self.y < 0 then game.remove(self) return end
  for _, e in ipairs(game.objects("saucer")) do
    if game.touching(self, e) then
      game.remove(e)
      game.remove(self)
      game.spawn("spark", e.x, e.y)
      game.particles("explosion", e.x, e.y)   -- Art tab → Particles
      game.add_score(10)
      game.sound("boom")
      game.log("shmup: hit")
      return
    end
  end
end

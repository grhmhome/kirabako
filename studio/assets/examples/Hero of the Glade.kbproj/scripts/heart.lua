-- A heart to pick up: one heart back (up to three).
function on_touch(self, hero)
  if game.var("hearts") < 3 then game.add_var("hearts", 1) end
  game.sound("heart")
  game.remove(self)
end

-- The chest holds the shrine's key. Variables last across maps, so it stays open.
function on_start(self) self.t0 = 0 end
function on_touch(self, hero)
  if game.var("key") > 0 then return end
  game.set_var("key", 1)
  game.sound("key")
  game.message("You found the shrine key!", 3)
  game.log("glade: key")
end
function on_draw(self)
  if game.var("key") > 0 then        -- open: the lid drawn up
    local x, y = self.x - self.ox, self.y - self.oy
    kb.rectfill(x + 2, y + 1, 12, 5, 0)
  end
end

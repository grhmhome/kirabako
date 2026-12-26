-- One thing in the room: it puts itself on the list game.data.spots with its name and
-- what each verb does. use(item) gets the item you chose ("small key", ...) or nil.
-- A verb left out gets the room's usual answer ("You can't take that.").
-- the painting can be taken off the wall: then it is drawn lower down, leaning on the
-- wall, and the safe behind it can be seen (the safe's script checks painting_moved)
function on_start(self)
  game.data.spots = game.data.spots or {}
  game.data.painting_moved = false
  table.insert(game.data.spots, { obj = self, name = "Painting",
    examine = function()
      if game.data.painting_moved then game.data.say("A stormy sea. It hid the safe.")
      else game.data.say("A painting of a stormy sea. It hangs a little crooked.") end
    end,
    take = function()
      if game.data.painting_moved then game.data.say("It's fine where it is now.") return end
      game.data.painting_moved = true
      self.y = self.y + 40
      self.x = self.x - 34
      game.sound("slide")
      game.data.say("You lift the painting off its hook... there is a safe behind it!")
    end,
  })
end

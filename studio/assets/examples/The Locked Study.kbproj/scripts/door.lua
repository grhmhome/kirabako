-- One thing in the room: it puts itself on the list game.data.spots with its name and
-- what each verb does. use(item) gets the item you chose ("small key", ...) or nil.
-- A verb left out gets the room's usual answer ("You can't take that.").
function on_start(self)
  game.data.spots = game.data.spots or {}
  self.open_t = nil
  table.insert(game.data.spots, { obj = self, name = "Door",
    examine = function() game.data.say("A heavy oak door with a brass lock.") end,
    take = function() game.data.say("You can't take a door.") end,
    use = function(item)
      if self.open_t then return end
      if item == "brass key" then
        self.open_t = 0
        game.sound("door")
        game.data.say("The brass key turns. The door swings open. You're free!")
      elseif item == "small key" then game.data.say("The small key is far too small for this lock.")
      elseif item then game.data.say("That won't open a door.")
      else game.data.say("You rattle the handle. Locked.") end
    end,
  })
end
function on_update(self)
  if self.open_t then
    self.open_t = self.open_t + 1 / 60
    if self.open_t > 2.5 then game.win() end
  end
end
-- open: daylight through the doorway, drawn over the door
function on_draw(self)
  if self.open_t then
    local x, y = self.x - self.ox, self.y - self.oy
    kb.rectfill(x + 2, y + 2, 20, 38, 4)
    kb.rectfill(x + 2, y + 2, 4, 38, 3)
  end
end

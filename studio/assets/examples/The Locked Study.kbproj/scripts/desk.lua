-- One thing in the room: it puts itself on the list game.data.spots with its name and
-- what each verb does. use(item) gets the item you chose ("small key", ...) or nil.
-- A verb left out gets the room's usual answer ("You can't take that.").
function on_start(self)
  game.data.spots = game.data.spots or {}
  table.insert(game.data.spots, { obj = self, name = "Desk",
    examine = function()
      if game.var("note") > 0 then game.data.say("The drawer is empty now. The note said: TIME HOLDS THE ANSWER.")
      else game.data.say("A writing desk. Its drawer has a small lock.") end
    end,
    take = function() game.data.say("Far too heavy.") end,
    use = function(item)
      if game.var("note") > 0 then game.data.say("The drawer is empty.")
      elseif item == "small key" then
        game.set_var("note", 1)
        game.sound("get")
        game.data.say("The small key opens the drawer. Inside is a note: TIME HOLDS THE ANSWER.")
      elseif item then game.data.say("It doesn't fit the drawer's lock.")
      else game.data.say("The drawer is locked.") end
    end,
  })
end

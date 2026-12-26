-- One thing in the room: it puts itself on the list game.data.spots with its name and
-- what each verb does. use(item) gets the item you chose ("small key", ...) or nil.
-- A verb left out gets the room's usual answer ("You can't take that.").
function on_start(self)
  game.data.spots = game.data.spots or {}
  table.insert(game.data.spots, { obj = self, name = "Rug",
    examine = function() game.data.say("A worn rug.") end,
    take = function() game.data.say("You lift a corner. Only dust under it.") end,
  })
end

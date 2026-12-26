-- One thing in the room: it puts itself on the list game.data.spots with its name and
-- what each verb does. use(item) gets the item you chose ("small key", ...) or nil.
-- A verb left out gets the room's usual answer ("You can't take that.").
function on_start(self)
  game.data.spots = game.data.spots or {}
  table.insert(game.data.spots, { obj = self, name = "Bookshelf",
    examine = function() game.data.say("Books about ships, storms and the sea. One is called HIDING PLACES.") end,
    take = function() game.data.say("You open HIDING PLACES. Chapter one: behind paintings. You put it back.") end,
  })
end

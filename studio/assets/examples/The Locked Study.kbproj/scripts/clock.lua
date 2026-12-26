-- One thing in the room: it puts itself on the list game.data.spots with its name and
-- what each verb does. use(item) gets the item you chose ("small key", ...) or nil.
-- A verb left out gets the room's usual answer ("You can't take that.").
function on_start(self)
  game.data.spots = game.data.spots or {}
  table.insert(game.data.spots, { obj = self, name = "Clock",
    examine = function() game.data.say("A tall clock. It has stopped at 7:31.") end,
    take = function() game.data.say("It is fixed to the wall.") end,
    use = function(item) game.data.say("You can't find the key to wind it.") end,
  })
end

-- One thing in the room: it puts itself on the list game.data.spots with its name and
-- what each verb does. use(item) gets the item you chose ("small key", ...) or nil.
-- A verb left out gets the room's usual answer ("You can't take that.").
function on_start(self)
  game.data.spots = game.data.spots or {}
  table.insert(game.data.spots, { obj = self, name = "Fern",
    examine = function()
      if game.var("small key") == 0 then game.data.say("A fern in a pot. Something glints in the soil.")
      else game.data.say("A fern that needs water.") end
    end,
    take = function()
      if game.var("small key") == 0 then
        game.set_var("small key", 1)
        game.sound("get")
        game.data.say("You dig in the soil and find a small key!")
      else
        game.data.say("The pot is too heavy to carry around.")
      end
    end,
    use = function(item) game.data.say("There is nothing to water it with.") end,
  })
end

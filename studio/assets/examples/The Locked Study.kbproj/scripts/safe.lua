-- One thing in the room: it puts itself on the list game.data.spots with its name and
-- what each verb does. use(item) gets the item you chose ("small key", ...) or nil.
-- A verb left out gets the room's usual answer ("You can't take that.").
-- the safe is only there once the painting is moved (shown); using it asks for three numbers
function on_start(self)
  game.data.spots = game.data.spots or {}
  table.insert(game.data.spots, { obj = self, name = "Safe",
    shown = function() return game.data.painting_moved end,
    examine = function() game.data.say("A small safe with a lock of three numbers.") end,
    take = function() game.data.say("It is built into the wall.") end,
    use = function(item)
      if game.var("brass key") > 0 then game.data.say("The safe is empty.") return end
      if item then game.data.say("The safe has no keyhole, only numbers.") return end
      game.data.ask_code(function(code)
        if code == 731 then
          game.set_var("brass key", 1)
          game.sound("open")
          game.data.say("Click! The safe opens. Inside is a heavy brass key.")
        else
          game.sound("wrong")
          game.data.say("The handle won't turn. Not " .. string.format("%03d", code) .. ".")
        end
      end)
    end,
  })
end

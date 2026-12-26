-- The seal keeps the shrine's gate shut until the hero brings the key. Then the gate
-- tiles are taken off the map; the variable "gate open" keeps it open after that.
local GATE = 6   -- the gate tile's number in the tile set

local function open_gate(self)
  while true do
    local x, y = game.find_tile(GATE)
    if not x then break end
    game.set_tile(x // 16, y // 16, -1)
  end
  game.remove(self)
end

function on_start(self)
  if game.var("gate open") > 0 then open_gate(self) end
end

function on_touch(self, hero)
  if game.var("key") == 0 then
    game.message("A seal. It needs a key.", 2)
    return
  end
  game.set_var("gate open", 1)
  game.sound("gate")
  game.shake(0.4)
  game.message("The gate grinds open!", 3)
  game.log("glade: gate open")
  open_gate(self)
end

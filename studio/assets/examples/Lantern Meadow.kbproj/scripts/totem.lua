-- Totem: keeps the gate shut until every seed on this map has been picked up, then removes the gate tiles.

local GATE = 10        -- the gate tile's number in the tile set (its number in the tile set editor)

function on_update(self)
    if self.opened or #game.objects("seed") > 0 then return end
    self.opened = true
    -- game.find_tile gives the pixel at the bottom middle of a cell with that tile, or nothing
    while true do
        local x, y = game.find_tile(GATE)
        if not x then break end
        game.set_tile(x // 16, y // 16, -1)   -- -1: an empty cell
    end
    game.message("The gate is open!", 3)
    game.sound("gate")
end

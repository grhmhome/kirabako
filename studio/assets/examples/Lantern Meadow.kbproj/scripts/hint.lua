-- Custom tile flag "hint": signposts that show a message when the player walks past.
-- A tile flag script can have on_touch, on_stand and on_leave; this one only needs on_touch.
-- tile.x and tile.y are the sign's cell, so one script can say something different at each sign.

local HINTS = {
    ["Meadow"] = {
        [3] = "Arrows run. A jumps.",
        [21] = "Planks hold you from above",
        [38] = "Hold Up on a ladder to climb",
    },
    ["Moonlit Pond"] = {
        [3] = "Water: tap A to swim up",
        [19] = "Ice is slippery!",
        [32] = "Bounce on the mushroom",
    },
    ["Lantern Tower"] = {
        [4] = "Find every seed to open the gate",
    },
    ["Lantern Garden"] = {
        [4] = "Seen from above: walk anywhere",
    },
}

function on_touch(actor, tile)
    if actor ~= game.player then return end      -- enemies walk past signs too
    local map = HINTS[game.map_name()]
    local text = map and map[tile.x]
    if text then game.message(text, 3) end
end

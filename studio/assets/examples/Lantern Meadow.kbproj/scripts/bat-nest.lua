-- Bat nest: lets a bat out every few seconds while fewer than two are flying.
-- game.objects("bat") lists the bats still in the game; game.spawn makes a new one.

local EVERY = 5 * 60        -- frames between bats (the game runs 60 frames a second)
local MOST = 2              -- bats out at once

function on_start(self)
    self.timer = 2 * 60     -- the first one comes out after two seconds
end

function on_update(self)
    self.timer = self.timer - 1
    if self.timer > 0 then return end
    self.timer = EVERY
    if #game.objects("bat") < MOST then
        game.spawn("bat", self.x, self.y - 4)
    end
end

-- Lantern: dark until the player touches it, then lit for good (+5 points).
-- Its sprite has a "dark" animation (chosen as Still) and a "lit" one (chosen as Moving). The game shows
-- the Moving animation while self.moving is true, so the script just sets it.

function on_start(self)
    self.lit = false
end

function on_update(self)
    self.moving = self.lit
end

function on_touch(self, player)
    if self.lit then return end
    self.lit = true
    game.add_score(5)
    game.add_var("lanterns", 1)   -- a variable (Game tab, Variables): shown on screen and on the end screen
    game.message("Lantern lit! +5", 2)
    game.sound("lantern")   -- a sound effect made on the Sound tab
end

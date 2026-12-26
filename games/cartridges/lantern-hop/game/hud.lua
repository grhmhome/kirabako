-- Lantern Hop: the status bar (a separate module, loaded with require("hud")).
local hud = {}

function hud.draw(game)
  kb.rectfill(0, 0, kb.W, 12, 0)
  kb.text("LV" .. game.level, 4, 2, 3)
  kb.text(("SPARKS %d/%d"):format(game.sparks, game.sparks_total), 40, 2, 4)
  kb.text(("%05d"):format(game.score), 150, 2, 4)
  for i = 1, game.lives do
    kb.circfill(kb.W - 8 * i, 5, 2, 4)
  end
end

return hud

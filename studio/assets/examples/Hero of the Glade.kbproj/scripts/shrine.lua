-- The shrine: a few seconds after the guardian falls, the game is won.
function on_update(self)
  local t = game.data.guardian_down
  if t then
    game.data.guardian_down = t + 1 / 60
    if t > 2 then game.win() end
  end
end
function on_hud(self)
  for _, g in ipairs(game.objects("guardian")) do
    kb.text("GUARDIAN", 92, 4, 4)
    kb.rect(70, 14, 100, 5, 4)
    kb.rectfill(71, 15, math.floor(98 * g.hp / 12), 3, 3)
  end
  if game.data.guardian_down then kb.textc("THE GLADE IS SAFE!", 120, 100, 4) end
end

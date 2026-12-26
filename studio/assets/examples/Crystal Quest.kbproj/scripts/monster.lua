-- A monster on the map: walking into it starts a battle with its group (the "battle"
-- object's script runs the fight; when the party wins, it removes this object).
-- Starting the battle freezes the game, so the monster's touch does not hurt the party.
function on_touch(self, hero)
  if game.frozen() then return end
  game.data.start_battle(self)
end

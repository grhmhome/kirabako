-- The inn: walking in heals the party.
function on_touch(self, hero)
  game.data.rest()
  game.sound("heal")
  game.message("You rest at the inn. Everyone is well again.", 3)
end

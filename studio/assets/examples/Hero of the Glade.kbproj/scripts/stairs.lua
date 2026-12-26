-- Stairs: walking onto them goes to another place (game.go_map). The cave's stairs
-- remember where they are, so coming back up puts the hero next to them.
function on_touch(self, hero)
  if self.type == "cave stairs" then
    game.data.back_x, game.data.back_y = self.x + 20, self.y
    game.sound("stairs")
    game.log("glade: into the cave")
    game.go_map("Cave")
  elseif self.type == "stairs up" then
    game.sound("stairs")
    game.log("glade: back to the glade")
    game.go_map("Glade")
    if game.data.back_x then game.player.x, game.player.y = game.data.back_x, game.data.back_y end
  else
    game.sound("stairs")
    game.log("glade: into the shrine")
    game.go_map("Shrine")
  end
end

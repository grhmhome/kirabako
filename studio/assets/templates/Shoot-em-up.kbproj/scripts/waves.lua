-- The waves: an invisible object that sends enemies from the top, more often as the
-- score grows. (The score and lives at the top are drawn by the Studio for you.)
function on_start(self)
  self.hidden = true        -- not drawn: it only sends the enemies
  self.next = kb.time() + 1.5
end

function on_update(self)
  if kb.time() >= self.next then
    game.spawn("saucer", kb.rndi(40, 200), -10)
    local every = math.max(0.35, 1.2 - game.score() / 300)   -- seconds between enemies
    self.next = kb.time() + every
  end
end

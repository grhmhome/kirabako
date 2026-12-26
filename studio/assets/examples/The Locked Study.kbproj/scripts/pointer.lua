-- The pointer is a top-down player, which turns to face the way it moves. A pointer
-- should always point the same way, so this puts it back facing right every frame
-- (on_update runs after the moving, before the drawing).
function on_update(self) self.face = 1 end

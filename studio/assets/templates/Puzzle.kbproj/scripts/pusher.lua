-- The puzzle: push every crate onto a spot. All of it is here, in the player's script.
-- The player moves one square for each press; walking into a crate pushes it, unless
-- a wall or another crate is behind it. B starts the puzzle again.
local SIZE = 16                 -- one square, in pixels (the tile size)
local done_at = nil             -- when the puzzle was solved

-- which square an object is on (objects stand at the bottom middle of their square)
local function square(o) return (o.x - SIZE // 2) // SIZE, (o.y - SIZE + 1) // SIZE end
local function put(o, sx, sy) o.x, o.y = sx * SIZE + SIZE // 2, sy * SIZE + SIZE - 1 end

local function wall(sx, sy) return game.get_tile(sx, sy) >= 0 end   -- anything on the main layer
local function crate_at(sx, sy)
  for _, c in ipairs(game.objects("crate")) do
    local cx, cy = square(c)
    if cx == sx and cy == sy then return c end
  end
end

local function solved()
  for _, s in ipairs(game.objects("spot")) do
    if not crate_at(square(s)) then return false end
  end
  return true
end

function on_start(self)
  game.set_var("moves", 0)
  done_at = nil
end

function on_update(self)
  if done_at then                           -- solved: a moment, then the next puzzle
    if kb.time() - done_at > 1.5 then game.next_map() end
    return
  end
  if kb.btnp("B") then game.go_map(game.map_name()) return end   -- start again
  local dx, dy = 0, 0
  if kb.btnp("LEFT") then dx = -1 elseif kb.btnp("RIGHT") then dx = 1
  elseif kb.btnp("UP") then dy = -1 elseif kb.btnp("DOWN") then dy = 1 end
  if dx == 0 and dy == 0 then return end
  if dx ~= 0 then self.face = dx end
  local sx, sy = square(self)
  local tx, ty = sx + dx, sy + dy           -- where the player wants to go
  if wall(tx, ty) then return end
  local c = crate_at(tx, ty)
  if c then                                 -- a crate: push it if the square behind is free
    if wall(tx + dx, ty + dy) or crate_at(tx + dx, ty + dy) then return end
    put(c, tx + dx, ty + dy)
    game.sound("push")
  else
    game.sound("step")
  end
  put(self, tx, ty)
  game.add_var("moves", 1)
  if solved() then
    done_at = kb.time()
    game.sound("win")
    game.message("Solved in " .. game.var("moves") .. " moves!", 2)
    game.log("puzzle: solved " .. game.map_name())
  end
end

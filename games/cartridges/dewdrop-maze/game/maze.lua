-- Dewdrop Maze: loading mazes and finding paths through them.
local M = {}

M.W, M.H, M.TILE = 28, 26, 8

-- direction numbers: 1 up, 2 left, 3 down, 4 right (moths prefer them in this order when tied)
M.DX = { 0, -1, 0, 1 }
M.DY = { -1, 0, 1, 0 }
M.REVERSE = { 3, 4, 1, 2 }

-- hedge tile for a wall cell: which neighbours are hedge too (N=1, E=2, S=4, W=8) → sheet cell 0..15
local function hedge_mask(walls, x, y)
  local function wall(cx, cy)
    if cx < 0 or cy < 0 or cx >= M.W or cy >= M.H then return true end
    return walls[cy * M.W + cx]
  end
  return (wall(x, y - 1) and 1 or 0) + (wall(x + 1, y) and 2 or 0) + (wall(x, y + 1) and 4 or 0) + (wall(x - 1, y) and 8 or 0)
end

-- Parse a maze text file (legend in games/tools/make_dewdrop_maze_assets.py).
function M.load(path)
  local text = kb.read(path)
  local z = { walls = {}, items = {}, door = {}, nest = {}, tunnel = {}, dews = 0 }
  local y = 0
  for line in text:gmatch("[^\n]+") do
    if y >= M.H then break end
    assert(#line == M.W, path .. ": every row must be " .. M.W .. " characters (row " .. (y + 1) .. ")")
    for x = 0, M.W - 1 do
      local c, i = line:sub(x + 1, x + 1), y * M.W + x
      z.walls[i] = c == "#"
      if c == "." then z.items[i] = 1; z.dews = z.dews + 1
      elseif c == "o" then z.items[i] = 2; z.dews = z.dews + 1
      elseif c == "-" then z.door[i] = true
      elseif c == "n" then z.nest[i] = true
      elseif c == "T" then z.tunnel[i] = true
      elseif c == "P" then z.start = { x = x, y = y } end
    end
    y = y + 1
  end
  assert(y == M.H and z.start, path .. ": incomplete maze")
  -- the background: hedges with rounded edges, and the nest door
  z.map = kb.new_map(M.W, M.H, M.TILE, M.TILE)
  for cy = 0, M.H - 1 do
    for cx = 0, M.W - 1 do
      local i = cy * M.W + cx
      if z.walls[i] then z.map:set(cx, cy, hedge_mask(z.walls, cx, cy))
      elseif z.door[i] then z.map:set(cx, cy, 20) end
    end
  end
  -- the nest: its door column and the tile just outside the door
  for i in pairs(z.door) do
    local dx, dy = i % M.W, i // M.W
    if not z.door_x or dx < z.door_x then z.door_x, z.door_y = dx, dy end
  end
  z.exit = { x = z.door_x, y = z.door_y - 1 }
  z.inside = { x = z.door_x, y = z.door_y + 1 }
  return z
end

function M.wrap(x) return x % M.W end

-- can something stand on this tile? moths may use the door and the nest
function M.open(z, x, y, through_door)
  if y < 0 or y >= M.H then return false end
  local i = y * M.W + (x % M.W)
  if z.walls[i] then return false end
  if (z.door[i] or z.nest[i]) and not through_door then return false end
  return true
end

-- Breadth-first search from (sx, sy). blocked(x, y) may forbid tiles. goal(x, y) → true stops the search.
-- Returns the first direction to take towards the nearest goal, and its distance in tiles.
function M.path(z, sx, sy, goal, blocked)
  local W = M.W
  local start = sy * W + sx
  local first, dist = { [start] = 0 }, { [start] = 0 }
  local queue, head = { start }, 1
  while queue[head] do
    local cur = queue[head]; head = head + 1
    local cx, cy = cur % W, cur // W
    if cur ~= start and goal(cx, cy) then return first[cur], dist[cur] end
    for d = 1, 4 do
      local nx, ny = M.wrap(cx + M.DX[d]), cy + M.DY[d]
      local n = ny * W + nx
      if dist[n] == nil and M.open(z, nx, ny, false) and not (blocked and blocked(nx, ny)) then
        dist[n] = dist[cur] + 1
        first[n] = cur == start and d or first[cur]
        queue[#queue + 1] = n
      end
    end
  end
  return nil
end

return M

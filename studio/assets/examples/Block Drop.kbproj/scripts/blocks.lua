-- Block Drop: the whole game is this script, on the object "game" placed on the map.
-- on_start sets up a new board, on_update (60 times a second) moves the falling block,
-- on_hud draws everything over the map. Buttons: kb.btnp (pressed now), kb.btnrep (repeats while held).

local W, H = 10, 20        -- the board, in cells
local CELL = 10            -- each cell is 10 pixels
local BX, BY = 18, 18      -- where the board is drawn on the screen

-- the seven shapes, drawn in a square; colour 1..4 and whether the colour is dotted
local SHAPES = {
  { n = 4, c = 3, dots = false, rows = { "....", "####", "....", "...." } },
  { n = 2, c = 4, dots = false, rows = { "##", "##" } },
  { n = 3, c = 2, dots = false, rows = { ".#.", "###", "..." } },
  { n = 3, c = 3, dots = true,  rows = { ".##", "##.", "..." } },
  { n = 3, c = 2, dots = true,  rows = { "##.", ".##", "..." } },
  { n = 3, c = 4, dots = true,  rows = { "#..", "###", "..." } },
  { n = 3, c = 1, dots = false, rows = { "..#", "###", "..." } },
}

-- the cells of a shape turned `rot` quarter turns clockwise: a list of {x, y}
local function cells_of(kind, rot)
  local s, out = SHAPES[kind], {}
  for y = 1, s.n do
    for x = 1, s.n do
      if s.rows[y]:sub(x, x) == "#" then
        local cx, cy = x - 1, y - 1
        for _ = 1, rot % 4 do cx, cy = s.n - 1 - cy, cx end
        out[#out + 1] = { cx, cy }
      end
    end
  end
  return out
end

-- ---------------------------------------------------------------- colours for each level
-- Every level has its own five colours. Level 1 uses the map's own palette (the one
-- chosen in the map's settings, "Block Drop" on the Art tab's Colours). From level 2 on,
-- kb.palette switches to one of the console's built-in themes, in this order; after the
-- last one it starts again at the top of the list.
--
-- To change them: put other theme names here (all of them are listed in the console's
-- Lua guide, docs/LUA_API.md: Kawaii, Ocean, Mint, Sunset, Neon, Pocket, Ember, ...), or
-- your own five colours instead of a name, darkest first:
--     { "#11131f", "#3b4a7a", "#d8664f", "#5fc4b0", "#f6efdc" },
-- The game draws with the five slots (0 the background ... 4 the lightest), so any five
-- colours from dark to light look right.
local LEVEL_COLOURS = {
  "Ocean",       -- level 2
  "Mint",        -- level 3
  "Sunset",      -- level 4
  "Grape",       -- level 5
  "Ember",       -- level 6
  "Neon",        -- level 7
  "Pocket",      -- level 8
  "Midnight",    -- level 9 (then Ocean again)
}

local function colours_for(level)
  if level >= 2 then
    kb.palette(LEVEL_COLOURS[(level - 2) % #LEVEL_COLOURS + 1])
  end   -- level 1: the map's palette, which the game sets when the map starts
end

local board, piece, next_kind, bag, fall, clearing, over_t, level, lines

local function fits(kind, rot, px, py)
  for _, c in ipairs(cells_of(kind, rot)) do
    local x, y = px + c[1], py + c[2]
    if x < 0 or x >= W or y >= H then return false end
    if y >= 0 and board[y][x] then return false end
  end
  return true
end

-- shapes come in shuffled sets of seven, so none is missing for long
local function draw_from_bag()
  if #bag == 0 then
    for i = 1, 7 do table.insert(bag, kb.rndi(1, #bag + 1), i) end
  end
  return table.remove(bag)
end

local function new_piece()
  piece = { kind = next_kind, rot = 0, x = 3, y = -1 }
  next_kind = draw_from_bag()
  fall = 0
  if not fits(piece.kind, piece.rot, piece.x, piece.y) then
    over_t = 0                                  -- no room: the game is over
    game.sound("over")
    game.music(nil)
    game.log("blocks: game over, " .. lines .. " lines, score " .. game.score())
  end
end

function on_start(self)
  board = {}
  for y = 0, H - 1 do board[y] = {} end
  bag, lines, level, clearing, over_t = {}, 0, 1, nil, nil
  next_kind = draw_from_bag()
  new_piece()
end

-- the block stops: its cells join the board; full rows flash, then go
local function lock()
  local s = SHAPES[piece.kind]
  for _, c in ipairs(cells_of(piece.kind, piece.rot)) do
    local y = piece.y + c[2]
    if y >= 0 then board[y][piece.x + c[1]] = { c = s.c, dots = s.dots } end
  end
  local full = {}
  for y = 0, H - 1 do
    local n = 0
    for x = 0, W - 1 do if board[y][x] then n = n + 1 end end
    if n == W then full[#full + 1] = y end
  end
  piece = nil
  if #full > 0 then
    clearing = { rows = full, t = 0 }
    game.sound(#full == 4 and "four" or "line")
  else
    game.sound("lock")
    new_piece()
  end
end

local function finish_clearing()
  for _, row in ipairs(clearing.rows) do          -- top to bottom, so each move keeps the others' places
    for y = row, 1, -1 do board[y] = board[y - 1] end
    board[0] = {}
  end
  local n = #clearing.rows
  game.add_score(({ 100, 300, 500, 800 })[n] * level)
  lines = lines + n
  game.set_var("lines", lines)
  game.log("blocks: " .. n .. " lines, " .. lines .. " in all")
  if lines // 10 + 1 > level then
    level = lines // 10 + 1
    game.message("LEVEL " .. level, 1.5)
    game.sound("level")
    colours_for(level)                             -- new colours for the new level
    game.log("blocks: level " .. level)
  end
  clearing = nil
  new_piece()
end

local function try_turn(dir)
  local rot = (piece.rot + dir) % 4
  for _, dx in ipairs({ 0, -1, 1, -2, 2 }) do   -- nudged sideways if it would hit a wall
    if fits(piece.kind, rot, piece.x + dx, piece.y) then
      piece.rot, piece.x = rot, piece.x + dx
      game.sound("turn")
      return
    end
  end
end

function on_update(self)
  if over_t then
    over_t = over_t + 1 / 60
    if over_t > 1.5 then game.end_game() end
    return
  end
  if clearing then
    clearing.t = clearing.t + 1 / 60
    if clearing.t > 0.3 then finish_clearing() end
    return
  end
  if not piece then return end
  if kb.btnrep("LEFT") and fits(piece.kind, piece.rot, piece.x - 1, piece.y) then piece.x = piece.x - 1 game.sound("move") end
  if kb.btnrep("RIGHT") and fits(piece.kind, piece.rot, piece.x + 1, piece.y) then piece.x = piece.x + 1 game.sound("move") end
  if kb.btnp("A") then try_turn(1) end
  if kb.btnp("B") then try_turn(-1) end
  if kb.btnp("UP") then                       -- straight down
    local d = 0
    while fits(piece.kind, piece.rot, piece.x, piece.y + 1) do piece.y = piece.y + 1 d = d + 1 end
    game.add_score(2 * d)
    game.sound("drop")
    lock()
    return
  end
  local wait = math.max(0.06, 0.8 - (level - 1) * 0.07)   -- seconds a row; faster each level
  if kb.btn("DOWN") then wait = 0.04 end
  fall = fall + 1 / 60
  if fall >= wait then
    fall = 0
    if fits(piece.kind, piece.rot, piece.x, piece.y + 1) then
      piece.y = piece.y + 1
      if kb.btn("DOWN") then game.add_score(1) end
    else
      lock()
    end
  end
end

-- ---------------------------------------------------------------- drawing
local function cell(sx, sy, c, dots, size)
  size = size or CELL
  if dots then kb.fillp(kb.dither(5), 0) end
  kb.rectfill(sx, sy, size - 1, size - 1, c)
  kb.fillp()
  kb.line(sx, sy, sx + size - 2, sy, 4)               -- a light top edge
  kb.line(sx + size - 2, sy + 1, sx + size - 2, sy + size - 2, 0)
end

local function draw_shape(kind, rot, sx, sy, size, ghost)
  local s = SHAPES[kind]
  for _, c in ipairs(cells_of(kind, rot)) do
    local x, y = sx + c[1] * size, sy + c[2] * size
    if ghost then kb.rect(x, y, size - 1, size - 1, 1) else cell(x, y, s.c, s.dots, size) end
  end
end

function on_hud(self)
  kb.rectfill(BX - 3, BY - 3, W * CELL + 5, H * CELL + 5, 1)
  kb.rectfill(BX - 1, BY - 1, W * CELL + 1, H * CELL + 1, 0)
  for y = 0, H - 1 do
    local flashing = false
    if clearing then for _, r in ipairs(clearing.rows) do if r == y then flashing = true end end end
    for x = 0, W - 1 do
      local b = board[y][x]
      if flashing then
        if math.floor(clearing.t * 20) % 2 == 0 then kb.rectfill(BX + x * CELL, BY + y * CELL, CELL - 1, CELL - 1, 4) end
      elseif b then
        cell(BX + x * CELL, BY + y * CELL, over_t and 1 or b.c, b.dots)
      end
    end
  end
  if piece then
    local gy = piece.y                                  -- where it would land
    while fits(piece.kind, piece.rot, piece.x, gy + 1) do gy = gy + 1 end
    kb.clip(BX, BY, W * CELL, H * CELL)
    draw_shape(piece.kind, piece.rot, BX + piece.x * CELL, BY + gy * CELL, CELL, true)
    draw_shape(piece.kind, piece.rot, BX + piece.x * CELL, BY + piece.y * CELL, CELL, false)
    kb.clip()
  end
  -- the panel on the right
  local px = BX + W * CELL + 14
  kb.text("NEXT", px, BY, 4)
  kb.rectfill(px, BY + 10, 44, 34, 0)
  kb.rect(px, BY + 10, 44, 34, 1)
  draw_shape(next_kind, 0, px + 6, BY + 16, 8, false)
  kb.text("SCORE", px, BY + 56, 3)
  kb.text(tostring(game.score()), px, BY + 66, 4)
  kb.text("LINES", px, BY + 84, 3)
  kb.text(tostring(lines), px, BY + 94, 4)
  kb.text("LEVEL", px, BY + 112, 3)
  kb.text(tostring(level), px, BY + 122, 4)
  kb.text("< > move", px, BY + 150, 3)
  kb.text("A B turn", px, BY + 160, 3)
  kb.text("UP drop", px, BY + 170, 3)
  kb.text("DOWN fast", px, BY + 180, 3)
  if over_t then
    kb.rectfill(BX + 4, BY + 84, W * CELL - 8, 30, 0)
    kb.rect(BX + 4, BY + 84, W * CELL - 8, 30, 4)
    kb.textc("GAME OVER", BX + W * CELL // 2, BY + 95, 4)
  end
end

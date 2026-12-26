/* Example "Block Drop": a falling-blocks puzzle. The whole game is one Lua script on one object; the map is only
 * a background. Shows: a game made almost entirely in a script (on_start, on_update, on_hud), game.add_score,
 * variables in the end screen, game.end_game, project sounds from a script, a tune with note effects. */
#include "ex_kit.h"
#include "demos.h"

static const char BLOCKS_LUA[] =
"-- Block Drop: the whole game is this script, on the object \"game\" placed on the map.\n"
"-- on_start sets up a new board, on_update (60 times a second) moves the falling block,\n"
"-- on_hud draws everything over the map. Buttons: kb.btnp (pressed now), kb.btnrep (repeats while held).\n"
"\n"
"local W, H = 10, 20        -- the board, in cells\n"
"local CELL = 10            -- each cell is 10 pixels\n"
"local BX, BY = 18, 18      -- where the board is drawn on the screen\n"
"\n"
"-- the seven shapes, drawn in a square; colour 1..4 and whether the colour is dotted\n"
"local SHAPES = {\n"
"  { n = 4, c = 3, dots = false, rows = { \"....\", \"####\", \"....\", \"....\" } },\n"
"  { n = 2, c = 4, dots = false, rows = { \"##\", \"##\" } },\n"
"  { n = 3, c = 2, dots = false, rows = { \".#.\", \"###\", \"...\" } },\n"
"  { n = 3, c = 3, dots = true,  rows = { \".##\", \"##.\", \"...\" } },\n"
"  { n = 3, c = 2, dots = true,  rows = { \"##.\", \".##\", \"...\" } },\n"
"  { n = 3, c = 4, dots = true,  rows = { \"#..\", \"###\", \"...\" } },\n"
"  { n = 3, c = 1, dots = false, rows = { \"..#\", \"###\", \"...\" } },\n"
"}\n"
"\n"
"-- the cells of a shape turned `rot` quarter turns clockwise: a list of {x, y}\n"
"local function cells_of(kind, rot)\n"
"  local s, out = SHAPES[kind], {}\n"
"  for y = 1, s.n do\n"
"    for x = 1, s.n do\n"
"      if s.rows[y]:sub(x, x) == \"#\" then\n"
"        local cx, cy = x - 1, y - 1\n"
"        for _ = 1, rot % 4 do cx, cy = s.n - 1 - cy, cx end\n"
"        out[#out + 1] = { cx, cy }\n"
"      end\n"
"    end\n"
"  end\n"
"  return out\n"
"end\n"
"\n"
"-- ---------------------------------------------------------------- colours for each level\n"
"-- Every level has its own five colours. Level 1 uses the map's own palette (the one\n"
"-- chosen in the map's settings, \"Block Drop\" on the Art tab's Colours). From level 2 on,\n"
"-- kb.palette switches to one of the console's built-in themes, in this order; after the\n"
"-- last one it starts again at the top of the list.\n"
"--\n"
"-- To change them: put other theme names here (all of them are listed in the console's\n"
"-- Lua guide, docs/LUA_API.md: Kawaii, Ocean, Mint, Sunset, Neon, Pocket, Ember, ...), or\n"
"-- your own five colours instead of a name, darkest first:\n"
"--     { \"#11131f\", \"#3b4a7a\", \"#d8664f\", \"#5fc4b0\", \"#f6efdc\" },\n"
"-- The game draws with the five slots (0 the background ... 4 the lightest), so any five\n"
"-- colours from dark to light look right.\n"
"local LEVEL_COLOURS = {\n"
"  \"Ocean\",       -- level 2\n"
"  \"Mint\",        -- level 3\n"
"  \"Sunset\",      -- level 4\n"
"  \"Grape\",       -- level 5\n"
"  \"Ember\",       -- level 6\n"
"  \"Neon\",        -- level 7\n"
"  \"Pocket\",      -- level 8\n"
"  \"Midnight\",    -- level 9 (then Ocean again)\n"
"}\n"
"\n"
"local function colours_for(level)\n"
"  if level >= 2 then\n"
"    kb.palette(LEVEL_COLOURS[(level - 2) % #LEVEL_COLOURS + 1])\n"
"  end   -- level 1: the map's palette, which the game sets when the map starts\n"
"end\n"
"\n"
"local board, piece, next_kind, bag, fall, clearing, over_t, level, lines\n"
"\n"
"local function fits(kind, rot, px, py)\n"
"  for _, c in ipairs(cells_of(kind, rot)) do\n"
"    local x, y = px + c[1], py + c[2]\n"
"    if x < 0 or x >= W or y >= H then return false end\n"
"    if y >= 0 and board[y][x] then return false end\n"
"  end\n"
"  return true\n"
"end\n"
"\n"
"-- shapes come in shuffled sets of seven, so none is missing for long\n"
"local function draw_from_bag()\n"
"  if #bag == 0 then\n"
"    for i = 1, 7 do table.insert(bag, kb.rndi(1, #bag + 1), i) end\n"
"  end\n"
"  return table.remove(bag)\n"
"end\n"
"\n"
"local function new_piece()\n"
"  piece = { kind = next_kind, rot = 0, x = 3, y = -1 }\n"
"  next_kind = draw_from_bag()\n"
"  fall = 0\n"
"  if not fits(piece.kind, piece.rot, piece.x, piece.y) then\n"
"    over_t = 0                                  -- no room: the game is over\n"
"    game.sound(\"over\")\n"
"    game.music(nil)\n"
"    game.log(\"blocks: game over, \" .. lines .. \" lines, score \" .. game.score())\n"
"  end\n"
"end\n"
"\n"
"function on_start(self)\n"
"  board = {}\n"
"  for y = 0, H - 1 do board[y] = {} end\n"
"  bag, lines, level, clearing, over_t = {}, 0, 1, nil, nil\n"
"  next_kind = draw_from_bag()\n"
"  new_piece()\n"
"end\n"
"\n"
"-- the block stops: its cells join the board; full rows flash, then go\n"
"local function lock()\n"
"  local s = SHAPES[piece.kind]\n"
"  for _, c in ipairs(cells_of(piece.kind, piece.rot)) do\n"
"    local y = piece.y + c[2]\n"
"    if y >= 0 then board[y][piece.x + c[1]] = { c = s.c, dots = s.dots } end\n"
"  end\n"
"  local full = {}\n"
"  for y = 0, H - 1 do\n"
"    local n = 0\n"
"    for x = 0, W - 1 do if board[y][x] then n = n + 1 end end\n"
"    if n == W then full[#full + 1] = y end\n"
"  end\n"
"  piece = nil\n"
"  if #full > 0 then\n"
"    clearing = { rows = full, t = 0 }\n"
"    game.sound(#full == 4 and \"four\" or \"line\")\n"
"  else\n"
"    game.sound(\"lock\")\n"
"    new_piece()\n"
"  end\n"
"end\n"
"\n"
"local function finish_clearing()\n"
"  for _, row in ipairs(clearing.rows) do          -- top to bottom, so each move keeps the others' places\n"
"    for y = row, 1, -1 do board[y] = board[y - 1] end\n"
"    board[0] = {}\n"
"  end\n"
"  local n = #clearing.rows\n"
"  game.add_score(({ 100, 300, 500, 800 })[n] * level)\n"
"  lines = lines + n\n"
"  game.set_var(\"lines\", lines)\n"
"  game.log(\"blocks: \" .. n .. \" lines, \" .. lines .. \" in all\")\n"
"  if lines // 10 + 1 > level then\n"
"    level = lines // 10 + 1\n"
"    game.message(\"LEVEL \" .. level, 1.5)\n"
"    game.sound(\"level\")\n"
"    colours_for(level)                             -- new colours for the new level\n"
"    game.log(\"blocks: level \" .. level)\n"
"  end\n"
"  clearing = nil\n"
"  new_piece()\n"
"end\n"
"\n"
"local function try_turn(dir)\n"
"  local rot = (piece.rot + dir) % 4\n"
"  for _, dx in ipairs({ 0, -1, 1, -2, 2 }) do   -- nudged sideways if it would hit a wall\n"
"    if fits(piece.kind, rot, piece.x + dx, piece.y) then\n"
"      piece.rot, piece.x = rot, piece.x + dx\n"
"      game.sound(\"turn\")\n"
"      return\n"
"    end\n"
"  end\n"
"end\n"
"\n"
"function on_update(self)\n"
"  if over_t then\n"
"    over_t = over_t + 1 / 60\n"
"    if over_t > 1.5 then game.end_game() end\n"
"    return\n"
"  end\n"
"  if clearing then\n"
"    clearing.t = clearing.t + 1 / 60\n"
"    if clearing.t > 0.3 then finish_clearing() end\n"
"    return\n"
"  end\n"
"  if not piece then return end\n"
"  if kb.btnrep(\"LEFT\") and fits(piece.kind, piece.rot, piece.x - 1, piece.y) then piece.x = piece.x - 1 game.sound(\"move\") end\n"
"  if kb.btnrep(\"RIGHT\") and fits(piece.kind, piece.rot, piece.x + 1, piece.y) then piece.x = piece.x + 1 game.sound(\"move\") end\n"
"  if kb.btnp(\"A\") then try_turn(1) end\n"
"  if kb.btnp(\"B\") then try_turn(-1) end\n"
"  if kb.btnp(\"UP\") then                       -- straight down\n"
"    local d = 0\n"
"    while fits(piece.kind, piece.rot, piece.x, piece.y + 1) do piece.y = piece.y + 1 d = d + 1 end\n"
"    game.add_score(2 * d)\n"
"    game.sound(\"drop\")\n"
"    lock()\n"
"    return\n"
"  end\n"
"  local wait = math.max(0.06, 0.8 - (level - 1) * 0.07)   -- seconds a row; faster each level\n"
"  if kb.btn(\"DOWN\") then wait = 0.04 end\n"
"  fall = fall + 1 / 60\n"
"  if fall >= wait then\n"
"    fall = 0\n"
"    if fits(piece.kind, piece.rot, piece.x, piece.y + 1) then\n"
"      piece.y = piece.y + 1\n"
"      if kb.btn(\"DOWN\") then game.add_score(1) end\n"
"    else\n"
"      lock()\n"
"    end\n"
"  end\n"
"end\n"
"\n"
"-- ---------------------------------------------------------------- drawing\n"
"local function cell(sx, sy, c, dots, size)\n"
"  size = size or CELL\n"
"  if dots then kb.fillp(kb.dither(5), 0) end\n"
"  kb.rectfill(sx, sy, size - 1, size - 1, c)\n"
"  kb.fillp()\n"
"  kb.line(sx, sy, sx + size - 2, sy, 4)               -- a light top edge\n"
"  kb.line(sx + size - 2, sy + 1, sx + size - 2, sy + size - 2, 0)\n"
"end\n"
"\n"
"local function draw_shape(kind, rot, sx, sy, size, ghost)\n"
"  local s = SHAPES[kind]\n"
"  for _, c in ipairs(cells_of(kind, rot)) do\n"
"    local x, y = sx + c[1] * size, sy + c[2] * size\n"
"    if ghost then kb.rect(x, y, size - 1, size - 1, 1) else cell(x, y, s.c, s.dots, size) end\n"
"  end\n"
"end\n"
"\n"
"function on_hud(self)\n"
"  kb.rectfill(BX - 3, BY - 3, W * CELL + 5, H * CELL + 5, 1)\n"
"  kb.rectfill(BX - 1, BY - 1, W * CELL + 1, H * CELL + 1, 0)\n"
"  for y = 0, H - 1 do\n"
"    local flashing = false\n"
"    if clearing then for _, r in ipairs(clearing.rows) do if r == y then flashing = true end end end\n"
"    for x = 0, W - 1 do\n"
"      local b = board[y][x]\n"
"      if flashing then\n"
"        if math.floor(clearing.t * 20) % 2 == 0 then kb.rectfill(BX + x * CELL, BY + y * CELL, CELL - 1, CELL - 1, 4) end\n"
"      elseif b then\n"
"        cell(BX + x * CELL, BY + y * CELL, over_t and 1 or b.c, b.dots)\n"
"      end\n"
"    end\n"
"  end\n"
"  if piece then\n"
"    local gy = piece.y                                  -- where it would land\n"
"    while fits(piece.kind, piece.rot, piece.x, gy + 1) do gy = gy + 1 end\n"
"    kb.clip(BX, BY, W * CELL, H * CELL)\n"
"    draw_shape(piece.kind, piece.rot, BX + piece.x * CELL, BY + gy * CELL, CELL, true)\n"
"    draw_shape(piece.kind, piece.rot, BX + piece.x * CELL, BY + piece.y * CELL, CELL, false)\n"
"    kb.clip()\n"
"  end\n"
"  -- the panel on the right\n"
"  local px = BX + W * CELL + 14\n"
"  kb.text(\"NEXT\", px, BY, 4)\n"
"  kb.rectfill(px, BY + 10, 44, 34, 0)\n"
"  kb.rect(px, BY + 10, 44, 34, 1)\n"
"  draw_shape(next_kind, 0, px + 6, BY + 16, 8, false)\n"
"  kb.text(\"SCORE\", px, BY + 56, 3)\n"
"  kb.text(tostring(game.score()), px, BY + 66, 4)\n"
"  kb.text(\"LINES\", px, BY + 84, 3)\n"
"  kb.text(tostring(lines), px, BY + 94, 4)\n"
"  kb.text(\"LEVEL\", px, BY + 112, 3)\n"
"  kb.text(tostring(level), px, BY + 122, 4)\n"
"  kb.text(\"< > move\", px, BY + 150, 3)\n"
"  kb.text(\"A B turn\", px, BY + 160, 3)\n"
"  kb.text(\"UP drop\", px, BY + 170, 3)\n"
"  kb.text(\"DOWN fast\", px, BY + 180, 3)\n"
"  if over_t then\n"
"    kb.rectfill(BX + 4, BY + 84, W * CELL - 8, 30, 0)\n"
"    kb.rect(BX + 4, BY + 84, W * CELL - 8, 30, 4)\n"
"    kb.textc(\"GAME OVER\", BX + W * CELL // 2, BY + 95, 4)\n"
"  end\n"
"end\n";

static const char *const T_BACK[] = {
    "0000000000000000", "0000000000000000", "0010000000000000", "0000000000000000",
    "0000000000000000", "0000000000000000", "0000000000100000", "0000000000000000",
    "0000000000000000", "0000000000000000", "0000000000000000", "0000100000000000",
    "0000000000000000", "0000000000000010", "0000000000000000", "0000000000000000",
};

static void picture(uint8_t *px, int w, int h, int frame) {
    /* a little stack of blocks, with one falling */
    static const struct { int x, y, c; } B[] = {
        { 0, 5, 3 }, { 1, 5, 3 }, { 2, 5, 2 }, { 3, 5, 2 }, { 4, 5, 4 }, { 5, 5, 4 },
        { 0, 4, 1 }, { 1, 4, 3 }, { 4, 4, 4 }, { 5, 4, 2 }, { 0, 3, 1 }, { 5, 3, 2 },
    };
    for (size_t i = 0; i < sizeof B / sizeof B[0]; i++) {
        ex_rect(px, w, h, B[i].x * 8, B[i].y * 8, 7, 7, B[i].c);
        ex_rect(px, w, h, B[i].x * 8, B[i].y * 8, 7, 1, 4);
    }
    int fy = frame == 0 ? 0 : 1;   /* the T shape, coming down */
    int cells[4][2] = { { 2, 1 }, { 3, 1 }, { 3, 0 }, { 3, 2 } };
    for (int i = 0; i < 4; i++) {
        ex_rect(px, w, h, cells[i][0] * 8, (cells[i][1] + fy) * 8, 7, 7, 2);
        ex_rect(px, w, h, cells[i][0] * 8, (cells[i][1] + fy) * 8, 7, 1, 4);
    }
}

void make_blocks(const char *dir) {
    st_project p;
    st_project_init(&p, "Block Drop");
    ex_tiles_reset();
    snprintf(p.id, sizeof p.id, "studio.block-drop");
    snprintf(p.developer, sizeof p.developer, "Kirabako Studio example");
    snprintf(p.version, sizeof p.version, "1.0.0");
    p.pal[0] = (st_palette){ "Block Drop", { 0x11131f, 0x3b4a7a, 0xd8664f, 0x5fc4b0, 0xf6efdc } };

    if (st_project_add_tileset(&p, "background", 16) != 0) ex_die("cannot add the tile set");
    int t_back = ex_tile(&p, T_BACK, false, NULL);
    static const char *const MAP[] = {
        "...............", "...............", "...............", "...............", "...............",
        "...............", "...............", "...............", "...............", "...............",
        "...............", "...............", "...............", "...............", "......g........",
    };
    int game_obj = ex_object(&p, "game", ST_BEH_NONE, -1, NULL, NULL, "blocks");
    ex_script(&p, "blocks", BLOCKS_LUA);
    ex_key keys[] = { { '.', -1, t_back, -1 }, { 'g', -1, t_back, game_obj } };
    ex_map(&p, "Well", MAP, 15, keys, 2, 0, 0, -1);
    int v = st_project_add_var(&p, "lines", 0);
    if (v < 0) ex_die("cannot add the variable");

    /* sounds */
    /*                name     wave              from  to   att hold decay duty vib  spd arp at vol */
    ex_effect(&p, "move",  ST_WAVE_SQUARE,   440,  440,  0, 10,  30, 50,  0,  0, 0,  0, 25);
    ex_effect(&p, "turn",  ST_WAVE_SQUARE,   660,  880,  0, 15,  40, 25,  0,  0, 0,  0, 30);
    ex_effect(&p, "lock",  ST_WAVE_TRIANGLE, 180,   90,  0, 20,  80, 50,  0,  0, 0,  0, 55);
    ex_effect(&p, "drop",  ST_WAVE_NOISE,    900,  200,  0, 10, 120, 50,  0,  0, 0,  0, 40);
    ex_effect(&p, "line",  ST_WAVE_SQUARE,   784,  784,  0, 60, 220, 50, 10, 60, 5, 60, 45);
    ex_effect(&p, "four",  ST_WAVE_SQUARE,   523, 1046,  0,180, 300, 50, 20, 80,12,120, 50);
    ex_effect(&p, "level", ST_WAVE_TRIANGLE, 392,  784,  0,200, 300, 50, 30, 60, 7,100, 55);
    ex_effect(&p, "over",  ST_WAVE_SAW,      330,   80,  0,300, 600, 50, 40, 40, 0,  0, 50);
    ex_effect(&p, "start", ST_WAVE_SQUARE,   523,  523,  0, 80, 150, 50,  0,  0, 7, 70, 45);
    /* the music: smooth jazz in F (a ii-V-I with a bridge, 16 bars in the form A A' B A''): a triangle melody with
     * vibrato, bends and a trill, a walking bass, soft guide-tone chords off the beat, and a brushed ride cymbal */
    st_tune *t = ex_tune(&p, "Late Night Blocks", 96);
    ex_channel(t, 0, ". . D5 - F5 - A5b - G5~ - - - - - . .  . . E5 - G5 - Bb5 - A5 - G5 - E5~ - - .  F5~ - - - - - - - E5 - C5 - A4 - - .  . . F#4 - A4 - C5 - Eb5b - D5 - C5 - A4 . "
                     "Bb4 - - D5 - - F5 - A5~ - - - G5 - F5 .  E5 - - G5 - - Bb5 - A5 - G5 - E5 - C5 .  A4~ - - - - - - - . . . . C5 - D5 -  E5~ - - - - - - - - - - . . . . . "
                     ". . D5 - F5 - A5 - C6~ - - - A5 - F5 .  . . Db5 - F5 - Ab5 - Gb5 - F5 - Db5 - Bb4 .  C5~ - - - E5 - G5 - B5b - A5 - G5 - E5 .  F#5 - - - D5 - A4 - C5t - - - - - . . "
                     ". . D5 - F5 - A5b - G5~ - - - - - . .  . . E5 - G5 - Bb5 - A5 - G5 - E5~ - - .  F5~ - - - - - - - A4 - C5 - E5 - - .  F5~ - - - - - - - - - - - . . . . ");
    ex_channel(t, 1, "G2 - - . A2 - - . Bb2 - - . B2 - - .  C3 - - . G2 - - . E2 - - . C2 - - .  F2 - - . A2 - - . C3 - - . Eb3 - - .  D3 - - . C3 - - . A2 - - . F#2 - - . "
                     "G2 - - . Bb2 - - . D3 - - . C#3 - - .  C3 - - . Bb2 - - . A2 - - . G2 - - .  F2 - - . G2 - - . A2 - - . C3 - - .  F2 - - . E2 - - . Eb2 - - . D2 - - . "
                     "Bb2 - - . D3 - - . F3 - - . D3 - - .  Eb3 - - . Db3 - - . Bb2 - - . G2 - - .  A2 - - . C3 - - . E3 - - . C3 - - .  D3 - - . C3 - - . A2 - - . F#2 - - . "
                     "G2 - - . A2 - - . Bb2 - - . B2 - - .  C3 - - . G2 - - . E2 - - . C2 - - .  F2 - - . A2 - - . C3 - - . A2 - - .  F2 - - . C3 - - . F2 - - . . . . . ");
    ex_channel(t, 2, ". . Bb3 - - - . .  . . F4 - - - . .  . . Bb3 - - - . .  . . E4 - - - . .  . . A3 - - - . .  . . E4 - - - . .  . . C4 - - - . .  . . F#4 - - - . . "
                     ". . Bb3 - - - . .  . . F4 - - - . .  . . Bb3 - - - . .  . . E4 - - - . .  . . A3 - - - . .  . . E4 - - - . .  . . A3 - - - . .  . . E4 - - - . . "
                     ". . D4 - - - . .  . . A4 - - - . .  . . Db4 - - - . .  . . G4 - - - . .  . . C4 - - - . .  . . G4 - - - . .  . . C4 - - - . .  . . F#4 - - - . . "
                     ". . Bb3 - - - . .  . . F4 - - - . .  . . Bb3 - - - . .  . . E4 - - - . .  . . A3 - - - . .  . . E4 - - - . .  . . A3 - - - . .  . . E4 - - - . . ");
    ex_channel(t, 3, "C2 . . . G5! . . G5! G5! . . . G5! . . G5!  C2 . . . G5! . . G5! G5! . . . G5! . . G5!  C2 . . . G5! . . G5! G5! . . . G5! . . G5!  C2 . . . G5! . . G5! G5! . . . G5! . . G5! "
                     "C2 . . . G5! . . G5! G5! . . . G5! . . G5!  C2 . . . G5! . . G5! G5! . . . G5! . . G5!  C2 . . . G5! . . G5! G5! . . . G5! . . G5!  C2 . . . G5! . . G5! G5! . . . G5! . . G5! "
                     "C2 . . . G5! . . G5! G5! . . . G5! . . G5!  C2 . . . G5! . . G5! G5! . . . G5! . . G5!  C2 . . . G5! . . G5! G5! . . . G5! . . G5!  C2 . . . G5! . . G5! G5! . . . G5! . . G5! "
                     "C2 . . . G5! . . G5! G5! . . . G5! . . G5!  C2 . . . G5! . . G5! G5! . . . G5! . . G5!  C2 . . . G5! . . G5! G5! . . . G5! . . G5!  C2 . . . G5! . . G5! G5! . . . G5! . . G5! ");
    t->wave[0] = ST_WAVE_TRIANGLE;
    t->volume[0] = 55;
    t->decay[0] = 0;
    t->wave[1] = ST_WAVE_TRIANGLE;
    t->volume[1] = 55;
    t->decay[1] = 450;
    t->wave[2] = ST_WAVE_SINE;
    t->volume[2] = 22;
    t->decay[2] = 600;
    t->volume[3] = 18;
    snprintf(p.map[0].music, ST_NAME_MAX, "Late Night Blocks");

    int pic = ex_picture(&p, "title picture", 48, 48, 2, 2, picture);
    ex_card(&p.title, "BLOCK DROP", "Fill a row to clear it", "Press A to start", pic, "play", 3, 0, 0, 4, false, "");
    ex_card(&p.ending, "GAME OVER", "Lines cleared: {lines}", "Press A to play again", pic, "play", 2, 0, 0, 4, true, "");
    /* what the console's Library shows: a description and an icon from a sprite */
    snprintf(p.description, sizeof p.description, "Falling blocks and smooth jazz. Fill a row to clear it; every ten rows the blocks fall faster and the colours change.");
    st_project_icon_from_sprite(&p, pic, 1);
    ex_save(&p, dir);
}

/* Example "The Locked Study": a small point-and-click adventure in one room, with verbs (examine, take, use, and
 * use an item on something; B changes the verb, A does it). Shows: a top-down player used as a pointer (kept facing
 * one way by its script), things to look at as objects whose short scripts put them on a shared list (game.data)
 * with what each verb does, a manager that draws the items, the sentence, a talk box and a code lock (game.freeze
 * while it is open), variables for the items, and game.win. */
#include "ex_kit.h"
#include "demos.h"

static const char ROOM_LUA[] =
"-- The \"room\" object runs the adventure. Every thing you can look at puts itself on the\n"
"-- list game.data.spots (see its own script) with what it does for each verb:\n"
"-- examine, take, use (and use with an item you carry). This script finds the thing\n"
"-- under the pointer, keeps the verb you chose (B changes it), and on A asks the thing\n"
"-- to do it. It also draws the items you carry, the sentence, the talk box and the\n"
"-- safe's code lock.\n"
"\n"
"local hover, talk, talk_t, lock\n"
"local choice = 1          -- which entry of choices() is chosen\n"
"local ITEMS = { \"small key\", \"note\", \"brass key\" }   -- variables, and sprites of the same name\n"
"\n"
"-- what B goes through: the three verbs, then \"use ... on\" with each item you carry\n"
"local function choices()\n"
"  local list = { { verb = \"examine\", text = \"EXAMINE\" }, { verb = \"take\", text = \"TAKE\" },\n"
"                 { verb = \"use\", text = \"USE\" } }\n"
"  for _, it in ipairs(ITEMS) do\n"
"    if game.var(it) > 0 then\n"
"      list[#list + 1] = { verb = \"use\", item = it, text = \"USE \" .. string.upper(it) .. \" ON\" }\n"
"    end\n"
"  end\n"
"  return list\n"
"end\n"
"\n"
"-- what a thing says when it has nothing of its own for a verb\n"
"local DEFAULT = {\n"
"  examine = \"Nothing special.\",\n"
"  take = \"You can't take that.\",\n"
"  use = \"Nothing happens.\",\n"
"}\n"
"\n"
"function on_start(self)\n"
"  game.data.spots = game.data.spots or {}\n"
"  hover, talk, lock, choice = nil, nil, nil, 1\n"
"  -- what the things use to talk\n"
"  game.data.say = function(text, delay) talk, talk_t = text, -(delay or 0) end\n"
"  -- the safe's lock: three numbers, then `done(code)` is called with them\n"
"  game.data.ask_code = function(done)\n"
"    lock = { digits = { 0, 0, 0 }, at = 1, done = done }\n"
"    game.freeze(true)                       -- the pointer stops while the lock is open\n"
"  end\n"
"  game.data.say(\"You wake up in a locked study. Arrows: move. B: change what you do. A: do it.\", 2.2)\n"
"end\n"
"\n"
"local function under_pointer()\n"
"  local p, found = game.player, nil\n"
"  for _, s in ipairs(game.data.spots) do\n"
"    if s.obj.alive and (not s.shown or s.shown()) and game.touching(p, s.obj) then found = s end   -- the last one is on top\n"
"  end\n"
"  return found\n"
"end\n"
"\n"
"function on_update(self)\n"
"  if talk then talk_t = talk_t + 1 / 60 end\n"
"  if lock then\n"
"    local d = lock.digits\n"
"    if kb.btnrep(\"UP\") then d[lock.at] = (d[lock.at] + 1) % 10 game.sound(\"tick\") end\n"
"    if kb.btnrep(\"DOWN\") then d[lock.at] = (d[lock.at] + 9) % 10 game.sound(\"tick\") end\n"
"    if kb.btnp(\"LEFT\") and lock.at > 1 then lock.at = lock.at - 1 end\n"
"    if kb.btnp(\"RIGHT\") and lock.at < 3 then lock.at = lock.at + 1 end\n"
"    if kb.btnp(\"A\") or kb.btnp(\"B\") then\n"
"      local code, done = d[1] * 100 + d[2] * 10 + d[3], lock.done\n"
"      lock = nil\n"
"      game.freeze(false)\n"
"      if kb.btnp(\"A\") then done(code) end\n"
"    end\n"
"    return\n"
"  end\n"
"  local list = choices()\n"
"  if choice > #list then choice = 1 end\n"
"  if kb.btnp(\"B\") then choice = choice % #list + 1 game.sound(\"tick\") end\n"
"  hover = under_pointer()\n"
"  if kb.btnp(\"A\") then\n"
"    if hover then\n"
"      local c = list[choice]\n"
"      game.add_var(\"clicks\", 1)\n"
"      game.log(\"study: \" .. c.text .. \" \" .. hover.name)\n"
"      local f = hover[c.verb]\n"
"      if f then f(c.item)\n"
"      elseif c.item then game.data.say(\"That doesn't work.\")\n"
"      else game.data.say(DEFAULT[c.verb]) end\n"
"    else\n"
"      talk = nil\n"
"    end\n"
"  end\n"
"end\n"
"\n"
"-- splits text into lines that fit `width` pixels\n"
"local function wrap(text, width)\n"
"  local lines, line = {}, \"\"\n"
"  for word in text:gmatch(\"%S+\") do\n"
"    local try = line == \"\" and word or (line .. \" \" .. word)\n"
"    if kb.textwidth(try) > width then lines[#lines + 1] = line line = word else line = try end\n"
"  end\n"
"  if line ~= \"\" then lines[#lines + 1] = line end\n"
"  return lines\n"
"end\n"
"\n"
"function on_hud(self)\n"
"  -- along the top: the items you carry, then the sentence (\"USE SMALL KEY ON Desk\")\n"
"  kb.rectfill(0, 0, 240, 13, 0)\n"
"  local x, list = 4, choices()\n"
"  local c = list[choice] or list[1]\n"
"  for _, it in ipairs(ITEMS) do\n"
"    if game.var(it) > 0 then\n"
"      if c.item == it then kb.rect(x - 2, 0, 12, 12, 4) end   -- the item in use\n"
"      game.draw_sprite(it, 0, x, 2)\n"
"      x = x + 14\n"
"    end\n"
"  end\n"
"  local sentence = c.text .. (hover and (\" \" .. hover.name) or \"\")\n"
"  kb.text(sentence, 236 - kb.textwidth(sentence), 3, hover and 4 or 3)\n"
"  -- the talk box: the words appear a few at a time\n"
"  if talk and talk_t >= 0 then\n"
"    local shown = talk:sub(1, math.floor(talk_t * 50))\n"
"    local lines = wrap(shown, 220)\n"
"    local h = 8 + 10 * #wrap(talk, 220)\n"
"    kb.rectfill(4, 236 - h, 232, h, 0)\n"
"    kb.rect(4, 236 - h, 232, h, 3)\n"
"    for i, l in ipairs(lines) do kb.text(l, 10, 236 - h + 5 + (i - 1) * 10, 4) end\n"
"  end\n"
"  -- the code lock\n"
"  if lock then\n"
"    kb.rectfill(60, 70, 120, 74, 0)\n"
"    kb.rect(60, 70, 120, 74, 3)\n"
"    kb.textc(\"THE SAFE'S LOCK\", 120, 78, 3)\n"
"    for i = 1, 3 do\n"
"      local bx = 78 + (i - 1) * 30\n"
"      kb.rect(bx, 94, 22, 22, i == lock.at and 4 or 1)\n"
"      kb.textc(tostring(lock.digits[i]), bx + 11, 98, 4, 2)\n"
"      if i == lock.at then kb.textc(\"^\", bx + 11, 118, 4) end\n"
"    end\n"
"    kb.textc(\"UP DOWN  A: try  B: leave\", 120, 132, 1)\n"
"  end\n"
"end\n";

static const char POINTER_LUA[] =
"-- The pointer is a top-down player, which turns to face the way it moves. A pointer\n"
"-- should always point the same way, so this puts it back facing right every frame\n"
"-- (on_update runs after the moving, before the drawing).\n"
"function on_update(self) self.face = 1 end\n";

/* each thing: a name, and what each verb does (examine, take, use; use gets the item, or nil) */
static const char SPOT_HEAD[] =
"-- One thing in the room: it puts itself on the list game.data.spots with its name and\n"
"-- what each verb does. use(item) gets the item you chose (\"small key\", ...) or nil.\n"
"-- A verb left out gets the room's usual answer (\"You can't take that.\").\n";

static const char PLANT_LUA[] =
"function on_start(self)\n"
"  game.data.spots = game.data.spots or {}\n"
"  table.insert(game.data.spots, { obj = self, name = \"Fern\",\n"
"    examine = function()\n"
"      if game.var(\"small key\") == 0 then game.data.say(\"A fern in a pot. Something glints in the soil.\")\n"
"      else game.data.say(\"A fern that needs water.\") end\n"
"    end,\n"
"    take = function()\n"
"      if game.var(\"small key\") == 0 then\n"
"        game.set_var(\"small key\", 1)\n"
"        game.sound(\"get\")\n"
"        game.data.say(\"You dig in the soil and find a small key!\")\n"
"      else\n"
"        game.data.say(\"The pot is too heavy to carry around.\")\n"
"      end\n"
"    end,\n"
"    use = function(item) game.data.say(\"There is nothing to water it with.\") end,\n"
"  })\n"
"end\n";

static const char DESK_LUA[] =
"function on_start(self)\n"
"  game.data.spots = game.data.spots or {}\n"
"  table.insert(game.data.spots, { obj = self, name = \"Desk\",\n"
"    examine = function()\n"
"      if game.var(\"note\") > 0 then game.data.say(\"The drawer is empty now. The note said: TIME HOLDS THE ANSWER.\")\n"
"      else game.data.say(\"A writing desk. Its drawer has a small lock.\") end\n"
"    end,\n"
"    take = function() game.data.say(\"Far too heavy.\") end,\n"
"    use = function(item)\n"
"      if game.var(\"note\") > 0 then game.data.say(\"The drawer is empty.\")\n"
"      elseif item == \"small key\" then\n"
"        game.set_var(\"note\", 1)\n"
"        game.sound(\"get\")\n"
"        game.data.say(\"The small key opens the drawer. Inside is a note: TIME HOLDS THE ANSWER.\")\n"
"      elseif item then game.data.say(\"It doesn't fit the drawer's lock.\")\n"
"      else game.data.say(\"The drawer is locked.\") end\n"
"    end,\n"
"  })\n"
"end\n";

static const char CLOCK_LUA[] =
"function on_start(self)\n"
"  game.data.spots = game.data.spots or {}\n"
"  table.insert(game.data.spots, { obj = self, name = \"Clock\",\n"
"    examine = function() game.data.say(\"A tall clock. It has stopped at 7:31.\") end,\n"
"    take = function() game.data.say(\"It is fixed to the wall.\") end,\n"
"    use = function(item) game.data.say(\"You can't find the key to wind it.\") end,\n"
"  })\n"
"end\n";

static const char SHELF_LUA[] =
"function on_start(self)\n"
"  game.data.spots = game.data.spots or {}\n"
"  table.insert(game.data.spots, { obj = self, name = \"Bookshelf\",\n"
"    examine = function() game.data.say(\"Books about ships, storms and the sea. One is called HIDING PLACES.\") end,\n"
"    take = function() game.data.say(\"You open HIDING PLACES. Chapter one: behind paintings. You put it back.\") end,\n"
"  })\n"
"end\n";

static const char RUG_LUA[] =
"function on_start(self)\n"
"  game.data.spots = game.data.spots or {}\n"
"  table.insert(game.data.spots, { obj = self, name = \"Rug\",\n"
"    examine = function() game.data.say(\"A worn rug.\") end,\n"
"    take = function() game.data.say(\"You lift a corner. Only dust under it.\") end,\n"
"  })\n"
"end\n";

static const char PAINTING_LUA[] =
"-- the painting can be taken off the wall: then it is drawn lower down, leaning on the\n"
"-- wall, and the safe behind it can be seen (the safe's script checks painting_moved)\n"
"function on_start(self)\n"
"  game.data.spots = game.data.spots or {}\n"
"  game.data.painting_moved = false\n"
"  table.insert(game.data.spots, { obj = self, name = \"Painting\",\n"
"    examine = function()\n"
"      if game.data.painting_moved then game.data.say(\"A stormy sea. It hid the safe.\")\n"
"      else game.data.say(\"A painting of a stormy sea. It hangs a little crooked.\") end\n"
"    end,\n"
"    take = function()\n"
"      if game.data.painting_moved then game.data.say(\"It's fine where it is now.\") return end\n"
"      game.data.painting_moved = true\n"
"      self.y = self.y + 40\n"
"      self.x = self.x - 34\n"
"      game.sound(\"slide\")\n"
"      game.data.say(\"You lift the painting off its hook... there is a safe behind it!\")\n"
"    end,\n"
"  })\n"
"end\n";

static const char SAFE_LUA[] =
"-- the safe is only there once the painting is moved (shown); using it asks for three numbers\n"
"function on_start(self)\n"
"  game.data.spots = game.data.spots or {}\n"
"  table.insert(game.data.spots, { obj = self, name = \"Safe\",\n"
"    shown = function() return game.data.painting_moved end,\n"
"    examine = function() game.data.say(\"A small safe with a lock of three numbers.\") end,\n"
"    take = function() game.data.say(\"It is built into the wall.\") end,\n"
"    use = function(item)\n"
"      if game.var(\"brass key\") > 0 then game.data.say(\"The safe is empty.\") return end\n"
"      if item then game.data.say(\"The safe has no keyhole, only numbers.\") return end\n"
"      game.data.ask_code(function(code)\n"
"        if code == 731 then\n"
"          game.set_var(\"brass key\", 1)\n"
"          game.sound(\"open\")\n"
"          game.data.say(\"Click! The safe opens. Inside is a heavy brass key.\")\n"
"        else\n"
"          game.sound(\"wrong\")\n"
"          game.data.say(\"The handle won't turn. Not \" .. string.format(\"%03d\", code) .. \".\")\n"
"        end\n"
"      end)\n"
"    end,\n"
"  })\n"
"end\n";

static const char DOOR_LUA[] =
"function on_start(self)\n"
"  game.data.spots = game.data.spots or {}\n"
"  self.open_t = nil\n"
"  table.insert(game.data.spots, { obj = self, name = \"Door\",\n"
"    examine = function() game.data.say(\"A heavy oak door with a brass lock.\") end,\n"
"    take = function() game.data.say(\"You can't take a door.\") end,\n"
"    use = function(item)\n"
"      if self.open_t then return end\n"
"      if item == \"brass key\" then\n"
"        self.open_t = 0\n"
"        game.sound(\"door\")\n"
"        game.data.say(\"The brass key turns. The door swings open. You're free!\")\n"
"      elseif item == \"small key\" then game.data.say(\"The small key is far too small for this lock.\")\n"
"      elseif item then game.data.say(\"That won't open a door.\")\n"
"      else game.data.say(\"You rattle the handle. Locked.\") end\n"
"    end,\n"
"  })\n"
"end\n"
"function on_update(self)\n"
"  if self.open_t then\n"
"    self.open_t = self.open_t + 1 / 60\n"
"    if self.open_t > 2.5 then game.win() end\n"
"  end\n"
"end\n"
"-- open: daylight through the doorway, drawn over the door\n"
"function on_draw(self)\n"
"  if self.open_t then\n"
"    local x, y = self.x - self.ox, self.y - self.oy\n"
"    kb.rectfill(x + 2, y + 2, 20, 38, 4)\n"
"    kb.rectfill(x + 2, y + 2, 4, 38, 3)\n"
"  end\n"
"end\n";

/* ------------------------------------------------------------------ art */
static const char *const POINTER[] = {
    "0...........", "040.........", "0440........", "04440.......", "044440......", "0444440.....",
    "04444440....", "044444440...", "0444440000..", "04404440....", "040.04440...", "00..04440...",
    "0....0440...", ".....000....",
};
static const char *const SMALL_KEY[] = {
    "..333...", ".3...3..", ".3...3..", "..333...", "...3....", "...33...", "...3....", "...33...",
};
static const char *const BRASS_KEY[] = {
    ".4444...", "43..34..", "43..34..", ".4444...", "..44....", "..444...", "..44....", "..444...",
};
static const char *const NOTE[] = {
    "44444...", "41114...", "44444...", "41414...", "44444...", "41144...", "44444...", "........",
};
static const char *const T_WALL[] = {
    "1111111111111111", "1211111112111111", "1111111111111111", "1111111111111111",
    "1111211111111211", "1111111111111111", "1111111111111111", "1111111211111111",
    "1111111111111111", "1112111111111111", "1111111111112111", "1111111111111111",
    "1111111111111111", "1111111121111111", "1211111111111111", "1111111111111111",
};
static const char *const T_SKIRT[] = {
    "2222222222222222", "3333333333333333", "2222222222222222", "2222222222222222",
    "2222222222222222", "2222222222222222", "2222222222222222", "2222222222222222",
    "1111111111111111", "1111111111111111", "2222222222222222", "2222222222222222",
    "2222222222222222", "2222222222222222", "2222222222222222", "0000000000000000",
};
static const char *const T_FLOOR[] = {
    "2222222222232222", "2223222222222222", "2222222222222222", "1111111111111111",
    "2222222221222222", "2222232221222222", "2222222221222232", "1111111111111111",
    "2221222222222222", "2221222232222222", "2221222222222222", "1111111111111111",
    "2222222222222122", "2232222222222122", "2222222222222122", "1111111111111111",
};

static void desk_pic(uint8_t *px, int w, int h, int f) {
    (void)f;
    ex_rect(px, w, h, 0, 0, w, 5, 3);       /* the top */
    ex_rect(px, w, h, 0, 4, w, 1, 1);
    ex_rect(px, w, h, 1, 5, 4, h - 5, 2);   /* legs */
    ex_rect(px, w, h, w - 5, 5, 4, h - 5, 2);
    ex_rect(px, w, h, 7, 6, w - 14, 8, 2);  /* the drawer */
    ex_rect(px, w, h, 7, 6, w - 14, 1, 3);
    ex_rect(px, w, h, w / 2 - 2, 9, 4, 2, 4);
    ex_rect(px, w, h, 2, 1, 6, 2, 4);       /* papers and an inkpot */
    ex_rect(px, w, h, w - 9, 0, 4, 3, 0);
}
static void shelf_pic(uint8_t *px, int w, int h, int f) {
    (void)f;
    ex_rect(px, w, h, 0, 0, w, h, 1);
    ex_rect(px, w, h, 2, 2, w - 4, h - 4, 0);
    for (int s = 0; s < 3; s++) {
        int y = 2 + s * 14;
        for (int b = 0, x = 3; x < w - 4; b++) {
            int bw = 2 + (b * 7 + s * 3) % 3, bh = 9 + (b * 5 + s) % 4;
            ex_rect(px, w, h, x, y + 12 - bh, bw, bh, 2 + (b + s) % 3);
            x += bw + 1;
        }
        ex_rect(px, w, h, 2, y + 12, w - 4, 2, 2);
    }
}
static void painting_pic(uint8_t *px, int w, int h, int f) {
    (void)f;
    ex_rect(px, w, h, 0, 0, w, h, 3);
    ex_rect(px, w, h, 2, 2, w - 4, h - 4, 1);
    for (int x = 2; x < w - 2; x++) {           /* stormy waves */
        int y = h / 2 + (x % 8 < 4 ? x % 4 : 3 - x % 4);
        ex_rect(px, w, h, x, y, 1, h - 2 - y, 2);
        ex_pset(px, w, h, x, y, 4);
    }
    ex_rect(px, w, h, w / 2 - 1, 4, 2, 5, 4);   /* a little ship */
    ex_rect(px, w, h, w / 2 - 4, 9, 8, 2, 0);
}
static void safe_pic(uint8_t *px, int w, int h, int f) {
    (void)f;
    ex_rect(px, w, h, 0, 0, w, h, 0);
    ex_rect(px, w, h, 1, 1, w - 2, h - 2, 1);
    ex_disc(px, w, h, w / 2, h / 2, 4, 3);
    ex_disc(px, w, h, w / 2, h / 2, 1, 0);
    ex_rect(px, w, h, w - 5, 4, 2, h - 8, 3);
}
static void door_pic(uint8_t *px, int w, int h, int f) {
    (void)f;
    ex_rect(px, w, h, 0, 0, w, h, 0);
    ex_rect(px, w, h, 2, 2, w - 4, h - 2, 2);
    ex_rect(px, w, h, 5, 5, w - 10, 14, 1);
    ex_rect(px, w, h, 5, 23, w - 10, 16, 1);
    ex_rect(px, w, h, w - 7, 22, 3, 3, 4);
}
static void plant_pic(uint8_t *px, int w, int h, int f) {
    ex_rect(px, w, h, 3, h - 9, w - 6, 9, 2);
    ex_rect(px, w, h, 2, h - 10, w - 4, 2, 3);
    for (int i = 0; i < 7; i++) {
        int x = 3 + i * 2, top = 2 + (i * 5) % 6;
        for (int y = top; y < h - 10; y++) ex_pset(px, w, h, x + (y - top) / 5 * (i < 3 ? 1 : -1) + (f && y < 6 ? 1 : 0), y, 1 + (i % 2) * 2);
    }
    if (f) ex_pset(px, w, h, 9, h - 11, 4);   /* the glint */
}
static void clock_pic(uint8_t *px, int w, int h, int f) {
    (void)f;
    ex_rect(px, w, h, 3, 0, w - 6, h, 1);
    ex_disc(px, w, h, w / 2, 7, 6, 4);
    ex_disc(px, w, h, w / 2, 7, 5, 3);
    ex_rect(px, w, h, w / 2, 3, 1, 5, 0);            /* the hands: 7:31 */
    ex_rect(px, w, h, w / 2 - 3, 8, 3, 1, 0);
    ex_rect(px, w, h, w / 2 - 1, 16, 2, 6, 3);       /* the pendulum */
    ex_disc(px, w, h, w / 2, 22, 2, 4);
}
static void rug_pic(uint8_t *px, int w, int h, int f) {
    (void)f;
    ex_rect(px, w, h, 0, 0, w, h, 2);
    ex_rect(px, w, h, 2, 2, w - 4, h - 4, 1);
    ex_rect(px, w, h, 4, 4, w - 8, h - 8, 2);
    for (int x = 6; x < w - 6; x += 4) ex_rect(px, w, h, x, h / 2 - 1, 2, 2, 3);
}
static void title_pic(uint8_t *px, int w, int h, int f) {
    ex_rect(px, w, h, 0, 0, w, h, 1);
    ex_rect(px, w, h, 0, h - 10, w, 10, 2);
    ex_rect(px, w, h, 22, 6, 20, 32, 0);              /* a door, a little open */
    ex_rect(px, w, h, 24, 8, 16, 30, 2);
    if (f) ex_rect(px, w, h, 38, 8, 2, 30, 4);
    ex_rect(px, w, h, 36, 22, 2, 2, 4);
    ex_disc(px, w, h, 10, 12, 5, 3);                  /* the clock */
    ex_disc(px, w, h, 10, 12, 4, 4);
    ex_rect(px, w, h, 10, 9, 1, 4, 0);
    ex_rect(px, w, h, 52, 30, 4, 8, 2);               /* the fern */
    for (int i = 0; i < 4; i++) ex_rect(px, w, h, 50 + i * 2, 22 + i, 1, 8 - i, 3);
}

void make_study(const char *dir) {
    st_project p;
    st_project_init(&p, "The Locked Study");
    ex_tiles_reset();
    snprintf(p.id, sizeof p.id, "studio.locked-study");
    snprintf(p.developer, sizeof p.developer, "Kirabako Studio example");
    snprintf(p.version, sizeof p.version, "1.0.0");
    p.pal[0] = (st_palette){ "Study", { 0x1d1418, 0x5c3b33, 0xa96c46, 0xe2ba7a, 0xfcf4e5 } };

    int s_pointer = ex_sprite(&p, "pointer", 12, 14, 1, 1, POINTER);
    p.spr[s_pointer].ox = 1;
    p.spr[s_pointer].oy = 1;
    ex_hitbox(&p.spr[s_pointer], 0, 0, 3, 3);
    ex_sprite(&p, "small key", 8, 8, 1, 1, SMALL_KEY);
    ex_sprite(&p, "brass key", 8, 8, 1, 1, BRASS_KEY);
    ex_sprite(&p, "note", 8, 8, 1, 1, NOTE);
    int s_desk = ex_picture(&p, "desk", 40, 22, 1, 1, desk_pic);
    int s_shelf = ex_picture(&p, "bookshelf", 32, 46, 1, 1, shelf_pic);
    int s_painting = ex_picture(&p, "painting", 30, 20, 1, 1, painting_pic);
    int s_safe = ex_picture(&p, "safe", 18, 16, 1, 1, safe_pic);
    int s_door = ex_picture(&p, "door", 24, 42, 1, 1, door_pic);
    int s_plant = ex_picture(&p, "fern", 20, 30, 2, 2, plant_pic);
    int s_clock = ex_picture(&p, "clock", 16, 26, 1, 1, clock_pic);
    int s_rug = ex_picture(&p, "rug", 56, 20, 1, 1, rug_pic);

    if (st_project_add_tileset(&p, "study", 16) != 0) ex_die("cannot add the tile set");
    int t_wall = ex_tile(&p, T_WALL, false, NULL);
    int t_skirt = ex_tile(&p, T_SKIRT, false, NULL);
    int t_floor = ex_tile(&p, T_FLOOR, false, NULL);

    char code[4096];
    struct { const char *name, *lua; int sprite; } spots[] = {
        { "rug", RUG_LUA, s_rug }, { "desk", DESK_LUA, s_desk }, { "bookshelf", SHELF_LUA, s_shelf },
        { "safe", SAFE_LUA, s_safe }, { "painting", PAINTING_LUA, s_painting }, { "door", DOOR_LUA, s_door },
        { "fern", PLANT_LUA, s_plant }, { "clock", CLOCK_LUA, s_clock },
    };
    int ospot[8];
    for (int i = 0; i < 8; i++) {
        snprintf(code, sizeof code, "%s%s", SPOT_HEAD, spots[i].lua);
        ex_script(&p, spots[i].name, code);
        ospot[i] = ex_object(&p, spots[i].name, ST_BEH_NONE, spots[i].sprite, NULL, NULL, spots[i].name);
    }
    ex_script(&p, "room", ROOM_LUA);
    int o_room = ex_object(&p, "room", ST_BEH_NONE, -1, NULL, NULL, "room");
    ex_script(&p, "pointer", POINTER_LUA);
    int o_pointer = ex_object(&p, "pointer", ST_BEH_TOPDOWN, s_pointer, NULL, NULL, "pointer");
    p.obj[o_pointer].speed = 100;

    /* the room: wall at the top, the skirting board, the floor; things stand on the bottom of their cell */
    static const char *const MAP[] = {
        "R..............", "WWWWWWWWWWWWWWW", "WWWWWWWWWWWWWWW", "WWWWWWWWWWWWWWW", "WWWWWWWWWWWWWWW",
        "WWWWWWWWWWWWWWW", "WWWWWWWWWWWWWWW", "SSSSSSSSSSSSSSS", "FFFFFFFFFFFFFFF", "FFFFFFFFFFFFFFF",
        "FFFFFFFFFFFFFFF", "FFFFFFFFFFFFFFF", "FFFFFFFFFFFFFFF", "FFFFFFFFFFFFFFF", "FFFFFFFFFFFFFFF",
    };
    ex_key keys[] = { { '.', -1, t_wall, -1 }, { 'R', -1, t_wall, o_room }, { 'W', -1, t_wall, -1 },
                      { 'S', -1, t_skirt, -1 }, { 'F', -1, t_floor, -1 } };
    int m = ex_map(&p, "Study", MAP, 15, keys, 5, 0, 0, -1);
    /* the things, placed by hand (x, y: where each one's bottom middle is) */
    struct { int obj, x, y; } things[] = {
        { ospot[2], 36, 127 },  /* bookshelf */  { ospot[7], 80, 90 },    /* clock */
        { ospot[3], 128, 84 },  /* safe */       { ospot[4], 128, 86 },   /* painting, over the safe */
        { ospot[5], 204, 127 }, /* door */       { ospot[0], 120, 196 },  /* rug */
        { ospot[1], 70, 170 },  /* desk */       { ospot[6], 190, 176 },  /* fern */
        { o_pointer, 120, 150 },
    };
    for (size_t i = 0; i < sizeof things / sizeof things[0]; i++)
        if (st_map_add_instance(&p.map[m], things[i].obj, things[i].x, things[i].y) < 0) ex_die("too many objects");
    (void)o_room;
    for (int i = 0; i < 3; i++) {
        static const char *const items[3] = { "small key", "note", "brass key" };
        if (st_project_add_var(&p, items[i], 0) < 0) ex_die("cannot add a variable");
    }
    if (st_project_add_var(&p, "clicks", 0) < 0) ex_die("cannot add a variable");

    /*                 name     wave              from  to   att hold decay duty vib spd arp at  vol */
    ex_effect(&p, "get",   ST_WAVE_SQUARE,   660,  660,  0,  60, 200, 50,  0,  0,  5, 70, 40);
    ex_effect(&p, "tick",  ST_WAVE_SQUARE,  1200, 1200,  0,   5,  20, 30,  0,  0,  0,  0, 25);
    ex_effect(&p, "slide", ST_WAVE_NOISE,    300,  150, 40, 120, 200, 50,  0,  0,  0,  0, 30);
    ex_effect(&p, "open",  ST_WAVE_TRIANGLE, 330,  660,  0, 150, 350, 50, 20, 50,  7,120, 55);
    ex_effect(&p, "wrong", ST_WAVE_SQUARE,   200,  150,  0, 100, 100, 50,  0,  0,  0,  0, 35);
    ex_effect(&p, "door",  ST_WAVE_SAW,      110,   70, 30, 400, 500, 50, 30, 30,  0,  0, 45);
    ex_effect(&p, "start", ST_WAVE_TRIANGLE, 440,  440,  0, 100, 200, 50,  0,  0,  5, 90, 45);
    ex_effect(&p, "win",   ST_WAVE_TRIANGLE, 523,  523,  0, 300, 600, 50, 20, 50, 12,200, 50);

    st_tune *t = ex_tune(&p, "Quiet Study", 84);
    ex_channel(t, 0, "E4~ - - -  G4 - A4 -  B4~ - - -  A4 - G4 -  E4~ - - -  D4 - E4 -  G4~ - - -  - - . . "
                     "E4~ - - -  G4 - A4 -  B4~ - - -  D5 - B4 -  A4~ - - -  G4 - E4 -  E4~ - - -  - - . . ");
    ex_channel(t, 1, "E3 - - -  - - - -  C3 - - -  - - - -  A2 - - -  - - - -  B2 - - -  - - - - "
                     "E3 - - -  - - - -  C3 - - -  - - - -  A2 - - -  - - - -  E3 - - -  - - - - ");
    ex_channel(t, 2, "G4e . . .  . . . .  E4e . . .  . . . .  C4e . . .  . . . .  D#4e . . .  . . . . "
                     "G4e . . .  . . . .  E4e . . .  . . . .  C4e . . .  . . . .  G4e . . .  . . . . ");
    t->wave[0] = ST_WAVE_TRIANGLE;
    t->volume[0] = 50;
    t->wave[1] = ST_WAVE_SINE;
    t->volume[1] = 50;
    t->wave[2] = ST_WAVE_SINE;
    t->volume[2] = 25;
    t->volume[3] = 0;
    snprintf(p.map[0].music, ST_NAME_MAX, "Quiet Study");

    int pic = ex_picture(&p, "title picture", 64, 44, 2, 1, title_pic);
    ex_card(&p.title, "THE LOCKED STUDY", "B: change verb. A: do it.", "Press A to start", pic, "play", 3, 0, 0, 4, false, "Quiet Study");
    ex_card(&p.ending, "YOU ESCAPED!", "In {clicks} clicks", "Press A to play again", pic, "play", 3, 0, 0, 4, false, "");
    /* what the console's Library shows: a description and an icon from a sprite */
    snprintf(p.description, sizeof p.description, "A small point-and-click adventure: you wake up in a locked study. Examine, take and use things to find the way out.");
    st_project_icon_from_sprite(&p, s_door, 0);
    ex_save(&p, dir);
}

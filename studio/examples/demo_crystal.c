/* Example "Crystal Quest": a small turn-based role-playing game. Walk the map; touching a monster starts a battle
 * where the two heroes take turns choosing Attack, Magic, Potion or Run. Shows: a whole second screen (the battle)
 * drawn by a script over the map (on_hud), game.freeze while it lasts, menus with kb.btnp, a party kept in
 * game.data for the whole game, experience and levels, an inn, a boss, game.win. */
#include "ex_kit.h"
#include "demos.h"

static const char BATTLE_LUA[] =
"-- The \"battle\" object runs every battle. Monsters start one by calling\n"
"-- game.data.start_battle (see the \"monster\" script); game.freeze stops the map while\n"
"-- it lasts. on_update reads the buttons and plays the turns; on_hud draws the battle\n"
"-- over the whole screen. The party lives in game.data, so it lasts the whole game.\n"
"\n"
"local FOES = {      -- what each kind of monster is like\n"
"  slime  = { name = \"SLIME\", hp = 9,  atk = 4, def = 0, xp = 3,  gold = 2,  size = 2 },\n"
"  wolf   = { name = \"WOLF\",  hp = 16, atk = 6, def = 1, xp = 6,  gold = 4,  size = 2 },\n"
"  knight = { name = \"SHADOW KNIGHT\", hp = 70, atk = 8, def = 2, xp = 50, gold = 50, size = 3 },\n"
"}\n"
"local GROUPS = {    -- who you meet when you touch a monster on the map\n"
"  [\"slime pack\"] = { \"slime\", \"slime\", \"slime\" },\n"
"  [\"wolf pack\"]  = { \"wolf\", \"wolf\" },\n"
"  [\"knight\"]     = { \"knight\" },\n"
"}\n"
"\n"
"local P, B          -- the party; the battle going on (nil when there is none)\n"
"\n"
"local function alive(list)\n"
"  local out = {}\n"
"  for i, x in ipairs(list) do if x.hp > 0 then out[#out + 1] = i end end\n"
"  return out\n"
"end\n"
"\n"
"local function say(text) B.msg, B.wait = text, 0.9 end\n"
"\n"
"local function start(monster)\n"
"  local kinds = GROUPS[monster.type] or { \"slime\" }\n"
"  B = { foes = {}, monster = monster, state = \"intro\", wait = 1.0, cursor = 1, choices = {}, queue = {} }\n"
"  local n = #kinds\n"
"  for i, k in ipairs(kinds) do\n"
"    local f = FOES[k]\n"
"    local span = 140 / n\n"
"    B.foes[i] = { kind = k, name = f.name, hp = f.hp, max = f.hp, atk = f.atk, def = f.def,\n"
"                  xp = f.xp, gold = f.gold, size = f.size,\n"
"                  x = math.floor(10 + span * (i - 0.5) - 8 * f.size), y = 70 - 16 * f.size }\n"
"  end\n"
"  B.boss = monster.type == \"knight\"\n"
"  B.msg = B.boss and \"The Shadow Knight blocks the way!\" or (#kinds > 2 and \"Monsters appear!\" or \"A pack of wolves!\")\n"
"  game.freeze(true)\n"
"  game.music(B.boss and \"Final Battle\" or \"Battle\")\n"
"  game.sound(\"encounter\")\n"
"  game.log(\"battle: \" .. monster.type)\n"
"end\n"
"\n"
"function on_start(self)\n"
"  if not game.data.party then\n"
"    game.data.party = {\n"
"      { name = \"REN\", sprite = \"ren\", hp = 42, max = 42, mp = 0,  maxmp = 0,  atk = 8, def = 3 },\n"
"      { name = \"MIO\", sprite = \"mio\", hp = 28, max = 28, mp = 20, maxmp = 20, atk = 4, def = 1 },\n"
"      potions = 3, gold = 0, xp = 0, level = 1,\n"
"    }\n"
"  end\n"
"  P = game.data.party\n"
"  B = nil\n"
"  game.data.home_x, game.data.home_y = game.player.x, game.player.y\n"
"  game.data.start_battle = start\n"
"  game.data.rest = function()\n"
"    for _, h in ipairs(P) do h.hp, h.mp = h.max, h.maxmp end\n"
"  end\n"
"end\n"
"\n"
"-- the menu for the hero whose turn it is\n"
"local function menu_items(h)\n"
"  local m = { \"ATTACK\" }\n"
"  if h.maxmp > 0 then m[#m + 1] = \"MAGIC\" end\n"
"  m[#m + 1] = \"POTION x\" .. P.potions\n"
"  m[#m + 1] = \"RUN\"\n"
"  return m\n"
"end\n"
"\n"
"local function first_hero(from)\n"
"  for i = from, #P do if P[i].hp > 0 then return i end end\n"
"end\n"
"\n"
"-- every hero has chosen: the turn is the heroes' choices, then each monster's attack\n"
"local function plan_turn()\n"
"  B.queue = {}\n"
"  for i = 1, #P do if B.choices[i] then B.queue[#B.queue + 1] = B.choices[i] end end\n"
"  for i, f in ipairs(B.foes) do if f.hp > 0 then B.queue[#B.queue + 1] = { who = \"foe\", foe = i } end end\n"
"  B.choices, B.state, B.wait = {}, \"act\", 0\n"
"end\n"
"\n"
"local function choose(action)\n"
"  action.hero = B.hero\n"
"  B.choices[B.hero] = action\n"
"  local next_one = first_hero(B.hero + 1)\n"
"  if next_one then B.hero, B.state, B.cursor = next_one, \"choose\", 1 else plan_turn() end\n"
"end\n"
"\n"
"local function act(a)\n"
"  local foes_left = alive(B.foes)\n"
"  if a.who == \"foe\" then\n"
"    local f = B.foes[a.foe]\n"
"    if f.hp <= 0 then return false end\n"
"    local heroes = alive(P)\n"
"    if #heroes == 0 then return false end\n"
"    local h = P[heroes[kb.rndi(1, #heroes)]]\n"
"    local dmg = math.max(1, f.atk + kb.rndi(0, 2) - h.def)\n"
"    h.hp = math.max(0, h.hp - dmg)\n"
"    B.shake = 0.2\n"
"    game.sound(\"ouch\")\n"
"    say(f.name .. \" hits \" .. h.name .. \" for \" .. dmg .. (h.hp == 0 and \". \" .. h.name .. \" falls!\" or \"\"))\n"
"    return true\n"
"  end\n"
"  local h = P[a.hero]\n"
"  if h.hp <= 0 then return false end\n"
"  if a.act == \"run\" then\n"
"    if B.boss then say(\"There is no running from this fight!\")\n"
"    elseif kb.rnd() < 0.6 then say(\"The party got away!\") B.state = \"fled\"\n"
"    else say(\"Couldn't get away!\") end\n"
"    return true\n"
"  end\n"
"  if a.act == \"potion\" or a.act == \"heal\" then\n"
"    local t = P[a.target]\n"
"    if t.hp <= 0 and a.act == \"heal\" then say(t.name .. \" can't be healed now.\") return true end\n"
"    local amount = a.act == \"potion\" and 25 or 20\n"
"    if a.act == \"potion\" then P.potions = P.potions - 1 else h.mp = h.mp - 5 end\n"
"    t.hp = math.min(t.max, t.hp + amount)\n"
"    game.sound(\"heal\")\n"
"    say(h.name .. (a.act == \"potion\" and \" uses a potion on \" or \" casts HEAL on \") .. t.name .. \".\")\n"
"    return true\n"
"  end\n"
"  -- attack or fire: at the chosen monster, or another if it is already down\n"
"  local target = B.foes[a.target]\n"
"  if not target or target.hp <= 0 then\n"
"    if #foes_left == 0 then return false end\n"
"    target = B.foes[foes_left[1]]\n"
"  end\n"
"  local dmg\n"
"  if a.act == \"fire\" then\n"
"    h.mp = h.mp - 4\n"
"    dmg = 13 + kb.rndi(0, 4)\n"
"    game.sound(\"fire\")\n"
"  else\n"
"    dmg = math.max(1, h.atk + kb.rndi(0, 3) - target.def)\n"
"    game.sound(\"hit\")\n"
"  end\n"
"  target.hp = math.max(0, target.hp - dmg)\n"
"  target.flash = 0.3\n"
"  say(h.name .. (a.act == \"fire\" and \" casts FIRE! \" or \" attacks! \") .. dmg .. \" damage\" ..\n"
"      (target.hp == 0 and \". \" .. target.name .. \" is beaten.\" or \"\"))\n"
"  return true\n"
"end\n"
"\n"
"local function finish_battle()\n"
"  local won = B.state == \"won\"\n"
"  if won then game.remove(B.monster) end\n"
"  if B.state == \"fled\" and game.data.safe_x then   -- back to the last step before the monster\n"
"    game.player.x, game.player.y = game.data.safe_x, game.data.safe_y\n"
"  end\n"
"  if B.state == \"lost\" then                      -- woken up at the start, healed\n"
"    game.data.rest()\n"
"    P.gold = P.gold // 2\n"
"    game.player.x, game.player.y = game.data.home_x, game.data.home_y\n"
"  end\n"
"  local boss = B.boss and won\n"
"  B = nil\n"
"  game.freeze(false)\n"
"  if boss then game.win() return end\n"
"  game.music(\"Overworld\")\n"
"end\n"
"\n"
"local function victory()\n"
"  local xp, gold = 0, 0\n"
"  for _, f in ipairs(B.foes) do xp, gold = xp + f.xp, gold + f.gold end\n"
"  P.xp, P.gold = P.xp + xp, P.gold + gold\n"
"  local text = \"Victory! \" .. xp .. \" XP and \" .. gold .. \" gold.\"\n"
"  while P.xp >= P.level * 20 do                   -- a new level: stronger heroes\n"
"    P.level = P.level + 1\n"
"    for _, h in ipairs(P) do\n"
"      h.max, h.atk = h.max + 6, h.atk + 2\n"
"      if h.maxmp > 0 then h.maxmp = h.maxmp + 4 end\n"
"      h.hp, h.mp = h.max, h.maxmp\n"
"    end\n"
"    text = text .. \" LEVEL \" .. P.level .. \"!\"\n"
"    game.set_var(\"level\", P.level)\n"
"  end\n"
"  B.state, B.msg, B.wait = \"won\", text, 2.0\n"
"  game.music(nil)\n"
"  game.sound(\"victory\")\n"
"  game.log(\"battle: won, level \" .. P.level)\n"
"end\n"
"\n"
"function on_update(self)\n"
"  if not B then return end\n"
"  local dt = 1 / 60\n"
"  for _, f in ipairs(B.foes) do if f.flash then f.flash = f.flash - dt if f.flash <= 0 then f.flash = nil end end end\n"
"  if B.shake then B.shake = B.shake - dt if B.shake <= 0 then B.shake = nil end end\n"
"  if B.wait > 0 then\n"
"    B.wait = B.wait - dt\n"
"    if kb.btnp(\"A\") then B.wait = math.min(B.wait, 0.15) end   -- A hurries the words along\n"
"    return\n"
"  end\n"
"  local s = B.state\n"
"  if s == \"intro\" then\n"
"    B.hero, B.state, B.cursor, B.msg = first_hero(1), \"choose\", 1, nil\n"
"  elseif s == \"won\" or s == \"lost\" or s == \"fled\" then\n"
"    finish_battle()\n"
"  elseif s == \"act\" then\n"
"    -- one action at a time: each says what happened, then waits (B.wait)\n"
"    local did = false\n"
"    while #B.queue > 0 and not did do did = act(table.remove(B.queue, 1)) end\n"
"    if B.state == \"fled\" then return end\n"
"    if #alive(B.foes) == 0 then victory() return end\n"
"    if #alive(P) == 0 then\n"
"      B.state, B.msg, B.wait = \"lost\", \"The party falls... and wakes up at the start.\", 2.5\n"
"      game.log(\"battle: lost\")\n"
"      return\n"
"    end\n"
"    if not did then B.msg, B.hero, B.state, B.cursor = nil, first_hero(1), \"choose\", 1 end   -- a new turn\n"
"  else\n"
"    -- menus: UP and DOWN move, A chooses, B goes back\n"
"    local h = P[B.hero]\n"
"    local items\n"
"    if s == \"choose\" then items = menu_items(h)\n"
"    elseif s == \"magic\" then items = { \"FIRE  4 MP\", \"HEAL  5 MP\" }\n"
"    elseif s == \"foe\" then items = alive(B.foes)\n"
"    else items = { 1, 2 } end\n"
"    if kb.btnrep(\"UP\") or kb.btnrep(\"LEFT\") then B.cursor = (B.cursor - 2) % #items + 1 game.sound(\"tick\") end\n"
"    if kb.btnrep(\"DOWN\") or kb.btnrep(\"RIGHT\") then B.cursor = B.cursor % #items + 1 game.sound(\"tick\") end\n"
"    if kb.btnp(\"B\") then\n"
"      if s == \"choose\" then            -- the hero before chooses again\n"
"        for i = B.hero - 1, 1, -1 do if P[i].hp > 0 then B.hero, B.choices[i] = i, nil break end end\n"
"      else B.state = s == \"foe\" and B.pending.back or \"choose\" end\n"
"      B.cursor = 1\n"
"    elseif kb.btnp(\"A\") then\n"
"      local pick = items[B.cursor]\n"
"      game.sound(\"tick\")\n"
"      if s == \"choose\" then\n"
"        if pick == \"ATTACK\" then B.pending, B.state, B.cursor = { act = \"attack\", back = \"choose\" }, \"foe\", 1\n"
"        elseif pick == \"MAGIC\" then B.state, B.cursor = \"magic\", 1\n"
"        elseif pick == \"RUN\" then choose({ act = \"run\" })\n"
"        elseif P.potions > 0 then B.pending, B.state, B.cursor = { act = \"potion\" }, \"ally\", B.hero\n"
"        else B.msg, B.wait = \"No potions left.\", 0.8 end\n"
"      elseif s == \"magic\" then\n"
"        if B.cursor == 1 and h.mp >= 4 then B.pending, B.state, B.cursor = { act = \"fire\", back = \"magic\" }, \"foe\", 1\n"
"        elseif B.cursor == 2 and h.mp >= 5 then B.pending, B.state, B.cursor = { act = \"heal\" }, \"ally\", 1\n"
"        else B.msg, B.wait = \"Not enough MP.\", 0.8 end\n"
"      elseif s == \"foe\" then\n"
"        choose({ act = B.pending.act, target = pick })\n"
"      else\n"
"        choose({ act = B.pending.act, target = pick })\n"
"      end\n"
"    end\n"
"  end\n"
"end\n"
"\n"
"-- ---------------------------------------------------------------- drawing\n"
"local function bar(x, y, w, v, max, c)\n"
"  kb.rect(x, y, w, 4, 1)\n"
"  if max > 0 then kb.rectfill(x + 1, y + 1, math.floor((w - 2) * v / max), 2, c) end\n"
"end\n"
"\n"
"local function box(x, y, w, h)\n"
"  kb.rectfill(x, y, w, h, 0)\n"
"  kb.rect(x, y, w, h, 4)\n"
"  kb.rect(x + 2, y + 2, w - 4, h - 4, 2)\n"
"end\n"
"\n"
"function on_hud(self)\n"
"  if not B then\n"
"    kb.rectfill(0, 0, 240, 12, 0)\n"
"    kb.text(\"LV \" .. P.level .. \"   GOLD \" .. P.gold .. \"   POTIONS \" .. P.potions, 4, 3, 4)\n"
"    return\n"
"  end\n"
"  local sx = B.shake and (kb.frame() % 4 < 2 and 2 or -2) or 0\n"
"  -- the battlefield\n"
"  kb.rectfill(0, 0, 240, 240, 0)\n"
"  kb.rectfill(0, 0, 240, 96, 1)\n"
"  kb.rectfill(0, 96, 240, 50, 2)\n"
"  for i = 0, 11 do kb.line(i * 22, 96, i * 22 - 30, 146, 1) end\n"
"  for i, f in ipairs(B.foes) do\n"
"    if f.hp > 0 or f.flash then\n"
"      if not (f.flash and kb.frame() % 6 < 3) then\n"
"        game.draw_sprite(f.kind, \"play\", f.x + sx, f.y + 40, false, f.size)\n"
"      end\n"
"      if B.state == \"foe\" and alive(B.foes)[B.cursor] == i then\n"
"        kb.textc(\"v\", f.x + 8 * f.size + sx, f.y + 28, 4)\n"
"        kb.textc(f.name, f.x + 8 * f.size, 4, 4)\n"
"      end\n"
"    end\n"
"  end\n"
"  for i, h in ipairs(P) do                          -- the heroes, on the right\n"
"    local x, y = 186 + (i - 1) * 14, 74 + (i - 1) * 28\n"
"    if h.hp > 0 then game.draw_sprite(h.sprite, \"play\", x, y, true, 2)\n"
"    else game.draw_sprite(h.sprite, \"down\", x, y + 8, true, 2) end\n"
"    if (B.state == \"choose\" or B.state == \"magic\") and B.hero == i then kb.textc(\"v\", x + 16, y - 10, 4) end\n"
"    if B.state == \"ally\" and B.cursor == i then kb.textc(\">\", x - 8, y + 12, 4) end\n"
"  end\n"
"  -- the party's strength\n"
"  box(100, 150, 138, 88)\n"
"  for i, h in ipairs(P) do\n"
"    local y = 158 + (i - 1) * 36\n"
"    kb.text(h.name, 108, y, h.hp > 0 and 4 or 1)\n"
"    kb.text(\"HP \" .. h.hp .. \"/\" .. h.max, 140, y, 3)\n"
"    bar(140, y + 10, 90, h.hp, h.max, 3)\n"
"    if h.maxmp > 0 then\n"
"      kb.text(\"MP \" .. h.mp .. \"/\" .. h.maxmp, 140, y + 16, 2)\n"
"      bar(140, y + 26, 90, h.mp, h.maxmp, 2)\n"
"    end\n"
"  end\n"
"  -- the menu\n"
"  box(2, 150, 96, 88)\n"
"  local items\n"
"  if B.state == \"choose\" then items = menu_items(P[B.hero])\n"
"  elseif B.state == \"magic\" then items = { \"FIRE  4 MP\", \"HEAL  5 MP\" } end\n"
"  if items then\n"
"    for i, it in ipairs(items) do\n"
"      kb.text(it, 18, 160 + (i - 1) * 14, i == B.cursor and 4 or 2)\n"
"      if i == B.cursor then kb.text(\">\", 8, 160 + (i - 1) * 14, 4) end\n"
"    end\n"
"  elseif B.state == \"foe\" then kb.text(\"WHICH ONE?\", 10, 160, 3) kb.text(\"B: back\", 10, 220, 1)\n"
"  elseif B.state == \"ally\" then kb.text(\"ON WHOM?\", 10, 160, 3) kb.text(\"B: back\", 10, 220, 1) end\n"
"  -- what is happening\n"
"  if B.msg then\n"
"    box(4, 4, 232, 30)\n"
"    local words, line, y = {}, \"\", 9\n"
"    for w in B.msg:gmatch(\"%S+\") do\n"
"      local try = line == \"\" and w or line .. \" \" .. w\n"
"      if kb.textwidth(try) > 220 then kb.text(line, 10, y, 4) y = y + 10 line = w else line = try end\n"
"    end\n"
"    kb.text(line, 10, y, 4)\n"
"  end\n"
"end\n";

static const char MONSTER_LUA[] =
"-- A monster on the map: walking into it starts a battle with its group (the \"battle\"\n"
"-- object's script runs the fight; when the party wins, it removes this object).\n"
"-- Starting the battle freezes the game, so the monster's touch does not hurt the party.\n"
"function on_touch(self, hero)\n"
"  if game.frozen() then return end\n"
"  game.data.start_battle(self)\n"
"end\n";

static const char PARTY_LUA[] =
"-- The party on the map. Monsters here only start battles, so being \"hurt\" by one does\n"
"-- nothing (on_hurt returns true: no going back to the start). The party remembers its last\n"
"-- place clear of monsters: running from a battle puts it back there.\n"
"local MONSTERS = { \"slime pack\", \"wolf pack\", \"knight\" }\n"
"\n"
"function on_update(self)\n"
"  if game.frozen() then return end\n"
"  for _, name in ipairs(MONSTERS) do\n"
"    for _, m in ipairs(game.objects(name)) do\n"
"      if game.touching(self, m) then return end\n"
"    end\n"
"  end\n"
"  game.data.safe_x, game.data.safe_y = self.x, self.y\n"
"end\n"
"\n"
"function on_hurt(self) return true end\n";

static const char INN_LUA[] =
"-- The inn: walking in heals the party.\n"
"function on_touch(self, hero)\n"
"  game.data.rest()\n"
"  game.sound(\"heal\")\n"
"  game.message(\"You rest at the inn. Everyone is well again.\", 3)\n"
"end\n";

/* ------------------------------------------------------------------ art */
static const char *const REN[] = {
    "......0000......", ".....033330.....", "....03333330....", "....03144130....",
    "....03444430...0", ".....034430...04", "....00111100.041", "...04111111404..",
    "...04111111140..", "...04.1111.40...", ".....011110.....", ".....01..10.....",
    ".....01..10.....", ".....00..00.....", "................", "................",
    "......0000......", ".....033330.....", "....03333330....", "....03144130....",
    "....03444430...0", ".....034430...04", "....00111100.041", "...04111111404..",
    "...04111111140..", "...04.1111.40...", ".....011110.....", "....01....10....",
    "...01......10...", "...00......00...", "................", "................",
    /* down */
    "................", "................", "................", "................",
    "................", "................", "................", "................",
    "................", "...0000.........", "..033330000000..", ".03144311111140.",
    ".03444311111110.", "..03330000000...", "................", "................",
};
static const char *const MIO[] = {
    "......000.......", ".....01110......", "....0111110.....", "...011111110....",
    "..0000000000....", "....03444300....", "....03141300..4.", ".....044400..3..",
    "....01111110.3..", "...0111111110.3.", "...0112112110.3.", "...0111111110.3.",
    "....01111110..3.", ".....04..40...3.", ".....00..00.....", "................",
    "......000.......", ".....01110......", "....0111110.....", "...011111110....",
    "..0000000000....", "....03444300..4.", "....03141300..3.", ".....044400..3..",
    "....01111110.3..", "...0111111110.3.", "...0112112110.3.", "...0111111110.3.",
    "....01111110..3.", "....04....40..3.", "....00....00....", "................",
    "................", "................", "................", "................",
    "................", "................", "................", "................",
    "................", "...000..........", "..01110000000...", ".031413111111110",
    ".034443111111110", "..0440000000000.", "................", "................",
};
static const char *const SLIME[] = {
    "................", "................", "................", "................",
    "................", "......0000......", "....00333300....", "...0333333330...",
    "..034434343430..", "..033303330330..", ".03333333333330.", ".03333333333330.",
    ".03333333333330.", "..033333333330..", "...0000000000...", "................",
    "................", "................", "................", "................",
    "................", "................", ".....000000.....", "...0033333300...",
    "..0344343433430.", ".03333033303330.", "0333333333333330", "0333333333333330",
    "0333333333333330", ".03333333333330.", "..000000000000..", "................",
};
static const char *const WOLF[] = {
    "................", "................", "..00............", ".0220...........",
    ".02420..........", "0222200000000...", "0402222222222000", ".00222222222220.",
    "...0222222222220", "...022222222220.", "...0220000220...", "...020....020...",
    "...020....020...", "...00.....00....", "................", "................",
    "................", "................", "..00............", ".0220...........",
    ".02420..........", "0222200000000...", "0402222222222000", ".00222222222220.",
    "...0222222222220", "...022222222220.", "....0220000220..", "...020......020.",
    "..020........00.", "..00............", "................", "................",
};
static void knight_pic(uint8_t *px, int w, int h, int f) {
    ex_rect(px, w, h, 7, 1, 10, 8, 0);          /* helmet */
    ex_rect(px, w, h, 8, 2, 8, 6, 1);
    ex_rect(px, w, h, 9, 4, 6, 1, f ? 4 : 3);   /* the eye slit */
    ex_rect(px, w, h, 5, 9, 14, 10, 0);         /* armour */
    ex_rect(px, w, h, 6, 10, 12, 8, 1);
    ex_rect(px, w, h, 11, 10, 2, 8, 2);
    ex_rect(px, w, h, 7, 19, 4, 5, 0);          /* legs */
    ex_rect(px, w, h, 13, 19, 4, 5, 0);
    ex_rect(px, w, h, 1, 8, 4, 12, 2);          /* shield */
    ex_rect(px, w, h, 2, 9, 2, 10, 1);
    for (int i = 0; i < 10; i++) ex_pset(px, w, h, 20 + (i > 7), 3 + i, 4);   /* the sword */
    ex_rect(px, w, h, 18, 12, 5, 1, 3);
}
static void crystal_pic(uint8_t *px, int w, int h, int f) {
    for (int y = 0; y < h; y++) {
        int half = y < h / 2 ? y / 2 + 1 : (h - y) / 2;
        for (int x = w / 2 - half; x < w / 2 + half; x++) ex_pset(px, w, h, x, y, x < w / 2 ? 3 : 4);
    }
    if (f) ex_pset(px, w, h, w / 2 - 1, 3, 0 + 4);
    ex_pset(px, w, h, w / 2, h / 2, f ? 2 : 4);
}
static void inn_pic(uint8_t *px, int w, int h, int f) {
    (void)f;
    for (int y = 0; y < 12; y++) ex_rect(px, w, h, 12 - y, y, 8 + 2 * y, 1, y % 3 ? 2 : 1);   /* roof */
    ex_rect(px, w, h, 3, 12, 26, 18, 3);
    ex_rect(px, w, h, 3, 12, 26, 1, 0);
    ex_rect(px, w, h, 13, 19, 6, 11, 1);                    /* door */
    ex_rect(px, w, h, 6, 16, 5, 5, 4);                      /* windows */
    ex_rect(px, w, h, 21, 16, 5, 5, 4);
    ex_rect(px, w, h, 10, 13, 12, 4, 0);                    /* sign */
    ex_rect(px, w, h, 11, 14, 2, 2, 4);
    ex_rect(px, w, h, 15, 14, 2, 2, 4);
    ex_rect(px, w, h, 19, 14, 2, 2, 4);
}
static void title_pic(uint8_t *px, int w, int h, int f) {
    ex_rect(px, w, h, 0, 36, w, 12, 1);
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            char a = REN[(f % 2) * 16 + y][x], b = MIO[(f % 2) * 16 + y][x];
            if (a != '.') ex_rect(px, w, h, 2 + x * 2, 6 + y * 2, 2, 2, a - '0');
            if (b != '.') ex_rect(px, w, h, 30 + x * 2, 6 + y * 2, 2, 2, b - '0');
        }
}

static const char *const T_GRASS[] = {
    "2222222222222222", "2222222222222222", "2212222222222222", "2222222222221222",
    "2222222222222222", "2222222222222222", "2222221222222222", "2222222222222222",
    "2222222222222222", "2222222222222122", "2122222222222222", "2222222222222222",
    "2222222122222222", "2222222222222222", "2222222222212222", "2222222222222222",
};
static const char *const T_FLOWERS[] = {
    "2222222222222222", "2242222222224222", "2434222222243422", "2242222222224222",
    "2222222222222222", "2222222242222222", "2222222434222222", "2222222242222222",
    "2222222222222222", "2242222222222222", "2434222222224222", "2242222222243422",
    "2222222222224222", "2222222222222222", "2222224222222222", "2222222222222222",
};
static const char *const T_PATH[] = {
    "3333333333333333", "3333333333333333", "3333323333333333", "3333333333333333",
    "3333333333332333", "3333333333333333", "3323333333333333", "3333333333333333",
    "3333333332333333", "3333333333333333", "3333333333333333", "3333233333333233",
    "3333333333333333", "3333333333333333", "3333333323333333", "3333333333333333",
};
static const char *const T_TREE[] = {
    "2222200000022222", "2220011111100222", "2201121112110222", "2011111211111022",
    "2011211111121102", "0111111121111110", "0112111111112110", "0111111211111110",
    "0121111111121110", "2011112111111102", "2011111111211022", "2200111111100222",
    "2222000330002222", "2222220330222222", "2222220000222222", "2222222222222222",
};
static const char *const T_WATER[] = {
    "1111111111111111", "1111111111111111", "1114411111111111", "1111144111111111",
    "1111111111111111", "1111111111144111", "1111111111111441", "1111111111111111",
    "1111111111111111", "1144111111111111", "1111441111111111", "1111111111111111",
    "1111111114411111", "1111111111144111", "1111111111111111", "1111111111111111",
};

void make_crystal(const char *dir) {
    st_project p;
    st_project_init(&p, "Crystal Quest");
    p.menus.pause = false;   /* its battles have their own menus; START is free for the game */
    ex_tiles_reset();
    snprintf(p.id, sizeof p.id, "studio.crystal-quest");
    snprintf(p.developer, sizeof p.developer, "Kirabako Studio example");
    snprintf(p.version, sizeof p.version, "1.0.0");
    p.pal[0] = (st_palette){ "Crystal", { 0x15131f, 0x34466a, 0x5e9a68, 0xeab47c, 0xfcf4ea } };

    int s_ren = ex_sprite(&p, "ren", 16, 16, 3, 4, REN);
    p.spr[s_ren].anims[0].count = 2;
    ex_anim(&p.spr[s_ren], "down", 2, 1, 1, true);
    ex_hitbox(&p.spr[s_ren], 4, 6, 8, 9);
    int s_mio = ex_sprite(&p, "mio", 16, 16, 3, 4, MIO);
    p.spr[s_mio].anims[0].count = 2;
    ex_anim(&p.spr[s_mio], "down", 2, 1, 1, true);
    int s_slime = ex_sprite(&p, "slime", 16, 16, 2, 3, SLIME);
    ex_hitbox(&p.spr[s_slime], 2, 6, 12, 9);
    int s_wolf = ex_sprite(&p, "wolf", 16, 16, 2, 6, WOLF);
    ex_hitbox(&p.spr[s_wolf], 1, 4, 14, 10);
    int s_knight = ex_picture(&p, "knight", 24, 24, 2, 2, knight_pic);
    ex_hitbox(&p.spr[s_knight], 3, 2, 18, 22);
    int s_crystal = ex_picture(&p, "crystal", 10, 16, 2, 3, crystal_pic);
    int s_inn = ex_picture(&p, "inn", 32, 30, 1, 1, inn_pic);
    ex_hitbox(&p.spr[s_inn], 12, 20, 8, 10);

    if (st_project_add_tileset(&p, "fields", 16) != 0) ex_die("cannot add the tile set");
    int t_grass = ex_tile(&p, T_GRASS, false, NULL);
    int t_flowers = ex_tile(&p, T_FLOWERS, false, NULL);
    int t_path = ex_tile(&p, T_PATH, false, NULL);
    int t_tree = ex_tile(&p, T_TREE, true, NULL);
    int t_water = ex_tile(&p, T_WATER, true, NULL);

    ex_script(&p, "battle", BATTLE_LUA);
    ex_script(&p, "monster", MONSTER_LUA);
    ex_script(&p, "inn", INN_LUA);
    ex_script(&p, "party", PARTY_LUA);
    int o_battle = ex_object(&p, "battle", ST_BEH_NONE, -1, NULL, NULL, "battle");
    int o_hero = ex_object(&p, "party", ST_BEH_TOPDOWN, s_ren, "play", "play", "party");
    p.obj[o_hero].speed = 64;
    int o_slimes = ex_object(&p, "slime pack", ST_BEH_CHASER, s_slime, "play", "play", "monster");
    p.obj[o_slimes].speed = 22;
    p.obj[o_slimes].range = 30;
    int o_wolves = ex_object(&p, "wolf pack", ST_BEH_CHASER, s_wolf, "play", "play", "monster");
    p.obj[o_wolves].speed = 36;
    p.obj[o_wolves].range = 64;
    int o_knight = ex_object(&p, "knight", ST_BEH_NONE, s_knight, "play", "play", "monster");
    int o_crystal = ex_object(&p, "crystal", ST_BEH_NONE, s_crystal, "play", "play", NULL);
    int o_inn = ex_object(&p, "inn", ST_BEH_NONE, s_inn, NULL, NULL, "inn");

    static const char *const MAP[] = {
        "TTTTTTTTTTTTTTTTTTTTTTTTTTTTTT",
        "T,,......T.............T,,c,,T",
        "T..I.....T...w.........T..K..T",
        "T...H.s..T.............T.....T",
        "T....=======...........T..=..T",
        "T.....s....=...TTT.....T..=..T",
        "T..........=...T~T.....T..=..T",
        "T..........=...TTT.....T..=..T",
        "T....~~~~..=========w.....=..T",
        "T....~~~~..........=......=..T",
        "T..................========..T",
        "T...s.................,,....TT",
        "T.............w.......,,....TT",
        "T..,,.......................TT",
        "TTTTTTTTTTTTTTTTTTTTTTTTTTTTTT",
    };
    ex_key keys[] = {
        { 'T', t_tree, t_grass, -1 }, { '.', -1, t_grass, -1 }, { ',', -1, t_flowers, -1 }, { '=', -1, t_path, -1 },
        { '~', t_water, -1, -1 }, { 'I', -1, t_grass, o_inn }, { 'H', -1, t_grass, o_hero }, { 's', -1, t_grass, o_slimes },
        { 'w', -1, t_grass, o_wolves }, { 'K', -1, t_path, o_knight }, { 'c', -1, t_flowers, o_crystal },
    };
    int m = ex_map(&p, "Fields", MAP, 15, keys, (int)(sizeof keys / sizeof keys[0]), 0, 2, -1);
    /* the battle object: anywhere on the map (it has no picture); placed last, so it draws over everything */
    if (st_map_add_instance(&p.map[m], o_battle, 8, 15) < 0) ex_die("too many objects");
    if (st_project_add_var(&p, "level", 1) < 0) ex_die("cannot add the variable");

    /*                    name      wave              from  to   att hold decay duty vib spd arp at  vol */
    ex_effect(&p, "encounter", ST_WAVE_SQUARE,   220,  880,  0,  40, 250, 50, 60,200,  0,  0, 45);
    ex_effect(&p, "tick",      ST_WAVE_SQUARE,  1000, 1000,  0,   5,  25, 30,  0,  0,  0,  0, 25);
    ex_effect(&p, "hit",       ST_WAVE_NOISE,    800,  200,  0,  20, 120, 50,  0,  0,  0,  0, 45);
    ex_effect(&p, "fire",      ST_WAVE_NOISE,    200, 1200, 20, 150, 250, 50,  0,  0,  0,  0, 50);
    ex_effect(&p, "ouch",      ST_WAVE_SQUARE,   200,   90,  0,  40, 120, 30,  0,  0,  0,  0, 45);
    ex_effect(&p, "heal",      ST_WAVE_SINE,     523, 1046,  0, 150, 250, 50, 30, 80,  0,  0, 45);
    ex_effect(&p, "victory",   ST_WAVE_SQUARE,   523,  523,  0, 300, 300, 50,  0,  0,  7,150, 45);
    ex_effect(&p, "start",     ST_WAVE_TRIANGLE, 392,  392,  0, 120, 200, 50,  0,  0,  7, 90, 45);
    ex_effect(&p, "win",       ST_WAVE_SQUARE,   523,  523,  0, 400, 700, 50, 20, 55, 12,250, 45);

    st_tune *t = ex_tune(&p, "Overworld", 110);
    ex_channel(t, 0, "C5 - - D5  E5 - G5 -  F5 - E5 D5  E5 - - -  C5 - - D5  E5 - C5 -  D5~ - - -  - - . . "
                     "A4 - - C5  F5 - E5 -  D5 - C5 Bb4  C5 - - -  A4 - C5 F5  E5 - D5 -  C5~ - - -  - - . . ");
    ex_channel(t, 1, "C3 . G3 .  C3 . G3 .  F2 . C3 .  C3 . G3 .  C3 . G3 .  A2 . E3 .  G2 . D3 .  G2 . D3 . "
                     "F2 . C3 .  F2 . C3 .  Bb2 . F3 .  F2 . C3 .  F2 . C3 .  G2 . D3 .  C3 . G3 .  C3 . . . ");
    ex_channel(t, 2, "E4 . . .  E4 . . .  A4 . . .  G4 . . .  E4 . . .  E4 . . .  F4 . . .  F4 . . . "
                     "C4 . . .  C4 . . .  D4 . . .  E4 . . .  C4 . . .  D4 . . .  E4 . . .  E4 . . . ");
    t->wave[0] = ST_WAVE_TRIANGLE;
    t->volume[0] = 55;
    t->wave[1] = ST_WAVE_SQUARE;
    t->volume[1] = 25;
    t->decay[1] = 200;
    t->wave[2] = ST_WAVE_SINE;
    t->volume[2] = 25;
    t->volume[3] = 0;
    t = ex_tune(&p, "Battle", 160);
    ex_channel(t, 0, "A4 . A4 C5  E5 . D5 C5  B4 . B4 D5  E5 - - .  A4 . A4 C5  E5 . G5 F5  E5t - - -  - - . . ");
    ex_channel(t, 1, "A2m - . A2m  - - A2m .  G2M - . G2M  - - G2M .  F2M - . F2M  - - F2M .  E2M - . E2M  - - . . ");
    ex_channel(t, 3, "C2 . G5! .  C2 . G5! G5!  C2 . G5! .  C2 C2 G5! .  C2 . G5! .  C2 . G5! G5!  C2 . G5! .  C2 C2 C2 C2 ");
    t->wave[0] = ST_WAVE_SQUARE;
    t->volume[0] = 40;
    t->wave[1] = ST_WAVE_SQUARE;
    t->volume[1] = 25;
    t->volume[3] = 40;
    t = ex_tune(&p, "Final Battle", 170);
    ex_channel(t, 0, "D4 D4 F4 D4  Ab4 - G4 -  D4 D4 F4 D4  A4\\ - - -  D4 D4 F4 D4  Ab4 - G4 -  F4 E4 D4 C#4  D4t - - - ");
    ex_channel(t, 1, "D2 . D2 D3  D2 . D2 D3  D2 . D2 D3  D2 . D2 D3  Bb1 . Bb1 Bb2  Bb1 . Bb1 Bb2  A1 . A1 A2  A1 . A1 . ");
    ex_channel(t, 3, "C2 C2 G5! .  C2 C2 G5! .  C2 C2 G5! .  C2 C2 G5! G5!  C2 C2 G5! .  C2 C2 G5! .  C2 C2 G5! .  C2 C2 C2 C2 ");
    t->wave[0] = ST_WAVE_SAW;
    t->volume[0] = 35;
    t->wave[1] = ST_WAVE_SQUARE;
    t->volume[1] = 30;
    t->volume[3] = 45;
    snprintf(p.map[0].music, ST_NAME_MAX, "Overworld");

    int pic = ex_picture(&p, "title picture", 64, 48, 2, 2, title_pic);
    ex_card(&p.title, "CRYSTAL QUEST", "Two heroes, one crystal", "Press A to start", pic, "play", 3, 0, 0, 4, false, "Overworld");
    ex_card(&p.ending, "THE CRYSTAL SHINES", "The party reached level {level}", "Press A to play again", s_crystal, "play", 4, 0, 0, 4, false, "Overworld");
    /* what the console's Library shows: a description and an icon from a sprite */
    snprintf(p.description, sizeof p.description, "A small turn-based role-playing game: Ren and Mio fight slimes and wolves with swords, fire and potions on the way to the Shadow Knight.");
    st_project_icon_from_sprite(&p, s_crystal, 0);
    ex_save(&p, dir);
}

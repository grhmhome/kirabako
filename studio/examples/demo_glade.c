/* Example "Hero of the Glade": a sword adventure seen from above, in three places (a glade, a cave, a shrine).
 * Shows: a top-down hero with a sword (an object spawned in front of it), enemies that share one script and carry
 * a function the sword calls (self.on_sword), hearts with on_hurt, stairs that change maps with game.go_map,
 * variables that remember things across maps (the key, the open gate), tiles changed by a script, a boss. */
#include "ex_kit.h"
#include "demos.h"

static const char HERO_LUA[] =
"-- The hero walks by itself (top-down player). A swings the sword: a \"slash\" object\n"
"-- appears in front of the hero (look_x, look_y: the way the hero last walked).\n"
"-- on_hurt: one heart fewer and pushed back. With no hearts left the hero faints: a moment\n"
"-- later, back at the start of the glade with three hearts (the key and the gate are kept).\n"
"-- on_hud: the hearts and the key, drawn over everything.\n"
"\n"
"local cooldown = 0\n"
"\n"
"function on_update(self)\n"
"  if self.fainted then                      -- fainting: everything waits, then the glade's start\n"
"    self.fainted = self.fainted - 1 / 60\n"
"    if self.fainted <= 0 then\n"
"      game.set_var(\"hearts\", 3)\n"
"      game.freeze(false)\n"
"      game.go_map(\"Glade\")                  -- a new map: a new hero at the start\n"
"      game.message(\"You wake up at the edge of the glade.\", 3)\n"
"    end\n"
"    return\n"
"  end\n"
"  cooldown = cooldown - 1 / 60\n"
"  if kb.btnp(\"A\") and cooldown <= 0 then\n"
"    local s = game.spawn(\"slash\", self.x + self.look_x * 12, self.y + self.look_y * 12 - 4)\n"
"    s.owner = self\n"
"    game.sound(\"swing\")\n"
"    cooldown = 0.3\n"
"  end\n"
"end\n"
"\n"
"function on_hurt(self)\n"
"  game.add_var(\"hearts\", -1)\n"
"  -- pushed away from the nearest enemy (the walking slows it down again)\n"
"  local near, best = nil, 1e9\n"
"  for _, name in ipairs({ \"slime\", \"bat\", \"guardian\" }) do\n"
"    for _, e in ipairs(game.objects(name)) do\n"
"      local d = (e.x - self.x) ^ 2 + (e.y - self.y) ^ 2\n"
"      if d < best then near, best = e, d end\n"
"    end\n"
"  end\n"
"  if near then\n"
"    local dx, dy = self.x - near.x, self.y - near.y\n"
"    local len = math.max(1, math.sqrt(dx * dx + dy * dy))\n"
"    self.vx, self.vy = dx / len * 260, dy / len * 260\n"
"  end\n"
"  if game.var(\"hearts\") <= 0 then\n"
"    self.fainted = 1.5\n"
"    self.vx, self.vy = 0, 0\n"
"    game.freeze(true)                   -- enemies stop; nothing can hurt the hero again\n"
"    game.music(nil)\n"
"    game.message(\"You faint...\", 1.5)\n"
"    game.log(\"glade: fainted\")\n"
"  end\n"
"  return true                          -- stay here (no going back to this map's start)\n"
"end\n"
"\n"
"function on_hud(self)\n"
"  for i = 1, 3 do\n"
"    game.draw_sprite(i <= game.var(\"hearts\") and \"heart\" or \"heart empty\", 0, 4 + (i - 1) * 10, 4)\n"
"  end\n"
"  if game.var(\"key\") > 0 and game.var(\"gate open\") == 0 then game.draw_sprite(\"key\", 0, 38, 4) end\n"
"end\n";

static const char SLASH_LUA[] =
"-- The sword's swing: it stays in front of the hero for a moment and hits what it touches,\n"
"-- once each: anything with an on_sword function (enemies, bushes) gets it called.\n"
"function on_start(self) self.t, self.hit = 0, {} end\n"
"\n"
"function on_update(self)\n"
"  self.t = self.t + 1 / 60\n"
"  local o = self.owner\n"
"  if o then self.x, self.y = o.x + o.look_x * 12, o.y + o.look_y * 12 - 4 end\n"
"  if self.t > 0.18 then game.remove(self) return end\n"
"  for _, e in ipairs(game.objects()) do\n"
"    if e.on_sword and not self.hit[e] and game.touching(self, e) then\n"
"      self.hit[e] = true\n"
"      e.on_sword(o and o.look_x or 0, o and o.look_y or 1)\n"
"    end\n"
"  end\n"
"end\n";

static const char ENEMY_LUA[] =
"-- Every enemy uses this script (slimes, bats and the guardian): the chasing is their\n"
"-- behaviour; this adds strength, flashing when hit, being knocked back, and what\n"
"-- they leave behind. on_sword is a function kept on the object: the sword calls it.\n"
"local STRENGTH = { slime = 2, bat = 1, guardian = 12 }\n"
"\n"
"function on_start(self)\n"
"  self.hp = STRENGTH[self.type] or 1\n"
"  self.on_sword = function(dx, dy)\n"
"    self.hp = self.hp - 1\n"
"    self.flash = 0.15\n"
"    self.vx, self.vy = 0, 0\n"
"    local push = self.type == \"guardian\" and 6 or 14\n"
"    self.kx, self.ky = dx * push, dy * push\n"
"    if self.hp > 0 then game.sound(\"hit\") return end\n"
"    game.remove(self)\n"
"    game.spawn(\"poof\", self.x, self.y)\n"
"    game.sound(\"poof\")\n"
"    game.add_score(self.type == \"guardian\" and 100 or 10)\n"
"    game.log(\"glade: \" .. self.type .. \" defeated\")\n"
"    if self.type == \"guardian\" then\n"
"      game.data.guardian_down = 0\n"
"      game.music(nil)\n"
"    elseif kb.rnd() < 0.35 then\n"
"      game.spawn(\"heart pickup\", self.x, self.y)\n"
"    end\n"
"  end\n"
"end\n"
"\n"
"function on_update(self)\n"
"  if self.kx then                     -- knocked back over a few frames\n"
"    self.x, self.y = self.x + self.kx / 4, self.y + self.ky / 4\n"
"    self.kx, self.ky = self.kx * 0.75, self.ky * 0.75\n"
"    if math.abs(self.kx) + math.abs(self.ky) < 0.5 then self.kx = nil end\n"
"  end\n"
"  if self.flash then self.flash = self.flash - 1 / 60 if self.flash <= 0 then self.flash = nil end end\n"
"  -- the guardian charges now and then\n"
"  if self.type == \"guardian\" then\n"
"    self.t = (self.t or 0) + 1 / 60\n"
"    self.def.speed = (self.t % 4 > 3) and 90 or 28\n"
"  end\n"
"end\n"
"\n"
"-- flashing: drawn again in the lightest colour\n"
"function on_draw(self)\n"
"  if self.flash and math.floor(self.flash * 30) % 2 == 0 then\n"
"    for c = 0, 3 do kb.pal(c, 4) end\n"
"    game.draw_sprite(self.type, 0, self.x - self.ox, self.y - self.oy, self.face < 0)\n"
"    kb.pal()\n"
"  end\n"
"end\n";

static const char BUSH_LUA[] =
"-- A bush: the sword cuts it, and sometimes a heart is under it.\n"
"function on_start(self)\n"
"  self.on_sword = function()\n"
"    game.remove(self)\n"
"    game.spawn(\"poof\", self.x, self.y)\n"
"    game.sound(\"cut\")\n"
"    if kb.rnd() < 0.25 then game.spawn(\"heart pickup\", self.x, self.y) end\n"
"  end\n"
"end\n";

static const char HEART_LUA[] =
"-- A heart to pick up: one heart back (up to three).\n"
"function on_touch(self, hero)\n"
"  if game.var(\"hearts\") < 3 then game.add_var(\"hearts\", 1) end\n"
"  game.sound(\"heart\")\n"
"  game.remove(self)\n"
"end\n";

static const char POOF_LUA[] =
"function on_start(self) self.t = 0 end\n"
"function on_update(self) self.t = self.t + 1 / 60 if self.t > 0.3 then game.remove(self) end end\n";

static const char STAIRS_LUA[] =
"-- Stairs: walking onto them goes to another place (game.go_map). The cave's stairs\n"
"-- remember where they are, so coming back up puts the hero next to them.\n"
"function on_touch(self, hero)\n"
"  if self.type == \"cave stairs\" then\n"
"    game.data.back_x, game.data.back_y = self.x + 20, self.y\n"
"    game.sound(\"stairs\")\n"
"    game.log(\"glade: into the cave\")\n"
"    game.go_map(\"Cave\")\n"
"  elseif self.type == \"stairs up\" then\n"
"    game.sound(\"stairs\")\n"
"    game.log(\"glade: back to the glade\")\n"
"    game.go_map(\"Glade\")\n"
"    if game.data.back_x then game.player.x, game.player.y = game.data.back_x, game.data.back_y end\n"
"  else\n"
"    game.sound(\"stairs\")\n"
"    game.log(\"glade: into the shrine\")\n"
"    game.go_map(\"Shrine\")\n"
"  end\n"
"end\n";

static const char CHEST_LUA[] =
"-- The chest holds the shrine's key. Variables last across maps, so it stays open.\n"
"function on_start(self) self.t0 = 0 end\n"
"function on_touch(self, hero)\n"
"  if game.var(\"key\") > 0 then return end\n"
"  game.set_var(\"key\", 1)\n"
"  game.sound(\"key\")\n"
"  game.message(\"You found the shrine key!\", 3)\n"
"  game.log(\"glade: key\")\n"
"end\n"
"function on_draw(self)\n"
"  if game.var(\"key\") > 0 then        -- open: the lid drawn up\n"
"    local x, y = self.x - self.ox, self.y - self.oy\n"
"    kb.rectfill(x + 2, y + 1, 12, 5, 0)\n"
"  end\n"
"end\n";

static const char SEAL_LUA[] =
"-- The seal keeps the shrine's gate shut until the hero brings the key. Then the gate\n"
"-- tiles are taken off the map; the variable \"gate open\" keeps it open after that.\n"
"local GATE = %d   -- the gate tile's number in the tile set\n"
"\n"
"local function open_gate(self)\n"
"  while true do\n"
"    local x, y = game.find_tile(GATE)\n"
"    if not x then break end\n"
"    game.set_tile(x // 16, y // 16, -1)\n"
"  end\n"
"  game.remove(self)\n"
"end\n"
"\n"
"function on_start(self)\n"
"  if game.var(\"gate open\") > 0 then open_gate(self) end\n"
"end\n"
"\n"
"function on_touch(self, hero)\n"
"  if game.var(\"key\") == 0 then\n"
"    game.message(\"A seal. It needs a key.\", 2)\n"
"    return\n"
"  end\n"
"  game.set_var(\"gate open\", 1)\n"
"  game.sound(\"gate\")\n"
"  game.shake(0.4)\n"
"  game.message(\"The gate grinds open!\", 3)\n"
"  game.log(\"glade: gate open\")\n"
"  open_gate(self)\n"
"end\n";

static const char SHRINE_LUA[] =
"-- The shrine: a few seconds after the guardian falls, the game is won.\n"
"function on_update(self)\n"
"  local t = game.data.guardian_down\n"
"  if t then\n"
"    game.data.guardian_down = t + 1 / 60\n"
"    if t > 2 then game.win() end\n"
"  end\n"
"end\n"
"function on_hud(self)\n"
"  for _, g in ipairs(game.objects(\"guardian\")) do\n"
"    kb.text(\"GUARDIAN\", 92, 4, 4)\n"
"    kb.rect(70, 14, 100, 5, 4)\n"
"    kb.rectfill(71, 15, math.floor(98 * g.hp / 12), 3, 3)\n"
"  end\n"
"  if game.data.guardian_down then kb.textc(\"THE GLADE IS SAFE!\", 120, 100, 4) end\n"
"end\n";

/* ------------------------------------------------------------------ art (16 x 16 unless said) */
static const char *const HERO[] = {
    "......0000......", ".....033330.....", "....03333330....", "....03044030....",
    "....03444430....", ".....034430.....", "....00111100....", "...0411111140...",
    "...0411111140...", "...04.1111.40...", ".....011110.....", ".....01..10.....",
    ".....01..10.....", ".....00..00.....", "................", "................",
    "......0000......", ".....033330.....", "....03333330....", "....03044030....",
    "....03444430....", ".....034430.....", "....00111100....", "...0411111140...",
    "...0411111140...", "...04.1111.40...", ".....011110.....", "....01....10....",
    "...01......10...", "...00......00...", "................", "................",
};
static const char *const SLASH[] = {
    "................", ".....444444.....", "...44333333.....", "..433.......4...",
    ".43..........4..", ".43...........4.", "43............4.", "43.............4",
    "43.............4", "43............4.", ".43...........4.", ".43..........4..",
    "..433.......4...", "...44333333.....", ".....444444.....", "................",
};
static const char *const SLIME[] = {
    "................", "................", "................", "................",
    "................", "......0000......", "....00333300....", "...0333333330...",
    "..033434343430..", "..033303330330..", ".03333333333330.", ".03333333333330.",
    ".03333333333330.", "..033333333330..", "...0000000000...", "................",
    "................", "................", "................", "................",
    "................", "................", ".....000000.....", "...0033333300...",
    "..03343434330...", ".03333033303330.", "0333333333333330", "0333333333333330",
    "0333333333333330", ".03333333333330.", "..000000000000..", "................",
};
static const char *const POOF[] = {
    "................", "................", "................", "......4..4......",
    "....4......4....", "................", "...4..3443..4...", ".....344443.....",
    ".....344443.....", "...4..3443..4...", "................", "....4......4....",
    "......4..4......", "................", "................", "................",
};
static const char *const BUSH[] = {
    "................", "................", "................", "................",
    ".....000000.....", "...0011211100...", "..011121112110..", ".01121111121110.",
    ".01111121111210.", "0112111111211110", "0111121121111210", "0111111111111110",
    ".01121111121110.", "..0111111111110.", "...00000000000..", "................",
};
static const char *const HEART[] = { ".00.00..", "0330330.", "0333330.", "0333330.", ".03330..", "..030...", "...0....", "........" };
static const char *const HEART_EMPTY[] = { ".00.00..", "0110110.", "0111110.", "0111110.", ".01110..", "..010...", "...0....", "........" };
static const char *const KEY[] = { ".444....", "4..4....", "4..4....", ".444....", "..4.....", "..44....", "..4.....", "..44...." };
static const char *const STAIRS[] = {
    "0000000000000000", "0111111111111110", "0100000000000010", "0122222222222210",
    "0100000000000010", "0122222222222210", "0100000000000010", "0133333333333310",
    "0100000000000010", "0133333333333310", "0100000000000010", "0144444444444410",
    "0100000000000010", "0144444444444410", "0111111111111110", "0000000000000000",
};
static const char *const CHEST[] = {
    "................", "................", "..000000000000..", ".03333333333330.",
    ".03222222222230.", ".03222222222230.", ".00000044000000.", ".03333344333330.",
    ".03222222222230.", ".03222222222230.", ".03222222222230.", ".03333333333330.",
    ".00000000000000.", "................", "................", "................",
};
static const char *const SEAL[] = {
    "................", "......0000......", "....00333300....", "...0334444330...",
    "..033400004330..", "..034022220430..", ".03340222204330.", ".03440200204430.",
    ".03440200204430.", ".03340222204330.", "..034022220430..", "..033400004330..",
    "...0334444330...", "....00333300....", "......0000......", "................",
};
/* tiles */
static const char *const T_GRASS[] = {
    "2222222222222222", "2222222222222222", "2232222222222222", "2222222222223222",
    "2222222222222222", "2222222222222222", "2222223222222222", "2222222222222222",
    "2222222222222222", "2222222222222322", "2322222222222222", "2222222222222222",
    "2222222322222222", "2222222222222222", "2222222222232222", "2222222222222222",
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
    "2222000220002222", "2222220220222222", "2222220000222222", "2222222222222222",
};
static const char *const T_WATER[] = {
    "1111111111111111", "1111111111111111", "1113311111111111", "1111133111111111",
    "1111111111111111", "1111111111133111", "1111111111111331", "1111111111111111",
    "1111111111111111", "1133111111111111", "1111331111111111", "1111111111111111",
    "1111111113311111", "1111111111133111", "1111111111111111", "1111111111111111",
};
static const char *const T_ROCK[] = {
    "0000000000000000", "0111111101111110", "0122221101222210", "0122221101222210",
    "0111111101111110", "0000000000000000", "0111011111110110", "0122012222210220",
    "0122012222210220", "0111011111110110", "0000000000000000", "0111111101111110",
    "0122221101222210", "0122221101222210", "0111111101111110", "0000000000000000",
};
static const char *const T_GATE[] = {
    "0000000000000000", "0440440440440440", "0330330330330330", "0330330330330330",
    "0330330330330330", "0000000000000000", "0330330330330330", "0330330330330330",
    "0330330330330330", "0330330330330330", "0000000000000000", "0330330330330330",
    "0330330330330330", "0330330330330330", "0220220220220220", "0000000000000000",
};
static const char *const T_FLOOR[] = {
    "1111111111111111", "1000000010000000", "1000000010000000", "1000000010000000",
    "1111111111111111", "0000100000001000", "0000100000001000", "0000100000001000",
    "1111111111111111", "1000000010000000", "1000000010000000", "1000000010000000",
    "1111111111111111", "0000100000001000", "0000100000001000", "0000100000001000",
};
static const char *const T_PILLAR[] = {
    "0000000000000000", "0333333333333330", "0344444444444430", "0333333333333330",
    "0023222222223200", "0023222222223200", "0023222222223200", "0023222222223200",
    "0023222222223200", "0023222222223200", "0023222222223200", "0023222222223200",
    "0333333333333330", "0344444444444430", "0333333333333330", "0000000000000000",
};

static void bat_pic(uint8_t *px, int w, int h, int f) {
    int up = f == 0;
    ex_disc(px, w, h, 8, 8, 3, 3);
    ex_pset(px, w, h, 7, 7, 0);
    ex_pset(px, w, h, 9, 7, 0);
    for (int i = 0; i < 6; i++) {           /* wings */
        int y = up ? 7 - i / 2 : 8 + i / 2;
        ex_pset(px, w, h, 7 - i - 1, y, 4);
        ex_pset(px, w, h, 9 + i + 1, y, 4);
        ex_pset(px, w, h, 7 - i - 1, y + 1, 2);
        ex_pset(px, w, h, 9 + i + 1, y + 1, 2);
    }
}
static void guardian_pic(uint8_t *px, int w, int h, int f) {
    ex_rect(px, w, h, 6, 4, 20, 22, 0);
    ex_rect(px, w, h, 7, 5, 18, 20, 1);
    ex_rect(px, w, h, 8, 6, 16, 6, 2);
    ex_rect(px, w, h, 10, 8, 4, 2, f ? 4 : 3);   /* glowing eyes */
    ex_rect(px, w, h, 18, 8, 4, 2, f ? 4 : 3);
    ex_rect(px, w, h, 11, 15, 10, 2, 0);
    ex_rect(px, w, h, 1, 10, 5, 12, 1);          /* arms */
    ex_rect(px, w, h, 26, 10, 5, 12, 1);
    ex_rect(px, w, h, 9, 26, 5, 6, 0);           /* legs */
    ex_rect(px, w, h, 18, 26, 5, 6, 0);
    ex_rect(px, w, h, 10, 27, 3, 4, 2);
    ex_rect(px, w, h, 19, 27, 3, 4, 2);
}
static void title_pic(uint8_t *px, int w, int h, int f) {
    ex_rect(px, w, h, 0, 30, w, 18, 2);
    for (int i = 0; i < 4; i++) {                 /* trees */
        ex_disc(px, w, h, 6 + i * 17, 24, 8, 1);
        ex_rect(px, w, h, 5 + i * 17, 30, 3, 5, 0);
    }
    for (int y = 0; y < 16; y++)                 /* the hero, twice the size */
        for (int x = 0; x < 16; x++) {
            char c = HERO[(f % 2) * 16 + y][x];
            if (c != '.') ex_rect(px, w, h, 16 + x * 2, 14 + y * 2, 2, 2, c - '0');
        }
    for (int i = 0; i < 10; i++) ex_pset(px, w, h, 48 + i, 14 - i, 4);   /* the raised sword */
}

void make_glade(const char *dir) {
    st_project p;
    st_project_init(&p, "Hero of the Glade");
    ex_tiles_reset();
    snprintf(p.id, sizeof p.id, "studio.hero-of-the-glade");
    snprintf(p.developer, sizeof p.developer, "Kirabako Studio example");
    snprintf(p.version, sizeof p.version, "1.0.0");
    p.pal[0] = (st_palette){ "Glade", { 0x13201a, 0x2e5a37, 0x6fa24b, 0xdad37c, 0xf8f6e2 } };
    st_palette cave = { "Cave", { 0x110f18, 0x3a3350, 0x6b5f86, 0xc2a76a, 0xf3eee0 } };
    st_palette shrine = { "Shrine", { 0x170f14, 0x4b2635, 0x95495a, 0xe6b46a, 0xfff4dd } };
    st_project_add_palette(&p, &cave);
    st_project_add_palette(&p, &shrine);

    int s_hero = ex_sprite(&p, "hero", 16, 16, 2, 6, HERO);
    ex_anim(&p.spr[s_hero], "still", 0, 1, 1, true);
    ex_hitbox(&p.spr[s_hero], 4, 6, 8, 9);
    int s_slash = ex_sprite(&p, "slash", 16, 16, 1, 1, SLASH);
    p.spr[s_slash].oy = 8;
    int s_slime = ex_sprite(&p, "slime", 16, 16, 2, 3, SLIME);
    ex_hitbox(&p.spr[s_slime], 2, 6, 12, 9);
    int s_bat = ex_picture(&p, "bat", 16, 16, 2, 8, bat_pic);
    ex_hitbox(&p.spr[s_bat], 3, 5, 10, 7);
    int s_guardian = ex_picture(&p, "guardian", 32, 32, 2, 3, guardian_pic);
    ex_hitbox(&p.spr[s_guardian], 4, 4, 24, 26);
    int s_poof = ex_sprite(&p, "poof", 16, 16, 1, 1, POOF);
    p.spr[s_poof].oy = 8;
    int s_bush = ex_sprite(&p, "bush", 16, 16, 1, 1, BUSH);
    ex_hitbox(&p.spr[s_bush], 1, 4, 14, 11);
    int s_heart = ex_sprite(&p, "heart", 8, 8, 1, 1, HEART);
    ex_sprite(&p, "heart empty", 8, 8, 1, 1, HEART_EMPTY);
    ex_sprite(&p, "key", 8, 8, 1, 1, KEY);
    int s_stairs = ex_sprite(&p, "stairs", 16, 16, 1, 1, STAIRS);
    ex_hitbox(&p.spr[s_stairs], 4, 4, 8, 8);
    int s_chest = ex_sprite(&p, "chest", 16, 16, 1, 1, CHEST);
    int s_seal = ex_sprite(&p, "seal", 16, 16, 1, 1, SEAL);

    if (st_project_add_tileset(&p, "glade", 16) != 0) ex_die("cannot add the tile set");
    int t_grass = ex_tile(&p, T_GRASS, false, NULL);
    int t_flowers = ex_tile(&p, T_FLOWERS, false, NULL);
    int t_path = ex_tile(&p, T_PATH, false, NULL);
    int t_tree = ex_tile(&p, T_TREE, true, NULL);
    int t_water = ex_tile(&p, T_WATER, true, NULL);
    int t_rock = ex_tile(&p, T_ROCK, true, NULL);
    int t_gate = ex_tile(&p, T_GATE, true, NULL);
    int t_floor = ex_tile(&p, T_FLOOR, false, NULL);
    int t_pillar = ex_tile(&p, T_PILLAR, true, NULL);

    char seal[2048];
    snprintf(seal, sizeof seal, SEAL_LUA, t_gate);
    ex_script(&p, "hero", HERO_LUA);
    ex_script(&p, "slash", SLASH_LUA);
    ex_script(&p, "enemy", ENEMY_LUA);
    ex_script(&p, "bush", BUSH_LUA);
    ex_script(&p, "heart", HEART_LUA);
    ex_script(&p, "poof", POOF_LUA);
    ex_script(&p, "stairs", STAIRS_LUA);
    ex_script(&p, "chest", CHEST_LUA);
    ex_script(&p, "seal", seal);
    ex_script(&p, "shrine", SHRINE_LUA);

    int o_hero = ex_object(&p, "hero", ST_BEH_TOPDOWN, s_hero, "still", "play", "hero");
    p.obj[o_hero].speed = 72;
    ex_object(&p, "slash", ST_BEH_NONE, s_slash, NULL, NULL, "slash");
    int o_slime = ex_object(&p, "slime", ST_BEH_CHASER, s_slime, "play", "play", "enemy");
    p.obj[o_slime].speed = 24;
    p.obj[o_slime].range = 56;
    int o_bat = ex_object(&p, "bat", ST_BEH_CHASER, s_bat, "play", "play", "enemy");
    p.obj[o_bat].speed = 40;
    p.obj[o_bat].range = 64;
    int o_guardian = ex_object(&p, "guardian", ST_BEH_CHASER, s_guardian, "play", "play", "enemy");
    p.obj[o_guardian].speed = 28;
    p.obj[o_guardian].range = 300;
    ex_object(&p, "poof", ST_BEH_NONE, s_poof, NULL, NULL, "poof");
    int o_bush = ex_object(&p, "bush", ST_BEH_NONE, s_bush, NULL, NULL, "bush");
    ex_object(&p, "heart pickup", ST_BEH_NONE, s_heart, NULL, NULL, "heart");
    int o_cave = ex_object(&p, "cave stairs", ST_BEH_NONE, s_stairs, NULL, NULL, "stairs");
    int o_up = ex_object(&p, "stairs up", ST_BEH_NONE, s_stairs, NULL, NULL, "stairs");
    int o_shrine_st = ex_object(&p, "shrine stairs", ST_BEH_NONE, s_stairs, NULL, NULL, "stairs");
    int o_chest = ex_object(&p, "chest", ST_BEH_NONE, s_chest, NULL, NULL, "chest");
    int o_seal = ex_object(&p, "seal", ST_BEH_NONE, s_seal, NULL, NULL, "seal");
    int o_shrine = ex_object(&p, "shrine", ST_BEH_NONE, -1, NULL, NULL, "shrine");

    static const char *const GLADE[] = {
        "TTTTTTTTTTTTTTTTTTTTTTTT",
        "T,,....T.......TRRRRRRRT",
        "T..H...T...b...TR.....RT",
        "T......T.......TR..S..RT",
        "T..======....s.TR.....RT",
        "T..=...TT......TRRGGRRRT",
        "T..=....b....=====..L..T",
        "T..=.........=.........T",
        "T..=....~~~~~=....b..s.T",
        "T..=..b.~~~~~=.........T",
        "T..=....~~~~~=..,,.....T",
        "T..=.........=..,,..b..T",
        "TRRRR.s......=.........T",
        "TR..R....b...=====.....T",
        "TR.C=====..........b...T",
        "TR..R.....,,...s.......T",
        "TRRRR..................T",
        "TTTTTTTTTTTTTTTTTTTTTTTT",
    };
    ex_key gk[] = {
        { 'T', t_tree, t_grass, -1 }, { '.', -1, t_grass, -1 }, { ',', -1, t_flowers, -1 }, { '=', -1, t_path, -1 },
        { '~', t_water, -1, -1 }, { 'R', t_rock, -1, -1 }, { 'G', t_gate, t_path, -1 }, { 'H', -1, t_grass, o_hero },
        { 'b', -1, t_grass, o_bush }, { 's', -1, t_grass, o_slime }, { 'C', -1, t_path, o_cave },
        { 'S', -1, t_floor, o_shrine_st }, { 'L', -1, t_path, o_seal },
    };
    int m0 = ex_map(&p, "Glade", GLADE, 18, gk, (int)(sizeof gk / sizeof gk[0]), 0, 2, -1);
    /* inside the rock rings: floor, not grass */
    for (int y = 0; y < 18; y++)
        for (int x = 0; x < 24; x++)
            if (((x >= 17 && x <= 21 && y >= 2 && y <= 4)) || (x >= 2 && x <= 3 && y >= 13 && y <= 15 && GLADE[y][x] == '.'))
                st_map_paint(&p.map[m0], &p.ts[0], 0, x, y, (uint16_t)(t_floor + 1));

    static const char *const CAVE[] = {
        "RRRRRRRRRRRRRRR",
        "R.....RKR.....R",
        "R.v...R.R...v.R",
        "R.....R.R.....R",
        "R.............R",
        "R..s.......s..R",
        "RRRR..RRR..RRRR",
        "R.............R",
        "R..v.......v..R",
        "R.....s.......R",
        "R.............R",
        "R......H......R",
        "R.............R",
        "R......U......R",
        "RRRRRRRRRRRRRRR",
    };
    ex_key ck[] = {
        { 'R', t_rock, -1, -1 }, { '.', -1, t_floor, -1 }, { 'K', -1, t_floor, o_chest }, { 'v', -1, t_floor, o_bat },
        { 's', -1, t_floor, o_slime }, { 'H', -1, t_floor, o_hero }, { 'U', -1, t_floor, o_up },
    };
    ex_map(&p, "Cave", CAVE, 15, ck, (int)(sizeof ck / sizeof ck[0]), 1, 0, -1);

    static const char *const SHRINE[] = {
        "RRRRRRRRRRRRRRR",
        "R.............R",
        "R.P.........P.R",
        "R.............R",
        "R......B......R",
        "R.............R",
        "R.P.........P.R",
        "R.............R",
        "R.............R",
        "R.............R",
        "R.P.........P.R",
        "R.............R",
        "R......H......R",
        "R.............R",
        "RRRRRRRRRRRRRRZ",
    };
    ex_key sk[] = {
        { 'R', t_rock, -1, -1 }, { '.', -1, t_floor, -1 }, { 'P', t_pillar, t_floor, -1 }, { 'B', -1, t_floor, o_guardian },
        { 'H', -1, t_floor, o_hero }, { 'Z', t_rock, -1, o_shrine },
    };
    ex_map(&p, "Shrine", SHRINE, 15, sk, (int)(sizeof sk / sizeof sk[0]), 2, 0, -1);

    if (st_project_add_var(&p, "hearts", 3) < 0 || st_project_add_var(&p, "key", 0) < 0 || st_project_add_var(&p, "gate open", 0) < 0)
        ex_die("cannot add the variables");

    /*                  name     wave              from  to   att hold decay duty vib spd arp at  vol */
    ex_effect(&p, "swing",  ST_WAVE_NOISE,   2000,  600,  0,  20,  90, 50,  0,  0,  0,  0, 30);
    ex_effect(&p, "hit",    ST_WAVE_SQUARE,   400,  200,  0,  20,  60, 30,  0,  0,  0,  0, 40);
    ex_effect(&p, "poof",   ST_WAVE_NOISE,    600,  100,  0,  30, 200, 50,  0,  0,  0,  0, 45);
    ex_effect(&p, "cut",    ST_WAVE_NOISE,   1500,  800,  0,  10,  80, 50,  0,  0,  0,  0, 35);
    ex_effect(&p, "hurt",   ST_WAVE_SQUARE,   300,  100,  0,  60, 150, 25, 60,250,  0,  0, 50);
    ex_effect(&p, "heart",  ST_WAVE_SINE,     880,  880,  0,  50, 200, 50,  0,  0,  7, 60, 45);
    ex_effect(&p, "key",    ST_WAVE_SQUARE,   523,  523,  0, 150, 300, 50, 10, 60, 12,150, 45);
    ex_effect(&p, "gate",   ST_WAVE_SAW,       80,   60, 30, 500, 400, 50, 30, 20,  0,  0, 55);
    ex_effect(&p, "stairs", ST_WAVE_TRIANGLE, 600,  200,  0,  80, 150, 50,  0,  0,  0,  0, 40);
    ex_effect(&p, "start",  ST_WAVE_TRIANGLE, 392,  392,  0, 120, 200, 50,  0,  0,  7, 90, 45);
    ex_effect(&p, "win",    ST_WAVE_SQUARE,   392,  392,  0, 400, 600, 50, 20, 55, 12,250, 45);

    st_tune *t = ex_tune(&p, "Glade Theme", 120);
    ex_channel(t, 0, "D5 - - A4  - - D5 -  E5 F#5 G5 -  F#5 - E5 -  D5 - - B4  - - D5 -  E5~ - - -  - - . . "
                     "G5 - - F#5  - - E5 -  F#5 - D5 -  B4 - - -  A4 - B4 D5  E5 - F#5 E5  D5~ - - -  - - . . ");
    ex_channel(t, 1, "D3 . A3 .  D3 . A3 .  G2 . D3 .  G2 . D3 .  B2 . F#3 .  B2 . F#3 .  A2 . E3 .  A2 . E3 . "
                     "G2 . D3 .  G2 . D3 .  D3 . A3 .  B2 . F#3 .  G2 . D3 .  A2 . E3 .  D3 . A3 .  D3 . . . ");
    ex_channel(t, 2, "F#4 . . .  F#4 . . .  G4 . . .  G4 . . .  F#4 . . .  F#4 . . .  E4 . . .  E4 . . . "
                     "D4 . . .  D4 . . .  F#4 . . .  D4 . . .  D4 . . .  C#4 . . .  D4 . . .  D4 . . . ");
    t->wave[0] = ST_WAVE_SQUARE;
    t->volume[0] = 40;
    t->decay[0] = 300;
    t->wave[1] = ST_WAVE_TRIANGLE;
    t->wave[2] = ST_WAVE_SINE;
    t->volume[2] = 30;
    t->decay[2] = 250;
    t->volume[3] = 0;
    t = ex_tune(&p, "Cave Echoes", 90);
    ex_channel(t, 0, "A4e . . .  . . C5e .  . . B4e .  . . . .  G4e . . .  . . A4e .  . . E4e .  . . . . ");
    ex_channel(t, 1, "A2 - - -  - - - -  - - - -  - - - -  F2 - - -  - - - -  E2 - - -  - - - - ");
    t->wave[0] = ST_WAVE_SINE;
    t->volume[0] = 45;
    t->wave[1] = ST_WAVE_TRIANGLE;
    t->volume[3] = 0;
    t = ex_tune(&p, "Guardian", 150);
    ex_channel(t, 0, "E4 E4 G4 E4  Bb4 - A4 -  E4 E4 G4 E4  B4\\ - - -  E4 E4 G4 E4  Bb4 - A4 -  G4 F#4 E4 D4  E4t - - - ");
    ex_channel(t, 1, "E2 . E2 E3  E2 . E2 E3  E2 . E2 E3  E2 . E2 E3  C2 . C2 C3  C2 . C2 C3  D2 . D2 D3  D2 . B1 . ");
    ex_channel(t, 3, "C2 . G5! .  C2 C2 G5! .  C2 . G5! .  C2 C2 G5! G5!  C2 . G5! .  C2 C2 G5! .  C2 . G5! .  C2 C2 C2 C2 ");
    t->wave[0] = ST_WAVE_SAW;
    t->volume[0] = 35;
    t->wave[1] = ST_WAVE_SQUARE;
    t->volume[1] = 30;
    t->volume[3] = 40;
    snprintf(p.map[0].music, ST_NAME_MAX, "Glade Theme");
    snprintf(p.map[1].music, ST_NAME_MAX, "Cave Echoes");
    snprintf(p.map[2].music, ST_NAME_MAX, "Guardian");

    int pic = ex_picture(&p, "title picture", 64, 48, 2, 3, title_pic);
    ex_card(&p.title, "HERO OF THE GLADE", "A: swing your sword", "Press A to start", pic, "play", 3, 0, 0, 4, false, "Glade Theme");
    ex_card(&p.ending, "THE GLADE IS SAFE", "Thank you, hero!", "Press A to play again", pic, "play", 3, 0, 0, 4, true, "Glade Theme");
    (void)s_heart;
    /* what the console's Library shows: a description and an icon from a sprite */
    snprintf(p.description, sizeof p.description, "A sword adventure seen from above: a glade, a cave with a key, a sealed shrine and its stone guardian.");
    st_project_icon_from_sprite(&p, s_hero, 0);
    ex_save(&p, dir);
}

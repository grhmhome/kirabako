/* Example "Star Patrol": a space shooter. Shows: a top-down player used as a ship, objects spawned and moved by
 * their scripts (lasers, enemies, sparks), game.touching, game.hurt and on_hurt (lives instead of going back to the
 * start), hazard objects, a manager object that draws stars behind everything (on_draw) and the lives, score and
 * waves over it (on_hud), and a boss. */
#include "ex_kit.h"
#include "demos.h"

static const char COMMAND_LUA[] =
"-- The \"command\" object runs the battle: it sends the waves, draws the stars behind\n"
"-- everything (on_draw) and the score, lives and banners over it (on_hud). It has no\n"
"-- picture of its own. game.spawn makes new objects; their own scripts move them.\n"
"\n"
"local stars, t, wave, queue, banner, banner_t, boss, won_t\n"
"\n"
"-- each wave: how many drones, how they fly (1 weave, 2 swoop, 3 dive), seconds between them, do they shoot\n"
"local WAVES = {\n"
"  { count = 6,  path = 1, gap = 0.7, shoot = false },\n"
"  { count = 8,  path = 2, gap = 0.5, shoot = false },\n"
"  { count = 10, path = 3, gap = 0.45, shoot = true },\n"
"}\n"
"\n"
"function on_start(self)\n"
"  stars = {}\n"
"  for i = 1, 40 do stars[i] = { x = kb.rnd(240), y = kb.rnd(240), speed = 20 + kb.rnd(60) } end\n"
"  t, wave, queue, boss, won_t = 0, 0, {}, nil, nil\n"
"  game.set_var(\"lives\", 3)\n"
"  game.data.boss_down = false\n"
"end\n"
"\n"
"local function start_wave(n)\n"
"  wave = n\n"
"  banner, banner_t = n <= #WAVES and (\"WAVE \" .. n) or \"WARNING: MOTHERSHIP\", 2\n"
"  game.sound(\"alert\")\n"
"  game.log(\"patrol: \" .. banner)\n"
"  if n <= #WAVES then\n"
"    local w = WAVES[n]\n"
"    for i = 1, w.count do\n"
"      queue[#queue + 1] = { at = t + 1.5 + i * w.gap, path = w.path, shoot = w.shoot, side = i % 2 }\n"
"    end\n"
"  else\n"
"    queue[#queue + 1] = { at = t + 2.5, boss = true }\n"
"  end\n"
"end\n"
"\n"
"function on_update(self)\n"
"  t = t + 1 / 60\n"
"  for _, s in ipairs(stars) do\n"
"    s.y = s.y + s.speed / 60\n"
"    if s.y > 240 then s.y, s.x = 0, kb.rnd(240) end\n"
"  end\n"
"  if banner_t then banner_t = banner_t - 1 / 60 if banner_t <= 0 then banner_t = nil end end\n"
"  -- send what is due\n"
"  local i = 1\n"
"  while i <= #queue do\n"
"    local q = queue[i]\n"
"    if t >= q.at then\n"
"      table.remove(queue, i)\n"
"      if q.boss then\n"
"        boss = game.spawn(\"mothership\", 120, -10)\n"
"      else\n"
"        local x = q.path == 2 and (q.side == 0 and 20 or 220) or 40 + kb.rnd(160)\n"
"        local d = game.spawn(\"drone\", x, -12)\n"
"        d.path, d.shoot, d.x0, d.side = q.path, q.shoot, x, q.side\n"
"      end\n"
"    else\n"
"      i = i + 1\n"
"    end\n"
"  end\n"
"  -- the next wave when this one is gone\n"
"  if #queue == 0 and #game.objects(\"drone\") == 0 and wave <= #WAVES then start_wave(wave + 1) end\n"
"  if game.data.boss_down and not won_t then won_t = t game.music(nil) end\n"
"  if won_t and t - won_t > 2 then game.win() end\n"
"end\n"
"\n"
"function on_draw(self)\n"
"  for _, s in ipairs(stars) do\n"
"    kb.pset(math.floor(s.x), math.floor(s.y), s.speed > 60 and 4 or (s.speed > 40 and 3 or 1))\n"
"  end\n"
"end\n"
"\n"
"function on_hud(self)\n"
"  kb.text(string.format(\"%06d\", game.score()), 4, 4, 4)\n"
"  for i = 1, game.var(\"lives\") do game.draw_sprite(\"life\", 0, 240 - i * 10, 3) end\n"
"  if banner_t and math.floor(banner_t * 4) % 2 == 0 then kb.textc(banner, 120, 100, 4, #banner > 8 and 1 or 2) end\n"
"  if boss and boss.alive then                           -- the mothership's strength\n"
"    kb.rect(60, 14, 120, 5, 1)\n"
"    kb.rectfill(61, 15, math.floor(118 * boss.hp / 30), 3, 2)\n"
"  end\n"
"  if won_t then kb.textc(\"MOTHERSHIP DOWN!\", 120, 110, 4) end\n"
"end\n";

static const char SHIP_LUA[] =
"-- The ship moves by itself (it is a top-down player). This script fires: hold A.\n"
"-- on_hurt: hit by something - one life fewer; returning true keeps the ship where it is.\n"
"local cooldown = 0\n"
"\n"
"function on_update(self)\n"
"  cooldown = cooldown - 1 / 60\n"
"  if kb.btn(\"A\") and cooldown <= 0 then\n"
"    game.spawn(\"laser\", self.x - 4, self.y - 12)\n"
"    game.spawn(\"laser\", self.x + 4, self.y - 12)\n"
"    game.sound(\"laser\")\n"
"    cooldown = 0.16\n"
"  end\n"
"end\n"
"\n"
"function on_hurt(self)\n"
"  game.add_var(\"lives\", -1)\n"
"  game.spawn(\"spark\", self.x, self.y)\n"
"  game.shake(0.3)\n"
"  if game.var(\"lives\") <= 0 then\n"
"    self.alive = false\n"
"    game.log(\"patrol: ship lost\")\n"
"    game.end_game()\n"
"  end\n"
"  return true\n"
"end\n";

static const char LASER_LUA[] =
"-- A laser flies up; it hits the first drone or mothership it touches.\n"
"function on_update(self)\n"
"  self.y = self.y - 5\n"
"  if self.y < -10 then game.remove(self) return end\n"
"  for _, name in ipairs({ \"drone\", \"mothership\" }) do\n"
"    for _, e in ipairs(game.objects(name)) do\n"
"      if game.touching(self, e) then\n"
"        game.remove(self)\n"
"        e.hp = e.hp - 1\n"
"        e.flash = 0.08\n"
"        if e.hp <= 0 then\n"
"          game.remove(e)\n"
"          game.spawn(\"spark\", e.x, e.y)\n"
"          game.sound(\"boom\")\n"
"          if name == \"mothership\" then\n"
"            game.add_score(500)\n"
"            game.data.boss_down = true\n"
"            for k = 1, 6 do game.spawn(\"spark\", e.x - 20 + kb.rnd(40), e.y - 12 + kb.rnd(14)) end\n"
"          else\n"
"            game.add_score(10)\n"
"          end\n"
"        else\n"
"          game.sound(\"hit\")\n"
"        end\n"
"        return\n"
"      end\n"
"    end\n"
"  end\n"
"end\n";

static const char DRONE_LUA[] =
"-- A drone flies down the screen on one of three paths; some shoot at the ship.\n"
"function on_start(self) self.hp, self.t, self.path = 1, 0, 1 end\n"
"\n"
"function on_update(self)\n"
"  self.t = self.t + 1 / 60\n"
"  local t = self.t\n"
"  if self.path == 1 then                          -- weaving\n"
"    self.y = self.y + 0.7\n"
"    self.x = self.x0 + math.sin(t * 2.5) * 30\n"
"  elseif self.path == 2 then                      -- swooping in from a side\n"
"    local dir = self.side == 0 and 1 or -1\n"
"    self.x = self.x + dir * 1.3\n"
"    self.y = self.y + 0.6 + math.sin(t * 3) * 0.8\n"
"  else                                            -- dropping, then diving at the ship\n"
"    if t < 1.2 then self.y = self.y + 1.0\n"
"    else\n"
"      local p = game.player\n"
"      if p and p.alive then self.x = self.x + (p.x > self.x and 0.6 or -0.6) end\n"
"      self.y = self.y + 1.8\n"
"    end\n"
"  end\n"
"  if self.shoot and t > 0.8 and kb.rnd() < 0.008 then\n"
"    local z = game.spawn(\"zap\", self.x, self.y + 6)\n"
"    z.vx, z.vy = 0, 2.2\n"
"    game.sound(\"zap\")\n"
"  end\n"
"  if self.y > 260 or self.x < -20 or self.x > 260 then game.remove(self) end\n"
"end\n"
"\n"
"-- flying into the ship hurts it, and the drone is gone\n"
"function on_touch(self, player)\n"
"  game.hurt(player)\n"
"  game.remove(self)\n"
"  game.spawn(\"spark\", self.x, self.y)\n"
"end\n";

static const char ZAP_LUA[] =
"-- An enemy shot: it flies in a straight line (vx, vy: pixels a frame).\n"
"function on_update(self)\n"
"  self.x = self.x + (self.vx or 0)\n"
"  self.y = self.y + (self.vy or 2)\n"
"  if self.y > 250 or self.y < -10 or self.x < -10 or self.x > 250 then game.remove(self) end\n"
"end\n"
"function on_touch(self, player)\n"
"  game.hurt(player)\n"
"  game.remove(self)\n"
"end\n";

static const char MOTHERSHIP_LUA[] =
"-- The mothership: comes down, slides from side to side, and fires fans of shots.\n"
"function on_start(self) self.hp, self.t, self.reload = 30, 0, 2 end\n"
"\n"
"function on_update(self)\n"
"  self.t = self.t + 1 / 60\n"
"  if self.y < 56 then self.y = self.y + 0.5\n"
"  else self.x = 120 + math.sin(self.t * 0.9) * 80 end\n"
"  self.reload = self.reload - 1 / 60\n"
"  if self.reload <= 0 then\n"
"    local n = self.hp < 15 and 5 or 3                -- angrier when hurt\n"
"    for i = 1, n do\n"
"      local a = math.pi / 2 + (i - (n + 1) / 2) * 0.35\n"
"      local z = game.spawn(\"zap\", self.x, self.y + 4)\n"
"      z.vx, z.vy = math.cos(a) * 1.8, math.sin(a) * 1.8\n"
"    end\n"
"    game.sound(\"zap\")\n"
"    self.reload = self.hp < 15 and 0.9 or 1.4\n"
"  end\n"
"  if self.flash then self.flash = self.flash - 1 / 60 if self.flash <= 0 then self.flash = nil end end\n"
"end\n"
"\n"
"-- when hit it flashes: drawn again in the lightest colour over its picture\n"
"function on_draw(self)\n"
"  if self.flash then\n"
"    for c = 1, 3 do kb.pal(c, 4) end\n"
"    game.draw_sprite(\"mothership\", 0, self.x - self.ox, self.y - self.oy)\n"
"    kb.pal()\n"
"  end\n"
"end\n"
"\n"
"function on_touch(self, player) game.hurt(player) end\n";

static const char SPARK_LUA[] =
"-- An explosion: its animation plays once, then it goes.\n"
"function on_start(self) self.t = 0 end\n"
"function on_update(self)\n"
"  self.t = self.t + 1 / 60\n"
"  if self.t > 0.3 then game.remove(self) end\n"
"end\n";

static const char *const SHIP[] = {
    ".......44.......", ".......44.......", "......4334......", "......4334......",
    ".....443344.....", ".....433334.....", "....44333344....", "..2.43344334.2..",
    "..2443344334422.", ".24433322333442.", "2443333223333442", "4433332222333344",
    "44.33.2222.33.44", "4...1..22..1...4", "......2..2......", "......3..3......",
    /* frame 2: the flame flickers */
    ".......44.......", ".......44.......", "......4334......", "......4334......",
    ".....443344.....", ".....433334.....", "....44333344....", "..2.43344334.2..",
    "..2443344334422.", ".24433322333442.", "2443333223333442", "4433332222333344",
    "44.33.2222.33.44", "4...1..22..1...4", "......3..3......", "......4..4......",
};
static const char *const LIFE[] = {
    "...44...", "..4334..", "..4334..", ".433334.", "43333334", "4.3223.4", "...22...", "........",
};
static const char *const LASER[] = { "44", "44", "33", "33", "33", "22", "22", "11" };
static const char *const DRONE[] = {
    "................", ".....222222.....", "...2233333322...", "..233444444332..",
    ".23344111144332.", ".23341111114332.", "2334411441144332", "2333414444143332",
    "2333414444143332", "2334411441144332", ".23341111114332.", ".23344111144332.",
    "..233444444332..", "...2233333322...", ".....222222.....", "................",
    "................", ".....222222.....", "...2233333322...", "..233444444332..",
    ".23344111144332.", ".23341411414332.", "2334414114144332", "2333411441143332",
    "2333411441143332", "2334414114144332", ".23341411414332.", ".23344111144332.",
    "..233444444332..", "...2233333322...", ".....222222.....", "................",
};
static const char *const ZAP[] = {
    "..22..", ".2442.", "244442", "244442", ".2442.", "..22..",
    "..44..", ".4224.", "422224", "422224", ".4224.", "..44..",
};
static const char *const SPARK[] = {
    "................", "................", "................", "................",
    "................", "......4..4......", ".......44.......", "......4444......",
    "......4444......", ".......44.......", "......4..4......", "................",
    "................", "................", "................", "................",
    "................", "................", "....3.....3.....", ".....3...3......",
    "......4.4.......", "....3.4444.3....", ".....444444.....", "...3444224443...",
    "....44422444....", ".....444444.....", "....3.4444.3....", "......4.4.......",
    ".....3...3......", "....3.....3.....", "................", "................",
    "..2.....2.....2.", "...2....2....2..", "....2.......2...", ".....1..2..1....",
    "..........1.....", "...1.1.....1.1..", "2.....1...1....2", ".22.1.......1.2.",
    "....1...2..1....", "..2.....2...1...", ".....1.....1....", "....2...2...2...",
    "...2.........2..", "..2.....2.....2.", "................", "................",
};

/* the mothership: drawn from code (48 x 24) */
static void mothership_pic(uint8_t *px, int w, int h, int frame) {
    for (int y = 0; y < h; y++) {
        int half = y < 8 ? 6 + y * 2 : y < 16 ? 22 : 22 - (y - 16) * 2;   /* a wide hull, narrow at the top */
        for (int x = 24 - half; x < 24 + half; x++) ex_pset(px, w, h, x, y, y < 3 ? 3 : (x + y) % 7 == 0 ? 1 : 2);
    }
    ex_rect(px, w, h, 18, 3, 12, 5, 3);                 /* the bridge */
    ex_rect(px, w, h, 20, 4, 8, 2, 4);
    for (int i = 0; i < 5; i++) ex_rect(px, w, h, 6 + i * 8, 11, 4, 3, (i + frame) % 2 ? 4 : 3);   /* lights */
    ex_rect(px, w, h, 4, 15, 40, 1, 1);
    for (int i = 0; i < 3; i++) ex_rect(px, w, h, 12 + i * 10, 20, 4, 4, frame ? 3 : 4);         /* engines */
}

static void title_pic(uint8_t *px, int w, int h, int frame) {
    for (int i = 0; i < 30; i++) ex_pset(px, w, h, (i * 37 + frame * 3) % w, (i * 23 + i / 3) % h, i % 3 ? 1 : 3);
    /* the ship, big, from the sprite rows */
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            char c = SHIP[frame * 16 + y][x];
            if (c != '.') ex_rect(px, w, h, 16 + x * 2, 12 + y * 2, 2, 2, c - '0');
        }
}

static const char *const T_SPACE[] = {
    "0000000000000000", "0000000000000000", "0000000000000000", "0000000000000000",
    "0000000000000000", "0000000000000000", "0000000000000000", "0000000000000000",
    "0000000000000000", "0000000000000000", "0000000000000000", "0000000000000000",
    "0000000000000000", "0000000000000000", "0000000000000000", "0000000000000000",
};

void make_starfield(const char *dir) {
    st_project p;
    st_project_init(&p, "Star Patrol");
    ex_tiles_reset();
    snprintf(p.id, sizeof p.id, "studio.star-patrol");
    snprintf(p.developer, sizeof p.developer, "Kirabako Studio example");
    snprintf(p.version, sizeof p.version, "1.0.0");
    p.pal[0] = (st_palette){ "Deep Space", { 0x0a0a1c, 0x3c3170, 0xd9527d, 0x6fd4ea, 0xfff6da } };

    int s_ship = ex_sprite(&p, "ship", 16, 16, 2, 12, SHIP);
    ex_hitbox(&p.spr[s_ship], 5, 4, 6, 9);
    ex_sprite(&p, "life", 8, 8, 1, 1, LIFE);
    int s_laser = ex_sprite(&p, "laser", 2, 8, 1, 1, LASER);
    int s_drone = ex_sprite(&p, "drone", 16, 16, 2, 6, DRONE);
    ex_hitbox(&p.spr[s_drone], 2, 2, 12, 12);
    p.spr[s_drone].oy = 8;
    int s_zap = ex_sprite(&p, "zap", 6, 6, 2, 10, ZAP);
    ex_hitbox(&p.spr[s_zap], 1, 1, 4, 4);
    p.spr[s_zap].oy = 3;
    int s_boss = ex_picture(&p, "mothership", 48, 24, 2, 4, mothership_pic);
    ex_hitbox(&p.spr[s_boss], 4, 2, 40, 20);
    int s_spark = ex_sprite(&p, "spark", 16, 16, 3, 10, SPARK);
    p.spr[s_spark].anims[0].loop = false;
    p.spr[s_spark].oy = 8;

    if (st_project_add_tileset(&p, "space", 16) != 0) ex_die("cannot add the tile set");
    ex_tile(&p, T_SPACE, false, NULL);

    ex_script(&p, "command", COMMAND_LUA);
    ex_script(&p, "ship", SHIP_LUA);
    ex_script(&p, "laser", LASER_LUA);
    ex_script(&p, "drone", DRONE_LUA);
    ex_script(&p, "zap", ZAP_LUA);
    ex_script(&p, "mothership", MOTHERSHIP_LUA);
    ex_script(&p, "spark", SPARK_LUA);
    int o_command = ex_object(&p, "command", ST_BEH_NONE, -1, NULL, NULL, "command");
    int o_ship = ex_object(&p, "ship", ST_BEH_TOPDOWN, s_ship, "play", "play", "ship");
    p.obj[o_ship].speed = 110;
    ex_object(&p, "laser", ST_BEH_NONE, s_laser, NULL, NULL, "laser");
    ex_object(&p, "drone", ST_BEH_HAZARD, s_drone, "play", "play", "drone");
    ex_object(&p, "zap", ST_BEH_HAZARD, s_zap, "play", "play", "zap");
    ex_object(&p, "mothership", ST_BEH_HAZARD, s_boss, "play", "play", "mothership");
    ex_object(&p, "spark", ST_BEH_NONE, s_spark, "play", "play", "spark");

    static const char *const MAP[] = {
        "c..............", "...............", "...............", "...............", "...............",
        "...............", "...............", "...............", "...............", "...............",
        "...............", "...............", "...............", ".......s.......", "...............",
    };
    ex_key keys[] = { { '.', -1, -1, -1 }, { 'c', -1, -1, o_command }, { 's', -1, -1, o_ship } };
    ex_map(&p, "Sector 7", MAP, 15, keys, 3, 0, 0, -1);
    if (st_project_add_var(&p, "lives", 3) < 0) ex_die("cannot add the variable");

    /*                 name     wave              from  to   att hold decay duty vib spd arp at  vol */
    ex_effect(&p, "laser", ST_WAVE_SQUARE,  1400,  500,  0,  10,  70, 20,  0,  0,  0,  0, 25);
    ex_effect(&p, "hit",   ST_WAVE_SQUARE,   300,  200,  0,  10,  40, 50,  0,  0,  0,  0, 35);
    ex_effect(&p, "boom",  ST_WAVE_NOISE,    400,   60,  0,  40, 380, 50,  0,  0,  0,  0, 60);
    ex_effect(&p, "zap",   ST_WAVE_SAW,      900,  700,  0,  20,  60, 50, 50,300,  0,  0, 25);
    ex_effect(&p, "hurt",  ST_WAVE_NOISE,    200,   40,  0, 100, 500, 50,  0,  0,  0,  0, 75);
    ex_effect(&p, "alert", ST_WAVE_SQUARE,   660,  660,  0, 120, 100, 50,  0,  0, -5,110, 35);
    ex_effect(&p, "start", ST_WAVE_TRIANGLE, 220,  880,  0, 200, 200, 50,  0,  0,  0,  0, 55);
    ex_effect(&p, "win",   ST_WAVE_SQUARE,   523,  523,  0, 300, 500, 50, 20, 55, 12,180, 45);

    st_tune *t = ex_tune(&p, "Launch", 96);
    ex_channel(t, 0, "C4~ - - -  - - - -  G4~ - - -  - - - -  Bb4~ - - -  A4~ - - -  G4~ - - -  - - . . ");
    ex_channel(t, 1, "C3M - - -  - - - -  Eb3M - - -  - - - -  F3M - - -  - - - -  G3M - - -  - - - - ");
    t->wave[0] = ST_WAVE_TRIANGLE;
    t->wave[1] = ST_WAVE_SQUARE;
    t->volume[1] = 30;
    t->volume[3] = 0;
    /* four parts, 64 steps each: the theme, a soaring middle, a breakdown of short stabs over pulsing octaves,
     * and the theme again rising at the end; the drums change with each part */
    t = ex_tune(&p, "Patrol", 140);
    ex_channel(t, 0, "G4 . G4 Bb4  C5 - - .  Bb4 . G4 .  F4 - G4 -  G4 . G4 Bb4  C5 - Eb5 -  D5t - - -  - - . .  C5 . C5 Eb5  F5 - - .  Eb5 . C5 .  Bb4 - C5 -  D5 . C5 Bb4  G4 - F4 -  G4~ - - -  - - . . "
                     "Eb5~ - - -  - - D5 -  C5 - - -  Bb4 - - -  Ab4 - - -  C5 - Eb5 -  G5/ - - -  - - . .  F5~ - - -  - - Eb5 -  D5 - - -  C5 - - -  Bb4 - D5 -  F5 - Ab5 -  G5~ - - -  - - - . "
                     "C6! . . .  . . . .  G5! . . .  . . . .  Ab5! . . .  . . . .  G5! . . .  F5! . Eb5! .  C6! . . .  . . . .  G5! . . .  . . . .  Bb5! . . .  Ab5! . . .  G5\\ - - -  - - . . "
                     "G4 . G4 Bb4  C5 - - .  Eb5 . D5 .  C5 - Bb4 -  C5 . Eb5 F5  G5 - Bb5 -  Ab5t - - -  G5 - . .  F5 . Eb5 D5  Eb5 - - .  D5 . C5 .  Bb4 - G4 -  C5~ - - -  - - - -  - - - -  . . . . ");
    ex_channel(t, 1, "C3m - . C3m  - - . .  C3m - . C3m  - - . .  C3m - . C3m  - - . .  C3m - . C3m  - - . .  Ab2M - . Ab2M  - - . .  Ab2M - . Ab2M  - - . .  G2M - . G2M  - - . .  G2M - . G2M  - - . . "
                     "Ab2M - . Ab2M  - - . .  Ab2M - . Ab2M  - - . .  Bb2M - . Bb2M  - - . .  Bb2M - . Bb2M  - - . .  F2m - . F2m  - - . .  F2m - . F2m  - - . .  G2M - . G2M  - - . .  G2M - . G2M  - - . . "
                     "C2 . C3 .  C2 . C3 .  C2 . C3 .  C2 . C3 .  Ab1 . Ab2 .  Ab1 . Ab2 .  Ab1 . Ab2 .  Ab1 . Ab2 .  Bb1 . Bb2 .  Bb1 . Bb2 .  Bb1 . Bb2 .  Bb1 . Bb2 .  G1 . G2 .  G1 . G2 .  G1 . G2 .  B1 . D2 . "
                     "C3m - . C3m  - - . .  C3m - . C3m  - - . .  Ab2M - . Ab2M  - - . .  Ab2M - . Ab2M  - - . .  F2m - . F2m  - - . .  F2m - . F2m  - - . .  G2M - . G2M  - - . .  G2M - . G2M  - - . . ");
    ex_channel(t, 3, "C2 . G5! .  G5! . G5! .  C2 . G5! .  G5! C2 G5! .  C2 . G5! .  G5! . G5! .  C2 . G5! .  G5! C2 G5! .  C2 . G5! .  G5! . G5! .  C2 . G5! .  G5! C2 G5! .  C2 . G5! .  G5! . G5! .  C2 . G5! .  C2 C2 C2 C2 "
                     "C2 . . .  G5! . . .  C2 . . C2  G5! . . G5e  C2 . . .  G5! . . .  C2 . . C2  G5! . . G5e  C2 . . .  G5! . . .  C2 . . C2  G5! . . G5e  C2 . G5! .  G5! . G5! .  C2 . G5! .  C2 C2 C2 C2 "
                     "C2 . G5! .  C2 . G5! .  C2 . G5! .  C2 . G5! G5!  C2 . G5! .  C2 . G5! .  C2 . G5! .  C2 . G5! G5!  C2 . G5! .  C2 . G5! .  C2 . G5! .  C2 . G5! G5!  C2 . G5! .  G5! . G5! .  C2 . G5! .  C2 C2 C2 C2 "
                     "C2 . G5! .  G5! . G5! .  C2 . G5! .  G5! C2 G5! .  C2 . G5! .  G5! . G5! .  C2 . G5! .  G5! C2 G5! .  C2 . G5! .  G5! . G5! .  C2 . G5! .  G5! C2 G5! .  C2 C2 G5! G5!  C2 C2 G5! G5!  C2 C2 C2 C2  C2 . . . ");
    t->wave[1] = ST_WAVE_SQUARE;
    t->volume[0] = 45;
    t->volume[1] = 25;
    t->volume[3] = 35;
    snprintf(p.map[0].music, ST_NAME_MAX, "Patrol");

    int pic = ex_picture(&p, "title picture", 64, 48, 2, 8, title_pic);
    ex_card(&p.title, "STAR PATROL", "Arrows fly, hold A to fire", "Press A to launch", pic, "play", 3, 0, 0, 4, false, "Launch");
    ex_card(&p.ending, "MISSION OVER", "Lives left: {lives}", "Press A to fly again", pic, "play", 2, 0, 0, 4, true, "Launch");
    /* what the console's Library shows: a description and an icon from a sprite */
    snprintf(p.description, sizeof p.description, "A space shooter: three waves of drones, then the mothership. Arrows fly, hold A to fire.");
    st_project_icon_from_sprite(&p, s_ship, 0);
    ex_save(&p, dir);
}

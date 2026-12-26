/* Pebble Cup: a kart racer. Two circuits made of shaped, painted ground in the 3D map editor, the ready-made driving
 * player, a kart brought in as an OBJ model, and one map script for the race itself (laps, rivals, places, the little
 * map). The road's middle is marked with invisible triggers called "way 1", "way 2", ...: the rivals drive along
 * them, and laps are counted with them, so a circuit can be changed by moving them. */
#include <math.h>

#include "demos.h"
#include "ex_song.h"
#include "st_world.h"

/* ------------------------------------------------------------------ the race, in Lua */
static const char RACE[] =
"-- The race: both circuits use this script (World tab, the map's settings, Script).\n"
"-- The road is marked by invisible triggers called \"way 1\", \"way 2\", ... Move them to change where the rivals drive\n"
"-- and how laps are counted; the first one is the start line.\n"
"local LAPS = 3\n"
"local POINTS = { 10, 7, 5, 3 }        -- for finishing 1st, 2nd, 3rd, 4th\n"
"local ORDINAL = { \"1ST\", \"2ND\", \"3RD\", \"4TH\" }\n"
"-- how fast each rival is (1 is your top speed) and how far from the middle of the road it drives, in blocks\n"
"local RIVALS = { { pace = 0.98, side = 0.9 }, { pace = 0.94, side = -1.0 }, { pace = 0.90, side = 0.1 } }\n"
"\n"
"local way, karts, me, state, clock, results\n"
"\n"
"local function wrap(i) return (i - 1) % #way + 1 end\n"
"\n"
"-- a smooth line through the markers: the place `u` markers round the circuit (1 is the first), `side` blocks off it\n"
"local function road(u, side)\n"
"  local i = math.floor(u)\n"
"  local t = u - i\n"
"  local a, b, c, d = way[wrap(i - 1)], way[wrap(i)], way[wrap(i + 1)], way[wrap(i + 2)]\n"
"  local function mix(k)\n"
"    local p0, p1, p2, p3 = a[k], b[k], c[k], d[k]\n"
"    local v = p1 + 0.5 * t * (p2 - p0 + t * (2 * p0 - 5 * p1 + 4 * p2 - p3 + t * (3 * (p1 - p2) + p3 - p0)))\n"
"    local slope = 0.5 * (p2 - p0) + t * (2 * p0 - 5 * p1 + 4 * p2 - p3) + 1.5 * t * t * (3 * (p1 - p2) + p3 - p0)\n"
"    return v, slope\n"
"  end\n"
"  local x, sx = mix(\"x\")\n"
"  local z, sz = mix(\"z\")\n"
"  local l = math.max(0.01, math.sqrt(sx * sx + sz * sz))   -- blocks from one marker to the next here\n"
"  return x + sz / l * side, z - sx / l * side, math.atan(sx, sz), l\n"
"end\n"
"\n"
"local function turn_towards(from, to, part)\n"
"  local d = (to - from + math.pi) % (2 * math.pi) - math.pi\n"
"  return from + d * part\n"
"end\n"
"\n"
"function on_start()\n"
"  way, karts, results = {}, {}, {}\n"
"  while game.thing(\"way \" .. #way + 1) do\n"
"    local t = game.thing(\"way \" .. #way + 1)\n"
"    way[#way + 1] = { x = t.x, z = t.z }\n"
"  end\n"
"  me = { player = true, u = #way + 1 - 0.6, best = 1, name = \"YOU\" }\n"
"  karts[1] = me\n"
"  for i, r in ipairs(RIVALS) do\n"
"    local t = game.thing(\"rival \" .. i)\n"
"    if t then\n"
"      karts[#karts + 1] = { thing = t, u = #way + 1 - 0.6 - (i > 1 and 0.5 or 0) , pace = r.pace, side = r.side, v = 0, bumped = 0, name = \"KART \" .. i }\n"
"    end\n"
"  end\n"
"  for _, k in ipairs(karts) do k.lap, k.start_u = 0, k.u end\n"
"  me.lap_time, me.best_lap = 0, nil\n"
"  state, clock = \"ready\", 0\n"
"  place_rivals(0)\n"
"  game.freeze(true)                   -- nobody drives until GO\n"
"  game.log(\"race: \" .. game.map_name() .. \", \" .. #way .. \" markers\")\n"
"end\n"
"\n"
"-- moves the rivals along the road, `dt` seconds\n"
"function place_rivals(dt)\n"
"  local p = game.player\n"
"  for i, k in ipairs(karts) do\n"
"    if k.thing then\n"
"      local x, z, heading, l = road(k.u, k.side)\n"
"      -- slower where the road bends; a little faster behind you and slower ahead of you, to keep the race close\n"
"      local _, _, ahead = road(k.u + 1.5, k.side)\n"
"      local bend = math.abs((ahead - heading + math.pi) % (2 * math.pi) - math.pi)\n"
"      local gap = math.max(-1, math.min(1, (me.u - k.u) / 6))\n"
"      local want = p.speed * k.pace * (1 - math.min(0.22, bend * 0.22)) * (1 + gap * 0.1)\n"
"      if k.done then want = want * 0.6 end\n"
"      if k.bumped > 0 then k.bumped, want = k.bumped - dt, want * 0.5 end\n"
"      k.v = k.v + math.max(-14 * dt, math.min(5 * dt, want - k.v))\n"
"      k.u = k.u + k.v * dt / l\n"
"      x, z, heading = road(k.u, k.side)\n"
"      local t = k.thing\n"
"      t.x, t.z, t.y = x, z, game.ground_at(x, z) or t.y\n"
"      t.turn = turn_towards(t.turn, heading, dt == 0 and 1 or 0.2)\n"
"      -- karts that meet push each other apart\n"
"      local dx, dz = p.x - x, p.z - z\n"
"      local d = math.sqrt(dx * dx + dz * dz)\n"
"      if dt > 0 and d < 0.8 and math.abs(p.y - t.y) < 0.8 then\n"
"        d = math.max(d, 0.05)\n"
"        p.dx, p.dz = p.dx + dx / d * 1.6, p.dz + dz / d * 1.6\n"
"        if k.bumped <= 0 then game.sound(\"bump\") end\n"
"        k.bumped = 0.4\n"
"      end\n"
"    end\n"
"  end\n"
"end\n"
"\n"
"-- where you are on the road: only markers near the last one count, so a lap has to go all the way round\n"
"local function follow_player(dt)\n"
"  local p = game.player\n"
"  local at, best = math.floor(me.u), nil\n"
"  for i = at - 2, at + 3 do\n"
"    local a, b = way[wrap(i)], way[wrap(i + 1)]\n"
"    local sx, sz = b.x - a.x, b.z - a.z\n"
"    local t = math.max(0, math.min(1, ((p.x - a.x) * sx + (p.z - a.z) * sz) / (sx * sx + sz * sz)))\n"
"    local dx, dz = p.x - a.x - sx * t, p.z - a.z - sz * t\n"
"    local d = dx * dx + dz * dz\n"
"    if not best or d < best then best, me.u = d, i + t end\n"
"  end\n"
"  me.off = math.sqrt(best)\n"
"  local _, _, heading = road(me.u, 0)\n"
"  me.wrong = (p.v or 0) > 2 and math.cos(p.turn - heading) < -0.3\n"
"  -- far from the road for two seconds (a short cut, or lost): put back on it\n"
"  me.lost = me.off > 6 and (me.lost or 0) + dt or 0\n"
"  if me.lost > 2 then\n"
"    local x, z, h = road(me.u, 0)\n"
"    p.x, p.z, p.turn, p.dx, p.dz = x, z, h, 0, 0\n"
"    p.y = (game.ground_at(x, z) or p.y) + 0.05\n"
"    me.lost = 0\n"
"    game.message(\"Back on the road!\", 1.5)\n"
"  end\n"
"end\n"
"\n"
"local function count_laps(k)\n"
"  local lap = math.floor((k.u - 1) / #way)\n"
"  if lap > k.lap then\n"
"    k.lap = lap\n"
"    if k == me and lap > 1 then\n"
"      if not me.best_lap or me.lap_time < me.best_lap then me.best_lap = me.lap_time end\n"
"      game.log(string.format(\"race: lap %d in %.2f\", lap - 1, me.lap_time))\n"
"      if lap <= LAPS then game.sound(\"lap\") game.message(lap == LAPS and \"LAST LAP!\" or \"LAP \" .. lap, 1.5) end\n"
"    end\n"
"    if k == me then me.lap_time = 0 end\n"
"    if lap > LAPS and not k.done then\n"
"      k.done = true\n"
"      results[#results + 1] = k\n"
"      k.place, k.time = #results, clock\n"
"    end\n"
"  end\n"
"end\n"
"\n"
"local function places()\n"
"  local order = {}\n"
"  for _, k in ipairs(karts) do order[#order + 1] = k end\n"
"  table.sort(order, function(a, b)\n"
"    if a.place or b.place then return (a.place or 99) < (b.place or 99) end\n"
"    return a.u > b.u\n"
"  end)\n"
"  return order\n"
"end\n"
"\n"
"function on_update()\n"
"  local dt = 1 / 60\n"
"  local before = clock\n"
"  clock = clock + dt\n"
"  if state == \"ready\" then           -- 3, 2, 1\n"
"    if math.floor(clock) ~= math.floor(before) and clock < 3.9 then kb.tone(\"square\", 440, 0.12, 0.3):play() end\n"
"    if clock >= 4 then\n"
"      kb.tone(\"square\", 880, 0.4, 0.35):play()\n"
"      state, clock = \"race\", 0\n"
"      game.freeze(false)\n"
"      game.log(\"race: go\")\n"
"    end\n"
"    return\n"
"  end\n"
"  place_rivals(dt)\n"
"  follow_player(dt)\n"
"  if state == \"race\" then me.lap_time = me.lap_time + dt end\n"
"  for _, k in ipairs(karts) do count_laps(k) end\n"
"  if state == \"race\" then\n"
"    me.order = places()\n"
"    for i, k in ipairs(me.order) do if k == me then me.now = i end end\n"
"    if me.done then\n"
"      state, clock = \"over\", 0\n"
"      game.freeze(true)               -- the kart rolls to a stop\n"
"      game.add_score(POINTS[me.place] or 0)\n"
"      game.set_var(\"place\", me.place)\n"
"      game.sound(me.place == 1 and \"fanfare\" or \"lap\")\n"
"      game.log(\"race: finished \" .. ORDINAL[me.place])\n"
"    end\n"
"  elseif clock > 1.5 and kb.btnp(\"A\") then\n"
"    game.freeze(false)\n"
"    game.next_map()\n"
"  end\n"
"end\n"
"\n"
"-- ---------------------------------------------------------------- what is drawn over the race\n"
"local function shadowed(text, x, y, c, scale)\n"
"  kb.text(text, x + 1, y + 1, 0, scale)\n"
"  kb.text(text, x, y, c, scale)\n"
"end\n"
"local function middle(text, y, c, scale) shadowed(text, 120 - kb.textwidth(text, scale) // 2, y, c, scale) end\n"
"local function seconds(t) return string.format(\"%d:%05.2f\", t // 60, t % 60) end\n"
"\n"
"local function little_map(x, y, size)\n"
"  local s = size / 48                -- (both circuits are 48 blocks across)\n"
"  for i = 1, #way do\n"
"    local a, b = way[i], way[wrap(i + 1)]\n"
"    -- (the map is seen from above, the way you first drive going up)\n"
"    kb.line(x + size - math.floor(a.x * s), y + size - math.floor(a.z * s), x + size - math.floor(b.x * s), y + size - math.floor(b.z * s), 4)\n"
"  end\n"
"  for i = #karts, 1, -1 do\n"
"    local k = karts[i]\n"
"    local t = k.thing or game.player\n"
"    local kx, ky = x + size - math.floor(t.x * s), y + size - math.floor(t.z * s)\n"
"    kb.rectfill(kx - 2, ky - 2, 5, 5, 0)\n"
"    kb.rectfill(kx - 1, ky - 1, 3, 3, k == me and 3 or 2)\n"
"  end\n"
"end\n"
"\n"
"function on_hud()\n"
"  if not me then return end\n"
"  if state == \"ready\" then\n"
"    middle(game.map_name(), 60, 4, 2)\n"
"    local n = 4 - math.floor(clock)\n"
"    if n <= 3 and n >= 1 then middle(tostring(n), 90, 3, 4) end\n"
"    return\n"
"  end\n"
"  if state == \"over\" then\n"
"    game.box(40, 50, 160, 130)\n"
"    kb.textc(ORDINAL[me.place] .. \" PLACE!\", 120, 60, 3, 2)\n"
"    for i, k in ipairs(places()) do\n"
"      kb.text(ORDINAL[i] .. \"  \" .. k.name, 56, 72 + i * 12, k == me and 3 or 4)\n"
"      kb.text(\"+\" .. POINTS[i], 160, 72 + i * 12, k == me and 3 or 4)\n"
"    end\n"
"    kb.textc(\"BEST LAP \" .. seconds(me.best_lap or me.lap_time), 120, 140, 4)\n"
"    if clock > 1.5 then kb.textc(\"PRESS A\", 120, 160, 3) end\n"
"    return\n"
"  end\n"
"  shadowed(\"LAP \" .. math.max(1, math.min(LAPS, me.lap)) .. \"/\" .. LAPS, 6, 6, 4)\n"
"  shadowed(seconds(clock), 180, 6, 4)\n"
"  shadowed(ORDINAL[me.now or 4], 6, 18, 3, 2)\n"
"  if clock < 1 then middle(\"GO!\", 84, 3, 4) end\n"
"  if me.wrong then middle(\"WRONG WAY\", 70, 3, 2) end\n"
"  little_map(178, 176, 56)\n"
"  -- how fast\n"
"  local p = game.player\n"
"  local w = math.floor(math.max(0, math.min(1.3, (p.v or 0) / p.speed)) * 50)\n"
"  kb.rectfill(6, 226, 67, 6, 0)\n"
"  kb.rectfill(7, 227, w, 4, p.boost > 0 and 3 or 4)\n"
"end\n";

/* ------------------------------------------------------------------ the kart, as an OBJ made of boxes (it faces +z) */
static char OBJ[16000];
static int obj_n, obj_v;
static void box(double x0, double y0, double z0, double x1, double y1, double z1, double taper) {   /* taper: how much narrower the front is */
    double f = 1 - taper;
    double v[8][3] = { { x0, y0, z0 }, { x1, y0, z0 }, { x1, y1, z0 }, { x0, y1, z0 }, { x0 * f, y0, z1 }, { x1 * f, y0, z1 }, { x1 * f, y0 + (y1 - y0) * f, z1 }, { x0 * f, y0 + (y1 - y0) * f, z1 } };
    for (int i = 0; i < 8; i++) obj_n += snprintf(OBJ + obj_n, sizeof OBJ - (size_t)obj_n, "v %.3f %.3f %.3f\n", v[i][0], v[i][1], v[i][2]);
    static const int q[6][4] = { { 4, 3, 2, 1 }, { 5, 6, 7, 8 }, { 1, 2, 6, 5 }, { 3, 4, 8, 7 }, { 2, 3, 7, 6 }, { 4, 1, 5, 8 } };
    for (int i = 0; i < 6; i++)
        obj_n += snprintf(OBJ + obj_n, sizeof OBJ - (size_t)obj_n, "f %d %d %d %d\n", obj_v + q[i][0], obj_v + q[i][1], obj_v + q[i][2], obj_v + q[i][3]);
    obj_v += 8;
}
static int kart(st_project *p) {
    obj_n = snprintf(OBJ, sizeof OBJ, "# a kart: Pebble Cup\n");
    obj_v = 0;
    box(-0.26, 0.10, -0.50, 0.26, 0.26, 0.10, 0);        /* the body */
    box(-0.24, 0.10, 0.10, 0.24, 0.24, 0.62, 0.45);      /* the nose */
    box(-0.20, 0.26, -0.44, 0.20, 0.50, -0.30, 0);       /* the seat */
    box(-0.13, 0.26, -0.28, 0.13, 0.50, -0.06, 0.1);     /* the driver */
    box(-0.12, 0.52, -0.30, 0.12, 0.76, -0.04, 0.15);    /* and the helmet */
    box(-0.32, 0.40, -0.62, 0.32, 0.46, -0.48, 0);       /* the wing */
    for (int side = -1; side <= 1; side += 2) {
        double a = side < 0 ? -0.42 : 0.28, b = side < 0 ? -0.28 : 0.42;
        box(a, 0.0, -0.48, b, 0.28, -0.18, 0);           /* wheels */
        box(a * 0.95, 0.0, 0.18, b * 0.95, 0.24, 0.44, 0);
    }
    char err[200];
    int m = st_project_add_model(p, "Kart", OBJ, (size_t)obj_n, err, sizeof err);
    if (m < 0) ex_die(err);
    return m;
}

/* ------------------------------------------------------------------ a circuit */
typedef struct { double x, z; } pt;
#define SAMPLES 2400
static pt line[SAMPLES];
static double off_line(double x, double z) {
    double best = 1e9;
    for (int i = 0; i < SAMPLES; i += 3) {
        double dx = x - line[i].x, dz = z - line[i].z, d = dx * dx + dz * dz;
        if (d < best) best = d;
    }
    return sqrt(best);
}
static void smooth_line(const pt *c, int n) {   /* a closed curve through the corners */
    for (int i = 0; i < SAMPLES; i++) {
        double u = (double)i * n / SAMPLES;
        int k = (int)u;
        double t = u - k;
        pt a = c[(k + n - 1) % n], b = c[k % n], d = c[(k + 1) % n], e = c[(k + 2) % n];
        line[i].x = b.x + 0.5 * t * (d.x - a.x + t * (2 * a.x - 5 * b.x + 4 * d.x - e.x + t * (3 * (b.x - d.x) + e.x - a.x)));
        line[i].z = b.z + 0.5 * t * (d.z - a.z + t * (2 * a.z - 5 * b.z + 4 * d.z - e.z + t * (3 * (b.z - d.z) + e.z - a.z)));
    }
}

enum { M_GRASS, M_ROAD, M_KERB, M_GOLD, M_CREAM, M_SLATE, M_MINT, M_LEAF, M_GLOW };

static int thing(st_world *w, int shape, int model, double x, double z, double up, int mat, int size, int role, const char *name) {
    int i = st_world_add_thing(w, shape, model, (int)lround(x * 10), 10, (int)lround(z * 10));
    if (i < 0) ex_die("too many things");
    st_thing *t = &w->thing[i];
    t->mat = mat;
    t->size = size;
    t->role = role;
    t->solid = role == ST_ROLE_SCENERY;
    float g = st_world_ground_at(w, (float)x, (float)z);
    t->y = (int)lround(((g < 0 ? 1 : (double)g) + up) * 10);
    snprintf(t->name, sizeof t->name, "%s", name);
    return i;
}

typedef struct { const char *name; const pt *corner; int ncorner; const double (*hill)[4]; int nhill; const double *pad; int npad; int pal; bool night; } circuit;

static void add_circuit(st_project *p, const circuit *c, int model) {
    int m = st_project_add_map3d(p, c->name, 48, 48, 4);
    if (m < 0) ex_die("cannot add a circuit");
    st_map *mp = &p->map[m];
    mp->pal = c->pal;
    mp->trans = ST_TRANS_IRIS;
    mp->trans_time = 5;
    snprintf(mp->music, ST_NAME_MAX, "Pebble Dash");
    snprintf(mp->script, ST_NAME_MAX, "race");
    st_world *w = mp->w3;
    if (!st_world_make_ground(w)) ex_die("cannot shape the ground");
    smooth_line(c->corner, c->ncorner);
    for (int i = 0; i < c->nhill; i++)   /* x, z, brush size, strokes */
        for (int k = 0; k < (int)c->hill[i][3]; k++) st_world_shape(w, ST_GROUND_RAISE, (float)c->hill[i][0], (float)c->hill[i][1], (int)c->hill[i][2], 3);
    for (int k = 0; k < 3; k++)
        for (int z = 6; z < 48; z += 9) for (int x = 6; x < 48; x += 9) st_world_shape(w, ST_GROUND_SMOOTH, (float)x, (float)z, 8, 0);
    for (int z = 0; z < 48; z++)
        for (int x = 0; x < 48; x++) {
            double d = off_line(x + 0.5, z + 0.5);
            int mat = d < 2.4 ? M_ROAD : d < 3.2 && (x + z) % 2 == 0 ? M_KERB : M_GRASS;
            w->gm[z * 48 + x] = (uint8_t)(mat + 1);
        }
    /* the markers, about four blocks apart, from the start line */
    double total = 0;
    for (int i = 0; i < SAMPLES; i++) total += hypot(line[(i + 1) % SAMPLES].x - line[i].x, line[(i + 1) % SAMPLES].z - line[i].z);
    int n = (int)(total / 4 + 0.5);
    double at = 0, next = 0;
    int made = 0;
    for (int i = 0; i < SAMPLES && made < n; i++) {
        if (at >= next) {
            char nm[20];
            snprintf(nm, sizeof nm, "way %d", ++made);
            thing(w, ST_SHAPE_BLOCK, -1, line[i].x, line[i].z, 0, -1, 50, ST_ROLE_TRIGGER, nm);
            next += total / n;
        }
        at += hypot(line[(i + 1) % SAMPLES].x - line[i].x, line[(i + 1) % SAMPLES].z - line[i].z);
    }
    if (made != n) ex_die("markers missing");
    /* the grid: you in the front row, a rival beside you, two behind (the script lines them up) */
    double hx = line[20].x - line[0].x, hz = line[20].z - line[0].z, hl = hypot(hx, hz);
    hx /= hl;
    hz /= hl;
    int turn = (int)lround(atan2(hx, hz) * 180 / 3.14159265358979);
    double sx = line[0].x - hx * 2.4 - hz * 0.9, sz = line[0].z - hz * 2.4 + hx * 0.9;
    w->spawn_x = (int)lround(sx * 10);
    w->spawn_z = (int)lround(sz * 10);
    w->spawn_y = (int)lround((double)st_world_ground_at(w, (float)sx, (float)sz) * 10) + 1;
    w->spawn_turn = turn;
    static const int paint[3] = { M_CREAM, M_MINT, M_SLATE };
    for (int i = 0; i < 3; i++) {
        char nm[20];
        snprintf(nm, sizeof nm, "rival %d", i + 1);
        int k = thing(w, -1, model, line[0].x - hx * (2 + i), line[0].z - hz * (2 + i), 0, paint[i], 110, ST_ROLE_SCENERY, nm);
        w->thing[k].solid = false;
        w->thing[k].turn = turn;
    }
    /* the arch over the start line: two posts and a row of blocks */
    for (int side = -1; side <= 1; side += 2)
        for (int k = 0; k < 4; k++) {
            int t = thing(w, ST_SHAPE_BLOCK, -1, line[0].x + hz * 3.4 * side, line[0].z - hx * 3.4 * side, k * 0.7, k % 2 ? M_CREAM : M_GOLD, 70, ST_ROLE_SCENERY, "post");
            w->thing[t].turn = turn;
        }
    for (int k = -4; k <= 4; k++) {
        int t = thing(w, ST_SHAPE_BLOCK, -1, line[0].x + hz * 0.8 * k, line[0].z - hx * 0.8 * k, 2.75, k & 1 ? M_CREAM : M_SLATE, 80, ST_ROLE_SCENERY, "banner");
        w->thing[t].turn = turn;
        w->thing[t].solid = false;
    }
    /* turbo pads: a glowing patch with a trigger whose event gives the speed */
    for (int i = 0; i < c->npad; i++) {
        const pt *a = &line[(int)(c->pad[i] * SAMPLES)];
        char nm[20];
        snprintf(nm, sizeof nm, "pad %d", i + 1);
        w->gm[(int)a->z * 48 + (int)a->x] = M_GLOW + 1;
        int t = thing(w, ST_SHAPE_BLOCK, -1, (int)a->x + 0.5, (int)a->z + 0.5, 0, -1, 120, ST_ROLE_TRIGGER, nm);
        int e = st_project_add_event(p, ST_OWN_MAP, m, ST_TRIG_REACH);
        if (e < 0) ex_die("cannot add an event");
        p->ev[e].param = t;
        int k = st_event_add_action(&p->ev[e], ST_ACT_LUA);
        snprintf(p->ev[e].act[k].text, ST_TEXT_MAX, "game.player.boost = 1.2");
        k = st_event_add_action(&p->ev[e], ST_ACT_SOUND);
        snprintf(p->ev[e].act[k].ref, ST_NAME_MAX, "turbo");
    }
    /* trees (and lamps at night) away from the road, balloons over the arch */
    int trees = 0;
    for (int i = 0; i < 700 && trees < 64; i++) {
        double x = 1.5 + (i * 37 % 451) / 10.0, z = 1.5 + (i * 83 % 449) / 10.0, d = off_line(x, z);
        bool near = false;
        for (int k = 0; k < w->nthing; k++) near = near || (w->thing[k].shape == ST_SHAPE_TREE && hypot(w->thing[k].x / 10.0 - x, w->thing[k].z / 10.0 - z) < 2.6);
        if (d < 3.8 || near) continue;
        int t = thing(w, ST_SHAPE_TREE, -1, x, z, -0.05, trees % 3 ? M_LEAF : M_GOLD, 150 + i % 4 * 35, ST_ROLE_SCENERY, "tree");
        w->thing[t].turn = i * 47 % 360;
        trees++;
    }
    for (int i = 0; i < 18; i++) {
        const pt *a = &line[i * SAMPLES / 18 + 40], *b = &line[(i * SAMPLES / 18 + 60) % SAMPLES];
        double tx = b->x - a->x, tz = b->z - a->z, l = hypot(tx, tz), side = i % 2 ? 3.5 : -3.5, x = a->x + tz / l * side, z = a->z - tx / l * side;
        if (off_line(x, z) < 3.2 || x < 1 || z < 1 || x > 47 || z > 47) continue;
        thing(w, c->night ? ST_SHAPE_BALL : ST_SHAPE_GEM, -1, x, z, c->night ? 0.8 : 0.1, c->night ? M_GLOW : M_GOLD, c->night ? 45 : 60, ST_ROLE_SCENERY, "marker post");
    }
    w->sky = c->night ? ST_SKY_STARS : ST_SKY_HILLS;
    w->sky_top = c->night ? 0 : 2;
    w->sky_low = c->night ? 4 : 4;
    w->ground = 1;
    w->clouds = c->night ? 0 : 2;
    w->cloud = 4;
    w->sun = true;
    w->light_turn = 40;
    w->light_up = 50;
    w->ambient = c->night ? 40 : 45;
    w->fog_near = c->night ? 14 : 20;
    w->fog_far = c->night ? 30 : 36;
    w->camera = ST_CAM_FOLLOW;
    w->cam_dist = 34;
    w->cam_height = 17;
    w->cam_fov = 65;
    w->player_shape = -1;
    w->player_model = model;
    w->player_mat = M_GOLD;
    w->player_size = 110;
    w->drive = true;
    w->road_mat = M_ROAD;
    w->speed = 90;
    w->accel = 55;
}

static void title_kart(uint8_t *px, int w, int h, int frame) {   /* the kart from the side, wheels turning */
    ex_rect(px, w, h, 6, 18, 34, 8, 3);
    ex_rect(px, w, h, 34, 20, 10, 6, 3);
    ex_rect(px, w, h, 8, 12, 6, 7, 2);
    ex_rect(px, w, h, 16, 12, 8, 7, 1);
    ex_disc(px, w, h, 20, 9, 5, 4);
    ex_rect(px, w, h, 20, 8, 6, 2, 0);
    ex_rect(px, w, h, 1, 10, 9, 2, 4);
    ex_rect(px, w, h, 3, 12, 2, 7, 4);
    for (int k = 0; k < 2; k++) {
        int cx = k ? 36 : 11;
        ex_disc(px, w, h, cx, 26, 5, 0);
        ex_disc(px, w, h, cx, 26, 2, 4);
        ex_pset(px, w, h, cx + (frame ? 3 : -3), 26, 2);
        ex_pset(px, w, h, cx, 26 + (frame ? -3 : 3), 2);
    }
    for (int i = 0; i < 3; i++) ex_rect(px, w, h, frame ? 0 : 2, 21 + i * 4, 3 - i, 1, 4);
}

void make_racer(const char *dir) {
    st_project p;
    st_project_init(&p, "Pebble Cup");
    snprintf(p.description, sizeof p.description, "A little kart cup in 3D: two circuits, three rivals, drifting and turbo pads. Made with the 3D map editor and one script.");
    static const uint32_t DAY[5] = { 0x1D2B3A, 0x3F8F5B, 0x8C93A8, 0xF4B13E, 0xFBF4E2 }, NIGHT[5] = { 0x0E1030, 0x2F3C82, 0x7D63B4, 0xFF8FA8, 0xFFEFC9 };
    snprintf(p.pal[0].name, ST_NAME_MAX, "Sunny");
    memcpy(p.pal[0].c, DAY, sizeof DAY);
    st_palette night = p.pal[0];
    snprintf(night.name, sizeof night.name, "Moonlight");
    memcpy(night.c, NIGHT, sizeof NIGHT);
    if (st_project_add_palette(&p, &night) != 1) ex_die("cannot add a palette");
    /* materials */
    static const struct { const char *name; int kind, lo, hi; bool flat; } MATS[] = {
        /* (Glow with two colours far apart: each surface goes from its shadow straight to its own colour) */
        { "Grass", ST_MAT_GLOW, 0, 1, false }, { "Road", ST_MAT_GLOW, 0, 2, false }, { "Kerb", ST_MAT_GLOW, 2, 4, false }, { "Gold", ST_MAT_GLOW, 0, 3, true },
        { "Cream", ST_MAT_GLOW, 2, 4, true }, { "Slate", ST_MAT_GLOW, 0, 2, true }, { "Mint", ST_MAT_GLOW, 0, 1, true }, { "Leaves", ST_MAT_COLOUR, 0, 0, true },
        { "Turbo", ST_MAT_COLOUR, 3, 3, true },
    };
    for (size_t i = 0; i < sizeof MATS / sizeof MATS[0]; i++) {
        int k = st_project_add_mat3(&p, MATS[i].name, MATS[i].kind);
        if (k != (int)i) ex_die("cannot add a material");
        p.mat3[k].lo = MATS[i].lo;
        p.mat3[k].hi = MATS[i].hi;
        p.mat3[k].flat = MATS[i].flat;
    }
    /* sounds */
    ex_effect(&p, "turbo", ST_WAVE_SQUARE, 200, 900, 5, 80, 200, 25, 0, 0, 0, 0, 40);
    ex_effect(&p, "bump", ST_WAVE_NOISE, 260, 90, 0, 30, 90, 50, 0, 0, 0, 0, 45);
    ex_effect(&p, "lap", ST_WAVE_SQUARE, 660, 660, 2, 60, 220, 50, 0, 0, 5, 80, 40);
    ex_effect(&p, "fanfare", ST_WAVE_SQUARE, 523, 523, 2, 160, 500, 25, 4, 60, 7, 140, 45);
    /* the music */
    st_song *s = ex_song(&p, "Pebble Dash", 156, 16, true);
    static const char *const TUNE[16] = {
        "G5:1 E5:1 C5:1 E5:1 G5:2 C6:2", "B5:1 A5:1 G5:1 E5:1 D5:4", "A5:1 F5:1 C5:1 F5:1 A5:2 C6:2", "B5:2 A5:1 B5:1 G5:4",
        "G5:1 E5:1 C5:1 E5:1 G5:2 C6:2", "B5:1 C6:1 D6:1 B5:1 G5:4", "A5:1 A5:1 G5:1 F5:1 E5:2 D5:2", "C5:2 G5:1 G5:1 C6:4",
        "A5:3 B5:1 C6:2 A5:2", "G5:3 A5:1 B5:2 G5:2", "F5:3 G5:1 A5:2 F5:2", "E5:2 G5:2 C6:4",
        "A5:3 B5:1 C6:2 E6:2", "D6:3 C6:1 B5:2 G5:2", "A5:1 B5:1 C6:1 D6:1 E6:2 C6:2", "B5:2 D6:2 G5:4",
    };
    static const ex_chord CH[16] = { { 48, false }, { 43, false }, { 41, false }, { 43, false }, { 48, false }, { 43, false }, { 41, false }, { 48, false },
                                     { 45, true }, { 43, false }, { 41, false }, { 48, false }, { 45, true }, { 43, false }, { 41, false }, { 43, false } };
    ex_backing(s, 1);
    for (int b = 0; b < 16; b++) { ex_line(&s->track[0], b, TUNE[b]); ex_backing_bar(s, b, CH[b], 1, b % 8 == 7); }

    ex_script(&p, "race", RACE);
    int model = kart(&p);
    static const pt DAYLINE[] = { { 8, 16 }, { 8, 30 }, { 13, 40 }, { 24, 41 }, { 29, 33 }, { 25, 25 }, { 31, 19 }, { 39, 23 }, { 42, 13 }, { 33, 6 }, { 17, 6 } };
    static const double DAYHILL[][4] = { { 24, 41, 7, 4 }, { 18, 22, 9, 6 }, { 42, 38, 9, 9 }, { 36, 13, 6, 3 } };
    static const double DAYPAD[] = { 0.12, 0.60, 0.90 };
    static const pt NIGHTLINE[] = { { 41, 14 }, { 41, 27 }, { 35, 33 }, { 40, 40 }, { 32, 43 }, { 22, 38 }, { 17, 42 }, { 7, 38 }, { 8, 27 }, { 18, 25 }, { 24, 19 }, { 15, 14 }, { 8, 8 }, { 18, 5 }, { 30, 9 }, { 36, 6 } };
    static const double NIGHTHILL[][4] = { { 22, 38, 7, 5 }, { 29, 26, 8, 7 }, { 12, 20, 6, 4 }, { 24, 7, 6, 4 }, { 44, 44, 8, 8 } };
    static const double NIGHTPAD[] = { 0.05, 0.48, 0.80 };
    add_circuit(&p, &(circuit){ "Meadow Ring", DAYLINE, 11, DAYHILL, 4, DAYPAD, 3, 0, false }, model);
    add_circuit(&p, &(circuit){ "Moonlit Loop", NIGHTLINE, 16, NIGHTHILL, 5, NIGHTPAD, 3, 1, true }, model);

    st_project_add_var(&p, "place", 0);
    p.hud.custom = true;   /* the script draws it all */
    int pic = ex_picture(&p, "kart", 48, 34, 2, 10, title_kart);
    /* words, menus */
    int d = st_project_add_dialogue(&p, "How to play");
    if (d < 0) ex_die("cannot add the help");
    static const char *const HELP[] = {
        "Left and Right steer. Hold A for the gas; B brakes, then backs up.",
        "Hold L or R in a bend to drift. Let go after a long drift for a burst of speed!",
        "Drive over the glowing pads for a turbo, and keep off the grass: it is slow.",
        "Three laps, two circuits. 10 points for winning, then 7, 5 and 3.",
    };
    for (int i = 0; i < 4; i++) {
        if (i) st_dialogue_add_line(&p.dlg[d], i - 1);
        snprintf(p.dlg[d].line[i].text, ST_DLG_TEXT, "%s", HELP[i]);
    }
    p.look.font = ST_FONT_SANS;
    p.look.box = ST_BOX_ROUND;
    p.look.accent = 3;
    ex_card(&p.title, "PEBBLE CUP", "Two circuits, three rivals", "", pic, "play", 3, 0, 1, 4, false, "Pebble Dash");
    ex_card(&p.ending, "THE CUP IS OVER", "{score} points out of 20", "Press A to play again", pic, "play", 2, 0, 1, 4, false, "");
    p.title.size = 3;
    p.menus.title_menu = true;
    p.menus.nitems = 0;
    snprintf(p.menus.item[st_menus_add_item(&p.menus, ST_ITEM_NEW)].text, ST_TEXT_MAX, "Race");
    int help = st_menus_add_item(&p.menus, ST_ITEM_DIALOGUE);
    snprintf(p.menus.item[help].ref, ST_NAME_MAX, "How to play");
    st_menus_add_item(&p.menus, ST_ITEM_SETTINGS);
    static const char *const DOES[ST_PAD_COUNT] = { "Gas", "Brake", "", "Drift", "Drift", "Pause", "" };
    for (int i = 0; i < ST_PAD_COUNT; i++) snprintf(p.opt.does[i], ST_NAME_MAX, "%s", DOES[i]);
    st_project_icon_from_sprite(&p, pic, 0);
    ex_save(&p, dir);
}

/* Deep Delve — an original first-person grid dungeon crawler for Kirabako (kb3d renderer).
 * Explore a 12×12 crypt in 90° steps, open chests and doors, fight turn-based monsters drawn as
 * billboards, find the Star Gem behind the locked door and climb the stairs out. Beyond the stairs lies the next
 * depth: the crypt mirrored, with tougher monsters and more gold. The most gold carried out is the record.
 * Up/Down step, Left/Right turn, L/R strafe, A attack / use, B drink potion, C automap, START pause. */
#include "demos.h"
#include "kirabako/kb_math.h"
#include "game_util.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define MW 12
#define MH 12
#define VIEW_H 168
#define MAXE 8
#define ANIM 10
#define TEX 32

/* # wall  D door  L locked door  c chest  < stairs out  G Star Gem  S start  g goblin  k skeleton  w wisp */
static const char *const MAP[MH] = {
    "############",
    "#S...#..g.c#",
    "#.##.#.###.#",
    "#.#c.D.#...#",
    "######.#.#.#",
    "#<.....#.#k#",
    "####.###.#.#",
    "#w.L.#g..D.#",
    "#..#.#.###.#",
    "#G.#...#c..#",
    "#.w#.k.c...#",
    "############",
};

typedef enum { EN_GOBLIN = 0, EN_SKELETON, EN_WISP, EN_TYPES } entype;
static const char *const EN_NAME[EN_TYPES] = { "Goblin", "Skeleton", "Wisp" };
static const int EN_HP[EN_TYPES] = { 7, 12, 5 };
static const int EN_DMG_LO[EN_TYPES] = { 1, 2, 2 }, EN_DMG_HI[EN_TYPES] = { 3, 5, 3 };
static const int EN_GOLD[EN_TYPES] = { 6, 10, 4 };

typedef struct monster {
    entype type;
    int x, z, px, pz;      /* cell and previous cell (for smooth movement) */
    int hp, anim, hurt, attack, dying, turn;
    bool alive;
} monster;

typedef struct chest_item { int x, z; int gold, potions; bool key, sword; } chest_item;
static const chest_item CHESTS[] = {
    { 3, 3, 5, 1, false, false },    /* start room: a potion */
    { 10, 1, 12, 0, true, false },   /* behind the goblin: the iron key */
    { 8, 9, 0, 0, false, true },     /* south-east hall: the sword */
    { 7, 10, 20, 1, false, false },  /* a little treasure */
};
#define NCHEST ((int)(sizeof CHESTS / sizeof CHESTS[0]))

static struct {
    char g[MH][MW + 1];
    bool seen[MH][MW];
    int x, z, dir;
    float ang, ang_from, ang_to;
    int fx, fz;            /* anim origin cell */
    int anim;              /* frames left in the current step/turn animation */
    int bump;
    int hp, max_hp, potions, gold, kills, turns;
    int depth, best, end_t;    /* depth 1, 2, ...; most gold ever; frames since the end of the run */
    bool mirror, new_best;     /* even depths are the map left to right */
    kb_buttons queued;         /* a button tapped during a step or a monster's turn, played afterwards */
    int queued_t;
    bool key, sword, gem, won, dead, paused, show_map, god;
    int swing, flash, enemy_wait, frame;
    monster m[MAXE];
    int door_anim[MH][MW];
    char log[3][40];
    int float_t;
    char float_txt[8];
    float float_x, float_y;
    kb_surface *tex_wall, *tex_floor, *tex_ceil, *tex_door, *tex_lock, *tex_chest, *tex_stone, *sprites;
    kb3d_mesh *walls, *floor, *ceil, *cube, *gem_mesh;
    gu_rng rng;
    kb_sound *s_step, *s_bump, *s_swing, *s_hit, *s_miss, *s_hurt, *s_door, *s_chest, *s_potion, *s_die, *s_win, *s_lock;
    gu_tune tune;
    kb_palette pal;
} D;

static void logf_(const char *fmt, const char *a, int n) {
    memmove(D.log[0], D.log[1], sizeof D.log[0] * 2);
    snprintf(D.log[2], sizeof D.log[2], fmt, a, n);
}
#define LOG(s) logf_("%s", s, 0)

static bool blocking(char c) { return c == '#' || c == 'D' || c == 'L' || c == 'c' || c == 'o' || c == '<' || c == 'G' || c == 'p'; }
static bool wall_pred(char c) { return c == '#'; }
static bool open_pred(char c) { return c != '#'; }
static bool sight_pred(char c) { return c == '#' || c == 'D' || c == 'L'; }
static char cell(int x, int z) { return (x < 0 || z < 0 || x >= MW || z >= MH) ? '#' : D.g[z][x]; }
static const int DX[4] = { 0, 1, 0, -1 }, DZ[4] = { -1, 0, 1, 0 };

static char plan(int x, int z) { return MAP[z][D.mirror ? MW - 1 - x : x]; }   /* the map as drawn above */
static int monster_hp(entype t) { return EN_HP[t] + EN_HP[t] * (D.depth - 1) / 3; }

static bool build_walls(void) {
    static char flat[MH * MW];
    for (int z = 0; z < MH; z++) for (int x = 0; x < MW; x++) flat[z * MW + x] = plan(x, z);
    kb3d_mesh *m = gu_grid_walls(flat, MW, MH, wall_pred, open_pred, 1.0f);
    if (!m) return false;
    kb3d_mesh_free(D.walls);
    D.walls = m;
    return true;
}

static monster *monster_at(int x, int z) {
    for (int i = 0; i < MAXE; i++) if (D.m[i].alive && !D.m[i].dying && D.m[i].x == x && D.m[i].z == z) return &D.m[i];
    return NULL;
}

/* ------------------------------------------------------------- art */
static void draw_goblin(int ox, int bob, bool atk) {
    int y = 4 + bob;
    kb_trifill(ox + 6, y + 8, ox + 1, y + 2, ox + 10, y + 10, 2);         /* ears */
    kb_trifill(ox + 26, y + 8, ox + 31, y + 2, ox + 22, y + 10, 2);
    kb_circfill(ox + 16, y + 10, 8, 2);
    kb_circ(ox + 16, y + 10, 8, 1);
    kb_rectfill(ox + 11, y + 8, 4, 3, 4); kb_rectfill(ox + 18, y + 8, 4, 3, 4);
    kb_pset(ox + 13, y + 9, 0); kb_pset(ox + 20, y + 9, 0);
    kb_hline(ox + 12, ox + 20, y + 14, 0); kb_pset(ox + 14, y + 15, 4); kb_pset(ox + 18, y + 15, 4);
    kb_rectfill(ox + 10, y + 18, 13, 9 - bob, 1);                          /* tunic */
    kb_rect(ox + 10, y + 18, 13, 9 - bob, 0);
    kb_rectfill(ox + 11, 28, 4, 4, 0); kb_rectfill(ox + 18, 28, 4, 4, 0);  /* feet */
    if (atk) { kb_line(ox + 23, y + 20, ox + 31, y + 10, 4); kb_line(ox + 24, y + 21, ox + 31, y + 12, 3); }
    else kb_line(ox + 23, y + 22, ox + 28, y + 26, 3);
}

static void draw_skeleton(int ox, int bob, bool atk) {
    int y = bob;
    kb_circfill(ox + 16, y + 6, 6, 4);
    kb_rectfill(ox + 12, y + 9, 9, 4, 4);
    kb_circfill(ox + 13, y + 6, 2, 0); kb_circfill(ox + 19, y + 6, 2, 0);
    kb_pset(ox + 13, y + 6, 3); kb_pset(ox + 19, y + 6, 3);
    for (int i = 0; i < 3; i++) kb_pset(ox + 14 + i * 2, y + 12, 0);
    kb_vline(ox + 16, y + 13, y + 24, 3);
    for (int r = 0; r < 4; r++) kb_hline(ox + 11, ox + 21, y + 15 + r * 2, r & 1 ? 3 : 4);
    kb_line(ox + 16, y + 24, ox + 12, 31, 3); kb_line(ox + 16, y + 24, ox + 20, 31, 3);
    if (atk) { kb_line(ox + 21, y + 15, ox + 30, y + 4, 4); kb_line(ox + 11, y + 15, ox + 6, y + 22, 3); kb_rectfill(ox + 28, y + 1, 3, 5, 3); }
    else { kb_line(ox + 21, y + 15, ox + 24, y + 24, 3); kb_line(ox + 11, y + 15, ox + 8, y + 24, 3); kb_line(ox + 25, y + 12, ox + 25, y + 30, 4); }
}

static void draw_wisp(int ox, int bob, bool atk) {
    int cy = 16 + bob;
    int r = atk ? 10 : 8;
    kb_fillp(kb_dither_pattern(8), KB_TRANSPARENT);
    kb_circfill(ox + 16, cy, r + 4, 2);
    kb_fillp_reset();
    kb_circfill(ox + 16, cy, r, 3);
    kb_circfill(ox + 16, cy - 1, r - 3, 4);
    kb_trifill(ox + 10, cy - 4, ox + 13, cy - 15 - bob, ox + 16, cy - 5, 3);
    kb_trifill(ox + 16, cy - 5, ox + 20, cy - 13 + bob, ox + 22, cy - 3, 3);
    kb_rectfill(ox + 12, cy - 1, 2, 3, 0); kb_rectfill(ox + 19, cy - 1, 2, 3, 0);
    if (atk) kb_circ(ox + 16, cy + 3, 2, 0);
}

static kb_surface *build_sprites(void) {
    /* rows: goblin, skeleton, wisp. columns: idle0, idle1, attack, hurt silhouette */
    kb_surface *s = gu_canvas_begin(TEX * 4, TEX * EN_TYPES);
    if (!s) return NULL;
    for (int t = 0; t < EN_TYPES; t++)
        for (int f = 0; f < 3; f++) {
            kb_clip(f * TEX, t * TEX, TEX, TEX);
            kb_camera(0, -t * TEX);
            if (t == EN_GOBLIN) draw_goblin(f * TEX, f == 1, f == 2);
            else if (t == EN_SKELETON) draw_skeleton(f * TEX, f == 1, f == 2);
            else draw_wisp(f * TEX, f == 1 ? 1 : 0, f == 2);
            kb_camera(0, 0);
            kb_clip_reset();
        }
    gu_canvas_end();
    for (int y = 0; y < s->h; y++)
        for (int x = 0; x < TEX; x++) {
            uint8_t p = s->pixels[y * s->pitch + x];
            s->pixels[y * s->pitch + 3 * TEX + x] = p == KB_TRANSPARENT ? KB_TRANSPARENT : 4;
        }
    return s;
}

static kb_surface *build_chest_tex(void) {
    kb_surface *s = gu_canvas_begin(TEX, TEX);
    if (!s) return NULL;
    kb_cls(2);
    for (int y = 4; y < TEX; y += 7) kb_hline(0, TEX - 1, y, 1);
    kb_rectfill(0, 0, TEX, 3, 3); kb_rectfill(0, TEX - 3, TEX, 3, 3);
    kb_rectfill(4, 0, 3, TEX, 3); kb_rectfill(TEX - 7, 0, 3, TEX, 3);
    kb_rectfill(13, 12, 6, 8, 4); kb_rectfill(15, 15, 2, 3, 0);
    kb_rect(0, 0, TEX, TEX, 0);
    gu_canvas_end();
    return s;
}

static kb_surface *build_lock_tex(void) {
    kb_surface *s = gu_tex_door(TEX, TEX, 1, 3, 0);
    if (!s) return NULL;
    kb_surface *prev = kb_get_target();
    kb_target(s);
    kb_rectfill(12, 11, 8, 10, 3); kb_rect(12, 11, 8, 10, 0);
    kb_circfill(16, 14, 2, 0); kb_vline(16, 15, 18, 0);
    kb_target(prev);
    return s;
}

/* ------------------------------------------------------------- game state */
static void mark_seen(void) {
    for (int dz = -1; dz <= 1; dz++)
        for (int dx = -1; dx <= 1; dx++) {
            int x = D.x + dx, z = D.z + dz;
            if (x >= 0 && z >= 0 && x < MW && z < MH) D.seen[z][x] = true;
        }
    /* and down the corridor ahead */
    for (int k = 1; k < 6; k++) {
        int x = D.x + DX[D.dir] * k, z = D.z + DZ[D.dir] * k;
        if (x < 0 || z < 0 || x >= MW || z >= MH) break;
        D.seen[z][x] = true;
        if (sight_pred(D.g[z][x])) break;
        int lx = x + DX[(D.dir + 3) & 3], lz = z + DZ[(D.dir + 3) & 3], rx = x + DX[(D.dir + 1) & 3], rz = z + DZ[(D.dir + 1) & 3];
        if (lx >= 0 && lz >= 0 && lx < MW && lz < MH) D.seen[lz][lx] = true;
        if (rx >= 0 && rz >= 0 && rx < MW && rz < MH) D.seen[rz][rx] = true;
    }
}

/* Lay out the crypt for D.depth. What the player carries is set up by new_game / next_depth. */
static bool enter_depth(void) {
    int ne = 0;
    bool mirror = D.depth % 2 == 0;
    if (mirror != D.mirror || !D.walls) { D.mirror = mirror; if (!build_walls()) return false; }
    memset(D.m, 0, sizeof D.m);
    memset(D.seen, 0, sizeof D.seen);
    memset(D.door_anim, 0, sizeof D.door_anim);
    for (int z = 0; z < MH; z++) {
        for (int x = 0; x < MW; x++) D.g[z][x] = plan(x, z);
        D.g[z][MW] = 0;
        for (int x = 0; x < MW; x++) {
            char c = D.g[z][x];
            if (c == 'S') { D.x = x; D.z = z; D.g[z][x] = '.'; }
            if ((c == 'g' || c == 'k' || c == 'w') && ne < MAXE) {
                monster *m = &D.m[ne++];
                m->type = c == 'g' ? EN_GOBLIN : c == 'k' ? EN_SKELETON : EN_WISP;
                m->x = m->px = x; m->z = m->pz = z;
                m->hp = monster_hp(m->type);
                m->alive = true;
                m->turn = ne;
                D.g[z][x] = '.';
            }
        }
    }
    D.dir = D.mirror ? 3 : 1; D.ang = D.ang_from = D.ang_to = (float)D.dir * (float)M_PI * 0.5f;
    D.fx = D.x; D.fz = D.z; D.anim = 0; D.bump = 0;
    D.key = D.gem = D.won = D.dead = D.paused = D.show_map = D.new_best = false;
    D.swing = D.flash = D.enemy_wait = 0; D.float_t = 0; D.end_t = 0; D.queued = 0; D.queued_t = 0;
    memset(D.log, 0, sizeof D.log);
    return true;
}

static void new_game(void) {
    D.depth = 1;
    D.max_hp = 30; D.hp = 30; D.potions = 1; D.gold = 0; D.kills = 0; D.turns = 0;
    D.sword = D.god = false;
    enter_depth();
    LOG("You wake in the Deep Delve.");
    LOG("Find the Star Gem, then the");
    LOG("stairs. A: attack/use  C: map");
    mark_seen();
}

static void next_depth(void) {
    D.depth++;
    D.hp = D.hp + 10 > D.max_hp ? D.max_hp : D.hp + 10;      /* a short rest on the stairs */
    enter_depth();
    logf_("Depth %s%d. It smells of old", "", D.depth);
    LOG("bones. The monsters here are");
    LOG("tougher, and so is their gold.");
    mark_seen();
}

/* the run is over (or a depth is done): keep the record */
static void bank_gold(void) {
    D.end_t = 0;
    if (D.gold > D.best) { D.best = D.gold; D.new_best = true; gu_record_set("deep-delve", D.best); }
}

static void enemy_turn(void) {
    for (int i = 0; i < MAXE; i++) {
        monster *m = &D.m[i];
        if (!m->alive || m->dying) continue;
        m->px = m->x; m->pz = m->z;
        int dx = D.x - m->x, dz = D.z - m->z, man = (dx < 0 ? -dx : dx) + (dz < 0 ? -dz : dz);
        if (man == 1) {
            m->attack = 16;
            if (gu_range(&D.rng, 1, 100) <= 70) {
                int dmg = gu_range(&D.rng, EN_DMG_LO[m->type] + (D.depth - 1) / 2, EN_DMG_HI[m->type] + D.depth - 1);
                if (!D.god) D.hp -= dmg;
                D.flash = 12;
                kb_audio_play(D.s_hurt, KB_BUS_SFX, 1, 0, false);
                logf_("%s hits you for %d!", EN_NAME[m->type], dmg);
                if (D.hp <= 0) { D.hp = 0; D.dead = true; bank_gold(); kb_audio_play(D.s_die, KB_BUS_MUSIC, 1, 0, false); return; }
            } else logf_("%s misses.%.0d", EN_NAME[m->type], 0);
            continue;
        }
        if (m->type == EN_SKELETON && (D.turns & 1)) continue;   /* skeletons are slow */
        float d2 = (float)(dx * dx + dz * dz);
        if (d2 > 49.0f) continue;
        if (!gu_grid_los(&D.g[0][0], MW + 1, MH, sight_pred, (float)m->x + 0.5f, (float)m->z + 0.5f, (float)D.x + 0.5f, (float)D.z + 0.5f)) continue;
        int sx = dx > 0 ? 1 : dx < 0 ? -1 : 0, sz = dz > 0 ? 1 : dz < 0 ? -1 : 0;
        int tries[2][2];
        if ((dx < 0 ? -dx : dx) >= (dz < 0 ? -dz : dz)) { tries[0][0] = sx; tries[0][1] = 0; tries[1][0] = 0; tries[1][1] = sz; }
        else { tries[0][0] = 0; tries[0][1] = sz; tries[1][0] = sx; tries[1][1] = 0; }
        for (int k = 0; k < 2; k++) {
            int nx = m->x + tries[k][0], nz = m->z + tries[k][1];
            if (nx == m->x && nz == m->z) continue;
            if (blocking(cell(nx, nz)) || monster_at(nx, nz) || (nx == D.x && nz == D.z)) continue;
            m->x = nx; m->z = nz; m->anim = ANIM;
            break;
        }
    }
}

static void end_player_turn(void) { D.turns++; D.enemy_wait = 6; }

static void player_attack(monster *m) {
    D.swing = 14;
    kb_audio_play(D.s_swing, KB_BUS_SFX, 1, 0, false);
    if (gu_range(&D.rng, 1, 100) <= 85) {
        int dmg = D.sword ? gu_range(&D.rng, 4, 8) : gu_range(&D.rng, 2, 4);
        m->hp -= dmg; m->hurt = 10;
        kb_audio_play(D.s_hit, KB_BUS_SFX, 1, 0, false);
        snprintf(D.float_txt, sizeof D.float_txt, "%d", dmg);
        D.float_t = 30;
        D.float_x = (float)m->x + 0.5f; D.float_y = (float)m->z + 0.5f;
        if (m->hp <= 0) {
            m->dying = 20; D.kills++; D.gold += EN_GOLD[m->type] * D.depth;
            logf_("%s is defeated! +%d gold", EN_NAME[m->type], EN_GOLD[m->type] * D.depth);
        } else logf_("You hit the %s for %d.", EN_NAME[m->type], dmg);
    } else {
        kb_audio_play(D.s_miss, KB_BUS_SFX, 1, 0, false);
        logf_("You miss the %s.%.0d", EN_NAME[m->type], 0);
    }
    end_player_turn();
}

/* Use / bump into the cell in front. Returns true if something happened. */
static bool use_front(void) {
    int x = D.x + DX[D.dir], z = D.z + DZ[D.dir];
    char c = cell(x, z);
    monster *m = monster_at(x, z);
    if (m) { player_attack(m); return true; }
    if (c == 'D') {
        D.g[z][x] = '.'; D.door_anim[z][x] = 24;
        kb_audio_play(D.s_door, KB_BUS_SFX, 1, 0, false);
        LOG("The door grinds open.");
        end_player_turn();
        return true;
    }
    if (c == 'L') {
        if (D.key) {
            D.g[z][x] = '.'; D.door_anim[z][x] = 24;
            kb_audio_play(D.s_lock, KB_BUS_SFX, 1, 0, false);
            LOG("The iron key turns. Click!");
            end_player_turn();
        } else { kb_audio_play(D.s_bump, KB_BUS_SFX, 1, 0, false); LOG("Locked. It needs an iron key."); }
        return true;
    }
    if (c == 'c') {
        D.g[z][x] = 'o';
        kb_audio_play(D.s_chest, KB_BUS_SFX, 1, 0, false);
        for (int i = 0; i < NCHEST; i++) {
            if (CHESTS[i].x != (D.mirror ? MW - 1 - x : x) || CHESTS[i].z != z) continue;
            const chest_item *it = &CHESTS[i];
            if (it->key) { D.key = true; LOG("Found the IRON KEY!"); }
            if (it->sword && D.sword) { D.max_hp += 5; D.hp += 5; LOG("Found a STAR CHARM! +5 max HP"); }
            else if (it->sword) { D.sword = true; LOG("Found a STAR SWORD! (+dmg)"); }
            if (it->potions) { D.potions += it->potions; LOG("Found a healing potion."); }
            if (it->gold) { D.gold += it->gold * D.depth; logf_("Found %s%d gold.", "", it->gold * D.depth); }
        }
        end_player_turn();
        return true;
    }
    if (c == 'o') { LOG("The chest is empty."); return true; }
    if (c == 'G') {
        D.g[z][x] = 'p'; D.gem = true;
        kb_audio_play(D.s_chest, KB_BUS_MUSIC, 1, 0, false);
        LOG("You take the STAR GEM!");
        LOG("Now find the stairs out.");
        return true;
    }
    if (c == '<') {
        if (D.gem) { D.won = true; bank_gold(); kb_audio_play(D.s_win, KB_BUS_MUSIC, 1, 0, false); }
        else LOG("Starlight seals the stairs...");
        return true;
    }
    return false;
}

static void try_move(int dir) {
    int x = D.x + DX[dir], z = D.z + DZ[dir];
    if (dir == D.dir && (blocking(cell(x, z)) || monster_at(x, z))) {   /* walking into something = use it */
        if (use_front()) return;
    }
    if (blocking(cell(x, z)) || monster_at(x, z)) {
        D.bump = 8;
        kb_audio_play(D.s_bump, KB_BUS_SFX, 0.8f, 0, false);
        return;
    }
    D.fx = D.x; D.fz = D.z;
    D.x = x; D.z = z;
    D.anim = ANIM;
    kb_audio_play(D.s_step, KB_BUS_SFX, 0.6f, 0, false);
    mark_seen();
    end_player_turn();
}

static void turn(int d) {
    D.dir = (D.dir + d + 4) & 3;
    D.ang_from = D.ang; D.ang_to = D.ang + (float)d * (float)M_PI * 0.5f;
    D.fx = D.x; D.fz = D.z;
    D.anim = ANIM;
    mark_seen();
}

/* --------------------------------------------------------------- app */
static bool d_init(void *u) {
    (void)u;
    for (int z = 0; z < MH; z++) if ((int)strlen(MAP[z]) != MW) { kb_log(KB_LOG_ERROR, "Deep Delve: row %d has bad width", z); return false; }
    D.pal = kb_palette_make("Torchlight", 0x0B0710, 0x3A2433, 0x7A4B3A, 0xC98E4E, 0xF6E3A1);
    kb_palette_set(&D.pal);
    D.rng.s = gu_seed("deep-delve", 0xDE1FE);
    D.best = gu_record_get("deep-delve");
    D.depth = 1; D.mirror = false; D.walls = NULL;
    D.tex_wall = gu_tex_bricks(TEX, TEX, 2, 1, 3, 11);
    D.tex_floor = gu_tex_tiles(TEX, TEX, 2, 1, 3);
    D.tex_ceil = gu_tex_noise(16, 16, 2, 3, 5);
    D.tex_door = gu_tex_door(TEX, TEX, 2, 3, 1);
    D.tex_lock = build_lock_tex();
    D.tex_chest = build_chest_tex();
    D.tex_stone = gu_tex_noise(16, 16, 2, 3, 9);
    D.sprites = build_sprites();
    D.cube = kb3d_mesh_cube(1.0f);
    D.gem_mesh = kb3d_mesh_sphere(0.14f, 4, 2);
    D.floor = kb3d_mesh_plane((float)MW, (float)MH, (float)MW);
    D.ceil = kb3d_mesh_plane((float)MW, (float)MH, (float)MW * 0.5f);
    build_walls();
    if (!D.tex_wall || !D.tex_floor || !D.tex_ceil || !D.tex_door || !D.tex_lock || !D.tex_chest || !D.tex_stone || !D.sprites ||
        !D.cube || !D.gem_mesh || !D.floor || !D.ceil || !D.walls) return false;
    D.s_step = kb_sound_tone(KB_WAVE_NOISE, 300, 0.05f, 0.25f);
    D.s_bump = kb_sound_sweep(KB_WAVE_SQUARE, 120, 60, 0.08f, 0.35f);
    D.s_swing = kb_sound_sweep(KB_WAVE_NOISE, 2500, 600, 0.1f, 0.3f);
    D.s_hit = kb_sound_sweep(KB_WAVE_SQUARE, 500, 150, 0.1f, 0.4f);
    D.s_miss = kb_sound_sweep(KB_WAVE_TRIANGLE, 400, 300, 0.08f, 0.25f);
    D.s_hurt = kb_sound_sweep(KB_WAVE_SAW, 260, 80, 0.2f, 0.4f);
    D.s_door = kb_sound_sweep(KB_WAVE_SAW, 90, 140, 0.4f, 0.35f);
    D.s_lock = kb_sound_sweep(KB_WAVE_SQUARE, 1200, 1600, 0.1f, 0.35f);
    D.s_chest = kb_sound_sweep(KB_WAVE_TRIANGLE, 523, 1046, 0.3f, 0.45f);
    D.s_potion = kb_sound_sweep(KB_WAVE_SINE, 300, 900, 0.3f, 0.4f);
    D.s_die = kb_sound_sweep(KB_WAVE_TRIANGLE, 400, 60, 1.2f, 0.5f);
    D.s_win = kb_sound_sweep(KB_WAVE_TRIANGLE, 330, 1320, 1.2f, 0.5f);
    static const float F[6] = { 110.0f, 130.81f, 146.83f, 164.81f, 196.0f, 220.0f };
    static const uint8_t SEQ[32] = { 1, 0, 3, 0, 2, 0, 1, 0, 4, 0, 3, 0, 2, 0, 0, 0, 1, 0, 3, 0, 5, 0, 4, 0, 6, 0, 5, 3, 2, 0, 0, 0 };
    gu_tune_init(&D.tune, F, 6, KB_WAVE_TRIANGLE, 0.35f, 0.22f, SEQ, 32, 16);
    new_game();
    return true;
}

static void d_update(void *u) {
    (void)u;
    D.frame++;
    if (D.won || D.dead) {      /* the pause keeps a player still swinging the sword from skipping the news */
        if (++D.end_t > 40 && kb_btnp(KB_BTN_A)) { if (D.won) next_depth(); else new_game(); }
        return;
    }
    if (kb_btnp(KB_BTN_START)) D.paused = !D.paused;
    if (kb_btnp(KB_BTN_C)) D.show_map = !D.show_map;
    if (D.paused) return;
    gu_tune_tick(&D.tune);
    for (int z = 0; z < MH; z++) for (int x = 0; x < MW; x++) if (D.door_anim[z][x] > 0) D.door_anim[z][x]--;
    for (int i = 0; i < MAXE; i++) {
        monster *m = &D.m[i];
        if (!m->alive) continue;
        if (m->anim > 0) m->anim--;
        if (m->hurt > 0) m->hurt--;
        if (m->attack > 0) m->attack--;
        if (m->dying > 0 && --m->dying == 0) m->alive = false;
    }
    if (D.swing > 0) D.swing--;
    if (D.flash > 0) D.flash--;
    if (D.bump > 0) D.bump--;
    if (D.float_t > 0) D.float_t--;
    /* remember a tap made while the last move still plays */
    static const kb_buttons KEYS[] = { KB_BTN_UP, KB_BTN_DOWN, KB_BTN_LEFT, KB_BTN_RIGHT, KB_BTN_L, KB_BTN_R, KB_BTN_A, KB_BTN_B };
    for (size_t i = 0; i < sizeof KEYS / sizeof KEYS[0]; i++) if (kb_btnp((kb_button)KEYS[i])) { D.queued = KB_BTN_MASK(KEYS[i]); D.queued_t = 16; }
    if (D.queued_t > 0 && --D.queued_t == 0) D.queued = 0;
    if (D.anim > 0) { D.anim--; if (D.anim == 0) D.ang = D.ang_to; else return; }
    if (D.enemy_wait > 0) { if (--D.enemy_wait == 0) enemy_turn(); return; }
    if (D.show_map) return;
    kb_buttons tap = D.queued;
    D.queued = 0;
    #define HIT(b) (tap & KB_BTN_MASK(b))
    if (kb_btn(KB_BTN_UP)) try_move(D.dir);
    else if (kb_btn(KB_BTN_DOWN)) try_move((D.dir + 2) & 3);
    else if (kb_btn(KB_BTN_LEFT)) turn(-1);
    else if (kb_btn(KB_BTN_RIGHT)) turn(1);
    else if (kb_btn(KB_BTN_L)) try_move((D.dir + 3) & 3);
    else if (kb_btn(KB_BTN_R)) try_move((D.dir + 1) & 3);
    else if (HIT(KB_BTN_UP)) try_move(D.dir);
    else if (HIT(KB_BTN_DOWN)) try_move((D.dir + 2) & 3);
    else if (HIT(KB_BTN_LEFT)) turn(-1);
    else if (HIT(KB_BTN_RIGHT)) turn(1);
    else if (HIT(KB_BTN_L)) try_move((D.dir + 3) & 3);
    else if (HIT(KB_BTN_R)) try_move((D.dir + 1) & 3);
    else if (HIT(KB_BTN_A)) {
        if (!use_front()) { D.swing = 14; kb_audio_play(D.s_swing, KB_BUS_SFX, 0.6f, 0, false); }
    } else if (HIT(KB_BTN_B)) {
        if (D.potions > 0 && D.hp < D.max_hp) {
            D.potions--; D.hp += 15; if (D.hp > D.max_hp) D.hp = D.max_hp;
            kb_audio_play(D.s_potion, KB_BUS_SFX, 1, 0, false);
            LOG("You drink a potion. +15 HP");
            end_player_turn();
        } else LOG(D.potions ? "You feel fine already." : "No potions left.");
    }
}

static float smooth(float t) { return t * t * (3.0f - 2.0f * t); }

static void draw_world(void) {
    float t = D.anim > 0 ? smooth(1.0f - (float)D.anim / ANIM) : 1.0f;
    float cx = ((float)D.fx + ((float)D.x - (float)D.fx) * t) + 0.5f;
    float cz = ((float)D.fz + ((float)D.z - (float)D.fz) * t) + 0.5f;
    float ang = D.anim > 0 ? D.ang_from + (D.ang_to - D.ang_from) * t : D.ang_to;
    if (D.anim == 0) D.ang_from = D.ang_to;
    kb_vec3 fwd = kb_v3(kb_sinf(ang), 0, -kb_cosf(ang));
    float bump = D.bump > 0 ? kb_sinf((float)D.bump / 8.0f * (float)M_PI) * 0.06f : 0.0f;
    bool moving = D.anim > 0 && (D.fx != D.x || D.fz != D.z);
    float bob = moving ? kb_sinf(t * (float)M_PI) * 0.025f : 0.0f;
    kb_vec3 eye = kb_v3(cx - fwd.x * (0.28f - bump), 0.5f + bob, cz - fwd.z * (0.28f - bump));
    kb_mat4 view = kb_m4_look_at(eye, kb_v3_add(eye, fwd), kb_v3(0, 1, 0));
    kb_mat4 proj = kb_m4_perspective(56.0f * (float)M_PI / 180.0f, 240.0f / (float)VIEW_H, 0.05f, 20.0f);
    kb_clip(0, 0, 240, VIEW_H);
    kb_cls(0);
    kb3d_viewport(0, 0, 240, VIEW_H);
    kb3d_begin(&view, &proj);
    kb3d_light(kb_v3(0.35f, 0.8f, 0.55f), 0.55f, 0.45f);
    float flicker = 0.15f * kb_sinf((float)D.frame * 0.21f) + 0.1f * kb_sinf((float)D.frame * 0.53f);
    kb3d_fog(0.7f, 5.2f + flicker);
    kb3d_material wall = kb3d_material_textured(D.tex_wall); wall.tex_steps = 4;
    kb3d_material flo = kb3d_material_textured(D.tex_floor); flo.tex_steps = 4;
    kb3d_material cei = kb3d_material_textured(D.tex_ceil); cei.tex_steps = 3.5f;
    kb_mat4 ident = kb_m4_identity();
    kb3d_draw(D.walls, &ident, &wall);
    kb_mat4 fm = kb_m4_translate((float)MW * 0.5f, 0, (float)MH * 0.5f);
    kb3d_draw(D.floor, &fm, &flo);
    kb_mat4 ct = kb_m4_translate((float)MW * 0.5f, 1.0f, (float)MH * 0.5f), cr = kb_m4_rotate_x((float)M_PI);
    kb_mat4 cm = kb_m4_mul(&ct, &cr);
    kb3d_draw(D.ceil, &cm, &cei);
    /* doors, chests, gem, stairs */
    kb3d_material door = kb3d_material_textured(D.tex_door); door.tex_steps = 4;
    kb3d_material lock = kb3d_material_textured(D.tex_lock); lock.tex_steps = 4;
    kb3d_material chest = kb3d_material_textured(D.tex_chest); chest.tex_steps = 4;
    kb3d_material stone = kb3d_material_textured(D.tex_stone); stone.tex_steps = 4;
    for (int z = 0; z < MH; z++)
        for (int x = 0; x < MW; x++) {
            char c = D.g[z][x];
            float wx = (float)x + 0.5f, wz = (float)z + 0.5f;
            if (c == 'D' || c == 'L' || D.door_anim[z][x] > 0) {
                float lift = D.door_anim[z][x] > 0 ? (1.0f - (float)D.door_anim[z][x] / 24.0f) * 0.98f : 0.0f;
                bool locked = c == 'L' || (D.door_anim[z][x] > 0 && plan(x, z) == 'L');
                kb_mat4 mt = kb_m4_translate(wx, 0.5f + lift, wz), ms = kb_m4_scale(0.999f, 1.0f, 0.999f), mm = kb_m4_mul(&mt, &ms);
                kb3d_draw(D.cube, &mm, locked ? &lock : &door);
            } else if (c == 'c' || c == 'o') {
                kb_mat4 mt = kb_m4_translate(wx, 0.16f, wz), ms = kb_m4_scale(0.5f, 0.32f, 0.36f), mm = kb_m4_mul(&mt, &ms);
                kb3d_draw(D.cube, &mm, &chest);
                kb_mat4 lt, lr, ls, a, b;
                if (c == 'c') { lt = kb_m4_translate(wx, 0.36f, wz); lr = kb_m4_identity(); }
                else { lt = kb_m4_translate(wx, 0.34f, wz - 0.17f); lr = kb_m4_rotate_x(-1.9f); }
                ls = kb_m4_scale(0.52f, 0.08f, 0.38f);
                a = kb_m4_mul(&lt, &lr);
                if (c == 'o') { kb_mat4 off = kb_m4_translate(0, 0, 0.19f); kb_mat4 t2 = kb_m4_mul(&a, &off); b = kb_m4_mul(&t2, &ls); }
                else b = kb_m4_mul(&a, &ls);
                kb3d_draw(D.cube, &b, &chest);
            } else if (c == 'G' || c == 'p') {
                kb_mat4 mt = kb_m4_translate(wx, 0.15f, wz), ms = kb_m4_scale(0.35f, 0.3f, 0.35f), mm = kb_m4_mul(&mt, &ms);
                kb3d_draw(D.cube, &mm, &stone);
                if (c == 'G') {
                    kb_mat4 gt = kb_m4_translate(wx, 0.5f + 0.04f * kb_sinf((float)D.frame * 0.08f), wz), gr = kb_m4_rotate_y((float)D.frame * 0.05f);
                    kb_mat4 gs = kb_m4_scale(1.0f, 1.5f, 1.0f), g1 = kb_m4_mul(&gt, &gr), g2 = kb_m4_mul(&g1, &gs);
                    kb3d_material gm = kb3d_material_ramp(2, 4); gm.flat = true;
                    kb3d_draw(D.gem_mesh, &g2, &gm);
                }
            } else if (c == '<') {
                /* three steps rising away from the open neighbour */
                int od = 0;
                for (int d = 0; d < 4; d++) if (!blocking(cell(x + DX[d], z + DZ[d]))) od = d;
                float ax = (float)-DX[od], az = (float)-DZ[od];
                for (int s = 0; s < 3; s++) {
                    float off = -0.33f + 0.33f * (float)s, hgt = 0.2f + 0.2f * (float)s;
                    kb_mat4 mt = kb_m4_translate(wx + ax * off, hgt * 0.5f, wz + az * off);
                    kb_mat4 ms = kb_m4_scale(ax != 0 ? 0.33f : 1.0f, hgt, az != 0 ? 0.33f : 1.0f), mm = kb_m4_mul(&mt, &ms);
                    kb3d_draw(D.cube, &mm, &stone);
                }
            }
        }
    /* monsters */
    for (int i = 0; i < MAXE; i++) {
        monster *m = &D.m[i];
        if (!m->alive) continue;
        float mt = m->anim > 0 ? smooth(1.0f - (float)m->anim / ANIM) : 1.0f;
        float mx = (float)m->px + ((float)m->x - (float)m->px) * mt + 0.5f;
        float mz = (float)m->pz + ((float)m->z - (float)m->pz) * mt + 0.5f;
        if (m->attack > 8) { mx += ((float)D.x + 0.5f - mx) * 0.25f; mz += ((float)D.z + 0.5f - mz) * 0.25f; }
        int frame = m->hurt > 0 && (m->hurt / 2) % 2 ? 3 : m->attack > 0 ? 2 : ((D.frame / 20 + i) & 1);
        float h = m->type == EN_SKELETON ? 0.85f : m->type == EN_GOBLIN ? 0.62f : 0.45f;
        float w = m->type == EN_WISP ? 0.45f : 0.62f;
        float y = m->type == EN_WISP ? 0.32f + 0.05f * kb_sinf((float)D.frame * 0.1f + (float)i) : 0.0f;
        if (m->dying) { float k = (float)m->dying / 20.0f; h *= k; w *= 0.6f + 0.4f * k; }
        kb3d_billboard(kb_v3(mx, y, mz), w, h, true, D.sprites, frame * TEX, (int)m->type * TEX, TEX, TEX, 1.0f);
    }
    if (D.float_t > 0) {
        float sx, sy, dep;
        if (kb3d_project(kb_v3(D.float_x, 0.7f + (30 - D.float_t) * 0.01f, D.float_y), &sx, &sy, &dep))
            kb_text_centered(D.float_txt, (int)sx, (int)sy, 4);
    }
    /* weapon */
    int sw = D.swing;
    if (D.sword) {
        int bx = 170 - (sw > 0 ? (14 - sw) * 6 : 0), by = 120 - (sw > 0 ? (sw > 7 ? (14 - sw) * 3 : sw * 3) : 0);
        kb_trifill(bx, by, bx + 8, by - 4, bx + 46, by + 50, 4);
        kb_trifill(bx, by, bx + 46, by + 50, bx + 40, by + 54, 3);
        kb_rectfill(bx + 34, by + 40, 18, 5, 2);
        kb_rectfill(bx + 41, by + 46, 6, 18, 1);
    } else {
        int bx = 176 - (sw > 0 ? (14 - sw) * 5 : 0), by = 136 - (sw > 7 ? (14 - sw) * 3 : sw * 3);
        kb_trifill(bx, by, bx + 5, by - 3, bx + 26, by + 26, 4);
        kb_rectfill(bx + 20, by + 22, 12, 4, 2);
        kb_rectfill(bx + 24, by + 26, 6, 14, 1);
    }
    if (D.flash > 0) {
        kb_fillp(kb_dither_pattern(D.flash), KB_TRANSPARENT);
        kb_rectfill(0, 0, 240, 6, 4); kb_rectfill(0, VIEW_H - 6, 240, 6, 4);
        kb_rectfill(0, 0, 6, VIEW_H, 4); kb_rectfill(234, 0, 6, VIEW_H, 4);
        kb_fillp_reset();
    }
    kb_clip_reset();
}

static void draw_panel(void) {
    kb_rectfill(0, VIEW_H, 240, 240 - VIEW_H, 1);
    kb_hline(0, 239, VIEW_H, 3);
    kb_hline(0, 239, VIEW_H + 1, 0);
    char b[40];
    kb_text("HP", 4, VIEW_H + 5, 4);
    kb_rectfill(18, VIEW_H + 5, 62, 7, 0);
    int w = D.hp * 60 / D.max_hp;
    kb_rectfill(19, VIEW_H + 6, w, 5, D.hp > 10 ? 3 : 4);
    snprintf(b, sizeof b, "%d", D.hp);
    kb_text(b, 84, VIEW_H + 5, 4);
    snprintf(b, sizeof b, "POT %d  $%d", D.potions, D.gold);
    kb_text(b, 104, VIEW_H + 5, 3);
    static const char *const COMPASS[4] = { "N", "E", "S", "W" };
    kb_rectfill(222, VIEW_H + 3, 14, 11, 0);
    kb_text_centered(COMPASS[D.dir], 229, VIEW_H + 5, 4);
    kb_text(D.key ? "KEY" : "key", 4, VIEW_H + 16, D.key ? 4 : 2);
    kb_text(D.sword ? "SWORD" : "sword", 26, VIEW_H + 16, D.sword ? 4 : 2);
    kb_text(D.gem ? "\x84GEM" : "gem", 60, VIEW_H + 16, D.gem ? 4 : 2);
    snprintf(b, sizeof b, "KILLS %d", D.kills);
    kb_text(b, 186, VIEW_H + 16, 3);
    kb_rectfill(2, VIEW_H + 26, 236, 42, 0);
    for (int i = 0; i < 3; i++) kb_text(D.log[i], 6, VIEW_H + 30 + i * 12, i == 2 ? 4 : 3);
}

static void draw_automap(void) {
    int cs = 11, ox = 120 - MW * cs / 2, oy = 84 - MH * cs / 2;
    kb_rectfill(ox - 4, oy - 4, MW * cs + 8, MH * cs + 8, 0);
    kb_rect(ox - 4, oy - 4, MW * cs + 8, MH * cs + 8, 3);
    for (int z = 0; z < MH; z++)
        for (int x = 0; x < MW; x++) {
            if (!D.seen[z][x]) continue;
            char c = D.g[z][x];
            int px = ox + x * cs, py = oy + z * cs;
            kb_color col = c == '#' ? 2 : 1;
            kb_rectfill(px, py, cs - 1, cs - 1, col);
            if (c == 'D' || c == 'L') kb_rectfill(px + 2, py + 2, cs - 5, cs - 5, c == 'L' ? 4 : 3);
            if (c == 'c') kb_rectfill(px + 3, py + 3, cs - 7, cs - 7, 4);
            if (c == '<') kb_text("<", px + 3, py + 2, 4);
            if (c == 'G') kb_text("\x84", px + 3, py + 2, 4);
        }
    int px = ox + D.x * cs + cs / 2, py = oy + D.z * cs + cs / 2;
    static const char ARROW[4] = { '\x80', '\x83', '\x81', '\x82' };
    char a[2] = { ARROW[D.dir], 0 };
    kb_rectfill(px - 4, py - 4, cs - 1, cs - 1, 3);
    kb_text(a, px - 2, py - 3, 0);
}

static void d_draw(void *u) {
    (void)u;
    draw_world();
    draw_panel();
    if (D.show_map) draw_automap();
    if (D.paused) { kb_rectfill(80, 74, 80, 20, 0); kb_rect(80, 74, 80, 20, 4); kb_text_centered("PAUSED", 121, 81, 4); }
    if (D.won || D.dead) {
        kb_fillp(kb_dither_pattern(10), KB_TRANSPARENT);
        kb_rectfill(0, 0, 240, VIEW_H, 0);
        kb_fillp_reset();
        kb_rectfill(20, 48, 200, 72, 0);
        kb_rect(20, 48, 200, 72, 4);
        const char *t = D.won ? "FREEDOM!" : "SLAIN...";
        kb_text_scaled(t, 120 - kb_text_width_scaled(t, 2) / 2, 56, 4, 2);
        char b[48];
        snprintf(b, sizeof b, "Depth %d  Gold %d  Kills %d", D.depth, D.gold, D.kills);
        kb_text_centered(D.won ? "You escaped with the Star Gem." : "The Delve claims another.", 121, 80, 3);
        kb_text_centered(b, 121, 92, 3);
        if (D.new_best) snprintf(b, sizeof b, "NEW BEST!  %s", D.won ? "A: DELVE DEEPER" : "A: TRY AGAIN");
        else snprintf(b, sizeof b, "BEST %d  %s", D.best, D.won ? "A: DELVE DEEPER" : "A: TRY AGAIN");
        kb_text_centered(b, 121, 106, D.end_t > 40 ? 4 : 2);
    }
}

static void d_shutdown(void *u) {
    (void)u;
    kb_surface *s[] = { D.tex_wall, D.tex_floor, D.tex_ceil, D.tex_door, D.tex_lock, D.tex_chest, D.tex_stone, D.sprites };
    for (size_t i = 0; i < sizeof s / sizeof s[0]; i++) kb_surface_destroy(s[i]);
    D.tex_wall = D.tex_floor = D.tex_ceil = D.tex_door = D.tex_lock = D.tex_chest = D.tex_stone = D.sprites = NULL;
    kb3d_mesh_free(D.walls); kb3d_mesh_free(D.floor); kb3d_mesh_free(D.ceil); kb3d_mesh_free(D.cube); kb3d_mesh_free(D.gem_mesh);
    D.walls = D.floor = D.ceil = D.cube = D.gem_mesh = NULL;
    kb_sound *snd[] = { D.s_step, D.s_bump, D.s_swing, D.s_hit, D.s_miss, D.s_hurt, D.s_door, D.s_chest, D.s_potion, D.s_die, D.s_win, D.s_lock };
    for (size_t i = 0; i < sizeof snd / sizeof snd[0]; i++) kb_sound_free(snd[i]);
    D.s_step = D.s_bump = D.s_swing = D.s_hit = D.s_miss = D.s_hurt = D.s_door = D.s_chest = D.s_potion = D.s_die = D.s_win = D.s_lock = NULL;
    gu_tune_free(&D.tune);
}

kb_app os_app_deep_delve(void) { kb_app a = { "Deep Delve", NULL, d_init, d_update, d_draw, d_shutdown }; return a; }

/* test hooks */
void delve_debug(int *x, int *z, int *dir, int *hp, bool *won, bool *dead) {
    if (x) *x = D.x;
    if (z) *z = D.z;
    if (dir) *dir = D.dir;
    if (hp) *hp = D.hp;
    if (won) *won = D.won;
    if (dead) *dead = D.dead;
}
void delve_debug_set(int x, int z, int dir, bool key, bool gem) {
    D.x = D.fx = x; D.z = D.fz = z; D.dir = dir & 3;
    D.ang = D.ang_from = D.ang_to = (float)D.dir * (float)M_PI * 0.5f;
    D.anim = 0; D.enemy_wait = 0; D.key = key; D.gem = gem;
    mark_seen();
}
int delve_debug_alive(void) { int n = 0; for (int i = 0; i < MAXE; i++) n += D.m[i].alive; return n; }
void delve_debug_god(void) { D.god = true; }
int delve_debug_depth(void) { return D.depth; }

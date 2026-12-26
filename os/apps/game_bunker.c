/* Bunker 9 — an original first-person shooter for Kirabako, running on the kb3d software renderer
 * (not a raycaster): textured wall meshes, floor and ceiling planes, perspective-correct texturing,
 * fog, sliding doors, spinning 3D pickups, billboard enemies and projectiles, muzzle-flash lighting.
 * Up/Down move, Left/Right turn, L/R strafe, A fire, B run, C map, START pause. Find the keycard, open
 * the security door and reach the teleporter pad. */
#include "demos.h"
#include "kirabako/kb_math.h"
#include "game_util.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define MW 24
#define MH 24
#define VIEW_H 204
#define MAXE 16
#define MAXP 24
#define MAXI 16
#define MAXFX 12
#define SPR 32
#define PR 0.24f

/* # metal  B brick  T tech  D door  L security door  P start  X teleporter  g grunt  d drone
 * h medkit  a ammo  K keycard */
static const char *const MAP[MH] = {
    "########################",
    "#......#........BBBBBBBB",
    "#.P....#..g.....B..a...B",
    "#......D.........D..g..B",
    "#..h...#.....d..B......B",
    "####.###........BBB.BBBB",
    "#..#.#######.######.#..#",
    "#..#.#.....#.#....#.#..#",
    "#.a#.#..a..#.#.g..#.#.h#",
    "#....D..g..D.D....D....#",
    "#..#.#.....#.#....#.#..#",
    "#d.#.#.....#.#.d..#.#..#",
    "#..#.#######.######.#..#",
    "#..#.................h.#",
    "####..g.....d......g...#",
    "#..#.......TTT.........#",
    "#h.L.......TTT....TTTTT#",
    "#..#..a...........T.K.T#",
    "#..#....g.........T.d.T#",
    "#XX#..............D...T#",
    "#..#..d.......h...T...T#",
    "#..#..............TTTTT#",
    "#..#...................#",
    "########################",
};

typedef enum { EN_GRUNT = 0, EN_DRONE } entype;
typedef struct enemy {
    entype type;
    float x, z, y;
    int hp, pain, cool, dead, step, shoot;
    bool alive, alert;
} enemy;
typedef struct shot { float x, y, z, vx, vz; int life, dmg; bool on; } shot;
typedef enum { IT_HEALTH = 0, IT_AMMO, IT_KEY } itype;
typedef struct item { itype type; float x, z; bool on; } item;
typedef struct fx { float x, y, z; int t; bool on; } fx;

static struct {
    float x, z, ang, bob, eye;
    int hp, ammo, kills, total, cool, flash, hurt, msg_t, frame, steps;
    int time, best, end_t, hitmark;    /* frames played, best time, frames since the end, crosshair flash on a hit */
    bool seen[MH][MW], show_map, new_best;
    bool key, won, dead, paused, god;
    char msg[40];
    float door[MH][MW];
    int door_hold[MH][MW];
    enemy e[MAXE];
    shot s[MAXP];
    item it[MAXI];
    fx f[MAXFX];
    kb_surface *t_metal, *t_brick, *t_tech, *t_floor, *t_ceil, *t_door, *t_lock, *t_med, *t_ammo, *t_key, *t_pad, *spr;
    kb3d_mesh *w_metal, *w_brick, *w_tech, *floor, *ceil, *cube, *ring;
    gu_rng rng;
    kb_sound *s_fire, *s_empty, *s_ehit, *s_edie, *s_eshot, *s_hurt, *s_pick, *s_door, *s_denied, *s_die, *s_win, *s_step;
    gu_tune tune;
    kb_palette pal;
} B;

static void say(const char *m) { snprintf(B.msg, sizeof B.msg, "%s", m); B.msg_t = 120; }
static char cell(int x, int z) { return (x < 0 || z < 0 || x >= MW || z >= MH) ? '#' : MAP[z][x]; }
static bool is_wall_c(char c) { return c == '#' || c == 'B' || c == 'T'; }
static bool p_metal(char c) { return c == '#'; }
static bool p_brick(char c) { return c == 'B'; }
static bool p_tech(char c) { return c == 'T'; }
static bool p_open(char c) { return !is_wall_c(c); }

static bool solid(float x, float z, float door_open_needed) {
    int cx = (int)floorf(x), cz = (int)floorf(z);
    char c = cell(cx, cz);
    if (is_wall_c(c)) return true;
    if ((c == 'D' || c == 'L') && B.door[cz][cx] < door_open_needed) return true;
    return false;
}
static bool fits(float x, float z, float r) {
    return !solid(x - r, z - r, 0.85f) && !solid(x + r, z - r, 0.85f) && !solid(x - r, z + r, 0.85f) && !solid(x + r, z + r, 0.85f);
}
static bool los(float x0, float z0, float x1, float z1) {
    float dx = x1 - x0, dz = z1 - z0, len = sqrtf(dx * dx + dz * dz);
    int n = (int)(len * 6.0f) + 1;
    for (int i = 1; i < n; i++) {
        float t = (float)i / (float)n;
        if (solid(x0 + dx * t, z0 + dz * t, 0.6f)) return false;
    }
    return true;
}

/* the map fills in with what the player has looked at */
static void look_around(void) {
    for (int r = 0; r < 32; r++) {
        float a = (float)r * (2.0f * (float)M_PI / 32.0f), dx = kb_sinf(a) * 0.3f, dz = kb_cosf(a) * 0.3f, x = B.x, z = B.z;
        for (int i = 0; i < 30; i++) {
            int cx = (int)floorf(x), cz = (int)floorf(z);
            if (cx < 0 || cz < 0 || cx >= MW || cz >= MH) break;
            B.seen[cz][cx] = true;
            if (solid(x, z, 0.6f)) break;
            x += dx; z += dz;
        }
    }
}

static void spawn_fx(float x, float y, float z) {
    for (int i = 0; i < MAXFX; i++) if (!B.f[i].on) { B.f[i] = (fx){ x, y, z, 14, true }; return; }
}

/* ------------------------------------------------------------- art */
static void grunt_frame(int ox, int oy, int f) {
    /* f: 0/1 walk, 2 shoot, 3 pain, 4 dead */
    if (f == 4) {
        kb_rectfill(ox + 4, oy + 25, 24, 6, 1);
        kb_circfill(ox + 8, oy + 26, 4, 2);
        kb_rectfill(ox + 6, oy + 25, 4, 2, 4);
        kb_hline(ox + 4, ox + 27, oy + 31, 0);
        return;
    }
    int lean = f == 3 ? -2 : 0;
    kb_rectfill(ox + 10, oy + 20, 5, 11, 1);
    kb_rectfill(ox + 17, oy + 20, 5, 11, 1);
    if (f == 1) { kb_rectfill(ox + 10, oy + 28, 5, 3, 0); } else { kb_rectfill(ox + 17, oy + 28, 5, 3, 0); }
    kb_rectfill(ox + 8 + lean, oy + 9, 16, 13, 2);
    kb_rect(ox + 8 + lean, oy + 9, 16, 13, 0);
    kb_hline(ox + 9 + lean, ox + 22 + lean, oy + 15, 1);
    kb_circfill(ox + 16 + lean, oy + 6, 5, 2);
    kb_rectfill(ox + 12 + lean, oy + 4, 9, 3, f == 3 ? 4 : 3);   /* visor */
    kb_circ(ox + 16 + lean, oy + 6, 5, 0);
    if (f == 2) {
        kb_rectfill(ox + 13, oy + 14, 7, 4, 1);
        kb_circfill(ox + 16, oy + 15, 3, 4);
        kb_circfill(ox + 16, oy + 15, 1, 3);
    } else {
        kb_rectfill(ox + 20 + lean, oy + 13, 9, 3, 1);
        kb_pset(ox + 28 + lean, oy + 14, 3);
    }
}

static void drone_frame(int ox, int oy, int f) {
    if (f == 4) {   /* burst */
        kb_circfill(ox + 16, oy + 16, 10, 3);
        kb_circfill(ox + 16, oy + 16, 6, 4);
        for (int i = 0; i < 8; i++) { float a = (float)i * 0.785f; kb_line(ox + 16, oy + 16, ox + 16 + (int)(kb_cosf(a) * 15), oy + 16 + (int)(kb_sinf(a) * 15), 4); }
        return;
    }
    int bob = f == 1 ? 1 : 0;
    kb_hline(ox + 2, ox + 12, oy + 7 + bob, f == 1 ? 3 : 2);    /* rotors */
    kb_hline(ox + 20, ox + 30, oy + 7 + bob, f == 1 ? 2 : 3);
    kb_vline(ox + 7, oy + 8 + bob, oy + 12 + bob, 1);
    kb_vline(ox + 25, oy + 8 + bob, oy + 12 + bob, 1);
    kb_circfill(ox + 16, oy + 16 + bob, 8, 1);
    kb_circ(ox + 16, oy + 16 + bob, 8, 0);
    kb_rectfill(ox + 8, oy + 11 + bob, 17, 3, 2);
    kb_circfill(ox + 16, oy + 17 + bob, 4, f == 3 ? 4 : 0);
    kb_circfill(ox + 16, oy + 17 + bob, 2, f == 2 ? 4 : 3);
    kb_line(ox + 11, oy + 23 + bob, ox + 9, oy + 28 + bob, 1);
    kb_line(ox + 21, oy + 23 + bob, ox + 23, oy + 28 + bob, 1);
}

static kb_surface *build_sprites(void) {
    kb_surface *s = gu_canvas_begin(SPR * 5, SPR * 3);
    if (!s) return NULL;
    for (int f = 0; f < 5; f++) { grunt_frame(f * SPR, 0, f); drone_frame(f * SPR, SPR, f); }
    /* row 2: plasma bolt, impact puff (2 sizes) */
    kb_circfill(16, SPR * 2 + 16, 7, 3); kb_circfill(16, SPR * 2 + 16, 4, 4);
    kb_fillp(kb_dither_pattern(8), KB_TRANSPARENT);
    kb_circfill(SPR + 16, SPR * 2 + 16, 10, 3);
    kb_fillp_reset();
    kb_circfill(SPR + 16, SPR * 2 + 16, 5, 4);
    kb_circfill(SPR * 2 + 16, SPR * 2 + 16, 4, 2);
    kb_pset(SPR * 2 + 16, SPR * 2 + 16, 4);
    gu_canvas_end();
    return s;
}

static kb_surface *tex_tech(void) {
    kb_surface *s = gu_canvas_begin(SPR, SPR);
    if (!s) return NULL;
    kb_cls(1);
    kb_rect(0, 0, SPR, SPR, 0);
    kb_rectfill(4, 4, 24, 12, 0);
    for (int y = 6; y < 15; y += 3) kb_hline(6, 6 + ((y * 7) % 18), y, 3);
    kb_rectfill(4, 20, 6, 8, 2); kb_rectfill(13, 20, 6, 8, 2); kb_rectfill(22, 20, 6, 8, 2);
    kb_pset(6, 22, 4); kb_pset(16, 24, 4); kb_pset(25, 22, 3);
    gu_canvas_end();
    return s;
}

static kb_surface *tex_icon(int kind) {
    kb_surface *s = gu_canvas_begin(16, 16);
    if (!s) return NULL;
    if (kind == IT_HEALTH) { kb_cls(4); kb_rect(0, 0, 16, 16, 2); kb_rectfill(6, 3, 4, 10, 1); kb_rectfill(3, 6, 10, 4, 1); }
    else if (kind == IT_AMMO) { kb_cls(2); kb_rect(0, 0, 16, 16, 0); for (int x = 3; x < 14; x += 3) { kb_rectfill(x, 4, 2, 8, 3); kb_pset(x, 4, 4); } }
    else if (kind == IT_KEY) { kb_cls(4); kb_rect(0, 0, 16, 16, 0); kb_rectfill(2, 3, 12, 3, 1); kb_rectfill(3, 9, 4, 4, 2); }
    else { kb_cls(1); for (int i = 0; i < 16; i += 4) { kb_hline(0, 15, i, 3); kb_vline(i, 0, 15, 3); } kb_rect(0, 0, 16, 16, 4); kb_rectfill(6, 6, 4, 4, 4); }
    gu_canvas_end();
    return s;
}

static kb_surface *tex_lock(void) {
    kb_surface *s = gu_tex_panel(SPR, SPR, 2, 4, 1);
    if (!s) return NULL;
    kb_surface *prev = kb_get_target();
    kb_target(s);
    for (int i = -SPR; i < SPR; i += 8) kb_line(i, SPR - 1, i + SPR / 3, 0, 4);
    kb_rectfill(11, 11, 10, 10, 0); kb_rectfill(13, 13, 6, 6, 4);
    kb_target(prev);
    return s;
}

/* ------------------------------------------------------------- game */
static void new_game(void) {
    int ne = 0, ni = 0;
    memset(B.e, 0, sizeof B.e); memset(B.s, 0, sizeof B.s); memset(B.it, 0, sizeof B.it); memset(B.f, 0, sizeof B.f);
    memset(B.door, 0, sizeof B.door); memset(B.door_hold, 0, sizeof B.door_hold);
    for (int z = 0; z < MH; z++)
        for (int x = 0; x < MW; x++) {
            char c = MAP[z][x];
            float wx = (float)x + 0.5f, wz = (float)z + 0.5f;
            if (c == 'P') { B.x = wx; B.z = wz; }
            if ((c == 'g' || c == 'd') && ne < MAXE) {
                enemy *e = &B.e[ne++];
                e->type = c == 'g' ? EN_GRUNT : EN_DRONE;
                e->x = wx; e->z = wz; e->y = e->type == EN_DRONE ? 0.42f : 0.0f;
                e->hp = e->type == EN_GRUNT ? 4 : 2;
                e->cool = 60 + gu_range(&B.rng, 0, 60);
                e->alive = true;
            }
            if ((c == 'h' || c == 'a' || c == 'K') && ni < MAXI) B.it[ni++] = (item){ c == 'h' ? IT_HEALTH : c == 'a' ? IT_AMMO : IT_KEY, wx, wz, true };
        }
    B.total = ne;
    B.ang = (float)M_PI * 0.5f;   /* facing east */
    B.hp = 100; B.ammo = 40; B.kills = 0; B.cool = 0; B.flash = 0; B.hurt = 0; B.eye = 0.5f; B.bob = 0; B.steps = 0;
    B.key = B.won = B.dead = B.paused = B.god = B.show_map = B.new_best = false;
    B.time = 0; B.end_t = 0; B.hitmark = 0;
    memset(B.seen, 0, sizeof B.seen);
    look_around();
    say("Find the keycard!  C: map");
}

static void hurt_player(int dmg) {
    if (B.dead || B.won) return;
    B.hurt = 14;
    if (B.god) return;
    B.hp -= dmg; B.hurt = 14;
    kb_audio_play(B.s_hurt, KB_BUS_SFX, 1, 0, false);
    if (B.hp <= 0) { B.hp = 0; B.dead = true; B.end_t = 0; kb_audio_play(B.s_die, KB_BUS_MUSIC, 1, 0, false); }
}

static void fire(void) {
    if (B.cool > 0) return;
    if (B.ammo <= 0) { B.cool = 20; kb_audio_play(B.s_empty, KB_BUS_SFX, 1, 0, false); say("Out of ammo!"); return; }
    B.ammo--; B.cool = 11; B.flash = 4;
    kb_audio_play(B.s_fire, KB_BUS_SFX, 1, 0, false);
    float fx_ = kb_sinf(B.ang), fz = -kb_cosf(B.ang);
    /* distance to the first solid thing along the ray */
    float wd = 0;
    while (wd < 24.0f && !solid(B.x + fx_ * wd, B.z + fz * wd, 0.6f)) wd += 0.04f;
    enemy *best = NULL;
    float best_d = wd;
    for (int i = 0; i < MAXE; i++) {
        enemy *e = &B.e[i];
        if (!e->alive || e->dead) continue;
        float dx = e->x - B.x, dz = e->z - B.z;
        float along = dx * fx_ + dz * fz, lat = fabsf(dx * fz - dz * fx_);
        float rad = e->type == EN_GRUNT ? 0.3f : 0.24f;
        if (along > 0.1f && along < best_d && lat < rad) { best = e; best_d = along; }
    }
    for (int i = 0; i < MAXE; i++) {   /* the noise alerts anyone with a line of sight */
        enemy *e = &B.e[i];
        if (e->alive && !e->dead && !e->alert && los(e->x, e->z, B.x, B.z)) e->alert = true;
    }
    if (best) {
        B.hitmark = 8;
        best->hp--; best->pain = 10; best->alert = true;
        kb_audio_play(B.s_ehit, KB_BUS_SFX, 1, 0, false);
        spawn_fx(best->x - fx_ * 0.2f, best->type == EN_DRONE ? 0.55f : 0.4f, best->z - fz * 0.2f);
        if (best->hp <= 0) { best->dead = 1; B.kills++; kb_audio_play(B.s_edie, KB_BUS_SFX, 1, 0, false); }
    } else {
        float d = wd - 0.06f;
        spawn_fx(B.x + fx_ * d, 0.5f, B.z + fz * d);
    }
}

static void update_doors(void) {
    for (int z = 0; z < MH; z++)
        for (int x = 0; x < MW; x++) {
            char c = MAP[z][x];
            if (c != 'D' && c != 'L') continue;
            float cx = (float)x + 0.5f, cz = (float)z + 0.5f;
            bool near_p = fabsf(B.x - cx) < 1.6f && fabsf(B.z - cz) < 1.6f;
            bool near_e = false;
            for (int i = 0; i < MAXE; i++) {
                enemy *e = &B.e[i];
                if (e->alive && !e->dead && fabsf(e->x - cx) < 1.3f && fabsf(e->z - cz) < 1.3f) near_e = true;
            }
            bool want = near_e || (near_p && (c == 'D' || B.key));
            if (near_p && c == 'L' && !B.key && B.door[z][x] == 0 && B.msg_t == 0) { say("Security door: find the keycard"); kb_audio_play(B.s_denied, KB_BUS_SFX, 1, 0, false); }
            if (want) { if (B.door[z][x] == 0) kb_audio_play(B.s_door, KB_BUS_SFX, 0.8f, 0, false); B.door_hold[z][x] = 90; }
            else if (B.door_hold[z][x] > 0) B.door_hold[z][x]--;
            bool occupied = (int)floorf(B.x) == x && (int)floorf(B.z) == z;
            float target = (B.door_hold[z][x] > 0 || occupied) ? 1.0f : 0.0f;
            if (B.door[z][x] < target) B.door[z][x] = fminf(target, B.door[z][x] + 0.045f);
            else if (B.door[z][x] > target) B.door[z][x] = fmaxf(target, B.door[z][x] - 0.03f);
        }
}

static void move_body(float *x, float *z, float dx, float dz, float r) {
    if (fits(*x + dx, *z, r)) *x += dx;
    if (fits(*x, *z + dz, r)) *z += dz;
}

static void update_enemies(void) {
    for (int i = 0; i < MAXE; i++) {
        enemy *e = &B.e[i];
        if (!e->alive) continue;
        if (e->dead) { if (e->dead < 40) e->dead++; if (e->type == EN_DRONE && e->dead >= 40) e->alive = false; continue; }
        if (e->shoot > 0) e->shoot--;
        if (e->pain > 0) { e->pain--; continue; }
        float dx = B.x - e->x, dz = B.z - e->z, d = sqrtf(dx * dx + dz * dz) + 1e-4f;
        bool see = d < 11.0f && los(e->x, e->z, B.x, B.z);
        if (see) e->alert = true;
        if (!e->alert || B.dead) continue;
        float sp = e->type == EN_GRUNT ? 0.018f : 0.03f, keep = e->type == EN_GRUNT ? 2.2f : 1.4f;
        if (d > keep) {
            float mx = dx / d * sp, mz = dz / d * sp;
            float ox = e->x, oz = e->z;
            move_body(&e->x, &e->z, mx, mz, 0.22f);
            if (fabsf(e->x - ox) + fabsf(e->z - oz) < sp * 0.3f) move_body(&e->x, &e->z, -mz * 1.5f, mx * 1.5f, 0.22f);   /* slide around corners */
            e->step++;
        } else if (e->type == EN_DRONE) {   /* circle-strafe */
            move_body(&e->x, &e->z, -dz / d * sp, dx / d * sp, 0.22f);
            e->step++;
        }
        if (e->type == EN_DRONE) e->y = 0.42f + 0.05f * kb_sinf((float)(B.frame + i * 13) * 0.08f);
        if (--e->cool <= 0) {
            e->cool = (e->type == EN_GRUNT ? 80 : 60) + gu_range(&B.rng, 0, 50);
            if (see) {
                for (int k = 0; k < MAXP; k++) {
                    if (B.s[k].on) continue;
                    float spd = e->type == EN_GRUNT ? 0.085f : 0.11f;
                    float wob = (gu_frand(&B.rng) - 0.5f) * 0.12f;
                    float ax = dx / d, az = dz / d, bx = ax * kb_cosf(wob) - az * kb_sinf(wob), bz = ax * kb_sinf(wob) + az * kb_cosf(wob);
                    B.s[k] = (shot){ e->x + bx * 0.3f, e->type == EN_DRONE ? e->y + 0.12f : 0.42f, e->z + bz * 0.3f, bx * spd, bz * spd, 240, e->type == EN_GRUNT ? 9 : 5, true };
                    e->shoot = 12;   /* shooting pose */
                    kb_audio_play(B.s_eshot, KB_BUS_SFX, fminf(1.0f, 3.0f / d), 0, false);
                    break;
                }
            }
        }
    }
    for (int k = 0; k < MAXP; k++) {
        shot *s = &B.s[k];
        if (!s->on) continue;
        s->x += s->vx; s->z += s->vz;
        if (--s->life <= 0 || solid(s->x, s->z, 0.6f)) { s->on = false; spawn_fx(s->x - s->vx, s->y, s->z - s->vz); continue; }
        float dx = s->x - B.x, dz = s->z - B.z;
        if (dx * dx + dz * dz < 0.09f) { s->on = false; hurt_player(s->dmg); }
    }
}

/* ------------------------------------------------------------- app */
static bool b_init(void *u) {
    (void)u;
    for (int z = 0; z < MH; z++) if ((int)strlen(MAP[z]) != MW) { kb_log(KB_LOG_ERROR, "Bunker 9: row %d has bad width", z); return false; }
    B.pal = kb_palette_make("Bunker", 0x0A0D14, 0x2E3B4E, 0x5F7F86, 0xB4C9A0, 0xF8F3D2);
    kb_palette_set(&B.pal);
    B.rng.s = gu_seed("bunker-9", 0xB0C9);
    B.best = gu_record_get("bunker-9");
    B.t_metal = gu_tex_panel(SPR, SPR, 2, 3, 1);
    B.t_brick = gu_tex_bricks(SPR, SPR, 2, 1, 3, 21);
    B.t_tech = tex_tech();
    B.t_floor = gu_tex_tiles(SPR, SPR, 1, 0, 2);
    B.t_ceil = gu_tex_panel(SPR, SPR, 2, 3, 1);
    B.t_door = gu_tex_panel(SPR, SPR, 3, 4, 1);
    B.t_lock = tex_lock();
    B.t_med = tex_icon(IT_HEALTH);
    B.t_ammo = tex_icon(IT_AMMO);
    B.t_key = tex_icon(IT_KEY);
    B.t_pad = tex_icon(99);
    B.spr = build_sprites();
    static char flat[MH * MW];
    for (int z = 0; z < MH; z++) memcpy(&flat[z * MW], MAP[z], MW);
    B.w_metal = gu_grid_walls(flat, MW, MH, p_metal, p_open, 1.0f);
    B.w_brick = gu_grid_walls(flat, MW, MH, p_brick, p_open, 1.0f);
    B.w_tech = gu_grid_walls(flat, MW, MH, p_tech, p_open, 1.0f);
    B.floor = kb3d_mesh_plane((float)MW, (float)MH, (float)MW);
    B.ceil = kb3d_mesh_plane((float)MW, (float)MH, (float)MW);
    B.cube = kb3d_mesh_cube(1.0f);
    B.ring = kb3d_mesh_torus(0.32f, 0.05f, 16, 6);
    if (!B.t_metal || !B.t_brick || !B.t_tech || !B.t_floor || !B.t_ceil || !B.t_door || !B.t_lock || !B.t_med || !B.t_ammo || !B.t_key ||
        !B.t_pad || !B.spr || !B.w_metal || !B.w_brick || !B.w_tech || !B.floor || !B.ceil || !B.cube || !B.ring) return false;
    B.s_fire = kb_sound_sweep(KB_WAVE_SQUARE, 1400, 180, 0.12f, 0.4f);
    B.s_empty = kb_sound_tone(KB_WAVE_SQUARE, 90, 0.05f, 0.3f);
    B.s_ehit = kb_sound_sweep(KB_WAVE_NOISE, 1800, 400, 0.08f, 0.35f);
    B.s_edie = kb_sound_sweep(KB_WAVE_SAW, 400, 40, 0.45f, 0.45f);
    B.s_eshot = kb_sound_sweep(KB_WAVE_TRIANGLE, 900, 300, 0.15f, 0.35f);
    B.s_hurt = kb_sound_sweep(KB_WAVE_SAW, 220, 70, 0.2f, 0.45f);
    B.s_pick = kb_sound_sweep(KB_WAVE_TRIANGLE, 660, 1320, 0.12f, 0.4f);
    B.s_door = kb_sound_sweep(KB_WAVE_NOISE, 300, 700, 0.35f, 0.25f);
    B.s_denied = kb_sound_tone(KB_WAVE_SQUARE, 140, 0.25f, 0.35f);
    B.s_die = kb_sound_sweep(KB_WAVE_SAW, 300, 40, 1.4f, 0.5f);
    B.s_win = kb_sound_sweep(KB_WAVE_SINE, 200, 1600, 1.4f, 0.5f);
    B.s_step = kb_sound_tone(KB_WAVE_NOISE, 200, 0.03f, 0.12f);
    static const float F[8] = { 82.41f, 98.0f, 110.0f, 123.47f, 146.83f, 164.81f, 196.0f, 220.0f };
    static const uint8_t SEQ[32] = { 1, 1, 0, 1, 3, 0, 1, 2, 1, 1, 0, 1, 4, 0, 3, 2, 1, 1, 0, 1, 6, 5, 4, 3, 1, 0, 1, 0, 8, 7, 6, 5 };
    gu_tune_init(&B.tune, F, 8, KB_WAVE_SQUARE, 0.09f, 0.16f, SEQ, 32, 9);
    new_game();
    return true;
}

static void b_update(void *u) {
    (void)u;
    B.frame++;
    if (B.msg_t > 0) B.msg_t--;
    if (B.flash > 0) B.flash--;
    if (B.hurt > 0) B.hurt--;
    for (int i = 0; i < MAXFX; i++) if (B.f[i].on && --B.f[i].t <= 0) B.f[i].on = false;
    if (B.hitmark > 0) B.hitmark--;
    if (B.dead || B.won) {      /* A is also the trigger: wait a moment before it restarts */
        if (B.dead && B.eye > 0.12f) B.eye -= 0.01f;
        if (++B.end_t > 45 && kb_btnp(KB_BTN_A)) new_game();
        return;
    }
    if (kb_btnp(KB_BTN_START)) B.paused = !B.paused;
    if (kb_btnp(KB_BTN_C) && !B.paused) B.show_map = !B.show_map;
    if (B.paused || B.show_map) return;
    B.time++;
    if (B.time % 8 == 0) look_around();
    gu_tune_tick(&B.tune);
    if (B.cool > 0) B.cool--;
    bool run = kb_btn(KB_BTN_B);
    float sp = run ? 0.072f : 0.045f, ts = run ? 0.06f : 0.042f;
    if (kb_btn(KB_BTN_LEFT)) B.ang -= ts;
    if (kb_btn(KB_BTN_RIGHT)) B.ang += ts;
    float fx_ = kb_sinf(B.ang), fz = -kb_cosf(B.ang), mx = 0, mz = 0;
    if (kb_btn(KB_BTN_UP)) { mx += fx_; mz += fz; }
    if (kb_btn(KB_BTN_DOWN)) { mx -= fx_ * 0.7f; mz -= fz * 0.7f; }
    if (kb_btn(KB_BTN_L)) { mx += fz; mz -= fx_; }
    if (kb_btn(KB_BTN_R)) { mx -= fz; mz += fx_; }
    float ml = sqrtf(mx * mx + mz * mz);
    if (ml > 0.01f) {
        if (ml > 1.0f) { mx /= ml; mz /= ml; }
        move_body(&B.x, &B.z, mx * sp, mz * sp, PR);
        B.bob += run ? 0.22f : 0.15f;
        if ((int)(B.bob / (float)M_PI) != B.steps) { B.steps = (int)(B.bob / (float)M_PI); kb_audio_play(B.s_step, KB_BUS_SFX, 0.5f, 0, false); }
    }
    if (kb_btn(KB_BTN_A)) fire();
    update_doors();
    update_enemies();
    for (int i = 0; i < MAXI; i++) {
        item *it = &B.it[i];
        if (!it->on) continue;
        float dx = it->x - B.x, dz = it->z - B.z;
        if (dx * dx + dz * dz > 0.2f) continue;
        if (it->type == IT_HEALTH) { if (B.hp >= 100) continue; B.hp = B.hp + 25 > 100 ? 100 : B.hp + 25; say("Medkit +25"); }
        else if (it->type == IT_AMMO) { B.ammo += 15; say("Plasma cells +15"); }
        else { B.key = true; say("Got it! Now the security door, west"); }
        it->on = false;
        kb_audio_play(B.s_pick, KB_BUS_SFX, 1, 0, false);
    }
    if (cell((int)floorf(B.x), (int)floorf(B.z)) == 'X') {
        B.won = true; B.end_t = 0;
        B.new_best = B.best == 0 || B.time < B.best;
        if (B.new_best) { B.best = B.time; gu_record_set("bunker-9", B.best); }
        kb_audio_play(B.s_win, KB_BUS_MUSIC, 1, 0, false); }
}

static void draw_world(void) {
    float fx_ = kb_sinf(B.ang), fz = -kb_cosf(B.ang);
    float bob = B.dead ? 0.0f : kb_sinf(B.bob) * 0.018f;
    kb_vec3 eye = kb_v3(B.x, B.eye + bob, B.z);
    kb_mat4 view = kb_m4_look_at(eye, kb_v3(B.x + fx_, B.eye + bob, B.z + fz), kb_v3(B.dead ? 0.3f : 0.0f, 1, 0));
    kb_mat4 proj = kb_m4_perspective(62.0f * (float)M_PI / 180.0f, 240.0f / (float)VIEW_H, 0.04f, 30.0f);
    kb_clip(0, 0, 240, VIEW_H);
    kb_cls(0);
    kb3d_viewport(0, 0, 240, VIEW_H);
    kb3d_begin(&view, &proj);
    kb3d_light(kb_v3(0.5f, 0.75f, 0.3f), B.flash > 1 ? 0.98f : 0.62f, 0.38f);   /* muzzle flash lights the room */
    kb3d_fog(3.0f, 14.0f);
    kb_mat4 I = kb_m4_identity();
    kb3d_material m;
    m = kb3d_material_textured(B.t_metal); m.tex_steps = 4; kb3d_draw(B.w_metal, &I, &m);
    m = kb3d_material_textured(B.t_brick); m.tex_steps = 4; kb3d_draw(B.w_brick, &I, &m);
    m = kb3d_material_textured(B.t_tech); m.tex_steps = 4; kb3d_draw(B.w_tech, &I, &m);
    kb_mat4 ft = kb_m4_translate((float)MW * 0.5f, 0, (float)MH * 0.5f);
    m = kb3d_material_textured(B.t_floor); m.tex_steps = 4; kb3d_draw(B.floor, &ft, &m);
    kb_mat4 ct = kb_m4_translate((float)MW * 0.5f, 1.0f, (float)MH * 0.5f), cr = kb_m4_rotate_x((float)M_PI), cm = kb_m4_mul(&ct, &cr);
    m = kb3d_material_textured(B.t_ceil); m.tex_steps = 3; kb3d_draw(B.ceil, &cm, &m);
    /* doors and the teleporter */
    for (int z = 0; z < MH; z++)
        for (int x = 0; x < MW; x++) {
            char c = MAP[z][x];
            float wx = (float)x + 0.5f, wz = (float)z + 0.5f;
            if (c == 'D' || c == 'L') {
                if (B.door[z][x] >= 0.99f) continue;
                kb_mat4 t = kb_m4_translate(wx, 0.5f + B.door[z][x] * 0.98f, wz), s = kb_m4_scale(0.999f, 1.0f, 0.999f), tm = kb_m4_mul(&t, &s);
                m = kb3d_material_textured(c == 'L' ? B.t_lock : B.t_door); m.tex_steps = 4;
                kb3d_draw(B.cube, &tm, &m);
            } else if (c == 'X') {
                kb_mat4 t = kb_m4_translate(wx, 0.02f, wz), s = kb_m4_scale(0.96f, 0.04f, 0.96f), tm = kb_m4_mul(&t, &s);
                m = kb3d_material_textured(B.t_pad); m.unlit = true;
                kb3d_draw(B.cube, &tm, &m);
            }
        }
    {   /* spinning teleporter ring between the two pad cells */
        kb_mat4 t = kb_m4_translate(2.0f, 0.45f + 0.08f * kb_sinf((float)B.frame * 0.05f), 19.5f), r1 = kb_m4_rotate_y((float)B.frame * 0.04f), r2 = kb_m4_rotate_x(0.5f);
        kb_mat4 a = kb_m4_mul(&t, &r1), b = kb_m4_mul(&a, &r2);
        m = kb3d_material_ramp(2, 4);
        kb3d_draw(B.ring, &b, &m);
    }
    /* pickups: spinning 3D boxes */
    for (int i = 0; i < MAXI; i++) {
        item *it = &B.it[i];
        if (!it->on) continue;
        float spin = (float)B.frame * 0.05f + (float)i, h = 0.18f + 0.03f * kb_sinf((float)B.frame * 0.07f + (float)i);
        kb_mat4 t = kb_m4_translate(it->x, h, it->z), r = kb_m4_rotate_y(spin), s;
        if (it->type == IT_HEALTH) s = kb_m4_scale(0.26f, 0.26f, 0.26f);
        else if (it->type == IT_AMMO) s = kb_m4_scale(0.3f, 0.16f, 0.2f);
        else s = kb_m4_scale(0.3f, 0.2f, 0.03f);
        kb_mat4 a = kb_m4_mul(&t, &r), b = kb_m4_mul(&a, &s);
        m = kb3d_material_textured(it->type == IT_HEALTH ? B.t_med : it->type == IT_AMMO ? B.t_ammo : B.t_key);
        kb3d_draw(B.cube, &b, &m);
    }
    /* enemies, projectiles, impacts */
    for (int i = 0; i < MAXE; i++) {
        enemy *e = &B.e[i];
        if (!e->alive) continue;
        int f;
        if (e->dead) f = 4;
        else if (e->pain > 0) f = 3;
        else if (e->shoot > 0) f = 2;
        else f = (e->step / 12) & 1;
        float sz = e->type == EN_GRUNT ? 0.78f : 0.42f;
        if (e->dead && e->type == EN_DRONE) sz *= 1.0f + (float)e->dead * 0.03f;
        kb3d_billboard(kb_v3(e->x, e->y, e->z), sz, sz, true, B.spr, f * SPR, (int)e->type * SPR, SPR, SPR, 1.0f);
    }
    for (int k = 0; k < MAXP; k++)
        if (B.s[k].on) kb3d_billboard(kb_v3(B.s[k].x, B.s[k].y, B.s[k].z), 0.16f, 0.16f, false, B.spr, 0, SPR * 2, SPR, SPR, 1.0f);
    for (int i = 0; i < MAXFX; i++)
        if (B.f[i].on) kb3d_billboard(kb_v3(B.f[i].x, B.f[i].y, B.f[i].z), 0.22f, 0.22f, false, B.spr, (B.f[i].t > 7 ? 1 : 2) * SPR, SPR * 2, SPR, SPR, 1.0f);
    /* weapon */
    if (!B.dead) {
        int wb = (int)(kb_sinf(B.bob) * 4.0f), wy = (int)(fabsf(kb_cosf(B.bob)) * 3.0f);
        int kick = B.cool > 7 ? 6 : 0;
        int gx = 120 + wb, gy = VIEW_H - 46 + wy + kick;
        if (B.flash > 0) {
            kb_circfill(gx, gy - 6, 12 + B.flash * 2, 3);
            kb_circfill(gx, gy - 6, 7 + B.flash, 4);
        }
        kb_trifill(gx - 20, VIEW_H, gx - 9, gy, gx + 9, gy, 1);
        kb_trifill(gx + 20, VIEW_H, gx - 20, VIEW_H, gx + 9, gy, 1);
        kb_rectfill(gx - 8, gy - 4, 16, 12, 2);
        kb_rect(gx - 8, gy - 4, 16, 12, 0);
        kb_rectfill(gx - 3, gy - 8, 6, 6, 3);
        kb_hline(gx - 6, gx + 6, gy + 3, B.ammo > 0 ? 4 : 0);
        kb_rectfill(gx - 14, gy + 14, 28, 4, 2);
    }
    kb_pset(120, VIEW_H / 2, 4); kb_pset(117, VIEW_H / 2, 3); kb_pset(123, VIEW_H / 2, 3);
    if (B.hitmark > 0)          /* the shot landed */
        for (int i = 0; i < 4; i++) {
            int sx = i & 1 ? 1 : -1, sy = i & 2 ? 1 : -1;
            kb_line(120 + sx * 4, VIEW_H / 2 + sy * 4, 120 + sx * 7, VIEW_H / 2 + sy * 7, 4);
        }
    if (B.hurt > 0) {
        kb_fillp(kb_dither_pattern(B.hurt), KB_TRANSPARENT);
        kb_rectfill(0, 0, 240, 8, 4); kb_rectfill(0, VIEW_H - 8, 240, 8, 4);
        kb_rectfill(0, 0, 8, VIEW_H, 4); kb_rectfill(232, 0, 8, VIEW_H, 4);
        kb_fillp_reset();
    }
    kb_clip_reset();
}

static void draw_face(int x, int y) {
    kb_rectfill(x - 15, y - 15, 30, 30, 0);
    kb_circfill(x, y, 12, 2);
    kb_circ(x, y, 12, 1);
    int look = (B.frame / 90) % 3 - 1;
    if (B.hp <= 0) { kb_line(x - 7, y - 4, x - 3, y, 0); kb_line(x - 7, y, x - 3, y - 4, 0); kb_line(x + 3, y - 4, x + 7, y, 0); kb_line(x + 3, y, x + 7, y - 4, 0); return; }
    kb_rectfill(x - 9, y - 5, 18, 6, 0);
    kb_rectfill(x - 6 + look * 2, y - 4, 3, 4, B.hurt ? 4 : 3);
    kb_rectfill(x + 3 + look * 2, y - 4, 3, 4, B.hurt ? 4 : 3);
    if (B.hp > 60) kb_line(x - 4, y + 6, x + 4, y + 6, 4);
    else if (B.hp > 25) kb_hline(x - 4, x + 4, y + 6, 3);
    else kb_line(x - 4, y + 7, x + 4, y + 5, 4);
}

static void draw_hud(void) {
    int y = VIEW_H;
    kb_rectfill(0, y, 240, 240 - y, 1);
    kb_hline(0, 239, y, 3);
    char b[16];
    kb_text("HEALTH", 6, y + 4, 3);
    snprintf(b, sizeof b, "%d", B.hp);
    kb_text_scaled(b, 6, y + 14, B.hp > 25 ? 4 : (B.frame / 8) & 1 ? 4 : 2, 2);
    kb_text("AMMO", 62, y + 4, 3);
    snprintf(b, sizeof b, "%d", B.ammo);
    kb_text_scaled(b, 62, y + 14, B.ammo > 5 ? 4 : 2, 2);
    draw_face(120, y + 18);
    kb_text("KILLS", 150, y + 4, 3);
    snprintf(b, sizeof b, "%d/%d", B.kills, B.total);
    kb_text(b, 150, y + 16, 4);
    kb_rectfill(200, y + 6, 34, 24, 0);
    if (B.key) { kb_rectfill(206, y + 12, 22, 12, 4); kb_rectfill(208, y + 14, 18, 3, 1); kb_rectfill(209, y + 19, 5, 3, 2); }
    else kb_text("KEY", 208, y + 14, 2);
}

static void draw_map(void) {
    const int cs = 7, ox = 120 - MW * cs / 2, oy = 20;
    kb_rectfill(ox - 4, oy - 14, MW * cs + 8, MH * cs + 18, 0);
    kb_rect(ox - 4, oy - 14, MW * cs + 8, MH * cs + 18, 3);
    kb_text_centered(B.key ? "Take the keycard to door S" : "Find the keycard   C: back", 121, oy - 10, 4);
    for (int z = 0; z < MH; z++)
        for (int x = 0; x < MW; x++) {
            if (!B.seen[z][x]) continue;
            char c = MAP[z][x];
            int px = ox + x * cs, py = oy + z * cs;
            kb_rectfill(px, py, cs, cs, is_wall_c(c) ? 2 : 1);
            if (c == 'D') kb_rectfill(px + 2, py + 2, 3, 3, 3);
            if (c == 'L') { kb_rectfill(px, py, cs, cs, 4); kb_text("S", px + 1, py, 0); }
            if (c == 'X') kb_rect(px + 1, py + 1, cs - 2, cs - 2, 4);
        }
    for (int i = 0; i < MAXI; i++)       /* things seen and not taken */
        if (B.it[i].on && B.seen[(int)B.it[i].z][(int)B.it[i].x])
            kb_circfill(ox + (int)(B.it[i].x * cs), oy + (int)(B.it[i].z * cs), B.it[i].type == IT_KEY ? 2 : 1, B.it[i].type == IT_KEY ? 4 : 3);
    float mx = (float)ox + B.x * (float)cs, my = (float)oy + B.z * (float)cs, fx_ = kb_sinf(B.ang), fz = -kb_cosf(B.ang);
    kb_trifill((int)(mx + fx_ * 6), (int)(my + fz * 6), (int)(mx - fx_ * 3 - fz * 4), (int)(my - fz * 3 + fx_ * 4),
               (int)(mx - fx_ * 3 + fz * 4), (int)(my - fz * 3 - fx_ * 4), (B.frame / 12) & 1 ? 4 : 3);
}

static void b_draw(void *u) {
    (void)u;
    draw_world();
    draw_hud();
    if (B.msg_t > 0 && !B.dead && !B.won) {
        int w = kb_text_width(B.msg) + 10;
        kb_rectfill(120 - w / 2, 8, w, 13, 0);
        kb_text_centered(B.msg, 121, 11, 4);
    }
    if (B.show_map && !B.dead && !B.won) draw_map();
    if (B.paused) { kb_rectfill(80, 90, 80, 20, 0); kb_rect(80, 90, 80, 20, 4); kb_text_centered("PAUSED", 121, 97, 4); }
    if (B.dead || B.won) {
        kb_fillp(kb_dither_pattern(B.won ? 9 : 6), KB_TRANSPARENT);
        kb_rectfill(0, 0, 240, VIEW_H, 0);
        kb_fillp_reset();
        kb_rectfill(20, 62, 200, 76, 0);
        kb_rect(20, 62, 200, 76, 4);
        const char *t = B.won ? "BUNKER CLEARED" : "SYSTEM FAILURE";
        kb_text_scaled(t, 120 - kb_text_width_scaled(t, 2) / 2, 70, 4, 2);
        char b[40];
        int s = B.time / 60, bs = B.best / 60;
        snprintf(b, sizeof b, "Kills %d/%d   Time %d:%02d", B.kills, B.total, s / 60, s % 60);
        kb_text_centered(b, 121, 92, 3);
        if (B.new_best) snprintf(b, sizeof b, "NEW BEST TIME!");
        else if (B.best) snprintf(b, sizeof b, "Best time %d:%02d", bs / 60, bs % 60);
        else snprintf(b, sizeof b, "%s", B.key ? "The security door is in the west" : "The keycard is in the south-east");
        kb_text_centered(b, 121, 106, B.new_best ? 4 : 3);
        kb_text_centered("A: RESTART", 121, 122, B.end_t > 45 ? 4 : 2);
    }
}

static void b_shutdown(void *u) {
    (void)u;
    kb_surface *s[] = { B.t_metal, B.t_brick, B.t_tech, B.t_floor, B.t_ceil, B.t_door, B.t_lock, B.t_med, B.t_ammo, B.t_key, B.t_pad, B.spr };
    for (size_t i = 0; i < sizeof s / sizeof s[0]; i++) kb_surface_destroy(s[i]);
    B.t_metal = B.t_brick = B.t_tech = B.t_floor = B.t_ceil = B.t_door = B.t_lock = B.t_med = B.t_ammo = B.t_key = B.t_pad = B.spr = NULL;
    kb3d_mesh *ms[] = { B.w_metal, B.w_brick, B.w_tech, B.floor, B.ceil, B.cube, B.ring };
    for (size_t i = 0; i < sizeof ms / sizeof ms[0]; i++) kb3d_mesh_free(ms[i]);
    B.w_metal = B.w_brick = B.w_tech = B.floor = B.ceil = B.cube = B.ring = NULL;
    kb_sound *snd[] = { B.s_fire, B.s_empty, B.s_ehit, B.s_edie, B.s_eshot, B.s_hurt, B.s_pick, B.s_door, B.s_denied, B.s_die, B.s_win, B.s_step };
    for (size_t i = 0; i < sizeof snd / sizeof snd[0]; i++) kb_sound_free(snd[i]);
    B.s_fire = B.s_empty = B.s_ehit = B.s_edie = B.s_eshot = B.s_hurt = B.s_pick = B.s_door = B.s_denied = B.s_die = B.s_win = B.s_step = NULL;
    gu_tune_free(&B.tune);
}

kb_app os_app_bunker9(void) { kb_app a = { "Bunker 9", NULL, b_init, b_update, b_draw, b_shutdown }; return a; }

/* test hooks */
void bunker_debug(float *x, float *z, float *ang, int *hp, int *ammo, int *kills, bool *won, bool *dead) {
    if (x) *x = B.x;
    if (z) *z = B.z;
    if (ang) *ang = B.ang;
    if (hp) *hp = B.hp;
    if (ammo) *ammo = B.ammo;
    if (kills) *kills = B.kills;
    if (won) *won = B.won;
    if (dead) *dead = B.dead;
}
void bunker_debug_set(float x, float z, float ang, bool key) { B.x = x; B.z = z; B.ang = ang; B.key = key; }
void bunker_debug_god(void) { B.god = true; }
void bunker_debug_kill(void) { B.god = false; hurt_player(1000); }
bool bunker_debug_fits(float x, float z) { return fits(x, z, PR); }

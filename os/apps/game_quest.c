/* Mochi Quest — an original top-down action adventure for Kirabako.
 * Find the key, open the mountain gate and bring back the Moon Bell from the cave.
 * Six overworld screens with sliding transitions, a cave (with its own palette), sword combat,
 * slimes and bats, cuttable bushes, pickups, chests, hearts. Ten stars make a new heart; after a nap Mochi starts again
 * from the meadow with the key and the opened gate kept. D-pad move, A sword, C map, START pause. */
#include "demos.h"
#include "kirabako/kb_math.h"
#include "game_util.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define TW 15
#define TH 13
#define TS 16
#define HUD 32
#define NSCR 7          /* 6 overworld (3×2) + cave */
#define CAVE 6
#define MAXE 8

/* . grass  , flowers  T tree  # rock  ~ water  = bridge  : path  b bush  C cave mouth  G locked gate
 * K key chest  B bell chest  X cave exit  s slime  v bat  P start                                     */
static const char *const MAPS[NSCR][TH] = {
    { /* 0: NW forest */
      "TTTTTTTTTTTTTTT", "T..b...T....b.T", "T.T..,....T...T", "T....TT.....,.T", "T.s......b....T",
      "T......T.......", "T..b.........s.", "T....,...T.....", "T.TT.....b....T", "T.....s.......T",
      "T..b..........T", "T...T.......,.T", "TTTTTT...TTTTTT" },
    { /* 1: N lake */
      "TTTTTTTTTTTTTTT", "T.....,.......T", "T..~~~~~~~~~..T", "T.~~~~~~~~~~~.T", "T.~~~~===~~~~.T",
      "....~~~:~~~....", "......s:.......", "...,...:...s...", "T.....:::.....T", "T.b...:::....bT",
      "T.....:::.....T", "T,....:::....,T", "TTTTTT...TTTTTT" },
    { /* 2: NE mountain, gate to the cave */
      "###############", "######.C.######", "#####.....#####", "####...s...####", "#######G#######",
      ".......:.....,#", "...s...:......#", ".......:...b..#", "#..b...:....s.#", "#......:......#",
      "#.,......b....#", "#.....,......,#", "###############" },
    { /* 3: SW start */
      "TTTTTT...TTTTTT", "T.....,:.....,T", "T..,...:.T....T", "T....b.:..,...T", "T.T....:......T",
      "T......::::::..", "T....P.:.......", "T..............", "T..,..b.......T", "T.T.......,...T",
      "T......T......T", "T.,.....,.....T", "TTTTTTTTTTTTTTT" },
    { /* 4: S crossroads */
      "TTTTTT...TTTTTT", "T.....:::.....T", "T..s..:::..b..T", "T.....:::.....T", "T~~...:::...,.T",
      "::::::::::::::.", ":::::::::::::::", ".......s.......", "T~~~.......b..T", "T~~~~...,.....T",
      "T~~~~~..s.....T", "T.............T", "TTTTTTTTTTTTTTT" },
    { /* 5: SE rocks, key chest */
      "###############", "#.....,.......#", "#..b.....b....#", "#....s...###..#", "#........#K#..#",
      "..............#", "...............", "......s....s..#", "#..b..........#", "#.........b...#",
      "#..,......s...#", "#.....,....b..#", "###############" },
    { /* 6: cave */
      "###############", "#.....#B#.....#", "#.............#", "#..v.......v..#", "#....#...#....#",
      "#.............#", "#......v......#", "#..#.......#..#", "#.............#", "#....v...v....#",
      "#.............#", "#......X......#", "###############" },
};

typedef enum { E_SLIME = 0, E_BAT } etype;
#define MAX_HEARTS 8
#define STARS_PER_HEART 10
typedef struct puff { float x, y; int t; kb_color c; } puff;
typedef struct enemy { etype type; float x, y, vx, vy; int hp, timer, hurt; bool alive; } enemy;

static struct {
    char map[NSCR][TH][TW + 1];
    int scr;
    float px, py;
    int dir;            /* 0 down 1 up 2 left 3 right */
    int hp, max_hp, gems, attack, invul, walk;
    int time, best, end_t, shake;       /* frames played, best time, frames since the end */
    int press[4], presses;              /* when each direction was last pressed: the newest one held wins */
    bool new_best;
    puff puffs[8];
    bool key, bell, won, dead, paused, show_map;
    enemy e[MAXE];
    int slide, slide_from, slide_dx, slide_dy;
    int frame;
    char msg[48];
    int msg_t;
    kb_surface *tiles[16];
    gu_rng rng;
    kb_sound *s_sword, *s_hit, *s_hurt, *s_get, *s_chest, *s_cut, *s_win;
    gu_tune tune;
    kb_palette pal_out, pal_cave;
    bool visited[NSCR];
} Q;

enum { T_GRASS, T_FLOWER, T_TREE, T_ROCK, T_WATER, T_WATER2, T_BRIDGE, T_PATH, T_BUSH, T_CAVE, T_GATE, T_CHEST, T_CHEST_OPEN, T_EXIT, T_CFLOOR, T_COUNT };

static bool solid_char(char c) { return c == 'T' || c == '#' || c == '~' || c == 'b' || c == 'G' || c == 'K' || c == 'B' || c == 'k'; }

static char tile_at(int scr, int tx, int ty) {
    if (tx < 0 || ty < 0 || tx >= TW || ty >= TH) return '.';
    return Q.map[scr][ty][tx];
}

static bool blocked(float x, float y) {   /* 12×12 box centred at x,y */
    for (int i = 0; i < 4; i++) {
        float cx = x + ((i & 1) ? 5.5f : -5.5f), cy = y + ((i & 2) ? 5.5f : -2.0f);
        int tx = (int)floorf(cx / TS), ty = (int)floorf(cy / TS);
        if (tx < 0 || ty < 0 || tx >= TW || ty >= TH) continue;   /* edges handled as transitions */
        if (solid_char(Q.map[Q.scr][ty][tx])) return true;
    }
    return false;
}

static void say(const char *m) { snprintf(Q.msg, sizeof Q.msg, "%s", m); Q.msg_t = 150; }

static void add_puff(float x, float y, kb_color c) {
    int k = 0;
    for (int i = 0; i < 8; i++) if (Q.puffs[i].t < Q.puffs[k].t) k = i;
    Q.puffs[k] = (puff){ x, y, 16, c };
}

/* every tenth star turns into a heart */
static void get_star(void) {
    Q.gems++;
    if (Q.gems % STARS_PER_HEART == 0) {
        if (Q.max_hp < MAX_HEARTS) { Q.max_hp++; say("Ten stars: a new heart!"); }
        else say("Ten stars: all better!");
        Q.hp = Q.max_hp;
        kb_audio_play(Q.s_chest, KB_BUS_SFX, 1, 0, false);
    }
}

/* ------------------------------------------------------------------ tiles */
static kb_surface *mk(void) { return gu_canvas_begin(TS, TS); }

static void build_tiles(void) {
    gu_rng r = { 77 };
    kb_surface *s;
    s = mk(); kb_cls(3); for (int i = 0; i < 6; i++) { int px_ = gu_range(&r, 1, 14), py_ = gu_range(&r, 1, 14); kb_pset(px_, py_, 1); } gu_canvas_end(); Q.tiles[T_GRASS] = s;
    s = mk(); kb_cls(3); for (int i = 0; i < 3; i++) { int x = gu_range(&r, 3, 12), y = gu_range(&r, 3, 12); kb_pset(x, y, 4); kb_pset(x - 1, y, 2); kb_pset(x + 1, y, 2); kb_pset(x, y - 1, 2); kb_pset(x, y + 1, 2); } gu_canvas_end(); Q.tiles[T_FLOWER] = s;
    s = mk(); kb_cls(3); kb_rectfill(6, 10, 4, 6, 0); kb_circfill(8, 7, 7, 1); kb_circ(8, 7, 7, 0); kb_circfill(6, 5, 2, 3); kb_pset(10, 9, 0); gu_canvas_end(); Q.tiles[T_TREE] = s;
    s = mk(); kb_cls(1); kb_rectfill(1, 1, 14, 14, 0); kb_hline(2, 9, 2, 2); kb_vline(2, 2, 7, 2); kb_line(8, 9, 13, 12, 1); kb_line(5, 12, 7, 10, 1); gu_canvas_end(); Q.tiles[T_ROCK] = s;
    for (int k = 0; k < 2; k++) {
        s = mk(); kb_cls(2);
        for (int y = 3; y < 16; y += 6) { int o = k * 4; kb_hline(o + 1, o + 4, y, 4); kb_hline(o + 9, o + 12, y + 3, 3); }
        gu_canvas_end(); Q.tiles[T_WATER + k] = s;
    }
    s = mk(); kb_cls(2); kb_rectfill(0, 1, 16, 14, 4); for (int x = 3; x < 16; x += 4) kb_vline(x, 1, 14, 3); kb_hline(0, 15, 1, 1); kb_hline(0, 15, 14, 1); gu_canvas_end(); Q.tiles[T_BRIDGE] = s;
    s = mk(); kb_cls(4); for (int i = 0; i < 5; i++) { int px_ = gu_range(&r, 1, 14), py_ = gu_range(&r, 1, 14); kb_pset(px_, py_, 3); } gu_canvas_end(); Q.tiles[T_PATH] = s;
    s = mk(); kb_cls(3); kb_circfill(8, 9, 6, 1); kb_circ(8, 9, 6, 0); kb_pset(6, 7, 3); kb_pset(7, 6, 3); kb_pset(10, 11, 2); kb_pset(5, 10, 2); gu_canvas_end(); Q.tiles[T_BUSH] = s;
    s = mk(); kb_cls(0); kb_rectfill(0, 0, 16, 16, 1); kb_rectfill(1, 1, 14, 14, 0); kb_circfill(8, 10, 6, 0); kb_rectfill(2, 10, 12, 6, 0); kb_circ(8, 10, 6, 2); gu_canvas_end(); Q.tiles[T_CAVE] = s;
    s = mk(); kb_cls(0); kb_rectfill(0, 2, 16, 12, 1); for (int x = 2; x < 16; x += 4) kb_rectfill(x, 0, 2, 16, 0); kb_rectfill(6, 6, 4, 4, 4); kb_pset(8, 8, 0); gu_canvas_end(); Q.tiles[T_GATE] = s;
    s = mk(); kb_cls(3); kb_rectfill(2, 5, 12, 9, 1); kb_rect(2, 5, 12, 9, 0); kb_hline(2, 13, 8, 4); kb_rectfill(7, 7, 2, 3, 4); gu_canvas_end(); Q.tiles[T_CHEST] = s;
    s = mk(); kb_cls(3); kb_rectfill(2, 8, 12, 6, 1); kb_rect(2, 8, 12, 6, 0); kb_rectfill(3, 3, 10, 4, 0); kb_rect(2, 2, 12, 6, 1); gu_canvas_end(); Q.tiles[T_CHEST_OPEN] = s;
    s = mk(); kb_cls(1); for (int i = 0; i < 4; i++) kb_rectfill(2 + i * 2, 3 + i * 3, 12 - i * 4, 3, (kb_color)(4 - i)); gu_canvas_end(); Q.tiles[T_EXIT] = s;
    s = mk(); kb_cls(1); for (int i = 0; i < 4; i++) { int px_ = gu_range(&r, 1, 14), py_ = gu_range(&r, 1, 14); kb_pset(px_, py_, 0); } kb_pset(3, 12, 2); gu_canvas_end(); Q.tiles[T_CFLOOR] = s;
}

static kb_surface *tile_surface(char c, int scr) {
    bool cave = scr == CAVE;
    switch (c) {
    case 'T': return Q.tiles[T_TREE];
    case '#': return Q.tiles[T_ROCK];
    case '~': return Q.tiles[((Q.frame / 30) & 1) ? T_WATER2 : T_WATER];
    case '=': return Q.tiles[T_BRIDGE];
    case ':': return Q.tiles[T_PATH];
    case 'b': return Q.tiles[T_BUSH];
    case 'C': return Q.tiles[T_CAVE];
    case 'G': return Q.tiles[T_GATE];
    case 'K': case 'B': return Q.tiles[T_CHEST];
    case 'k': return Q.tiles[T_CHEST_OPEN];
    case 'X': return Q.tiles[T_EXIT];
    case ',': return cave ? Q.tiles[T_CFLOOR] : Q.tiles[T_FLOWER];
    default:  return cave ? Q.tiles[T_CFLOOR] : Q.tiles[T_GRASS];
    }
}

static void draw_screen(int scr, int ox, int oy) {
    for (int y = 0; y < TH; y++)
        for (int x = 0; x < TW; x++) kb_blit(tile_surface(Q.map[scr][y][x], scr), 0, 0, TS, TS, ox + x * TS, oy + y * TS, 0);
}

/* ----------------------------------------------------------------- enemies */
static void spawn_enemies(void) {
    memset(Q.e, 0, sizeof Q.e);
    int n = 0;
    for (int y = 0; y < TH; y++)
        for (int x = 0; x < TW; x++) {
            char c = MAPS[Q.scr][y][x];
            if ((c == 's' || c == 'v') && n < MAXE) {
                enemy *e = &Q.e[n++];
                e->type = c == 's' ? E_SLIME : E_BAT;
                e->x = (float)(x * TS + 8); e->y = (float)(y * TS + 8);
                e->hp = e->type == E_SLIME ? 2 : 1;
                e->alive = true;
                e->timer = gu_range(&Q.rng, 0, 60);
            }
        }
}

static void enter_screen(int scr) {
    Q.scr = scr;
    Q.visited[scr] = true;
    kb_palette_set(scr == CAVE ? &Q.pal_cave : &Q.pal_out);   /* palette replacement on the fly */
    spawn_enemies();
}

static void hurt_player(int dmg, float fromx, float fromy) {
    if (Q.invul > 0 || Q.won || Q.dead) return;
    Q.hp -= dmg;
    Q.invul = 60;
    Q.shake = 10;
    kb_audio_play(Q.s_hurt, KB_BUS_SFX, 1, 0, false);
    float dx = Q.px - fromx, dy = Q.py - fromy, l = sqrtf(dx * dx + dy * dy);
    if (l > 0.1f) for (int k = 0; k < 10; k++) { float nx = Q.px + dx / l * 1.6f, ny = Q.py + dy / l * 1.6f; if (!blocked(nx, ny)) { Q.px = nx; Q.py = ny; } }
    if (Q.hp <= 0) { Q.hp = 0; Q.dead = true; Q.end_t = 0; }
}

static void update_enemies(void) {
    for (int i = 0; i < MAXE; i++) {
        enemy *e = &Q.e[i];
        if (!e->alive) continue;
        if (e->hurt > 0) e->hurt--;
        e->timer++;
        float dx = Q.px - e->x, dy = Q.py - e->y, d = sqrtf(dx * dx + dy * dy) + 0.001f;
        if (e->type == E_SLIME) {
            if (e->timer % 50 == 0) {   /* hop */
                if (d < 90) { e->vx = dx / d * 1.1f; e->vy = dy / d * 1.1f; }
                else { e->vx = (gu_frand(&Q.rng) - 0.5f) * 1.6f; e->vy = (gu_frand(&Q.rng) - 0.5f) * 1.6f; }
            }
            if (e->timer % 50 > 20) { e->vx *= 0.8f; e->vy *= 0.8f; }
        } else {
            float wob = kb_sinf((float)e->timer * 0.15f + (float)i);
            e->vx = dx / d * 0.9f + wob * 0.8f; e->vy = dy / d * 0.9f - wob * 0.5f;
            if (d > 110) { e->vx *= 0.3f; e->vy *= 0.3f; }
        }
        float nx = e->x + e->vx, ny = e->y + e->vy;
        int tx = (int)(nx / TS), ty = (int)(ny / TS);
        bool hit_wall = nx < 8 || ny < 8 || nx > TW * TS - 8 || ny > TH * TS - 8 || (e->type == E_SLIME && solid_char(tile_at(Q.scr, tx, ty)));
        if (!hit_wall) { e->x = nx; e->y = ny; } else { e->vx = -e->vx; e->vy = -e->vy; }
        if (fabsf(dx) < 11 && fabsf(dy) < 11) hurt_player(1, e->x, e->y);
    }
}

/* ---------------------------------------------------------------- player */
static void sword_box(float *x0, float *y0, float *x1, float *y1) {
    static const float OX[4] = { 0, 0, -13, 13 }, OY[4] = { 13, -13, 0, 0 };
    float cx = Q.px + OX[Q.dir], cy = Q.py + OY[Q.dir];
    *x0 = cx - 8; *y0 = cy - 8; *x1 = cx + 8; *y1 = cy + 8;
}

static void sword_hits(void) {
    float x0, y0, x1, y1;
    sword_box(&x0, &y0, &x1, &y1);
    for (int i = 0; i < MAXE; i++) {
        enemy *e = &Q.e[i];
        if (!e->alive || e->hurt) continue;
        if (e->x + 6 > x0 && e->x - 6 < x1 && e->y + 6 > y0 && e->y - 6 < y1) {
            e->hp--; e->hurt = 15;
            kb_audio_play(Q.s_hit, KB_BUS_SFX, 1, 0, false);
            float dx = e->x - Q.px, dy = e->y - Q.py, l = sqrtf(dx * dx + dy * dy) + 0.01f;
            e->x += dx / l * 10; e->y += dy / l * 10;
            if (e->hp <= 0) {
                e->alive = false;
                add_puff(e->x, e->y, 4);
                if (gu_range(&Q.rng, 0, 2) == 0) { get_star(); kb_audio_play(Q.s_get, KB_BUS_SFX, 0.7f, 0, false); }
            }
        }
    }
    /* cut bushes */
    for (int ty = (int)(y0 / TS); ty <= (int)(y1 / TS); ty++)
        for (int tx = (int)(x0 / TS); tx <= (int)(x1 / TS); tx++)
            if (tile_at(Q.scr, tx, ty) == 'b') {
                Q.map[Q.scr][ty][tx] = '.';
                kb_audio_play(Q.s_cut, KB_BUS_SFX, 1, 0, false);
                add_puff((float)(tx * TS + 8), (float)(ty * TS + 8), 1);
                int roll = gu_range(&Q.rng, 0, 9);
                if (roll < 3) { get_star(); kb_audio_play(Q.s_get, KB_BUS_SFX, 0.7f, 0, false); }
                else if (roll == 3 && Q.hp < Q.max_hp) { Q.hp++; }
            }
}

static void interact(void) {
    /* tile in front of the player */
    static const int DX[4] = { 0, 0, -1, 1 }, DY[4] = { 1, -1, 0, 0 };
    int tx = (int)(Q.px / TS) + DX[Q.dir], ty = (int)((Q.py + 2) / TS) + DY[Q.dir];
    char c = tile_at(Q.scr, tx, ty);
    if (c == 'K') {
        Q.map[Q.scr][ty][tx] = 'k'; Q.key = true;
        kb_audio_play(Q.s_chest, KB_BUS_SFX, 1, 0, false);
        say("The MOUNTAIN KEY! Go north");
    } else if (c == 'B') {
        Q.map[Q.scr][ty][tx] = 'k'; Q.bell = true; Q.won = true; Q.end_t = 0;
        Q.new_best = Q.best == 0 || Q.time < Q.best;
        if (Q.new_best) { Q.best = Q.time; gu_record_set("mochi-quest", Q.best); }
        kb_audio_play(Q.s_win, KB_BUS_MUSIC, 1, 0, false);
    } else if (c == 'G') {
        if (Q.key) { Q.map[Q.scr][ty][tx] = ':'; kb_audio_play(Q.s_chest, KB_BUS_SFX, 1, 0, false); say("The gate creaks open."); }
        else say("Locked. The key is south of here");
    }
}

static void new_game(void) {
    for (int s = 0; s < NSCR; s++)
        for (int y = 0; y < TH; y++) {
            memcpy(Q.map[s][y], MAPS[s][y], TW);
            Q.map[s][y][TW] = '\0';
            for (int x = 0; x < TW; x++) {
                char c = Q.map[s][y][x];
                if (c == 's' || c == 'v' || c == 'P') Q.map[s][y][x] = '.';
                if (c == 'P') { Q.px = (float)(x * TS + 8); Q.py = (float)(y * TS + 8); }
            }
        }
    memset(Q.visited, 0, sizeof Q.visited);
    Q.dir = 0; Q.max_hp = 5; Q.hp = 5; Q.gems = 0; Q.key = Q.bell = Q.won = Q.dead = Q.paused = Q.show_map = false;
    Q.slide = 0; Q.invul = 0; Q.attack = 0; Q.time = 0; Q.new_best = false; Q.shake = 0;
    memset(Q.puffs, 0, sizeof Q.puffs);
    enter_screen(3);
    say("Find the Moon Bell! A: sword");
}

/* after a nap: back in the meadow with everything found so far */
static void wake_up(void) {
    Q.dead = false; Q.hp = Q.max_hp; Q.dir = 0; Q.invul = 60; Q.attack = 0; Q.slide = 0;
    Q.px = 7 * TS + 8; Q.py = 6 * TS + 8;
    memset(Q.puffs, 0, sizeof Q.puffs);
    enter_screen(3);
    say(Q.key ? "Up again! You still have the key" : "Up again! Look for a key in the east");
}

static bool q_init(void *u) {
    (void)u;
    for (int s = 0; s < NSCR; s++)
        for (int y = 0; y < TH; y++)
            if ((int)strlen(MAPS[s][y]) != TW) { kb_log(KB_LOG_ERROR, "Mochi Quest: map %d row %d has %d columns", s, y, (int)strlen(MAPS[s][y])); return false; }
    Q.pal_out = kb_palette_make("Meadow", 0x1A1C2C, 0x2F7A3B, 0x4FA4D8, 0x9BDB6B, 0xF4F1DE);
    Q.pal_cave = kb_palette_make("Cave", 0x0F0A1A, 0x3B2A4D, 0x6B4F8C, 0xB89AD9, 0xF2E6FF);
    Q.rng.s = gu_seed("mochi-quest", 0x51A7E);
    Q.best = gu_record_get("mochi-quest");
    build_tiles();
    for (int i = 0; i < T_COUNT; i++) if (!Q.tiles[i]) return false;
    Q.s_sword = kb_sound_sweep(KB_WAVE_NOISE, 3000, 800, 0.08f, 0.3f);
    Q.s_hit = kb_sound_sweep(KB_WAVE_SQUARE, 600, 200, 0.08f, 0.4f);
    Q.s_hurt = kb_sound_sweep(KB_WAVE_SQUARE, 300, 90, 0.2f, 0.45f);
    Q.s_get = kb_sound_sweep(KB_WAVE_TRIANGLE, 880, 1760, 0.1f, 0.4f);
    Q.s_chest = kb_sound_sweep(KB_WAVE_TRIANGLE, 523, 1046, 0.35f, 0.45f);
    Q.s_cut = kb_sound_tone(KB_WAVE_NOISE, 2000, 0.06f, 0.25f);
    Q.s_win = kb_sound_sweep(KB_WAVE_TRIANGLE, 392, 1568, 1.2f, 0.5f);
    static const float F[7] = { 261.63f, 293.66f, 329.63f, 392.0f, 440.0f, 523.25f, 587.33f };
    static const uint8_t SEQ[32] = { 1, 3, 5, 0, 4, 3, 1, 0, 2, 4, 6, 0, 5, 4, 2, 0, 1, 3, 5, 6, 7, 0, 6, 5, 4, 0, 3, 2, 1, 0, 0, 0 };
    gu_tune_init(&Q.tune, F, 7, KB_WAVE_TRIANGLE, 0.18f, 0.25f, SEQ, 32, 14);
    new_game();
    return true;
}

/* walking against the corner of a tree or a gate post: ease round it when the way is open a few pixels aside */
static void slip(float mx, float my) {
    for (int k = 1; k <= 7; k++)
        for (int side = -1; side <= 1; side += 2) {
            float ox = my != 0 ? (float)(side * k) : 0, oy = mx != 0 ? (float)(side * k) : 0;
            if (blocked(Q.px + ox + mx, Q.py + oy + my) || blocked(Q.px + ox, Q.py + oy)) continue;
            float s = (float)side;
            if (my != 0 && !blocked(Q.px + s, Q.py)) Q.px += s;
            if (mx != 0 && !blocked(Q.px, Q.py + s)) Q.py += s;
            return;
        }
}

static void q_update(void *u) {
    (void)u;
    Q.frame++;
    if (Q.msg_t > 0) Q.msg_t--;
    if (Q.won || Q.dead) {      /* A is also the sword: wait a moment before it goes on */
        if (++Q.end_t > 40 && kb_btnp(KB_BTN_A)) { if (Q.won) new_game(); else wake_up(); }
        return;
    }
    static const kb_button DIRS[4] = { KB_BTN_DOWN, KB_BTN_UP, KB_BTN_LEFT, KB_BTN_RIGHT };
    for (int i = 0; i < 4; i++) if (kb_btnp(DIRS[i])) Q.press[i] = ++Q.presses;
    if (kb_btnp(KB_BTN_START)) Q.paused = !Q.paused;
    if (kb_btnp(KB_BTN_C)) Q.show_map = !Q.show_map;
    if (Q.paused || Q.show_map) return;
    gu_tune_tick(&Q.tune);
    Q.time++;
    if (Q.shake > 0) Q.shake--;
    for (int i = 0; i < 8; i++) if (Q.puffs[i].t > 0) Q.puffs[i].t--;
    if (Q.slide > 0) { if (--Q.slide == 0) enter_screen(Q.scr); return; }
    if (Q.invul > 0) Q.invul--;
    /* movement (4-way, last pressed axis wins) */
    float sp = 1.4f, mx = 0, my = 0;
    int go = -1;
    for (int i = 0; i < 4; i++) if (kb_btn(DIRS[i]) && (go < 0 || Q.press[i] > Q.press[go])) go = i;
    if (go >= 0) {
        static const float GX[4] = { 0, 0, -1, 1 }, GY[4] = { 1, -1, 0, 0 };
        Q.dir = go; mx = GX[go] * sp; my = GY[go] * sp;
    }
    if (Q.attack > 0) { Q.attack--; mx = my = 0; if (Q.attack > 6) sword_hits(); }
    if (mx || my) Q.walk++;
    if (mx && !blocked(Q.px + mx, Q.py)) Q.px += mx;
    else if (mx) slip(mx, 0);
    if (my && !blocked(Q.px, Q.py + my)) Q.py += my;
    else if (my) slip(0, my);
    if (kb_btnp(KB_BTN_A) && Q.attack == 0) { Q.attack = 14; kb_audio_play(Q.s_sword, KB_BUS_SFX, 1, 0, false); interact(); }
    /* special tiles under the player */
    char under = tile_at(Q.scr, (int)(Q.px / TS), (int)(Q.py / TS));
    if (under == 'C') { Q.px = 7 * TS + 8; Q.py = 10 * TS + 8; Q.dir = 1; enter_screen(CAVE); say("A dark cave... bats!"); return; }
    if (under == 'X') { Q.px = 7 * TS + 8; Q.py = 2 * TS + 8; Q.dir = 0; enter_screen(2); return; }
    /* screen edges → slide to the neighbour (overworld is 3×2) */
    if (Q.scr != CAVE) {
        int sx = Q.scr % 3, sy = Q.scr / 3, nsx = sx, nsy = sy;
        if (Q.px <= 7 && mx < 0) nsx--;
        else if (Q.px >= TW * TS - 7 && mx > 0) nsx++;
        else if (Q.py <= 7 && my < 0) nsy--;
        else if (Q.py >= TH * TS - 7 && my > 0) nsy++;
        if ((nsx != sx || nsy != sy) && nsx >= 0 && nsx < 3 && nsy >= 0 && nsy < 2) {
            Q.slide_from = Q.scr; Q.slide_dx = nsx - sx; Q.slide_dy = nsy - sy;
            Q.scr = nsy * 3 + nsx;
            if (Q.slide_dx) Q.px = Q.slide_dx > 0 ? 10.0f : (float)(TW * TS - 10);
            if (Q.slide_dy) Q.py = Q.slide_dy > 0 ? 10.0f : (float)(TH * TS - 10);
            Q.slide = 24;
            memset(Q.e, 0, sizeof Q.e);
        }
        if (Q.px < 6) Q.px = 6;
        if (Q.px > TW * TS - 6) Q.px = TW * TS - 6;
        if (Q.py < 6) Q.py = 6;
        if (Q.py > TH * TS - 6) Q.py = TH * TS - 6;
    }
    update_enemies();
}

static void draw_mochi(int x, int y) {
    if (Q.invul > 0 && (Q.invul / 4) % 2) return;
    int bob = ((Q.walk / 8) & 1);
    y -= bob;
    kb_circfill(x, y + 1, 7, 4);
    kb_circ(x, y + 1, 7, 0);
    int ex = Q.dir == 2 ? -2 : Q.dir == 3 ? 2 : 0, ey = Q.dir == 1 ? -2 : 1;
    if (Q.dir != 1) { kb_pset(x - 3 + ex, y + ey, 0); kb_pset(x + 3 + ex, y + ey, 0); kb_pset(x - 4 + ex, y + ey + 2, 2); kb_pset(x + 4 + ex, y + ey + 2, 2); }
    kb_trifill(x - 1, y - 6, x + 5, y - 10, x + 3, y - 5, 1);   /* leaf hat */
    kb_pset(x, y - 7, 1);
    if (Q.attack > 0) {   /* sword */
        static const int SX[4] = { 0, 0, -1, 1 }, SY[4] = { 1, -1, 0, 0 };
        int len = Q.attack > 6 ? 12 : 7;
        int x0 = x + SX[Q.dir] * 6, y0 = y + SY[Q.dir] * 6;
        kb_line(x0, y0, x0 + SX[Q.dir] * len, y0 + SY[Q.dir] * len, 4);
        kb_line(x0 + SY[Q.dir], y0 + SX[Q.dir], x0 + SX[Q.dir] * len + SY[Q.dir], y0 + SY[Q.dir] * len + SX[Q.dir], 0);
        kb_rectfill(x0 - 2, y0 - 2, 4, 4, 1);
    }
}

static void draw_enemy(const enemy *e, int ox, int oy) {
    int x = (int)e->x + ox, y = (int)e->y + oy;
    if (e->hurt && (e->hurt / 2) % 2) return;
    if (e->type == E_SLIME) {
        int sq = (e->timer % 50) < 8 ? 2 : 0;
        kb_circfill(x, y + 2, 6 + sq / 2, 2);
        kb_rectfill(x - 6 - sq / 2, y + 2, 13 + sq, 5, 2);
        kb_hline(x - 6, x + 6, y + 7, 0);
        kb_pset(x - 2, y + 1, 0); kb_pset(x + 2, y + 1, 0); kb_pset(x - 3, y - 2, 4);
    } else {
        int f = (e->timer / 6) & 1;
        kb_circfill(x, y, 3, 0);
        kb_trifill(x - 3, y, x - 10, y - (f ? 5 : -2), x - 6, y + 2, 0);
        kb_trifill(x + 3, y, x + 10, y - (f ? 5 : -2), x + 6, y + 2, 0);
        kb_pset(x - 1, y - 1, 4); kb_pset(x + 1, y - 1, 4);
    }
}

static void draw_hud(void) {
    kb_rectfill(0, 0, 240, HUD, 0);
    kb_hline(0, 239, HUD - 1, 2);
    gu_hearts(6, 6, Q.hp, Q.max_hp, 4, 1);
    char b[32];
    snprintf(b, sizeof b, "\x84 %d", Q.gems);
    kb_text(b, 6, 18, 3);
    kb_text(Q.key ? "KEY" : "---", 60, 18, Q.key ? 4 : 1);
    kb_text_scaled("MOCHI QUEST", 236 - kb_text_width_scaled("MOCHI QUEST", 1), 6, 3, 1);
    kb_text(Q.scr == CAVE ? "MOON CAVE" : "MEADOWLANDS", 236 - kb_text_width(Q.scr == CAVE ? "MOON CAVE" : "MEADOWLANDS"), 18, 2);
}

static void q_draw(void *u) {
    (void)u;
    kb_cls(0);
    kb_clip(0, HUD, 240, 240 - HUD);
    if (Q.slide > 0) {
        float t = 1.0f - (float)Q.slide / 24.0f;
        int ox = (int)(-Q.slide_dx * t * TW * TS), oy = (int)(-Q.slide_dy * t * TH * TS);
        draw_screen(Q.slide_from, ox, HUD + oy);
        draw_screen(Q.scr, ox + Q.slide_dx * TW * TS, HUD + oy + Q.slide_dy * TH * TS);
    } else {
        draw_screen(Q.scr, 0, HUD);
        for (int i = 0; i < MAXE; i++) if (Q.e[i].alive) draw_enemy(&Q.e[i], 0, HUD);
        for (int i = 0; i < 8; i++)
            if (Q.puffs[i].t > 0) {
                int r = 9 - Q.puffs[i].t / 2;
                for (int k = 0; k < 6; k++) {
                    float a = (float)k * 1.047f + (float)i;
                    kb_circfill((int)(Q.puffs[i].x + kb_cosf(a) * (float)r), (int)(Q.puffs[i].y + kb_sinf(a) * (float)r) + HUD, Q.puffs[i].t / 7, Q.puffs[i].c);
                }
            }
        draw_mochi((int)Q.px + (Q.shake > 0 ? (Q.shake / 2) % 2 * 2 - 1 : 0), (int)Q.py + HUD);
    }
    kb_clip_reset();
    draw_hud();
    if (Q.msg_t > 0 && !Q.won && !Q.dead) {
        int w = kb_text_width(Q.msg) + 12;
        kb_rectfill(120 - w / 2, 210, w, 14, 0);
        kb_rect(120 - w / 2, 210, w, 14, 3);
        kb_text_centered(Q.msg, 121, 213, 4);
    }
    if (Q.show_map) {
        kb_rectfill(48, 70, 144, 100, 0);
        kb_rect(48, 70, 144, 100, 3);
        kb_text_centered("MAP", 120, 76, 4);
        for (int s = 0; s < 6; s++) {
            int x = 60 + (s % 3) * 40, y = 92 + (s / 3) * 34;
            if (Q.visited[s]) kb_rectfill(x, y, 38, 32, s == Q.scr ? 3 : 1);
            kb_rect(x, y, 38, 32, 2);
        }
        if (Q.visited[CAVE]) kb_text("\x84", 60 + 2 * 40 + 16, 96, 4);
    }
    if (Q.paused) { kb_rectfill(80, 110, 80, 20, 0); kb_rect(80, 110, 80, 20, 4); kb_text_centered("PAUSED", 121, 117, 4); }
    if (Q.won || Q.dead) {
        kb_fillp(kb_dither_pattern(10), KB_TRANSPARENT);
        kb_rectfill(0, HUD, 240, 240 - HUD, 0);
        kb_fillp_reset();
        kb_rectfill(24, 92, 192, 64, 0);
        kb_rect(24, 92, 192, 64, 4);
        kb_text_scaled(Q.won ? "HOORAY!" : "OH NO...", 120 - kb_text_width_scaled(Q.won ? "HOORAY!" : "OH NO...", 2) / 2, 100, 4, 2);
        char b[48];
        int s = Q.time / 60, bs = Q.best / 60;
        if (!Q.won) snprintf(b, sizeof b, "Mochi needs a nap.");
        else if (Q.new_best) snprintf(b, sizeof b, "The Moon Bell in %d:%02d. BEST!", s / 60, s % 60);
        else snprintf(b, sizeof b, "The Moon Bell in %d:%02d (best %d:%02d)", s / 60, s % 60, bs / 60, bs % 60);
        kb_text_centered(b, 121, 122, 3);
        kb_text_centered(Q.won ? "A: PLAY AGAIN" : "A: WAKE UP AND GO ON", 121, 138, Q.end_t > 40 ? 4 : 2);
    }
}

static void q_shutdown(void *u) {
    (void)u;
    for (int i = 0; i < T_COUNT; i++) { kb_surface_destroy(Q.tiles[i]); Q.tiles[i] = NULL; }
    kb_sound_free(Q.s_sword); kb_sound_free(Q.s_hit); kb_sound_free(Q.s_hurt); kb_sound_free(Q.s_get);
    kb_sound_free(Q.s_chest); kb_sound_free(Q.s_cut); kb_sound_free(Q.s_win);
    Q.s_sword = Q.s_hit = Q.s_hurt = Q.s_get = Q.s_chest = Q.s_cut = Q.s_win = NULL;
    gu_tune_free(&Q.tune);
}

kb_app os_app_mochi_quest(void) { kb_app a = { "Mochi Quest", NULL, q_init, q_update, q_draw, q_shutdown }; return a; }

/* test hooks */
void quest_debug(int *scr, float *px, float *py, int *hp, bool *key, bool *won) {
    if (scr) *scr = Q.scr;
    if (px) *px = Q.px;
    if (py) *py = Q.py;
    if (hp) *hp = Q.hp;
    if (key) *key = Q.key;
    if (won) *won = Q.won;
}
void quest_debug_hurt(int hearts) { Q.invul = 0; hurt_player(hearts, Q.px, Q.py + 20); }
void quest_debug_teleport(int scr, float px, float py, int dir) { enter_screen(scr); Q.px = px; Q.py = py; Q.dir = dir; Q.slide = 0; }

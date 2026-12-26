/* Blockfall — a generic falling-block puzzle for Kirabako (original presentation, sounds and tune).
 * Seven 4-cell pieces, 7-bag randomiser, rotation with wall kicks, ghost piece, hold, lock delay,
 * line clears, levels, pause, game over and restart. With five colours, pieces are told apart by
 * colour AND an inner pattern. */
#include "demos.h"
#include "game_util.h"

#include <stdio.h>
#include <string.h>

#define BW 10
#define BH 20
#define CELL 10
#define BX 70
#define BY 20

static const int8_t SHAPES[7][4][2] = {   /* cell offsets in a 4×4 box, spawn orientation */
    { { 0, 1 }, { 1, 1 }, { 2, 1 }, { 3, 1 } },   /* I */
    { { 1, 0 }, { 2, 0 }, { 1, 1 }, { 2, 1 } },   /* O */
    { { 1, 0 }, { 0, 1 }, { 1, 1 }, { 2, 1 } },   /* T */
    { { 1, 0 }, { 2, 0 }, { 0, 1 }, { 1, 1 } },   /* S */
    { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 2, 1 } },   /* Z */
    { { 0, 0 }, { 0, 1 }, { 1, 1 }, { 2, 1 } },   /* J */
    { { 2, 0 }, { 0, 1 }, { 1, 1 }, { 2, 1 } },   /* L */
};
static const uint8_t PCOL[7] = { 3, 4, 2, 3, 2, 4, 1 };   /* colour per piece */
static const uint8_t PPAT[7] = { 0, 1, 2, 3, 0, 2, 1 };   /* inner pattern per piece */

typedef struct piece { int type, rot, x, y; } piece;

static struct {
    uint8_t board[BH][BW];   /* 0 empty, else piece type + 1 */
    piece cur;
    int next, hold, bag[7], bagn;
    bool held_this_turn, over, paused;
    int score, lines, level, best;
    int fall_timer, lock_timer, lock_resets, das_dir, das_t;
    int clear_rows[4], nclear, clear_anim;
    int shake, note_t, over_t, since_a;   /* hard-drop jolt, note beside the well, frames since the end / the last turn */
    char note[3][20];
    bool new_best;
    gu_rng rng;
    kb_sound *s_move, *s_rot, *s_lock, *s_line, *s_four, *s_over, *s_level;
    gu_tune tune;
    int frame;
} BF;

static void cells(const piece *p, int out[4][2]) {
    for (int i = 0; i < 4; i++) {
        int x = SHAPES[p->type][i][0], y = SHAPES[p->type][i][1];
        if (p->type != 1)   /* O does not rotate */
            for (int r = 0; r < (p->rot & 3); r++) {
                int sz = p->type == 0 ? 4 : 3;
                int nx = sz - 1 - y, ny = x;
                x = nx; y = ny;
            }
        out[i][0] = p->x + x; out[i][1] = p->y + y;
    }
}

static bool fits(const piece *p) {
    int c[4][2];
    cells(p, c);
    for (int i = 0; i < 4; i++) {
        if (c[i][0] < 0 || c[i][0] >= BW || c[i][1] >= BH) return false;
        if (c[i][1] >= 0 && BF.board[c[i][1]][c[i][0]]) return false;
    }
    return true;
}

static int bag_next(void) {
    if (BF.bagn == 0) {
        for (int i = 0; i < 7; i++) BF.bag[i] = i;
        for (int i = 6; i > 0; i--) { int j = gu_range(&BF.rng, 0, i), t = BF.bag[i]; BF.bag[i] = BF.bag[j]; BF.bag[j] = t; }
        BF.bagn = 7;
    }
    return BF.bag[--BF.bagn];
}

static void game_over(void) {
    BF.over = true; BF.over_t = 0;
    BF.new_best = BF.score > BF.best;
    if (BF.new_best) { BF.best = BF.score; gu_record_set("blockfall", BF.best); }
    kb_audio_play(BF.s_over, KB_BUS_SFX, 1, 0, false);
}

static void spawn(int type) {
    BF.cur = (piece){ type, 0, 3, -1 };
    BF.lock_timer = 0; BF.lock_resets = 0; BF.fall_timer = 0;
    if (!fits(&BF.cur)) game_over();
}

static void new_game(void) {
    memset(BF.board, 0, sizeof BF.board);
    BF.score = 0; BF.lines = 0; BF.level = 1; BF.over = false; BF.paused = false;
    BF.hold = -1; BF.held_this_turn = false; BF.bagn = 0; BF.nclear = 0; BF.clear_anim = 0;
    BF.shake = BF.note_t = 0; BF.new_best = false; BF.since_a = 1000; BF.tune.frames = 10;
    BF.next = bag_next();
    spawn(bag_next());
}

static int gravity_frames(void) { int g = 48 - (BF.level - 1) * 4; return g < 3 ? 3 : g; }

static bool try_move(int dx, int dy) {
    piece p = BF.cur;
    p.x += dx; p.y += dy;
    if (!fits(&p)) return false;
    BF.cur = p;
    if (BF.lock_timer && BF.lock_resets < 15) { BF.lock_timer = 0; BF.lock_resets++; }
    return true;
}

static void try_rotate(int dir) {
    static const int8_t KICK[6][2] = { { 0, 0 }, { -1, 0 }, { 1, 0 }, { 0, -1 }, { -2, 0 }, { 2, 0 } };
    piece p = BF.cur;
    p.rot = (p.rot + (dir > 0 ? 1 : 3)) & 3;
    for (int k = 0; k < 6; k++) {
        piece q = p;
        q.x += KICK[k][0]; q.y += KICK[k][1];
        if (fits(&q)) {
            BF.cur = q;
            if (BF.lock_timer && BF.lock_resets < 15) { BF.lock_timer = 0; BF.lock_resets++; }
            kb_audio_play(BF.s_rot, KB_BUS_SFX, 0.8f, 0, false);
            return;
        }
    }
}

static void lock_piece(void) {
    int c[4][2];
    cells(&BF.cur, c);
    for (int i = 0; i < 4; i++)
        if (c[i][1] >= 0) BF.board[c[i][1]][c[i][0]] = (uint8_t)(BF.cur.type + 1);
        else { game_over(); return; }
    kb_audio_play(BF.s_lock, KB_BUS_SFX, 0.8f, 0, false);
    BF.nclear = 0;
    for (int y = 0; y < BH; y++) {
        bool full = true;
        for (int x = 0; x < BW; x++) if (!BF.board[y][x]) full = false;
        if (full) BF.clear_rows[BF.nclear++] = y;
    }
    if (BF.nclear) {
        BF.clear_anim = 18;
        kb_audio_play(BF.nclear == 4 ? BF.s_four : BF.s_line, KB_BUS_SFX, 1, 0, false);
    } else {
        BF.held_this_turn = false;
        spawn(BF.next);
        BF.next = bag_next();
    }
}

static void finish_clear(void) {
    static const int PTS[5] = { 0, 100, 300, 500, 800 };
    static const char *const NAME[5] = { "", "LINE", "DOUBLE", "TRIPLE", "FOUR!" };
    int old = BF.level;
    for (int k = 0; k < BF.nclear; k++) {
        int row = BF.clear_rows[k];
        for (int y = row; y > 0; y--) memcpy(BF.board[y], BF.board[y - 1], BW);
        memset(BF.board[0], 0, BW);
    }
    BF.score += PTS[BF.nclear] * BF.level;
    BF.lines += BF.nclear;
    BF.level = 1 + BF.lines / 10;
    snprintf(BF.note[0], sizeof BF.note[0], "%s", NAME[BF.nclear]);
    snprintf(BF.note[1], sizeof BF.note[1], "+%d", PTS[BF.nclear] * old);
    BF.note[2][0] = 0;
    BF.note_t = 60;
    if (BF.level > old) {
        snprintf(BF.note[2], sizeof BF.note[2], "LEVEL %d", BF.level);
        BF.note_t = 120;
        BF.tune.frames = BF.level >= 13 ? 6 : 10 - (BF.level - 1) / 3;   /* the tune hurries with the blocks */
        kb_audio_play(BF.s_level, KB_BUS_SFX, 1, 0, false);
    }
    BF.nclear = 0;
    BF.held_this_turn = false;
    spawn(BF.next);
    BF.next = bag_next();
}

static bool bf_init(void *u) {
    (void)u;
    kb_palette_set(kb_theme_get(kb_theme_find("Bubblegum")));
    BF.rng.s = gu_seed("blockfall", 0xB10C4u);   /* not the same blocks every time it is opened */
    BF.best = gu_record_get("blockfall");
    BF.s_move = kb_sound_tone(KB_WAVE_SQUARE, 660, 0.02f, 0.15f);
    BF.s_rot = kb_sound_tone(KB_WAVE_SQUARE, 990, 0.03f, 0.2f);
    BF.s_lock = kb_sound_sweep(KB_WAVE_TRIANGLE, 220, 110, 0.06f, 0.5f);
    BF.s_line = kb_sound_sweep(KB_WAVE_SQUARE, 660, 1320, 0.18f, 0.35f);
    BF.s_four = kb_sound_sweep(KB_WAVE_SQUARE, 440, 1760, 0.45f, 0.4f);
    BF.s_level = kb_sound_sweep(KB_WAVE_TRIANGLE, 523, 1568, 0.35f, 0.45f);
    BF.s_over = kb_sound_sweep(KB_WAVE_TRIANGLE, 440, 55, 0.9f, 0.5f);
    /* an original bouncy tune in A minor pentatonic */
    static const float F[8] = { 220.0f, 261.63f, 293.66f, 329.63f, 392.0f, 440.0f, 523.25f, 587.33f };
    static const uint8_t SEQ[32] = { 6, 0, 5, 4, 5, 0, 3, 0, 4, 5, 6, 0, 8, 7, 6, 0, 1, 3, 4, 3, 5, 0, 4, 0, 3, 4, 5, 6, 5, 0, 0, 0 };
    gu_tune_init(&BF.tune, F, 8, KB_WAVE_TRIANGLE, 0.14f, 0.3f, SEQ, 32, 10);
    new_game();
    return true;
}

static void bf_update(void *u) {
    (void)u;
    BF.frame++;
    BF.since_a = kb_btn(KB_BTN_A) && !BF.over ? 0 : BF.since_a + 1;
    if (BF.over) {
        /* A is also the turn button: a player still turning blocks must get to see the result */
        bool wait = ++BF.over_t < 40 && BF.since_a < 60;
        if (!wait && (kb_btnp(KB_BTN_A) || kb_btnp(KB_BTN_START))) new_game();
        return;
    }
    if (kb_btnp(KB_BTN_START)) BF.paused = !BF.paused;
    if (BF.paused) return;
    gu_tune_tick(&BF.tune);
    if (BF.shake > 0) BF.shake--;
    if (BF.note_t > 0) BF.note_t--;
    if (BF.clear_anim > 0) { if (--BF.clear_anim == 0) finish_clear(); return; }
    /* horizontal: delayed auto-shift */
    int dir = kb_btn(KB_BTN_LEFT) ? -1 : kb_btn(KB_BTN_RIGHT) ? 1 : 0;
    if (dir != BF.das_dir) { BF.das_dir = dir; BF.das_t = 0; if (dir && try_move(dir, 0)) kb_audio_play(BF.s_move, KB_BUS_SFX, 1, 0, false); }
    else if (dir && ++BF.das_t > 10 && (BF.das_t & 1)) try_move(dir, 0);
    if (kb_btnp(KB_BTN_A)) try_rotate(1);
    if (kb_btnp(KB_BTN_B)) try_rotate(-1);
    if (kb_btnp(KB_BTN_C) && !BF.held_this_turn) {
        int t = BF.cur.type;
        if (BF.hold < 0) { BF.hold = t; spawn(BF.next); BF.next = bag_next(); }
        else { int h = BF.hold; BF.hold = t; spawn(h); }
        BF.held_this_turn = true;
    }
    if (kb_btnp(KB_BTN_UP)) {   /* hard drop */
        int d = 0;
        while (try_move(0, 1)) d++;
        BF.score += d * 2;
        if (d > 2) BF.shake = 6;
        lock_piece();
        return;
    }
    bool soft = kb_btn(KB_BTN_DOWN);
    if (++BF.fall_timer >= (soft ? 2 : gravity_frames())) {
        BF.fall_timer = 0;
        if (try_move(0, 1)) { if (soft) BF.score += 1; }
    }
    piece below = BF.cur;
    below.y++;
    if (!fits(&below)) { if (++BF.lock_timer >= 30) lock_piece(); }
    else BF.lock_timer = 0;
}

static void block(int px, int py, int type, bool ghost) {
    kb_color c = PCOL[type];
    if (ghost) {
        kb_fillp(kb_dither_pattern(12), KB_TRANSPARENT);
        kb_rectfill(px + 1, py + 1, CELL - 2, CELL - 2, c);
        kb_fillp_reset();
        return;
    }
    kb_rectfill(px, py, CELL, CELL, c);
    kb_hline(px, px + CELL - 2, py, 4);
    kb_vline(px, py, py + CELL - 2, 4);
    kb_hline(px + 1, px + CELL - 1, py + CELL - 1, 0);
    kb_vline(px + CELL - 1, py + 1, py + CELL - 1, 0);
    kb_color in = c >= 3 ? 1 : 4;
    switch (PPAT[type]) {
    case 1: kb_rect(px + 3, py + 3, 4, 4, in); break;
    case 2: kb_pset(px + 4, py + 4, in); kb_pset(px + 5, py + 5, in); kb_pset(px + 4, py + 5, in); kb_pset(px + 5, py + 4, in); break;
    case 3: kb_line(px + 2, py + 7, px + 7, py + 2, in); break;
    default: break;
    }
}

static void mini(int x, int y, int type) {
    if (type < 0) return;
    piece p = { type, 0, 0, 0 };
    int c[4][2];
    cells(&p, c);
    for (int i = 0; i < 4; i++) block(x + c[i][0] * CELL, y + c[i][1] * CELL, type, false);
}

static void bf_draw(void *u) {
    (void)u;
    kb_cls(0);
    for (int y = 0; y < 240; y += 8)   /* dithered backdrop stripes */
        for (int x = 0; x < 240; x += 8) if (((x + y + BF.frame / 4) / 8) % 6 == 0) kb_pset(x + 4, y + 4, 1);
    /* well (a hard drop jolts it) */
    kb_camera(0, BF.shake > 3 ? -2 : BF.shake > 0 ? -1 : 0);
    kb_rectfill(BX - 3, BY - 3, BW * CELL + 6, BH * CELL + 6, 1);
    kb_rectfill(BX, BY, BW * CELL, BH * CELL, 0);
    for (int x = 1; x < BW; x++) for (int y = 0; y < BH; y++) kb_pset(BX + x * CELL, BY + y * CELL + CELL / 2, 1);
    for (int y = 0; y < BH; y++)
        for (int x = 0; x < BW; x++)
            if (BF.board[y][x]) {
                bool flashing = false;
                for (int k = 0; k < BF.nclear; k++) if (BF.clear_rows[k] == y) flashing = true;
                if (flashing && (BF.clear_anim / 3) % 2) kb_rectfill(BX + x * CELL, BY + y * CELL, CELL, CELL, 4);
                else block(BX + x * CELL, BY + y * CELL, BF.board[y][x] - 1, false);
            }
    if (!BF.over && !BF.clear_anim) {
        piece g = BF.cur;
        while (true) { piece n = g; n.y++; if (!fits(&n)) break; g = n; }
        int c[4][2];
        cells(&g, c);
        for (int i = 0; i < 4; i++) if (c[i][1] >= 0) block(BX + c[i][0] * CELL, BY + c[i][1] * CELL, g.type, true);
        cells(&BF.cur, c);
        for (int i = 0; i < 4; i++) if (c[i][1] >= 0) block(BX + c[i][0] * CELL, BY + c[i][1] * CELL, BF.cur.type, false);
    }
    kb_camera(0, 0);
    /* side panels */
    char b[32];
    kb_text("HOLD", 8, 22, 3);
    kb_rect(4, 32, 58, 30, 1);
    mini(8, 38, BF.hold);
    kb_text("NEXT", 182, 22, 3);
    kb_rect(178, 32, 58, 30, 1);
    mini(182, 38, BF.next);
    kb_text("SCORE", 182, 76, 3); snprintf(b, sizeof b, "%d", BF.score); kb_text(b, 182, 86, 4);
    kb_text("LINES", 182, 102, 3); snprintf(b, sizeof b, "%d", BF.lines); kb_text(b, 182, 112, 4);
    kb_text("LEVEL", 182, 128, 3); snprintf(b, sizeof b, "%d", BF.level); kb_text(b, 182, 138, 4);
    kb_text("BEST", 182, 154, 3); snprintf(b, sizeof b, "%d", BF.best); kb_text(b, 182, 164, 4);
    kb_text_scaled("BLOCK", 6, 80, 2, 2);
    kb_text_scaled("FALL", 6, 98, 4, 2);
    kb_text("\x82\x83 MOVE", 6, 130, 2); kb_text("\x80 DROP", 6, 140, 2); kb_text("A/B TURN", 6, 150, 2);
    kb_text("C HOLD", 6, 160, 2); kb_text("ST PAUSE", 6, 170, 2);
    if (BF.note_t > 0) {
        kb_text(BF.note[0], 6, 188, 4);
        kb_text(BF.note[1], 6, 198, 4);
        if ((BF.note_t / 8) % 2 == 0) kb_text(BF.note[2], 6, 212, 3);
    }
    if (BF.paused || BF.over) {
        kb_fillp(kb_dither_pattern(8), KB_TRANSPARENT);
        kb_rectfill(BX, BY, BW * CELL, BH * CELL, 0);
        kb_fillp_reset();
        kb_rectfill(BX + 6, 100, BW * CELL - 12, 40, 1);
        kb_rect(BX + 6, 100, BW * CELL - 12, 40, 4);
        kb_text_centered(BF.over ? "GAME OVER" : "PAUSED", BX + BW * CELL / 2, 108, 4);
        kb_text_centered(BF.over ? "A: AGAIN" : "START", BX + BW * CELL / 2, 122, 3);
        if (BF.new_best) {
            kb_rectfill(BX + 6, 146, BW * CELL - 12, 15, 1);
            kb_text_centered("NEW BEST!", BX + BW * CELL / 2, 150, 4);
        }
    }
}

static void bf_shutdown(void *u) {
    (void)u;
    kb_sound_free(BF.s_move); kb_sound_free(BF.s_rot); kb_sound_free(BF.s_lock);
    kb_sound_free(BF.s_line); kb_sound_free(BF.s_four); kb_sound_free(BF.s_over); kb_sound_free(BF.s_level);
    BF.s_move = BF.s_rot = BF.s_lock = BF.s_line = BF.s_four = BF.s_over = BF.s_level = NULL;
    gu_tune_free(&BF.tune);
}

kb_app os_app_blockfall(void) { kb_app a = { "Blockfall", NULL, bf_init, bf_update, bf_draw, bf_shutdown }; return a; }

/* test hooks */
void blockfall_debug(int *score, int *lines, bool *over) { if (score) *score = BF.score; if (lines) *lines = BF.lines; if (over) *over = BF.over; }
bool blockfall_debug_paused(void) { return BF.paused; }
void blockfall_debug_fill_row(int row, int gap_x) {
    if (row < 0 || row >= BH) return;
    for (int x = 0; x < BW; x++) BF.board[row][x] = x == gap_x ? 0 : 1;
}

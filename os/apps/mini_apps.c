/* Kirabako OS built-in software: Sketch Pad (application) and Star Catcher (game).
 * Both are ordinary kb_apps — exactly what a cartridge will provide in Milestone 4. */
#include "../os_builtins.h"
#include "../os.h"
#include "demos.h"
#include "game_util.h"
#include "palette_lab.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ================================================================ Sketch Pad
 * Draw with the D-pad. Uses the *OS* palette on purpose (kb_os_palette), showing the SDK call. */
#define SK_W 240
#define SK_H 208
static struct {
    uint8_t  canvas[SK_W * SK_H];
    kb_surface surf;
    int  x, y, color, brush, clear_hold;
    int  lx, ly;             /* where the pen was in the frame before, for strokes without gaps */
    kb_buttons pen;
    kb_sound *dot;
} SK;

static bool sk_init(void *u) {
    (void)u;
    kb_palette_set(kb_os_palette());          /* deliberately match the console theme */
    memset(SK.canvas, 4, sizeof SK.canvas);
    char p[600];
    size_t len = 0;
    char *t = os_data_file("sketch.dat", p, sizeof p) ? os_file_read(p, sizeof SK.canvas + 1, &len) : NULL;
    if (t && len == sizeof SK.canvas) {      /* the last drawing */
        for (size_t i = 0; i < len; i++) SK.canvas[i] = (uint8_t)((uint8_t)t[i] < KB_PALETTE_SIZE ? t[i] : 4);
    }
    free(t);
    SK.pen = 0;
    kb_surface_wrap(&SK.surf, SK.canvas, SK_W, SK_H, SK_W);
    SK.x = SK_W / 2; SK.y = SK_H / 2; SK.color = 0; SK.brush = 1; SK.clear_hold = 0;
    SK.dot = kb_sound_tone(KB_WAVE_SINE, 660.0f, 0.03f, 0.25f);
    return true;
}

static void sk_stamp(kb_color c, bool stroke) {
    int dx = stroke ? SK.x - SK.lx : 0, dy = stroke ? SK.y - SK.ly : 0;
    int n = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
    kb_target(&SK.surf);
    for (int i = 0; i <= n; i++) {           /* every pixel on the way: a fast pen leaves no holes */
        int x = n ? SK.lx + dx * i / n : SK.x, y = n ? SK.ly + dy * i / n : SK.y;
        if (SK.brush <= 1) kb_pset(x, y, c);
        else kb_circfill(x, y, SK.brush - 1, c);
    }
    kb_target(NULL);
}

static void sk_update(void *u) {
    (void)u;
    int speed = kb_btn(KB_BTN_R) ? 3 : 1;
    SK.lx = SK.x; SK.ly = SK.y;
    if (kb_btn_repeat(KB_BTN_LEFT))  SK.x -= speed;
    if (kb_btn_repeat(KB_BTN_RIGHT)) SK.x += speed;
    if (kb_btn_repeat(KB_BTN_UP))    SK.y -= speed;
    if (kb_btn_repeat(KB_BTN_DOWN))  SK.y += speed;
    if (kb_btn(KB_BTN_LEFT) && kb_btn_held_frames(KB_BTN_LEFT) > 8) SK.x -= speed;
    if (kb_btn(KB_BTN_RIGHT) && kb_btn_held_frames(KB_BTN_RIGHT) > 8) SK.x += speed;
    if (kb_btn(KB_BTN_UP) && kb_btn_held_frames(KB_BTN_UP) > 8) SK.y -= speed;
    if (kb_btn(KB_BTN_DOWN) && kb_btn_held_frames(KB_BTN_DOWN) > 8) SK.y += speed;
    if (SK.x < 0) SK.x = 0;
    if (SK.y < 0) SK.y = 0;
    if (SK.x >= SK_W) SK.x = SK_W - 1;
    if (SK.y >= SK_H) SK.y = SK_H - 1;
    if (kb_btnp(KB_BTN_L)) { SK.color = (SK.color + 1) % KB_PALETTE_SIZE; kb_audio_play(SK.dot, KB_BUS_SFX, 1, 0, false); }
    if (kb_btnp(KB_BTN_C)) SK.brush = SK.brush % 4 + 1;
    kb_buttons pen = (kb_btn(KB_BTN_A) ? KB_BTN_MASK(KB_BTN_A) : 0) | (kb_btn(KB_BTN_B) ? KB_BTN_MASK(KB_BTN_B) : 0);
    if (pen) sk_stamp(kb_btn(KB_BTN_B) ? 4 : (kb_color)SK.color, pen == SK.pen);
    SK.pen = pen;
    SK.clear_hold = kb_btn(KB_BTN_SELECT) && !kb_btn(KB_BTN_START) ? SK.clear_hold + 1 : 0;
    if (SK.clear_hold == 40) memset(SK.canvas, 4, sizeof SK.canvas);
}

static void sk_draw(void *u) {
    (void)u;
    kb_cls(1);
    kb_blit(&SK.surf, 0, 0, SK_W, SK_H, 0, 0, 0);
    /* cursor: inverted cross */
    kb_color under = kb_pget(SK.x, SK.y);
    kb_color cc = under <= 1 ? 4 : 0;
    kb_hline(SK.x - 4, SK.x - 2, SK.y, cc); kb_hline(SK.x + 2, SK.x + 4, SK.y, cc);
    kb_vline(SK.x, SK.y - 4, SK.y - 2, cc); kb_vline(SK.x, SK.y + 2, SK.y + 4, cc);
    if (SK.brush > 1) kb_circ(SK.x, SK.y, SK.brush - 1, cc);
    /* toolbar */
    kb_rectfill(0, SK_H, 240, 240 - SK_H, 1);
    for (int i = 0; i < KB_PALETTE_SIZE; i++) {
        kb_rectfill(4 + i * 16, SK_H + 6, 12, 12, (kb_color)i);
        kb_rect(3 + i * 16, SK_H + 5, 14, 14, i == SK.color ? 4 : 2);
    }
    char b[48];
    snprintf(b, sizeof b, "BRUSH %d", SK.brush);
    kb_text(b, 88, SK_H + 4, 4);
    kb_text("A:INK B:ERASE L:COLOR", 88, SK_H + 13, 3);
    kb_text(SK.clear_hold > 0 ? "CLEARING..." : "C:BRUSH HOLD SEL:CLEAR", 88, SK_H + 22, SK.clear_hold > 0 ? 4 : 2);
}

static void sk_shutdown(void *u) {
    (void)u;
    char p[600];
    if (os_data_file("sketch.dat", p, sizeof p) && !os_file_write(p, (const char *)SK.canvas, sizeof SK.canvas)) {
        kb_log(KB_LOG_WARN, "could not save %s", p);
        os_message("The drawing could not be saved: the memory card is full or write-protected.");
    }
    kb_sound_free(SK.dot); SK.dot = NULL;
}

kb_app os_app_sketch_pad(void) {
    kb_app a = { "Sketch Pad", NULL, sk_init, sk_update, sk_draw, sk_shutdown };
    return a;
}

/* ============================================================== Star Catcher
 * Catch falling stars with Mochi's basket; miss three and it's over. Every 15 stars a heart falls that mends a
 * miss. Own palette ("Twilight"). */
#define SC_STARS 6
static struct {
    float px;
    struct { float x, y, vy; bool alive, heart; } s[SC_STARS];
    struct { float x, y; int t; char text[14]; } pop[4];
    int score, best, misses, spawn, spawn_gap, frame, over_t, shake, next_heart, hint;
    float last_x;                   /* where the last star fell: the next one is never out of reach */
    bool over, paused, new_best;
    uint32_t rng;
    kb_particles *fx;
    kb_sound *ding, *miss, *jingle;
} SC;

static uint32_t sc_rand(void) { SC.rng ^= SC.rng << 13; SC.rng ^= SC.rng >> 17; SC.rng ^= SC.rng << 5; return SC.rng; }

static void sc_reset(void) {
    SC.px = 120; SC.score = 0; SC.misses = 0; SC.spawn = 30; SC.over = SC.paused = SC.new_best = false;
    SC.over_t = 0; SC.shake = 0; SC.next_heart = 15; SC.hint = 300; SC.last_x = 120;
    for (int i = 0; i < 4; i++) SC.pop[i].t = 0;
    if (SC.fx) kb_particles_clear(SC.fx);
    for (int i = 0; i < SC_STARS; i++) SC.s[i].alive = false;
}

static bool sc_init(void *u) {
    (void)u;
    kb_palette_set(kb_theme_get(kb_theme_find("Twilight")));   /* a game picks its own palette */
    SC.rng = gu_seed("star-catcher", 0x51A2u);
    SC.best = gu_record_get("star-catcher");
    SC.fx = kb_particles_create(160, 5);
    SC.ding = kb_sound_sweep(KB_WAVE_SQUARE, 988.0f, 1319.0f, 0.08f, 0.3f);
    SC.miss = kb_sound_sweep(KB_WAVE_TRIANGLE, 300.0f, 120.0f, 0.2f, 0.5f);
    SC.jingle = kb_sound_sweep(KB_WAVE_TRIANGLE, 523.0f, 1046.0f, 0.4f, 0.4f);
    sc_reset();
    return true;
}

static void sc_popup(float x, float y, const char *text) {
    int k = 0;
    for (int i = 0; i < 4; i++) if (SC.pop[i].t < SC.pop[k].t) k = i;
    SC.pop[k].x = x; SC.pop[k].y = y; SC.pop[k].t = 30;
    snprintf(SC.pop[k].text, sizeof SC.pop[k].text, "%s", text);
}

static void sc_burst(float x, float y, int n, kb_color c0, kb_color c1) {
    if (!SC.fx) return;
    kb_particle_cfg p = kb_particle_cfg_default();
    p.colors[0] = c0; p.colors[1] = c1; p.ncolors = 2;
    p.speed_min = 0.5f; p.speed_max = 1.8f; p.life_min = 10; p.life_max = 24; p.gravity = 0.05f;
    kb_particles_emit(SC.fx, x, y, n, &p);
}

static void sc_spawn(void) {
    for (int i = 0; i < SC_STARS; i++) {
        if (SC.s[i].alive) continue;
        /* the basket dashes 4.5 pixels a frame: stay within what it covers between two stars, with some to spare */
        float reach = 40.0f + (float)SC.spawn_gap * 3.0f, x = 12.0f + (float)(sc_rand() % 216);
        if (x > SC.last_x + reach) x = SC.last_x + reach;
        if (x < SC.last_x - reach) x = SC.last_x - reach;
        SC.last_x = x;
        SC.s[i].alive = true; SC.s[i].x = x; SC.s[i].y = 20;
        float vy = 0.9f + (float)(sc_rand() % 60) / 100.0f + (SC.score > 100 ? 1.0f : (float)SC.score * 0.01f);
        /* and it does not overtake the stars before it: two that land together far apart cannot both be caught */
        for (int j = 0; j < SC_STARS; j++)
            if (j != i && SC.s[j].alive && SC.s[j].y < 196) vy = fminf(vy, 176.0f / ((196 - SC.s[j].y) / SC.s[j].vy + 0.75f * (float)SC.spawn_gap));
        SC.s[i].vy = vy;
        SC.s[i].heart = SC.score >= SC.next_heart && SC.misses > 0;
        if (SC.score >= SC.next_heart) SC.next_heart += 15;
        return;
    }
}

static void sc_update(void *u) {
    (void)u;
    SC.frame++;
    if (SC.fx) kb_particles_update(SC.fx);
    for (int i = 0; i < 4; i++) if (SC.pop[i].t > 0) { SC.pop[i].t--; SC.pop[i].y -= 0.6f; }
    if (SC.shake > 0) SC.shake--;
    if (SC.over) {
        if (++SC.over_t < 30) return;      /* a held or mashed button does not skip the result */
        if (kb_btnp(KB_BTN_A) || kb_btnp(KB_BTN_START)) { sc_reset(); kb_audio_play(SC.jingle, KB_BUS_SFX, 1, 0, false); }
        return;
    }
    if (kb_btnp(KB_BTN_START)) SC.paused = !SC.paused;
    if (SC.paused) return;
    if (SC.hint > 0) SC.hint--;
    float sp = kb_btn(KB_BTN_B) ? 4.5f : 2.8f;
    if (kb_btn(KB_BTN_LEFT)) SC.px -= sp;
    if (kb_btn(KB_BTN_RIGHT)) SC.px += sp;
    if (SC.px < 14) SC.px = 14;
    if (SC.px > 226) SC.px = 226;
    if (--SC.spawn <= 0) {
        SC.spawn_gap = SC.score > 70 ? 21 : 56 - SC.score / 2;   /* faster and faster, down to three a second */
        sc_spawn();
        SC.spawn = SC.spawn_gap;
    }
    for (int i = 0; i < SC_STARS; i++) {
        if (!SC.s[i].alive) continue;
        SC.s[i].y += SC.s[i].vy;
        if (SC.s[i].y > 196 && SC.s[i].y < 210 && SC.s[i].x > SC.px - 16 && SC.s[i].x < SC.px + 16) {
            SC.s[i].alive = false; SC.score++;
            if (SC.s[i].heart) {
                if (SC.misses > 0) SC.misses--;
                sc_popup(SC.s[i].x, 186, "\x7f");
                kb_audio_play(SC.jingle, KB_BUS_SFX, 1, 0, false);
            } else {
                if (SC.score % 10 == 0) { char t[14]; snprintf(t, sizeof t, "%d!", SC.score); sc_popup(SC.s[i].x, 186, t); }
                kb_audio_play(SC.ding, KB_BUS_SFX, 1, (SC.px - 120) / 120.0f, false);
            }
            sc_burst(SC.s[i].x, 198, 8, 4, 3);
        } else if (SC.s[i].y > 232) {
            SC.s[i].alive = false;
            if (SC.s[i].heart) continue;   /* a heart that gets away costs nothing */
            kb_audio_play(SC.miss, KB_BUS_SFX, 1, 0, false);
            SC.shake = 10;
            sc_burst(SC.s[i].x, 214, 10, 3, 2);
            if (++SC.misses >= 3) {
                SC.over = true;
                SC.new_best = SC.score > SC.best;
                if (SC.new_best) { SC.best = SC.score; gu_record_set("star-catcher", SC.best); }
                return;
            }
        }
    }
}

static void sc_star(int x, int y, kb_color c) {
    kb_trifill(x, y - 5, x - 4, y + 3, x + 4, y + 3, c);
    kb_trifill(x, y + 5, x - 4, y - 2, x + 4, y - 2, c);
}

static void sc_draw(void *u) {
    (void)u;
    kb_cls(0);
    for (int i = 0; i < 40; i++) kb_pset((i * 97 + SC.frame / 8) % 240, 18 + (i * 53) % 180, (i & 3) ? 1 : 2);   /* drifting sky */
    kb_camera(0, SC.shake > 0 ? (SC.shake / 2) % 2 * 2 : 0);
    kb_rectfill(0, 214, 240, 28, 1);
    kb_hline(0, 239, 214, 2);
    for (int i = 0; i < SC_STARS; i++)
        if (SC.s[i].alive) {
            if (SC.s[i].heart) kb_text_scaled("\x7f", (int)SC.s[i].x - 5, (int)SC.s[i].y - 7, 3, 2);
            else sc_star((int)SC.s[i].x, (int)SC.s[i].y, 4);
        }
    /* Mochi with a basket */
    int x = (int)SC.px;
    kb_rectfill(x - 15, 200, 30, 8, 2);
    kb_rect(x - 15, 200, 30, 8, 3);
    kb_circfill(x, 211, 7, 3);
    kb_pset(x - 3, 210, 0); kb_pset(x + 3, 210, 0);
    if (SC.fx) kb_particles_draw(SC.fx);
    for (int i = 0; i < 4; i++) if (SC.pop[i].t > 0) kb_text_centered(SC.pop[i].text, (int)SC.pop[i].x, (int)SC.pop[i].y, 4);
    kb_camera(0, 0);
    char b[48];
    snprintf(b, sizeof b, "STARS %d", SC.score);
    kb_text(b, 4, 4, 4);
    for (int i = 0; i < 3; i++) kb_text(i < 3 - SC.misses ? "\x7f" : "-", 210 + i * 9, 4, 3);
    if (SC.hint > 0 && !SC.over && !SC.paused) {
        kb_text_centered("Catch the stars! Three misses end it", 120, 96, 4);
        kb_text_centered("\x82\x83 move   hold B to dash", 120, 110, 3);
    }
    if (SC.paused) {
        kb_rectfill(70, 96, 100, 32, 1);
        kb_rect(70, 96, 100, 32, 3);
        kb_text_centered("PAUSED", 120, 102, 4);
        kb_text_centered("START: GO ON", 120, 115, 3);
    }
    if (SC.over) {
        kb_rectfill(40, 80, 160, 64, 1);
        kb_rect(40, 80, 160, 64, 3);
        kb_text_scaled("GAME OVER", 120 - kb_text_width_scaled("GAME OVER", 2) / 2, 90, 4, 2);
        if (SC.new_best) snprintf(b, sizeof b, "STARS %d  NEW BEST!", SC.score);
        else snprintf(b, sizeof b, "STARS %d  BEST %d", SC.score, SC.best);
        kb_text_centered(b, 120, 112, 3);
        kb_text_centered("A: PLAY AGAIN", 120, 126, 3);
    }
}

static void sc_shutdown(void *u) {
    (void)u;
    kb_sound_free(SC.ding); kb_sound_free(SC.miss); kb_sound_free(SC.jingle);
    SC.ding = SC.miss = SC.jingle = NULL;
    kb_particles_destroy(SC.fx);
    SC.fx = NULL;
}

kb_app os_app_star_catcher(void) {
    kb_app a = { "Star Catcher", NULL, sc_init, sc_update, sc_draw, sc_shutdown };
    return a;
}

/* test hooks */
void star_debug(int *score, int *misses, bool *over, bool *paused) {
    if (score) *score = SC.score;
    if (misses) *misses = SC.misses;
    if (over) *over = SC.over;
    if (paused) *paused = SC.paused;
}
int star_debug_falling(float *basket, float x[], float y[], float vy[], int max);
int star_debug_falling(float *basket, float x[], float y[], float vy[], int max) {   /* what is in the sky; returns how many */
    int n = 0;
    *basket = SC.px;
    for (int i = 0; i < SC_STARS && n < max; i++) if (SC.s[i].alive) { x[n] = SC.s[i].x; y[n] = SC.s[i].y; vy[n++] = SC.s[i].vy; }
    return n;
}
void star_debug_drop(bool heart) {
    SC.s[0].alive = true; SC.s[0].heart = heart; SC.s[0].x = SC.px < 120 ? 220.0f : 20.0f; SC.s[0].y = 225.0f; SC.s[0].vy = 4.0f;
}

/* ============================================================== Palette Lab */
kb_app os_app_palette_lab(void) {
    static palette_lab lab;
    palette_lab_init_state(&lab, KB_THEME_DEFAULT);
    return palette_lab_app(&lab);
}

/* ================================================================= registry */
static const char *const ICON_LAB[16] = {
    "................", "....00000000....", "...0444444440...", "..044444444440..",
    ".04411222233440.", ".04411222233440.", ".04411222233440.", ".04444444444440.",
    ".04400000000440.", ".04403333330440.", ".04403000030440.", ".04403333330440.",
    "..044444444440..", "...0444444440...", "....00000000....", "................",
};
static const char *const ICON_SKETCH[16] = {
    "................", ".00000000000000.", ".04444444444440.", ".04444444440040.",
    ".04444444403040.", ".04444444033040.", ".04444440330440.", ".04444403304440.",
    ".04444033044440.", ".04440330444440.", ".04402204444440.", ".04400044444440.",
    ".04444444444440.", ".00000000000000.", "..1111111111110.", "................",
};
static const char *const ICON_STAR[16] = {
    "0000000000000000", "0000000400000000", "0000004440000000", "0000044444000000",
    "0444444444444400", "0044444444444000", "0004444444440000", "0000444404440000",
    "0004440000444000", "0004400000044000", "0000000000000000", "0000000000000000",
    "0002222222222000", "0002333333332000", "0000233333320000", "0000022222200000",
};


static const char *const ICON_PLASMA[16] = {
    "0000000000000000", "0112233443322110", "0122334444332210", "0223344444433220",
    "0233444334443320", "0334443223444330", "0344432112344430", "0444321001234440",
    "0444321001234440", "0344432112344430", "0334443223444330", "0233444334443320",
    "0223344444433220", "0122334444332210", "0112233443322110", "0000000000000000",
};
static const char *const ICON_TUNNEL[16] = {
    "0000000000000000", "0111111111111110", "0122222222222210", "0123333333333210",
    "0123000000003210", "0123044444403210", "0123040000403210", "0123040440403210",
    "0123040440403210", "0123040000403210", "0123044444403210", "0123000000003210",
    "0123333333333210", "0122222222222210", "0111111111111110", "0000000000000000",
};
static const char *const ICON_TEAPOT[16] = {
    "................", "......0440......", ".....000000.....", "....04444440....",
    "..0.0444444430..", ".040444444443300", "04004444444430.0", "0..0444444443.30",
    "....044444443.30", "....0344444330.0", ".....03333330...", "......000000....",
    "...0000000000...", "...0222222220...", "....00000000....", "................",
};
static const char *const ICON_RINGS[16] = {
    "1111111111111111", "1111112222111111", "1111220000221111", "1112000440002111",
    "1120044444400211", "1120444444440211", "1204444444444021", "2222222222222222",
    "3333333333333333", "3232323232323232", "2323232323232323", "3232323232323232",
    "2222222222222222", "2121212121212121", "1212121212121212", "1111111111111111",
};
static const char *const ICON_BLOCK[16] = {
    "0000000000000000", "0000004444000000", "0000004334000000", "0000004444000000",
    "0000004334000000", "0000000000000000", "0000000000000000", "0222200001111000",
    "0233200001221000", "0222200001111000", "0222222221111110", "0233233221221210",
    "0222222221111110", "0444433333322220", "0433433233322320", "0444433333322220",
};
static const char *const ICON_QUEST[16] = {
    "3333333333333333", "3332223333333333", "3321112333334333", "3321112333344433",
    "3332223333334333", "3333033333333333", "3333444433333033", "3334444443333033",
    "3344044044333033", "3344444444333033", "3324444442333433", "3334444443333333",
    "3333444433333333", "3333333333332223", "3333333333321112", "3333333333332223",
};
static const char *const ICON_DELVE[16] = {
    "0000000000000000", "0111111111111110", "0102222222222010", "0102000000002010",
    "0102033333302010", "0102033443302010", "0102034444302010", "0102034444302010",
    "0102033333302010", "0102000000002010", "0102222222222010", "0111111111111110",
    "0001000000001000", "0010000000000100", "0100000000000010", "1000000000000001",
};
static const char *const ICON_BUNKER[16] = {
    "1111111111111111", "1222222222222221", "1200000000000021", "1200000400000021",
    "1200000400000021", "1200004440000021", "1204444044440021", "1200004440000021",
    "1200000400000021", "1200001110000021", "1200012221000021", "1200122222100021",
    "1201222222210021", "1212223332221021", "1122233333222211", "1111111111111111",
};

static const char *const ICON_STUDIO[16] = {
    "0000000000000000", "0044444444444000", "0400000000000400", "0401111222233400",
    "0401111222233400", "0401111222233400", "0400000000000400", "0400444444000400",
    "0404333333340400", "0404322222340400", "0404321112340400", "0404322222340400",
    "0404333333340400", "0400444444000400", "0044444444444000", "0000000000000000",
};

#define NBUILTIN 12
static os_builtin g_builtins[NBUILTIN];
static bool g_reg;

static void reg_one(int i, const char *id, const char *name, const char *desc, os_sw_type t,
                    const char *const *icon, const char *folder, kb_app (*make)(void)) {
    os_builtin *b = &g_builtins[i];
    memset(b, 0, sizeof *b);
    snprintf(b->info.id, sizeof b->info.id, "%s", id);
    snprintf(b->info.name, sizeof b->info.name, "%s", name);
    snprintf(b->info.developer, sizeof b->info.developer, "Kirabako");
    snprintf(b->info.version, sizeof b->info.version, "%s", KB_VERSION_STRING);
    snprintf(b->info.description, sizeof b->info.description, "%s", desc);
    b->info.type = t;
    b->info.icon = icon;
    b->info.builtin = i;
    b->default_folder = folder;
    b->make = make;
}

static void ensure_reg(void) {
    if (g_reg) return;
    g_reg = true;
    reg_one(0, "builtin.palette-lab", "Palette Lab",
            "Tour the five-colour engine: themes, cycling, fades, dithering, sprites and sound. L/R theme, A cycle, B music, C fade.",
            OS_SW_DEMO, ICON_LAB, "Demos", os_app_palette_lab);
    reg_one(1, "builtin.sketch-pad", "Sketch Pad",
            "Doodle in your OS theme colours. D-pad moves (R faster), A inks, B erases, L colour, C brush, hold Select to clear. Your drawing is kept.",
            OS_SW_APP, ICON_SKETCH, "Applications", os_app_sketch_pad);
    reg_one(2, "builtin.star-catcher", "Star Catcher",
            "Help Mochi catch falling stars in a basket. Left/Right to move, hold B to dash. Three misses and it's over!",
            OS_SW_GAME, ICON_STAR, "Games", os_app_star_catcher);
    reg_one(3, "builtin.blockfall", "Blockfall",
            "Stack falling blocks and clear lines. Left/Right move, A/B rotate, Up hard drop, Down soft drop, C hold, START pause.",
            OS_SW_GAME, ICON_BLOCK, "Games", os_app_blockfall);
    reg_one(4, "builtin.mochi-quest", "Mochi Quest",
            "A top-down adventure. Find the key, open the mountain gate and bring back the Moon Bell. D-pad move, A sword, C map.",
            OS_SW_GAME, ICON_QUEST, "Games", os_app_mochi_quest);
    reg_one(5, "builtin.deep-delve", "Deep Delve",
            "First-person grid dungeon crawl in 3D. Up/Down step, Left/Right turn, L/R strafe, A attack/use, B potion, C automap.",
            OS_SW_GAME, ICON_DELVE, "Games", os_app_deep_delve);
    reg_one(6, "builtin.bunker-9", "Bunker 9",
            "A 3D first-person shooter. Up/Down move, Left/Right turn, L/R strafe, A fire, B run, C map. Find the keycard and the teleporter.",
            OS_SW_GAME, ICON_BUNKER, "Games", os_app_bunker9);
    reg_one(7, "builtin.dither-plasma", "Dither Plasma",
            "Ordered-dither plasma in five colours. A dither on/off, B palette cycling, C pattern, Up/Down speed, L/R theme.",
            OS_SW_DEMO, ICON_PLASMA, "Demos", os_app_plasma);
    reg_one(8, "builtin.star-tunnel", "Star Tunnel",
            "A dithered tunnel fly-through. D-pad steers, A dither on/off, L/R theme.",
            OS_SW_DEMO, ICON_TUNNEL, "Demos", os_app_tunnel);
    reg_one(9, "builtin.utah-teapot", "Utah Teapot",
            "The classic teapot in the kb3d renderer. D-pad orbit, L/R zoom, A dither, B projection, C shading, START spin.",
            OS_SW_DEMO, ICON_TEAPOT, "Demos", os_app_teapot);
    reg_one(10, "builtin.ring-garden", "Ring Garden",
            "A textured 3D garden with fog, a dithered sky and orbiting shapes. A dither on/off, B fog on/off, L/R theme.",
            OS_SW_DEMO, ICON_RINGS, "Demos", os_app_rings);
    reg_one(11, "builtin.palette-studio", "Palette Studio",
            "Make five-colour palettes for your cartridges: edit each slot, preview, save, export for manifest.json. START menu.",
            OS_SW_APP, ICON_STUDIO, "Applications", os_app_palette_studio);
}

int os_builtin_count(void) { ensure_reg(); return NBUILTIN; }
const os_builtin *os_builtin_get(int i) { ensure_reg(); return (i >= 0 && i < NBUILTIN) ? &g_builtins[i] : NULL; }

void os_builtins_register(os_library *lib) {
    ensure_reg();
    for (int i = 0; i < NBUILTIN; i++) os_lib_add_item(lib, &g_builtins[i].info, g_builtins[i].default_folder);
}

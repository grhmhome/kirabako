/* Kirabako — "Palette Lab": the Milestone 1 demo cartridge built into the simulator.
 * Shows the active five-colour palette, 2D primitives, sprites with transparency, rotation and
 * scaling, ordered dithering, palette cycling and palette fades — all within five colours.
 *
 * Controls: L/R theme · A palette cycling · C fade to next theme · D-pad nudge Mochi
 *           B music on/off · START pause · SELECT developer HUD (also F1)
 */
#include "palette_lab.h"
#include "kirabako/kirabako.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/* "Mochi", the Kirabako mascot (original art). o=0 3=3 4=4 2=2 .=transparent */
static const char *const MOCHI[16] = {
    "................",
    ".....oooooo.....",
    "...oo333333oo...",
    "..o3344333333o..",
    ".o334433333333o.",
    ".o333333333333o.",
    "o33303333330333o",
    "o33303333330333o",
    "o32233300333223o",
    "o32233333333223o",
    "o33333333333333o",
    ".o333333333333o.",
    ".o333333333333o.",
    "..oo33333333oo..",
    "....oooooooo....",
    "................",
};

static kb_surface *make_mochi(void) {
    uint8_t idx[16 * 16];
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            char ch = MOCHI[y][x];
            idx[y * 16 + x] = ch == 'o' ? 0 : ch == '.' ? KB_TRANSPARENT : (uint8_t)(ch - '0');
        }
    return kb_surface_from_indices(idx, 16, 16);
}

void palette_lab_init_state(palette_lab *L, int theme) {
    memset(L, 0, sizeof *L);
    L->theme = (theme >= 0 && theme < kb_theme_count()) ? theme : KB_THEME_DEFAULT;
    L->cycle_handle = -1;
}

static bool lab_init(void *u) {
    palette_lab *L = (palette_lab *)u;
    kb_palette_set(kb_theme_get(L->theme));
    L->mochi = make_mochi();
    if (!L->mochi) return false;
    L->x = 60.0f; L->y = 90.0f; L->vx = 1.1f; L->vy = 0.7f;
    L->fade_t = -1.0f;
    L->cycle_handle = -1;
    /* All sounds are synthesised: no asset files needed. */
    L->blip  = kb_sound_tone(KB_WAVE_SQUARE, 880.0f, 0.05f, 0.35f);
    L->chirp = kb_sound_sweep(KB_WAVE_SQUARE, 440.0f, 1320.0f, 0.12f, 0.3f);
    L->rise  = kb_sound_sweep(KB_WAVE_TRIANGLE, 330.0f, 990.0f, 0.6f, 0.5f);
    L->boop  = kb_sound_sweep(KB_WAVE_TRIANGLE, 260.0f, 160.0f, 0.07f, 0.5f);
    /* a little C-major arpeggio for the music bus */
    static const float notes[8] = { 523.25f, 659.25f, 783.99f, 1046.5f, 783.99f, 659.25f, 587.33f, 493.88f };
    for (int i = 0; i < 8; i++) L->notes[i] = kb_sound_tone(KB_WAVE_TRIANGLE, notes[i], 0.22f, 0.35f);
    L->music_step = 0; L->music_timer = 0; L->music_voice = 0;
    return true;
}

static void lab_update(void *u) {
    palette_lab *L = (palette_lab *)u;
    L->frames++;
    if (kb_btnp(KB_BTN_START)) L->paused = !L->paused;
    if (kb_btnp(KB_BTN_SELECT)) L->hud = !L->hud;
    if (L->fade_t < 0.0f) {
        int n = kb_theme_count();
        if (kb_btn_repeat(KB_BTN_R)) { L->theme = (L->theme + 1) % n; kb_palette_set(kb_theme_get(L->theme)); kb_audio_play(L->blip, KB_BUS_SFX, 1.0f, 0.3f, false); }
        if (kb_btn_repeat(KB_BTN_L)) { L->theme = (L->theme + n - 1) % n; kb_palette_set(kb_theme_get(L->theme)); kb_audio_play(L->blip, KB_BUS_SFX, 1.0f, -0.3f, false); }
        if (kb_btnp(KB_BTN_C)) { L->fade_t = 0.0f; kb_audio_play(L->rise, KB_BUS_SFX, 1.0f, 0.0f, false); }
    }
    if (kb_btnp(KB_BTN_A)) {
        if (L->cycle_handle < 0) L->cycle_handle = kb_palette_cycle_add(1, 3, 8, 1);
        else { kb_palette_cycle_remove(L->cycle_handle); L->cycle_handle = -1; kb_palette_map_reset(); }
        kb_audio_play(L->chirp, KB_BUS_SFX, 1.0f, 0.0f, false);
    }
    if (kb_btnp(KB_BTN_B)) L->music = !L->music;
    if (L->music && --L->music_timer <= 0) {
        L->music_timer = 15;   /* 4 notes per second */
        L->music_voice = kb_audio_play(L->notes[L->music_step], KB_BUS_MUSIC, 0.8f, 0.0f, false);
        L->music_step = (L->music_step + 1) % 8;
    }

    if (L->fade_t >= 0.0f) {
        int next = (L->theme + 1) % kb_theme_count();
        L->fade_t += 1.0f / 45.0f;
        if (L->fade_t >= 1.0f) { L->theme = next; kb_palette_set(kb_theme_get(next)); L->fade_t = -1.0f; }
        else { kb_palette f; kb_palette_lerp(kb_theme_get(L->theme), kb_theme_get(next), L->fade_t, &f); kb_palette_set(&f); }
    }
    if (L->paused) return;

    if (kb_btn(KB_BTN_LEFT))  L->vx -= 0.08f;
    if (kb_btn(KB_BTN_RIGHT)) L->vx += 0.08f;
    if (kb_btn(KB_BTN_UP))    L->vy -= 0.08f;
    if (kb_btn(KB_BTN_DOWN))  L->vy += 0.08f;
    if (L->vx > 3) L->vx = 3;
    if (L->vx < -3) L->vx = -3;
    if (L->vy > 3) L->vy = 3;
    if (L->vy < -3) L->vy = -3;
    L->x += L->vx; L->y += L->vy;
    bool bounced = false;
    if (L->x < 12)  { L->x = 12;  L->vx = -L->vx; bounced = true; }
    if (L->x > 128) { L->x = 128; L->vx = -L->vx; bounced = true; }
    if (L->y < 66)  { L->y = 66;  L->vy = -L->vy; bounced = true; }
    if (L->y > 142) { L->y = 142; L->vy = -L->vy; bounced = true; }
    if (bounced) kb_audio_play(L->boop, KB_BUS_SFX, 0.6f, (L->x - 70.0f) / 70.0f, false);
    L->angle += 0.035f;
}

static void lab_draw(void *u) {
    palette_lab *L = (palette_lab *)u;
    char buf[64];
    kb_cls(0);

    /* header */
    kb_rectfill(0, 0, 240, 15, 1);
    kb_hline(0, 239, 15, 2);
    kb_text_centered("\x7f KIRABAKO \x7f", 120, 4, 4);

    /* theme selector */
    snprintf(buf, sizeof buf, "\x82L  %s %d/%d  R\x83", kb_palette_get()->name, L->theme + 1, kb_theme_count());
    kb_text_centered(buf, 120, 19, 3);

    /* five swatches */
    for (int i = 0; i < KB_PALETTE_SIZE; i++) {
        int x = 8 + i * 46;
        kb_rectfill(x, 30, 40, 22, (kb_color)i);
        kb_rect(x, 30, 40, 22, i == 0 ? 2 : 0);
        snprintf(buf, sizeof buf, "%d", i);
        kb_text(buf, x + 3, 33, i <= 1 ? 4 : 0);
        kb_rgb c = kb_palette_get()->colors[i];
        snprintf(buf, sizeof buf, "%02X%02X%02X", c.r, c.g, c.b);
        kb_text(buf, x + 2, 43, i <= 1 ? 4 : 0);
    }

    /* playfield */
    kb_rectfill(8, 58, 224, 104, 1);
    kb_rect(8, 58, 224, 104, 2);
    kb_clip(9, 59, 222, 102);
    for (int i = 0; i <= 8; i++) kb_line(14, 156, 14 + i * 12, 64, i & 1 ? 2 : 3);       /* line fan */
    kb_trifill(150, 150, 172, 104, 194, 150, 2);
    kb_circ(212, 80, 14, 4);
    kb_circfill(212, 80, 8, 3);
    kb_fillp(kb_dither_pattern(8), 0);                                                     /* 50% pattern */
    kb_rectfill(196, 112, 30, 40, 3);
    kb_fillp_reset();
    kb_blit_scaled(L->mochi, 0, 0, 16, 16, 100, 118, 32, 32, 0);
    kb_blit_rotated(L->mochi, 0, 0, 16, 16, 172.0f, 132.0f, L->angle, 1.6f, 0);
    kb_blit(L->mochi, 0, 0, 16, 16, (int)L->x, (int)L->y, L->vx < 0 ? KB_FLIP_H : 0);
    kb_clip_reset();

    /* ordered-dither ramp 0→1→2→3→4 */
    for (int seg = 0; seg < 4; seg++)
        for (int lv = 0; lv < 8; lv++) {
            kb_fillp(kb_dither_pattern(lv * 2), (kb_color)(seg + 1));
            kb_rectfill(8 + seg * 56 + lv * 7, 168, 7, 12, (kb_color)seg);
        }
    kb_fillp_reset();
    kb_rect(7, 167, 226, 14, 2);

    /* cycling stripes (A toggles palette cycling over slots 1..3) */
    for (int x = 0; x < 224; x++)
        for (int y = 0; y < 12; y++)
            kb_pset(8 + x, 186 + y, (kb_color)(1 + ((x + y) / 6) % 3));

    /* status */
    const kb_stats *st = kb_get_stats();
    if (st->has_report) {
        snprintf(buf, sizeof buf, "COLORS %d/5 %s  VIOL %u", st->last_report.unique_opaque,
                 st->last_report.ok ? "OK" : "BAD", (unsigned)kb_violations()->total);
        kb_text(buf, 8, 204, 4);
    }
    snprintf(buf, sizeof buf, "A:CYCLE %s C:FADE B:MUSIC %s", L->cycle_handle >= 0 ? "ON " : "OFF", L->music ? "ON" : "OFF");
    kb_text(buf, 8, 214, 3);
    kb_text(L->paused ? "PAUSED  SELECT:HUD" : "START:PAUSE  SELECT:HUD", 8, 224, 2);

    if (L->hud) kb_draw_dev_hud();
}

static void lab_shutdown(void *u) {
    palette_lab *L = (palette_lab *)u;
    kb_surface_destroy(L->mochi);
    L->mochi = NULL;
    kb_sound_free(L->blip); kb_sound_free(L->chirp); kb_sound_free(L->rise); kb_sound_free(L->boop);
    for (int i = 0; i < 8; i++) { kb_sound_free(L->notes[i]); L->notes[i] = NULL; }
    L->blip = L->chirp = L->rise = L->boop = NULL;
    kb_palette_cycle_clear();
}

kb_app palette_lab_app(palette_lab *L) {
    kb_app a = { "Palette Lab", L, lab_init, lab_update, lab_draw, lab_shutdown };
    return a;
}

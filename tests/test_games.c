/* Built-in demos and games: every title runs for hundreds of frames under random and scripted input with
 * every frame validated (≤5 colours, no invalid indices, no API colour violations), no leaked surfaces or
 * voices; plus logic tests for Blockfall, Mochi Quest, Deep Delve, Bunker 9 and Star Catcher through their test hooks,
 * the saved records, and the example cartridge Lantern Hop's loudness. */
#include "kb_test.h"
#include "demos.h"
#include "game_util.h"
#include "kb_runtime.h"
#include "os.h"
#include "os_builtins.h"

#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define BM(x) KB_BTN_MASK(KB_BTN_##x)

static int16_t g_mix[2048];

static void step(const kb_app *a, kb_buttons b, bool validate) {
    kb_input_update(b);
    kb_palette_cycle_tick();
    if (a->update) a->update(a->user);
    kb_target(NULL);
    kb_draw_state_reset();
    if (a->draw) a->draw(a->user);
    kb_audio_mix(g_mix, 735);
    if (validate) {
        kb_frame_report r = kbt_frame();
        CHECK(r.ok);
        if (!r.ok) fprintf(stderr, "    frame invalid in %s: %d colours, %u invalid, %u outside\n", a->title, r.unique_opaque,
                           (unsigned)r.invalid_indices, (unsigned)r.outside_palette);
    }
}

static kb_buttons random_buttons(void) {
    /* hold a random direction most of the time, mash face buttons sometimes; never START (pause) */
    static kb_buttons held;
    if (kbt_range(0, 9) == 0) {
        static const int dirs[] = { KB_BTN_UP, KB_BTN_DOWN, KB_BTN_LEFT, KB_BTN_RIGHT, KB_BTN_L, KB_BTN_R };
        held = KB_BTN_MASK(dirs[kbt_range(0, 5)]);
        if (kbt_range(0, 3) == 0) held |= KB_BTN_MASK(KB_BTN_B);
    }
    kb_buttons b = held;
    if (kbt_range(0, 5) == 0) b |= BM(A);
    if (kbt_range(0, 60) == 0) b |= BM(C);
    return b;
}

static void smoke(kb_app (*make)(void), int frames) {
    kb_app a = make();
    int live0 = kb_surface_live_count();
    kb_violations_clear();
    CHECK(!a.init || a.init(a.user));
    for (int f = 0; f < frames; f++) {
        kb_buttons b = random_buttons();
        if (f % 7 == 3 && (f / 7) % 3 == 0) b = 0;   /* release now and then so btnp fires */
        step(&a, b, true);
        if (f % 120 == 60) {   /* briefly toggle overlays (map, pause) and come back */
            step(&a, BM(C), true); step(&a, 0, true); step(&a, BM(C), true); step(&a, 0, true);
            step(&a, BM(START), true); step(&a, 0, true); step(&a, BM(START), true); step(&a, 0, true);
        }
    }
    if (a.shutdown) a.shutdown(a.user);
    kb_audio_stop_all();
    kb_palette_cycle_clear();
    kb_palette_map_reset();
    CHECK_EQ(kb_surface_live_count(), live0);
    CHECK_EQ(kb_violations()->total, 0);
    if (kb_violations()->total) fprintf(stderr, "    %s: %u colour violations\n", a.title, (unsigned)kb_violations()->total);
}

static void test_every_builtin_smoke(void) {
    for (int i = 0; i < os_builtin_count(); i++) {
        const os_builtin *b = os_builtin_get(i);
        kbt_current = b->info.name;
        kb_engine_init();
        smoke(b->make, 600);
    }
    kbt_current = "test_every_builtin_smoke";
}

static void test_registry(void) {
    CHECK_EQ(os_builtin_count(), 12);
    int games = 0, demos = 0;
    for (int i = 0; i < os_builtin_count(); i++) {
        const os_builtin *b = os_builtin_get(i);
        CHECK(b->make != NULL && b->info.icon != NULL);
        CHECK(strlen(b->info.description) > 20);
        for (int r = 0; r < 16; r++) {
            CHECK_EQ(strlen(b->info.icon[r]), 16);
            for (int c = 0; c < 16; c++) { char ch = b->info.icon[r][c]; CHECK(ch == '.' || (ch >= '0' && ch <= '4')); }
        }
        games += !strcmp(b->default_folder, "Games");
        demos += !strcmp(b->default_folder, "Demos");
    }
    CHECK_EQ(games, 5);
    CHECK_EQ(demos, 5);
}

/* ------------------------------------------------------------- Palette Studio */
static int pal_lum(const kb_palette *p, int i) { return (p->colors[i].r * 299 + p->colors[i].g * 587 + p->colors[i].b * 114) / 1000; }

static void test_palette_studio(void) {
    kb_engine_init();
    kb_app a = os_app_palette_studio();
    CHECK(a.init(a.user));
    step(&a, 0, true);
    kb_palette start = *kb_palette_get();
    /* slot 1, red: A once raises it by one, B twice lowers it by one overall */
    step(&a, BM(RIGHT), true); step(&a, 0, true);
    step(&a, BM(A), true); step(&a, 0, true);
    int want = start.colors[1].r < 255 ? start.colors[1].r + 1 : 255;
    CHECK_EQ(kb_palette_get()->colors[1].r, want);
    step(&a, BM(B), true); step(&a, 0, true);
    step(&a, BM(B), true); step(&a, 0, true);
    CHECK_EQ(kb_palette_get()->colors[1].r, start.colors[1].r > 0 ? start.colors[1].r - 1 : 0);
    /* blue channel of slot 1: holding A keeps raising it */
    step(&a, BM(UP), true); step(&a, 0, true);
    int b0 = kb_palette_get()->colors[1].b;
    for (int i = 0; i < 200; i++) step(&a, BM(A), false);
    step(&a, 0, true);
    CHECK(kb_palette_get()->colors[1].b > b0 || b0 == 255);
    /* make slot 1 brighter than everything, then Sort (menu item 5) puts it last */
    for (int i = 0; i < 400; i++) step(&a, BM(A), false);        /* blue up to 255 */
    step(&a, BM(DOWN), false); step(&a, 0, false);                 /* -> red */
    for (int i = 0; i < 400; i++) step(&a, BM(A), false);
    step(&a, BM(DOWN), false); step(&a, 0, false);                 /* -> green */
    for (int i = 0; i < 400; i++) step(&a, BM(A), false);
    step(&a, 0, true);
    CHECK_EQ(kb_palette_get()->colors[1].r, 255); CHECK_EQ(kb_palette_get()->colors[1].g, 255); CHECK_EQ(kb_palette_get()->colors[1].b, 255);
    step(&a, BM(START), true); step(&a, 0, true);
    for (int i = 0; i < 4; i++) { step(&a, BM(DOWN), true); step(&a, 0, true); }
    step(&a, BM(A), true); step(&a, 0, true);
    const kb_palette *p = kb_palette_get();
    for (int i = 0; i < 4; i++) CHECK(pal_lum(p, i) <= pal_lum(p, i + 1));
    CHECK(p->colors[4].r == 255 && p->colors[4].g == 255 && p->colors[4].b == 255);
    /* Save and Export without a data folder: refused politely, nothing breaks */
    step(&a, BM(START), true); step(&a, 0, true);
    step(&a, BM(A), true); step(&a, 0, true);                      /* Save as new */
    step(&a, BM(START), true); step(&a, 0, true);
    for (int i = 0; i < 5; i++) { step(&a, BM(DOWN), true); step(&a, 0, true); }
    step(&a, BM(A), true); step(&a, 0, true);                      /* Export: shows the manifest line */
    step(&a, BM(A), true); step(&a, 0, true);
    /* L/R load built-in themes */
    step(&a, BM(R), true); step(&a, 0, true);
    CHECK(kb_theme_find(kb_palette_get()->name) >= 0);
    for (int i = 0; i < 60; i++) step(&a, (kb_buttons)(i % 7 == 0 ? BM(C) : 0), true);
    a.shutdown(a.user);
    kb_audio_stop_all();
}

/* ------------------------------------------------------------- Blockfall */
static void test_blockfall_logic(void) {
    kb_app a = os_app_blockfall();
    CHECK(a.init(a.user));
    int score, lines;
    bool over;
    blockfall_debug(&score, &lines, &over);
    CHECK_EQ(score, 0); CHECK_EQ(lines, 0); CHECK(!over);
    /* hard-drop pieces forever without moving: the stack reaches the top and the game ends */
    for (int f = 0; f < 4000 && !over; f++) { step(&a, (f & 1) ? BM(UP) : 0, f % 50 == 0); blockfall_debug(&score, &lines, &over); }
    CHECK(over);
    CHECK(score > 0);   /* hard drops score points */
    step(&a, BM(A), true);   /* restart */
    step(&a, 0, true);
    blockfall_debug(&score, &lines, &over);
    CHECK(!over); CHECK_EQ(score, 0);
    /* prepare 4 rows with a one-cell gap in every possible column and keep dropping: lines must clear */
    for (int r = 16; r < 20; r++) blockfall_debug_fill_row(r, 0);
    int cleared = 0;
    for (int f = 0; f < 3000 && !cleared; f++) {
        kb_buttons b = 0;
        if (f % 4 == 1) b = BM(LEFT);          /* slide everything to the wall, then drop */
        if (f % 40 == 30) b = BM(UP);
        if (f % 40 == 15) b = BM(A);
        step(&a, b, false);
        blockfall_debug(&score, &lines, &over);
        cleared = lines;
        if (over) break;
    }
    CHECK(cleared >= 1);
    a.shutdown(a.user);
    kb_audio_stop_all();
}

/* ------------------------------------------------------------- Mochi Quest */
static void test_quest_logic(void) {
    kb_app a = os_app_mochi_quest();
    CHECK(a.init(a.user));
    int scr, hp;
    float px, py, px2, py2;
    bool key, won;
    quest_debug(&scr, &px, &py, &hp, &key, &won);
    CHECK_EQ(scr, 3); CHECK_EQ(hp, 5); CHECK(!key); CHECK(!won);
    /* walk right along the open row: position increases; screen slides to 4 at the edge */
    quest_debug_teleport(3, 120.0f, 104.0f, 3);
    for (int f = 0; f < 140; f++) step(&a, BM(RIGHT), f % 10 == 0);
    quest_debug(&scr, &px2, &py2, NULL, NULL, NULL);
    CHECK_EQ(scr, 4);
    for (int f = 0; f < 30; f++) step(&a, 0, false);
    /* trees block: standing next to the left border tree and walking left does not move into it */
    quest_debug_teleport(0, 1 * 16 + 8.0f, 2 * 16 + 8.0f, 2);
    quest_debug(NULL, &px, &py, NULL, NULL, NULL);
    for (int f = 0; f < 40; f++) step(&a, BM(LEFT), false);
    quest_debug(NULL, &px2, &py2, NULL, NULL, NULL);
    CHECK(px2 >= 16.0f + 5.0f);
    /* the key chest at (10,4) on screen 5: stand below it facing up and press A */
    quest_debug_teleport(5, 10 * 16 + 8.0f, 5 * 16 + 8.0f, 1);
    step(&a, BM(A), true);
    quest_debug(NULL, NULL, NULL, NULL, &key, NULL);
    CHECK(key);
    for (int f = 0; f < 20; f++) step(&a, 0, false);
    /* the gate at (7,4) on screen 2 opens with the key */
    quest_debug_teleport(2, 7 * 16 + 8.0f, 5 * 16 + 8.0f, 1);
    step(&a, BM(A), false);
    for (int f = 0; f < 20; f++) step(&a, 0, false);
    for (int f = 0; f < 60; f++) step(&a, BM(UP), false);   /* through the gate into the cave mouth */
    quest_debug(&scr, NULL, NULL, NULL, NULL, NULL);
    CHECK_EQ(scr, 6);
    /* the Moon Bell chest at (7,1) in the cave */
    quest_debug_teleport(6, 7 * 16 + 8.0f, 2 * 16 + 8.0f, 1);
    step(&a, BM(A), true);
    quest_debug(NULL, NULL, NULL, NULL, NULL, &won);
    CHECK(won);
    for (int f = 0; f < 10; f++) step(&a, 0, true);
    a.shutdown(a.user);
    kb_audio_stop_all();
}

/* ------------------------------------------------------------- Deep Delve */
static void hold_frames(const kb_app *a, kb_buttons b, int n) { for (int i = 0; i < n; i++) step(a, b, i == n - 1); }
static void press(const kb_app *a, kb_buttons b) { step(a, b, false); hold_frames(a, 0, 24); }

static void test_delve_logic(void) {
    kb_app a = os_app_deep_delve();
    CHECK(a.init(a.user));
    delve_debug_god();
    int x, z, dir, hp;
    bool won, dead;
    delve_debug(&x, &z, &dir, &hp, &won, &dead);
    CHECK_EQ(x, 1); CHECK_EQ(z, 1); CHECK_EQ(dir, 1);
    press(&a, BM(UP));                       /* east */
    delve_debug(&x, &z, &dir, NULL, NULL, NULL);
    CHECK_EQ(x, 2); CHECK_EQ(z, 1);
    press(&a, BM(RIGHT));                    /* turn to face south */
    delve_debug(NULL, NULL, &dir, NULL, NULL, NULL);
    CHECK_EQ(dir, 2);
    press(&a, BM(UP));                       /* (2,2) is a wall: bump, no move */
    delve_debug(&x, &z, NULL, NULL, NULL, NULL);
    CHECK_EQ(x, 2); CHECK_EQ(z, 1);
    press(&a, BM(L));                        /* strafe left while facing south = east */
    delve_debug(&x, &z, NULL, NULL, NULL, NULL);
    CHECK_EQ(x, 3); CHECK_EQ(z, 1);
    /* the locked door at (3,7) needs the key: from (4,7) facing west */
    delve_debug_set(4, 7, 3, false, false);
    press(&a, BM(UP));
    delve_debug(&x, &z, NULL, NULL, NULL, NULL);
    CHECK_EQ(x, 4);
    delve_debug_set(4, 7, 3, true, false);
    press(&a, BM(A));                        /* unlock */
    hold_frames(&a, 0, 30);
    press(&a, BM(UP));
    delve_debug(&x, &z, NULL, NULL, NULL, NULL);
    CHECK_EQ(x, 3); CHECK_EQ(z, 7);
    /* fight: keep attacking whatever comes; monsters die eventually */
    int alive0 = delve_debug_alive();
    for (int i = 0; i < 200; i++) press(&a, BM(A));
    for (int i = 0; i < 60; i++) { press(&a, BM(UP)); press(&a, BM(A)); press(&a, BM(RIGHT)); press(&a, BM(A)); }
    CHECK(delve_debug_alive() < alive0);
    /* stairs out need the gem */
    delve_debug_set(2, 5, 3, true, false);
    press(&a, BM(UP));
    delve_debug(NULL, NULL, NULL, NULL, &won, NULL);
    CHECK(!won);
    delve_debug_set(2, 5, 3, true, true);
    press(&a, BM(UP));
    delve_debug(NULL, NULL, NULL, NULL, &won, &dead);
    CHECK(won); CHECK(!dead);
    a.shutdown(a.user);
    kb_audio_stop_all();
}

/* ------------------------------------------------------------- Bunker 9 */
static void test_bunker_logic(void) {
    kb_app a = os_app_bunker9();
    CHECK(a.init(a.user));
    bunker_debug_god();
    float x, z, ang, x2, z2;
    int hp, ammo, kills, ammo2;
    bool won, dead;
    bunker_debug(&x, &z, &ang, &hp, &ammo, &kills, &won, &dead);
    CHECK(fabsf(x - 2.5f) < 1e-4f && fabsf(z - 2.5f) < 1e-4f);
    /* collision: walls are solid with the body radius, open floor is not */
    CHECK(bunker_debug_fits(2.5f, 2.5f));
    CHECK(!bunker_debug_fits(0.5f, 0.5f));
    CHECK(!bunker_debug_fits(1.1f, 2.5f));   /* radius overlaps the west wall */
    /* run north into the wall: we stop short of it */
    bunker_debug_set(2.5f, 2.5f, 0.0f, false);
    for (int f = 0; f < 120; f++) step(&a, BM(UP), f % 30 == 0);
    bunker_debug(&x2, &z2, NULL, NULL, NULL, NULL, NULL, NULL);
    CHECK(z2 < 2.0f && z2 >= 1.0f + 0.2f);
    /* turning changes the angle */
    for (int f = 0; f < 10; f++) step(&a, BM(RIGHT), false);
    bunker_debug(NULL, NULL, &ang, NULL, NULL, NULL, NULL, NULL);
    CHECK(ang > 0.3f);
    /* firing uses ammo */
    bunker_debug(NULL, NULL, NULL, NULL, &ammo, NULL, NULL, NULL);
    for (int f = 0; f < 30; f++) step(&a, BM(A), false);
    bunker_debug(NULL, NULL, NULL, NULL, &ammo2, NULL, NULL, NULL);
    CHECK(ammo2 < ammo && ammo2 >= ammo - 3);
    /* the doors slide: walk east from the start room through the door at (7,3) */
    bunker_debug_set(5.5f, 3.5f, (float)M_PI * 0.5f, false);
    for (int f = 0; f < 120; f++) step(&a, BM(UP), f % 20 == 0);
    bunker_debug(&x2, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
    CHECK(x2 > 8.0f);
    /* the security door at (3,16) stays shut without the keycard */
    bunker_debug_set(5.5f, 16.5f, -(float)M_PI * 0.5f, false);
    for (int f = 0; f < 150; f++) step(&a, BM(UP), false);
    bunker_debug(&x2, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
    CHECK(x2 > 4.0f);
    /* with it, the door opens and the teleporter at (1..2,19) ends the level */
    bunker_debug_set(5.5f, 16.5f, -(float)M_PI * 0.5f, true);
    for (int f = 0; f < 150; f++) step(&a, BM(UP), false);
    bunker_debug(&x2, &z2, NULL, NULL, NULL, NULL, NULL, NULL);
    CHECK(x2 < 3.0f);
    bunker_debug_set(1.5f, 18.6f, (float)M_PI, true);
    for (int f = 0; f < 40; f++) step(&a, BM(UP), f % 10 == 0);
    bunker_debug(NULL, NULL, NULL, NULL, NULL, &kills, &won, &dead);
    CHECK(won); CHECK(!dead);
    a.shutdown(a.user);
    kb_audio_stop_all();
}

static void test_bunker_fight(void) {
    /* the grunt at (10,2) walks up to keep its distance; stand two cells south of it and fire north */
    kb_app a = os_app_bunker9();
    CHECK(a.init(a.user));
    bunker_debug_god();
    int kills = 0;
    bunker_debug_set(10.5f, 4.5f, 0.0f, false);
    for (int f = 0; f < 900 && kills == 0; f++) {
        step(&a, (f % 12) < 6 ? BM(A) : 0, f % 60 == 0);
        bunker_debug(NULL, NULL, NULL, NULL, NULL, &kills, NULL, NULL);
    }
    CHECK(kills >= 1);
    a.shutdown(a.user);
    kb_audio_stop_all();
}

/* ------------------------------------------------------------- playtest findings */
static void tap(const kb_app *a, kb_buttons b) { step(a, b, false); step(a, 0, false); }

static void test_star_catcher(void) {
    kb_app a = os_app_star_catcher();
    CHECK(a.init(a.user));
    int score, misses;
    bool over, paused;
    /* START pauses: nothing falls, nothing is missed */
    tap(&a, BM(START));
    star_debug(NULL, NULL, NULL, &paused);
    CHECK(paused);
    star_debug_drop(false);
    hold_frames(&a, 0, 60);
    star_debug(NULL, &misses, NULL, NULL);
    CHECK_EQ(misses, 0);
    tap(&a, BM(START));
    hold_frames(&a, 0, 5);
    star_debug(NULL, &misses, NULL, &paused);
    CHECK(!paused); CHECK_EQ(misses, 1);
    /* a heart that gets away costs nothing */
    star_debug_drop(true);
    hold_frames(&a, 0, 5);
    star_debug(NULL, &misses, NULL, NULL);
    CHECK_EQ(misses, 1);
    star_debug_drop(false); hold_frames(&a, 0, 5);
    star_debug_drop(false); hold_frames(&a, 0, 5);
    star_debug(&score, &misses, &over, NULL);
    CHECK(over); CHECK_EQ(misses, 3);
    /* mashing A does not skip the result, a press a moment later plays again */
    tap(&a, BM(A));
    star_debug(NULL, NULL, &over, NULL);
    CHECK(over);
    hold_frames(&a, 0, 40);
    tap(&a, BM(A));
    star_debug(NULL, NULL, &over, NULL);
    CHECK(!over);
    a.shutdown(a.user);
    kb_audio_stop_all();
}

/* Star Catcher promises that the next star is never out of reach. A quick one used to overtake a slow one and land with
 * it at the other end of the sky: a player who dashed to every star in time still missed some of the first fifty */
int star_debug_falling(float *basket, float x[], float y[], float vy[], int max);   /* os/apps/mini_apps.c */
static void test_star_catcher_is_fair(void) {
    kb_app a = os_app_star_catcher();
    CHECK(a.init(a.user));
    for (int game = 0; game < 12; game++) {
        int score = 0, misses = 0;
        bool over = false;
        for (int f = 0; f < 6000 && score < 50 && !over; f++) {
            float px, x[8], y[8], vy[8], first = 1e9f, to = 0;
            int n = star_debug_falling(&px, x, y, vy, 8);
            for (int i = 0; i < n; i++) {
                float t = (197 - y[i]) / vy[i];
                if (y[i] < 209 && t < first) { first = t; to = x[i]; }
            }
            kb_buttons b = first > 1e8f ? 0 : to > px + 3 ? BM(RIGHT) | BM(B) : to < px - 3 ? BM(LEFT) | BM(B) : 0;
            step(&a, b, false);
            star_debug(&score, &misses, &over, NULL);
            if (misses) break;
        }
        CHECK_EQ(misses, 0); CHECK_EQ(score, 50);
        /* let the rest fall, look at the result, play again */
        for (int f = 0; f < 6000 && !over; f++) { step(&a, 0, false); star_debug(NULL, NULL, &over, NULL); }
        hold_frames(&a, 0, 40);
        tap(&a, BM(A));
    }
    a.shutdown(a.user);
    kb_audio_stop_all();
}

static void test_sketch_strokes(void) {
    kb_engine_init();
    kb_app a = os_app_sketch_pad();
    CHECK(a.init(a.user));
    /* the fast pen (R) leaves a line without holes: from the middle of the page to the right */
    for (int f = 0; f < 30; f++) step(&a, BM(A) | BM(R) | BM(RIGHT), false);
    step(&a, BM(LEFT) | BM(R), false);
    for (int f = 0; f < 60; f++) step(&a, BM(LEFT) | BM(R), true);   /* take the cursor away */
    int holes = 0;
    for (int x = 124; x < 180; x++) holes += kb_pget(x, 104) != 0;
    CHECK_EQ(holes, 0);
    a.shutdown(a.user);
    kb_audio_stop_all();
}

static void test_blockfall_restart(void) {
    /* a player still turning blocks when the stack tops out gets to see GAME OVER */
    kb_app a = os_app_blockfall();
    CHECK(a.init(a.user));
    bool over = false;
    for (int f = 0; f < 4000 && !over; f++) { step(&a, ((f & 1) ? BM(UP) : 0) | (f % 6 < 2 ? BM(A) : 0), false); blockfall_debug(NULL, NULL, &over); }
    CHECK(over);
    step(&a, 0, false);
    for (int k = 0; k < 5; k++) tap(&a, BM(A));
    blockfall_debug(NULL, NULL, &over);
    CHECK(over);
    hold_frames(&a, 0, 40);
    tap(&a, BM(A));
    blockfall_debug(NULL, NULL, &over);
    CHECK(!over);
    a.shutdown(a.user);
    kb_audio_stop_all();
}

static void test_quest_nap_and_turns(void) {
    kb_app a = os_app_mochi_quest();
    CHECK(a.init(a.user));
    float x0, y0, x1, y1;
    int scr, hp;
    bool key;
    /* RIGHT held, then UP as well: the newest direction wins */
    quest_debug_teleport(3, 120.0f, 120.0f, 3);
    hold_frames(&a, BM(RIGHT), 4);
    quest_debug(NULL, &x0, &y0, NULL, NULL, NULL);
    hold_frames(&a, BM(RIGHT) | BM(UP), 8);
    quest_debug(NULL, &x1, &y1, NULL, NULL, NULL);
    CHECK(y1 < y0 - 5.0f); CHECK(fabsf(x1 - x0) < 0.01f);
    /* the one-tile way through the gate (column 7 of screen 2) can be found from six pixels aside */
    quest_debug_teleport(5, 10 * 16 + 8.0f, 5 * 16 + 8.0f, 1);
    tap(&a, BM(A));
    hold_frames(&a, 0, 20);
    quest_debug_teleport(2, 7 * 16 + 8.0f, 5 * 16 + 8.0f, 1);
    tap(&a, BM(A));                          /* open the gate */
    hold_frames(&a, 0, 20);
    quest_debug_teleport(2, 7 * 16 + 14.0f, 5 * 16 + 8.0f, 1);
    hold_frames(&a, BM(UP), 30);
    quest_debug(&scr, NULL, &y1, NULL, NULL, NULL);
    CHECK(scr == 6 || y1 < 4 * 16 + 8.0f);
    /* the last heart lost: a nap, then on from the meadow with the key */
    hold_frames(&a, 0, 5);
    quest_debug_hurt(99);
    quest_debug(NULL, NULL, NULL, &hp, NULL, NULL);
    CHECK_EQ(hp, 0);
    tap(&a, BM(A));                          /* too early */
    quest_debug(NULL, NULL, NULL, &hp, NULL, NULL);
    CHECK_EQ(hp, 0);
    hold_frames(&a, 0, 45);
    tap(&a, BM(A));
    quest_debug(&scr, NULL, NULL, &hp, &key, NULL);
    CHECK_EQ(scr, 3); CHECK(hp >= 5); CHECK(key);
    a.shutdown(a.user);
    kb_audio_stop_all();
}

static void test_delve_depths(void) {
    kb_app a = os_app_deep_delve();
    CHECK(a.init(a.user));
    delve_debug_god();
    int x, z, dir;
    bool won;
    /* a turn tapped during a step is played after it */
    step(&a, BM(UP), false);
    hold_frames(&a, 0, 3);
    tap(&a, BM(RIGHT));
    hold_frames(&a, 0, 40);
    delve_debug(&x, NULL, &dir, NULL, NULL, NULL);
    CHECK_EQ(x, 2); CHECK_EQ(dir, 2);
    /* the stairs with the gem lead to depth 2: the map mirrored, all monsters back */
    CHECK_EQ(delve_debug_depth(), 1);
    delve_debug_set(2, 5, 3, true, true);
    press(&a, BM(UP));
    delve_debug(NULL, NULL, NULL, NULL, &won, NULL);
    CHECK(won);
    hold_frames(&a, 0, 45);
    press(&a, BM(A));
    delve_debug(&x, &z, &dir, NULL, &won, NULL);
    CHECK(!won); CHECK_EQ(delve_debug_depth(), 2);
    CHECK_EQ(x, 10); CHECK_EQ(z, 1); CHECK_EQ(dir, 3);
    CHECK_EQ(delve_debug_alive(), 6);
    press(&a, BM(UP));                       /* west now */
    delve_debug(&x, NULL, NULL, NULL, NULL, NULL);
    CHECK_EQ(x, 9);
    for (int i = 0; i < 40; i++) step(&a, 0, true);
    a.shutdown(a.user);
    kb_audio_stop_all();
}

static void test_bunker_map_and_end(void) {
    kb_app a = os_app_bunker9();
    CHECK(a.init(a.user));
    float z0, z1;
    bool dead;
    tap(&a, BM(C));                          /* the map holds everything still */
    bunker_debug(NULL, &z0, NULL, NULL, NULL, NULL, NULL, NULL);
    for (int f = 0; f < 20; f++) step(&a, BM(DOWN), true);
    bunker_debug(NULL, &z1, NULL, NULL, NULL, NULL, NULL, NULL);
    CHECK(z0 == z1);
    tap(&a, BM(C));
    /* the trigger does not skip the end screen */
    bunker_debug_kill();
    step(&a, 0, false);
    tap(&a, BM(A));
    bunker_debug(NULL, NULL, NULL, NULL, NULL, NULL, NULL, &dead);
    CHECK(dead);
    for (int f = 0; f < 50; f++) step(&a, 0, true);
    tap(&a, BM(A));
    bunker_debug(NULL, NULL, NULL, NULL, NULL, NULL, NULL, &dead);
    CHECK(!dead);
    a.shutdown(a.user);
    kb_audio_stop_all();
}

/* Best scores live in scores.txt. Runs last: starting the OS gives the whole program a data folder. */
static void test_records(void) {
    CHECK_EQ(gu_record_get("blockfall"), 0);  /* no data folder: nothing kept, nothing broken */
    gu_record_set("blockfall", 5);
    CHECK_EQ(gu_record_get("blockfall"), 0);
    CHECK_EQ(gu_seed("blockfall", 7), 7);
    kb_platform_mkdirs("test_games_data");
    remove("test_games_data/scores.txt");
    os_config cfg = { .data_dir = "test_games_data" };
    kb_app o = os_app(&cfg);
    CHECK(!o.init || o.init(o.user));
    if (o.shutdown) o.shutdown(o.user);
    CHECK_EQ(gu_record_get("blockfall"), 0);
    gu_record_set("blockfall", 1200);
    gu_record_set("blockfall.plays", 3);      /* a longer key with the same start */
    gu_record_set("bunker-9", 99);
    gu_record_set("blockfall", 3400);
    CHECK_EQ(gu_record_get("blockfall"), 3400);
    CHECK_EQ(gu_record_get("blockfall.plays"), 3);
    CHECK_EQ(gu_record_get("bunker-9"), 99);
    CHECK_EQ(gu_record_get("block"), 0);
    uint32_t s1 = gu_seed("blockfall", 7), s2 = gu_seed("blockfall", 7);
    CHECK(s1 != s2); CHECK_EQ(gu_record_get("blockfall.plays"), 5);
    /* a damaged file: other lines are harmless, a wild number counts as none */
    const char *damaged = "\n==\nblockfall=99999999999999\nbunker-9";
    CHECK(os_file_write("test_games_data/scores.txt", damaged, strlen(damaged)));
    CHECK_EQ(gu_record_get("blockfall"), 0); CHECK_EQ(gu_record_get("bunker-9"), 0);
    remove("test_games_data/scores.txt");
}

/* Lantern Hop: the last life was lost again on every frame of the fade, thirty cries on top of each other */
static void test_lantern_hop_loudness(void) {
    char dir[1024], err[200];
    snprintf(dir, sizeof dir, "%s", __FILE__);
    char *t = strstr(dir, "test_games.c");
    CHECK(t != NULL);
    if (!t) return;
    snprintf(t, sizeof dir - (size_t)(t - dir), "../games/cartridges/lantern-hop");
    kb_engine_init();
    kb_cart_result r;
    kb_cart *c = kb_cart_open(dir, &r, err, sizeof err);
    if (!c) { fprintf(stderr, "  %s: %s (skipped: run from the source folder)\n", dir, err); return; }
    kb_session_opts o = kb_session_opts_default();
    o.seed = 7;
    kb_session *s = kb_session_start(c, &o, err, sizeof err);
    CHECK(s != NULL);
    if (!s) return;
    int peak = 0;
    for (int i = 0; i < 700; i++) {           /* walk into the thorns until the game is over */
        kb_input_update(i > 60 ? BM(RIGHT) : i == 20 ? BM(A) : 0);
        kb_session_update(s);
        kb_target(NULL);
        kb_session_draw(s);
        kb_audio_mix(g_mix, 735);
        for (int k = 0; k < 1470; k++) { int v = g_mix[k] < 0 ? -g_mix[k] : g_mix[k]; if (v > peak) peak = v; }
    }
    CHECK(!kb_session_failed(s));
    CHECK(peak > 1000);
    CHECK(peak < 30000);
    kb_session_end(s);
    kb_audio_stop_all();
}

/* one of the example cartridges, from the source folder */
static kb_session *start_example(const char *name, const char *save_dir) {
    char dir[1024], err[200];
    snprintf(dir, sizeof dir, "%s", __FILE__);
    char *t = strstr(dir, "test_games.c");
    CHECK(t != NULL);
    if (!t) return NULL;
    snprintf(t, sizeof dir - (size_t)(t - dir), "../games/cartridges/%s", name);
    kb_engine_init();
    kb_cart_result r;
    kb_cart *c = kb_cart_open(dir, &r, err, sizeof err);
    if (!c) { fprintf(stderr, "  %s: %s (skipped: run from the source folder)\n", dir, err); return NULL; }
    kb_session_opts o = kb_session_opts_default();
    o.seed = 7;
    o.save_dir = save_dir;
    kb_session *s = kb_session_start(c, &o, err, sizeof err);
    CHECK(s != NULL);
    return s;
}
static void run_example(kb_session *s, kb_buttons b) {
    kb_input_update(b);
    kb_session_update(s);
    kb_target(NULL);
    kb_session_draw(s);
    kb_audio_mix(g_mix, 735);
}

/* Lantern Hop from start to end with every spark, the last two of them in the pit before the goal: there was no way out
 * of that pit but a jump across six thorns that two frames in a second allowed */
static void test_lantern_hop_can_be_finished(void) {
    static const struct { kb_buttons b; int from, to; } PLAY[] = {
        { BM(A), 30, 30 }, { BM(A), 50, 53 }, { BM(RIGHT), 50, 214 }, { BM(A), 66, 73 }, { BM(A), 107, 114 },
        { BM(A), 146, 153 }, { BM(LEFT), 215, 230 }, { BM(RIGHT), 234, 309 }, { BM(A), 278, 285 },
        { BM(A), 306, 316 }, { BM(LEFT), 310, 313 }, { BM(RIGHT), 317, 320 }, { BM(LEFT), 321, 324 },
        { BM(RIGHT), 325, 336 }, { BM(LEFT), 337, 340 }, { BM(A), 341, 348 }, { BM(RIGHT), 345, 354 },
        { BM(LEFT), 355, 390 }, { BM(A), 367, 374 }, { BM(LEFT), 393, 400 }, { BM(RIGHT), 404, 474 },
        { BM(A), 428, 431 }, { BM(A), 452, 455 }, { BM(A), 468, 471 }, { BM(A), 510, 510 }, { BM(RIGHT), 530, 636 },
        { BM(A), 538, 545 }, { BM(A), 582, 585 }, { BM(A), 632, 632 }, { BM(LEFT), 637, 664 }, { BM(A), 649, 660 },
        { BM(RIGHT), 665, 856 }, { BM(A), 669, 676 }, { BM(A), 722, 729 }, { BM(A), 772, 783 }, { BM(A), 857, 864 },
        { BM(LEFT), 857, 868 }, { BM(RIGHT), 871, 874 }, { BM(A), 879, 882 }, { BM(LEFT), 879, 890 },
        { BM(RIGHT), 891, 918 }, { BM(A), 895, 902 }, { BM(A), 990, 990 },
    };
    const char *sav = "test_games_data/dev.kirabako.lantern-hop.sav";
    kb_platform_mkdirs("test_games_data");
    remove(sav);
    kb_session *s = start_example("lantern-hop", "test_games_data");
    if (!s) return;
    for (int f = 0; f < 1100; f++) {
        kb_buttons b = 0;
        for (size_t i = 0; i < sizeof PLAY / sizeof *PLAY; i++) if (f >= PLAY[i].from && f <= PLAY[i].to) b |= PLAY[i].b;
        run_example(s, b);
    }
    CHECK(!kb_session_failed(s));
    kb_session_end(s);
    kb_audio_stop_all();
    size_t len = 0;
    char *t = os_file_read(sav, 100, &len);
    CHECK(t != NULL);
    if (t) CHECK(!strcmp(t, "best=810"));   /* 31 sparks, 100 for all of them, 50 for each of three lives; twice */
    free(t);
    remove(sav);
}

/* Dewdrop Maze: A pressed while the title was about to give way to the demo started the demo, not a game */
static void test_dewdrop_start_beats_demo(void) {
    static const int WHEN[] = { 350, 366 };  /* the title starts to give way at 361 */
    for (int k = 0; k < 2; k++) {
        kb_session *s = start_example("dewdrop-maze", NULL);
        if (!s) return;
        for (int f = 0; f < 420; f++) run_example(s, f == WHEN[k] ? BM(A) : 0);
        int lit = 0;                              /* the middle of the status bar: "0", or DEMO / PRESS A */
        for (int y = 12; y < 22; y++) for (int x = 100; x < 140; x++) lit += kb_pget(x, y) == 4;
        CHECK(lit > 0); CHECK(lit < 25);
        CHECK(!kb_session_failed(s));
        kb_session_end(s);
        kb_audio_stop_all();
    }
}

int main(void) {
    RUN(test_registry);
    RUN(test_palette_studio);
    RUN(test_blockfall_logic);
    RUN(test_quest_logic);
    RUN(test_delve_logic);
    RUN(test_bunker_logic);
    RUN(test_bunker_fight);
    RUN(test_star_catcher);
    RUN(test_star_catcher_is_fair);
    RUN(test_sketch_strokes);
    RUN(test_blockfall_restart);
    RUN(test_quest_nap_and_turns);
    RUN(test_delve_depths);
    RUN(test_bunker_map_and_end);
    RUN(test_every_builtin_smoke);
    RUN(test_lantern_hop_loudness);
    RUN(test_lantern_hop_can_be_finished);
    RUN(test_dewdrop_start_beats_demo);
    RUN(test_records);
    CHECK_EQ(kb_audio_active_voices(), 0);
    TEST_MAIN_END();
}

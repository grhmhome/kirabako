/* Golden frames: exact checksums of frames from the 3D renderer, every built-in title and the example Lua
 * cartridges, driven by fixed input. The values were produced on Linux x86_64 (gcc). Matching values on macOS
 * (Apple clang, arm64) and Linux arm64 prove that a game renders bit-identically on every Kirabako.
 *
 * If a change to the engine changes pictures on purpose, run with KB_GOLDEN_PRINT=1 to print the new table,
 * review the screenshots, and paste the table in. */
#define _DEFAULT_SOURCE
#include "kb_test.h"
#include "kb_runtime.h"
#include "os_builtins.h"

#include <stdlib.h>

#ifndef KB_SOURCE_DIR
#error "KB_SOURCE_DIR must point at the source tree"
#endif

typedef struct { const char *name; uint64_t hash; } golden;

/* name → expected checksum (FNV-1a 64 of the indexed frame + the palette in use) */
static const golden GOLDEN[] = {
    { "3d-teapot-gouraud", 0xc997c17051bd7b8cull },
    { "3d-teapot-flat-nodither", 0x6cbfe566ed57b0fdull },
    { "3d-textured-fog", 0xce442e1d8b16c7feull },
    { "3d-billboards", 0xe9a202ee296494e5ull },
    { "2d-rotate-particles", 0x4b7ca000fa5cf912ull },
    { "title-0", 0x4410b53f9cdacef2ull },
    { "title-1", 0x647509c50d7c80a0ull },
    { "title-2", 0x1de535520852d061ull },
    { "title-3", 0x1515e89f7cf6e31eull },
    { "title-4", 0xc64f9bc08bb49474ull },
    { "title-5", 0x3050eb27793860e0ull },
    { "title-6", 0x9fdbfc4d70b3b28eull },
    { "title-7", 0xd50db05d02f14198ull },
    { "title-8", 0x2dcc509c16ef285dull },
    { "title-9", 0xecbc3d870ef5d5bfull },
    { "title-10", 0x63d82f7c28175dddull },
    { "title-11", 0x12e65b5a32c437f2ull },
    { "cart-lantern-hop", 0xd323606e66775d4bull },
    { "cart-dewdrop-maze", 0x1aee5291fc2b4c28ull },
    { "cart-ring-run", 0xb79412ba10b768cdull },
    { "cart-comet-circuit-title", 0x1e604101dad48441ull },
    { "cart-comet-circuit-race", 0xee2b807c6bf8dffcull },
};
#define NGOLDEN ((int)(sizeof GOLDEN / sizeof *GOLDEN))

static bool printing;
static int mismatches;

static uint64_t frame_hash(void) {
    uint64_t h = 1469598103934665603ull;
    const kb_surface *s = kb_get_target();
    for (int y = 0; y < s->h; y++)
        for (int x = 0; x < s->w; x++) { h ^= s->pixels[y * s->pitch + x]; h *= 1099511628211ull; }
    const kb_palette *p = kb_palette_get();
    for (int i = 0; i < KB_PALETTE_SIZE; i++) {
        uint32_t c = ((uint32_t)p->colors[i].r << 16) | ((uint32_t)p->colors[i].g << 8) | p->colors[i].b;
        for (int k = 0; k < 3; k++) { h ^= (c >> (k * 8)) & 0xFF; h *= 1099511628211ull; }
    }
    return h;
}

static void check_golden(const char *name) {
    uint64_t h = frame_hash();
    kb_frame_report r = kbt_frame();
    CHECK(r.ok);
    for (int i = 0; i < NGOLDEN; i++)
        if (!strcmp(GOLDEN[i].name, name)) {
            if (printing) printf("    { \"%s\", 0x%016llxull },\n", name, (unsigned long long)h);
            else if (GOLDEN[i].hash != h) {
                fprintf(stderr, "  %s: got 0x%016llxull, expected 0x%016llxull\n", name, (unsigned long long)h, (unsigned long long)GOLDEN[i].hash);
                mismatches++;
            }
            if (!printing) CHECK(GOLDEN[i].hash == h);
            return;
        }
    fprintf(stderr, "  no golden entry for %s\n", name);
    CHECK(false);
}

/* ------------------------------------------------------------------ scenes */
static void test_3d_scenes(void) {
    kb3d_mesh *tea = kb3d_mesh_teapot(6), *cube = kb3d_mesh_cube(2.0f), *floor = kb3d_mesh_plane(40, 40, 10);
    kb_surface *tex = kb_surface_create(16, 16);
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) tex->pixels[y * tex->pitch + x] = (uint8_t)(((x >> 2) + (y >> 2)) % 5);
    kb_surface *spr = kb_surface_create(8, 8);
    for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) spr->pixels[y * spr->pitch + x] = (x - 4) * (x - 4) + (y - 4) * (y - 4) < 12 ? (uint8_t)(4 - (x + y) % 3) : KB_TRANSPARENT;
    kb_mat4 proj = kb_m4_perspective(1.0f, 1.0f, 0.1f, 60.0f);
    for (int sc = 0; sc < 4; sc++) {
        kb_engine_init();
        kb3d_reset();
        kb_palette_set(kb_theme_get(1));
        float a = 0.7f + (float)sc;
        kb_mat4 view = kb_m4_look_at(kb_v3(kb_sinf(a) * 5.0f, 2.2f, kb_cosf(a) * 5.0f), kb_v3(0, 0.6f, 0), kb_v3(0, 1, 0));
        kb_cls(0);
        if (sc == 2) kb3d_fog(3.0f, 14.0f);
        kb3d_begin(&view, &proj);
        if (sc <= 1) {
            kb3d_material m = kb3d_material_ramp(1, 4);
            m.flat = sc == 1;
            m.no_dither = sc == 1;
            kb_mat4 R = kb_m4_rotate_y(0.3f);
            kb3d_draw(tea, &R, &m);
            check_golden(sc == 0 ? "3d-teapot-gouraud" : "3d-teapot-flat-nodither");
        } else if (sc == 2) {
            kb3d_material fm = kb3d_material_textured(tex), m = fm;
            kb_mat4 F = kb_m4_translate(0, -1, 0);
            kb3d_draw(floor, &F, &fm);
            for (int k = 0; k < 9; k++) {
                kb_mat4 T = kb_m4_translate((float)(k % 3) * 2.5f - 2.5f, 0, (float)(k / 3) * 2.5f - 2.5f), Ry = kb_m4_rotate_y(a + (float)k);
                kb_mat4 M = kb_m4_mul(&T, &Ry);
                kb3d_draw(cube, &M, &m);
            }
            check_golden("3d-textured-fog");
        } else {
            kb3d_material m = kb3d_material_ramp(0, 2);
            kb_mat4 F = kb_m4_translate(0, -1, 0);
            kb3d_draw(floor, &F, &m);
            for (int k = 0; k < 30; k++)
                kb3d_billboard(kb_v3(kb_sinf((float)k) * 3.0f, -1.0f, kb_cosf((float)k * 1.3f) * 3.0f), 0.6f, 0.6f, true, spr, 0, 0, 8, 8, 0.4f + (float)(k % 4) * 0.2f);
            check_golden("3d-billboards");
        }
    }
    /* 2D: rotated and scaled pictures, particles */
    kb_engine_init();
    kb_palette_set(kb_theme_get(2));
    kb_cls(1);
    for (int i = 0; i < 12; i++) kb_blit_rotated(tex, 0, 0, 16, 16, 20.0f + (float)(i % 4) * 60.0f, 30.0f + (float)(i / 4) * 60.0f, (float)i * 0.37f, 1.0f + (float)i * 0.15f, i & 3);
    kb_particles *ps = kb_particles_create(400, 99);
    kb_particle_cfg cfg = kb_particle_cfg_default();
    for (int f = 0; f < 40; f++) {
        if (f % 4 == 0) kb_particles_emit(ps, 120, 200, 30, &cfg);
        kb_particles_update(ps);
    }
    kb_particles_draw(ps);
    check_golden("2d-rotate-particles");
    kb_particles_destroy(ps);
    kb3d_mesh_free(tea); kb3d_mesh_free(cube); kb3d_mesh_free(floor);
    kb_surface_destroy(tex); kb_surface_destroy(spr);
}

static void test_titles(void) {
    CHECK(os_builtin_count() <= 12);
    for (int b = 0; b < os_builtin_count(); b++) {
        const os_builtin *bi = os_builtin_get(b);
        kb_engine_init();
        kb3d_reset();
        kb_app a = bi->make();
        CHECK(!a.init || a.init(a.user));
        static int16_t mix[2048];
        for (int i = 0; i < 240; i++) {
            kb_buttons btn = KB_BTN_MASK(KB_BTN_UP);
            if ((i / 40) % 3 == 1) btn |= KB_BTN_MASK(KB_BTN_RIGHT);
            if (i % 9 == 0) btn |= KB_BTN_MASK(KB_BTN_A);
            if (i == 20 || i == 21) btn |= KB_BTN_MASK(KB_BTN_START);
            kb_input_update(btn);
            if (a.update) a.update(a.user);
            kb_target(NULL);
            kb_draw_state_reset();
            if (a.draw) a.draw(a.user);
            kb_audio_mix(mix, 735);
        }
        char name[32];
        snprintf(name, sizeof name, "title-%d", b);
        check_golden(name);
        if (a.shutdown) a.shutdown(a.user);
        kb_audio_stop_all();
    }
}

static void play_cart(const char *dir, const char *name, const kb_buttons *script, int frames) {
    char err[200];
    kb_cart_result r;
    kb_engine_init();
    kb_cart *c = kb_cart_open(dir, &r, err, sizeof err);
    CHECK(c != NULL);
    if (!c) { fprintf(stderr, "  %s: %s\n", dir, err); return; }
    kb_session_opts o = kb_session_opts_default();
    o.seed = 7;
    kb_session *s = kb_session_start(c, &o, err, sizeof err);
    CHECK(s != NULL);
    if (!s) return;
    static int16_t mix[2048];
    for (int i = 0; i < frames; i++) {
        kb_input_update(script[i]);
        kb_session_update(s);
        kb_target(NULL);
        kb_session_draw(s);
        kb_audio_mix(mix, 735);
    }
    CHECK(!kb_session_failed(s));
    if (kb_session_failed(s)) fprintf(stderr, "  %s: %s\n", name, kb_session_error(s));
    check_golden(name);
    kb_session_end(s);
}

static void test_carts(void) {
    static kb_buttons S[2000];
    char dir[600];
    memset(S, 0, sizeof S);
    S[20] = S[21] = KB_BTN_MASK(KB_BTN_START);
    for (int i = 60; i < 580; i++) S[i] |= KB_BTN_MASK(KB_BTN_RIGHT);
    for (int i = 90; i < 600; i += 70) for (int k = 0; k < 10; k++) S[i + k] |= KB_BTN_MASK(KB_BTN_A);
    snprintf(dir, sizeof dir, "%s/games/cartridges/lantern-hop", KB_SOURCE_DIR);
    play_cart(dir, "cart-lantern-hop", S, 600);
    memset(S, 0, sizeof S);
    S[30] = S[31] = KB_BTN_MASK(KB_BTN_START);
    for (int i = 80; i < 140; i++) S[i] |= KB_BTN_MASK(KB_BTN_LEFT);
    for (int i = 100; i < 200; i++) S[i] |= KB_BTN_MASK(KB_BTN_UP);
    for (int i = 220; i < 300; i++) S[i] |= KB_BTN_MASK(KB_BTN_RIGHT);
    for (int i = 320; i < 400; i++) S[i] |= KB_BTN_MASK(KB_BTN_A);
    snprintf(dir, sizeof dir, "%s/games/cartridges/ring-run", KB_SOURCE_DIR);
    play_cart(dir, "cart-ring-run", S, 450);
    /* Dewdrop Maze's attract mode: the autopilot plays (path finding and all four moths) */
    memset(S, 0, sizeof S);
    snprintf(dir, sizeof dir, "%s/games/cartridges/dewdrop-maze", KB_SOURCE_DIR);
    play_cart(dir, "cart-dewdrop-maze", S, 1000);
    /* Comet Circuit: the attract race behind the title (six rivals, three cameras), then a Grand Prix start:
     * countdown, a rocket start, steering and a drift */
    memset(S, 0, sizeof S);
    snprintf(dir, sizeof dir, "%s/games/cartridges/comet-circuit", KB_SOURCE_DIR);
    play_cart(dir, "cart-comet-circuit-title", S, 900);
    memset(S, 0, sizeof S);
    S[20] = S[21] = KB_BTN_MASK(KB_BTN_A);
    for (int i = 236; i < 900; i++) S[i] |= KB_BTN_MASK(KB_BTN_A);
    for (int i = 300; i < 318; i++) S[i] |= KB_BTN_MASK(KB_BTN_RIGHT);
    for (int i = 420; i < 470; i++) S[i] |= KB_BTN_MASK(KB_BTN_LEFT) | KB_BTN_MASK(KB_BTN_R);
    for (int i = 520; i < 540; i++) S[i] |= KB_BTN_MASK(KB_BTN_RIGHT);
    play_cart(dir, "cart-comet-circuit-race", S, 700);
}

int main(void) {
    printing = getenv("KB_GOLDEN_PRINT") != NULL;
    kb_log_set_stderr(false);
    RUN(test_3d_scenes);
    RUN(test_titles);
    RUN(test_carts);
    if (mismatches) fprintf(stderr, "  %d golden frame(s) differ: this platform renders differently (see the header comment)\n", mismatches);
    TEST_MAIN_END();
}

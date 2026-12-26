/* The core guarantee: the console framebuffer can never show more than five opaque colours,
 * whatever the game does — valid calls, invalid colour arguments, raw memory writes,
 * palette switching, cycling or fades. */
#include "kb_test.h"

static kb_color rnd_color(void) {
    /* mostly valid, sometimes transparent, sometimes garbage */
    uint32_t r = kbt_rand() % 20;
    if (r < 14) return (kb_color)(r % 5);
    if (r < 16) return KB_TRANSPARENT;
    return (kb_color)(5 + kbt_rand() % 250);
}

static int rnd_coord(void) {
    uint32_t r = kbt_rand() % 10;
    if (r < 7) return kbt_range(-40, 280);
    if (r < 9) return kbt_range(-5000, 5000);
    return (kbt_rand() & 1) ? 2147483000 : -2147483000;   /* overflow bait */
}

static void random_op(kb_surface *sprite) {
    int x0 = rnd_coord(), y0 = rnd_coord(), x1 = rnd_coord(), y1 = rnd_coord(), x2 = rnd_coord(), y2 = rnd_coord();
    kb_color c = rnd_color();
    switch (kbt_rand() % 16) {
    case 0: kb_pset(x0, y0, c); break;
    case 1: kb_line(x0, y0, x1, y1, c); break;
    case 2: kb_rect(x0, y0, x1, y1, c); break;
    case 3: kb_rectfill(x0 % 300, y0 % 300, x1 % 300, y1 % 300, c); break;
    case 4: kb_circ(x0 % 300, y0 % 300, kbt_range(-5, 200), c); break;
    case 5: kb_circfill(x0 % 300, y0 % 300, kbt_range(-5, 200), c); break;
    case 6: kb_trifill(x0, y0, x1, y1, x2, y2, c); break;
    case 7: kb_text("Kawaii \x7f 012 ~!", x0 % 300, y0 % 300, c); break;
    case 8: kb_blit(sprite, kbt_range(-4, 20), kbt_range(-4, 20), kbt_range(-4, 30), kbt_range(-4, 30), x0 % 300, y0 % 300, (int)(kbt_rand() % 4)); break;
    case 9: kb_blit_scaled(sprite, 0, 0, 16, 16, x0 % 300, y0 % 300, kbt_range(-3, 400), kbt_range(-3, 400), (int)(kbt_rand() % 4)); break;
    case 10: kb_blit_rotated(sprite, 0, 0, 16, 16, (float)(x0 % 300), (float)(y0 % 300), (float)kbt_range(-700, 700) / 100.0f, (float)kbt_range(-1, 800) / 100.0f, 0); break;
    case 11: kb_fillp((uint16_t)kbt_rand(), rnd_color()); break;
    case 12: kb_draw_pal((kb_color)(kbt_rand() % 7), rnd_color()); break;
    case 13: kb_clip(x0 % 300, y0 % 300, x1 % 300, y1 % 300); break;
    case 14: kb_camera(kbt_range(-300, 300), kbt_range(-300, 300)); break;
    case 15: kb_hline(x0, x1, y0 % 300, c); kb_vline(x0 % 300, y0, y1, c); break;
    }
}

static kb_surface *make_sprite(void) {
    kb_surface *s = kb_surface_create(16, 16);
    for (int i = 0; i < 256; i++) s->pixels[i] = (i % 7 == 0) ? KB_TRANSPARENT : (uint8_t)(i % 5);
    return s;
}

static void test_fuzz_never_exceeds_five(void) {
    kb_surface *spr = make_sprite();
    for (int frame = 0; frame < 300; frame++) {
        if (frame % 50 == 0) kb_palette_set(kb_theme_get(frame / 50 % kb_theme_count()));
        for (int i = 0; i < 120; i++) random_op(spr);
        kb_frame_report r = kbt_frame();
        CHECK(r.unique_opaque <= 5);
        CHECK_EQ(r.invalid_indices, 0);
        CHECK_EQ(r.outside_palette, 0);
        CHECK(r.ok);
        if (!r.ok) break;
    }
    /* garbage colour arguments were rejected and logged */
    CHECK(kb_violations()->total > 0);
    kb_surface_destroy(spr);
}

static void test_raw_framebuffer_corruption_is_contained(void) {
    /* A native game holds a raw pointer and writes nonsense bytes into the framebuffer. */
    kb_surface *fb = kb_screen();
    for (int i = 0; i < KB_SCREEN_W * KB_SCREEN_H; i++) fb->pixels[i] = (uint8_t)(i * 37);
    kb_violations_clear();
    kb_frame_report r = kbt_frame();
    CHECK(r.unique_opaque <= 5);            /* still at most five colours on screen */
    CHECK(r.invalid_indices > 0);           /* ...but the validator flags the bad bytes */
    CHECK(!r.ok);
    CHECK(kb_violations()->count[KB_VSRC_FRAMEBUFFER] > 0);
    CHECK_EQ(r.outside_palette, 0);
}

static void test_every_byte_value_resolves_into_palette(void) {
    /* Exhaustive: all 256 possible byte values. */
    kb_surface *fb = kb_screen();
    for (int i = 0; i < KB_SCREEN_W * KB_SCREEN_H; i++) fb->pixels[i] = (uint8_t)(i & 255);
    for (int t = 0; t < kb_theme_count(); t++) {
        kb_palette_set(kb_theme_get(t));
        kb_frame_report r = kbt_frame();
        CHECK(r.unique_opaque <= 5);
        CHECK_EQ(r.outside_palette, 0);
    }
}

static void test_transparency_is_independent(void) {
    kb_cls(KB_TRANSPARENT);
    kb_frame_report r = kbt_frame();
    CHECK_EQ(r.transparent_pixels, KB_SCREEN_W * KB_SCREEN_H);
    CHECK_EQ(r.unique_opaque, 1);   /* everything shows the backdrop slot */
    CHECK_EQ(r.colors[0], kb_rgb_pack(kb_palette_get()->colors[0]));
    /* transparency does not use up a slot: all five colours + transparent at once */
    for (int i = 0; i < 5; i++) kb_rectfill(i * 40, 0, 40, 120, (kb_color)i);
    r = kbt_frame();
    CHECK(r.transparent_pixels > 0);
    CHECK_EQ(r.unique_opaque, 5);
    CHECK(r.ok);
    /* changing the backdrop slot changes what transparent shows, never adds a colour */
    kb_palette_set_backdrop(3);
    r = kbt_frame();
    CHECK_EQ(r.unique_opaque, 5);
    CHECK_EQ(kbt_argb[200 * KB_SCREEN_W + 10] & 0xFFFFFF, kb_rgb_pack(kb_palette_get()->colors[3]));
}

static void test_palette_switching_changes_rgb_only(void) {
    for (int i = 0; i < 5; i++) kb_rectfill(0, i * 48, 240, 48, (kb_color)i);
    for (int t = 0; t < kb_theme_count(); t++) {
        kb_palette_set(kb_theme_get(t));
        kb_frame_report r = kbt_frame();
        CHECK_EQ(r.unique_opaque, 5);
        CHECK(r.ok);
        for (int i = 0; i < 5; i++)
            CHECK_EQ(kbt_argb[(i * 48 + 1) * KB_SCREEN_W] & 0xFFFFFF, kb_rgb_pack(kb_theme_get(t)->colors[i]));
    }
}

static void test_cycling_and_fades_stay_within_five(void) {
    for (int i = 0; i < 5; i++) kb_rectfill(0, i * 48, 240, 48, (kb_color)i);
    kb_palette_cycle_add(1, 3, 2, 1);
    kb_palette_cycle_add(0, 4, 5, -1);
    for (int f = 0; f < 240; f++) {
        kb_palette_cycle_tick();
        kb_palette mix;
        kb_palette_lerp(kb_theme_get(f % 18), kb_theme_get((f + 1) % 18), (float)(f % 30) / 30.0f, &mix);
        kb_palette_set(&mix);
        kb_frame_report r = kbt_frame();
        CHECK(r.unique_opaque <= 5);
        CHECK(r.ok);
    }
}

static void test_duplicate_palette_colours_are_fine(void) {
    kb_palette mono = kb_palette_make("Mono", 0x000000, 0x000000, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF);
    kb_palette_set(&mono);
    for (int i = 0; i < 5; i++) kb_rectfill(i * 48, 0, 48, 240, (kb_color)i);
    kb_frame_report r = kbt_frame();
    CHECK_EQ(r.unique_opaque, 2);
    CHECK(r.ok);
}

static void test_resolve_ex_uses_given_palette_only(void) {
    kb_surface *s = kb_surface_create(64, 64);
    for (int i = 0; i < 64 * 64; i++) s->pixels[i] = (uint8_t)(i % 7 == 0 ? (int)KB_TRANSPARENT : i % 256);
    static uint32_t out[64 * 64];
    kb_palette p = kb_palette_make("X", 0x010203, 0x040506, 0x070809, 0x0A0B0C, 0x0D0E0F);
    uint8_t map[5] = { 4, 3, 2, 1, 0 };
    uint32_t bad = kb_resolve_argb_ex(s, &p, map, 2, out);
    CHECK(bad > 0);
    uint32_t cols[16];
    int u = kb_count_unique_rgb(out, 64 * 64, cols, NULL, 16);
    CHECK(u <= 5);
    for (int k = 0; k < u; k++) {
        bool in = false;
        for (int i = 0; i < 5; i++) in |= kb_rgb_pack(p.colors[i]) == cols[k];
        CHECK(in);
    }
    CHECK_EQ(out[1] & 0xFFFFFF, 0x0A0B0C);   /* index 1 → map → slot 3 */
    uint8_t badmap[5] = { 9, 9, 9, 9, 9 };    /* invalid map entries fall back to identity */
    kb_resolve_argb_ex(s, &p, badmap, 77, out);
    CHECK_EQ(out[1] & 0xFFFFFF, 0x040506);
    kb_surface_destroy(s);
}

static void test_count_unique_rgb_saturates(void) {
    static uint32_t px[4096];
    for (int i = 0; i < 4096; i++) px[i] = 0xFF000000u | (uint32_t)i * 977u;
    CHECK_EQ(kb_count_unique_rgb(px, 4096, NULL, NULL, 0), 1024);
    for (int i = 0; i < 4096; i++) px[i] = (i & 1) ? 0x00123456 : 0xFF123456;   /* alpha ignored */
    CHECK_EQ(kb_count_unique_rgb(px, 4096, NULL, NULL, 0), 1);
}

int main(void) {
    kb_log_set_stderr(false);
    RUN(test_fuzz_never_exceeds_five);
    RUN(test_raw_framebuffer_corruption_is_contained);
    RUN(test_every_byte_value_resolves_into_palette);
    RUN(test_transparency_is_independent);
    RUN(test_palette_switching_changes_rgb_only);
    RUN(test_cycling_and_fades_stay_within_five);
    RUN(test_duplicate_palette_colours_are_fine);
    RUN(test_count_unique_rgb_saturates);
    RUN(test_resolve_ex_uses_given_palette_only);
    TEST_MAIN_END();
}

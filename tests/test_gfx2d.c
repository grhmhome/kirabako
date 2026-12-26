/* Pixel-exact tests for the 2D primitives, blits, text and draw state. */
#include "kb_test.h"
#include <math.h>
#include <stdlib.h>

static uint8_t px(int x, int y) { return kb_screen()->pixels[y * KB_SCREEN_W + x]; }

static void test_pset_pget_and_bounds(void) {
    kb_cls(0);
    kb_pset(10, 20, 3);
    CHECK_EQ(px(10, 20), 3);
    CHECK_EQ(kb_pget(10, 20), 3);
    kb_pset(-1, 0, 4); kb_pset(240, 0, 4); kb_pset(0, 240, 4); kb_pset(0, -1, 4);
    CHECK_EQ(kbt_count_index(4), 0);
    CHECK_EQ(kb_pget(-1, 5), KB_TRANSPARENT);
    CHECK_EQ(kb_pget(500, 5), KB_TRANSPARENT);
}

static void test_invalid_colors_rejected_by_source(void) {
    kb_cls(1);
    kb_violations_clear();
    kb_pset(5, 5, 5);
    kb_line(0, 0, 100, 100, 9);
    kb_rectfill(0, 0, 50, 50, 200);
    kb_circfill(100, 100, 20, 6);
    kb_trifill(0, 0, 50, 0, 0, 50, 77);
    kb_text("hi", 10, 10, 254);
    kb_cls(5);
    CHECK_EQ(kbt_count_index(1), KB_SCREEN_W * KB_SCREEN_H);   /* nothing was drawn */
    const kb_violation_log *v = kb_violations();
    CHECK_EQ(v->count[KB_VSRC_PSET], 1);
    CHECK_EQ(v->count[KB_VSRC_LINE], 1);
    CHECK_EQ(v->count[KB_VSRC_RECT], 1);
    CHECK_EQ(v->count[KB_VSRC_CIRC], 1);
    CHECK_EQ(v->count[KB_VSRC_TRI], 1);
    CHECK_EQ(v->count[KB_VSRC_TEXT], 1);
    CHECK_EQ(v->count[KB_VSRC_CLS], 1);
    CHECK_EQ(v->total, 7);
    CHECK_EQ(v->last_source, KB_VSRC_CLS);
    CHECK_EQ(v->last_value, 5);
    CHECK(strcmp(kb_vsource_name(KB_VSRC_BLIT), "blit") == 0);
}

static void test_lines(void) {
    kb_cls(0);
    kb_line(0, 0, 9, 0, 2);
    CHECK_EQ(kbt_count_index(2), 10);
    kb_cls(0);
    kb_line(5, 5, 5, 5, 2);
    CHECK_EQ(kbt_count_index(2), 1);
    kb_cls(0);
    kb_line(0, 0, 239, 239, 3);
    CHECK_EQ(kbt_count_index(3), 240);
    CHECK_EQ(px(0, 0), 3); CHECK_EQ(px(239, 239), 3); CHECK_EQ(px(120, 120), 3);
    kb_cls(0);
    kb_line(-1000000, 120, 1000000, 120, 4);     /* clipped, does not take forever */
    CHECK_EQ(kbt_count_index(4), 240);
    kb_cls(0);
    kb_line(-2147483000, -2147483000, 2147483000, 2147483000, 4);
    CHECK(kbt_count_index(4) >= 238 && kbt_count_index(4) <= 240);
}

static void test_rects(void) {
    kb_cls(0);
    kb_rectfill(10, 10, 20, 10, 1);
    CHECK_EQ(kbt_count_index(1), 200);
    kb_cls(0);
    kb_rect(10, 10, 20, 10, 1);
    CHECK_EQ(kbt_count_index(1), 2 * 20 + 2 * 8);
    kb_cls(0);
    kb_rectfill(230, 230, 100, 100, 2);
    CHECK_EQ(kbt_count_index(2), 100);
    kb_cls(0);
    kb_rectfill(0, 0, 0, 10, 2); kb_rectfill(0, 0, -5, 10, 2);
    CHECK_EQ(kbt_count_index(2), 0);
    kb_rectfill(2147483000, 0, 2147483000, 10, 2);
    CHECK_EQ(kbt_count_index(2), 0);
}

static void test_circles(void) {
    kb_cls(0);
    kb_circfill(120, 120, 10, 3);
    int n = kbt_count_index(3);
    CHECK(n > 330 && n < 362);   /* ≈ π·10.5² = 346 */
    CHECK_EQ(px(120, 120), 3); CHECK_EQ(px(130, 120), 3); CHECK_EQ(px(110, 120), 3);
    CHECK_EQ(px(120, 131), 0);
    kb_cls(0);
    kb_circ(120, 120, 10, 2);
    CHECK_EQ(px(130, 120), 2); CHECK_EQ(px(120, 110), 2); CHECK_EQ(px(120, 120), 0);
    kb_cls(0);
    kb_circfill(120, 120, 0, 4);
    CHECK_EQ(kbt_count_index(4), 1);
    kb_circfill(120, 120, 1000000, 4);   /* over the max radius: ignored */
    kb_circ(120, 120, -3, 4);
    CHECK_EQ(kbt_count_index(4), 1);
}

static void test_triangles(void) {
    kb_cls(0);
    kb_trifill(0, 0, 10, 0, 0, 10, 2);
    int n = kbt_count_index(2);
    CHECK(n >= 55 && n <= 66);
    CHECK_EQ(px(0, 0), 2); CHECK_EQ(px(10, 0), 2); CHECK_EQ(px(0, 10), 2);
    CHECK_EQ(px(9, 9), 0);
    kb_cls(0);
    kb_trifill(5, 5, 5, 5, 5, 5, 1);   /* degenerate: single pixel */
    CHECK_EQ(kbt_count_index(1), 1);
}

static void test_clip_and_camera(void) {
    kb_cls(0);
    kb_clip(10, 10, 5, 5);
    kb_cls(1);
    CHECK_EQ(kbt_count_index(1), 25);
    kb_rectfill(0, 0, 240, 240, 2);
    CHECK_EQ(kbt_count_index(2), 25);
    kb_clip_reset();
    kb_cls(0);
    kb_camera(100, 50);
    kb_pset(110, 60, 3);
    CHECK_EQ(px(10, 10), 3);
    CHECK_EQ(kb_pget(110, 60), 3);
    kb_camera(0, 0);
    kb_clip(-50, -50, 60, 60);      /* partially outside the target */
    kb_cls(4);
    CHECK_EQ(kbt_count_index(4), 100);
    kb_clip(300, 300, 10, 10);      /* fully outside */
    kb_cls(1);
    CHECK_EQ(kbt_count_index(1), 0);
}

static void test_draw_pal_and_fillp(void) {
    kb_cls(0);
    kb_draw_pal(2, 4);
    kb_rectfill(0, 0, 10, 10, 2);
    CHECK_EQ(kbt_count_index(4), 100);
    CHECK_EQ(kbt_count_index(2), 0);
    kb_draw_pal_reset();
    kb_violations_clear();
    kb_draw_pal(7, 1);
    kb_draw_pal(1, 9);
    CHECK_EQ(kb_violations()->count[KB_VSRC_DRAWPAL], 2);
    kb_cls(0);
    kb_fillp(0xA5A5, 1);       /* checkerboard */
    kb_rectfill(0, 0, 8, 8, 3);
    CHECK_EQ(kbt_count_index(1), 32);
    CHECK_EQ(kbt_count_index(3), 32);
    kb_cls(0);
    kb_fillp(0xFFFF, KB_TRANSPARENT);   /* every pixel skipped */
    kb_rectfill(0, 0, 8, 8, 3);
    CHECK_EQ(kbt_count_index(3), 0);
    kb_fillp_reset();
    CHECK_EQ(kb_dither_pattern(0), 0);
    CHECK_EQ(kb_dither_pattern(16), 0xFFFF);
    for (int l = 0; l <= 16; l++) {
        int bits = 0;
        uint16_t p = kb_dither_pattern(l);
        for (int b = 0; b < 16; b++) bits += (p >> b) & 1;
        CHECK_EQ(bits, l);
    }
}

static kb_surface *arrow(void) {
    /* 4×2: [1 2 T 3] / [4 T 0 1] */
    const uint8_t idx[8] = { 1, 2, KB_TRANSPARENT, 3, 4, KB_TRANSPARENT, 0, 1 };
    return kb_surface_from_indices(idx, 4, 2);
}

static void test_blit_transparency_and_flip(void) {
    kb_surface *s = arrow();
    CHECK(s != NULL);
    kb_cls(2);
    kb_blit(s, 0, 0, 4, 2, 10, 10, 0);
    CHECK_EQ(px(10, 10), 1); CHECK_EQ(px(11, 10), 2); CHECK_EQ(px(12, 10), 2 /* transparent kept bg */);
    CHECK_EQ(px(13, 10), 3); CHECK_EQ(px(10, 11), 4); CHECK_EQ(px(11, 11), 2); CHECK_EQ(px(12, 11), 0);
    kb_cls(2);
    kb_blit(s, 0, 0, 4, 2, 10, 10, KB_FLIP_H);
    CHECK_EQ(px(10, 10), 3); CHECK_EQ(px(13, 10), 1);
    kb_cls(2);
    kb_blit(s, 0, 0, 4, 2, 10, 10, KB_FLIP_V);
    CHECK_EQ(px(10, 10), 4); CHECK_EQ(px(10, 11), 1);
    kb_cls(2);
    kb_blit(s, -10, -10, 100, 100, 238, 239, 0);   /* clamped source, clipped dest */
    CHECK_EQ(px(238, 239), 1); CHECK_EQ(px(239, 239), 2);
    const uint8_t bad[2] = { 1, 9 };
    CHECK(kb_surface_from_indices(bad, 2, 1) == NULL);
    kb_surface_destroy(s);
}

static void test_blit_scaled_rotated_no_new_indices(void) {
    kb_surface *s = arrow();
    kb_cls(KB_TRANSPARENT);
    kb_blit_scaled(s, 0, 0, 4, 2, 0, 0, 8, 4, 0);
    CHECK_EQ(px(0, 0), 1); CHECK_EQ(px(1, 1), 1); CHECK_EQ(px(2, 0), 2); CHECK_EQ(px(6, 3), 1);
    CHECK_EQ(kbt_count_index(1), 8);   /* exact 2× replication, no filtering */
    /* rotation by 0 at scale 1 is identical to a plain blit */
    kb_cls(0);
    kb_blit_rotated(s, 0, 0, 4, 2, 52.0f, 51.0f, 0.0f, 1.0f, 0);
    CHECK_EQ(px(50, 50), 1); CHECK_EQ(px(53, 50), 3); CHECK_EQ(px(52, 51), 0); CHECK_EQ(px(51, 51), 0);
    /* any rotation/scale only ever writes indices that exist in the source */
    for (int k = 0; k < 64; k++) {
        kb_cls(KB_TRANSPARENT);
        kb_blit_rotated(s, 0, 0, 4, 2, 120.0f, 120.0f, (float)k * 0.21f, 1.0f + (float)k * 0.7f, k & 3);
        kb_frame_report r = kbt_frame();
        CHECK_EQ(r.invalid_indices, 0);
        CHECK(r.unique_opaque <= 5);
    }
    kb_blit_rotated(s, 0, 0, 4, 2, 120.0f, 120.0f, 0.0f / 0.0f, 1.0f, 0);   /* NaN: ignored */
    kb_surface_destroy(s);
}

static void test_text(void) {
    kb_cls(0);
    int w = kb_text("A", 0, 0, 4);
    CHECK_EQ(w, 5);
    CHECK_EQ(kb_text_width("AB"), 11);
    CHECK_EQ(kb_text_width("ABC\nD"), 17);
    CHECK_EQ(kb_text_width(""), 0);
    CHECK_EQ(px(0, 3), 4);    /* crossbar of A */
    CHECK_EQ(px(4, 3), 4);
    CHECK_EQ(px(0, 0), 0);    /* rounded top-left of A */
    kb_cls(0);
    kb_text("\x01\xff", 0, 0, 2);   /* unknown characters render as '?' */
    CHECK(kbt_count_index(2) > 0);
    kb_cls(0);
    kb_text("Hello, Kawaii! 0123456789 \x7f\x84", 2, 100, 3);
    kb_frame_report r = kbt_frame();
    CHECK_EQ(r.unique_opaque, 2);   /* background + text colour only */
    /* UTF-8: an accented letter is one character with an accent over the plain one */
    CHECK_EQ(kb_text_width("\xc3\xa9"), 5);              /* é */
    CHECK_EQ(kb_text_width("d\xc3\xa9j\xc3\xa0"), 23);  /* déjà */
    kb_cls(0);
    kb_text("\xc3\xa9", 0, 0, 4);
    CHECK_EQ(px(3, 0), 4);    /* the accent */
    CHECK_EQ(px(0, 4), 4);    /* the e's bar */
    CHECK_EQ(kb_text_width("\x82\x83"), 11);   /* the console's own signs are still single bytes */
    CHECK_EQ(kb_text_width("\xc3"), 5);         /* half a character: one '?' */
    const char *s = "\xe2\x82\xac!";           /* € */
    CHECK_EQ(kb_text_next(&s), 0x20AC);
    CHECK_EQ(*s, '!');
    int empty = 0, same = 0;
    for (int i = 0; i < kb_font_ext_count(); i++) {
        const uint8_t *g = kb_font_glyph(kb_font_ext_char(i));
        int ink = 0;
        for (int k = 0; k < 8; k++) ink += g[k];
        if (!ink) empty++;
        CHECK_EQ(kb_font_ext_index(kb_font_ext_char(i)), i);
        for (int k = 0; k < i; k++) if (kb_font_ext_char(k) == kb_font_ext_char(i)) same++;
    }
    CHECK(kb_font_ext_count() > 140);
    CHECK_EQ(empty, 0);
    CHECK_EQ(same, 0);
}

static void test_pixel_count(void) {
    kb_gfx_draw_calls_reset();
    kb_cls(0);
    CHECK_EQ((int)kb_gfx_pixels(), 240 * 240);
    kb_rectfill(-10, 0, 20, 10, 1);              /* half of it is off the screen */
    CHECK_EQ((int)kb_gfx_pixels(), 240 * 240 + 100);
    kb_gfx_draw_calls_reset();
    CHECK_EQ((int)kb_gfx_pixels(), 0);
}

static void test_offscreen_target(void) {
    kb_surface *s = kb_surface_create(32, 32);
    CHECK(s != NULL);
    CHECK_EQ(s->pixels[0], KB_TRANSPARENT);
    kb_target(s);
    kb_circfill(16, 16, 6, 2);
    kb_target(NULL);
    kb_cls(0);
    CHECK_EQ(kbt_count_index(2), 0);   /* drawing went to the offscreen surface */
    kb_blit(s, 0, 0, 32, 32, 0, 0, 0);
    CHECK(kbt_count_index(2) > 100);
    CHECK(kb_surface_create(0, 5) == NULL);
    CHECK(kb_surface_create(5000, 5) == NULL);
    kb_surface_destroy(s);
    kb_surface_destroy(kb_screen());   /* must be a no-op */
    kb_pset(1, 1, 1);
    CHECK_EQ(px(1, 1), 1);
}

/* pictures are drawn many pixels at a time: the result must be the one of the plain definition, pixel by pixel */
static void test_blit_matches_plain_drawing(void) {
    kb_rng r;
    kb_rng_seed(&r, 77);
#define RND(n) ((int)(kb_rng_u32(&r) % (unsigned)(n)))
    kb_surface *src = kb_surface_create(70, 41), *a = kb_surface_create(130, 90), *b = kb_surface_create(130, 90);
    int differ = 0;
    for (int run = 0; run < 3000; run++) {
        if (run % 50 == 0) for (int i = 0; i < 70 * 41; i++) { int v = RND(8); src->pixels[i] = v < 5 ? (uint8_t)v : (uint8_t)KB_TRANSPARENT; }
        kb_draw_state_reset();
        kb_target(a);
        kb_color bg = (kb_color)RND(5);
        kb_cls(bg);
        memcpy(b->pixels, a->pixels, 130 * 90);
        kb_color map[5];
        for (int i = 0; i < 5; i++) { map[i] = (kb_color)i; if (run % 3 == 0) { int v = RND(6); map[i] = v < 5 ? (kb_color)v : (kb_color)KB_TRANSPARENT; kb_draw_pal((kb_color)i, map[i]); } }
        int cx = RND(40), cy = RND(30), cw = 1 + RND(120), ch = 1 + RND(80);
        kb_clip(cx, cy, cw, ch);
        int camx = RND(9) - 4, camy = RND(9) - 4;
        kb_camera(camx, camy);
        int sx = RND(50), sy = RND(30), sw = 1 + RND(70 - sx), sh = 1 + RND(41 - sy), dx = RND(170) - 40, dy = RND(120) - 30, flip = RND(4);
        bool scaled = run % 2 != 0;
        int dw = scaled ? 1 + RND(140) : sw, dh = scaled ? 1 + RND(90) : sh;
        if (scaled) kb_blit_scaled(src, sx, sy, sw, sh, dx, dy, dw, dh, flip);
        else kb_blit(src, sx, sy, sw, sh, dx, dy, flip);
        for (int y = 0; y < dh; y++)
            for (int x = 0; x < dw; x++) {
                int tx = dx - camx + x, ty = dy - camy + y;
                if (tx < cx || ty < cy || tx >= cx + cw || ty >= cy + ch || tx < 0 || ty < 0 || tx >= 130 || ty >= 90) continue;
                int u = x * sw / dw, v = y * sh / dh;
                if (flip & KB_FLIP_H) u = sw - 1 - u;
                if (flip & KB_FLIP_V) v = sh - 1 - v;
                uint8_t c = src->pixels[(sy + v) * 70 + sx + u];
                if (c != KB_TRANSPARENT && map[c] != KB_TRANSPARENT) b->pixels[ty * 130 + tx] = map[c];
            }
        differ += memcmp(a->pixels, b->pixels, 130 * 90) != 0;
    }
    CHECK_EQ(differ, 0);
    /* patterned rows too */
    for (int run = 0; run < 300; run++) {
        kb_draw_state_reset();
        kb_target(a);
        kb_cls(0);
        memset(b->pixels, 0, 130 * 90);
        uint16_t pat = (uint16_t)(1 + RND(65535));
        kb_color alt = run % 2 ? (kb_color)RND(5) : (kb_color)KB_TRANSPARENT;
        int x0 = RND(100), y0 = RND(60), w = 1 + RND(30), h = 1 + RND(30);
        kb_fillp(pat, alt);
        kb_rectfill(x0, y0, w, h, 3);
        for (int y = y0; y < y0 + h; y++)
            for (int x = x0; x < x0 + w; x++) {
                bool on = pat & (1u << (15 - ((y & 3) * 4 + (x & 3))));
                if (!on) b->pixels[y * 130 + x] = 3;
                else if (alt != KB_TRANSPARENT) b->pixels[y * 130 + x] = alt;
            }
        differ += memcmp(a->pixels, b->pixels, 130 * 90) != 0;
    }
    CHECK_EQ(differ, 0);
    /* a value that is not a colour is reported and not drawn, wherever in the row it is */
    for (int at = 0; at < 70; at++) {
        memset(src->pixels, 2, 70 * 41);
        src->pixels[at] = 9;
        kb_draw_state_reset();
        kb_target(a);
        kb_cls(1);
        kb_violations_clear();
        kb_blit(src, 0, 0, 70, 1, 0, 0, at & 1 ? KB_FLIP_H : 0);
        int x = at & 1 ? 69 - at : at;
        CHECK_EQ(a->pixels[x], 1);
        CHECK_EQ(a->pixels[x ? x - 1 : 1], 2);
        CHECK_EQ(kb_violations()->total, 1);
    }
    kb_violations_clear();
    /* colours for the screen */
    static uint32_t out[240 * 240];
    kb_target(NULL);
    kb_surface *scr = kb_screen();
    const kb_palette *pal = kb_theme_get(5);
    for (int i = 0; i < 240 * 240; i++) { int v = RND(12); scr->pixels[i] = v < 5 ? (uint8_t)v : v < 11 ? (uint8_t)KB_TRANSPARENT : (uint8_t)RND(255); }
    uint32_t invalid = 0, want = 0;
    for (int i = 0; i < 240 * 240; i++) want += scr->pixels[i] >= 5 && scr->pixels[i] != KB_TRANSPARENT;
    invalid = kb_resolve_argb_ex(scr, pal, NULL, 3, out);
    CHECK_EQ(invalid, want);
    for (int i = 0; i < 240 * 240; i++) differ += out[i] != (0xFF000000u | kb_rgb_pack(pal->colors[scr->pixels[i] < 5 ? scr->pixels[i] : 3]));
    CHECK_EQ(differ, 0);
    memset(scr->pixels, 0, 240 * 240);
    kb_violations_clear();
    kb_surface_destroy(src); kb_surface_destroy(a); kb_surface_destroy(b);
    kb_draw_state_reset();
#undef RND
}

/* Lines, triangles, circles and rectangles are drawn by fast paths; here are the same shapes the slow and plain way,
 * a pixel at a time and with real numbers. Every pixel must agree, with patterns, clipping and a moved camera. */
static void plain_line(int x0, int y0, int x1, int y1, kb_color c) {
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1, dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (;;) {
        kb_pset(x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}
static void plain_row(int x0, int x1, int y, kb_color c) {
    if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
    if (x0 < -400) x0 = -400;
    if (x1 > 700) x1 = 700;
    for (int x = x0; x <= x1; x++) kb_pset(x, y, c);
}
static void plain_tri(const int *p, kb_color c) {
    double x[3] = { p[0], p[2], p[4] }, y[3] = { p[1], p[3], p[5] };
    for (int i = 0; i < 2; i++)
        for (int j = 0; j < 2 - i; j++)
            if (y[j] > y[j + 1]) { double t = y[j]; y[j] = y[j + 1]; y[j + 1] = t; t = x[j]; x[j] = x[j + 1]; x[j + 1] = t; }
    for (double fy = y[0] < -400 ? -400 : y[0]; fy <= y[2] && fy < 700; fy++) {
        double l = y[2] != y[0] ? x[0] + (x[2] - x[0]) * (fy - y[0]) / (y[2] - y[0]) : x[0], r;
        if (fy < y[1] || (fy == y[1] && y[1] != y[0])) r = x[0] + (x[1] - x[0]) * (fy - y[0]) / (y[1] - y[0]);
        else r = y[2] != y[1] ? x[1] + (x[2] - x[1]) * (fy - y[1]) / (y[2] - y[1]) : x[1];
        if (l > r) { double t = l; l = r; r = t; }
        plain_row((int)ceil(l - 1e-9), (int)floor(r + 1e-9), (int)fy, c);
    }
}
static void test_shapes_match_plain_drawing(void) {
    static uint8_t want[KB_SCREEN_W * KB_SCREEN_H];
    uint32_t seed = 12345;
#define RND(n) ((int)((seed = seed * 1664525u + 1013904223u) >> 8) % (int)(n))
    int bad[4] = { 0, 0, 0, 0 };
    for (int round = 0; round < 6000; round++) {
        const int kind = round & 3, size = round % 7 == 0 ? 900 : round % 3 ? 30 : 240;
        int p[6], camx = round % 5 ? 0 : RND(60) - 30, camy = round % 5 ? 0 : RND(60) - 30;
        const int ox = RND(240), oy = RND(240), pat = round % 4 < 2 && round % 8 < 5 ? RND(65536) : 0, alt = RND(3) - 1;
        const int cx = RND(200), cy = RND(200), cw = RND(100) + 1, ch = RND(100) + 1;
        const kb_color c = (kb_color)(1 + RND(4));
        for (int i = 0; i < 6; i++) p[i] = (i & 1 ? oy : ox) + RND(size) - size / 2;
        if (round % 11 == 0) p[3] = p[1];
        if (round % 13 == 0) p[4] = p[2];
        if (round % 97 == 0 && kind == 1) { p[0] *= 900; p[5] *= 1000; }
        if (kind == 0) for (int i = 0; i < 4; i++) p[i] = p[i] < 0 ? 0 : p[i] > 239 ? 239 : p[i];   /* both ends on the screen */
        for (int pass = 0; pass < 2; pass++) {
            kb_draw_state_reset();
            for (int i = 0; i < KB_SCREEN_H; i++) memset(kb_screen()->pixels + i * kb_screen()->pitch, i % 5, KB_SCREEN_W);
            if (kind) { kb_camera(camx, camy); if (round % 3 == 0) kb_clip(cx, cy, cw, ch); }
            if (pat) kb_fillp((uint16_t)pat, alt < 0 ? KB_TRANSPARENT : (kb_color)alt);
            const int r = abs(p[2] - p[0]) / 2;
            switch (kind * 2 + pass) {
            case 0: plain_line(p[0], p[1], p[2], p[3], c); break;
            case 1: kb_line(p[0], p[1], p[2], p[3], c); break;
            case 2: plain_tri(p, c); break;
            case 3: kb_trifill(p[0], p[1], p[2], p[3], p[4], p[5], c); break;
            case 4: for (int y = -r; y <= r; y++) { int d = (int)sqrt((double)(r * r + r - y * y)); plain_row(p[0] - d, p[0] + d, p[1] + y, c); } break;
            case 5: kb_circfill(p[0], p[1], r, c); break;
            case 6: for (int y = 0; y < p[3] - oy + size / 2; y++) if (p[2] - ox + size / 2 > 0) plain_row(p[0], p[0] + p[2] - ox + size / 2 - 1, p[1] + y, c); break;
            default: kb_rectfill(p[0], p[1], p[2] - ox + size / 2, p[3] - oy + size / 2, c); break;
            }
            for (int y = 0; y < KB_SCREEN_H; y++) {
                const uint8_t *row = kb_screen()->pixels + y * kb_screen()->pitch;
                if (pass == 0) memcpy(want + y * KB_SCREEN_W, row, KB_SCREEN_W);
                else if (memcmp(want + y * KB_SCREEN_W, row, KB_SCREEN_W)) { bad[kind]++; break; }
            }
        }
    }
#undef RND
    CHECK_EQ(bad[0], 0);
    CHECK_EQ(bad[1], 0);
    CHECK_EQ(bad[2], 0);
    CHECK_EQ(bad[3], 0);
    kb_draw_state_reset();
}

int main(void) {
    kb_log_set_stderr(false);
    RUN(test_pset_pget_and_bounds);
    RUN(test_invalid_colors_rejected_by_source);
    RUN(test_lines);
    RUN(test_rects);
    RUN(test_circles);
    RUN(test_triangles);
    RUN(test_clip_and_camera);
    RUN(test_draw_pal_and_fillp);
    RUN(test_blit_transparency_and_flip);
    RUN(test_blit_scaled_rotated_no_new_indices);
    RUN(test_text);
    RUN(test_pixel_count);
    RUN(test_offscreen_target);
    RUN(test_blit_matches_plain_drawing);
    RUN(test_shapes_match_plain_drawing);
    TEST_MAIN_END();
}

/* Kirabako graphics demos: two 2D (Dither Plasma, Star Tunnel) and two 3D (Utah Teapot, Ring Garden).
 * All shading beyond five flat colours comes from 4×4 ordered dithering. A toggles dithering in every demo
 * so you can compare against hard colour bands. */
#include "demos.h"
#include "kirabako/kb_math.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static int8_t SIN8[256];   /* sin table, -127..127 */
static void sin_init(void) {
    if (SIN8[64]) return;
    for (int i = 0; i < 256; i++) SIN8[i] = (int8_t)lrintf(kb_sinf((float)i * 2.0f * (float)M_PI / 256.0f) * 127.0f);
}

/* small banner shown for a moment when a setting changes */
static char g_msg[48];
static int  g_msg_t;
static void banner(const char *m) { snprintf(g_msg, sizeof g_msg, "%s", m); g_msg_t = 90; }
static void banner_draw(void) {
    if (g_msg_t <= 0) return;
    g_msg_t--;
    int w = kb_text_width(g_msg) + 10;
    kb_rectfill(120 - w / 2, 4, w, 13, 0);
    kb_rect(120 - w / 2, 4, w, 13, 4);
    kb_text_centered(g_msg, 121, 7, 4);
}

static void theme_keys(int *theme) {
    int n = kb_theme_count();
    if (kb_btnp(KB_BTN_R)) { *theme = (*theme + 1) % n; kb_palette_set(kb_theme_get(*theme)); banner(kb_theme_get(*theme)->name); }
    if (kb_btnp(KB_BTN_L)) { *theme = (*theme + n - 1) % n; kb_palette_set(kb_theme_get(*theme)); banner(kb_theme_get(*theme)->name); }
}

/* ======================================================== Dither Plasma (2D) */
static struct { int t, speed, mode, theme; bool dither, cycle; int cyc; } PL;

static bool pl_init(void *u) {
    (void)u;
    sin_init();
    PL.t = 0; PL.speed = 2; PL.mode = 0; PL.dither = true; PL.cycle = false; PL.cyc = -1;
    PL.theme = kb_theme_find("Neon");
    kb_palette_set(kb_theme_get(PL.theme));
    banner("A DITHER  B CYCLE  C PATTERN");
    return true;
}

static void pl_update(void *u) {
    (void)u;
    PL.t += PL.speed;
    if (kb_btnp(KB_BTN_A)) { PL.dither = !PL.dither; banner(PL.dither ? "DITHER ON" : "DITHER OFF (BANDS)"); }
    if (kb_btnp(KB_BTN_B)) {
        PL.cycle = !PL.cycle;
        if (PL.cycle) PL.cyc = kb_palette_cycle_add(0, 4, 6, 1);
        else { kb_palette_cycle_remove(PL.cyc); kb_palette_map_reset(); }
        banner(PL.cycle ? "PALETTE CYCLING" : "CYCLING OFF");
    }
    if (kb_btnp(KB_BTN_C)) { PL.mode = (PL.mode + 1) % 3; banner(PL.mode == 0 ? "PLASMA" : PL.mode == 1 ? "RIPPLES" : "LATTICE"); }
    if (kb_btn_repeat(KB_BTN_UP) && PL.speed < 8) PL.speed++;
    if (kb_btn_repeat(KB_BTN_DOWN) && PL.speed > 0) PL.speed--;
    theme_keys(&PL.theme);
}

static void pl_draw(void *u) {
    (void)u;
    kb_surface *s = kb_screen();
    int t = PL.t;
    int cx = 120 + SIN8[(t / 2) & 255] * 70 / 127, cy = 120 + SIN8[(t / 3 + 64) & 255] * 70 / 127;
    for (int y = 0; y < KB_SCREEN_H; y++) {
        uint8_t *row = s->pixels + (size_t)y * (size_t)s->pitch;
        for (int x = 0; x < KB_SCREEN_W; x++) {
            int v;
            if (PL.mode == 0)
                v = SIN8[(x * 2 + t) & 255] + SIN8[(y * 3 - t) & 255] + SIN8[((x + y) + t * 2) & 255] +
                    SIN8[((int)(sqrtf((float)((x - cx) * (x - cx) + (y - cy) * (y - cy))) * 4.0f) - t * 3) & 255];
            else if (PL.mode == 1) {
                int d = (int)sqrtf((float)((x - cx) * (x - cx) + (y - cy) * (y - cy)));
                int d2 = (int)sqrtf((float)((x - 240 + cx) * (x - 240 + cx) + (y - 240 + cy) * (y - 240 + cy)));
                v = (SIN8[(d * 6 - t * 4) & 255] + SIN8[(d2 * 5 - t * 3) & 255]) * 2;
            } else
                v = (SIN8[(x * 4 + SIN8[(y * 2 + t) & 255] / 2) & 255] + SIN8[(y * 4 + SIN8[(x * 2 - t) & 255] / 2) & 255]) * 2;
            float level = ((float)v + 508.0f) / 1016.0f * 4.0f;   /* 0..4 */
            if (!PL.dither) level = floorf(level + 0.5f) - 0.4999f;
            row[x] = kb_dither_level(level, x, y, 0, 4);
        }
    }
    banner_draw();
}

static void pl_shutdown(void *u) { (void)u; kb_palette_cycle_clear(); }

/* ========================================================= Star Tunnel (2D) */
#define TN_W KB_SCREEN_W
#define TN_H KB_SCREEN_H
static struct { uint8_t ang[TN_W * TN_H * 4]; uint16_t dist[TN_W * TN_H * 4]; int t, theme; bool dither, ready; float ox, oy, vx, vy; } TN;
/* lookup over a 480×480 field so the centre can wander */

static bool tn_init(void *u) {
    (void)u;
    if (!TN.ready) {
        for (int y = 0; y < TN_H * 2; y++)
            for (int x = 0; x < TN_W * 2; x++) {
                float dx = (float)(x - TN_W), dy = (float)(y - TN_H);
                float r = sqrtf(dx * dx + dy * dy);
                TN.dist[y * TN_W * 2 + x] = (uint16_t)(r < 1 ? 65535 : fminf(65535.0f, 8192.0f / r));
                TN.ang[y * TN_W * 2 + x] = (uint8_t)((kb_atan2f(dy, dx) / (2.0f * (float)M_PI) + 0.5f) * 256.0f);
            }
        TN.ready = true;
    }
    TN.t = 0; TN.dither = true; TN.ox = 0; TN.oy = 0; TN.vx = TN.vy = 0;
    TN.theme = kb_theme_find("Galaxy");
    kb_palette_set(kb_theme_get(TN.theme));
    banner("D-PAD STEER  A DITHER");
    return true;
}

static void tn_update(void *u) {
    (void)u;
    TN.t++;
    float ax = (kb_btn(KB_BTN_RIGHT) ? 0.5f : 0) - (kb_btn(KB_BTN_LEFT) ? 0.5f : 0);
    float ay = (kb_btn(KB_BTN_DOWN) ? 0.5f : 0) - (kb_btn(KB_BTN_UP) ? 0.5f : 0);
    TN.vx = (TN.vx + ax) * 0.92f; TN.vy = (TN.vy + ay) * 0.92f;
    TN.ox += TN.vx; TN.oy += TN.vy;
    if (TN.ox > 100) TN.ox = 100;
    if (TN.ox < -100) TN.ox = -100;
    if (TN.oy > 100) TN.oy = 100;
    if (TN.oy < -100) TN.oy = -100;
    if (kb_btnp(KB_BTN_A)) { TN.dither = !TN.dither; banner(TN.dither ? "DITHER ON" : "DITHER OFF (BANDS)"); }
    theme_keys(&TN.theme);
}

static void tn_draw(void *u) {
    (void)u;
    kb_surface *s = kb_screen();
    int wob_x = (int)(SIN8[(TN.t) & 255] * 40 / 127 + TN.ox), wob_y = (int)(SIN8[(TN.t * 3 / 2 + 64) & 255] * 30 / 127 + TN.oy);
    /* the 480×480 lookup allows the centre to wander at most ±119 px from the middle */
    if (wob_x > 119) wob_x = 119;
    if (wob_x < -119) wob_x = -119;
    if (wob_y > 119) wob_y = 119;
    if (wob_y < -119) wob_y = -119;
    int ox = TN_W / 2 - wob_x, oy = TN_H / 2 - wob_y;
    int spin = TN.t / 2, fly = TN.t * 3;
    for (int y = 0; y < TN_H; y++) {
        uint8_t *row = s->pixels + (size_t)y * (size_t)s->pitch;
        const uint16_t *dr = &TN.dist[(size_t)(y + oy) * TN_W * 2 + (size_t)ox];
        const uint8_t *ar = &TN.ang[(size_t)(y + oy) * TN_W * 2 + (size_t)ox];
        for (int x = 0; x < TN_W; x++) {
            int d = dr[x], a = ar[x];
            int tu = (d + fly) & 63, tv = (a + spin) & 63;
            int texel = ((tu < 32) ^ (tv < 32)) ? 4 : 2;                 /* checker texture */
            if (((tu & 31) < 2) || ((tv & 31) < 2)) texel = 1;            /* grout lines */
            /* d grows towards the vanishing point: full brightness at the rim, black far away */
            float bright = d > 1600 ? 0.0f : 1.0f - (float)d / 1600.0f;
            float level = (float)texel * bright;
            if (!TN.dither) level = floorf(level + 0.5f) - 0.4999f;
            row[x] = kb_dither_level(level, x, y, 0, 4);
        }
    }
    /* stars streaking out of the centre */
    for (int i = 0; i < 40; i++) {
        int a = (i * 47 + TN.t / 3) & 255, life = (i * 13 + TN.t * 2) % 120;
        float r = (float)life * (float)life / 60.0f;
        int sx = TN_W / 2 + wob_x + SIN8[(a + 64) & 255] * (int)r / 127, sy = TN_H / 2 + wob_y + SIN8[a] * (int)r / 127;
        kb_pset(sx, sy, life > 60 ? 4 : 3);
        if (life > 90) kb_pset(sx + 1, sy, 4);
    }
    banner_draw();
}

/* ======================================================== Utah Teapot (3D) */
static struct { kb3d_mesh *mesh; kb_surface *tex; float yaw, pitch, dist, auto_spin; bool ortho, dither, autorot; int shading; } TP;

static kb_surface *checker_tex(int n, kb_color a, kb_color b) {
    kb_surface *t = kb_surface_create(n, n);
    if (!t) return NULL;
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) t->pixels[y * n + x] = (((x / (n / 4)) + (y / (n / 4))) & 1) ? a : b;
    return t;
}

static bool tp_init(void *u) {
    (void)u;
    kb_palette_set(kb_os_palette());   /* spec: the teapot uses the currently selected system colours */
    TP.mesh = kb3d_mesh_teapot(7);
    TP.tex = checker_tex(16, 4, 2);
    if (!TP.mesh || !TP.tex) return false;
    TP.yaw = 0.6f; TP.pitch = 0.35f; TP.dist = 8.0f; TP.ortho = false; TP.dither = true; TP.autorot = true; TP.shading = 0;
    banner("A DITHER  B PROJ  C SHADING");
    return true;
}

static void tp_update(void *u) {
    (void)u;
    if (kb_btn(KB_BTN_LEFT)) TP.yaw -= 0.04f;
    if (kb_btn(KB_BTN_RIGHT)) TP.yaw += 0.04f;
    if (kb_btn(KB_BTN_UP) && TP.pitch < 1.4f) TP.pitch += 0.03f;
    if (kb_btn(KB_BTN_DOWN) && TP.pitch > -1.0f) TP.pitch -= 0.03f;
    if (kb_btn(KB_BTN_L) && TP.dist < 16) TP.dist += 0.1f;
    if (kb_btn(KB_BTN_R) && TP.dist > 4.5f) TP.dist -= 0.1f;
    if (kb_btnp(KB_BTN_A)) { TP.dither = !TP.dither; banner(TP.dither ? "DITHER ON" : "DITHER OFF (BANDS)"); }
    if (kb_btnp(KB_BTN_B)) { TP.ortho = !TP.ortho; banner(TP.ortho ? "ORTHOGRAPHIC" : "PERSPECTIVE"); }
    if (kb_btnp(KB_BTN_C)) { TP.shading = (TP.shading + 1) % 3; banner(TP.shading == 0 ? "SMOOTH SHADING" : TP.shading == 1 ? "FLAT SHADING" : "TEXTURED"); }
    if (kb_btnp(KB_BTN_START)) TP.autorot = !TP.autorot;
    if (TP.autorot) TP.auto_spin += 0.012f;
}

static void tp_draw(void *u) {
    (void)u;
    kb_cls(0);
    for (int y = 150; y < 240; y++) {   /* dithered floor glow */
        float lv = (float)(y - 150) / 90.0f * 1.4f;
        for (int x = 0; x < 240; x++) kb_pset(x, y, kb_dither_level(lv, x, y, 0, 1));
    }
    float cy = kb_cosf(TP.pitch), sy = kb_sinf(TP.pitch);
    kb_vec3 eye = kb_v3(kb_sinf(TP.yaw) * cy * TP.dist, sy * TP.dist + 0.3f, kb_cosf(TP.yaw) * cy * TP.dist);
    kb_mat4 V = kb_m4_look_at(eye, kb_v3(0, 0.1f, 0), kb_v3(0, 1, 0));
    float h = TP.dist * 0.42f;
    kb_mat4 P = TP.ortho ? kb_m4_ortho(-h, h, -h, h, 0.1f, 100.0f) : kb_m4_perspective(0.8f, 1.0f, 0.1f, 100.0f);
    kb3d_begin(&V, &P);
    kb3d_light(kb_v3(-0.6f, 0.9f, 0.5f), 0.12f, 0.88f);
    kb3d_material m = kb3d_material_ramp(1, 4);
    m.two_sided = true;
    m.no_dither = !TP.dither;
    m.flat = TP.shading == 1;
    if (TP.shading == 2) { m.texture = TP.tex; m.ramp_lo = 1; m.tex_steps = 3; }
    kb_mat4 M = kb_m4_rotate_y(TP.auto_spin);
    kb3d_reset_stats();
    kb3d_draw(TP.mesh, &M, &m);
    char b[48];
    snprintf(b, sizeof b, "%u TRIS  %s", (unsigned)kb3d_get_stats()->tris_drawn, TP.ortho ? "ORTHO" : "PERSP");
    kb_text(b, 4, 228, 2);
    banner_draw();
}

static void tp_shutdown(void *u) { (void)u; kb3d_mesh_free(TP.mesh); kb_surface_destroy(TP.tex); TP.mesh = NULL; TP.tex = NULL; }

/* ========================================================= Ring Garden (3D) */
static struct { kb3d_mesh *torus, *cube, *ball, *ground; kb_surface *grass; float t; bool fog, dither; int theme; } RG;

static bool rg_init(void *u) {
    (void)u;
    RG.torus = kb3d_mesh_torus(1.0f, 0.35f, 24, 12);
    RG.cube = kb3d_mesh_cube(1.2f);
    RG.ball = kb3d_mesh_sphere(0.7f, 16, 10);
    RG.ground = kb3d_mesh_plane(60, 60, 30);
    RG.grass = checker_tex(8, 3, 2);
    if (!RG.torus || !RG.cube || !RG.ball || !RG.ground || !RG.grass) return false;
    RG.t = 0; RG.fog = true; RG.dither = true;
    RG.theme = kb_theme_find("Ocean");
    kb_palette_set(kb_theme_get(RG.theme));
    banner("A DITHER  B FOG");
    return true;
}

static void rg_update(void *u) {
    (void)u;
    RG.t += 1.0f / 60.0f;
    if (kb_btnp(KB_BTN_A)) { RG.dither = !RG.dither; banner(RG.dither ? "DITHER ON" : "DITHER OFF (BANDS)"); }
    if (kb_btnp(KB_BTN_B)) { RG.fog = !RG.fog; banner(RG.fog ? "FOG ON" : "FOG OFF"); }
    theme_keys(&RG.theme);
}

static void rg_draw(void *u) {
    (void)u;
    for (int y = 0; y < 240; y++)   /* dithered sky gradient */
        for (int x = 0; x < 240; x++) kb_pset(x, y, kb_dither_level(4.0f - (float)y / 120.0f * 1.8f, x, y, 0, 4));
    float a = RG.t * 0.25f;
    kb_vec3 eye = kb_v3(kb_sinf(a) * 9.0f, 3.2f, kb_cosf(a) * 9.0f);
    kb_mat4 V = kb_m4_look_at(eye, kb_v3(0, 0.8f, 0), kb_v3(0, 1, 0));
    kb_mat4 P = kb_m4_perspective(1.0f, 1.0f, 0.1f, 80.0f);
    kb3d_begin(&V, &P);
    kb3d_light(kb_v3(0.3f, 1.0f, 0.2f), 0.2f, 0.8f);
    kb3d_fog(RG.fog ? 6.0f : 0.0f, RG.fog ? 30.0f : 0.0f);
    kb3d_material g = kb3d_material_textured(RG.grass);
    g.no_dither = !RG.dither; g.tex_steps = 3;
    kb_mat4 I = kb_m4_identity();
    kb3d_draw(RG.ground, &I, &g);
    kb3d_material m = kb3d_material_ramp(0, 4);
    m.no_dither = !RG.dither;
    for (int i = 0; i < 7; i++) {
        float ang = (float)i / 7.0f * 2.0f * (float)M_PI + RG.t * 0.3f, rad = 3.5f + (float)(i & 1) * 2.5f;
        kb_mat4 T = kb_m4_translate(kb_cosf(ang) * rad, 1.0f + 0.4f * kb_sinf(RG.t * 2.0f + (float)i), kb_sinf(ang) * rad);
        kb_mat4 rx = kb_m4_rotate_x(RG.t * (1.0f + (float)i * 0.2f)), ry = kb_m4_rotate_y(RG.t * 0.7f + (float)i);
        kb_mat4 rot = kb_m4_mul(&ry, &rx);
        kb_mat4 M = kb_m4_mul(&T, &rot);
        kb3d_draw(i % 3 == 0 ? RG.cube : i % 3 == 1 ? RG.torus : RG.ball, &M, &m);
    }
    kb_mat4 T = kb_m4_translate(0, 1.6f, 0), spin = kb_m4_rotate_x(RG.t * 0.8f), sc = kb_m4_scale(1.8f, 1.8f, 1.8f);
    kb_mat4 big = kb_m4_mul(&T, &spin);
    big = kb_m4_mul(&big, &sc);
    kb3d_draw(RG.torus, &big, &m);
    kb3d_fog(0, 0);
    banner_draw();
}

static void rg_shutdown(void *u) {
    (void)u;
    kb3d_mesh_free(RG.torus); kb3d_mesh_free(RG.cube); kb3d_mesh_free(RG.ball); kb3d_mesh_free(RG.ground);
    kb_surface_destroy(RG.grass);
    memset(&RG, 0, sizeof RG);
}

/* ------------------------------------------------------------------ apps */
kb_app os_app_plasma(void)   { kb_app a = { "Dither Plasma", NULL, pl_init, pl_update, pl_draw, pl_shutdown }; return a; }
kb_app os_app_tunnel(void)   { kb_app a = { "Star Tunnel", NULL, tn_init, tn_update, tn_draw, NULL }; return a; }
kb_app os_app_teapot(void)   { kb_app a = { "Utah Teapot", NULL, tp_init, tp_update, tp_draw, tp_shutdown }; return a; }
kb_app os_app_rings(void)    { kb_app a = { "Ring Garden", NULL, rg_init, rg_update, rg_draw, rg_shutdown }; return a; }

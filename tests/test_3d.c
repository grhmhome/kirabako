/* kb3d software renderer: depth ordering, culling/winding, near clipping (fuzzed), perspective-correct
 * texturing, billboards, fog, viewports, and the five-colour rule on every rendered frame. */
#include "kb_test.h"

#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static kb_mat4 V, P;

static void cam(kb_vec3 eye, kb_vec3 at) {
    V = kb_m4_look_at(eye, at, kb_v3(0, 1, 0));
    P = kb_m4_perspective(60.0f * (float)M_PI / 180.0f, 1.0f, 0.1f, 100.0f);
    kb3d_begin(&V, &P);
    kb3d_fog(0, 0);
    kb3d_light(kb_v3(0, 0, 1), 0.2f, 0.8f);
}

static void check_frame(void) {
    kb_frame_report r = kbt_frame();
    CHECK(r.ok);
    CHECK(r.unique_opaque <= 5);
    CHECK_EQ(r.invalid_indices, 0);
}

static void test_cube_front_faces_visible(void) {
    kb_target(NULL);
    kb_cls(0);
    cam(kb_v3(0, 0, 5), kb_v3(0, 0, 0));
    kb3d_mesh *c = kb3d_mesh_cube(2.0f);
    CHECK(c != NULL);
    kb3d_material m = kb3d_material_ramp(1, 4);
    kb_mat4 I = kb_m4_identity();
    kb3d_reset_stats();
    kb3d_draw(c, &I, &m);
    /* the +Z face points at the camera and the light: centre must be bright */
    CHECK_EQ(kb_pget(120, 120), 4);
    /* exactly 6 of 12 triangles survive back-face culling (camera on the axis: 2 faces' worth front-facing... only +Z) */
    const kb3d_stats *st = kb3d_get_stats();
    CHECK(st->tris_drawn >= 2 && st->tris_drawn <= 6);
    CHECK(st->tris_culled >= 6);
    CHECK_EQ(kb_pget(2, 2), 0);   /* background untouched */
    check_frame();
    kb3d_mesh_free(c);
}

static void test_sphere_lit_centre_bright(void) {
    kb_target(NULL);
    kb_cls(0);
    cam(kb_v3(0, 0, 4), kb_v3(0, 0, 0));
    kb3d_mesh *s = kb3d_mesh_sphere(1.0f, 24, 16);
    kb3d_material m = kb3d_material_ramp(0, 4);
    kb_mat4 I = kb_m4_identity();
    kb3d_draw(s, &I, &m);
    /* if the winding were inverted the near hemisphere would be culled and we'd see the dark inside */
    CHECK_EQ(kb_pget(120, 120), 4);
    /* from behind with the light still at +Z the visible side is dark */
    kb_cls(0);
    cam(kb_v3(0, 0, -4), kb_v3(0, 0, 0));
    kb3d_light(kb_v3(0, 0, 1), 0.0f, 1.0f);
    kb3d_draw(s, &I, &m);
    CHECK(kb_pget(120, 120) <= 1);
    check_frame();
    kb3d_mesh_free(s);
}

static void test_torus_and_teapot_render(void) {
    kb3d_mesh *t = kb3d_mesh_torus(1.0f, 0.3f, 24, 12), *tp = kb3d_mesh_teapot(6);
    CHECK(t && tp);
    kb_target(NULL);
    kb_cls(0);
    cam(kb_v3(0, 2, 5), kb_v3(0, 0, 0));
    kb3d_material m = kb3d_material_ramp(1, 4);
    kb_mat4 I = kb_m4_identity();
    kb3d_reset_stats();
    kb3d_draw(tp, &I, &m);
    CHECK(kb3d_get_stats()->pixels > 2000);
    kb_mat4 tr = kb_m4_translate(0, 0, -3);
    kb3d_draw(t, &tr, &m);
    check_frame();
    /* shape sanity: handle on -X, spout on +X (regression: lost minus signs mirrored the handle) */
    float minx = 1e9f, maxx = -1e9f, minz = 1e9f, maxz = -1e9f;
    for (int i = 0; i < tp->nv; i++) {
        minx = fminf(minx, tp->v[i].p.x); maxx = fmaxf(maxx, tp->v[i].p.x);
        minz = fminf(minz, tp->v[i].p.z); maxz = fmaxf(maxz, tp->v[i].p.z);
    }
    CHECK(minx < -2.8f && maxx > 3.2f);
    CHECK(minz < -1.9f && maxz > 1.9f);
    /* every patch faces outwards: one-sided and two-sided renders cover the same pixels */
    for (int view = 0; view < 4; view++) {
        float yaw = (float)view * 1.57f + 0.3f;
        uint32_t px[2];
        for (int two = 0; two < 2; two++) {
            kb_cls(0);
            cam(kb_v3(sinf(yaw) * 7.0f, 2.5f - (float)view, cosf(yaw) * 7.0f), kb_v3(0, 0, 0));
            kb3d_material mm = kb3d_material_ramp(4, 4);
            mm.unlit = true; mm.two_sided = two == 1;
            kb3d_draw(tp, &I, &mm);
            px[two] = (uint32_t)kbt_count_index(4);
        }
        CHECK(px[0] > 3000);
        CHECK(px[0] + px[0] / 100 >= px[1]);   /* within 1% (the open lid gap and spout tip) */
    }
    kb3d_mesh_free(t);
    kb3d_mesh_free(tp);
}

static void test_depth_ordering(void) {
    kb3d_mesh *q = kb3d_mesh_plane(4, 4, 1);
    kb_mat4 rx = kb_m4_rotate_x((float)M_PI * 0.5f);   /* +Y normal → +Z, facing the camera */
    kb3d_material nearm = kb3d_material_ramp(4, 4), farm = kb3d_material_ramp(2, 2);
    nearm.unlit = farm.unlit = true;
    for (int order = 0; order < 2; order++) {
        kb_target(NULL);
        kb_cls(0);
        cam(kb_v3(0, 0, 5), kb_v3(0, 0, 0));
        kb_mat4 tn = kb_m4_translate(0, 0, 1), tf = kb_m4_translate(0.5f, 0, -1);
        kb_mat4 mn = kb_m4_mul(&tn, &rx), mf = kb_m4_mul(&tf, &rx);
        if (order == 0) { kb3d_draw(q, &mn, &nearm); kb3d_draw(q, &mf, &farm); }
        else { kb3d_draw(q, &mf, &farm); kb3d_draw(q, &mn, &nearm); }
        CHECK_EQ(kb_pget(120, 120), 4);   /* the near quad wins regardless of draw order */
        float d = kb3d_depth_at(120, 120);
        CHECK(d > -1.0f && d < 1.0f);
        CHECK(isinf(kb3d_depth_at(1, 1)));
        check_frame();
    }
    kb3d_mesh_free(q);
}

static void test_near_clip_and_fuzz(void) {
    /* a floor plane passing under and behind the camera must be clipped, not explode */
    kb3d_mesh *floor = kb3d_mesh_plane(200, 200, 50);
    kb_surface *tex = kb_surface_create(8, 8);
    for (int i = 0; i < 64; i++) tex->pixels[i] = (uint8_t)(((i & 1) ^ ((i >> 3) & 1)) ? 4 : 2);
    kb3d_material m = kb3d_material_textured(tex);
    m.unlit = true;
    kb_target(NULL);
    kb_cls(0);
    cam(kb_v3(0, 0.5f, 0), kb_v3(0, 0.3f, -1));
    kb_mat4 I = kb_m4_identity();
    kb3d_reset_stats();
    kb3d_draw(floor, &I, &m);
    CHECK(kb3d_get_stats()->tris_clipped >= 1);
    CHECK(kb_pget(120, 230) != 0);   /* the floor covers the bottom of the screen */
    CHECK_EQ(kb_pget(120, 10), 0);   /* and not the sky */
    check_frame();
    /* fuzz: random triangles anywhere, including through and behind the eye; nothing may escape 0..4 */
    kb3d_mesh *r = kb3d_mesh_new(3, 1);
    r->idx[0] = 0; r->idx[1] = 1; r->idx[2] = 2;
    kb3d_material mats[3] = { kb3d_material_ramp(0, 4), kb3d_material_textured(tex), kb3d_material_ramp(1, 3) };
    mats[0].two_sided = true; mats[2].flat = true;
    for (int i = 0; i < 4000; i++) {
        if (i % 200 == 0) { kb_cls(0); cam(kb_v3(0, 0, 0), kb_v3(0, 0, -1)); kb3d_fog(i % 400 ? 1.0f : 0.0f, i % 400 ? 8.0f : 0.0f); }
        for (int k = 0; k < 3; k++) {
            float s = (i & 1) ? 1000.0f : 4.0f;
            r->v[k].p = kb_v3(((float)kbt_range(-1000, 1000)) / 1000.0f * s, ((float)kbt_range(-1000, 1000)) / 1000.0f * s,
                              ((float)kbt_range(-1000, 1000)) / 1000.0f * s);
            r->v[k].n = kb_v3_norm(kb_v3((float)kbt_range(-9, 9) + 0.1f, (float)kbt_range(-9, 9), (float)kbt_range(-9, 9)));
            r->v[k].u = (float)kbt_range(-3000, 3000) / 1000.0f; r->v[k].v = (float)kbt_range(-3000, 3000) / 1000.0f;
        }
        if (i % 97 == 0) r->v[1].p = r->v[0].p;   /* degenerate */
        kb3d_draw(r, &I, &mats[i % 3]);
    }
    check_frame();
    CHECK_EQ(kb_violations()->total, 0);
    kb3d_mesh_free(r);
    kb3d_mesh_free(floor);
    kb_surface_destroy(tex);
}

static void test_perspective_correct_texture(void) {
    /* a 2×1 texture: left half colour 1, right half colour 4, on a floor receding into the distance.
     * With perspective-correct mapping the colour boundary is the projection of the centre line x=0,
     * which stays exactly in the middle column; affine mapping would bend it on a tilted quad. */
    kb_surface *tex = kb_surface_create(2, 1);
    tex->pixels[0] = 1; tex->pixels[1] = 4;
    kb3d_mesh *q = kb3d_mesh_plane(4, 40, 1);
    kb3d_material m = kb3d_material_textured(tex);
    m.unlit = true;
    kb_target(NULL);
    kb_cls(0);
    cam(kb_v3(1.0f, 1.0f, 21.0f), kb_v3(1.0f, 0.0f, 0.0f));   /* off-centre: the seam is diagonal on screen */
    kb_mat4 I = kb_m4_identity();
    kb3d_draw(q, &I, &m);
    /* project points on the seam (x=0) at several depths: the texel just left is 1, just right is 4 */
    int checked = 0;
    for (float z = 18.0f; z > -15.0f; z -= 4.0f) {
        float sx, sy, d;
        if (!kb3d_project(kb_v3(0, 0, z), &sx, &sy, &d)) continue;
        int x = (int)floorf(sx), y = (int)floorf(sy);
        if (y < 1 || y > 238 || x < 3 || x > 236) continue;
        CHECK_EQ(kb_pget(x - 2, y), 1);
        CHECK_EQ(kb_pget(x + 2, y), 4);
        checked++;
    }
    CHECK(checked >= 3);
    check_frame();
    kb3d_mesh_free(q);
    kb_surface_destroy(tex);
}

static void test_billboard_depth_and_alpha(void) {
    kb_surface *spr = kb_surface_create(4, 4);
    for (int i = 0; i < 16; i++) spr->pixels[i] = 3;
    spr->pixels[0] = KB_TRANSPARENT;
    kb3d_mesh *wall = kb3d_mesh_plane(10, 10, 1);
    kb_mat4 rx = kb_m4_rotate_x((float)M_PI * 0.5f), t = kb_m4_translate(0, 0, 0), w = kb_m4_mul(&t, &rx);
    kb3d_material wm = kb3d_material_ramp(1, 1);
    wm.unlit = true;
    kb_target(NULL);
    kb_cls(0);
    cam(kb_v3(0, 0, 5), kb_v3(0, 0, 0));
    kb3d_draw(wall, &w, &wm);
    kb3d_billboard(kb_v3(0, 0, 2), 1, 1, false, spr, 0, 0, 4, 4, 1.0f);    /* in front of the wall */
    CHECK_EQ(kb_pget(120, 120), 3);
    kb3d_billboard(kb_v3(1.5f, 0, -2), 1, 1, false, spr, 0, 0, 4, 4, 1.0f); /* behind it: hidden */
    float sx, sy, d;
    CHECK(kb3d_project(kb_v3(1.5f, 0, -2), &sx, &sy, &d));
    CHECK_EQ(kb_pget((int)sx, (int)sy), 1);
    /* bottom-anchored billboard sits on its point */
    kb_cls(0);
    cam(kb_v3(0, 0, 5), kb_v3(0, 0, 0));
    kb3d_billboard(kb_v3(0, 0, 0), 1, 1, true, spr, 0, 0, 4, 4, 1.0f);
    CHECK_EQ(kb_pget(120, 118), 3);
    CHECK_EQ(kb_pget(120, 124), 0);
    check_frame();
    kb3d_mesh_free(wall);
    kb_surface_destroy(spr);
}

static void test_fog_darkens_with_distance(void) {
    kb3d_mesh *q = kb3d_mesh_plane(2, 2, 1);
    kb_mat4 rx = kb_m4_rotate_x((float)M_PI * 0.5f);
    kb3d_material m = kb3d_material_ramp(0, 4);
    m.unlit = true;
    int prev = 5;
    for (int dist = 2; dist <= 14; dist += 4) {
        kb_target(NULL);
        kb_cls(0);
        cam(kb_v3(0, 0, (float)dist), kb_v3(0, 0, 0));
        kb3d_fog(2.0f, 12.0f);
        kb_mat4 I = rx;
        kb3d_draw(q, &I, &m);
        int sum = 0;
        for (int y = 116; y < 124; y++) for (int x = 116; x < 124; x++) sum += kb_pget(x, y);
        CHECK(sum / 64 <= prev);
        prev = sum / 64;
    }
    CHECK_EQ(prev, 0);   /* beyond the fog end: black */
    kb3d_fog(0, 0);
    kb3d_mesh_free(q);
}

static void test_viewport_and_offscreen_target(void) {
    kb_surface *off = kb_surface_create(64, 48);
    kb_target(off);
    kb_cls(0);
    kb3d_viewport(0, 0, 64, 48);
    V = kb_m4_look_at(kb_v3(0, 0, 4), kb_v3(0, 0, 0), kb_v3(0, 1, 0));
    P = kb_m4_perspective(1.0f, 64.0f / 48.0f, 0.1f, 50.0f);
    kb3d_begin(&V, &P);
    kb3d_light(kb_v3(0, 0, 1), 0.3f, 0.7f);
    kb3d_mesh *c = kb3d_mesh_cube(1.5f);
    kb3d_material m = kb3d_material_ramp(1, 4);
    kb_mat4 I = kb_m4_identity();
    kb3d_draw(c, &I, &m);
    CHECK(off->pixels[24 * off->pitch + 32] >= 3);
    CHECK_EQ(off->pixels[0], 0);
    kb_target(NULL);
    /* a top-half viewport on the screen must not touch the bottom half */
    kb_cls(2);
    kb3d_viewport(0, 0, 240, 120);
    cam(kb_v3(0, 0, 1.2f), kb_v3(0, 0, 0));
    kb3d_draw(c, &I, &m);
    int touched = 0;
    for (int y = 120; y < 240; y++) for (int x = 0; x < 240; x++) touched += kb_pget(x, y) != 2;
    CHECK_EQ(touched, 0);
    check_frame();
    kb3d_mesh_free(c);
    kb_surface_destroy(off);
}

static void test_math(void) {
    kb_mat4 a = kb_m4_rotate_y(0.7f), b = kb_m4_rotate_y(-0.7f), c = kb_m4_mul(&a, &b);
    for (int i = 0; i < 16; i++) CHECK(fabsf(c.m[i] - ((i % 5) == 0 ? 1.0f : 0.0f)) < 1e-5f);
    kb_vec3 p = kb_m4_point(&a, kb_v3(1, 0, 0));
    CHECK(fabsf(kb_v3_len(p) - 1.0f) < 1e-5f);
    kb_vec3 x = kb_v3_cross(kb_v3(1, 0, 0), kb_v3(0, 1, 0));
    CHECK(fabsf(x.z - 1.0f) < 1e-6f);
    CHECK_EQ(kb_dither_level(0, 0, 0, 1, 3), 1);
    CHECK_EQ(kb_dither_level(16, 3, 3, 1, 3), 3);
    CHECK(kb3d_mesh_new(0, 1) == NULL);
    CHECK(kb3d_mesh_new(70000, 1) == NULL);
    kb3d_mesh_free(NULL);
}

/* ---------------------------------------------------------------- Milestone 6 additions */
static void test_shade_luts(void) {
    kb3d_shade_lut l;
    kb3d_lut_ramp(&l, 1, 4);
    CHECK_EQ(l.steps, 3);
    CHECK(kb3d_lut_valid(&l));
    CHECK(l.out[0][2] == 1 && l.out[3][0] == 4);
    /* full light is the top level everywhere, no light the bottom level, whatever the dither cell */
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++) {
            CHECK_EQ(kb3d_lut_shade(&l, 1.0f, 0, x, y, true), 4);
            CHECK_EQ(kb3d_lut_shade(&l, 0.0f, 0, x, y, true), 1);
            CHECK_EQ(kb3d_lut_shade(&l, NAN, 0, x, y, true), 1);
            CHECK_EQ(kb3d_lut_shade(&l, 7.0f, 0, x, y, true), 4);
        }
    /* in between, the 4×4 cell mixes the two neighbouring levels in the right proportion */
    for (int q = 0; q <= 48; q++) {
        float I = (float)q / 48.0f;
        int sum = 0;
        for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) sum += kb3d_lut_shade(&l, I, 0, x, y, true) - 1;
        float mean = (float)sum / 16.0f, want = I * 3.0f;
        CHECK(fabsf(mean - want) <= 1.0f / 16.0f + 1e-4f);
    }
    /* textures: darker light removes whole steps, never below the floor */
    kb3d_lut_texture(&l, 3, 1);
    CHECK(l.out[3][4] == 4 && l.out[2][4] == 3 && l.out[0][4] == 1 && l.out[0][2] == 1 && l.out[3][0] == 1);
    kb3d_lut_texture(&l, 99, 0);
    CHECK_EQ(l.steps, KB3D_MAX_STEPS);
    l.out[2][3] = 7;
    CHECK(!kb3d_lut_valid(&l));
    CHECK(!kb3d_lut_valid(NULL));
    /* a custom table drives a material: "glow" never darker than 3 */
    kb3d_shade_lut glow = { 2, { { 3, 3, 3, 3, 3 }, { 3, 3, 3, 3, 4 }, { 4, 4, 4, 4, 4 } } };
    kb_target(NULL);
    kb_cls(0);
    cam(kb_v3(0, 0, 4), kb_v3(0, 0, 0));
    kb3d_light(kb_v3(1, 0, 0), 0.0f, 1.0f);   /* lit from the side: the facing hemisphere gets almost no light */
    kb3d_mesh *sph = kb3d_mesh_sphere(1.2f, 24, 16);
    kb3d_material m = kb3d_material_ramp(0, 4);
    m.lut = &glow;
    m.ramp_hi = 4;
    kb3d_draw(sph, NULL, &m);
    int below3 = 0, drawn = 0;
    for (int y = 60; y < 180; y++) for (int x = 60; x < 180; x++) { kb_color c = kb_pget(x, y); if (c != 0) { drawn++; if (c < 3) below3++; } }
    CHECK(drawn > 5000);
    CHECK_EQ(below3, 0);
    check_frame();
    /* an invalid custom table is refused (violation logged) and the ramp is used instead */
    kb3d_shade_lut bad = glow;
    bad.out[0][0] = 9;
    m.lut = &bad;
    uint32_t before = kb_violations()->total;
    kb_cls(0);
    kb3d_begin(&V, &P);
    kb3d_draw(sph, NULL, &m);
    CHECK(kb_violations()->total > before);
    check_frame();
    kb_violations_clear();
    kb3d_mesh_free(sph);
}

static void test_flat_constant_path_matches(void) {
    /* flat untextured triangles use precomputed dither cells: same picture as per-pixel shading with fog
     * disabled through a tiny far fog (which forces the per-pixel path) */
    kb3d_mesh *cube = kb3d_mesh_cube(2.0f);
    kb3d_material m = kb3d_material_ramp(0, 4);
    m.flat = true;
    static uint8_t a[KB_SCREEN_W * KB_SCREEN_H], b[KB_SCREEN_W * KB_SCREEN_H];
    for (int pass = 0; pass < 2; pass++) {
        kb_target(NULL);
        kb_cls(0);
        cam(kb_v3(3, 2.5f, 4), kb_v3(0, 0, 0));
        if (pass == 1) kb3d_fog(1000.0f, 2000.0f);   /* fog on but never reached: factor 1 */
        kb_mat4 R = kb_m4_rotate_y(0.4f);
        kb3d_draw(cube, &R, &m);
        memcpy(pass ? b : a, kb_get_target()->pixels, sizeof a);
    }
    int diff = 0;
    for (size_t i = 0; i < sizeof a; i++) diff += a[i] != b[i];
    CHECK(diff < 40);   /* only float rounding of the light value may flip a handful of threshold pixels */
    kb3d_fog(0, 0);
    kb3d_mesh_free(cube);
}

static void test_guard_band_and_watertight(void) {
    /* a triangle reaching a million pixels off screen is clipped to the guard band and still fills the view */
    kb3d_mesh *m = kb3d_mesh_new(3, 1);
    m->v[0].p = kb_v3(-1e4f, -1e4f, -5); m->v[1].p = kb_v3(1e4f, -1e4f, -5); m->v[2].p = kb_v3(0, 1e4f, -5);
    for (int i = 0; i < 3; i++) m->v[i].n = kb_v3(0, 0, 1);
    m->idx[0] = 0; m->idx[1] = 1; m->idx[2] = 2;
    kb_target(NULL);
    kb_cls(0);
    V = kb_m4_identity();
    P = kb_m4_perspective(1.0f, 1.0f, 0.1f, 100.0f);
    kb3d_begin(&V, &P);
    kb3d_light(kb_v3(0, 0, 1), 1.0f, 0.0f);
    kb3d_material mat = kb3d_material_ramp(4, 4);
    kb3d_draw(m, NULL, &mat);
    CHECK_EQ(kbt_count_index(4), KB_SCREEN_W * KB_SCREEN_H);
    kb3d_mesh_free(m);
    /* a fan of thin triangles around a centre: exact edges → every pixel covered exactly once */
    int N = 97;
    m = kb3d_mesh_new(N + 1, N);
    m->v[0].p = kb_v3(0.013f, -0.021f, -3);
    for (int i = 0; i < N; i++) {
        float a = (float)i / (float)N * 6.2831853f;
        m->v[i + 1].p = kb_v3(kb_cosf(a) * 1.3f, kb_sinf(a) * 1.3f, -3);
    }
    for (int i = 0; i <= N; i++) m->v[i].n = kb_v3(0, 0, 1);
    for (int i = 0; i < N; i++) { m->idx[i * 3] = 0; m->idx[i * 3 + 1] = (uint16_t)(1 + i); m->idx[i * 3 + 2] = (uint16_t)(1 + (i + 1) % N); }
    kb_cls(0);
    kb3d_begin(&V, &P);
    kb3d_reset_stats();
    kb3d_draw(m, NULL, &mat);
    uint32_t written = kb3d_get_stats()->pixels;
    int lit = kbt_count_index(4);
    CHECK(lit > 10000);
    CHECK_EQ((int)written, lit);   /* no pixel written twice (no overlap), and the depth test never had to reject */
    /* no gaps: every pixel inside the polygon's inner circle is covered */
    int holes = 0;
    float sx0, sy0, sx1, sy1;
    kb3d_project(kb_v3(0, 0, -3), &sx0, &sy0, NULL);
    kb3d_project(kb_v3(1.2f, 0, -3), &sx1, &sy1, NULL);
    float rr = (sx1 - sx0) * 0.95f;
    for (int y = 0; y < KB_SCREEN_H; y++)
        for (int x = 0; x < KB_SCREEN_W; x++) {
            float dx = (float)x + 0.5f - sx0, dy = (float)y + 0.5f - sy0;
            if (dx * dx + dy * dy < rr * rr && kb_pget(x, y) != 4) holes++;
        }
    CHECK_EQ(holes, 0);
    kb3d_mesh_free(m);
    kb3d_reset();
}

static const char OBJ_QUAD[] =
    "# a unit quad and a triangle\n"
    "o thing\n"
    "v 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\n"
    "vt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\n"
    "vn 0 0 1\n"
    "usemtl whatever\ns off\n"
    "f 1/1/1 2/2/1 3/3/1 4/4/1\n"
    "f -4//1 -3//1 -1//1\n";

static void test_obj_loader(void) {
    char err[120];
    kb3d_mesh *m = kb3d_mesh_load_obj(OBJ_QUAD, sizeof OBJ_QUAD - 1, err, sizeof err);
    if (!m) fprintf(stderr, "  obj: %s\n", err);
    CHECK(m != NULL);
    if (!m) return;
    CHECK_EQ(m->ntri, 3);          /* quad → 2 triangles, plus one */
    CHECK_EQ(m->nv, 4 + 3);        /* uv'd corners, then three corners without uv */
    CHECK(m->v[0].v == 1.0f && m->v[2].v == 0.0f);   /* v flipped */
    CHECK(fabsf(m->v[0].n.z - 1.0f) < 1e-6f);
    kb_vec3 a, b;
    kb3d_mesh_bounds(m, &a, &b);
    CHECK(a.x == 0 && b.x == 1 && b.y == 1 && a.z == 0);
    kb3d_mesh_free(m);
    /* no normals → computed, pointing out of a counter-clockwise face */
    const char *tri = "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n";
    m = kb3d_mesh_load_obj(tri, strlen(tri), err, sizeof err);
    CHECK(m && fabsf(m->v[0].n.z - 1.0f) < 1e-6f);
    kb3d_mesh_free(m);
    /* CRLF, tabs, extra values after x y z (some exporters add vertex colours) are ignored */
    const char *crlf = "v 0 0 0 0.5 0.5 0.5\r\nv\t1 0 0\r\nv 0 1 0 # top\r\nf 1 2 3";
    m = kb3d_mesh_load_obj(crlf, strlen(crlf), err, sizeof err);
    CHECK(m != NULL && m->ntri == 1);
    kb3d_mesh_free(m);
    const char *crlf2 = "v 0 0 0\r\nv\t1 0 0\r\nv 0 1 0\r\nf 1 2 3";
    m = kb3d_mesh_load_obj(crlf2, strlen(crlf2), err, sizeof err);
    CHECK(m != NULL && m->ntri == 1);
    kb3d_mesh_free(m);
    static const char *bad[] = {
        "", "v 0 0 0\n", "v 0 0\nf 1 1 1\n", "v 0 0 0\nv 1 0 0\nf 1 2\n", "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 4\n",
        "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 -4\n", "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1/2 2 3\n", "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1//9 2 3\n",
        "v 0 0 0\nv 1 0 0\nv 0 1 0\nf a b c\n", "v 1e999 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n", "v nan 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n",
        "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1/1/1/1 2 3\n", "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 0 1 2\n",
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        err[0] = 0;
        m = kb3d_mesh_load_obj(bad[i], strlen(bad[i]), err, sizeof err);
        if (m) fprintf(stderr, "  accepted bad obj #%zu\n", i);
        CHECK(m == NULL);
        CHECK(err[0] != 0);
        kb3d_mesh_free(m);
    }
    /* a 40-corner face is refused; a 32-corner one is fine */
    char big[4096];
    size_t o = 0;
    for (int i = 0; i < 40; i++) o += (size_t)snprintf(big + o, sizeof big - o, "v %d %d 0\n", i, i * i % 7);
    o += (size_t)snprintf(big + o, sizeof big - o, "f");
    for (int i = 1; i <= 40; i++) o += (size_t)snprintf(big + o, sizeof big - o, " %d", i);
    CHECK(kb3d_mesh_load_obj(big, o, err, sizeof err) == NULL);
    /* fuzz: mutated models never crash, and anything accepted only has in-range indices */
    size_t n = sizeof OBJ_QUAD - 1;
    char *buf = malloc(n);
    for (int it = 0; it < 5000; it++) {
        memcpy(buf, OBJ_QUAD, n);
        int k = 1 + (int)(kbt_rand() % 4);
        for (int j = 0; j < k; j++) buf[kbt_rand() % n] = "0123456789-/ \nvftn#.e"[kbt_rand() % 21];
        size_t len = it % 7 == 0 ? kbt_rand() % n : n;
        m = kb3d_mesh_load_obj(buf, len, NULL, 0);
        if (m) {
            for (int t = 0; t < m->ntri * 3; t++) CHECK(m->idx[t] < m->nv);
            for (int v = 0; v < m->nv; v++) CHECK(isfinite(m->v[v].p.x) && isfinite(m->v[v].n.x));
            kb3d_mesh_free(m);
        }
    }
    free(buf);
}

/* A model whose box is outside the view is skipped (kb3d_draw_boxed). It must never have had a pixel: the same picture and
 * the same depths as without the box, for mirrored, flat, tiny, huge and far-off models, around and behind the camera. */
static float skip_num(float s) { return (float)kbt_range(-10000, 10000) / 10000.0f * s; }
static void test_skipped_models_had_no_pixels(void) {
    static const float SIZE[] = { 1.0f, 1.0f, 3.0f, 0.001f, 0.0f, 40.0f, 1e5f, 1e18f, -1.0f, -2.0f };
    const int runs = getenv("KB_TEST_SKIP_RUNS") ? atoi(getenv("KB_TEST_SKIP_RUNS")) : 6000;
    static float depth[64 * 64];
    kb_surface *t = kb_surface_create(64, 64);
    static uint8_t plain[64 * 64];
    kb3d_mesh *soup = kb3d_mesh_new(12, 8);
    kb3d_mesh *shape[4] = { kb3d_mesh_cube(1), kb3d_mesh_plane(1, 1, 1), kb3d_mesh_sphere(0.5f, 7, 5), soup };
    int differ = 0, skipped = 0, seen = 0;
    for (int n = 0; n < runs; n++) {
        kb3d_mesh *m = shape[n & 3];
        if (m == soup) {
            const float w[3] = { SIZE[kbt_range(0, 5)], SIZE[kbt_range(0, 5)], SIZE[kbt_range(0, 5)] };
            for (int i = 0; i < soup->nv; i++) {
                soup->v[i].p = kb_v3(skip_num(w[0]), skip_num(w[1]), skip_num(w[2]));
                soup->v[i].n = kb_v3(0, 1, 0);
            }
            for (int i = 0; i < soup->ntri * 3; i++) soup->idx[i] = (uint16_t)kbt_range(0, soup->nv - 1);
        }
        kb_vec3 box[2];
        kb3d_mesh_bounds(m, &box[0], &box[1]);
        const kb_vec3 eye = kb_v3(skip_num(4), skip_num(4), skip_num(4));
        kb_mat4 V1 = kb_m4_look_at(eye, kb_v3(skip_num(4), skip_num(4), skip_num(4)), kb_v3(0, 1, 0));
        const float near = n % 5 ? 0.1f : 1.5f, far = n % 7 ? 100.0f : 6.0f, width = 1.0f + (float)kbt_range(0, 20);
        kb_mat4 P1 = n % 3 ? kb_m4_perspective((float)kbt_range(5, 160) * 0.01745329f, 1, near, far) : kb_m4_ortho(-width, width, -width, width, -far, far);
        const float where = n % 9 ? 6.0f : 1e6f;
        kb_mat4 M = kb_m4_translate(skip_num(where), skip_num(where), skip_num(where)), A;
        A = kb_m4_rotate_y(skip_num(4)); M = kb_m4_mul(&M, &A);
        A = kb_m4_rotate_x(skip_num(4)); M = kb_m4_mul(&M, &A);
        A = kb_m4_scale(SIZE[kbt_range(0, 9)], SIZE[kbt_range(0, 9)], SIZE[kbt_range(0, 9)]); M = kb_m4_mul(&M, &A);
        kb3d_material mat = kb3d_material_ramp(1, 4);
        mat.two_sided = true;
        mat.unlit = (n & 8) != 0;
        kb_target(t);
        for (int pass = 0; pass < 2; pass++) {
            kb_cls(0);
            kb3d_begin(&V1, &P1);
            kb3d_reset_stats();
            if (pass) kb3d_draw_boxed(m, &M, &mat, box);
            else kb3d_draw(m, &M, &mat);
            const kb3d_stats st = *kb3d_get_stats();
            if (!pass) {
                memcpy(plain, t->pixels, sizeof plain);
                for (int i = 0; i < 64 * 64; i++) depth[i] = kb3d_depth_at(i % 64, i / 64);
                seen += st.pixels > 0;
                continue;
            }
            bool same = memcmp(plain, t->pixels, sizeof plain) == 0;
            for (int i = 0; i < 64 * 64 && same; i++) same = depth[i] == kb3d_depth_at(i % 64, i / 64);
            differ += !same;
            skipped += (int)st.tris_in == m->ntri && st.tris_culled == st.tris_in && st.tris_drawn == 0;
        }
    }
    CHECK_EQ(differ, 0);
    CHECK(seen > runs / 5 && skipped > runs / 5);   /* both kinds were there */
    for (int i = 0; i < 4; i++) kb3d_mesh_free(shape[i]);
    kb_target(NULL);
    kb_surface_destroy(t);
}

/* A picture that is being drawn on goes away: drawing goes back to the screen, and the 3D pass on it is over. */
static void test_target_destroyed(void) {
    kb_surface *t = kb_surface_create(100, 80);
    kb3d_mesh *cube = kb3d_mesh_cube(3);
    kb3d_material mat = kb3d_material_ramp(4, 4);
    mat.unlit = true;
    kb_target(NULL);
    kb_cls(0);
    kb_target(t);
    kb_draw_state_push();
    cam(kb_v3(0, 0, 5), kb_v3(0, 0, 0));
    kb_surface_destroy(t);
    kb3d_draw(cube, NULL, &mat);
    kb3d_billboard(kb_v3(0, 0, 0), 1, 1, false, kb_screen(), 0, 0, 8, 8, 1);
    CHECK_EQ(kbt_count_index(4), 0);
    CHECK(kb_get_target() == kb_screen());
    kb_draw_state_pop();
    CHECK(kb_get_target() == kb_screen());
    kb_rectfill(0, 0, 240, 240, 2);
    CHECK_EQ(kbt_count_index(2), 240 * 240);
    kb3d_mesh_free(cube);
}

/* Models placed where a float cannot hold them any more: no picture, and no crash. */
static void test_endless_coordinates(void) {
    const float bad[] = { 3e38f, -3e38f, INFINITY, NAN, 1e30f, 0 };
    kb3d_mesh *cube = kb3d_mesh_cube(1);
    kb3d_material mat = kb3d_material_ramp(1, 4);
    mat.two_sided = true;
    kb_target(NULL);
    kb_cls(0);
    for (int i = 0; i < 216; i++) {
        const float a = bad[i % 6], b = bad[i / 6 % 6], c = bad[i / 36];
        kb_mat4 T = kb_m4_translate(a, b, c), S = kb_m4_scale(b, c, a), M = kb_m4_mul(&T, &S);
        cam(i & 1 ? kb_v3(a, 0, 5) : kb_v3(0, 0, 5), kb_v3(0, 0, 0));
        kb3d_draw(cube, &M, &mat);
        kb3d_draw(cube, &T, &mat);
    }
    check_frame();
    kb3d_mesh_free(cube);
}

int main(void) {
    RUN(test_math);
    RUN(test_cube_front_faces_visible);
    RUN(test_sphere_lit_centre_bright);
    RUN(test_torus_and_teapot_render);
    RUN(test_depth_ordering);
    RUN(test_near_clip_and_fuzz);
    RUN(test_perspective_correct_texture);
    RUN(test_billboard_depth_and_alpha);
    RUN(test_fog_darkens_with_distance);
    RUN(test_viewport_and_offscreen_target);
    RUN(test_shade_luts);
    RUN(test_flat_constant_path_matches);
    RUN(test_guard_band_and_watertight);
    RUN(test_obj_loader);
    RUN(test_skipped_models_had_no_pixels);
    RUN(test_target_destroyed);
    RUN(test_endless_coordinates);
    CHECK_EQ(kb_surface_live_count(), 0);
    TEST_MAIN_END();
}

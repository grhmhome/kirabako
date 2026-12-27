/* Kirabako — software 3D renderer. Writes palette indices only (0..4). */
#include "kirabako/kb_3d.h"
#include "kirabako/kb_math.h"
#include "kirabako/kb_debug.h"
#include "kirabako/kb_gfx2d.h"
#include "kb_teapot_data.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* ------------------------------------------------------------------- math */
kb_vec3 kb_v3_add(kb_vec3 a, kb_vec3 b) { return kb_v3(a.x + b.x, a.y + b.y, a.z + b.z); }
kb_vec3 kb_v3_sub(kb_vec3 a, kb_vec3 b) { return kb_v3(a.x - b.x, a.y - b.y, a.z - b.z); }
kb_vec3 kb_v3_scale(kb_vec3 a, float s) { return kb_v3(a.x * s, a.y * s, a.z * s); }
float   kb_v3_dot(kb_vec3 a, kb_vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
kb_vec3 kb_v3_cross(kb_vec3 a, kb_vec3 b) { return kb_v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
float   kb_v3_len(kb_vec3 a) { return sqrtf(kb_v3_dot(a, a)); }
kb_vec3 kb_v3_norm(kb_vec3 a) { float l = kb_v3_len(a); return l > 1e-12f ? kb_v3_scale(a, 1.0f / l) : kb_v3(0, 1, 0); }

kb_mat4 kb_m4_identity(void) { kb_mat4 r; memset(&r, 0, sizeof r); r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.0f; return r; }

kb_mat4 kb_m4_mul(const kb_mat4 *a, const kb_mat4 *b) {
    kb_mat4 r;
    for (int c = 0; c < 4; c++)
        for (int row = 0; row < 4; row++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += a->m[k * 4 + row] * b->m[c * 4 + k];
            r.m[c * 4 + row] = s;
        }
    return r;
}

kb_mat4 kb_m4_translate(float x, float y, float z) { kb_mat4 r = kb_m4_identity(); r.m[12] = x; r.m[13] = y; r.m[14] = z; return r; }
kb_mat4 kb_m4_scale(float x, float y, float z) { kb_mat4 r = kb_m4_identity(); r.m[0] = x; r.m[5] = y; r.m[10] = z; return r; }
kb_mat4 kb_m4_rotate_x(float a) { kb_mat4 r = kb_m4_identity(); float c = kb_cosf(a), s = kb_sinf(a); r.m[5] = c; r.m[6] = s; r.m[9] = -s; r.m[10] = c; return r; }
kb_mat4 kb_m4_rotate_y(float a) { kb_mat4 r = kb_m4_identity(); float c = kb_cosf(a), s = kb_sinf(a); r.m[0] = c; r.m[2] = -s; r.m[8] = s; r.m[10] = c; return r; }
kb_mat4 kb_m4_rotate_z(float a) { kb_mat4 r = kb_m4_identity(); float c = kb_cosf(a), s = kb_sinf(a); r.m[0] = c; r.m[1] = s; r.m[4] = -s; r.m[5] = c; return r; }

kb_mat4 kb_m4_perspective(float fovy, float aspect, float n, float f) {
    kb_mat4 r;
    memset(&r, 0, sizeof r);
    float t = 1.0f / kb_tanf(fovy * 0.5f);
    r.m[0] = t / aspect; r.m[5] = t;
    r.m[10] = (f + n) / (n - f); r.m[11] = -1.0f;
    r.m[14] = 2.0f * f * n / (n - f);
    return r;
}

kb_mat4 kb_m4_ortho(float l, float rr, float b, float t, float n, float f) {
    kb_mat4 r = kb_m4_identity();
    r.m[0] = 2.0f / (rr - l); r.m[5] = 2.0f / (t - b); r.m[10] = -2.0f / (f - n);
    r.m[12] = -(rr + l) / (rr - l); r.m[13] = -(t + b) / (t - b); r.m[14] = -(f + n) / (f - n);
    return r;
}

kb_mat4 kb_m4_look_at(kb_vec3 eye, kb_vec3 at, kb_vec3 up) {
    kb_vec3 f = kb_v3_norm(kb_v3_sub(at, eye)), s = kb_v3_norm(kb_v3_cross(f, up)), u = kb_v3_cross(s, f);
    kb_mat4 r = kb_m4_identity();
    r.m[0] = s.x; r.m[4] = s.y; r.m[8] = s.z;
    r.m[1] = u.x; r.m[5] = u.y; r.m[9] = u.z;
    r.m[2] = -f.x; r.m[6] = -f.y; r.m[10] = -f.z;
    r.m[12] = -kb_v3_dot(s, eye); r.m[13] = -kb_v3_dot(u, eye); r.m[14] = kb_v3_dot(f, eye);
    return r;
}

kb_vec3 kb_m4_point(const kb_mat4 *m, kb_vec3 p) {
    return kb_v3(m->m[0] * p.x + m->m[4] * p.y + m->m[8] * p.z + m->m[12],
                 m->m[1] * p.x + m->m[5] * p.y + m->m[9] * p.z + m->m[13],
                 m->m[2] * p.x + m->m[6] * p.y + m->m[10] * p.z + m->m[14]);
}
kb_vec3 kb_m4_dir(const kb_mat4 *m, kb_vec3 d) {
    return kb_v3(m->m[0] * d.x + m->m[4] * d.y + m->m[8] * d.z,
                 m->m[1] * d.x + m->m[5] * d.y + m->m[9] * d.z,
                 m->m[2] * d.x + m->m[6] * d.y + m->m[10] * d.z);
}

/* --------------------------------------------------------------- dithering */
static const uint8_t BAYER[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
int kb_bayer4(int x, int y) { return BAYER[y & 3][x & 3]; }

kb_color kb_dither_level(float level, int x, int y, uint8_t lo, uint8_t hi) {
    float t = ((float)BAYER[y & 3][x & 3] + 0.5f) / 16.0f;
    int i = (int)floorf(level + t);
    if (i < lo) i = lo;
    if (i > hi) i = hi;
    return (kb_color)i;
}

/* ---------------------------------------------------------------- state */
typedef struct cv { float x, y, z, w, u, v, I, J; } cv;       /* clip-space vertex; I = front light, J = back light */
typedef struct sv { float x, y, z, iw, uw, vw, Iw; } sv;     /* screen-space vertex */

static struct {
    kb_mat4 view, proj, vp;
    int vx, vy, vw, vh;
    bool vp_set;
    kb_vec3 L;
    float amb, dif;
    float fog0, fog1;
    kb_surface *tgt;
    bool persp;
    kb3d_stats st;
} R = { .L = { 0.4f, 0.8f, 0.45f }, .amb = 0.25f, .dif = 0.75f };

/* a vertex of the mesh being drawn. Where it is on the screen and how light it is are worked out for the first triangle
 * that needs them: many a vertex has none, facing away or outside the view */
enum { OUT_L = 1, OUT_R = 2, OUT_B = 4, OUT_T = 8, OUT_N = 16, OUT_F = 32, OUT_SIDES = 63, HARD = 64 };
typedef struct vtx { cv c; sv s; uint8_t out, placed, lit; } vtx;

static float Z[KB_SCREEN_W * KB_SCREEN_H];
static vtx *g_v;
static int  g_cap;

const kb3d_stats *kb3d_get_stats(void) { return &R.st; }
void kb3d_reset_stats(void) { memset(&R.st, 0, sizeof R.st); }

void kb3d_clear_depth(void) { for (int i = 0; i < KB_SCREEN_W * KB_SCREEN_H; i++) Z[i] = INFINITY; }

void kb3d_viewport(int x, int y, int w, int h) { R.vx = x; R.vy = y; R.vw = w > 0 ? w : 1; R.vh = h > 0 ? h : 1; R.vp_set = true; }

void kb3d_begin(const kb_mat4 *view, const kb_mat4 *proj) {
    R.view = view ? *view : kb_m4_identity();
    R.proj = proj ? *proj : kb_m4_identity();
    R.vp = kb_m4_mul(&R.proj, &R.view);
    R.persp = R.proj.m[11] != 0.0f;
    R.tgt = kb_get_target();
    if (!R.vp_set) { R.vx = 0; R.vy = 0; R.vw = R.tgt->w; R.vh = R.tgt->h; }
    R.vp_set = false;   /* a viewport applies to one pass */
    kb3d_clear_depth();
    R.L = kb_v3_norm(R.L);
}

void kb3d__forget(const kb_surface *s) { if (R.tgt == s) R.tgt = NULL; }   /* it goes away: a pass drawing on it is over */

void kb3d_reset(void) {
    R.L = kb_v3_norm(kb_v3(0.4f, 0.8f, 0.45f));
    R.amb = 0.25f;
    R.dif = 0.75f;
    R.fog0 = R.fog1 = 0;
    R.vp_set = false;
}

void kb3d_light(kb_vec3 d, float ambient, float diffuse) { R.L = kb_v3_norm(d); R.amb = ambient; R.dif = diffuse; }
void kb3d_fog(float start, float end) { R.fog0 = start; R.fog1 = end; }

kb3d_material kb3d_material_ramp(uint8_t lo, uint8_t hi) {
    kb3d_material m;
    memset(&m, 0, sizeof m);
    m.ramp_lo = lo > 4 ? 4 : lo; m.ramp_hi = hi > 4 ? 4 : hi;
    if (m.ramp_hi < m.ramp_lo) m.ramp_hi = m.ramp_lo;
    m.tex_steps = 3.0f;
    return m;
}

kb3d_material kb3d_material_textured(const kb_surface *tex) {
    kb3d_material m = kb3d_material_ramp(0, 4);
    m.texture = tex;
    return m;
}

/* ---------------------------------------------------------------- shading */
static inline bool fog_on(void) { return R.persp && R.fog1 > R.fog0; }
/* d = view distance (1/iw) */
static inline float fog_factor(float d) {
    if (!fog_on()) return 1.0f;
    if (d <= R.fog0) return 1.0f;
    if (d >= R.fog1) return 0.0f;
    return (R.fog1 - d) / (R.fog1 - R.fog0);
}

/* ---- shade tables ---- */
void kb3d_lut_ramp(kb3d_shade_lut *l, uint8_t lo, uint8_t hi) {
    if (!l) return;
    if (lo > 4) lo = 4;
    if (hi > 4) hi = 4;
    if (hi < lo) hi = lo;
    memset(l, 0, sizeof *l);
    const int steps = hi - lo < KB3D_MAX_STEPS ? hi - lo : KB3D_MAX_STEPS;   /* (never more than 4: said again for GCC on ARM) */
    l->steps = (uint8_t)steps;
    for (int k = 0; k <= steps; k++)
        for (int c = 0; c < KB_PALETTE_SIZE; c++) l->out[k][c] = (uint8_t)(lo + k);
}

void kb3d_lut_texture(kb3d_shade_lut *l, int steps, uint8_t floor_index) {
    if (!l) return;
    if (steps < 0) steps = 0;
    if (steps > KB3D_MAX_STEPS) steps = KB3D_MAX_STEPS;
    if (floor_index > 4) floor_index = 4;
    memset(l, 0, sizeof *l);
    l->steps = (uint8_t)steps;
    for (int k = 0; k <= steps; k++)
        for (int c = 0; c < KB_PALETTE_SIZE; c++) {
            int o = c - (steps - k);
            l->out[k][c] = (uint8_t)(o < floor_index ? floor_index : o);
        }
}

bool kb3d_lut_valid(const kb3d_shade_lut *l) {
    if (!l || l->steps > KB3D_MAX_STEPS) return false;
    for (int k = 0; k <= l->steps; k++)
        for (int c = 0; c < KB_PALETTE_SIZE; c++)
            if (l->out[k][c] >= KB_PALETTE_SIZE) return false;
    return true;
}

/* light (0..1) → level with 1/4096 precision plus the Bayer threshold, all in integers */
static inline int light_level(float I, int steps, int x, int y, bool dither) {
    int iq = !(I > 0.0f) ? 0 : I >= 1.0f ? 4096 : (int)(I * 4096.0f);
    int b = dither ? BAYER[y & 3][x & 3] * 256 + 128 : 2048;
    int k = (iq * steps + b) >> 12;
    return k > steps ? steps : k;
}

kb_color kb3d_lut_shade(const kb3d_shade_lut *l, float I, int colour, int x, int y, bool dither) {
    if (!kb3d_lut_valid(l) || colour < 0 || colour >= KB_PALETTE_SIZE) return 0;
    return l->out[light_level(I, l->steps, x, y, dither)][colour];
}

/* the table and column used by the triangles being drawn now */
static kb3d_shade_lut g_lut;
static int  g_col;        /* column for untextured surfaces */
static bool g_dither;

static void prepare_shading(const kb3d_material *m) {
    g_dither = !m->no_dither;
    if (m->lut) {
        if (kb3d_lut_valid(m->lut)) { g_lut = *m->lut; g_col = m->ramp_hi; return; }
        kb_violation_report(KB_VSRC_EXTERNAL, 0xFF);   /* bad custom table: fall back to the material's ramp */
    }
    if (m->texture) kb3d_lut_texture(&g_lut, (int)lroundf(m->tex_steps), m->ramp_lo);
    else kb3d_lut_ramp(&g_lut, m->ramp_lo, m->ramp_hi);
    g_col = 0;
}

static inline int shade(float I, int col, int x, int y) { return g_lut.out[light_level(I, g_lut.steps, x, y, g_dither)][col]; }

/* floor for floats known to be in int range (no libm call on x86 builds without SSE4.1) */
static inline int ifloor(float f) { int i = (int)f; return (float)i > f ? i - 1 : i; }

/* -------------------------------------------------------------- raster
 * Vertices are snapped to 1/16 pixel and the edge functions are evaluated in 64-bit integers: exact, so
 * triangles sharing an edge never leave gaps or overlap, and the same on every CPU. Each row's covered span is
 * computed exactly from the three edges, so no pixel outside the triangle is visited. */
#define SUB 16
typedef int64_t i64;

static inline i64 fix(float v) { return (i64)ifloor(v * (float)SUB + 0.5f); }
static inline bool top_left_fx(i64 ax, i64 ay, i64 bx, i64 by) { return (ay == by && bx < ax) || (by < ay); }

static inline i64 div_floor(i64 a, i64 b) { i64 q = a / b; return (a % b != 0 && ((a < 0) != (b < 0))) ? q - 1 : q; }
static inline i64 div_ceil(i64 a, i64 b) { return -div_floor(-a, b); }

#if defined(__GNUC__)
#define KB_INLINE static inline __attribute__((always_inline))
#else
#define KB_INLINE static inline
#endif

/* `constant` (one light level for the whole triangle: flat, no texture, no fog), `textured` and `fog` are known where
 * this is called, so the compiler makes one version of the loops for each kind of triangle, without the questions */
KB_INLINE void raster_kind(const sv *pa, const sv *pb, const sv *pc, const kb3d_material *m, const bool constant, const bool textured, const bool fog) {
    sv a = *pa, b = *pb, c = *pc;
    i64 ax = fix(a.x), ay = fix(a.y), bx = fix(b.x), by = fix(b.y), cx = fix(c.x), cy = fix(c.y);
    i64 area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
    if (area == 0) return;
    if (area < 0) { sv t = b; b = c; c = t; i64 tx = bx, ty = by; bx = cx; by = cy; cx = tx; cy = ty; area = -area; }
    kb_surface *T = R.tgt;
    int cx0 = R.vx < 0 ? 0 : R.vx, cy0 = R.vy < 0 ? 0 : R.vy;
    int cx1 = R.vx + R.vw, cy1 = R.vy + R.vh;
    if (cx1 > T->w) cx1 = T->w;
    if (cy1 > T->h) cy1 = T->h;
    if (cx1 > KB_SCREEN_W) cx1 = KB_SCREEN_W;
    if (cy1 > KB_SCREEN_H) cy1 = KB_SCREEN_H;
    i64 minx = ax < bx ? (ax < cx ? ax : cx) : (bx < cx ? bx : cx), maxx = ax > bx ? (ax > cx ? ax : cx) : (bx > cx ? bx : cx);
    i64 miny = ay < by ? (ay < cy ? ay : cy) : (by < cy ? by : cy), maxy = ay > by ? (ay > cy ? ay : cy) : (by > cy ? by : cy);
    int x0 = (int)div_floor(minx, SUB), x1 = (int)div_floor(maxx, SUB), y0 = (int)div_floor(miny, SUB), y1 = (int)div_floor(maxy, SUB);
    if (x0 < cx0) x0 = cx0;
    if (y0 < cy0) y0 = cy0;
    if (x1 > cx1 - 1) x1 = cx1 - 1;
    if (y1 > cy1 - 1) y1 = cy1 - 1;
    if (x0 > x1 || y0 > y1) return;
    /* edge i is opposite vertex i: w0 from b→c, w1 from c→a, w2 from a→b. w >= need, need = 0 on top/left edges */
    i64 px[3] = { bx, cx, ax }, py[3] = { by, cy, ay }, qx[3] = { cx, ax, bx }, qy[3] = { cy, ay, by };
    i64 need[3], stepx[3];
    for (int i = 0; i < 3; i++) {
        need[i] = top_left_fx(px[i], py[i], qx[i], qy[i]) ? 0 : 1;
        stepx[i] = -(qy[i] - py[i]) * SUB;
    }
    float inv = 1.0f / (float)area;
    float e0 = (float)stepx[0] * inv, e1 = (float)stepx[1] * inv, e2 = (float)stepx[2] * inv;
    float d_z = e0 * a.z + e1 * b.z + e2 * c.z;
    float d_iw = e0 * a.iw + e1 * b.iw + e2 * c.iw, d_Iw = e0 * a.Iw + e1 * b.Iw + e2 * c.Iw;
    float d_uw = e0 * a.uw + e1 * b.uw + e2 * c.uw, d_vw = e0 * a.vw + e1 * b.vw + e2 * c.vw;
    const kb_surface *tex = textured ? m->texture : NULL;
    float fog1 = R.fog1, fog0 = R.fog0, fog_k = fog ? 1.0f / (R.fog1 - R.fog0) : 0.0f;
    /* textures whose sides are powers of two (the usual case) are sampled with masks */
    bool pow2 = tex && (tex->w & (tex->w - 1)) == 0 && (tex->h & (tex->h - 1)) == 0;
    int tmx = tex ? tex->w - 1 : 0, tmy = tex ? tex->h - 1 : 0;
    float tfw = tex ? (float)tex->w : 0.0f, tfh = tex ? (float)tex->h : 0.0f;
    size_t tpitch = tex ? (size_t)tex->pitch : 0;
    const uint8_t *tpix = tex ? tex->pixels : NULL;
    int steps = g_lut.steps;
    /* one light level per triangle: the 16 dither outcomes are precomputed */
    uint8_t pre[16];
    if (constant) {
        float I = a.Iw / a.iw;
        for (int i = 0; i < 16; i++) pre[i] = (uint8_t)shade(I, g_col, i & 3, i >> 2);
    }
    R.st.tris_drawn++;
    int npix = 0;
    /* edge values at the first row's left end; each row down adds (qx - px) * SUB (exact integers) */
    i64 wrow[3], stepy[3];
    {
        i64 sy = (i64)y0 * SUB + SUB / 2, sx0 = (i64)x0 * SUB + SUB / 2;
        for (int i = 0; i < 3; i++) {
            wrow[i] = (qx[i] - px[i]) * (sy - py[i]) - (qy[i] - py[i]) * (sx0 - px[i]);
            stepy[i] = (qx[i] - px[i]) * SUB;
        }
    }
    for (int y = y0; y <= y1; y++, wrow[0] += stepy[0], wrow[1] += stepy[1], wrow[2] += stepy[2]) {
        i64 w[3] = { wrow[0], wrow[1], wrow[2] };
        int xs = x0, xe = x1;
        for (int i = 0; i < 3; i++) {
            /* pixels x with w[i] + stepx[i]*(x - x0) >= need[i] */
            if (stepx[i] == 0) { if (w[i] < need[i]) { xs = 1; xe = 0; } }
            else if (stepx[i] > 0) { i64 k = div_ceil(need[i] - w[i], stepx[i]); if (k > 0 && x0 + k > xs) xs = (int)(x0 + (k > x1 - x0 + 1 ? x1 - x0 + 1 : k)); }
            else { i64 k = div_floor(w[i] - need[i], -stepx[i]); if (x0 + k < xe) xe = k < 0 ? x0 - 1 : (int)(x0 + k); }
        }
        if (xs > xe) continue;
        for (int i = 0; i < 3; i++) w[i] += stepx[i] * (xs - x0);
        uint8_t *row = T->pixels + (size_t)y * (size_t)T->pitch;
        float *zrow = Z + (size_t)y * KB_SCREEN_W;
        if (constant) {
            float s0 = (float)w[0] * inv, s1 = (float)w[1] * inv, s2 = (float)w[2] * inv;
            float z_r = s0 * a.z + s1 * b.z + s2 * c.z;
            const uint8_t *four = &pre[(y & 3) << 2];
            for (int x = xs; x <= xe; x++) {
                float z = z_r + d_z * (float)(x - xs);
                if (z >= zrow[x] || z < -1.0001f) continue;
                zrow[x] = z;
                row[x] = four[x & 3];
                npix++;
            }
            continue;
        }
        /* this row's four dither thresholds (see light_level) */
        int thr[4];
        for (int i = 0; i < 4; i++) thr[i] = g_dither ? BAYER[y & 3][i] * 256 + 128 : 2048;
        /* every term starts exact at the span's first pixel (from the integer edge values); depth is then
         * evaluated as start + slope * offset (no accumulated drift), the perspective terms step across */
        float s0 = (float)w[0] * inv, s1 = (float)w[1] * inv, s2 = (float)w[2] * inv;
        float z_r = s0 * a.z + s1 * b.z + s2 * c.z;
        float iw_r = s0 * a.iw + s1 * b.iw + s2 * c.iw, Iw_r = s0 * a.Iw + s1 * b.Iw + s2 * c.Iw;
        float uw_r = s0 * a.uw + s1 * b.uw + s2 * c.uw, vw_r = s0 * a.vw + s1 * b.vw + s2 * c.vw;
        for (int x = xs; x <= xe; x++, iw_r += d_iw, Iw_r += d_Iw, uw_r += d_uw, vw_r += d_vw) {
            float z = z_r + d_z * (float)(x - xs);
            if (z >= zrow[x] || z < -1.0001f) continue;
            float iw = iw_r;
            if (!(iw > 0)) continue;
            float wv = 1.0f / iw;
            float I = Iw_r * wv;
            if (fog) I *= wv <= fog0 ? 1.0f : wv >= fog1 ? 0.0f : (fog1 - wv) * fog_k;
            int col = g_col;
            if (textured) {
                float fu = uw_r * wv * tfw, fv = vw_r * wv * tfh;
                if (!(fu > -1e9f && fu < 1e9f)) fu = 0;
                if (!(fv > -1e9f && fv < 1e9f)) fv = 0;
                int tx = ifloor(fu), ty = ifloor(fv);
                if (pow2) { tx &= tmx; ty &= tmy; }
                else {
                    tx %= tex->w; if (tx < 0) tx += tex->w;
                    ty %= tex->h; if (ty < 0) ty += tex->h;
                }
                int texel = tpix[(size_t)ty * tpitch + (size_t)tx];
                if (texel == KB_TRANSPARENT) continue;   /* alpha test: no depth write */
                if (texel >= KB_PALETTE_SIZE) { kb_violation_report(KB_VSRC_SURFACE, (unsigned)texel); continue; }
                col = texel;
            }
            zrow[x] = z;
            /* light → level (1/4096 steps) with the Bayer threshold; see light_level() */
            int iq = !(I > 0.0f) ? 0 : I >= 1.0f ? 4096 : (int)(I * 4096.0f);
            int k = (iq * steps + thr[x & 3]) >> 12;
            row[x] = g_lut.out[k > steps ? steps : k][col];
            npix++;
        }
    }
    R.st.pixels += npix;
}

static void raster(const sv *a, const sv *b, const sv *c, const kb3d_material *m) {
    if (fog_on()) {
        if (m->texture) raster_kind(a, b, c, m, false, true, true);
        else raster_kind(a, b, c, m, false, false, true);
    } else if (m->texture) raster_kind(a, b, c, m, false, true, false);
    else if (m->flat) raster_kind(a, b, c, m, true, false, false);
    else raster_kind(a, b, c, m, false, false, false);
}

static sv to_screen(const cv *v) {
    sv s;
    float iw = 1.0f / v->w;
    s.x = (float)R.vx + (v->x * iw * 0.5f + 0.5f) * (float)R.vw;
    s.y = (float)R.vy + (0.5f - v->y * iw * 0.5f) * (float)R.vh;
    s.z = v->z * iw;
    s.iw = iw;
    s.uw = v->u * iw; s.vw = v->v * iw; s.Iw = v->I * iw;
    return s;
}

static cv lerp_cv(const cv *a, const cv *b, float t) {
    cv r = { a->x + (b->x - a->x) * t, a->y + (b->y - a->y) * t, a->z + (b->z - a->z) * t, a->w + (b->w - a->w) * t,
             a->u + (b->u - a->u) * t, a->v + (b->v - a->v) * t, a->I + (b->I - a->I) * t, a->J + (b->J - a->J) * t };
    return r;
}

/* Draw one clip-space triangle, whatever it is like: frustum reject, near clip, cull, raster. (kb3d_draw() does the
 * easy ones itself.) */
static void draw_tri(cv a, cv b, cv c, const kb3d_material *m) {
    R.st.tris_in++;
    cv in[3] = { a, b, c };
    int out_l = 0, out_r = 0, out_b = 0, out_t = 0, out_n = 0, out_f = 0;
    for (int i = 0; i < 3; i++) {
        out_l += in[i].x < -in[i].w; out_r += in[i].x > in[i].w;
        out_b += in[i].y < -in[i].w; out_t += in[i].y > in[i].w;
        out_n += in[i].z < -in[i].w; out_f += in[i].z > in[i].w;
    }
    if (out_l == 3 || out_r == 3 || out_b == 3 || out_t == 3 || out_n == 3 || out_f == 3) { R.st.tris_culled++; return; }
    cv poly[4];
    int n = 0;
    if (out_n == 0) { poly[0] = in[0]; poly[1] = in[1]; poly[2] = in[2]; n = 3; }
    else {   /* Sutherland–Hodgman against the near plane z = -w */
        R.st.tris_clipped++;
        for (int i = 0; i < 3; i++) {
            const cv *p = &in[i], *q = &in[(i + 1) % 3];
            float dp = p->z + p->w, dq = q->z + q->w;
            if (dp >= 0) poly[n++] = *p;
            if ((dp >= 0) != (dq >= 0)) poly[n++] = lerp_cv(p, q, dp / (dp - dq));
        }
        if (n < 3) { R.st.tris_culled++; return; }
    }
    /* guard band: very long triangles are clipped to |x|, |y| <= 16·w (about 2,000 pixels around the view) so
     * fixed-point coordinates stay small */
    cv gpoly[12];
    cv *P = poly;
    bool far_out = false;
    for (int i = 0; i < n; i++)
        if (fabsf(poly[i].x) > 16.0f * poly[i].w || fabsf(poly[i].y) > 16.0f * poly[i].w) far_out = true;
    if (far_out) {
        cv tmp[12];
        int gn = n;
        memcpy(gpoly, poly, sizeof(cv) * (size_t)n);
        for (int pl = 0; pl < 4 && gn >= 3; pl++) {
            int tn = 0;
            for (int i = 0; i < gn; i++) {
                const cv *p = &gpoly[i], *q = &gpoly[(i + 1) % gn];
                float dp = 16.0f * p->w - (pl == 0 ? p->x : pl == 1 ? -p->x : pl == 2 ? p->y : -p->y);
                float dq = 16.0f * q->w - (pl == 0 ? q->x : pl == 1 ? -q->x : pl == 2 ? q->y : -q->y);
                if (dp >= 0 && tn < 12) tmp[tn++] = *p;
                if ((dp >= 0) != (dq >= 0) && tn < 12) tmp[tn++] = lerp_cv(p, q, dp / (dp - dq));
            }
            memcpy(gpoly, tmp, sizeof(cv) * (size_t)tn);
            gn = tn;
        }
        if (gn < 3) { R.st.tris_culled++; return; }
        P = gpoly;
        n = gn;
    }
    sv s[12];
    for (int i = 0; i < n; i++) {
        if (!(P[i].w > 1e-6f)) { R.st.tris_culled++; return; }
        s[i] = to_screen(&P[i]);
        /* endless or not a number (a model placed or scaled beyond what a float holds): it is nowhere */
        if (!(fabsf(s[i].x) < 1e8f && fabsf(s[i].y) < 1e8f)) { R.st.tris_culled++; return; }
    }
    /* screen y points down: front faces (CCW in world) appear clockwise → negative area */
    float area = (s[1].x - s[0].x) * (s[2].y - s[0].y) - (s[2].x - s[0].x) * (s[1].y - s[0].y);
    bool front = area < 0;
    if (!front && !m->two_sided) { R.st.tris_culled++; return; }
    float avg = 0;
    for (int i = 0; i < n; i++) avg += front ? P[i].I : P[i].J;
    avg /= (float)n;
    for (int i = 0; i < n; i++) s[i].Iw = (m->flat ? avg : (front ? P[i].I : P[i].J)) * s[i].iw;
    for (int i = 1; i + 1 < n; i++) raster(&s[0], &s[i], &s[i + 1], m);
}

/* Is a box, and so everything in it, beyond one side of the view? Only a sure yes counts: the margin is far wider than
 * what rounding can do to the vertices. */
static bool box_outside(const kb_mat4 *mvp, const kb_vec3 box[2]) {
    const float *q = mvp->m;
    const float c[3] = { (box[0].x + box[1].x) * 0.5f, (box[0].y + box[1].y) * 0.5f, (box[0].z + box[1].z) * 0.5f };
    const float h[3] = { (box[1].x - box[0].x) * 0.5f, (box[1].y - box[0].y) * 0.5f, (box[1].z - box[0].z) * 0.5f };
    for (int axis = 0; axis < 3; axis++) {
        float at = q[12 + axis], w = q[15], reach_a = 0, reach_b = 0, size = fabsf(at) + fabsf(w);
        for (int k = 0; k < 3; k++) {
            const float p = q[k * 4 + axis], pw = q[k * 4 + 3];
            at += p * c[k];
            w += pw * c[k];
            reach_a += fabsf(pw + p) * h[k];
            reach_b += fabsf(pw - p) * h[k];
            size += (fabsf(p) + fabsf(pw)) * (fabsf(c[k]) + h[k]);
        }
        if (w + at + reach_a < -1e-4f * size || w - at + reach_b < -1e-4f * size) return true;
    }
    return false;
}

void kb3d_draw_boxed(const kb3d_mesh *mesh, const kb_mat4 *model, const kb3d_material *mat, const kb_vec3 box[2]) {
    if (!mesh || !mesh->v || !mesh->idx || mesh->nv <= 0 || !mat || !R.tgt) return;
    kb_mat4 M = model ? *model : kb_m4_identity();
    kb_mat4 mvp = kb_m4_mul(&R.vp, &M);
    if (box && box_outside(&mvp, box)) {
        R.st.tris_in += (uint32_t)mesh->ntri;
        R.st.tris_culled += (uint32_t)mesh->ntri;
        return;
    }
    kb3d_material m = *mat;
    if (m.ramp_lo > 4) m.ramp_lo = 4;
    if (m.ramp_hi > 4) m.ramp_hi = 4;
    if (m.ramp_hi < m.ramp_lo) m.ramp_hi = m.ramp_lo;
    if (m.texture && (!m.texture->pixels || m.texture->w <= 0 || m.texture->h <= 0)) m.texture = NULL;
    if (!(m.tex_steps >= 0.0f)) m.tex_steps = 3.0f;
    prepare_shading(&m);
    if (mesh->nv > g_cap) {
        int cap = mesh->nv + 64;
        vtx *nv = (vtx *)realloc(g_v, sizeof(vtx) * (size_t)cap);
        if (!nv) return;
        g_v = nv;
        g_cap = cap;
    }
    const float *q = mvp.m;
    for (int i = 0; i < mesh->nv; i++) {
        const kb3d_vertex *v = &mesh->v[i];
        vtx *o = &g_v[i];
        const float x = q[0] * v->p.x + q[4] * v->p.y + q[8] * v->p.z + q[12];
        const float y = q[1] * v->p.x + q[5] * v->p.y + q[9] * v->p.z + q[13];
        const float z = q[2] * v->p.x + q[6] * v->p.y + q[10] * v->p.z + q[14];
        const float w = q[3] * v->p.x + q[7] * v->p.y + q[11] * v->p.z + q[15];
        o->c.x = x; o->c.y = y; o->c.z = z; o->c.w = w;
        o->c.u = v->u; o->c.v = v->v;
        int out = (x < -w ? OUT_L : 0) | (x > w ? OUT_R : 0) | (y < -w ? OUT_B : 0) | (y > w ? OUT_T : 0) | (z < -w ? OUT_N : 0) | (z > w ? OUT_F : 0);
        /* needs draw_tri(): in front of the near plane, behind the eye, far outside the guard band, or endless */
        if ((out & OUT_N) || !(w > 1e-6f && w < 1e30f) || !(fabsf(x) <= 16.0f * w) || !(fabsf(y) <= 16.0f * w)) out |= HARD;
        o->out = (uint8_t)out;
        o->placed = 0;
        o->lit = 0;
    }
    for (int t = 0; t < mesh->ntri; t++) {
        const int i[3] = { mesh->idx[t * 3], mesh->idx[t * 3 + 1], mesh->idx[t * 3 + 2] };
        if (i[0] >= mesh->nv || i[1] >= mesh->nv || i[2] >= mesh->nv) continue;
        vtx *a = &g_v[i[0]], *b = &g_v[i[1]], *c = &g_v[i[2]];
        if (a->out & b->out & c->out & OUT_SIDES) { R.st.tris_in++; R.st.tris_culled++; continue; }
        vtx *p[3] = { a, b, c };
        const bool hard = ((a->out | b->out | c->out) & HARD) != 0;
        bool front = true;
        if (!hard) {
            for (int k = 0; k < 3; k++) if (!p[k]->placed) { p[k]->placed = 1; p[k]->s = to_screen(&p[k]->c); }
            /* screen y points down: front faces (CCW in world) appear clockwise → negative area */
            const float area = (b->s.x - a->s.x) * (c->s.y - a->s.y) - (c->s.x - a->s.x) * (b->s.y - a->s.y);
            front = area < 0;
            if (!front && !m.two_sided) { R.st.tris_in++; R.st.tris_culled++; continue; }
        }
        for (int k = 0; k < 3; k++) {
            if (p[k]->lit) continue;
            p[k]->lit = 1;
            cv *o = &p[k]->c;
            if (m.unlit) { o->I = o->J = 1.0f; continue; }
            float d = kb_v3_dot(kb_v3_norm(kb_m4_dir(&M, mesh->v[i[k]].n)), R.L);
            o->I = R.amb + R.dif * (d > 0 ? d : 0);
            o->J = R.amb + R.dif * (d < 0 ? -d : 0);
        }
        if (hard) { draw_tri(a->c, b->c, c->c, &m); continue; }
        R.st.tris_in++;
        const float l[3] = { front ? a->c.I : a->c.J, front ? b->c.I : b->c.J, front ? c->c.I : c->c.J };
        float avg = 0;
        for (int k = 0; k < 3; k++) avg += l[k];
        avg /= 3.0f;
        for (int k = 0; k < 3; k++) p[k]->s.Iw = (m.flat ? avg : l[k]) * p[k]->s.iw;
        raster(&a->s, &b->s, &c->s, &m);
    }
}

void kb3d_draw(const kb3d_mesh *mesh, const kb_mat4 *model, const kb3d_material *mat) { kb3d_draw_boxed(mesh, model, mat, NULL); }

bool kb3d_project(kb_vec3 p, float *sx, float *sy, float *depth) {
    float x = R.vp.m[0] * p.x + R.vp.m[4] * p.y + R.vp.m[8] * p.z + R.vp.m[12];
    float y = R.vp.m[1] * p.x + R.vp.m[5] * p.y + R.vp.m[9] * p.z + R.vp.m[13];
    float w = R.vp.m[3] * p.x + R.vp.m[7] * p.y + R.vp.m[11] * p.z + R.vp.m[15];
    if (!(w > 1e-4f)) return false;
    if (sx) *sx = (float)R.vx + (x / w * 0.5f + 0.5f) * (float)R.vw;
    if (sy) *sy = (float)R.vy + (0.5f - y / w * 0.5f) * (float)R.vh;
    if (depth) *depth = w;
    return true;
}

float kb3d_depth_at(int x, int y) {
    if (x < 0 || y < 0 || x >= KB_SCREEN_W || y >= KB_SCREEN_H) return INFINITY;
    return Z[(size_t)y * KB_SCREEN_W + (size_t)x];
}

void kb3d_billboard(kb_vec3 c, float w, float h, bool bottom, const kb_surface *spr, int sx, int sy, int sw, int sh, float bright) {
    if (!spr || !spr->pixels || !R.tgt || w <= 0 || h <= 0) return;
    if (sx < 0) sx = 0;
    if (sy < 0) sy = 0;
    if (sx + sw > spr->w) sw = spr->w - sx;
    if (sy + sh > spr->h) sh = spr->h - sy;
    if (sw <= 0 || sh <= 0) return;
    float px, py, wd;
    if (!kb3d_project(c, &px, &py, &wd)) return;
    /* depth value comparable with triangles: z_ndc of the centre */
    float zc = R.vp.m[2] * c.x + R.vp.m[6] * c.y + R.vp.m[10] * c.z + R.vp.m[14];
    float zn = zc / wd;
    if (zn < -1.0f || zn > 1.0f) return;
    float pw = w * R.proj.m[0] * 0.5f * (float)R.vw / wd, ph = h * R.proj.m[5] * 0.5f * (float)R.vh / wd;
    if (pw < 0.5f || ph < 0.5f || pw > 4096 || ph > 4096) return;
    float left = px - pw * 0.5f, top = bottom ? py - ph : py - ph * 0.5f;
    int x0 = (int)floorf(left), x1 = (int)ceilf(left + pw), y0 = (int)floorf(top), y1 = (int)ceilf(top + ph);
    int cx0 = R.vx < 0 ? 0 : R.vx, cy0 = R.vy < 0 ? 0 : R.vy, cx1 = R.vx + R.vw, cy1 = R.vy + R.vh;
    if (cx1 > R.tgt->w) cx1 = R.tgt->w;
    if (cy1 > R.tgt->h) cy1 = R.tgt->h;
    if (cx1 > KB_SCREEN_W) cx1 = KB_SCREEN_W;
    if (cy1 > KB_SCREEN_H) cy1 = KB_SCREEN_H;
    if (x0 < cx0) x0 = cx0;
    if (y0 < cy0) y0 = cy0;
    if (x1 > cx1) x1 = cx1;
    if (y1 > cy1) y1 = cy1;
    kb3d_material m = kb3d_material_textured(spr);
    prepare_shading(&m);
    float I = bright * fog_factor(wd);
    /* the picture's column for each screen column, and the light level for each place in the dither pattern: the same
     * in every row */
    int16_t column[KB_SCREEN_W];
    uint8_t level[4][4];
    for (int x = x0; x < x1; x++) {
        int tx = sx + (int)(((float)x + 0.5f - left) / pw * (float)sw);
        column[x] = (int16_t)(tx < sx || tx >= sx + sw ? -1 : tx);
    }
    for (int i = 0; i < 16; i++) level[i >> 2][i & 3] = (uint8_t)light_level(I, g_lut.steps, i & 3, i >> 2, g_dither);
    for (int y = y0; y < y1; y++) {
        int ty = sy + (int)(((float)y + 0.5f - top) / ph * (float)sh);
        if (ty < sy || ty >= sy + sh) continue;
        const uint8_t *from = spr->pixels + (size_t)ty * (size_t)spr->pitch, *lv = level[y & 3];
        uint8_t *to = R.tgt->pixels + (size_t)y * (size_t)R.tgt->pitch;
        float *zrow = Z + (size_t)y * KB_SCREEN_W;
        for (int x = x0; x < x1; x++) {
            const int tx = column[x];
            if (tx < 0) continue;
            uint8_t t = from[tx];
            if (t >= KB_PALETTE_SIZE) continue;   /* see-through, or not a colour */
            if (zn >= zrow[x]) continue;
            zrow[x] = zn;
            to[x] = g_lut.out[lv[x & 3]][t];
        }
    }
}

/* -------------------------------------------------------------- meshes */
kb3d_mesh *kb3d_mesh_new(int nv, int ntri) {
    if (nv <= 0 || nv > 65535 || ntri <= 0 || ntri > 1 << 20) return NULL;
    kb3d_mesh *m = (kb3d_mesh *)calloc(1, sizeof *m);
    if (!m) return NULL;
    m->v = (kb3d_vertex *)calloc((size_t)nv, sizeof *m->v);
    m->idx = (uint16_t *)calloc((size_t)ntri * 3, sizeof *m->idx);
    if (!m->v || !m->idx) { kb3d_mesh_free(m); return NULL; }
    m->nv = nv; m->ntri = ntri;
    return m;
}

void kb3d_mesh_free(kb3d_mesh *m) { if (!m) return; free(m->v); free(m->idx); free(m); }

kb3d_mesh *kb3d_mesh_cube(float s) {
    kb3d_mesh *m = kb3d_mesh_new(24, 12);
    if (!m) return NULL;
    static const float N[6][3] = { { 0, 0, 1 }, { 0, 0, -1 }, { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 } };
    float h = s * 0.5f;
    for (int f = 0; f < 6; f++) {
        kb_vec3 n = kb_v3(N[f][0], N[f][1], N[f][2]);
        kb_vec3 u = fabsf(n.y) > 0.5f ? kb_v3(1, 0, 0) : kb_v3_cross(kb_v3(0, 1, 0), n);
        kb_vec3 v = kb_v3_cross(n, u);
        static const float c[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
        for (int k = 0; k < 4; k++) {
            kb3d_vertex *vx = &m->v[f * 4 + k];
            vx->p = kb_v3_add(kb_v3_scale(n, h), kb_v3_add(kb_v3_scale(u, c[k][0] * h), kb_v3_scale(v, c[k][1] * h)));
            vx->n = n;
            vx->u = (c[k][0] + 1) * 0.5f; vx->v = 1.0f - (c[k][1] + 1) * 0.5f;
        }
        uint16_t b = (uint16_t)(f * 4);
        uint16_t *ix = &m->idx[f * 6];
        ix[0] = b; ix[1] = (uint16_t)(b + 1); ix[2] = (uint16_t)(b + 2); ix[3] = b; ix[4] = (uint16_t)(b + 2); ix[5] = (uint16_t)(b + 3);
    }
    return m;
}

kb3d_mesh *kb3d_mesh_plane(float w, float d, float rep) {
    kb3d_mesh *m = kb3d_mesh_new(4, 2);
    if (!m) return NULL;
    static const float c[4][2] = { { -0.5f, 0.5f }, { 0.5f, 0.5f }, { 0.5f, -0.5f }, { -0.5f, -0.5f } };
    for (int k = 0; k < 4; k++) {
        m->v[k].p = kb_v3(c[k][0] * w, 0, c[k][1] * d);
        m->v[k].n = kb_v3(0, 1, 0);
        m->v[k].u = (c[k][0] + 0.5f) * rep; m->v[k].v = (c[k][1] + 0.5f) * rep;
    }
    uint16_t ix[6] = { 0, 1, 2, 0, 2, 3 };
    memcpy(m->idx, ix, sizeof ix);
    return m;
}

static kb3d_mesh *param_grid(int nu, int nv, void (*f)(float u, float v, const float *k, kb_vec3 *p, kb_vec3 *n), const float *k) {
    kb3d_mesh *m = kb3d_mesh_new((nu + 1) * (nv + 1), nu * nv * 2);
    if (!m) return NULL;
    for (int j = 0; j <= nv; j++)
        for (int i = 0; i <= nu; i++) {
            kb3d_vertex *vx = &m->v[j * (nu + 1) + i];
            vx->u = (float)i / nu; vx->v = (float)j / nv;
            f(vx->u, vx->v, k, &vx->p, &vx->n);
        }
    int t = 0;
    for (int j = 0; j < nv; j++)
        for (int i = 0; i < nu; i++) {
            uint16_t a = (uint16_t)(j * (nu + 1) + i), b = (uint16_t)(a + 1), c = (uint16_t)(a + nu + 1), d = (uint16_t)(c + 1);
            uint16_t *ix = &m->idx[t * 3];
            ix[0] = a; ix[1] = c; ix[2] = b; ix[3] = b; ix[4] = c; ix[5] = d;
            /* make each triangle counter-clockwise around its outward (vertex) normal, whatever the
             * parametrisation's handedness; degenerate pole triangles are left as they are */
            for (int h = 0; h < 2; h++) {
                uint16_t *q = &ix[h * 3];
                kb_vec3 g = kb_v3_cross(kb_v3_sub(m->v[q[1]].p, m->v[q[0]].p), kb_v3_sub(m->v[q[2]].p, m->v[q[0]].p));
                kb_vec3 nn = kb_v3_add(m->v[q[0]].n, kb_v3_add(m->v[q[1]].n, m->v[q[2]].n));
                if (kb_v3_dot(g, nn) < 0) { uint16_t tmp = q[1]; q[1] = q[2]; q[2] = tmp; }
            }
            t += 2;
        }
    return m;
}

static void sphere_f(float u, float v, const float *k, kb_vec3 *p, kb_vec3 *n) {
    float th = u * 2.0f * (float)M_PI, ph = v * (float)M_PI;
    *n = kb_v3(kb_sinf(ph) * kb_cosf(th), kb_cosf(ph), kb_sinf(ph) * kb_sinf(th));
    *p = kb_v3_scale(*n, k[0]);
}
kb3d_mesh *kb3d_mesh_sphere(float r, int seg, int rings) {
    float k[1] = { r };
    if (seg < 3) seg = 3;
    if (rings < 2) rings = 2;
    return param_grid(seg, rings, sphere_f, k);
}

static void torus_f(float u, float v, const float *k, kb_vec3 *p, kb_vec3 *n) {
    float th = u * 2.0f * (float)M_PI, ph = v * 2.0f * (float)M_PI;
    kb_vec3 c = kb_v3(kb_cosf(th) * k[0], 0, kb_sinf(th) * k[0]);
    *n = kb_v3(kb_cosf(ph) * kb_cosf(th), kb_sinf(ph), kb_cosf(ph) * kb_sinf(th));
    *p = kb_v3_add(c, kb_v3_scale(*n, k[1]));
}
kb3d_mesh *kb3d_mesh_torus(float R_, float r, int seg, int sides) {
    float k[2] = { R_, r };
    if (seg < 3) seg = 3;
    if (sides < 3) sides = 3;
    return param_grid(seg, sides, torus_f, k);
}

/* Bézier teapot: tess×tess quads per patch. Data is z-up; converted to y-up. */
static void bern(float t, float b[4], float d[4]) {
    float s = 1.0f - t;
    b[0] = s * s * s; b[1] = 3 * t * s * s; b[2] = 3 * t * t * s; b[3] = t * t * t;
    d[0] = -3 * s * s; d[1] = 3 * s * s - 6 * t * s; d[2] = 6 * t * s - 3 * t * t; d[3] = 3 * t * t;
}

static void teapot_eval(int patch, float u, float v, kb_vec3 *p, kb_vec3 *du, kb_vec3 *dv) {
    float bu[4], bv[4], dbu[4], dbv[4];
    bern(u, bu, dbu); bern(v, bv, dbv);
    *p = *du = *dv = kb_v3(0, 0, 0);
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) {
            const float *c = &kb_teapot_points[kb_teapot_patches[patch * 16 + i * 4 + j] * 3];
            kb_vec3 q = kb_v3(c[0], c[2], -c[1]);
            *p = kb_v3_add(*p, kb_v3_scale(q, bu[i] * bv[j]));
            *du = kb_v3_add(*du, kb_v3_scale(q, dbu[i] * bv[j]));
            *dv = kb_v3_add(*dv, kb_v3_scale(q, bu[i] * dbv[j]));
        }
}

/* Ray/triangle intersection (Möller–Trumbore), t > 1e-4 only. */
static bool ray_tri(kb_vec3 o, kb_vec3 d, kb_vec3 a, kb_vec3 b, kb_vec3 c) {
    kb_vec3 e1 = kb_v3_sub(b, a), e2 = kb_v3_sub(c, a), pv = kb_v3_cross(d, e2);
    float det = kb_v3_dot(e1, pv);
    if (fabsf(det) < 1e-9f) return false;
    float inv = 1.0f / det;
    kb_vec3 tv = kb_v3_sub(o, a);
    float u = kb_v3_dot(tv, pv) * inv;
    if (u < 0 || u > 1) return false;
    kb_vec3 q = kb_v3_cross(tv, e1);
    float v = kb_v3_dot(d, q) * inv;
    if (v < 0 || u + v > 1) return false;
    return kb_v3_dot(e2, q) * inv > 1e-4f;
}

/* The classic patch data does not orient every patch the same way. Make each patch face outwards:
 * from a few points on the patch, shoot a ray along the normal and count surface crossings; an odd
 * count (majority vote) means the normal points inside, so flip the patch's normals and winding. */
static void orient_patches(kb3d_mesh *m, int npatch, int verts_per, int tris_per, int tess) {
    static const float S[3][2] = { { 0.5f, 0.5f }, { 0.3f, 0.6f }, { 0.7f, 0.35f } };
    for (int pt = 0; pt < npatch; pt++) {
        int inward = 0;
        for (int k = 0; k < 3; k++) {
            int i = (int)(S[k][0] * (float)tess), j = (int)(S[k][1] * (float)tess);
            const kb3d_vertex *sv_ = &m->v[pt * verts_per + j * (tess + 1) + i];
            kb_vec3 dir = sv_->n;
            if (kb_v3_len(dir) < 0.5f) continue;
            dir = kb_v3_norm(kb_v3_add(dir, kb_v3(0.0123f, 0.0071f, -0.0093f)));   /* avoid grazing edges exactly */
            kb_vec3 o = kb_v3_add(sv_->p, kb_v3_scale(dir, 1e-3f));
            int hits = 0;
            for (int t = 0; t < m->ntri; t++) {
                const uint16_t *ix = &m->idx[t * 3];
                hits += ray_tri(o, dir, m->v[ix[0]].p, m->v[ix[1]].p, m->v[ix[2]].p);
            }
            inward += hits & 1;
        }
        if (inward >= 2) {
            for (int v = 0; v < verts_per; v++) m->v[pt * verts_per + v].n = kb_v3_scale(m->v[pt * verts_per + v].n, -1.0f);
            for (int t = 0; t < tris_per; t++) {
                uint16_t *ix = &m->idx[(pt * tris_per + t) * 3];
                uint16_t tmp = ix[1]; ix[1] = ix[2]; ix[2] = tmp;
            }
        }
    }
}

kb3d_mesh *kb3d_mesh_teapot(int tess) {
    if (tess < 2) tess = 2;
    if (tess > 10) tess = 10;
    int per = (tess + 1) * (tess + 1);
    kb3d_mesh *m = kb3d_mesh_new(KB_TEAPOT_PATCHES * per, KB_TEAPOT_PATCHES * tess * tess * 2);
    if (!m) return NULL;
    int t = 0;
    for (int pt = 0; pt < KB_TEAPOT_PATCHES; pt++) {
        for (int j = 0; j <= tess; j++)
            for (int i = 0; i <= tess; i++) {
                float u = (float)i / tess, v = (float)j / tess;
                kb_vec3 p, du, dv;
                teapot_eval(pt, u, v, &p, &du, &dv);
                kb_vec3 n = kb_v3_cross(du, dv);
                if (kb_v3_len(n) < 1e-5f) {   /* cusp: nudge inside the patch */
                    kb_vec3 p2, du2, dv2;
                    teapot_eval(pt, u < 0.5f ? u + 0.01f : u - 0.01f, v < 0.5f ? v + 0.01f : v - 0.01f, &p2, &du2, &dv2);
                    n = kb_v3_cross(du2, dv2);
                }
                kb3d_vertex *vx = &m->v[pt * per + j * (tess + 1) + i];
                vx->p = kb_v3(p.x, p.y - 1.5f, p.z);
                vx->n = kb_v3_norm(n);
                vx->u = u; vx->v = v;
            }
        for (int j = 0; j < tess; j++)
            for (int i = 0; i < tess; i++) {
                uint16_t a = (uint16_t)(pt * per + j * (tess + 1) + i), b = (uint16_t)(a + 1), c = (uint16_t)(a + tess + 1), d = (uint16_t)(c + 1);
                uint16_t *ix = &m->idx[t * 3];
                /* winding matches du × dv so two-sided lighting picks the correct side */
                ix[0] = a; ix[1] = b; ix[2] = d; ix[3] = a; ix[4] = d; ix[5] = c;
                t += 2;
            }
    }
    orient_patches(m, KB_TEAPOT_PATCHES, per, tess * tess * 2, tess);
    return m;
}

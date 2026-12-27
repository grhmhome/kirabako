/* Kirabako — 2D rasteriser. Writes palette indices only. All loops are bounded by the
 * clip rectangle, and coordinates are clipped in 64-bit arithmetic, so hostile or huge
 * arguments can neither write out of bounds nor stall the frame. */
#include "kirabako/kb_gfx2d.h"
#include "kirabako/kb_math.h"
#include "kirabako/kb_debug.h"
#include "kb_font_data.h"
#include "kb_font_ext.h"

#include <math.h>
#include <string.h>
#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#define KB_NEON 1
#endif

typedef struct draw_state {
    kb_surface *target;
    int  cx0, cy0, cx1, cy1;            /* clip, half-open, already intersected with target */
    int  ux, uy, uw, uh;                /* user clip request (before intersecting) */
    bool user_clip;
    int  camx, camy;
    kb_color remap[KB_PALETTE_SIZE];    /* draw-time ink remap */
    uint16_t fill_pattern;
    kb_color fill_alt;
} draw_state;

static draw_state S;
static bool S_init;
static draw_state g_stack[8];
static int g_sp;
static uint32_t g_calls;
static uint64_t g_pixels;   /* pixels gone over: a picture's see-through ones count too, the work is the same */

uint32_t kb_gfx_draw_calls(void) { return g_calls; }
uint64_t kb_gfx_pixels(void) { return g_pixels; }
void kb_gfx_draw_calls_reset(void) { g_calls = 0; g_pixels = 0; }

static void recompute_clip(void) {
    kb_surface *t = S.target;
    int x0 = 0, y0 = 0, x1 = t->w, y1 = t->h;
    if (S.user_clip) {
        long long ux1 = (long long)S.ux + S.uw, uy1 = (long long)S.uy + S.uh;
        if (S.ux > x0) x0 = S.ux;
        if (S.uy > y0) y0 = S.uy;
        if (ux1 < x1) x1 = (int)(ux1 < 0 ? 0 : ux1);
        if (uy1 < y1) y1 = (int)(uy1 < 0 ? 0 : uy1);
        if (x1 < x0) x1 = x0;
        if (y1 < y0) y1 = y0;
    }
    S.cx0 = x0; S.cy0 = y0; S.cx1 = x1; S.cy1 = y1;
}

void kb_draw_state_reset(void) {
    memset(&S, 0, sizeof S);
    S.target = kb_screen();
    for (int i = 0; i < KB_PALETTE_SIZE; i++) S.remap[i] = (kb_color)i;
    S.fill_alt = KB_TRANSPARENT;
    recompute_clip();
    S_init = true;
}

static inline void ensure(void) { if (!S_init) kb_draw_state_reset(); g_calls++; }

void kb_draw_state_push(void) {
    if (!S_init) kb_draw_state_reset();
    if (g_sp < 8) g_stack[g_sp++] = S;
    else kb_log(KB_LOG_WARN, "draw state stack overflow");
}
void kb_draw_state_pop(void) {
    if (g_sp > 0) S = g_stack[--g_sp];
}

void kb_target(kb_surface *s) { ensure(); S.target = s ? s : kb_screen(); S.user_clip = false; recompute_clip(); }
/* a surface goes away: nothing may draw on it any more */
void kb_gfx__forget(const kb_surface *s) {
    if (S_init && S.target == s) { S.target = kb_screen(); S.user_clip = false; recompute_clip(); }
    for (int i = 0; i < g_sp; i++)
        if (g_stack[i].target == s) {
            const draw_state now = S;
            S = g_stack[i];
            S.target = kb_screen();
            S.user_clip = false;
            recompute_clip();
            g_stack[i] = S;
            S = now;
        }
}
kb_surface *kb_get_target(void) { ensure(); return S.target; }
void kb_clip(int x, int y, int w, int h) {
    ensure();
    if (w < 0) w = 0;
    if (h < 0) h = 0;
    S.ux = x; S.uy = y; S.uw = w; S.uh = h; S.user_clip = true;
    recompute_clip();
}
void kb_clip_reset(void) { ensure(); S.user_clip = false; recompute_clip(); }
void kb_camera(int x, int y) { ensure(); S.camx = x; S.camy = y; }
void kb_camera_get(int *x, int *y) { ensure(); if (x) *x = S.camx; if (y) *y = S.camy; }

void kb_draw_pal(kb_color from, kb_color to) {
    ensure();
    if (!kb_color_is_opaque(from) || !kb_color_is_valid(to)) {
        kb_violation_report(KB_VSRC_DRAWPAL, kb_color_is_opaque(from) ? to : from);
        return;
    }
    S.remap[from] = to;
}
void kb_draw_pal_reset(void) { ensure(); for (int i = 0; i < KB_PALETTE_SIZE; i++) S.remap[i] = (kb_color)i; }

void kb_fillp(uint16_t pattern, kb_color alt) {
    ensure();
    if (!kb_color_is_valid(alt)) { kb_violation_report(KB_VSRC_FILLP, alt); return; }
    S.fill_pattern = pattern; S.fill_alt = alt;
}
void kb_fillp_reset(void) { ensure(); S.fill_pattern = 0; S.fill_alt = KB_TRANSPARENT; }

uint16_t kb_dither_pattern(int level) {
    static const uint8_t bayer[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
    if (level <= 0) return 0;
    if (level >= 16) return 0xFFFF;
    uint16_t p = 0;
    for (int i = 0; i < 16; i++)
        if (bayer[i] < level) p |= (uint16_t)(1u << (15 - i));
    return p;
}

/* ---------------------------------------------------------------- core writes */
static inline bool chk(kb_color c, kb_vsource src) {
    if (kb_color_is_valid(c)) return true;
    kb_violation_report(src, c);
    return false;
}

static inline kb_color ink(kb_color c) { return c == KB_TRANSPARENT ? c : S.remap[c]; }

/* Write one pixel in target coordinates; caller guarantees it is inside the clip. */
static inline void plot_raw(int x, int y, kb_color c) {
    if (S.fill_pattern) {
        int bit = 15 - ((y & 3) * 4 + (x & 3));
        if (S.fill_pattern & (1u << bit)) {
            if (S.fill_alt == KB_TRANSPARENT) return;
            c = ink(S.fill_alt);
        }
    }
    S.target->pixels[(size_t)y * (size_t)S.target->pitch + (size_t)x] = c;
}

static inline void plot(long long x, long long y, kb_color c) {
    if (x < S.cx0 || y < S.cy0 || x >= S.cx1 || y >= S.cy1) return;
    g_pixels++;
    plot_raw((int)x, (int)y, c);
}

/* n pixels of one colour. Most rows of a small game's rectangles are a few pixels: those are written here, a call
 * to memset() would cost more than the row. */
static inline void put_run(uint8_t *p, int n, kb_color c) {
    if (n > 16) { memset(p, c, (size_t)n); return; }
    uint64_t w = c * 0x0101010101010101ull;
    if (n >= 8) { memcpy(p, &w, 8); memcpy(p + n - 8, &w, 8); }
    else if (n >= 4) { memcpy(p, &w, 4); memcpy(p + n - 4, &w, 4); }
    else if (n > 0) { p[0] = c; p[n >> 1] = c; p[n - 1] = c; }
}

/* n > 0 pixels of a row from x0 on in the fill pattern, which repeats every four pixels (see plot_raw): worked out
 * once, then written eight at a time */
static void put_pattern(int x0, int n, int y, kb_color c) {
    uint8_t *p = S.target->pixels + (size_t)y * (size_t)S.target->pitch + (size_t)x0;
    unsigned bits = (unsigned)(S.fill_pattern >> (12 - (y & 3) * 4)) & 15u;
    bool skip = S.fill_alt == KB_TRANSPARENT;
    if (skip && bits == 15u) return;
    if (!bits) { put_run(p, n, c); return; }
    kb_color alt = skip ? 0 : ink(S.fill_alt);
    uint8_t col[8], keep[8];   /* what is written, and where the picture stays as it is */
    for (int i = 0; i < 8; i++) {
        bool on = (bits & (8u >> ((x0 + i) & 3))) != 0;
        col[i] = on ? alt : c;
        keep[i] = on && skip ? 0xFF : 0;
    }
    uint64_t w, k;
    memcpy(&w, col, 8);
    memcpy(&k, keep, 8);
    int i = 0;
    if (!skip) for (; i + 8 <= n; i += 8) memcpy(p + i, &w, 8);
    else for (; i + 8 <= n; i += 8) {
        uint64_t d;
        memcpy(&d, p + i, 8);
        d = (d & k) | w;   /* w is 0 where the picture stays */
        memcpy(p + i, &d, 8);
    }
    for (int j = 0; i < n; i++, j++) if (!keep[j]) p[i] = col[j];
}

/* Horizontal span in target coordinates, clipped. */
static inline void span(long long x0, long long x1, long long y, kb_color c) {
    if (y < S.cy0 || y >= S.cy1) return;
    if (x0 > x1) { long long t = x0; x0 = x1; x1 = t; }
    if (x0 < S.cx0) x0 = S.cx0;
    if (x1 >= S.cx1) x1 = S.cx1 - 1;
    if (x0 > x1) return;
    int n = (int)(x1 - x0 + 1);
    g_pixels += (uint64_t)n;
    if (S.fill_pattern) put_pattern((int)x0, n, (int)y, c);
    else put_run(S.target->pixels + (size_t)y * (size_t)S.target->pitch + (size_t)x0, n, c);
}

/* ---------------------------------------------------------------- primitives */
void kb_cls(kb_color c) {
    ensure();
    if (!chk(c, KB_VSRC_CLS)) return;
    kb_color k = ink(c);
    if (S.cx1 > S.cx0 && S.cy1 > S.cy0) g_pixels += (uint64_t)(S.cx1 - S.cx0) * (uint64_t)(S.cy1 - S.cy0);
    for (int y = S.cy0; y < S.cy1; y++)
        if (S.cx1 > S.cx0)
            memset(S.target->pixels + (size_t)y * (size_t)S.target->pitch + (size_t)S.cx0, k, (size_t)(S.cx1 - S.cx0));
}

void kb_pset(int x, int y, kb_color c) {
    ensure();
    if (!chk(c, KB_VSRC_PSET)) return;
    plot((long long)x - S.camx, (long long)y - S.camy, ink(c));
}

kb_color kb_pget(int x, int y) {
    ensure();
    long long tx = (long long)x - S.camx, ty = (long long)y - S.camy;
    if (tx < 0 || ty < 0 || tx >= S.target->w || ty >= S.target->h) return KB_TRANSPARENT;
    return S.target->pixels[(size_t)ty * (size_t)S.target->pitch + (size_t)tx];
}

/* Cohen–Sutherland in 64-bit, against the clip rect (inclusive bounds). */
static int outcode(long long x, long long y) {
    int c = 0;
    if (x < S.cx0) c |= 1; else if (x > S.cx1 - 1) c |= 2;
    if (y < S.cy0) c |= 4; else if (y > S.cy1 - 1) c |= 8;
    return c;
}

static bool clip_line(long long *x0, long long *y0, long long *x1, long long *y1) {
    if (S.cx1 <= S.cx0 || S.cy1 <= S.cy0) return false;
    int c0 = outcode(*x0, *y0), c1 = outcode(*x1, *y1);
    for (int iter = 0; iter < 8; iter++) {
        if (!(c0 | c1)) return true;
        if (c0 & c1) return false;
        int co = c0 ? c0 : c1;
        double x, y;
        double dx = (double)(*x1 - *x0), dy = (double)(*y1 - *y0);
        if (co & 8)      { y = S.cy1 - 1; x = *x0 + dx * ((y - *y0) / dy); }
        else if (co & 4) { y = S.cy0;     x = *x0 + dx * ((y - *y0) / dy); }
        else if (co & 2) { x = S.cx1 - 1; y = *y0 + dy * ((x - *x0) / dx); }
        else             { x = S.cx0;     y = *y0 + dy * ((x - *x0) / dx); }
        long long ix = llround(x), iy = llround(y);
        if (co == c0) { *x0 = ix; *y0 = iy; c0 = outcode(ix, iy); }
        else          { *x1 = ix; *y1 = iy; c1 = outcode(ix, iy); }
    }
    return !(c0 | c1);
}

void kb_line(int ax, int ay, int bx, int by, kb_color c) {
    ensure();
    if (!chk(c, KB_VSRC_LINE)) return;
    long long x0 = (long long)ax - S.camx, y0 = (long long)ay - S.camy;
    long long x1 = (long long)bx - S.camx, y1 = (long long)by - S.camy;
    if (!clip_line(&x0, &y0, &x1, &y1)) return;
    kb_color k = ink(c);
    /* Bresenham's line. Both ends are inside the clip rectangle now, so all of it is: no pixel needs a check, and
     * the numbers are small. One step is made in the longer direction for every pixel, one in the other now and then. */
    const int dx = (int)(x1 > x0 ? x1 - x0 : x0 - x1), dy = (int)(y1 > y0 ? y1 - y0 : y0 - y1);
    const int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, n = dx > dy ? dx : dy;
    int err = dx - dy, x = (int)x0, y = (int)y0;
    g_pixels += (uint64_t)n + 1u;
    if (!S.fill_pattern) {
        const ptrdiff_t pitch = (ptrdiff_t)S.target->pitch, down = sy * pitch;
        uint8_t *p = S.target->pixels + (ptrdiff_t)y * pitch + x;
        if (dx >= dy)
            for (int i = 0;; i++) {
                *p = k;
                if (i == n) break;
                if (2 * err <= dx) { err += dx; p += down; }
                err -= dy;
                p += sx;
            }
        else
            for (int i = 0;; i++) {
                *p = k;
                if (i == n) break;
                if (2 * err >= -dy) { err -= dy; p += sx; }
                err += dx;
                p += down;
            }
        return;
    }
    for (int i = 0;; i++) {
        plot_raw(x, y, k);
        if (i == n) break;
        int e2 = 2 * err;
        if (e2 >= -dy) { err -= dy; x += sx; }
        if (e2 <= dx) { err += dx; y += sy; }
    }
}

void kb_hline(int x0, int x1, int y, kb_color c) {
    ensure();
    if (!chk(c, KB_VSRC_LINE)) return;
    span((long long)x0 - S.camx, (long long)x1 - S.camx, (long long)y - S.camy, ink(c));
}

void kb_vline(int x, int y0, int y1, kb_color c) {
    ensure();
    if (!chk(c, KB_VSRC_LINE)) return;
    long long tx = (long long)x - S.camx, a = (long long)y0 - S.camy, b = (long long)y1 - S.camy;
    if (a > b) { long long t = a; a = b; b = t; }
    if (a < S.cy0) a = S.cy0;
    if (b >= S.cy1) b = S.cy1 - 1;
    if (tx < S.cx0 || tx >= S.cx1) return;
    kb_color k = ink(c);
    for (long long y = a; y <= b; y++) plot_raw((int)tx, (int)y, k);
}

static void fill_rect_t(long long x, long long y, long long w, long long h, kb_color k) {
    if (w <= 0 || h <= 0) return;
    long long x1 = x + w, y1 = y + h;
    if (x < S.cx0) x = S.cx0;
    if (y < S.cy0) y = S.cy0;
    if (x1 > S.cx1) x1 = S.cx1;
    if (y1 > S.cy1) y1 = S.cy1;
    if (x >= x1 || y >= y1) return;
    const int n = (int)(x1 - x);
    g_pixels += (uint64_t)n * (uint64_t)(y1 - y);
    if (S.fill_pattern) { for (int yy = (int)y; yy < (int)y1; yy++) put_pattern((int)x, n, yy, k); return; }
    const size_t pitch = (size_t)S.target->pitch;
    uint8_t *p = S.target->pixels + (size_t)y * pitch + (size_t)x;
    for (int rows = (int)(y1 - y); rows > 0; rows--, p += pitch) put_run(p, n, k);
}

void kb_rectfill(int x, int y, int w, int h, kb_color c) {
    ensure();
    if (!chk(c, KB_VSRC_RECT)) return;
    fill_rect_t((long long)x - S.camx, (long long)y - S.camy, w, h, ink(c));
}

void kb_rect(int x, int y, int w, int h, kb_color c) {
    ensure();
    if (!chk(c, KB_VSRC_RECT) || w <= 0 || h <= 0) return;
    long long tx = (long long)x - S.camx, ty = (long long)y - S.camy;
    kb_color k = ink(c);
    fill_rect_t(tx, ty, w, 1, k);
    if (h > 1) fill_rect_t(tx, ty + h - 1, w, 1, k);
    if (h > 2) {
        fill_rect_t(tx, ty + 1, 1, h - 2, k);
        if (w > 1) fill_rect_t(tx + w - 1, ty + 1, 1, h - 2, k);
    }
}

#define KB_MAX_RADIUS 16384

void kb_circ(int cx, int cy, int r, kb_color c) {
    ensure();
    if (!chk(c, KB_VSRC_CIRC) || r < 0 || r > KB_MAX_RADIUS) return;
    long long x0 = (long long)cx - S.camx, y0 = (long long)cy - S.camy;
    if (x0 + r < S.cx0 || x0 - r >= S.cx1 || y0 + r < S.cy0 || y0 - r >= S.cy1) return;
    kb_color k = ink(c);
    long long x = r, y = 0, err = 1 - r;
    while (x >= y) {
        plot(x0 + x, y0 + y, k); plot(x0 - x, y0 + y, k);
        plot(x0 + x, y0 - y, k); plot(x0 - x, y0 - y, k);
        plot(x0 + y, y0 + x, k); plot(x0 - y, y0 + x, k);
        plot(x0 + y, y0 - x, k); plot(x0 - y, y0 - x, k);
        y++;
        if (err < 0) err += 2 * y + 1;
        else { x--; err += 2 * (y - x) + 1; }
    }
}

void kb_circfill(int cx, int cy, int r, kb_color c) {
    ensure();
    if (!chk(c, KB_VSRC_CIRC) || r < 0 || r > KB_MAX_RADIUS) return;
    long long x0 = (long long)cx - S.camx, y0 = (long long)cy - S.camy;
    long long ya = y0 - r, yb = y0 + r;
    if (ya < S.cy0) ya = S.cy0;
    if (yb >= S.cy1) yb = S.cy1 - 1;
    kb_color k = ink(c);
    long long rr = (long long)r * r + r;   /* +r gives rounder small circles */
    long long dx = -1;   /* the whole part of the square root of d: one root, then counted along from row to row */
    for (long long y = ya; y <= yb; y++) {
        long long dy = y - y0;
        long long d = rr - dy * dy;
        if (d < 0) continue;
        if (dx < 0) dx = (long long)sqrt((double)d);
        while ((dx + 1) * (dx + 1) <= d) dx++;
        while (dx * dx > d) dx--;
        span(x0 - dx, x0 + dx, y, k);
    }
}

/* one side of a triangle, followed down row by row: its x is q + r/d */
typedef struct { int64_t q, r, d, qs, rs; } tri_edge;
static void edge_div(int64_t a, int64_t d, int64_t *q, int64_t *r) {   /* rounds down; d > 0 */
    *q = a / d;
    *r = a % d;
    if (*r < 0) { *r += d; (*q)--; }
}
static tri_edge edge_from(const int64_t *x, const int64_t *y, int a, int b, int64_t row) {
    tri_edge e = { x[a], 0, y[b] - y[a], 0, 0 };
    if (e.d == 0) { e.d = 1; return e; }
    edge_div(x[b] - x[a], e.d, &e.qs, &e.rs);
    if (row != y[a]) {
        int64_t q;
        edge_div((x[b] - x[a]) * (row - y[a]), e.d, &q, &e.r);
        e.q += q;
    }
    return e;
}
static inline void edge_down(tri_edge *e) {
    e->q += e->qs;
    e->r += e->rs;
    if (e->r >= e->d) { e->r -= e->d; e->q++; }
}

#define TRI_FAR 1000000000LL   /* corners farther away than this are moved in: the products below must fit */
static int64_t tri_near(long long v) { return v < -TRI_FAR ? -TRI_FAR : v > TRI_FAR ? TRI_FAR : v; }

/* Every pixel whose centre row crosses the triangle between its left and right side, sides included. All in whole
 * numbers: a side's x is followed as a quotient and a remainder, exactly. */
void kb_trifill(int ax, int ay, int bx, int by, int cx, int cy, kb_color c) {
    ensure();
    if (!chk(c, KB_VSRC_TRI)) return;
    int64_t x[3] = { tri_near((long long)ax - S.camx), tri_near((long long)bx - S.camx), tri_near((long long)cx - S.camx) };
    int64_t y[3] = { tri_near((long long)ay - S.camy), tri_near((long long)by - S.camy), tri_near((long long)cy - S.camy) };
    /* sort by y */
    for (int i = 0; i < 2; i++)
        for (int j = 0; j < 2 - i; j++)
            if (y[j] > y[j + 1]) {
                int64_t t = y[j]; y[j] = y[j + 1]; y[j + 1] = t;
                t = x[j]; x[j] = x[j + 1]; x[j + 1] = t;
            }
    int64_t ya = y[0] < S.cy0 ? S.cy0 : y[0], yb = y[2] >= S.cy1 ? S.cy1 - 1 : y[2];
    if (ya > yb) return;
    if ((x[0] < S.cx0 - 1 && x[1] < S.cx0 - 1 && x[2] < S.cx0 - 1) || (x[0] > S.cx1 + 1 && x[1] > S.cx1 + 1 && x[2] > S.cx1 + 1)) return;
    kb_color k = ink(c);
    tri_edge l = edge_from(x, y, 0, 2, ya), r;   /* the long side, and the two short ones after each other */
    bool upper = ya < y[1] || (ya == y[1] && y[1] != y[0]);
    r = upper ? edge_from(x, y, 0, 1, ya) : edge_from(x, y, 1, 2, ya);
    for (int64_t yy = ya;; ) {
        /* the leftmost whole x not left of the left side, the rightmost not right of the right one */
        int64_t lc = l.q + (l.r > 0), rc = r.q + (r.r > 0);
        int64_t x0 = lc < rc ? lc : rc, x1 = l.q > r.q ? l.q : r.q;
        if (x1 >= S.cx0 - 1 && x0 <= S.cx1 + 1) {
            if (x0 < S.cx0 - 1) x0 = S.cx0 - 1;
            if (x1 > S.cx1 + 1) x1 = S.cx1 + 1;
            span(x0, x1, yy, k);
        }
        if (++yy > yb) break;
        edge_down(&l);
        if (upper && yy > y[1]) { upper = false; r = edge_from(x, y, 1, 2, yy); }
        else edge_down(&r);
    }
}

/* -------------------------------------------------------------------- blits */
static inline void blit_px(int x, int y, uint8_t v) {
    if (v == KB_TRANSPARENT) return;
    if (v >= KB_PALETTE_SIZE) { kb_violation_report(KB_VSRC_BLIT, v); return; }
    kb_color k = S.remap[v];
    if (k == KB_TRANSPARENT) return;
    S.target->pixels[(size_t)y * (size_t)S.target->pitch + (size_t)x] = k;
}

static bool clamp_src(const kb_surface *src, int *sx, int *sy, int *sw, int *sh) {
    if (!src || !src->pixels) return false;
    long long x0 = *sx, y0 = *sy, x1 = (long long)*sx + *sw, y1 = (long long)*sy + *sh;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > src->w) x1 = src->w;
    if (y1 > src->h) y1 = src->h;
    if (x1 <= x0 || y1 <= y0) return false;
    *sx = (int)x0; *sy = (int)y0; *sw = (int)(x1 - x0); *sh = (int)(y1 - y0);
    return true;
}

/* One row of a picture, 1:1. `step` is 1, or -1 when it is mirrored (s then points at the last pixel). Exactly what
 * blit_px does for every pixel, 16 at a time where the processor can; returns false if the row holds a value that is
 * not a colour (nothing is written for those: the caller goes over the row again to report them). */
static bool blit_row(uint8_t *restrict d, const uint8_t *restrict s, int n, int step) {
    uint8_t bad = 0;
    int i = 0;
#ifdef KB_NEON
    uint8_t t[16];
    memset(t, KB_TRANSPARENT, sizeof t);
    memcpy(t, S.remap, KB_PALETTE_SIZE);
    const uint8x16_t table = vld1q_u8(t), five = vdupq_n_u8(KB_PALETTE_SIZE), clear = vdupq_n_u8(KB_TRANSPARENT);
    uint8x16_t wrong = vdupq_n_u8(0);
    for (; i + 16 <= n; i += 16) {
        uint8x16_t v;
        if (step > 0) v = vld1q_u8(s + i);
        else { v = vrev64q_u8(vld1q_u8(s - i - 15)); v = vextq_u8(v, v, 8); }
        uint8x16_t colour = vcltq_u8(v, five);
        wrong = vorrq_u8(wrong, vbicq_u8(vmvnq_u8(colour), vceqq_u8(v, clear)));
        uint8x16_t k = vorrq_u8(vandq_u8(vqtbl1q_u8(table, v), colour), vmvnq_u8(colour));   /* not a colour: see-through */
        vst1q_u8(d + i, vbslq_u8(vceqq_u8(k, clear), vld1q_u8(d + i), k));
    }
    bad = vmaxvq_u8(wrong);
#endif
    for (; i < n; i++) {
        uint8_t v = s[i * step];
        if (v < KB_PALETTE_SIZE) { uint8_t k = S.remap[v]; if (k != KB_TRANSPARENT) d[i] = k; }
        else bad |= (uint8_t)(v ^ KB_TRANSPARENT);
    }
    return bad == 0;
}

void kb_blit(const kb_surface *src, int sx, int sy, int sw, int sh, int dx, int dy, int flip) {
    ensure();
    if (!clamp_src(src, &sx, &sy, &sw, &sh)) return;
    long long tx = (long long)dx - S.camx, ty = (long long)dy - S.camy;
    long long x0 = tx < S.cx0 ? S.cx0 : tx, y0 = ty < S.cy0 ? S.cy0 : ty;
    long long x1 = tx + sw > S.cx1 ? S.cx1 : tx + sw, y1 = ty + sh > S.cy1 ? S.cy1 : ty + sh;
    if (x1 <= x0 || y1 <= y0) return;
    g_pixels += (uint64_t)(x1 - x0) * (uint64_t)(y1 - y0);
    int first = (int)(x0 - tx), step = 1;
    if (flip & KB_FLIP_H) { first = sw - 1 - first; step = -1; }
    for (long long y = y0; y < y1; y++) {
        int ry = (int)(y - ty);
        int syy = sy + ((flip & KB_FLIP_V) ? sh - 1 - ry : ry);
        const uint8_t *row = src->pixels + (size_t)syy * (size_t)src->pitch + sx + first;
        uint8_t *dst = S.target->pixels + (size_t)y * (size_t)S.target->pitch + (size_t)x0;
        /* a picture drawn onto itself goes pixel by pixel: what is written may be read again */
        if (src->pixels != S.target->pixels && blit_row(dst, row, (int)(x1 - x0), step)) continue;
        for (int i = 0; i < (int)(x1 - x0); i++) blit_px((int)x0 + i, (int)y, row[i * step]);
    }
}

void kb_blit_scaled(const kb_surface *src, int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh, int flip) {
    ensure();
    if (dw <= 0 || dh <= 0 || !clamp_src(src, &sx, &sy, &sw, &sh)) return;
    long long tx = (long long)dx - S.camx, ty = (long long)dy - S.camy;
    long long x0 = tx < S.cx0 ? S.cx0 : tx, y0 = ty < S.cy0 ? S.cy0 : ty;
    long long x1 = tx + dw > S.cx1 ? S.cx1 : tx + dw, y1 = ty + dh > S.cy1 ? S.cy1 : ty + dh;
    if (x1 <= x0 || y1 <= y0) return;
    g_pixels += (uint64_t)(x1 - x0) * (uint64_t)(y1 - y0);
    /* the source column of screen column x is floor((x - tx) * sw / dw): divided once, then counted along exactly */
    const long long q0 = ((x0 - tx) * sw) / dw, r0 = ((x0 - tx) * sw) % dw, qs = sw / dw, rs = sw % dw;
    for (long long y = y0; y < y1; y++) {
        long long ry = ((y - ty) * sh) / dh;
        int syy = sy + (int)((flip & KB_FLIP_V) ? sh - 1 - ry : ry);
        const uint8_t *row = src->pixels + (size_t)syy * (size_t)src->pitch + sx;
        long long rx = q0, rem = r0;
        for (long long x = x0; x < x1; x++) {
            blit_px((int)x, (int)y, row[(flip & KB_FLIP_H) ? sw - 1 - rx : rx]);
            rx += qs;
            rem += rs;
            if (rem >= dw) { rem -= dw; rx++; }
        }
    }
}

void kb_blit_rotated(const kb_surface *src, int sx, int sy, int sw, int sh,
                     float cx, float cy, float angle, float scale, int flip) {
    ensure();
    if (!(scale > 0.0f) || !isfinite(angle) || !isfinite(cx) || !isfinite(cy) || scale > 256.0f) return;
    if (!clamp_src(src, &sx, &sy, &sw, &sh)) return;
    double ca, sa;
    kb_sincos(angle, &sa, &ca);
    double hw = sw * 0.5 * scale, hh = sh * 0.5 * scale;
    double ext = fabs(ca) * hw + fabs(sa) * hh, eyt = fabs(sa) * hw + fabs(ca) * hh;
    double tcx = cx - S.camx, tcy = cy - S.camy;
    double fx0 = floor(tcx - ext), fx1 = ceil(tcx + ext), fy0 = floor(tcy - eyt), fy1 = ceil(tcy + eyt);
    if (fx0 >= S.cx1 || fx1 <= S.cx0 || fy0 >= S.cy1 || fy1 <= S.cy0) return;   /* also: too far out for a whole number */
    long long x0 = fx0 < S.cx0 ? S.cx0 : (long long)fx0, x1 = fx1 > S.cx1 ? S.cx1 : (long long)fx1;
    long long y0 = fy0 < S.cy0 ? S.cy0 : (long long)fy0, y1 = fy1 > S.cy1 ? S.cy1 : (long long)fy1;
    double inv = 1.0 / scale;
    if (x1 > x0 && y1 > y0) g_pixels += (uint64_t)(x1 - x0) * (uint64_t)(y1 - y0);
    for (long long y = y0; y < y1; y++) {
        double py = (double)y + 0.5 - tcy;
        for (long long x = x0; x < x1; x++) {
            double px = (double)x + 0.5 - tcx;
            /* inverse rotation (screen y points down, so +angle turns clockwise) */
            double u = ( ca * px + sa * py) * inv + sw * 0.5;
            double v = (-sa * px + ca * py) * inv + sh * 0.5;
            if (u < 0 || v < 0 || u >= sw || v >= sh) continue;
            int iu = (int)u, iv = (int)v;
            if (flip & KB_FLIP_H) iu = sw - 1 - iu;
            if (flip & KB_FLIP_V) iv = sh - 1 - iv;
            blit_px((int)x, (int)y, src->pixels[(size_t)(sy + iv) * (size_t)src->pitch + (size_t)(sx + iu)]);
        }
    }
}

/* --------------------------------------------------------------------- text
 * Text is UTF-8. The console's own signs (buttons, a heart: characters 127 to 132) are single bytes, as they always
 * were; a byte that starts no proper character shows as '?'. */
#define MADE_N  ((int)(sizeof MADE / sizeof MADE[0]))
#define DRAWN_N ((int)(sizeof DRAWN / sizeof DRAWN[0]))

int kb_text_next(const char **ps) {
    const unsigned char *s = (const unsigned char *)*ps;
    unsigned c = *s++;
    int extra = c >= 0xF0 && c < 0xF5 ? 3 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xC2 && c < 0xE0 ? 1 : 0;
    if (extra) {
        unsigned cp = c & (0x3Fu >> extra);
        int i = 0;
        while (i < extra && (s[i] & 0xC0) == 0x80) cp = (cp << 6) | (s[i++] & 0x3Fu);
        if (i == extra) { *ps = (const char *)s + extra; return (int)cp; }
    }
    *ps = (const char *)s;
    return (int)c;
}

int kb_font_ext_count(void) { return MADE_N + DRAWN_N; }
int kb_font_ext_char(int i) {
    if (i < 0 || i >= MADE_N + DRAWN_N) return 0;
    return i < MADE_N ? MADE[i].cp : DRAWN[i - MADE_N].cp;
}
int kb_font_ext_index(int cp) {
    if (cp < 0xA0) return -1;
    static int last_cp, last_i = -1;   /* the same few letters come again and again */
    if (cp == last_cp) return last_i;
    int found = -1;
    for (int i = 0; i < MADE_N + DRAWN_N && found < 0; i++) if (kb_font_ext_char(i) == cp) found = i;
    last_cp = cp;
    last_i = found;
    return found;
}

const uint8_t *kb_font_glyph(int cp) {
    if (cp >= KB_FONT_FIRST && cp <= KB_FONT_LAST) return kb_font_data[cp - KB_FONT_FIRST];
    int i = kb_font_ext_index(cp);
    if (i < 0) return kb_font_data['?' - KB_FONT_FIRST];
    if (i >= MADE_N) return DRAWN[i - MADE_N].r;
    static uint8_t made[MADE_N][8];
    static bool done[MADE_N];
    if (done[i]) return made[i];
    const made_letter *m = &MADE[i];
    uint8_t *g = made[i];
    memcpy(g, kb_font_data[(unsigned char)m->base - KB_FONT_FIRST], 8);
    if (m->accent >= ACC_CEDIL) {
        g[7] = (uint8_t)(g[7] | ACCENT[m->accent][0]);
    } else {
        if (m->base >= 'A' && m->base <= 'Z')
            for (size_t k = 0; k < sizeof SHORT_CAP / sizeof SHORT_CAP[0]; k++)
                if (SHORT_CAP[k].c == m->base) memcpy(g + 2, SHORT_CAP[k].r, 5);
        g[0] = ACCENT[m->accent][0];   /* (the dot of an i goes) */
        g[1] = ACCENT[m->accent][1];
    }
    done[i] = true;
    return g;
}

int kb_text_width(const char *s) {
    if (!s) return 0;
    int w = 0, best = 0;
    while (*s) {
        if (kb_text_next(&s) == '\n') { if (w > best) best = w; w = 0; continue; }
        w += KB_FONT_CELL_W;
    }
    if (w > best) best = w;
    return best > 0 ? best - 1 : 0;   /* no trailing spacing column */
}

int kb_text(const char *s, int x, int y, kb_color c) {
    ensure();
    if (!s) return 0;
    if (!chk(c, KB_VSRC_TEXT)) return 0;
    kb_color k = ink(c);
    if (k == KB_TRANSPARENT) return kb_text_width(s);
    long long px = (long long)x - S.camx, py = (long long)y - S.camy;
    long long start = px;
    for (const char *p = s; *p;) {
        int ch = kb_text_next(&p);
        if (ch == '\n') { px = start; py += KB_FONT_CELL_H; continue; }
        const uint8_t *g = kb_font_glyph(ch);
        if (px + 5 >= S.cx0 && px < S.cx1 && py + 8 >= S.cy0 && py < S.cy1) {
            for (int row = 0; row < 8; row++) {
                uint8_t bits = g[row];
                if (!bits) continue;
                for (int col = 0; col < 5; col++)
                    if (bits & (0x10 >> col)) {
                        g_pixels++;
                        long long X = px + col, Y = py + row;
                        if (X >= S.cx0 && Y >= S.cy0 && X < S.cx1 && Y < S.cy1)
                            S.target->pixels[(size_t)Y * (size_t)S.target->pitch + (size_t)X] = k;
                    }
            }
        }
        px += KB_FONT_CELL_W;
    }
    return kb_text_width(s);
}

int kb_text_width_scaled(const char *s, int scale) {
    if (scale < 1) scale = 1;
    return kb_text_width(s) * scale;
}

int kb_text_scaled(const char *s, int x, int y, kb_color c, int scale) {
    ensure();
    if (!s) return 0;
    if (!chk(c, KB_VSRC_TEXT)) return 0;
    if (scale < 1) scale = 1;
    if (scale > 8) scale = 8;
    if (scale == 1) return kb_text(s, x, y, c);
    kb_color k = ink(c);
    long long px = (long long)x - S.camx, py = (long long)y - S.camy, start = px;
    for (const char *p = s; *p;) {
        int ch = kb_text_next(&p);
        if (ch == '\n') { px = start; py += (long long)KB_FONT_CELL_H * scale; continue; }
        const uint8_t *g = kb_font_glyph(ch);
        if (px + 5LL * scale >= S.cx0 && px < S.cx1 && py + 8LL * scale >= S.cy0 && py < S.cy1)
            for (int row = 0; row < 8; row++)
                for (int col = 0; col < 5; col++)
                    if (g[row] & (0x10 >> col))
                        fill_rect_t(px + (long long)col * scale, py + (long long)row * scale, scale, scale, k);
        px += (long long)KB_FONT_CELL_W * scale;
    }
    return kb_text_width_scaled(s, scale);
}

int kb_text_centered(const char *s, int cx, int y, kb_color c) {
    return kb_text(s, cx - kb_text_width(s) / 2, y, c);
}

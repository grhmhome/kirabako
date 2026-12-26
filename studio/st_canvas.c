/* Kirabako Studio: software canvas (see st_canvas.h). */
#include "st_canvas.h"
#include <stdlib.h>
#include <string.h>

st_rect st_rect_intersect(st_rect a, st_rect b) {
    int x0 = a.x > b.x ? a.x : b.x, y0 = a.y > b.y ? a.y : b.y;
    int x1 = a.x + a.w < b.x + b.w ? a.x + a.w : b.x + b.w;
    int y1 = a.y + a.h < b.y + b.h ? a.y + a.h : b.y + b.h;
    st_rect r = { x0, y0, x1 - x0, y1 - y0 };
    if (r.w < 0) r.w = 0;
    if (r.h < 0) r.h = 0;
    return r;
}

bool st_rect_contains(st_rect r, int x, int y) { return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h; }

bool st_canvas_resize(st_canvas *c, int w, int h) {
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (c->px && c->w == w && c->h == h) return true;
    uint32_t *p = realloc(c->px, (size_t)w * (size_t)h * sizeof *p);
    if (!p) return false;
    c->px = p;
    c->w = w;
    c->h = h;
    st_canvas_noclip(c);
    return true;
}

void st_canvas_free(st_canvas *c) {
    free(c->px);
    memset(c, 0, sizeof *c);
}

void st_canvas_noclip(st_canvas *c) { c->clip = (st_rect){ 0, 0, c->w, c->h }; }
void st_canvas_clip(st_canvas *c, st_rect r) { c->clip = st_rect_intersect(r, (st_rect){ 0, 0, c->w, c->h }); }

static inline uint32_t blend(uint32_t dst, uint32_t src, unsigned a) {   /* a: 0..255 */
    if (a >= 255) return src | 0xFF000000u;
    if (a == 0) return dst;
    unsigned ia = 255 - a;
    unsigned r = (((src >> 16) & 255) * a + ((dst >> 16) & 255) * ia + 127) / 255;
    unsigned g = (((src >> 8) & 255) * a + ((dst >> 8) & 255) * ia + 127) / 255;
    unsigned b = ((src & 255) * a + (dst & 255) * ia + 127) / 255;
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

void st_canvas_fill(st_canvas *c, st_rect r, uint32_t argb) {
    r = st_rect_intersect(r, c->clip);
    unsigned a = argb >> 24;
    for (int y = r.y; y < r.y + r.h; y++) {
        uint32_t *row = c->px + (size_t)y * (size_t)c->w;
        if (a == 255) for (int x = r.x; x < r.x + r.w; x++) row[x] = argb;
        else for (int x = r.x; x < r.x + r.w; x++) row[x] = blend(row[x], argb, a);
    }
}

void st_canvas_frame(st_canvas *c, st_rect r, int t, uint32_t argb) {
    if (t < 1) t = 1;
    st_canvas_fill(c, (st_rect){ r.x, r.y, r.w, t }, argb);
    st_canvas_fill(c, (st_rect){ r.x, r.y + r.h - t, r.w, t }, argb);
    st_canvas_fill(c, (st_rect){ r.x, r.y + t, t, r.h - 2 * t }, argb);
    st_canvas_fill(c, (st_rect){ r.x + r.w - t, r.y + t, t, r.h - 2 * t }, argb);
}

void st_canvas_mask(st_canvas *c, int x, int y, const uint8_t *mask, int w, int h, uint32_t argb) {
    st_rect r = st_rect_intersect((st_rect){ x, y, w, h }, c->clip);
    unsigned a0 = argb >> 24;
    for (int py = r.y; py < r.y + r.h; py++) {
        uint32_t *row = c->px + (size_t)py * (size_t)c->w;
        const uint8_t *m = mask + (size_t)(py - y) * (size_t)w;
        for (int px = r.x; px < r.x + r.w; px++) {
            unsigned a = m[px - x];
            if (a) row[px] = blend(row[px], argb, a * a0 / 255);
        }
    }
}

void st_canvas_indexed(st_canvas *c, st_rect r, const uint8_t *idx, int w, int h, const uint32_t pal[5], bool checker) {
    if (w <= 0 || h <= 0 || r.w <= 0 || r.h <= 0) return;
    st_rect d = st_rect_intersect(r, c->clip);
    int cell = r.w / w >= 8 ? r.w / w / 2 : 4;   /* checker cell size in canvas pixels */
    for (int y = d.y; y < d.y + d.h; y++) {
        int sy = (int)((long long)(y - r.y) * h / r.h);
        uint32_t *row = c->px + (size_t)y * (size_t)c->w;
        for (int x = d.x; x < d.x + d.w; x++) {
            int sx = (int)((long long)(x - r.x) * w / r.w);
            uint8_t v = idx[(size_t)sy * (size_t)w + (size_t)sx];
            uint32_t ck = ((((x - r.x) / cell) + ((y - r.y) / cell)) & 1) ? 0xFF9A9AA6u : 0xFFC8C8D2u;
            if (v < 5) row[x] = 0xFF000000u | (pal[v] & 0xFFFFFFu);
            else if (v >= 10 && v < 15) row[x] = blend(checker ? ck : row[x], pal[v - 10] & 0xFFFFFFu, 110);   /* onion skin */
            else if (checker) row[x] = ck;
        }
    }
}

void st_canvas_argb(st_canvas *c, st_rect r, const uint32_t *px, int w, int h) {
    if (w <= 0 || h <= 0 || r.w <= 0 || r.h <= 0) return;
    st_rect d = st_rect_intersect(r, c->clip);
    for (int y = d.y; y < d.y + d.h; y++) {
        const uint32_t *src = px + (size_t)((long long)(y - r.y) * h / r.h) * (size_t)w;
        uint32_t *row = c->px + (size_t)y * (size_t)c->w;
        for (int x = d.x; x < d.x + d.w; x++) row[x] = 0xFF000000u | src[(long long)(x - r.x) * w / r.w];
    }
}

void st_canvas_line(st_canvas *c, int x0, int y0, int x1, int y1, uint32_t argb) {
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1, dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (;;) {
        st_canvas_fill(c, (st_rect){ x0, y0, 1, 1 }, argb);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

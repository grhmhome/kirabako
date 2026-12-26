/* Kirabako Studio: moving backgrounds (see st_project.h) — a map's list of them, where each is on the screen, and
 * the ready-made ones, which are ordinary sprites drawn here with a few lines of arithmetic, to use as they are or to
 * change in the sprite editor. The game draws them the same way (studio/runtime/main.lua, "moving backgrounds"). */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "st_project.h"

const char *const st_back_preset_names[ST_BACKP_COUNT] = { "Stars", "Clouds", "Hills", "City at night", "Forest", "Sea", "Cave" };

int st_map_add_back(st_map *m, int sprite) {
    if (m->nback >= ST_MAX_BACKS) return -1;
    m->back[m->nback] = (st_back){ .sprite = sprite, .move_x = 50, .rep_x = true };
    return m->nback++;
}

void st_map_delete_back(st_map *m, int i) {
    if (i < 0 || i >= m->nback) return;
    memmove(&m->back[i], &m->back[i + 1], (size_t)(m->nback - i - 1) * sizeof m->back[0]);
    m->nback--;
    memset(&m->back[m->nback], 0, sizeof m->back[0]);
}

void st_map_move_back(st_map *m, int i, int by) {
    int to = i + by;
    if (i < 0 || i >= m->nback || to < 0 || to >= m->nback) return;
    st_back b = m->back[i];
    m->back[i] = m->back[to];
    m->back[to] = b;
}

/* a whole number of pixels, always rounded down (so left and right of 0 behave the same) */
static int down(double v) { return (int)floor(v + 1e-6); }

void st_back_place(const st_back *b, int w, int h, int cx, int cy, double seconds, int *x, int *y) {
    int px = b->x - down(cx * b->move_x / 100.0) + down(b->drift_x * seconds);
    int py = b->y - down(cy * b->move_y / 100.0) + down(b->drift_y * seconds);
    if (b->rep_x && w > 0) { px %= w; if (px > 0) px -= w; }   /* the first copy starts at or left of the screen's edge */
    if (b->rep_y && h > 0) { py %= h; if (py > 0) py -= h; }
    *x = px;
    *y = py;
}

/* ------------------------------------------------------------------ the ready-made ones */
typedef struct { uint8_t *px; int w, h; uint32_t seed; } art;
static uint32_t rnd(art *a, int n) {
    a->seed = a->seed * 1664525u + 1013904223u;
    return (a->seed >> 12) % (uint32_t)n;
}
static void dot(art *a, int x, int y, int c) {   /* sideways it goes round, so the picture repeats without a seam */
    x = ((x % a->w) + a->w) % a->w;
    if (y >= 0 && y < a->h) a->px[y * a->w + x] = (uint8_t)c;
}
static const uint8_t BAYER[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
/* a mix of two colours: `part` 0..1 of the second */
static int mix(int x, int y, int c0, int c1, double part) { return part * 16.0 > BAYER[y & 3][x & 3] + 0.5 ? c1 : c0; }
/* a smooth line that repeats every w: a few waves whose lengths fit in it */
static double wave(const art *a, double x, int k1, int k2, int k3, double p) {
    double t = x / a->w * 2.0 * 3.14159265358979;
    return 0.55 * sin(t * k1 + p) + 0.3 * sin(t * k2 + p * 2.3) + 0.15 * sin(t * k3 + p * 3.7);
}
static void disc(art *a, int cx, int cy, int r, int c) {
    for (int y = -r; y <= r; y++)
        for (int x = -r; x <= r; x++)
            if (x * x + y * y <= r * r + r / 2) dot(a, cx + x, cy + y, c);
}

/* a new sprite for a background, with a name not yet used; its picture to draw on */
static int sprite_for(st_project *p, const char *name, int w, int h, int pal, art *a, uint32_t seed) {
    char nm[ST_NAME_MAX];
    snprintf(nm, sizeof nm, "%s", name);
    for (int k = 2; k < 100; k++) {
        bool used = false;
        for (int i = 0; i < p->nspr; i++) used = used || !strcmp(p->spr[i].name, nm);
        if (!used) break;
        snprintf(nm, sizeof nm, "%.20s %d", name, k);
    }
    int i = st_project_add_sprite(p, nm, w, h);
    if (i < 0) return -1;
    st_sprite *s = &p->spr[i];
    s->pal = pal;
    s->ox = s->oy = 0;
    memset(s->px, ST_CLEAR, (size_t)w * (size_t)h);
    *a = (art){ .px = s->px, .w = w, .h = h, .seed = seed };
    return i;
}

static void stars(art *a, int n, bool near, bool day) {
    for (int i = 0; i < n; i++) {
        int x = (int)rnd(a, a->w), y = (int)rnd(a, a->h), c = day ? (near ? 1 : 2) : near ? 4 : 2 + (int)rnd(a, 2);
        dot(a, x, y, c);
        if (near && rnd(a, 5) == 0 && y > 0 && y < a->h - 1) { dot(a, x - 1, y, 2); dot(a, x + 1, y, 2); dot(a, x, y - 1, 2); dot(a, x, y + 1, 2); }
    }
}

static void clouds(art *a, int n, int r0, int light, int shade) {
    for (int i = 0; i < n; i++) {
        int cx = i * a->w / n + (int)rnd(a, 26), base = 24 + (int)rnd(a, a->h - 40), k = 4 + (int)rnd(a, 3);
        for (int pass = 0; pass < 2; pass++)   /* its shaded underside first, then the light top over it */
            for (int q = 0; q < k; q++) {
                int r = r0 - (int)(fabs(q - (k - 1) / 2.0) * r0 / k) + (q * 7 + i * 5) % 3;
                for (int y = -r; y <= r; y++)
                    for (int x = -r; x <= r; x++) {
                        int py = base + y + (pass ? 0 : 3);
                        if (x * x + y * y > r * r || py > base + 4) continue;   /* flat underneath */
                        dot(a, cx + (q - k / 2) * (r0 * 4 / 5) + x, py, pass ? mix(cx + x, py, light, shade, y > r / 4 ? 0.35 : 0) : shade);
                    }
            }
    }
}

static void hills(art *a, int top, int swing, int k1, int k2, int k3, double p, int c, int lit) {
    for (int x = 0; x < a->w; x++) {
        double hx = wave(a, x, k1, k2, k3, p), slope = (wave(a, x + 3, k1, k2, k3, p) - wave(a, x - 3, k1, k2, k3, p)) * swing;   /* over 6 pixels */
        int y0 = top - (int)lround(hx * swing);
        for (int y = y0 < 0 ? 0 : y0; y < a->h; y++) {
            double light = (slope > 3 ? 0.8 : slope < 0 ? 0 : slope * 0.27) - (y - y0) / 34.0;   /* the side that faces the light, near its top */
            dot(a, x, y, mix(x, y, c, lit, light < 0 ? 0 : light));
        }
    }
}

static void city(art *a, int lo, int hi, int c, int windows) {
    for (int x = 0; x < a->w;) {
        int w = 14 + (int)rnd(a, 20), hh = lo + (int)rnd(a, hi - lo), y0 = a->h - hh;
        if (x + w > a->w - 10) w = a->w - x;
        for (int y = y0; y < a->h; y++)
            for (int q = 0; q < w; q++) dot(a, x + q, y, c);
        if (rnd(a, 3) == 0) for (int y = y0 - 8; y < y0; y++) dot(a, x + w / 2, y, c);   /* an aerial */
        else if (rnd(a, 2) == 0) for (int q = 3; q < w - 4; q++) { dot(a, x + q, y0 - 1, c); dot(a, x + q, y0 - 2, c); }
        if (windows >= 0)
            for (int y = y0 + 4; y < a->h - 3; y += 6)
                for (int q = 3; q + 2 < w - 1; q += 5)
                    if (rnd(a, 5) < 2) { dot(a, x + q, y, windows); dot(a, x + q + 1, y, windows); dot(a, x + q, y + 1, windows); dot(a, x + q + 1, y + 1, windows); }
        x += w;
    }
}

static void pines(art *a, int n, int lo, int hi, int c, int lit) {
    for (int i = 0; i < n; i++) {
        int cx = i * a->w / n + (int)rnd(a, a->w / n), hh = lo + (int)rnd(a, hi - lo), y0 = a->h - hh;
        for (int y = 0; y < hh; y++) {
            int tier = hh / 4 > 0 ? hh / 4 : 1;
            int half = 1 + (y % tier) * hh / (tier * 6) + y / 9;   /* boughs that widen, then step back in */
            for (int x = -half; x <= half; x++) dot(a, cx + x, y0 + y, mix(cx + x, y, c, lit, x < -half / 3 ? 0.35 : 0));
        }
    }
    for (int x = 0; x < a->w; x++)   /* the ground they stand on */
        for (int y = a->h - 20 - (int)lround(5 * wave(a, x, 2, 5, 9, 1.3)); y < a->h; y++) dot(a, x, y, c);
}

static void sea(art *a, int c, int lit, int foam) {
    for (int y = 0; y < a->h; y++)
        for (int x = 0; x < a->w; x++) dot(a, x, y, mix(x, y, lit, c, 0.1 + 0.9 * y / a->h));
    for (int x = 0; x < a->w; x++) dot(a, x, 0, foam);
    for (int y = 4, step = 4; y < a->h - 2; y += step, step++)   /* rows of wave tops: small and close far away, long and wide near */
        for (int x = (int)rnd(a, 20); x < a->w - 4;) {
            int len = 3 + y / 6 + (int)rnd(a, 3 + y / 8);
            for (int q = 0; q < len; q++) {
                dot(a, x + q, y + (q < len / 4 || q >= len - len / 4 ? 1 : 0), foam);
                if (y > 40 && q > len / 4 && q < len - len / 4) dot(a, x + q, y + 2, lit);
            }
            x += len * 2 + 6 + (int)rnd(a, 14 + y / 3);
        }
}

static void cave(art *a, bool roof, int depth, int c, int lit) {
    for (int x = 0; x < a->w; x++) {
        double v = 0.5 + 0.5 * wave(a, x, 4, 9, 17, roof ? 0.4 : 2.1);
        int len = (int)(depth * (0.25 + 0.75 * v * v));   /* narrow points, wide bays */
        for (int q = 0; q < len && q < a->h; q++) dot(a, x, roof ? q : a->h - 1 - q, mix(x, q, c, lit, q > len - 5 ? 0.5 : 0));
    }
}

bool st_project_back_preset(st_project *p, int map, int preset) {
    if (map < 0 || map >= p->nmap || preset < 0 || preset >= ST_BACKP_COUNT) return false;
    st_map *m = &p->map[map];
    if (p->nspr + 2 > ST_MAX_SPRITES || m->nback + 2 > ST_MAX_BACKS) return false;
    int pal = m->pal, s[2] = { -1, -1 };
    /* on a light background far things are lighter than near ones (as in haze), on a dark one the other way round */
    bool day = m->bg >= 3, white = m->bg == 4;
    int farc = day ? 3 : 2, farl = day ? (white ? 3 : 4) : 3, nearc = day ? 2 : 1, nearl = day ? 3 : 2;
    art a;
    st_back b[2] = { { .rep_x = true, .move_x = 20 }, { .rep_x = true, .move_x = 45 } };
    const char *nm = st_back_preset_names[preset];
    char far[ST_NAME_MAX], near[ST_NAME_MAX];
    snprintf(far, sizeof far, "%.14s far", nm);
    snprintf(near, sizeof near, "%.14s near", nm);
    switch (preset) {
    case ST_BACKP_STARS:
        if ((s[0] = sprite_for(p, far, 240, 240, pal, &a, 11)) >= 0) stars(&a, 90, false, day);
        if ((s[1] = sprite_for(p, near, 240, 240, pal, &a, 29)) >= 0) stars(&a, 34, true, day);
        for (int k = 0; k < 2; k++) { b[k].rep_y = true; b[k].move_x = b[k].move_y = k ? 25 : 10; }
        break;
    case ST_BACKP_CLOUDS:
        if ((s[0] = sprite_for(p, far, 240, 64, pal, &a, 5)) >= 0) clouds(&a, 3, 9, white ? 3 : day ? 4 : 3, white ? 3 : day ? 4 : 2);
        if ((s[1] = sprite_for(p, near, 240, 84, pal, &a, 21)) >= 0) clouds(&a, 2, 15, white ? 3 : 4, day ? 2 : 3);
        b[0].y = 8; b[0].drift_x = -4; b[0].move_x = 10;
        b[1].y = 30; b[1].drift_x = -10; b[1].move_x = 25;
        break;
    case ST_BACKP_HILLS:
        if ((s[0] = sprite_for(p, far, 240, 110, pal, &a, 1)) >= 0) hills(&a, 40, 26, 1, 3, 5, 0.6, farc, farl);
        if ((s[1] = sprite_for(p, near, 240, 80, pal, &a, 1)) >= 0) hills(&a, 34, 18, 2, 3, 7, 2.9, nearc, nearl);
        b[0].y = 130; b[1].y = 160;
        break;
    case ST_BACKP_CITY:
        if ((s[0] = sprite_for(p, far, 240, 130, pal, &a, 3)) >= 0) city(&a, 50, 110, farc, -1);
        if ((s[1] = sprite_for(p, near, 240, 100, pal, &a, 77)) >= 0) city(&a, 26, 80, nearc, day ? 4 : 3);
        b[0].y = 110; b[1].y = 140;
        break;
    case ST_BACKP_FOREST:
        if ((s[0] = sprite_for(p, far, 240, 130, pal, &a, 9)) >= 0) pines(&a, 13, 50, 118, farc, farl);
        if ((s[1] = sprite_for(p, near, 240, 110, pal, &a, 15)) >= 0) pines(&a, 8, 50, 104, nearc, nearl);
        b[0].y = 110; b[1].y = 130;
        break;
    case ST_BACKP_SEA:
        if ((s[0] = sprite_for(p, "Sun", 32, 32, pal, &a, 1)) >= 0) disc(&a, 16, 16, 14, white ? 3 : 4);
        if ((s[1] = sprite_for(p, "Sea", 240, 100, pal, &a, 1)) >= 0) sea(&a, nearc, nearl, 4);
        b[0].x = 160; b[0].y = 40; b[0].rep_x = false; b[0].move_x = 3;
        b[1].y = 140; b[1].move_x = 20; b[1].drift_x = -5;
        break;
    default:
        if ((s[0] = sprite_for(p, "Cave roof", 240, 90, pal, &a, 1)) >= 0) cave(&a, true, 88, nearc, nearl);
        if ((s[1] = sprite_for(p, "Cave floor", 240, 80, pal, &a, 1)) >= 0) cave(&a, false, 78, nearc, nearl);
        b[0].move_x = b[1].move_x = 40;
        b[1].y = 160;
        break;
    }
    m = &p->map[map];
    if (s[0] < 0 || s[1] < 0) {
        for (int k = 1; k >= 0; k--) if (s[k] >= 0) st_project_delete_sprite(p, s[k]);
        return false;
    }
    for (int k = 0; k < 2; k++) {
        b[k].sprite = s[k];
        m->back[m->nback++] = b[k];
    }
    return true;
}

/* ------------------------------------------------------------------ drawing them (the map editor, previews) */
/* the picture's frame shown at `seconds`: its first animation, as the game plays it */
int st_back_frame(const st_sprite *s, double seconds) {
    if (s->nanims < 1 || s->anims[0].count < 2 || s->anims[0].fps < 1) return 0;
    const st_anim *a = &s->anims[0];
    int f = a->first + (int)fmod(floor((seconds < 0 ? 0 : seconds) * a->fps + 1e-6), a->count);
    return f < s->nframes ? f : 0;
}

void st_backs_draw(const st_project *p, const st_map *m, bool front, int cx, int cy, double seconds, uint8_t *buf, int bw, int bh, int sx, int sy) {
    for (int i = 0; i < m->nback; i++) {
        const st_back *b = &m->back[i];
        if (b->front != front || b->sprite < 0 || b->sprite >= p->nspr) continue;
        const st_sprite *s = &p->spr[b->sprite];
        const uint8_t *f = s->px + (size_t)st_back_frame(s, seconds) * (size_t)s->w * (size_t)s->h;
        int x0, y0;
        st_back_place(b, s->w, s->h, cx, cy, seconds, &x0, &y0);
        for (int y = 0; y < bh; y++) {
            int v = y + sy - y0;
            if (b->rep_y) v = (v % s->h + s->h) % s->h;
            else if (v < 0 || v >= s->h) continue;
            for (int x = 0; x < bw; x++) {
                int u = x + sx - x0;
                if (b->rep_x) u = (u % s->w + s->w) % s->w;
                else if (u < 0 || u >= s->w) continue;
                uint8_t c = f[v * s->w + u];
                if (c < 5) buf[(size_t)y * (size_t)bw + (size_t)x] = c;
            }
        }
    }
}

bool st_map_moves(const st_project *p, const st_map *m) {
    if (m->w3) return false;
    for (int i = 0; i < m->nback; i++)
        if (m->back[i].drift_x || m->back[i].drift_y
            || (m->back[i].sprite >= 0 && m->back[i].sprite < p->nspr && p->spr[m->back[i].sprite].nanims > 0)) return true;
    return m->tileset >= 0 && m->tileset < p->nts && p->ts[m->tileset].nanims > 0;
}

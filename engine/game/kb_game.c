/* Kirabako — 2D game framework (see kb_game.h). */
#include "kirabako/kb_game.h"
#include "kirabako/kb_math.h"
#include "kirabako/kb_gfx2d.h"
#include "kirabako/kb_debug.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SETERR(...) do { if (err && errlen) snprintf(err, errlen, __VA_ARGS__); } while (0)

/* ------------------------------------------------------------------ sprite sheets */
kb_sheet *kb_sheet_create(kb_surface *image, int cell_w, int cell_h, bool take_ownership) {
    if (!image || cell_w < 1 || cell_h < 1 || cell_w > 256 || cell_h > 256 || cell_w > image->w || cell_h > image->h) return NULL;
    kb_sheet *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    s->image = image;
    s->cell_w = cell_w;
    s->cell_h = cell_h;
    s->cols = image->w / cell_w;
    s->rows = image->h / cell_h;
    s->owns_image = take_ownership;
    return s;
}

void kb_sheet_destroy(kb_sheet *s) {
    if (!s) return;
    if (s->owns_image) kb_surface_destroy(s->image);
    free(s);
}

int kb_sheet_count(const kb_sheet *s) { return s ? s->cols * s->rows : 0; }

void kb_spr_ex(const kb_sheet *s, int n, int x, int y, int w_cells, int h_cells, int flip) {
    if (!s || n < 0 || n >= s->cols * s->rows || w_cells < 1 || h_cells < 1) return;
    int cx = n % s->cols, cy = n / s->cols;
    if (w_cells > s->cols - cx) w_cells = s->cols - cx;
    if (h_cells > s->rows - cy) h_cells = s->rows - cy;
    kb_blit(s->image, cx * s->cell_w, cy * s->cell_h, w_cells * s->cell_w, h_cells * s->cell_h, x, y, flip);
}

void kb_spr(const kb_sheet *s, int n, int x, int y, int flip) { kb_spr_ex(s, n, x, y, 1, 1, flip); }

/* ------------------------------------------------------------------ animation */
bool kb_anim_init(kb_anim *a, const int *frames, int nframes, int ticks_per_frame, bool loop) {
    if (!a || !frames || nframes < 1 || nframes > KB_ANIM_MAX_FRAMES || ticks_per_frame < 1) return false;
    memset(a, 0, sizeof *a);
    for (int i = 0; i < nframes; i++) {
        if (frames[i] < 0 || frames[i] > 32767) return false;
        a->frames[i] = (int16_t)frames[i];
    }
    a->nframes = nframes;
    a->ticks_per_frame = ticks_per_frame;
    a->loop = loop;
    return true;
}

void kb_anim_update(kb_anim *a) {
    if (!a || a->nframes == 0 || a->done) return;
    if (++a->tick < a->ticks_per_frame) return;
    a->tick = 0;
    if (a->index + 1 < a->nframes) a->index++;
    else if (a->loop) a->index = 0;
    else a->done = true;
}

int kb_anim_frame(const kb_anim *a) { return a && a->nframes ? a->frames[a->index] : 0; }
void kb_anim_reset(kb_anim *a) { if (a) { a->tick = 0; a->index = 0; a->done = false; } }

/* ------------------------------------------------------------------ tilemaps */
kb_tilemap *kb_tilemap_create(int w, int h, int tile_w, int tile_h) {
    if (w < 1 || h < 1 || w > KB_TILEMAP_MAX_DIM || h > KB_TILEMAP_MAX_DIM || tile_w < 1 || tile_h < 1 || tile_w > 256 || tile_h > 256) return NULL;
    kb_tilemap *m = calloc(1, sizeof *m);
    if (!m) return NULL;
    m->cells = malloc((size_t)w * (size_t)h * sizeof *m->cells);
    if (!m->cells) { free(m); return NULL; }
    for (size_t i = 0; i < (size_t)w * (size_t)h; i++) m->cells[i] = -1;
    m->w = w; m->h = h; m->tile_w = tile_w; m->tile_h = tile_h;
    return m;
}

void kb_tilemap_destroy(kb_tilemap *m) { if (m) { free(m->cells); free(m->looks); free(m); } }

void kb_tilemap_show(kb_tilemap *m, int tile, int as) {
    if (!m || tile < 0 || tile > KB_TILEMAP_MAX_TILE || as < -1 || as > KB_TILEMAP_MAX_TILE) return;
    if (!m->looks) {
        if (as == tile) return;
        m->looks = malloc((KB_TILEMAP_MAX_TILE + 1) * sizeof *m->looks);
        if (!m->looks) return;
        for (int i = 0; i <= KB_TILEMAP_MAX_TILE; i++) m->looks[i] = (int16_t)i;
    }
    m->looks[tile] = (int16_t)as;
}

kb_tilemap *kb_tilemap_load_csv(const char *text, size_t len, int tile_w, int tile_h, char *err, size_t errlen) {
    if (!text) { SETERR("no map data"); return NULL; }
    /* pass 1: size and validation; pass 2: fill */
    int width = 0, height = 0;
    kb_tilemap *m = NULL;
    for (int pass = 0; pass < 2; pass++) {
        size_t i = 0;
        int row = 0, line = 1;
        while (i < len) {
            size_t e = i;
            while (e < len && text[e] != '\n') e++;
            size_t le = e;
            if (le > i && text[le - 1] == '\r') le--;
            size_t s = i;
            while (s < le && (text[s] == ' ' || text[s] == '\t')) s++;
            bool skip = s == le || text[s] == '#';
            if (!skip) {
                if (row >= KB_TILEMAP_MAX_DIM) { SETERR("map taller than %d rows", KB_TILEMAP_MAX_DIM); kb_tilemap_destroy(m); return NULL; }
                int col = 0;
                size_t p = i;
                for (;;) {
                    while (p < le && (text[p] == ' ' || text[p] == '\t')) p++;
                    long v = -1;
                    if (p < le && text[p] != ',') {
                        bool neg = false;
                        if (text[p] == '-') { neg = true; p++; }
                        if (p >= le || !isdigit((unsigned char)text[p])) { SETERR("line %d: expected a number", line); kb_tilemap_destroy(m); return NULL; }
                        v = 0;
                        while (p < le && isdigit((unsigned char)text[p])) { v = v * 10 + (text[p] - '0'); if (v > 100000) break; p++; }
                        if (neg) v = -v;
                        if (v < -1 || v > KB_TILEMAP_MAX_TILE) { SETERR("line %d: tile values must be -1..%d", line, KB_TILEMAP_MAX_TILE); kb_tilemap_destroy(m); return NULL; }
                        while (p < le && (text[p] == ' ' || text[p] == '\t')) p++;
                    }
                    if (col >= KB_TILEMAP_MAX_DIM) { SETERR("line %d: wider than %d columns", line, KB_TILEMAP_MAX_DIM); kb_tilemap_destroy(m); return NULL; }
                    if (pass == 1) m->cells[(size_t)row * (size_t)m->w + (size_t)col] = (int16_t)v;
                    col++;
                    if (p >= le) break;
                    if (text[p] != ',') { SETERR("line %d: unexpected '%c'", line, text[p]); kb_tilemap_destroy(m); return NULL; }
                    p++;
                }
                if (col > width) width = col;
                row++;
            }
            i = e + 1;
            line++;
        }
        if (pass == 0) {
            height = row;
            if (width == 0 || height == 0) { SETERR("the map is empty"); return NULL; }
            m = kb_tilemap_create(width, height, tile_w, tile_h);
            if (!m) { SETERR("bad map size or tile size"); return NULL; }
        }
    }
    return m;
}

int kb_tilemap_get(const kb_tilemap *m, int cx, int cy) {
    if (!m || cx < 0 || cy < 0 || cx >= m->w || cy >= m->h) return -1;
    return m->cells[(size_t)cy * (size_t)m->w + (size_t)cx];
}

void kb_tilemap_set(kb_tilemap *m, int cx, int cy, int tile) {
    if (!m || cx < 0 || cy < 0 || cx >= m->w || cy >= m->h || tile < -1 || tile > KB_TILEMAP_MAX_TILE) return;
    m->cells[(size_t)cy * (size_t)m->w + (size_t)cx] = (int16_t)tile;
}

void kb_tilemap_set_solid(kb_tilemap *m, int tile, bool solid) {
    if (!m || tile < 0 || tile > KB_TILEMAP_MAX_TILE) return;
    if (solid) m->solid[tile >> 3] |= (uint8_t)(1u << (tile & 7));
    else m->solid[tile >> 3] &= (uint8_t)~(1u << (tile & 7));
}

bool kb_tilemap_tile_solid(const kb_tilemap *m, int tile) {
    return m && tile >= 0 && tile <= KB_TILEMAP_MAX_TILE && (m->solid[tile >> 3] >> (tile & 7)) & 1;
}

void kb_tilemap_draw(const kb_tilemap *m, const kb_sheet *s, int cx, int cy, int cw, int ch, int x, int y) {
    if (!m || !s) return;
    /* only the cells that can reach the clip area are visited */
    kb_surface *t = kb_get_target();
    int camx, camy;
    kb_camera_get(&camx, &camy);
    int tw = m->tile_w, th = m->tile_h;
    int first_c = cx + (camx - x) / tw - 1, first_r = cy + (camy - y) / th - 1;
    int last_c = cx + (camx - x + t->w) / tw + 1, last_r = cy + (camy - y + t->h) / th + 1;
    int c0 = cx > first_c ? cx : first_c, r0 = cy > first_r ? cy : first_r;
    int c1 = cx + cw - 1 < last_c ? cx + cw - 1 : last_c, r1 = cy + ch - 1 < last_r ? cy + ch - 1 : last_r;
    for (int r = r0; r <= r1; r++)
        for (int c = c0; c <= c1; c++) {
            int v = kb_tilemap_get(m, c, r);
            if (v >= 0 && m->looks) v = m->looks[v];
            if (v >= 0) kb_spr(s, v, x + (c - cx) * tw, y + (r - cy) * th, 0);
        }
}

/* ------------------------------------------------------------------ collision */
bool kb_overlap(float ax, float ay, float aw, float ah, float bx, float by, float bw, float bh) {
    return ax < bx + bw && bx < ax + aw && ay < by + bh && by < ay + ah;
}

bool kb_circles_overlap(float ax, float ay, float ar, float bx, float by, float br) {
    float dx = ax - bx, dy = ay - by, r = ar + br;
    return dx * dx + dy * dy < r * r;
}

bool kb_point_in_rect(float px, float py, float x, float y, float w, float h) {
    return px >= x && py >= y && px < x + w && py < y + h;
}

/* a coordinate as a cell number; one far beyond any map (floorf() of it may not fit an int) is just far away */
static int cell_no(float f) { return f > 1e6f ? 1000000 : f > -1e6f ? (int)f : -1000000; }

static bool cell_solid(const kb_tilemap *m, int cx, int cy, bool edges) {
    if (cx < 0 || cy < 0 || cx >= m->w || cy >= m->h) return edges;
    return kb_tilemap_tile_solid(m, m->cells[(size_t)cy * (size_t)m->w + (size_t)cx]);
}

bool kb_map_solid_at(const kb_tilemap *m, float px, float py, bool edges_solid) {
    if (!m) return false;
    return cell_solid(m, cell_no(floorf(px / (float)m->tile_w)), cell_no(floorf(py / (float)m->tile_h)), edges_solid);
}

bool kb_map_box_hits(const kb_tilemap *m, float x, float y, float w, float h, bool edges_solid) {
    if (!m || w <= 0 || h <= 0) return false;
    int c0 = cell_no(floorf(x / (float)m->tile_w)), c1 = cell_no(ceilf((x + w) / (float)m->tile_w)) - 1;
    int r0 = cell_no(floorf(y / (float)m->tile_h)), r1 = cell_no(ceilf((y + h) / (float)m->tile_h)) - 1;
    if (c1 - c0 > 2 * KB_TILEMAP_MAX_DIM || r1 - r0 > 2 * KB_TILEMAP_MAX_DIM) return edges_solid;
    for (int r = r0; r <= r1; r++)
        for (int c = c0; c <= c1; c++)
            if (cell_solid(m, c, r, edges_solid)) return true;
    return false;
}

/* Move along one axis in steps no larger than one tile, stopping flush against the first solid cell. */
static bool move_axis(const kb_tilemap *m, float *x, float *y, float w, float h, float d, bool horizontal, bool edges) {
    if (d == 0 || !isfinite(d)) return false;
    float step = (float)(horizontal ? m->tile_w : m->tile_h) * 0.5f;
    bool started_inside = kb_map_box_hits(m, *x, *y, w, h, edges);
    float remaining = d;
    while (remaining != 0) {
        float s = fabsf(remaining) > step ? (remaining > 0 ? step : -step) : remaining;
        float nx = horizontal ? *x + s : *x, ny = horizontal ? *y : *y + s;
        if (started_inside || !kb_map_box_hits(m, nx, ny, w, h, edges)) {
            *x = nx; *y = ny;
            remaining -= s;
            if (started_inside) started_inside = kb_map_box_hits(m, *x, *y, w, h, edges);
            continue;
        }
        /* blocked within this step: snap to the cell edge */
        if (horizontal) {
            float tw = (float)m->tile_w;
            *x = s > 0 ? floorf((nx + w) / tw) * tw - w : (floorf(nx / tw) + 1) * tw;
            if (kb_map_box_hits(m, *x, *y, w, h, edges)) *x = nx - s;   /* safety: never end inside a wall */
        } else {
            float th = (float)m->tile_h;
            *y = s > 0 ? floorf((ny + h) / th) * th - h : (floorf(ny / th) + 1) * th;
            if (kb_map_box_hits(m, *x, *y, w, h, edges)) *y = ny - s;
        }
        return true;
    }
    return false;
}

void kb_map_move(const kb_tilemap *m, float *x, float *y, float w, float h, float dx, float dy,
                 bool edges_solid, bool *hit_x, bool *hit_y) {
    bool hx = false, hy = false;
    if (m && x && y && w > 0 && h > 0) {
        if (dx > 1e5f) dx = 1e5f;
        if (dx < -1e5f) dx = -1e5f;
        if (dy > 1e5f) dy = 1e5f;
        if (dy < -1e5f) dy = -1e5f;
        hx = move_axis(m, x, y, w, h, dx, true, edges_solid);
        hy = move_axis(m, x, y, w, h, dy, false, edges_solid);
    }
    if (hit_x) *hit_x = hx;
    if (hit_y) *hit_y = hy;
}

/* ------------------------------------------------------------------ random numbers */
static uint64_t splitmix(uint64_t *x) {
    uint64_t z = (*x += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

void kb_rng_seed(kb_rng *r, uint64_t seed) {
    uint64_t x = seed;
    r->s[0] = splitmix(&x);
    r->s[1] = splitmix(&x);
    if (!r->s[0] && !r->s[1]) r->s[1] = 1;
}

static uint64_t rng_next(kb_rng *r) {
    uint64_t s1 = r->s[0];
    const uint64_t s0 = r->s[1];
    r->s[0] = s0;
    s1 ^= s1 << 23;
    r->s[1] = s1 ^ s0 ^ (s1 >> 17) ^ (s0 >> 26);
    return r->s[1] + s0;
}

uint32_t kb_rng_u32(kb_rng *r) { return (uint32_t)(rng_next(r) >> 32); }
double   kb_rng_float(kb_rng *r) { return (double)(rng_next(r) >> 11) * (1.0 / 9007199254740992.0); }

int kb_rng_range(kb_rng *r, int lo, int hi) {
    if (hi < lo) { int t = lo; lo = hi; hi = t; }
    uint64_t span = (uint64_t)((int64_t)hi - (int64_t)lo) + 1;
    return (int)((int64_t)lo + (int64_t)(rng_next(r) % span));
}

/* ------------------------------------------------------------------ particles */
kb_particle_cfg kb_particle_cfg_default(void) {
    kb_particle_cfg c;
    memset(&c, 0, sizeof c);
    c.angle = 0;
    c.spread = 3.14159265f;
    c.speed_min = 0.5f;
    c.speed_max = 2.0f;
    c.gravity = 0.05f;
    c.drag = 0.02f;
    c.life_min = 20;
    c.life_max = 40;
    c.size = 1;
    c.colors[0] = 4; c.colors[1] = 3; c.colors[2] = 2;
    c.ncolors = 3;
    return c;
}

kb_particles *kb_particles_create(int max, uint64_t seed) {
    if (max < 1 || max > 8192) return NULL;
    kb_particles *ps = calloc(1, sizeof *ps);
    if (!ps) return NULL;
    ps->p = calloc((size_t)max, sizeof *ps->p);
    if (!ps->p) { free(ps); return NULL; }
    ps->max = max;
    kb_rng_seed(&ps->rng, seed);
    return ps;
}

void kb_particles_destroy(kb_particles *ps) { if (ps) { free(ps->p); free(ps); } }
void kb_particles_clear(kb_particles *ps) { if (ps) ps->count = 0; }
void kb_particles_sheet(kb_particles *ps, const kb_sheet *sheet, int frames) {
    if (!ps) return;
    ps->sheet = sheet;
    ps->frames = frames < 1 ? 1 : frames;
}

int kb_particles_emit(kb_particles *ps, float x, float y, int count, const kb_particle_cfg *cfg) {
    if (!ps || !cfg || count <= 0) return 0;
    if (cfg->ncolors < 1 || cfg->ncolors > 4) { kb_violation_report(KB_VSRC_EXTERNAL, (unsigned)cfg->ncolors); return 0; }
    for (int i = 0; i < cfg->ncolors; i++)
        if (!kb_color_is_valid(cfg->colors[i])) { kb_violation_report(KB_VSRC_EXTERNAL, cfg->colors[i]); return 0; }
    if (!isfinite(x) || !isfinite(y)) return 0;
    int lmin = cfg->life_min < 1 ? 1 : cfg->life_min > 32000 ? 32000 : cfg->life_min;
    int lmax = cfg->life_max < lmin ? lmin : cfg->life_max > 32000 ? 32000 : cfg->life_max;
    int size = cfg->size < 1 ? 1 : cfg->size > 8 ? 8 : cfg->size;
    float smin = isfinite(cfg->speed_min) ? cfg->speed_min : 0, smax = isfinite(cfg->speed_max) ? cfg->speed_max : 0;
    if (smax < smin) smax = smin;
    int made = 0;
    while (made < count && ps->count < ps->max) {
        kb_particle *p = &ps->p[ps->count++];
        float a = cfg->angle + (float)(kb_rng_float(&ps->rng) * 2.0 - 1.0) * cfg->spread;
        float sp = smin + (float)kb_rng_float(&ps->rng) * (smax - smin);
        float j = isfinite(cfg->jitter) ? cfg->jitter : 0;
        p->x = x + (float)(kb_rng_float(&ps->rng) * 2.0 - 1.0) * j;
        p->y = y + (float)(kb_rng_float(&ps->rng) * 2.0 - 1.0) * j;
        p->vx = kb_cosf(a) * sp;
        p->vy = kb_sinf(a) * sp;
        p->max_life = p->life = (int16_t)kb_rng_range(&ps->rng, lmin, lmax);
        p->size = (uint8_t)size;
        p->ncolors = (uint8_t)cfg->ncolors;
        memcpy(p->colors, cfg->colors, 4);
        p->gravity = isfinite(cfg->gravity) ? cfg->gravity : 0;
        p->drag = isfinite(cfg->drag) ? (cfg->drag < 0 ? 0 : cfg->drag > 1 ? 1 : cfg->drag) : 0;
        made++;
    }
    return made;
}

void kb_particles_update(kb_particles *ps) {
    if (!ps) return;
    int w = 0;
    for (int i = 0; i < ps->count; i++) {
        kb_particle p = ps->p[i];
        if (--p.life <= 0) continue;
        p.vy += p.gravity;
        p.vx *= 1.0f - p.drag;
        p.vy *= 1.0f - p.drag;
        p.x += p.vx;
        p.y += p.vy;
        if (!isfinite(p.x) || !isfinite(p.y) || fabsf(p.x) > 1e6f || fabsf(p.y) > 1e6f) continue;
        ps->p[w++] = p;
    }
    ps->count = w;
}

void kb_particles_draw(const kb_particles *ps) {
    if (!ps) return;
    for (int i = 0; i < ps->count; i++) {
        const kb_particle *p = &ps->p[i];
        if (!(fabsf(p->x) <= 1e6f && fabsf(p->y) <= 1e6f)) continue;   /* made far away: its first update removes it */
        int age = p->max_life - p->life;
        if (ps->sheet) {   /* a picture, its frames over the particle's life */
            int f = (int)((int64_t)age * ps->frames / p->max_life);
            if (f >= ps->frames) f = ps->frames - 1;
            kb_spr(ps->sheet, f, (int)floorf(p->x) - ps->sheet->cell_w / 2, (int)floorf(p->y) - ps->sheet->cell_h / 2, 0);
            continue;
        }
        int ci = p->ncolors > 1 ? age * p->ncolors / p->max_life : 0;
        if (ci >= p->ncolors) ci = p->ncolors - 1;
        kb_color c = p->colors[ci];
        if (c == KB_TRANSPARENT) continue;
        int x = (int)floorf(p->x), y = (int)floorf(p->y);
        if (p->size <= 1) kb_pset(x, y, c);
        else kb_rectfill(x - p->size / 2, y - p->size / 2, p->size, p->size, c);
    }
}

/* ------------------------------------------------------------------ transitions */
kb_transition_kind kb_transition_from_name(const char *name) {
    if (!name) return (kb_transition_kind)-1;
    static const char *const n[] = { "none", "dither", "wipe", "iris" };
    for (int i = 0; i < 4; i++) if (!strcmp(name, n[i])) return (kb_transition_kind)i;
    return (kb_transition_kind)-1;
}

void kb_transition_draw(kb_transition_kind kind, float t, kb_color c) {
    if (!kb_color_is_valid(c) || c == KB_TRANSPARENT) { kb_violation_report(KB_VSRC_EXTERNAL, c); return; }
    if (!(t > 0)) return;
    if (t > 1) t = 1;
    kb_draw_state_push();
    kb_draw_state_reset();
    switch (kind) {
    case KB_TRANS_DITHER: {
        int level = (int)lroundf(t * 16.0f);
        if (level >= 16) kb_cls(c);
        else if (level > 0) {
            kb_fillp(kb_dither_pattern(16 - level), KB_TRANSPARENT);
            kb_rectfill(0, 0, KB_SCREEN_W, KB_SCREEN_H, c);
        }
        break;
    }
    case KB_TRANS_WIPE: {
        int w = (int)lroundf(t * KB_SCREEN_W);
        kb_rectfill(0, 0, w, KB_SCREEN_H, c);
        break;
    }
    case KB_TRANS_IRIS: {
        /* a closing circle: cover everything outside radius r */
        float rmax = 170.0f;
        int r = (int)lroundf((1.0f - t) * rmax);
        if (r <= 0) { kb_cls(c); break; }
        for (int y = 0; y < KB_SCREEN_H; y++) {
            int dy = y - KB_SCREEN_H / 2;
            int span = dy * dy < r * r ? (int)floorf(sqrtf((float)(r * r - dy * dy))) : -1;
            if (span < 0) kb_hline(0, KB_SCREEN_W - 1, y, c);
            else {
                if (KB_SCREEN_W / 2 - span > 0) kb_hline(0, KB_SCREEN_W / 2 - span - 1, y, c);
                if (KB_SCREEN_W / 2 + span < KB_SCREEN_W - 1) kb_hline(KB_SCREEN_W / 2 + span + 1, KB_SCREEN_W - 1, y, c);
            }
        }
        break;
    }
    default: break;
    }
    kb_draw_state_pop();
}

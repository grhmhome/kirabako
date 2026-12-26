/* Kirabako Studio: 3D maps, materials, models and the built-in shapes (st_world.h). */
#include "st_project.h"
#include "st_json.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kirabako/kb_json.h"
#include "kirabako/kb_math.h"

const char *const st_mat_kind_ids[ST_MAT_KIND_COUNT] = { "ramp", "colour", "glow", "toon", "texture" };
const char *const st_mat_kind_names[ST_MAT_KIND_COUNT] = { "Shaded (dark to light)", "One colour", "Glowing", "Hard bands (toon)",
                                                           "A sprite as its texture" };
const char *const st_shape_ids[ST_SHAPE_COUNT] = { "block", "ball", "gem", "spike", "ring", "tree", "person", "teapot" };
const char *const st_shape_names[ST_SHAPE_COUNT] = { "Block", "Ball", "Gem", "Spike", "Ring", "Tree", "Person", "Teapot" };
const char *const st_role_ids[ST_ROLE_COUNT] = { "scenery", "pickup", "goal", "hazard", "sign", "trigger" };
const char *const st_role_names[ST_ROLE_COUNT] = { "Scenery", "Pickup (adds to the score)", "Goal (the map is done)",
                                                   "Hazard (hurts)", "Sign (shows its words)", "Trigger (invisible; events)" };
const char *const st_cam_ids[ST_CAM_COUNT] = { "follow", "orbit", "fixed", "first" };
const char *const st_cam_names[ST_CAM_COUNT] = { "Behind the player (turns with it)", "Around the player (L / R turn it)",
                                                 "Standing still, watching the player", "Through the player's eyes" };
const char *const st_sky_ids[ST_SKY_COUNT] = { "plain", "fade", "hills", "stars" };
const char *const st_sky_names[ST_SKY_COUNT] = { "One colour", "Fading to the horizon", "Hills on the horizon", "Night with stars" };

void st_mat3_defaults(st_mat3 *m, int kind) {
    char name[48];
    memcpy(name, m->name, sizeof name);
    memset(m, 0, sizeof *m);
    memcpy(m->name, name, sizeof name);
    m->kind = kind >= 0 && kind < ST_MAT_KIND_COUNT ? kind : ST_MAT_RAMP;
    m->lo = 1;
    m->hi = 4;
    if (m->kind == ST_MAT_COLOUR) m->hi = 3;
    if (m->kind == ST_MAT_GLOW) { m->lo = 3; m->hi = 4; }
    m->sprite = -1;
    m->steps = 3;
    m->floor = 0;
    m->dither = m->kind != ST_MAT_TOON;
}

/* ------------------------------------------------------------------ the world */
static void world_defaults(st_world *w) {
    w->spawn_x = w->w * 5;
    w->spawn_z = w->d * 5;
    w->spawn_y = 10;
    w->sky = ST_SKY_FADE;
    w->sky_top = 1;
    w->sky_low = 3;
    w->ground = -1;
    w->cloud = 4;
    w->cloud_speed = 20;
    w->sun = true;
    w->fog_near = 12;
    w->fog_far = 30;
    w->light_turn = 40;
    w->light_up = 55;
    w->ambient = 30;
    w->camera = ST_CAM_FOLLOW;
    w->cam_dist = 40;
    w->cam_height = 22;
    w->cam_fov = 60;
    w->cam_x = w->w * 5;
    w->cam_y = 60;
    w->cam_z = w->d * 10 + 40;
    w->player_shape = ST_SHAPE_PERSON;
    w->player_model = -1;
    w->player_mat = -1;
    w->player_size = 100;
    w->speed = 40;
    w->accel = 60;
    w->road_mat = -1;
    w->jump = 13;
    w->gravity = 250;
}

st_world *st_world_new(int w, int d, int h) {
    if (w < 1 || d < 1 || h < 1 || w > ST_W3_SIDE || d > ST_W3_SIDE || h > ST_W3_HIGH) return NULL;
    st_world *wd = calloc(1, sizeof *wd);
    if (!wd) return NULL;
    wd->block = calloc((size_t)w * (size_t)d * (size_t)h, 1);
    if (!wd->block) { free(wd); return NULL; }
    wd->w = w;
    wd->d = d;
    wd->h = h;
    world_defaults(wd);
    /* a floor to stand on */
    for (int z = 0; z < d; z++)
        for (int x = 0; x < w; x++) wd->block[(size_t)z * (size_t)w + (size_t)x] = 1;
    return wd;
}

void st_world_free(st_world *w) {
    if (!w) return;
    free(w->block);
    free(w->gh);
    free(w->gm);
    free(w->thing);
    free(w);
}

static size_t corners(const st_world *w) { return (size_t)(w->w + 1) * (size_t)(w->d + 1); }

st_world *st_world_dup(const st_world *w) {
    if (!w) return NULL;
    st_world *c = malloc(sizeof *c);
    if (!c) return NULL;
    *c = *w;
    size_t n = (size_t)w->w * (size_t)w->d * (size_t)w->h;
    c->block = malloc(n);
    c->thing = w->nthing ? malloc(sizeof(st_thing) * (size_t)w->nthing) : NULL;
    c->gh = w->gh ? malloc(corners(w)) : NULL;
    c->gm = w->gh ? malloc((size_t)w->w * (size_t)w->d) : NULL;
    if (!c->block || (w->nthing && !c->thing) || (w->gh && (!c->gh || !c->gm))) {
        free(c->block); free(c->thing); free(c->gh); free(c->gm); free(c);
        return NULL;
    }
    if (w->gh) {
        memcpy(c->gh, w->gh, corners(w));
        memcpy(c->gm, w->gm, (size_t)w->w * (size_t)w->d);
    }
    memcpy(c->block, w->block, n);
    if (w->nthing) memcpy(c->thing, w->thing, sizeof(st_thing) * (size_t)w->nthing);
    return c;
}

static bool thing_equal(const st_thing *a, const st_thing *b) {
    return !strcmp(a->name, b->name) && a->shape == b->shape && a->model == b->model && a->mat == b->mat && a->x == b->x &&
           a->y == b->y && a->z == b->z && a->turn == b->turn && a->size == b->size && a->role == b->role && a->value == b->value &&
           a->spin == b->spin && a->solid == b->solid && !strcmp(a->text, b->text);
}

bool st_world_equal(const st_world *a, const st_world *b) {
    if (!a || !b) return a == b;
    if (a->w != b->w || a->d != b->d || a->h != b->h || a->nthing != b->nthing) return false;
    if (memcmp(a->block, b->block, (size_t)a->w * (size_t)a->d * (size_t)a->h)) return false;
    if (!a->gh != !b->gh || (a->gh && (memcmp(a->gh, b->gh, corners(a)) || memcmp(a->gm, b->gm, (size_t)a->w * (size_t)a->d)))) return false;
    if (a->clouds != b->clouds || a->cloud != b->cloud || a->cloud_speed != b->cloud_speed) return false;
    for (int i = 0; i < a->nthing; i++)
        if (!thing_equal(&a->thing[i], &b->thing[i])) return false;
    return a->spawn_x == b->spawn_x && a->spawn_y == b->spawn_y && a->spawn_z == b->spawn_z && a->spawn_turn == b->spawn_turn &&
           a->sky == b->sky && a->sky_top == b->sky_top && a->sky_low == b->sky_low && a->ground == b->ground && a->sun == b->sun &&
           a->fog_near == b->fog_near && a->fog_far == b->fog_far && a->light_turn == b->light_turn && a->light_up == b->light_up &&
           a->ambient == b->ambient && a->camera == b->camera && a->cam_dist == b->cam_dist && a->cam_height == b->cam_height &&
           a->cam_fov == b->cam_fov && a->cam_x == b->cam_x && a->cam_y == b->cam_y && a->cam_z == b->cam_z &&
           a->player_shape == b->player_shape && a->player_model == b->player_model && a->player_mat == b->player_mat &&
           a->player_size == b->player_size && a->drive == b->drive && a->accel == b->accel && a->road_mat == b->road_mat && a->speed == b->speed && a->jump == b->jump && a->gravity == b->gravity;
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

bool st_world_resize(st_world *w, int nw, int nd, int nh) {
    if (nw < 1 || nd < 1 || nh < 1 || nw > ST_W3_SIDE || nd > ST_W3_SIDE || nh > ST_W3_HIGH) return false;
    uint8_t *nb = calloc((size_t)nw * (size_t)nd * (size_t)nh, 1);
    if (!nb) return false;
    if (w->gh) {   /* the ground: what fits is kept, new land goes on level with the edge */
        uint8_t *ngh = malloc((size_t)(nw + 1) * (size_t)(nd + 1)), *ngm = malloc((size_t)nw * (size_t)nd);
        if (!ngh || !ngm) { free(ngh); free(ngm); free(nb); return false; }
        for (int z = 0; z <= nd; z++)
            for (int x = 0; x <= nw; x++) {
                int v = w->gh[clampi(z, 0, w->d) * (w->w + 1) + clampi(x, 0, w->w)];
                ngh[z * (nw + 1) + x] = (uint8_t)(v > nh * 10 ? nh * 10 : v);
            }
        for (int z = 0; z < nd; z++)
            for (int x = 0; x < nw; x++) ngm[z * nw + x] = w->gm[clampi(z, 0, w->d - 1) * w->w + clampi(x, 0, w->w - 1)];
        free(w->gh);
        free(w->gm);
        w->gh = ngh;
        w->gm = ngm;
    }
    for (int y = 0; y < nh && y < w->h; y++)
        for (int z = 0; z < nd && z < w->d; z++)
            for (int x = 0; x < nw && x < w->w; x++)
                nb[((size_t)y * (size_t)nd + (size_t)z) * (size_t)nw + (size_t)x] = w->block[((size_t)y * (size_t)w->d + (size_t)z) * (size_t)w->w + (size_t)x];
    free(w->block);
    w->block = nb;
    w->w = nw;
    w->d = nd;
    w->h = nh;
    for (int i = 0; i < w->nthing; i++) {
        st_thing *t = &w->thing[i];
        t->x = clampi(t->x, 0, nw * 10);
        t->z = clampi(t->z, 0, nd * 10);
        t->y = clampi(t->y, 0, nh * 10);
    }
    w->spawn_x = clampi(w->spawn_x, 0, nw * 10);
    w->spawn_z = clampi(w->spawn_z, 0, nd * 10);
    w->spawn_y = clampi(w->spawn_y, 0, nh * 10);
    return true;
}

uint8_t st_world_get(const st_world *w, int x, int y, int z) {
    if (!w || x < 0 || y < 0 || z < 0 || x >= w->w || y >= w->h || z >= w->d) return 0;
    return w->block[((size_t)y * (size_t)w->d + (size_t)z) * (size_t)w->w + (size_t)x];
}

void st_world_set(st_world *w, int x, int y, int z, uint8_t v) {
    if (!w || x < 0 || y < 0 || z < 0 || x >= w->w || y >= w->h || z >= w->d) return;
    w->block[((size_t)y * (size_t)w->d + (size_t)z) * (size_t)w->w + (size_t)x] = v;
}

int st_world_count(const st_world *w) {
    int n = 0;
    size_t all = (size_t)w->w * (size_t)w->d * (size_t)w->h;
    for (size_t i = 0; i < all; i++) n += w->block[i] != 0;
    return n;
}

/* ------------------------------------------------------------------ the shaped ground */
uint8_t st_world_ground_cell(const st_world *w, int x, int z) {
    return w && w->gh && x >= 0 && z >= 0 && x < w->w && z < w->d ? w->gm[z * w->w + x] : 0;
}

bool st_world_make_ground(st_world *w) {
    if (w->gh) return true;
    size_t cells = (size_t)w->w * (size_t)w->d;
    w->gh = malloc(corners(w));
    w->gm = malloc(cells);
    if (!w->gh || !w->gm) { free(w->gh); free(w->gm); w->gh = w->gm = NULL; return false; }
    memset(w->gh, 10, corners(w));
    memcpy(w->gm, w->block, cells);   /* the bottom layer */
    memset(w->block, 0, cells);
    bool any = false;
    for (size_t i = 0; i < cells; i++) any = any || w->gm[i];
    if (!any) memset(w->gm, 1, cells);
    return true;
}

void st_world_remove_ground(st_world *w) {
    if (!w->gh) return;
    for (int z = 0; z < w->d; z++)   /* back to a flat floor of blocks */
        for (int x = 0; x < w->w; x++)
            if (!st_world_get(w, x, 0, z)) st_world_set(w, x, 0, z, w->gm[z * w->w + x]);
    free(w->gh);
    free(w->gm);
    w->gh = w->gm = NULL;
}

float st_world_ground_at(const st_world *w, float x, float z) {
    int cx = (int)floorf(x), cz = (int)floorf(z);
    if (!st_world_ground_cell(w, cx, cz)) return -1;
    const uint8_t *h = &w->gh[cz * (w->w + 1) + cx];
    float fx = x - (float)cx, fz = z - (float)cz, h00 = h[0], h10 = h[1], h01 = h[w->w + 1], h11 = h[w->w + 2];
    return (fx >= fz ? h00 + fx * (h10 - h00) + fz * (h11 - h10) : h00 + fz * (h01 - h00) + fx * (h11 - h01)) / 10.0f;
}

bool st_world_shape(st_world *w, int mode, float x, float z, int size, int amount) {
    if (!w->gh) return false;
    size_t n = corners(w);
    uint8_t *old = malloc(n);
    if (!old) return false;
    memcpy(old, w->gh, n);
    /* what stands on the ground now, to go with it */
    static bool on[ST_MAX_THINGS + 1];
    for (int i = 0; i <= w->nthing; i++) {
        const st_thing *t = i < w->nthing ? &w->thing[i] : NULL;
        float g = st_world_ground_at(w, (float)(t ? t->x : w->spawn_x) / 10, (float)(t ? t->z : w->spawn_z) / 10);
        on[i] = g >= 0 && fabsf((float)(t ? t->y : w->spawn_y) / 10 - g) <= 0.11f;
    }
    float R = 0.25f + 0.5f * (float)clampi(size, 1, 12);
    int top = w->h * 10;
    for (int cz = 0; cz <= w->d; cz++)
        for (int cx = 0; cx <= w->w; cx++) {
            float dx = (float)cx - x, dz = (float)cz - z, d2 = dx * dx + dz * dz;
            if (d2 > R * R) continue;
            int i = cz * (w->w + 1) + cx, v = old[i];
            int by = (int)lroundf((float)amount * (1 - 0.8f * d2 / (R * R)));   /* most in the middle */
            if (by < 1) by = 1;
            switch (mode) {
            case ST_GROUND_RAISE: v += by; break;
            case ST_GROUND_LOWER: v -= by; break;
            case ST_GROUND_LEVEL: v = amount; break;
            default: {
                int sum = 0, k = 0;
                for (int oz = -1; oz <= 1; oz++)
                    for (int ox = -1; ox <= 1; ox++)
                        if (cx + ox >= 0 && cz + oz >= 0 && cx + ox <= w->w && cz + oz <= w->d) { sum += old[(cz + oz) * (w->w + 1) + cx + ox]; k++; }
                v = (sum + k / 2) / k;
                break;
            }
            }
            w->gh[i] = (uint8_t)clampi(v, 0, top);
        }
    bool changed = memcmp(old, w->gh, n) != 0;
    free(old);
    for (int i = 0; changed && i <= w->nthing; i++) {
        if (!on[i]) continue;
        st_thing *t = i < w->nthing ? &w->thing[i] : NULL;
        float g = st_world_ground_at(w, (float)(t ? t->x : w->spawn_x) / 10, (float)(t ? t->z : w->spawn_z) / 10);
        *(t ? &t->y : &w->spawn_y) = (int)lroundf(g * 10);
    }
    return changed;
}

bool st_world_ground_ray(const st_world *w, kb_vec3 o, kb_vec3 d, float max_t, float *tout) {
    if (!w->gh) return false;
    float before = 0;
    bool above = false;   /* the point before was over the ground (a ray from under it passes) */
    for (float t = 0; t < max_t; t += 0.05f) {
        kb_vec3 q = kb_v3_add(o, kb_v3_scale(d, t));
        if (q.y < 0 && d.y <= 0) return false;
        float g = st_world_ground_at(w, q.x, q.z);
        if (g < 0) { above = false; continue; }
        if (q.y > g) { above = true; before = t; continue; }
        if (!above) continue;
        float lo = before, hi = t;
        for (int i = 0; i < 12; i++) {
            float m = (lo + hi) / 2;
            q = kb_v3_add(o, kb_v3_scale(d, m));
            if (q.y > st_world_ground_at(w, q.x, q.z)) lo = m; else hi = m;
        }
        *tout = lo;
        return true;
    }
    return false;
}

int st_world_add_thing(st_world *w, int shape, int model, int x, int y, int z) {
    if (w->nthing >= ST_MAX_THINGS) return -1;
    st_thing *nt = realloc(w->thing, sizeof(st_thing) * (size_t)(w->nthing + 1));
    if (!nt) return -1;
    w->thing = nt;
    st_thing *t = &w->thing[w->nthing];
    memset(t, 0, sizeof *t);
    t->shape = shape;
    t->model = model;
    t->mat = -1;
    t->x = x;
    t->y = y;
    t->z = z;
    t->size = 100;
    t->role = ST_ROLE_SCENERY;
    t->value = 1;
    t->solid = true;
    return w->nthing++;
}

void st_world_delete_thing(st_world *w, int i) {
    if (i < 0 || i >= w->nthing) return;
    memmove(&w->thing[i], &w->thing[i + 1], sizeof(st_thing) * (size_t)(w->nthing - i - 1));
    w->nthing--;
    if (!w->nthing) { free(w->thing); w->thing = NULL; }
}

int st_world_floor_at(const st_world *w, int x, int z, int below_y) {
    for (int y = below_y < w->h ? below_y : w->h - 1; y >= 0; y--)
        if (st_world_get(w, x, y, z)) return y + 1;
    return 0;
}

bool st_world_ray(const st_world *w, kb_vec3 o, kb_vec3 d, float max_t, int cell[3], int normal[3], float *tout) {
    float lo[3] = { 0, 0, 0 }, hi[3] = { (float)w->w, (float)w->h, (float)w->d };
    float org[3] = { o.x, o.y, o.z }, dir[3] = { d.x, d.y, d.z };
    /* where the ray enters the grid's box */
    float t0 = 0, t1 = max_t;
    int enter_axis = -1;
    for (int a = 0; a < 3; a++) {
        if (fabsf(dir[a]) < 1e-9f) {
            if (org[a] < lo[a] || org[a] > hi[a]) return false;
            continue;
        }
        float ta = (lo[a] - org[a]) / dir[a], tb = (hi[a] - org[a]) / dir[a];
        if (ta > tb) { float t = ta; ta = tb; tb = t; }
        if (ta > t0) { t0 = ta; enter_axis = a; }
        if (tb < t1) t1 = tb;
    }
    if (t0 > t1) return false;
    float p[3];
    int c[3], step[3];
    float tmax[3], tdelta[3];
    for (int a = 0; a < 3; a++) {
        p[a] = org[a] + dir[a] * (t0 + 1e-4f);
        int lim = a == 0 ? w->w : a == 1 ? w->h : w->d;
        c[a] = clampi((int)floorf(p[a]), 0, lim - 1);
        step[a] = dir[a] > 0 ? 1 : -1;
        if (fabsf(dir[a]) < 1e-9f) { tmax[a] = 1e30f; tdelta[a] = 1e30f; continue; }
        float next = dir[a] > 0 ? (float)(c[a] + 1) : (float)c[a];
        tmax[a] = t0 + (next - p[a]) / dir[a];
        tdelta[a] = fabsf(1.0f / dir[a]);
    }
    int last = enter_axis;
    float t = t0;
    for (int guard = 0; guard < 4 * (ST_W3_SIDE + ST_W3_SIDE + ST_W3_HIGH); guard++) {
        if (st_world_get(w, c[0], c[1], c[2])) {
            cell[0] = c[0]; cell[1] = c[1]; cell[2] = c[2];
            normal[0] = normal[1] = normal[2] = 0;
            if (last >= 0) normal[last] = -step[last];
            else normal[1] = 1;
            if (tout) *tout = t;
            return true;
        }
        int a = tmax[0] < tmax[1] ? (tmax[0] < tmax[2] ? 0 : 2) : (tmax[1] < tmax[2] ? 1 : 2);
        t = tmax[a];
        if (t > t1) return false;
        c[a] += step[a];
        tmax[a] += tdelta[a];
        last = a;
        int lim = a == 0 ? w->w : a == 1 ? w->h : w->d;
        if (c[a] < 0 || c[a] >= lim) return false;
    }
    return false;
}

/* ------------------------------------------------------------------ meshes */
typedef struct mb { kb3d_vertex *v; uint16_t *idx; int nv, nt, capv, capt; bool bad; } mb;

static int mb_vert(mb *b, kb_vec3 p, kb_vec3 n, float u, float v) {
    if (b->bad || b->nv >= 65535) { b->bad = true; return 0; }
    if (b->nv == b->capv) {
        int nc = b->capv ? b->capv * 2 : 64;
        kb3d_vertex *nv = realloc(b->v, sizeof *nv * (size_t)nc);
        if (!nv) { b->bad = true; return 0; }
        b->v = nv;
        b->capv = nc;
    }
    b->v[b->nv] = (kb3d_vertex){ p, n, u, v };
    return b->nv++;
}

static void mb_tri_idx(mb *b, int i0, int i1, int i2) {
    if (b->bad) return;
    if (b->nt == b->capt) {
        int nc = b->capt ? b->capt * 2 : 64;
        uint16_t *ni = realloc(b->idx, sizeof *ni * 3 * (size_t)nc);
        if (!ni) { b->bad = true; return; }
        b->idx = ni;
        b->capt = nc;
    }
    b->idx[b->nt * 3] = (uint16_t)i0;
    b->idx[b->nt * 3 + 1] = (uint16_t)i1;
    b->idx[b->nt * 3 + 2] = (uint16_t)i2;
    b->nt++;
}

/* a triangle with its own flat normal (counter-clockwise seen from outside) */
static void mb_tri(mb *b, kb_vec3 a, kb_vec3 c1, kb_vec3 c2) {
    kb_vec3 n = kb_v3_norm(kb_v3_cross(kb_v3_sub(c1, a), kb_v3_sub(c2, a)));
    int i0 = mb_vert(b, a, n, 0, 1), i1 = mb_vert(b, c1, n, 1, 1), i2 = mb_vert(b, c2, n, 0.5f, 0);
    mb_tri_idx(b, i0, i1, i2);
}

static void mb_quad(mb *b, kb_vec3 p0, kb_vec3 p1, kb_vec3 p2, kb_vec3 p3) { mb_tri(b, p0, p1, p2); mb_tri(b, p0, p2, p3); }

static void mb_box(mb *b, kb_vec3 lo, kb_vec3 hi) {
    kb_vec3 c[8];
    for (int i = 0; i < 8; i++) c[i] = kb_v3(i & 1 ? hi.x : lo.x, i & 2 ? hi.y : lo.y, i & 4 ? hi.z : lo.z);
    mb_quad(b, c[1], c[3], c[7], c[5]);   /* +x */
    mb_quad(b, c[0], c[4], c[6], c[2]);   /* -x */
    mb_quad(b, c[2], c[6], c[7], c[3]);   /* +y */
    mb_quad(b, c[0], c[1], c[5], c[4]);   /* -y */
    mb_quad(b, c[4], c[5], c[7], c[6]);   /* +z */
    mb_quad(b, c[0], c[2], c[3], c[1]);   /* -z */
}

/* a cone (or pyramid) on its base: `sides` faces round it and the base */
static void mb_cone(mb *b, kb_vec3 base, float r, float h, int sides) {
    kb_vec3 tip = kb_v3(base.x, base.y + h, base.z);
    for (int i = 0; i < sides; i++) {
        float a0 = 6.2831853f * (float)i / (float)sides + 0.7853982f, a1 = 6.2831853f * (float)(i + 1) / (float)sides + 0.7853982f;
        kb_vec3 p0 = kb_v3(base.x + kb_cosf(a0) * r, base.y, base.z + kb_sinf(a0) * r);
        kb_vec3 p1 = kb_v3(base.x + kb_cosf(a1) * r, base.y, base.z + kb_sinf(a1) * r);
        mb_tri(b, p0, tip, p1);
        mb_tri(b, base, p0, p1);
    }
}

static kb3d_mesh *mb_done(mb *b) {
    kb3d_mesh *m = NULL;
    if (!b->bad && b->nt > 0 && (m = kb3d_mesh_new(b->nv, b->nt))) {
        memcpy(m->v, b->v, sizeof *b->v * (size_t)b->nv);
        memcpy(m->idx, b->idx, sizeof *b->idx * 3 * (size_t)b->nt);
    }
    free(b->v);
    free(b->idx);
    return m;
}

/* scales a mesh so its longest side is `side`, then centres it in x and z with its lowest point at y = 0 */
static void fit(kb3d_mesh *m, float side, bool stand) {
    kb_vec3 lo, hi;
    kb3d_mesh_bounds(m, &lo, &hi);
    float ext = hi.x - lo.x;
    if (hi.y - lo.y > ext) ext = hi.y - lo.y;
    if (hi.z - lo.z > ext) ext = hi.z - lo.z;
    float s = ext > 1e-6f ? side / ext : 1.0f;
    float cx = stand ? (lo.x + hi.x) * 0.5f : 0, cz = stand ? (lo.z + hi.z) * 0.5f : 0, by = stand ? lo.y : 0;
    for (int i = 0; i < m->nv; i++) {
        m->v[i].p.x = (m->v[i].p.x - cx) * s;
        m->v[i].p.y = (m->v[i].p.y - by) * s;
        m->v[i].p.z = (m->v[i].p.z - cz) * s;
    }
}

kb3d_mesh *st_shape_mesh(int shape) {
    mb b = { 0 };
    kb3d_mesh *m = NULL;
    switch (shape) {
    case ST_SHAPE_BLOCK: m = kb3d_mesh_cube(1.0f); break;
    case ST_SHAPE_BALL: m = kb3d_mesh_sphere(0.5f, 14, 9); break;
    case ST_SHAPE_RING: {
        m = kb3d_mesh_torus(0.36f, 0.12f, 18, 8);
        if (m) {   /* stood upright, like a coin on its edge */
            kb_mat4 r = kb_m4_rotate_x(1.5707963f);
            for (int i = 0; i < m->nv; i++) {
                m->v[i].p = kb_m4_point(&r, m->v[i].p);
                m->v[i].n = kb_m4_dir(&r, m->v[i].n);
            }
        }
        break;
    }
    case ST_SHAPE_TEAPOT: m = kb3d_mesh_teapot(4); break;
    case ST_SHAPE_GEM: {
        kb_vec3 top = kb_v3(0, 1, 0), bot = kb_v3(0, -0.7f, 0);
        kb_vec3 r[4] = { kb_v3(0.5f, 0, 0), kb_v3(0, 0, -0.5f), kb_v3(-0.5f, 0, 0), kb_v3(0, 0, 0.5f) };
        for (int i = 0; i < 4; i++) {
            mb_tri(&b, r[i], r[(i + 1) % 4], top);
            mb_tri(&b, r[(i + 1) % 4], r[i], bot);
        }
        m = mb_done(&b);
        break;
    }
    case ST_SHAPE_SPIKE: mb_cone(&b, kb_v3(0, 0, 0), 0.5f, 1.0f, 4); m = mb_done(&b); break;
    case ST_SHAPE_TREE:
        mb_box(&b, kb_v3(-0.08f, 0, -0.08f), kb_v3(0.08f, 0.35f, 0.08f));
        mb_cone(&b, kb_v3(0, 0.25f, 0), 0.42f, 0.5f, 6);
        mb_cone(&b, kb_v3(0, 0.55f, 0), 0.3f, 0.45f, 6);
        m = mb_done(&b);
        break;
    case ST_SHAPE_PERSON:
        mb_box(&b, kb_v3(-0.13f, 0, -0.07f), kb_v3(-0.02f, 0.45f, 0.07f));     /* legs */
        mb_box(&b, kb_v3(0.02f, 0, -0.07f), kb_v3(0.13f, 0.45f, 0.07f));
        mb_box(&b, kb_v3(-0.17f, 0.45f, -0.09f), kb_v3(0.17f, 0.78f, 0.09f));   /* body */
        mb_box(&b, kb_v3(-0.25f, 0.47f, -0.06f), kb_v3(-0.17f, 0.76f, 0.06f));  /* arms */
        mb_box(&b, kb_v3(0.17f, 0.47f, -0.06f), kb_v3(0.25f, 0.76f, 0.06f));
        mb_box(&b, kb_v3(-0.11f, 0.8f, -0.1f), kb_v3(0.11f, 1.0f, 0.1f));       /* head */
        mb_box(&b, kb_v3(-0.06f, 0.86f, 0.1f), kb_v3(0.06f, 0.91f, 0.13f));     /* a nose, so you can see which way it faces */
        m = mb_done(&b);
        break;
    default: return NULL;
    }
    if (m) fit(m, 1.0f, true);
    return m;
}

kb3d_mesh *st_model_mesh(const st_model *md, char *err, int errlen) {
    char e[200] = "";
    kb3d_mesh *m = md->obj ? kb3d_mesh_load_obj(md->obj, md->len, e, sizeof e) : NULL;
    if (!m) {
        if (err) snprintf(err, (size_t)errlen, "%s", e[0] ? e : "the model has no OBJ text");
        return NULL;
    }
    if (md->z_up)
        for (int i = 0; i < m->nv; i++) {
            kb_vec3 p = m->v[i].p, n = m->v[i].n;
            m->v[i].p = kb_v3(p.x, p.z, -p.y);
            m->v[i].n = kb_v3(n.x, n.z, -n.y);
        }
    fit(m, (float)(md->size > 0 ? md->size : 10) / 10.0f, !md->as_made);
    return m;
}

kb3d_mesh *st_world_mesh(const st_world *w, int mat, int cx, int cz) {
    mb b = { 0 };
    int x0 = cx * ST_W3_CHUNK, z0 = cz * ST_W3_CHUNK;
    for (int y = 0; y < w->h; y++)
        for (int z = z0; z < z0 + ST_W3_CHUNK && z < w->d; z++)
            for (int x = x0; x < x0 + ST_W3_CHUNK && x < w->w; x++) {
                if (st_world_get(w, x, y, z) != mat + 1) continue;
                float fx = (float)x, fy = (float)y, fz = (float)z;
                /* each face that shows: corners in order so (p1-p0)x(p2-p0) points out, uv from the texture's corners */
                if (!st_world_get(w, x + 1, y, z)) {
                    int a = mb_vert(&b, kb_v3(fx + 1, fy, fz + 1), kb_v3(1, 0, 0), 0, 1), c = mb_vert(&b, kb_v3(fx + 1, fy, fz), kb_v3(1, 0, 0), 1, 1);
                    int d = mb_vert(&b, kb_v3(fx + 1, fy + 1, fz), kb_v3(1, 0, 0), 1, 0), e = mb_vert(&b, kb_v3(fx + 1, fy + 1, fz + 1), kb_v3(1, 0, 0), 0, 0);
                    mb_tri_idx(&b, a, c, d); mb_tri_idx(&b, a, d, e);
                }
                if (x == 0 || !st_world_get(w, x - 1, y, z)) {
                    int a = mb_vert(&b, kb_v3(fx, fy, fz), kb_v3(-1, 0, 0), 0, 1), c = mb_vert(&b, kb_v3(fx, fy, fz + 1), kb_v3(-1, 0, 0), 1, 1);
                    int d = mb_vert(&b, kb_v3(fx, fy + 1, fz + 1), kb_v3(-1, 0, 0), 1, 0), e = mb_vert(&b, kb_v3(fx, fy + 1, fz), kb_v3(-1, 0, 0), 0, 0);
                    mb_tri_idx(&b, a, c, d); mb_tri_idx(&b, a, d, e);
                }
                if (!st_world_get(w, x, y, z + 1)) {
                    int a = mb_vert(&b, kb_v3(fx, fy, fz + 1), kb_v3(0, 0, 1), 0, 1), c = mb_vert(&b, kb_v3(fx + 1, fy, fz + 1), kb_v3(0, 0, 1), 1, 1);
                    int d = mb_vert(&b, kb_v3(fx + 1, fy + 1, fz + 1), kb_v3(0, 0, 1), 1, 0), e = mb_vert(&b, kb_v3(fx, fy + 1, fz + 1), kb_v3(0, 0, 1), 0, 0);
                    mb_tri_idx(&b, a, c, d); mb_tri_idx(&b, a, d, e);
                }
                if (z == 0 || !st_world_get(w, x, y, z - 1)) {
                    int a = mb_vert(&b, kb_v3(fx + 1, fy, fz), kb_v3(0, 0, -1), 0, 1), c = mb_vert(&b, kb_v3(fx, fy, fz), kb_v3(0, 0, -1), 1, 1);
                    int d = mb_vert(&b, kb_v3(fx, fy + 1, fz), kb_v3(0, 0, -1), 1, 0), e = mb_vert(&b, kb_v3(fx + 1, fy + 1, fz), kb_v3(0, 0, -1), 0, 0);
                    mb_tri_idx(&b, a, c, d); mb_tri_idx(&b, a, d, e);
                }
                if (!st_world_get(w, x, y + 1, z)) {
                    int a = mb_vert(&b, kb_v3(fx, fy + 1, fz + 1), kb_v3(0, 1, 0), 0, 1), c = mb_vert(&b, kb_v3(fx + 1, fy + 1, fz + 1), kb_v3(0, 1, 0), 1, 1);
                    int d = mb_vert(&b, kb_v3(fx + 1, fy + 1, fz), kb_v3(0, 1, 0), 1, 0), e = mb_vert(&b, kb_v3(fx, fy + 1, fz), kb_v3(0, 1, 0), 0, 0);
                    mb_tri_idx(&b, a, c, d); mb_tri_idx(&b, a, d, e);
                }
                if (y > 0 && !st_world_get(w, x, y - 1, z)) {   /* the underside (never seen at the very bottom) */
                    int a = mb_vert(&b, kb_v3(fx, fy, fz), kb_v3(0, -1, 0), 0, 1), c = mb_vert(&b, kb_v3(fx + 1, fy, fz), kb_v3(0, -1, 0), 1, 1);
                    int d = mb_vert(&b, kb_v3(fx + 1, fy, fz + 1), kb_v3(0, -1, 0), 1, 0), e = mb_vert(&b, kb_v3(fx, fy, fz + 1), kb_v3(0, -1, 0), 0, 0);
                    mb_tri_idx(&b, a, c, d); mb_tri_idx(&b, a, d, e);
                }
            }
    return mb_done(&b);
}

static kb_vec3 ground_corner(const st_world *w, int x, int z) {
    return kb_v3((float)x, (float)w->gh[z * (w->w + 1) + x] / 10.0f, (float)z);
}

static kb_vec3 ground_normal(const st_world *w, int x, int z) {
    int x0 = x > 0 ? x - 1 : x, x1 = x < w->w ? x + 1 : x, z0 = z > 0 ? z - 1 : z, z1 = z < w->d ? z + 1 : z;
    float sx = (ground_corner(w, x1, z).y - ground_corner(w, x0, z).y) / (float)(x1 - x0);
    float sz = (ground_corner(w, x, z1).y - ground_corner(w, x, z0).y) / (float)(z1 - z0);
    return kb_v3_norm(kb_v3(-sx, 1, -sz));
}

kb3d_mesh *st_ground_mesh(const st_world *w, int mat, int cx, int cz) {
    if (!w->gh) return NULL;
    mb b = { 0 };
    for (int z = cz * ST_W3_CHUNK; z < (cz + 1) * ST_W3_CHUNK && z < w->d; z++)
        for (int x = cx * ST_W3_CHUNK; x < (cx + 1) * ST_W3_CHUNK && x < w->w; x++) {
            if (st_world_ground_cell(w, x, z) != mat + 1) continue;
            int i00 = mb_vert(&b, ground_corner(w, x, z), ground_normal(w, x, z), 0, 0);
            int i10 = mb_vert(&b, ground_corner(w, x + 1, z), ground_normal(w, x + 1, z), 1, 0);
            int i11 = mb_vert(&b, ground_corner(w, x + 1, z + 1), ground_normal(w, x + 1, z + 1), 1, 1);
            int i01 = mb_vert(&b, ground_corner(w, x, z + 1), ground_normal(w, x, z + 1), 0, 1);
            mb_tri_idx(&b, i00, i11, i10);
            mb_tri_idx(&b, i00, i01, i11);
            /* its sides, down to the bottom, where the ground ends (the map's edge, a hole) */
            static const struct { int ox, oz, ax, az, bx, bz; } S[4] = {   /* neighbour; top corners left to right from outside */
                { 1, 0, 1, 1, 1, 0 }, { -1, 0, 0, 0, 0, 1 }, { 0, 1, 0, 1, 1, 1 }, { 0, -1, 1, 0, 0, 0 } };
            for (int k = 0; k < 4; k++) {
                if (st_world_ground_cell(w, x + S[k].ox, z + S[k].oz)) continue;
                kb_vec3 p = ground_corner(w, x + S[k].ax, z + S[k].az), q = ground_corner(w, x + S[k].bx, z + S[k].bz);
                if (p.y <= 0 && q.y <= 0) continue;
                kb_vec3 n = kb_v3((float)S[k].ox, 0, (float)S[k].oz);
                int a = mb_vert(&b, kb_v3(p.x, 0, p.z), n, 0, 1), c = mb_vert(&b, kb_v3(q.x, 0, q.z), n, 1, 1);
                int d = mb_vert(&b, q, n, 1, 0), e = mb_vert(&b, p, n, 0, 0);
                mb_tri_idx(&b, a, c, d);
                mb_tri_idx(&b, a, d, e);
            }
        }
    return mb_done(&b);
}

kb_mat4 st_thing_matrix(const st_thing *t) {
    kb_mat4 T = kb_m4_translate((float)t->x / 10.0f, (float)t->y / 10.0f, (float)t->z / 10.0f);
    kb_mat4 R = kb_m4_rotate_y((float)t->turn * 3.14159265f / 180.0f);
    float s = (float)(t->size > 0 ? t->size : 100) / 100.0f;
    kb_mat4 S = kb_m4_scale(s, s, s);
    kb_mat4 a = kb_m4_mul(&T, &R);
    return kb_m4_mul(&a, &S);
}

typedef struct tb { char *s; size_t n, cap; bool bad; } tb;
static void tb_add(tb *b, const char *fmt, ...) {
    if (b->bad) return;
    for (;;) {
        va_list ap;
        va_start(ap, fmt);
        int k = vsnprintf(b->s ? b->s + b->n : NULL, b->s ? b->cap - b->n : 0, fmt, ap);
        va_end(ap);
        if (k < 0) { b->bad = true; return; }
        if (b->s && b->n + (size_t)k < b->cap) { b->n += (size_t)k; return; }
        size_t nc = (b->cap ? b->cap * 2 : 4096) + (size_t)k;
        char *ns = realloc(b->s, nc);
        if (!ns) { b->bad = true; return; }
        b->s = ns;
        b->cap = nc;
    }
}

/* a number for a file: fixed digits, no "-0" (so the same mesh always writes the same bytes) */
static void num(tb *b, float v) {
    long q = lroundf(v * 10000.0f);
    if (q == 0) { tb_add(b, " 0"); return; }
    tb_add(b, " %s%ld.%04ld", q < 0 ? "-" : "", labs(q) / 10000, labs(q) % 10000);
}

char *st_mesh_obj(const kb3d_mesh *m, const char *comment) {
    tb b = { 0 };
    tb_add(&b, "# %s\n", comment ? comment : "made by Kirabako Studio");
    for (int i = 0; i < m->nv; i++) {
        tb_add(&b, "v");
        num(&b, m->v[i].p.x); num(&b, m->v[i].p.y); num(&b, m->v[i].p.z);
        tb_add(&b, "\nvt");
        num(&b, m->v[i].u); num(&b, 1.0f - m->v[i].v);
        tb_add(&b, "\nvn");
        num(&b, m->v[i].n.x); num(&b, m->v[i].n.y); num(&b, m->v[i].n.z);
        tb_add(&b, "\n");
    }
    for (int t = 0; t < m->ntri; t++) {
        int a = m->idx[t * 3] + 1, c = m->idx[t * 3 + 1] + 1, d = m->idx[t * 3 + 2] + 1;
        tb_add(&b, "f %d/%d/%d %d/%d/%d %d/%d/%d\n", a, a, a, c, c, c, d, d, d);
    }
    if (b.bad) { free(b.s); return NULL; }
    return b.s;
}

int st_world_triangles(const st_project *p, const st_world *w) {
    int n = 0;
    for (int mat = 0; mat < p->nmat3; mat++)
        for (int cz = 0; cz * ST_W3_CHUNK < w->d; cz++)
            for (int cx = 0; cx * ST_W3_CHUNK < w->w; cx++) {
                kb3d_mesh *m = st_world_mesh(w, mat, cx, cz);
                if (m) { n += m->ntri; kb3d_mesh_free(m); }
                m = st_ground_mesh(w, mat, cx, cz);
                if (m) { n += m->ntri; kb3d_mesh_free(m); }
            }
    static int shape_tris[ST_SHAPE_COUNT];
    for (int i = 0; i < w->nthing; i++) {
        const st_thing *t = &w->thing[i];
        if (t->role == ST_ROLE_TRIGGER) continue;
        if (t->shape >= 0 && t->shape < ST_SHAPE_COUNT) {
            if (!shape_tris[t->shape]) {
                kb3d_mesh *m = st_shape_mesh(t->shape);
                shape_tris[t->shape] = m ? m->ntri : 0;
                kb3d_mesh_free(m);
            }
            n += shape_tris[t->shape];
        } else if (t->model >= 0 && t->model < p->nmodel) n += p->model[t->model].ntris;
    }
    return n;
}

/* ------------------------------------------------------------------ materials for the engine */
void st_mat3_engine(const st_project *p, int mat, kb3d_material *out, kb3d_shade_lut *lut, kb_surface **tex) {
    if (tex) *tex = NULL;
    if (mat < 0 || mat >= p->nmat3) { *out = kb3d_material_ramp(1, 4); return; }
    const st_mat3 *m = &p->mat3[mat];
    int lo = clampi(m->lo, 0, 4), hi = clampi(m->hi, 0, 4);
    if (lo > hi) { int t = lo; lo = hi; hi = t; }
    switch (m->kind) {
    case ST_MAT_COLOUR: *out = kb3d_material_ramp((uint8_t)hi, (uint8_t)hi); break;
    case ST_MAT_GLOW:
    case ST_MAT_TOON: {
        *out = kb3d_material_ramp(1, 4);
        memset(lut, 0, sizeof *lut);
        lut->steps = 2;
        int lv[3] = { lo, m->kind == ST_MAT_GLOW ? hi : (lo + hi + 1) / 2, hi };
        for (int k = 0; k < 3; k++)
            for (int c = 0; c < KB_PALETTE_SIZE; c++) lut->out[k][c] = (uint8_t)lv[k];
        out->lut = lut;
        break;
    }
    case ST_MAT_TEXTURE:
        *out = kb3d_material_ramp(1, 4);
        if (m->sprite >= 0 && m->sprite < p->nspr && tex) {
            const st_sprite *s = &p->spr[m->sprite];
            uint8_t *idx = malloc((size_t)s->w * (size_t)s->h);
            if (idx) {
                for (int i = 0; i < s->w * s->h; i++) idx[i] = s->px[i] < 5 ? s->px[i] : KB_TRANSPARENT;
                *tex = kb_surface_from_indices(idx, s->w, s->h);
                free(idx);
            }
            if (*tex) {
                out->texture = *tex;
                out->ramp_lo = (uint8_t)clampi(m->floor, 0, 4);
                out->tex_steps = (float)clampi(m->steps, 0, KB3D_MAX_STEPS);
            }
        }
        break;
    default: *out = kb3d_material_ramp((uint8_t)lo, (uint8_t)hi); break;
    }
    out->flat = m->flat;
    out->unlit = m->unlit;
    out->two_sided = m->two_sided;
    out->no_dither = !m->dither || m->kind == ST_MAT_TOON;
}

/* ------------------------------------------------------------------ JSON */
static const char BLOCK_CHARS[] = "abcdefghijklmnopqrstuvwxyzABCDEF";   /* materials 1..32 ('.' is empty) */

static void jstr(tb *b, const char *s) {
    tb_add(b, "\"");
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') tb_add(b, "\\%c", c);
        else if (c < 32) tb_add(b, "\\u%04x", c);
        else if (c < 0x80) tb_add(b, "%c", c);
        else {   /* never half a character */
            int n = st_utf8_len(s);
            if (!n) continue;
            tb_add(b, "%.*s", n, s);
            s += n - 1;
        }
    }
    tb_add(b, "\"");
}

char *st_world_json(const st_world *w) {
    tb b = { 0 };
    tb_add(&b, "{\n    \"size\": [%d, %d, %d],\n    \"blocks\": [", w->w, w->d, w->h);
    char *row = malloc((size_t)w->w + 1);
    if (!row) return NULL;
    for (int y = 0; y < w->h; y++) {
        tb_add(&b, "%s\n      [", y ? "," : "");
        for (int z = 0; z < w->d; z++) {
            for (int x = 0; x < w->w; x++) {
                uint8_t v = st_world_get(w, x, y, z);
                row[x] = v ? BLOCK_CHARS[(v - 1) & 31] : '.';
            }
            row[w->w] = 0;
            tb_add(&b, "%s\n        \"%s\"", z ? "," : "", row);
        }
        tb_add(&b, "\n      ]");
    }
    tb_add(&b, "\n    ],\n");
    if (w->gh) {
        tb_add(&b, "    \"ground\": {\n      \"heights\": [");
        for (int z = 0; z <= w->d; z++) {
            tb_add(&b, "%s\n        \"", z ? "," : "");
            for (int x = 0; x <= w->w; x++) tb_add(&b, "%s%d", x ? "," : "", w->gh[z * (w->w + 1) + x]);
            tb_add(&b, "\"");
        }
        tb_add(&b, "\n      ],\n      \"cells\": [");
        for (int z = 0; z < w->d; z++) {
            for (int x = 0; x < w->w; x++) row[x] = w->gm[z * w->w + x] ? BLOCK_CHARS[(w->gm[z * w->w + x] - 1) & 31] : '.';
            row[w->w] = 0;
            tb_add(&b, "%s\n        \"%s\"", z ? "," : "", row);
        }
        tb_add(&b, "\n      ]\n    },\n");
    }
    free(row);
    tb_add(&b, "    \"things\": [");
    for (int i = 0; i < w->nthing; i++) {
        const st_thing *t = &w->thing[i];
        tb_add(&b, "%s\n      { \"name\": ", i ? "," : "");
        jstr(&b, t->name);
        if (t->shape >= 0 && t->shape < ST_SHAPE_COUNT) tb_add(&b, ", \"shape\": \"%s\"", st_shape_ids[t->shape]);
        else tb_add(&b, ", \"model\": %d", t->model);
        tb_add(&b, ", \"material\": %d, \"at\": [%d, %d, %d], \"turn\": %d, \"size\": %d, \"role\": \"%s\", \"value\": %d, \"spin\": %s, \"solid\": %s, \"text\": ",
               t->mat, t->x, t->y, t->z, t->turn, t->size, st_role_ids[clampi(t->role, 0, ST_ROLE_COUNT - 1)], t->value,
               t->spin ? "true" : "false", t->solid ? "true" : "false");
        jstr(&b, t->text);
        tb_add(&b, " }");
    }
    tb_add(&b, "\n    ],\n    \"start\": [%d, %d, %d, %d],\n", w->spawn_x, w->spawn_y, w->spawn_z, w->spawn_turn);
    tb_add(&b, "    \"sky\": { \"kind\": \"%s\", \"top\": %d, \"low\": %d, \"ground\": %d, \"sun\": %s },\n", st_sky_ids[clampi(w->sky, 0, ST_SKY_COUNT - 1)],
           w->sky_top, w->sky_low, w->ground, w->sun ? "true" : "false");
    if (w->clouds) tb_add(&b, "    \"clouds\": { \"many\": %d, \"colour\": %d, \"speed\": %d },\n", w->clouds, w->cloud, w->cloud_speed);
    tb_add(&b, "    \"fog\": [%d, %d],\n    \"light\": { \"turn\": %d, \"up\": %d, \"ambient\": %d },\n", w->fog_near, w->fog_far, w->light_turn,
           w->light_up, w->ambient);
    tb_add(&b, "    \"camera\": { \"kind\": \"%s\", \"distance\": %d, \"height\": %d, \"fov\": %d, \"at\": [%d, %d, %d] },\n",
           st_cam_ids[clampi(w->camera, 0, ST_CAM_COUNT - 1)], w->cam_dist, w->cam_height, w->cam_fov, w->cam_x, w->cam_y, w->cam_z);
    tb_add(&b, "    \"player\": { ");
    if (w->player_shape >= 0 && w->player_shape < ST_SHAPE_COUNT) tb_add(&b, "\"shape\": \"%s\"", st_shape_ids[w->player_shape]);
    else tb_add(&b, "\"model\": %d", w->player_model);
    tb_add(&b, ", \"material\": %d, \"size\": %d, \"speed\": %d, \"jump\": %d, \"gravity\": %d", w->player_mat, w->player_size,
           w->speed, w->jump, w->gravity);
    if (w->drive) tb_add(&b, ", \"drive\": true, \"acceleration\": %d, \"road\": %d", w->accel, w->road_mat);
    tb_add(&b, " }\n  }");
    if (b.bad) { free(b.s); return NULL; }
    return b.s;
}

static int jint(const kb_json *v, int fallback, int lo, int hi) {
    if (!v || v->type != KB_JSON_NUMBER) return fallback;
    double d = v->number;
    if (d != d) return fallback;
    if (d < lo) return lo;
    if (d > hi) return hi;
    return (int)d;
}

static int find_id(const char *const *ids, int n, const char *s) {
    for (int i = 0; i < n; i++)
        if (!strcmp(ids[i], s)) return i;
    return -1;
}

st_world *st_world_read(const kb_json *j, int nmat, int nmodel, char *err, int errlen) {
    const kb_json *size = kb_json_get(j, "size");
    int w = jint(kb_json_at(size, 0), 0, 0, 1000), d = jint(kb_json_at(size, 1), 0, 0, 1000), h = jint(kb_json_at(size, 2), 0, 0, 1000);
    st_world *wd = st_world_new(w, d, h);
    if (!wd) { snprintf(err, (size_t)errlen, "a 3D map is 1 to %d cells across and deep and 1 to %d high", ST_W3_SIDE, ST_W3_HIGH); return NULL; }
    memset(wd->block, 0, (size_t)w * (size_t)d * (size_t)h);
    const kb_json *bl = kb_json_get(j, "blocks");
    bool good = bl && bl->type == KB_JSON_ARRAY && bl->length == (size_t)h;
    for (int y = 0; good && y < h; y++) {
        const kb_json *layer = kb_json_at(bl, (size_t)y);
        good = layer && layer->type == KB_JSON_ARRAY && layer->length == (size_t)d;
        for (int z = 0; good && z < d; z++) {
            const char *row = kb_json_string(kb_json_at(layer, (size_t)z), NULL);
            good = row && strlen(row) == (size_t)w;
            for (int x = 0; good && x < w; x++) {
                if (row[x] == '.') continue;
                const char *at = strchr(BLOCK_CHARS, row[x]);
                int v = at && row[x] ? (int)(at - BLOCK_CHARS) + 1 : 0;
                good = v >= 1 && v <= nmat;
                if (good) st_world_set(wd, x, y, z, (uint8_t)v);
            }
        }
    }
    if (!good) {
        snprintf(err, (size_t)errlen, "the blocks need %d layers of %d rows of %d letters (a material each, '.' empty)", h, d, w);
        st_world_free(wd);
        return NULL;
    }
    const kb_json *gr = kb_json_get(j, "ground");
    if (gr) {
        const kb_json *hs = kb_json_get(gr, "heights"), *cs = kb_json_get(gr, "cells");
        good = st_world_make_ground(wd) && hs && hs->type == KB_JSON_ARRAY && hs->length == (size_t)d + 1 && cs && cs->type == KB_JSON_ARRAY &&
               cs->length == (size_t)d;
        for (int z = 0; good && z <= d; z++) {
            const char *s = kb_json_string(kb_json_at(hs, (size_t)z), "");
            for (int x = 0; good && x <= w; x++) {
                char *end = NULL;
                long v = strtol(s, &end, 10);
                good = end != s && v >= 0 && v <= h * 10 && *end == (x < w ? ',' : 0);
                if (good) { wd->gh[z * (w + 1) + x] = (uint8_t)v; s = end + 1; }
            }
        }
        for (int z = 0; good && z < d; z++) {
            const char *row = kb_json_string(kb_json_at(cs, (size_t)z), "");
            good = strlen(row) == (size_t)w;
            for (int x = 0; good && x < w; x++) {
                const char *at = row[x] == '.' ? NULL : strchr(BLOCK_CHARS, row[x]);
                int v = at ? (int)(at - BLOCK_CHARS) + 1 : 0;
                good = row[x] == '.' || (v >= 1 && v <= nmat);
                wd->gm[z * w + x] = (uint8_t)v;
            }
        }
        if (!good) {
            snprintf(err, (size_t)errlen, "the ground needs %d rows of %d heights (0 to %d) and %d rows of %d letters", d + 1, w + 1, h * 10, d, w);
            st_world_free(wd);
            return NULL;
        }
    }
    const kb_json *cl = kb_json_get(j, "clouds");
    wd->clouds = jint(kb_json_get(cl, "many"), 0, 0, 3);
    wd->cloud = jint(kb_json_get(cl, "colour"), wd->cloud, 0, 4);
    wd->cloud_speed = jint(kb_json_get(cl, "speed"), wd->cloud_speed, -500, 500);
    const kb_json *things = kb_json_get(j, "things");
    for (size_t i = 0; things && things->type == KB_JSON_ARRAY && i < things->length; i++) {
        const kb_json *t = kb_json_at(things, i);
        const kb_json *at = kb_json_get(t, "at");
        int shape = find_id(st_shape_ids, ST_SHAPE_COUNT, kb_json_string(kb_json_get(t, "shape"), "")), model = -1;
        if (shape < 0) model = jint(kb_json_get(t, "model"), -1, -1, 100000);
        int mat = jint(kb_json_get(t, "material"), -1, -1, 100000);
        int role = find_id(st_role_ids, ST_ROLE_COUNT, kb_json_string(kb_json_get(t, "role"), "scenery"));
        if ((shape < 0 && (model < 0 || model >= nmodel)) || mat >= nmat || role < 0 || !at || at->type != KB_JSON_ARRAY || at->length != 3 ||
            st_world_add_thing(wd, shape, model, jint(kb_json_at(at, 0), 0, 0, w * 10), jint(kb_json_at(at, 1), 0, 0, h * 10),
                               jint(kb_json_at(at, 2), 0, 0, d * 10)) < 0) {
            snprintf(err, (size_t)errlen, "thing %d needs a shape or a known model, a known material (or -1), a role and \"at\": [x, y, z]", (int)i + 1);
            st_world_free(wd);
            return NULL;
        }
        st_thing *th = &wd->thing[wd->nthing - 1];
        snprintf(th->name, sizeof th->name, "%s", kb_json_string(kb_json_get(t, "name"), ""));
        th->mat = mat;
        th->turn = jint(kb_json_get(t, "turn"), 0, -360, 360);
        th->size = jint(kb_json_get(t, "size"), 100, 10, 1000);
        th->role = role;
        th->value = jint(kb_json_get(t, "value"), 1, -100000, 100000);
        th->spin = kb_json_bool(kb_json_get(t, "spin"), false);
        th->solid = kb_json_bool(kb_json_get(t, "solid"), role == ST_ROLE_SCENERY);
        snprintf(th->text, sizeof th->text, "%s", kb_json_string(kb_json_get(t, "text"), ""));
    }
    const kb_json *st = kb_json_get(j, "start");
    wd->spawn_x = jint(kb_json_at(st, 0), wd->spawn_x, 0, w * 10);
    wd->spawn_y = jint(kb_json_at(st, 1), wd->spawn_y, 0, h * 10);
    wd->spawn_z = jint(kb_json_at(st, 2), wd->spawn_z, 0, d * 10);
    wd->spawn_turn = jint(kb_json_at(st, 3), 0, -360, 360);
    const kb_json *sky = kb_json_get(j, "sky");
    int sk = find_id(st_sky_ids, ST_SKY_COUNT, kb_json_string(kb_json_get(sky, "kind"), "fade"));
    wd->sky = sk < 0 ? ST_SKY_FADE : sk;
    wd->sky_top = jint(kb_json_get(sky, "top"), wd->sky_top, 0, 4);
    wd->sky_low = jint(kb_json_get(sky, "low"), wd->sky_low, 0, 4);
    wd->ground = jint(kb_json_get(sky, "ground"), -1, -1, 4);
    wd->sun = kb_json_bool(kb_json_get(sky, "sun"), true);
    const kb_json *fog = kb_json_get(j, "fog");
    wd->fog_near = jint(kb_json_at(fog, 0), wd->fog_near, 0, 500);
    wd->fog_far = jint(kb_json_at(fog, 1), wd->fog_far, 0, 500);
    const kb_json *li = kb_json_get(j, "light");
    wd->light_turn = jint(kb_json_get(li, "turn"), wd->light_turn, -360, 360);
    wd->light_up = jint(kb_json_get(li, "up"), wd->light_up, 0, 90);
    wd->ambient = jint(kb_json_get(li, "ambient"), wd->ambient, 0, 100);
    const kb_json *cam = kb_json_get(j, "camera");
    int ck = find_id(st_cam_ids, ST_CAM_COUNT, kb_json_string(kb_json_get(cam, "kind"), "follow"));
    wd->camera = ck < 0 ? ST_CAM_FOLLOW : ck;
    wd->cam_dist = jint(kb_json_get(cam, "distance"), wd->cam_dist, 5, 500);
    wd->cam_height = jint(kb_json_get(cam, "height"), wd->cam_height, -100, 500);
    wd->cam_fov = jint(kb_json_get(cam, "fov"), wd->cam_fov, 20, 120);
    const kb_json *cat = kb_json_get(cam, "at");
    wd->cam_x = jint(kb_json_at(cat, 0), wd->cam_x, -1000, 2000);
    wd->cam_y = jint(kb_json_at(cat, 1), wd->cam_y, -1000, 2000);
    wd->cam_z = jint(kb_json_at(cat, 2), wd->cam_z, -1000, 2000);
    const kb_json *pl = kb_json_get(j, "player");
    int ps = find_id(st_shape_ids, ST_SHAPE_COUNT, kb_json_string(kb_json_get(pl, "shape"), ""));
    wd->player_shape = ps;
    wd->player_model = ps < 0 ? jint(kb_json_get(pl, "model"), -1, -1, nmodel - 1) : -1;
    if (ps < 0 && wd->player_model < 0) wd->player_shape = ST_SHAPE_PERSON;
    wd->player_mat = jint(kb_json_get(pl, "material"), -1, -1, nmat - 1);
    wd->player_size = jint(kb_json_get(pl, "size"), 100, 20, 400);
    wd->speed = jint(kb_json_get(pl, "speed"), wd->speed, 1, 400);
    wd->drive = kb_json_bool(kb_json_get(pl, "drive"), false);
    wd->accel = jint(kb_json_get(pl, "acceleration"), wd->accel, 1, 1000);
    wd->road_mat = jint(kb_json_get(pl, "road"), -1, -1, nmat - 1);
    wd->jump = jint(kb_json_get(pl, "jump"), wd->jump, 0, 100);
    wd->gravity = jint(kb_json_get(pl, "gravity"), wd->gravity, 10, 2000);
    return wd;
}

/* ------------------------------------------------------------------ the project's 3D parts */
void st_project_default_mats3(st_project *p) {
    if (p->nmat3) return;
    static const struct { const char *name; int kind, lo, hi; bool flat; } D[] = {
        { "Grass", ST_MAT_RAMP, 1, 3, false }, { "Stone", ST_MAT_RAMP, 0, 2, true }, { "Brick", ST_MAT_TOON, 1, 3, true },
        { "Light", ST_MAT_GLOW, 3, 4, false }, { "Gold", ST_MAT_RAMP, 2, 4, false }, { "Body", ST_MAT_RAMP, 1, 4, false },
    };
    for (size_t k = 0; k < sizeof D / sizeof D[0]; k++) {
        int i = st_project_add_mat3(p, D[k].name, D[k].kind);
        if (i < 0) return;
        p->mat3[i].lo = D[k].lo;
        p->mat3[i].hi = D[k].hi;
        p->mat3[i].flat = D[k].flat;
    }
}

int st_project_add_map3d(st_project *p, const char *name, int w, int d, int h) {
    st_world *wd = st_world_new(w, d, h);
    if (!wd) return -1;
    int i = st_project_add_map(p, name && *name ? name : "3D map", w, d, 0);
    if (i < 0) { st_world_free(wd); return -1; }
    p->map[i].w3 = wd;
    st_project_default_mats3(p);
    if (p->nmat3 >= 6) {   /* the floor is grass; gems are gold; the player has its own material */
        wd->player_mat = 5;
    }
    return i;
}

int st_project_add_mat3(st_project *p, const char *name, int kind) {
    if (p->nmat3 >= ST_MAX_MATS3) return -1;
    st_mat3 *m = &p->mat3[p->nmat3];
    memset(m, 0, sizeof *m);
    snprintf(m->name, sizeof m->name, "%s", name && *name ? name : "Material");
    st_mat3_defaults(m, kind);
    return p->nmat3++;
}

void st_project_delete_mat3(st_project *p, int i) {
    if (i < 0 || i >= p->nmat3) return;
    for (int k = 0; k < p->nmap; k++) {
        st_world *w = p->map[k].w3;
        if (!w) continue;
        size_t all = (size_t)w->w * (size_t)w->d * (size_t)w->h;
        for (size_t c = 0; c < all; c++) {
            if (w->block[c] == i + 1) w->block[c] = 0;
            else if (w->block[c] > i + 1) w->block[c]--;
        }
        for (size_t c = 0; w->gh && c < (size_t)w->w * (size_t)w->d; c++) {   /* ground made of it takes the first one */
            if (w->gm[c] == i + 1) w->gm[c] = 1;
            else if (w->gm[c] > i + 1) w->gm[c]--;
        }
        for (int t = 0; t < w->nthing; t++) {
            if (w->thing[t].mat == i) w->thing[t].mat = -1;
            else if (w->thing[t].mat > i) w->thing[t].mat--;
        }
        if (w->player_mat == i) w->player_mat = -1;
        else if (w->player_mat > i) w->player_mat--;
    }
    memmove(&p->mat3[i], &p->mat3[i + 1], sizeof p->mat3[0] * (size_t)(p->nmat3 - i - 1));
    p->nmat3--;
}

int st_project_add_model(st_project *p, const char *name, const char *obj, size_t len, char *err, int errlen) {
    if (p->nmodel >= ST_MAX_MODELS) { snprintf(err, (size_t)errlen, "a project can have up to %d models", ST_MAX_MODELS); return -1; }
    if (len > ST_MODEL_MAX) { snprintf(err, (size_t)errlen, "the file is %zu KB; a model can be up to %d KB", len / 1024, ST_MODEL_MAX / 1024); return -1; }
    char e[200] = "";
    kb3d_mesh *m = kb3d_mesh_load_obj(obj, len, e, sizeof e);
    if (!m) { snprintf(err, (size_t)errlen, "not a model Kirabako can read: %s", e[0] ? e : "no faces"); return -1; }
    st_model *md = &p->model[p->nmodel];
    memset(md, 0, sizeof *md);
    md->obj = malloc(len + 1);
    if (!md->obj) { kb3d_mesh_free(m); snprintf(err, (size_t)errlen, "out of memory"); return -1; }
    memcpy(md->obj, obj, len);
    md->obj[len] = 0;
    md->len = len;
    md->ntris = m->ntri;
    md->size = 10;
    kb3d_mesh_free(m);
    snprintf(md->name, sizeof md->name, "%s", name && *name ? name : "model");
    return p->nmodel++;
}

void st_project_delete_model(st_project *p, int i) {
    if (i < 0 || i >= p->nmodel) return;
    for (int k = 0; k < p->nmap; k++) {
        st_world *w = p->map[k].w3;
        if (!w) continue;
        for (int t = 0; t < w->nthing; t++) {
            st_thing *th = &w->thing[t];
            if (th->shape >= 0) continue;
            if (th->model == i) { th->shape = ST_SHAPE_BLOCK; th->model = -1; }
            else if (th->model > i) th->model--;
        }
        if (w->player_shape < 0) {
            if (w->player_model == i) { w->player_shape = ST_SHAPE_PERSON; w->player_model = -1; }
            else if (w->player_model > i) w->player_model--;
        }
    }
    free(p->model[i].obj);
    memmove(&p->model[i], &p->model[i + 1], sizeof p->model[0] * (size_t)(p->nmodel - i - 1));
    p->nmodel--;
}

void st_project_delete_thing(st_project *p, int map, int i) {
    if (map < 0 || map >= p->nmap || !p->map[map].w3) return;
    st_world_delete_thing(p->map[map].w3, i);
    for (int k = p->nev - 1; k >= 0; k--) {
        st_event *e = &p->ev[k];
        if (e->owner_kind == ST_OWN_THING && ST_THING_MAP(e->owner) == map) {   /* its own events go; later things' follow them */
            if (ST_THING_INDEX(e->owner) == i) st_project_delete_event(p, k);
            else if (ST_THING_INDEX(e->owner) > i) e->owner--;
            continue;
        }
        if (e->owner_kind != ST_OWN_MAP || e->owner != map || e->trigger != ST_TRIG_REACH) continue;
        if (e->param == i) e->param = -1;
        else if (e->param > i) e->param--;
    }
}

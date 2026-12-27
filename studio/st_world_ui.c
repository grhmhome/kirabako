/* Kirabako Studio: 3D (World tab). The 3D map editor (a 3D map in the Maps list), 3D materials and 3D models.
 *
 * The editor's picture is drawn by the engine's own 3D renderer into a 240 × 240 picture, the console's screen,
 * with the meshes the export writes (st_world_mesh, st_shape_mesh, st_model_mesh) and the materials the game makes
 * (st_mat3_engine), and the sky drawn the way world3d.lua draws it, so what the editor shows is the game. Game view
 * shows the map through the game's camera from the player's start. */
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "st_app_int.h"
#include "kirabako/kb_gfx2d.h"

static int px(st_app *a, int v) { return st_ui_px(a->ui, v); }

typedef enum { ST_W3_BUILD, ST_W3_REMOVE, ST_W3_PAINT, ST_W3_PUT, ST_W3_CHOOSE, ST_W3_START, ST_W3_SHAPE,
               ST_W3_TOOL_COUNT } st_w3tool;
static const char *const TOOL_NAMES[ST_W3_TOOL_COUNT] = { "Build##w3", "Remove##w3", "Paint##w3", "Put things##w3", "Choose##w3",
                                                          "Start##w3", "Shape ground##w3" };
static const char *const GROUND_NAMES[ST_GROUND_MODES] = { "Raise##w3g", "Lower##w3g", "Level##w3g", "Smooth##w3g" };
static const char *const TOOL_HELP[ST_W3_TOOL_COUNT] = {
    "Build: click a block's side to add a block there, or the grid to build on the layer.",
    "Remove: click a block to take it away. On shaped ground, it makes a hole.",
    "Paint: click a block, or shaped ground, to give it the material chosen below. A hole in the ground is filled.",
    "Put things: click to put the shape or model chosen below (on a block, or on the grid).",
    "Choose: click a thing to choose it (its settings are on the Thing page); drag it to move it.",
    "Start: click where the player starts.",
    "Shape ground: hold the button over the ground and drag. Things standing on it go up and down with it.",
};
enum { PANEL_BUILD, PANEL_THING, PANEL_WORLD, PANEL_MAP, PANEL_COUNT };
static const char *const PANEL_NAMES[PANEL_COUNT] = { "Build##w3p", "Thing##w3p", "World##w3p", "Map##w3p" };

static uint8_t PIX[240 * 240];          /* the 3D map's picture */
static uint8_t PREVIEW[240 * 240];      /* a material's or model's */

/* ------------------------------------------------------------------ meshes kept between frames */
#define CHUNKS ((ST_W3_SIDE / ST_W3_CHUNK) * (ST_W3_SIDE / ST_W3_CHUNK))
typedef struct st_w3cache {
    const st_world *world;      /* what the block meshes were made from: the world, a sum of its blocks, its size */
    uint32_t sig;
    int w, d, h, nmat;
    kb3d_mesh *chunk[ST_MAX_MATS3][CHUNKS];
    kb3d_mesh *ground[ST_MAX_MATS3][CHUNKS];
    kb3d_mesh *shape[ST_SHAPE_COUNT];
    kb3d_mesh *model[ST_MAX_MODELS];
    const char *model_obj[ST_MAX_MODELS];   /* what each model mesh was made from */
    size_t model_len[ST_MAX_MODELS];
    int model_set[ST_MAX_MODELS];           /* its settings, packed */
} st_w3cache;

static st_w3cache *cache(st_app *a) {
    if (!a->w3c) a->w3c = calloc(1, sizeof *a->w3c);
    return a->w3c;
}

static void drop_chunks(st_w3cache *c) {
    for (int m = 0; m < ST_MAX_MATS3; m++)
        for (int k = 0; k < CHUNKS; k++) {
            kb3d_mesh_free(c->chunk[m][k]);
            kb3d_mesh_free(c->ground[m][k]);
            c->chunk[m][k] = c->ground[m][k] = NULL;
        }
}

void st_world_ui_free(st_app *a) {
    st_w3cache *c = a->w3c;
    if (!c) return;
    drop_chunks(c);
    for (int s = 0; s < ST_SHAPE_COUNT; s++) kb3d_mesh_free(c->shape[s]);
    for (int m = 0; m < ST_MAX_MODELS; m++) kb3d_mesh_free(c->model[m]);
    free(c);
    a->w3c = NULL;
}

static uint32_t block_sig(const st_world *w, int nmat) {
    uint32_t h = 2166136261u;
    size_t n = (size_t)w->w * (size_t)w->d * (size_t)w->h;
    for (size_t i = 0; i < n; i++) h = (h ^ w->block[i]) * 16777619u;
    if (w->gh) {
        h = (h ^ 77) * 16777619u;
        for (int i = 0; i < (w->w + 1) * (w->d + 1); i++) h = (h ^ w->gh[i]) * 16777619u;
        for (int i = 0; i < w->w * w->d; i++) h = (h ^ w->gm[i]) * 16777619u;
    }
    return h ^ (uint32_t)nmat * 2654435761u;
}

static void chunks_for(st_app *a, const st_world *w) {
    st_w3cache *c = cache(a);
    if (!c) return;
    uint32_t sig = block_sig(w, a->proj.nmat3);
    if (c->world == w && c->sig == sig && c->w == w->w && c->d == w->d && c->h == w->h && c->nmat == a->proj.nmat3) return;
    drop_chunks(c);
    c->world = w;
    c->sig = sig;
    c->w = w->w; c->d = w->d; c->h = w->h; c->nmat = a->proj.nmat3;
    int across = (w->w + ST_W3_CHUNK - 1) / ST_W3_CHUNK, deep = (w->d + ST_W3_CHUNK - 1) / ST_W3_CHUNK;
    for (int m = 0; m < a->proj.nmat3; m++)
        for (int cz = 0; cz < deep; cz++)
            for (int cx = 0; cx < across; cx++) {
                c->chunk[m][cz * (ST_W3_SIDE / ST_W3_CHUNK) + cx] = st_world_mesh(w, m, cx, cz);
                c->ground[m][cz * (ST_W3_SIDE / ST_W3_CHUNK) + cx] = st_ground_mesh(w, m, cx, cz);
            }
}

static const kb3d_mesh *shape_mesh(st_app *a, int s) {
    st_w3cache *c = cache(a);
    if (!c || s < 0 || s >= ST_SHAPE_COUNT) return NULL;
    if (!c->shape[s]) c->shape[s] = st_shape_mesh(s);
    return c->shape[s];
}

static const kb3d_mesh *model_mesh(st_app *a, int i) {
    st_w3cache *c = cache(a);
    if (!c || i < 0 || i >= a->proj.nmodel) return NULL;
    const st_model *m = &a->proj.model[i];
    int set = (m->z_up ? 1 : 0) | (m->as_made ? 2 : 0) | (m->size << 2);
    if (c->model[i] && (c->model_obj[i] != m->obj || c->model_len[i] != m->len || c->model_set[i] != set)) {
        kb3d_mesh_free(c->model[i]);
        c->model[i] = NULL;
    }
    if (!c->model[i]) {
        c->model[i] = st_model_mesh(m, NULL, 0);
        c->model_obj[i] = m->obj;
        c->model_len[i] = m->len;
        c->model_set[i] = set;
    }
    return c->model[i];
}

static const kb3d_mesh *thing_mesh(st_app *a, int shape, int model) {
    return shape >= 0 ? shape_mesh(a, shape) : model_mesh(a, model);
}

/* ------------------------------------------------------------------ the camera */
typedef struct cam { kb_vec3 eye, at; float fov; } cam;

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

static void centre_camera(st_app *a, const st_world *w) {
    a->w3_tx = (float)w->w / 2;
    a->w3_ty = 1;
    a->w3_tz = (float)w->d / 2;
    a->w3_yaw = 0.6f;
    a->w3_pitch = 0.75f;
    a->w3_dist = (float)(w->w > w->d ? w->w : w->d) * 1.1f + 4;
}

static cam editor_camera(const st_app *a) {
    cam c;
    c.at = kb_v3(a->w3_tx, a->w3_ty, a->w3_tz);
    float cp = cosf(a->w3_pitch);
    c.eye = kb_v3(c.at.x + a->w3_dist * cp * sinf(a->w3_yaw), c.at.y + a->w3_dist * sinf(a->w3_pitch), c.at.z + a->w3_dist * cp * cosf(a->w3_yaw));
    c.fov = 60;
    return c;
}

/* the game's camera with the player at its start (as world3d.lua's camera()) */
static cam game_camera(const st_world *w) {
    cam c;
    float s = (float)w->player_size / 100.0f, turn = (float)w->spawn_turn * 3.14159265f / 180.0f;
    float pxp = (float)w->spawn_x / 10, py = (float)w->spawn_y / 10, pz = (float)w->spawn_z / 10;
    float fx = sinf(turn), fz = cosf(turn);
    c.fov = (float)w->cam_fov;
    kb_vec3 t = kb_v3(pxp, py + 0.6f * s, pz);
    if (w->camera == ST_CAM_FIRST) {
        c.eye = kb_v3(pxp, py + 0.85f * s, pz);
        c.at = kb_v3(pxp + fx, c.eye.y, pz + fz);
        return c;
    }
    if (w->camera == ST_CAM_FIXED) {
        c.eye = kb_v3((float)w->cam_x / 10, (float)w->cam_y / 10, (float)w->cam_z / 10);
        c.at = t;
        if (kb_v3_len(kb_v3_sub(c.at, c.eye)) < 0.01f) c.eye.z += 1;
        return c;
    }
    float dist = (float)w->cam_dist / 10, hgt = (float)w->cam_height / 10;
    kb_vec3 e = kb_v3(t.x - fx * dist, t.y + hgt, t.z - fz * dist);
    /* pulled in front of a wall between it and the player */
    kb_vec3 d = kb_v3_sub(e, t);
    int n = (int)(kb_v3_len(d) * 10);
    if (n < 1) n = 1;
    for (int i = 1; i <= n; i++) {
        float f = (float)i / (float)n;
        kb_vec3 q = kb_v3_add(t, kb_v3_scale(d, f));
        float g = st_world_ground_at(w, q.x, q.z);
        if ((g >= 0 && q.y < g + 0.1f) ||
            (q.y >= 0 && q.x >= 0 && q.z >= 0 && q.x < w->w && q.z < w->d && st_world_get(w, (int)floorf(q.x), (int)floorf(q.y), (int)floorf(q.z)))) {
            f = (float)(i - 2) / (float)n;
            if (f < 0) f = 0;
            e = kb_v3_add(t, kb_v3_scale(d, f));
            break;
        }
    }
    c.eye = e;
    c.at = t;
    if (kb_v3_len(kb_v3_sub(c.at, c.eye)) < 0.01f) c.eye.y += 0.5f;
    return c;
}

static void begin_camera(cam c, const st_world *w, bool editing) {
    float far = (float)(w && w->fog_far > w->fog_near ? w->fog_far : 60) + 10;
    if (far < 40) far = 40;
    if (editing) far = 400;   /* the whole map, from anywhere */
    kb_mat4 view = kb_m4_look_at(c.eye, c.at, kb_v3(0, 1, 0)), proj = kb_m4_perspective(c.fov * 3.14159265f / 180.0f, 1.0f, 0.05f, far);
    kb3d_begin(&view, &proj);
}

/* the way through pixel (sx, sy) of the 240 × 240 picture */
static kb_vec3 ray_dir(cam c, float sx, float sy) {
    kb_vec3 f = kb_v3_norm(kb_v3_sub(c.at, c.eye));
    kb_vec3 r = kb_v3_norm(kb_v3_cross(f, kb_v3(0, 1, 0)));
    kb_vec3 u = kb_v3_cross(r, f);
    float t = tanf(c.fov * 3.14159265f / 360.0f);
    float nx = (sx + 0.5f) / 120.0f - 1.0f, ny = 1.0f - (sy + 0.5f) / 120.0f;
    return kb_v3_norm(kb_v3_add(f, kb_v3_add(kb_v3_scale(r, nx * t), kb_v3_scale(u, ny * t))));
}

/* ------------------------------------------------------------------ drawing */
/* the sky: the same drawing as world3d.lua's sky() */
static void draw_sky(const st_world *w, float hz_f, float yaw, float fov_rad) {
    int top = w->sky_top, low = w->sky_low, ground = w->ground >= 0 ? w->ground : low;
    int hz = (int)floorf(hz_f);
    hz = hz < -1 ? -1 : hz > 240 ? 240 : hz;
    if (w->sky == ST_SKY_PLAIN || w->sky == ST_SKY_STARS) kb_cls((kb_color)top);
    else {
        for (int k = 0; k <= 16; k++) {
            int y0 = (int)ceil((double)k * hz / 17.0), y1 = (int)ceil((double)(k + 1) * hz / 17.0);
            if (y1 > y0) {
                kb_fillp(kb_dither_pattern(k), (kb_color)low);
                kb_rectfill(0, y0, 240, y1 - y0, (kb_color)top);
            }
        }
        kb_fillp_reset();
    }
    int round_px = (int)floorf(6.2831853f * 240.0f / fov_rad), shift = (int)floorf(yaw * 240.0f / fov_rad);   /* all the way round */
    if (w->sky == ST_SKY_STARS)
        for (int i = 0; i < 60; i++) {
            int sx = ((i * 97 + (i * i) % 53 * 7 + i * round_px / 60 + shift) % round_px + round_px) % round_px;
            int sy = (i * 61 + i * i * 3) % 1000 * hz / 1000;
            if (sx < 240 && sy < hz) kb_pset(sx, sy, (kb_color)low);
        }
    if (w->sky == ST_SKY_HILLS) {
        kb_fillp(kb_dither_pattern(8), (kb_color)low);
        for (int x = 0; x < 240; x++) {
            double u = (x + shift) * 6.283185307 / round_px;
            int hh = 7 + (int)floor(5 * sin(u * 10) + 3 * sin(u * 26));
            kb_rectfill(x, hz - hh, 1, hh, (kb_color)ground);
        }
        kb_fillp_reset();
    }
    if (hz < 240) kb_rectfill(0, hz > 0 ? hz : 0, 240, 240 - (hz > 0 ? hz : 0), (kb_color)ground);
}

/* clouds: the same drawing as world3d.lua's clouds() (standing still) */
static void draw_clouds(const st_world *w, float hz_f, float yaw, float fov_rad) {
    int n = w->clouds * 5, hz = (int)floorf(hz_f);
    hz = hz < -1 ? -1 : hz > 240 ? 240 : hz;
    int round_px = (int)floorf(6.2831853f * 240.0f / fov_rad), shift = (int)floorf(yaw * 240.0f / fov_rad);
    for (int i = 0; i < n; i++) {
        int u = ((i * round_px / n + i * i * 37 % 60 + shift) % round_px + round_px) % round_px - 40;
        int base = hz - 26 - i * 47 % 80, r = 8 + i * 5 % 6;
        if (u >= 280 || base <= 0) continue;
        for (int k = 0; k < 3; k++) {
            int cx = u + (k - 1) * (r + 2), rr = k == 1 ? r : k == 0 ? r * 2 / 3 : r * 3 / 4;
            for (int yy = 0; yy < rr; yy++) {
                int half = (int)floor(sqrt((double)(rr * rr - yy * yy)));
                kb_rectfill(cx - half, base - yy, 2 * half + 1, 1, (kb_color)w->cloud);
            }
        }
        kb_fillp(kb_dither_pattern(8), (kb_color)w->sky_low);
        kb_rectfill(u - 2 * r, base - 1, 4 * r, 2, (kb_color)w->cloud);
        kb_fillp_reset();
    }
}

/* a line between two points of the map, over the picture (skipped where it goes behind the camera) */
static void line3(kb_vec3 p, kb_vec3 q, kb_color c, bool dotted) {
    float ax, ay, bx, by, d;
    if (!kb3d_project(p, &ax, &ay, &d) || !kb3d_project(q, &bx, &by, &d)) return;
    if (fabsf(ax) > 4000 || fabsf(ay) > 4000 || fabsf(bx) > 4000 || fabsf(by) > 4000) return;
    int x0 = (int)floorf(ax), y0 = (int)floorf(ay), x1 = (int)floorf(bx), y1 = (int)floorf(by);
    int dx = abs(x1 - x0), dy = -abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (int i = 0; i < 2000; i++) {
        if (!dotted || i % 4 == 0) kb_pset(x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static void box3(kb_vec3 lo, kb_vec3 hi, kb_color c, bool dotted) {
    kb_vec3 k[8];
    for (int i = 0; i < 8; i++) k[i] = kb_v3(i & 1 ? hi.x : lo.x, i & 2 ? hi.y : lo.y, i & 4 ? hi.z : lo.z);
    static const int E[12][2] = { { 0, 1 }, { 2, 3 }, { 4, 5 }, { 6, 7 }, { 0, 2 }, { 1, 3 }, { 4, 6 }, { 5, 7 }, { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 } };
    for (int e = 0; e < 12; e++) line3(k[E[e][0]], k[E[e][1]], c, dotted);
}

static void thing_box(const st_thing *t, kb_vec3 *lo, kb_vec3 *hi) {
    float s = (float)(t->size > 0 ? t->size : 100) / 100.0f, x = (float)t->x / 10, y = (float)t->y / 10, z = (float)t->z / 10;
    *lo = kb_v3(x - 0.4f * s, y, z - 0.4f * s);
    *hi = kb_v3(x + 0.4f * s, y + s, z + 0.4f * s);
}

/* the ink of overlays: the lightest slot unless the sky is light */
static kb_color ink_of(const st_world *w) { return (kb_color)(w->sky_low >= 3 && w->sky_top >= 3 ? 0 : 4); }

typedef struct hover { bool on; int cell[3], normal[3]; kb_vec3 at; bool plane, ground; } hover;   /* ground: the shaped ground */

/* draws a 3D map into PIX: the game's picture, then (editing) the grid of the layer, what the mouse is over, the
 * triggers, the chosen thing and the start */
static void render(st_app *a, const st_world *w, cam c, bool editing, const hover *hv) {
    const st_project *p = &a->proj;
    static kb_surface s;
    kb_surface_wrap(&s, PIX, 240, 240, 240);
    kb_draw_state_push();
    kb_draw_state_reset();
    kb_target(&s);
    kb3d_reset();
    kb3d_reset_stats();
    begin_camera(c, w, editing);
    /* the horizon: far along the way the camera looks, at its height */
    kb_vec3 f = kb_v3_sub(c.at, c.eye);
    float l = sqrtf(f.x * f.x + f.z * f.z);
    if (l < 0.001f) { f = kb_v3(0, 0, 1); l = 1; }
    float fx = f.x / l, fz = f.z / l, sx, sy, dd;
    float hz = kb3d_project(kb_v3(c.eye.x + fx * 1000, c.eye.y, c.eye.z + fz * 1000), &sx, &sy, &dd) ? sy : (c.at.y > c.eye.y ? 240 : -1);
    float yaw = atan2f(fx, fz);
    draw_sky(w, hz, -yaw, c.fov * 3.14159265f / 180.0f);
    float lt = (float)w->light_turn * 3.14159265f / 180.0f, lu = (float)w->light_up * 3.14159265f / 180.0f;
    kb_vec3 light = kb_v3(cosf(lu) * sinf(lt), sinf(lu), cosf(lu) * cosf(lt));
    if (w->sun && kb3d_project(kb_v3(c.eye.x + light.x * 1000, c.eye.y + light.y * 1000, c.eye.z + light.z * 1000), &sx, &sy, &dd) && sy < hz) {
        kb_circfill((int)floorf(sx), (int)floorf(sy), w->sky == ST_SKY_STARS ? 5 : 7, 4);
        if (w->sky == ST_SKY_STARS) kb_circfill((int)floorf(sx) + 2, (int)floorf(sy) - 1, 4, (kb_color)w->sky_top);
    }
    draw_clouds(w, hz, -yaw, c.fov * 3.14159265f / 180.0f);
    float amb = (float)w->ambient / 100.0f;
    kb3d_light(light, amb, 1 - amb);
    if (!editing && w->fog_far > w->fog_near) kb3d_fog((float)w->fog_near, (float)w->fog_far);
    else kb3d_fog(0, 0);
    begin_camera(c, w, editing);   /* (a fresh depth buffer for the pass) */
    /* the materials, as the game makes them */
    kb3d_material mats[ST_MAX_MATS3];
    kb3d_shade_lut luts[ST_MAX_MATS3];
    kb_surface *tex[ST_MAX_MATS3] = { NULL };
    for (int m = 0; m < p->nmat3; m++) st_mat3_engine(p, m, &mats[m], &luts[m], &tex[m]);
    kb3d_material none = kb3d_material_ramp(1, 4);
    chunks_for(a, w);
    st_w3cache *cc = a->w3c;
    kb_mat4 I = kb_m4_identity();
    /* the game leaves out what is behind its camera or past the fog's end (world3d.lua, seen()); Game view does too */
    float far = w->fog_far > w->fog_near ? (float)w->fog_far : 1e9f;
#define SEEN(X, Z, R) (editing || (((X) - c.eye.x) * fx + ((Z) - c.eye.z) * fz >= -(R) && \
                                   ((X) - c.eye.x) * ((X) - c.eye.x) + ((Z) - c.eye.z) * ((Z) - c.eye.z) < (far + (R)) * (far + (R))))
    for (int m = 0; cc && m < p->nmat3; m++)
        for (int k = 0; k < CHUNKS; k++) {
            float ccx = (float)(k % (ST_W3_SIDE / ST_W3_CHUNK) * ST_W3_CHUNK + 8), ccz = (float)(k / (ST_W3_SIDE / ST_W3_CHUNK) * ST_W3_CHUNK + 8);
            if (!SEEN(ccx, ccz, 12.0f)) continue;
            if (cc->chunk[m][k]) kb3d_draw(cc->chunk[m][k], &I, &mats[m]);
            if (cc->ground[m][k]) kb3d_draw(cc->ground[m][k], &I, &mats[m]);
        }
    for (int i = 0; i < w->nthing; i++) {
        const st_thing *t = &w->thing[i];
        if (t->role == ST_ROLE_TRIGGER) continue;
        float ts = (float)(t->size > 0 ? t->size : 100) / 100.0f;
        if (!SEEN((float)t->x / 10, (float)t->z / 10, ts + 1)) continue;
        const kb3d_mesh *mesh = thing_mesh(a, t->shape, t->model);
        if (!mesh) continue;
        kb_mat4 M = st_thing_matrix(t);
        kb3d_draw(mesh, &M, t->mat >= 0 && t->mat < p->nmat3 ? &mats[t->mat] : p->nmat3 ? &mats[0] : &none);
    }
#undef SEEN
    bool show_player = editing || w->camera != ST_CAM_FIRST;
    const kb3d_mesh *pm = thing_mesh(a, w->player_shape, w->player_model);
    if (show_player && pm) {
        st_thing pt = { .x = w->spawn_x, .y = w->spawn_y, .z = w->spawn_z, .turn = w->spawn_turn, .size = w->player_size };
        kb_mat4 M = st_thing_matrix(&pt);
        int pmat = w->player_mat >= 0 && w->player_mat < p->nmat3 ? w->player_mat : (p->nmat3 >= 6 ? 5 : 0);
        kb3d_draw(pm, &M, p->nmat3 ? &mats[pmat] : &none);
    }
    a->w3_tris = (int)kb3d_get_stats()->tris_drawn;
    for (int m = 0; m < p->nmat3; m++) kb_surface_destroy(tex[m]);
    if (editing) {
        kb_color ink = ink_of(w);
        float ly = (float)a->w3_layer;
        for (int x = 0; x <= w->w; x++)   /* the grid of the layer, a cell at a time */
            for (int z = 0; z < w->d; z++) line3(kb_v3((float)x, ly, (float)z), kb_v3((float)x, ly, (float)z + 1), ink, true);
        for (int z = 0; z <= w->d; z++)
            for (int x = 0; x < w->w; x++) line3(kb_v3((float)x, ly, (float)z), kb_v3((float)x + 1, ly, (float)z), ink, true);
        for (int i = 0; i < w->nthing; i++) {
            kb_vec3 lo, hi;
            thing_box(&w->thing[i], &lo, &hi);
            if (w->thing[i].role == ST_ROLE_TRIGGER) box3(lo, hi, ink, true);
            if (i == a->w3_sel) box3(lo, hi, ink, false);
        }
        /* the start: an arrow on the ground the way the player faces */
        float st = (float)w->spawn_turn * 3.14159265f / 180.0f, bx = (float)w->spawn_x / 10, by = (float)w->spawn_y / 10 + 0.02f, bz = (float)w->spawn_z / 10;
        kb_vec3 tip = kb_v3(bx + sinf(st) * 0.8f, by, bz + cosf(st) * 0.8f);
        line3(kb_v3(bx, by, bz), tip, ink, false);
        line3(tip, kb_v3(bx + sinf(st + 2.6f) * 0.35f + sinf(st) * 0.8f, by, bz + cosf(st + 2.6f) * 0.35f + cosf(st) * 0.8f), ink, false);
        line3(tip, kb_v3(bx + sinf(st - 2.6f) * 0.35f + sinf(st) * 0.8f, by, bz + cosf(st - 2.6f) * 0.35f + cosf(st) * 0.8f), ink, false);
        if (hv && hv->on) {
            if (a->w3_tool == ST_W3_SHAPE || (hv->ground && a->w3_tool != ST_W3_BUILD && a->w3_tool != ST_W3_PUT && a->w3_tool != ST_W3_START &&
                                              a->w3_tool != ST_W3_CHOOSE)) {
                /* the brush: a ring lying on the ground; Remove and Paint: the cell */
                bool brush = a->w3_tool == ST_W3_SHAPE;
                float R = 0.25f + 0.5f * (float)a->w3_brush;
                kb_vec3 last = hv->at;
                for (int i = 0; i <= (brush ? 24 : 4); i++) {
                    float x, z;
                    if (brush) { x = hv->at.x + R * cosf((float)i * 0.2617994f); z = hv->at.z + R * sinf((float)i * 0.2617994f); }
                    else { x = (float)hv->cell[0] + (i == 1 || i == 2 ? 0.999f : 0); z = (float)hv->cell[2] + (i == 2 || i == 3 ? 0.999f : 0); }
                    float g = st_world_ground_at(w, x, z);
                    kb_vec3 q = kb_v3(x, (g >= 0 ? g : hv->at.y) + 0.03f, z);
                    if (i) line3(last, q, ink, false);
                    last = q;
                }
            } else if (a->w3_tool == ST_W3_BUILD && !hv->plane) {
                int nx = hv->cell[0] + hv->normal[0], ny = hv->cell[1] + hv->normal[1], nz = hv->cell[2] + hv->normal[2];
                box3(kb_v3((float)nx, (float)ny, (float)nz), kb_v3((float)nx + 1, (float)ny + 1, (float)nz + 1), ink, false);
            } else if (a->w3_tool == ST_W3_PUT || a->w3_tool == ST_W3_START || a->w3_tool == ST_W3_CHOOSE) {
                kb_vec3 q = hv->at;
                line3(kb_v3(q.x - 0.3f, q.y + 0.02f, q.z), kb_v3(q.x + 0.3f, q.y + 0.02f, q.z), ink, false);
                line3(kb_v3(q.x, q.y + 0.02f, q.z - 0.3f), kb_v3(q.x, q.y + 0.02f, q.z + 0.3f), ink, false);
            } else {
                int x = hv->cell[0], y = hv->cell[1], z = hv->cell[2];
                box3(kb_v3((float)x - 0.01f, (float)y - 0.01f, (float)z - 0.01f), kb_v3((float)x + 1.01f, (float)y + 1.01f, (float)z + 1.01f), ink, false);
            }
        }
    }
    kb3d_reset();
    kb_draw_state_pop();
}

/* ------------------------------------------------------------------ what the mouse points at */
/* the cell a ray meets (a block, or the layer's grid), and the point on top of it things are put on */
static hover pick(const st_app *a, const st_world *w, kb_vec3 o, kb_vec3 d) {
    hover h = { 0 };
    float t = 0;
    int cell[3], normal[3];
    float plane_t = -1;
    if (fabsf(d.y) > 1e-6f) {
        plane_t = ((float)a->w3_layer - o.y) / d.y;
        if (plane_t < 0) plane_t = -1;
        else {
            kb_vec3 q = kb_v3_add(o, kb_v3_scale(d, plane_t));
            if (q.x < 0 || q.z < 0 || q.x >= w->w || q.z >= w->d) plane_t = -1;
        }
    }
    bool hit = st_world_ray(w, o, d, 500, cell, normal, &t);
    /* the shaped ground: what is met first of it and the blocks; the grid only counts for building in the open */
    float gt = 0;
    if (w->gh && a->w3_tool != ST_W3_BUILD) {
        if (hit || st_world_ground_ray(w, o, d, 200, &gt)) plane_t = -1;
    }
    if (st_world_ground_ray(w, o, d, 200, &gt) && (!hit || gt < t) && (plane_t < 0 || gt <= plane_t + 0.02f)) {
        kb_vec3 q = kb_v3_add(o, kb_v3_scale(d, gt));
        h.on = h.ground = true;
        h.cell[0] = (int)floorf(q.x);
        h.cell[2] = (int)floorf(q.z);
        float mid = st_world_ground_at(w, (float)h.cell[0] + 0.5f, (float)h.cell[2] + 0.5f);
        h.cell[1] = (int)floorf(mid + 0.001f) - 1;   /* building goes on top: in the cell the ground's middle is in */
        h.normal[1] = 1;
        h.at = kb_v3(q.x, st_world_ground_at(w, q.x, q.z), q.z);
        return h;
    }
    if (hit && (plane_t < 0 || t <= plane_t + 1e-4f)) {
        h.on = true;
        memcpy(h.cell, cell, sizeof cell);
        memcpy(h.normal, normal, sizeof normal);
        kb_vec3 q = kb_v3_add(o, kb_v3_scale(d, t));
        if (normal[1] == 1) h.at = kb_v3(q.x, (float)cell[1] + 1, q.z);   /* on its top */
        else {   /* on a side: the top of the cell in front of it, stood on what is below */
            int fx = cell[0] + normal[0], fz = cell[2] + normal[2];
            float under = (float)st_world_floor_at(w, fx, fz, cell[1] + normal[1]), g = st_world_ground_at(w, (float)fx + 0.5f, (float)fz + 0.5f);
            h.at = kb_v3((float)fx + 0.5f, g > under ? g : under, (float)fz + 0.5f);
        }
        return h;
    }
    if (plane_t >= 0) {
        kb_vec3 q = kb_v3_add(o, kb_v3_scale(d, plane_t));
        h.on = true;
        h.plane = true;
        h.cell[0] = (int)floorf(q.x);
        h.cell[1] = a->w3_layer;
        h.cell[2] = (int)floorf(q.z);
        h.at = kb_v3(q.x, (float)a->w3_layer, q.z);
    }
    return h;
}

/* the thing a ray meets first (-1 none) */
static int pick_thing(const st_world *w, kb_vec3 o, kb_vec3 d) {
    int best = -1;
    float best_t = 1e30f;
    for (int i = 0; i < w->nthing; i++) {
        kb_vec3 lo, hi;
        thing_box(&w->thing[i], &lo, &hi);
        float t0 = 0, t1 = 1e30f, ov[3] = { o.x, o.y, o.z }, dv[3] = { d.x, d.y, d.z }, l[3] = { lo.x, lo.y, lo.z }, h[3] = { hi.x, hi.y, hi.z };
        bool ok = true;
        for (int k = 0; k < 3 && ok; k++) {
            if (fabsf(dv[k]) < 1e-9f) { ok = ov[k] >= l[k] && ov[k] <= h[k]; continue; }
            float ta = (l[k] - ov[k]) / dv[k], tb = (h[k] - ov[k]) / dv[k];
            if (ta > tb) { float s = ta; ta = tb; tb = s; }
            if (ta > t0) t0 = ta;
            if (tb < t1) t1 = tb;
            ok = t0 <= t1;
        }
        if (ok && t0 < best_t) { best_t = t0; best = i; }
    }
    return best;
}

/* a point snapped to the middle of its cell, in tenths (on shaped ground: the ground's height there) */
static void snap(const st_world *w, const hover *h, int *x, int *y, int *z) {
    kb_vec3 q = h->at;
    if (h->ground) q.y = st_world_ground_at(w, floorf(q.x) + 0.5f, floorf(q.z) + 0.5f);
    *x = (int)floorf(q.x) * 10 + 5;
    *z = (int)floorf(q.z) * 10 + 5;
    *y = (int)lroundf(q.y * 10);
}

/* ------------------------------------------------------------------ the 3D view */
static void view(st_app *a, mu_Rect area) {
    mu_Context *ctx = &a->ui->mu;
    st_map *m = &a->proj.map[a->sel_map];
    st_world *w = m->w3;
    mu_Rect r = st_fit(area, 240, 240);
    mu_Id id = mu_get_id(ctx, "3D view", 7);
    mu_update_control(ctx, id, r, MU_OPT_HOLDFOCUS);
    st_ui_register(a->ui, "3D view", r);
    bool over = mu_mouse_over(ctx, r);
    if (!a->w3_game_view) {
        if (over && (ctx->scroll_delta.x || ctx->scroll_delta.y)) {   /* the wheel: nearer / farther; sideways: turn */
            a->w3_dist = clampf(a->w3_dist * powf(1.0015f, (float)ctx->scroll_delta.y), 2, 150);
            a->w3_yaw += (float)ctx->scroll_delta.x * 0.005f;
            ctx->scroll_delta = mu_vec2(0, 0);
            ctx->scroll_target = NULL;
        }
        if (ctx->focus == id && (ctx->mouse_down & MU_MOUSE_RIGHT)) {   /* right-drag turns the camera round */
            a->w3_yaw -= (float)ctx->mouse_delta.x * 0.01f;
            a->w3_pitch = clampf(a->w3_pitch + (float)ctx->mouse_delta.y * 0.01f, 0.05f, 1.55f);
        }
        if (ctx->focus == id && (ctx->mouse_down & MU_MOUSE_MIDDLE)) {   /* middle-drag slides it */
            float k = a->w3_dist / (float)(r.w > 0 ? r.w : 1);
            a->w3_tx -= ((float)ctx->mouse_delta.x * cosf(a->w3_yaw) + (float)ctx->mouse_delta.y * sinf(a->w3_yaw)) * k;
            a->w3_tz -= (-(float)ctx->mouse_delta.x * sinf(a->w3_yaw) + (float)ctx->mouse_delta.y * cosf(a->w3_yaw)) * k;
        }
    }
    cam c = a->w3_game_view ? game_camera(w) : editor_camera(a);
    hover hv = { 0 };
    kb_vec3 dir = kb_v3(0, 0, 1);
    if (over && r.w > 0 && !a->w3_game_view) {
        float sx = (float)(ctx->mouse_pos.x - r.x) * 240.0f / (float)r.w, sy = (float)(ctx->mouse_pos.y - r.y) * 240.0f / (float)r.h;
        dir = ray_dir(c, sx, sy);
        hv = pick(a, w, c.eye, dir);
    }
    /* shaping the ground: a stroke on the press, then more every few frames while it is held */
    if (!a->w3_game_view && a->w3_tool == ST_W3_SHAPE && ctx->focus == id && (ctx->mouse_down & MU_MOUSE_LEFT) && w->gh && hv.on) {
        bool first = ctx->mouse_pressed == MU_MOUSE_LEFT;
        if (first) {
            st_app_change(a);
            a->edit_focus = ctx->focus;   /* the whole stroke is one undo step */
            a->w3_held = 0;
            float g = st_world_ground_at(w, hv.at.x, hv.at.z);
            a->w3_level = g >= 0 ? (int)lroundf(g * 10) : a->w3_layer * 10;
        } else a->w3_held++;
        if (a->w3_held % 6 == 0) {
            if (!first) st_app_change_grouped(a);
            st_world_shape(a->proj.map[a->sel_map].w3, a->w3_ground, hv.at.x, hv.at.z, a->w3_brush,
                           a->w3_ground == ST_GROUND_LEVEL ? a->w3_level : a->w3_step);
        }
        w = a->proj.map[a->sel_map].w3;
    }
    /* the tools */
    if (!a->w3_game_view && ctx->focus == id && ctx->mouse_pressed == MU_MOUSE_LEFT) {
        switch (a->w3_tool) {
        case ST_W3_BUILD:
            if (a->proj.nmat3 == 0) { st_app_message(a, true, "Make a material first: + Material on the left"); break; }
            if (hv.on) {
                int x = hv.cell[0], y = hv.cell[1], z = hv.cell[2];
                if (!hv.plane) { x += hv.normal[0]; y += hv.normal[1]; z += hv.normal[2]; }
                if (x < 0 || y < 0 || z < 0 || x >= w->w || y >= w->h || z >= w->d) {
                    st_app_message(a, true, "That is outside the map (World: its size is %d × %d × %d)", w->w, w->d, w->h);
                } else if (!st_world_get(w, x, y, z)) {
                    st_app_change(a);
                    st_world_set(a->proj.map[a->sel_map].w3, x, y, z, (uint8_t)(a->w3_mat + 1));
                }
            }
            break;
        case ST_W3_SHAPE:
            if (!w->gh) st_app_message(a, true, "Press Make shaped ground on the right first");
            break;
        case ST_W3_REMOVE:
            if (hv.ground) {
                st_app_change(a);
                w = a->proj.map[a->sel_map].w3;
                w->gm[hv.cell[2] * w->w + hv.cell[0]] = 0;
                break;
            }
            if (hv.on && !hv.plane) { st_app_change(a); st_world_set(a->proj.map[a->sel_map].w3, hv.cell[0], hv.cell[1], hv.cell[2], 0); }
            break;
        case ST_W3_PAINT:
            if (w->gh && a->proj.nmat3 > 0 && (hv.ground || (hv.on && hv.plane))) {   /* the ground, or a hole seen through the grid */
                if (st_world_ground_cell(w, hv.cell[0], hv.cell[2]) != a->w3_mat + 1) {
                    st_app_change(a);
                    w = a->proj.map[a->sel_map].w3;
                    w->gm[hv.cell[2] * w->w + hv.cell[0]] = (uint8_t)(a->w3_mat + 1);
                }
                break;
            }
            if (hv.on && !hv.plane && st_world_get(w, hv.cell[0], hv.cell[1], hv.cell[2]) != a->w3_mat + 1 && a->proj.nmat3 > 0) {
                st_app_change(a);
                st_world_set(a->proj.map[a->sel_map].w3, hv.cell[0], hv.cell[1], hv.cell[2], (uint8_t)(a->w3_mat + 1));
            }
            break;
        case ST_W3_PUT:
            if (hv.on) {
                if (a->w3_shape < 0 && (a->w3_model < 0 || a->w3_model >= a->proj.nmodel)) { st_app_message(a, true, "Choose a shape or a model first"); break; }
                int x, y, z;
                snap(w, &hv, &x, &y, &z);
                st_app_change(a);
                st_world *ww = a->proj.map[a->sel_map].w3;
                int i = st_world_add_thing(ww, a->w3_shape, a->w3_shape < 0 ? a->w3_model : -1, x, y, z);
                if (i < 0) { st_app_message(a, true, "A 3D map holds up to %d things", ST_MAX_THINGS); break; }
                st_thing *t = &ww->thing[i];
                t->role = a->w3_role;
                t->solid = a->w3_role == ST_ROLE_SCENERY;
                t->spin = a->w3_role == ST_ROLE_PICKUP;
                if (a->w3_role == ST_ROLE_PICKUP) t->size = 60;
                if (a->w3_role == ST_ROLE_PICKUP && a->proj.nmat3 >= 5) t->mat = 4;   /* gold */
                if (a->w3_role == ST_ROLE_GOAL && a->proj.nmat3 >= 4) t->mat = 3;     /* light */
                if (a->w3_role == ST_ROLE_SIGN) snprintf(t->text, sizeof t->text, "Hello!");
                a->w3_sel = i;
            }
            break;
        case ST_W3_CHOOSE:
            a->w3_sel = pick_thing(w, c.eye, dir);
            a->w3_moving = a->w3_sel >= 0;
            if (a->w3_sel >= 0) a->w3_panel = PANEL_THING;
            break;
        case ST_W3_START:
            if (hv.on) {
                int x, y, z;
                snap(w, &hv, &x, &y, &z);
                st_app_change(a);
                st_world *ww = a->proj.map[a->sel_map].w3;
                ww->spawn_x = x; ww->spawn_y = y; ww->spawn_z = z;
            }
            break;
        default: break;
        }
        w = a->proj.map[a->sel_map].w3;
    }
    /* dragging the chosen thing: it follows the mouse over the blocks (snapped to cells) */
    if (a->w3_moving && !(ctx->mouse_down & MU_MOUSE_LEFT)) a->w3_moving = false;
    if (a->w3_moving && a->w3_sel >= 0 && a->w3_sel < w->nthing && ctx->focus == id && hv.on && (ctx->mouse_delta.x || ctx->mouse_delta.y)) {
        /* (the thing itself is not in the way: the ray goes to what is under it) */
        int x, y, z;
        snap(w, &hv, &x, &y, &z);
        st_thing *t = &w->thing[a->w3_sel];
        if (x != t->x || y != t->y || z != t->z) {
            st_app_change_grouped(a);
            t = &a->proj.map[a->sel_map].w3->thing[a->w3_sel];
            t->x = x; t->y = y; t->z = z;
        }
    }
    w = a->proj.map[a->sel_map].w3;
    render(a, w, c, !a->w3_game_view, &hv);
    st_image(a->ui, r, PIX, 240, 240, st_pal_colours(a, m->pal), false);
}

/* ------------------------------------------------------------------ the right-hand column */
static void mat_menu(st_app *a, const char *label, const char *popup, int *mat, bool allow_first, int width) {
    mu_Context *ctx = &a->ui->mu;
    char t[120];
    snprintf(t, sizeof t, "%s: %s##%s", label, *mat >= 0 && *mat < a->proj.nmat3 ? a->proj.mat3[*mat].name : allow_first ? "(the first)" : "(none)", popup);
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    if (st_menu(a, t, popup)) {
        for (int k = allow_first ? -1 : 0; k < a->proj.nmat3; k++) {
            snprintf(t, sizeof t, "%s##%s%d", k < 0 ? "(the first)" : a->proj.mat3[k].name, popup, k);
            if (st_menu_item(a, t, *mat == k, width) && *mat != k) { st_app_change(a); *mat = k; }
        }
        mu_end_popup(ctx);
    }
}

/* shape or model: shape -1 means the model */
static void look_menu(st_app *a, const char *label, const char *popup, int *shape, int *model, int width) {
    mu_Context *ctx = &a->ui->mu;
    char t[120];
    snprintf(t, sizeof t, "%s: %s##%s", label, *shape >= 0 && *shape < ST_SHAPE_COUNT ? st_shape_names[*shape] :
             *model >= 0 && *model < a->proj.nmodel ? a->proj.model[*model].name : "?", popup);
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    if (st_menu(a, t, popup)) {
        for (int k = 0; k < ST_SHAPE_COUNT; k++) {
            snprintf(t, sizeof t, "%s##%ss%d", st_shape_names[k], popup, k);
            if (st_menu_item(a, t, *shape == k, width) && *shape != k) { st_app_change(a); *shape = k; *model = -1; }
        }
        for (int k = 0; k < a->proj.nmodel; k++) {
            snprintf(t, sizeof t, "Model: %s##%sm%d", a->proj.model[k].name, popup, k);
            if (st_menu_item(a, t, *shape < 0 && *model == k, width) && !(*shape < 0 && *model == k)) { st_app_change(a); *shape = -1; *model = k; }
        }
        mu_end_popup(ctx);
    }
}

static void num_row(st_app *a, const char *label, const char *key, int *v, int lo, int hi, const char *after) {
    mu_Context *ctx = &a->ui->mu;
    mu_layout_row(ctx, 3, (int[]){ px(a, 92), px(a, 60), -1 }, 0);
    mu_label(ctx, label);
    st_number_field(a, key, v, lo, hi);
    mu_label(ctx, after);
}

static void toggle(st_app *a, const char *on_label, const char *off_label, bool *v) {
    mu_layout_row(&a->ui->mu, 1, (int[]){ -1 }, 0);
    if (st_button_on(a->ui, *v ? on_label : off_label, *v)) { st_app_change(a); *v = !*v; }
}

static void build_panel(st_app *a, int inner) {
    mu_Context *ctx = &a->ui->mu;
    st_world *w = a->proj.map[a->sel_map].w3;
    char t[160];
    int half = (inner - ctx->style->spacing) / 2;
    for (int k = 0; k < ST_W3_TOOL_COUNT; k += 2) {
        mu_layout_row(ctx, 2, (int[]){ half, -1 }, 0);
        for (int j = k; j < k + 2 && j < ST_W3_TOOL_COUNT; j++)
            if (st_button_on(a->ui, TOOL_NAMES[j], a->w3_tool == j)) { a->w3_tool = j; a->w3_moving = false; }
    }
    st_paragraph(a, TOOL_HELP[a->w3_tool]);
    mu_layout_row(ctx, 4, (int[]){ px(a, 92), px(a, 34), px(a, 34), -1 }, 0);
    snprintf(t, sizeof t, "Layer %d", a->w3_layer);
    mu_label(ctx, t);
    if (st_button(a->ui, "-##w3layer") && a->w3_layer > 0) a->w3_layer--;
    if (st_button(a->ui, "+##w3layer") && a->w3_layer < w->h - 1) a->w3_layer++;
    st_note(a, "the grid's height");
    if (a->w3_tool == ST_W3_SHAPE) {
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        if (!w->gh) {
            st_paragraph(a, "Shaped ground has hills and slopes instead of square blocks. It takes the place of the bottom layer of "
                            "blocks, keeping their materials; the blocks above stay.");
            mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
            if (st_button(a->ui, "Make shaped ground")) {
                st_app_change(a);
                if (!st_world_make_ground(a->proj.map[a->sel_map].w3)) st_app_message(a, true, "Not enough memory");
            }
            return;
        }
        for (int k = 0; k < ST_GROUND_MODES; k += 2) {
            mu_layout_row(ctx, 2, (int[]){ half, -1 }, 0);
            for (int j = k; j < k + 2; j++)
                if (st_button_on(a->ui, GROUND_NAMES[j], a->w3_ground == j)) a->w3_ground = j;
        }
        mu_layout_row(ctx, 4, (int[]){ px(a, 92), px(a, 34), px(a, 34), -1 }, 0);
        snprintf(t, sizeof t, "Brush %d", a->w3_brush);
        mu_label(ctx, t);
        if (st_button(a->ui, "-##w3brush") && a->w3_brush > 1) a->w3_brush--;
        if (st_button(a->ui, "+##w3brush") && a->w3_brush < 12) a->w3_brush++;
        st_note(a, "blocks across");
        if (a->w3_ground == ST_GROUND_RAISE || a->w3_ground == ST_GROUND_LOWER) {
            mu_layout_row(ctx, 4, (int[]){ px(a, 92), px(a, 34), px(a, 34), -1 }, 0);
            snprintf(t, sizeof t, "Strength %d", a->w3_step);
            mu_label(ctx, t);
            if (st_button(a->ui, "-##w3step") && a->w3_step > 1) a->w3_step--;
            if (st_button(a->ui, "+##w3step") && a->w3_step < 10) a->w3_step++;
            st_note(a, "tenths of a block");
        }
        st_paragraph(a, a->w3_ground == ST_GROUND_LEVEL ? "Level: the ground becomes as high as where you press."
                        : a->w3_ground == ST_GROUND_SMOOTH ? "Smooth: evens out bumps."
                        : "The player walks up slopes that are not too steep (up to 1.5 blocks up for each block along).");
        st_paragraph(a, "Paint gives the ground another material; Remove makes a hole in it.");
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        if (st_button(a->ui, "Back to flat blocks")) {
            st_app_change(a);
            st_world_remove_ground(a->proj.map[a->sel_map].w3);
        }
        return;
    }
    if (a->w3_tool == ST_W3_PUT) {
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        mu_label(ctx, "Put:");
        for (int k = 0; k < ST_SHAPE_COUNT; k += 2) {
            mu_layout_row(ctx, 2, (int[]){ half, -1 }, 0);
            for (int j = k; j < k + 2 && j < ST_SHAPE_COUNT; j++) {
                snprintf(t, sizeof t, "%s##w3put", st_shape_names[j]);
                if (st_button_on(a->ui, t, a->w3_shape == j)) { a->w3_shape = j; a->w3_model = -1; }
            }
        }
        for (int k = 0; k < a->proj.nmodel; k++) {
            snprintf(t, sizeof t, "Model: %s##w3putm%d", a->proj.model[k].name, k);
            mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
            if (st_button_on(a->ui, t, a->w3_shape < 0 && a->w3_model == k)) { a->w3_shape = -1; a->w3_model = k; }
        }
        snprintf(t, sizeof t, "As: %s##w3role", st_role_names[a->w3_role]);
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        if (st_menu(a, t, "w3 role")) {
            for (int k = 0; k < ST_ROLE_COUNT; k++) {
                snprintf(t, sizeof t, "%s##w3rolei%d", st_role_names[k], k);
                if (st_menu_item(a, t, a->w3_role == k, px(a, 260))) a->w3_role = k;
            }
            mu_end_popup(ctx);
        }
        return;
    }
    mu_layout_row(ctx, 2, (int[]){ inner - px(a, 110) - ctx->style->spacing, -1 }, 0);
    mu_label(ctx, "Build with:");
    if (st_button(a->ui, "Edit materials")) { a->sel_mat3 = a->w3_mat; st_app_show(a, ST_VIEW_MAT3); return; }
    const uint32_t *pal = st_pal_colours(a, a->proj.map[a->sel_map].pal);
    int sw = px(a, 22);
    for (int k = 0; k < a->proj.nmat3; k++) {
        const st_mat3 *mt = &a->proj.mat3[k];
        mu_layout_row(ctx, 3, (int[]){ sw, sw, -1 }, sw);
        mu_Rect r1 = mu_layout_next(ctx), r2 = mu_layout_next(ctx);
        st_swatch(a->ui, r1, pal[mt->kind == ST_MAT_COLOUR ? mt->hi : mt->lo], false);
        st_swatch(a->ui, r2, pal[mt->hi], false);
        snprintf(t, sizeof t, "%s##w3mat%d", mt->name, k);
        if (st_button_on(a->ui, t, a->w3_mat == k)) {
            a->w3_mat = k;
            if (a->w3_tool != ST_W3_BUILD && a->w3_tool != ST_W3_PAINT) a->w3_tool = ST_W3_BUILD;
        }
    }
    if (!a->proj.nmat3) st_paragraph(a, "No materials yet: + Material on the left.");
    snprintf(t, sizeof t, "%d blocks, %d things. The game draws about %d triangles in this view.", st_world_count(w), w->nthing, a->w3_tris);
    st_paragraph(a, t);
}

/* true when it went to the thing's events */
static bool thing_panel(st_app *a, int inner) {
    mu_Context *ctx = &a->ui->mu;
    st_world *w = a->proj.map[a->sel_map].w3;
    char t[160];
    if (a->w3_sel < 0 || a->w3_sel >= w->nthing) {
        st_paragraph(a, "No thing chosen. Use Choose and click a thing in the picture, or Put things to put one down.");
        return false;
    }
    int i = a->w3_sel;
    st_thing *th = &w->thing[i];
    snprintf(t, sizeof t, "Thing %d of %d", i + 1, w->nthing);
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    mu_label(ctx, t);
    st_text_field(a, "Thing name", th->name, sizeof th->name);
    look_menu(a, "Looks like", "thing look", &th->shape, &th->model, px(a, 220));
    th = &w->thing[i];
    mat_menu(a, "Material", "thing mat", &th->mat, true, px(a, 220));
    th = &w->thing[i];
    snprintf(t, sizeof t, "Role: %s##thingrole", st_role_names[th->role]);
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    if (st_menu(a, t, "thing role")) {
        for (int k = 0; k < ST_ROLE_COUNT; k++) {
            snprintf(t, sizeof t, "%s##throle%d", st_role_names[k], k);
            if (st_menu_item(a, t, th->role == k, px(a, 260)) && th->role != k) {
                st_app_change(a);
                w->thing[i].role = k;
                w->thing[i].solid = k == ST_ROLE_SCENERY;
            }
        }
        mu_end_popup(ctx);
    }
    th = &w->thing[i];
    if (th->role == ST_ROLE_PICKUP) num_row(a, "Worth", "thing value", &th->value, -100000, 100000, "added to the score");
    if (th->role == ST_ROLE_SIGN) st_text_field(a, "Sign words", th->text, sizeof th->text);
    if (th->role == ST_ROLE_SCENERY) toggle(a, "Solid: the player can't go through##thing", "Not solid: the player goes through##thing", &th->solid);
    if (th->role == ST_ROLE_TRIGGER) st_paragraph(a, "Invisible in the game. The map's events \"When the player gets to a place\" run when the player walks into it.");
    th = &w->thing[i];
    num_row(a, "Across (x)", "thing x", &th->x, 0, w->w * 10, "tenths of a block");
    num_row(a, "Up (y)", "thing y", &th->y, 0, w->h * 10, "");
    num_row(a, "Deep (z)", "thing z", &th->z, 0, w->d * 10, "");
    num_row(a, "Turned", "thing turn", &th->turn, -360, 360, "degrees");
    num_row(a, "Size", "thing size", &th->size, 10, 1000, "percent");
    toggle(a, "Spins: yes##thing", "Spins: no##thing", &th->spin);
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    snprintf(t, sizeof t, "Events for this thing (%d)", st_project_count_events(&a->proj, ST_OWN_THING, ST_THING_OWNER(a->sel_map, i)));
    if (st_button(a->ui, t)) { st_app_events(a, ST_OWN_THING, ST_THING_OWNER(a->sel_map, i)); return true; }
    mu_layout_row(ctx, 2, (int[]){ (inner - ctx->style->spacing) / 2, -1 }, 0);
    if (st_button(a->ui, "Copy##thing")) {
        st_app_change(a);
        st_thing copy = w->thing[i];
        int k = st_world_add_thing(w, copy.shape, copy.model, copy.x + 10 <= w->w * 10 ? copy.x + 10 : copy.x - 10, copy.y, copy.z);
        if (k >= 0) {
            int nx = w->thing[k].x;
            w->thing[k] = copy;
            w->thing[k].x = nx;
            for (int e = 0, n = a->proj.nev; e < n; e++) {   /* its events are copied too */
                if (a->proj.ev[e].owner_kind != ST_OWN_THING || a->proj.ev[e].owner != ST_THING_OWNER(a->sel_map, i)) continue;
                int ne = st_project_add_event(&a->proj, ST_OWN_THING, ST_THING_OWNER(a->sel_map, k), a->proj.ev[e].trigger);
                if (ne < 0) { st_app_message(a, true, "A project can have up to %d events", ST_MAX_EVENTS); break; }
                a->proj.ev[ne] = a->proj.ev[e];
                a->proj.ev[ne].owner = ST_THING_OWNER(a->sel_map, k);
            }
            a->w3_sel = k;
        } else st_app_message(a, true, "A 3D map holds up to %d things", ST_MAX_THINGS);
    }
    if (st_button(a->ui, "Delete##thing")) {
        st_app_change(a);
        st_project_delete_thing(&a->proj, a->sel_map, i);
        a->w3_sel = -1;
    }
    return false;
}

static void world_panel(st_app *a, int inner) {
    mu_Context *ctx = &a->ui->mu;
    st_world *w = a->proj.map[a->sel_map].w3;
    const uint32_t *pal = st_pal_colours(a, a->proj.map[a->sel_map].pal);
    char t[160];
    /* size */
    static int new_high;
    if (a->size_for != -(a->sel_map + 1)) { a->new_w = w->w; a->new_h = w->d; new_high = w->h; a->size_for = -(a->sel_map + 1); }
    int nw = px(a, 44);
    mu_layout_row(ctx, 5, (int[]){ px(a, 40), nw, nw, nw, -1 }, 0);
    mu_label(ctx, "Size");
    st_int_box(a, "3D map W", &a->new_w, 1, ST_W3_SIDE);
    st_int_box(a, "3D map D", &a->new_h, 1, ST_W3_SIDE);
    st_int_box(a, "3D map H", &new_high, 1, ST_W3_HIGH);
    if (st_button(a->ui, "Resize##w3") && (a->new_w != w->w || a->new_h != w->d || new_high != w->h)) {
        st_app_change(a);
        st_map *m = &a->proj.map[a->sel_map];
        bool ok = st_world_resize(m->w3, a->new_w, a->new_h, new_high) && st_map_resize(m, a->new_w, a->new_h);
        if (!ok) st_app_message(a, true, "Not enough memory to resize the map");
        a->size_for = 0;
        w = m->w3;
    }
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    st_note(a, "Across, deep and high, in blocks (64, 64, 16 at most).");
    /* sky */
    snprintf(t, sizeof t, "Sky: %s##w3sky", st_sky_names[w->sky]);
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    if (st_menu(a, t, "w3 sky")) {
        for (int k = 0; k < ST_SKY_COUNT; k++) {
            snprintf(t, sizeof t, "%s##w3skyi%d", st_sky_names[k], k);
            if (st_menu_item(a, t, w->sky == k, px(a, 220)) && w->sky != k) { st_app_change(a); w->sky = k; }
        }
        mu_end_popup(ctx);
    }
    st_slot_row(a, "Sky top", &w->sky_top, pal, "Sky top %d");
    st_slot_row(a, w->sky == ST_SKY_STARS ? "Stars" : "Horizon", &w->sky_low, pal, "Sky low %d");
    {
        int g = w->ground < 0 ? w->sky_low : w->ground;
        st_slot_row(a, "Ground", &g, pal, "Sky ground %d");
        if (g != (w->ground < 0 ? w->sky_low : w->ground)) w->ground = g;   /* (st_slot_row made the undo step) */
    }
    toggle(a, w->sky == ST_SKY_STARS ? "Moon: yes##w3" : "Sun: yes##w3", w->sky == ST_SKY_STARS ? "Moon: no##w3" : "Sun: no##w3", &w->sun);
    static const char *const CLOUDS[4] = { "none", "a few", "some", "many" };
    snprintf(t, sizeof t, "Clouds: %s##w3clouds", CLOUDS[w->clouds & 3]);
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    if (st_menu(a, t, "w3 clouds")) {
        for (int k = 0; k < 4; k++) {
            snprintf(t, sizeof t, "%s##w3cloudi%d", CLOUDS[k], k);
            if (st_menu_item(a, t, w->clouds == k, px(a, 220)) && w->clouds != k) { st_app_change(a); w->clouds = k; }
        }
        mu_end_popup(ctx);
    }
    if (w->clouds) {
        st_slot_row(a, "Clouds", &w->cloud, pal, "Cloud colour %d");
        num_row(a, "They drift", "w3 cloud speed", &w->cloud_speed, -500, 500, "pixels in ten seconds");
    }
    /* light and fog */
    num_row(a, "Light from", "w3 light turn", &w->light_turn, -360, 360, "degrees round");
    num_row(a, "Light height", "w3 light up", &w->light_up, 0, 90, "degrees up");
    num_row(a, "Shadow light", "w3 ambient", &w->ambient, 0, 100, "percent");
    num_row(a, "Fog from", "w3 fog near", &w->fog_near, 0, 500, "blocks away");
    num_row(a, "Fog to", "w3 fog far", &w->fog_far, 0, 500, w->fog_far > w->fog_near ? "blocks (darkest)" : "(no fog)");
    /* the camera */
    snprintf(t, sizeof t, "Camera: %s##w3cam", st_cam_names[w->camera]);
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    if (st_menu(a, t, "w3 camera")) {
        for (int k = 0; k < ST_CAM_COUNT; k++) {
            snprintf(t, sizeof t, "%s##w3cami%d", st_cam_names[k], k);
            if (st_menu_item(a, t, w->camera == k, px(a, 300)) && w->camera != k) { st_app_change(a); w->camera = k; }
        }
        mu_end_popup(ctx);
    }
    if (w->camera == ST_CAM_FOLLOW || w->camera == ST_CAM_ORBIT) {
        num_row(a, "Behind", "w3 cam dist", &w->cam_dist, 5, 500, "tenths of a block");
        num_row(a, "Above", "w3 cam height", &w->cam_height, -100, 500, "tenths of a block");
    }
    if (w->camera == ST_CAM_FIXED) {
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        if (st_button(a->ui, "Put the camera where the view is##w3")) {
            cam c = editor_camera(a);
            st_app_change(a);
            w->cam_x = (int)lroundf(c.eye.x * 10);
            w->cam_y = (int)lroundf(c.eye.y * 10);
            w->cam_z = (int)lroundf(c.eye.z * 10);
        }
    }
    num_row(a, "Field of view", "w3 cam fov", &w->cam_fov, 20, 120, "degrees");
    st_paragraph(a, w->drive ? "In the game: Left and Right steer, A (or Up) is the gas, B (or Down) brakes and backs up, L or R held in a "
                               "bend drifts: a long drift ends in a burst of speed. The camera stays behind the car."
                    : w->camera == ST_CAM_FOLLOW || w->camera == ST_CAM_FIRST ? "In the game: Left and Right turn, Up and Down walk, A jumps."
                    : w->camera == ST_CAM_ORBIT ? "In the game: the arrows walk, A jumps; hold B and press Left or Right to turn the camera."
                    : "In the game: the arrows walk (Up goes away from the camera), A jumps.");
    /* the player */
    look_menu(a, "Player", "w3 player look", &w->player_shape, &w->player_model, px(a, 220));
    w = a->proj.map[a->sel_map].w3;
    mat_menu(a, "Its material", "w3 player mat", &w->player_mat, true, px(a, 220));
    w = a->proj.map[a->sel_map].w3;
    num_row(a, "Its size", "w3 player size", &w->player_size, 20, 400, "percent of a block");
    toggle(a, "The player: drives##w3", "The player: walks##w3", &w->drive);
    num_row(a, w->drive ? "Top speed" : "Speed", "w3 speed", &w->speed, 1, 400, "tenths of a block a second");
    if (w->drive) {
        num_row(a, "Picks up", "w3 accel", &w->accel, 1, 1000, "tenths a second, each second");
        mat_menu(a, "The road", "w3 road", &w->road_mat, true, px(a, 220));
        w = a->proj.map[a->sel_map].w3;
        st_paragraph(a, w->road_mat < 0 ? "Every material is as fast. Choose one and the others slow the car down."
                                        : "This material is the road; off it the car does less than half its speed.");
    } else {
        num_row(a, "Jump", "w3 jump", &w->jump, 0, 100, "tenths of a block high");
    }
    num_row(a, "Gravity", "w3 gravity", &w->gravity, 10, 2000, "");
    num_row(a, "Faces", "w3 spawn turn", &w->spawn_turn, -360, 360, "degrees at the start");
    (void)inner;
}

void st_world_editor(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_map *m = &a->proj.map[a->sel_map];
    st_world *w = m->w3;
    if (a->w3_view_map != a->sel_map + 1) {
        centre_camera(a, w);
        a->w3_view_map = a->sel_map + 1;
        a->w3_sel = -1;
        if (a->w3_layer >= w->h) a->w3_layer = w->h - 1;
    }
    char title[160];
    snprintf(title, sizeof title, "%s  (3D: %d × %d blocks, %d high)", m->name, w->w, w->d, w->h);
    st_heading(a->ui, title);
    int bw = px(a, 64);
    mu_layout_row(ctx, 8, (int[]){ px(a, 110), bw, bw, bw, bw, bw, bw, -1 }, 0);
    if (st_button_on(a->ui, a->w3_game_view ? "Game view: on" : "Game view: off", a->w3_game_view)) a->w3_game_view = !a->w3_game_view;
    if (st_button(a->ui, "Turn <##w3")) a->w3_yaw -= 0.3927f;
    if (st_button(a->ui, "Turn >##w3")) a->w3_yaw += 0.3927f;
    if (st_button(a->ui, "Higher##w3")) a->w3_pitch = clampf(a->w3_pitch + 0.15f, 0.05f, 1.55f);
    if (st_button(a->ui, "Lower##w3")) a->w3_pitch = clampf(a->w3_pitch - 0.15f, 0.05f, 1.55f);
    if (st_button(a->ui, "Nearer##w3")) a->w3_dist = clampf(a->w3_dist * 0.8f, 2, 150);
    if (st_button(a->ui, "Farther##w3")) a->w3_dist = clampf(a->w3_dist * 1.25f, 2, 150);
    if (st_button(a->ui, "Whole map##w3")) centre_camera(a, w);
    int right = px(a, 300);
    int view_h = st_space_left(a, 0);
    if (view_h < px(a, 300)) view_h = px(a, 300);
    mu_layout_row(ctx, 2, (int[]){ -right - ctx->style->spacing, -1 }, view_h);
    mu_Rect area = mu_layout_next(ctx);
    view(a, area);
    mu_layout_begin_column(ctx);
    int inner = right - 2 * ctx->style->padding, q = (inner - 3 * ctx->style->spacing) / 4;
    mu_layout_row(ctx, 4, (int[]){ q, q, q, -1 }, 0);
    for (int k = 0; k < PANEL_COUNT; k++)
        if (st_button_on(a->ui, PANEL_NAMES[k], a->w3_panel == k)) a->w3_panel = k;
    switch (a->w3_panel) {
    case PANEL_THING:
        if (thing_panel(a, inner)) { mu_layout_end_column(ctx); return; }
        break;
    case PANEL_WORLD: world_panel(a, inner); break;
    case PANEL_MAP:
        if (st_map_settings(a, inner)) { mu_layout_end_column(ctx); return; }
        break;
    default: build_panel(a, inner); break;
    }
    mu_layout_end_column(ctx);
}

void st_world_new_map(st_app *a) {
    int w = a->new_map_w > 0 && a->new_map_w <= ST_W3_SIDE ? a->new_map_w : 16, d = a->new_map_h > 0 && a->new_map_h <= ST_W3_SIDE ? a->new_map_h : 16;
    char nm[ST_NAME_MAX];
    snprintf(nm, sizeof nm, "3D map %d", a->proj.nmap + 1);
    st_app_change(a);
    int i = st_project_add_map3d(&a->proj, nm, w, d, 8);
    if (i < 0) { st_app_message(a, true, "A project can have up to %d maps", ST_MAX_MAPS); return; }
    a->sel_map = i;
    a->w3_view_map = 0;
    a->w3_panel = PANEL_BUILD;
    a->w3_tool = ST_W3_BUILD;
    a->w3_layer = 1;
    st_app_show(a, ST_VIEW_MAP);
}

/* ------------------------------------------------------------------ previews of a material or a model */
static void draw_preview(st_app *a, const kb3d_mesh *mesh, int mat, float dist_scale) {
    const st_project *p = &a->proj;
    static kb_surface s;
    kb_surface_wrap(&s, PREVIEW, 240, 240, 240);
    kb_draw_state_push();
    kb_draw_state_reset();
    kb_target(&s);
    int bg = 0;   /* a background none of the material's colours is */
    if (mat >= 0) {
        const st_mat3 *mm = &p->mat3[mat];
        for (int k = 0; k < 5; k++)
            if (k != mm->lo && k != mm->hi && k != (mm->lo + mm->hi + 1) / 2) { bg = k; break; }
    }
    kb_cls((kb_color)bg);
    kb3d_reset();
    cam c = { kb_v3(0, 0.9f + 0.6f * dist_scale, 2.2f * dist_scale), kb_v3(0, 0.45f * dist_scale, 0), 50 };
    begin_camera(c, NULL, false);
    kb3d_light(kb_v3_norm(kb_v3(0.6f, 0.8f, 0.5f)), 0.3f, 0.7f);
    kb3d_material mt;
    kb3d_shade_lut lut;
    kb_surface *tex = NULL;
    if (mat >= 0) st_mat3_engine(p, mat, &mt, &lut, &tex);
    else mt = kb3d_material_ramp(1, 4);
    kb_mat4 R = kb_m4_rotate_y(a->w3_spin);
    if (mesh) kb3d_draw(mesh, &R, &mt);
    kb_surface_destroy(tex);
    kb3d_reset();
    kb_draw_state_pop();
}

static int preview_palette(const st_app *a) {
    for (int i = 0; i < a->proj.nmap; i++)
        if (a->proj.map[i].w3) return a->proj.map[i].pal;
    return 0;
}

void st_mat3_page(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_project *p = &a->proj;
    if (a->sel_mat3 < 0 || a->sel_mat3 >= p->nmat3) return;
    int i = a->sel_mat3;
    st_mat3 *m = &p->mat3[i];
    char t[200];
    snprintf(t, sizeof t, "3D material: %s", m->name);
    st_heading(a->ui, t);
    st_text_field(a, "Material name", m->name, sizeof m->name);
    a->w3_spin += 0.02f;
    int pv = px(a, 240);
    mu_layout_row(ctx, 2, (int[]){ pv + 2 * ctx->style->padding, -1 }, 0);
    mu_layout_begin_column(ctx);
    static int shown = ST_SHAPE_BALL;
    const kb3d_mesh *mesh = shape_mesh(a, shown);
    draw_preview(a, mesh, i, 1);
    mu_layout_row(ctx, 1, (int[]){ pv }, pv);
    mu_Rect r = mu_layout_next(ctx);
    st_image(a->ui, r, PREVIEW, 240, 240, st_pal_colours(a, preview_palette(a)), false);
    st_ui_register(a->ui, "Material preview", r);
    int third = (pv - 2 * ctx->style->spacing) / 3;
    mu_layout_row(ctx, 3, (int[]){ third, third, -1 }, 0);
    if (st_button_on(a->ui, "Ball##mat3pv", shown == ST_SHAPE_BALL)) shown = ST_SHAPE_BALL;
    if (st_button_on(a->ui, "Block##mat3pv", shown == ST_SHAPE_BLOCK)) shown = ST_SHAPE_BLOCK;
    if (st_button_on(a->ui, "Teapot##mat3pv", shown == ST_SHAPE_TEAPOT)) shown = ST_SHAPE_TEAPOT;
    mu_layout_end_column(ctx);
    mu_layout_begin_column(ctx);
    const uint32_t *pal = st_pal_colours(a, preview_palette(a));
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    mu_label(ctx, "It is");
    for (int k = 0; k < ST_MAT_KIND_COUNT; k++) {
        snprintf(t, sizeof t, "%s##mat3k%d", st_mat_kind_names[k], k);
        mu_layout_row(ctx, 1, (int[]){ px(a, 260) }, 0);
        if (st_button_on(a->ui, t, m->kind == k) && m->kind != k) {
            st_app_change(a);
            st_mat3_defaults(&p->mat3[i], k);
        }
    }
    m = &p->mat3[i];
    switch (m->kind) {
    case ST_MAT_COLOUR:
        st_slot_row(a, "Colour", &m->hi, pal, "Material colour %d");
        st_paragraph(a, "The same colour everywhere: light and fog do not change it (fog: at the far end only).");
        break;
    case ST_MAT_TEXTURE: {
        snprintf(t, sizeof t, "Sprite: %s##mat3spr", m->sprite >= 0 && m->sprite < p->nspr ? p->spr[m->sprite].name : "(none)");
        mu_layout_row(ctx, 1, (int[]){ px(a, 260) }, 0);
        if (st_menu(a, t, "mat3 sprite")) {
            for (int k = 0; k < p->nspr; k++) {
                snprintf(t, sizeof t, "%s##mat3spri%d", p->spr[k].name, k);
                if (st_menu_item(a, t, m->sprite == k, px(a, 220)) && m->sprite != k) { st_app_change(a); p->mat3[i].sprite = k; }
            }
            if (!p->nspr) { mu_layout_row(ctx, 1, (int[]){ px(a, 220) }, 0); mu_label(ctx, "No sprites yet (Art tab)"); }
            mu_end_popup(ctx);
        }
        m = &p->mat3[i];
        num_row(a, "Shadow takes", "mat3 steps", &m->steps, 0, 8, "colours off the picture's");
        st_slot_row(a, "Never below", &m->floor, pal, "Material floor %d");
        st_paragraph(a, "The sprite's first frame is drawn on every face, darker where the light does not reach.");
        break;
    }
    default:
        st_slot_row(a, m->kind == ST_MAT_GLOW ? "Dimmest" : "In shadow", &m->lo, pal, "Material lo %d");
        st_slot_row(a, m->kind == ST_MAT_GLOW ? "Brightest" : "In light", &m->hi, pal, "Material hi %d");
        st_paragraph(a, m->kind == ST_MAT_GLOW ? "A glow is never darker than its dimmest colour, even in shadow."
                        : m->kind == ST_MAT_TOON ? "Hard bands: shadow, the colour between, light (a cartoon look)."
                        : "Shaded from the first colour in shadow to the second in full light.");
        break;
    }
    m = &p->mat3[i];
    toggle(a, "Faces: flat (a cut-gem look)##mat3", "Faces: smooth##mat3", &m->flat);
    if (m->kind != ST_MAT_TOON) toggle(a, "Between colours: dithered##mat3", "Between colours: hard bands##mat3", &m->dither);
    toggle(a, "Light: ignored##mat3", "Light: shades it##mat3", &m->unlit);
    toggle(a, "Back faces: drawn##mat3", "Back faces: hidden##mat3", &m->two_sided);
    int used = 0;
    for (int k = 0; k < p->nmap; k++) {
        const st_world *w = p->map[k].w3;
        if (!w) continue;
        size_t all = (size_t)w->w * (size_t)w->d * (size_t)w->h;
        for (size_t c = 0; c < all; c++) used += w->block[c] == i + 1;
    }
    snprintf(t, sizeof t, "%d blocks are made of it.", used);
    st_paragraph(a, t);
    mu_layout_row(ctx, 1, (int[]){ px(a, 200) }, 0);
    if (st_button(a->ui, "Delete material")) {
        st_app_change(a);
        st_project_delete_mat3(p, i);
        if (a->sel_mat3 >= p->nmat3) a->sel_mat3 = p->nmat3 - 1;
        if (a->sel_mat3 < 0) a->sel_mat3 = 0;
    }
    mu_layout_end_column(ctx);
}

static void import_model(st_app *a) {
    const char *src = a->model_path;
    if (!src[0]) { st_app_message(a, true, "Type the path of an OBJ file first"); return; }
    FILE *f = fopen(src, "rb");
    if (!f) { st_app_message(a, true, "Cannot open %s", src); return; }
    char *text = malloc(ST_MODEL_MAX + 1);
    size_t n = text ? fread(text, 1, ST_MODEL_MAX + 1, f) : 0;
    fclose(f);
    if (!text) { st_app_message(a, true, "Out of memory"); return; }
    if (n > ST_MODEL_MAX) { free(text); st_app_message(a, true, "The file is bigger than %d KB; a model can be up to that", ST_MODEL_MAX / 1024); return; }
    const char *base = strrchr(src, '/');
    base = base ? base + 1 : src;
    char nm[48];
    snprintf(nm, sizeof nm, "%.40s", base);
    char *dot = strrchr(nm, '.');
    if (dot && dot != nm) *dot = 0;
    char err[300];
    int i = st_project_add_model(&a->proj, nm, text, n, err, sizeof err);   /* once to see that it can be read: a refused */
    if (i >= 0) {                                                           /* file changes nothing, not even Undo */
        st_project_delete_model(&a->proj, i);
        st_app_change(a);
        i = st_project_add_model(&a->proj, nm, text, n, err, sizeof err);
    }
    free(text);
    if (i < 0) { st_app_message(a, true, "%s", err); return; }
    a->sel_model = i;
    st_app_message(a, false, "Imported \"%s\": %d triangles", a->proj.model[i].name, a->proj.model[i].ntris);
}

void st_model_page(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_project *p = &a->proj;
    char t[200];
    if (a->sel_model >= 0 && a->sel_model < p->nmodel) {
        int i = a->sel_model;
        st_model *m = &p->model[i];
        snprintf(t, sizeof t, "3D model: %s  (%d triangles)", m->name, m->ntris);
        st_heading(a->ui, t);
        st_text_field(a, "Model name", m->name, sizeof m->name);
        a->w3_spin += 0.02f;
        int pv = px(a, 240);
        mu_layout_row(ctx, 2, (int[]){ pv + 2 * ctx->style->padding, -1 }, 0);
        mu_layout_begin_column(ctx);
        const kb3d_mesh *mesh = model_mesh(a, i);
        kb_vec3 lo = kb_v3(0, 0, 0), hi = kb_v3(1, 1, 1);
        if (mesh) kb3d_mesh_bounds(mesh, &lo, &hi);
        float ext = fmaxf(hi.x - lo.x, fmaxf(hi.y - lo.y, hi.z - lo.z));
        draw_preview(a, mesh, p->nmat3 >= 6 ? 5 : p->nmat3 ? 0 : -1, ext > 0.1f ? ext : 1);
        mu_layout_row(ctx, 1, (int[]){ pv }, pv);
        mu_Rect r = mu_layout_next(ctx);
        st_image(a->ui, r, PREVIEW, 240, 240, st_pal_colours(a, preview_palette(a)), false);
        st_ui_register(a->ui, "Model preview", r);
        mu_layout_end_column(ctx);
        mu_layout_begin_column(ctx);
        m = &p->model[i];
        toggle(a, "Made with z up (turned to y up)##model", "Made with y up##model", &m->z_up);
        toggle(a, "Stands where it was made##model", "Stands on its base, centred##model", &m->as_made);
        num_row(a, "Size", "model size", &m->size, 1, 1000, "tenths of a block (its longest side)");
        st_paragraph(a, "Blender and most tools export OBJ with y up. Things made from it can be made bigger or "
                        "smaller each (their Size); this is the size they start from.");
        if (!mesh) st_paragraph(a, "This model cannot be read any more.");
        int used = 0;
        for (int k = 0; k < p->nmap; k++) {
            const st_world *w = p->map[k].w3;
            for (int j = 0; w && j < w->nthing; j++) used += w->thing[j].shape < 0 && w->thing[j].model == i;
        }
        snprintf(t, sizeof t, "%d things are made from it.", used);
        st_paragraph(a, t);
        mu_layout_row(ctx, 1, (int[]){ px(a, 200) }, 0);
        if (st_button(a->ui, "Delete model")) {
            st_app_change(a);
            st_project_delete_model(p, i);
            a->sel_model = p->nmodel ? (i < p->nmodel ? i : p->nmodel - 1) : -1;
        }
        mu_layout_end_column(ctx);
        return;
    }
    st_heading(a->ui, "Import a 3D model");
    st_paragraph(a, "An OBJ file (from Blender, MagicaVoxel and most 3D tools; up to 1 MB, 65,535 corners). Its shape "
                    "is kept; its colours are the material you give each thing made from it.");
    st_paragraph(a, "Drop the file on this window, or paste its full path here (for example /Users/you/Models/tree.obj). Then press Import.");
    mu_layout_row(ctx, 2, (int[]){ st_label_w(a), -1 }, 0);
    mu_label(ctx, "File");
    mu_Id id = mu_get_id(ctx, "Model file", 10);
    mu_Rect r = mu_layout_next(ctx);
    mu_textbox_raw(ctx, a->model_path, (int)sizeof a->model_path, id, r, MU_OPT_SELECTALL);
    st_ui_register(a->ui, "Model file", r);
    mu_layout_row(ctx, 1, (int[]){ px(a, 160) }, 0);
    if (st_button(a->ui, "Import##model")) import_model(a);
}

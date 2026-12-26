/* Shared helpers for the built-in games. */
#include "game_util.h"
#include "os.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint32_t gu_rand(gu_rng *r) { if (!r->s) r->s = 0x9E3779B9u; r->s ^= r->s << 13; r->s ^= r->s >> 17; r->s ^= r->s << 5; return r->s; }
int gu_range(gu_rng *r, int lo, int hi) { return hi <= lo ? lo : lo + (int)(gu_rand(r) % (uint32_t)(hi - lo + 1)); }
float gu_frand(gu_rng *r) { return (float)(gu_rand(r) & 0xFFFFFF) / 16777216.0f; }

static kb_surface *g_prev_target;
kb_surface *gu_canvas_begin(int w, int h) {
    kb_surface *s = kb_surface_create(w, h);
    if (!s) return NULL;
    g_prev_target = kb_get_target();
    kb_draw_state_push();
    kb_draw_state_reset();
    kb_target(s);
    return s;
}
void gu_canvas_end(void) { kb_draw_state_pop(); }

kb_surface *gu_tex_bricks(int w, int h, kb_color brick, kb_color mortar, kb_color light, uint32_t seed) {
    kb_surface *s = gu_canvas_begin(w, h);
    if (!s) return NULL;
    gu_rng r = { seed };
    kb_cls(mortar);
    int bh = h / 4, bw = w / 2;
    for (int row = 0; row < 4; row++)
        for (int col = -1; col < 3; col++) {
            int x = col * bw + ((row & 1) ? bw / 2 : 0), y = row * bh;
            kb_rectfill(x + 1, y + 1, bw - 2, bh - 2, brick);
            kb_hline(x + 1, x + bw - 3, y + 1, light);
            for (int k = 0; k < 3; k++) {   /* two statements: argument evaluation order differs between compilers */
                int px = x + gu_range(&r, 2, bw - 3), py = y + gu_range(&r, 2, bh - 3);
                kb_pset(px, py, mortar);
            }
        }
    gu_canvas_end();
    return s;
}

kb_surface *gu_tex_noise(int w, int h, kb_color lo, kb_color hi, uint32_t seed) {
    kb_surface *s = kb_surface_create(w, h);
    if (!s) return NULL;
    gu_rng r = { seed };
    for (int i = 0; i < w * h; i++) s->pixels[i] = (gu_rand(&r) % 5 == 0) ? lo : hi;
    return s;
}

kb_surface *gu_tex_tiles(int w, int h, kb_color tile, kb_color edge, kb_color light) {
    kb_surface *s = gu_canvas_begin(w, h);
    if (!s) return NULL;
    kb_cls(tile);
    kb_rect(0, 0, w, h, edge);
    kb_hline(1, w - 2, 1, light);
    kb_vline(1, 1, h - 2, light);
    kb_line(w / 4, h / 2, w / 2, h / 4, edge);
    gu_canvas_end();
    return s;
}

kb_surface *gu_tex_panel(int w, int h, kb_color base, kb_color rivet, kb_color seam) {
    kb_surface *s = gu_canvas_begin(w, h);
    if (!s) return NULL;
    kb_cls(base);
    kb_rect(0, 0, w, h, seam);
    kb_hline(0, w - 1, h / 2, seam);
    for (int i = 0; i < 4; i++) { kb_pset(3 + (i & 1) * (w - 7), 3 + (i >> 1) * (h / 2), rivet); kb_pset(3 + (i & 1) * (w - 7), h / 2 + 3 + (i >> 1) * (h / 2 - 6), rivet); }
    kb_fillp(kb_dither_pattern(4), base);
    kb_rectfill(4, h / 2 + 4, w - 8, h / 2 - 8, seam);
    kb_fillp_reset();
    gu_canvas_end();
    return s;
}

kb_surface *gu_tex_door(int w, int h, kb_color wood, kb_color band, kb_color dark) {
    kb_surface *s = gu_canvas_begin(w, h);
    if (!s) return NULL;
    kb_cls(wood);
    for (int x = w / 5; x < w; x += w / 5) kb_vline(x, 0, h - 1, dark);
    kb_rectfill(0, h / 5, w, 3, band);
    kb_rectfill(0, h * 4 / 5, w, 3, band);
    kb_circfill(w * 3 / 4, h / 2, 2, band);
    kb_rect(0, 0, w, h, dark);
    gu_canvas_end();
    return s;
}

/* ---------------------------------------------------------- grid geometry */
/* a, b: bottom edge; c above b, d above a. Winding is fixed so the face is front-facing along n. */
static void quad(kb3d_mesh *m, int *nv, int *nt, kb_vec3 a, kb_vec3 b, kb_vec3 c, kb_vec3 d, kb_vec3 n) {
    float u0 = 0.0f, u1 = 1.0f;
    if (kb_v3_dot(kb_v3_cross(kb_v3_sub(b, a), kb_v3_sub(c, a)), n) < 0) {
        kb_vec3 t = a; a = b; b = t;
        t = c; c = d; d = t;
        u0 = 1.0f; u1 = 0.0f;
    }
    int base = *nv;
    m->v[base + 0] = (kb3d_vertex){ a, n, u0, 1.0f };
    m->v[base + 1] = (kb3d_vertex){ b, n, u1, 1.0f };
    m->v[base + 2] = (kb3d_vertex){ c, n, u1, 0.0f };
    m->v[base + 3] = (kb3d_vertex){ d, n, u0, 0.0f };
    uint16_t *ix = &m->idx[*nt * 3];
    ix[0] = (uint16_t)base; ix[1] = (uint16_t)(base + 1); ix[2] = (uint16_t)(base + 2);
    ix[3] = (uint16_t)base; ix[4] = (uint16_t)(base + 2); ix[5] = (uint16_t)(base + 3);
    *nv += 4; *nt += 2;
}

kb3d_mesh *gu_grid_walls(const char *map, int w, int h, gu_cell_pred is_wall, gu_cell_pred is_open, float H) {
    int faces = 0;
    static const int DX[4] = { 0, 1, 0, -1 }, DZ[4] = { -1, 0, 1, 0 };
    for (int z = 0; z < h; z++)
        for (int x = 0; x < w; x++) {
            if (!is_wall(map[z * w + x])) continue;
            for (int d = 0; d < 4; d++) {
                int nx = x + DX[d], nz = z + DZ[d];
                if (nx < 0 || nz < 0 || nx >= w || nz >= h) continue;
                if (is_open(map[nz * w + nx])) faces++;
            }
        }
    if (!faces || faces * 4 > 65535) return NULL;
    kb3d_mesh *m = kb3d_mesh_new(faces * 4, faces * 2);
    if (!m) return NULL;
    int nv = 0, nt = 0;
    for (int z = 0; z < h; z++)
        for (int x = 0; x < w; x++) {
            if (!is_wall(map[z * w + x])) continue;
            for (int d = 0; d < 4; d++) {
                int nx = x + DX[d], nz = z + DZ[d];
                if (nx < 0 || nz < 0 || nx >= w || nz >= h || !is_open(map[nz * w + nx])) continue;
                float x0 = (float)x, x1 = (float)x + 1, z0 = (float)z, z1 = (float)z + 1;
                kb_vec3 n = kb_v3((float)DX[d], 0, (float)DZ[d]);
                kb_vec3 a, b;   /* bottom edge of the face, left→right as seen from the open side */
                switch (d) {
                case 0: a = kb_v3(x1, 0, z0); b = kb_v3(x0, 0, z0); break;   /* north face (z0), seen from -z */
                case 1: a = kb_v3(x1, 0, z1); b = kb_v3(x1, 0, z0); break;   /* east face (x1) */
                case 2: a = kb_v3(x0, 0, z1); b = kb_v3(x1, 0, z1); break;   /* south face (z1) */
                default: a = kb_v3(x0, 0, z0); b = kb_v3(x0, 0, z1); break;  /* west face (x0) */
                }
                kb_vec3 c = kb_v3(b.x, H, b.z), dd = kb_v3(a.x, H, a.z);
                quad(m, &nv, &nt, a, b, c, dd, n);
            }
        }
    return m;
}

bool gu_grid_los(const char *map, int w, int h, gu_cell_pred is_wall, float x0, float z0, float x1, float z1) {
    float dx = x1 - x0, dz = z1 - z0;
    float len = sqrtf(dx * dx + dz * dz);
    int steps = (int)(len * 8.0f) + 1;
    for (int i = 1; i < steps; i++) {
        float t = (float)i / (float)steps;
        int cx = (int)floorf(x0 + dx * t), cz = (int)floorf(z0 + dz * t);
        if (cx < 0 || cz < 0 || cx >= w || cz >= h) return false;
        if (is_wall(map[cz * w + cx])) return false;
    }
    return true;
}

/* ------------------------------------------------------------------ music */
void gu_tune_init(gu_tune *t, const float *freqs, int nfreq, kb_wave wave, float dur, float vol, const uint8_t *seq, int len, int frames) {
    memset(t, 0, sizeof *t);
    if (nfreq > 16) nfreq = 16;
    for (int i = 0; i < nfreq; i++) t->notes[i] = kb_sound_tone(wave, freqs[i], dur, vol);
    t->seq = seq; t->len = len; t->frames = frames > 0 ? frames : 8; t->on = true;
}

void gu_tune_tick(gu_tune *t) {
    if (!t->on || !t->seq || t->len <= 0) return;
    if (--t->timer > 0) return;
    t->timer = t->frames;
    uint8_t n = t->seq[t->pos];
    t->pos = (t->pos + 1) % t->len;
    if (n > 0 && n <= 16 && t->notes[n - 1]) kb_audio_play(t->notes[n - 1], KB_BUS_MUSIC, 0.7f, 0.0f, false);
}

void gu_tune_free(gu_tune *t) {
    for (int i = 0; i < 16; i++) { kb_sound_free(t->notes[i]); t->notes[i] = NULL; }
    t->on = false;
}

/* ---------------------------------------------------------------- records */
#define SCORES_FILE "scores.txt"
#define SCORES_MAX 4096

int gu_record_get(const char *key) {
    char p[600];
    size_t len, kl = strlen(key);
    char *t = os_data_file(SCORES_FILE, p, sizeof p) ? os_file_read(p, SCORES_MAX, &len) : NULL;
    if (!t) return 0;
    long v = 0;
    for (const char *s = t; s && *s; s = strchr(s, '\n'), s = s ? s + 1 : NULL)
        if (!strncmp(s, key, kl) && s[kl] == '=') { v = strtol(s + kl + 1, NULL, 10); break; }
    free(t);
    return v < 0 || v > 2000000000L ? 0 : (int)v;
}

void gu_record_set(const char *key, int value) {
    char p[600], out[SCORES_MAX + 128];
    if (!os_data_file(SCORES_FILE, p, sizeof p)) return;
    size_t len, kl = strlen(key);
    int n = snprintf(out, sizeof out, "%s=%d\n", key, value);
    char *t = os_file_read(p, SCORES_MAX, &len);
    for (char *s = t; s && *s;) {   /* keep every other line */
        char *e = strchr(s, '\n');
        size_t l = e ? (size_t)(e - s) : strlen(s);
        if (l > 0 && !(!strncmp(s, key, kl) && s[kl] == '=') && (size_t)n + l + 1 < SCORES_MAX) {
            memcpy(out + n, s, l);
            n += (int)l;
            out[n++] = '\n';
        }
        s = e ? e + 1 : NULL;
    }
    free(t);
    if (!os_file_write(p, out, (size_t)n)) kb_log(KB_LOG_WARN, "could not save %s", p);
}

uint32_t gu_seed(const char *key, uint32_t base) {
    char k[48];
    snprintf(k, sizeof k, "%s.plays", key);
    int n = gu_record_get(k);
    gu_record_set(k, n + 1);
    uint32_t s = base + (uint32_t)n * 0x9E3779B9u;
    return s ? s : base;
}

void gu_hearts(int x, int y, int have, int max, kb_color full, kb_color empty) {
    for (int i = 0; i < max; i++) kb_text("\x7f", x + i * 8, y, i < have ? full : empty);
}

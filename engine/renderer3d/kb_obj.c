/* Kirabako — Wavefront OBJ loading (positions, texture coordinates, normals, polygon faces) and mesh helpers.
 * The text comes from cartridges, so it is untrusted: sizes and counts are capped and every index is checked. */
#include "kirabako/kb_3d.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SETERR(...) do { if (err && errlen) snprintf(err, errlen, __VA_ARGS__); } while (0)

typedef struct { float *d; int n, cap, dim; } farr;

static bool farr_push(farr *a, const float *v) {
    if (a->n == a->cap) {
        int nc = a->cap ? a->cap * 2 : 256;
        if (nc > KB3D_OBJ_MAX_VERTICES) nc = KB3D_OBJ_MAX_VERTICES;
        if (a->n >= nc) return false;
        float *nd = realloc(a->d, (size_t)nc * (size_t)a->dim * sizeof(float));
        if (!nd) return false;
        a->d = nd;
        a->cap = nc;
    }
    memcpy(a->d + (size_t)a->n * (size_t)a->dim, v, (size_t)a->dim * sizeof(float));
    a->n++;
    return true;
}

/* next whitespace-separated token in [p, end) on this line */
static const char *token(const char **pp, const char *end, size_t *len) {
    const char *p = *pp;
    while (p < end && (*p == ' ' || *p == '\t' || *p == '\r')) p++;
    const char *s = p;
    while (p < end && *p != ' ' && *p != '\t' && *p != '\r') p++;
    *pp = p;
    *len = (size_t)(p - s);
    return *len ? s : NULL;
}

static bool parse_float(const char *s, size_t n, float *out) {
    char buf[64];
    if (n == 0 || n >= sizeof buf) return false;
    memcpy(buf, s, n);
    buf[n] = '\0';
    char *e;
    double d = strtod(buf, &e);
    if (*e || !isfinite(d) || d > 1e30 || d < -1e30) return false;
    *out = (float)d;
    return true;
}

/* "v", "v/t", "v//n", "v/t/n" → 1-based or negative indices (0 = absent) */
static bool parse_ref(const char *s, size_t n, long r[3]) {
    r[0] = r[1] = r[2] = 0;
    int k = 0;
    size_t i = 0;
    while (i <= n && k < 3) {
        long v = 0;
        bool neg = false, any = false;
        if (i < n && s[i] == '-') { neg = true; i++; }
        while (i < n && s[i] >= '0' && s[i] <= '9') { v = v * 10 + (s[i] - '0'); if (v > 100000000) return false; any = true; i++; }
        if (any) r[k] = neg ? -v : v;
        else if (neg) return false;
        if (k == 0 && !any) return false;
        if (i < n && s[i] != '/') return false;
        i++;
        k++;
    }
    return i > n;   /* everything consumed: at most three parts */
}

static int resolve(long ref, int count) {
    if (ref > 0) return ref <= count ? (int)ref - 1 : -1;
    if (ref < 0) return -ref <= count ? count + (int)ref : -1;
    return -2;   /* absent */
}

typedef struct { int key[3]; int vert; } slot;

kb3d_mesh *kb3d_mesh_load_obj(const char *text, size_t len, char *err, size_t errlen) {
    if (!text) { SETERR("no model data"); return NULL; }
    if (len > KB3D_OBJ_MAX_BYTES) { SETERR("model larger than %d MB", KB3D_OBJ_MAX_BYTES >> 20); return NULL; }
    farr P = { NULL, 0, 0, 3 }, T = { NULL, 0, 0, 2 }, N = { NULL, 0, 0, 3 };
    kb3d_vertex *verts = NULL;
    uint16_t *idx = NULL;
    slot *tab = NULL;
    int nverts = 0, ntri = 0, cap_tri = 0;
    bool any_normal = true;
    const int TAB = 1 << 17;   /* > 2 × the vertex limit */
    tab = malloc((size_t)TAB * sizeof *tab);
    verts = malloc((size_t)KB3D_OBJ_MAX_VERTICES * sizeof *verts);
    if (!tab || !verts) { SETERR("out of memory"); goto fail; }
    for (int i = 0; i < TAB; i++) tab[i].vert = -1;
    const char *p = text, *end = text + len;
    int line = 0;
    while (p < end) {
        line++;
        const char *le = memchr(p, '\n', (size_t)(end - p));
        if (!le) le = end;
        const char *q = p;
        size_t tl;
        const char *t = token(&q, le, &tl);
        if (t && t[0] != '#') {
            if (tl == 1 && t[0] == 'v') {
                float v[3];
                for (int k = 0; k < 3; k++) {
                    const char *s = token(&q, le, &tl);
                    if (!s || !parse_float(s, tl, &v[k])) { SETERR("line %d: bad vertex", line); goto fail; }
                }
                if (!farr_push(&P, v)) { SETERR("more than %d positions", KB3D_OBJ_MAX_VERTICES); goto fail; }
            } else if (tl == 2 && t[0] == 'v' && t[1] == 't') {
                float v[2] = { 0, 0 };
                const char *s = token(&q, le, &tl);
                if (!s || !parse_float(s, tl, &v[0])) { SETERR("line %d: bad texture coordinate", line); goto fail; }
                s = token(&q, le, &tl);
                if (s && !parse_float(s, tl, &v[1])) { SETERR("line %d: bad texture coordinate", line); goto fail; }
                v[1] = 1.0f - v[1];   /* OBJ's v runs upwards; Kirabako pictures run downwards */
                if (!farr_push(&T, v)) { SETERR("more than %d texture coordinates", KB3D_OBJ_MAX_VERTICES); goto fail; }
            } else if (tl == 2 && t[0] == 'v' && t[1] == 'n') {
                float v[3];
                for (int k = 0; k < 3; k++) {
                    const char *s = token(&q, le, &tl);
                    if (!s || !parse_float(s, tl, &v[k])) { SETERR("line %d: bad normal", line); goto fail; }
                }
                if (!farr_push(&N, v)) { SETERR("more than %d normals", KB3D_OBJ_MAX_VERTICES); goto fail; }
            } else if (tl == 1 && t[0] == 'f') {
                int poly[KB3D_OBJ_MAX_POLY], np = 0;
                const char *s;
                while ((s = token(&q, le, &tl))) {
                    if (np >= KB3D_OBJ_MAX_POLY) { SETERR("line %d: faces may have at most %d corners", line, KB3D_OBJ_MAX_POLY); goto fail; }
                    long r[3];
                    if (!parse_ref(s, tl, r)) { SETERR("line %d: bad face", line); goto fail; }
                    int vi = resolve(r[0], P.n), ti = resolve(r[1], T.n), ni = resolve(r[2], N.n);
                    if (vi < 0 || ti == -1 || ni == -1) { SETERR("line %d: face refers to a missing vertex", line); goto fail; }
                    if (ni == -2) any_normal = false;
                    /* find or add the (position, uv, normal) vertex */
                    unsigned h = ((unsigned)vi * 73856093u) ^ ((unsigned)(ti + 2) * 19349663u) ^ ((unsigned)(ni + 2) * 83492791u);
                    int pos = (int)(h & (unsigned)(TAB - 1)), found = -1;
                    while (tab[pos].vert >= 0) {
                        if (tab[pos].key[0] == vi && tab[pos].key[1] == ti && tab[pos].key[2] == ni) { found = tab[pos].vert; break; }
                        pos = (pos + 1) & (TAB - 1);
                    }
                    if (found < 0) {
                        if (nverts >= KB3D_OBJ_MAX_VERTICES) { SETERR("more than %d distinct vertices", KB3D_OBJ_MAX_VERTICES); goto fail; }
                        kb3d_vertex *v = &verts[nverts];
                        memset(v, 0, sizeof *v);
                        v->p = kb_v3(P.d[vi * 3], P.d[vi * 3 + 1], P.d[vi * 3 + 2]);
                        if (ti >= 0) { v->u = T.d[ti * 2]; v->v = T.d[ti * 2 + 1]; }
                        if (ni >= 0) v->n = kb_v3_norm(kb_v3(N.d[ni * 3], N.d[ni * 3 + 1], N.d[ni * 3 + 2]));
                        tab[pos].key[0] = vi; tab[pos].key[1] = ti; tab[pos].key[2] = ni;
                        tab[pos].vert = found = nverts++;
                    }
                    poly[np++] = found;
                }
                if (np < 3) { SETERR("line %d: a face needs at least 3 corners", line); goto fail; }
                for (int k = 1; k + 1 < np; k++) {
                    if (ntri >= KB3D_OBJ_MAX_TRIANGLES) { SETERR("more than %d triangles", KB3D_OBJ_MAX_TRIANGLES); goto fail; }
                    if (ntri == cap_tri) {
                        int nc = cap_tri ? cap_tri * 2 : 512;
                        if (nc > KB3D_OBJ_MAX_TRIANGLES) nc = KB3D_OBJ_MAX_TRIANGLES;
                        uint16_t *ni2 = realloc(idx, (size_t)nc * 3 * sizeof *idx);
                        if (!ni2) { SETERR("out of memory"); goto fail; }
                        idx = ni2;
                        cap_tri = nc;
                    }
                    idx[ntri * 3] = (uint16_t)poly[0];
                    idx[ntri * 3 + 1] = (uint16_t)poly[k];
                    idx[ntri * 3 + 2] = (uint16_t)poly[k + 1];
                    ntri++;
                }
            }
            /* o, g, s, usemtl, mtllib, l, p and anything else: ignored */
        }
        p = le + 1;
    }
    if (ntri == 0) { SETERR("the model has no faces"); goto fail; }
    kb3d_mesh *m = kb3d_mesh_new(nverts, ntri);
    if (!m) { SETERR("out of memory"); goto fail; }
    memcpy(m->v, verts, (size_t)nverts * sizeof *verts);
    memcpy(m->idx, idx, (size_t)ntri * 3 * sizeof *idx);
    if (!any_normal) kb3d_mesh_compute_normals(m);
    free(P.d); free(T.d); free(N.d); free(verts); free(idx); free(tab);
    return m;
fail:
    free(P.d); free(T.d); free(N.d); free(verts); free(idx); free(tab);
    return NULL;
}

void kb3d_mesh_compute_normals(kb3d_mesh *m) {
    if (!m || !m->v || !m->idx) return;
    for (int i = 0; i < m->nv; i++) m->v[i].n = kb_v3(0, 0, 0);
    for (int t = 0; t < m->ntri; t++) {
        int a = m->idx[t * 3], b = m->idx[t * 3 + 1], c = m->idx[t * 3 + 2];
        if (a >= m->nv || b >= m->nv || c >= m->nv) continue;
        /* area-weighted face normal (counter-clockwise front) */
        kb_vec3 n = kb_v3_cross(kb_v3_sub(m->v[b].p, m->v[a].p), kb_v3_sub(m->v[c].p, m->v[a].p));
        m->v[a].n = kb_v3_add(m->v[a].n, n);
        m->v[b].n = kb_v3_add(m->v[b].n, n);
        m->v[c].n = kb_v3_add(m->v[c].n, n);
    }
    for (int i = 0; i < m->nv; i++) m->v[i].n = kb_v3_norm(m->v[i].n);
}

void kb3d_mesh_bounds(const kb3d_mesh *m, kb_vec3 *mn, kb_vec3 *mx) {
    kb_vec3 a = kb_v3(0, 0, 0), b = kb_v3(0, 0, 0);
    if (m && m->nv > 0) {
        a = b = m->v[0].p;
        for (int i = 1; i < m->nv; i++) {
            kb_vec3 p = m->v[i].p;
            a.x = fminf(a.x, p.x); a.y = fminf(a.y, p.y); a.z = fminf(a.z, p.z);
            b.x = fmaxf(b.x, p.x); b.y = fmaxf(b.y, p.y); b.z = fmaxf(b.z, p.z);
        }
    }
    if (mn) *mn = a;
    if (mx) *mx = b;
}

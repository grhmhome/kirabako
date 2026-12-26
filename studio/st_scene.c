/* Kirabako Studio: cutscenes (see st_project.h) — keys, cues, the sums for where things are, and the names they use.
 * studio/runtime/main.lua ("cutscenes") plays them with the same sums: change both together. */
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "st_project.h"

const char *const st_cue_ids[ST_CUE_COUNT] = { "dialogue", "message", "sound", "music", "wait", "set_var", "shake", "flash", "particles", "lua" };
const char *const st_cue_names[ST_CUE_COUNT] = { "Show dialogue", "Show a message", "Play a sound", "Play music", "Wait for A",
                                                 "Set a variable", "Shake the screen", "Flash the screen", "Show particles", "Run Lua" };

static void copy_name(char *dst, size_t cap, const char *src) { snprintf(dst, cap, "%s", src ? src : ""); }

int st_project_find_scene(const st_project *p, const char *name) {
    for (int i = 0; i < p->nscene; i++)
        if (!strcmp(p->scene[i].name, name)) return i;
    return -1;
}

int st_project_add_scene(st_project *p, const char *name, int map) {
    if (!name || !*name || strlen(name) >= ST_NAME_MAX || p->nscene >= ST_MAX_SCENES || st_project_find_scene(p, name) >= 0) return -1;
    st_scene *n = realloc(p->scene, (size_t)(p->nscene + 1) * sizeof *n);
    if (!n) return -1;
    p->scene = n;
    st_scene *s = &p->scene[p->nscene];
    memset(s, 0, sizeof *s);
    copy_name(s->name, sizeof s->name, name);
    s->map = map < 0 || map >= p->nmap ? (p->nmap ? 0 : -1) : map;
    s->length = 50;
    s->bars = true;
    s->skip = true;
    s->hide_hud = true;
    return p->nscene++;
}

static void action_refs(st_project *p, const char *old, const char *name) {
    for (int k = 0; k < p->nev; k++)
        for (int j = 0; j < p->ev[k].nact; j++) {
            st_action *a = &p->ev[k].act[j];
            if (a->kind == ST_ACT_CUTSCENE && !strcmp(a->ref, old)) copy_name(a->ref, sizeof a->ref, name);
        }
}

void st_project_delete_scene(st_project *p, int i) {
    if (i < 0 || i >= p->nscene) return;
    char old[ST_NAME_MAX];
    copy_name(old, sizeof old, p->scene[i].name);
    memmove(&p->scene[i], &p->scene[i + 1], (size_t)(p->nscene - i - 1) * sizeof p->scene[0]);
    if (--p->nscene == 0) { free(p->scene); p->scene = NULL; }
    action_refs(p, old, "");
}

bool st_project_rename_scene(st_project *p, int i, const char *name) {
    if (i < 0 || i >= p->nscene || !name || !*name || strlen(name) >= ST_NAME_MAX) return false;
    int other = st_project_find_scene(p, name);
    if (other >= 0) return other == i;
    char old[ST_NAME_MAX];
    copy_name(old, sizeof old, p->scene[i].name);
    copy_name(p->scene[i].name, sizeof p->scene[i].name, name);
    action_refs(p, old, name);
    return true;
}

int st_scene_add_key(st_skey *keys, int *n, int t, int x, int y) {
    if (t < 0) t = 0;
    for (int i = 0; i < *n; i++)
        if (keys[i].t == t) { keys[i].x = x; keys[i].y = y; return i; }   /* one key at a time */
    if (*n >= ST_SCENE_KEYS) return -1;
    int at = 0;
    while (at < *n && keys[at].t < t) at++;
    memmove(&keys[at + 1], &keys[at], (size_t)(*n - at) * sizeof keys[0]);
    keys[at] = (st_skey){ t, x, y, false };
    (*n)++;
    return at;
}

void st_scene_delete_key(st_skey *keys, int *n, int i) {
    if (i < 0 || i >= *n) return;
    memmove(&keys[i], &keys[i + 1], (size_t)(*n - i - 1) * sizeof keys[0]);
    (*n)--;
}

int st_scene_add_cue(st_scene *s, int t, int kind) {
    if (s->ncue >= ST_SCENE_CUES || kind < 0 || kind >= ST_CUE_COUNT) return -1;
    if (t < 0) t = 0;
    int at = 0;
    while (at < s->ncue && s->cue[at].t <= t) at++;
    memmove(&s->cue[at + 1], &s->cue[at], (size_t)(s->ncue - at) * sizeof s->cue[0]);
    st_cue *c = &s->cue[at];
    memset(c, 0, sizeof *c);
    c->t = t;
    c->kind = kind;
    switch (kind) {
    case ST_CUE_MESSAGE: copy_name(c->text, sizeof c->text, "..."); c->a = 20; break;
    case ST_CUE_SET_VAR: c->a = 1; break;
    case ST_CUE_SHAKE: c->a = 3; break;
    case ST_CUE_FLASH: c->a = 4; c->b = 2; break;
    case ST_CUE_LUA: copy_name(c->text, sizeof c->text, "-- one line of Lua"); break;
    default: break;
    }
    s->ncue++;
    return at;
}

void st_scene_delete_cue(st_scene *s, int i) {
    if (i < 0 || i >= s->ncue) return;
    memmove(&s->cue[i], &s->cue[i + 1], (size_t)(s->ncue - i - 1) * sizeof s->cue[0]);
    s->ncue--;
}

int st_scene_add_actor(st_scene *s, int obj) {
    if (s->nact >= ST_SCENE_ACTORS) return -1;
    st_sactor *a = &s->act[s->nact];
    memset(a, 0, sizeof *a);
    a->obj = obj;
    return s->nact++;
}

void st_scene_delete_actor(st_scene *s, int i) {
    if (i < 0 || i >= s->nact) return;
    memmove(&s->act[i], &s->act[i + 1], (size_t)(s->nact - i - 1) * sizeof s->act[0]);
    s->nact--;
}

/* a stable insertion sort (keys a few dozen): equal times keep their order */
static void sort_keys(st_skey *k, int n) {
    for (int i = 1; i < n; i++) {
        st_skey v = k[i];
        int j = i - 1;
        while (j >= 0 && k[j].t > v.t) { k[j + 1] = k[j]; j--; }
        k[j + 1] = v;
    }
}

static int dedupe(st_skey *k, int n) {
    int out = 0;
    for (int i = 0; i < n; i++) {
        if (out > 0 && k[out - 1].t == k[i].t) k[out - 1] = k[i];
        else k[out++] = k[i];
    }
    return out;
}

void st_scene_sort(st_scene *s) {
    sort_keys(s->cam, s->ncam);
    s->ncam = dedupe(s->cam, s->ncam);
    for (int a = 0; a < s->nact; a++) {
        sort_keys(s->act[a].key, s->act[a].nkeys);
        s->act[a].nkeys = dedupe(s->act[a].key, s->act[a].nkeys);
    }
    for (int i = 1; i < s->ncue; i++) {
        st_cue v = s->cue[i];
        int j = i - 1;
        while (j >= 0 && s->cue[j].t > v.t) { s->cue[j + 1] = s->cue[j]; j--; }
        s->cue[j + 1] = v;
    }
}

int st_scene_end(const st_scene *s) {
    int e = s->length;
    if (s->ncam && s->cam[s->ncam - 1].t > e) e = s->cam[s->ncam - 1].t;
    for (int a = 0; a < s->nact; a++)
        if (s->act[a].nkeys && s->act[a].key[s->act[a].nkeys - 1].t > e) e = s->act[a].key[s->act[a].nkeys - 1].t;
    for (int i = 0; i < s->ncue; i++)
        if (s->cue[i].t > e) e = s->cue[i].t;
    return e;
}

static bool keys_equal(const st_skey *a, const st_skey *b, int n) {
    for (int i = 0; i < n; i++)
        if (a[i].t != b[i].t || a[i].x != b[i].x || a[i].y != b[i].y || a[i].smooth != b[i].smooth) return false;
    return true;
}

bool st_scene_equal(const st_scene *a, const st_scene *b) {
    if (strcmp(a->name, b->name) || a->map != b->map || a->length != b->length || a->bars != b->bars || a->skip != b->skip ||
        a->hide_hud != b->hide_hud || a->ncam != b->ncam || a->nact != b->nact || a->ncue != b->ncue)
        return false;
    if (!keys_equal(a->cam, b->cam, a->ncam)) return false;
    for (int i = 0; i < a->nact; i++)
        if (a->act[i].obj != b->act[i].obj || a->act[i].nkeys != b->act[i].nkeys || !keys_equal(a->act[i].key, b->act[i].key, a->act[i].nkeys))
            return false;
    for (int i = 0; i < a->ncue; i++) {
        const st_cue *x = &a->cue[i], *y = &b->cue[i];
        if (x->t != y->t || x->kind != y->kind || strcmp(x->ref, y->ref) || strcmp(x->text, y->text) || x->a != y->a || x->b != y->b) return false;
    }
    return true;
}

bool st_scene_pos(const st_skey *keys, int n, double t, double *x, double *y) {
    if (n <= 0) return false;
    if (t <= keys[0].t) { *x = keys[0].x; *y = keys[0].y; return true; }
    if (t >= keys[n - 1].t) { *x = keys[n - 1].x; *y = keys[n - 1].y; return true; }
    int k = 0;
    while (k + 1 < n && keys[k + 1].t <= t) k++;
    const st_skey *a = &keys[k], *b = &keys[k + 1];
    double u = (t - a->t) / (double)(b->t - a->t);
    if (b->smooth) u = u * u * (3 - 2 * u);
    *x = a->x + (b->x - a->x) * u;
    *y = a->y + (b->y - a->y) * u;
    return true;
}

void st_scene_camera(const st_project *p, const st_scene *s, double t, int px, int py, int *cx, int *cy) {
    double x = px, y = py;
    st_scene_pos(s->cam, s->ncam, t, &x, &y);
    int ex = (int)floor(x) - 120, ey = (int)floor(y) - 120;
    int mw = 240, mh = 240;
    if (s->map >= 0 && s->map < p->nmap) {
        const st_map *m = &p->map[s->map];
        int ts = m->tileset >= 0 && m->tileset < p->nts ? p->ts[m->tileset].size : 16;
        mw = m->w * ts;
        mh = m->h * ts;
    }
    *cx = mw <= 240 ? (int)floor((mw - 240) / 2.0) : ex < 0 ? 0 : ex > mw - 240 ? mw - 240 : ex;
    *cy = mh <= 240 ? (int)floor((mh - 240) / 2.0) : ey < 0 ? 0 : ey > mh - 240 ? mh - 240 : ey;
}

/* ------------------------------------------------------------------ names */
void st_scenes_rename(st_project *p, int kind, const char *old, const char *name) {
    for (int i = 0; i < p->nscene; i++)
        for (int c = 0; c < p->scene[i].ncue; c++) {
            st_cue *q = &p->scene[i].cue[c];
            bool match = q->kind == kind || (kind == ST_CUE_SOUND && q->kind == ST_CUE_MUSIC) || (kind == ST_CUE_MUSIC && q->kind == ST_CUE_SOUND);
            if (match && !strcmp(q->ref, old)) copy_name(q->ref, sizeof q->ref, name);
        }
}

void st_scenes_object_deleted(st_project *p, int obj) {
    for (int i = 0; i < p->nscene; i++) {
        st_scene *s = &p->scene[i];
        for (int a = s->nact - 1; a >= 0; a--) {
            if (s->act[a].obj == obj) st_scene_delete_actor(s, a);
            else if (s->act[a].obj > obj) s->act[a].obj--;
        }
    }
}

void st_scenes_map_deleted(st_project *p, int map) {
    for (int i = 0; i < p->nscene; i++) {
        if (p->scene[i].map == map) p->scene[i].map = -1;
        else if (p->scene[i].map > map) p->scene[i].map--;
    }
}

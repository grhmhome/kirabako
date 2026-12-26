/* Helpers for the programs that write the Studio's example projects: pixel art from strings, sprites, tiles,
 * maps from rows of characters, sounds and tunes, title and end screens. Everything goes through the Studio's own
 * project code (st_project.h), so the projects are exactly what the Studio would save. */
#ifndef EX_KIT_H
#define EX_KIT_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "st_project.h"

#define ex_name "kirabako-studio-demos"

static inline void ex_die(const char *what) {
    fprintf(stderr, "%s: %s\n", ex_name, what);
    exit(1);
}

/* pixel art: one string per row, '.' see-through, '0'..'4' the palette slots (dark to light) */
static inline void ex_art(uint8_t *px, int w, int h, const char *const *rows) {
    for (int y = 0; y < h; y++) {
        if ((int)strlen(rows[y]) != w) { fprintf(stderr, "row %d: \"%s\"\n", y, rows[y]); ex_die("art row of the wrong width"); }
        for (int x = 0; x < w; x++) px[y * w + x] = rows[y][x] == '.' ? ST_CLEAR : (uint8_t)(rows[y][x] - '0');
    }
}

static inline void ex_anim(st_sprite *s, const char *name, int first, int count, int fps, bool loop) {
    if (s->nanims >= ST_MAX_ANIMS) ex_die("too many animations");
    st_anim *a = &s->anims[s->nanims++];
    memset(a, 0, sizeof *a);
    snprintf(a->name, sizeof a->name, "%s", name);
    a->first = first;
    a->count = count;
    a->fps = fps;
    a->loop = loop;
}

/* a sprite of `frames` frames drawn one below the other in `rows`; with an animation "still" (frame 0) when it has
 * one frame, or "play" (every frame at `fps`) when it has more */
static inline int ex_sprite(st_project *p, const char *name, int w, int h, int frames, int fps, const char *const *rows) {
    int i = st_project_add_sprite(p, name, w, h);
    if (i < 0) ex_die("cannot add a sprite");
    for (int f = 1; f < frames; f++) st_sprite_add_frame(&p->spr[i], -1);
    for (int f = 0; f < frames; f++) ex_art(st_sprite_frame(&p->spr[i], f), w, h, rows + f * h);
    p->spr[i].nanims = 0;
    if (frames == 1) ex_anim(&p->spr[i], "still", 0, 1, 1, true);
    else ex_anim(&p->spr[i], "play", 0, frames, fps, true);
    return i;
}

/* drawing into a sprite frame from code (for title pictures) */
static inline void ex_pset(uint8_t *px, int w, int h, int x, int y, int c) { if (x >= 0 && y >= 0 && x < w && y < h) px[y * w + x] = (uint8_t)c; }
static inline void ex_rect(uint8_t *px, int w, int h, int x0, int y0, int rw, int rh, int c) {
    for (int y = y0; y < y0 + rh; y++) for (int x = x0; x < x0 + rw; x++) ex_pset(px, w, h, x, y, c);
}
static inline void ex_disc(uint8_t *px, int w, int h, int cx, int cy, int r, int c) {
    for (int y = -r; y <= r; y++) for (int x = -r; x <= r; x++) if (x * x + y * y <= r * r) ex_pset(px, w, h, cx + x, cy + y, c);
}
/* a picture sprite of `frames` frames, each drawn by `draw(px, w, h, frame)` */
static inline int ex_picture(st_project *p, const char *name, int w, int h, int frames, int fps,
                             void (*draw)(uint8_t *px, int w, int h, int frame)) {
    int i = st_project_add_sprite(p, name, w, h);
    if (i < 0) ex_die("cannot add a picture");
    for (int f = 1; f < frames; f++) st_sprite_add_frame(&p->spr[i], -1);
    for (int f = 0; f < frames; f++) {
        uint8_t *px = st_sprite_frame(&p->spr[i], f);
        memset(px, ST_CLEAR, (size_t)w * (size_t)h);
        draw(px, w, h, f);
    }
    p->spr[i].nanims = 0;
    ex_anim(&p->spr[i], frames > 1 ? "play" : "still", 0, frames, fps, true);
    return i;
}

static inline void ex_hitbox(st_sprite *s, int x, int y, int w, int h) { s->hx = x; s->hy = y; s->hw = w; s->hh = h; }

/* one tile of the first tile set: its art, solid or not, and an optional built-in flag. A new tile set already has
 * one (empty) tile, which the first ex_tile of each project uses (call ex_tiles_reset when starting a project). */
static int ex_tiles_used;
static inline void ex_tiles_reset(void) { ex_tiles_used = 0; }
static inline int ex_tile(st_project *p, const char *const *rows, bool solid, const char *flag) {
    st_tileset *t = &p->ts[0];
    int k = ex_tiles_used == 0 ? 0 : st_tileset_add_tile(t, -1);
    if (k < 0) ex_die("tile set full");
    ex_tiles_used++;
    ex_art(st_tile(t, k), t->size, t->size, rows);
    t->solid[k] = solid ? 1 : 0;
    if (flag) t->flags[k] = 1u << st_flag_bit(p, flag);
    return k;
}

/* a map from rows of characters: legend[c] gives the tile for the main layer (solid things), the back layer and
 * an object type; -1 for none. Objects stand on the bottom of their cell, in its middle. */
typedef struct { char c; int main, back, obj; } ex_key;
static inline int ex_map(st_project *p, const char *name, const char *const *rows, int h, const ex_key *keys, int nkeys,
                  int pal, int bg, int fill_back) {
    int w = (int)strlen(rows[0]);
    int m = st_project_add_map(p, name, w, h, 0);
    if (m < 0) ex_die("cannot add a map");
    st_map *mp = &p->map[m];
    mp->pal = pal;
    mp->bg = bg;
    int ts = p->ts[0].size;
    for (int y = 0; y < h; y++) {
        if ((int)strlen(rows[y]) != w) { fprintf(stderr, "%s row %d\n", name, y); ex_die("map rows of different widths"); }
        for (int x = 0; x < w; x++) {
            const ex_key *k = NULL;
            for (int i = 0; i < nkeys; i++) if (keys[i].c == rows[y][x]) k = &keys[i];
            if (!k) { fprintf(stderr, "%s: '%c'\n", name, rows[y][x]); ex_die("unknown map character"); }
            if (fill_back >= 0) st_map_paint(mp, &p->ts[0], 0, x, y, (uint16_t)(fill_back + 1));
            if (k->back >= 0) st_map_paint(mp, &p->ts[0], 0, x, y, (uint16_t)(k->back + 1));
            if (k->main >= 0) st_map_paint(mp, &p->ts[0], 1, x, y, (uint16_t)(k->main + 1));
            if (k->obj >= 0 && st_map_add_instance(mp, k->obj, x * ts + ts / 2, (y + 1) * ts - 1) < 0) ex_die("too many objects");
        }
    }
    return m;
}

static inline int ex_object(st_project *p, const char *name, int behaviour, int sprite, const char *idle, const char *move,
                     const char *script) {
    int i = st_project_add_objtype(p, name, behaviour);
    if (i < 0) ex_die("cannot add an object type");
    st_objtype *o = &p->obj[i];
    o->sprite = sprite;
    snprintf(o->anim_idle, ST_NAME_MAX, "%s", idle ? idle : "");
    snprintf(o->anim_move, ST_NAME_MAX, "%s", move ? move : "");
    snprintf(o->script, ST_NAME_MAX, "%s", script ? script : "");
    return i;
}

static inline void ex_script(st_project *p, const char *name, const char *code) {
    if (st_project_add_script(p, name, code) < 0) ex_die("cannot add a script");
}

/* ------------------------------------------------------------------ sounds */
static inline void ex_effect(st_project *p, const char *name, int wave, int f0, int f1, int attack, int hold, int decay, int duty,
                      int vib_depth, int vib_speed, int arp, int arp_time, int volume) {
    int i = st_project_add_sfx(p, name);
    if (i < 0) ex_die("cannot add a sound effect");
    st_sfx *s = &p->sfx[i];
    s->wave = wave; s->freq = f0; s->freq_end = f1;
    s->attack = attack; s->hold = hold; s->decay = decay; s->duty = duty;
    s->vib_depth = vib_depth; s->vib_speed = vib_speed; s->arp = arp; s->arp_time = arp_time; s->volume = volume;
}

/* a channel of a tune, one word a step: a note (C4, F#5, Bb3), - (the note before goes on) or . (nothing); a note
 * can end in an effect: C5~ (vibrato), C5t (trill), C5/ (slide up), C5\ (slide down), C5b (bend in), C5M / C5m
 * (major / minor chord), C5! (short), C5e (echo) */
static inline void ex_channel(st_tune *t, int ch, const char *steps) {
    int k = 0;
    for (const char *c = steps; *c && k < ST_TUNE_MAX_STEPS;) {
        while (*c == ' ' || *c == '\n' || *c == '|') c++;
        if (!*c) break;
        int v, fx = ST_FX_NONE;
        if (*c == '-') { v = ST_NOTE_HOLD; c++; }
        else if (*c == '.') { v = ST_NOTE_REST; c++; }
        else {
            static const int base[7] = { 9, 11, 0, 2, 4, 5, 7 };   /* A B C D E F G */
            if (*c < 'A' || *c > 'G') { fprintf(stderr, "bad note at \"%.8s\"\n", c); ex_die("bad note"); }
            v = base[*c++ - 'A'];
            if (*c == '#') { v++; c++; }
            else if (*c == 'b') { v--; c++; }
            v += (*c++ - '0' + 1) * 12;
            switch (*c) {
            case '~': fx = ST_FX_VIBRATO; c++; break;
            case 't': fx = ST_FX_TRILL; c++; break;
            case '/': fx = ST_FX_SLIDE_UP; c++; break;
            case '\\': fx = ST_FX_SLIDE_DOWN; c++; break;
            case 'b': fx = ST_FX_BEND; c++; break;
            case 'M': fx = ST_FX_MAJOR; c++; break;
            case 'm': fx = ST_FX_MINOR; c++; break;
            case '!': fx = ST_FX_SHORT; c++; break;
            case 'e': fx = ST_FX_ECHO; c++; break;
            default: break;
            }
        }
        t->fx[ch][k] = (uint8_t)fx;
        t->note[ch][k++] = (uint8_t)v;
    }
    if (k > t->steps) t->steps = k;
}

static inline st_tune *ex_tune(st_project *p, const char *name, int bpm) {
    int i = st_project_add_tune(p, name);
    if (i < 0) ex_die("cannot add a tune");
    st_tune *t = &p->tune[i];
    st_tune_clear(t, -1);
    t->bpm = bpm;
    t->steps = 0;
    return t;
}

/* ------------------------------------------------------------------ screens */
static inline void ex_card(st_card *c, const char *title, const char *line, const char *prompt, int sprite, const char *anim,
                    int scale, int pal, int bg, int ink, bool score, const char *music) {
    c->on = true;
    snprintf(c->title, sizeof c->title, "%s", title);
    snprintf(c->line, sizeof c->line, "%s", line);
    snprintf(c->prompt, sizeof c->prompt, "%s", prompt);
    c->sprite = sprite;
    snprintf(c->anim, sizeof c->anim, "%s", anim ? anim : "");
    c->scale = scale;
    c->size = 2;
    c->pal = pal;
    c->bg = bg;
    c->ink = ink;
    c->score = score;
    snprintf(c->music, ST_NAME_MAX, "%s", music ? music : "");
}

static inline void ex_save(st_project *p, const char *dir) {
    char err[400];
    if (!st_project_save(p, dir, err, sizeof err)) { fprintf(stderr, "%s: %s\n", ex_name, err); exit(1); }
    st_project_free(p);
}
#endif

/* Kirabako Studio: the first-game tutorial (see st_tutorial.h). */
#define _POSIX_C_SOURCE 200809L
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "st_tutorial.h"
#include "kbs_tutorial.h"   /* KBS_TUTORIAL: studio/learn/tutorial.txt, made by CMake */

#define MAX_STEPS 48
#define MAX_CHAPTERS 12
static st_tut_step STEPS[MAX_STEPS];
static st_tut_chapter CHAPTERS[MAX_CHAPTERS];
static int NSTEPS = -1, NCHAPTERS;

static void copy(char *dst, size_t cap, const char *s, size_t n) {
    if (n >= cap) n = cap - 1;
    memcpy(dst, s, n);
    dst[n] = 0;
}

static void parse(void) {
    NSTEPS = NCHAPTERS = 0;
    const char *p = (const char *)KBS_TUTORIAL;
    st_tut_step *cur = NULL;
    st_tut_chapter *ch = NULL;
    bool words = false, para = false;
    while (*p) {
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        const char *line = p;
        p += len + (e ? 1 : 0);
        if (len && line[len - 1] == '\r') len--;
        if (len >= 11 && !strncmp(line, "=== chapter", 11)) {
            if (NCHAPTERS == MAX_CHAPTERS) break;
            ch = &CHAPTERS[NCHAPTERS++];
            memset(ch, 0, sizeof *ch);
            ch->first = NSTEPS;
            cur = NULL;
            words = false;
            continue;
        }
        if (len >= 8 && !strncmp(line, "=== step", 8)) {
            if (NSTEPS == MAX_STEPS || !ch) break;
            cur = &STEPS[NSTEPS++];
            memset(cur, 0, sizeof *cur);
            snprintf(cur->chapter, sizeof cur->chapter, "%s", ch->title);
            ch->count++;
            words = para = false;
            continue;
        }
        if (words && cur) {
            if (!len) { para = true; continue; }
            size_t have = strlen(cur->words);
            if (have) {
                if (have + 1 < sizeof cur->words) { cur->words[have++] = para ? '\n' : ' '; cur->words[have] = 0; }
            }
            para = false;
            copy(cur->words + have, sizeof cur->words - have, line, len);
            continue;
        }
        if (len && line[0] == '#') continue;
        if (cur && len == 6 && !strncmp(line, "words:", 6)) { words = true; continue; }
        const char *colon = memchr(line, ':', len);
        if (!colon) continue;
        size_t kl = (size_t)(colon - line);
        const char *v = colon + 1;
        while (v < line + len && *v == ' ') v++;
        size_t vl = (size_t)(line + len - v);
#define KEY(k) (kl == sizeof k - 1 && !strncmp(line, k, kl))
        if (cur) {
            if (KEY("id")) copy(cur->id, sizeof cur->id, v, vl);
            else if (KEY("title")) copy(cur->title, sizeof cur->title, v, vl);
            else if (KEY("go")) copy(cur->go, sizeof cur->go, v, vl);
            else if (KEY("point")) copy(cur->point, sizeof cur->point, v, vl);
            else if (KEY("minutes")) cur->minutes = atoi(v);
        } else if (ch) {
            if (KEY("title")) copy(ch->title, sizeof ch->title, v, vl);
            else if (KEY("about")) copy(ch->about, sizeof ch->about, v, vl);
        }
#undef KEY
    }
}

int st_tutorial_steps(const st_tut_step **out) {
    if (NSTEPS < 0) parse();
    if (out) *out = STEPS;
    return NSTEPS;
}
int st_tutorial_chapters(const st_tut_chapter **out) {
    if (NSTEPS < 0) parse();
    if (out) *out = CHAPTERS;
    return NCHAPTERS;
}
int st_tutorial_minutes(void) {
    int n = st_tutorial_steps(NULL), m = 0;
    for (int i = 0; i < n; i++) m += STEPS[i].minutes;
    return m;
}

/* ------------------------------------------------------------------ the checks */
static bool drawn(const uint8_t *px, size_t n) {
    for (size_t i = 0; i < n; i++) if (px[i] != ST_CLEAR) return true;
    return false;
}
static int drawn_sprites(const st_project *p) {
    int n = 0;
    for (int i = 0; i < p->nspr; i++) n += drawn(p->spr[i].px, (size_t)p->spr[i].w * (size_t)p->spr[i].h * (size_t)p->spr[i].nframes);
    return n;
}
static int goal_bit(void) {
    for (int b = 0; b < ST_BUILTIN_FLAGS; b++) if (!strcmp(st_builtin_flags[b], "goal")) return b;
    return -1;
}
/* a drawn tile in any tile set that is solid / has the goal flag */
static bool tile_kind(const st_project *p, bool want_goal) {
    int g = goal_bit();
    for (int i = 0; i < p->nts; i++) {
        const st_tileset *t = &p->ts[i];
        size_t n = (size_t)t->size * (size_t)t->size;
        for (int k = 0; k < t->ntiles; k++) {
            if (!drawn(t->px + n * (size_t)k, n)) continue;
            if (want_goal ? (g >= 0 && ((t->flags[k] >> g) & 1u)) : t->solid[k] != 0) return true;
        }
    }
    return false;
}
static bool is_player(const st_objtype *o) { return o->behaviour == ST_BEH_PLATFORMER || o->behaviour == ST_BEH_TOPDOWN; }
static bool is_enemy(const st_objtype *o) { return o->behaviour == ST_BEH_PATROL || o->behaviour == ST_BEH_CHASER; }
static int count_on(const st_project *p, const st_map *m, int which) {   /* 0 players, 1 collectibles, 2 enemies */
    int n = 0;
    for (int i = 0; i < m->ninst; i++) {
        int t = m->inst[i].type;
        if (t < 0 || t >= p->nobj) continue;
        const st_objtype *o = &p->obj[t];
        n += which == 0 ? is_player(o) : which == 1 ? o->behaviour == ST_BEH_COLLECTIBLE : is_enemy(o);
    }
    return n;
}
static bool map_has_tile(const st_project *p, const st_map *m, bool want_goal, int at_least) {
    if (m->tileset < 0 || m->tileset >= p->nts) return false;
    const st_tileset *t = &p->ts[m->tileset];
    int g = goal_bit(), n = 0;
    for (int l = want_goal ? 0 : 1; l < (want_goal ? ST_LAYERS : 2); l++) {
        if (!m->cells[l]) continue;
        for (int c = 0; c < m->w * m->h; c++) {
            int v = m->cells[l][c] - 1;
            if (v < 0 || v >= t->ntiles) continue;
            if (want_goal ? (g >= 0 && ((t->flags[v] >> g) & 1u)) : t->solid[v] != 0) n++;
        }
    }
    return n >= at_least;
}

bool st_tutorial_done(const st_project *p, const char *id, unsigned session) {
    if (!strcmp(id, "read")) return true;
    if (!strcmp(id, "name")) return p->name[0] && strcmp(p->name, "My Game") != 0;
    if (!strcmp(id, "tileset")) return p->nts > 0;
    if (!strcmp(id, "ground")) return tile_kind(p, false);
    if (!strcmp(id, "goal")) return tile_kind(p, true);
    if (!strcmp(id, "hero")) return drawn_sprites(p) >= 1;
    if (!strcmp(id, "walk")) {
        for (int i = 0; i < p->nspr; i++)
            for (int k = 0; k < p->spr[i].nanims; k++)
                if (p->spr[i].nframes >= 2 && p->spr[i].anims[k].count >= 2) return true;
        return false;
    }
    if (!strcmp(id, "berry")) return drawn_sprites(p) >= 2;
    if (!strcmp(id, "slime")) return drawn_sprites(p) >= 3;
    if (!strcmp(id, "player") || !strcmp(id, "berry_obj") || !strcmp(id, "enemy_obj")) {
        for (int i = 0; i < p->nobj; i++) {
            const st_objtype *o = &p->obj[i];
            if (o->sprite < 0) continue;
            if (id[0] == 'p' ? is_player(o) : id[0] == 'b' ? o->behaviour == ST_BEH_COLLECTIBLE : is_enemy(o)) return true;
        }
        return false;
    }
    if (!strcmp(id, "map")) return p->nmap > 0;
    for (int m = 0; m < p->nmap; m++) {   /* the map steps: any map that has it */
        const st_map *mp = &p->map[m];
        if (!strcmp(id, "paint") && map_has_tile(p, mp, false, 10)) return true;
        if (!strcmp(id, "place_player") && count_on(p, mp, 0) > 0) return true;
        if (!strcmp(id, "place_more") && count_on(p, mp, 1) >= 3 && count_on(p, mp, 2) >= 1) return true;
        if (!strcmp(id, "place_goal") && count_on(p, mp, 0) > 0 && map_has_tile(p, mp, true, 1)) return true;
    }
    if (!strcmp(id, "play")) return (session & ST_TUT_PLAYED) != 0;
    if (!strcmp(id, "export")) return (session & ST_TUT_EXPORTED) != 0;
    if (!strcmp(id, "sound")) {
        for (int i = 0; i < p->nsfx; i++) if (!strcmp(p->sfx[i].name, "collect")) return true;
        return false;
    }
    if (!strcmp(id, "variable")) {
        for (int i = 0; i < p->nvar; i++) if (p->var[i].show) return true;
        return false;
    }
    if (!strcmp(id, "event")) {
        for (int i = 0; i < p->nev; i++) {
            const st_event *e = &p->ev[i];
            if (e->owner_kind != ST_OWN_OBJECT || e->trigger != ST_TRIG_TOUCH) continue;
            for (int k = 0; k < e->nact; k++)
                if (e->act[k].kind == ST_ACT_ADD_VAR && st_project_find_var(p, e->act[k].ref) >= 0) return true;
        }
        return false;
    }
    if (!strcmp(id, "map2")) {
        for (int m = 1; m < p->nmap; m++) if (count_on(p, &p->map[m], 0) > 0) return true;
        return false;
    }
    if (!strcmp(id, "title")) return p->title.on && p->title.sprite >= 0 && p->title.sprite < p->nspr;
    return false;
}

/* steps whose check is not in the project (Play, Export) count as done when a later real step is */
static bool session_step(const char *id) { return !strcmp(id, "play") || !strcmp(id, "export"); }

bool st_tutorial_step_done(const st_project *p, int step, unsigned session) {
    int n = st_tutorial_steps(NULL);
    if (step < 0 || step >= n) return false;
    if (st_tutorial_done(p, STEPS[step].id, session)) return true;
    if (!session_step(STEPS[step].id)) return false;
    for (int k = step + 1; k < n; k++)
        if (strcmp(STEPS[k].id, "read") && !session_step(STEPS[k].id) && st_tutorial_done(p, STEPS[k].id, session)) return true;
    return false;
}

int st_tutorial_next(const st_project *p, unsigned session) {
    int n = st_tutorial_steps(NULL);
    for (int i = 0; i < n; i++) if (!st_tutorial_step_done(p, i, session)) return i;
    return n;
}

/* ------------------------------------------------------------------ Markdown */
typedef struct { char *s; size_t n, cap; bool bad; } md;
static void put(md *b, const char *fmt, ...) {
    if (b->bad) return;
    va_list ap, ap2;
    va_start(ap, fmt);
    va_copy(ap2, ap);
    int need = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (need < 0) { va_end(ap2); b->bad = true; return; }
    if (b->n + (size_t)need + 1 > b->cap) {
        size_t cap = (b->cap ? b->cap * 2 : 8192) + (size_t)need;
        char *s = realloc(b->s, cap);
        if (!s) { va_end(ap2); b->bad = true; return; }
        b->s = s;
        b->cap = cap;
    }
    vsnprintf(b->s + b->n, b->cap - b->n, fmt, ap2);
    va_end(ap2);
    b->n += (size_t)need;
}

static const char *page_name(const char *go) {
    static const struct { const char *id, *name; } P[] = {
        { "guide", "Game tab → Start here" }, { "settings", "Game tab → Game settings" }, { "screens", "Game tab → Title & end screens" },
        { "vars", "Game tab → Variables" }, { "palette", "Game tab → Colours" }, { "export", "Game tab → Export" },
        { "sprite", "Art tab → Sprites" }, { "tileset", "Art tab → Tile sets" }, { "sfx", "Sound tab → Sound effects" },
        { "map", "World tab" }, { "object", "Objects tab" },
    };
    for (size_t i = 0; i < sizeof P / sizeof P[0]; i++) if (!strcmp(P[i].id, go)) return P[i].name;
    return "";
}

char *st_tutorial_markdown(void) {
    md b = { 0 };
    const st_tut_step *s;
    const st_tut_chapter *c;
    int n = st_tutorial_steps(&s), nc = st_tutorial_chapters(&c);
    put(&b, "# Kirabako Studio: your first game\n\n"
            "Make a small platform game from nothing, in about %d minutes: tiles, a hero who runs and jumps, berries, a "
            "slime, two levels, a sound, a berry counter, a title screen, and a cartridge for the console.\n\n"
            "This is the same tutorial as the Studio's **Tutorial** window (bottom right of the Studio, or Game tab → "
            "Start here → Start the tutorial). There it ticks each step off as you do it and points at the button to "
            "press. Made by `kirabako-studio-guides` from `studio/learn/tutorial.txt` (the test `studio_guides` checks "
            "they match).\n\n", st_tutorial_minutes());
    put(&b, "## Contents\n\n");
    for (int i = 0; i < nc; i++) {
        int mins = 0;
        for (int k = c[i].first; k < c[i].first + c[i].count; k++) mins += s[k].minutes;
        put(&b, "%d. [%s](#chapter-%d) — %s (about %d minutes)\n", i + 1, c[i].title, i + 1, c[i].about, mins);
    }
    put(&b, "\n");
    int number = 0;
    for (int i = 0; i < nc; i++) {
        put(&b, "<a id=\"chapter-%d\"></a>\n## %d. %s\n\n*%s*\n\n", i + 1, i + 1, c[i].title, c[i].about);
        for (int k = c[i].first; k < c[i].first + c[i].count; k++) {
            put(&b, "### Step %d: %s\n\n", ++number, s[k].title);
            const char *page = page_name(s[k].go);
            if (page[0]) put(&b, "*Where: %s · about %d minute%s*\n\n", page, s[k].minutes, s[k].minutes == 1 ? "" : "s");
            for (const char *w = s[k].words; *w; ) {
                const char *e = strchr(w, '\n');
                size_t len = e ? (size_t)(e - w) : strlen(w);
                put(&b, "%.*s\n\n", (int)len, w);
                w += len + (e ? 1 : 0);
            }
        }
    }
    put(&b, "## See also\n\n"
            "- [STUDIO_EVENTS.md](STUDIO_EVENTS.md): every event trigger and action.\n"
            "- [STUDIO_EXAMPLE.md](STUDIO_EXAMPLE.md): Lantern Meadow, a bigger game that uses every part of the Studio.\n"
            "- [studio/README.md](../studio/README.md): the whole Studio, and its templates (games to start from).\n"
            "- [LEARN_LUA.md](LEARN_LUA.md): when you want to write code.\n");
    (void)n;
    if (b.bad) { free(b.s); return NULL; }
    return b.s;
}

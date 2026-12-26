/* Kirabako Studio: Learn Lua's lessons, cheat sheet, example cartridges and error help (see st_learn.h). */
#define _POSIX_C_SOURCE 200809L
#include "st_learn.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kirabako/kb_platform.h"
#include "kbs_learn.h"   /* KBS_LESSONS, KBS_CHEATS: studio/learn/lessons.txt and cheatsheet.txt, made by CMake */

/* ------------------------------------------------------------------ reading the built-in text */
static st_lesson *LESSONS;
static int NLESSONS = -1;
static st_cheat *CHEATS;
static int NCHEATS = -1;
static char SECTIONS[32][96];

static void copy(char *dst, size_t cap, const char *s, size_t n) {
    if (n >= cap) n = cap - 1;
    memcpy(dst, s, n);
    dst[n] = 0;
}

/* the next line of text (without its line break); NULL at the end */
static const char *next_line(const char **p, size_t *len) {
    if (!**p) return NULL;
    const char *s = *p, *e = strchr(s, '\n');
    *len = e ? (size_t)(e - s) : strlen(s);
    *p = e ? e + 1 : s + *len;
    return s;
}

static char *append(char *buf, size_t *n, const char *s, size_t len) {
    char *b = realloc(buf, *n + len + 2);
    if (!b) return buf;
    memcpy(b + *n, s, len);
    *n += len;
    b[*n] = 0;
    return b;
}

static void parse_lessons(void) {
    NLESSONS = 0;
    const char *p = (const char *)KBS_LESSONS, *line;
    size_t len;
    st_lesson *cur = NULL;
    int mode = 0;   /* 0 header, 1 words, 2 code */
    size_t wn = 0, cn = 0;
    bool para = false;   /* a blank line came: the next words start a paragraph */
    while ((line = next_line(&p, &len))) {
        if (len >= 10 && !strncmp(line, "=== lesson", 10)) {
            st_lesson *n = realloc(LESSONS, (size_t)(NLESSONS + 1) * sizeof *n);
            if (!n) break;
            LESSONS = n;
            cur = &LESSONS[NLESSONS++];
            memset(cur, 0, sizeof *cur);
            cur->player = ST_BEH_TOPDOWN;
            mode = 0;
            wn = cn = 0;
            para = false;
            continue;
        }
        if (!cur) continue;
        if (mode == 2) {   /* the code keeps everything, blank lines and # too */
            cur->code = append(cur->code, &cn, line, len);
            cur->code = append(cur->code, &cn, "\n", 1);
            continue;
        }
        if (len && line[0] == '#') continue;
        if (len == 6 && !strncmp(line, "words:", 6)) { mode = 1; continue; }
        if (len == 5 && !strncmp(line, "code:", 5)) { mode = 2; continue; }
        if (mode == 1) {
            if (!len) { para = true; continue; }
            if (wn) cur->words = append(cur->words, &wn, para ? "\n" : " ", 1);   /* paragraphs: one line each */
            para = false;
            cur->words = append(cur->words, &wn, line, len);
            continue;
        }
        const char *colon = memchr(line, ':', len);
        if (!colon) continue;
        size_t kl = (size_t)(colon - line);
        const char *v = colon + 1;
        while (v < line + len && *v == ' ') v++;
        size_t vl = (size_t)(line + len - v);
        if (kl == 4 && !strncmp(line, "part", 4)) copy(cur->part, sizeof cur->part, v, vl);
        else if (kl == 5 && !strncmp(line, "title", 5)) copy(cur->title, sizeof cur->title, v, vl);
        else if (kl == 4 && !strncmp(line, "keys", 4)) copy(cur->keys, sizeof cur->keys, v, vl);
        else if (kl == 3 && !strncmp(line, "for", 3)) copy(cur->what_for, sizeof cur->what_for, v, vl);
        else if (kl == 3 && !strncmp(line, "try", 3) && cur->ntries < ST_LESSON_TRIES) copy(cur->tries[cur->ntries++], sizeof cur->tries[0], v, vl);
        else if (kl == 4 && !strncmp(line, "kind", 4)) cur->kind = vl >= 4 && !strncmp(v, "game", 4) ? ST_LESSON_GAME : ST_LESSON_SCREEN;
        else if (kl == 6 && !strncmp(line, "player", 6)) cur->player = vl >= 10 && !strncmp(v, "platformer", 10) ? ST_BEH_PLATFORMER : ST_BEH_TOPDOWN;
        else if (kl == 5 && !strncmp(line, "thing", 5)) copy(cur->thing, sizeof cur->thing, v, vl);
        else if (kl == 5 && !strncmp(line, "place", 5)) {
            char tmp[160];
            copy(tmp, sizeof tmp, v, vl);
            for (char *t = strtok(tmp, " "); t && cur->nplace < ST_LESSON_PLACES; t = strtok(NULL, " ")) {
                int x, y;
                if (sscanf(t, "%d,%d", &x, &y) == 2) { cur->place[cur->nplace][0] = x; cur->place[cur->nplace][1] = y; cur->nplace++; }
            }
        }
    }
    for (int i = 0; i < NLESSONS; i++) {   /* the code without blank lines at its end */
        st_lesson *l = &LESSONS[i];
        if (!l->code) l->code = strdup("");
        if (!l->words) l->words = strdup("");
        size_t n = strlen(l->code);
        while (n > 1 && l->code[n - 1] == '\n' && l->code[n - 2] == '\n') l->code[--n] = 0;
    }
}

int st_learn_lessons(const st_lesson **out) {
    if (NLESSONS < 0) parse_lessons();
    if (out) *out = LESSONS;
    return NLESSONS;
}

static void parse_cheats(void) {
    NCHEATS = 0;
    int nsec = -1;
    const char *p = (const char *)KBS_CHEATS, *line;
    size_t len;
    while ((line = next_line(&p, &len))) {
        if (len > 3 && !strncmp(line, "## ", 3)) {
            if (nsec < 31) nsec++;
            copy(SECTIONS[nsec], sizeof SECTIONS[0], line + 3, len - 3);
            continue;
        }
        if (!len || line[0] == '#') continue;
        const char *sep = NULL;
        for (size_t i = 0; i + 3 <= len; i++) if (!strncmp(line + i, ":::", 3)) { sep = line + i; break; }
        if (!sep || nsec < 0) continue;
        st_cheat *n = realloc(CHEATS, (size_t)(NCHEATS + 1) * sizeof *n);
        if (!n) break;
        CHEATS = n;
        st_cheat *c = &CHEATS[NCHEATS++];
        c->section = SECTIONS[nsec];
        size_t cl = (size_t)(sep - line);
        while (cl && line[cl - 1] == ' ') cl--;
        copy(c->code, sizeof c->code, line, cl);
        const char *m = sep + 3;
        while (m < line + len && *m == ' ') m++;
        copy(c->meaning, sizeof c->meaning, m, (size_t)(line + len - m));
    }
}

int st_learn_cheats(const st_cheat **out) {
    if (NCHEATS < 0) parse_cheats();
    if (out) *out = CHEATS;
    return NCHEATS;
}

/* ------------------------------------------------------------------ plain words for Lua's errors */
const char *st_learn_hint(const char *e) {
    static const struct { const char *has, *says; } HINTS[] = {
        { "'end' expected", "Lua was looking for an end. Every function, if, for and while needs its own end." },
        { "'then' expected", "An if needs \"then\" after its question: if x > 3 then" },
        { "'do' expected", "A for or while needs \"do\" before what it repeats: for i = 1, 10 do" },
        { "unfinished string", "Some words are missing their closing quote mark." },
        { "unexpected symbol", "Lua did not understand something on this line: look for a missing quote, bracket or comma, or one too many." },
        { "'=' expected", "Lua expected = here. Is a word spelt wrong, or is something missing between two words?" },
        { "')' expected", "A bracket ( was opened but not closed )." },
        { "'}' expected", "A table's { was opened but not closed }." },
        { "attempt to index a nil value", "Something before a dot (like the coin in coin.x) does not exist: check its name, and that it was given a value first." },
        { "attempt to call a nil value", "This tries to use a function that does not exist: check the spelling (capitals matter)." },
        { "attempt to perform arithmetic on a nil value", "A sum uses a variable that has no number yet: give it one first (local n = 0)." },
        { "attempt to concatenate a nil value", "Text joined with .. has nothing (nil) on one side: check that variable." },
        { "attempt to compare", "Two things are compared that cannot be: a number and nothing (nil), or a number and text." },
        { "attempt to perform arithmetic on a string", "A sum uses text. Numbers have no quotes: 5, not \"5\"." },
        { "too long", "The code took too long: maybe a loop that never ends (while true do without a break)." },
        { "budget", "The code took too long: maybe a loop that never ends (while true do without a break)." },
        { "'<eof>' expected", "There is an end too many, or something after the last end." },
    };
    if (!e || !*e) return "";
    for (size_t i = 0; i < sizeof HINTS / sizeof HINTS[0]; i++)
        if (strstr(e, HINTS[i].has)) return HINTS[i].says;
    return "The line number says where Lua noticed it: the mistake is on that line or just before it.";
}

/* ------------------------------------------------------------------ the example as a cartridge */
static bool write_text(const char *dir, const char *name, const char *text, char *err, int errlen) {
    char path[1200];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "wb");
    bool ok = f && fwrite(text, 1, strlen(text), f) == strlen(text);
    if (f && fclose(f) != 0) ok = false;
    if (!ok) snprintf(err, (size_t)errlen, "cannot write %s", path);
    return ok;
}

/* a 16×16 picture: one row of 16 characters each, '.' see-through, '0'-'4' slots */
static int art_sprite(st_project *p, const char *name, int w, int h, const char *const *rows) {
    int s = st_project_add_sprite(p, name, w, h);
    if (s < 0) return -1;
    uint8_t *f = st_sprite_frame(&p->spr[s], 0);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            char c = rows[y][x];
            f[y * w + x] = c >= '0' && c <= '4' ? (uint8_t)(c - '0') : ST_CLEAR;
        }
    return s;
}

static const char *const HERO[16] = {
    "......2222......", ".....244442.....", "....24444442....", "....24144142....", "....24444442....", ".....244442.....",
    "......2222......", ".....233332.....", "....23333332....", "...2.233332.2...", "......2332......", ".....233332.....",
    ".....23..32.....", ".....23..32.....", "....222..222....", "................" };
static const char *const GHOST[16] = {
    "................", ".....444444.....", "...4444444444...", "..444444444444..", "..441144441144..", "..441144441144..",
    "..444444444444..", "..444441144444..", "..444444444444..", "..444444444444..", "..444444444444..", "..444444444444..",
    "..444444444444..", "..44.4444.4444..", "..4...44...44...", "................" };
static const char *const COIN[16] = {
    "................", "................", ".....333333.....", "....34444443....", "...3442222443...", "...3424444243...",
    "...3424334243...", "...3424334243...", "...3424334243...", "...3424444243...", "...3442222443...", "....34444443....",
    ".....333333.....", "................", "................", "................" };
static const char *const BEE[16] = {
    "................", ".....44...44....", "....4444.4444...", "....4444.4444...", ".....44...44....", "....33333333....",
    "...3333333333...", "..311331133113..", "..31413311331...", "..311331133113..", "...3333333333...", "....33333333....",
    "................", "................", "................", "................" };
static const char *const SIGN[16] = {
    "................", "..222222222222..", "..233333333332..", "..231131113132..", "..233333333332..", "..231113111332..",
    "..233333333332..", "..222222222222..", "......2222......", "......2222......", "......2222......", "......2222......",
    "......2222......", "......2222......", ".....222222.....", "................" };
static const char *const CANNON[16] = {
    "................", "................", "................", "................", "................", ".22222222.......",
    "1111111122......", "1111111112222...", "1111111122222...", ".22222222222....", "......222222....", ".....23322332...",
    "....2333223332..", "....2332..2332..", ".....22....22...", "................" };
static const char *const CAT[16] = {
    "................", "...3.......3....", "...33.....33....", "...333333333....", "...333333333....", "...313333313....",
    "...333343333....", "...333111333....", "....3333333.....", "....33333333....", "...3333333333...", "...3333333333.3.",
    "...3333333333.3.", "...3333333333.3.", "....33..33..33..", "................" };
static const char *const BALL[8] = { "..2222..", ".233332.", "23344332", "23433432", "23333332", "23333332", ".233332.", "..2222.." };
static const char *const THING[16] = {
    "................", "................", ".....333333.....", "....33333333....", "...3333333333...", "...3314334133...",
    "...3314334133...", "...3333333333...", "...3333113333...", "...3333333333...", "...3333333333...", "....33333333....",
    ".....333333.....", "................", "................", "................" };

static bool game_cartridge(const st_lesson *l, const char *code, const st_palette *pal, const char *dir, char *err, int errlen) {
    st_project p;
    st_project_init(&p, "Learn Lua");
    snprintf(p.id, sizeof p.id, "studio.learn-lua");
    if (pal) p.pal[0] = *pal;
    p.menus.pause = false;
    int hero = art_sprite(&p, "hero", 16, 16, HERO);
    static const struct { const char *name; const char *const *art; } ARTS[] = {
        { "ghost", GHOST }, { "coin", COIN }, { "bee", BEE }, { "sign", SIGN }, { "cannon", CANNON }, { "cat", CAT } };
    const char *const *art = THING;
    for (size_t i = 0; i < sizeof ARTS / sizeof ARTS[0]; i++) if (!strcmp(ARTS[i].name, l->thing)) art = ARTS[i].art;
    int thing = art_sprite(&p, l->thing[0] ? l->thing : "thing", 16, 16, art);
    int ball = art_sprite(&p, "ball", 8, 8, BALL);
    /* the ground: walls round a field (top-down), or a floor and two ledges (platformer) */
    int ts = st_project_add_tileset(&p, "ground", 16);
    if (hero < 0 || thing < 0 || ball < 0 || ts < 0) { st_project_free(&p); snprintf(err, (size_t)errlen, "out of memory"); return false; }
    st_tileset *t = &p.ts[ts];
    uint8_t *wall = st_tile(t, 0);
    for (int i = 0; i < 256; i++) wall[i] = (uint8_t)((i / 16) % 8 == 7 || (i % 16 == ((i / 16) / 8) * 8) ? 0 : 2);
    t->solid[0] = 1;
    int grass = st_tileset_add_tile(t, -1);
    uint8_t *g = st_tile(t, grass);
    for (int i = 0; i < 256; i++) g[i] = (uint8_t)(((i * 7) % 23 == 0) ? 2 : 1);
    int m = st_project_add_map(&p, "Field", 15, 15, ts);
    if (m < 0) { st_project_free(&p); snprintf(err, (size_t)errlen, "out of memory"); return false; }
    p.map[m].bg = 1;
    for (int y = 0; y < 15; y++)
        for (int x = 0; x < 15; x++) {
            st_map_paint(&p.map[m], t, 0, x, y, (uint16_t)(grass + 1));
            bool edge = x == 0 || y == 0 || x == 14 || y == 14;
            bool ledge = l->player == ST_BEH_PLATFORMER && ((y == 10 && x >= 3 && x <= 6) || (y == 7 && x >= 9 && x <= 12));
            if (edge || ledge) st_map_paint(&p.map[m], t, 1, x, y, 1);
        }
    int pl = st_project_add_objtype(&p, "hero", l->player);
    int th = st_project_add_objtype(&p, l->thing[0] ? l->thing : "thing", ST_BEH_NONE);
    int bl = st_project_add_objtype(&p, "ball", ST_BEH_NONE);
    int sc = st_project_add_script(&p, "lesson", code);
    if (pl < 0 || th < 0 || bl < 0 || sc < 0) { st_project_free(&p); snprintf(err, (size_t)errlen, "out of memory"); return false; }
    p.obj[pl].sprite = hero;
    p.obj[th].sprite = thing;
    p.obj[bl].sprite = ball;
    snprintf(p.obj[th].script, sizeof p.obj[th].script, "lesson");
    st_map_add_instance(&p.map[m], pl, 2 * 16 + 8, 7 * 16 + 15);
    for (int i = 0; i < l->nplace; i++) st_map_add_instance(&p.map[m], th, l->place[i][0] * 16 + 8, l->place[i][1] * 16 + 15);
    char notes[200];
    bool ok = st_project_export(&p, NULL, dir, true, notes, sizeof notes, err, errlen);
    st_project_free(&p);
    return ok;
}

bool st_learn_cartridge(const st_lesson *l, const char *code, const st_palette *pal, const char *dir, char *err, int errlen) {
    if (!kb_platform_mkdirs(dir)) { snprintf(err, (size_t)errlen, "cannot create %s", dir); return false; }
    if (l->kind == ST_LESSON_GAME) return game_cartridge(l, code, pal, dir, err, errlen);
    char m[1200];
    int n = snprintf(m, sizeof m, "{\n  \"kirabako\": 1,\n  \"id\": \"studio.learn-lua\",\n  \"name\": \"Learn Lua\",\n"
                                  "  \"developer\": \"Kirabako Studio\",\n  \"version\": \"1.0.0\",\n  \"description\": \"A Learn Lua example.\",\n"
                                  "  \"type\": \"demo\",\n  \"runtime\": \"lua\",\n  \"entry\": \"main.lua\",\n  \"engine\": \"0.1.0\",\n  \"palette\": [");
    for (int k = 0; k < 5; k++)
        n += snprintf(m + n, sizeof m - (size_t)n, "%s\"#%06x\"", k ? ", " : "", pal ? (unsigned)(pal->c[k] & 0xFFFFFF) : (unsigned)(0x333333 * k));
    snprintf(m + n, sizeof m - (size_t)n, "],\n  \"controls\": [\"UP\", \"DOWN\", \"LEFT\", \"RIGHT\", \"A\", \"B\"],\n  \"audio\": true\n}\n");
    return write_text(dir, "manifest.json", m, err, errlen) && write_text(dir, "main.lua", code, err, errlen);
}

/* ------------------------------------------------------------------ the guide */
typedef struct { char *s; size_t n; } mbuf;
static void put(mbuf *b, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    char tmp[1024];
    int k = vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    if (k < 0) return;
    if ((size_t)k >= sizeof tmp) {   /* long: format again into its own space */
        char *big = malloc((size_t)k + 1);
        if (!big) return;
        va_start(ap, fmt);
        vsnprintf(big, (size_t)k + 1, fmt, ap);
        va_end(ap);
        b->s = append(b->s, &b->n, big, (size_t)k);
        free(big);
        return;
    }
    b->s = append(b->s, &b->n, tmp, (size_t)k);
}

char *st_learn_markdown(void) {
    const st_lesson *L;
    const st_cheat *C;
    int nl = st_learn_lessons(&L), nc = st_learn_cheats(&C);
    mbuf b = { 0 };
    put(&b, "# Learn Lua with Kirabako\n\n"
            "<!-- Made from studio/learn/lessons.txt and cheatsheet.txt by kirabako-studio-learn (test: learn_guide). Change those files, not this one. -->\n\n"
            "A first guide to Lua for people who have never written code. The same lessons are in Kirabako Studio "
            "(Scripts tab, **Learn Lua**), where every example runs on a little screen beside it and runs again as you "
            "change it. The full list of the console's functions is [LUA_API.md](LUA_API.md).\n\n");
    const char *part = "";
    for (int i = 0; i < nl; i++) {
        const st_lesson *l = &L[i];
        if (strcmp(part, l->part)) { part = l->part; put(&b, "## %s\n\n", part); }
        put(&b, "### %d. %s\n\n", i + 1, l->title);
        const char *w = l->words;
        while (*w) {   /* paragraphs */
            const char *e = strchr(w, '\n');
            size_t len = e ? (size_t)(e - w) : strlen(w);
            if (len) { b.s = append(b.s, &b.n, w, len); put(&b, "\n\n"); }
            w += len + (e ? 1 : 0);
        }
        put(&b, "**What it is for:** %s\n\n", l->what_for);
        if (l->kind == ST_LESSON_GAME) put(&b, "*This is a script for an object (here, a %s) in a Studio game.*\n\n", l->thing);
        put(&b, "```lua\n");
        b.s = append(b.s, &b.n, l->code, strlen(l->code));
        put(&b, "```\n\n**Buttons:** %s\n\n**Try this:**\n\n", l->keys);
        for (int k = 0; k < l->ntries; k++) put(&b, "- %s\n", l->tries[k]);
        put(&b, "\n");
    }
    put(&b, "## Cheat sheet\n");
    const char *sec = "";
    for (int i = 0; i < nc; i++) {
        if (strcmp(sec, C[i].section)) { sec = C[i].section; put(&b, "\n### %s\n\n| Lua | What it means |\n|---|---|\n", sec); }
        char code[400];
        size_t o = 0;
        for (const char *c = C[i].code; *c && o + 3 < sizeof code; c++) {   /* | inside a table cell */
            if (*c == '|') { code[o++] = '\\'; code[o++] = '|'; }
            else code[o++] = *c;
        }
        code[o] = 0;
        put(&b, "| `%s` | %s |\n", code, C[i].meaning);
    }
    return b.s;
}

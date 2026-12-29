/* Kirabako — the Lua 5.4 cartridge runtime and the kb.* API (docs/LUA_API.md).
 *
 * Sandbox: each cartridge gets its own lua_State with only base (minus dofile/loadfile), string (minus
 * dump), table, math, utf8 and coroutine. There is no io, os, package or debug library. load() accepts
 * text only; require() loads .lua files from inside the cartridge. Memory is capped by a counting
 * allocator, and every callback has an instruction budget (counted at loops and calls), so an endless loop
 * becomes an error screen instead of a frozen console. */
#include "kb_runtime_internal.h"
#include "kirabako/kb_song.h"

#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
#include "lobject.h"   /* Lua's own insides, for the fast paths under "argument helpers" (the vendored 5.4.7) */
#include "lstate.h"
#include "lstring.h"
#include "ltable.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { OBJ_IMAGE, OBJ_SHEET, OBJ_ANIM, OBJ_MAP, OBJ_PART, OBJ_SOUND, OBJ_SONG, OBJ_MESH, OBJ_MAT, OBJ_M4, OBJ_KINDS };

struct kb_lua {
    lua_State      *L;
    kb_cart        *cart;               /* not owned */
    char            save_dir[512];
    bool            has_save_dir;
    size_t          mem_used, mem_limit;
    bool            mem_failed;
    uint32_t        budget;             /* configured: thousands of instructions per callback */
    uint32_t        limit, count;       /* for the call in progress */
    uint32_t        steps[2];           /* what the last update and draw came to */
    bool            exact;              /* count every instruction (kb_session_opts.exact_steps) */
    bool            timed_out;
    bool            quit;
    bool            started;
    struct owned   *owned;              /* memory outside Lua that its objects hold */
    bool            closing;            /* in lua_close(): what a finalizer makes now would never be collected */
    char            error[640];
    kb_rng          rng;
    uint64_t        ticks;
    char            base_dir[KB_CART_MAX_PATH + 1];
    int             dispatch;           /* registry ref: prelude table {init, update, draw} */
    kb_voice        music;
    kb_mat4         view, proj;         /* kb.d3 camera */
    bool            d3_active;          /* between kb.d3.begin() and the end of the callback */
    const void     *key[10];            /* the strings of KEY_NAME, kept alive by the registry */
    const void     *meta[OBJ_KINDS];           /* the metatable of each kind of object (see object_at) */
};

static kb_lua *self(lua_State *L) { return *(kb_lua **)lua_getextraspace(L); }

/* ------------------------------------------------------------------ allocator and budget */
static void *l_alloc(void *ud, void *ptr, size_t osize, size_t nsize) {
    kb_lua *K = ud;
    size_t old = ptr ? osize : 0;
    if (nsize == 0) {
        free(ptr);
        K->mem_used -= old;
        return NULL;
    }
    /* outside a protected call nobody could catch Lua's "not enough memory": Lua would abort() the whole console. The
     * few bytes the runtime itself needs there (a key, an error message) are given whatever the cartridge has used up. */
    const bool caught = !K->L || K->L->errorJmp != NULL;
    if (caught && nsize > old && K->mem_used - old + nsize > K->mem_limit) { K->mem_failed = true; return NULL; }
    void *np = realloc(ptr, nsize);
    if (!np) { K->mem_failed = true; return NULL; }
    K->mem_used = K->mem_used - old + nsize;
    return np;
}

#define TICK 1000   /* instructions (roughly) between two looks at the budget */
extern void (*kb_lua_tick)(lua_State *L);   /* third_party/lua-5.4.7/lvm.c */

static void hook(lua_State *L, lua_Debug *ar);

/* Start counting. Normally Lua counts at loops and calls only and calls tick(), which costs next to nothing. A developer
 * tool that wants the exact number of instructions (exact_steps) gets a count hook instead: much slower. */
static void count_from_here(kb_lua *K, lua_State *L) { lua_sethook(L, K->exact ? hook : NULL, K->exact ? LUA_MASKCOUNT : 0, TICK); }

static void tick(lua_State *L) {
    kb_lua *K = self(L);
    if (!K->timed_out && !K->exact && L->basehookcount == 1) count_from_here(K, L);   /* left over from an earlier timeout */
    if (!K->timed_out && ++K->count <= K->limit) return;
    /* fail on every instruction from now on: a pcall() in the cartridge catches one error, the very next
     * instruction outside it fails again, so the error always climbs back out to the runtime */
    K->timed_out = true;
    /* in a finalizer (__gc) Lua calls no hooks: there, every loop and call counts instead, and fails */
    if (L->allowhook) lua_sethook(L, hook, LUA_MASKCOUNT, 1);
    else lua_sethook(L, NULL, 0, 1);
    luaL_error(L, "took too long: more than %d thousand instructions in one call (an endless loop?)", (int)K->limit);
}

static void hook(lua_State *L, lua_Debug *ar) {
    (void)ar;
    kb_lua *K = self(L);
    if (!K->timed_out && lua_gethookcount(L) == 1) { count_from_here(K, L); return; }   /* a coroutine left over from an earlier timeout */
    tick(L);
}

static int msgh(lua_State *L) {
    const char *m = lua_tostring(L, 1);
    if (!m) m = luaL_tolstring(L, 1, NULL);
    luaL_traceback(L, L, m, 1);
    return 1;
}

/* how many letters have to be added, left out or changed to make one name of the other (names of up to 31 letters) */
static int letters_apart(const char *a, const char *b) {
    int la = (int)strlen(a), lb = (int)strlen(b), row[33];
    if (la > 31 || lb > 31) return 99;
    for (int j = 0; j <= lb; j++) row[j] = j;
    for (int i = 1; i <= la; i++) {
        int diag = row[0];
        row[0] = i;
        for (int j = 1; j <= lb; j++) {
            int best = diag + (tolower((unsigned char)a[i - 1]) != tolower((unsigned char)b[j - 1]));
            diag = row[j];
            if (row[j] + 1 < best) best = row[j] + 1;
            if (row[j - 1] + 1 < best) best = row[j - 1] + 1;
            row[j] = best;
        }
    }
    return row[lb];
}
/* "attempt to call a nil value (field 'circfil')": is there a kb function that was meant? Its name, or "" */
static void meant_kb(lua_State *L, const char *msg, char *out, size_t cap) {
    out[0] = '\0';
    static const char *const how[] = { "call a nil value (field '", "call a nil value (global '" };
    char name[32] = "";
    for (int k = 0; k < 2 && !name[0]; k++) {
        const char *at = strstr(msg, how[k]);
        if (at) sscanf(at + strlen(how[k]), "%31[A-Za-z0-9_]'", name);
    }
    if (!name[0] || !lua_checkstack(L, 4)) return;
    int best = strlen(name) <= 3 ? 1 : 2;   /* this near, or no guess at all */
    if (lua_getfield(L, LUA_REGISTRYINDEX, "kb.api") == LUA_TTABLE)
        for (lua_pushnil(L); lua_next(L, -2); lua_pop(L, 1)) {
            if (lua_type(L, -2) != LUA_TSTRING || !lua_isfunction(L, -1)) continue;
            const char *f = lua_tostring(L, -2);
            int d = letters_apart(name, f);
            if (d < best || (d == best && (!out[0] || strcmp(f, out) < 0))) { best = d; snprintf(out, cap, "%s", f); }
        }
    lua_pop(L, 1);
}

static void tidy_error(kb_lua *K, const char *raw, int status) {
    if (status == LUA_ERRMEM || K->mem_failed) {
        snprintf(K->error, sizeof K->error, "out of memory (this cartridge may use %u MB)", (unsigned)(K->mem_limit >> 20));
        return;
    }
    /* the message plus the first few traceback lines that point into the cartridge */
    char out[sizeof K->error];
    size_t o = 0;
    int lines = 0;
    const char *p = raw ? raw : "unknown error";
    while (*p && lines < 7) {
        const char *e = strchr(p, '\n');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        const char *q = p;
        while (n && (*q == '\t' || *q == ' ')) { q++; n--; }
        bool first = p == (raw ? raw : p) && o == 0;
        if (first && n > 3 && !strncmp(q, "kb:", 3)) {   /* raised inside the runtime's own Lua: drop "kb:NN: " */
            const char *c = memchr(q + 3, ':', n - 3);
            if (c && c[1] == ' ') { n -= (size_t)(c + 2 - q); q = c + 2; }
        }
        bool internal = !first && ((n >= 4 && !strncmp(q, "[C]:", 4)) || (n >= 3 && !strncmp(q, "kb:", 3)));
        if (!internal && n) {
            if (o + n + 2 > sizeof out) n = sizeof out - o - 2;
            memcpy(out + o, q, n);
            o += n;
            if (first) {
                char line[256], meant[32];
                snprintf(line, sizeof line, "%.*s", (int)n, q);
                meant_kb(K->L, line, meant, sizeof meant);
                if (meant[0] && o + 60 < sizeof out) o += (size_t)snprintf(out + o, sizeof out - o, "\ndid you mean kb.%s?", meant);
            }
            out[o++] = '\n';
            lines++;
            if (o + 2 >= sizeof out) break;
        }
        if (!e) break;
        p = e + 1;
    }
    while (o && out[o - 1] == '\n') o--;
    out[o] = '\0';
    snprintf(K->error, sizeof K->error, "%s", o ? out : "unknown error");
}

/* Call the function on top of the stack with nargs arguments below it... (function, args) → results discarded. */
static bool protected_call(kb_lua *K, int nargs, uint32_t budget) {
    lua_State *L = K->L;
    int base = lua_gettop(L) - nargs;
    lua_pushcfunction(L, msgh);
    lua_insert(L, base);
    K->count = 0;
    K->timed_out = false;
    K->limit = budget;
    K->mem_failed = false;
    count_from_here(K, L);
    int st = lua_pcall(L, nargs, 0, base);
    if (st != LUA_OK) {
        tidy_error(K, lua_tostring(L, -1), st);
        lua_pop(L, 1);
    }
    lua_remove(L, base);
    /* a render target never survives a callback (the image could be collected), nor does a 3D pass */
    kb_target(NULL);
    K->d3_active = false;
    lua_pushnil(L);
    lua_setfield(L, LUA_REGISTRYINDEX, "kb.target");
    return st == LUA_OK;
}

/* ------------------------------------------------------------------ argument helpers */
/* A game calls these functions thousands of times a frame with plain numbers. Asking Lua's C interface for each of
 * them took longer than most of the drawing, so a number that is one is read where it is; anything else (text, nil,
 * out of range) goes the usual way, with its errors. */
static inline const TValue *arg_at(lua_State *L, int i) {   /* NULL: no such argument */
    const StkId o = L->ci->func.p + i;
    return o < L->top.p ? s2v(o) : NULL;
}
static inline bool arg_none(lua_State *L, int i) { const TValue *o = arg_at(L, i); return !o || ttisnil(o); }

#if defined(__GNUC__)
__attribute__((noinline, cold))
#endif
static int ival_slow(lua_State *L, int i) {
    lua_Number d = luaL_checknumber(L, i);
    if (d != d) luaL_argerror(L, i, "not a number");
    if (d < -1e6) d = -1e6;
    if (d > 1e6) d = 1e6;
    return (int)floor(d);
}
static inline int ival(lua_State *L, int i) {
    const TValue *o = arg_at(L, i);
    if (o && ttisinteger(o)) {
        const lua_Integer n = ivalue(o);
        if (n >= -1000000 && n <= 1000000) return (int)n;
    } else if (o && ttisfloat(o)) {
        const lua_Number d = fltvalue(o);
        if (d >= -1e6 && d <= 1e6) { const int n = (int)d; return n - (d < (lua_Number)n); }   /* rounded down */
    }
    return ival_slow(L, i);
}
static int optival(lua_State *L, int i, int def) { return arg_none(L, i) ? def : ival(L, i); }
static inline float fval(lua_State *L, int i) {
    const TValue *o = arg_at(L, i);
    lua_Number d = o && ttisfloat(o) ? fltvalue(o) : o && ttisinteger(o) ? (lua_Number)ivalue(o) : luaL_checknumber(L, i);
    if (!isfinite(d)) luaL_argerror(L, i, "must be a finite number");
    return (float)d;
}
static float optfval(lua_State *L, int i, float def) { return arg_none(L, i) ? def : fval(L, i); }

static kb_color colarg_slow(lua_State *L, int i, bool allow_transparent) {
    int isnum = 0;
    lua_Integer c = lua_tointegerx(L, i, &isnum);
    if (!isnum) return (kb_color)luaL_argerror(L, i, "a colour (0..4) is required");
    if (c == -1 && allow_transparent) return KB_TRANSPARENT;
    if (c < 0 || c > 4) return (kb_color)luaL_argerror(L, i, allow_transparent ? "colours are 0..4 (or -1 for transparent)" : "colours are 0..4");
    return (kb_color)c;
}
static inline kb_color colarg(lua_State *L, int i, bool allow_transparent) {
    const TValue *o = arg_at(L, i);
    return i > 0 && o && ttisinteger(o) && l_castS2U(ivalue(o)) <= 4u ? (kb_color)ivalue(o) : colarg_slow(L, i, allow_transparent);
}
static kb_color optcol(lua_State *L, int i, kb_color def, bool allow_t) { return arg_none(L, i) ? def : colarg(L, i, allow_t); }

static int flagarg(lua_State *L, int i) {
    if (arg_none(L, i)) return 0;
    if (lua_isboolean(L, i)) return lua_toboolean(L, i) ? KB_FLIP_H : 0;
    int f = ival(L, i);
    if (f < 0 || f > 3) luaL_argerror(L, i, "flip is 0..3 (kb.FLIP_H, kb.FLIP_V)");
    return f;
}

static kb_button btnarg(lua_State *L, int i) {
    const char *n = luaL_checkstring(L, i);
    int b = kb_button_from_name(n);
    if (b < 0) luaL_argerror(L, i, "unknown button (use \"A\", \"B\", \"C\", \"L\", \"R\", \"UP\", \"DOWN\", \"LEFT\", \"RIGHT\", \"START\", \"SELECT\")");
    return (kb_button)b;
}

/* ------------------------------------------------------------------ memory held outside Lua */
/* Pictures, sounds, maps and particle pools live in C memory but count against the cartridge's limit. */
#define OBJ_ROOM 256   /* for the Lua object that will own the memory: making that must not fail, or nobody would free it */
static bool ext_fits(lua_State *L, size_t bytes) {
    kb_lua *K = self(L);
    if (K->closing) return false;
    bytes += OBJ_ROOM;
    if (K->mem_used + bytes <= K->mem_limit) return true;
    lua_gc(L, LUA_GCCOLLECT);   /* unreferenced resources may free enough */
    return K->mem_used + bytes <= K->mem_limit;
}
/* Everything of that kind is on a list, and what is left on it goes with the cartridge: Lua does not promise to run an
 * object's __gc. When it collects deep inside nested calls, the finalizer's own call can fail ("C stack overflow"). */
typedef struct owned { struct owned *prev, *next; void *p; void (*free_it)(void *); size_t bytes; } owned;
static owned *own(lua_State *L, void *p, void (*free_it)(void *), size_t bytes) {
    kb_lua *K = self(L);
    owned *o = malloc(sizeof *o);
    if (!o) { free_it(p); luaL_error(L, "out of memory"); return NULL; }
    *o = (owned){ NULL, K->owned, p, free_it, bytes };
    if (o->next) o->next->prev = o;
    K->owned = o;
    K->mem_used += bytes;
    return o;
}
static void give_back(kb_lua *K, owned *o) {
    if (o->prev) o->prev->next = o->next;
    else K->owned = o->next;
    if (o->next) o->next->prev = o->prev;
    K->mem_used -= o->bytes;
    o->free_it(o->p);
    free(o);
}
static int oom(lua_State *L, const char *what) {
    return luaL_error(L, "%s: out of memory (this cartridge may use %d MB)", what, (int)(self(L)->mem_limit >> 20));
}

/* ------------------------------------------------------------------ userdata types */
#define T_IMAGE "kb.Image"
#define T_SHEET "kb.Sheet"
#define T_ANIM  "kb.Anim"
#define T_MAP   "kb.Map"
#define T_PART  "kb.Particles"
#define T_SOUND "kb.Sound"
#define T_SONG  "kb.Song"

/* luaL_checkudata() looks the kind's metatable up by its name each time: here its address is known already */
static inline void *object_at(lua_State *L, int i, int kind, const char *name) {
    const TValue *o = arg_at(L, i);
    if (o && ttisfulluserdata(o) && uvalue(o)->metatable == self(L)->meta[kind]) return getudatamem(uvalue(o));
    return luaL_checkudata(L, i, name);
}
#define OBJECT(L, i, kind) object_at(L, i, OBJ_##kind, T_##kind)
static void new_kind(lua_State *L, int kind, const char *name) {   /* leaves its metatable on the stack */
    luaL_newmetatable(L, name);
    self(L)->meta[kind] = lua_topointer(L, -1);
}

typedef struct { kb_surface *s; owned *own; } ud_image;
typedef struct { kb_sheet *sh; owned *own; } ud_sheet;
typedef struct { kb_anim a; } ud_anim;
typedef struct { kb_tilemap *m; bool edges; owned *own; } ud_map;
typedef struct { kb_particles *ps; owned *own; } ud_part;
typedef struct { kb_sound *snd; owned *own; } ud_sound;
typedef struct { kb_song *song; owned *own; } ud_song;
static void free_image(void *p) { kb_surface_destroy(p); }
static void free_sheet(void *p) { kb_sheet_destroy(p); }
static void free_map(void *p) { kb_tilemap_destroy(p); }
static void free_part(void *p) { kb_particles_destroy(p); }
static void free_sound(void *p) { kb_sound_free(p); }
static void free_song(void *p) { kb_song_free(p); }
static void free_mesh(void *p) { kb3d_mesh_free(p); }

/* Wrap a new surface (destroyed again if it does not fit in the cartridge's memory). */
static ud_image *push_image(lua_State *L, kb_surface *s, const char *what) {
    size_t bytes = (size_t)s->pitch * (size_t)s->h;
    if (!ext_fits(L, bytes)) { kb_surface_destroy(s); oom(L, what); }
    ud_image *u = lua_newuserdatauv(L, sizeof *u, 0);
    u->own = own(L, s, free_image, bytes);
    u->s = s;
    luaL_setmetatable(L, T_IMAGE);
    return u;
}
static kb_surface *check_image(lua_State *L, int i) {
    ud_image *u = OBJECT(L, i, IMAGE);
    if (!u->s) luaL_argerror(L, i, "image already freed");
    return u->s;
}
static int image_gc(lua_State *L) { ud_image *u = OBJECT(L, 1, IMAGE); if (u->s) give_back(self(L), u->own); u->s = NULL; return 0; }
/* A finalizer (__gc) of the cartridge's own can still hold objects that were collected together with it. An object keeps
 * what it uses in its first user value; is the picture in there still a picture? */
static inline bool image_alive(const TValue *image) { return ttisfulluserdata(image) && ((const ud_image *)getudatamem(uvalue(image)))->s; }
static inline bool sheet_alive(const TValue *sheet) {
    return ttisfulluserdata(sheet) && ((const ud_sheet *)getudatamem(uvalue(sheet)))->sh && image_alive(&uvalue(sheet)->uv[0].uv);
}
static kb_sheet *check_sheet(lua_State *L, int i) {
    ud_sheet *u = OBJECT(L, i, SHEET);
    if (!sheet_alive(arg_at(L, i))) luaL_argerror(L, i, "sheet or its image already freed");
    return u->sh;
}
static int sheet_gc(lua_State *L) { ud_sheet *u = OBJECT(L, 1, SHEET); if (u->sh) give_back(self(L), u->own); u->sh = NULL; return 0; }
static int map_gc(lua_State *L) { ud_map *u = OBJECT(L, 1, MAP); if (u->m) give_back(self(L), u->own); u->m = NULL; return 0; }
static int part_gc(lua_State *L) { ud_part *u = OBJECT(L, 1, PART); if (u->ps) give_back(self(L), u->own); u->ps = NULL; return 0; }
static int song_gc(lua_State *L) { ud_song *u = OBJECT(L, 1, SONG); if (u->song) give_back(self(L), u->own); u->song = NULL; return 0; }
static int sound_gc(lua_State *L) { ud_sound *u = OBJECT(L, 1, SOUND); if (u->snd) give_back(self(L), u->own); u->snd = NULL; return 0; }

/* ------------------------------------------------------------------ graphics */
static int l_cls(lua_State *L) { kb_cls(optcol(L, 1, 0, true)); return 0; }
static int l_pset(lua_State *L) { kb_pset(ival(L, 1), ival(L, 2), colarg(L, 3, false)); return 0; }
static int l_pget(lua_State *L) { kb_color c = kb_pget(ival(L, 1), ival(L, 2)); lua_pushinteger(L, c == KB_TRANSPARENT ? -1 : c); return 1; }
static int l_line(lua_State *L) { kb_line(ival(L, 1), ival(L, 2), ival(L, 3), ival(L, 4), colarg(L, 5, false)); return 0; }
static int l_rect(lua_State *L) { kb_rect(ival(L, 1), ival(L, 2), ival(L, 3), ival(L, 4), colarg(L, 5, false)); return 0; }
static int l_rectfill(lua_State *L) { kb_rectfill(ival(L, 1), ival(L, 2), ival(L, 3), ival(L, 4), colarg(L, 5, false)); return 0; }
static int l_circ(lua_State *L) { kb_circ(ival(L, 1), ival(L, 2), ival(L, 3), colarg(L, 4, false)); return 0; }
static int l_circfill(lua_State *L) { kb_circfill(ival(L, 1), ival(L, 2), ival(L, 3), colarg(L, 4, false)); return 0; }
static int l_tri(lua_State *L) { kb_trifill(ival(L, 1), ival(L, 2), ival(L, 3), ival(L, 4), ival(L, 5), ival(L, 6), colarg(L, 7, false)); return 0; }
static int textscale(lua_State *L, int i) {
    int s = optival(L, i, 1);
    if (s < 1 || s > 8) luaL_argerror(L, i, "text scale is 1..8");
    return s;
}
/* Text argument 1 as a string, left in slot 1 so the other argument positions stay put. */
static const char *textarg(lua_State *L) {
    luaL_checkany(L, 1);
    luaL_tolstring(L, 1, NULL);
    lua_replace(L, 1);
    return lua_tostring(L, 1);
}
static int l_text(lua_State *L) {
    const char *s = textarg(L);
    int w = kb_text_scaled(s, ival(L, 2), ival(L, 3), optcol(L, 4, 4, false), textscale(L, 5));
    lua_pushinteger(L, w);
    return 1;
}
static int l_textc(lua_State *L) {
    const char *s = textarg(L);
    int sc = textscale(L, 5);
    int w = kb_text_width_scaled(s, sc);
    kb_text_scaled(s, ival(L, 2) - w / 2, ival(L, 3), optcol(L, 4, 4, false), sc);
    lua_pushinteger(L, w);
    return 1;
}
static int l_textwidth(lua_State *L) { const char *s = textarg(L); lua_pushinteger(L, kb_text_width_scaled(s, textscale(L, 2))); return 1; }
static int l_camera(lua_State *L) { kb_camera(optival(L, 1, 0), optival(L, 2, 0)); return 0; }
static int l_clip(lua_State *L) {
    if (lua_isnoneornil(L, 1)) kb_clip_reset();
    else kb_clip(ival(L, 1), ival(L, 2), ival(L, 3), ival(L, 4));
    return 0;
}
static int l_pal(lua_State *L) {
    if (lua_isnoneornil(L, 1)) kb_draw_pal_reset();
    else kb_draw_pal(colarg(L, 1, false), colarg(L, 2, true));
    return 0;
}
static int l_fillp(lua_State *L) {
    if (lua_isnoneornil(L, 1)) { kb_fillp_reset(); return 0; }
    lua_Integer p = luaL_checkinteger(L, 1);
    if (p < 0 || p > 0xFFFF) luaL_argerror(L, 1, "a pattern is 0..65535");
    kb_fillp((uint16_t)p, optcol(L, 2, KB_TRANSPARENT, true));
    return 0;
}
static int l_dither(lua_State *L) {
    int lv = ival(L, 1);
    if (lv < 0 || lv > 16) luaL_argerror(L, 1, "dither level is 0..16");
    lua_pushinteger(L, kb_dither_pattern(lv));
    return 1;
}
static int l_transition(lua_State *L) {
    kb_transition_kind k = kb_transition_from_name(luaL_checkstring(L, 1));
    if ((int)k < 0) luaL_argerror(L, 1, "transitions are \"none\", \"dither\", \"wipe\" or \"iris\"");
    float t = fval(L, 2);
    kb_color c = optcol(L, 3, 0, false);
    kb_transition_draw(k, t, c);
    return 0;
}

/* ---- palette ---- */
static bool parse_hex(const char *s, uint32_t *out) {
    if (*s == '#') s++;
    if (strlen(s) != 6) return false;
    uint32_t v = 0;
    for (int i = 0; i < 6; i++) {
        char c = s[i];
        int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0) return false;
        v = v * 16 + (uint32_t)d;
    }
    *out = v;
    return true;
}
static int l_get_palette(lua_State *L) {
    const kb_palette *p = kb_palette_get();
    char hex[8];
    lua_createtable(L, KB_PALETTE_SIZE, 0);
    for (int i = 0; i < KB_PALETTE_SIZE; i++) {
        snprintf(hex, sizeof hex, "#%06x", (unsigned)kb_rgb_pack(p->colors[i]));
        lua_pushstring(L, hex);
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}
static int l_palette(lua_State *L) {
    if (lua_type(L, 1) == LUA_TSTRING) {
        int t = kb_theme_find(lua_tostring(L, 1));
        if (t < 0) luaL_argerror(L, 1, "no theme with that name");
        kb_palette_set(kb_theme_get(t));
        return 0;
    }
    luaL_checktype(L, 1, LUA_TTABLE);
    if (lua_rawlen(L, 1) != KB_PALETTE_SIZE) luaL_argerror(L, 1, "a palette is five \"#RRGGBB\" colours");
    uint32_t c[KB_PALETTE_SIZE];
    for (int i = 0; i < KB_PALETTE_SIZE; i++) {
        lua_rawgeti(L, 1, i + 1);
        const char *s = lua_tostring(L, -1);
        if (lua_type(L, -1) != LUA_TSTRING || !parse_hex(s, &c[i])) luaL_argerror(L, 1, "a palette is five \"#RRGGBB\" colours");
        lua_pop(L, 1);
    }
    kb_palette p = kb_palette_make("cartridge", c[0], c[1], c[2], c[3], c[4]);
    kb_palette_set(&p);
    return 0;
}
static int l_cycle(lua_State *L) {
    int h = kb_palette_cycle_add(ival(L, 1), ival(L, 2), ival(L, 3), optival(L, 4, 1));
    if (h < 0) luaL_error(L, "kb.cycle: bad range or speed, or all %d cycles in use", KB_MAX_CYCLES);
    lua_pushinteger(L, h);
    return 1;
}
static int l_cycle_stop(lua_State *L) {
    if (lua_isnoneornil(L, 1)) { kb_palette_cycle_clear(); kb_palette_map_reset(); }   /* all: the colours back in place */
    else kb_palette_cycle_remove(ival(L, 1));
    return 0;
}
static int l_backdrop(lua_State *L) { kb_palette_set_backdrop(colarg(L, 1, false)); return 0; }

/* ---- images ---- */
static int l_image(lua_State *L) {
    kb_lua *K = self(L);
    const char *path = luaL_checkstring(L, 1);
    char err[160];
    kb_surface *s = kb_rt_load_image(K->cart, path, err, sizeof err);
    if (!s) return luaL_error(L, "kb.image(\"%s\"): %s", path, err);
    push_image(L, s, "kb.image");
    return 1;
}
static int l_new_image(lua_State *L) {
    int w = ival(L, 1), h = ival(L, 2);
    if (w < 1 || h < 1 || w > 1024 || h > 1024) luaL_error(L, "kb.new_image: size must be 1..1024");
    kb_surface *s = kb_surface_create(w, h);
    if (!s) oom(L, "kb.new_image");
    push_image(L, s, "kb.new_image");
    return 1;
}
static int l_target(lua_State *L) {
    if (lua_isnoneornil(L, 1)) {
        kb_target(NULL);
        lua_pushnil(L);
    } else {
        kb_target(check_image(L, 1));
        lua_pushvalue(L, 1);
    }
    lua_setfield(L, LUA_REGISTRYINDEX, "kb.target");   /* keeps the image alive while it is the target */
    return 0;
}
static int img_width(lua_State *L) { lua_pushinteger(L, check_image(L, 1)->w); return 1; }
static int img_height(lua_State *L) { lua_pushinteger(L, check_image(L, 1)->h); return 1; }
static int img_draw(lua_State *L) {
    kb_surface *s = check_image(L, 1);
    kb_blit(s, 0, 0, s->w, s->h, ival(L, 2), ival(L, 3), flagarg(L, 4));
    return 0;
}
static int img_region(lua_State *L) {
    kb_blit(check_image(L, 1), ival(L, 2), ival(L, 3), ival(L, 4), ival(L, 5), ival(L, 6), ival(L, 7), flagarg(L, 8));
    return 0;
}
static int img_scaled(lua_State *L) {
    kb_blit_scaled(check_image(L, 1), ival(L, 2), ival(L, 3), ival(L, 4), ival(L, 5), ival(L, 6), ival(L, 7), ival(L, 8), ival(L, 9), flagarg(L, 10));
    return 0;
}
static int img_rotated(lua_State *L) {
    kb_surface *s = check_image(L, 1);
    float sc = optfval(L, 5, 1.0f);
    if (sc <= 0 || sc > 16) luaL_argerror(L, 5, "scale is 0..16");
    kb_blit_rotated(s, 0, 0, s->w, s->h, fval(L, 2), fval(L, 3), fval(L, 4), sc, flagarg(L, 6));
    return 0;
}
static int img_pget(lua_State *L) {
    kb_surface *s = check_image(L, 1);
    int x = ival(L, 2), y = ival(L, 3);
    int v = x < 0 || y < 0 || x >= s->w || y >= s->h ? -1 : s->pixels[y * s->pitch + x];
    lua_pushinteger(L, v == KB_TRANSPARENT ? -1 : v);
    return 1;
}
static int img_pset(lua_State *L) {
    kb_surface *s = check_image(L, 1);
    int x = ival(L, 2), y = ival(L, 3);
    kb_color c = colarg(L, 4, true);
    if (x >= 0 && y >= 0 && x < s->w && y < s->h) s->pixels[y * s->pitch + x] = c;
    return 0;
}

/* ---- sprite sheets and animation ---- */
static int l_sheet(lua_State *L) {
    int cw = ival(L, 2), ch = ival(L, 3);
    if (lua_type(L, 1) == LUA_TSTRING) {
        lua_pushcfunction(L, l_image);
        lua_pushvalue(L, 1);
        lua_call(L, 1, 1);
        lua_replace(L, 1);
    }
    kb_surface *img = check_image(L, 1);
    if (!ext_fits(L, sizeof(kb_sheet))) oom(L, "kb.sheet");
    kb_sheet *sh = kb_sheet_create(img, cw, ch, false);
    if (!sh) luaL_error(L, "kb.sheet: cells of %dx%d do not fit a %dx%d image", cw, ch, img->w, img->h);
    ud_sheet *u = lua_newuserdatauv(L, sizeof *u, 1);
    u->own = own(L, sh, free_sheet, sizeof *sh);
    u->sh = sh;
    luaL_setmetatable(L, T_SHEET);
    lua_pushvalue(L, 1);
    lua_setiuservalue(L, -2, 1);   /* the sheet keeps its image alive */
    return 1;
}
static int sheet_draw(lua_State *L) {
    kb_spr_ex(check_sheet(L, 1), ival(L, 2), ival(L, 3), ival(L, 4), optival(L, 6, 1), optival(L, 7, 1), flagarg(L, 5));
    return 0;
}
static int sheet_count(lua_State *L) { lua_pushinteger(L, kb_sheet_count(check_sheet(L, 1))); return 1; }
static int sheet_cell(lua_State *L) { kb_sheet *s = check_sheet(L, 1); lua_pushinteger(L, s->cell_w); lua_pushinteger(L, s->cell_h); return 2; }
static int l_spr(lua_State *L) { return sheet_draw(L); }

static int l_anim(lua_State *L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    int n = (int)lua_rawlen(L, 1);
    if (n < 1 || n > KB_ANIM_MAX_FRAMES) luaL_argerror(L, 1, "an animation has 1..64 frames");
    int frames[KB_ANIM_MAX_FRAMES];
    for (int i = 0; i < n; i++) {
        lua_rawgeti(L, 1, i + 1);
        int ok = 0;
        lua_Integer f = lua_tointegerx(L, -1, &ok);
        if (!ok || f < 0 || f > 32767) luaL_argerror(L, 1, "frames are sprite numbers");
        frames[i] = (int)f;
        lua_pop(L, 1);
    }
    int ticks = optival(L, 2, 8);
    if (ticks < 1) luaL_argerror(L, 2, "ticks per frame must be at least 1");
    bool loop = lua_isnoneornil(L, 3) ? true : lua_toboolean(L, 3);
    ud_anim *u = lua_newuserdatauv(L, sizeof *u, 0);
    kb_anim_init(&u->a, frames, n, ticks, loop);
    luaL_setmetatable(L, T_ANIM);
    return 1;
}
static kb_anim *check_anim(lua_State *L) { return &((ud_anim *)OBJECT(L, 1, ANIM))->a; }
static int anim_update(lua_State *L) { kb_anim_update(check_anim(L)); return 0; }
static int anim_frame(lua_State *L) { lua_pushinteger(L, kb_anim_frame(check_anim(L))); return 1; }
static int anim_done(lua_State *L) { lua_pushboolean(L, check_anim(L)->done); return 1; }
static int anim_reset(lua_State *L) { kb_anim_reset(check_anim(L)); return 0; }
static int anim_draw(lua_State *L) {
    kb_anim *a = check_anim(L);
    kb_spr(check_sheet(L, 2), kb_anim_frame(a), ival(L, 3), ival(L, 4), flagarg(L, 5));
    return 0;
}

/* ---- tilemaps and collision ---- */
static ud_map *check_map(lua_State *L) {
    ud_map *u = OBJECT(L, 1, MAP);
    if (!u->m) luaL_argerror(L, 1, "map already freed");
    return u;
}
static void push_map(lua_State *L, kb_tilemap *m) {
    size_t bytes = (size_t)m->w * (size_t)m->h * sizeof *m->cells + sizeof *m;
    if (!ext_fits(L, bytes)) { kb_tilemap_destroy(m); oom(L, "map"); }
    ud_map *u = lua_newuserdatauv(L, sizeof *u, 0);
    u->own = own(L, m, free_map, bytes);
    u->m = m;
    u->edges = true;
    luaL_setmetatable(L, T_MAP);
}
static int l_map(lua_State *L) {
    kb_lua *K = self(L);
    const char *path = luaL_checkstring(L, 1);
    int tw = optival(L, 2, 8), th = optival(L, 3, tw);
    char err[160];
    kb_tilemap *m = kb_rt_load_map(K->cart, path, tw, th, err, sizeof err);
    if (!m) return luaL_error(L, "kb.map(\"%s\"): %s", path, err);
    push_map(L, m);
    return 1;
}
static int l_new_map(lua_State *L) {
    int w = ival(L, 1), h = ival(L, 2), tw = optival(L, 3, 8), th = optival(L, 4, tw);
    kb_tilemap *m = kb_tilemap_create(w, h, tw, th);
    if (!m) luaL_error(L, "kb.new_map: size 1..%d cells, tiles 1..256 pixels", KB_TILEMAP_MAX_DIM);
    push_map(L, m);
    return 1;
}
static int map_get(lua_State *L) { lua_pushinteger(L, kb_tilemap_get(check_map(L)->m, ival(L, 2), ival(L, 3))); return 1; }
static int map_set(lua_State *L) {
    ud_map *u = check_map(L);
    int v = ival(L, 4);
    if (v < -1 || v > KB_TILEMAP_MAX_TILE) luaL_argerror(L, 4, "tiles are -1..1023");
    kb_tilemap_set(u->m, ival(L, 2), ival(L, 3), v);
    return 0;
}
static int map_size(lua_State *L) { ud_map *u = check_map(L); lua_pushinteger(L, u->m->w); lua_pushinteger(L, u->m->h); return 2; }
static int map_tile_size(lua_State *L) { ud_map *u = check_map(L); lua_pushinteger(L, u->m->tile_w); lua_pushinteger(L, u->m->tile_h); return 2; }
static int map_draw(lua_State *L) {
    ud_map *u = check_map(L);
    kb_sheet *s = check_sheet(L, 2);
    kb_tilemap_draw(u->m, s, optival(L, 5, 0), optival(L, 6, 0), optival(L, 7, u->m->w), optival(L, 8, u->m->h), optival(L, 3, 0), optival(L, 4, 0));
    return 0;
}
static int map_solid(lua_State *L) {
    ud_map *u = check_map(L);
    bool on = lua_isnoneornil(L, 3) ? true : lua_toboolean(L, 3);
    if (lua_istable(L, 2)) {
        int n = (int)lua_rawlen(L, 2);
        for (int i = 1; i <= n; i++) {
            lua_rawgeti(L, 2, i);
            kb_tilemap_set_solid(u->m, (int)lua_tointeger(L, -1), on);
            lua_pop(L, 1);
        }
    } else kb_tilemap_set_solid(u->m, ival(L, 2), on);
    return 0;
}
static int map_show(lua_State *L) {
    int tile = ival(L, 2), as = optival(L, 3, tile);
    if (tile < 0 || tile > KB_TILEMAP_MAX_TILE) luaL_argerror(L, 2, "tiles are 0..1023");
    if (as < -1 || as > KB_TILEMAP_MAX_TILE) luaL_argerror(L, 3, "tiles are -1..1023");
    ud_map *u = check_map(L);
    const size_t looks = (KB_TILEMAP_MAX_TILE + 1) * sizeof *u->m->looks;
    if (!u->m->looks && as != tile && !ext_fits(L, looks)) oom(L, "map:show");
    const bool had = u->m->looks != NULL;
    kb_tilemap_show(u->m, tile, as);
    if (!had && u->m->looks) { u->own->bytes += looks; self(L)->mem_used += looks; }
    return 0;
}
static int map_edges(lua_State *L) { check_map(L)->edges = lua_toboolean(L, 2); return 0; }
static int map_solid_at(lua_State *L) { ud_map *u = check_map(L); lua_pushboolean(L, kb_map_solid_at(u->m, fval(L, 2), fval(L, 3), u->edges)); return 1; }
static int map_hits(lua_State *L) { ud_map *u = check_map(L); lua_pushboolean(L, kb_map_box_hits(u->m, fval(L, 2), fval(L, 3), fval(L, 4), fval(L, 5), u->edges)); return 1; }
static int map_move(lua_State *L) {
    ud_map *u = check_map(L);
    float x = fval(L, 2), y = fval(L, 3), w = fval(L, 4), h = fval(L, 5);
    bool hx, hy;
    kb_map_move(u->m, &x, &y, w, h, fval(L, 6), fval(L, 7), u->edges, &hx, &hy);
    lua_pushnumber(L, x);
    lua_pushnumber(L, y);
    lua_pushboolean(L, hx);
    lua_pushboolean(L, hy);
    return 4;
}
static int l_overlap(lua_State *L) {
    lua_pushboolean(L, kb_overlap(fval(L, 1), fval(L, 2), fval(L, 3), fval(L, 4), fval(L, 5), fval(L, 6), fval(L, 7), fval(L, 8)));
    return 1;
}
static int l_circles(lua_State *L) { lua_pushboolean(L, kb_circles_overlap(fval(L, 1), fval(L, 2), fval(L, 3), fval(L, 4), fval(L, 5), fval(L, 6))); return 1; }
static int l_inside(lua_State *L) { lua_pushboolean(L, kb_point_in_rect(fval(L, 1), fval(L, 2), fval(L, 3), fval(L, 4), fval(L, 5), fval(L, 6))); return 1; }

/* ---- particles ---- */
static int l_particles(lua_State *L) {
    kb_lua *K = self(L);
    int max = optival(L, 1, 256);
    kb_particles *ps = kb_particles_create(max, kb_rng_u32(&K->rng) | ((uint64_t)kb_rng_u32(&K->rng) << 32));
    if (!ps) luaL_argerror(L, 1, "a particle system holds 1..8192 particles");
    size_t bytes = (size_t)max * sizeof(kb_particle) + sizeof *ps;
    if (!ext_fits(L, bytes)) { kb_particles_destroy(ps); oom(L, "kb.particles"); }
    ud_part *u = lua_newuserdatauv(L, sizeof *u, 1);   /* its sheet, kept while it is used */
    u->own = own(L, ps, free_part, bytes);
    u->ps = ps;
    luaL_setmetatable(L, T_PART);
    return 1;
}
static kb_particles *check_part(lua_State *L) {
    ud_part *u = OBJECT(L, 1, PART);
    if (!u->ps) luaL_argerror(L, 1, "particles already freed");
    return u->ps;
}
/* A table of settings has only settings: a misspelt one would change nothing, without a word. */
static void known_fields(lua_State *L, int t, const char *what, const char *const *names) {
    for (lua_pushnil(L); lua_next(L, t); lua_pop(L, 1)) {
        if (lua_type(L, -2) != LUA_TSTRING) luaL_error(L, "%s: settings have names, like { %s = ... }", what, names[0]);
        const char *k = lua_tostring(L, -2), *near_ = NULL;
        int best = 2, i = 0;
        while (names[i] && strcmp(names[i], k)) i++;
        if (names[i]) continue;
        for (i = 0; names[i]; i++) {
            int d = letters_apart(k, names[i]);
            if (d < best || (d == best && !near_)) { best = d; near_ = names[i]; }
        }
        if (near_) luaL_error(L, "%s: there is no setting '%s'; did you mean '%s'?", what, k, near_);
        luaL_Buffer b;   /* nothing near: say what there is */
        luaL_buffinit(L, &b);
        for (i = 0; names[i]; i++) { if (i) luaL_addstring(&b, ", "); luaL_addstring(&b, names[i]); }
        luaL_pushresult(&b);
        luaL_error(L, "%s: there is no setting '%s' (it knows %s)", what, k, lua_tostring(L, -1));
    }
}
static float tfield(lua_State *L, int t, const char *k, float def) {
    lua_getfield(L, t, k);
    float v = def;
    if (!lua_isnil(L, -1)) {
        if (!lua_isnumber(L, -1)) luaL_error(L, "particle setting '%s' must be a number", k);
        v = (float)lua_tonumber(L, -1);
        if (!isfinite(v)) luaL_error(L, "particle setting '%s' must be finite", k);
    }
    lua_pop(L, 1);
    return v;
}
static int whole(float v) { return v > 1e6f ? 1000000 : v > -1e6f ? (int)v : -1000000; }
static int part_emit(lua_State *L) {
    kb_particles *ps = check_part(L);
    float x = fval(L, 2), y = fval(L, 3);
    int n = optival(L, 4, 10);
    kb_particle_cfg c = kb_particle_cfg_default();
    if (!lua_isnoneornil(L, 5)) {
        luaL_checktype(L, 5, LUA_TTABLE);
        static const char *const known[] = { "colors", "speed", "speed_min", "speed_max", "angle", "spread", "gravity", "drag", "life", "life_min",
                                             "life_max", "size", "jitter", NULL };
        known_fields(L, 5, "particles", known);
        c.angle = tfield(L, 5, "angle", c.angle);
        c.spread = tfield(L, 5, "spread", c.spread);
        c.speed_min = tfield(L, 5, "speed_min", c.speed_min);
        c.speed_max = tfield(L, 5, "speed_max", c.speed_max);
        float sp = tfield(L, 5, "speed", -1);
        if (sp >= 0) c.speed_min = c.speed_max = sp;
        c.gravity = tfield(L, 5, "gravity", c.gravity);
        c.drag = tfield(L, 5, "drag", c.drag);
        c.life_min = whole(tfield(L, 5, "life_min", (float)c.life_min));
        c.life_max = whole(tfield(L, 5, "life_max", (float)c.life_max));
        float life = tfield(L, 5, "life", -1);
        if (life >= 0) c.life_min = c.life_max = whole(life);
        c.size = whole(tfield(L, 5, "size", (float)c.size));
        c.jitter = tfield(L, 5, "jitter", c.jitter);
        lua_getfield(L, 5, "colors");
        if (!lua_isnil(L, -1)) {
            if (!lua_istable(L, -1)) luaL_error(L, "particle setting 'colors' must be a list of 1..4 colours");
            int nc = (int)lua_rawlen(L, -1);
            if (nc < 1 || nc > 4) luaL_error(L, "particle setting 'colors' must be a list of 1..4 colours");
            for (int i = 0; i < nc; i++) {
                lua_rawgeti(L, -1, i + 1);
                c.colors[i] = colarg(L, lua_gettop(L), true);
                lua_pop(L, 1);
            }
            c.ncolors = nc;
        }
        lua_pop(L, 1);
    }
    lua_pushinteger(L, kb_particles_emit(ps, x, y, n, &c));
    return 1;
}
static int part_update(lua_State *L) { kb_particles_update(check_part(L)); return 0; }
static int part_draw(lua_State *L) {
    kb_particles *ps = check_part(L);
    if (ps->sheet && !sheet_alive(&uvalue(arg_at(L, 1))->uv[0].uv)) luaL_argerror(L, 1, "the particles' sheet was already freed");
    kb_particles_draw(ps);
    return 0;
}
static int part_sheet(lua_State *L) {
    kb_particles *ps = check_part(L);
    if (lua_isnoneornil(L, 2)) {
        kb_particles_sheet(ps, NULL, 1);
        lua_pushnil(L);
    } else {
        const kb_sheet *s = check_sheet(L, 2);
        kb_particles_sheet(ps, s, optival(L, 3, 1));
        lua_pushvalue(L, 2);
    }
    lua_setiuservalue(L, 1, 1);
    return 0;
}
static int part_count(lua_State *L) { lua_pushinteger(L, check_part(L)->count); return 1; }
static int part_clear(lua_State *L) { kb_particles_clear(check_part(L)); return 0; }

/* ------------------------------------------------------------------ input */
static int l_btn(lua_State *L) { lua_pushboolean(L, kb_btn(btnarg(L, 1))); return 1; }
static int l_btnp(lua_State *L) { lua_pushboolean(L, kb_btnp(btnarg(L, 1))); return 1; }
static int l_btnr(lua_State *L) { lua_pushboolean(L, kb_btnr(btnarg(L, 1))); return 1; }
static int l_btnrep(lua_State *L) { lua_pushboolean(L, kb_btn_repeat(btnarg(L, 1))); return 1; }

/* ------------------------------------------------------------------ audio */
static void push_sound(lua_State *L, kb_sound *s) {
    size_t bytes = (size_t)s->frames * s->channels * sizeof(int16_t) + sizeof *s;
    if (!ext_fits(L, bytes)) { kb_sound_free(s); oom(L, "sound"); }
    ud_sound *u = lua_newuserdatauv(L, sizeof *u, 0);
    u->own = own(L, s, free_sound, bytes);
    u->snd = s;
    luaL_setmetatable(L, T_SOUND);
}
static kb_sound *check_sound(lua_State *L, int i) {
    ud_sound *u = OBJECT(L, i, SOUND);
    if (!u->snd) luaL_argerror(L, i, "sound already freed");
    return u->snd;
}
static int l_sound(lua_State *L) {
    kb_lua *K = self(L);
    const char *path = luaL_checkstring(L, 1);
    char err[160];
    kb_sound *s = kb_rt_load_sound(K->cart, path, err, sizeof err);
    if (!s) return luaL_error(L, "kb.sound(\"%s\"): %s", path, err);
    push_sound(L, s);
    return 1;
}
static kb_wave wavearg(lua_State *L, int i) {
    static const char *const n[] = { "square", "triangle", "saw", "sine", "noise", NULL };
    return (kb_wave)luaL_checkoption(L, i, NULL, n);
}
static int l_tone(lua_State *L) {
    kb_wave w = wavearg(L, 1);
    float f = fval(L, 2), d = fval(L, 3), v = optfval(L, 4, 0.5f);
    if (f < 20 || f > 20000 || d <= 0 || d > 10 || v < 0 || v > 1) luaL_error(L, "kb.tone: frequency 20..20000 Hz, duration 0..10 s, volume 0..1");
    kb_sound *s = kb_sound_tone(w, f, d, v);
    if (!s) luaL_error(L, "kb.tone: out of memory");
    push_sound(L, s);
    return 1;
}
static int l_sweep(lua_State *L) {
    kb_wave w = wavearg(L, 1);
    float f0 = fval(L, 2), f1 = fval(L, 3), d = fval(L, 4), v = optfval(L, 5, 0.5f);
    if (f0 < 20 || f0 > 20000 || f1 < 20 || f1 > 20000 || d <= 0 || d > 10 || v < 0 || v > 1) luaL_error(L, "kb.sweep: frequencies 20..20000 Hz, duration 0..10 s, volume 0..1");
    kb_sound *s = kb_sound_sweep(w, f0, f1, d, v);
    if (!s) luaL_error(L, "kb.sweep: out of memory");
    push_sound(L, s);
    return 1;
}
static float unit(lua_State *L, int i, float def, float lo, float hi, const char *what) {
    float v = optfval(L, i, def);
    if (v < lo || v > hi) luaL_argerror(L, i, what);
    return v;
}
static int sound_play(lua_State *L) {
    kb_sound *s = check_sound(L, 1);
    float vol = unit(L, 2, 1.0f, 0, 1, "volume is 0..1"), pan = unit(L, 3, 0.0f, -1, 1, "pan is -1..1");
    bool loop = lua_toboolean(L, 4);
    kb_voice v = kb_audio_play(s, KB_BUS_SFX, vol, pan, loop);
    if (v) {   /* keep the sound alive while its voice plays (see prune_voices) */
        lua_getfield(L, LUA_REGISTRYINDEX, "kb.voices");
        lua_pushvalue(L, 1);
        lua_rawseti(L, -2, (lua_Integer)v);
        lua_pop(L, 1);
    }
    lua_pushinteger(L, (lua_Integer)v);
    return 1;
}
/* snd:loop(from, to): a looping play repeats only that part (seconds), after playing what comes before it once;
 * snd:loop() loops the whole sound again */
static int sound_loop(lua_State *L) {
    kb_sound *s = check_sound(L, 1);
    if (lua_isnoneornil(L, 2)) {
        kb_audio__lock();   /* the sound may be playing */
        s->loop_start = s->loop_end = 0;
        kb_audio__unlock();
        return 0;
    }
    double len = (double)s->frames / (double)s->rate, a = luaL_checknumber(L, 2), b = luaL_optnumber(L, 3, len);
    if (!(a >= 0) || !(b > a) || b > len + 1e-9) luaL_argerror(L, 2, "the loop is from 0 .. to the sound's length, from before to");
    uint32_t fa = (uint32_t)(a * s->rate + 0.5), fb = (uint32_t)(b * s->rate + 0.5);
    if (fb > s->frames) fb = s->frames;
    if (fb <= fa) fb = fa + 1 <= s->frames ? fa + 1 : s->frames;
    kb_audio__lock();
    s->loop_start = fa;
    s->loop_end = fb;
    kb_audio__unlock();
    return 0;
}
static int sound_length(lua_State *L) { kb_sound *s = check_sound(L, 1); lua_pushnumber(L, (double)s->frames / (double)s->rate); return 1; }
static void song_off(lua_State *L) {
    kb_song_stop();
    lua_pushnil(L);
    lua_setfield(L, LUA_REGISTRYINDEX, "kb.song");
}
static int l_music(lua_State *L) {
    kb_lua *K = self(L);
    if (K->music) kb_audio_stop(K->music);
    K->music = 0;
    song_off(L);   /* one music at a time: a sound or a song */
    lua_pushnil(L);
    lua_setfield(L, LUA_REGISTRYINDEX, "kb.music");
    if (lua_isnoneornil(L, 1)) return 0;
    kb_sound *s = check_sound(L, 1);
    float vol = unit(L, 2, 1.0f, 0, 1, "volume is 0..1");
    lua_pushvalue(L, 1);
    lua_setfield(L, LUA_REGISTRYINDEX, "kb.music");
    K->music = kb_audio_play(s, KB_BUS_MUSIC, vol, 0, true);
    return 0;
}
/* songs: notes played by the engine's synthesiser (kb_song.h) */
static int l_song(lua_State *L) {
    kb_lua *K = self(L);
    const char *path = luaL_checkstring(L, 1);
    char err[200];
    kb_song *s = kb_rt_load_song(K->cart, path, err, sizeof err);
    if (!s) return luaL_error(L, "kb.song(\"%s\"): %s", path, err);
    size_t bytes = sizeof *s;
    for (int k = 0; k < s->ntracks; k++) {
        bytes += (size_t)s->track[k].nnotes * sizeof(kb_song_note);
        if (s->owned[k]) bytes += (size_t)s->owned[k]->frames * s->owned[k]->channels * sizeof(int16_t);
    }
    if (!ext_fits(L, bytes)) { kb_song_free(s); oom(L, "song"); }
    ud_song *u = lua_newuserdatauv(L, sizeof *u, 0);
    u->own = own(L, s, free_song, bytes);
    u->song = s;
    luaL_setmetatable(L, T_SONG);
    return 1;
}
static kb_song *check_song(lua_State *L, int i) {
    ud_song *u = OBJECT(L, i, SONG);
    if (!u->song) luaL_argerror(L, i, "song already freed");
    return u->song;
}
static int song_play(lua_State *L) {
    kb_lua *K = self(L);
    kb_song *s = check_song(L, 1);
    float vol = unit(L, 2, 1.0f, 0, 1, "volume is 0..1");
    double beat = luaL_optnumber(L, 3, 0);
    if (!(beat >= 0) || beat > kb_song_beats(s)) luaL_argerror(L, 3, "the beat to start from is 0 .. the song's length");
    if (K->music) kb_audio_stop(K->music);
    K->music = 0;
    lua_pushnil(L);
    lua_setfield(L, LUA_REGISTRYINDEX, "kb.music");
    lua_pushvalue(L, 1);   /* kept alive while it plays */
    lua_setfield(L, LUA_REGISTRYINDEX, "kb.song");
    kb_song_play(s, vol, beat);
    return 0;
}
static int song_length(lua_State *L) { lua_pushnumber(L, kb_song_beats(check_song(L, 1))); return 1; }
static int song_seconds(lua_State *L) {
    kb_song *s = check_song(L, 1);
    lua_pushnumber(L, kb_song_seconds_at(s, luaL_optnumber(L, 2, kb_song_beats(s))));
    return 1;
}
static int song_bpm(lua_State *L) { lua_pushnumber(L, check_song(L, 1)->bpm); return 1; }
static int song_marker(lua_State *L) {
    kb_song *s = check_song(L, 1);
    int m = kb_song_find_marker(s, luaL_checkstring(L, 2));
    if (m < 0) lua_pushnil(L);
    else lua_pushnumber(L, (double)s->marker[m].tick / KB_SONG_PPQ);
    return 1;
}
/* song:notes(track number or name): every note of it, { beat, length, pitch, vel }, in order; nil when there is no such track */
static int song_notes(lua_State *L) {
    kb_song *s = check_song(L, 1);
    int k = -1;
    if (lua_type(L, 2) == LUA_TNUMBER) k = ival(L, 2) - 1;
    else {
        const char *nm = luaL_checkstring(L, 2);
        for (int i = 0; i < s->ntracks && k < 0; i++) if (!strcmp(s->track[i].name, nm)) k = i;
    }
    if (k < 0 || k >= s->ntracks) { lua_pushnil(L); return 1; }
    const kb_song_track *t = &s->track[k];
    lua_createtable(L, t->nnotes, 0);
    for (int i = 0; i < t->nnotes; i++) {
        lua_createtable(L, 0, 4);
        lua_pushnumber(L, (double)t->notes[i].start / KB_SONG_PPQ); lua_setfield(L, -2, "beat");
        lua_pushnumber(L, (double)t->notes[i].len / KB_SONG_PPQ); lua_setfield(L, -2, "length");
        lua_pushinteger(L, t->notes[i].pitch); lua_setfield(L, -2, "pitch");
        lua_pushinteger(L, t->notes[i].vel); lua_setfield(L, -2, "vel");
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}
static int song_tracks(lua_State *L) { lua_pushinteger(L, check_song(L, 1)->ntracks); return 1; }
static int l_song_stop(lua_State *L) { song_off(L); return 0; }
static int l_song_playing(lua_State *L) { lua_pushboolean(L, kb_song_playing()); return 1; }
static int l_song_beat(lua_State *L) {
    double b = kb_song_beat();
    if (b < 0) lua_pushnil(L);
    else lua_pushnumber(L, b);
    return 1;
}
static int l_song_tempo(lua_State *L) {
    if (!lua_isnoneornil(L, 1)) {
        double bpm = luaL_checknumber(L, 1);
        if (bpm != 0 && (bpm < 20 || bpm > 400)) luaL_argerror(L, 1, "beats a minute are 20..400 (0: the song's own)");
        kb_song_set_tempo((float)bpm);
    }
    lua_pushnumber(L, kb_song_tempo());
    return 1;
}
static int l_song_mute(lua_State *L) {
    lua_Integer t = luaL_checkinteger(L, 1);
    if (t < 1 || t > KB_SONG_TRACKS) luaL_argerror(L, 1, "tracks are 1..8");
    kb_song_mute((int)t - 1, lua_isnone(L, 2) ? true : lua_toboolean(L, 2));
    return 0;
}
static int l_song_jump(lua_State *L) {
    if (lua_type(L, 1) == LUA_TSTRING) { lua_pushboolean(L, kb_song_jump_marker(lua_tostring(L, 1))); return 1; }
    double b = luaL_checknumber(L, 1);
    if (!(b >= 0)) luaL_argerror(L, 1, "a beat is 0 or more");
    kb_song_jump(b);
    lua_pushboolean(L, kb_song_playing());
    return 1;
}
static int l_song_volume(lua_State *L) { kb_song_set_volume(unit(L, 1, 1.0f, 0, 1, "volume is 0..1")); return 0; }

static int l_stop(lua_State *L) {
    if (lua_isnoneornil(L, 1)) { kb_audio_stop_bus(KB_BUS_SFX); return 0; }
    kb_audio_stop((kb_voice)luaL_checkinteger(L, 1));
    return 0;
}
static int l_playing(lua_State *L) { lua_pushboolean(L, kb_audio_is_playing((kb_voice)luaL_checkinteger(L, 1))); return 1; }

/* ------------------------------------------------------------------ files, saves, misc */
static int l_read(lua_State *L) {
    kb_lua *K = self(L);
    const char *path = luaL_checkstring(L, 1);
    uint8_t *data;
    size_t len;
    char err[160];
    if (!kb_cart_read(K->cart, path, &data, &len, err, sizeof err)) return luaL_error(L, "kb.read(\"%s\"): %s", path, err);
    if (!ext_fits(L, len)) { free(data); oom(L, "kb.read"); }
    lua_pushlstring(L, (const char *)data, len);
    free(data);
    return 1;
}
static int l_exists(lua_State *L) { lua_pushboolean(L, kb_cart_exists(self(L)->cart, luaL_checkstring(L, 1))); return 1; }
static int l_save(lua_State *L) {
    kb_lua *K = self(L);
    size_t len;
    const char *s = luaL_checklstring(L, 1, &len);
    if (len > KB_SAVE_MAX_BYTES) luaL_error(L, "kb.save: at most %d KB", KB_SAVE_MAX_BYTES / 1024);
    if (!K->has_save_dir) { lua_pushboolean(L, 0); return 1; }
    char err[160];
    bool ok = kb_rt_save(K->save_dir, kb_cart_info(K->cart)->id, s, len, err, sizeof err);
    if (!ok) kb_log(KB_LOG_WARN, "%s: save failed: %s", kb_cart_info(K->cart)->id, err);
    lua_pushboolean(L, ok);
    return 1;
}
static int l_load(lua_State *L) {
    kb_lua *K = self(L);
    size_t len;
    char *d = K->has_save_dir ? kb_rt_load_save(K->save_dir, kb_cart_info(K->cart)->id, &len) : NULL;
    if (!d) { lua_pushnil(L); return 1; }
    if (!ext_fits(L, len)) { free(d); oom(L, "kb.load"); }
    lua_pushlstring(L, d, len);
    free(d);
    return 1;
}
static int l_log(lua_State *L) {
    kb_lua *K = self(L);
    int n = lua_gettop(L);   /* before luaL_buffinit, which may push a placeholder */
    luaL_Buffer b;
    luaL_buffinit(L, &b);
    for (int i = 1; i <= n; i++) {
        if (i > 1) luaL_addchar(&b, ' ');
        luaL_tolstring(L, i, NULL);
        luaL_addvalue(&b);
    }
    luaL_pushresult(&b);
    kb_log(KB_LOG_INFO, "[%s] %.400s", kb_cart_info(K->cart)->id, lua_tostring(L, -1));
    return 0;
}
static int l_quit(lua_State *L) { self(L)->quit = true; return 0; }
static int l_frame(lua_State *L) { lua_pushinteger(L, (lua_Integer)self(L)->ticks); return 1; }
static int l_time(lua_State *L) { lua_pushnumber(L, (double)self(L)->ticks / 60.0); return 1; }
/* kb.perf(): how hard the console is working. Timing differs between machines and runs, so a game should only
 * show it (or let the player pick a detail level from it), never let it change what happens in the game. */
static int l_perf(lua_State *L) {
    const kb_stats *st = kb_get_stats();
    lua_createtable(L, 0, 4);
    lua_pushnumber(L, st->fps); lua_setfield(L, -2, "fps");
    lua_pushnumber(L, st->frame_ms); lua_setfield(L, -2, "frame_ms");
    lua_pushnumber(L, st->frame_ms_avg); lua_setfield(L, -2, "avg_ms");
    lua_pushinteger(L, (lua_Integer)st->dropped_ticks); lua_setfield(L, -2, "dropped");
    return 1;
}
static int l_rnd(lua_State *L) { lua_pushnumber(L, kb_rng_float(&self(L)->rng) * (lua_isnoneornil(L, 1) ? 1.0 : (double)fval(L, 1))); return 1; }
static int l_rndi(lua_State *L) { lua_pushinteger(L, kb_rng_range(&self(L)->rng, ival(L, 1), ival(L, 2))); return 1; }
static int l_seed(lua_State *L) { kb_rng_seed(&self(L)->rng, (uint64_t)luaL_checkinteger(L, 1)); return 0; }
static int l_info(lua_State *L) {
    const kb_cart_manifest *m = kb_cart_info(self(L)->cart);
    lua_createtable(L, 0, 5);
    lua_pushstring(L, m->id); lua_setfield(L, -2, "id");
    lua_pushstring(L, m->name); lua_setfield(L, -2, "name");
    lua_pushstring(L, m->version); lua_setfield(L, -2, "version");
    lua_pushstring(L, m->developer); lua_setfield(L, -2, "developer");
    lua_pushstring(L, KB_VERSION_STRING); lua_setfield(L, -2, "engine");
    return 1;
}

/* ------------------------------------------------------------------ sandboxed base functions */
static int l_require(lua_State *L) {
    kb_lua *K = self(L);
    const char *name = luaL_checkstring(L, 1);
    char rel[KB_CART_MAX_PATH + 1];
    size_t nl = strlen(name);
    if (nl == 0 || nl > 80) return luaL_error(L, "require: bad module name");
    for (size_t i = 0; i < nl; i++) {
        char c = name[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.'))
            return luaL_error(L, "require: module names use letters, digits, '_' and '.' (\"%s\")", name);
    }
    int w = snprintf(rel, sizeof rel, "%s%s%s.lua", K->base_dir, K->base_dir[0] ? "/" : "", name);
    if (w < 0 || (size_t)w >= sizeof rel) return luaL_error(L, "require: name too long");
    for (char *p = rel + strlen(K->base_dir); *p && p < rel + w - 4; p++) if (*p == '.') *p = '/';
    if (!kb_cart_path_ok(rel)) return luaL_error(L, "require: bad module name \"%s\"", name);
    lua_getfield(L, LUA_REGISTRYINDEX, "kb.loaded");
    lua_getfield(L, -1, rel);
    if (!lua_isnil(L, -1)) return 1;
    lua_pop(L, 1);
    /* mark as loading to catch require cycles */
    lua_getfield(L, LUA_REGISTRYINDEX, "kb.loading");
    lua_getfield(L, -1, rel);
    if (lua_toboolean(L, -1)) return luaL_error(L, "require: \"%s\" requires itself (loop)", name);
    lua_pop(L, 1);
    lua_pushboolean(L, 1);
    lua_setfield(L, -2, rel);
    lua_pop(L, 1);
    uint8_t *src;
    size_t len;
    char err[160];
    if (!kb_cart_read(K->cart, rel, &src, &len, err, sizeof err)) return luaL_error(L, "require \"%s\": %s", name, err);
    char chunk[KB_CART_MAX_PATH + 2];
    snprintf(chunk, sizeof chunk, "@%s", rel);
    int st = luaL_loadbufferx(L, (const char *)src, len, chunk, "t");
    free(src);
    if (st != LUA_OK) return lua_error(L);
    lua_pushstring(L, name);
    lua_call(L, 1, 1);
    if (lua_isnil(L, -1)) { lua_pop(L, 1); lua_pushboolean(L, 1); }
    lua_pushvalue(L, -1);
    lua_setfield(L, -3, rel);   /* kb.loaded[rel] = result */
    lua_getfield(L, LUA_REGISTRYINDEX, "kb.loading");
    lua_pushnil(L);
    lua_setfield(L, -2, rel);
    lua_pop(L, 1);
    return 1;
}

static int l_load_text(lua_State *L) {
    size_t len;
    const char *s = luaL_checklstring(L, 1, &len);   /* text chunks only: no reader functions, no bytecode */
    const char *name = luaL_optstring(L, 2, "=(load)");
    int env = !lua_isnone(L, 4) ? 4 : 0;
    if (luaL_loadbufferx(L, s, len, name, "t") != LUA_OK) {
        luaL_pushfail(L);
        lua_insert(L, -2);
        return 2;
    }
    if (env) {
        lua_pushvalue(L, env);
        if (!lua_setupvalue(L, -2, 1)) lua_pop(L, 1);
    }
    return 1;
}

/* Functions of Lua's table library that run through as many places as they are told to, inside C where nothing counts:
 * table.move({}, 1, 1 << 62, 1) would never come back. What they are about to do is charged to the callback first. */
static void charge(lua_State *L, lua_Unsigned n) {
    kb_lua *K = self(L);
    n /= TICK;
    if (n < 100) return;   /* small ones cost nothing much, and are not worth counting */
    if (n > K->limit) n = K->limit;
    K->count += (uint32_t)n;
    if (K->count >= K->limit) { K->count = K->limit; tick(L); }
}
static int guarded(lua_State *L) { return lua_tocfunction(L, lua_upvalueindex(1))(L); }
static int guarded_move(lua_State *L) {
    int a, b;
    const lua_Integer f = lua_tointegerx(L, 2, &a), e = lua_tointegerx(L, 3, &b);
    if (a && b && e >= f) charge(L, (lua_Unsigned)e - (lua_Unsigned)f);
    return guarded(L);
}
static int guarded_len(lua_State *L) {   /* without __len a table is as long as it is, and that has cost memory */
    if (lua_istable(L, 1) && luaL_getmetafield(L, 1, "__len") != LUA_TNIL) {
        lua_pop(L, 1);
        const lua_Integer n = luaL_len(L, 1);
        if (n > 0) charge(L, (lua_Unsigned)n);
    }
    return guarded(L);
}
static void guard_table_library(lua_State *L) {
    static const struct { const char *name; lua_CFunction f; } g[] = {
        { "move", guarded_move }, { "insert", guarded_len }, { "remove", guarded_len }, { "sort", guarded_len } };
    lua_getglobal(L, "table");
    for (size_t i = 0; i < sizeof g / sizeof g[0]; i++) {
        lua_getfield(L, -1, g[i].name);
        lua_pushcclosure(L, g[i].f, 1);
        lua_setfield(L, -2, g[i].name);
    }
    lua_pop(L, 1);
}

static int l_collectgarbage(lua_State *L) {
    static const char *const opts[] = { "collect", "count", "step", "isrunning", NULL };
    int o = luaL_checkoption(L, 1, "collect", opts);
    switch (o) {
    case 0: lua_gc(L, LUA_GCCOLLECT); lua_pushinteger(L, 0); return 1;
    case 1: { int k = lua_gc(L, LUA_GCCOUNT), b = lua_gc(L, LUA_GCCOUNTB); lua_pushnumber(L, (lua_Number)k + (lua_Number)b / 1024.0); return 1; }
    case 2: lua_pushboolean(L, lua_gc(L, LUA_GCSTEP, 0)); return 1;
    default: lua_pushboolean(L, lua_gc(L, LUA_GCISRUNNING)); return 1;
    }
}

/* ------------------------------------------------------------------ 3D */
#define T_MESH "kb.Mesh"
#define T_MAT  "kb.Material"
#define T_M4   "kb.Mat4"

typedef struct { kb3d_mesh *m; owned *own; kb_vec3 box[2]; } ud_mesh;   /* box: its bounds (a mesh never changes) */
typedef struct { kb3d_material m; kb3d_shade_lut lut; } ud_mat;
typedef struct { kb_mat4 m; } ud_m4;

static kb3d_mesh *check_mesh(lua_State *L, int i) {
    ud_mesh *u = OBJECT(L, i, MESH);
    if (!u->m) luaL_argerror(L, i, "mesh already freed");
    return u->m;
}
static int mesh_gc(lua_State *L) { ud_mesh *u = OBJECT(L, 1, MESH); if (u->m) give_back(self(L), u->own); u->m = NULL; return 0; }
static void push_mesh(lua_State *L, kb3d_mesh *m, const char *what) {
    if (!m) { luaL_error(L, "%s: could not make the mesh (sizes out of range, or out of memory)", what); return; }
    size_t bytes = (size_t)m->nv * sizeof(kb3d_vertex) + (size_t)m->ntri * 3 * sizeof(uint16_t) + sizeof *m;
    if (!ext_fits(L, bytes)) { kb3d_mesh_free(m); oom(L, what); }
    ud_mesh *u = lua_newuserdatauv(L, sizeof *u, 0);
    u->own = own(L, m, free_mesh, bytes);
    u->m = m;
    kb3d_mesh_bounds(m, &u->box[0], &u->box[1]);
    luaL_setmetatable(L, T_MESH);
}
static int sh_cube(lua_State *L) { push_mesh(L, kb3d_mesh_cube(optfval(L, 1, 1.0f)), "kb.shape.cube"); return 1; }
static int sh_plane(lua_State *L) { push_mesh(L, kb3d_mesh_plane(optfval(L, 1, 1.0f), optfval(L, 2, optfval(L, 1, 1.0f)), optfval(L, 3, 1.0f)), "kb.shape.plane"); return 1; }
static int sh_sphere(lua_State *L) {
    int seg = optival(L, 2, 16), rings = optival(L, 3, 12);
    if (seg < 3 || seg > 128 || rings < 2 || rings > 128) luaL_error(L, "kb.shape.sphere: 3..128 segments, 2..128 rings");
    push_mesh(L, kb3d_mesh_sphere(optfval(L, 1, 0.5f), seg, rings), "kb.shape.sphere");
    return 1;
}
static int sh_torus(lua_State *L) {
    int seg = optival(L, 3, 24), sides = optival(L, 4, 12);
    if (seg < 3 || seg > 128 || sides < 3 || sides > 128) luaL_error(L, "kb.shape.torus: 3..128 segments and sides");
    push_mesh(L, kb3d_mesh_torus(optfval(L, 1, 1.0f), optfval(L, 2, 0.3f), seg, sides), "kb.shape.torus");
    return 1;
}
static int sh_teapot(lua_State *L) {
    int d = optival(L, 1, 6);
    if (d < 2 || d > 10) luaL_argerror(L, 1, "teapot detail is 2..10");
    push_mesh(L, kb3d_mesh_teapot(d), "kb.shape.teapot");
    return 1;
}
static int l_model(lua_State *L) {
    kb_lua *K = self(L);
    const char *path = luaL_checkstring(L, 1);
    uint8_t *d;
    size_t n;
    char err[160];
    if (!kb_cart_read(K->cart, path, &d, &n, err, sizeof err)) return luaL_error(L, "kb.model(\"%s\"): %s", path, err);
    kb3d_mesh *m = kb3d_mesh_load_obj((const char *)d, n, err, sizeof err);
    free(d);
    if (!m) return luaL_error(L, "kb.model(\"%s\"): %s", path, err);
    push_mesh(L, m, "kb.model");
    return 1;
}
static float num_at(lua_State *L, int t, int i, float def) {
    lua_rawgeti(L, t, i);
    float v = lua_isnil(L, -1) ? def : (float)lua_tonumber(L, -1);
    if (!isfinite(v)) v = def;
    lua_pop(L, 1);
    return v;
}
static float num_field(lua_State *L, int t, const char *k, float def) {
    lua_getfield(L, t, k);
    float v = lua_isnil(L, -1) ? def : (float)lua_tonumber(L, -1);
    if (!isfinite(v)) v = def;
    lua_pop(L, 1);
    return v;
}
/* the settings kb.d3.draw() looks for in its table, every time: their names as Lua's own strings, made once */
enum { KEY_X, KEY_Y, KEY_Z, KEY_RX, KEY_RY, KEY_RZ, KEY_S, KEY_SX, KEY_SY, KEY_SZ, KEY_COUNT };
static const char *const KEY_NAME[KEY_COUNT] = { "x", "y", "z", "rx", "ry", "rz", "s", "sx", "sy", "sz" };
static float key_num(lua_State *L, int t, int key, float def) {   /* num_field(L, t, KEY_NAME[key], def) */
    const Table *h = hvalue(arg_at(L, t));
    const TValue *v = luaH_getshortstr((Table *)h, (TString *)self(L)->key[key]);
    if (ttisfloat(v)) { const float f = (float)fltvalue(v); return isfinite(f) ? f : def; }
    if (ttisinteger(v)) return (float)ivalue(v);
    if (isempty(v) && !h->metatable) return def;
    return num_field(L, t, KEY_NAME[key], def);
}
/* kb.new_mesh({ {x,y,z [,u,v]} or {x=,y=,z=,u=,v=,nx=,ny=,nz=} ... }, { {1,2,3}, ... }) */
static int l_new_mesh(lua_State *L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    luaL_checktype(L, 2, LUA_TTABLE);
    int nv = (int)lua_rawlen(L, 1), nt = (int)lua_rawlen(L, 2);
    if (nv < 3 || nv > 65535 || nt < 1 || nt > KB3D_OBJ_MAX_TRIANGLES) luaL_error(L, "kb.new_mesh: 3..65535 vertices and 1..%d triangles", KB3D_OBJ_MAX_TRIANGLES);
    kb3d_mesh *m = kb3d_mesh_new(nv, nt);
    if (!m) oom(L, "kb.new_mesh");
    push_mesh(L, m, "kb.new_mesh");   /* from here on Lua frees it: a vertex's own metatable can raise an error below */
    ud_mesh *u = lua_touserdata(L, -1);
    bool normals = true;
    for (int i = 0; i < nv; i++) {
        lua_rawgeti(L, 1, i + 1);
        int t = lua_gettop(L);
        if (!lua_istable(L, t)) return luaL_error(L, "kb.new_mesh: vertex %d is not a table", i + 1);
        kb3d_vertex *v = &m->v[i];
        v->p = kb_v3(num_field(L, t, "x", num_at(L, t, 1, 0)), num_field(L, t, "y", num_at(L, t, 2, 0)), num_field(L, t, "z", num_at(L, t, 3, 0)));
        v->u = num_field(L, t, "u", num_at(L, t, 4, 0));
        v->v = num_field(L, t, "v", num_at(L, t, 5, 0));
        lua_getfield(L, t, "nx");
        bool has_n = !lua_isnil(L, -1);
        lua_pop(L, 1);
        if (has_n) v->n = kb_v3_norm(kb_v3(num_field(L, t, "nx", 0), num_field(L, t, "ny", 1), num_field(L, t, "nz", 0)));
        else normals = false;
        lua_pop(L, 1);
    }
    for (int i = 0; i < nt; i++) {
        lua_rawgeti(L, 2, i + 1);
        int t = lua_gettop(L);
        for (int k = 0; k < 3; k++) {
            int ok = 0;
            if (lua_istable(L, t)) { lua_rawgeti(L, t, k + 1); }
            else lua_pushnil(L);
            lua_Integer ix = lua_tointegerx(L, -1, &ok);
            lua_pop(L, 1);
            if (!ok || ix < 1 || ix > nv) return luaL_error(L, "kb.new_mesh: triangle %d uses a vertex that does not exist", i + 1);
            m->idx[i * 3 + k] = (uint16_t)(ix - 1);
        }
        lua_pop(L, 1);
    }
    if (!normals) kb3d_mesh_compute_normals(m);
    kb3d_mesh_bounds(m, &u->box[0], &u->box[1]);
    return 1;
}
static int mesh_counts(lua_State *L) { kb3d_mesh *m = check_mesh(L, 1); lua_pushinteger(L, m->nv); lua_pushinteger(L, m->ntri); return 2; }
static int mesh_bounds(lua_State *L) {
    kb_vec3 a, b;
    kb3d_mesh_bounds(check_mesh(L, 1), &a, &b);
    lua_pushnumber(L, a.x); lua_pushnumber(L, a.y); lua_pushnumber(L, a.z);
    lua_pushnumber(L, b.x); lua_pushnumber(L, b.y); lua_pushnumber(L, b.z);
    return 6;
}

/* kb.material{ color = c | colors = {lo, hi}, texture = img, steps = n, flat, two_sided, unlit, dither, lut } */
static bool bool_field(lua_State *L, int t, const char *k, bool def) {
    lua_getfield(L, t, k);
    bool v = lua_isnil(L, -1) ? def : lua_toboolean(L, -1);
    lua_pop(L, 1);
    return v;
}
static int l_material(lua_State *L) {
    if (lua_isnoneornil(L, 1)) { lua_settop(L, 0); lua_newtable(L); }
    luaL_checktype(L, 1, LUA_TTABLE);
    static const char *const known[] = { "color", "colors", "texture", "steps", "floor", "flat", "two_sided", "unlit", "dither", "lut", NULL };
    known_fields(L, 1, "kb.material", known);
    ud_mat *u = lua_newuserdatauv(L, sizeof *u, 1);
    int ui = lua_gettop(L);
    u->m = kb3d_material_ramp(1, 4);
    lua_getfield(L, 1, "colors");
    if (lua_istable(L, -1)) {
        lua_rawgeti(L, -1, 1); kb_color lo = colarg(L, lua_gettop(L), false); lua_pop(L, 1);
        lua_rawgeti(L, -1, 2); kb_color hi = colarg(L, lua_gettop(L), false); lua_pop(L, 1);
        if (hi < lo) luaL_error(L, "kb.material: colors = {dark, light} with dark <= light");
        u->m = kb3d_material_ramp(lo, hi);
    } else if (!lua_isnil(L, -1)) luaL_error(L, "kb.material: colors must be {dark, light}");
    lua_pop(L, 1);
    lua_getfield(L, 1, "color");
    if (!lua_isnil(L, -1)) { kb_color c = colarg(L, lua_gettop(L), false); u->m = kb3d_material_ramp(c, c); }
    lua_pop(L, 1);
    lua_getfield(L, 1, "texture");
    if (!lua_isnil(L, -1)) {
        u->m.texture = check_image(L, lua_gettop(L));
        u->m.ramp_lo = 0;
        lua_pushvalue(L, -1);
        lua_setiuservalue(L, ui, 1);   /* the material keeps its texture alive */
    }
    lua_pop(L, 1);
    float steps = num_field(L, 1, "steps", 3.0f);
    if (steps < 0 || steps > KB3D_MAX_STEPS) luaL_error(L, "kb.material: steps is 0..%d", KB3D_MAX_STEPS);
    u->m.tex_steps = steps;
    lua_getfield(L, 1, "floor");
    if (!lua_isnil(L, -1)) u->m.ramp_lo = colarg(L, lua_gettop(L), false);
    lua_pop(L, 1);
    u->m.flat = bool_field(L, 1, "flat", false);
    u->m.two_sided = bool_field(L, 1, "two_sided", false);
    u->m.unlit = bool_field(L, 1, "unlit", false);
    u->m.no_dither = !bool_field(L, 1, "dither", true);
    /* lut = { {5 colours for the darkest level}, ..., {5 colours for full light} } */
    lua_getfield(L, 1, "lut");
    if (!lua_isnil(L, -1)) {
        int t = lua_gettop(L);
        luaL_argcheck(L, lua_istable(L, t), 1, "lut must be a list of levels");
        int n = (int)lua_rawlen(L, t);
        if (n < 1 || n > KB3D_MAX_STEPS + 1) luaL_error(L, "kb.material: a lut has 1..%d levels (dark to light)", KB3D_MAX_STEPS + 1);
        memset(&u->lut, 0, sizeof u->lut);
        u->lut.steps = (uint8_t)(n - 1);
        for (int k = 0; k < n; k++) {
            lua_rawgeti(L, t, k + 1);
            int lv = lua_gettop(L);
            if (lua_isinteger(L, lv)) {   /* one colour for the whole level */
                kb_color c = colarg(L, lv, false);
                for (int col = 0; col < KB_PALETTE_SIZE; col++) u->lut.out[k][col] = c;
            } else {
                if (!lua_istable(L, lv) || lua_rawlen(L, lv) != KB_PALETTE_SIZE) luaL_error(L, "kb.material: each lut level is a colour or a list of 5 colours");
                for (int col = 0; col < KB_PALETTE_SIZE; col++) {
                    lua_rawgeti(L, lv, col + 1);
                    u->lut.out[k][col] = colarg(L, lua_gettop(L), false);
                    lua_pop(L, 1);
                }
            }
            lua_pop(L, 1);
        }
        u->m.lut = &u->lut;   /* the userdata never moves, so the pointer stays valid */
    }
    lua_pop(L, 1);
    lua_settop(L, ui);
    luaL_setmetatable(L, T_MAT);
    return 1;
}

/* ---- matrices ---- */
static kb_mat4 *check_m4(lua_State *L, int i) { return &((ud_m4 *)OBJECT(L, i, M4))->m; }
static kb_mat4 *push_m4(lua_State *L, kb_mat4 m) {
    ud_m4 *u = lua_newuserdatauv(L, sizeof *u, 0);
    u->m = m;
    luaL_setmetatable(L, T_M4);
    return &u->m;
}
static kb_mat4 transform_of(float x, float y, float z, float rx, float ry, float rz, float sx, float sy, float sz) {
    kb_mat4 T = kb_m4_translate(x, y, z), Ry = kb_m4_rotate_y(ry), S = kb_m4_scale(sx, sy, sz);
    kb_mat4 a = kb_m4_mul(&T, &Ry);
    /* most things turn about one axis only: times a turn of nothing is what it was, to the last bit */
    if (rx != 0.0f) { kb_mat4 Rx = kb_m4_rotate_x(rx); a = kb_m4_mul(&a, &Rx); }
    if (rz != 0.0f) { kb_mat4 Rz = kb_m4_rotate_z(rz); a = kb_m4_mul(&a, &Rz); }
    return kb_m4_mul(&a, &S);
}
static int l_mat4(lua_State *L) { push_m4(L, kb_m4_identity()); return 1; }
static int l_transform(lua_State *L) {
    float s = optfval(L, 7, 1.0f);
    push_m4(L, transform_of(optfval(L, 1, 0), optfval(L, 2, 0), optfval(L, 3, 0), optfval(L, 4, 0), optfval(L, 5, 0), optfval(L, 6, 0), s, s, s));
    return 1;
}
static int m4_post(lua_State *L, kb_mat4 r) { kb_mat4 *m = check_m4(L, 1); *m = kb_m4_mul(m, &r); lua_settop(L, 1); return 1; }
static int m4_translate(lua_State *L) { return m4_post(L, kb_m4_translate(fval(L, 2), fval(L, 3), fval(L, 4))); }
static int m4_rotate_x(lua_State *L) { return m4_post(L, kb_m4_rotate_x(fval(L, 2))); }
static int m4_rotate_y(lua_State *L) { return m4_post(L, kb_m4_rotate_y(fval(L, 2))); }
static int m4_rotate_z(lua_State *L) { return m4_post(L, kb_m4_rotate_z(fval(L, 2))); }
static int m4_scale(lua_State *L) { float x = fval(L, 2); return m4_post(L, kb_m4_scale(x, optfval(L, 3, x), optfval(L, 4, x))); }
static int m4_reset(lua_State *L) { *check_m4(L, 1) = kb_m4_identity(); lua_settop(L, 1); return 1; }
static int m4_copy(lua_State *L) { push_m4(L, *check_m4(L, 1)); return 1; }
static int m4_mul(lua_State *L) { kb_mat4 *a = check_m4(L, 1), *b = check_m4(L, 2); push_m4(L, kb_m4_mul(a, b)); return 1; }
static int m4_point(lua_State *L) {
    kb_vec3 p = kb_m4_point(check_m4(L, 1), kb_v3(fval(L, 2), fval(L, 3), fval(L, 4)));
    lua_pushnumber(L, p.x); lua_pushnumber(L, p.y); lua_pushnumber(L, p.z);
    return 3;
}

/* ---- the 3D pass ---- */
static int d3_camera(lua_State *L) {
    kb_lua *K = self(L);
    kb_vec3 eye = kb_v3(fval(L, 1), fval(L, 2), fval(L, 3)), at = kb_v3(fval(L, 4), fval(L, 5), fval(L, 6));
    kb_vec3 up = kb_v3(optfval(L, 7, 0), optfval(L, 8, 1), optfval(L, 9, 0));
    if (kb_v3_len(kb_v3_sub(at, eye)) < 1e-6f) luaL_error(L, "kb.d3.camera: the camera and its target are in the same place");
    K->view = kb_m4_look_at(eye, at, up);
    return 0;
}
static int d3_perspective(lua_State *L) {
    float fov = optfval(L, 1, 60.0f), n = optfval(L, 2, 0.1f), f = optfval(L, 3, 100.0f);
    if (fov < 1 || fov > 170 || n <= 0 || f <= n) luaL_error(L, "kb.d3.perspective: field of view 1..170 degrees, 0 < near < far");
    self(L)->proj = kb_m4_perspective(fov * (float)KB_PI / 180.0f, 1.0f, n, f);
    return 0;
}
static int d3_ortho(lua_State *L) {
    float h = optfval(L, 1, 10.0f), n = optfval(L, 2, -100.0f), f = optfval(L, 3, 100.0f);
    if (h <= 0 || f <= n) luaL_error(L, "kb.d3.ortho: height > 0 and near < far");
    self(L)->proj = kb_m4_ortho(-h / 2, h / 2, -h / 2, h / 2, n, f);
    return 0;
}
static int d3_begin(lua_State *L) {
    kb_lua *K = self(L);
    kb3d_reset_stats();
    kb3d_begin(&K->view, &K->proj);
    K->d3_active = true;
    return 0;
}
static void need_pass(lua_State *L) { if (!self(L)->d3_active) luaL_error(L, "call kb.d3.begin() first (in draw)"); }
static int d3_viewport(lua_State *L) { kb3d_viewport(ival(L, 1), ival(L, 2), ival(L, 3), ival(L, 4)); return 0; }
static int d3_light(lua_State *L) {
    float a = optfval(L, 4, 0.25f), d = optfval(L, 5, 0.75f);
    if (a < 0 || a > 2 || d < 0 || d > 2) luaL_error(L, "kb.d3.light: ambient and diffuse are 0..2");
    kb3d_light(kb_v3(fval(L, 1), fval(L, 2), fval(L, 3)), a, d);
    return 0;
}
static int d3_fog(lua_State *L) {
    if (lua_isnoneornil(L, 1)) kb3d_fog(0, 0);
    else kb3d_fog(fval(L, 1), fval(L, 2));
    return 0;
}
static int d3_draw(lua_State *L) {
    need_pass(L);
    const ud_mesh *um = OBJECT(L, 1, MESH);
    if (!um->m) luaL_argerror(L, 1, "mesh already freed");
    ud_mat *mat = OBJECT(L, 2, MAT);
    if (mat->m.texture && !image_alive(&uvalue(arg_at(L, 2))->uv[0].uv)) luaL_argerror(L, 2, "the material's texture was already freed");
    kb_mat4 M;
    if (lua_isnoneornil(L, 3)) M = kb_m4_identity();
    else if (lua_istable(L, 3)) {
        float s = key_num(L, 3, KEY_S, 1.0f);
        M = transform_of(key_num(L, 3, KEY_X, 0), key_num(L, 3, KEY_Y, 0), key_num(L, 3, KEY_Z, 0), key_num(L, 3, KEY_RX, 0),
                         key_num(L, 3, KEY_RY, 0), key_num(L, 3, KEY_RZ, 0), key_num(L, 3, KEY_SX, s), key_num(L, 3, KEY_SY, s), key_num(L, 3, KEY_SZ, s));
    } else M = *check_m4(L, 3);
    kb3d_draw_boxed(um->m, &M, &mat->m, um->box);
    return 0;
}
static int d3_billboard(lua_State *L) {
    need_pass(L);
    kb_vec3 c = kb_v3(fval(L, 1), fval(L, 2), fval(L, 3));
    float w = fval(L, 4), h = fval(L, 5);
    const kb_surface *src;
    int sx = 0, sy = 0, sw, sh, next = 7;
    const TValue *six = arg_at(L, 6);
    ud_sheet *us = six && ttisfulluserdata(six) && uvalue(six)->metatable == self(L)->meta[OBJ_SHEET] ? (ud_sheet *)getudatamem(uvalue(six)) : NULL;
    if (us) {
        kb_sheet *sh_ = check_sheet(L, 6);
        int n = ival(L, 7);
        next = 8;
        if (n < 0 || n >= kb_sheet_count(sh_)) return 0;
        src = sh_->image;
        sx = (n % sh_->cols) * sh_->cell_w; sy = (n / sh_->cols) * sh_->cell_h; sw = sh_->cell_w; sh = sh_->cell_h;
    } else {
        src = check_image(L, 6);
        sw = src->w; sh = src->h;
    }
    float bright = optfval(L, next, 1.0f);
    kb3d_billboard(c, w, h, lua_toboolean(L, next + 1), src, sx, sy, sw, sh, bright);
    return 0;
}
static int d3_project(lua_State *L) {
    kb_lua *K = self(L);
    if (!K->d3_active) {   /* outside a pass: use the camera as set */
        kb3d_begin(&K->view, &K->proj);
        K->d3_active = true;
    }
    float sx, sy, d;
    if (!kb3d_project(kb_v3(fval(L, 1), fval(L, 2), fval(L, 3)), &sx, &sy, &d)) { lua_pushnil(L); return 1; }
    lua_pushnumber(L, sx); lua_pushnumber(L, sy); lua_pushnumber(L, d);
    return 3;
}
static int d3_stats(lua_State *L) {
    const kb3d_stats *st = kb3d_get_stats();
    lua_createtable(L, 0, 3);
    lua_pushinteger(L, st->tris_drawn); lua_setfield(L, -2, "triangles");
    lua_pushinteger(L, st->tris_culled); lua_setfield(L, -2, "culled");
    lua_pushinteger(L, st->pixels); lua_setfield(L, -2, "pixels");
    return 1;
}

static void setup_3d(lua_State *L) {   /* expects the kb table on top */
    static const luaL_Reg mesh_m[] = { { "counts", mesh_counts }, { "bounds", mesh_bounds }, { NULL, NULL } };
    static const luaL_Reg m4_m[] = { { "translate", m4_translate }, { "rotate_x", m4_rotate_x }, { "rotate_y", m4_rotate_y },
                                     { "rotate_z", m4_rotate_z }, { "scale", m4_scale }, { "reset", m4_reset }, { "copy", m4_copy },
                                     { "mul", m4_mul }, { "point", m4_point }, { NULL, NULL } };
    static const luaL_Reg none[] = { { NULL, NULL } };
    new_kind(L, OBJ_MESH, T_MESH);
    lua_newtable(L); luaL_setfuncs(L, mesh_m, 0); lua_setfield(L, -2, "__index");
    lua_pushcfunction(L, mesh_gc); lua_setfield(L, -2, "__gc");
    lua_pushboolean(L, 0); lua_setfield(L, -2, "__metatable");
    lua_pop(L, 1);
    new_kind(L, OBJ_MAT, T_MAT);
    lua_newtable(L); luaL_setfuncs(L, none, 0); lua_setfield(L, -2, "__index");
    lua_pushboolean(L, 0); lua_setfield(L, -2, "__metatable");
    lua_pop(L, 1);
    new_kind(L, OBJ_M4, T_M4);
    lua_newtable(L); luaL_setfuncs(L, m4_m, 0); lua_setfield(L, -2, "__index");
    lua_pushboolean(L, 0); lua_setfield(L, -2, "__metatable");
    lua_pop(L, 1);
    static const luaL_Reg shape[] = { { "cube", sh_cube }, { "plane", sh_plane }, { "sphere", sh_sphere }, { "torus", sh_torus },
                                      { "teapot", sh_teapot }, { NULL, NULL } };
    luaL_newlib(L, shape);
    lua_setfield(L, -2, "shape");
    static const luaL_Reg d3[] = { { "camera", d3_camera }, { "perspective", d3_perspective }, { "ortho", d3_ortho },
                                   { "begin", d3_begin }, { "viewport", d3_viewport }, { "light", d3_light }, { "fog", d3_fog },
                                   { "draw", d3_draw }, { "billboard", d3_billboard }, { "project", d3_project }, { "stats", d3_stats },
                                   { NULL, NULL } };
    luaL_newlib(L, d3);
    lua_setfield(L, -2, "d3");
    static const luaL_Reg top[] = { { "model", l_model }, { "new_mesh", l_new_mesh }, { "material", l_material },
                                    { "mat4", l_mat4 }, { "transform", l_transform }, { NULL, NULL } };
    luaL_setfuncs(L, top, 0);
}

/* ------------------------------------------------------------------ deterministic math library */
/* math.sin & co. replaced by kb_math versions so scripts compute identical bits on every platform */
static int m_sin(lua_State *L) { lua_pushnumber(L, kb_sin(luaL_checknumber(L, 1))); return 1; }
static int m_cos(lua_State *L) { lua_pushnumber(L, kb_cos(luaL_checknumber(L, 1))); return 1; }
static int m_tan(lua_State *L) { lua_pushnumber(L, kb_tan(luaL_checknumber(L, 1))); return 1; }
static int m_asin(lua_State *L) { lua_pushnumber(L, kb_asin(luaL_checknumber(L, 1))); return 1; }
static int m_acos(lua_State *L) { lua_pushnumber(L, kb_acos(luaL_checknumber(L, 1))); return 1; }
static int m_atan(lua_State *L) {
    lua_Number y = luaL_checknumber(L, 1), x = luaL_optnumber(L, 2, 1);
    lua_pushnumber(L, kb_atan2(y, x));
    return 1;
}
static int m_exp(lua_State *L) { lua_pushnumber(L, kb_exp(luaL_checknumber(L, 1))); return 1; }
static int m_log(lua_State *L) {
    lua_Number x = luaL_checknumber(L, 1), r;
    if (lua_isnoneornil(L, 2)) r = kb_ln(x);
    else {
        lua_Number b = luaL_checknumber(L, 2);
        if (b == 2.0) r = kb_log2(x);
        else if (b == 10.0) r = kb_log10(x);
        else r = kb_ln(x) / kb_ln(b);
    }
    lua_pushnumber(L, r);
    return 1;
}

/* ------------------------------------------------------------------ prelude: scenes and dispatch */
static const char PRELUDE[] =
    "local kb = ...\n"
    "local scenes, cur, cur_name, tr = {}, nil, nil, nil\n"
    "local G, rawget, pcall, type = _G, rawget, pcall, type\n"
    "local function look(name) return G[name] end\n"
    "local function global(name)\n"   /* init, update or draw; a _G that raises errors for unknown names has none */
    "  local f = rawget(G, name)\n"
    "  if f == nil then local ok, v = pcall(look, name) if ok then f = v end end\n"
    "  return type(f) == 'function' and f or nil\n"
    "end\n"
    "local function call(s, name) local f = s and s[name] if f then return f(s) end end\n"
    "local function switch(name)\n"
    "  if cur then call(cur, 'leave') end\n"
    "  cur, cur_name = scenes[name], name\n"
    "  call(cur, 'enter')\n"
    "end\n"
    "kb.scene = {}\n"
    "function kb.scene.add(name, s)\n"
    "  if type(name) ~= 'string' then error('kb.scene.add: the name must be text', 2) end\n"
    "  if type(s) ~= 'table' then error('kb.scene.add: a scene is a table of functions', 2) end\n"
    "  scenes[name] = s\n"
    "  return s\n"
    "end\n"
    "function kb.scene.go(name, opts)\n"
    "  if scenes[name] == nil then error(\"kb.scene.go: no scene called '\" .. tostring(name) .. \"'\", 2) end\n"
    "  opts = opts or {}\n"
    "  for k in pairs(opts) do if k ~= 'transition' and k ~= 'frames' and k ~= 'color' then\n"
    "    error(\"kb.scene.go: there is no setting '\" .. tostring(k) .. \"' (it knows transition, frames, color)\", 2) end end\n"
    "  local kind = opts.transition or 'dither'\n"
    "  local frames = math.floor(opts.frames or 16)\n"
    "  local color = opts.color or 0\n"
    "  kb.transition(kind, 0, color)\n"
    "  if tr and tr.name == name then return end\n"   /* already on its way there: asking again changes nothing */
    "  if kind == 'none' or frames <= 0 or cur == nil then tr = nil switch(name) return end\n"
    "  tr = { name = name, kind = kind, frames = frames, color = color, t = 0, phase = 'out' }\n"
    "end\n"
    "function kb.scene.current() return cur_name end\n"
    "local D = {}\n"
    "function D.init() local f = global('init') if f then f() end end\n"
    "function D.update()\n"
    "  if tr then\n"
    "    tr.t = tr.t + 1\n"
    "    if tr.phase == 'out' and tr.t >= tr.frames then tr.phase, tr.t = 'in', 0 switch(tr.name)\n"
    "    elseif tr.phase == 'in' and tr.t >= tr.frames then tr = nil end\n"
    "  end\n"
    "  if cur then call(cur, 'update') else local f = global('update') if f then f() end end\n"
    "end\n"
    "function D.has_scene() return cur ~= nil or tr ~= nil end\n"
    "function D.draw()\n"
    "  if cur then call(cur, 'draw') else local f = global('draw') if f then f() end end\n"
    "  if tr then\n"
    "    local a = tr.t / tr.frames\n"
    "    if tr.phase == 'in' then a = 1 - a end\n"
    "    kb.transition(tr.kind, a, tr.color)\n"
    "  end\n"
    "end\n"
    "return D\n";

/* ------------------------------------------------------------------ setup */
static void new_type(lua_State *L, int kind, const char *name, const luaL_Reg *methods, lua_CFunction gc) {
    new_kind(L, kind, name);
    lua_newtable(L);
    luaL_setfuncs(L, methods, 0);
    lua_setfield(L, -2, "__index");
    if (gc) { lua_pushcfunction(L, gc); lua_setfield(L, -2, "__gc"); }
    lua_pushstring(L, name);
    lua_setfield(L, -2, "__name");
    lua_pushboolean(L, 0);
    lua_setfield(L, -2, "__metatable");   /* scripts cannot reach or change the metatable */
    lua_pop(L, 1);
}

static int setup(lua_State *L) {
    kb_lua *K = self(L);
    luaL_requiref(L, LUA_GNAME, luaopen_base, 1);
    luaL_requiref(L, LUA_TABLIBNAME, luaopen_table, 1);
    luaL_requiref(L, LUA_STRLIBNAME, luaopen_string, 1);
    luaL_requiref(L, LUA_MATHLIBNAME, luaopen_math, 1);
    luaL_requiref(L, LUA_UTF8LIBNAME, luaopen_utf8, 1);
    luaL_requiref(L, LUA_COLIBNAME, luaopen_coroutine, 1);
    lua_settop(L, 0);
    /* trim the base library */
    static const char *const removed[] = { "dofile", "loadfile", NULL };
    for (int i = 0; removed[i]; i++) { lua_pushnil(L); lua_setglobal(L, removed[i]); }
    lua_pushcfunction(L, l_load_text); lua_setglobal(L, "load");
    lua_pushcfunction(L, l_require); lua_setglobal(L, "require");
    guard_table_library(L);
    lua_pushcfunction(L, l_collectgarbage); lua_setglobal(L, "collectgarbage");
    lua_pushcfunction(L, l_log); lua_setglobal(L, "print");
    lua_getglobal(L, "string"); lua_pushnil(L); lua_setfield(L, -2, "dump"); lua_pop(L, 1);
    /* deterministic math */
    static const luaL_Reg detmath[] = { { "sin", m_sin }, { "cos", m_cos }, { "tan", m_tan }, { "asin", m_asin }, { "acos", m_acos },
                                        { "atan", m_atan }, { "exp", m_exp }, { "log", m_log }, { NULL, NULL } };
    lua_getglobal(L, "math");
    luaL_setfuncs(L, detmath, 0);
    lua_pop(L, 1);
    /* deterministic math.random */
    lua_getglobal(L, "math"); lua_getfield(L, -1, "randomseed");
    lua_pushinteger(L, (lua_Integer)kb_rng_u32(&K->rng));
    lua_call(L, 1, 0);
    lua_pop(L, 1);
    lua_newtable(L); lua_setfield(L, LUA_REGISTRYINDEX, "kb.loaded");
    lua_newtable(L); lua_setfield(L, LUA_REGISTRYINDEX, "kb.loading");
    lua_newtable(L); lua_setfield(L, LUA_REGISTRYINDEX, "kb.voices");

    static const luaL_Reg img_m[] = {
        { "width", img_width }, { "height", img_height }, { "draw", img_draw }, { "region", img_region },
        { "scaled", img_scaled }, { "rotated", img_rotated }, { "pget", img_pget }, { "pset", img_pset }, { NULL, NULL } };
    static const luaL_Reg sheet_m[] = { { "draw", sheet_draw }, { "count", sheet_count }, { "cell_size", sheet_cell }, { NULL, NULL } };
    static const luaL_Reg anim_m[] = { { "update", anim_update }, { "frame", anim_frame }, { "done", anim_done },
                                       { "reset", anim_reset }, { "draw", anim_draw }, { NULL, NULL } };
    static const luaL_Reg map_m[] = {
        { "get", map_get }, { "set", map_set }, { "size", map_size }, { "tile_size", map_tile_size }, { "draw", map_draw },
        { "solid", map_solid }, { "show", map_show }, { "edges", map_edges }, { "solid_at", map_solid_at }, { "hits", map_hits }, { "move", map_move }, { NULL, NULL } };
    static const luaL_Reg part_m[] = { { "emit", part_emit }, { "update", part_update }, { "draw", part_draw },
                                       { "count", part_count }, { "sheet", part_sheet }, { "clear", part_clear }, { NULL, NULL } };
    static const luaL_Reg sound_m[] = { { "play", sound_play }, { "length", sound_length }, { "loop", sound_loop }, { NULL, NULL } };
    static const luaL_Reg song_m[] = { { "play", song_play }, { "length", song_length }, { "seconds", song_seconds }, { "bpm", song_bpm },
                                       { "marker", song_marker }, { "tracks", song_tracks }, { "notes", song_notes }, { NULL, NULL } };
    lua_createtable(L, KEY_COUNT, 0);
    for (int i = 0; i < KEY_COUNT; i++) {
        lua_pushstring(L, KEY_NAME[i]);
        K->key[i] = tsvalue(s2v(L->top.p - 1));
        lua_rawseti(L, -2, i + 1);
    }
    lua_setfield(L, LUA_REGISTRYINDEX, "kb.keys");

    new_type(L, OBJ_IMAGE, T_IMAGE, img_m, image_gc);
    new_type(L, OBJ_SHEET, T_SHEET, sheet_m, sheet_gc);
    new_type(L, OBJ_ANIM, T_ANIM, anim_m, NULL);
    new_type(L, OBJ_MAP, T_MAP, map_m, map_gc);
    new_type(L, OBJ_PART, T_PART, part_m, part_gc);
    new_type(L, OBJ_SOUND, T_SOUND, sound_m, sound_gc);
    new_type(L, OBJ_SONG, T_SONG, song_m, song_gc);

    static const luaL_Reg kbf[] = {
        { "cls", l_cls }, { "pset", l_pset }, { "pget", l_pget }, { "line", l_line }, { "rect", l_rect },
        { "rectfill", l_rectfill }, { "circ", l_circ }, { "circfill", l_circfill }, { "tri", l_tri },
        { "text", l_text }, { "textc", l_textc }, { "textwidth", l_textwidth }, { "camera", l_camera },
        { "clip", l_clip }, { "pal", l_pal }, { "fillp", l_fillp }, { "dither", l_dither }, { "transition", l_transition },
        { "palette", l_palette }, { "get_palette", l_get_palette }, { "cycle", l_cycle }, { "cycle_stop", l_cycle_stop }, { "backdrop", l_backdrop },
        { "image", l_image }, { "new_image", l_new_image }, { "target", l_target },
        { "sheet", l_sheet }, { "spr", l_spr }, { "anim", l_anim },
        { "map", l_map }, { "new_map", l_new_map }, { "overlap", l_overlap }, { "circles", l_circles }, { "inside", l_inside },
        { "particles", l_particles },
        { "btn", l_btn }, { "btnp", l_btnp }, { "btnr", l_btnr }, { "btnrep", l_btnrep },
        { "sound", l_sound }, { "tone", l_tone }, { "sweep", l_sweep }, { "music", l_music }, { "stop", l_stop }, { "playing", l_playing },
        { "song", l_song }, { "song_stop", l_song_stop }, { "song_playing", l_song_playing }, { "song_beat", l_song_beat },
        { "song_tempo", l_song_tempo }, { "song_mute", l_song_mute }, { "song_jump", l_song_jump }, { "song_volume", l_song_volume },
        { "read", l_read }, { "exists", l_exists }, { "save", l_save }, { "load", l_load }, { "log", l_log }, { "quit", l_quit },
        { "frame", l_frame }, { "time", l_time }, { "perf", l_perf }, { "rnd", l_rnd }, { "rndi", l_rndi }, { "seed", l_seed }, { "info", l_info },
        { NULL, NULL } };
    luaL_newlib(L, kbf);
    lua_pushinteger(L, KB_SCREEN_W); lua_setfield(L, -2, "W");
    lua_pushinteger(L, KB_SCREEN_H); lua_setfield(L, -2, "H");
    lua_pushinteger(L, -1); lua_setfield(L, -2, "TRANSPARENT");
    lua_pushinteger(L, KB_FLIP_H); lua_setfield(L, -2, "FLIP_H");
    lua_pushinteger(L, KB_FLIP_V); lua_setfield(L, -2, "FLIP_V");
    for (int b = 0; b < KB_BTN_COUNT; b++) { lua_pushstring(L, kb_button_name((kb_button)b)); lua_setfield(L, -2, kb_button_name((kb_button)b)); }
    setup_3d(L);
    lua_pushvalue(L, -1);
    lua_pushvalue(L, -1);
    lua_setfield(L, LUA_REGISTRYINDEX, "kb.api");   /* for "did you mean": a game may put something else in kb */
    lua_setglobal(L, "kb");
    /* prelude → dispatch table */
    if (luaL_loadbufferx(L, PRELUDE, sizeof PRELUDE - 1, "=kb", "t") != LUA_OK) return lua_error(L);
    lua_insert(L, -2);
    lua_call(L, 1, 1);
    K->dispatch = luaL_ref(L, LUA_REGISTRYINDEX);
    return 0;
}

kb_lua *kb_lua_create(kb_cart *cart, const kb_session_opts *o) {
    kb_lua *K = calloc(1, sizeof *K);
    if (!K) return NULL;
    K->cart = cart;
    K->mem_limit = o && o->lua_memory ? o->lua_memory : KB_LUA_DEFAULT_MEMORY;
    K->budget = o && o->lua_budget ? o->lua_budget : KB_LUA_DEFAULT_BUDGET;
    K->exact = o && o->exact_steps;
    K->dispatch = LUA_NOREF;
    if (o && o->save_dir && o->save_dir[0]) {
        snprintf(K->save_dir, sizeof K->save_dir, "%s", o->save_dir);
        K->has_save_dir = true;
    }
    kb_rng_seed(&K->rng, o ? o->seed : 1);
    K->view = kb_m4_look_at(kb_v3(0, 1.5f, 5), kb_v3(0, 0, 0), kb_v3(0, 1, 0));
    K->proj = kb_m4_perspective(60.0f * (float)KB_PI / 180.0f, 1.0f, 0.1f, 100.0f);
    const char *entry = kb_cart_info(cart)->entry;
    const char *slash = strrchr(entry, '/');
    if (slash) snprintf(K->base_dir, sizeof K->base_dir, "%.*s", (int)(slash - entry), entry);
    K->L = lua_newstate(l_alloc, K);
    if (!K->L) { free(K); return NULL; }
    *(kb_lua **)lua_getextraspace(K->L) = K;
    kb_lua_tick = tick;
    count_from_here(K, K->L);   /* inherited by coroutines */
    lua_pushcfunction(K->L, setup);
    if (!protected_call(K, 0, 1000000)) {
        kb_log(KB_LOG_ERROR, "Lua setup failed: %s", K->error);
        lua_close(K->L);
        free(K);
        return NULL;
    }
    return K;
}

static bool dispatch(kb_lua *K, const char *fn, uint32_t budget) {
    if (K->error[0]) return false;
    lua_State *L = K->L;
    lua_rawgeti(L, LUA_REGISTRYINDEX, K->dispatch);
    lua_getfield(L, -1, fn);
    lua_remove(L, -2);
    return protected_call(K, 0, budget);
}

/* A global without the cartridge's own metatable for _G: a "no unknown names" one raises an error, and nobody is there to
 * catch it outside a protected call. */
static void raw_global(lua_State *L, const char *name) {
    lua_rawgeti(L, LUA_REGISTRYINDEX, LUA_RIDX_GLOBALS);
    lua_pushstring(L, name);
    lua_rawget(L, -2);
    lua_remove(L, -2);
}

static bool has_scene(kb_lua *K) {
    lua_State *L = K->L;
    const int top = lua_gettop(L);
    bool yes = false;
    lua_rawgeti(L, LUA_REGISTRYINDEX, K->dispatch);
    if (lua_getfield(L, -1, "has_scene") == LUA_TFUNCTION && lua_pcall(L, 0, 1, 0) == LUA_OK) yes = lua_toboolean(L, -1);
    lua_settop(L, top);
    return yes;
}

bool kb_lua_start(kb_lua *K) {
    if (!K || K->started) return false;
    K->started = true;
    const char *entry = kb_cart_info(K->cart)->entry;
    uint8_t *src;
    size_t len;
    char err[160];
    if (!kb_cart_read(K->cart, entry, &src, &len, err, sizeof err)) { snprintf(K->error, sizeof K->error, "%s", err); return false; }
    char chunk[KB_CART_MAX_PATH + 2];
    snprintf(chunk, sizeof chunk, "@%s", entry);
    int st = luaL_loadbufferx(K->L, (const char *)src, len, chunk, "t");
    free(src);
    if (st != LUA_OK) {
        tidy_error(K, lua_tostring(K->L, -1), st);
        lua_pop(K->L, 1);
        return false;
    }
    if (!protected_call(K, 0, K->budget * 10)) return false;
    if (!dispatch(K, "init", K->budget * 10)) return false;
    /* a game that draws nothing is a black screen without a word: say what is missing */
    lua_State *L = K->L;
    raw_global(L, "draw");
    raw_global(L, "update");
    const bool none = !lua_isfunction(L, -2) && !lua_isfunction(L, -1) && !has_scene(K);
    const bool only_update = !lua_isfunction(L, -2) && lua_isfunction(L, -1) && !has_scene(K);
    lua_pop(L, 2);
    if (none) kb_log(KB_LOG_WARN, "%s has no draw() and no update(): nothing will happen (small letters, not inside another function)", entry);
    else if (only_update) kb_log(KB_LOG_WARN, "%s has no draw(): the screen stays as it is", entry);
    return true;
}

/* Forget sounds whose voice has finished, so they can be collected. */
static void prune_voices(kb_lua *K) {
    lua_State *L = K->L;
    lua_getfield(L, LUA_REGISTRYINDEX, "kb.voices");
    lua_pushnil(L);
    while (lua_next(L, -2)) {
        lua_pop(L, 1);
        lua_Integer v = lua_tointeger(L, -1);
        if (!kb_audio_is_playing((kb_voice)v)) {
            lua_pushvalue(L, -1);
            lua_pushnil(L);
            lua_rawset(L, -4);   /* clearing an existing field during lua_next is allowed */
        }
    }
    lua_pop(L, 1);
}

bool kb_lua_update(kb_lua *K) {
    if (!K || K->error[0]) return false;
    K->ticks++;
    if ((K->ticks & 15) == 0) prune_voices(K);
    bool ok = dispatch(K, "update", K->budget);
    K->steps[0] = K->count;
    return ok;
}

bool kb_lua_draw(kb_lua *K) {
    bool ok = K && dispatch(K, "draw", K->budget);
    if (K) K->steps[1] = K->count;
    return ok;
}

/* a developer tool's question to the cartridge: fn(arg) -> text; its errors are its own, not the session's */
bool kb_lua_call_text(kb_lua *K, const char *fn, const char *arg, char *out, size_t outlen) {
    if (out && outlen) out[0] = 0;
    if (!K || K->error[0] || !fn) return false;
    lua_State *L = K->L;
    int top = lua_gettop(L);
    raw_global(L, fn);
    if (!lua_isfunction(L, -1)) { lua_settop(L, top); return false; }
    lua_pushstring(L, arg ? arg : "");
    K->count = 0;
    K->timed_out = false;
    K->limit = K->budget;
    K->mem_failed = false;
    count_from_here(K, L);
    int st = lua_pcall(L, 1, 1, 0);
    bool ok = st == LUA_OK;
    const char *text = lua_isstring(L, -1) ? lua_tostring(L, -1) : "";
    if (out && outlen) snprintf(out, outlen, "%s", text ? text : "");
    lua_settop(L, top);
    kb_target(NULL);
    K->d3_active = false;
    return ok;
}
const char *kb_lua_error(const kb_lua *K) { return K ? K->error : ""; }
bool kb_lua_quit_requested(const kb_lua *K) { return K && K->quit; }
uint32_t kb_lua_steps(const kb_lua *K, bool drawing) { return K ? K->steps[drawing] : 0; }
size_t kb_lua_memory(const kb_lua *K) { return K ? K->mem_used : 0; }

void kb_lua_destroy(kb_lua *K) {
    if (!K) return;
    if (K->music) kb_audio_stop(K->music);
    kb_target(NULL);
    K->closing = true;   /* the cartridge's finalizers run now: they get the time of one callback, and no new objects */
    K->count = 0;
    K->limit = K->budget;
    K->timed_out = false;
    count_from_here(K, K->L);
    lua_close(K->L);   /* collects every image, sheet, sound (stopping its voices) */
    while (K->owned) give_back(K, K->owned);
    free(K);
}

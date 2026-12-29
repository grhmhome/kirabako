/* Kirabako: checking a cartridge the way the console will read it — the manifest, every file's name, and every
 * asset decoded (pictures, sounds, maps, songs, JSON, models), every Lua file compiled (not run), every library listed for
 * a native cartridge looked at. Used by kirabako-pack and Kirabako Studio. */
#define _DEFAULT_SOURCE
#include "kirabako/kirabako.h"
#include "kirabako/kb_song.h"
#include "kb_runtime_internal.h"
#include "lauxlib.h"

#include <dirent.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

typedef struct { kb_cart_check_fn fn; void *ud; int problems, files; } checker;

static void say(checker *k, kb_check_kind kind, const char *rel, const char *fmt, ...) {
    char text[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    if (kind == KB_CHECK_PROBLEM) k->problems++;
    if (k->fn) k->fn(k->ud, kind, rel, text);
}

static bool ends_with(const char *s, const char *ext) {
    size_t n = strlen(s), e = strlen(ext);
    if (n < e) return false;
    for (size_t i = 0; i < e; i++) {
        char a = s[n - e + i], b = ext[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (a != b) return false;
    }
    return true;
}

static kb_sound *song_sample(void *ud, const char *path, char *err, size_t errlen) { return kb_rt_load_sound((kb_cart *)ud, path, err, errlen); }

/* Songs are JSON; so are other files of a game's own. A song says so ("kirabako_song"); one that forgot has tracks with notes. */
static bool is_song(const kb_json *root) {
    if (kb_json_get(root, "kirabako_song")) return true;
    const kb_json *t = kb_json_get(root, "tracks");
    if (!t || t->type != KB_JSON_ARRAY || !t->child) return false;
    return kb_json_get(t->child, "notes") && kb_json_get(t->child, "instrument");
}

/* compiled as kb.* would, never run; the message names the file and the line */
static bool lua_compiles(const char *src, size_t n, const char *rel, char *err, size_t errlen) {
    lua_State *L = luaL_newstate();
    if (!L) { snprintf(err, errlen, "out of memory"); return false; }
    char chunk[KB_CART_MAX_PATH + 2];
    snprintf(chunk, sizeof chunk, "@%s", rel);
    bool ok = luaL_loadbufferx(L, src, n, chunk, "t") == LUA_OK;
    if (!ok) {
        const char *m = lua_tostring(L, -1);
        size_t skip = strlen(rel);
        if (m && !strncmp(m, rel, skip) && m[skip] == ':') {   /* "game/main.lua:3: ..." beside the file's name: "line 3: ..." */
            int line = atoi(m + skip + 1);
            const char *rest = strchr(m + skip + 1, ':');
            snprintf(err, errlen, "line %d%s", line, rest ? rest : "");
        } else snprintf(err, errlen, "%s", m ? m : "does not compile");
    }
    lua_close(L);
    return ok;
}

/* decodes an asset the way the runtime would, saying what is wrong with it */
static void check_asset(checker *k, kb_cart *c, const char *rel) {
    k->files++;
    uint8_t *d;
    size_t n;
    char err[200] = "";
    if (!kb_cart_read(c, rel, &d, &n, err, sizeof err)) { say(k, KB_CHECK_PROBLEM, rel, "%s", err); return; }
    if (ends_with(rel, ".png")) {
        kb_surface *s = kb_image_from_png(d, n, err, sizeof err);
        if (!s) say(k, KB_CHECK_PROBLEM, rel, "%s", err);
        else { say(k, KB_CHECK_OK, rel, "%dx%d picture", s->w, s->h); kb_surface_destroy(s); }
    } else if (ends_with(rel, ".wav") || ends_with(rel, ".ogg")) {
        kb_sound *s = kb_sound_load_mem(d, n, err, sizeof err);
        if (!s) say(k, KB_CHECK_PROBLEM, rel, "%s", err);
        else {
            say(k, KB_CHECK_OK, rel, "%.2f s, %u Hz, %s", (double)s->frames / s->rate, (unsigned)s->rate, s->channels == 2 ? "stereo" : "mono");
            kb_sound_free(s);
        }
    } else if (ends_with(rel, ".csv")) {
        kb_tilemap *m = kb_tilemap_load_csv((const char *)d, n, 8, 8, err, sizeof err);
        if (!m) say(k, KB_CHECK_PROBLEM, rel, "%s", err);
        else { say(k, KB_CHECK_OK, rel, "%dx%d map", m->w, m->h); kb_tilemap_destroy(m); }
    } else if (ends_with(rel, ".json")) {
        kb_json_doc doc;
        if (!kb_json_parse((const char *)d, n, &doc)) say(k, KB_CHECK_PROBLEM, rel, "line %d: %s", doc.error_line, doc.error);
        else if (is_song(doc.root)) {
            kb_song *s = kb_song_load_json((const char *)d, n, song_sample, c, err, sizeof err);
            if (!s) say(k, KB_CHECK_PROBLEM, rel, "%s", err);
            else say(k, KB_CHECK_OK, rel, "song");
            kb_song_free(s);
        } else say(k, KB_CHECK_OK, rel, "");
        kb_json_free(&doc);
    } else if (ends_with(rel, ".obj")) {
        kb3d_mesh *m = kb3d_mesh_load_obj((const char *)d, n, err, sizeof err);
        if (!m) say(k, KB_CHECK_PROBLEM, rel, "%s", err);
        else { say(k, KB_CHECK_OK, rel, "%d vertices, %d triangles", m->nv, m->ntri); kb3d_mesh_free(m); }
    } else if (ends_with(rel, ".lua")) {
        if (n > 0 && d[0] == 0x1B) say(k, KB_CHECK_PROBLEM, rel, "precompiled Lua is not allowed; ship the source");
        else if (!lua_compiles((const char *)d, n, rel, err, sizeof err)) say(k, KB_CHECK_PROBLEM, rel, "%s", err);
        else say(k, KB_CHECK_OK, rel, "%zu bytes", n);
    } else say(k, KB_CHECK_OTHER, rel, "%zu bytes", n);
    free(d);
}

/* The libraries of a native cartridge, for every machine it lists: one that is not there yet is worth a warning (it was not
 * built on this computer), one for another machine than it says is a mistake. */
static void check_libraries(checker *k, kb_cart *c) {
    uint8_t *d;
    size_t n;
    char err[200];
    if (!kb_cart_read(c, "manifest.json", &d, &n, err, sizeof err)) return;
    kb_json_doc doc;
    if (kb_json_parse((const char *)d, n, &doc)) {
        const kb_json *table = kb_json_get(doc.root, "native");
        for (const kb_json *e = table ? table->child : NULL; e; e = e->next) {
            const char *rel = kb_json_string(e, "");
            uint8_t *lib;
            size_t len;
            if (!kb_cart_exists(c, rel)) say(k, KB_CHECK_WARNING, "", "%s is not there: it cannot run on %s", rel, e->key);
            else if (!kb_cart_read(c, rel, &lib, &len, err, sizeof err)) say(k, KB_CHECK_PROBLEM, rel, "%s", err);
            else {
                if (!kb_native_check_binary(lib, len, e->key, err, sizeof err)) say(k, KB_CHECK_PROBLEM, rel, "listed for %s, but: %s", e->key, err);
                free(lib);
            }
        }
    }
    kb_json_free(&doc);
    free(d);
}

static int cmp_name(const void *a, const void *b) { return strcmp((const char *)a, (const char *)b); }

static void walk_folder(checker *k, kb_cart *c, const char *root, const char *rel, int depth) {
    char dir[PATH_MAX + 1100];
    if (depth > 16 || snprintf(dir, sizeof dir, "%s%s%s", root, rel[0] ? "/" : "", rel) >= (int)sizeof dir) return;
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    char (*names)[256] = NULL;
    int nn = 0, cap = 0;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        if (nn == cap) {
            void *more = realloc(names, (size_t)(cap ? cap * 2 : 64) * sizeof *names);
            if (!more) { say(k, KB_CHECK_PROBLEM, rel, "out of memory: not every file was checked"); break; }
            names = more;
            cap = cap ? cap * 2 : 64;
        }
        snprintf(names[nn++], 256, "%s", e->d_name);
    }
    closedir(d);
    if (nn) qsort(names, (size_t)nn, sizeof names[0], cmp_name);
    for (int i = 0; i < nn; i++) {
        char r2[1024], full[PATH_MAX + 2200];
        if (snprintf(r2, sizeof r2, "%s%s%s", rel, rel[0] ? "/" : "", names[i]) >= (int)sizeof r2) continue;
        if (snprintf(full, sizeof full, "%s/%s", root, r2) >= (int)sizeof full) continue;
        struct stat st;
        if (lstat(full, &st) != 0) continue;
        if (!kb_cart_path_ok(r2)) {
            say(k, KB_CHECK_PROBLEM, r2, "names may only use letters, digits, . _ - (max %d characters)", KB_CART_MAX_PATH);
            continue;
        }
        if (S_ISLNK(st.st_mode)) { say(k, KB_CHECK_PROBLEM, r2, "links are not allowed in cartridges"); continue; }
        if (S_ISREG(st.st_mode) && ends_with(r2, ".kbx")) continue;   /* packing leaves these out */
        if (S_ISDIR(st.st_mode)) walk_folder(k, c, root, r2, depth + 1);
        else if (S_ISREG(st.st_mode) && strcmp(r2, "manifest.json")) check_asset(k, c, r2);
    }
    free(names);
}

int kb_cart_check(const char *path, kb_cart_check_fn fn, void *ud, int *files) {
    checker k = { fn, ud, 0, 0 };
    char err[256] = "";
    kb_cart_result r;
    kb_cart *c = kb_cart_open(path, &r, err, sizeof err);
    if (files) *files = 0;
    if (!c) {
        say(&k, KB_CHECK_PROBLEM, "manifest.json", "%s: %s", kb_cart_result_name(r), err);
        return k.problems;
    }
    if (r == KB_CART_UNSUPPORTED) say(&k, KB_CHECK_WARNING, "", "this console cannot run it: %s", err);
    if (kb_cart_info(c)->runtime == KB_CART_RT_NATIVE) say(&k, KB_CHECK_WARNING, "", "native (C) software is not sandboxed: it runs with the console's own rights");
    if (kb_cart_info(c)->runtime == KB_CART_RT_NATIVE) check_libraries(&k, c);
    if (!kb_cart_is_archive(c)) {
        char root[PATH_MAX];
        if (realpath(path, root)) walk_folder(&k, c, root, "", 0);
    } else {
        /* every file in the archive (the paths were validated when it opened): read with its checksum, and decoded */
        const char *rel;
        for (int i = 0; (rel = kb_cart_entry(c, i)) != NULL; i++)
            if (strcmp(rel, "manifest.json")) check_asset(&k, c, rel);
    }
    if (kb_cart_info(c)->icon[0]) {
        char rows[16][17];
        if (!kb_cart_icon16(c, rows)) say(&k, KB_CHECK_PROBLEM, kb_cart_info(c)->icon, "the icon could not be read");
    }
    kb_cart_close(c);
    if (files) *files = k.files;
    return k.problems;
}

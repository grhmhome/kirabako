/* The documentation against the console: every kb.* function and every method is in docs/LUA_API.md and callable the way
 * its signature says; docs/CHEATSHEET.md has the same signatures, and the native table of kb_native.h; every Lua sample
 * runs; every link between the pages leads somewhere. */
#define _DEFAULT_SOURCE
#include "kb_test.h"
#include "kb_runtime.h"

#include <ctype.h>
#include <sys/stat.h>

#define CHECK_ABOUT(cond, ...) do { kbt_checks++; if (!(cond)) { kbt_failures++; \
    fprintf(stderr, "  FAIL [%s] ", kbt_current); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)

static char *slurp(const char *rel) {
    char p[2048];
    snprintf(p, sizeof p, "%s/%s", KB_SOURCE_DIR, rel);
    FILE *f = fopen(p, "rb");
    CHECK_ABOUT(f != NULL, "cannot read %s", p);
    if (!f) return calloc(1, 1);
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    char *s = malloc((size_t)n + 1);
    size_t got = fread(s, 1, (size_t)n, f);
    s[got] = '\0';
    fclose(f);
    return s;
}

/* ---- a set of short texts ---- */
typedef struct { char (*t)[200]; int n; } list;
static bool has(const list *l, const char *s) { for (int i = 0; i < l->n; i++) if (!strcmp(l->t[i], s)) return true; return false; }
static void put(list *l, const char *s, size_t n) {
    char b[200];
    if (n >= sizeof b) return;
    memcpy(b, s, n);
    b[n] = '\0';
    if (has(l, b)) return;
    l->t = realloc(l->t, (size_t)(l->n + 1) * sizeof *l->t);
    memcpy(l->t[l->n++], b, sizeof b);
}

/* "kb.x(", "kb.d3.x(" or "img:x(": where its name ends, or 0 */
static size_t name_len(const char *s, size_t n) {
    size_t i = 0;
    bool sep = false;
    while (i < n && (isalnum((unsigned char)s[i]) || s[i] == '_' || s[i] == '.' || s[i] == ':')) sep |= s[i] == '.' || s[i] == ':', i++;
    if (!sep || i >= n || s[i] != '(' || s[n - 1] != ')') return 0;
    return strncmp(s, "kb.", 3) && !memchr(s, ':', i) ? 0 : i;
}

/* every signature in `code marks` between a and b: whole into sigs, the names into names. only_first: first table column */
static void signatures(const char *a, const char *b, bool only_first, list *sigs, list *names) {
    for (const char *l = a; l && l < b;) {
        const char *e = strchr(l, '\n');
        if (!e) e = l + strlen(l);
        if (*l == '|') {
            int bars = 0;
            for (const char *p = l; p < e; p++) {
                if (*p == '|' && ++bars == 2 && only_first) break;
                if (*p != '`') continue;
                const char *q = memchr(p + 1, '`', (size_t)(e - p - 1));
                if (!q) break;
                size_t nl = name_len(p + 1, (size_t)(q - p - 1));
                if (nl) { put(sigs, p + 1, (size_t)(q - p - 1)); put(names, p + 1, nl); }
                p = q;
            }
        }
        l = *e ? e + 1 : NULL;
    }
}

static kb_session *start(const char *dir) {
    char err[256] = "";
    kb_cart_result r;
    kb_cart *c = kb_cart_open(dir, &r, err, sizeof err);
    kb_session_opts o = kb_session_opts_default();
    kb_session *s = c ? kb_session_start(c, &o, err, sizeof err) : NULL;
    CHECK_ABOUT(s != NULL, "%s: %s", dir, err);
    if (s) CHECK_ABOUT(!kb_session_failed(s), "%s: %s", dir, kb_session_error(s));
    return s;
}

static list api_sigs, api_names;

static void test_lua_api(void) {
    char *md = slurp("docs/LUA_API.md");
    signatures(md, md + strlen(md), true, &api_sigs, &api_names);
    CHECK(api_sigs.n > 130);   /* the tables were found and read */
    kb_session *s = start(KB_SOURCE_DIR "/tests/data/docs-check");
    if (!s) { free(md); return; }
    static char out[65536];
    for (int i = 0; i < api_sigs.n; i++) {
        bool ok = kb_session_call(s, "try", api_sigs.t[i], out, sizeof out);
        CHECK_ABOUT(ok && !strcmp(out, "fine"), "LUA_API.md: `%s`: %s", api_sigs.t[i], out);
    }
    /* what the console has, and the page does not */
    CHECK(kb_session_call(s, "names", "", out, sizeof out));
    int functions = 0;
    for (char *l = strtok(out, "\n"); l; l = strtok(NULL, "\n")) {
        char want[100];
        if (l[0] == 'f') { functions++; CHECK_ABOUT(has(&api_names, l + 2), "%s is not in a table of LUA_API.md", l + 2); continue; }
        snprintf(want, sizeof want, "`%s`", l + 2);
        bool there = strstr(md, want) != NULL;
        snprintf(want, sizeof want, "\"%s\"", l + 5);   /* the buttons: kb.LEFT is described by "LEFT" */
        CHECK_ABOUT(there || (kb_button_from_name(l + 5) >= 0 && strstr(md, want)), "%s is not in LUA_API.md", l + 2);
    }
    CHECK(functions > 80);
    kb_session_end(s);
    free(md);

    /* methods: their names are only in the binding's own lists */
    static const struct { const char *array, *obj; } types[] = { { "img_m[]", "img" }, { "sheet_m[]", "sheet" }, { "anim_m[]", "anim" },
        { "map_m[]", "map" }, { "part_m[]", "fx" }, { "sound_m[]", "snd" }, { "song_m[]", "song" }, { "mesh_m[]", "mesh" }, { "m4_m[]", "m" } };
    char *src = slurp("runtime/kb_lua.c");
    for (size_t t = 0; t < sizeof types / sizeof *types; t++) {
        const char *p = strstr(src, types[t].array), *end = p ? strstr(p, "NULL, NULL") : NULL;
        CHECK_ABOUT(end != NULL, "kb_lua.c has no %s", types[t].array);
        while (end && (p = strstr(p, "{ \"")) && p < end) {
            p += 3;
            char want[100];
            snprintf(want, sizeof want, "%s:%.*s", types[t].obj, (int)strcspn(p, "\""), p);
            CHECK_ABOUT(has(&api_names, want), "%s is not in a table of LUA_API.md", want);
        }
    }
    free(src);
}

static void test_cheat_sheet(void) {
    char *md = slurp("docs/CHEATSHEET.md");
    const char *c = strstr(md, "\n## C\n");
    CHECK(c != NULL);
    if (!c) { free(md); return; }
    list sigs = { 0 }, names = { 0 };
    signatures(md, c, false, &sigs, &names);
    for (int i = 0; i < sigs.n; i++) CHECK_ABOUT(has(&api_sigs, sigs.t[i]), "CHEATSHEET.md: `%s` is not how LUA_API.md has it", sigs.t[i]);
    for (int i = 0; i < api_names.n; i++) CHECK_ABOUT(has(&names, api_names.t[i]), "%s is not in CHEATSHEET.md", api_names.t[i]);

    /* C: "void (*line)(int x0, int y0, ...);" in the table is `line(x0, y0, ...)` on the page */
    char *h = slurp("engine/include/kirabako/kb_native.h");
    char *p = strstr(h, "typedef struct kb_native_api {"), *end = strstr(h, "} kb_native_api;");
    list real = { 0 };
    while (p && end && (p = strstr(p, "(*")) && p < end) {
        char want[300];
        size_t n = 0;
        want[n++] = '`';
        for (p += 2; *p != ')'; p++) want[n++] = *p;
        want[n++] = '(';
        const char *q = p + 2;   /* after ")(" */
        for (bool first = true; *q != ')' || !first;) {
            const char *a = q + strcspn(q, ",)"), *w = a;   /* one parameter; its name is the last word */
            while (isalnum((unsigned char)w[-1]) || w[-1] == '_') w--;
            if (!(a - w == 4 && !memcmp(w, "void", 4)) && n + (size_t)(a - w) + 6 < sizeof want) {
                if (!first) { want[n++] = ','; want[n++] = ' '; }
                memcpy(want + n, w, (size_t)(a - w));
                n += (size_t)(a - w);
            }
            first = false;
            q = a + 1;
            if (*a == ')') break;
        }
        memcpy(want + n, ")`", 3);
        put(&real, want, n + 2);
        CHECK_ABOUT(strstr(c, want), "C: %s of kb_native.h is not in CHEATSHEET.md", want);
    }
    CHECK(real.n > 90);
    for (const char *q = strstr(c, "\n| Drawing"); q && (q = strchr(q, '`')); q++) {   /* and nothing that is not in it */
        const char *e = strchr(q + 1, '`');
        if (!e) break;
        char w[200];
        snprintf(w, sizeof w, "%.*s", (int)(e - q + 1), q);
        CHECK_ABOUT(has(&real, w), "CHEATSHEET.md: %s is not in kb_native.h", w);
        q = e;
    }
    free(h);
    free(md);
    free(sigs.t); free(names.t); free(real.t);
}

/* ---- the Lua samples ---- */
static void copy_to(const char *from, const char *to) {
    char src[2048], dst[600];
    snprintf(src, sizeof src, "%s/tests/data/docs-check/%s", KB_SOURCE_DIR, from);
    snprintf(dst, sizeof dst, "test_docs_data/%s", to);
    FILE *a = fopen(src, "rb"), *b = fopen(dst, "wb");
    CHECK(a && b);
    for (int ch; a && b && (ch = fgetc(a)) != EOF;) fputc(ch, b);
    if (a) fclose(a);
    if (b) fclose(b);
}

static void test_samples(void) {
    static const char *const pages[] = { "README.md", "docs/LUA_API.md", "docs/3D.md", "docs/SDK_GUIDE.md", "docs/CHEATSHEET.md", "docs/CARTRIDGES.md" };
    CHECK(kb_platform_mkdirs("test_docs_data/game") && kb_platform_mkdirs("test_docs_data/songs"));
    copy_to("manifest.json", "manifest.json");
    copy_to("songs/level.json", "songs/level.json");
    int ran = 0;
    for (size_t i = 0; i < sizeof pages / sizeof *pages; i++) {
        char *md = slurp(pages[i]);
        int k = 0;
        for (char *p = md; (p = strstr(p, "\n```lua\n"));) {
            p += 8;
            char *e = strstr(p, "\n```");
            if (!e) break;
            FILE *f = fopen("test_docs_data/game/main.lua", "wb");
            CHECK(f != NULL);
            if (!f) break;
            fwrite(p, 1, (size_t)(e + 1 - p), f);
            fclose(f);
            k++;
            kb_engine_init();
            kb_session *s = start("test_docs_data");
            for (int n = 0; s && n < 120; n++) {
                kb_input_update(n % 20 < 3 ? KB_BTN_MASK(KB_BTN_A) | KB_BTN_MASK(KB_BTN_RIGHT) : 0);
                kb_session_update(s);
                kb_session_draw(s);
                kb_frame_report r = kbt_frame();
                CHECK(r.ok);
            }
            if (s) CHECK_ABOUT(!kb_session_failed(s), "%s, Lua sample %d: %s", pages[i], k, kb_session_error(s));
            kb_session_end(s);
            ran++;
            p = e;
        }
        free(md);
    }
    CHECK(ran >= 5);
}

/* ---- links between the pages ---- */
static void test_links(void) {
    static const char *const pages[] = { "README.md", "docs/3D.md", "docs/ARCHITECTURE.md", "docs/BUILDING.md", "docs/CARTRIDGES.md", "docs/CHEATSHEET.md",
        "docs/LUA_API.md", "docs/SDK_GUIDE.md", "docs/WINDOWS.md", "sdk/README.md", "sdk/native-template/README.md", "games/README.md" };
    for (size_t i = 0; i < sizeof pages / sizeof *pages; i++) {
        char *md = slurp(pages[i]);
        for (const char *p = md; (p = strstr(p, "]("));) {
            p += 2;
            size_t n = strcspn(p, ")#\n");
            if (n == 0 || !strncmp(p, "http", 4)) continue;
            char at[2048];
            const char *slash = strrchr(pages[i], '/');
            snprintf(at, sizeof at, "%s/%.*s%.*s", KB_SOURCE_DIR, slash ? (int)(slash + 1 - pages[i]) : 0, pages[i], (int)n, p);
            struct stat st;
            CHECK_ABOUT(stat(at, &st) == 0, "%s links to %.*s, which is not there", pages[i], (int)n, p);
        }
        free(md);
    }
}

int main(void) {
    kb_log_set_stderr(false);
    RUN(test_lua_api);
    RUN(test_cheat_sheet);
    RUN(test_samples);
    RUN(test_links);
    free(api_sigs.t);
    free(api_names.t);
    TEST_MAIN_END();
}

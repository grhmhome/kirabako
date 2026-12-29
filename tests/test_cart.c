/* Cartridge format: JSON parser, PNG decoder, manifest validation, folder and .kbx access, packing,
 * path safety, and fuzzing of every parser that reads untrusted cartridge bytes. */
#define _DEFAULT_SOURCE
#include "kb_test.h"
#include "data/png_vectors.h"

#ifndef _WIN32
#include <signal.h>
#include <sys/resource.h>
#endif
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <stdbool.h>
#include "kbt_win.h"

static char tmp_root[256];

static void mkdirs(const char *p) {
    char b[512];
    snprintf(b, sizeof b, "%s", p);
    for (char *s = b + 1; *s; s++) if (*s == '/') { *s = 0; mkdir(b, 0755); *s = '/'; }
    mkdir(b, 0755);
}
static void put(const char *dir, const char *rel, const void *data, size_t len) {
    char p[512];
    snprintf(p, sizeof p, "%s/%s", dir, rel);
    char d[512];
    snprintf(d, sizeof d, "%s", p);
    char *slash = strrchr(d, '/');
    if (slash) { *slash = 0; mkdirs(d); }
    FILE *f = fopen(p, "wb");
    if (f) { fwrite(data, 1, len, f); fclose(f); }
}
static void puts_(const char *dir, const char *rel, const char *text) { put(dir, rel, text, strlen(text)); }
static void path(char *out, size_t cap, const char *name) { snprintf(out, cap, "%s/%s", tmp_root, name); }

static const char *GOOD_MANIFEST =
    "{\n"
    "  \"kirabako\": 1,\n"
    "  \"id\": \"dev.kirabako.test\",\n"
    "  \"name\": \"Test Cart\",\n"
    "  \"developer\": \"Kirabako\",\n"
    "  \"version\": \"1.2.0\",\n"
    "  \"description\": \"A test.\",\n"
    "  \"type\": \"game\",\n"
    "  \"runtime\": \"lua\",\n"
    "  \"entry\": \"game/main.lua\",\n"
    "  \"engine\": \"0.1.0\",\n"
    "  \"palette\": [\"#101010\", \"#404040\", \"#808080\", \"#c0c0c0\", \"#F0F0F0\"],\n"
    "  \"controls\": [\"A\", \"B\", \"UP\"],\n"
    "  \"audio\": true,\n"
    "  \"icon\": \"icon.png\"\n"
    "}\n";

/* ------------------------------------------------------------------ JSON */
static void test_json_valid(void) {
    const char *t = "\xEF\xBB\xBF{\"a\":[1,-2.5e3,true,false,null],\"s\":\"x\\u00e9\\ud83d\\ude00\\n\",\"o\":{}}";
    kb_json_doc d;
    CHECK(kb_json_parse(t, strlen(t), &d));
    CHECK(d.root && d.root->type == KB_JSON_OBJECT);
    const kb_json *a = kb_json_get(d.root, "a");
    CHECK(a && a->type == KB_JSON_ARRAY && a->length == 5);
    CHECK(kb_json_number(kb_json_at(a, 1), 0) == -2500.0);
    CHECK(kb_json_bool(kb_json_at(a, 2), false) == true);
    CHECK(kb_json_at(a, 4)->type == KB_JSON_NULL);
    CHECK(kb_json_at(a, 5) == NULL);
    CHECK(strcmp(kb_json_string(kb_json_get(d.root, "s"), ""), "x\xC3\xA9\xF0\x9F\x98\x80\n") == 0);
    CHECK(kb_json_get(d.root, "o")->length == 0);
    CHECK(kb_json_get(d.root, "missing") == NULL);
    kb_json_free(&d);
}

static void test_json_invalid(void) {
    static const char *bad[] = {
        "", "{", "}", "[1,]", "{\"a\":1,}", "{\"a\" 1}", "{a:1}", "[01]", "[1.]", "[.5]", "[1e]", "[-]",
        "[\"\\x\"]", "[\"\\ud800\"]", "[\"\\udc00\"]", "[\"a\nb\"]", "[\"\xC3\"]", "[\"\xC0\xAF\"]",
        "[\"\xED\xA0\x80\"]", "{\"a\":1,\"a\":2}", "[1] 2", "[tru]", "[nul]", "[1e999]", "\"\x01\"",
        "[NaN]", "[Infinity]",
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        kb_json_doc d;
        bool ok = kb_json_parse(bad[i], strlen(bad[i]), &d);
        if (ok) fprintf(stderr, "  accepted bad JSON #%zu: %s\n", i, bad[i]);
        CHECK(!ok);
        CHECK(d.error[0] != '\0');
        kb_json_free(&d);
    }
    /* embedded NUL */
    kb_json_doc d;
    CHECK(!kb_json_parse("[1]\0", 4, &d));
    kb_json_free(&d);
    /* depth limit */
    char deep[200];
    memset(deep, '[', 100);
    memset(deep + 100, ']', 100);
    CHECK(!kb_json_parse(deep, 200, &d));
    kb_json_free(&d);
    memset(deep, '[', 20);
    memset(deep + 20, ']', 20);
    CHECK(kb_json_parse(deep, 40, &d));
    kb_json_free(&d);
    /* error line */
    CHECK(!kb_json_parse("{\n\"a\": 1,\n\"b\": ?\n}", 18, &d));
    CHECK_EQ(d.error_line, 3);
    kb_json_free(&d);
}

static void test_json_fuzz(void) {
    /* random mutations of a valid document: must never crash, leak or read out of bounds (ASan) */
    size_t n = strlen(GOOD_MANIFEST);
    char *buf = malloc(n + 1);
    int accepted = 0;
    for (int it = 0; it < 4000; it++) {
        memcpy(buf, GOOD_MANIFEST, n + 1);
        int muts = 1 + (int)(kbt_rand() % 4);
        for (int m = 0; m < muts; m++) buf[kbt_rand() % n] = (char)(kbt_rand() & 0xFF);
        size_t len = it % 7 == 0 ? kbt_rand() % n : n;
        kb_json_doc d;
        accepted += kb_json_parse(buf, len, &d);
        kb_json_free(&d);
        kb_cart_manifest m;
        char err[160];
        kb_cart_manifest_parse(buf, len, &m, err, sizeof err);
    }
    CHECK(accepted > 0);
    free(buf);
}

/* ------------------------------------------------------------------ PNG */
static void test_png_vectors(void) {
    for (size_t v = 0; v < sizeof png_vectors / sizeof *png_vectors; v++) {
        const png_vector *pv = &png_vectors[v];
        uint32_t *argb = NULL;
        uint8_t *index = NULL;
        int w = 0, h = 0;
        char err[96] = "";
        bool ok = kb_png_decode(pv->data, pv->len, &argb, &index, &w, &h, err, sizeof err);
        if (!ok) fprintf(stderr, "  %s: %s\n", pv->name, err);
        CHECK(ok);
        if (!ok) continue;
        CHECK_EQ(w, pv->w);
        CHECK_EQ(h, pv->h);
        int bad = 0;
        for (int i = 0; i < w * h; i++) {
            uint32_t a = argb[i], e = pv->px[i];
            if ((e >> 24) == 0 ? (a >> 24) != 0 : a != e) bad++;
        }
        if (bad) fprintf(stderr, "  %s: %d pixels differ\n", pv->name, bad);
        CHECK_EQ(bad, 0);
        CHECK((index != NULL) == (strcmp(pv->name, "indexed4") == 0));
        free(argb);
        free(index);
    }
}

static void test_png_to_surface(void) {
    /* indexed with slots 0..4 + transparent slot 5: used opaque slots ≤ 4 → slot numbers are the indices */
    kb_surface *s = kb_image_from_png(png_indexed4, sizeof png_indexed4, NULL, 0);
    CHECK(s != NULL);
    if (s) {
        CHECK_EQ(s->w, 10);
        for (int y = 0; y < s->h; y++)
            for (int x = 0; x < s->w; x++) {
                int slot = (x + y) % 6;
                CHECK_EQ(s->pixels[y * s->pitch + x], slot == 5 ? (int)KB_TRANSPARENT : slot);
            }
        kb_surface_destroy(s);
    }
    /* truecolour: luma mapping, alpha < 128 transparent */
    s = kb_image_from_png(png_ga8_stored, sizeof png_ga8_stored, NULL, 0);
    CHECK(s != NULL);
    if (s) {
        CHECK_EQ(s->pixels[0], KB_TRANSPARENT);
        CHECK_EQ(s->pixels[s->pitch + 0], 0);     /* grey 0 */
        CHECK_EQ(s->pixels[s->pitch + 1], 2);     /* grey 100 → (100*4+127)/255 = 2 */
        CHECK_EQ(s->pixels[s->pitch + 2], 3);     /* grey 200 → 3 */
        kb_surface_destroy(s);
    }
    CHECK_EQ(kb_image_index_for(0xFF000000u), 0);
    CHECK_EQ(kb_image_index_for(0xFFFFFFFFu), 4);
    CHECK_EQ(kb_image_index_for(0x7FFFFFFFu), KB_TRANSPARENT);
    /* a screenshot written by kb_png_write reads back pixel-exact */
    uint32_t px[6 * 4];
    for (int i = 0; i < 24; i++) px[i] = 0xFF000000u | (uint32_t)(i * 0x0A0B0C);
    char p[300];
    path(p, sizeof p, "shot.png");
    CHECK_EQ(kb_png_write(p, px, 6, 4), 0);
    FILE *f = fopen(p, "rb");
    uint8_t buf[2048];
    size_t n = f ? fread(buf, 1, sizeof buf, f) : 0;
    if (f) fclose(f);
    uint32_t *argb = NULL;
    int w, h;
    CHECK(kb_png_decode(buf, n, &argb, NULL, &w, &h, NULL, 0));
    if (argb) { CHECK(memcmp(argb, px, sizeof px) == 0); free(argb); }
}

static void test_png_rejects(void) {
    uint32_t *argb = NULL;
    int w, h;
    char err[96];
    CHECK(!kb_png_decode((const uint8_t *)"nope", 4, &argb, NULL, &w, &h, err, sizeof err));
    /* bad CRC */
    uint8_t *b = malloc(sizeof png_rgba8);
    memcpy(b, png_rgba8, sizeof png_rgba8);
    b[20] ^= 1;   /* inside IHDR data */
    CHECK(!kb_png_decode(b, sizeof png_rgba8, &argb, NULL, &w, &h, err, sizeof err));
    free(b);
    /* truncations */
    for (size_t cut = 0; cut < sizeof png_rgba8; cut += 3) {
        CHECK(!kb_png_decode(png_rgba8, cut, &argb, NULL, &w, &h, NULL, 0));
    }
    /* fuzz: flip bytes, fix nothing — decoder must fail cleanly or decode something sane */
    for (int it = 0; it < 3000; it++) {
        const png_vector *pv = &png_vectors[it % (sizeof png_vectors / sizeof *png_vectors)];
        uint8_t *m = malloc(pv->len);
        memcpy(m, pv->data, pv->len);
        int k = 1 + (int)(kbt_rand() % 3);
        for (int j = 0; j < k; j++) m[8 + kbt_rand() % (pv->len - 8)] ^= (uint8_t)(1u << (kbt_rand() % 8));
        uint8_t *idx = NULL;
        if (kb_png_decode(m, pv->len, &argb, &idx, &w, &h, NULL, 0)) {
            CHECK(w > 0 && h > 0 && w <= KB_IMAGE_MAX_DIM && h <= KB_IMAGE_MAX_DIM);
            free(argb);
            free(idx);
        }
        kb_surface *s = kb_image_from_png(m, pv->len, NULL, 0);
        kb_surface_destroy(s);
        free(m);
    }
    /* inflate with garbage */
    uint8_t out[256];
    size_t ol;
    for (int it = 0; it < 2000; it++) {
        uint8_t in[64];
        for (int j = 0; j < 64; j++) in[j] = (uint8_t)kbt_rand();
        in[0] = 0x78; in[1] = 0x9C;
        kb_inflate_zlib(in, 64, out, sizeof out, &ol);
    }
}

/* ------------------------------------------------------------------ manifests */
static kb_cart_result parse_with(const char *find, const char *repl, char *err) {
    char buf[4096];
    const char *at = strstr(GOOD_MANIFEST, find);
    if (!at) { fprintf(stderr, "  test bug: %s\n", find); return KB_CART_READ_ERROR; }
    snprintf(buf, sizeof buf, "%.*s%s%s", (int)(at - GOOD_MANIFEST), GOOD_MANIFEST, repl, at + strlen(find));
    kb_cart_manifest m;
    return kb_cart_manifest_parse(buf, strlen(buf), &m, err, 160);
}

static void test_manifest(void) {
    kb_cart_manifest m;
    char err[160] = "";
    CHECK_EQ(kb_cart_manifest_parse(GOOD_MANIFEST, strlen(GOOD_MANIFEST), &m, err, sizeof err), KB_CART_OK);
    CHECK(strcmp(m.id, "dev.kirabako.test") == 0 && strcmp(m.name, "Test Cart") == 0);
    CHECK(strcmp(m.entry, "game/main.lua") == 0 && m.runtime == KB_CART_RT_LUA);
    CHECK(m.has_palette && m.palette.colors[0].r == 0x10 && m.palette.colors[0].b == 0x10 && m.palette.colors[4].g == 0xF0);
    CHECK(m.controls == (KB_BTN_MASK(KB_BTN_A) | KB_BTN_MASK(KB_BTN_B) | KB_BTN_MASK(KB_BTN_UP)));
    CHECK(m.audio && strcmp(m.icon, "icon.png") == 0 && strcmp(m.architectures, "any") == 0);

    struct { const char *find, *repl; kb_cart_result want; } cases[] = {
        { "\"kirabako\": 1", "\"kirabako\": 2", KB_CART_UNSUPPORTED },
        { "\"kirabako\": 1", "\"kirabako\": \"1\"", KB_CART_BAD_MANIFEST },
        { "\"kirabako\": 1", "\"kirabako\": 1.5", KB_CART_BAD_MANIFEST },
        { "\"engine\": \"0.1.0\"", "\"engine\": \"9.0\"", KB_CART_UNSUPPORTED },
        { "\"engine\": \"0.1.0\"", "\"engine\": \"0.1\"", KB_CART_OK },
        { "\"engine\": \"0.1.0\"", "\"engine\": \"zero\"", KB_CART_BAD_MANIFEST },
        { "\"runtime\": \"lua\"", "\"runtime\": \"python\"", KB_CART_UNSUPPORTED },
        { "\"entry\": \"game/main.lua\"", "\"entry\": \"../main.lua\"", KB_CART_BAD_MANIFEST },
        { "\"entry\": \"game/main.lua\"", "\"entry\": \"/etc/passwd\"", KB_CART_BAD_MANIFEST },
        { "\"entry\": \"game/main.lua\"", "\"entry\": \"game\\\\main.lua\"", KB_CART_BAD_MANIFEST },
        { "\"icon\": \"icon.png\"", "\"icon\": \"a//b.png\"", KB_CART_BAD_MANIFEST },
        { "\"id\": \"dev.kirabako.test\"", "\"id\": \"Has Spaces\"", KB_CART_BAD_MANIFEST },
        { "\"name\": \"Test Cart\"", "\"name\": \"\"", KB_CART_BAD_MANIFEST },
        { "\"name\": \"Test Cart\"", "\"name\": \"A name that is far too long for the library shelf\"", KB_CART_BAD_MANIFEST },
        { "\"name\": \"Test Cart\",", "", KB_CART_BAD_MANIFEST },
        { "\"type\": \"game\"", "\"type\": \"virus\"", KB_CART_BAD_MANIFEST },
        { "\"type\": \"game\"", "\"type\": \"app\"", KB_CART_OK },
        { "\"palette\": [", "\"palette\": \"No Such Theme\", \"x\": [", KB_CART_BAD_MANIFEST },  /* unknown theme */
        { "\"#F0F0F0\"", "\"#F0F0F\"", KB_CART_BAD_MANIFEST },
        { ", \"#F0F0F0\"", "", KB_CART_BAD_MANIFEST },                                    /* four colours */
        { "\"UP\"", "\"TURBO\"", KB_CART_BAD_MANIFEST },
        { "\"audio\": true", "\"audio\": 1", KB_CART_BAD_MANIFEST },
        { "\"description\": \"A test.\"", "\"description\": \"bell\\u0007\"", KB_CART_BAD_MANIFEST },
        { "\"runtime\": \"lua\"", "\"runtime\": \"native\"", KB_CART_BAD_MANIFEST },       /* no native table */
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        err[0] = 0;
        kb_cart_result r = parse_with(cases[i].find, cases[i].repl, err);
        if (r != cases[i].want) fprintf(stderr, "  manifest case %zu: got %s (%s)\n", i, kb_cart_result_name(r), err);
        CHECK_EQ(r, cases[i].want);
        if (r != KB_CART_OK) CHECK(err[0] != 0);
    }
    /* theme by name */
    const kb_palette *t0 = kb_theme_get(0);
    char repl[96];
    snprintf(repl, sizeof repl, "\"palette\": \"%s\", \"x\": [", t0->name);
    CHECK_EQ(parse_with("\"palette\": [", repl, err), KB_CART_OK);

    /* native: this host listed → OK with entry; other hosts only → UNSUPPORTED with the list */
    char nat[512];
    snprintf(nat, sizeof nat, "\"runtime\": \"native\", \"native\": {\"%s\": \"bin/game.so\", \"other-cpu\": \"bin/x.so\"}", kb_cart_host_arch());
    char buf[4096];
    const char *at = strstr(GOOD_MANIFEST, "\"runtime\": \"lua\"");
    snprintf(buf, sizeof buf, "%.*s%s%s", (int)(at - GOOD_MANIFEST), GOOD_MANIFEST, nat, at + strlen("\"runtime\": \"lua\""));
    CHECK_EQ(kb_cart_manifest_parse(buf, strlen(buf), &m, err, sizeof err), KB_CART_OK);
    CHECK(m.runtime == KB_CART_RT_NATIVE && strcmp(m.entry, "bin/game.so") == 0);
    CHECK(strstr(m.architectures, "other-cpu") != NULL);
    CHECK_EQ(parse_with("\"runtime\": \"lua\"", "\"runtime\": \"native\", \"native\": {\"amiga-68k\": \"bin/x.so\"}", err), KB_CART_UNSUPPORTED);
    CHECK(strstr(err, "amiga-68k") != NULL);
    CHECK_EQ(parse_with("\"runtime\": \"lua\"", "\"runtime\": \"native\", \"native\": {\"amiga-68k\": \"../x.so\"}", err), KB_CART_BAD_MANIFEST);

    /* oversized */
    char *big = malloc(KB_CART_MAX_MANIFEST + 2);
    memset(big, ' ', KB_CART_MAX_MANIFEST + 1);
    big[0] = '{'; big[KB_CART_MAX_MANIFEST] = '}';
    CHECK_EQ(kb_cart_manifest_parse(big, KB_CART_MAX_MANIFEST + 1, &m, err, sizeof err), KB_CART_BAD_MANIFEST);
    free(big);
}

static void test_paths(void) {
    const char *good[] = { "a", "game/main.lua", "assets/sprites/hero-1_b.png", ".hidden", "a.b.c" };
    const char *bad[] = { "", "/abs", "..", "../x", "a/../b", "a/./b", ".", "a//b", "a/", "a\\b", "a b", "caf\xC3\xA9",
                          "a:b", "x\ny", "con?", "a*" };
    for (size_t i = 0; i < sizeof good / sizeof *good; i++) CHECK(kb_cart_path_ok(good[i]));
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) CHECK(!kb_cart_path_ok(bad[i]));
    char longp[200];
    memset(longp, 'a', 127); longp[127] = 0;
    CHECK(kb_cart_path_ok(longp));
    longp[127] = 'a'; longp[128] = 0;
    CHECK(!kb_cart_path_ok(longp));
    CHECK(!kb_cart_path_ok(NULL));
}

/* ------------------------------------------------------------------ folders and archives */
static void make_good_cart(const char *dir) {
    mkdirs(dir);
    puts_(dir, "manifest.json", GOOD_MANIFEST);
    puts_(dir, "game/main.lua", "function draw() kb.cls(0) end\n");
    put(dir, "icon.png", png_indexed4, sizeof png_indexed4);
    puts_(dir, "assets/level.csv", "1,1,1\n0,0,0\n");
}

static void test_folder_cart(void) {
    char dir[300], err[160];
    path(dir, sizeof dir, "GOOD");
    make_good_cart(dir);
    CHECK(kb_cart_candidate(dir));
    kb_cart_result r;
    kb_cart *c = kb_cart_open(dir, &r, err, sizeof err);
    if (!c) fprintf(stderr, "  open: %s\n", err);
    CHECK(c != NULL);
    CHECK_EQ(r, KB_CART_OK);
    if (!c) return;
    CHECK(!kb_cart_is_archive(c));
    CHECK(strcmp(kb_cart_info(c)->name, "Test Cart") == 0);
    uint8_t *data;
    size_t len;
    CHECK(kb_cart_read(c, "assets/level.csv", &data, &len, err, sizeof err));
    CHECK_EQ(len, 12);
    CHECK(data[len] == 0);
    free(data);
    CHECK(kb_cart_exists(c, "game/main.lua"));
    CHECK(!kb_cart_exists(c, "game/nope.lua"));
    CHECK(!kb_cart_read(c, "../GOOD/manifest.json", &data, &len, err, sizeof err));
    CHECK(!kb_cart_read(c, "assets", &data, &len, err, sizeof err));   /* a folder, not a file */
    char rows[16][17];
    CHECK(kb_cart_icon16(c, rows));
    CHECK_EQ(strlen(rows[0]), 16);
    CHECK(rows[0][0] == '0');
    CHECK(rows[0][5 * 10 / 16] != 0);
    CHECK(kb_cart_present(c));
    /* a symlink escaping the folder is refused */
    char link[400] = "";
    if (kbt_links_work(tmp_root)) {
    char outside[300];
    path(outside, sizeof outside, "secret.txt");
    puts_(tmp_root, "secret.txt", "secret");
    snprintf(link, sizeof link, "%s/assets/leak.txt", dir);
    CHECK(symlink(outside, link) == 0);
    CHECK(!kb_cart_read(c, "assets/leak.txt", &data, &len, err, sizeof err));
    CHECK(strstr(err, "outside") != NULL);
    CHECK(!kb_cart_exists(c, "assets/leak.txt"));
    }
    /* pulling the card: manifest gone → not present */
    char mp[400];
    snprintf(mp, sizeof mp, "%s/manifest.json", dir);
    snprintf(link, sizeof link, "%s/manifest.bak", dir);
    CHECK(rename(mp, link) == 0);
    CHECK(!kb_cart_present(c));
    rename(link, mp);
#ifndef _WIN32
    /* the same file under another number, as FAT and exFAT hand them out: still the same cartridge */
    char again[1000];
    snprintf(again, sizeof again, "cp -p '%s' '%s' && mv '%s' '%s'", mp, link, link, mp);
    CHECK(system(again) == 0);
    CHECK(kb_cart_present(c));
#endif
    kb_cart_close(c);
    if (link[0]) unlink(link);
}

static void test_bad_folders(void) {
    char dir[300], err[160];
    kb_cart_result r;
    path(dir, sizeof dir, "missing");
    CHECK(kb_cart_open(dir, &r, err, sizeof err) == NULL);
    CHECK_EQ(r, KB_CART_NOT_FOUND);
    path(dir, sizeof dir, "EMPTY");
    mkdirs(dir);
    CHECK(!kb_cart_candidate(dir));
    CHECK(kb_cart_open(dir, &r, err, sizeof err) == NULL);
    CHECK_EQ(r, KB_CART_NO_MANIFEST);
    path(dir, sizeof dir, "BROKEN");
    mkdirs(dir);
    puts_(dir, "manifest.json", "{\"kirabako\": 1,");
    CHECK(kb_cart_open(dir, &r, err, sizeof err) == NULL);
    CHECK_EQ(r, KB_CART_BAD_MANIFEST);
    path(dir, sizeof dir, "NOENTRY");
    make_good_cart(dir);
    char p[400];
    snprintf(p, sizeof p, "%s/game/main.lua", dir);
    unlink(p);
    CHECK(kb_cart_open(dir, &r, err, sizeof err) == NULL);
    CHECK_EQ(r, KB_CART_BAD_MANIFEST);
    CHECK(strstr(err, "missing") != NULL);
    /* newer engine: opens (so it can be shown) but marked unsupported */
    path(dir, sizeof dir, "FUTURE");
    make_good_cart(dir);
    char m[4096];
    const char *at = strstr(GOOD_MANIFEST, "0.1.0");
    snprintf(m, sizeof m, "%.*s9.9.9%s", (int)(at - GOOD_MANIFEST), GOOD_MANIFEST, at + 5);
    puts_(dir, "manifest.json", m);
    kb_cart *c = kb_cart_open(dir, &r, err, sizeof err);
    CHECK(c != NULL);
    CHECK_EQ(r, KB_CART_UNSUPPORTED);
    CHECK_EQ(kb_cart_status(c), KB_CART_UNSUPPORTED);
    CHECK(strstr(err, "9.9.9") != NULL);
    kb_cart_close(c);
    /* manifest that is a symlink */
    path(dir, sizeof dir, "LINKED");
    make_good_cart(dir);
    char real[400], lk[400];
    snprintf(real, sizeof real, "%s/GOOD/manifest.json", tmp_root);
    snprintf(lk, sizeof lk, "%s/manifest.json", dir);
    unlink(lk);
    if (kbt_links_work(tmp_root)) {
        CHECK(symlink(real, lk) == 0);
        CHECK(kb_cart_open(dir, &r, err, sizeof err) == NULL);
        CHECK_EQ(r, KB_CART_BAD_MANIFEST);
    }
}

static uint8_t *slurp(const char *p, size_t *n) {
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)sz);
    *n = fread(b, 1, (size_t)sz, f);
    fclose(f);
    return b;
}
static void spit(const char *p, const uint8_t *b, size_t n) {
    FILE *f = fopen(p, "wb");
    fwrite(b, 1, n, f);
    fclose(f);
}

typedef struct { int problems, ok; char rel[200], text[300]; } findings;
static void on_finding(void *ud, kb_check_kind kind, const char *rel, const char *text) {
    findings *f = ud;
    if (kind == KB_CHECK_OK) f->ok++;
    if (kind != KB_CHECK_PROBLEM) return;
    f->problems++;
    snprintf(f->rel, sizeof f->rel, "%s", rel);
    snprintf(f->text, sizeof f->text, "%s", text);
}

#ifndef _WIN32
/* a disk that gets full halfway: the .kbx that was there stays as it was, and nothing half written is left */
static void test_pack_on_a_full_disk(void) {
    char dir[300], out[300], kbx[340], err[160];
    path(dir, sizeof dir, "FULLDISK");
    make_good_cart(dir);
    path(out, sizeof out, "FULLOUT");
    mkdir(out, 0755);
    snprintf(kbx, sizeof kbx, "%s/f.kbx", out);
    CHECK(kb_cart_pack(dir, kbx, err, sizeof err));
    size_t n0, n1;
    uint8_t *before = slurp(kbx, &n0);
    static char big[9000];
    memset(big, '1', sizeof big - 1);
    puts_(dir, "assets/big.csv", big);
    struct rlimit was, small;
    getrlimit(RLIMIT_FSIZE, &was);
    small = was;
    small.rlim_cur = 4096;
    signal(SIGXFSZ, SIG_IGN);
    setrlimit(RLIMIT_FSIZE, &small);
    CHECK(!kb_cart_pack(dir, kbx, err, sizeof err));
    setrlimit(RLIMIT_FSIZE, &was);
    CHECK(strstr(err, "write error") != NULL);
    uint8_t *after = slurp(kbx, &n1);
    CHECK(before && after && n0 == n1 && !memcmp(before, after, n0));
    free(before);
    free(after);
    int files = 0;
    DIR *d = opendir(out);
    for (struct dirent *e; d && (e = readdir(d));) files += e->d_name[0] != '.' || strlen(e->d_name) > 2;
    if (d) closedir(d);
    CHECK_EQ(files, 1);
}
#endif

/* what used to pass the check and then not start: Lua that does not compile, songs the console refuses, wrong libraries */
static void test_check_reads_like_the_console(void) {
    char dir[300], kbx[300], err[160];
    path(dir, sizeof dir, "STRICT");
    make_good_cart(dir);
    CHECK_EQ(kb_cart_check(dir, NULL, NULL, NULL), 0);
    findings f = { 0 };
    puts_(dir, "game/extra.lua", "local x = 1\nfunction draw( kb.cls(0) end\n");
    CHECK_EQ(kb_cart_check(dir, on_finding, &f, NULL), 1);
    CHECK(!strcmp(f.rel, "game/extra.lua") && !strncmp(f.text, "line 2: ", 8));
    puts_(dir, "game/extra.lua", "return { 1 }\n");
#define SONG(wave, notes) "{\"kirabako_song\":1,\"bpm\":120,\"tracks\":[{\"name\":\"Tune\",\"instrument\":{\"wave\":\"" wave "\"},\"notes\":\"" notes "\"}]}"
    puts_(dir, "songs/tune.json", SONG("square", "0 48 60 100  48 24 64 100"));
    memset(&f, 0, sizeof f);
    CHECK_EQ(kb_cart_check(dir, on_finding, &f, NULL), 0);
    puts_(dir, "songs/tune.json", SONG("sqare", "0 48 60 100"));
    CHECK_EQ(kb_cart_check(dir, on_finding, &f, NULL), 1);
    CHECK(!strcmp(f.rel, "songs/tune.json") && strstr(f.text, "sqare"));
    puts_(dir, "songs/tune.json", SONG("square", "0 48 60 100  48 24 64  96 24 64 100"));
    CHECK_EQ(kb_cart_check(dir, NULL, NULL, NULL), 1);
#undef SONG
    puts_(dir, "songs/tune.json", "{\"tracks\": [\"my own idea of a file\"]}");   /* any other JSON is the game's business */
    CHECK_EQ(kb_cart_check(dir, NULL, NULL, NULL), 0);
    /* a .kbx packed into the folder is not packed again */
    int n1 = 0, n2 = 0;
    path(kbx, sizeof kbx, "STRICT/strict.kbx");
    for (int i = 0; i < 3; i++) CHECK(kb_cart_pack(dir, kbx, err, sizeof err));
    CHECK_EQ(kb_cart_check(dir, NULL, NULL, &n1), 0);
    CHECK_EQ(kb_cart_check(kbx, NULL, NULL, &n2), 0);
    CHECK_EQ(n1, n2);
    /* a native cartridge: a library for another machine than it says is a mistake, one that is not there a warning */
    path(dir, sizeof dir, "STRICTC");
    make_good_cart(dir);
    char text[600];
    snprintf(text, sizeof text, "{\"kirabako\":1,\"id\":\"dev.test.c\",\"name\":\"C\",\"developer\":\"T\",\"version\":\"1\",\"type\":\"game\",\"engine\":\"0.1.0\","
             "\"runtime\":\"native\",\"native\":{\"%s\":\"bin/a.so\",\"linux-armhf\":\"bin/none.so\"}}", kb_cart_host_arch());
    puts_(dir, "manifest.json", text);
    char junk[200];
    memset(junk, 'x', sizeof junk - 1);
    junk[sizeof junk - 1] = 0;
    puts_(dir, "bin/a.so", junk);
    memset(&f, 0, sizeof f);
    CHECK_EQ(kb_cart_check(dir, on_finding, &f, NULL), 1);
    CHECK(!strcmp(f.rel, "bin/a.so") && strstr(f.text, kb_cart_host_arch()));
}

/* the check reads every file of a .kbx, not only the script and the icon the manifest names */
static void test_check_reads_the_whole_archive(void) {
    char dir[300], kbx[300], err[160];
    path(dir, sizeof dir, "CHECKME");
    make_good_cart(dir);
    puts_(dir, "assets/zz.csv", "1,2,3\n4,5,6\n");
    path(kbx, sizeof kbx, "checkme.kbx");
    CHECK(kb_cart_pack(dir, kbx, err, sizeof err));
    findings f = { 0 };
    int files = 0, folder_files = 0;
    CHECK_EQ(kb_cart_check(dir, NULL, NULL, &folder_files), 0);
    CHECK_EQ(kb_cart_check(kbx, on_finding, &f, &files), 0);
    CHECK_EQ(files, folder_files);
    size_t n;
    uint8_t *b = slurp(kbx, &n);
    size_t at = 0;
    while (b && at + 6 <= n && memcmp(b + at, "4,5,6\n", 6)) at++;
    CHECK(b && at + 6 <= n);
    if (!b || at + 6 > n) { free(b); return; }
    b[at] ^= 1;
    spit(kbx, b, n);
    free(b);
    memset(&f, 0, sizeof f);
    CHECK_EQ(kb_cart_check(kbx, on_finding, &f, &files), 1);
    CHECK_EQ(f.problems, 1);
    CHECK(!strcmp(f.rel, "assets/zz.csv") && strstr(f.text, "damaged"));
    /* a folder with more files than fit a fixed list: all of them too */
    for (int i = 0; i < 600; i++) { char rel[40]; snprintf(rel, sizeof rel, "many/f%03d.txt", i); puts_(dir, rel, "x"); }
    int more = 0;
    CHECK_EQ(kb_cart_check(dir, NULL, NULL, &more), 0);
    CHECK_EQ(more, folder_files + 600);
}

/* a refused manifest says which word is wrong, and what was probably meant */
static void test_manifest_errors_name_the_word(void) {
    char err[200];
    CHECK_EQ(parse_with("\"UP\"", "\"TURBO\"", err), KB_CART_BAD_MANIFEST);
    CHECK(strstr(err, "TURBO") && strstr(err, "SELECT"));
    CHECK_EQ(parse_with("\"UP\"", "7", err), KB_CART_BAD_MANIFEST);
    CHECK(strstr(err, "names") != NULL);
    CHECK_EQ(parse_with("\"palette\": [", "\"palette\": \"kawai\", \"x\": [", err), KB_CART_BAD_MANIFEST);
    CHECK(strstr(err, "\"kawai\"") && strstr(err, "did you mean \"Kawaii\"?"));
    CHECK_EQ(parse_with("\"palette\": [", "\"palette\": \"Coton Candy\", \"x\": [", err), KB_CART_BAD_MANIFEST);
    CHECK(strstr(err, "\"Cotton Candy\"") != NULL);
    CHECK_EQ(parse_with("\"palette\": [", "\"palette\": \"qqqqqqqqqqqqqqqq\", \"x\": [", err), KB_CART_BAD_MANIFEST);
    CHECK(strstr(err, "qqqq") && !strstr(err, "did you mean"));
}

static void test_archive(void) {
    char dir[300], kbx[300], err[160];
    path(dir, sizeof dir, "PACKME");
    make_good_cart(dir);
    puts_(dir, ".DS_Store", "junk");                /* hidden files are left out */
    path(kbx, sizeof kbx, "packed.kbx");
    bool ok = kb_cart_pack(dir, kbx, err, sizeof err);
    if (!ok) fprintf(stderr, "  pack: %s\n", err);
    CHECK(ok);
    CHECK(kb_cart_candidate(kbx));
    kb_cart_result r;
    kb_cart *c = kb_cart_open(kbx, &r, err, sizeof err);
    CHECK(c != NULL);
    if (!c) return;
    CHECK(kb_cart_is_archive(c));
    CHECK(strcmp(kb_cart_info(c)->id, "dev.kirabako.test") == 0);
    uint8_t *data;
    size_t len;
    CHECK(kb_cart_read(c, "game/main.lua", &data, &len, err, sizeof err));
    CHECK(len == strlen("function draw() kb.cls(0) end\n") && memcmp(data, "function", 8) == 0);
    free(data);
    CHECK(!kb_cart_exists(c, ".DS_Store"));
    char rows[16][17];
    CHECK(kb_cart_icon16(c, rows));
    CHECK(kb_cart_present(c));
    kb_cart_close(c);

    /* packing is deterministic */
    char kbx2[300];
    path(kbx2, sizeof kbx2, "packed2.kbx");
    CHECK(kb_cart_pack(dir, kbx2, err, sizeof err));
    size_t n1, n2;
    uint8_t *a = slurp(kbx, &n1), *b = slurp(kbx2, &n2);
    CHECK(n1 == n2 && memcmp(a, b, n1) == 0);
    free(b);

    /* a flipped data byte fails the checksum for that file only */
    char dmg[300];
    path(dmg, sizeof dmg, "damaged.kbx");
    uint8_t *d = malloc(n1);
    memcpy(d, a, n1);
    d[n1 - 1] ^= 0x40;   /* files are stored sorted (assets/, game/, icon.png, manifest.json): the last byte is the manifest's */
    spit(dmg, d, n1);
    c = kb_cart_open(dmg, &r, err, sizeof err);
    CHECK(c == NULL);
    CHECK(strstr(err, "checksum") != NULL);
    free(d);

    /* fuzz the archive: every outcome is a clean refusal or a valid cartridge */
    for (int it = 0; it < 1500; it++) {
        d = malloc(n1);
        memcpy(d, a, n1);
        int k = 1 + (int)(kbt_rand() % 3);
        for (int j = 0; j < k; j++) {
            size_t pos = it % 2 ? kbt_rand() % (n1 < 300 ? n1 : 300) : kbt_rand() % n1;   /* bias to the directory */
            d[pos] = (uint8_t)kbt_rand();
        }
        size_t len2 = it % 9 == 0 ? kbt_rand() % n1 : n1;
        spit(dmg, d, len2);
        c = kb_cart_open(dmg, &r, err, sizeof err);
        if (c) {
            CHECK(r == KB_CART_OK || r == KB_CART_UNSUPPORTED);
            uint8_t *x;
            size_t xl;
            if (kb_cart_read(c, "assets/level.csv", &x, &xl, NULL, 0)) free(x);
            kb_cart_icon16(c, rows);
            kb_cart_close(c);
        }
        free(d);
    }
    free(a);

    /* hand-made hostile archives */
    struct { const char *name; uint8_t bytes[64]; size_t n; } evil[] = {
        { "bad magic", { 'K', 'B', 'X', '2', 1, 0, 0, 0, 0, 0, 0, 0 }, 12 },
        { "zero entries", { 'K', 'B', 'X', '1', 0, 0, 0, 0, 0, 0, 0, 0 }, 12 },
        { "huge count", { 'K', 'B', 'X', '1', 0xFF, 0xFF, 0xFF, 0x7F, 0, 0, 0, 0 }, 12 },
        { "dotdot path", { 'K', 'B', 'X', '1', 1, 0, 0, 0, 17, 0, 0, 0, 3, 0, '.', '.', '/', 29, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, 29 },
        { "out of bounds", { 'K', 'B', 'X', '1', 1, 0, 0, 0, 27, 0, 0, 0, 13, 0, 'm', 'a', 'n', 'i', 'f', 'e', 's', 't', '.', 'j', 's', 'o', 'n',
                             39, 0, 0, 0, 0xFF, 0xFF, 0, 0, 0, 0, 0, 0 }, 39 },
    };
    for (size_t i = 0; i < sizeof evil / sizeof *evil; i++) {
        spit(dmg, evil[i].bytes, evil[i].n);
        c = kb_cart_open(dmg, &r, err, sizeof err);
        if (c) fprintf(stderr, "  accepted evil archive: %s\n", evil[i].name);
        CHECK(c == NULL);
        kb_cart_close(c);
    }
    /* a non-.kbx file is not a candidate */
    char txt[300];
    path(txt, sizeof txt, "notes.txt");
    puts_(tmp_root, "notes.txt", "hello");
    CHECK(!kb_cart_candidate(txt));
}

static void test_pack_refusals(void) {
    char dir[300], out[300], err[160];
    path(out, sizeof out, "refused.kbx");
    path(dir, sizeof dir, "BADNAME");
    make_good_cart(dir);
    puts_(dir, "assets/my sprite.png", "x");
    CHECK(!kb_cart_pack(dir, out, err, sizeof err));
    CHECK(strstr(err, "my sprite.png") != NULL);
    CHECK(access(out, F_OK) != 0);
    path(dir, sizeof dir, "HASLINK");
    make_good_cart(dir);
    char lk[400];
    snprintf(lk, sizeof lk, "%s/assets/l.csv", dir);
    if (kbt_links_work(tmp_root)) {
        CHECK(symlink("level.csv", lk) == 0);
        CHECK(!kb_cart_pack(dir, out, err, sizeof err));
        CHECK(strstr(err, "link") != NULL);
    }
    path(dir, sizeof dir, "BROKEN");
    CHECK(!kb_cart_pack(dir, out, err, sizeof err));
}

int main(void) {
    snprintf(tmp_root, sizeof tmp_root, "/tmp/kb_cart_test_%d", (int)getpid());
    mkdirs(tmp_root);
    RUN(test_json_valid);
    RUN(test_json_invalid);
    RUN(test_json_fuzz);
    RUN(test_png_vectors);
    RUN(test_png_to_surface);
    RUN(test_png_rejects);
    RUN(test_manifest);
    RUN(test_paths);
    RUN(test_folder_cart);
    RUN(test_bad_folders);
#ifndef _WIN32
    RUN(test_pack_on_a_full_disk);
#endif
    RUN(test_check_reads_the_whole_archive);
    RUN(test_check_reads_like_the_console);
    RUN(test_manifest_errors_name_the_word);
    RUN(test_archive);
    RUN(test_pack_refusals);
    char cmd[300];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", tmp_root);
    if (system(cmd) != 0) fprintf(stderr, "  (could not remove %s)\n", tmp_root);
    TEST_MAIN_END();
}

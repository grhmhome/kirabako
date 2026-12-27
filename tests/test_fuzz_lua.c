/* The whole Lua API called with nonsense, by a cartridge (tests/data/fuzz.lua): wrong kinds and numbers of arguments, huge
 * numbers, NaN, objects that were collected already, tables whose metatables raise errors, from coroutines, finalizers and
 * callbacks. Build with -DKIRABAKO_SANITIZE=ON to have every wrong memory access found.
 *   test_fuzz_lua [how many cartridge runs] [first seed] [frames each] */
#include "kb_test.h"
#include "kb_runtime.h"
#include "kbt_win.h"

#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static char root[300];
static void put(const char *rel, const void *data, size_t len) {
    char p[600];
    snprintf(p, sizeof p, "%s/cart/%s", root, rel);
    FILE *f = fopen(p, "wb");
    if (f) { fwrite(data, 1, len, f); fclose(f); }
    CHECK(f != NULL);
}
static void puts_(const char *rel, const char *text) { put(rel, text, strlen(text)); }
static void copy(const char *rel, const char *datafile) {
    static char buf[1 << 17];
    char p[600];
    snprintf(p, sizeof p, "%s/%s", KB_TEST_DATA_DIR, datafile);
    FILE *f = fopen(p, "rb");
    size_t n = f ? fread(buf, 1, sizeof buf, f) : 0;
    if (f) fclose(f);
    CHECK(n > 0);
    put(rel, buf, n);
}

static void make_cart(void) {
    char p[600];
    mkdir(root, 0755);
    snprintf(p, sizeof p, "%s/cart", root);
    mkdir(p, 0755);
    puts_("manifest.json", "{\"kirabako\":1,\"id\":\"test.fuzz\",\"name\":\"Fuzz\",\"developer\":\"Tests\",\"version\":\"1.0\","
                           "\"type\":\"game\",\"runtime\":\"lua\",\"entry\":\"main.lua\",\"engine\":\"0.1.0\"}");
    copy("main.lua", "fuzz.lua");
    copy("s.ogg", "stereo.ogg");
    puts_("mod.lua", "kb.cls(1) return { 1 }");
    puts_("map.csv", "1,2,3,-1\n4,5,,7\n1023,0,1,2\n");
    puts_("cube.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\nv 0 0 1\nf 1 2 3\nf 1 3 4\nf 1 4 2\nf 2 4 3\n");
    puts_("bad.png", "\x89PNG\r\n\x1a\nxxxx");
    puts_("song.json", "{\"kirabako_song\":1,\"bpm\":180,\"length\":384,\"loop\":true,\"loop_start\":5,\"loop_end\":300,"
                       "\"markers\":[{\"name\":\"b\",\"tick\":192}],\"tempos\":[{\"tick\":60,\"bpm\":390}],\"tracks\":["
                       "{\"name\":\"lead\",\"instrument\":{\"wave\":\"sample\",\"sample\":\"s.ogg\",\"root\":9,\"loop_start\":2,\"loop_end\":9},\"notes\":\"0 96 99 100 96 96 127 100\"},"
                       "{\"name\":\"b\",\"instrument\":{\"wave\":\"noise\"},\"notes\":\"0 38 45 100 0 38 46 100 0 38 47 100 0 38 48 9\"}]}");
    static uint8_t px[24 * 16];
    for (size_t i = 0; i < sizeof px; i++) px[i] = (uint8_t)(i % 7 < 5 ? i % 7 : 5);
    static const uint32_t pal[6] = { 0x000000, 0x404040, 0x808080, 0xc0c0c0, 0xffffff, 0xff00ff };
    size_t n = 0;
    uint8_t *png = kb_png_encode_indexed(px, 24, 16, pal, 6, 5, &n);
    CHECK(png != NULL);
    if (png) put("a.png", png, n);
    free(png);
}

int main(int argc, char **argv) {
    const int runs = argc > 1 ? atoi(argv[1]) : 40, frames = argc > 3 ? atoi(argv[3]) : 30;
    const unsigned first = argc > 2 ? (unsigned)atoi(argv[2]) : 1;
    snprintf(root, sizeof root, "/tmp/kb_fuzz_%d", (int)getpid());
    kb_log_set_stderr(false);
    kb_engine_init();
    make_cart();
    const int surfaces = kb_surface_live_count();
    static int16_t snd[2 * 735];
    int stopped = 0;
    for (int i = 0; i < runs; i++) {
        char p[600], err[200] = "";
        snprintf(p, sizeof p, "%s/cart", root);
        kb_cart_result r;
        kb_cart *c = kb_cart_open(p, &r, err, sizeof err);
        CHECK(c != NULL);
        if (!c) break;
        kb_session_opts o = kb_session_opts_default();
        o.seed = first + (unsigned)i;
        o.save_dir = root;
        o.lua_budget = 300;
        if (i % 4 == 3) o.lua_memory = 700 * 1024;   /* some with hardly any memory: everything that can fail there does */
        if (argc > 1) { printf("seed %u\n", first + (unsigned)i); fflush(stdout); }
        const clock_t t0 = clock();
        kb_session *s = kb_session_start(c, &o, err, sizeof err);
        CHECK(s != NULL);
        for (int f = 0; f < frames && s; f++) {
            kb_input_update((kb_buttons)(f * 37));
            kb_session_update(s);
            kb_session_draw(s);
            kb_audio_mix(snd, 735);
            const kb_frame_report fr = kbt_frame();
            CHECK(fr.ok);
            if (kb_session_failed(s)) {
                if (argc > 1) printf("  frame %d: %s\n", f, kb_session_error(s));
                stopped++;
                break;
            }
        }
        kb_session_end(s);
        CHECK_EQ(kb_surface_live_count(), surfaces);   /* every picture given back */
        CHECK_EQ(kb_audio_active_voices(), 0);
        const double took = (double)(clock() - t0) / CLOCKS_PER_SEC;
        if (argc > 1 && took > 5) printf("  took %.1f s\n", took);
    }
    if (argc > 1) printf("%d of %d stopped with an error screen\n", stopped, runs);
    char cmd[400];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", root);
    if (system(cmd) != 0) fprintf(stderr, "  (could not remove %s)\n", root);
    TEST_MAIN_END();
}

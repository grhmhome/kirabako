/* Cartridge runtime: Lua API, sandbox, limits, error screens, scenes, framework, audio formats, saves,
 * card removal and native cartridges. Every frame is validated against the five-colour rule. */
#define _DEFAULT_SOURCE
#include "kb_test.h"
#include "kb_runtime.h"
#include "kb_runtime_internal.h"
#include "kirabako/kb_song.h"

#include <math.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <stdbool.h>
#include "kbt_win.h"

#ifndef KB_TEST_DATA_DIR
#error "KB_TEST_DATA_DIR must point at tests/data"
#endif

static char tmp_root[256];
static int bad_frames;

static void mkdirs(const char *p) {
    char b[512];
    snprintf(b, sizeof b, "%s", p);
    for (char *s = b + 1; *s; s++) if (*s == '/') { *s = 0; mkdir(b, 0755); *s = '/'; }
    mkdir(b, 0755);
}
static void put(const char *dir, const char *rel, const void *data, size_t len) {
    char p[512], d[512];
    snprintf(p, sizeof p, "%s/%s", dir, rel);
    snprintf(d, sizeof d, "%s", p);
    char *slash = strrchr(d, '/');
    if (slash) { *slash = 0; mkdirs(d); }
    FILE *f = fopen(p, "wb");
    if (f) { fwrite(data, 1, len, f); fclose(f); }
}
static void puts_(const char *dir, const char *rel, const char *text) { put(dir, rel, text, strlen(text)); }
static bool copy_data(const char *dir, const char *rel, const char *datafile) {
    char p[512];
    snprintf(p, sizeof p, "%s/%s", KB_TEST_DATA_DIR, datafile);
    FILE *f = fopen(p, "rb");
    if (!f) return false;
    static uint8_t buf[1 << 16];
    size_t n = fread(buf, 1, sizeof buf, f);
    fclose(f);
    put(dir, rel, buf, n);
    return true;
}

/* Make a Lua cartridge folder named `name` whose main.lua is `src`. Returns its path (static buffer). */
static const char *lua_cart(const char *name, const char *src) {
    static char dir[400];
    snprintf(dir, sizeof dir, "%s/%s", tmp_root, name);
    mkdirs(dir);
    char m[1024];
    snprintf(m, sizeof m,
             "{\"kirabako\":1,\"id\":\"test.%s\",\"name\":\"%s\",\"developer\":\"Tests\",\"version\":\"1.0\","
             "\"type\":\"game\",\"runtime\":\"lua\",\"entry\":\"game/main.lua\",\"engine\":\"0.1.0\"}", name, name);
    puts_(dir, "manifest.json", m);
    puts_(dir, "game/main.lua", src);
    return dir;
}

static kb_session *start(const char *dir, const kb_session_opts *o) {
    char err[200] = "";
    kb_cart_result r;
    kb_cart *c = kb_cart_open(dir, &r, err, sizeof err);
    if (!c) { fprintf(stderr, "  open %s: %s\n", dir, err); return NULL; }
    kb_session_opts d = kb_session_opts_default();
    kb_session *s = kb_session_start(c, o ? o : &d, err, sizeof err);
    if (!s) fprintf(stderr, "  start %s: %s\n", dir, err);
    return s;
}

static void frame(kb_session *s, kb_buttons held) {
    kb_input_update(held);
    kb_session_update(s);
    kb_session_draw(s);
    kb_frame_report r = kbt_frame();
    if (!r.ok) bad_frames++;
}
static void run(kb_session *s, int n) { for (int i = 0; i < n; i++) frame(s, 0); }

#define B(x) KB_BTN_MASK(KB_BTN_##x)

/* ------------------------------------------------------------------ basics */
static void test_draw_and_input(void) {
    const char *d = lua_cart("basic",
        "local x = 10\n"
        "function init() kb.palette({'#000000','#333333','#777777','#bbbbbb','#ffffff'}) end\n"
        "function update() if kb.btn('RIGHT') then x = x + 2 end if kb.btnp(kb.A) then x = 0 end end\n"
        "function draw() kb.cls(1) kb.rectfill(x, 50, 10, 10, 4) kb.text('HI', 0, 0, 3) kb.circ(120,120,20,2) end\n");
    kb_session *s = start(d, NULL);
    CHECK(s != NULL);
    if (!s) return;
    run(s, 3);
    if (kb_session_failed(s)) fprintf(stderr, "  basic: %s\n", kb_session_error(s));
    CHECK(!kb_session_failed(s));
    CHECK_EQ(kb_pget(15, 55), 4);
    CHECK_EQ(kb_pget(5, 100), 1);
    CHECK(kb_palette_get()->colors[4].r == 0xff && kb_palette_get()->colors[1].g == 0x33);
    for (int i = 0; i < 10; i++) frame(s, B(RIGHT));
    CHECK_EQ(kb_pget(35, 55), 4);
    CHECK_EQ(kb_pget(15, 55), 1);
    frame(s, B(A));
    CHECK_EQ(kb_pget(5, 55), 4);
    CHECK_EQ(kb_session_ticks(s), 14);
    kb_session_end(s);
}

/* the OS starts a cartridge in its update and draws in the same frame: draw() must never come before update() */
static void test_update_before_draw(void) {
    const char *dir = lua_cart("order", "local cam\n"
        "function update() cam = { x = 10 } end\n"
        "function draw() kb.cls(1); kb.pset(cam.x, 0, 4) end\n");
    kb_session *s = start(dir, NULL);
    CHECK(s != NULL);
    if (!s) return;
    kb_session_draw(s);                       /* before any update */
    CHECK(!kb_session_failed(s));
    run(s, 3);
    CHECK(!kb_session_failed(s));
    CHECK_EQ(kb_pget(10, 0), 4);
    kb_session_end(s);
}

static void test_manifest_palette_applied(void) {
    char dir[400];
    snprintf(dir, sizeof dir, "%s/palcart", tmp_root);
    mkdirs(dir);
    puts_(dir, "manifest.json",
          "{\"kirabako\":1,\"id\":\"test.pal\",\"name\":\"Pal\",\"developer\":\"T\",\"version\":\"1\",\"type\":\"demo\","
          "\"runtime\":\"lua\",\"entry\":\"main.lua\",\"engine\":\"0.1.0\",\"palette\":[\"#010203\",\"#111111\",\"#222222\",\"#333333\",\"#444444\"]}");
    puts_(dir, "main.lua", "function draw() kb.cls(0) end");
    kb_session *s = start(dir, NULL);
    CHECK(s != NULL);
    if (!s) return;
    CHECK(kb_palette_get()->colors[0].r == 1 && kb_palette_get()->colors[0].b == 3);
    run(s, 2);
    kb_session_end(s);
}

/* ------------------------------------------------------------------ errors */
static void expect_failure(const char *name, const char *src, const char *needle, int frames) {
    kb_session *s = start(lua_cart(name, src), NULL);
    CHECK(s != NULL);
    if (!s) return;
    run(s, frames);
    CHECK(kb_session_failed(s));
    const char *e = kb_session_error(s);
    if (!strstr(e, needle)) fprintf(stderr, "  [%s] expected \"%s\" in: %s\n", name, needle, e);
    CHECK(strstr(e, needle) != NULL);
    /* the error screen is on screen and obeys the five-colour rule */
    kb_frame_report r = kbt_frame();
    CHECK(r.ok);
    CHECK(kbt_count_index(2) > 1000);   /* title bar */
    kb_session_end(s);
}

static void test_errors(void) {
    expect_failure("syntax", "function draw(\n kb.cls(0)\nend", "main.lua:2", 1);
    expect_failure("runtime_err", "function update() local t = nil; t.x = 1 end", "main.lua:1", 2);
    expect_failure("bad_colour", "function draw() kb.rectfill(0,0,10,10,7) end", "colours are 0..4", 1);
    expect_failure("bad_button", "function update() kb.btn('TURBO') end", "unknown button", 1);
    expect_failure("missing_asset", "function init() kb.image('assets/nope.png') end", "nope.png", 1);
    expect_failure("error_call", "function update() if kb.frame() == 3 then error('boom at three') end end", "boom at three", 5);
    expect_failure("init_error", "function init() error('bad init') end", "bad init", 1);
    expect_failure("misspelt", "function draw() kb.circfil(1,1,1,1) end", "did you mean kb.circfill?", 1);
    expect_failure("without_kb", "function draw() rectfill(1,1,1,1,1) end", "did you mean kb.rectfill?", 1);
    expect_failure("own_function", "local t = {} function draw() t.explode() end", "'explode')", 1);
    expect_failure("scene_missing", "function init() kb.scene.go('nowhere') end", "no scene called 'nowhere'", 1);
}

static void test_limits(void) {
    kb_session_opts o = kb_session_opts_default();
    o.lua_budget = 2000;          /* 2 M instructions per call: fast tests */
    o.lua_memory = 8u << 20;
    kb_session *s;
    s = start(lua_cart("loop", "function update() while true do end end"), &o);
    run(s, 1);
    CHECK(kb_session_failed(s) && strstr(kb_session_error(s), "took too long"));
    kb_session_end(s);
    /* pcall cannot swallow the timeout */
    s = start(lua_cart("loop_pcall", "function update() while true do pcall(function() while true do end end) end end"), &o);
    run(s, 1);
    CHECK(kb_session_failed(s) && strstr(kb_session_error(s), "took too long"));
    kb_session_end(s);
    /* inside a coroutine too */
    s = start(lua_cart("loop_co", "function update() local co = coroutine.wrap(function() while true do end end) co() end"), &o);
    run(s, 1);
    CHECK(kb_session_failed(s) && strstr(kb_session_error(s), "took too long"));
    kb_session_end(s);
    /* memory: tables, strings, images */
    s = start(lua_cart("mem_tables", "local t = {} function update() for i = 1, 100000 do t[#t + 1] = {i, i, i} end end"), &o);
    run(s, 20);
    CHECK(kb_session_failed(s) && strstr(kb_session_error(s), "out of memory"));
    kb_session_end(s);
    s = start(lua_cart("mem_rep", "function init() local s = string.rep('x', 64 * 1024 * 1024) end"), &o);
    CHECK(kb_session_failed(s) && strstr(kb_session_error(s), "out of memory"));
    kb_session_end(s);
    s = start(lua_cart("mem_images", "local keep = {} function update() keep[#keep + 1] = kb.new_image(1024, 1024) end"), &o);
    run(s, 12);
    CHECK(kb_session_failed(s) && strstr(kb_session_error(s), "out of memory"));
    kb_session_end(s);
    /* garbage images are collected rather than counted forever */
    s = start(lua_cart("mem_churn", "function update() local i = kb.new_image(1024, 1024) end"), &o);
    run(s, 40);
    if (kb_session_failed(s)) fprintf(stderr, "  churn: %s\n", kb_session_error(s));
    CHECK(!kb_session_failed(s));
    CHECK(kb_session_lua_memory(s) < (8u << 20));
    kb_session_end(s);
}

static void test_sandbox(void) {
    const char *d = lua_cart("sandbox",
        "assert(io == nil and os == nil and package == nil and debug == nil, 'libs')\n"
        "assert(dofile == nil and loadfile == nil and string.dump == nil, 'base')\n"
        "assert(load('return 1 + 1')() == 2, 'text load')\n"
        "local f, e = load('\\27Lua bytecode')\n"
        "assert(f == nil, 'binary chunks refused')\n"
        "local util = require('lib.util')\n"
        "assert(util.double(21) == 42, 'require')\n"
        "assert(require('lib.util') == util, 'require caches')\n"
        "assert(not pcall(require, '../escape'), 'require path')\n"
        "assert(not pcall(require, 'lib/util'), 'require slash')\n"
        "assert(not pcall(kb.read, '../manifest.json'), 'read path')\n"
        "assert(kb.read('data/level.txt') == 'level one', 'read')\n"
        "assert(kb.exists('data/level.txt') and not kb.exists('nope'), 'exists')\n"
        "assert(getmetatable(kb.new_image(2, 2)) == false, 'metatable hidden')\n"
        "assert(collectgarbage('count') > 0, 'gc count')\n"
        "assert(not pcall(collectgarbage, 'stop'), 'gc stop refused')\n"
        "assert(math.type(kb.rndi(1, 6)) == 'integer', 'rndi')\n"
        "ok = true\n"
        "function draw() kb.cls(ok and 3 or 0) end\n");
    puts_(d, "game/lib/util.lua", "local M = {} function M.double(x) return x * 2 end return M\n");
    puts_(d, "data/level.txt", "level one");
    puts_(tmp_root, "escape.lua", "return 1");
    kb_session *s = start(d, NULL);
    run(s, 1);
    if (kb_session_failed(s)) fprintf(stderr, "  sandbox: %s\n", kb_session_error(s));
    CHECK(!kb_session_failed(s));
    CHECK_EQ(kb_pget(10, 10), 3);
    kb_session_end(s);
    char p[400];
    snprintf(p, sizeof p, "%s/require_loop", tmp_root);
    lua_cart("require_loop", "require('a')");
    puts_(p, "game/a.lua", "require('b')");
    puts_(p, "game/b.lua", "require('a')");
    expect_failure("require_loop", "require('a')", "requires itself", 1);
}

/* ------------------------------------------------------------------ framework through Lua */
static void test_scenes(void) {
    const char *d = lua_cart("scenes",
        "local log = {}\n"
        "kb.scene.add('title', { enter = function() log[#log+1] = 'enter title' end,\n"
        "  update = function() if kb.btnp('A') then kb.scene.go('play', { transition = 'dither', frames = 4, color = 0 }) end end,\n"
        "  draw = function() kb.cls(2) end, leave = function() log[#log+1] = 'leave title' end })\n"
        "kb.scene.add('play', { enter = function() log[#log+1] = 'enter play' end, draw = function() kb.cls(4) end })\n"
        "function init() kb.scene.go('title') end\n"
        "function update() error('global update must not run while scenes are active') end\n"
        "function get_log() return table.concat(log, ',') end\n");
    kb_session *s = start(d, NULL);
    run(s, 2);
    CHECK(!kb_session_failed(s));
    CHECK_EQ(kb_pget(100, 100), 2);
    frame(s, B(A));
    run(s, 2);           /* fading out: mix of 2 and 0 */
    int z = kbt_count_index(0), t = kbt_count_index(2);
    CHECK(z > 1000 && t > 1000);
    run(s, 3);           /* switched; fading in over the new scene */
    run(s, 6);
    CHECK_EQ(kbt_count_index(4), KB_SCREEN_W * KB_SCREEN_H);
    CHECK(!kb_session_failed(s));
    kb_session_end(s);
}

static void test_framework(void) {
    const char *d = lua_cart("framework",
        "local sheet, map, ps, anim, img\n"
        "px, py, hitx, hity = 8, 8, false, false\n"
        "function init()\n"
        "  img = kb.new_image(16, 8)\n"
        "  kb.target(img) kb.cls(-1) kb.rectfill(0, 0, 8, 8, 4) kb.rectfill(8, 0, 8, 8, 2) kb.target()\n"
        "  sheet = kb.sheet(img, 8, 8)\n"
        "  assert(sheet:count() == 2)\n"
        "  map = kb.map('assets/level.csv', 8, 8)\n"
        "  local w, h = map:size() assert(w == 6 and h == 4, 'size ' .. w .. 'x' .. h)\n"
        "  map:solid(1)\n"
        "  assert(map:get(0, 0) == 1 and map:get(1, 1) == -1 and map:get(99, 0) == -1)\n"
        "  anim = kb.anim({0, 1}, 2)\n"
        "  ps = kb.particles(64)\n"
        "end\n"
        "function update()\n"
        "  px, py, hitx, hity = map:move(px, py, 6, 6, 3, 0)\n"
        "  anim:update()\n"
        "  if kb.frame() == 1 then assert(ps:emit(120, 120, 20, { colors = {4, 3}, speed = 1, life = 30 }) == 20) end\n"
        "  ps:update()\n"
        "end\n"
        "function draw()\n"
        "  kb.cls(0)\n"
        "  map:draw(sheet, 0, 0)\n"
        "  anim:draw(sheet, 200, 200)\n"
        "  ps:draw()\n"
        "  kb.rectfill(px, py, 6, 6, 3)\n"
        "  assert(kb.overlap(0,0,10,10, 5,5,10,10) and not kb.overlap(0,0,5,5, 5,5,5,5))\n"
        "  assert(kb.circles(0,0,5, 6,0,2) and kb.inside(1,1, 0,0,2,2))\n"
        "end\n");
    puts_(d, "assets/level.csv", "1,1,1,1,1,1\n1,-1,-1,-1,-1,1\n1,,,,,1\n1,1,1,1,1,1\n");
    kb_session *s = start(d, NULL);
    run(s, 30);
    if (kb_session_failed(s)) fprintf(stderr, "  framework: %s\n", kb_session_error(s));
    CHECK(!kb_session_failed(s));
    /* the player box slid right until it touched the wall at x = 40 (box 6 wide → x = 34) */
    CHECK_EQ(kb_pget(39, 10), 3);
    CHECK_EQ(kb_pget(41, 10), 2);     /* wall tile: value 1 draws sheet cell 1, which is colour 2 */
    CHECK_EQ(kb_pget(2, 2), 2);       /* tile value 1 draws sheet cell 1 = colour 2 */
    kb_session_end(s);
}

/* a part of a map drawn from the middle of it, a tile shown as another (animated tiles), particles drawn as pictures */
static void test_map_parts_and_pictures(void) {
    const char *d = lua_cart("mapparts",
        "local sheet, map, ps\n"
        "function init()\n"
        "  local img = kb.new_image(24, 8)\n"
        "  kb.target(img) kb.rectfill(0, 0, 8, 8, 4) kb.rectfill(8, 0, 8, 8, 2) kb.rectfill(16, 0, 8, 8, 3) kb.target()\n"
        "  sheet = kb.sheet(img, 8, 8)\n"
        "  map = kb.new_map(200, 4, 8, 8)\n"
        "  for x = 0, 199 do map:set(x, 1, x % 2) end\n"
        "  map:solid(1)\n"
        "  map:show(1, 2)\n"
        "  assert(map:get(1, 1) == 1 and map:solid_at(9, 9), 'the map itself stays as it is')\n"
        "  ps = kb.particles(8) ps:sheet(sheet, 3)\n"
        "  assert(ps:emit(150, 150, 1, { speed = 0, gravity = 0, drag = 0, jitter = 0, life = 90 }) == 1)\n"
        "end\n"
        "function update() ps:update() end\n"
        "function draw()\n"
        "  kb.cls(0)\n"
        "  map:draw(sheet, 0, 0, 150, 0, 40, 4)\n"   /* columns 150..189 at the left edge */
        "  ps:draw()\n"
        "end\n");
    kb_session *s = start(d, NULL);
    run(s, 2);
    if (kb_session_failed(s)) fprintf(stderr, "  map parts: %s\n", kb_session_error(s));
    CHECK(!kb_session_failed(s));
    CHECK_EQ(kb_pget(4, 12), 4);       /* column 150 is tile 0 */
    CHECK_EQ(kb_pget(12, 12), 3);      /* column 151 is tile 1, shown as cell 2 */
    CHECK_EQ(kb_pget(236, 12), 3);     /* and so on over the whole screen */
    CHECK_EQ(kb_pget(150, 150), 4);    /* the picture's first frame, its middle at the place */
    CHECK_EQ(kb_pget(146, 146), 4);
    run(s, 40);
    CHECK_EQ(kb_pget(150, 150), 2);    /* the second, halfway through its life */
    run(s, 30);
    CHECK_EQ(kb_pget(150, 150), 3);    /* the last */
    run(s, 30);
    CHECK_EQ(kb_pget(150, 150), 0);
    kb_session_end(s);
}

static void test_audio_and_saves(void) {
    const char *d = lua_cart("audio",
        "local snd, ogg, ogg2, beep\n"
        "function init()\n"
        "  ogg = kb.sound('assets/tone.ogg') ogg2 = kb.sound('assets/stereo.ogg')\n"
        "  assert(math.abs(ogg:length() - 0.5) < 0.05, 'ogg length ' .. ogg:length())\n"
        "  beep = kb.tone('square', 440, 0.1, 0.4)\n"
        "  local v = beep:play(0.5, -0.5)\n"
        "  assert(kb.playing(v), 'playing')\n"
        "  kb.music(ogg2, 0.3)\n"
        "  ogg:loop(0.1, 0.3)\n"
        "  assert(not pcall(ogg.loop, ogg, 0.3, 0.1) and not pcall(ogg.loop, ogg, 0, 9))\n"
        "  ogg:loop()\n"
        "  ogg:loop(0.25)\n"
        "  assert(kb.load() == nil)\n"
        "  assert(kb.save('score=42'))\n"
        "  assert(kb.load() == 'score=42')\n"
        "  assert(not pcall(kb.sound, 'assets/not_audio.txt'))\n"
        "end\n"
        "function update() if kb.frame() % 10 == 0 then kb.tone('noise', 200, 0.05):play() end end\n"
        "function draw() kb.cls(0) end\n");
    CHECK(copy_data(d, "assets/tone.ogg", "tone440.ogg"));
    CHECK(copy_data(d, "assets/stereo.ogg", "stereo.ogg"));
    puts_(d, "assets/not_audio.txt", "hello");
    char saves[400];
    snprintf(saves, sizeof saves, "%s/saves", tmp_root);
    kb_session_opts o = kb_session_opts_default();
    o.save_dir = saves;
    kb_session *s = start(d, &o);
    run(s, 200);   /* many throw-away tones: memory must stay flat */
    if (kb_session_failed(s)) fprintf(stderr, "  audio: %s\n", kb_session_error(s));
    CHECK(!kb_session_failed(s));
    CHECK(kb_session_lua_memory(s) < (4u << 20));
    kb_session_end(s);
    CHECK_EQ(kb_audio_active_voices(), 0);
    char p[500];
    snprintf(p, sizeof p, "%s/test.audio.sav", saves);
    CHECK(access(p, F_OK) == 0);
    /* OGG decoder directly: valid, then damaged copies (ASan run checks bounds) */
    char op[500];
    snprintf(op, sizeof op, "%s/tone440.ogg", KB_TEST_DATA_DIR);
    FILE *f = fopen(op, "rb");
    static uint8_t buf[1 << 16];
    size_t n = f ? fread(buf, 1, sizeof buf, f) : 0;
    if (f) fclose(f);
    char err[120];
    kb_sound *snd = kb_sound_load_mem(buf, n, err, sizeof err);
    CHECK(snd && snd->channels == 1 && snd->rate == 22050 && snd->frames > 10000);
    kb_sound_free(snd);
    for (int it = 0; it < 400; it++) {
        static uint8_t m[1 << 16];
        memcpy(m, buf, n);
        for (int k = 0; k < 4; k++) m[kbt_rand() % n] ^= (uint8_t)(1u << (kbt_rand() % 8));
        size_t len = it % 5 == 0 ? kbt_rand() % n : n;
        kb_sound *x = kb_sound_load_mem(m, len, NULL, 0);
        if (x) { CHECK(x->frames > 0 && x->frames <= KB_SOUND_MAX_FRAMES); kb_sound_free(x); }
    }
}

/* songs from Lua: loading (with a sample from the cartridge), playing, the beat, tempo, mute, jumps, stopping */
static int16_t song_mix[2 * 735];
/* A memory card that takes its time: saving must not stop the game while it does, and nothing may be lost. */
#ifdef __linux__
#include <errno.h>
#include <sys/syscall.h>
static uint64_t kb_test_now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u;
}
static int card_ms, card_broken, card_syncs;
int fsync(int fd) {   /* instead of the C library's */
    card_syncs++;
    if (card_ms) usleep((useconds_t)card_ms * 1000);
    if (card_broken) { errno = EIO; return -1; }
    return (int)syscall(SYS_fsync, fd);
}
static bool saved_is(const char *dir, const char *id, const char *want) {
    char p[600], b[64] = "";
    snprintf(p, sizeof p, "%s/%s.sav", dir, id);
    FILE *f = fopen(p, "rb");
    if (!f) return want == NULL;
    size_t n = fread(b, 1, sizeof b - 1, f);
    fclose(f);
    return want && n == strlen(want) && !memcmp(b, want, n);
}
static void test_slow_card(void) {
    char saves[400], err[160];
    snprintf(saves, sizeof saves, "%s/slow_saves", tmp_root);
    kb_session_opts o = kb_session_opts_default();
    o.save_dir = saves;
    kb_session *s = start(lua_cart("slowcard",
        "local n = 0\n"
        "function update() n = n + 1 if n <= 5 then assert(kb.save('try ' .. n) == true) assert(kb.load() == 'try ' .. n) end end\n"
        "function draw() kb.cls(0) end\n"), &o);
    card_ms = 400;
    card_syncs = 0;
    uint64_t t0 = kb_test_now_ms();
    run(s, 5);
    CHECK(kb_test_now_ms() - t0 < 350);          /* not even one wait for the card */
    CHECK(!kb_session_failed(s));
    CHECK(saved_is(saves, "test.slowcard", NULL));   /* the old file stays (here: none) until the new one is whole */
    kb_session_end(s);                           /* waits: whatever was saved last is there */
    CHECK(saved_is(saves, "test.slowcard", "try 5"));
    CHECK_EQ(card_syncs, 2);                     /* the first one and the newest; those between were never needed */
    card_ms = 0;
    /* two programs' saves one after the other, both kept */
    for (int i = 0; i < 6; i++) CHECK(kb_rt_save(saves, i & 1 ? "test.b" : "test.a", i & 1 ? "bbb" : "aaa", 3, err, sizeof err));
    kb_rt_save_finish();
    CHECK(saved_is(saves, "test.a", "aaa"));
    CHECK(saved_is(saves, "test.b", "bbb"));
    /* a card that fails: the old save stays, and the next kb.save() is told */
    card_broken = 1;
    (void)kb_rt_save(saves, "test.a", "new", 3, err, sizeof err);
    kb_rt_save_finish();
    CHECK(saved_is(saves, "test.a", "aaa"));
    CHECK(!kb_rt_save(saves, "test.a", "new", 3, err, sizeof err));
    card_broken = 0;
    CHECK(kb_rt_save(saves, "test.a", "new", 3, err, sizeof err));
    CHECK(saved_is(saves, "test.a", "new"));     /* waited for, after a failure */
    kb_rt_save_finish();
    CHECK(!kb_runtime_save_lost());
    CHECK(!kb_rt_save("/proc/no-such-folder", "test.a", "x", 1, err, sizeof err));
    CHECK(kb_runtime_save_lost());
    /* a game that was told "saved" before the card failed: known once the session has ended, and only for that one */
    const char *d = lua_cart("brokencard", "function update() if kb.frame() == 2 then assert(kb.save('x')) end end function draw() kb.cls(0) end\n");
    for (int k = 0; k < 2; k++) {
        s = start(d, &o);
        card_broken = !k;
        run(s, 5);
        CHECK(!kb_session_failed(s));
        kb_session_end(s);
        CHECK_EQ(kb_runtime_save_lost(), !k);
        CHECK(saved_is(saves, "test.brokencard", k ? "x" : NULL));
    }
    card_broken = 0;
}
#endif

static void test_songs(void) {
    const char *d = lua_cart("songs",
        "local s, t, bad\n"
        "function init()\n"
        "  s = kb.song('songs/tune.json')\n"
        "  assert(s:length() == 8, 'length ' .. s:length())\n"
        "  assert(s:bpm() == 120 and s:tracks() == 2)\n"
        "  assert(s:marker('b') == 4 and s:marker('nope') == nil)\n"
        "  assert(math.abs(s:seconds() - 4) < 1e-9)\n"
        "  assert(kb.song_beat() == nil and not kb.song_playing())\n"
        "  local ok, e = pcall(kb.song, 'songs/bad.json')\n"
        "  assert(not ok and e:find('kirabako_song'), e)\n"
        "  ok, e = pcall(kb.song, 'songs/nosample.json')\n"
        "  assert(not ok and e:find('missing.wav'), e)\n"
        "  assert(not pcall(kb.song_mute, 9, true))\n"
        "  assert(not pcall(kb.song_tempo, 1000))\n"
        "  s:play(0.8)\n"
        "  assert(kb.song_playing())\n"
        "end\n"
        "function update()\n"
        "  local f = kb.frame()\n"
        "  if f == 60 then t = kb.song_beat() kb.log('beat ' .. string.format('%.2f', t)) end\n"
        "  if f == 61 then kb.song_mute(2, true) kb.song_tempo(240) end\n"
        "  if f == 91 then kb.log('fast ' .. string.format('%.2f', kb.song_beat() - t)) kb.song_tempo(0) end\n"
        "  if f == 92 then assert(kb.song_jump('b')) kb.log('jump ' .. kb.song_beat()) end\n"
        "  if f == 93 then kb.music() kb.log('stopped ' .. tostring(kb.song_playing())) end\n"
        "  if f == 94 then s:play(1, 6) kb.log('from ' .. kb.song_beat()) end\n"
        "  if f == 95 then kb.song_stop() end\n"
        "end\n"
        "function draw() kb.cls(0) end\n");
    puts_(d, "songs/tune.json",
          "{\"kirabako_song\":1,\"bpm\":120,\"length\":384,\"loop\":true,\"markers\":[{\"name\":\"b\",\"tick\":192}],\"tracks\":["
          "{\"name\":\"lead\",\"instrument\":{\"wave\":\"sample\",\"sample\":\"assets/tone.ogg\",\"root\":69},\"notes\":\"0 96 69 100 96 96 72 100\"},"
          "{\"name\":\"bass\",\"instrument\":{\"wave\":\"triangle\"},\"notes\":\"0 384 45 100\"}]}");
    puts_(d, "songs/bad.json", "{\"tracks\":[]}");
    puts_(d, "songs/nosample.json", "{\"kirabako_song\":1,\"tracks\":[{\"instrument\":{\"wave\":\"sample\",\"sample\":\"assets/missing.wav\"}}]}");
    CHECK(copy_data(d, "assets/tone.ogg", "tone440.ogg"));
    kb_session *s = start(d, NULL);
    if (!s) return;
    for (int i = 0; i < 100; i++) {   /* a speaker's worth of sound for each frame */
        frame(s, 0);
        kb_audio_mix(song_mix, 735);
    }
    if (kb_session_failed(s)) fprintf(stderr, "  songs: %s\n", kb_session_error(s));
    CHECK(!kb_session_failed(s));
    char log[4000] = "";
    for (int i = 0; i < kb_log_count(); i++)
        if (strstr(kb_log_line(i), "[test.songs]") && strlen(log) + strlen(kb_log_line(i)) + 2 < sizeof log) { strcat(log, kb_log_line(i)); strcat(log, "|"); }
    const char *bt = strstr(log, "beat "), *fs = strstr(log, "fast ");
    double beat = bt ? atof(bt + 5) : -1, fast = fs ? atof(fs + 5) : -1;
    CHECK(fabs(beat - 2.0) < 0.05);   /* about 60 frames at 120 beats a minute: two beats */
    CHECK(fabs(fast - 2.0) < 0.05);   /* 30 frames at 240: two more */
    CHECK(strstr(log, "jump 4.0") != NULL);
    CHECK(strstr(log, "stopped false") != NULL);                   /* kb.music() stops a song too */
    CHECK(strstr(log, "from 6.0") != NULL);
    if (!strstr(log, "from 6.0")) printf("  (log: %s)\n", log);
    CHECK(!kb_song_playing());
    kb_session_end(s);
    CHECK(!kb_song_playing());
}

static void test_log(void) {
    kb_session *s = start(lua_cart("logger", "function init() kb.log('hello', 42, true, nil) print('via print') end"), NULL);
    CHECK(s && !kb_session_failed(s));
    bool a = false, b = false;
    for (int i = 0; i < kb_log_count(); i++) {
        const char *l = kb_log_line(i);
        if (strstr(l, "[test.logger] hello 42 true nil") && !strstr(l, "userdata")) a = true;
        if (strstr(l, "[test.logger] via print")) b = true;
    }
    CHECK(a && b);
    kb_session_end(s);
}

static void test_quit_and_removal(void) {
    kb_session *s = start(lua_cart("quitter", "function update() if kb.btnp('START') then kb.quit() end end function draw() kb.cls(1) end"), NULL);
    run(s, 2);
    CHECK(!kb_session_quit_requested(s));
    frame(s, B(START));
    CHECK(kb_session_quit_requested(s));
    kb_session_end(s);

    const char *d = lua_cart("removable", "function draw() kb.cls(3) end");
    kb_session_opts o = kb_session_opts_default();
    o.presence_check = 5;
    s = start(d, &o);
    run(s, 6);
    CHECK(!kb_session_failed(s));
    char m[500], m2[500];
    snprintf(m, sizeof m, "%s/manifest.json", d);
    snprintf(m2, sizeof m2, "%s/manifest.moved", d);
    CHECK(rename(m, m2) == 0);
    run(s, 6);
    CHECK(kb_session_failed(s));
    CHECK(kb_session_card_removed(s));
    kb_frame_report r = kbt_frame();
    CHECK(r.ok);
    kb_session_end(s);
    rename(m2, m);
}

static void test_archive_cart(void) {
    const char *d = lua_cart("packed_src", "local util = require('util') function draw() kb.cls(util.c) end");
    puts_(d, "game/util.lua", "return { c = 2 }");
    char kbx[400], err[200];
    snprintf(kbx, sizeof kbx, "%s/packed.kbx", tmp_root);
    CHECK(kb_cart_pack(d, kbx, err, sizeof err));
    kb_session *s = start(kbx, NULL);
    run(s, 2);
    CHECK(s && !kb_session_failed(s));
    CHECK_EQ(kb_pget(0, 0), 2);
    kb_session_end(s);
}

/* ------------------------------------------------------------------ 3D from Lua */
static void test_lua_3d(void) {
    const char *d = lua_cart("lua3d",
        "local cube, tri, model, plain, glow, tex, m\n"
        "function init()\n"
        "  cube = kb.shape.cube(2)\n"
        "  local nv, nt = cube:counts() assert(nv == 24 and nt == 12, 'cube counts ' .. nv .. ' ' .. nt)\n"
        "  tri = kb.new_mesh({ {-1,-1,0}, {1,-1,0}, {0,1,0, 0.5,0} }, { {1,2,3} })\n"
        "  model = kb.model('assets/thing.obj')\n"
        "  local x0, y0, z0, x1 = model:bounds() assert(x0 == 0 and x1 == 1)\n"
        "  plain = kb.material({ colors = {1, 4} })\n"
        "  glow = kb.material({ color = 4, lut = { 3, {3,3,3,3,4} } })\n"
        "  local img = kb.new_image(8, 8) kb.target(img) kb.cls(2) kb.target()\n"
        "  tex = kb.material({ texture = img, steps = 2, unlit = true })\n"
        "  m = kb.mat4():translate(0, 0, 0):rotate_y(0.5):scale(1)\n"
        "  local px, py, pz = kb.mat4():translate(1, 2, 3):point(0, 0, 0) assert(px == 1 and py == 2 and pz == 3)\n"
        "  assert(not pcall(kb.d3.draw, cube, plain), 'draw needs begin')\n"
        "  assert(not pcall(kb.material, { colors = {4, 1} }), 'dark > light')\n"
        "  assert(not pcall(kb.material, { lut = { {1,2,3} } }), 'short lut level')\n"
        "  assert(not pcall(kb.new_mesh, { {0,0,0}, {1,0,0}, {0,1,0} }, { {1,2,4} }), 'bad index')\n"
        "  assert(not pcall(kb.model, 'assets/missing.obj'))\n"
        "  assert(not pcall(kb.d3.perspective, 200))\n"
        "end\n"
        "function draw()\n"
        "  kb.cls(0)\n"
        "  kb.d3.camera(0, 0, 6, 0, 0, 0)\n"
        "  kb.d3.perspective(60)\n"
        "  kb.d3.light(0, 0, 1, 0.2, 0.8)\n"
        "  kb.d3.begin()\n"
        "  kb.d3.draw(cube, plain, m)\n"
        "  kb.d3.draw(tri, glow, { x = -2.5, y = 1.5 })\n"
        "  kb.d3.draw(model, tex, { x = 1.8, y = -2.2 })\n"
        "  local sx, sy, depth = kb.d3.project(0, 0, 0)\n"
        "  assert(math.abs(sx - 120) < 0.01 and math.abs(sy - 120) < 0.01 and math.abs(depth - 6) < 1e-4, 'project')\n"
        "  assert(kb.d3.project(0, 0, 10) == nil, 'behind the camera')\n"
        "  local st = kb.d3.stats() assert(st.triangles > 0 and st.pixels > 1000)\n"
        "end\n");
    puts_(d, "assets/thing.obj", "v 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nf 1 2 3 4\n");
    kb_session *s = start(d, NULL);
    run(s, 2);
    if (kb_session_failed(s)) fprintf(stderr, "  lua3d: %s\n", kb_session_error(s));
    CHECK(!kb_session_failed(s));
    CHECK(kb_pget(120, 120) >= 1);                 /* the cube is in the middle */
    CHECK_EQ(kb_pget(3, 3), 0);
    int glowpx = 0, texpx = 0;
    for (int y = 40; y < 90; y++) for (int x = 20; x < 80; x++) if (kb_pget(x, y) >= 3) glowpx++;
    for (int y = 170; y < 220; y++) for (int x = 150; x < 210; x++) if (kb_pget(x, y) == 2) texpx++;
    CHECK(glowpx > 300);
    CHECK(texpx > 300);
    kb_session_end(s);
    /* draw outside a pass, and a mesh bomb counted against memory */
    expect_failure("d3_nobegin", "local c function draw() c = c or kb.shape.cube(1) kb.d3.draw(c, kb.material()) end", "kb.d3.begin", 1);
    kb_session_opts o = kb_session_opts_default();
    o.lua_memory = 8u << 20;
    s = start(lua_cart("mesh_bomb", "local keep = {} function update() keep[#keep+1] = kb.shape.sphere(1, 128, 128) end"), &o);
    run(s, 60);
    CHECK(kb_session_failed(s) && strstr(kb_session_error(s), "out of memory"));
    kb_session_end(s);
}

/* ------------------------------------------------------------------ native */
static void test_native(void) {
    char err[200];
    /* header checks */
    uint8_t elf[64] = { 0x7f, 'E', 'L', 'F', 2, 1, 1 };
    elf[16] = 3; elf[18] = 183;
    CHECK(kb_native_check_binary(elf, 64, "linux-arm64", err, sizeof err));
    CHECK(!kb_native_check_binary(elf, 64, "linux-x86_64", err, sizeof err));
    CHECK(strstr(err, "arm64") != NULL);
    CHECK(!kb_native_check_binary(elf, 64, "macos-arm64", err, sizeof err));
    elf[16] = 2;   /* executable, not a library */
    CHECK(!kb_native_check_binary(elf, 64, "linux-arm64", err, sizeof err));
    uint8_t macho[64] = { 0xcf, 0xfa, 0xed, 0xfe, 0x0c, 0, 0, 0x01, 0, 0, 0, 0, 6 };
    CHECK(kb_native_check_binary(macho, 64, "macos-arm64", err, sizeof err));
    CHECK(!kb_native_check_binary(macho, 64, "macos-x86_64", err, sizeof err));
    uint8_t fat[64] = { 0xca, 0xfe, 0xba, 0xbe };
    CHECK(!kb_native_check_binary(fat, 64, "macos-arm64", err, sizeof err));
    CHECK(!kb_native_check_binary((const uint8_t *)"#!/bin/sh\necho hi\n" "................................................", 64, "linux-arm64", err, sizeof err));

#ifdef KB_TEST_NATIVE_CART
    char dir[400];
    snprintf(dir, sizeof dir, "%s/native", tmp_root);
    mkdirs(dir);
    const char *host = kb_cart_host_arch();
    const char *lib = strncmp(host, "macos", 5) ? "bin/cart.so" : "bin/cart.dylib";
    char m[1024];
    snprintf(m, sizeof m,
             "{\"kirabako\":1,\"id\":\"test.native\",\"name\":\"Native\",\"developer\":\"T\",\"version\":\"1\",\"type\":\"game\","
             "\"runtime\":\"native\",\"native\":{\"%s\":\"%s\"},\"engine\":\"0.1.0\"}", host, lib);
    puts_(dir, "manifest.json", m);
    puts_(dir, "assets/map.csv", "1,1\n1,1\n");
    puts_(dir, "songs/tune.json",
          "{\"kirabako_song\":1,\"bpm\":120,\"length\":384,\"loop\":true,\"markers\":[{\"name\":\"b\",\"tick\":192}],\"tracks\":["
          "{\"name\":\"lead\",\"instrument\":{\"wave\":\"square\"},\"notes\":\"0 96 69 100 96 96 72 100\"},"
          "{\"name\":\"bass\",\"instrument\":{\"wave\":\"triangle\"},\"notes\":\"0 384 45 100\"}]}");
    FILE *f = fopen(KB_TEST_NATIVE_CART, "rb");
    CHECK(f != NULL);
    if (!f) return;
    static uint8_t so[4 << 20];
    size_t n = fread(so, 1, sizeof so, f);
    fclose(f);
#ifdef __linux__
    /* half a library, as an interrupted copy to a card leaves it: refused with the reason (the loader would crash) */
    CHECK(kb_native_check_binary(so, n, host, err, sizeof err));
    CHECK(!kb_native_check_binary(so, n / 8, host, err, sizeof err));
    CHECK(strstr(err, "damaged") != NULL);
    for (size_t cut = 64; cut < n; cut += 61) (void)kb_native_check_binary(so, cut, host, err, sizeof err);
#endif
    put(dir, lib, so, n);
    kb_cart_result r;
    kb_cart *c = kb_cart_open(dir, &r, err, sizeof err);
    CHECK(c != NULL && r == KB_CART_OK);
    if (!c) { fprintf(stderr, "  native open: %s\n", err); return; }
    kb_session_opts o = kb_session_opts_default();
    CHECK(o.allow_native);                                      /* C cartridges run out of the box */
    o.allow_native = false;                                     /* ...unless the host turned them off */
    kb_session *s = kb_session_start(c, &o, err, sizeof err);
    CHECK(s == NULL);
    CHECK(strstr(err, "not sandboxed") != NULL);
    char kbx[400];
    snprintf(kbx, sizeof kbx, "%s/native.kbx", tmp_root);
    CHECK(kb_cart_pack(dir, kbx, err, sizeof err));
    o.allow_native = true;
    char saves[400];
    snprintf(saves, sizeof saves, "%s/native_saves", tmp_root);
    o.save_dir = saves;
#ifdef __linux__
    o.temp_dir = "/proc";                                       /* a card that takes no files: the system's folder for them does it */
#endif
    const char *paths[2] = { dir, kbx };
    static int16_t mixbuf[735 * 2];
    for (int k = 0; k < 2; k++) {
        s = start(paths[k], &o);
        CHECK(s != NULL);
        if (!s) continue;
        run(s, 2);
        CHECK(!kb_session_failed(s));
        CHECK_EQ(kb_pget(110, 110), 4);
        for (int i = 0; i < 20; i++) frame(s, B(RIGHT));
        CHECK_EQ(kb_pget(110, 110), 1);
        CHECK_EQ(kb_pget(130, 110), 4);
        for (int i = 0; i < 45; i++) { frame(s, 0); kb_audio_mix(mixbuf, 735); }   /* the song advances as the mixer runs */
        frame(s, B(A));
        /* what the cartridge saw through the new entries */
        /* the log keeps the last 64 lines: take this run's, which start at its "started" line */
        char all[6000] = "";
        for (int i = 0; i < kb_log_count(); i++)
            if (strstr(kb_log_line(i), "[test.native]") && strlen(all) + strlen(kb_log_line(i)) + 2 < sizeof all) { strcat(all, kb_log_line(i)); strcat(all, "|"); }
        const char *run_start = all, *p;
        for (p = strstr(all, "native cart started"); p; p = strstr(p + 1, "native cart started")) run_start = p;
        char log[3000];
        snprintf(log, sizeof log, "%.2999s", run_start);
        if (getenv("KB_TEST_DEBUG")) fprintf(stderr, "LOG[%d]: %s\n", k, log);
        if (k == 0) CHECK(strstr(log, "no save") != NULL);
        else CHECK(strstr(log, "save read 9: native:") != NULL || strstr(log, "save read 10: native:") != NULL);
        CHECK(strstr(log, "big save refused") != NULL);
        CHECK(strstr(log, "song loaded") != NULL);
        CHECK(strstr(log, "bad song refused") != NULL);
        const char *bt = strstr(log, "beat ");
        double beat = bt ? atof(bt + 5) : -1;
        CHECK(beat > 0.5 && beat < 2.6);
        CHECK(strstr(log, "playing 1 voice 1") != NULL);
        CHECK(strstr(log, "jumped") != NULL);
        const char *aj = strstr(log, "after jump ");
        CHECK(aj && fabs(atof(aj + 11) - 4.0) < 0.1);
        CHECK(strstr(log, "saved") != NULL);
        CHECK(kb_song_playing());
        CHECK(kb_audio_bus_volume(KB_BUS_MUSIC) > 0.49f && kb_audio_bus_volume(KB_BUS_MUSIC) < 0.51f);
        kb_audio_set_bus_volume(KB_BUS_MUSIC, 1.0f);
        frame(s, B(START));
        CHECK(kb_session_quit_requested(s));
        kb_session_end(s);
        CHECK(!kb_song_playing());                                   /* the cartridge's song ends with it */
    }
    size_t sl = 0;
    char *sv = kb_rt_load_save(saves, "test.native", &sl);
    CHECK(sv && !strncmp(sv, "native:", 7));
    free(sv);
#endif
}

/* ------------------------------------------------------------------ what a cartridge must not be able to do */
/* Run a cartridge for some frames; what its error screen would say ("" when it went well). */
static const char *played(const char *name, const char *src, int frames, size_t memory) {
    static char said[700];
    kb_session_opts o = kb_session_opts_default();
    o.lua_memory = memory;
    kb_session *s = start(lua_cart(name, src), &o);
    CHECK(s != NULL);
    run(s, frames);
    snprintf(said, sizeof said, "%s", s ? kb_session_error(s) : "no session");
    kb_session_end(s);
    return said;
}
/* a misspelt setting is an error that names the right one, not a setting that does nothing */
static void test_unknown_settings(void) {
    static const struct { const char *src, *says; } bad[] = {
        { "function init() kb.particles(9):emit(1, 1, 2, { colour = 3 }) end function draw() end", "did you mean 'color" },
        { "function init() kb.particles(9):emit(1, 1, 2, { lifetime = 3 }) end function draw() end", "(it knows colors, speed" },
        { "function init() kb.particles(9):emit(1, 1, 2, { 3 }) end function draw() end", "settings have names" },
        { "function init() kb.material{ two_side = true } end function draw() end", "did you mean 'two_sided'" },
        { "function init() kb.scene.add('a', {}) kb.scene.go('a', { frame = 3 }) end function draw() end", "no setting 'frame'" } };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        const char *e = played("settings", bad[i].src, 2, 0);
        CHECK(strstr(e, bad[i].says) != NULL && strstr(e, "main.lua:1:") != NULL);
    }
    CHECK(!played("settings2",
        "function init()\n"
        "  kb.particles(9):emit(1, 1, 2, { angle = 1, spread = 1, speed_min = 1, speed_max = 2, speed = 1, gravity = 0, drag = 0, life_min = 1,\n"
        "    life_max = 2, life = 3, size = 1, jitter = 1, colors = { 1, 2 } })\n"
        "  kb.material{ color = 2, steps = 2, floor = 0, flat = true, two_sided = true, unlit = false, dither = false }\n"
        "  kb.material(setmetatable({ colors = { 1, 3 } }, { __index = { note = 'inherited' } }))\n"
        "  kb.scene.add('a', { draw = function() end }) kb.scene.go('a', { transition = 'dither', frames = 3, color = 1 })\n"
        "  kb.palette({ '#000000', '#112233', '#445566', '#778899', '#FFFFFF' })\n"
        "  local p = kb.get_palette()\n"
        "  assert(#p == 5 and p[2] == '#112233' and p[5] == '#ffffff')\n"
        "  kb.palette('Kawaii') assert(kb.get_palette()[2] ~= '#112233')\n"
        "end\n", 3, 0)[0]);
}

/* A finalizer (__gc) can still hold objects that were collected together with its own: they are errors, never freed memory */
static void test_freed_objects(void) {
    const int pictures = kb_surface_live_count();
    const char *e = played("freed",
        "local dead, seen = {}, {}\n"
        "local mesh = kb.shape.cube(3)\n"
        "local function keep(name, make)\n"   /* made before and after what it holds: finalized after and before it */
        "  local a = setmetatable({}, { __gc = function(t) dead[name .. 1] = t.o end })\n"
        "  a.o = make()\n"
        "  setmetatable({ o = a.o }, { __gc = function(t) dead[name .. 2] = t.o end })\n"
        "end\n"
        "local function img() return kb.new_image(200, 200) end\n"
        "function update()\n"
        "  keep('image', img)\n"
        "  keep('sheet', function() return kb.sheet(img(), 8, 8) end)\n"
        "  keep('mat', function() return kb.material{ texture = img() } end)\n"
        "  keep('part', function() local p = kb.particles(9) p:sheet(kb.sheet(img(), 8, 8)) p:emit(9, 9, 9) return p end)\n"
        "  do local i = img() setmetatable({ i = i }, { __gc = function(t) kb.target(t.i) end }) end\n"
        "  collectgarbage() collectgarbage()\n"
        "  kb.cls(3) kb.rectfill(0, 0, 200, 200, 2) kb.target()\n"
        "  local use = { function(o) o:pget(1, 1) end, function(o) o:draw(1, 1) end, function(o) o:draw(1, 1, 1) end,\n"
        "    function(o) kb.spr(o, 1, 1, 1) end, function(o) o:cell_size() end, function(o) kb.sheet(o, 8, 8) end,\n"
        "    function(o) kb.d3.begin() kb.d3.draw(mesh, o) end, function(o) kb.d3.begin() kb.d3.billboard(0, 0, 0, 1, 1, o, 1) end }\n"
        "  for name, o in pairs(dead) do\n"
        "    seen[name] = true\n"
        "    for _, f in ipairs(use) do assert(not pcall(f, o), name) end\n"
        "  end\n"
        "  for _, k in ipairs{ 'image', 'sheet', 'mat', 'part' } do assert(seen[k .. 1] and seen[k .. 2], k) end\n"
        "end\n"
        "function draw()\n"   /* a 3D pass on a picture that is collected before the pass is over */
        "  do local i = img() kb.target(i) kb.d3.begin() kb.target() end\n"
        "  collectgarbage() collectgarbage()\n"
        "  kb.d3.draw(mesh, kb.material{})\n"
        "end\n", 5, 0);
    if (e[0]) fprintf(stderr, "  freed: %s\n", e);
    CHECK(!e[0]);
    CHECK_EQ(kb_surface_live_count(), pictures);
}

/* Errors outside every protected call: Lua would abort() the console */
static void test_errors_nobody_catches(void) {
    /* no unknown globals, and none called update */
    const char *e = played("strict", "setmetatable(_G, { __index = function(_, k) error('undefined global ' .. k, 2) end })\n"
                           "function draw() kb.cls(2) end\n", 3, 0);
    CHECK(!e[0]);
    CHECK_EQ(kb_screen()->pixels[0], 2);
    kb_session *s = start(lua_cart("strict2", "setmetatable(_G, { __index = function(_, k) error('undefined global ' .. k, 2) end })\n"
                                   "function draw() end function update() end\n"), NULL);
    char out[40];
    CHECK(!kb_session_call(s, "nothing_like_it", "", out, sizeof out));
    run(s, 2);
    CHECK(!kb_session_failed(s));
    kb_session_end(s);
    /* a cartridge that fills its memory to the last byte, and gets away with it */
    for (int frames = 1; frames < 8; frames++) {
        e = played("full",
            "local t, n, k = {}, 0, 0\n"
            "for i = 1, 60000 do t[i] = false end\n"
            "local function f(fmt) while true do k = k + 1 n = n + 1 t[n] = fmt:format(k) end end\n"
            "function update() pcall(f, '%090d') pcall(f, '%08d') pcall(f, '%08d') t[n + 1] = k .. '' t[n + 2] = (k + 1) .. '' end\n"
            "function draw() n = n + 1 k = k + 1 t[n] = ('%08d'):format(k) end\n", frames * 7, 2u << 20);
        CHECK(!e[0] || strstr(e, "out of memory"));
    }
}

/* Loops where no instruction is counted: finalizers after a timeout, and inside Lua's table library */
static void test_nothing_runs_forever(void) {
    const char *forever = "while true do pcall(function() while true do end end) end";
    char src[600];
    snprintf(src, sizeof src, "function update() setmetatable({}, { __gc = function() %s end }) collectgarbage() for i = 1, 9999 do end end\nfunction draw() end\n", forever);
    CHECK(strstr(played("gcloop", src, 3, 0), "took too long") != NULL);
    /* at the end of the cartridge there is one callback's time for all of them, and what they make then is not left over */
    const int pictures = kb_surface_live_count();
    snprintf(src, sizeof src, "X = {}\nfor i = 1, 50 do X[i] = setmetatable({}, { __gc = function() %s end }) end\n"
             "setmetatable(X, { __gc = function() I = kb.new_image(900, 900) end })\nfunction draw() end\n", forever);
    CHECK(!played("closeloop", src, 2, 0)[0]);
    CHECK_EQ(kb_surface_live_count(), pictures);
    static const char *const calls[] = {
        "table.move({}, 1, 1 << 62, 1)", "table.move({}, math.mininteger, -2, 1)", "table.insert(long, 1, 1)", "table.remove(long, 1)",
        "while true do table.move({}, 1, 150000, 2) end" };
    for (int i = 0; i < 5; i++) {
        snprintf(src, sizeof src, "local long = setmetatable({}, { __len = function() return 1 << 62 end })\nfunction draw() %s end\n", calls[i]);
        CHECK(strstr(played("longtable", src, 2, 0), "took too long") != NULL);
    }
    CHECK(!played("table",
        "local t = { 3, 1, 2 }\n"
        "table.sort(t) table.insert(t, 4) table.insert(t, 1, 0) assert(table.concat(t, ',') == '0,1,2,3,4')\n"
        "assert(table.remove(t) == 4 and table.remove(t, 1) == 0 and #table.move(t, 1, 3, 2) == 4 and t[4] == 3)\n"
        "local big = {} for i = 1, 300000 do big[i] = i end assert(table.move(big, 1, 300000, 1, {})[300000] == 300000)\n"
        "local m = setmetatable({ 1, 2, 3 }, { __len = function() return 2 end }) table.insert(m, 9) assert(m[3] == 9)\n"
        "assert(not pcall(table.insert, nil, 1) and not pcall(table.move, {}, 1))\n"
        "function draw() end\n", 2, 0)[0]);
    /* text patterns, which can try for years, and searches in long texts */
    static const char *const finds[] = {
        "A:rep(40):find(('a?'):rep(40) .. A:rep(40) .. 'b')", "A:rep(200000):find('.-.-b')", "A:rep(200000):match('^(a*)(a*)(a*)b')",
        "A:rep(200000):gsub('a*b', '')", "('('):rep(400000):find('%b()')", "A:rep(900000):find(A:rep(400000) .. 'b', 1, true)",
        "pcall(string.rep, A, 9) while true do pcall(string.find, A:rep(30), ('a?'):rep(30) .. A:rep(30) .. 'b') end" };
    for (int i = 0; i < 7; i++) {
        snprintf(src, sizeof src, "A = 'a'\nfunction draw() %s%s end\n", i < 6 ? "local r = " : "", finds[i]);
        CHECK(strstr(played("pattern", src, 2, 0), "took too long") != NULL);
    }
    CHECK(!played("text",   /* what games do with text, and a lot of it, in one frame */
        "local all = ('name = Mochi, score = 1200; '):rep(3000)\n"   /* 81 KB */
        "function draw()\n"
        "  local n = 0 for k, v in all:gmatch('(%w+)%s*=%s*(%w+)') do n = n + 1 end assert(n == 6000)\n"
        "  assert(select(2, all:gsub('score', 'points')) == 3000 and all:find('nothing', 1, true) == nil)\n"
        "  assert(('((a)(b(c)))d'):match('%b()') == '((a)(b(c)))')\n"
        "end\n", 3, 0)[0]);
}

/* Memory outside Lua: none may be lost when making the Lua object for it, or reading a mesh, fails half way */
static void test_memory_is_given_back(void) {
    const int pictures = kb_surface_live_count();
    const char *e = played("tight",
        "local hoard, n = {}, 0\n"
        "function update()\n"
        "  collectgarbage()\n"
        "  for i = 1, 400 do\n"   /* a few bytes more used each time: past every size where the picture fits and its object does not */
        "    hoard[#hoard + 1] = ('%03d'):format(i):rep(40)\n"
        "    local ok, img = pcall(kb.new_image, 512, 512)\n"
        "    if not ok then n = n + 1 end\n"
        "  end\n"
        "  local bad = setmetatable({}, { __index = function() error('no') end })\n"
        "  assert(not pcall(kb.new_mesh, { { 0, 0, 0 }, { 1, 0, 0 }, bad }, { { 1, 2, 3 } }))\n"
        "  assert(not pcall(kb.new_mesh, { { 0, 0, 0 }, { 1, 0, 0 }, 5 }, { { 1, 2, 3 } }))\n"
        "  assert(not pcall(kb.new_mesh, { { 0, 0, 0 }, { 1, 0, 0 }, { 0, 1, 0 } }, { { 1, 2, 4 } }))\n"
        "  local x1, _, _, x2 = kb.new_mesh({ { -1, 0, 0 }, { 2, 0, 0 }, { 0, 1, 0 } }, { { 1, 2, 3 } }):bounds()\n"
        "  assert(x1 == -1 and x2 == 2)\n"
        "end\n"
        "function draw() end\n", 3, 600 * 1024);
    CHECK(!e[0] || strstr(e, "out of memory"));
    CHECK_EQ(kb_surface_live_count(), pictures);
    /* collected so deep inside nested calls that the finalizer cannot be called any more */
    e = played("deepgc",
        "local rep = string.rep\n"
        "local function deep()\n"
        "  for i = 1, 30 do kb.new_image(9, 9) kb.sheet(kb.new_image(9, 9), 3, 3) kb.new_map(5, 5) kb.particles(3) kb.tone('sine', 99, 0.001) kb.shape.cube(1) end\n"
        "  for i = 1, 300 do local t = { i, {}, {}, {} } end\n"
        "  table.sort({ 1, 2 }, function() deep() return false end)\n"
        "end\n"
        "function update() collectgarbage() pcall(deep) end\nfunction draw() end\n", 4, 0);
    CHECK(!e[0]);
    CHECK_EQ(kb_surface_live_count(), pictures);
    /* what a map's changed looks take counts too */
    kb_session *s = start(lua_cart("looks", "m = {} for i = 1, 200 do m[i] = kb.new_map(1, 1) end collectgarbage()\n"
                                   "function update() for i = 1, 200 do m[i]:show(1, 2) m[i]:show(2, 1) end collectgarbage() end\nfunction draw() end\n"), NULL);
    const size_t before = kb_session_lua_memory(s);
    run(s, 2);
    CHECK(kb_session_lua_memory(s) > before + 200 * 2000 && kb_session_lua_memory(s) < before + 200 * 2048 + 100000);
    kb_session_end(s);
}

/* Positions far beyond any map or screen: these loops ran for ever, or as good as */
static void test_far_away(void) {
    const char *e = played("faraway",
        "local img, m, p = kb.new_image(9, 9), kb.new_map(9, 9), kb.particles(50)\n"
        "local far = { 1e10, -1e10, 1e30, -1e30, 3e38, -3e38 }\n"
        "function draw()\n"
        "  for _, x in ipairs(far) do for _, y in ipairs{ 0, 1e30, -1e30, 1e10 } do\n"
        "    img:rotated(x, y, 1) img:rotated(y, x, 0.3, 4)\n"
        "    m:edges(false)\n"
        "    assert(not m:hits(x, y, 8, 8) and not m:hits(y, x, 8, 8) and not m:solid_at(x, y))\n"
        "    m:move(x, y, 8, 8, 5, 5)\n"
        "    m:edges(true) assert(m:solid_at(x, y))\n"
        "    p:sheet() p:emit(x, y, 2, { life = 1e30, size = -1e30 }) p:draw() p:sheet(kb.sheet(img, 3, 3), 1000000) p:draw() p:update() p:draw()\n"
        "  end end\n"
        "end\n", 2, 0);
    if (e[0]) fprintf(stderr, "  far: %s\n", e);
    CHECK(!e[0]);
}

int main(void) {
    snprintf(tmp_root, sizeof tmp_root, "/tmp/kb_runtime_test_%d", (int)getpid());
    mkdirs(tmp_root);
    kb_log_set_stderr(false);
    RUN(test_draw_and_input);
    RUN(test_map_parts_and_pictures);
    RUN(test_update_before_draw);
    RUN(test_manifest_palette_applied);
    RUN(test_errors);
    RUN(test_limits);
    RUN(test_sandbox);
    RUN(test_scenes);
    RUN(test_framework);
    RUN(test_audio_and_saves);
#ifdef __linux__
    RUN(test_slow_card);
#endif
    RUN(test_songs);
    RUN(test_log);
    RUN(test_quit_and_removal);
    RUN(test_archive_cart);
    RUN(test_lua_3d);
    RUN(test_native);
    RUN(test_far_away);
    RUN(test_memory_is_given_back);
    RUN(test_nothing_runs_forever);
    RUN(test_errors_nobody_catches);
    RUN(test_unknown_settings);
    RUN(test_freed_objects);
    CHECK_EQ(bad_frames, 0);
    char cmd[300];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", tmp_root);
    if (system(cmd) != 0) fprintf(stderr, "  (could not remove %s)\n", tmp_root);
    TEST_MAIN_END();
}

/* Kirabako Studio tests: the canvas, fonts, project files (round trips and damaged files), undo, and a scripted
 * session that drives the real UI with no window: create a project, draw a sprite, undo/redo, edit a palette,
 * save, autosave, close and reopen. */
#define _DEFAULT_SOURCE
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifndef _WIN32
#include <signal.h>
#include <sys/resource.h>
#endif
#include <stdbool.h>
#include "kbt_win.h"
#ifdef _WIN32
#define BETWEEN ";"
#define SYS_TMP "C:"   /* (a short name: some checks look at whole lines) */
#else
#define BETWEEN ":"
#define SYS_TMP "/tmp"
#endif
#include "st_app_int.h"
#include "kirabako/kb_image.h"
#include "kirabako/kb_core.h"
#include "kirabako/kb_audio.h"
#include "kirabako/kb_platform.h"
#include "kirabako/kb_cart.h"
#include "st_publish.h"
#include "st_standalone.h"
#include "st_play.h"
#include "st_fonts.h"
#include "st_talk.h"
#include "st_api.h"
#include "st_learn.h"
#include "st_evref.h"
#include "kirabako/kb_song.h"
#include "st_tutorial.h"
#include "kirabako/kb_gfx2d.h"
#include "kirabako/kb_surface.h"
#include "kirabako/kb_input.h"
#include <math.h>

static int fails, checks;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("  FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static char tmp[512], fonts[600];

static char *slurp(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *b = malloc((size_t)n + 1);
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
    if (b) b[n] = 0;
    fclose(f);
    if (len) *len = (size_t)n;
    return b;
}
static void spit(const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    if (f) { fputs(text, f); fclose(f); }
}
static bool exists(const char *p) { struct stat st; return stat(p, &st) == 0; }
struct st_play;
static void seen(const struct st_play *pl, const char *name);
static bool player3d(struct st_play *pl, float *x, float *y, float *z);
static void shot3d(const struct st_play *pl, const char *name);
static void mkparent(const char *path) {   /* the folders a file will be in */
    char d[1200];
    snprintf(d, sizeof d, "%s", path);
    char *slash = strrchr(d, '/');
    if (slash) { *slash = 0; kb_platform_mkdirs(d); }
}

/* ------------------------------------------------------------------ canvas and font */
static void test_canvas_font(void) {
    st_canvas c = { 0 };
    CHECK(st_canvas_resize(&c, 64, 32), "resize");
    st_canvas_fill(&c, (st_rect){ 0, 0, 64, 32 }, 0xFF000000u);
    st_canvas_fill(&c, (st_rect){ -5, -5, 10, 10 }, 0xFFFF0000u);   /* clipped to the canvas */
    CHECK(c.px[0] == 0xFFFF0000u && c.px[5] == 0xFF000000u, "fill clips");
    st_canvas_fill(&c, (st_rect){ 10, 0, 1, 1 }, 0x80FFFFFFu);
    CHECK(((c.px[10] >> 16) & 255) > 100 && ((c.px[10] >> 16) & 255) < 150, "half-transparent fill blends");
    uint8_t img[4] = { 0, 4, ST_CLEAR, 12 };
    uint32_t pal[5] = { 0x000000, 0x404040, 0x808080, 0xC0C0C0, 0xFFFFFF };
    st_canvas_indexed(&c, (st_rect){ 20, 0, 4, 4 }, img, 2, 2, pal, true);
    CHECK(c.px[20] == 0xFF000000u && c.px[22] == 0xFFFFFFFFu, "indexed image scaled 2x");
    CHECK(c.px[2 * 64 + 20] != 0xFF000000u && c.px[2 * 64 + 20] != 0xFFFFFFFFu, "transparent pixel shows the checkerboard");
    st_canvas_free(&c);

    char path[700];
    snprintf(path, sizeof path, "%s/FiraSans-Regular.ttf", fonts);
    st_font *f = st_font_load(path, 16);
    CHECK(f != NULL, "font loads");
    if (f) {
        CHECK(st_font_height(f) >= 16 && st_font_height(f) < 30, "line height %d", st_font_height(f));
        int w1 = st_font_width(f, "Kirabako", -1), w2 = st_font_width(f, "Kirabako Studio", -1);
        CHECK(w1 > 30 && w2 > w1, "text widths %d %d", w1, w2);
        CHECK(st_font_width(f, "×°é", -1) > 0, "UTF-8 Latin-1 text has width");
        CHECK(st_font_width(f, "\xff\xfe", -1) > 0, "malformed UTF-8 does not crash");
        st_canvas t = { 0 };
        st_canvas_resize(&t, 200, 40);
        st_canvas_fill(&t, (st_rect){ 0, 0, 200, 40 }, 0xFF000000u);
        st_font_draw(f, &t, 4, 4, "Hello", -1, 0xFFFFFFFFu);
        int lit = 0;
        for (int i = 0; i < 200 * 40; i++) lit += t.px[i] != 0xFF000000u;
        CHECK(lit > 60, "text draws pixels (%d)", lit);
        st_canvas_free(&t);
        st_font_free(f);
    }
    CHECK(st_font_load("/nonexistent/font.ttf", 16) == NULL, "missing font fails cleanly");
    unsigned char junk[64] = { 1, 2, 3 };
    CHECK(st_font_from_memory(junk, sizeof junk, 16) == NULL, "junk is not a font");
}

/* ------------------------------------------------------------------ project files */
static void test_project_files(void) {
    st_project p;
    st_project_init(&p, "Moss & Lantern!");
    CHECK(!strcmp(p.id, "studio.moss-lantern"), "id from the name: %s", p.id);
    CHECK(p.npal == 1, "one palette");
    int s = st_project_add_sprite(&p, "hero", 16, 16);
    int s2 = st_project_add_sprite(&p, "hero", 8, 8);
    CHECK(s == 0 && s2 == 1 && !strcmp(p.spr[1].name, "hero 2"), "unique names: %s", p.spr[1].name);
    CHECK(st_project_add_sprite(&p, "big", KB_IMAGE_MAX_DIM + 1, 8) == -1, "wider than a picture can be: refused");
    CHECK(st_project_add_sprite(&p, "none", 0, 8) == -1, "zero width refused");
    uint8_t *f0 = st_sprite_frame(&p.spr[0], 0);
    for (int i = 0; i < 16; i++) f0[i * 16 + i] = (uint8_t)(i % 5);
    CHECK(st_sprite_add_frame(&p.spr[0], 0) == 1, "duplicate frame");
    f0 = st_sprite_frame(&p.spr[0], 0);   /* adding a frame may move the pixels */
    CHECK(!memcmp(st_sprite_frame(&p.spr[0], 1), f0, 256), "duplicate is a copy");
    st_sprite_frame(&p.spr[0], 1)[0] = 3;
    CHECK(st_sprite_add_frame(&p.spr[0], -1) == 2, "empty frame at the end");
    st_sprite_move_frame(&p.spr[0], 1, -1);
    CHECK(st_sprite_frame(&p.spr[0], 0)[0] == 3, "frame moved left");
    p.spr[0].anims[0] = (st_anim){ "walk \"fast\"", 0, 3, 12, false };
    p.spr[0].hx = 2; p.spr[0].hy = 3; p.spr[0].hw = 12; p.spr[0].hh = 13;
    st_palette extra = { "Night", { 0x101018, 0x283050, 0x5060a0, 0x90a0e0, 0xf0f0ff } };
    CHECK(st_project_add_palette(&p, &extra) == 1, "second palette");
    p.spr[0].pal = 1;   /* the hero is drawn in the night palette */

    char dir[700], file1[800], file2[800];
    snprintf(dir, sizeof dir, "%s/round.kbproj", tmp);
    char err[300];
    CHECK(st_project_save(&p, dir, err, sizeof err), "save: %s", err);
    st_project q;
    memset(&q, 0, sizeof q);
    CHECK(st_project_load(&q, dir, err, sizeof err), "load: %s", err);
    CHECK(st_project_equal(&p, &q), "loaded project equals the saved one");
    /* save again: same bytes */
    snprintf(file1, sizeof file1, "%s/project.json", dir);
    snprintf(file2, sizeof file2, "%s/sprites/hero.png", dir);
    size_t l1, l2;
    char *a1 = slurp(file1, &l1), *b1 = slurp(file2, &l2);
    CHECK(st_project_save(&q, dir, err, sizeof err), "second save");
    size_t l3, l4;
    char *a2 = slurp(file1, &l3), *b2 = slurp(file2, &l4);
    CHECK(a1 && a2 && l1 == l3 && !memcmp(a1, a2, l1), "project.json identical after a round trip");
    CHECK(b1 && b2 && l2 == l4 && !memcmp(b1, b2, l2), "sprite PNG identical after a round trip");
    free(a1); free(a2); free(b1); free(b2);
    CHECK(q.spr[0].pal == 1, "a sprite's palette is saved");
    {   /* and the PNG is written in that palette's colours */
        uint32_t *argb = NULL;
        uint8_t *idx = NULL;
        int pw, ph;
        char perr[96];
        size_t plen;
        char *png = slurp(file2, &plen);
        CHECK(png && kb_png_decode((const uint8_t *)png, plen, &argb, &idx, &pw, &ph, perr, sizeof perr), "PNG decodes");
        CHECK(argb && (argb[0] & 0xFFFFFF) == 0x90a0e0, "PNG drawn in the sprite's palette (slot 3 of Night): %06x", argb ? (unsigned)(argb[0] & 0xFFFFFF) : 0);
        free(argb); free(idx); free(png);
    }
    /* deleting a sprite removes its files on the next save */
    st_project_delete_sprite(&q, 1);
    CHECK(st_project_save(&q, dir, err, sizeof err), "save after delete");
    snprintf(file2, sizeof file2, "%s/sprites/hero-2.json", dir);
    CHECK(!exists(file2), "deleted sprite's files removed");
    /* deleting a palette moves its sprites to the first one */
    {
        st_project d;
        st_project_copy(&d, &q);
        st_project_add_palette(&d, &extra);   /* palettes 0, 1 (night), 2 */
        d.spr[0].pal = 2;
        st_project_delete_palette(&d, 1);
        CHECK(d.npal == 2 && d.spr[0].pal == 1, "a later palette's sprites follow it down");
        st_project_delete_palette(&d, 1);
        CHECK(d.npal == 1 && d.spr[0].pal == 0, "a deleted palette's sprites go to palette 0");
        st_project_delete_palette(&d, 0);
        CHECK(d.npal == 1, "the last palette is never deleted");
        st_project_free(&d);
    }
    /* undo/redo */
    st_history h = { 0 };
    st_history_push(&h, &q);
    q.pal[0].c[2] = 0x123456;
    st_history_push(&h, &q);
    st_project_delete_sprite(&q, 0);
    CHECK(st_history_undo(&h, &q) && q.nspr == 1, "undo brings the sprite back");
    CHECK(st_history_undo(&h, &q) && q.pal[0].c[2] != 0x123456, "second undo restores the colour");
    CHECK(!st_history_undo(&h, &q), "nothing more to undo");
    CHECK(st_history_redo(&h, &q) && q.pal[0].c[2] == 0x123456, "redo");
    st_history_clear(&h);
    st_project_free(&q);

    /* damaged projects are refused with a reason, never crash */
    struct { const char *project, *sprite_json, *why; } bad[] = {
        { NULL, NULL, "no project.json" },
        { "{ not json", NULL, "bad JSON" },
        { "{\"format\":\"something-else\",\"palettes\":[]}", NULL, "wrong format" },
        { "{\"format\":\"kirabako-studio-project\",\"format_version\":9}", NULL, "newer version" },
        { "{\"format\":\"kirabako-studio-project\",\"palettes\":[]}", NULL, "no palette" },
        { "{\"format\":\"kirabako-studio-project\",\"palettes\":[{\"colors\":[\"#000000\",\"red\",\"#000000\",\"#000000\",\"#000000\"]}]}", NULL, "bad colour" },
        { "{\"format\":\"kirabako-studio-project\",\"palettes\":[{\"colors\":[\"#000000\",\"#111111\",\"#222222\",\"#333333\",\"#444444\"]}],\"sprites\":[\"../escape\"]}", NULL, "unsafe file name" },
        { "{\"format\":\"kirabako-studio-project\",\"palettes\":[{\"colors\":[\"#000000\",\"#111111\",\"#222222\",\"#333333\",\"#444444\"]}],\"sprites\":[\"a\"]}", "{\"width\":100000,\"height\":4,\"frames\":1}", "huge sprite" },
        { "{\"format\":\"kirabako-studio-project\",\"palettes\":[{\"colors\":[\"#000000\",\"#111111\",\"#222222\",\"#333333\",\"#444444\"]}],\"sprites\":[\"a\"]}", "{\"width\":8,\"height\":8,\"frames\":2}", "missing PNG" },
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        char bd[700], path[800];
        snprintf(bd, sizeof bd, "%s/bad%d.kbproj", tmp, (int)i);
        snprintf(path, sizeof path, "%s/sprites", bd);
        mkdir(bd, 0755);
        mkdir(path, 0755);
        if (bad[i].project) { snprintf(path, sizeof path, "%s/project.json", bd); spit(path, bad[i].project); }
        if (bad[i].sprite_json) { snprintf(path, sizeof path, "%s/sprites/a.json", bd); spit(path, bad[i].sprite_json); }
        st_project r;
        st_project_init(&r, "keep");
        err[0] = 0;
        CHECK(!st_project_load(&r, bd, err, sizeof err) && err[0], "refused: %s", bad[i].why);
        CHECK(!strcmp(r.name, "keep"), "a failed load leaves the project alone (%s)", bad[i].why);
        st_project_free(&r);
    }
    /* a PNG whose size does not match its JSON */
    {
        char bd[700], path[800];
        snprintf(bd, sizeof bd, "%s/mismatch.kbproj", tmp);
        st_project m;
        st_project_init(&m, "m");
        st_project_add_sprite(&m, "a", 8, 8);
        st_project_save(&m, bd, err, sizeof err);
        st_project_free(&m);
        snprintf(path, sizeof path, "%s/sprites/a.json", bd);
        spit(path, "{\"width\":8,\"height\":8,\"frames\":3}");
        st_project r;
        memset(&r, 0, sizeof r);
        CHECK(!st_project_load(&r, bd, err, sizeof err) && strstr(err, "size"), "PNG size mismatch refused: %s", err);
    }
    st_project_free(&p);
}


/* ------------------------------------------------------------------ sizes and object scripts */
static void test_sizes(void) {
    char dir[700], err[300];
    snprintf(dir, sizeof dir, "%s/sizes.kbproj", tmp);
    st_project p;
    st_project_init(&p, "Sizes");
    CHECK(p.def_spr_w == 16 && p.def_tile == 16 && p.def_map_w == 30 && p.def_map_h == 15, "default sizes for a new project");
    p.def_spr_w = 24; p.def_spr_h = 40; p.def_tile = 12; p.def_map_w = 100; p.def_map_h = 9;
    /* a sprite too wide for its frames in one row: they wrap into a grid */
    int big = st_project_add_sprite(&p, "boss", 300, 10);
    CHECK(big == 0, "a 300×10 sprite");
    for (int k = 1; k < 10; k++) st_sprite_add_frame(&p.spr[big], -1);
    CHECK(p.spr[big].nframes == 10, "ten frames");
    for (int f = 0; f < 10; f++) st_sprite_frame(&p.spr[big], f)[f * 300 + 299 - f] = (uint8_t)(f % 5);
    CHECK(st_sheet_cols(300, 10, 10) == 6, "six 300-pixel frames in a row of a picture");
    CHECK(st_sprite_max_frames(1024, 1024) == 4 && st_sprite_max_frames(8, 8) == ST_MAX_FRAMES, "frames that fit one picture");
    /* odd and large tile sizes */
    int t5 = st_project_add_tileset(&p, "tiny", 5), t200 = st_project_add_tileset(&p, "giant", 200);
    CHECK(t5 == 0 && t200 == 1, "5- and 200-pixel tile sets");
    for (int k = 1; k < 20; k++) st_tileset_add_tile(&p.ts[t5], -1);
    for (int k = 1; k < 12; k++) st_tileset_add_tile(&p.ts[t200], -1);
    st_tile(&p.ts[t5], 19)[24] = 3;
    st_tile(&p.ts[t200], 11)[200 * 200 - 1] = 4;
    CHECK(st_tileset_capacity(200) == 100 && st_tileset_capacity(8) == ST_MAX_TILES, "tiles that fit one picture: %d", st_tileset_capacity(200));
    int full = st_project_add_tileset(&p, "full", 256);
    while (st_tileset_add_tile(&p.ts[full], -1) >= 0) {}
    CHECK(p.ts[full].ntiles == st_tileset_capacity(256), "a tile set fills up at its capacity (%d)", p.ts[full].ntiles);
    /* big maps */
    int m = st_project_add_map(&p, "wide", ST_MAP_MAX, 3, t5);
    CHECK(m == 0, "a map %d cells wide", ST_MAP_MAX);
    st_map_paint(&p.map[m], &p.ts[t5], 1, ST_MAP_MAX - 1, 2, 20);
    /* object script */
    int si = st_project_add_script(&p, "boss brain", "function on_update(self) end\n");
    int o = st_project_add_objtype(&p, "boss", ST_BEH_PATROL);
    snprintf(p.obj[o].script, sizeof p.obj[o].script, "%s", "boss brain");
    CHECK(si == 0 && !strcmp(p.script[si].name, "boss brain"), "script added");
    CHECK(st_project_save(&p, dir, err, sizeof err), "save: %s", err);
    st_project q;
    st_project_init(&q, "");
    CHECK(st_project_load(&q, dir, err, sizeof err), "load: %s", err);
    CHECK(st_project_equal(&p, &q), "sizes, grids, defaults and the object script survive a round trip");
    CHECK(q.def_spr_w == 24 && q.def_spr_h == 40 && q.def_tile == 12 && q.def_map_w == 100 && q.def_map_h == 9, "defaults loaded");
    CHECK(!strcmp(q.obj[0].script, "boss brain"), "object script loaded");
    {   /* the boss picture is 6 frames wide and 2 rows tall */
        char path[800];
        snprintf(path, sizeof path, "%s/sprites/boss.png", dir);
        size_t plen;
        char *png = slurp(path, &plen);
        uint32_t *argb = NULL;
        uint8_t *idx = NULL;
        int pw = 0, ph = 0;
        char perr[96];
        CHECK(png && kb_png_decode((const uint8_t *)png, plen, &argb, &idx, &pw, &ph, perr, sizeof perr) && pw == 1800 && ph == 20,
              "frames wrap into a 1800×20 picture: %dx%d", pw, ph);
        free(png); free(argb); free(idx);
    }
    /* deleting the script clears it from the object */
    st_project_delete_script(&q, 0);
    CHECK(q.obj[0].script[0] == 0, "a deleted script is cleared from objects");
    /* resizing a sprite keeps each frame's top-left and the frames still fit */
    st_sprite *s = &q.spr[0];
    CHECK(st_sprite_resize(s, 200, 30) && s->w == 200 && s->h == 30, "resize to 200×30");
    CHECK(st_sprite_frame(s, 1)[0 * 200 + 0] == ST_CLEAR && st_sprite_frame(s, 0)[0] == ST_CLEAR, "pixels kept / cleared");
    CHECK(s->hw == 200 && s->hh == 30, "a full-size hit box follows the new size");
    CHECK(!st_sprite_resize(s, 2048, 2048), "ten frames do not fit one 2048×2048 picture");
    CHECK(s->w == 200, "a refused resize changes nothing");
    st_project_free(&p);
    st_project_free(&q);
}

/* ------------------------------------------------------------------ tile sets and maps */
static void test_tiles_maps(void) {
    st_project p;
    st_project_init(&p, "Tiles");
    CHECK(st_project_add_tileset(&p, "none", 0) == -1 && st_project_add_tileset(&p, "huge", 257) == -1, "tile sizes 0 and 257 refused");
    int ts = st_project_add_tileset(&p, "ground", 16);
    CHECK(ts == 0 && p.ts[0].ntiles == 1, "a new tile set starts with one empty tile");
    st_tileset *t = &p.ts[0];
    memset(st_tile(t, 0), 2, 256);
    t->solid[0] = 1;
    t->flags[0] = 1u << 1;   /* ladder */
    int first = st_tileset_make_auto(t, 0);
    CHECK(first == 1 && t->ntiles == 17 && t->nautos == 1, "16 auto-tiles after the base");
    uint8_t *lone = st_tile(t, first + 0), *mid = st_tile(t, first + 15), *top_open = st_tile(t, first + 1);
    CHECK(lone[0] == 0 && lone[15] == 0 && lone[255] == 0 && lone[8 * 16 + 8] == 2, "a lone auto-tile has an edge all round");
    CHECK(mid[0] == 2 && mid[255] == 2, "the middle piece has no edges");
    CHECK(top_open[5] == 2 && top_open[15 * 16 + 5] == 0 && top_open[8 * 16] == 0, "neighbour above: no top edge, edges below and at the sides");
    CHECK(t->solid[first + 7] == 1 && t->flags[first + 7] == (1u << 1), "auto-tiles take the base's collision and flags");
    CHECK(st_tileset_auto_of(t, 0) == -1 && st_tileset_auto_of(t, first + 9) == 0, "auto set lookup");

    int m = st_project_add_map(&p, "level", 10, 8, 0);
    CHECK(m == 0 && p.map[0].w == 10, "map added");
    CHECK(st_project_add_map(&p, "huge", ST_MAP_MAX + 1, 2, 0) == -1 && st_project_add_map(&p, "zero", 0, 2, 0) == -1, "too wide or empty refused");
    st_map *mp = &p.map[0];
    uint16_t A = (uint16_t)(first + 15 + 1);   /* any tile of the set paints the set */
    for (int x = 2; x <= 4; x++) st_map_paint(mp, t, 1, x, 3, A);
    CHECK(st_map_get(mp, 1, 2, 3) == first + 2 + 1 && st_map_get(mp, 1, 3, 3) == first + 10 + 1 && st_map_get(mp, 1, 4, 3) == first + 8 + 1,
          "a row of auto-tiles: left end, middle, right end (%d %d %d)", st_map_get(mp, 1, 2, 3), st_map_get(mp, 1, 3, 3), st_map_get(mp, 1, 4, 3));
    st_map_paint(mp, t, 1, 3, 4, A);
    CHECK(st_map_get(mp, 1, 3, 3) == first + 14 + 1 && st_map_get(mp, 1, 3, 4) == first + 1 + 1, "painting below reshapes the neighbour");
    st_map_paint(mp, t, 1, 3, 3, 0);
    CHECK(st_map_get(mp, 1, 2, 3) == first + 0 + 1 && st_map_get(mp, 1, 3, 4) == first + 0 + 1, "erasing reshapes the neighbours");
    st_map_paint(mp, t, 1, 5, 5, 1);
    CHECK(st_map_get(mp, 1, 5, 5) == 1, "plain tiles are left as they are");
    st_map_paint(mp, t, 1, 50, 50, 1);
    st_map_paint(mp, t, 7, 1, 1, 1);
    st_map_paint(mp, t, 1, 0, 0, 999);
    CHECK(st_map_get(mp, 1, 0, 0) == 0, "a cell past the tile set is painted empty");
    st_map_fill(mp, t, 0, 0, 0, A);
    CHECK(st_map_get(mp, 0, 0, 0) == first + 6 + 1 && st_map_get(mp, 0, 9, 7) == first + 9 + 1 && st_map_get(mp, 0, 5, 4) == first + 15 + 1,
          "filling the back layer with auto-tiles shapes corners and middle");
    st_map_fill(mp, t, 0, 4, 4, A);
    CHECK(st_map_get(mp, 0, 5, 4) == first + 15 + 1, "filling a set with itself changes nothing");
    st_map_fill(mp, t, 2, 0, 0, 1);
    int filled = 0;
    for (int y = 0; y < 8; y++) for (int x = 0; x < 10; x++) filled += st_map_get(mp, 2, x, y) == 1;
    CHECK(filled == 80, "plain fill covers an empty layer");
    /* resize keeps the top-left */
    CHECK(st_map_resize(mp, 12, 6) && mp->w == 12 && mp->h == 6 && st_map_get(mp, 1, 5, 5) == 1 && st_map_get(mp, 1, 11, 0) == 0, "resize");
    CHECK(!st_map_resize(mp, 0, 6) && mp->w == 12, "bad size refused");
    /* import: a 32×16 image, one light tile and one see-through square */
    uint32_t img[32 * 16];
    for (int i = 0; i < 32 * 16; i++) img[i] = (i % 32) < 16 ? (0xFF000000u | p.pal[0].c[3]) : 0x00000000u;
    int before = t->ntiles;
    CHECK(st_tileset_import(t, img, 32, 16, p.pal[0].c) == 1 && t->ntiles == before + 1, "import makes one tile (empty squares skipped)");
    CHECK(st_tile(t, before)[0] == 3, "imported colours mapped to the nearest slot");
    /* deleting a tile renumbers the map */
    st_map_paint(mp, t, 1, 0, 5, (uint16_t)(before + 1));
    st_project_delete_tile(&p, 0, 0);
    CHECK(t->nautos == 1 && t->autos[0] == 0, "auto set moved down");
    CHECK(st_map_get(mp, 1, 0, 5) == before && st_map_get(mp, 1, 5, 5) == 0, "map cells renumbered; cells of the deleted tile emptied");
    st_project_delete_tile(&p, 0, 3);
    CHECK(t->nautos == 0, "an auto set that loses a tile is no longer one");

    /* files */
    char dir[700], err[300];
    snprintf(dir, sizeof dir, "%s/tiles.kbproj", tmp);
    p.map[0].bg = 3;
    p.ts[0].pal = 0;
    CHECK(st_project_save(&p, dir, err, sizeof err), "save with tile sets and maps: %s", err);
    st_project q;
    memset(&q, 0, sizeof q);
    CHECK(st_project_load(&q, dir, err, sizeof err), "load: %s", err);
    CHECK(st_project_equal(&p, &q), "tile sets and maps survive a round trip");
    char f1[800];
    snprintf(f1, sizeof f1, "%s/maps/level.json", dir);
    size_t l1, l2;
    char *a1 = slurp(f1, &l1);
    st_project_save(&q, dir, err, sizeof err);
    char *a2 = slurp(f1, &l2);
    CHECK(a1 && a2 && l1 == l2 && !memcmp(a1, a2, l1), "map file identical after a round trip");
    free(a1);
    free(a2);
    st_project_free(&q);
    /* damaged files */
    struct { const char *file, *text, *why; } bad[] = {
        { "maps/level.json", "{\"width\":2,\"height\":1,\"tileset\":0,\"layers\":{\"main\":[\"1,999\"]}}", "a cell past the tile set" },
        { "maps/level.json", "{\"width\":2,\"height\":2,\"tileset\":0,\"layers\":{\"main\":[\"1,1\"]}}", "too few rows" },
        { "maps/level.json", "{\"width\":2,\"height\":1,\"tileset\":0,\"layers\":{\"main\":[\"1,1,1\"]}}", "too many cells" },
        { "maps/level.json", "{\"width\":2,\"height\":1,\"tileset\":0,\"layers\":{\"main\":[\"1;x\"]}}", "not numbers" },
        { "maps/level.json", "{\"width\":2,\"height\":1,\"tileset\":5}", "no such tile set" },
        { "maps/level.json", "{\"width\":1025,\"height\":1,\"tileset\":0}", "too wide" },
        { "tilesets/ground.json", "{\"tile_size\":300,\"tiles\":1,\"solid\":\"0\"}", "tile size 300" },
        { "tilesets/ground.json", "{\"tile_size\":16,\"tiles\":3,\"solid\":\"0,1\"}", "solid too short" },
        { "tilesets/ground.json", "{\"tile_size\":16,\"tiles\":3,\"solid\":\"0,1,2\"}", "solid not 0 or 1" },
        { "tilesets/ground.json", "{\"tile_size\":16,\"tiles\":3,\"solid\":\"0,0,0\",\"autotiles\":[0]}", "auto set past the end" },
        { "tilesets/ground.json", "{\"tile_size\":16,\"tiles\":3,\"solid\":\"0,0,0\",\"flags\":{\"1\":[\"teleport\"]}}", "an undefined flag" },
        { "tilesets/ground.json", "{\"tile_size\":16,\"tiles\":3,\"solid\":\"0,0,0\",\"flags\":{\"7\":[\"ladder\"]}}", "flags for a missing tile" },
        { "tilesets/ground.json", "{\"tile_size\":16,\"tiles\":3,\"solid\":\"0,0,0\",\"flags\":{\"x\":[\"ladder\"]}}", "flags keyed by a non-number" },
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        st_project_save(&p, dir, err, sizeof err);
        char path[800];
        snprintf(path, sizeof path, "%s/%s", dir, bad[i].file);
        spit(path, bad[i].text);
        st_project r;
        st_project_init(&r, "keep");
        err[0] = 0;
        CHECK(!st_project_load(&r, dir, err, sizeof err) && err[0], "refused: %s", bad[i].why);
        CHECK(!strcmp(r.name, "keep") && r.nmap == 0, "the open project is untouched (%s)", bad[i].why);
        st_project_free(&r);
    }
    /* deleting palettes and tile sets */
    st_palette night = { "Night", { 0x101018, 0x283050, 0x5060a0, 0x90a0e0, 0xf0f0ff } };
    st_project_add_palette(&p, &night);
    p.ts[0].pal = 1;
    p.map[0].pal = 1;
    st_project_delete_palette(&p, 1);
    CHECK(p.ts[0].pal == 0 && p.map[0].pal == 0, "tile sets and maps leave a deleted palette");
    st_project_add_tileset(&p, "second", 8);
    p.map[0].tileset = 1;
    st_map_paint(&p.map[0], &p.ts[1], 1, 1, 1, 1);
    st_project_delete_tileset(&p, 0);
    CHECK(p.nts == 1 && p.map[0].tileset == 0 && st_map_get(&p.map[0], 1, 1, 1) == 1, "a later tile set moves down, its map keeps its cells");
    st_project_delete_tileset(&p, 0);
    CHECK(p.nts == 0 && st_map_get(&p.map[0], 1, 1, 1) == 0, "a map whose tile set is deleted is emptied");
    st_project_free(&p);
}

/* ------------------------------------------------------------------ flags, scripts, sprites as tiles */
static void test_flags_scripts(void) {
    st_project p;
    st_project_init(&p, "Flags");
    CHECK(st_flag_bit(&p, "ladder") == 1 && st_flag_bit(&p, "goal") == 7 && st_flag_bit(&p, "nope") == -1, "built-in flags");
    int s1 = st_project_add_script(&p, "teleport", "function on_touch(a, t) end\n");
    int s2 = st_project_add_script(&p, "teleport", "");
    CHECK(s1 == 0 && s2 == 1 && !strcmp(p.script[1].name, "teleport 2"), "unique script names: %s", p.script[1].name);
    int b1 = st_project_add_flag(&p, "teleport", "teleport");
    int b2 = st_project_add_flag(&p, "sticky", "");
    CHECK(b1 == ST_BUILTIN_FLAGS && b2 == ST_BUILTIN_FLAGS + 1, "custom flags take the bits after the built-in ones");
    CHECK(st_project_add_flag(&p, "ladder", "") == -1 && st_project_add_flag(&p, "teleport", "") == -1 && st_project_add_flag(&p, "", "") == -1,
          "custom flags need a new, non-empty name");
    CHECK(!strcmp(st_flag_name(&p, b2), "sticky"), "flag names");
    int ts = st_project_add_tileset(&p, "t", 8);
    st_tileset *t = &p.ts[ts];
    st_tileset_add_tile(t, -1);
    st_tileset_add_tile(t, -1);
    t->solid[1] = 1;
    t->flags[1] = (1u << 0) | (1u << b1) | (1u << b2);
    t->flags[2] = 1u << b2;
    /* sprites as tiles */
    int sp = st_project_add_sprite(&p, "statue", 12, 20);
    uint8_t *f = st_sprite_frame(&p.spr[sp], 0);
    for (int i = 0; i < 12 * 20; i++) f[i] = (uint8_t)(i % 5);
    int first = st_tileset_add_sprite(t, &p.spr[sp], 0);
    CHECK(first == 3 && t->ntiles == 3 + 6, "a 12×20 sprite makes 2×3 tiles of 8×8 (%d tiles)", t->ntiles);
    CHECK(st_tile(t, first)[0] == 0 && st_tile(t, first + 1)[0] == f[8] && st_tile(t, first + 1)[4] == ST_CLEAR, "cut left to right, padded");
    CHECK(st_tile(t, first + 2)[0] == f[8 * 12], "second row of tiles");
    /* files */
    char dir[700], err[300];
    snprintf(dir, sizeof dir, "%s/flags.kbproj", tmp);
    CHECK(st_project_save(&p, dir, err, sizeof err), "save: %s", err);
    char path[800];
    snprintf(path, sizeof path, "%s/scripts/teleport.lua", dir);
    size_t len;
    char *lua = slurp(path, &len);
    CHECK(lua && !strcmp(lua, "function on_touch(a, t) end\n"), "scripts saved as plain .lua files");
    free(lua);
    snprintf(path, sizeof path, "%s/tilesets/t.json", dir);
    lua = slurp(path, &len);
    CHECK(lua && strstr(lua, "\"1\": [\"one-way\", \"teleport\", \"sticky\"]") && strstr(lua, "\"solid\": \"0,1,0,"), "flags saved by name: %s", lua ? lua : "");
    free(lua);
    st_project q;
    memset(&q, 0, sizeof q);
    CHECK(st_project_load(&q, dir, err, sizeof err), "load: %s", err);
    CHECK(st_project_equal(&p, &q), "flags, scripts and sprite tiles survive a round trip");
    st_project_free(&q);
    /* deleting a custom flag clears it and moves the later one down */
    st_project_delete_flag(&p, 0);
    CHECK(p.nflag == 1 && t->flags[1] == ((1u << 0) | (1u << ST_BUILTIN_FLAGS)) && t->flags[2] == (1u << ST_BUILTIN_FLAGS), "flag bits shift down");
    st_project_add_flag(&p, "warp", "teleport");
    st_project_delete_script(&p, 0);
    CHECK(p.nscript == 1 && p.flag[1].script[0] == 0, "a deleted script is unhooked from its flag");
    /* the Lua check */
    int line = 0;
    CHECK(st_lua_check("local x = 1\nreturn x\n", 21, "ok", err, sizeof err, &line), "good Lua passes");
    CHECK(!st_lua_check("local x = 1\nif x then\n  print(x\nend\n", 37, "bad", err, sizeof err, &line) && line >= 3 && strstr(err, "line"),
          "a syntax error gives its line: %d %s", line, err);
    /* a stage-2 tile set (one collision type per tile) still opens */
    snprintf(path, sizeof path, "%s/tilesets/t.json", dir);
    st_project_save(&p, dir, err, sizeof err);
    spit(path, "{\"name\":\"t\",\"tile_size\":8,\"tiles\":9,\"collision\":\"0,1,2,3,4,5,0,0,0\"}");
    memset(&q, 0, sizeof q);
    CHECK(st_project_load(&q, dir, err, sizeof err), "old collision field loads: %s", err);
    if (q.nts) {
        st_tileset *o = &q.ts[0];
        CHECK(o->solid[1] && o->solid[2] && !o->solid[3] && o->flags[2] == 1u && o->flags[3] == 2u && o->flags[4] == 8u && o->flags[5] == 4u,
              "solid, one-way, ladder, hazard, water carried over");
    }
    st_project_free(&q);
    st_project_free(&p);
}

/* ------------------------------------------------------------------ objects, export, and the game running */
/* runs an exported cartridge headless with buttons held; returns its log (to free) */
static char *run_game_log(const char *cart, int frames, const char *press) {
    char cmd[6000], out[800];
    snprintf(out, sizeof out, "%s/run.log", tmp);
    snprintf(cmd, sizeof cmd, "'%s' --headless --frames %d --seed 1 --press '%s' '%s' > '%s' 2>&1", KB_RUN, frames, press, cart, out);
    if (system(cmd) != 0) printf("  (kirabako-run returned non-zero)\n");
    return slurp(out, NULL);
}
/* the player's x, y and score from the runtime's log line for this frame; false if missing */
static bool player_at(const char *log, int frame, int *map, int *x, int *y, int *score) {
    char key[64];
    snprintf(key, sizeof key, "studio: frame %d map ", frame);
    const char *l = log ? strstr(log, key) : NULL;
    return l && sscanf(l + strlen(key), "%d player %d %d score %d", map, x, y, score) == 4;
}

static void test_objects_game(void) {
    st_project p;
    st_project_init(&p, "Moss & Lantern!");
    snprintf(p.version, sizeof p.version, "beta");
    int hero = st_project_add_sprite(&p, "hero", 8, 8);
    memset(st_sprite_frame(&p.spr[hero], 0), 4, 64);
    int coin = st_project_add_sprite(&p, "coin", 8, 8);
    memset(st_sprite_frame(&p.spr[coin], 0), 3, 64);
    /* object types */
    int pl = st_project_add_objtype(&p, "player", ST_BEH_PLATFORMER);
    CHECK(pl == 0 && p.obj[0].speed == 90 && p.obj[0].jump == 40 && p.obj[0].gravity == 60 && p.obj[0].sprite == 0, "platformer defaults");
    int co = st_project_add_objtype(&p, "coin", ST_BEH_COLLECTIBLE);
    p.obj[co].sprite = coin;
    int en = st_project_add_objtype(&p, "slime", ST_BEH_PATROL);
    CHECK(p.obj[co].value == 1 && p.obj[en].speed == 30 && p.obj[en].gravity == 60, "collectible and patrol defaults");
    /* tiles: ground (solid), a custom "spring" flag tile, a goal tile */
    int ts = st_project_add_tileset(&p, "ground", 8);
    st_tileset *t = &p.ts[ts];
    memset(st_tile(t, 0), 2, 64);
    t->solid[0] = 1;
    int sc = st_project_add_script(&p, "spring", "function on_touch(actor, tile)\n  game.add_score(10)\n  kb.log('studio: spring ' .. tile.x .. ',' .. tile.y)\nend\n");
    int bit = st_project_add_flag(&p, "spring", p.script[sc].name);
    int spring = st_tileset_add_tile(t, 0);
    t->flags[spring] = 1u << bit;
    int goal = st_tileset_add_tile(t, -1);
    memset(st_tile(t, goal), 3, 64);
    t->flags[goal] = 1u << 7;   /* goal */
    int m1 = st_project_add_map(&p, "first", 60, 30, ts);
    int m2 = st_project_add_map(&p, "second", 30, 30, ts);
    for (int x = 0; x < 60; x++) st_map_paint(&p.map[m1], t, 1, x, 25, 1);
    st_map_paint(&p.map[m1], t, 1, 20, 25, (uint16_t)(spring + 1));
    st_map_paint(&p.map[m1], t, 1, 45, 24, (uint16_t)(goal + 1));
    for (int x = 0; x < 30; x++) st_map_paint(&p.map[m2], t, 1, x, 25, 1);
    CHECK(st_map_add_instance(&p.map[m1], pl, 20, 199) == 0, "player placed");
    st_map_add_instance(&p.map[m1], co, 60, 199);
    st_map_add_instance(&p.map[m2], pl, 40, 199);
    CHECK(st_map_instance_at(&p, &p.map[m1], 22, 195) == 0 && st_map_instance_at(&p, &p.map[m1], 22, 205) == -1, "object found by its sprite's box");
    /* files */
    char dir[700], err[300];
    snprintf(dir, sizeof dir, "%s/objects.kbproj", tmp);
    CHECK(st_project_save(&p, dir, err, sizeof err), "save: %s", err);
    st_project q;
    memset(&q, 0, sizeof q);
    CHECK(st_project_load(&q, dir, err, sizeof err) && st_project_equal(&p, &q), "objects survive a round trip: %s", err);
    st_project_free(&q);
    /* export and play */
    char cart[700], notes[300];
    snprintf(cart, sizeof cart, "%s/cart", tmp);
    CHECK(st_project_export(&p, NULL, cart, true, notes, sizeof notes, err, sizeof err), "export: %s", err);
    CHECK(strstr(notes, "studio.moss-lantern") == NULL && strstr(notes, "Version used: 1.0.0"), "export fixes the version and says so: %s", notes);
    char path[800];
    snprintf(path, sizeof path, "%s/manifest.json", cart);
    char *man = slurp(path, NULL);
    CHECK(man && strstr(man, "\"id\": \"studio.moss-lantern\"") && strstr(man, "\"version\": \"1.0.0\"") && strstr(man, "\"entry\": \"main.lua\""), "manifest");
    free(man);
    char *log = run_game_log(cart, 420, "RIGHT@1-400,A@100-110");
    int mp, x, y, score, x2, y2, s2;
    CHECK(log && strstr(log, "started cartridge studio.moss-lantern"), "the exported game starts: %.300s", log ? log : "");
    CHECK(player_at(log, 30, &mp, &x, &y, &score) && mp == 1 && x > 40 && y == 199, "the player runs right on the ground (%d, %d)", x, y);
    CHECK(score >= 1, "the coin was collected (score %d)", score);
    CHECK(log && strstr(log, "studio: spring 20,25"), "the custom flag's Lua ran when the player touched the tile");
    CHECK(player_at(log, 120, &mp, &x2, &y2, &s2) && s2 == score + 10, "and its game.add_score(10) counted (%d → %d)", score, s2);
    bool jumped = false;
    for (int f = 90; f <= 120; f += 30) { int a1, b1, c1, d1; if (player_at(log, f, &a1, &b1, &c1, &d1) && c1 < 199) jumped = true; }
    CHECK(jumped, "A made it jump");
    CHECK(player_at(log, 420, &mp, &x, &y, &score) && mp == 2, "reaching the goal tile went to the second map (map %d)", mp);
    CHECK(log && !strstr(log, "error") && !strstr(log, "stopped"), "no Lua errors");
    free(log);
    /* a broken custom flag script shows an error but the game goes on */
    st_script_set_code(&p.script[sc], "function on_touch(\n", 19);
    st_project_export(&p, NULL, cart, true, notes, sizeof notes, err, sizeof err);
    log = run_game_log(cart, 60, "RIGHT@1-60");
    CHECK(log && strstr(log, "spring.lua") && player_at(log, 60, &mp, &x, &y, &score), "a script error is reported and the game keeps running");
    free(log);
    /* top-down, a chaser and a hazard */
    st_project td;
    st_project_init(&td, "Top");
    int hs = st_project_add_sprite(&td, "hero", 8, 8);
    memset(st_sprite_frame(&td.spr[hs], 0), 4, 64);
    int tp = st_project_add_objtype(&td, "hero", ST_BEH_TOPDOWN);
    int ch = st_project_add_objtype(&td, "ghost", ST_BEH_CHASER);
    int tts = st_project_add_tileset(&td, "floor", 8);
    memset(st_tile(&td.ts[tts], 0), 1, 64);
    int tm = st_project_add_map(&td, "room", 30, 30, tts);
    st_map_add_instance(&td.map[tm], tp, 100, 100);
    st_map_add_instance(&td.map[tm], ch, 100, 190);
    snprintf(cart, sizeof cart, "%s/cart2", tmp);
    CHECK(st_project_export(&td, NULL, cart, true, notes, sizeof notes, err, sizeof err), "export top-down: %s", err);
    log = run_game_log(cart, 150, "DOWN@1-25");
    CHECK(player_at(log, 30, &mp, &x, &y, &score) && x == 100 && y > 120, "top-down: Down moves it down (%d, %d)", x, y);
    bool back = false;
    for (int f = 60; f <= 150; f += 30) { int a1, b1, c1, d1; if (player_at(log, f, &a1, &b1, &c1, &d1) && b1 == 100 && c1 == 100) back = true; }
    CHECK(back, "the chaser caught it and it went back to its start");
    free(log);
    st_project_free(&td);
    /* objects with their own scripts: on_start, on_update, on_touch, game.spawn, game.objects */
    st_project os;
    st_project_init(&os, "Scripted");
    int ohs = st_project_add_sprite(&os, "hero", 8, 8);
    memset(st_sprite_frame(&os.spr[ohs], 0), 4, 64);
    int ohero = st_project_add_objtype(&os, "hero", ST_BEH_TOPDOWN);
    int obox = st_project_add_objtype(&os, "box", ST_BEH_NONE);
    st_project_add_objtype(&os, "coin", ST_BEH_COLLECTIBLE);
    int osc = st_project_add_script(&os, "box brain",
        "function on_start(self) self.n = 0 game.add_score(5) kb.log('studio: box start ' .. self.x) end\n"
        "function on_update(self)\n"
        "  self.n = self.n + 1\n"
        "  if self.n == 10 then\n"
        "    game.add_score(100)\n"
        "    local c = game.spawn('coin', 10, 10)\n"
        "    kb.log('studio: spawned ' .. tostring(c and c.type) .. ' ' .. #game.objects('coin'))\n"
        "  end\n"
        "end\n"
        "function on_touch(self, player) game.add_score(1000) kb.log('studio: box touched by ' .. player.type) self.alive = false end\n");
    snprintf(os.obj[obox].script, sizeof os.obj[obox].script, "%s", "box brain");
    int ots = st_project_add_tileset(&os, "floor", 8);
    int otm = st_project_add_map(&os, "room", 30, 30, ots);
    st_map_add_instance(&os.map[otm], ohero, 100, 100);
    st_map_add_instance(&os.map[otm], obox, 100, 150);
    snprintf(cart, sizeof cart, "%s/cart3", tmp);
    CHECK(st_project_export(&os, NULL, cart, true, notes, sizeof notes, err, sizeof err), "export scripted objects: %s", err);
    snprintf(path, sizeof path, "%s/game.lua", cart);
    char *gl = slurp(path, NULL);
    CHECK(gl && strstr(gl, "name = \"box\"") && strstr(gl, "script = \"scripts/box-brain.lua\""), "game.lua gives the box its script");
    free(gl);
    log = run_game_log(cart, 120, "DOWN@20-80");
    CHECK(log && strstr(log, "studio: box start 100"), "on_start ran when the map started");
    CHECK(log && strstr(log, "studio: spawned coin 1"), "on_update ran every frame; game.spawn and game.objects work");
    CHECK(log && strstr(log, "studio: box touched by hero"), "on_touch ran when the player walked into it");
    CHECK(player_at(log, 120, &mp, &x, &y, &score) && score == 1105, "and their scores counted (%d)", score);
    CHECK(log && !strstr(log, "error"), "no Lua errors");
    free(log);
    { const char *bad = "function on_update(self) error('boom') end\n"; st_script_set_code(&os.script[osc], bad, strlen(bad)); }
    st_project_export(&os, NULL, cart, true, notes, sizeof notes, err, sizeof err);
    log = run_game_log(cart, 60, "");
    CHECK(log && strstr(log, "box on_update") && strstr(log, "boom") && player_at(log, 60, &mp, &x, &y, &score), "an object script error names the object and the game goes on");
    free(log);
    st_project_free(&os);
    /* deleting */
    st_project_delete_sprite(&p, coin);
    CHECK(p.obj[co].sprite == -1 && p.obj[pl].sprite == 0, "a deleted sprite leaves its objects without one");
    st_project_delete_objtype(&p, pl);
    CHECK(p.nobj == 2 && p.map[m1].ninst == 1 && p.map[m1].inst[0].type == 0 && p.map[m2].ninst == 0, "deleting a type removes its placed objects");
    /* damaged files */
    st_project_save(&p, dir, err, sizeof err);
    snprintf(path, sizeof path, "%s/maps/first.json", dir);
    char *mj = slurp(path, NULL);
    char *at = mj ? strstr(mj, "\"objects\": [") : NULL;
    if (at) {
        strcpy(at, "\"objects\": [[9, 0, 0]]\n}\n");
        spit(path, mj);
        st_project r;
        memset(&r, 0, sizeof r);
        CHECK(!st_project_load(&r, dir, err, sizeof err) && strstr(err, "placed object"), "an object of an unknown type is refused: %s", err);
    }
    free(mj);
    st_project_save(&p, dir, err, sizeof err);
    snprintf(path, sizeof path, "%s/project.json", dir);
    char *pj = slurp(path, NULL);
    char *beh = pj ? strstr(pj, "\"collectible\"") : NULL;
    if (beh) {
        memcpy(beh, "\"collectibul\"", 13);
        spit(path, pj);
        st_project r;
        memset(&r, 0, sizeof r);
        CHECK(!st_project_load(&r, dir, err, sizeof err) && strstr(err, "behaviour"), "an unknown behaviour is refused: %s", err);
    }
    free(pj);
    st_project_free(&p);
}

/* ------------------------------------------------------------------ sound: effects, tunes, imported audio, music */
static int crossings(const int16_t *pcm, int n) {
    int c = 0;
    for (int i = 1; i < n; i++) c += (pcm[i - 1] < 0) != (pcm[i] < 0);
    return c;
}
static int peak16(const int16_t *pcm, int n) {
    int pk = 0;
    for (int i = 0; i < n; i++) pk = abs(pcm[i]) > pk ? abs(pcm[i]) : pk;
    return pk;
}

static void test_sounds(void) {
    char dir[700], err[300], notes[300], cart[700], path[900];
    st_project p;
    st_project_init(&p, "Sound Check");
    /* effects */
    int jump = st_project_add_sfx(&p, "jump");
    CHECK(jump == 0 && st_project_add_sfx(&p, "jump") == -1 && st_project_add_sfx(&p, "") == -1, "an effect; names are unique");
    st_sfx_preset(&p.sfx[jump], ST_PRESET_JUMP, 3);
    st_sfx a = p.sfx[jump];
    st_sfx_preset(&p.sfx[jump], ST_PRESET_JUMP, 3);
    CHECK(!memcmp(&a, &p.sfx[jump], sizeof a) && !strcmp(p.sfx[jump].name, "jump"), "presets are the same every time for a seed, and keep the name");
    CHECK(p.sfx[jump].freq_end > p.sfx[jump].freq, "a jump slides up");
    int n = 0;
    int16_t *pcm = st_sfx_render(&p.sfx[jump], &n);
    const st_sfx *j = &p.sfx[jump];
    CHECK(pcm && n == ST_SOUND_RATE * (j->attack + j->hold + j->decay) / 1000, "an effect is as long as its envelope (%d)", n);
    CHECK(pcm && peak16(pcm, n) > 15000 && peak16(pcm, n) <= 32767 * 8 / 10 + 1, "loud, within its volume (%d)", pcm ? peak16(pcm, n) : 0);
    CHECK(pcm && pcm[n - 1] == 0, "and fades out to silence");
    free(pcm);
    for (int k = 0; k < ST_PRESET_COUNT; k++) {
        st_sfx s = { 0 };
        st_sfx_preset(&s, k, 7);
        pcm = st_sfx_render(&s, &n);
        CHECK(pcm && peak16(pcm, n) > 2000, "preset %s makes a sound", st_preset_names[k]);
        free(pcm);
    }
    st_sfx m = p.sfx[jump];
    st_sfx_mutate(&m, 9);
    CHECK(m.freq != p.sfx[jump].freq || m.decay != p.sfx[jump].decay, "mutate changes it a little");
    /* a WAV file the engine can play */
    pcm = st_sfx_render(&p.sfx[jump], &n);
    size_t len;
    uint8_t *wav = pcm ? st_wav_encode(pcm, n, ST_SOUND_RATE, &len) : NULL;
    kb_sound *ks = wav ? kb_sound_load_wav_mem(wav, len, err, sizeof err) : NULL;
    CHECK(ks && (int)ks->frames == n && ks->rate == ST_SOUND_RATE && ks->channels == 1 && ks->data[100] == pcm[100], "the WAV loads back in the engine");
    kb_sound_free(ks);
    free(wav);
    free(pcm);
    /* a tune */
    int tu = st_project_add_tune(&p, "theme");
    st_tune *t = &p.tune[tu];
    CHECK(tu == 0 && t->bpm == 120 && t->steps == 32 && st_project_add_tune(&p, "jump") == -1, "a tune (names shared with effects)");
    t->steps = 16;
    t->note[0][0] = 60;              /* C4 for two steps */
    t->note[0][1] = ST_NOTE_HOLD;
    t->note[0][4] = 64;
    t->note[1][8] = 48;
    t->note[3][12] = 72;
    pcm = st_tune_render(t, &n);
    double step = ST_SOUND_RATE * 60.0 / 120 / 4;   /* 2,756.25 frames */
    CHECK(pcm && n == (int)lround(step * 16), "a tune lasts its steps (%d)", n);
    int s1 = (int)lround(step), s2 = (int)lround(2 * step), s4 = (int)lround(4 * step);
    CHECK(pcm && peak16(pcm + s1, s1 / 2) > 3000 && peak16(pcm + s2, s4 - s2) == 0 && peak16(pcm + s4, s1) > 3000,
          "notes, a held note, then a rest");
    CHECK(fabs(st_note_hz(69) - 440.0) < 1e-9 && fabs(st_note_hz(81) - 880.0) < 1e-9, "note numbers are MIDI's");
    free(pcm);
    /* note lengths */
    st_tune_set_length(t, 0, 0, 5);
    CHECK(st_tune_note_end(t, 0, 0) == 5 && t->note[0][4] == ST_NOTE_HOLD, "made longer, it covers the next note and ends where asked");
    CHECK(t->note[0][3] == ST_NOTE_HOLD && st_tune_note_start(t, 0, 3) == 0, "its steps are holds");
    st_tune_set_length(t, 0, 0, 2);
    CHECK(st_tune_note_end(t, 0, 0) == 2 && t->note[0][2] == ST_NOTE_REST && st_tune_note_start(t, 0, 2) == -1, "shorter again");
    t->note[0][4] = 64;
    /* effects change the pitch while the note plays: measured by counting zero crossings */
    {
        st_tune *e = calloc(1, sizeof *e);
        st_tune_defaults(e);
        e->steps = 8;
        e->wave[0] = ST_WAVE_SINE;
        e->note[0][0] = 69;
        for (int k = 1; k < 8; k++) e->note[0][k] = ST_NOTE_HOLD;
        int flen[4];
        int16_t *plain = st_tune_render(e, &flen[0]);
        e->fx[0][0] = ST_FX_SLIDE_UP;
        int16_t *up = st_tune_render(e, &flen[1]);
        e->fx[0][0] = ST_FX_TRILL;
        int16_t *tr = st_tune_render(e, &flen[2]);
        e->fx[0][0] = ST_FX_SHORT;
        int16_t *sh = st_tune_render(e, &flen[3]);
        int q = flen[0] / 4;
        int cp = crossings(plain + 3 * q, q - 200), cu = crossings(up + 3 * q, q - 200);
        CHECK(plain && up && cu > cp * 17 / 10, "a slide up ends about an octave higher (%d against %d)", cu, cp);
        int win = ST_SOUND_RATE / 16;    /* the trill changes 16 times a second */
        int c0 = crossings(tr + win * 2 + 100, win - 200), c1 = crossings(tr + win * 3 + 100, win - 200);
        CHECK(tr && c1 > c0 * 11 / 10, "a trill goes up a tone and back (%d, %d)", c0, c1);
        CHECK(sh && peak16(sh, ST_SOUND_RATE / 20) > 3000 && peak16(sh + ST_SOUND_RATE / 10, flen[3] - ST_SOUND_RATE / 10) == 0,
              "a short note stops after 60 ms");
        free(plain); free(up); free(tr); free(sh); free(e);
    }
    t->fx[0][4] = ST_FX_VIBRATO;   /* saved below */
    /* MP3, XM and MOD files (tests/data, made by make_audio_fixtures.py): decoded, made mono at 22,050 Hz, and the
     * modules played through once, the silence after their note trimmed */
    {
        static const struct { const char *file; double seconds, hz; } F[] = {
            { "tone.mp3", 0.5, 440.0 },        /* a 440 Hz sine */
            { "tone.xm", 3.84, 261.3 },        /* 32 rows at speed 6, 125 bpm; C-4 on a 32-sample cycle (8363 Hz) */
            { "tone.mod", 3.84, 518.0 },       /* period 214 (PAL clock) on a 32-sample cycle */
        };
        for (size_t i = 0; i < sizeof F / sizeof F[0]; i++) {
            char src[600], dst[700];
            snprintf(src, sizeof src, "%s/%s", KB_TEST_DATA_DIR, F[i].file);
            snprintf(dst, sizeof dst, "%s/imported-%zu.wav", tmp, i);
            int frames = 0;
            err[0] = 0;
            bool ok = st_audio_import(src, dst, true, true, &frames, err, sizeof err);
            double secs = (double)frames / ST_SOUND_RATE;
            CHECK(ok && fabs(secs - F[i].seconds) < 0.15, "%s imports: %.2f seconds (about %.2f) %s", F[i].file, secs, F[i].seconds, err);
            if (!ok) continue;
            FILE *f = fopen(dst, "rb");
            int16_t *w = malloc((size_t)frames * 2);
            bool read = f && w && fseek(f, 44, SEEK_SET) == 0 && fread(w, 2, (size_t)frames, f) == (size_t)frames;
            if (f) fclose(f);
            double hz = read ? crossings(w, frames) / 2.0 / secs : 0;
            CHECK(read && fabs(hz - F[i].hz) < F[i].hz * 0.05 && peak16(w, frames) > 30000, "%s: %.0f Hz (about %.0f), normalised",
                  F[i].file, hz, F[i].hz);
            free(w);
        }
        int frames = 0;
        snprintf(path, sizeof path, "%s/not-audio.mp3", tmp);
        FILE *f = fopen(path, "wb");
        if (f) { fputs("<html>this is a web page, saved with the wrong name</html>", f); fclose(f); }
        CHECK(!st_audio_import(path, "/nonexistent/x.wav", true, true, &frames, err, sizeof err), "a web page called .mp3 is refused: %s", err);
    }
    /* importing: a 44.1 kHz stereo WAV with silence around it becomes 22,050 Hz mono, trimmed and normalised */
    {
        int frames = 44100 / 2 + 2 * 4410;
        int16_t *st = calloc((size_t)frames * 2, sizeof *st);
        for (int i = 4410; i < 4410 + 22050; i++) st[i * 2] = st[i * 2 + 1] = (int16_t)(8000 * sin(i * 0.05));
        uint8_t hdr[44];
        memcpy(hdr, "RIFF", 4);
        uint32_t data = (uint32_t)frames * 4, v;
        v = 36 + data; memcpy(hdr + 4, &v, 4);
        memcpy(hdr + 8, "WAVEfmt ", 8);
        v = 16; memcpy(hdr + 16, &v, 4);
        uint16_t w16 = 1; memcpy(hdr + 20, &w16, 2);
        w16 = 2; memcpy(hdr + 22, &w16, 2);
        v = 44100; memcpy(hdr + 24, &v, 4);
        v = 44100 * 4; memcpy(hdr + 28, &v, 4);
        w16 = 4; memcpy(hdr + 32, &w16, 2);
        w16 = 16; memcpy(hdr + 34, &w16, 2);
        memcpy(hdr + 36, "data", 4);
        memcpy(hdr + 40, &data, 4);
        snprintf(path, sizeof path, "%s/loop.wav", tmp);
        FILE *f = fopen(path, "wb");
        fwrite(hdr, 1, 44, f);
        fwrite(st, 4, (size_t)frames, f);
        fclose(f);
        free(st);
    }
    snprintf(dir, sizeof dir, "%s/sound.kbproj", tmp);
    char sounds[800], dst[900];
    snprintf(sounds, sizeof sounds, "%s/sounds", dir);
    kb_platform_mkdirs(sounds);
    snprintf(dst, sizeof dst, "%s/loop.wav", sounds);
    int frames = 0;
    CHECK(st_audio_import(path, dst, true, true, &frames, err, sizeof err), "import a WAV: %s", err);
    CHECK(abs(frames - 11025) < 40, "trimmed to the half second of sound, at 22,050 Hz (%d)", frames);
    char *bytes = slurp(dst, &len);
    ks = bytes ? kb_sound_load_wav_mem(bytes, len, err, sizeof err) : NULL;
    CHECK(ks && ks->channels == 1 && ks->rate == ST_SOUND_RATE && peak16(ks->data, (int)ks->frames) > 30000, "mono, and normalised (%d)",
          ks ? peak16(ks->data, (int)ks->frames) : 0);
    kb_sound_free(ks);
    free(bytes);
    snprintf(path, sizeof path, "%s/tests/data/stereo.ogg", KB_SOURCE_DIR);
    snprintf(dst, sizeof dst, "%s/ogg.wav", sounds);
    CHECK(st_audio_import(path, dst, false, false, &frames, err, sizeof err) && frames > 1000, "import an Ogg Vorbis file (%d frames): %s", frames, err);
    snprintf(path, sizeof path, "%s/project.json", KB_SOURCE_DIR);
    CHECK(!st_audio_import("/no/such.wav", dst, false, false, &frames, err, sizeof err), "a missing file is refused");
    int au = st_project_add_audio(&p, "breeze", "loop", 11025);
    CHECK(au == 0 && st_project_add_audio(&p, "theme", "x", 1) == -1, "the audio is in the project");
    CHECK(st_project_sound_kind(&p, "jump", NULL) == 1 && st_project_sound_kind(&p, "breeze", NULL) == 2 &&
          st_project_sound_kind(&p, "theme", NULL) == 3 && st_project_sound_kind(&p, "nope", NULL) == 0, "sounds are found by name");
    /* used by maps, screens and events; renaming follows */
    int ts = st_project_add_tileset(&p, "floor", 8);
    int mp = st_project_add_map(&p, "room", 30, 30, ts);
    int hs = st_project_add_sprite(&p, "hero", 8, 8);
    memset(st_sprite_frame(&p.spr[hs], 0), 4, 64);
    int hero = st_project_add_objtype(&p, "hero", ST_BEH_TOPDOWN);
    p.obj[hero].sprite = hs;
    st_map_add_instance(&p.map[mp], hero, 100, 100);
    snprintf(p.map[mp].music, ST_NAME_MAX, "theme");
    p.title.on = true;
    snprintf(p.title.music, ST_NAME_MAX, "breeze");
    int e = st_project_add_event(&p, ST_OWN_MAP, mp, ST_TRIG_BUTTON);
    p.ev[e].param = 1;   /* B */
    int k = st_event_add_action(&p.ev[e], ST_ACT_SOUND);
    snprintf(p.ev[e].act[k].ref, ST_NAME_MAX, "jump");
    k = st_event_add_action(&p.ev[e], ST_ACT_MUSIC);
    snprintf(p.ev[e].act[k].ref, ST_NAME_MAX, "breeze");
    k = st_event_add_action(&p.ev[e], ST_ACT_LUA);
    snprintf(p.ev[e].act[k].text, sizeof p.ev[e].act[k].text, "kb.log('studio: B pressed')");
    st_project_rename_sound(&p, "theme", "main theme");
    CHECK(!strcmp(p.tune[0].name, "main theme") && !strcmp(p.map[mp].music, "main theme"), "renaming a tune renames it on the map");
    st_project_rename_sound(&p, "jump", "boing");
    CHECK(!strcmp(p.ev[e].act[0].ref, "boing"), "and in events");
    st_project_rename_sound(&p, "boing", "breeze");
    CHECK(!strcmp(p.sfx[0].name, "boing"), "a name already used is refused");
    char *lua = st_events_lua(&p, ST_OWN_MAP, mp);
    CHECK(lua && strstr(lua, "game.sound(\"boing\")") && strstr(lua, "game.music(\"breeze\")"), "sound and music actions as Lua");
    free(lua);
    /* saved and loaded */
    CHECK(st_project_save(&p, dir, err, sizeof err), "save: %s", err);
    st_project q;
    memset(&q, 0, sizeof q);
    CHECK(st_project_load(&q, dir, err, sizeof err) && st_project_equal(&p, &q), "effects, tunes, audio and music survive a round trip: %s", err);
    st_project_free(&q);
    snprintf(path, sizeof path, "%s/sounds/loop.wav", dir);
    rename(path, dst);
    memset(&q, 0, sizeof q);
    CHECK(!st_project_load(&q, dir, err, sizeof err) && strstr(err, "sounds/loop.wav"), "a missing audio file is reported: %s", err);
    rename(dst, path);
    /* exported and played: the title's music, then the map's, B plays an effect and changes the music */
    snprintf(cart, sizeof cart, "%s/sound_cart", tmp);
    CHECK(!st_project_export(&p, NULL, cart, true, notes, sizeof notes, err, sizeof err), "audio needs the project's folder");
    CHECK(st_project_export(&p, dir, cart, true, notes, sizeof notes, err, sizeof err), "export: %s", err);
    snprintf(path, sizeof path, "%s/sounds/fx/1-boing.wav", cart);
    char p2[900], p3[900];
    snprintf(p2, sizeof p2, "%s/sounds/tunes/1-main-theme.wav", cart);
    snprintf(p3, sizeof p3, "%s/sounds/loop.wav", cart);
    CHECK(exists(path) && exists(p2) && exists(p3), "every sound is a WAV file in the cartridge");
    char *log = run_game_log(cart, 120, "A@20-21,B@60-61");
    CHECK(log && strstr(log, "studio: music breeze") && strstr(log, "studio: music main theme"), "the title's music, then the map's");
    const char *b = log ? strstr(log, "studio: music main theme") : NULL;
    CHECK(b && strstr(b, "studio: music breeze") && strstr(b, "studio: B pressed"), "B played an effect and changed the music back");
    CHECK(log && !strstr(log, "error"), "no errors");
    free(log);
    st_project_free(&p);
}

/* ------------------------------------------------------------------ title and end screens, variables, visual events */
static st_action *act(st_project *p, int ev, int kind) {
    int k = st_event_add_action(&p->ev[ev], kind);
    return k >= 0 ? &p->ev[ev].act[k] : &p->ev[ev].act[0];
}

static void test_events(void) {
    char dir[700], err[300], notes[300], cart[700];
    st_project p;
    st_project_init(&p, "Event Garden");
    CHECK(!p.title.on && !p.ending.on && !strcmp(p.title.title, "Event Garden") && !strcmp(p.ending.title, "YOU WIN!"),
          "screens start switched off, with their texts ready");
    int hs = st_project_add_sprite(&p, "hero", 8, 8);
    memset(st_sprite_frame(&p.spr[hs], 0), 4, 64);
    p.title.on = p.ending.on = true;
    p.title.sprite = hs;
    p.title.scale = 4;
    snprintf(p.title.line, sizeof p.title.line, "coins: {coins}");
    snprintf(p.ending.line, sizeof p.ending.line, "You found {coins} coin");
    /* variables */
    CHECK(st_project_add_var(&p, "coins", 0) == 0 && st_project_add_var(&p, "ticks", 5) == 1, "two variables");
    CHECK(st_project_add_var(&p, "coins", 1) == -1 && st_project_add_var(&p, "score", 1) == -1 && st_project_add_var(&p, "", 1) == -1,
          "names must be new, not \"score\", not empty");
    p.var[0].show = true;
    int hero = st_project_add_objtype(&p, "hero", ST_BEH_TOPDOWN);
    p.obj[hero].sprite = hs;
    int coin = st_project_add_objtype(&p, "coin", ST_BEH_NONE);
    int spawner = st_project_add_objtype(&p, "spawner", ST_BEH_NONE);
    int ts = st_project_add_tileset(&p, "floor", 8);
    int m = st_project_add_map(&p, "yard", 30, 30, ts);
    st_map_add_instance(&p.map[m], hero, 100, 100);
    st_map_add_instance(&p.map[m], coin, 100, 140);
    st_map_add_instance(&p.map[m], spawner, 40, 40);
    /* events */
    CHECK(st_project_add_event(&p, ST_OWN_GAME, 0, ST_TRIG_TOUCH) == -1, "only objects can be touched");
    int e0 = st_project_add_event(&p, ST_OWN_GAME, 0, ST_TRIG_START);
    act(&p, e0, ST_ACT_SET_VAR)->a = 100;
    snprintf(p.ev[e0].act[0].ref, ST_NAME_MAX, "ticks");
    st_action *a = act(&p, e0, ST_ACT_LUA);
    snprintf(a->text, sizeof a->text, "kb.log('studio: started, ticks ' .. game.var('ticks'))");
    int e1 = st_project_add_event(&p, ST_OWN_GAME, 0, ST_TRIG_TIMER);
    p.ev[e1].param = 5;
    a = act(&p, e1, ST_ACT_ADD_VAR);
    snprintf(a->ref, sizeof a->ref, "ticks");
    int e2 = st_project_add_event(&p, ST_OWN_GAME, 0, ST_TRIG_FRAME);
    snprintf(p.ev[e2].cond_var, ST_NAME_MAX, "coins");
    p.ev[e2].cond_op = ST_OP_GE;
    p.ev[e2].cond_val = 1;
    a = act(&p, e2, ST_ACT_LUA);
    snprintf(a->text, sizeof a->text, "kb.log('studio: ticks ' .. game.var('ticks'))");
    act(&p, e2, ST_ACT_WIN);
    act(&p, e2, ST_ACT_SCORE)->a = 1000;   /* never runs: the game is won first */
    int e3 = st_project_add_event(&p, ST_OWN_MAP, m, ST_TRIG_BUTTON);
    p.ev[e3].param = 1;   /* B */
    act(&p, e3, ST_ACT_SCORE)->a = 7;
    act(&p, e3, ST_ACT_SHAKE);
    int e4 = st_project_add_event(&p, ST_OWN_OBJECT, coin, ST_TRIG_TOUCH);
    snprintf(act(&p, e4, ST_ACT_ADD_VAR)->ref, ST_NAME_MAX, "coins");
    act(&p, e4, ST_ACT_SOUND)->a = 1;
    a = act(&p, e4, ST_ACT_MESSAGE);
    snprintf(a->text, sizeof a->text, "Got {coins}!");
    act(&p, e4, ST_ACT_REMOVE);
    int e5 = st_project_add_event(&p, ST_OWN_OBJECT, spawner, ST_TRIG_START);
    act(&p, e5, ST_ACT_WAIT)->a = 5;
    a = act(&p, e5, ST_ACT_SPAWN);
    snprintf(a->ref, sizeof a->ref, "coin");
    a->a = 3;
    a = act(&p, e5, ST_ACT_LUA);
    snprintf(a->text, sizeof a->text, "kb.log('studio: spawned ' .. #game.objects('coin'))");
    CHECK(p.nev == 6 && st_project_count_events(&p, ST_OWN_GAME, 0) == 3 && st_project_count_events(&p, ST_OWN_OBJECT, coin) == 1, "six events");
    /* the Lua the events make */
    char *one = st_events_lua(&p, ST_OWN_OBJECT, coin);
    CHECK(one && strstr(one, "-- When the player touches it") && strstr(one, "game.add_var(\"coins\", 1)") && strstr(one, "self.alive = false"),
          "an object's events as Lua: %s", one ? one : "(null)");
    free(one);
    char *all = st_events_lua(&p, -1, 0);
    int line = 0;
    CHECK(all && st_lua_check(all, strlen(all), "events.lua", err, sizeof err, &line), "events.lua is valid Lua: %s", err);
    CHECK(all && strstr(all, "only if coins is at least 1") && strstr(all, "if not (game.var(\"coins\") >= 1) then return end") &&
          strstr(all, "-- (the rest does not run: the game has moved on)") && !strstr(all, "game.add_score(1000)"),
          "conditions, and nothing after Win the game");
    free(all);
    /* round trip */
    snprintf(dir, sizeof dir, "%s/events.kbproj", tmp);
    CHECK(st_project_save(&p, dir, err, sizeof err), "save: %s", err);
    st_project q;
    memset(&q, 0, sizeof q);
    CHECK(st_project_load(&q, dir, err, sizeof err) && st_project_equal(&p, &q), "screens, variables and events survive a round trip: %s", err);
    /* moving and deleting */
    st_project_move_event(&q, 1, 1);
    CHECK(q.ev[1].trigger == ST_TRIG_FRAME && q.ev[2].trigger == ST_TRIG_TIMER, "events move among their owner's");
    st_project_move_event(&q, 2, 1);
    CHECK(q.ev[2].trigger == ST_TRIG_TIMER, "but not past another owner's");
    st_event_move_action(&q.ev[4], 0, 1);
    CHECK(q.ev[4].act[0].kind == ST_ACT_SOUND && q.ev[4].act[1].kind == ST_ACT_ADD_VAR, "actions move");
    st_event_delete_action(&q.ev[4], 0);
    CHECK(q.ev[4].nact == 3 && q.ev[4].act[0].kind == ST_ACT_ADD_VAR, "and are deleted");
    st_project_delete_objtype(&q, coin);
    CHECK(q.nev == 5 && q.ev[4].owner == spawner - 1, "an object's events go with it; later objects' are renumbered");
    st_project_delete_map(&q, 0);
    CHECK(q.nev == 4, "a map's events go with it");
    st_project_delete_sprite(&q, 0);
    CHECK(q.title.sprite == -1, "a deleted sprite leaves the title screen");
    st_project_free(&q);
    /* play it: the title, A to start, B (the map's event) scores 7, a spawned coin after a wait, walk into the placed
     * coin: coins = 1, the game event wins, the end screen; A goes back to the title */
    snprintf(cart, sizeof cart, "%s/events_cart", tmp);
    CHECK(st_project_export(&p, NULL, cart, true, notes, sizeof notes, err, sizeof err), "export: %s", err);
    char path[800];
    snprintf(path, sizeof path, "%s/events.lua", cart);
    CHECK(exists(path), "events.lua is in the cartridge");
    char *log = run_game_log(cart, 260, "A@20-21,B@50-51,DOWN@70-150,A@230-231");
    CHECK(log && strstr(log, "studio: title screen") && strstr(log, "studio: game starts"), "title screen, then the game");
    CHECK(log && strstr(log, "studio: started, ticks 100"), "the game's start event set a variable");
    CHECK(log && strstr(log, "studio: spawned 2"), "an object's start event waited, then made a coin");
    int mp, x, y, score;
    CHECK(log && strstr(log, "studio: won with score 7"), "B scored 7, touching the coin made coins 1, and the game was won (%.300s)",
          log ? log : "");
    const char *t1 = log ? strstr(log, "studio: ticks ") : NULL;
    int ticks = t1 ? atoi(t1 + strlen("studio: ticks ")) : 0;
    CHECK(ticks >= 101 && ticks <= 103, "the timer added to ticks every half second (%d)", ticks);
    const char *again = log ? strstr(log, "studio: won") : NULL;
    CHECK(again && strstr(again, "studio: title screen"), "A on the end screen goes back to the title");
    CHECK(log && !strstr(log, "error"), "no errors");
    (void)mp; (void)x; (void)y; (void)score;
    free(log);
    /* a Run Lua action with a mistake stops the export with a clear message */
    a = act(&p, e0, ST_ACT_LUA);
    snprintf(a->text, sizeof a->text, "if then");
    CHECK(!st_project_export(&p, NULL, cart, true, notes, sizeof notes, err, sizeof err) && strstr(err, "Run Lua"), "a broken Run Lua line: %s", err);
    st_project_free(&p);
}

/* ------------------------------------------------------------------ the example project, played to the end */
static void test_example(void) {
    char dir[700], err[300], notes[300], cart[700];
    snprintf(dir, sizeof dir, "%s/studio/assets/examples/Lantern Meadow.kbproj", KB_SOURCE_DIR);
    st_project p;
    memset(&p, 0, sizeof p);
    CHECK(st_project_load(&p, dir, err, sizeof err), "the example opens: %s", err);
    if (p.nmap == 0) return;
    /* it uses every part of the Studio */
    bool beh[ST_BEH_COUNT] = { 0 };
    int scripted = 0;
    for (int i = 0; i < p.nobj; i++) { beh[p.obj[i].behaviour] = true; scripted += p.obj[i].script[0] != 0; }
    bool all_beh = true;
    for (int b = 0; b < ST_BEH_COUNT; b++) all_beh &= beh[b] || b == ST_BEH_SHOT;   /* (the Platformer template has one) */
    CHECK(all_beh && scripted == 3, "every behaviour but the shot, and three objects with scripts (%d)", scripted);
    CHECK(p.map[0].nback == 2 && p.map[1].nback == 2 && p.ts[0].nanims == 1 && p.ending.scores, "moving backgrounds, animated water, best scores");
    uint32_t used = 0;
    for (int k = 0; k < p.ts[0].ntiles; k++) used |= p.ts[0].flags[k];
    CHECK(used == (1u << (ST_BUILTIN_FLAGS + p.nflag)) - 1 && p.nflag == 1, "every built-in tile flag and a custom one (%x)", (unsigned)used);
    CHECK(p.ts[0].nautos == 1 && p.npal == 3 && p.nmap == 4 && p.nscript == 4, "auto-tiles, three palettes, four maps, four scripts");
    CHECK(p.title.on && p.ending.on && p.title.sprite >= 0 && p.ending.sprite >= 0, "a title screen and an end screen, with pictures");
    CHECK(p.nvar == 2 && p.nev == 9 && st_project_count_events(&p, ST_OWN_GAME, 0) == 2 && st_project_count_events(&p, ST_OWN_OBJECT, 3) == 1,
          "variables, and events for the game, maps and objects (%d)", p.nev);
    CHECK(p.ndlg == 3 && st_project_find_dialogue(&p, "Totem") >= 0 && p.dlg[st_project_find_dialogue(&p, "Totem")].nchoices == 2 &&
          p.menus.title_menu && p.menus.pause && p.menus.nitems == 3 && p.menus.item[1].kind == ST_ITEM_CONTINUE &&
          !strcmp(p.menus.item[2].ref, "How to play") && p.menus.saves == 1 && p.menus.autosave && p.look.font == ST_FONT_SANS,
          "dialogue (a talking totem with choices, How to play), a title menu, a pause menu, its own font");
    {   /* every sign (a tile with the "hint" flag) has words in the hint script, under its map's name */
        int bit = st_flag_bit(&p, "hint"), missing = 0, signs = 0;
        const char *hints = NULL;
        for (int i = 0; i < p.nscript; i++) if (!strcmp(p.script[i].name, "hint")) hints = p.script[i].code;
        for (int m = 0; hints && bit >= 0 && m < p.nmap; m++) {
            char head[80];
            snprintf(head, sizeof head, "[\"%s\"] = {", p.map[m].name);
            const char *from = strstr(hints, head), *to = from ? strstr(from, "},") : NULL;
            const st_tileset *ts = &p.ts[p.map[m].tileset];
            for (int l = 0; l < ST_LAYERS; l++)
                for (int y = 0; y < p.map[m].h; y++)
                    for (int x = 0; x < p.map[m].w; x++) {
                        int c = p.map[m].cells[l][y * p.map[m].w + x];
                        if (!c || !(ts->flags[c - 1] & (1u << bit))) continue;
                        signs++;
                        char key[24];
                        snprintf(key, sizeof key, "[%d] =", x);
                        const char *k = from ? strstr(from, key) : NULL;
                        if (!k || k > to) { printf("  (no words for the sign at %d, %d on %s)\n", x, y, p.map[m].name); missing++; }
                    }
        }
        CHECK(hints && signs == 8 && missing == 0, "all %d signs say something", signs);
    }
    int titled = 0;
    for (int i = 0; i < p.nmap; i++) titled += p.map[i].music[0] != 0;
    CHECK(p.nsfx == 13 && p.ntune == 4 && titled == 4 && !strcmp(p.title.music, "Lantern Theme") && !strcmp(p.ending.music, "Home at Last"),
          "designed sound effects, tunes, and music for every map and both screens (%d, %d, %d)", p.nsfx, p.ntune, titled);
    int on_b = 0;
    for (int k = 0; k < p.nev; k++) on_b += p.ev[k].trigger == ST_TRIG_BUTTON && p.ev[k].param <= 1;
    CHECK(on_b == 0, "nothing happens on A or B but jumping (B once showed the score with a chime, as if it had won points)");
    CHECK(st_project_sound_kind(&p, "jump", NULL) == 1 && st_project_sound_kind(&p, "Meadow Song", NULL) == 3, "a jump effect replaces the game's beep");
    for (int i = 0; i < p.nscript; i++) {
        int line = 0;
        CHECK(st_lua_check(p.script[i].code, strlen(p.script[i].code), p.script[i].name, err, sizeof err, &line), "script %s compiles: %s", p.script[i].name, err);
    }
    /* played from the first map to "YOU WIN!" with one set of button presses */
    snprintf(cart, sizeof cart, "%s/example_cart", tmp);
    CHECK(st_project_export(&p, NULL, cart, true, notes, sizeof notes, err, sizeof err), "export: %s", err);
    char *log = run_game_log(cart, 2400, "A@12-13,RIGHT@15-1128,UP@1132-1264,LEFT@1264-1416,UP@1420-1534,RIGHT@1534-1698,UP@1702-1814,LEFT@1814-1962,A@114-139,A@359-384,A@432-454,A@586-599,A@614-636,A@814-820,A@844-894,RIGHT@1969-2066,DOWN@2068-2145,RIGHT@2147-2171,DOWN@2173-2289");
    int mp, x, y, score;
    CHECK(log && strstr(log, "studio: title screen") && strstr(log, "studio: game starts"), "the title screen, then A starts the game");
    CHECK(player_at(log, 300, &mp, &x, &y, &score) && mp == 1, "frame 300: in the Meadow");
    CHECK(player_at(log, 690, &mp, &x, &y, &score) && mp == 2, "frame 690: at the Moonlit Pond");
    CHECK(player_at(log, 1500, &mp, &x, &y, &score) && mp == 3, "frame 1500: climbing the Lantern Tower");
    CHECK(player_at(log, 2100, &mp, &x, &y, &score) && mp == 4, "frame 2100: in the Lantern Garden, seen from above");
    CHECK(log && strstr(log, "studio: won with score 36"), "won: the tower gate opened and the garden door ends the game (%.200s)", log && strstr(log, "won") ? strstr(log, "won") : "no win");
    CHECK(log && !strstr(log, "error") && !strstr(log, "stopped"), "no Lua errors on the way");
    {   /* the music, in order: the title's, the meadow's (the pond carries it on), the tower's, the meadow's again, the end's */
        static const char *const order[] = { "music Lantern Theme", "game starts", "music stops", "music Meadow Song", "music Night Tower",
                                             "music Meadow Song", "music Home at Last", "won with score" };
        const char *at = log;
        bool in_order = log != NULL;
        for (size_t k = 0; k < sizeof order / sizeof order[0] && in_order; k++) {
            const char *f = strstr(at, order[k]);
            if (!f) { printf("  (missing \"%s\")\n", order[k]); in_order = false; }
            else at = f + 1;
        }
        CHECK(in_order, "the music changes with the screens and maps");
        int changes = 0;
        for (const char *f = log; f && (f = strstr(f, "studio: music ")); f++) changes++;
        CHECK(changes == 6, "and only when it is different music (%d changes)", changes);
    }
    free(log);
    st_project_free(&p);
}

/* ------------------------------------------------------------------ the UI, scripted */
static st_app *app;
static double clock_s;
#define W 1440
#define H 900

static void frame(void) { clock_s += 1.0 / 60.0; st_app_frame(app, W, H, clock_s); }
static bool at(const char *label, int *x, int *y) {
    st_rect r;
    if (!st_ui_find(app->ui, label, &r)) return false;
    *x = r.x + r.w / 2;
    *y = r.y + r.h / 2;
    return true;
}
/* microui gives a widget the hover one frame after the mouse arrives over it, as with a real mouse */
static void hover(int x, int y) { st_ui_mouse_move(app->ui, x, y); frame(); frame(); }
static void press_at(int x, int y) {
    hover(x, y);
    st_ui_mouse_button(app->ui, x, y, MU_MOUSE_LEFT, true); frame();
    st_ui_mouse_button(app->ui, x, y, MU_MOUSE_LEFT, false); frame();
    frame();   /* a menu that opened near an edge has moved into the window */
}
static bool click(const char *label) {
    int x, y;
    if (!at(label, &x, &y)) { printf("  (no \"%s\" on screen)\n", label); return false; }
    press_at(x, y);
    return true;
}
/* clicks something that may be below (or above) the window, scrolling the page to it first */
static bool click_seen(const char *label) {
    int last = -100000;
    for (int i = 0; i < 40; i++) {
        int x, y;
        if (!at(label, &x, &y)) break;
        if ((y > 80 && y < H - 90) || y == last) return click(label);   /* in view, or the page goes no further */
        last = y;
        hover(W / 2, H / 2);
        st_ui_scroll(app->ui, y >= H - 90 ? 120 : -120);
        frame(); frame();
    }
    return click(label);
}
static void type(const char *text) { st_ui_text(app->ui, text); frame(); while (st_ui_text_pending(app->ui)) frame(); }
static void key(int k) { st_ui_key(app->ui, k, true); frame(); st_ui_key(app->ui, k, false); frame(); }
static void clear_field(void) { for (int i = 0; i < 64; i++) key(MU_KEY_BACKSPACE); }

/* canvas pixel → screen position on the sprite canvas */
static bool sprite_px(int px, int py, int *x, int *y) {
    st_rect r;
    if (!st_ui_find(app->ui, "Sprite canvas", &r)) return false;
    st_sprite *s = &app->proj.spr[app->sel_spr];
    *x = r.x + (2 * px + 1) * r.w / (2 * s->w);
    *y = r.y + (2 * py + 1) * r.h / (2 * s->h);
    return true;
}

static void test_ui_session(void) {
    char projects[700];
    snprintf(projects, sizeof projects, "%s/projects", tmp);
    app = st_app_create(fonts, 1.0f, projects);
    CHECK(app != NULL, "app starts");
    if (!app) return;
    frame();
    frame();
    /* start screen → new project */
    CHECK(click("Name"), "name field on the start screen");
    clear_field();
    type("Test Quest");
    CHECK(!strcmp(app->new_name, "Test Quest"), "typed the name: %s", app->new_name);
    CHECK(click("Create"), "Create button");
    char dir[800];
    snprintf(dir, sizeof dir, "%s/Test Quest.kbproj/project.json", projects);
    CHECK(app->has_project && exists(dir), "project created on disk");
    CHECK(!strcmp(app->proj.name, "Test Quest") && !strcmp(app->proj.id, "studio.test-quest"), "name and id");
    CHECK(app->hist.nundo == 0 && !app->dirty, "typing on the start screen made no undo steps");
    frame();
    /* a new project opens on Start here, with help */
    CHECK(app->view == ST_VIEW_GUIDE && app->tab == ST_TAB_GAME, "opens on the Start here page");
    CHECK(st_ui_find(app->ui, "Help box", NULL) && st_ui_find(app->ui, "Go##step2", NULL), "help box and the checklist");
    CHECK(click("Help: on") && !app->help, "help can be turned off");
    frame();
    CHECK(!st_ui_find(app->ui, "Help box", NULL), "and the box goes");
    CHECK(click("Help: off") && app->help, "and on again");
    CHECK(click("Go##step3") && app->view == ST_VIEW_SPRITE && app->tab == ST_TAB_ART, "a checklist step goes to its tab");
    frame();
    CHECK(st_ui_find(app->ui, "+ Sprite", NULL) && !st_ui_find(app->ui, "+ Map", NULL), "the left list shows only the Art tab's things");
    /* a sprite: the size is typed (the project's default to start with) */
    CHECK(click("+ Sprite"), "add sprite button");
    CHECK(app->proj.nspr == 1 && app->view == ST_VIEW_SPRITE && app->proj.spr[0].w == 16 && app->proj.spr[0].h == 16, "16×16 sprite added and shown");
    frame();
    CHECK(click("Pencil") && click("Colour 2"), "pencil and colour 2");
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    CHECK(sprite_px(2, 2, &x0, &y0) && sprite_px(10, 2, &x1, &y1), "sprite canvas on screen");
    hover(x0, y0);
    st_ui_mouse_button(app->ui, x0, y0, MU_MOUSE_LEFT, true); frame();
    for (int k = 1; k <= 4; k++) { st_ui_mouse_move(app->ui, x0 + (x1 - x0) * k / 4, y0); frame(); }
    st_ui_mouse_button(app->ui, x1, y1, MU_MOUSE_LEFT, false); frame();
    uint8_t *f = st_sprite_frame(&app->proj.spr[0], 0);
    int drawn = 0;
    for (int x = 2; x <= 10; x++) drawn += f[2 * 16 + x] == 2;
    CHECK(drawn == 9, "a pencil stroke draws a gap-free line (%d of 9 pixels)", drawn);
    CHECK(f[3 * 16 + 2] == ST_CLEAR, "nothing else drawn");
    int undo_before = app->hist.nundo;
    CHECK(click("Undo"), "undo button");
    f = st_sprite_frame(&app->proj.spr[0], 0);
    CHECK(f[2 * 16 + 5] == ST_CLEAR, "undo removes the whole stroke");
    CHECK(click("Redo"), "redo button");
    f = st_sprite_frame(&app->proj.spr[0], 0);
    CHECK(f[2 * 16 + 5] == 2 && app->hist.nundo == undo_before, "redo puts it back");
    /* shapes and fill */
    CHECK(click("Rectangle") && click("Colour 4"), "rectangle tool");
    sprite_px(1, 5, &x0, &y0);
    sprite_px(6, 9, &x1, &y1);
    hover(x0, y0);
    st_ui_mouse_button(app->ui, x0, y0, MU_MOUSE_LEFT, true); frame();
    st_ui_mouse_move(app->ui, x1, y1); frame();
    st_ui_mouse_button(app->ui, x1, y1, MU_MOUSE_LEFT, false); frame();
    f = st_sprite_frame(&app->proj.spr[0], 0);
    CHECK(f[5 * 16 + 1] == 4 && f[9 * 16 + 6] == 4 && f[7 * 16 + 1] == 4 && f[7 * 16 + 3] == ST_CLEAR, "rectangle outline");
    CHECK(click("Fill") && click("Colour 1"), "fill tool");
    sprite_px(15, 15, &x0, &y0);
    press_at(x0, y0);
    f = st_sprite_frame(&app->proj.spr[0], 0);
    CHECK(f[15 * 16 + 15] == 1 && f[0] == 1 && f[7 * 16 + 3] == ST_CLEAR, "fill stops at the rectangle");
    CHECK(click("Pick"), "picker");
    sprite_px(1, 5, &x0, &y0);
    press_at(x0, y0);
    CHECK(app->color == 4, "picker took colour 4");
    /* frames */
    CHECK(click("Duplicate"), "duplicate frame");
    CHECK(app->proj.spr[0].nframes == 2 && app->frame == 1, "two frames, the copy selected");
    CHECK(click("Flip H"), "flip");
    f = st_sprite_frame(&app->proj.spr[0], 1);
    CHECK(f[5 * 16 + 14] == 4, "flipped copy");
    CHECK(click("Frame 1") && app->frame == 0, "frame strip selects");
    CHECK(click("Onion") && app->onion, "onion skin on");
    CHECK(click("Animate") && st_app_animating(app), "animation preview plays");
    for (int i = 0; i < 30; i++) frame();
    CHECK(click("Stop##anim") && !st_app_animating(app), "and stops");
    /* palette */
    char label[100];
    snprintf(label, sizeof label, "%s##pal0", app->proj.pal[0].name);
    CHECK(click("1  Game##tab") && app->tab == ST_TAB_GAME, "Game tab");
    CHECK(click(label) && app->view == ST_VIEW_PALETTE, "palette editor");
    CHECK(click("Slot 3") && app->sel_slot == 3, "slot 3 selected");
    CHECK(click("Hex"), "hex field");
    clear_field();
    type("#123456");
    key(MU_KEY_RETURN);
    CHECK(app->proj.pal[0].c[3] == 0x123456, "hex colour applied: %06x", (unsigned)app->proj.pal[0].c[3]);
    int nundo = app->hist.nundo;
    st_rect red;
    CHECK(st_ui_find(app->ui, "Red", &red), "red slider");
    hover(red.x + 2, red.y + red.h / 2);
    st_ui_mouse_button(app->ui, red.x + 2, red.y + red.h / 2, MU_MOUSE_LEFT, true); frame();
    for (int k = 1; k <= 6; k++) { st_ui_mouse_move(app->ui, red.x + red.w * k / 6 - 2, red.y + red.h / 2); frame(); }
    st_ui_mouse_button(app->ui, red.x + red.w - 2, red.y + red.h / 2, MU_MOUSE_LEFT, false); frame();
    CHECK(((app->proj.pal[0].c[3] >> 16) & 255) > 240, "red dragged up: %06x", (unsigned)app->proj.pal[0].c[3]);
    CHECK(app->hist.nundo == nundo + 1, "a whole drag is one undo step (%d → %d)", nundo, app->hist.nundo);
    /* a second palette, and a sprite shown in it */
    CHECK(click("+ Palette") && app->proj.npal == 2 && app->sel_pal == 1, "second palette added and selected");
    CHECK(click("Slot 2") && click("Hex"), "slot 2 of the second palette");
    clear_field();
    type("#00ff00");
    key(MU_KEY_RETURN);
    CHECK(app->proj.pal[1].c[2] == 0x00ff00 && app->proj.pal[0].c[2] != 0x00ff00, "only the second palette changed");
    CHECK(st_ui_find(app->ui, "Preview sprite", NULL), "the palette editor shows the sprites in it");
    CHECK(click("2  Art##tab") && app->view == ST_VIEW_SPRITE, "the Art tab comes back to the sprite");
    snprintf(label, sizeof label, "Palette: %s##sprpal", app->proj.pal[0].name);
    CHECK(click(label), "palette menu");
    snprintf(label, sizeof label, "%s##use1", app->proj.pal[1].name);
    CHECK(click(label) && app->proj.spr[0].pal == 1, "sprite switched to the second palette");
    frame();
    sprite_px(5, 2, &x0, &y0);   /* a slot-2 pixel of the first stroke */
    CHECK(app->canvas.px[(size_t)y0 * W + (size_t)x0] == 0xFF00FF00u, "the canvas shows it in the second palette: %08x",
          (unsigned)app->canvas.px[(size_t)y0 * W + (size_t)x0]);
    CHECK(click("Undo") && app->proj.spr[0].pal == 0, "the palette choice undoes");
    CHECK(click("Redo") && app->proj.spr[0].pal == 1, "and redoes");
    /* project settings: typing is one undo step */
    CHECK(click("1  Game##tab") && click("Game settings") && app->view == ST_VIEW_SETTINGS, "game settings");
    CHECK(click("Developer"), "developer field");
    nundo = app->hist.nundo;
    clear_field();
    type("Robin");
    CHECK(!strcmp(app->proj.developer, "Robin"), "developer typed: %s", app->proj.developer);
    CHECK(app->hist.nundo == nundo + 1, "typing is one undo step (%d → %d)", nundo, app->hist.nundo);
    /* save, autosave, reopen */
    CHECK(app->dirty, "unsaved changes marked");
    CHECK(click("Save") && !app->dirty, "saved");
    char spr[800];
    snprintf(spr, sizeof spr, "%s/Test Quest.kbproj/sprites/sprite.png", projects);
    CHECK(exists(spr), "sprite PNG written");
    st_project saved;
    st_project_copy(&saved, &app->proj);
    CHECK(click("2  Art##tab") && click("sprite  16×16##spr0"), "back to the sprite");
    CHECK(click("+ Frame") && app->dirty, "an unsaved change");
    for (int i = 0; i < 60 * 40; i += 30) { clock_s += 0.5; frame(); }
    char as[800];
    snprintf(as, sizeof as, "%s/Test Quest.kbproj/.autosave/project.json", projects);
    CHECK(exists(as), "autosaved after a while");
    CHECK(click("Undo") && click("Save") && !exists(as), "saving removes the autosave");
    CHECK(click("Close") && !app->has_project, "closed");
    frame();
    CHECK(click("Test Quest"), "project listed on the start screen");
    CHECK(app->has_project && st_project_equal(&app->proj, &saved), "reopened project is what was saved");
    /* recovering an autosave */
    CHECK(click("2  Art##tab") && click("+ Frame"), "change again");
    for (int i = 0; i < 80; i++) { clock_s += 0.5; frame(); }
    CHECK(exists(as), "autosave there");
    st_project_free(&app->proj);
    app->has_project = false;   /* as if the app had crashed */
    st_history_clear(&app->hist);
    app->dirty = false;
    snprintf(dir, sizeof dir, "%s/Test Quest.kbproj", projects);
    CHECK(st_app_open(app, dir), "reopen after a crash");
    frame();
    CHECK(app->proj.spr[0].nframes == saved.spr[0].nframes, "the saved version opens");
    CHECK(click("Recover") && app->proj.spr[0].nframes == saved.spr[0].nframes + 1 && app->dirty, "Recover brings the autosaved change back");
    CHECK(click("Undo") && app->proj.spr[0].nframes == saved.spr[0].nframes, "and Undo goes back to the saved version");
    st_project_free(&saved);
    /* the frame really drew something */
    int bg = 0;
    for (int i = 0; i < W * H; i++) bg += app->canvas.px[i] == 0xFF17161Eu;
    CHECK(bg < W * H / 2, "the window is drawn (%d background pixels)", bg);
    st_app_destroy(app);
    app = NULL;
}

static char *fake_simmed;
static bool fake_sim(const char *cart, char *err, int errlen) {
    (void)err; (void)errlen;
    snprintf(fake_simmed, 1100, "%s", cart);
    return true;
}
static char *fake_played;
static bool fake_run(const char *cart, char *err, int errlen) {
    (void)err; (void)errlen;
    snprintf(fake_played, 1100, "%s", cart);
    return true;
}

static char clip_buf[256];
static void clip_store(const char *t) { snprintf(clip_buf, sizeof clip_buf, "%s", t); }
static char *clip_load(void) {
    char *c = malloc(strlen(clip_buf) + 1);
    if (c) strcpy(c, clip_buf);
    return c;
}

/* map cell → screen position on the map view */
static bool map_px(int cx, int cy, int *x, int *y) {
    st_rect r;
    if (!st_ui_find(app->ui, "Map view", &r)) return false;
    int ts = app->proj.ts[app->proj.map[app->sel_map].tileset].size, z = app->map_zoom;
    *x = r.x + (cx * ts + ts / 2 - app->view_x) * z;
    *y = r.y + (cy * ts + ts / 2 - app->view_y) * z;
    return true;
}
static void drag(int x0, int y0, int x1, int y1) {
    hover(x0, y0);
    st_ui_mouse_button(app->ui, x0, y0, MU_MOUSE_LEFT, true); frame();
    for (int k = 1; k <= 4; k++) { st_ui_mouse_move(app->ui, x0 + (x1 - x0) * k / 4, y0 + (y1 - y0) * k / 4); frame(); }
    st_ui_mouse_button(app->ui, x1, y1, MU_MOUSE_LEFT, false); frame();
}

static void test_ui_maps(void) {
    char projects[700];
    char label[100];
    snprintf(projects, sizeof projects, "%s/projects2", tmp);
    app = st_app_create(fonts, 1.0f, projects);
    if (!app) return;
    frame();
    CHECK(st_app_new_project(app, "Map Quest"), "project");
    frame();
    CHECK(click("4  World##tab") && app->view == ST_VIEW_MAP, "World tab");
    CHECK(st_ui_find(app->ui, "Go to tile sets", NULL), "an empty World explains that tiles come first");
    CHECK(click("+ Map") && app->proj.nmap == 0 && app->status_error, "a map needs a tile set first");
    CHECK(click("Go to tile sets") && app->view == ST_VIEW_TILESET && app->tab == ST_TAB_ART, "the empty page's button goes there");
    /* typed sizes: out of range is brought into range, rubbish puts the old value back */
    CHECK(click("New tile size"), "tile size box");
    clear_field();
    type("300");
    key(MU_KEY_RETURN);
    CHECK(app->new_tile == ST_TILE_MAX && app->status_error, "300 becomes %d, with a message (%d)", ST_TILE_MAX, app->new_tile);
    CHECK(click("New tile size"), "tile size box again");
    clear_field();
    type("abc");
    key(MU_KEY_RETURN);
    CHECK(app->new_tile == ST_TILE_MAX, "not a number: unchanged");
    CHECK(click("New tile size"), "and again");
    clear_field();
    type("12");
    CHECK(click("+ Tile set") && app->proj.nts == 1 && app->proj.ts[0].size == 12, "clicking away commits the typed 12 (%d)", app->proj.nts ? app->proj.ts[0].size : 0);
    CHECK(click("Undo") && app->proj.nts == 0, "undo it");
    CHECK(click("New tile size"), "the box once more");
    clear_field();
    type("16");
    key(MU_KEY_RETURN);
    CHECK(click("+ Tile set") && app->proj.nts == 1 && app->proj.ts[0].size == 16 && app->view == ST_VIEW_TILESET, "16-pixel tile set added and shown");
    frame();
    CHECK(click("Filled") && click("Colour 2"), "filled rectangle, colour 2");
    st_rect tc;
    CHECK(st_ui_find(app->ui, "Tile canvas", &tc), "tile canvas");
    drag(tc.x + 2, tc.y + 2, tc.x + tc.w - 3, tc.y + tc.h - 3);
    int twos = 0;
    for (int i = 0; i < 256; i++) twos += st_tile(&app->proj.ts[0], 0)[i] == 2;
    CHECK(twos == 256, "the whole tile drawn (%d)", twos);
    CHECK(click("Tile 0 collision: off##solid") && app->proj.ts[0].solid[0] == 1, "collision switched on");
    CHECK(click("+ Flag") && click("ladder##addflag") && app->proj.ts[0].flags[0] == (1u << 1), "ladder flag added");
    CHECK(click("+ Flag") && click("water##addflag") && app->proj.ts[0].flags[0] == ((1u << 1) | (1u << 2)), "and water");
    CHECK(click("×##rmflag ladder") && app->proj.ts[0].flags[0] == (1u << 2), "ladder removed");
    CHECK(click("+ Flag") && click("New custom flag (Lua)…"), "new custom flag");
    CHECK(app->proj.nflag == 1 && app->proj.nscript == 1 && app->proj.ts[0].flags[0] == ((1u << 2) | (1u << ST_BUILTIN_FLAGS)) &&
          !strcmp(app->proj.flag[0].script, app->proj.script[0].name), "a custom flag with its own script, on the tile");
    CHECK(click("×##rmflag water"), "water removed");
    CHECK(click("Make auto-tiles") && app->proj.ts[0].ntiles == 17 && app->proj.ts[0].nautos == 1 && app->sel_tile == 16, "auto-tiles made");
    CHECK(click("New sprite W"), "sprite width box");
    clear_field();
    type("32");
    CHECK(click("New sprite H"), "sprite height box");
    clear_field();
    type("32");
    key(MU_KEY_RETURN);
    CHECK(click("+ Sprite") && app->proj.nspr == 1 && app->proj.spr[0].w == 32 && app->proj.spr[0].h == 32, "a typed 32×32 sprite");
    frame();
    CHECK(click("Sprite W"), "the sprite's own size box");
    clear_field();
    type("40");
    key(MU_KEY_RETURN);
    CHECK(click("Resize##sprite") && app->proj.spr[0].w == 40 && app->proj.spr[0].h == 32, "resized to 40×32");
    CHECK(click("Undo") && app->proj.spr[0].w == 32, "undo the resize");
    memset(st_sprite_frame(&app->proj.spr[0], 0), 3, 32 * 32);
    CHECK(click("tiles 1  16×16##ts0") && click("Add from sprite") && click("sprite (32×32)##fromspr0"), "add a sprite to the tiles");
    CHECK(app->proj.ts[0].ntiles == 17 + 4 && st_tile(&app->proj.ts[0], 17)[0] == 3 && app->sel_tile == 17, "the sprite became 4 tiles");
    CHECK(click("4  World##tab") && click("+ Map") && app->proj.nmap == 1 && app->view == ST_VIEW_MAP, "map added and shown");
    st_map *m = &app->proj.map[0];
    CHECK(m->w == 30 && m->h == 15, "two screens wide, one tall: %d×%d", m->w, m->h);
    frame();
    CHECK(click("Brush 16") && app->brush == 17, "brush from the tile list");
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    CHECK(map_px(2, 5, &x0, &y0) && map_px(6, 5, &x1, &y1), "map view on screen");
    drag(x0, y0, x1, y1);
    m = &app->proj.map[0];
    CHECK(st_map_get(m, 1, 2, 5) == 1 + 2 + 1 && st_map_get(m, 1, 4, 5) == 1 + 10 + 1 && st_map_get(m, 1, 6, 5) == 1 + 8 + 1,
          "a painted row shapes itself (%d %d %d)", st_map_get(m, 1, 2, 5), st_map_get(m, 1, 4, 5), st_map_get(m, 1, 6, 5));
    int steps = app->hist.nundo;
    CHECK(click("Undo") && st_map_get(&app->proj.map[0], 1, 4, 5) == 0 && app->hist.nundo == steps - 1, "the whole stroke is one undo step");
    CHECK(click("Redo") && st_map_get(&app->proj.map[0], 1, 4, 5) == 1 + 10 + 1, "redo");
    CHECK(click("Back") && click("Fill##map"), "back layer, fill");
    map_px(0, 0, &x0, &y0);
    press_at(x0, y0);
    m = &app->proj.map[0];
    CHECK(st_map_get(m, 0, 0, 0) == 1 + 6 + 1 && st_map_get(m, 0, 15, 10) == 1 + 15 + 1 && st_map_get(m, 1, 0, 0) == 0, "fill on the back layer only");
    CHECK(click("Main") && click("Erase##map"), "main layer, erase");
    map_px(4, 5, &x0, &y0);
    press_at(x0, y0);
    m = &app->proj.map[0];
    CHECK(st_map_get(m, 1, 4, 5) == 0 && st_map_get(m, 1, 3, 5) == 1 + 8 + 1, "erasing reshapes the neighbour");
    CHECK(click("Box") && click("Brush 0"), "box tool, plain tile");
    map_px(10, 8, &x0, &y0);
    map_px(12, 9, &x1, &y1);
    drag(x0, y0, x1, y1);
    m = &app->proj.map[0];
    CHECK(st_map_get(m, 1, 10, 8) == 1 && st_map_get(m, 1, 12, 9) == 1 && st_map_get(m, 1, 13, 9) == 0, "box fills a rectangle");
    CHECK(click("Pick##map"), "pick");
    map_px(2, 5, &x0, &y0);
    press_at(x0, y0);
    CHECK(app->brush == 1 + 15 + 1 && app->map_tool == ST_MTOOL_PAINT, "picking an auto-tile picks its set");
    CHECK(click("Collision") && app->show_coll, "collision overlay");
    CHECK(click("4×") && app->map_zoom == 4, "zoom");
    st_rect mm;
    CHECK(st_ui_find(app->ui, "Mini-map", &mm), "mini-map");
    press_at(mm.x + mm.w - 2, mm.y + mm.h - 2);
    CHECK(app->view_x > 0, "a mini-map click moves the view (%d)", app->view_x);
    CHECK(click("Map settings") && app->map_settings, "map settings");
    CHECK(click("Background 3") && app->proj.map[0].bg == 3, "background slot");
    CHECK(st_ui_find(app->ui, "Tiles: tiles 1##maptiles", NULL), "tile set menu");
    CHECK(click("Map W"), "map width box");
    clear_field();
    type("45");
    CHECK(click("Map H"), "map height box");
    clear_field();
    type("20");
    key(MU_KEY_RETURN);
    CHECK(click("Resize##map") && app->proj.map[0].w == 45 && app->proj.map[0].h == 20, "typed map size: %d×%d", app->proj.map[0].w, app->proj.map[0].h);
    CHECK(st_map_get(&app->proj.map[0], 1, 6, 5) == 1 + 8 + 1, "the painted cells stay");
    CHECK(click("Undo") && app->proj.map[0].w == 30, "undo the resize");
    CHECK(click("Paint with##panel") && !app->map_settings, "back to the tiles and objects");
    /* objects: the first one is the player; place it on the map, then Play */
    CHECK(click("5  Objects##tab") && click("+ Object") && app->proj.nobj == 1 && app->proj.obj[0].behaviour == ST_BEH_PLATFORMER &&
          app->view == ST_VIEW_OBJECT, "the first object is a platformer player");
    CHECK(app->proj.obj[0].sprite == 0, "it uses the first sprite");
    CHECK(click("Enemy: patrol##beh") && app->proj.obj[0].behaviour == ST_BEH_PATROL && app->proj.obj[0].speed == 30, "behaviour changed, its settings reset");
    CHECK(click("Undo") && app->proj.obj[0].behaviour == ST_BEH_PLATFORMER, "undo the behaviour");
    frame();
    int before = app->hist.nundo;
    CHECK(click("speed"), "speed box");
    clear_field();
    type("75");
    key(MU_KEY_RETURN);
    CHECK(app->proj.obj[0].speed == 75 && app->hist.nundo == before + 1, "typed speed, one undo step (%d)", app->proj.obj[0].speed);
    CHECK(click("+ Object") && app->proj.nobj == 2 && app->proj.obj[1].behaviour == ST_BEH_NONE, "a second object (scenery)");
    CHECK(click("4  World##tab") && click("map 1  30×15##map0") && app->view == ST_VIEW_MAP, "back to the map");
    app->view_x = app->view_y = 0;   /* the mini-map click above moved the view */
    frame();
    snprintf(label, sizeof label, "player  (%s)##place0", st_behaviour_names[ST_BEH_PLATFORMER]);
    CHECK(click(label) && app->obj_brush == 0 && app->layer == ST_LAYERS && click("Paint"), "choosing an object in the palette places objects");
    map_px(3, 4, &x0, &y0);
    press_at(x0, y0);
    m = &app->proj.map[0];
    CHECK(m->ninst == 1 && m->inst[0].type == 0 && m->inst[0].x == 3 * 16 + 8 && m->inst[0].y == 5 * 16 - 1, "placed on the cell (%d, %d)",
          m->ninst ? m->inst[0].x : -1, m->ninst ? m->inst[0].y : -1);
    map_px(8, 4, &x0, &y0);
    press_at(x0, y0);
    CHECK(app->proj.map[0].ninst == 2, "a second one");
    CHECK(click("Erase##map"), "erase");
    map_px(8, 4, &x0, &y0);
    press_at(x0, y0);
    CHECK(app->proj.map[0].ninst == 1, "removed");
    static char played[1100];
    played[0] = 0;
    app->run_game = fake_run;
    fake_played = played;
    CHECK(click("Play") && app->play, "Play starts the game in the editor");
    CHECK(click("Own window##play") && played[0], "and Own window makes the game and starts it in a window of its own");
    CHECK(!st_ui_find(app->ui, "In the simulator##play", NULL), "no simulator on this computer: no button for it");
    static char simmed[1100];
    simmed[0] = 0;
    fake_simmed = simmed;
    app->run_sim = fake_sim;
    frame();
    CHECK(click("In the simulator##play") && strstr(simmed, "/.play-sim"), "In the simulator makes the game and starts it there (%s)", simmed);
    CHECK(app->play, "the one in the editor goes on");
    char simprobe[1200];
    snprintf(simprobe, sizeof simprobe, "%s/manifest.json", simmed);
    CHECK(exists(simprobe), "a cartridge the simulator can read");
    app->run_sim = NULL;
    CHECK(click("Stop##play") && !app->play, "Stop");
    char probe[1200];
    snprintf(probe, sizeof probe, "%s/main.lua", played);
    CHECK(exists(probe), "the game folder has the runtime (%s)", played);
    snprintf(probe, sizeof probe, "%s/game.lua", played);
    CHECK(exists(probe), "and the game data");
    click("Main");
    /* the script of the custom flag, in the code editor */
    snprintf(label, sizeof label, "%s##script0", app->proj.script[0].name);
    CHECK(click("6  Scripts##tab") && click(label) && app->view == ST_VIEW_SCRIPT && app->sel_script == 0, "script editor");
    CHECK(st_ui_find(app->ui, "Lua syntax OK", NULL), "the template is valid Lua");
    CHECK(click("Code editor") && st_app_code_focused(app), "editor focused");
    st_app_key(app, ST_KEY_SELECT_ALL); frame();
    type("x = ");
    st_app_key(app, ST_KEY_RETURN); frame();
    CHECK(!strcmp(app->proj.script[0].code, "x = \n"), "typed over the selection, return kept: [%s]", app->proj.script[0].code);
    frame();
    CHECK(st_ui_find(app->ui, "Lua error", NULL) && !app->code.ok && strstr(app->code.err, "line"), "the error shows: %s", app->code.err);
    type("1");
    st_app_key(app, ST_KEY_LEFT | ST_KEY_SHIFT); frame();
    st_app_key(app, ST_KEY_BACKSPACE); frame();
    CHECK(!strcmp(app->proj.script[0].code, "x = \n"), "selection deleted");
    type("42");
    frame();
    CHECK(app->code.ok && st_ui_find(app->ui, "Lua syntax OK", NULL), "fixed: x = 42");
    clip_buf[0] = 0;
    app->clip_set = clip_store;
    app->clip_get = clip_load;
    st_app_key(app, ST_KEY_SELECT_ALL); frame();
    st_app_key(app, ST_KEY_COPY); frame();
    CHECK(!strcmp(clip_buf, "x = \n42"), "copied: [%s]", clip_buf);
    st_app_key(app, ST_KEY_END); frame();
    st_app_key(app, ST_KEY_PASTE); frame();
    CHECK(!strcmp(app->proj.script[0].code, "x = \n42x = \n42"), "pasted at the end: [%s]", app->proj.script[0].code);
    CHECK(click("Undo") && !strcmp(app->proj.script[0].code, "x = \n42"), "undo the paste: [%s]", app->proj.script[0].code);
    /* importing a .lua file (tabs become spaces) */
    char luaf[800];
    snprintf(luaf, sizeof luaf, "%s/enemy.lua", tmp);
    spit(luaf, "function hit()\n\treturn 1\r\nend\n");
    CHECK(click("Import .lua##here") && app->view == ST_VIEW_IMPORT, "import page");
    CHECK(click("Lua file"), "path field");
    clear_field();
    type(luaf);
    CHECK(click("Import") && app->proj.nscript == 2 && !strcmp(app->proj.script[1].name, "enemy"), "imported as \"enemy\"");
    CHECK(!strcmp(app->proj.script[1].code, "function hit()\n    return 1\nend\n"), "tabs and CRs cleaned: [%s]", app->proj.script[1].code);
    CHECK(app->view == ST_VIEW_SCRIPT && app->sel_script == 1, "the imported script is shown");
    CHECK(click("1  Game##tab") && click("Tile flags") && click("Edit script##flag0") && app->view == ST_VIEW_SCRIPT && app->sel_script == 0,
          "a flag opens its script");
    /* an object's own script */
    CHECK(click("5  Objects##tab") && click("player##obj0") && click("New script for this object"), "new script for the player");
    CHECK(app->proj.nscript == 3 && !strcmp(app->proj.obj[0].script, "player") && strstr(app->proj.script[2].code, "function on_touch(self, player)"),
          "made from the template and chosen");
    CHECK(click("Edit this script") && app->view == ST_VIEW_SCRIPT && app->sel_script == 2, "and opened");
    frame();
    CHECK(st_ui_find(app->ui, "Lua syntax OK", NULL), "the object template is valid Lua");
    CHECK(click("Script name"), "rename it");
    st_app_box_key(app, ST_KEY_END, false, false);   /* (the click selected it all) */
    type(" brain");
    CHECK(!strcmp(app->proj.obj[0].script, "player brain"), "the object follows the rename: %s", app->proj.obj[0].script);
    CHECK(click("Save"), "save");
    st_project saved;
    st_project_copy(&saved, &app->proj);
    CHECK(click("Close") && click("Map Quest"), "close and reopen");
    CHECK(app->has_project && st_project_equal(&app->proj, &saved), "the map project reopens as saved");
    st_project_free(&saved);
    /* the example, opened from the start screen as a copy */
    CHECK(click("Close") && !app->has_project, "back to the start screen");
    frame();
    CHECK(click("Lantern Meadow##example") && app->has_project && app->proj.nmap == 4, "the example opens from the start screen");
    char copy[900];
    snprintf(copy, sizeof copy, "%s/Lantern Meadow.kbproj/project.json", projects);
    CHECK(exists(copy) && strstr(app->dir, projects) == app->dir, "as a copy in the projects folder (%s)", app->dir);
    CHECK(app->view == ST_VIEW_GUIDE && !app->dirty, "on its Start here page, unchanged");
    st_project original;
    memset(&original, 0, sizeof original);
    char odir[800], oerr[300];
    snprintf(odir, sizeof odir, "%s/studio/assets/examples/Lantern Meadow.kbproj", KB_SOURCE_DIR);
    CHECK(st_project_load(&original, odir, oerr, sizeof oerr) && st_project_equal(&original, &app->proj), "the copy is the example");
    st_project_free(&original);
    CHECK(click("Close") && click("Lantern Meadow##example"), "open it again");
    CHECK(app->has_project && strstr(app->dir, "Lantern Meadow 2.kbproj"), "a second copy, the first is left alone (%s)", app->dir);
    st_app_destroy(app);
    app = NULL;
}

/* ------------------------------------------------------------------ the UI: screens, variables, events */
static void test_ui_events(void) {
    char projects[700];
    snprintf(projects, sizeof projects, "%s/projects3", tmp);
    app = st_app_create(fonts, 1.0f, projects);
    if (!app) return;
    frame();
    CHECK(st_app_new_project(app, "Rule Book"), "project");
    CHECK(app->proj.title.on && app->proj.ending.on, "a new project has a title screen and an end screen");
    frame();
    /* title and end screens */
    CHECK(click("Title & end screens") && app->view == ST_VIEW_SCREENS, "screens page");
    CHECK(st_ui_find(app->ui, "Screen preview", NULL), "with a preview of the console's screen");
    CHECK(click("Title"), "title text box");
    type(" 2");
    CHECK(!strcmp(app->proj.title.title, "Rule Book 2"), "typed into the title: %s", app->proj.title.title);
    CHECK(click("Title background 2") && app->proj.title.bg == 2, "background slot");
    CHECK(click("End screen##card") && app->card_edit == 1, "the end screen");
    CHECK(click("End screen: on") && !app->proj.ending.on, "switched off");
    CHECK(click("Undo") && app->proj.ending.on, "undo");
    /* variables */
    CHECK(click("Variables") && app->view == ST_VIEW_VARS, "variables page");
    CHECK(click("+ Variable") && app->proj.nvar == 1 && !strcmp(app->proj.var[0].name, "variable 1"), "a variable");
    CHECK(click("var0_name"), "its name");
    clear_field();
    type("coins");
    CHECK(!strcmp(app->proj.var[0].name, "coins"), "renamed: %s", app->proj.var[0].name);
    CHECK(click("On screen: no##varshow0") && app->proj.var[0].show, "shown on screen");
    CHECK(click("var0_value"), "start value");
    clear_field();
    type("3");
    key(MU_KEY_RETURN);
    CHECK(app->proj.var[0].value == 3, "starts at 3");
    /* a game event: when the game starts, set coins to 5 */
    CHECK(click("Game events (0)") && app->view == ST_VIEW_EVENTS && app->ev_kind == ST_OWN_GAME, "game events");
    CHECK(click("+ Event") && click("When the game starts##newtrig0") && app->proj.nev == 1, "an event");
    char label[100];
    snprintf(label, sizeof label, "+ Action##evadd0");
    CHECK(click(label) && click("Set a variable##addk1") && app->proj.ev[0].nact == 1 && app->proj.ev[0].act[0].kind == ST_ACT_SET_VAR,
          "an action");
    CHECK(click("(choose a variable)##ev0_a0_ref") && click("coins##refi1") && !strcmp(app->proj.ev[0].act[0].ref, "coins"), "its variable");
    CHECK(click("ev0_a0_a"), "its number");
    clear_field();
    type("5");
    key(MU_KEY_RETURN);
    CHECK(app->proj.ev[0].act[0].a == 5, "set coins to 5");
    CHECK(click("(always)##evcond0") && click("coins##condi1") && !strcmp(app->proj.ev[0].cond_var, "coins"), "only if coins ...");
    CHECK(click("is at least##evop0") && click("is less than##opi2") && app->proj.ev[0].cond_op == ST_OP_LT, "... is less than ...");
    CHECK(click("Show as Lua") && app->show_lua, "Show as Lua");
    frame();
    CHECK(st_ui_find(app->ui, "Events Lua", NULL), "the events as Lua");
    CHECK(click("Show events") && !app->show_lua, "back to the events");
    /* renaming a variable renames it in the events */
    CHECK(click("Variables##fromev") && click("var0_name"), "rename the variable");
    st_app_box_key(app, ST_KEY_END, false, false);
    type("!");
    CHECK(!strcmp(app->proj.ev[0].act[0].ref, "coins!") && !strcmp(app->proj.ev[0].cond_var, "coins!"), "the event follows: %s", app->proj.ev[0].act[0].ref);
    /* an object's event */
    CHECK(click("5  Objects##tab") && click("+ Object") && click("Edit events (0)##obj"), "an object's events");
    CHECK(app->view == ST_VIEW_EVENTS && app->ev_kind == ST_OWN_OBJECT && app->tab == ST_TAB_OBJECTS, "on the Objects tab");
    CHECK(click("+ Event") && click("When the player touches it##newtrig4") && app->proj.nev == 2 && app->proj.ev[1].owner_kind == ST_OWN_OBJECT,
          "when the player touches it");
    CHECK(click("+ Action##evadd1") && click("Show a message##addk3") && click("Show a message##act1_0"), "a message ...");
    CHECK(click("Play a sound##kind4") && app->proj.ev[1].act[0].kind == ST_ACT_SOUND, "... changed to a sound");
    CHECK(click("+ Action##evadd1") && click("Wait##addk15"), "a wait");
    CHECK(click("ev1_a1_a"), "its seconds");
    clear_field();
    type("1.5");
    key(MU_KEY_RETURN);
    CHECK(app->proj.ev[1].act[1].a == 15, "1.5 seconds kept as 15 tenths (%d)", app->proj.ev[1].act[1].a);
    CHECK(click("^##actup1_1") && app->proj.ev[1].act[0].kind == ST_ACT_WAIT, "actions move up");
    CHECK(click("×##actdel1_0") && app->proj.ev[1].nact == 1, "and are deleted");
    CHECK(click("Back to the object") && app->view == ST_VIEW_OBJECT && st_ui_find(app->ui, "Edit events (1)##obj", NULL), "back, with the count");
    CHECK(click("Edit events (1)##obj") && click("Delete##evdel1") && app->proj.nev == 1, "an event deleted");
    CHECK(click("Undo") && app->proj.nev == 2, "and back");
    /* saved and opened again */
    CHECK(click("Save") && !app->dirty, "saved");
    st_project saved;
    CHECK(st_project_copy(&saved, &app->proj), "copy");
    char dir[1100];
    snprintf(dir, sizeof dir, "%s", app->dir);
    CHECK(click("Close") && st_app_open(app, dir) && st_project_equal(&app->proj, &saved), "the events, variables and screens reopen as saved");
    st_project_free(&saved);
    st_app_destroy(app);
}

/* the Sound tab: an effect from a preset, a tune from clicks on the grid, an imported file; all heard through the mixer */
static int mixed_peak(void) {
    static int16_t buf[4096 * 2];
    int peak = 0;
    for (int k = 0; k < 4; k++) {
        kb_audio_mix(buf, 4096);
        for (int i = 0; i < 4096 * 2; i++) { int v = abs(buf[i]); if (v > peak) peak = v; }
    }
    return peak;
}
static void test_ui_sound(void) {
    char projects[700];
    snprintf(projects, sizeof projects, "%s/projects4", tmp);
    app = st_app_create(fonts, 1.0f, projects);
    if (!app) return;
    kb_audio_reset();
    frame();
    CHECK(st_app_new_project(app, "Noisy"), "project");
    frame();
    CHECK(click("3  Sound##tab") && app->tab == ST_TAB_SOUND && app->view == ST_VIEW_SFX, "the Sound tab");
    CHECK(st_ui_find(app->ui, "+ Sound effect", NULL) && st_ui_find(app->ui, "+ Tune", NULL) && st_ui_find(app->ui, "Import audio", NULL),
          "effects, tunes and audio files");
    /* a sound effect */
    CHECK(click("+ Sound effect") && app->proj.nsfx == 1 && !strcmp(app->proj.sfx[0].name, "sound"), "an effect");
    frame();
    CHECK(st_ui_find(app->ui, "Sound wave", NULL), "with its picture");
    CHECK(click("Coin##preset") && app->preview != NULL, "the coin preset plays");
    CHECK(mixed_peak() > 1000, "and is heard");
    CHECK((app->proj.sfx[0].wave == ST_WAVE_SQUARE || app->proj.sfx[0].wave == ST_WAVE_TRIANGLE) && app->proj.sfx[0].arp > 0, "a coin: square or triangle, with a jump up");
    CHECK(click("Saw##wave") && app->proj.sfx[0].wave == ST_WAVE_SAW, "the wave changed");
    CHECK(click("sfx freq"), "its pitch");
    clear_field();
    type("440");
    key(MU_KEY_RETURN);
    CHECK(app->proj.sfx[0].freq == 440, "typed pitch %d", app->proj.sfx[0].freq);
    CHECK(click("Sound name"), "its name");
    clear_field();
    type("coin");
    frame();
    CHECK(!strcmp(app->proj.sfx[0].name, "coin"), "renamed: %s", app->proj.sfx[0].name);
    CHECK(click("Undo") && click("Undo"), "undo");
    /* a tune: a note, a held note, a rest */
    CHECK(click("+ Tune") && app->proj.ntune == 1 && app->view == ST_VIEW_TUNE, "a tune");
    frame();
    st_rect g;
    CHECK(st_ui_find(app->ui, "Tune grid", &g), "its grid");
    st_tune *t = &app->proj.tune[0];
    memset(t->note, 0, sizeof t->note);   /* start from an empty grid */
    frame();
    int row = app->grid_top - 67;   /* G4 */
    int x = app->grid_x + app->grid_cw / 2, y = app->grid_y + row * app->grid_ch + app->grid_ch / 2;
    press_at(x, y);
    CHECK(app->proj.tune[0].note[0][0] == 67, "a G at step 1 (%d)", app->proj.tune[0].note[0][0]);
    CHECK(app->preview != NULL && mixed_peak() > 1000, "heard as it goes in");
    hover(x + app->grid_cw, y);
    st_ui_mouse_button(app->ui, x + app->grid_cw, y, MU_MOUSE_RIGHT, true); frame();
    st_ui_mouse_button(app->ui, x + app->grid_cw, y, MU_MOUSE_RIGHT, false); frame();
    CHECK(app->proj.tune[0].note[0][1] == ST_NOTE_HOLD, "right-click holds it");
    /* drag the note's right end: longer, then shorter; one undo step for each drag */
    int edge = app->grid_x + 2 * app->grid_cw - 2;
    drag(edge, y, app->grid_x + 5 * app->grid_cw + app->grid_cw / 2, y);
    CHECK(st_tune_note_end(&app->proj.tune[0], 0, 0) == 6, "dragged to 6 steps long (%d)", st_tune_note_end(&app->proj.tune[0], 0, 0));
    edge = app->grid_x + 6 * app->grid_cw - 2;
    drag(edge, y, app->grid_x + 2 * app->grid_cw + app->grid_cw / 2, y);
    CHECK(st_tune_note_end(&app->proj.tune[0], 0, 0) == 3 && app->proj.tune[0].note[0][3] == ST_NOTE_REST, "and back to 3");
    CHECK(click("Undo") && st_tune_note_end(&app->proj.tune[0], 0, 0) == 6, "undo puts the drag back");
    CHECK(click("Redo") && st_tune_note_end(&app->proj.tune[0], 0, 0) == 3, "redo");
    /* an effect: pick it, click the note */
    CHECK(click("Trill##fx") && app->tune_fx == ST_FX_TRILL, "the trill brush");
    press_at(x + app->grid_cw, y);
    CHECK(app->proj.tune[0].fx[0][0] == ST_FX_TRILL && app->preview, "the note trills (and is heard)");
    CHECK(click("Notes##fx") && app->tune_fx == ST_FX_NONE, "back to notes");
    /* a note in the middle of another cuts it; clicking a note takes it away */
    press_at(x + app->grid_cw * 4, y);
    CHECK(app->proj.tune[0].note[0][4] == 67 && st_tune_note_end(&app->proj.tune[0], 0, 0) == 3, "a second G");
    press_at(x + app->grid_cw * 4 - app->grid_cw / 4, y);
    CHECK(app->proj.tune[0].note[0][4] == ST_NOTE_REST, "clicked away");
    CHECK(click("2 Bass##ch") && app->tune_ch == 1 && app->tune_low == 36, "the bass channel, lower down");
    CHECK(click("Play##tune") && app->preview && app->preview_tune == 1 && mixed_peak() > 1000, "the tune plays");
    CHECK(st_app_animating(app), "and the playhead moves");
    CHECK(click("Stop##tune") && !app->preview && mixed_peak() == 0, "and stops");
    /* an imported file: half a second of quiet, a tone, quiet again, at 8000 Hz */
    int n = 12000;
    int16_t *pcm = calloc((size_t)n, sizeof *pcm);
    for (int i = 4000; i < 8000; i++) pcm[i] = (int16_t)(8000.0 * sin(i * 0.3));
    size_t len;
    uint8_t *wav = st_wav_encode(pcm, n, 8000, &len);
    char path[700];
    snprintf(path, sizeof path, "%s/Bell Ring.wav", tmp);
    FILE *f = fopen(path, "wb");
    if (f) { fwrite(wav, 1, len, f); fclose(f); }
    free(wav);
    free(pcm);
    CHECK(click("Import audio") && app->view == ST_VIEW_AUDIO && app->sel_audio == -1, "the import form");
    CHECK(click("Import file"), "its path box");
    type(path);
    CHECK(click("Import##audio") && app->proj.naudio == 1, "imported");
    CHECK(!strcmp(app->proj.audio[0].name, "Bell Ring") && app->sel_audio == 0, "named after the file: %s", app->proj.audio[0].name);
    int want = 4000 * ST_SOUND_RATE / 8000;
    CHECK(abs(app->proj.audio[0].frames - want) < 200, "silence trimmed and resampled: %d frames (about %d)", app->proj.audio[0].frames, want);
    char copy[1300];
    snprintf(copy, sizeof copy, "%s/sounds/%s.wav", app->dir, app->proj.audio[0].file);
    CHECK(exists(copy), "copied into the project: %s", copy);
    frame();
    CHECK(click("Play##audio") && mixed_peak() > 1000, "it plays");
    /* music for the map and the screens */
    CHECK(click("1  Game##tab") && click("Title & end screens"), "screens");
    CHECK(click("(no music)##titlemusic") && click("tune  (tune)##snd1") && !strcmp(app->proj.title.music, "tune"), "title music");
    CHECK(click("Save") && !app->dirty, "saved");
    st_project saved;
    CHECK(st_project_copy(&saved, &app->proj), "copy");
    char dir[1100];
    snprintf(dir, sizeof dir, "%s", app->dir);
    CHECK(click("Close") && st_app_open(app, dir) && st_project_equal(&app->proj, &saved), "the sounds reopen as saved");
    st_project_free(&saved);
    st_app_destroy(app);
    CHECK(kb_audio_active_voices() == 0, "closing stops the sound");
}

/* ------------------------------------------------------------------ the quick example games */
/* opens one of the shipped examples (studio/assets/examples) */
static bool open_demo(st_project *p, const char *folder) {
    char dir[700], err[300];
    snprintf(dir, sizeof dir, "%s/studio/assets/examples/%s.kbproj", KB_SOURCE_DIR, folder);
    memset(p, 0, sizeof *p);
    bool ok = st_project_load(p, dir, err, sizeof err);
    CHECK(ok, "%s opens: %s", folder, err);
    for (int i = 0; ok && i < p->nscript; i++) {
        int line = 0;
        CHECK(st_lua_check(p->script[i].code, strlen(p->script[i].code), p->script[i].name, err, sizeof err, &line),
              "%s: script %s compiles: %s", folder, p->script[i].name, err);
    }
    return ok;
}
/* exported for testing (with log lines) and run headless; the log, to free */
static char *demo_run(const st_project *p, const char *name, int frames, const char *press) {
    char cart[700], err[300], notes[300];
    snprintf(cart, sizeof cart, "%s/demo-%s", tmp, name);
    if (!st_project_export(p, NULL, cart, true, notes, sizeof notes, err, sizeof err)) { printf("  (export: %s)\n", err); return NULL; }
    return run_game_log(cart, frames, press);
}
/* changes part of one of a project's scripts (for a test: a shortcut through the game) */
static bool edit_script(st_project *p, const char *name, const char *from, const char *to) {
    for (int i = 0; i < p->nscript; i++) {
        if (strcmp(p->script[i].name, name)) continue;
        char *at = strstr(p->script[i].code, from);
        if (!at) return false;
        size_t n = strlen(p->script[i].code) - strlen(from) + strlen(to) + 1;
        char *c = malloc(n);
        if (!c) return false;
        snprintf(c, n, "%.*s%s%s", (int)(at - p->script[i].code), p->script[i].code, to, at + strlen(from));
        free(p->script[i].code);
        p->script[i].code = c;
        return true;
    }
    return false;
}
static bool clean_log(const char *log) { return log && !strstr(log, "error") && !strstr(log, "stopped"); }
static int type_named(const st_project *p, const char *name) {
    for (int i = 0; i < p->nobj; i++) if (!strcmp(p->obj[i].name, name)) return i;
    return -1;
}
static void move_instance(st_project *p, int map, const char *type, int x, int y) {
    int t = type_named(p, type);
    for (int i = 0; i < p->map[map].ninst; i++)
        if (p->map[map].inst[i].type == t) { p->map[map].inst[i].x = x; p->map[map].inst[i].y = y; return; }
}

static void test_demos(void) {
    st_project p;
    char press[4000];
    /* Block Drop: hard drops until the well is full; then, with only long blocks and four nearly full rows,
     * one block stood up in the last column clears all four */
    if (open_demo(&p, "Block Drop")) {
        CHECK(p.nobj == 1 && p.nscript == 1 && p.obj[0].sprite < 0 && p.nmap == 1, "one object without a picture runs the whole game");
        snprintf(press, sizeof press, "A@20-21");
        for (int f = 40; f < 1500; f += 12) snprintf(press + strlen(press), sizeof press - strlen(press), ",UP@%d-%d", f, f + 1);
        char *log = demo_run(&p, "blocks", 1600, press);
        CHECK(clean_log(log) && strstr(log, "blocks: game over") && strstr(log, "studio: game over with score"),
              "Block Drop: dropping blocks fills the well; game over, then the end screen");
        free(log);
        CHECK(edit_script(&p, "blocks", "for i = 1, 7 do table.insert(bag, kb.rndi(1, #bag + 1), i) end", "for i = 1, 7 do table.insert(bag, 1) end") &&
              edit_script(&p, "blocks", "for y = 0, H - 1 do board[y] = {} end",
                          "for y = 0, H - 1 do board[y] = {} if y >= H - 4 then for x = 0, W - 2 do board[y][x] = { c = 1 } end end end"),
              "(a test version: long blocks only, four rows waiting)");
        log = demo_run(&p, "blocks4", 300, "A@20-21,A@40-41,RIGHT@50-110,UP@130-131");
        CHECK(clean_log(log) && strstr(log, "blocks: 4 lines, 4 in all"), "Block Drop: four rows cleared at once");
        free(log);
        /* starting from six rows, those four make ten: level 2, with new colours */
        CHECK(edit_script(&p, "blocks", "bag, lines, level, clearing, over_t = {}, 0, 1, nil, nil", "bag, lines, level, clearing, over_t = {}, 6, 1, nil, nil"),
              "(a test version: six rows already cleared)");
        log = demo_run(&p, "blocks-level", 300, "A@20-21,A@40-41,RIGHT@50-110,UP@130-131");
        CHECK(clean_log(log) && strstr(log, "blocks: 4 lines, 10 in all") && strstr(log, "blocks: level 2"), "Block Drop: ten rows, level 2");
        free(log);
        st_project_free(&p);
    }
    /* Star Patrol: firing and weaving through the waves */
    if (open_demo(&p, "Star Patrol")) {
        snprintf(press, sizeof press, "A@20-21,A@40-2400");
        for (int f = 60; f < 2400; f += 120) snprintf(press + strlen(press), sizeof press - strlen(press), ",LEFT@%d-%d,RIGHT@%d-%d", f, f + 50, f + 60, f + 110);
        char *log = demo_run(&p, "patrol", 2400, press);
        CHECK(clean_log(log) && strstr(log, "patrol: WAVE 1") && strstr(log, "patrol: WAVE 2"), "Star Patrol: the waves come, and are shot down");
        free(log);
        CHECK(edit_script(&p, "command", "game.set_var(\"lives\", 3)", "game.set_var(\"lives\", 99)"), "(a test version: 99 lives)");
        snprintf(press, sizeof press, "A@20-21,A@40-6000");
        for (int f = 60; f < 6000; f += 120) snprintf(press + strlen(press), sizeof press - strlen(press), ",LEFT@%d-%d,RIGHT@%d-%d", f, f + 50, f + 60, f + 110);
        log = demo_run(&p, "patrol99", 6000, press);
        CHECK(clean_log(log) && strstr(log, "MOTHERSHIP") && strstr(log, "studio: won with score"), "Star Patrol: the mothership comes, and is beaten");
        free(log);
        st_project_free(&p);
    }
    /* The Locked Study: the whole puzzle, pointing and pressing A */
    if (open_demo(&p, "The Locked Study")) {
        char *log = demo_run(&p, "study", 990,
            "A@20-21,RIGHT@40-81,DOWN@89-95,B@103-104,A@115-116,LEFT@139-210,UP@218-219,B@227-228,B@235-236,A@247-248,"
            "RIGHT@271-276,UP@284-332,B@340-341,B@348-349,A@360-361,RIGHT@384-412,UP@420-421,B@429-430,A@441-442,B@475-476,"
            "A@487-488,UP@501-502,UP@509-510,UP@517-518,UP@525-526,UP@533-534,UP@541-542,UP@549-550,RIGHT@561-562,"
            "UP@571-572,UP@579-580,UP@587-588,RIGHT@599-600,UP@609-610,A@621-622,RIGHT@645-690,DOWN@698-715,B@723-724,"
            "B@731-732,B@739-740,A@751-752");
        const char *steps[] = { "study: TAKE Fern", "study: USE SMALL KEY ON Desk", "study: EXAMINE Clock", "study: TAKE Painting",
                                "study: USE Safe", "study: USE BRASS KEY ON Door", "won with score" };
        const char *at = log;
        bool order = clean_log(log);
        for (size_t i = 0; order && i < sizeof steps / sizeof steps[0]; i++) { at = strstr(at, steps[i]); order = at != NULL; }
        CHECK(order, "The Locked Study, with verbs (B changes, A does): take from the fern, use the small key on the desk, "
                     "examine the clock, take the painting, use the safe (7-3-1), use the brass key on the door: escaped");
        free(log);
        /* the pointer never turns round: drawn facing right while moving left (a test line logs its face as it is drawn) */
        CHECK(edit_script(&p, "pointer", "function on_update(self) self.face = 1 end",
                          "function on_update(self) self.face = 1 end function on_draw(self) if kb.btn(\"LEFT\") then game.log(\"pointer face \" .. self.face) end end"),
              "(a test version: the pointer says which way it faces)");
        log = demo_run(&p, "study-left", 120, "A@20-21,LEFT@60-80");
        CHECK(clean_log(log) && strstr(log, "pointer face 1") && !strstr(log, "pointer face -1"), "moving left, the pointer still points the same way");
        free(log);
        st_project_free(&p);
    }
    /* Hero of the Glade: down the path into the cave; then (with the key) the seal, the shrine and the guardian */
    if (open_demo(&p, "Hero of the Glade")) {
        CHECK(p.nmap == 3 && p.npal == 3, "three places, each with its own colours");
        char *log = demo_run(&p, "glade", 300, "A@20-21,RIGHT@40-66,DOWN@70-232,LEFT@236-262");
        CHECK(clean_log(log) && strstr(log, "glade: into the cave"), "Hero of the Glade: the stairs lead into the cave");
        free(log);
        /* fainting (a test version starting with one heart, walking into the slime on the path): a moment later the
         * hero is back at the start of the glade, not where it fainted */
        for (int i = 0; i < p.nvar; i++) if (!strcmp(p.var[i].name, "hearts")) p.var[i].value = 1;
        log = demo_run(&p, "glade-faint", 330, "A@20-21,RIGHT@40-66,DOWN@70-232,LEFT@236-262");
        const char *fainted = log ? strstr(log, "glade: fainted") : NULL;
        CHECK(clean_log(log) && fainted && strstr(fainted, "frame 300 map 1 player 56 47"),
              "Hero of the Glade: with no hearts left the hero faints, then wakes at the start of the glade (56, 47)");
        free(log);
        /* then a test version starting with the key and nine hearts (a button-masher, not a player: it needs more) */
        for (int i = 0; i < p.nvar; i++) if (!strcmp(p.var[i].name, "hearts")) p.var[i].value = 9;
        for (int i = 0; i < p.nvar; i++) if (!strcmp(p.var[i].name, "key")) p.var[i].value = 1;
        move_instance(&p, 0, "hero", 328, 127);
        snprintf(press, sizeof press, "A@20-21,UP@40-50,LEFT@60-72,UP@75-150");
        for (int f = 200; f < 3000; f += 18) snprintf(press + strlen(press), sizeof press - strlen(press), ",A@%d-%d", f, f + 1);
        log = demo_run(&p, "glade-key", 3000, press);
        const char *steps[] = { "glade: gate open", "glade: into the shrine", "glade: guardian defeated", "won with score" };
        const char *at = log;
        bool order = clean_log(log);
        for (size_t i = 0; order && i < sizeof steps / sizeof steps[0]; i++) { at = strstr(at, steps[i]); order = at != NULL; }
        CHECK(order, "Hero of the Glade (starting with the key, nine hearts): the seal opens, the shrine, the guardian falls: won");
        free(log);
        st_project_free(&p);
    }
    /* Crystal Quest: a fight with the slimes (A: attack, the first one); then the Shadow Knight */
    if (open_demo(&p, "Crystal Quest")) {
        snprintf(press, sizeof press, "A@20-21,RIGHT@40-60");
        for (int f = 120; f < 1500; f += 16) snprintf(press + strlen(press), sizeof press - strlen(press), ",A@%d-%d", f, f + 1);
        char *log = demo_run(&p, "crystal", 1500, press);
        CHECK(clean_log(log) && strstr(log, "battle: slime pack") && strstr(log, "battle: won"), "Crystal Quest: a battle with the slimes, won");
        {   /* after winning, the party is where the battle began (the monster's touch no longer sends it to the start) */
            const char *battle = log ? strstr(log, "battle: slime pack") : NULL, *won = log ? strstr(log, "battle: won") : NULL;
            int bx = -1, by = -1, ax = -2, ay = -2;
            for (const char *f = log; f && (f = strstr(f, " player ")) && f < battle; f++) sscanf(f, " player %d %d", &bx, &by);
            const char *after = won ? strstr(won, " player ") : NULL;
            if (after) sscanf(after, " player %d %d", &ax, &ay);
            int hx = -3, hy = -3;
            const char *first = log ? strstr(log, " player ") : NULL;
            if (first) sscanf(first, " player %d %d", &hx, &hy);
            (void)bx; (void)by;
            CHECK(ax > hx && ay == hy, "Crystal Quest: after the win the party is still where it walked to (%d %d), not back at the start (%d %d)",
                  ax, ay, hx, hy);
        }
        free(log);
        move_instance(&p, 0, "party", 424, 95);
        CHECK(edit_script(&p, "battle", "atk = 8, def = 3", "atk = 30, def = 3"), "(a test version: a very strong Ren)");
        snprintf(press, sizeof press, "A@20-21,UP@40-80");
        for (int f = 120; f < 2500; f += 16) snprintf(press + strlen(press), sizeof press - strlen(press), ",A@%d-%d", f, f + 1);
        log = demo_run(&p, "crystal-knight", 2500, press);
        CHECK(clean_log(log) && strstr(log, "battle: knight") && strstr(log, "studio: won with score"), "Crystal Quest: the Shadow Knight is beaten: won");
        free(log);
        st_project_free(&p);
    }
}

/* ------------------------------------------------------------------ export: cartridges, checks, cards */
static void test_export(void) {
    const char *names[] = { "Lantern Meadow", "Block Drop", "Star Patrol", "The Locked Study", "Hero of the Glade", "Crystal Quest",
                            "Pebble Cup", "Lantern Parade" };
    char out[700], err[400];
    snprintf(out, sizeof out, "%s/exports", tmp);
    st_publish *r = calloc(1, sizeof *r);
    if (!r) return;
    /* every example: a folder and a .kbx that the console's own check passes, with what the Library shows */
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
        st_project p;
        char dir[700];
        snprintf(dir, sizeof dir, "%s/studio/assets/examples/%s.kbproj", KB_SOURCE_DIR, names[i]);
        memset(&p, 0, sizeof p);
        if (!st_project_load(&p, dir, err, sizeof err)) { CHECK(false, "%s opens", names[i]); continue; }
        bool ok = st_publish_game(&p, dir, out, r, err, sizeof err);
        CHECK(ok && r->problems == 0 && r->files > 10 && r->kbx[0] && exists(r->kbx), "%s exports, checks clean (%d files) and packs",
              names[i], r->files);
        kb_cart_result res;
        kb_cart *c = ok ? kb_cart_open(r->kbx, &res, err, sizeof err) : NULL;
        const kb_cart_manifest *m = c ? kb_cart_info(c) : NULL;
        CHECK(m && !strcmp(m->name, p.name) && !strcmp(m->id, p.id) && !strcmp(m->description, p.description) && !strcmp(m->type, "game") &&
              !strcmp(m->icon, "icon.png"), "%s: the .kbx says its name, ID, description, kind and icon", names[i]);
        char rows[16][17];
        bool same = c && kb_cart_icon16(c, rows);
        for (int y = 0; same && y < 16; y++)
            for (int x = 0; x < 16; x++) {
                uint8_t v = p.icon[y * 16 + x];
                if (rows[y][x] != (v < 5 ? '0' + v : '.')) same = false;
            }
        CHECK(same, "%s: the console reads the icon back pixel for pixel", names[i]);
        if (c) kb_cart_close(c);
        if (i == 0) {
            char *log = ok ? run_game_log(r->kbx, 60, "A@20-21") : NULL;
            CHECK(log && strstr(log, "started cartridge studio.lantern-meadow") && !strstr(log, "error"), "the .kbx plays in the engine");
            free(log);
        }
        st_project_free(&p);
    }
    /* exporting again replaces the earlier export (a file left in it goes); a folder that is not an export is left alone */
    st_project p;
    char dir[700], stray[800];
    snprintf(dir, sizeof dir, "%s/studio/assets/examples/Block Drop.kbproj", KB_SOURCE_DIR);
    memset(&p, 0, sizeof p);
    if (!st_project_load(&p, dir, err, sizeof err)) { free(r); return; }
    snprintf(stray, sizeof stray, "%s/block-drop/sprites/deleted-since.png", out);
    FILE *f = fopen(stray, "wb");
    if (f) { fputs("old", f); fclose(f); }
    CHECK(st_publish_game(&p, dir, out, r, err, sizeof err) && r->problems == 0 && !exists(stray), "a second export replaces the first");
    char other[700], note[800];
    snprintf(other, sizeof other, "%s/mine", tmp);
    snprintf(note, sizeof note, "%s/block-drop/notes.txt", other);
    mkparent(note);
    f = fopen(note, "wb");
    if (f) { fputs("my notes", f); fclose(f); }
    CHECK(!st_publish_game(&p, dir, other, r, err, sizeof err) && exists(note) && strstr(err, "not an exported game"),
          "a folder of the same name that is not an export is not touched: %s", err);
    /* a damaged sound file is found by the check, named, and nothing is packed */
    {
        char pdir[700], bad[800];
        snprintf(pdir, sizeof pdir, "%s/damaged.kbproj", tmp);
        CHECK(st_project_save(&p, pdir, err, sizeof err), "a copy to damage");
        snprintf(bad, sizeof bad, "%s/sounds/broken.wav", pdir);
        mkparent(bad);
        f = fopen(bad, "wb");
        if (f) { fputs("RIFF....WAVEnot really a sound", f); fclose(f); }
        st_project_add_audio(&p, "broken", "broken", 100);
        snprintf(other, sizeof other, "%s/exports-bad", tmp);
        bool ok = st_publish_game(&p, pdir, other, r, err, sizeof err);
        CHECK(ok && r->problems == 1 && !r->kbx[0] && r->nlines == 1 && strstr(r->line[0], "sounds/broken.wav"),
              "a damaged sound is reported (%s) and nothing is packed", r->nlines ? r->line[0] : "-");
    }
    /* the longest description a project holds (254 bytes of "é") reaches the console whole */
    {
        memset(p.description, 0, sizeof p.description);
        for (int k = 0; k < 127; k++) memcpy(p.description + k * 2, "\xc3\xa9", 2);
        st_project_delete_audio(&p, p.naudio - 1);
        snprintf(other, sizeof other, "%s/exports-long", tmp);
        bool ok = st_publish_game(&p, dir, other, r, err, sizeof err);
        kb_cart_result res;
        kb_cart *c = ok && r->kbx[0] ? kb_cart_open(r->kbx, &res, err, sizeof err) : NULL;
        CHECK(c && !strcmp(kb_cart_info(c)->description, p.description), "a long description in another alphabet reaches the console whole");
        if (c) kb_cart_close(c);
    }
    st_project_free(&p);
    /* the places a .kbx can go: a CubeXX card (SHARE), an empty card, a card with games at its top, the Library */
    char vols[2200], share[700], card[700], card2[700], cfg[700];
    snprintf(share, sizeof share, "%s/vol/SHARE", tmp);
    snprintf(card, sizeof card, "%s/vol/NO NAME", tmp);
    snprintf(card2, sizeof card2, "%s/vol/GAMES", tmp);
    snprintf(cfg, sizeof cfg, "%s/config", tmp);
    char mk[900];
    snprintf(mk, sizeof mk, "%s/roms/x", share); mkparent(mk);
    snprintf(mk, sizeof mk, "%s/x", card); mkparent(mk);
    snprintf(mk, sizeof mk, "%s/other.kbx", card2); mkparent(mk);
    f = fopen(mk, "wb");
    if (f) { fputs("x", f); fclose(f); }
    snprintf(vols, sizeof vols, "%s" BETWEEN "%s" BETWEEN "%s", share, card, card2);
    setenv("KIRABAKO_STUDIO_VOLUMES", vols, 1);
    setenv("KIRABAKO_CONFIG_DIR", cfg, 1);
    st_place pl[8];
    int n = st_places(pl, 8);
    char want[1300];
    snprintf(want, sizeof want, "%s/cartridges", cfg);
    CHECK(n == 4 && pl[0].kind == ST_PLACE_CUBEXX, "four places, the first a CubeXX card (called SHARE) (%d)", n);
    snprintf(mk, sizeof mk, "%s/kirabako", share);
    CHECK(n == 4 && !strcmp(pl[0].name, "SHARE") && !strcmp(pl[0].dest, mk), "SHARE: its kirabako folder (%s)", n ? pl[0].dest : "-");
    snprintf(mk, sizeof mk, "%s/kirabako", card);
    CHECK(n == 4 && pl[1].kind == ST_PLACE_CARD && !strcmp(pl[1].dest, mk), "a card without games: a kirabako folder on it");
    CHECK(n == 4 && pl[2].kind == ST_PLACE_CARD && !strcmp(pl[2].dest, card2), "a card with games at its top: the top");
    CHECK(n == 4 && pl[3].kind == ST_PLACE_LIBRARY && !strcmp(pl[3].dest, want), "and the simulator's Library");
    /* the card a CubeXX starts Kirabako from: its Games folder, not the Kirabako folder with the settings */
    {
        char own[700];
        snprintf(own, sizeof own, "%s/vol/KIRABAKO", tmp);
        snprintf(mk, sizeof mk, "%s/Games/x", own); mkparent(mk);
        snprintf(mk, sizeof mk, "%s/Kirabako/x", own); mkparent(mk);
        setenv("KIRABAKO_STUDIO_VOLUMES", own, 1);
        n = st_places(pl, 8);
        snprintf(mk, sizeof mk, "%s/Games", own);
        CHECK(n == 2 && pl[0].kind == ST_PLACE_CUBEXX && !strcmp(pl[0].dest, mk), "KIRABAKO: its Games folder (%s)", n ? pl[0].dest : "-");
        setenv("KIRABAKO_STUDIO_VOLUMES", vols, 1);
    }
    snprintf(dir, sizeof dir, "%s/studio/assets/examples/Star Patrol.kbproj", KB_SOURCE_DIR);
    memset(&p, 0, sizeof p);
    if (st_project_load(&p, dir, err, sizeof err) && st_publish_game(&p, dir, out, r, err, sizeof err) && r->kbx[0]) {
        for (int i = 0; i < n; i++) {
            char got[1300];
            bool ok = st_copy_cartridge(r->kbx, &pl[i], got, sizeof got, err, sizeof err);
            snprintf(want, sizeof want, "%s/star-patrol.kbx", pl[i].dest);
            CHECK(ok && !strcmp(got, want) && kb_cart_candidate(got), "copied to %s and read back: %s", pl[i].name, ok ? got : err);
        }
    }
    st_project_free(&p);
    free(r);
}

/* the Export page: an icon drawn and started from a sprite, Export, a copy to a card */
static void test_ui_export(void) {
    char projects[700];
    snprintf(projects, sizeof projects, "%s/projects5", tmp);
    app = st_app_create(fonts, 1.0f, projects);
    if (!app) return;
    frame();
    CHECK(st_app_new_project(app, "Card Game"), "project");
    frame();
    CHECK(click("1  Game##tab") && click("Export") && app->view == ST_VIEW_EXPORT, "Game tab: Export");
    st_rect icon;
    CHECK(st_ui_find(app->ui, "Icon", &icon), "the icon editor");
    CHECK(!app->proj.has_icon, "no icon yet");
    click("Colour 3");
    press_at(icon.x + icon.w * 5 / 32, icon.y + icon.h * 9 / 32);   /* the pixel at 2, 4 */
    CHECK(app->proj.has_icon && app->proj.icon[4 * 16 + 2] == 3, "a pixel drawn");
    CHECK(click("Undo") && !app->proj.has_icon, "undone: no icon");
    st_project_add_sprite(&app->proj, "face", 8, 8);
    memset(st_sprite_frame(&app->proj.spr[0], 0), 2, 64);
    frame();
    CHECK(click("Start from a sprite...") && click("face##iconspr0") && app->proj.has_icon && app->proj.icon[4 * 16 + 4] == 2 &&
          app->proj.icon[0] == ST_CLEAR, "started from an 8x8 sprite: in the middle, its size");
    CHECK(click("Description"), "the description");
    clear_field();
    type("A card game.");
    key(MU_KEY_RETURN);
    CHECK(!strcmp(app->proj.description, "A card game."), "described: %s", app->proj.description);
    CHECK(click("Export folder"), "the export folder");
    clear_field();
    char dest[700];
    snprintf(dest, sizeof dest, "%s/ui-exports", tmp);
    type(dest);
    frame();
    CHECK(click("Export##go") && app->pub && app->pub->problems == 0 && app->pub->kbx[0] && exists(app->pub->kbx), "Export: checked and packed (%s; %s)",
          app->status, app->export_dir);
    frame();
    st_rect b;
    CHECK(st_ui_find(app->ui, "Copy to NO NAME##place1", &b), "the cards are offered");
    CHECK(click_seen("Copy to NO NAME##place1") && strstr(app->copied, "read back"), "copied: %s", app->copied);
    char want[1300];
    snprintf(want, sizeof want, "%s/vol/NO NAME/kirabako/card-game.kbx", tmp);
    CHECK(exists(want), "it is on the card");
    st_app_destroy(app);
}

/* ------------------------------------------------------------------ Play in editor */
static unsigned screen_sum(const st_play *p) {
    unsigned h = 2166136261u;
    for (int i = 0; i < ST_PLAY_W * ST_PLAY_H; i++) h = (h ^ p->argb[i]) * 16777619u;
    return h;
}
static int distinct_colours(const st_play *p) {
    uint32_t seen[8];
    int n = 0;
    for (int i = 0; i < ST_PLAY_W * ST_PLAY_H && n < 8; i++) {
        int k = 0;
        while (k < n && seen[k] != p->argb[i]) k++;
        if (k == n) seen[n++] = p->argb[i];
    }
    return n;
}
static void frames(int n) { for (int i = 0; i < n; i++) frame(); }
/* the value the Watch tab shows for a name ("" if none) */
static const char *watched(const char *name) {
    static char v[200];
    v[0] = 0;
    char key[80];
    snprintf(key, sizeof key, "\t%s\t", name);
    const char *at = strstr(app->play_watch, key);
    if (at) sscanf(at + strlen(key), "%199[^\n]", v);
    return v;
}
static bool player_xy(int *x, int *y) {
    return sscanf(watched("Player"), "%d, %d", x, y) == 2;
}
static bool logged(const char *text) {
    for (int i = 0; app->play && i < app->play->nlog; i++) if (strstr(app->play->log[i], text)) return true;
    return false;
}

static void test_ui_play(void) {
    char projects[700];
    snprintf(projects, sizeof projects, "%s/projects6", tmp);
    app = st_app_create(fonts, 1.0f, projects);
    if (!app) return;
    clock_s = 100;
    frame();
    CHECK(st_app_open_example(app, "Lantern Meadow.kbproj"), "the example");
    frame();
    CHECK(click("Play") && app->play, "Play: the game runs in the editor");
    CHECK(st_ui_find(app->ui, "Play window", NULL) && st_ui_find(app->ui, "Game screen##play", NULL), "in a window over the editor");
    st_play *p = app->play;
    uint64_t t0 = p->ticks;
    frames(60);
    CHECK(p->ticks >= t0 + 58 && p->ticks <= t0 + 62, "60 ticks a second (%llu in one)", (unsigned long long)(p->ticks - t0));
    CHECK(distinct_colours(p) >= 2 && distinct_colours(p) <= 5, "the title screen is drawn, in five colours (%d)", distinct_colours(p));
    CHECK(!strcmp(watched("Mode"), "title screen"), "Watch: the title screen (%s)", watched("Mode"));
    CHECK(app->play_focus, "the game has the keyboard");
    app->play_keys = KB_BTN_MASK(KB_BTN_START);
    frames(4);
    app->play_keys = 0;
    frames(20);
    CHECK(!strcmp(watched("Mode"), "playing"), "Start pressed: playing (%s)", watched("Mode"));
    CHECK(!strcmp(watched("Map"), app->proj.map[0].name), "on the first map (%s)", watched("Map"));
    CHECK(logged("game starts"), "the log has the game's own lines");
    int x0, y0, x1, y1;
    CHECK(player_xy(&x0, &y0), "where the player is (%s)", watched("Player"));
    app->play_keys = KB_BTN_MASK(KB_BTN_RIGHT);
    frames(40);
    app->play_keys = 0;
    frames(30);
    CHECK(player_xy(&x1, &y1) && x1 > x0 + 10, "Right held: the player walked (%d -> %d)", x0, x1);

    /* keys only while the game has the keyboard */
    CHECK(click("Save") && !app->play_focus, "a click in the editor gives the keyboard back");
    app->play_keys = KB_BTN_MASK(KB_BTN_RIGHT);
    frames(30);
    app->play_keys = 0;
    int x2, y2;
    CHECK(player_xy(&x2, &y2) && x2 == x1, "and the game no longer moves with the keys (%d -> %d)", x1, x2);
    CHECK(click("Game screen##play") && app->play_focus, "clicking the game gives it the keyboard");

    /* pause, step */
    CHECK(click("Pause##play") && p->paused, "Pause");
    uint64_t t1 = p->ticks;
    frames(30);
    CHECK(p->ticks == t1, "paused: no ticks");
    CHECK(click("Step##play") && p->ticks == t1 + 1, "Step: one tick (%llu)", (unsigned long long)(p->ticks - t1));
    unsigned before = screen_sum(p);
    CHECK(click("Boxes: off##play") && app->play_boxes, "collision boxes on");
    CHECK(screen_sum(p) != before, "drawn on the paused game");
    CHECK(click("Resume##play") && !p->paused, "Resume");
    frames(10);
    CHECK(p->ticks > t1 + 1, "running again");
    float avg, max;
    st_play_times(p, &avg, &max);
    CHECK(avg > 0 && max >= avg && st_ui_find(app->ui, "Frame time##play", NULL), "the frame-time meter (%.2f ms, most %.2f)", avg, max);

    /* the object inspector */
    CHECK(click("Objects##play"), "Objects");
    frames(20);
    char label[200] = "";
    {   /* the player's button: its label is made from the game's answer */
        char *line = strstr(app->play_objects, "\tplayer");
        CHECK(line != NULL, "the player is among the objects");
        if (line) {
            while (line > app->play_objects && line[-1] != '\n') line--;
            int i;
            char name[64];
            if (sscanf(line, "%d\t%63[^\t]", &i, name) == 2) {
                int ox, oy;
                sscanf(strchr(strchr(line, '\t') + 1, '\t') + 1, "%d\t%d", &ox, &oy);
                snprintf(label, sizeof label, "%s - player  (%d, %d)##playobj%d", name, ox, oy, i);
            }
        }
    }
    CHECK(click("Pause##play"), "paused so the label stays");
    frames(10);
    {
        char *line = strstr(app->play_objects, "\tplayer");
        while (line && line > app->play_objects && line[-1] != '\n') line--;
        int i = 0, ox = 0, oy = 0;
        char name[64] = "";
        if (line) sscanf(line, "%d\t%63[^\t]\t%d\t%d", &i, name, &ox, &oy);
        snprintf(label, sizeof label, "%s - player  (%d, %d)##playobj%d", name, ox, oy, i);
    }
    CHECK(click(label) && app->play_obj > 0, "chosen: %s", label);
    frames(2);
    CHECK(strstr(app->play_object, "on_ground\t") && strstr(app->play_object, "vx\t"), "everything about it is shown");
    CHECK(click("Resume##play") && click("Watch##play"), "back to Watch");

    /* an edit reloads the game where the player was */
    frames(20);
    CHECK(player_xy(&x1, &y1), "the player before the edit (%d, %d)", x1, y1);
    st_app_change(app);
    CHECK(st_project_add_var(&app->proj, "stars", 7) >= 0, "a variable added");
    app->last_change = clock_s;
    frames(90);
    CHECK(app->play && app->play != NULL && !strcmp(watched("stars"), "7"), "reloaded: the new variable is there (%s)", watched("stars"));
    CHECK(logged("your changes are in"), "the log says so, and keeps the lines before");
    CHECK(logged("game starts"), "earlier lines kept");
    CHECK(!strcmp(watched("Map"), app->proj.map[0].name) && player_xy(&x2, &y2) && abs(x2 - x1) <= 40 && abs(y2 - y1) <= 40,
          "on the same map, near where the player was (%d, %d -> %d, %d)", x1, y1, x2, y2);
    CHECK(!strcmp(watched("Mode"), "playing"), "playing, not back on the title screen");
    char reloaded = app->play_boxes;
    CHECK(reloaded, "the boxes setting is kept");

    /* a script error shows in the log, and the game goes on */
    int obj = -1;
    for (int i = 0; i < app->proj.nobj; i++) if (app->proj.obj[i].behaviour == ST_BEH_PLATFORMER) obj = i;
    CHECK(obj >= 0, "the player's object type");
    if (obj >= 0) {
        st_app_change(app);
        int sc = st_project_add_script(&app->proj, "oops", "function on_update(self)\n  local n = nil + 1\nend\n");
        CHECK(sc >= 0, "a script with a mistake");
        snprintf(app->proj.obj[obj].script, sizeof app->proj.obj[obj].script, "oops");
        app->last_change = clock_s;
        frames(90);
        CHECK(logged("oops") || logged("nil"), "the mistake is in the log");
        CHECK(app->play && !st_play_failed(app->play), "the game goes on");
    }

    /* Play here: the map being edited, the player in the middle of the view */
    CHECK(click("Stop##play") && !app->play, "Stop");
    CHECK(click("4  World##tab") && app->view == ST_VIEW_MAP, "the map editor");
    int last = app->proj.nmap - 1;
    app->sel_map = last;
    frames(2);
    CHECK(app->sel_map == last, "the last map chosen");
    CHECK(click("Play here") && app->play, "Play here");
    frames(30);
    CHECK(!strcmp(watched("Map"), app->proj.map[last].name), "on that map, no title screen (%s, %s)", watched("Map"), watched("Mode"));
    int cx = app->view_x + app->map_vw / 2, cy = app->view_y + app->map_vh / 2;
    CHECK(player_xy(&x1, &y1) && abs(x1 - cx) <= 64 && abs(y1 - cy) <= 64, "the player near the middle of the view (%d, %d; %d, %d)", x1, y1, cx, cy);
    if (getenv("KB_STUDIO_SHOT")) {   /* a picture of the Studio with the game running, to look at */
        CHECK(click("Objects##play"), "Objects, for the picture");
        frames(20);
        kb_png_write(getenv("KB_STUDIO_SHOT"), app->canvas.px, app->canvas.w, app->canvas.h);
        click("Watch##play");
    }
    CHECK(click("1×##playzoom") && app->play_zoom == 1, "smaller");
    frames(2);
    st_rect g;
    CHECK(st_ui_find(app->ui, "Game screen##play", &g) && g.w == 240 && g.h == 240, "the game at 1× (%dx%d)", g.w, g.h);
    /* any size: its corner is dragged */
    st_rect pw, c, g2;
    CHECK(st_ui_find(app->ui, "Play window", &pw) && st_ui_find(app->ui, "Resize##play", &c), "the window has a corner to drag");
    drag(pw.x + pw.w / 2, pw.y + 4, pw.x + pw.w / 2 - 300, pw.y + 4);   /* room on its right */
    frames(2);
    st_ui_find(app->ui, "Play window", &pw);
    st_ui_find(app->ui, "Resize##play", &c);
    drag(c.x + c.w - 4, c.y + c.h - 4, c.x + c.w + 116, c.y + c.h + 86);
    frames(3);
    st_rect pw2;
    CHECK(st_ui_find(app->ui, "Play window", &pw2) && pw2.w == pw.w + 120 && pw2.h == pw.h + 90, "120 by 90 larger (%dx%d, was %dx%d)", pw2.w, pw2.h, pw.w, pw.h);
    CHECK(st_ui_find(app->ui, "Game screen##play", &g2) && g2.w == g2.h && g2.w == 240 + 90, "the game grows with it, still square (%dx%d)", g2.w, g2.h);
    st_ui_find(app->ui, "Resize##play", &c);
    drag(c.x + c.w - 4, c.y + c.h - 4, 5, 5);
    frames(3);
    CHECK(st_ui_find(app->ui, "Game screen##play", &g2) && g2.w == 180 && st_ui_find(app->ui, "Stop##play", NULL), "and stops at a size that can be played (%d)", g2.w);
    CHECK(click("2×##playzoom") && app->play_w == 0, "a zoom button gives its usual size back");
    frames(2);
    CHECK(st_ui_find(app->ui, "Game screen##play", &g2) && g2.w == 480, "2× (%d)", g2.w);
    /* the cheat sheet and the tutorial too */
    app->cheat_open = true;
    app->cheat_x = 60; app->cheat_y = 60;
    click("Stop##play");
    frames(3);
    CHECK(st_ui_find(app->ui, "Cheat sheet window", &pw) && st_ui_find(app->ui, "Resize##cheat", &c), "the cheat sheet's corner");
    drag(c.x + c.w - 4, c.y + c.h - 4, c.x + c.w - 84, c.y + c.h - 54);
    frames(3);
    CHECK(st_ui_find(app->ui, "Cheat sheet window", &pw2) && pw2.w == pw.w - 80 && pw2.h == pw.h - 50, "smaller (%dx%d, was %dx%d)", pw2.w, pw2.h, pw.w, pw.h);
    app->cheat_open = false;
    st_app_tutorial(app, true);
    frames(3);
    CHECK(st_ui_find(app->ui, "Tutorial window", &pw) && st_ui_find(app->ui, "Resize##tut", &c), "the tutorial's corner");
    drag(c.x + c.w - 4, c.y + c.h - 4, c.x + c.w - 44, c.y + c.h - 34);
    frames(3);
    CHECK(st_ui_find(app->ui, "Tutorial window", &pw2) && pw2.w == pw.w - 40 && pw2.h == pw.h - 30, "smaller (%dx%d, was %dx%d)", pw2.w, pw2.h, pw.w, pw.h);
    st_app_close(app);
    CHECK(!app->play, "closing the project stops the game");
    st_app_destroy(app);
}

/* ------------------------------------------------------------------ dialogue, menus and fonts */
/* a small town: a platformer hero on a ground row, a sage to talk to, a hazard to the right */
static void talk_project(st_project *p) {
    st_project_init(p, "Talk Town");
    int hero = st_project_add_sprite(p, "hero", 8, 8);
    memset(st_sprite_frame(&p->spr[hero], 0), 4, 64);
    int sage = st_project_add_sprite(p, "sage", 16, 16);
    uint8_t *f = st_sprite_frame(&p->spr[sage], 0);
    for (int i = 0; i < 256; i++) f[i] = (uint8_t)((i / 16 + i % 16) % 3 + 1);
    int ts = st_project_add_tileset(p, "town", 16);
    st_tileset *t = &p->ts[ts];
    memset(st_tile(t, 0), 2, 256);
    t->solid[0] = 1;
    int spike = st_tileset_add_tile(t, -1);
    memset(st_tile(t, spike), 1, 256);
    t->flags[spike] = 1u << 3;   /* hazard */
    int m = st_project_add_map(p, "Town", 15, 15, ts);
    for (int x = 0; x < 15; x++) { st_map_paint(&p->map[m], t, 1, x, 12, 1); st_map_paint(&p->map[m], t, 1, x, 0, 1); }
    st_map_paint(&p->map[m], t, 1, 12, 11, (uint16_t)(spike + 1));
    int pl = st_project_add_objtype(p, "hero", ST_BEH_PLATFORMER);
    p->obj[pl].sprite = hero;
    int sg = st_project_add_objtype(p, "sage", ST_BEH_NONE);
    p->obj[sg].sprite = sage;
    st_map_add_instance(&p->map[m], pl, 40, 191);
    st_map_add_instance(&p->map[m], sg, 56, 191);
    st_project_add_var(p, "answer", 0);
    int d = st_project_add_dialogue(p, "Ask");
    st_dialogue *dl = &p->dlg[d];
    snprintf(dl->line[0].who, ST_NAME_MAX, "Sage");
    dl->line[0].portrait = sage;
    snprintf(dl->line[0].text, ST_DLG_TEXT, "Hello there, traveller. This first line is long enough to need two lines.");
    st_dialogue_add_line(dl, 0);
    snprintf(dl->line[1].text, ST_DLG_TEXT, "Will you help me?");
    st_dialogue_add_choice(dl);
    snprintf(dl->choice[0].next, ST_NAME_MAX, "Thanks");
    snprintf(dl->choice[0].var, ST_NAME_MAX, "answer");
    dl->choice[0].value = 1;
    st_dialogue_add_choice(dl);
    snprintf(dl->choice[1].var, ST_NAME_MAX, "answer");
    dl->choice[1].value = 2;
    d = st_project_add_dialogue(p, "Thanks");
    snprintf(p->dlg[d].line[0].text, ST_DLG_TEXT, "Thank you! You have {answer} answer.");
    int e = st_project_add_event(p, ST_OWN_OBJECT, sg, ST_TRIG_TALK);
    int k = st_event_add_action(&p->ev[e], ST_ACT_DIALOGUE);
    snprintf(p->ev[e].act[k].ref, ST_NAME_MAX, "Ask");
    k = st_event_add_action(&p->ev[e], ST_ACT_LUA);
    snprintf(p->ev[e].act[k].text, ST_TEXT_MAX, "game.log('answer ' .. game.var('answer'))");
    p->look.speed = 30;
}

/* the game's frame (ARGB) and the Studio's preview (slots in palette pal) agree over rows y0..y1 */
static int differ(const uint32_t *argb, const uint8_t *pix, const st_palette *pal, int y0, int y1) {
    int bad = 0;
    for (int y = y0; y < y1; y++)
        for (int x = 0; x < 240; x++) {
            uint8_t v = pix[y * 240 + x];
            if (v > 4 || (argb[y * 240 + x] & 0xFFFFFF) != (pal->c[v] & 0xFFFFFF)) bad++;
        }
    return bad;
}
static void draw_into(uint8_t *pix) {
    static kb_surface s;
    kb_surface_wrap(&s, pix, 240, 240, 240);
    kb_draw_state_push();
    kb_draw_state_reset();
    kb_target(&s);
}

static void test_talk(void) {
    /* fonts */
    uint8_t cell[16 * 16];
    CHECK(st_pfont_advance(ST_FONT_MONO, 'i') == 6 && st_pfont_advance(ST_FONT_MONO, 'm') == 6, "Kirabako Mono: every character 6 wide");
    CHECK(st_pfont_advance(ST_FONT_SANS, 'i') < st_pfont_advance(ST_FONT_SANS, 'm') && st_pfont_advance(ST_FONT_SANS, ' ') == 4,
          "Sans: as wide as each letter (i %d, m %d)", st_pfont_advance(ST_FONT_SANS, 'i'), st_pfont_advance(ST_FONT_SANS, 'm'));
    CHECK(st_pfont_advance(ST_FONT_BOLD, 'H') == st_pfont_advance(ST_FONT_SANS, 'H') + 1, "Bold: a pixel wider");
    CHECK(st_pfont_cell_h(ST_FONT_TALL) == 16 && st_pfont_line_h(ST_FONT_TALL) == 18, "Tall: twice as tall");
    int tiny_ok = 0;
    for (int c = 32; c < 127; c++) {
        memset(cell, 9, sizeof cell);
        st_pfont_glyph(ST_FONT_TINY, c, cell);
        bool ink = false, sane = true;
        for (int i = 0; i < 4 * 6; i++) { if (cell[i] > 1) sane = false; if (cell[i]) ink = true; }
        tiny_ok += sane && (ink || c == ' ');
    }
    CHECK(tiny_ok == 95, "Tiny: all 95 characters drawn (%d)", tiny_ok);
    st_pfont_glyph(ST_FONT_TINY, 'a', cell);
    uint8_t cap[16 * 16];
    st_pfont_glyph(ST_FONT_TINY, 'A', cap);
    CHECK(!memcmp(cell, cap, 4 * 6), "Tiny: small letters are the capitals");
    int fw, fh;
    uint8_t *sheet = st_pfont_sheet(ST_FONT_SANS, 4, &fw, &fh);
    CHECK(sheet && fw == 96 && fh == (st_pfont_count() + 15) / 16 * 8, "a font's picture: 16 cells to a row (%dx%d)", fw, fh);
    free(sheet);
    char lines[8][ST_DLG_TEXT];
    int n = st_talk_wrap(ST_FONT_MONO, "one two three four five six seven", 60, lines, 8);
    CHECK(n == 4 && !strcmp(lines[0], "one two") && !strcmp(lines[3], "seven"), "words wrap to the width (%d: %s / %s)", n, lines[0], n > 3 ? lines[3] : "");
    n = st_talk_wrap(ST_FONT_MONO, "abcdefghijklmnopqrstuvwxyz\nnext", 60, lines, 8);
    CHECK(n == 4 && !strcmp(lines[0], "abcdefghij") && !strcmp(lines[3], "next"), "a long word is cut; a line break starts a line (%d)", n);

    /* the model: dialogues, renaming and deleting carry into choices, events and How to play */
    st_project p;
    talk_project(&p);
    int hi = st_menus_add_item(&p.menus, ST_ITEM_DIALOGUE);
    snprintf(p.menus.item[hi].ref, ST_NAME_MAX, "Thanks");
    CHECK(st_project_add_dialogue(&p, "Ask") < 0 && st_project_add_dialogue(&p, "") < 0, "dialogue names are unique and not empty");
    CHECK(st_project_rename_dialogue(&p, 1, "Gratitude") && !strcmp(p.dlg[0].choice[0].next, "Gratitude") && !strcmp(p.menus.item[hi].ref, "Gratitude"),
          "renaming a dialogue: the choice and How to play follow");
    CHECK(!st_project_rename_dialogue(&p, 1, "Ask"), "not to a name already used");
    st_project_rename_dialogue(&p, 1, "Thanks");
    int vi = st_project_find_var(&p, "answer");
    snprintf(p.var[vi].name, ST_NAME_MAX, "reply");
    st_project_rename_var_refs(&p, "answer", "reply");
    CHECK(!strcmp(p.dlg[0].choice[0].var, "reply") && !strcmp(p.dlg[0].choice[1].var, "reply"), "renaming a variable: choices follow");
    snprintf(p.var[vi].name, ST_NAME_MAX, "answer");
    st_project_rename_var_refs(&p, "reply", "answer");
    CHECK(st_dialogue_add_line(&p.dlg[0], 0) == 1 && p.dlg[0].nlines == 3 && !strcmp(p.dlg[0].line[1].who, "Sage") && p.dlg[0].line[1].portrait == 1,
          "a new line: the same speaker goes on");
    st_dialogue_move_line(&p.dlg[0], 1, 1);
    CHECK(!strcmp(p.dlg[0].line[1].text, "Will you help me?"), "lines move");
    st_dialogue_delete_line(&p.dlg[0], 2);
    CHECK(p.dlg[0].nlines == 2, "and are deleted");
    char dir[700], err[300];
    snprintf(dir, sizeof dir, "%s/talk.kbproj", tmp);
    p.look.font = ST_FONT_TINY;
    p.look.box = ST_BOX_SHADOW;
    p.look.top = true;
    p.menus.lives = 3;
    p.menus.title_menu = true;
    CHECK(st_project_save(&p, dir, err, sizeof err), "save: %s", err);
    st_project q;
    memset(&q, 0, sizeof q);
    CHECK(st_project_load(&q, dir, err, sizeof err) && st_project_equal(&p, &q), "dialogue, its look and the menus survive a round trip: %s", err);
    st_project r2;
    CHECK(st_project_copy(&r2, &q) && st_project_equal(&r2, &q), "and a copy (undo)");
    st_project_free(&r2);
    st_project_delete_sprite(&q, 1);
    CHECK(q.dlg[0].line[0].portrait == -1, "deleting the portrait's sprite takes it off the line");
    st_project_delete_dialogue(&q, 1);
    CHECK(q.ndlg == 1 && !q.dlg[0].choice[0].next[0] && !q.menus.item[hi].ref[0], "deleting a dialogue: choices and How to play stop going to it");
    st_project_free(&q);
    {   /* a damaged file is refused */
        char path[800];
        snprintf(path, sizeof path, "%s/project.json", dir);
        char *json = slurp(path, NULL);
        char *at = json ? strstr(json, "\"lines\": [") : NULL;
        if (at) {
            char *close = strchr(at, ']');
            memmove(at + 10, close, strlen(close) + 1);   /* "lines": [] */
            spit(path, json);
        }
        free(json);
        memset(&q, 0, sizeof q);
        CHECK(!st_project_load(&q, dir, err, sizeof err) && strstr(err, "Ask"), "a dialogue without lines is refused: %s", err);
        st_project_free(&q);
    }
    p.menus.title_menu = false;
    p.look.font = ST_FONT_MONO;
    p.look.box = ST_BOX_PLAIN;
    p.look.top = false;
    p.menus.lives = 0;

    /* the game: talking, choosing, the event waiting for the answer */
    char cart[700], notes[300];
    snprintf(cart, sizeof cart, "%s/talkcart", tmp);
    CHECK(st_project_export(&p, NULL, cart, true, notes, sizeof notes, err, sizeof err), "export: %s", err);
    char *ev = st_events_lua(&p, ST_OWN_OBJECT, 1);
    CHECK(ev && strstr(ev, "when = \"talk\"") && strstr(ev, "game.dialogue(\"Ask\")"), "events: talk, Show dialogue");
    free(ev);
    char *log = run_game_log(cart, 160, "A@30-31,A@40-41,A@50-51,A@60-61,A@80-81,A@90-91,A@100-101");
    CHECK(log && strstr(log, "studio: talk to sage") && strstr(log, "studio: dialogue Ask"), "A next to the sage: its dialogue");
    CHECK(log && strstr(log, "studio: chose Yes") && strstr(log, "studio: dialogue Thanks"), "choosing Yes goes on to Thanks");
    CHECK(log && strstr(log, "studio: answer 1"), "the event waited, and the choice set the variable");
    int mp, px_, y, sc;
    CHECK(player_at(log, 150, &mp, &px_, &y, &sc) && y == 191, "talking did not make the player jump (y %d)", y);
    CHECK(clean_log(log), "no errors");
    free(log);
    log = run_game_log(cart, 160, "A@30-31,A@40-41,A@50-51,A@60-61,DOWN@70-71,A@80-81");
    CHECK(log && strstr(log, "studio: chose No") && strstr(log, "studio: answer 2") && !strstr(log, "dialogue Thanks"), "Down, A: No ends the talk, answer 2");
    free(log);
    /* the pause menu, lives and Game over, the title's menu, game.say */
    p.menus.lives = 2;
    st_project_export(&p, NULL, cart, true, notes, sizeof notes, err, sizeof err);
    log = run_game_log(cart, 90, "START@20-21,DOWN@40-41,A@50-51");
    CHECK(log && strstr(log, "studio: menu PAUSED") && strstr(log, "studio: menu Restart this map"), "START: the pause menu; Restart this map");
    free(log);
    log = run_game_log(cart, 600, "RIGHT@1-500,A@560-561");
    CHECK(log && strstr(log, "studio: game over") && strstr(log, "studio: menu GAME OVER") && strstr(log, "studio: menu Try again"),
          "two lives lost on the spikes: Game over, Try again");
    free(log);
    p.title.on = true;
    p.menus.title_menu = true;
    int e = st_project_add_event(&p, ST_OWN_GAME, 0, ST_TRIG_START);
    int k = st_event_add_action(&p.ev[e], ST_ACT_LUA);
    snprintf(p.ev[e].act[k].text, ST_TEXT_MAX, "game.say('Welcome to town!', 'Guide') game.log('said')");
    st_project_export(&p, NULL, cart, true, notes, sizeof notes, err, sizeof err);
    log = run_game_log(cart, 220, "DOWN@20-21,A@30-31,A@40-41,A@50-51,A@80-81,A@120-121,A@130-131");
    const char *help = log ? strstr(log, "studio: menu How to play") : NULL, *start = log ? strstr(log, "studio: menu Start") : NULL;
    CHECK(help && strstr(help, "studio: dialogue Thanks") && start && start > help, "the title menu: How to play shows its dialogue, then Start");
    const char *say = start ? strstr(start, "studio: dialogue (say)") : NULL, *said = say ? strstr(say, "studio: said") : NULL;
    CHECK(say && said, "game.say waits in an event until the box is closed");
    CHECK(clean_log(log), "no errors");
    free(log);
    p.title.on = false;
    p.menus.title_menu = false;
    st_project_delete_event(&p, e);

    /* saved games and the project's own title menu: two slots, a new game picks one, the pause menu saves,
     * Continue carries on where it was saved, a Run Lua option is kept into the game */
    {
        p.title.on = true;
        p.menus.title_menu = true;
        p.menus.saves = 2;
        p.menus.nitems = 0;
        snprintf(p.menus.item[st_menus_add_item(&p.menus, ST_ITEM_NEW)].text, ST_TEXT_MAX, "New game");
        st_menus_add_item(&p.menus, ST_ITEM_CONTINUE);
        st_menus_add_item(&p.menus, ST_ITEM_LOAD);
        int oi = st_menus_add_item(&p.menus, ST_ITEM_LUA);
        snprintf(p.menus.item[oi].text, ST_TEXT_MAX, "Hard {hard}");
        snprintf(p.menus.item[oi].lua, ST_TEXT_MAX, "game.set_var('hard', 1 - game.var('hard'))");
        st_menus_add_item(&p.menus, ST_ITEM_QUIT);
        st_project_add_var(&p, "hard", 0);
        int ge = st_project_add_event(&p, ST_OWN_GAME, 0, ST_TRIG_START);
        int ga = st_event_add_action(&p.ev[ge], ST_ACT_LUA);
        snprintf(p.ev[ge].act[ga].text, ST_TEXT_MAX, "game.log('hard ' .. game.var('hard'))");
        CHECK(st_project_export(&p, NULL, cart, true, notes, sizeof notes, err, sizeof err), "export with saves: %s", err);
        char saves[700], cmd[6000], out[800];
        snprintf(saves, sizeof saves, "%s/saves", tmp);
        mkdir(saves, 0755);
        snprintf(out, sizeof out, "%s/run.log", tmp);
#define RUN_SAVED(frames, press) (snprintf(cmd, sizeof cmd, "'%s' --headless --frames %d --seed 1 --save-dir '%s' --press '%s' '%s' > '%s' 2>&1", \
                                           KB_RUN, frames, saves, press, cart, out), (void)!system(cmd), slurp(out, NULL))
        log = RUN_SAVED(200, "A@20-21,A@40-41,RIGHT@50-110,START@130-131,DOWN@140-141,DOWN@150-151,A@160-161");
        CHECK(log && strstr(log, "studio: menu New game") && strstr(log, "studio: menu NEW GAME") && strstr(log, "studio: menu Slot 1: empty"),
              "New game: two slots to choose from, slot 1");
        CHECK(log && !strstr(log, "studio: menu Continue"), "no Continue before a save");
        CHECK(log && strstr(log, "studio: menu Save the game") && strstr(log, "studio: saved slot 1"), "the pause menu saves it");
        int sx = 0, sy = 0, smp, ssc;
        CHECK(player_at(log, 120, &smp, &sx, &sy, &ssc) && sx > 90, "walked right first (%d)", sx);
        CHECK(clean_log(log), "no errors");
        free(log);
        log = RUN_SAVED(120, "DOWN@20-21,A@30-31");
        int lx = 0, ly = 0;
        CHECK(log && strstr(log, "studio: menu Continue") && strstr(log, "studio: loaded slot 1"), "Continue: the saved game");
        CHECK(player_at(log, 90, &smp, &lx, &ly, &ssc) && abs(lx - sx) <= 12, "where it was saved (%d, saved near %d)", lx, sx);
        free(log);
        log = RUN_SAVED(160, "DOWN@20-21,DOWN@30-31,DOWN@40-41,A@50-51,A@80-81,DOWN@100-101,A@110-111");
        CHECK(log && strstr(log, "studio: menu Hard 0") && strstr(log, "studio: menu Slot 2: empty") && strstr(log, "studio: hard 1"),
              "an option (Run Lua) changed a variable the new game keeps; slot 2");
        CHECK(clean_log(log), "no errors");
        free(log);
        log = RUN_SAVED(200, "DOWN@20-21,DOWN@30-31,A@40-41,A@60-61");
        CHECK(log && strstr(log, "studio: menu Load") && strstr(log, "studio: menu LOAD") && strstr(log, "studio: loaded slot 1"),
              "Load: a list of the saved games");
        free(log);
        log = RUN_SAVED(200, "UP@20-21,A@40-41");
        CHECK(log && strstr(log, "studio: menu Quit") && !player_at(log, 150, &smp, &lx, &ly, &ssc), "Quit leaves the game");
        free(log);
#undef RUN_SAVED
        oi = st_menus_add_item(&p.menus, ST_ITEM_LUA);
        snprintf(p.menus.item[oi].lua, ST_TEXT_MAX, "game.set_var(");
        CHECK(!st_project_export(&p, NULL, cart, true, notes, sizeof notes, err, sizeof err) && strstr(err, "title menu"), "a broken Run Lua item stops the export: %s", err);
        st_menus_delete_item(&p.menus, oi);
        char gl[800];
        snprintf(gl, sizeof gl, "%s/game.lua", cart);
        st_project_export(&p, NULL, cart, true, notes, sizeof notes, err, sizeof err);
        char *glua = slurp(gl, NULL);
        CHECK(glua && strstr(glua, "show_name = false"), "a map's name is not shown unless it is asked for");
        free(glua);
        p.title.on = false;
        p.menus.title_menu = false;
        p.menus.saves = 0;
        st_project_delete_event(&p, ge);
    }

    /* the Studio's previews draw what the game draws: every font and box, a portrait, a name, choices */
    {
        st_project v;
        st_project_init(&v, "Look");
        int fs = st_project_add_sprite(&v, "face", 12, 20);
        uint8_t *fp = st_sprite_frame(&v.spr[fs], 0);
        for (int i = 0; i < 240; i++) fp[i] = (uint8_t)(i % 7 < 5 ? i % 5 : ST_CLEAR);
        int bxs = st_project_add_sprite(&v, "frame", 10, 8);   /* a box picture: uneven pieces, see-through middle dots */
        uint8_t *bp = st_sprite_frame(&v.spr[bxs], 0);
        for (int i = 0; i < 80; i++) bp[i] = (uint8_t)((i % 10 == 0 || i % 10 == 9 || i < 10 || i >= 70) ? 4 : (i % 3 ? 1 : ST_CLEAR));
        v.look.box_sprite = bxs;
        int tts = st_project_add_tileset(&v, "t", 16);
        memset(st_tile(&v.ts[tts], 0), 2, 256);
        int vm = st_project_add_map(&v, "Here", 15, 15, tts);
        for (int x = 0; x < 15; x += 2) st_map_paint(&v.map[vm], &v.ts[tts], 1, x, 1, 1);
        v.map[vm].bg = 1;
        int d = st_project_add_dialogue(&v, "Q");
        st_dialogue *dl = &v.dlg[d];
        snprintf(dl->line[0].who, ST_NAME_MAX, "Mira");
        dl->line[0].portrait = fs;
        snprintf(dl->line[0].text, ST_DLG_TEXT, "Which way to the lighthouse? It must be somewhere past the old mill, I think.");
        st_dialogue_add_choice(dl);
        st_dialogue_add_choice(dl);
        st_dialogue_add_choice(dl);
        int ge = st_project_add_event(&v, ST_OWN_GAME, 0, ST_TRIG_START);
        int ga = st_event_add_action(&v.ev[ge], ST_ACT_DIALOGUE);
        snprintf(v.ev[ge].act[ga].ref, ST_NAME_MAX, "Q");
        v.look.top = true;
        v.look.speed = 0;
        v.look.bg = 0;
        v.look.border = 3;
        v.look.ink = 4;
        v.look.accent = 2;
        int same = 0, tried = 0, worst = 0;
        static uint8_t pix[240 * 240];
        for (int f = 0; f < ST_FONT_COUNT; f++)
            for (int b = 0; b < ST_BOX_COUNT; b++) {
                v.look.font = f;
                v.look.box = b;
                char pdir[700];
                snprintf(pdir, sizeof pdir, "%s/lookcart", tmp);
                if (!st_project_export(&v, NULL, pdir, true, notes, sizeof notes, err, sizeof err)) continue;
                st_play *pl = st_play_open(pdir, NULL, err, sizeof err);
                if (!pl) continue;
                st_play_step(pl, 0);
                st_play_step(pl, 0);
                draw_into(pix);
                st_talk_backdrop(&v);
                st_talk_dialogue(&v, &v.dlg[0], 0, v.dlg[0].line[0].text, 0);
                kb_draw_state_pop();
                int bad = differ(pl->argb, pix, &v.pal[0], 0, 130), inked = 0;
                for (int i = 0; i < 240 * 130; i++) inked += pix[i] == v.look.ink;
                if (inked < 300) { printf("  (font %s, box %s: only %d pixels of words)\n", st_font_ids[f], st_box_ids[b], inked); bad++; }
                if (getenv("KB_STUDIO_SHOT") && f == ST_FONT_SANS && b == ST_BOX_PICTURE) {
                    char shot[800];
                    snprintf(shot, sizeof shot, "%s.dialogue.png", getenv("KB_STUDIO_SHOT"));
                    kb_png_write(shot, pl->argb, 240, 240);
                }
                if (bad == 0) same++;
                if (bad > worst) worst = bad;
                tried++;
                if (bad) printf("  (font %s, box %s: %d pixels differ)\n", st_font_ids[f], st_box_ids[b], bad);
                st_play_close(pl);
            }
        CHECK(tried == ST_FONT_COUNT * ST_BOX_COUNT && same == tried, "the dialogue preview matches the game in all %d fonts and box styles (%d of %d)",
              ST_FONT_COUNT * ST_BOX_COUNT, same, tried);
        /* the pause menu, at the bottom-left box style and the Tiny font */
        st_project_delete_event(&v, ge);
        v.look.font = ST_FONT_TINY;
        v.look.box = ST_BOX_DOUBLE;
        char pdir[700];
        snprintf(pdir, sizeof pdir, "%s/lookcart", tmp);
        st_project_export(&v, NULL, pdir, true, notes, sizeof notes, err, sizeof err);
        st_play *pl = st_play_open(pdir, NULL, err, sizeof err);
        if (pl) {
            st_play_step(pl, 0);
            st_play_step(pl, KB_BTN_MASK(KB_BTN_START));
            draw_into(pix);
            st_talk_backdrop(&v);
            const char *items[4] = { "Continue", "Restart this map", "Settings", "Start again" };
            st_talk_menu(&v, "PAUSED", items, 4, 0, false);
            kb_draw_state_pop();
            int bad = differ(pl->argb, pix, &v.pal[0], 60, 180);
            CHECK(bad == 0, "the pause menu preview matches the game (%d pixels differ)", bad);
            char fontpng[800];
            snprintf(fontpng, sizeof fontpng, "%s/fonts/tiny.png", pdir);
            CHECK(exists(fontpng), "the cartridge has the font's picture");
            st_play_close(pl);
        }
        st_project_free(&v);
    }
    st_project_free(&p);
}

static void test_ui_talk(void) {
    char projects[700];
    snprintf(projects, sizeof projects, "%s/projects7", tmp);
    app = st_app_create(fonts, 1.0f, projects);
    if (!app) return;
    clock_s = 200;
    frame();
    CHECK(st_app_new_project(app, "Chatty"), "project");
    frame();
    st_project_add_sprite(&app->proj, "face", 16, 16);
    memset(st_sprite_frame(&app->proj.spr[0], 0), 3, 256);
    CHECK(app->proj.menus.pause && !app->proj.menus.title_menu, "a new project pauses with START");
    CHECK(click("1  Game##tab") && click("Dialogue (0)") && app->view == ST_VIEW_DIALOGUE, "Game → Dialogue");
    CHECK(st_ui_find(app->ui, "Help box", NULL), "with its help");
    CHECK(click("New dialogue name"), "the name box");
    clear_field();
    type("Greeting");
    key(MU_KEY_RETURN);
    CHECK(click("+ Dialogue") && app->proj.ndlg == 1 && !strcmp(app->proj.dlg[0].name, "Greeting") && app->sel_dlg == 0, "+ Dialogue: %s",
          app->proj.ndlg ? app->proj.dlg[0].name : "-");
    CHECK(st_ui_find(app->ui, "Dialogue preview", NULL), "a preview of the box");
    CHECK(click("dlg0_who0"), "who speaks");
    type("Old Owl");
    CHECK(!strcmp(app->proj.dlg[0].line[0].who, "Old Owl"), "typed: %s", app->proj.dlg[0].line[0].who);
    CHECK(click("dlg0_text0"), "the words");
    clear_field();
    type("Hoo! Lost, are we?");
    CHECK(!strcmp(app->proj.dlg[0].line[0].text, "Hoo! Lost, are we?"), "typed: %s", app->proj.dlg[0].line[0].text);
    CHECK(click("(no portrait)##dlgface0") && click("face##dfi0") && app->proj.dlg[0].line[0].portrait == 0, "a portrait");
    CHECK(click("+ Line") && app->proj.dlg[0].nlines == 2 && !strcmp(app->proj.dlg[0].line[1].who, "Old Owl") && app->dlg_line == 1,
          "+ Line: the owl goes on, and the preview shows it");
    CHECK(click("+ Choice") && click("+ Choice") && app->proj.dlg[0].nchoices == 2, "two choices");
    CHECK(click("Undo") && app->proj.dlg[0].nchoices == 1 && click("Redo") && app->proj.dlg[0].nchoices == 2, "undo and redo");
    CHECK(click("(the talk ends)##dlgnext0") && click("Greeting##dni0") && !strcmp(app->proj.dlg[0].choice[0].next, "Greeting"), "a choice goes on to a dialogue");
    st_project_add_var(&app->proj, "trust", 0);
    frame();
    CHECK(click("(nothing)##dlgvar1") && click("trust##dvi0") && !strcmp(app->proj.dlg[0].choice[1].var, "trust"), "and one sets a variable");
    CHECK(click("dlg0_value1"), "its value");
    clear_field();
    type("5");
    key(MU_KEY_RETURN);
    CHECK(app->proj.dlg[0].choice[1].value == 5, "to 5 (%d)", app->proj.dlg[0].choice[1].value);
    CHECK(click("2##dlgpick1") && app->dlg_sel == 1, "the preview with the second choice");
    CHECK(click("Dialogue name"), "renaming");
    clear_field();
    type("Owl talk");
    key(MU_KEY_RETURN);
    CHECK(!strcmp(app->proj.dlg[0].name, "Owl talk") && !strcmp(app->proj.dlg[0].choice[0].next, "Owl talk"), "renamed, and its choice followed");
    /* an object's event: talk → Show dialogue */
    int sage = st_project_add_objtype(&app->proj, "owl", ST_BEH_NONE);
    st_app_events(app, ST_OWN_OBJECT, sage);
    frame();
    CHECK(click("+ Event") && click("When the player talks to it##newtrig5") && app->proj.nev == 1 && app->proj.ev[0].trigger == ST_TRIG_TALK,
          "an event for the owl: When the player talks to it");
    CHECK(click("+ Action##evadd0") && click("Show dialogue##addk19") && app->proj.ev[0].act[0].kind == ST_ACT_DIALOGUE, "Show dialogue");
    CHECK(click("(choose a dialogue)##ev0_a0_ref") && click("Owl talk##refi0") && !strcmp(app->proj.ev[0].act[0].ref, "Owl talk"), "which one");
    /* Menus & text */
    CHECK(click("1  Game##tab") && click("Menus & text") && app->view == ST_VIEW_MENUS, "Game → Menus & text");
    CHECK(click("Bold##font") && app->proj.look.font == ST_FONT_BOLD, "a font");
    CHECK(click("No box##box") && app->proj.look.box == ST_BOX_NONE, "no box");
    CHECK(click("Picture##box") && click("(choose a sprite)##boxspr") && click("face##bsi0") && app->proj.look.box_sprite == 0,
          "a box made from a sprite");
    CHECK(click("Double##box") && app->proj.look.box == ST_BOX_DOUBLE, "a box");
    CHECK(click("Box chosen 1") && app->proj.look.accent == 1, "the chosen item's colour");
    CHECK(click("Top##where") && app->proj.look.top, "dialogue at the top");
    CHECK(click("Typing speed"), "typing speed");
    clear_field();
    type("0");
    key(MU_KEY_RETURN);
    CHECK(app->proj.look.speed == 0, "all at once");
    CHECK(click("Lives"), "lives");
    clear_field();
    type("3");
    key(MU_KEY_RETURN);
    CHECK(app->proj.menus.lives == 3, "three lives (%d)", app->proj.menus.lives);
    CHECK(click("Title menu: off") && app->proj.menus.title_menu, "the title menu");
    CHECK(click("+ Item") && app->proj.menus.nitems == 2 && app->proj.menus.item[1].kind == ST_ITEM_DIALOGUE, "+ Item: How to play");
    CHECK(click("(choose a dialogue)##titref1") && click("Owl talk##tri0") && !strcmp(app->proj.menus.item[1].ref, "Owl talk"), "showing a dialogue");
    CHECK(click("Save slots"), "save slots");
    clear_field();
    type("2");
    key(MU_KEY_RETURN);
    CHECK(app->proj.menus.saves == 2 && click("Save at each map: off") && app->proj.menus.autosave, "two slots, saved at each map");
    {   /* the page is taller than the window: scroll down */
        int sx_, sy_;
        if (at("Save slots", &sx_, &sy_)) { hover(sx_, sy_); for (int i = 0; i < 6; i++) { st_ui_scroll(app->ui, 120); frame(); } frames(2); }
    }
    CHECK(click("+ Item") && click("Show a dialogue##titkind2") && click("Continue the last game##tki1") && app->proj.menus.item[2].kind == ST_ITEM_CONTINUE,
          "an item that continues the saved game");
    CHECK(click("v##titdn2") && app->proj.menus.item[2].kind == ST_ITEM_CONTINUE && click("^##titup2") && app->proj.menus.item[1].kind == ST_ITEM_CONTINUE,
          "items move (Continue is second)");
    CHECK(click("titem1"), "its words");
    clear_field();
    type("Carry on");
    CHECK(!strcmp(app->proj.menus.item[1].text, "Carry on"), "typed: %s", app->proj.menus.item[1].text);
    for (int i = 0; i < 4; i++) {
        static const char *const T[4] = { "Dialogue##mp", "Pause##mp", "Game over##mp", "Title##mp" };
        CHECK(click(T[i]) && app->menu_preview == i && st_ui_find(app->ui, "Menus preview", NULL), "preview: %s", T[i]);
        if (getenv("KB_STUDIO_SHOT") && i == 1) {
            char shot[800];
            snprintf(shot, sizeof shot, "%s.menus.png", getenv("KB_STUDIO_SHOT"));
            kb_png_write(shot, app->canvas.px, app->canvas.w, app->canvas.h);
        }
    }
    CHECK(click("Pause menu: on") && !app->proj.menus.pause, "the pause menu off");
    if (getenv("KB_STUDIO_SHOT")) {
        click("Dialogue (1)");
        frames(2);
        char shot[800];
        snprintf(shot, sizeof shot, "%s.dlgpage.png", getenv("KB_STUDIO_SHOT"));
        kb_png_write(shot, app->canvas.px, app->canvas.w, app->canvas.h);
    }
    CHECK(st_app_save(app), "save");
    char dir[1100];
    snprintf(dir, sizeof dir, "%s", app->dir);
    st_project kept;
    CHECK(st_project_copy(&kept, &app->proj), "copy");
    st_app_close(app);
    CHECK(st_app_open(app, dir) && st_project_equal(&kept, &app->proj), "reopened: the same dialogue, look and menus");
    st_project_free(&kept);
    st_app_destroy(app);
}

/* ------------------------------------------------------------------ Learn Lua */
static bool log_has(const st_play *pl, const char *text) {
    for (int i = 0; i < pl->nlog; i++) if (strstr(pl->log[i], text)) return true;
    return false;
}
static int count_objects(st_play *pl, const char *name) {
    static char out[8192];
    st_play_ask(pl, "objects", out, sizeof out);
    int n = 0;
    char key[64];
    snprintf(key, sizeof key, "\t%s\t", name);
    for (const char *c = out; (c = strstr(c, key)); c++) {   /* that object's line ends "yes" while it is there */
        const char *end = strchr(c, '\n'), *yes = strstr(c, "\tyes");
        if (yes && (!end || yes < end)) n++;
    }
    return n;
}

static void test_learn(void) {
    const st_lesson *ls;
    int n = st_learn_lessons(&ls);
    CHECK(n == 20, "twenty lessons (%d)", n);
    int complete = 0, valid = 0, game = 0;
    for (int i = 0; i < n; i++) {
        const st_lesson *l = &ls[i];
        bool ok = l->title[0] && l->part[0] && strlen(l->words) > 100 && l->what_for[0] && l->keys[0] && l->ntries >= 2 && strlen(l->code) > 40;
        if (l->kind == ST_LESSON_GAME) { ok = ok && l->thing[0] && l->nplace > 0; game++; }
        if (!ok) printf("  (lesson %d is missing something)\n", i + 1);
        complete += ok;
        char err[300];
        int line = 0;
        if (st_lua_check(l->code, strlen(l->code), l->title, err, sizeof err, &line)) valid++;
        else printf("  (lesson %d: %s)\n", i + 1, err);
    }
    CHECK(complete == n && valid == n && game == 6, "each has its words, what it is for, buttons, things to try and valid Lua (%d, %d; %d for games)",
          complete, valid, game);
    const st_cheat *cs;
    int nc = st_learn_cheats(&cs), with_meaning = 0;
    for (int i = 0; i < nc; i++) with_meaning += cs[i].code[0] && cs[i].meaning[0] && cs[i].section[0];
    CHECK(nc >= 90 && with_meaning == nc, "the cheat sheet: %d lines, each with its meaning", nc);
    CHECK(strstr(st_learn_hint("example:3: 'end' expected (to close 'function' at line 1) near <eof>"), "needs its own end") &&
          strstr(st_learn_hint("main.lua:5: attempt to index a nil value (global 'coin')"), "does not exist") && st_learn_hint("")[0] == 0,
          "Lua's errors explained in plain words");
    char *md = st_learn_markdown();
    CHECK(md && strstr(md, "### 20. Catch the stars 4: a whole game") && strstr(md, "| `kb.rndi(1, 6)` |") && strstr(md, "## Cheat sheet"),
          "the written guide has every lesson and the cheat sheet");
    free(md);

    /* every example runs (buttons held and pressed), nothing stops it, and something is drawn */
    st_palette pal;
    const kb_palette *t = kb_theme_get(0);
    for (int k = 0; k < 5; k++) pal.c[k] = ((uint32_t)t->colors[k].r << 16) | ((uint32_t)t->colors[k].g << 8) | t->colors[k].b;
    char dir[700], err[300];
    int ran = 0, drew = 0;
    for (int i = 0; i < n; i++) {
        snprintf(dir, sizeof dir, "%s/learn%d", tmp, i);
        st_play *pl = st_learn_cartridge(&ls[i], ls[i].code, &pal, dir, err, sizeof err) ? st_play_open(dir, NULL, err, sizeof err) : NULL;
        if (!pl) { printf("  (lesson %d: %s)\n", i + 1, err); continue; }
        for (int f = 0; f < 150; f++) {
            unsigned b = KB_BTN_MASK(KB_BTN_RIGHT);
            if (f % 20 == 5) b |= KB_BTN_MASK(KB_BTN_A);
            if (f % 30 == 15) b |= KB_BTN_MASK(KB_BTN_B) | KB_BTN_MASK(KB_BTN_UP);
            st_play_step(pl, b);
        }
        if (ls[i].kind == ST_LESSON_GAME) st_play_read_log(pl);
        bool bad = st_play_failed(pl);
        for (int k = 0; k < pl->nlog; k++) if (strstr(pl->log[k], "attempt") || strstr(pl->log[k], ".lua:")) bad = true;
        if (bad) printf("  (lesson %d: %s %s)\n", i + 1, st_play_error(pl), pl->nlog ? pl->log[pl->nlog - 1] : "");
        ran += !bad;
        bool varied = false;
        for (int k = 1; k < ST_PLAY_W * ST_PLAY_H; k++) if (pl->argb[k] != pl->argb[0]) { varied = true; break; }
        drew += varied;
        st_play_close(pl);
    }
    CHECK(ran == n && drew == n, "all %d examples run without a problem (%d) and draw something (%d)", n, ran, drew);

    /* what the game lessons' scripts do, checked in their little games */
    for (int i = 0; i < n; i++) {
        const st_lesson *l = &ls[i];
        if (l->kind != ST_LESSON_GAME) continue;
        snprintf(dir, sizeof dir, "%s/learng%d", tmp, i);
        st_play *pl = st_learn_cartridge(l, l->code, &pal, dir, err, sizeof err) ? st_play_open(dir, NULL, err, sizeof err) : NULL;
        if (!pl) continue;
        if (!strcmp(l->thing, "coin")) {
            for (int f = 0; f < 240; f++) st_play_step(pl, KB_BTN_MASK(KB_BTN_RIGHT));
            CHECK(count_objects(pl, "coin") < 3, "the coin lesson: walking into a coin takes it (%d left)", count_objects(pl, "coin"));
        } else if (!strcmp(l->thing, "cannon")) {
            for (int f = 0; f < 200; f++) st_play_step(pl, 0);
            CHECK(count_objects(pl, "ball") >= 1, "the cannon lesson: it fires balls (%d)", count_objects(pl, "ball"));
        } else if (!strcmp(l->thing, "cat")) {
            for (int f = 0; f < 25; f++) st_play_step(pl, KB_BTN_MASK(KB_BTN_UP));      /* beside the cat */
            for (int f = 0; f < 60; f++) st_play_step(pl, KB_BTN_MASK(KB_BTN_RIGHT));
            st_play_step(pl, 0);
            st_play_step(pl, KB_BTN_MASK(KB_BTN_A));
            st_play_step(pl, 0);
            st_play_read_log(pl);
            CHECK(log_has(pl, "talk to cat") && log_has(pl, "dialogue (say)"), "the talking lesson: A next to the cat, and it speaks");
        } else if (!strcmp(l->thing, "bee")) {
            static char before[8192], after[8192];
            st_play_step(pl, 0);
            st_play_ask(pl, "objects", before, sizeof before);
            for (int f = 0; f < 120; f++) st_play_step(pl, 0);
            st_play_ask(pl, "objects", after, sizeof after);
            CHECK(strcmp(before, after), "the bee lesson: the bee moves towards the player");
        }
        st_play_close(pl);
    }
}

static void test_ui_learn(void) {
    char projects[700];
    snprintf(projects, sizeof projects, "%s/projects8", tmp);
    app = st_app_create(fonts, 1.0f, projects);
    if (!app) return;
    app->clip_set = clip_store;
    app->clip_get = clip_load;
    clock_s = 300;
    frame();
    CHECK(st_app_new_project(app, "Learner"), "project");
    frame();
    CHECK(click("6  Scripts##tab") && click("Lessons##learn") && app->view == ST_VIEW_LEARN, "Scripts → Learn Lua → Lessons");
    frames(4);
    CHECK(app->learn_play && app->learn_running == 1 && st_ui_find(app->ui, "Example screen", NULL), "the first example runs beside it");
    CHECK(st_ui_find(app->ui, "Help box", NULL), "with a help box");
    CHECK(click("3. Moving with the buttons##lesson2") && app->lesson == 2, "lesson 3");
    frames(40);
    CHECK(app->learn_running == 3, "its example runs");
    CHECK(click("Example screen") && app->learn_focus, "clicking the screen gives it the keys");
    unsigned before = screen_sum(app->learn_play);
    app->play_keys = KB_BTN_MASK(KB_BTN_RIGHT);
    frames(30);
    app->play_keys = 0;
    CHECK(screen_sum(app->learn_play) != before, "Right moves the square");
    CHECK(click("Code editor") && !app->learn_focus, "the code editor");
    st_app_key(app, ST_KEY_SELECT_ALL); frame();
    type("function draw()\n  kb.cls(1)\n");
    frames(50);
    CHECK(app->learn_err[0] && strstr(app->learn_err, "end") && st_ui_find(app->ui, "Example problem", NULL), "a mistake: explained (%s)", app->learn_err);
    type("end\n");
    frames(50);
    CHECK(!app->learn_err[0] && app->learn_play, "fixed: it runs again by itself");
    CHECK(click("Reset code"), "Reset code");
    {
        const st_lesson *ls;
        st_learn_lessons(&ls);
        CHECK(!strcmp(app->learn_edits[2], ls[2].code), "Reset code: the lesson's own example again");
        frames(40);
        CHECK(click("Copy the code") && !strncmp(clip_buf, "local x = 110", 13), "Copy the code: %.20s", clip_buf);
    }
    CHECK(click("Next >##lesson") && app->lesson == 3, "Next");
    CHECK(click("11. An object's own script##lesson10") && app->lesson == 10, "a lesson for objects in games");
    frames(40);
    CHECK(app->learn_play && app->learn_running == 11, "its little game runs");
    if (getenv("KB_STUDIO_SHOT")) {
        char shot[800];
        snprintf(shot, sizeof shot, "%s.lesson.png", getenv("KB_STUDIO_SHOT"));
        kb_png_write(shot, app->canvas.px, app->canvas.w, app->canvas.h);
    }
    CHECK(click("Use in my game") && st_project_find_script(&app->proj, "ghost") >= 0, "Use in my game: a script called ghost");
    /* the cheat sheet, from the bottom bar */
    CHECK(click("Lua cheat sheet") && app->cheat_open && st_ui_find(app->ui, "Cheat sheet window", NULL), "the cheat sheet opens from anywhere");
    CHECK(click("Cheat find"), "its search box");
    type("random");
    frames(2);
    const st_cheat *cs;
    int nc = st_learn_cheats(&cs), rndi = -1, shown = 0;
    for (int i = 0; i < nc; i++) {
        char label[200];
        snprintf(label, sizeof label, "%s##cheat%d", cs[i].code, i);
        if (st_ui_find(app->ui, label, NULL)) shown++;
        if (!strcmp(cs[i].code, "kb.rndi(1, 6)")) rndi = i;
    }
    CHECK(shown >= 2 && shown < 10, "finding \"random\" leaves a few lines (%d)", shown);
    char label[200];
    snprintf(label, sizeof label, "kb.rndi(1, 6)##cheat%d", rndi);
    CHECK(rndi >= 0 && click(label) && !strcmp(clip_buf, "kb.rndi(1, 6)"), "clicking a line copies it (%s)", clip_buf);
    if (getenv("KB_STUDIO_SHOT")) {
        char shot[800];
        snprintf(shot, sizeof shot, "%s.learn.png", getenv("KB_STUDIO_SHOT"));
        kb_png_write(shot, app->canvas.px, app->canvas.w, app->canvas.h);
    }
    CHECK(click("Close##cheat") && !app->cheat_open, "closed");
    CHECK(click("Play") && app->play && !app->learn_play, "Play stops the example (one game at a time)");
    click("Stop##play");
    st_app_destroy(app);
}

/* ------------------------------------------------------------------ templates */
typedef struct { int map, x, y, score, deaths; } play_state;
/* the running game's map, player (-1 with none) and score (the runtime's "state" answer); false on the title screen */
static bool get_state(st_play *pl, play_state *st) {
    static char out[4096];
    memset(st, 0, sizeof *st);
    st_play_ask(pl, "state", out, sizeof out);
    const char *m = strstr(out, "map\t"), *pp = strstr(out, "player\t"), *sc = strstr(out, "score\t"), *de = strstr(out, "deaths\t");
    if (!m) return false;
    const char *tab = strchr(m + 4, '\t');
    st->map = tab ? atoi(tab + 1) : 0;
    st->x = st->y = -1;
    if (pp) sscanf(pp + 7, "%d\t%d", &st->x, &st->y);
    if (sc) st->score = atoi(sc + 6);
    if (de) st->deaths = atoi(de + 7);
    return true;
}
static int find_obj(const st_project *p, const char *name) {
    for (int i = 0; i < p->nobj; i++) if (!strcmp(p->obj[i].name, name)) return i;
    return -1;
}
static void hold(st_play *pl, unsigned buttons, int n) {
    for (int i = 0; i < n; i++) { st_play_step(pl, buttons); st_play_read_log(pl); }
}
/* where the first living object of that type is (its x, y); false if there is none */
static bool obj_at(st_play *pl, const char *type, int *x, int *y) {
    static char out[8192];
    st_play_ask(pl, "objects", out, sizeof out);
    char key[64];
    snprintf(key, sizeof key, "\t%s\t", type);
    for (const char *c = out; (c = strstr(c, key)); c++) {
        char alive[8] = "";
        if (sscanf(c + strlen(key), "%d\t%d\t%7s", x, y, alive) == 3 && !strcmp(alive, "yes")) return true;
    }
    return false;
}
#define BTN(b) KB_BTN_MASK(KB_BTN_##b)

/* opens a template, checks it, exports it (debug) and starts it past its title screen */
static st_play *play_template(const char *folder, st_project *p) {
    char dir[700], cart[700], err[400], notes[2000];
    snprintf(dir, sizeof dir, "%s/studio/assets/templates/%s.kbproj", KB_SOURCE_DIR, folder);
    memset(p, 0, sizeof *p);
    if (!st_project_load(p, dir, err, sizeof err)) { CHECK(false, "the %s template opens: %s", folder, err); return NULL; }
    snprintf(cart, sizeof cart, "%s/tpl_%s", tmp, p->id + 7);
    bool ok = st_project_export(p, dir, cart, true, notes, sizeof notes, err, sizeof err);
    CHECK(ok, "the %s template exports: %s", folder, ok ? "" : err);
    st_play *pl = ok ? st_play_open(cart, NULL, err, sizeof err) : NULL;
    CHECK(pl != NULL, "the %s template starts: %s", folder, pl ? "" : err);
    if (!pl) return NULL;
    hold(pl, 0, 40);       /* (a title that fades in) */
    hold(pl, BTN(A), 2);   /* the title menu's first item: New game */
    hold(pl, 0, 20);
    return pl;
}

static void test_templates(void) {
    static const char *const folders[] = { "Platformer", "Top-down adventure", "Shoot-em-up", "Puzzle", "3D garden" };
    st_project p;
    play_state st;
    /* every template: complete (a title, a How to play, music, an icon) and plays a while with no error */
    for (int i = 0; i < 5; i++) {
        st_play *pl = play_template(folders[i], &p);
        if (!pl) { st_project_free(&p); continue; }
        bool icon = false;
        for (int k = 0; k < 256; k++) icon |= p.icon[k] != p.icon[0];
        CHECK(p.title.on && p.ending.on && p.menus.title_menu && p.nmap >= 1 && p.ntune >= 1 && st_project_find_dialogue(&p, "How to play") >= 0 &&
              icon && strlen(p.description) > 80, "%s: a title menu, an end screen, music, How to play, an icon and a description", folders[i]);
        hold(pl, BTN(RIGHT), 40);
        hold(pl, BTN(LEFT) | BTN(A), 40);
        CHECK(!st_play_failed(pl) && get_state(pl, &st) && st.map == 1 && !log_has(pl, "error"), "%s: plays with no error (%s)", folders[i],
              st_play_error(pl));
        st_play_close(pl);
        st_project_free(&p);
    }

    /* 3D garden: a 3D map with gems, a goal and a trigger whose event speaks; walking moves the player */
    {
        st_play *pg = play_template("3D garden", &p);
        if (pg) {
            const st_world *w = p.map[0].w3;
            int gems = 0, goals = 0, triggers = 0;
            for (int i = 0; w && i < w->nthing; i++) {
                gems += w->thing[i].role == ST_ROLE_PICKUP;
                goals += w->thing[i].role == ST_ROLE_GOAL;
                triggers += w->thing[i].role == ST_ROLE_TRIGGER;
            }
            CHECK(w && gems >= 5 && goals == 1 && triggers == 1 && p.nev >= 1 && p.ev[0].trigger == ST_TRIG_REACH, "3D garden: gems, a goal and a trigger with its event");
            float x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0;
            player3d(pg, &x0, &y0, &z0);
            hold(pg, BTN(UP), 40);
            player3d(pg, &x1, &y1, &z1);
            shot3d(pg, "garden");
            CHECK(x1 > x0 + 1 && z1 > z0 + 1, "3D garden: Up walks into the garden (%.1f, %.1f to %.1f, %.1f)", (double)x0, (double)z0, (double)x1, (double)z1);
            /* back against the wall the camera is at the player's neck: the player must not fill the screen */
            int fewest = 5;
            for (int turn = 0; turn < 8; turn++) {
                hold(pg, BTN(LEFT), 20);
                hold(pg, BTN(DOWN), 80);
                int kinds = 0;
                uint32_t seen_c[5];
                for (int y = 20; y < ST_PLAY_H; y++)
                    for (int x = 0; x < ST_PLAY_W; x++) {
                        uint32_t c = pg->argb[y * ST_PLAY_W + x];
                        int k = 0;
                        while (k < kinds && seen_c[k] != c) k++;
                        if (k == kinds && kinds < 5) seen_c[kinds++] = c;
                    }
                if (kinds < fewest) fewest = kinds;
            }
            CHECK(fewest >= 3, "3D garden: with its back to a wall the garden is still seen (%d colours)", fewest);
            st_play_close(pg);
        }
        st_project_free(&p);
    }

    /* Platformer: a platform three tiles up can be reached; spikes hurt; the flag goes to level 2 */
    st_play *pl = play_template("Platformer", &p);
    if (pl) {
        {   /* its own HUD: three full hearts, as the editor draws them */
            hold(pl, 0, 2);
            const uint32_t *hp = p.pal[p.map[0].pal].c;
            int full = 0;
            for (int y = 5; y < 11; y++)
                for (int x = 5; x < 5 + 3 * 9; x++) full += (pl->argb[y * ST_PLAY_W + x] & 0xFFFFFF) == (hp[4] & 0xFFFFFF);
            CHECK(p.hud.custom && full >= 3 * 10, "Platformer: its HUD shows three hearts (%d light pixels)", full);
        }
        char cmd[80];
        snprintf(cmd, sizeof cmd, "goto 1 %d %d", 12 * 16 + 8, 159);   /* the end of the first brick platform */
        st_play_ask(pl, cmd, NULL, 0);
        hold(pl, 0, 10);
        hold(pl, BTN(RIGHT) | BTN(A), 24);
        hold(pl, BTN(RIGHT), 30);
        CHECK(get_state(pl, &st) && st.y < 120 && st.y > 100, "Platformer: a jump reaches the platform above (feet at %d)", st.y);
        snprintf(cmd, sizeof cmd, "goto 1 %d %d", 34 * 16 + 8, 191);   /* the foot of the ladder */
        st_play_ask(pl, cmd, NULL, 0);
        hold(pl, 0, 5);
        hold(pl, BTN(UP), 90);
        hold(pl, BTN(UP) | BTN(RIGHT), 20);
        hold(pl, BTN(RIGHT), 20);
        CHECK(get_state(pl, &st) && st.y == 111 && st.x > 35 * 16, "Platformer: up the ladder onto the bricks (%d, %d)", st.x, st.y);
        snprintf(cmd, sizeof cmd, "goto 1 %d %d", 22 * 16 + 8, 191);   /* next to the spike pit */
        st_play_ask(pl, cmd, NULL, 0);
        hold(pl, 0, 5);
        int deaths = get_state(pl, &st) ? st.deaths : -1;
        hold(pl, BTN(RIGHT), 50);
        get_state(pl, &st);
        CHECK(st.deaths == deaths + 1, "Platformer: the spikes hurt (%d → %d)", deaths, st.deaths);
        snprintf(cmd, sizeof cmd, "goto 1 %d %d", 37 * 16 + 8, 191);
        st_play_ask(pl, cmd, NULL, 0);
        hold(pl, BTN(RIGHT), 60);
        CHECK(get_state(pl, &st) && st.map == 2, "Platformer: the flag goes to level 2 (map %d)", st.map);
        /* the plank that goes up carries to the coins; a star thrown with B defeats a slime; the moving plank and the checkpoint */
        int px = 0, py = 0;
        snprintf(cmd, sizeof cmd, "goto 1 %d %d", 29 * 16 + 8, 170);
        st_play_ask(pl, cmd, NULL, 0);
        int top = 999;
        for (int i = 0; i < 12; i++) { hold(pl, 0, 20); get_state(pl, &st); if (st.y < top) top = st.y; }
        CHECK(top < 110 && st.score >= 10, "Platformer: the plank goes up, to the coins (%d, %d points)", top, st.score);
        seen(pl, "tplup");
        snprintf(cmd, sizeof cmd, "goto 1 %d %d", 9 * 16 + 8, 191);
        st_play_ask(pl, cmd, NULL, 0);
        hold(pl, 0, 60);
        int slimes = count_objects(pl, "slime");
        for (int i = 0; i < 25 && count_objects(pl, "slime") == slimes; i++) { hold(pl, BTN(B), 1); hold(pl, 0, 40); if (i == 0) seen(pl, "tplstar"); }
        CHECK(count_objects(pl, "slime") == slimes - 1, "Platformer: a star defeats a slime");
        snprintf(cmd, sizeof cmd, "goto 2 %d %d", 17 * 16 + 11, 191);
        st_play_ask(pl, cmd, NULL, 0);
        hold(pl, 0, 50);
        CHECK(log_has(pl, "checkpoint 280"), "Platformer: the checkpoint");
        bool moved = false;
        for (int i = 0; i < 40; i++) { hold(pl, 0, 5); if (obj_at(pl, "plank", &px, &py) && py == 207 && px > 440) moved = true; }
        CHECK(moved, "Platformer: the plank over the pit moves (%d, %d)", px, py);
        seen(pl, "tpl2");
        st_play_close(pl);
    }
    st_project_free(&p);

    /* Top-down: the elder talks; the gate stays shut without the key and opens with it; the stairs go to the cave */
    pl = play_template("Top-down adventure", &p);
    if (pl) {
        {   /* the score and lives can be read over the trees: dark letters with a light edge */
            const uint32_t *hp = p.pal[p.map[0].pal].c;
            hold(pl, 0, 60);   /* (the map fades in) */
            int edge = 0;
            for (int y = 13; y < 22; y++)
                for (int x = 3; x < 45; x++) edge += (pl->argb[y * ST_PLAY_W + x] & 0xFFFFFF) == (hp[4] & 0xFFFFFF);
            CHECK(edge > 80, "Top-down: LIVES has a light edge, so it can be read over the trees (%d light pixels)", edge);
        }
        hold(pl, BTN(RIGHT), 68);
        hold(pl, 0, 4);
        hold(pl, BTN(A), 2);
        hold(pl, 0, 4);
        CHECK(log_has(pl, "talk to elder") && log_has(pl, "dialogue Elder"), "Top-down: A next to the elder starts the talk");
        for (int k = 0; k < 12; k++) { hold(pl, BTN(A), 2); hold(pl, 0, 30); }   /* through the talk (the first choice) */
        int lock = find_obj(&p, "lock");
        int gx = -1, gy = -1, kx = -1, ky = -1;
        const st_map *v = &p.map[0];
        for (int i = 0; i < v->ninst; i++) {
            if (v->inst[i].type == lock) { gx = v->inst[i].x; gy = v->inst[i].y; }
            if (v->inst[i].type == find_obj(&p, "key")) { kx = v->inst[i].x; ky = v->inst[i].y; }
        }
        char cmd[80];
        snprintf(cmd, sizeof cmd, "goto 1 %d %d", gx, gy - 16);   /* just above the lock */
        st_play_ask(pl, cmd, NULL, 0);
        hold(pl, BTN(DOWN), 20);
        hold(pl, 0, 4);
        CHECK(log_has(pl, "The gate is locked"), "Top-down: without the key the gate is locked");
        snprintf(cmd, sizeof cmd, "goto 1 %d %d", kx, ky);
        st_play_ask(pl, cmd, NULL, 0);
        hold(pl, 0, 6);
        static char out[4096];
        st_play_ask(pl, "state", out, sizeof out);
        CHECK(strstr(out, "var\tkey\t1") != NULL, "Top-down: picking up the key sets the variable key");
        CHECK(log_has(pl, "cutscene The gate starts"), "Top-down: and the camera glides to the gate (a cutscene)");
        hold(pl, BTN(START), 2);
        hold(pl, 0, 2);
        CHECK(log_has(pl, "cutscene The gate skipped"), "Top-down: START skips it");
        /* the same game state, just above the lock (a goto would start the game afresh, key and all) */
        char restore[200];
        snprintf(restore, sizeof restore, "restore mode\tmap\nmap\tVillage\t1\nplayer\t%d\t%d\nvar\tkey\t1", gx, gy - 16);
        st_play_ask(pl, restore, NULL, 0);
        hold(pl, BTN(DOWN), 60);
        CHECK(log_has(pl, "You found the key") && log_has(pl, "The gate opens"), "Top-down: the key opens the gate");
        hold(pl, BTN(RIGHT), 120);
        CHECK(get_state(pl, &st) && st.map == 2, "Top-down: through the gate, the stairs go down to the cave (map %d)", st.map);
        st_play_close(pl);
    }
    st_project_free(&p);

    /* Shoot-'em-up: holding A fires; lasers hit saucers and score */
    pl = play_template("Shoot-em-up", &p);
    if (pl) {
        hold(pl, BTN(A), 600);
        int hits = 0;
        for (int i = 0; i < pl->nlog; i++) hits += strstr(pl->log[i], "shmup: hit") != NULL;
        get_state(pl, &st);
        CHECK(hits >= 2 && st.score == hits * 10, "Shoot-'em-up: lasers hit saucers (%d hits, score %d)", hits, st.score);
        CHECK(!log_has(pl, "particles") && !log_has(pl, "error"), "Shoot-'em-up: each hit's explosion runs without an error");
        st_play_close(pl);
    }
    st_project_free(&p);

    /* Puzzle: the first puzzle solved in 12 moves (the moves counter shows it), then the second; B starts a puzzle again */
    pl = play_template("Puzzle", &p);
    if (pl) {
        static const char *const solution = "DRRRDLLLDRRR";
        for (const char *c = solution; *c; c++) {
            unsigned b = *c == 'D' ? BTN(DOWN) : *c == 'R' ? BTN(RIGHT) : *c == 'L' ? BTN(LEFT) : BTN(UP);
            hold(pl, b, 2);
            hold(pl, 0, 6);
        }
        CHECK(log_has(pl, "puzzle: solved Puzzle 1") && log_has(pl, "Solved in 12 moves"), "Puzzle: the first puzzle solved in 12 moves");
        hold(pl, 0, 120);
        CHECK(get_state(pl, &st) && st.map == 2, "Puzzle: then the second puzzle (map %d)", st.map);
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0, x2 = 0, y2 = 0;
        obj_at(pl, "pusher", &x0, &y0);
        hold(pl, BTN(RIGHT), 2);
        hold(pl, 0, 6);
        obj_at(pl, "pusher", &x1, &y1);
        hold(pl, BTN(B), 2);
        hold(pl, 0, 6);
        obj_at(pl, "pusher", &x2, &y2);
        get_state(pl, &st);
        CHECK(x1 == x0 + 16 && y1 == y0 && x2 == x0 && y2 == y0 && st.map == 2, "Puzzle: a step is one square, and B puts everything back (%d → %d → %d)",
              x0, x1, x2);
        st_play_close(pl);
    }
    st_project_free(&p);
}

/* the Start screen: a new project from a template is a copy with your name and its own ID */
static void test_ui_templates(void) {
    char projects[700];
    snprintf(projects, sizeof projects, "%s/projects9", tmp);
    app = st_app_create(fonts, 1.0f, projects);
    if (!app) return;
    clock_s = 400;
    frame();
    CHECK(st_ui_find(app->ui, "Empty##tpl", NULL) && st_ui_find(app->ui, "Platformer##tpl", NULL) && st_ui_find(app->ui, "Puzzle##tpl", NULL),
          "New project: Start from Empty or a template");
    CHECK(click("Shoot-'em-up##tpl") && app->new_template == 3, "choose Shoot-'em-up");
    if (getenv("KB_STUDIO_SHOT")) {
        frames(2);
        char shot[800];
        snprintf(shot, sizeof shot, "%s.start.png", getenv("KB_STUDIO_SHOT"));
        kb_png_write(shot, app->canvas.px, app->canvas.w, app->canvas.h);
    }
    snprintf(app->new_name, sizeof app->new_name, "Comet Run");
    frame();
    CHECK(click("Create") && app->has_project, "Create");
    CHECK(!strcmp(app->proj.name, "Comet Run") && !strcmp(app->proj.id, "studio.comet-run") && app->proj.nscript == 5 &&
          find_obj(&app->proj, "saucer") >= 0, "the project is the template with your name and its own ID");
    char path[1200];
    snprintf(path, sizeof path, "%s/Comet Run.kbproj/scripts/ship.lua", projects);
    CHECK(exists(path), "in its own folder, with the scripts");
    st_app_close(app);
    frame();
    CHECK(click("Empty##tpl") && app->new_template == 0, "back to Empty");
    snprintf(app->new_name, sizeof app->new_name, "Blank");
    frame();
    CHECK(click("Create") && app->has_project && app->proj.nmap == 0 && app->proj.nobj == 0, "Empty makes an empty project");
    st_app_destroy(app);
}

/* ------------------------------------------------------------------ the event reference and the tutorial */
static void test_evref(void) {
    int described = 0, lua_ok = 0, no_choose = 0;
    for (int t = 0; t < ST_TRIG_COUNT; t++) {
        const st_evdoc *d = st_evref_trigger(t);
        described += d && strlen(d->what) > 40 && d->example[0];
        char *lua = st_evref_trigger_lua(t);
        char err[300];
        int line = 0;
        char whole[2000];
        snprintf(whole, sizeof whole, "local E = {\n%s}\n", lua ? lua : "");
        lua_ok += lua && strstr(lua, st_trigger_ids[t]) && st_lua_check(whole, strlen(whole), "ref", err, sizeof err, &line);
        free(lua);
    }
    for (int k = 0; k < ST_ACT_COUNT; k++) {
        const st_evdoc *d = st_evref_action(k);
        described += d && strlen(d->what) > 20 && d->example[0];
        char *lua = st_evref_action_lua(k);
        char err[300], whole[2000];
        int line = 0;
        snprintf(whole, sizeof whole, "local function f(self)\n%s\nend\n", lua ? lua : "");
        lua_ok += lua && lua[0] && st_lua_check(whole, strlen(whole), "ref", err, sizeof err, &line);
        no_choose += lua && !strstr(lua, "choose") && !strstr(lua, "not in the project");
        if (!lua || !st_lua_check(whole, strlen(whole), "ref", err, sizeof err, &line)) printf("  (action %s: %s)\n", st_action_ids[k], lua ? err : "no Lua");
        free(lua);
    }
    CHECK(described == ST_TRIG_COUNT + ST_ACT_COUNT, "every trigger and action is described, with an example (%d of %d)", described,
          ST_TRIG_COUNT + ST_ACT_COUNT);
    CHECK(lua_ok == ST_TRIG_COUNT + ST_ACT_COUNT && no_choose == ST_ACT_COUNT,
          "the Lua for each, made by the events compiler, is valid and complete (%d, %d)", lua_ok, no_choose);
    char *a1 = st_evref_action_lua(ST_ACT_ADD_VAR);
    CHECK(a1 && !strcmp(a1, "game.add_var(\"coins\", 1)\n"), "Add to a variable is game.add_var(\"coins\", 1): %s", a1 ? a1 : "");
    free(a1);
    char *md = st_evref_markdown();
    int named = 0;
    for (int k = 0; md && k < ST_ACT_COUNT; k++) {
        char h[120];
        snprintf(h, sizeof h, "### %s\n", st_action_names[k]);
        named += strstr(md, h) != NULL;
    }
    CHECK(md && named == ST_ACT_COUNT && strstr(md, "### When the player talks to it") && strstr(md, "game.var(\"coins\") >= 3"),
          "the Markdown reference has every action (%d), every trigger and the condition", named);
    free(md);
    CHECK(!st_action_allowed(ST_OWN_GAME, ST_ACT_REMOVE) && st_action_allowed(ST_OWN_OBJECT, ST_ACT_REMOVE) &&
          st_action_allowed(ST_OWN_MAP, ST_ACT_WIN), "Remove this object is for objects only");
}

static void test_tutorial(void) {
    const st_tut_step *s;
    const st_tut_chapter *c;
    int n = st_tutorial_steps(&s), nc = st_tutorial_chapters(&c), mins = st_tutorial_minutes();
    CHECK(n >= 24 && nc == 7 && mins >= 50 && mins <= 75, "%d steps in %d chapters, about %d minutes (an hour)", n, nc, mins);
    static const char *const ids[] = { "read", "name", "tileset", "ground", "goal", "hero", "walk", "berry", "slime", "player", "berry_obj",
                                       "enemy_obj", "map", "paint", "place_player", "place_more", "place_goal", "play", "sound",
                                       "variable", "event", "map2", "title", "export" };
    int ok = 0, total = 0;
    for (int i = 0; i < n; i++) {
        bool known = false;
        for (size_t k = 0; k < sizeof ids / sizeof ids[0]; k++) known |= !strcmp(s[i].id, ids[k]);
        bool good = known && s[i].title[0] && strlen(s[i].words) > 80 && s[i].go[0] && s[i].minutes > 0 && s[i].chapter[0];
        if (!good) printf("  (step %d \"%s\" is missing something)\n", i + 1, s[i].title);
        ok += good;
    }
    for (int i = 0; i < nc; i++) total += c[i].count;
    CHECK(ok == n && total == n, "every step has a known check, a title, words, a page and a time");
    st_project p;
    st_project_init(&p, "My Game");
    CHECK(st_tutorial_next(&p, 0) == 1, "a new project: the first thing to do is its name (step %d)", st_tutorial_next(&p, 0) + 1);
    snprintf(p.name, sizeof p.name, "Berry Hop");
    CHECK(st_tutorial_next(&p, 0) == 3, "named: next, a tile set");
    CHECK(!st_tutorial_done(&p, "play", 0) && st_tutorial_done(&p, "play", ST_TUT_PLAYED) && !st_tutorial_done(&p, "nonsense", 0),
          "Play counts once played; an unknown check never passes");
    st_project_free(&p);
    char *md = st_tutorial_markdown();
    CHECK(md && strstr(md, "### Step 1: What you will make") && strstr(md, "## 7. Finishing touches") && strstr(md, "Where: World tab"),
          "the tutorial as Markdown");
    free(md);
}

/* is the tutorial pointing at something on screen? ("##key": a label ending in it) */
static bool pointed1(const char *point);
static bool pointed(const char *list) {   /* "A | B": all of them */
    char one[96];
    for (const char *c = list; *c; ) {
        const char *bar = strstr(c, " | ");
        size_t len = bar ? (size_t)(bar - c) : strlen(c);
        snprintf(one, sizeof one, "%.*s", (int)len, c);
        if (!pointed1(one)) return false;
        c += len + (bar ? 3 : 0);
    }
    return true;
}
static bool pointed1(const char *point) {
    if (!point[0]) return true;
    if (strncmp(point, "##", 2)) return st_ui_find(app->ui, point, NULL);
    size_t n = strlen(point);
    for (int i = 0; i < app->ui->nreg; i++) {
        size_t l = strlen(app->ui->reg[i].label);
        if (l >= n && !strcmp(app->ui->reg[i].label + l - n, point)) return true;
    }
    return false;
}
static void paint_sprite(int i) {
    st_sprite *sp = &app->proj.spr[i];
    for (int f = 0; f < sp->nframes; f++) {
        uint8_t *px = st_sprite_frame(sp, f);
        for (int y = 2; y < sp->h; y++) for (int x = 3; x < sp->w - 3; x++) px[y * sp->w + x] = (uint8_t)(1 + (x + y + f) % 4);
    }
}
static void put_obj(int map, int type, int cx, int cy) { st_map_add_instance(&app->proj.map[map], type, cx * 16 + 8, cy * 16 + 15); }

static void test_ui_tutorial(void) {
    char projects[700];
    snprintf(projects, sizeof projects, "%s/projects10", tmp);
    app = st_app_create(fonts, 1.0f, projects);
    if (!app) return;
    clock_s = 500;
    frame();
    CHECK(st_app_new_project(app, "My Game"), "project");
    frame();
    CHECK(click("Start the tutorial") && app->tut_open && st_ui_find(app->ui, "Tutorial window", NULL), "Start here → Start the tutorial");
    CHECK(click("Close##tut") && !app->tut_open, "Close");
    CHECK(click("Tutorial") && app->tut_open, "Tutorial at the bottom opens it again");
    const st_tut_step *s;
    int n = st_tutorial_steps(&s), shown = 0, pointing = 0, ticked = 0;
    for (int i = 0; i < n; i++) {
        app->tut_step = i;
        frames(2);
        if (strcmp(s[i].go, "guide") && st_ui_find(app->ui, "Show me##tut", NULL)) click("Show me##tut");
        frames(2);
        shown++;
        bool was = st_tutorial_step_done(&app->proj, i, app->tut_session);
        if (pointed(s[i].point)) pointing++;
        else printf("  (step %d: nothing called \"%s\" on screen)\n", i + 1, s[i].point);
        st_project *p = &app->proj;
        const char *id = s[i].id;
        /* do what the step says */
        if (!strcmp(id, "name")) { st_app_change(app); snprintf(p->name, sizeof p->name, "Berry Hop"); }
        else if (!strcmp(id, "tileset")) click("+ Tile set");
        else if (!strcmp(id, "ground")) {
            memset(st_tile(&p->ts[0], 0), 1, 256);
            click("Tile 0 collision: off##solid");
        } else if (!strcmp(id, "goal")) {
            click("+ Tile");
            frame();
            memset(st_tile(&app->proj.ts[0], 1), 3, 256);
            app->sel_tile = 1;
            frame();
            click("+ Flag");
            frame();
            click("goal##addflag");
        } else if (!strcmp(id, "hero") || !strcmp(id, "berry") || !strcmp(id, "slime")) {
            click("+ Sprite");
            paint_sprite(app->proj.nspr - 1);
        } else if (!strcmp(id, "walk")) {
            app->sel_spr = 0;
            frame();
            click("Duplicate");
            frame();
            click("+ Animation");
            paint_sprite(0);
        } else if (!strcmp(id, "player")) click("+ Object");
        else if (!strcmp(id, "berry_obj") || !strcmp(id, "enemy_obj")) {
            click("+ Object");
            app->proj.obj[app->proj.nobj - 1].sprite = id[0] == 'b' ? 1 : 2;
            snprintf(app->proj.obj[app->proj.nobj - 1].name, ST_NAME_MAX, "%s", id[0] == 'b' ? "berry" : "slime");
            frame();
            click(id[0] == 'b' ? "Collectible##beh" : "Enemy: patrol##beh");
        } else if (!strcmp(id, "map") || !strcmp(id, "map2")) {
            click("+ Map");
            st_map *m = &app->proj.map[app->proj.nmap - 1];
            if (!strcmp(id, "map2")) {
                for (int y = 12; y < 15; y++) for (int x = 0; x < m->w; x++) m->cells[1][y * m->w + x] = 1;
                put_obj(1, 0, 2, 11);
                m->cells[0][11 * m->w + 28] = 2;
            }
        } else if (!strcmp(id, "paint")) {
            st_map *m = &app->proj.map[0];
            for (int y = 12; y < 15; y++) for (int x = 0; x < m->w; x++) if (x != 12) m->cells[1][y * m->w + x] = 1;
        } else if (!strcmp(id, "place_player")) put_obj(0, 0, 2, 11);
        else if (!strcmp(id, "place_more")) { put_obj(0, 1, 6, 11); put_obj(0, 1, 8, 11); put_obj(0, 1, 16, 11); put_obj(0, 2, 20, 11); }
        else if (!strcmp(id, "place_goal")) app->proj.map[0].cells[0][11 * app->proj.map[0].w + 28] = 2;
        else if (!strcmp(id, "play")) { click("Play"); frames(3); st_app_play_stop(app); }
        else if (!strcmp(id, "sound")) { click("+ Sound effect"); snprintf(app->proj.sfx[0].name, ST_NAME_MAX, "collect"); }
        else if (!strcmp(id, "variable")) {
            click("+ Variable");
            snprintf(app->proj.var[0].name, ST_NAME_MAX, "berries");
            frame();
            click("On screen: no##varshow0");
        } else if (!strcmp(id, "event")) {
            int e = st_project_add_event(&app->proj, ST_OWN_OBJECT, 1, ST_TRIG_TOUCH);
            int k = e >= 0 ? st_event_add_action(&app->proj.ev[e], ST_ACT_ADD_VAR) : -1;
            if (k >= 0) snprintf(app->proj.ev[e].act[k].ref, ST_NAME_MAX, "berries");
        } else if (!strcmp(id, "title")) app->proj.title.sprite = 0;
        else if (!strcmp(id, "export")) click("Export##go");
        frames(2);
        bool now = st_tutorial_step_done(&app->proj, i, app->tut_session);
        if (strcmp(id, "read") && (was || !now)) printf("  (step %d \"%s\": done before %d, after %d)\n", i + 1, s[i].title, was, now);
        if (!strcmp(id, "read") || (!was && now)) ticked++;
        if (now && i + 1 < n) CHECK(st_ui_find(app->ui, "Tutorial: done", NULL) || !strcmp(id, "read"), "step %d says it is done", i + 1);
    }
    CHECK(shown == n && pointing == n, "every step's page opens and the button it points at is on it (%d of %d)", pointing, n);
    CHECK(ticked == n, "doing each step ticks it off, and not before (%d of %d)", ticked, n);
    CHECK(st_tutorial_next(&app->proj, app->tut_session) == n, "the whole tutorial done");
    if (getenv("KB_STUDIO_SHOT")) {
        app->tut_step = 3;
        app->tut_session = 0;
        frames(3);
        char shot[800];
        snprintf(shot, sizeof shot, "%s.tutorial.png", getenv("KB_STUDIO_SHOT"));
        kb_png_write(shot, app->canvas.px, app->canvas.w, app->canvas.h);
    }
    /* the game made in the tutorial plays: a berry counts, the flag goes to map 2 */
    char cart[1200], err[300];
    snprintf(cart, sizeof cart, "%s/tutorial_cart", tmp);
    char notes[1000];
    CHECK(st_project_export(&app->proj, app->dir, cart, true, notes, sizeof notes, err, sizeof err), "the tutorial's game exports: %s", err);
    st_play *pl = st_play_open(cart, NULL, err, sizeof err);
    if (pl) {
        hold(pl, 0, 20);
        hold(pl, BTN(A), 2);
        hold(pl, 0, 10);
        st_play_ask(pl, "goto 1 72 191", NULL, 0);   /* just left of the first berry */
        hold(pl, BTN(RIGHT), 30);
        static char out[4096];
        st_play_ask(pl, "state", out, sizeof out);
        CHECK(strstr(out, "var\tberries\t1") || strstr(out, "var\tberries\t2"), "touching a berry adds to berries (the event)");
        play_state st;
        st_play_ask(pl, "goto 1 424 191", NULL, 0);
        hold(pl, BTN(RIGHT), 50);
        CHECK(get_state(pl, &st) && st.map == 2, "the flag goes to map 2 (map %d)", st.map);
        st_play_close(pl);
    }
    /* the event reference window from the Events page */
    app->sel_obj = 1;
    st_app_events(app, ST_OWN_OBJECT, 1);
    frames(2);
    CHECK(click("Reference##events") && app->evref_open && st_ui_find(app->ui, "Event reference window", NULL), "Events → Reference");
    CHECK(st_ui_find(app->ui, "Event find", NULL), "with a Find box");
    snprintf(app->evref_find, sizeof app->evref_find, "dialogue");
    frames(2);
    CHECK(click("Close##evref") && !app->evref_open, "closes");
    st_app_destroy(app);
}

/* ------------------------------------------------------------------ songs: the model, its file, the export */
static kb_sound *stub_sample(void *ud, const char *path, char *err, size_t errlen) {
    (void)ud;
    if (strncmp(path, "sounds/", 7)) { snprintf(err, errlen, "bad path %s", path); return NULL; }
    kb_sound *k = calloc(1, sizeof *k);
    k->data = calloc(2000, sizeof(int16_t));
    for (int i = 0; i < 2000; i++) k->data[i] = (int16_t)(i % 40 < 20 ? 8000 : -8000);
    k->frames = 2000;
    k->channels = 1;
    k->rate = 22050;
    return k;
}

static void test_songs(void) {
    st_project p;
    st_project_init(&p, "Song Test");
    int si = st_project_add_song(&p, "theme");
    CHECK(si == 0 && p.nsong == 1, "a song");
    st_song *s = &p.song[0];
    CHECK(s->bpm == 120 && s->beats_per_bar == 4 && s->bars == 8 && s->loop && s->ntracks == 1 && s->track[0].inst.source == ST_SRC_SQUARE &&
          st_song_length(s) == 8 * 4 * 48, "120 beats a minute, 4/4, eight bars, looping, one square-wave track");
    CHECK(st_project_add_song(&p, "theme") < 0 && st_project_sound_taken(&p, "theme"), "song names are sound names (one each)");
    for (int k = 1; k < ST_SONG_TRACKS; k++) st_song_add_track(s, "t", k % ST_SRC_SAMPLE);
    CHECK(s->ntracks == 8 && st_song_add_track(s, "x", 0) < 0, "eight tracks at most");
    st_song_delete_track(s, 7);
    st_song_delete_track(s, 6);
    st_song_move_track(s, 1, -1);
    CHECK(s->ntracks == 6 && !strcmp(s->track[1].name, "Lead") && s->track[0].inst.source == ST_SRC_TRIANGLE, "tracks deleted and moved");
    st_strack *t = &s->track[1];
    st_song_add_note(t, 96, 24, 64, 100);
    st_song_add_note(t, 0, 48, 60, 127);
    st_song_add_note(t, 0, 48, 67, 90);
    int k = st_song_add_note(t, 48, 12, 62, 80);
    CHECK(t->nnotes == 4 && k == 2 && t->notes[0].pitch == 60 && t->notes[1].pitch == 67 && t->notes[3].start == 96, "notes kept in order");
    CHECK(st_song_note_at(t, 30, 60) == 0 && st_song_note_at(t, 48, 60) < 0 && st_song_note_at(t, 50, 62) == 2, "the note under a place");
    CHECK(st_song_add_note(t, 0, 0, 60, 100) < 0 && st_song_add_note(t, 0, 10, 128, 100) < 0, "lengths of 1 or more, notes 0..127");
    /* a sample instrument, markers, a loop: the file, read back the same */
    st_project_add_audio(&p, "drum loop", "drum-loop", 2000);
    st_strack *d = &s->track[2];
    st_instrument_defaults(&d->inst, ST_SRC_SAMPLE);
    snprintf(d->inst.sample, ST_NAME_MAX, "drum loop");
    d->inst.root = 57;
    d->inst.loop_start = 100;
    d->inst.loop_end = 900;
    d->inst.vib_depth = 15;
    d->inst.vib_speed = 62;
    d->volume = 45;
    d->pan = -30;
    d->solo = true;
    st_song_add_note(d, 0, 48, 57, 110);
    s->loop_start = 96;
    s->loop_end = 384;
    s->nmarkers = 2;
    snprintf(s->marker[0].name, ST_NAME_MAX, "verse");
    s->marker[1].tick = 192;
    snprintf(s->marker[1].name, ST_NAME_MAX, "chorus \"big\"");
    char *json = st_song_json(&p, s);
    CHECK(json && strstr(json, "\"kirabako_song\": 1") && strstr(json, "\"sample\": \"sounds/drum-loop.wav\"") &&
          strstr(json, "\"notes\": \"0 48 60 127  0 48 67 90  48 12 62 80  96 24 64 100\""), "the file: the engine's song JSON");
    st_project q;
    st_project_init(&q, "Other");
    st_project_add_audio(&q, "drum loop", "drum-loop", 2000);
    char err[300] = "";
    CHECK(json && st_song_read(&q, "theme", json, strlen(json), err, sizeof err) && st_song_equal(&q.song[0], s), "read back the same: %s", err);
    /* the engine plays the same file */
    kb_song *ks = json ? kb_song_load_json(json, strlen(json), stub_sample, NULL, err, sizeof err) : NULL;
    CHECK(ks && ks->ntracks == 6 && ks->track[1].nnotes == 4 && ks->track[2].inst.source == KB_SRC_SAMPLE && ks->track[2].inst.root == 57 &&
          ks->track[2].inst.loop_end == 900 && fabsf(ks->track[2].inst.vibrato - 1.5f) < 1e-4f && fabsf(ks->track[2].pan + 0.3f) < 1e-4f &&
          ks->loop && ks->loop_start == 96 && ks->nmarkers == 2 && kb_song_find_marker(ks, "chorus \"big\"") == 1,
          "the engine reads it: tracks, notes, the sample instrument, loop, markers (%s)", err);
    kb_song_free(ks);
    free(json);
    st_project_free(&q);
    /* the project: saved, loaded, copied, compared */
    char dir[700];
    snprintf(dir, sizeof dir, "%s/songs.kbproj", tmp);
    CHECK(st_project_save(&p, dir, err, sizeof err), "saved: %s", err);
    char path[900];
    snprintf(path, sizeof path, "%s/songs/theme.json", dir);
    CHECK(exists(path), "songs/theme.json in the project");
    {   /* the audio file the sample instrument plays */
        int16_t pcm[2000];
        for (int i = 0; i < 2000; i++) pcm[i] = (int16_t)(i % 40 < 20 ? 8000 : -8000);
        size_t wl = 0;
        uint8_t *wav = st_wav_encode(pcm, 2000, ST_SOUND_RATE, &wl);
        snprintf(path, sizeof path, "%s/sounds", dir);
        mkdir(path, 0755);
        snprintf(path, sizeof path, "%s/sounds/drum-loop.wav", dir);
        FILE *f = fopen(path, "wb");
        if (f && wav) fwrite(wav, 1, wl, f);
        if (f) fclose(f);
        free(wav);
    }
    memset(&q, 0, sizeof q);
    CHECK(st_project_load(&q, dir, err, sizeof err) && st_project_equal(&p, &q), "loaded the same: %s", err);
    st_project c;
    CHECK(st_project_copy(&c, &p) && st_project_equal(&c, &p), "a copy (undo) is the same");
    c.song[0].track[1].notes[0].vel = 1;
    CHECK(!st_project_equal(&c, &p) && p.song[0].track[1].notes[0].vel == 127, "and its own: changing it leaves the original");
    st_project_free(&c);
    st_project_free(&q);
    /* renames follow: the audio a sample plays, the song a map plays */
    st_project_add_tileset(&p, "tiles", 16);
    st_project_add_map(&p, "Field", 15, 15, 0);
    snprintf(p.map[0].music, ST_NAME_MAX, "theme");
    st_project_rename_sound(&p, "drum loop", "beats");
    st_project_rename_sound(&p, "theme", "main theme");
    CHECK(!strcmp(p.song[0].track[2].inst.sample, "beats") && !strcmp(p.map[0].music, "main theme") && st_project_sound_kind(&p, "main theme", NULL) == 4,
          "renaming an audio file or a song updates what uses it");
    char why[300];
    st_project_delete_audio(&p, 0);
    st_song_problems(&p, &p.song[0], why, sizeof why);
    CHECK(strstr(why, "beats") && strstr(why, "not in the project"), "a missing sample is a problem: %s", why);
    char cart[800], notes[400];
    snprintf(cart, sizeof cart, "%s/songs_cart", tmp);
    CHECK(!st_project_export(&p, dir, cart, false, notes, sizeof notes, err, sizeof err) && strstr(err, "beats"), "and stops the export: %s", err);
    st_project_delete_song(&p, 0);
    CHECK(p.nsong == 0 && p.song == NULL, "deleted");
    /* a tune of the note grid as a song */
    int ti = st_project_add_tune(&p, "jingle");
    st_tune *tu = &p.tune[ti];
    tu->bpm = 100;
    tu->steps = 20;
    tu->note[0][0] = 60;
    tu->note[0][1] = ST_NOTE_HOLD;
    tu->note[0][2] = ST_NOTE_HOLD;
    tu->note[1][4] = 48;
    tu->note[2][8] = 64;
    tu->fx[2][8] = ST_FX_MINOR;
    tu->decay[3] = 80;
    tu->note[3][12] = 70;
    int fs = st_project_song_from_tune(&p, ti, "jingle song");
    st_song *js = fs >= 0 ? &p.song[fs] : NULL;
    CHECK(js && js->ntracks == 4 && js->bpm == 100 && js->bars == 2 && js->track[0].nnotes == 1 && js->track[0].notes[0].len == 36 &&
          js->track[1].notes[0].start == 48 && js->track[2].nnotes == 3 && js->track[2].notes[1].pitch == 67 && js->track[3].inst.sustain == 0 &&
          js->track[3].inst.decay == 80, "a tune becomes four tracks: lengths, places, chords and fades kept");
    st_project_free(&p);
}

/* a game with a song as a map's music: exported, the song file in the cartridge, playing in the game */
static void test_song_game(void) {
    st_project p;
    st_project_init(&p, "Song Game");
    st_project_add_tileset(&p, "tiles", 16);
    st_project_add_map(&p, "Field", 15, 15, 0);
    int spr = st_project_add_sprite(&p, "hero", 16, 16);
    int o = st_project_add_objtype(&p, "hero", ST_BEH_PLATFORMER);
    p.obj[o].sprite = spr;
    st_map_add_instance(&p.map[0], o, 40, 100);
    int si = st_project_add_song(&p, "march");
    st_song *s = &p.song[si];
    s->bpm = 150;
    for (int b = 0; b < 16; b++) st_song_add_note(&s->track[0], b * 48, 24, 60 + b % 5, 100);
    snprintf(p.map[0].music, ST_NAME_MAX, "march");
    char dir[700], cart[800], err[300], notes[400];
    snprintf(dir, sizeof dir, "%s/songgame.kbproj", tmp);
    snprintf(cart, sizeof cart, "%s/songgame_cart", tmp);
    CHECK(st_project_save(&p, dir, err, sizeof err) && st_project_export(&p, dir, cart, true, notes, sizeof notes, err, sizeof err), "exported: %s", err);
    char path[900];
    snprintf(path, sizeof path, "%s/songs/march.json", cart);
    CHECK(exists(path), "songs/march.json in the cartridge");
    snprintf(path, sizeof path, "%s/game.lua", cart);
    size_t n = 0;
    char *g = slurp(path, &n);
    CHECK(g && strstr(g, "[\"march\"] = \"songs/march.json\""), "game.lua names it");
    free(g);
    kb_audio_reset();
    st_play *pl = st_play_open(cart, NULL, err, sizeof err);
    CHECK(pl != NULL, "plays: %s", err);
    if (pl) {
        for (int i = 0; i < 50; i++) { st_play_step(pl, i >= 20 && i < 22 ? KB_BTN_MASK(KB_BTN_A) : 0); st_play_read_log(pl); }
        static int16_t mix[2 * 735];
        for (int i = 0; i < 60; i++) { st_play_step(pl, 0); st_play_read_log(pl); kb_audio_mix(mix, 735); }
        CHECK(log_has(pl, "music march") && kb_song_playing(), "the map's music is the song");
        if (!log_has(pl, "music march")) for (int i = 0; i < pl->nlog; i++) printf("  (log %s)\n", pl->log[i]);
        double b = kb_song_beat();
        CHECK(b > 2.3 && b < 2.7, "and it moves on at 150 beats a minute (beat %.2f after a second)", b);
        st_play_close(pl);
    }
    st_project_free(&p);
}

/* the music editor: drawing, moving, resizing, deleting, selecting, copying, velocities, the ruler, the strip,
 * tracks and instruments, playing, the keyboard piano and recording, undo */
static void test_ui_song(void) {
    char projects[700];
    snprintf(projects, sizeof projects, "%s/projects11", tmp);
    app = st_app_create(fonts, 1.0f, projects);
    if (!app) return;
    clock_s = 600;
    kb_audio_reset();
    frame();
    CHECK(st_app_new_project(app, "Music Box"), "project");
    st_app_tab(app, ST_TAB_SOUND);
    frames(2);
    CHECK(click("+ Song") && app->proj.nsong == 1 && app->view == ST_VIEW_SONG, "Sound tab → + Song");
    frames(2);
    CHECK(st_ui_find(app->ui, "Piano roll", NULL) && st_ui_find(app->ui, "Velocity lane", NULL) && st_ui_find(app->ui, "Song ruler", NULL) &&
          st_ui_find(app->ui, "Arrangement", NULL) && st_ui_find(app->ui, "Piano keys", NULL), "the roll, ruler, strip, keys and velocities");
    st_strack *t = &app->proj.song[0].track[0];
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    /* draw: press on beat 1 at C4 and drag to the end of beat 2 */
    app->se.top_pitch = 72;
    app->se.snap = 12;
    frames(2);
    CHECK(st_songed_point(app, 0, 60, &x0, &y0) && st_songed_point(app, 96, 60, &x1, &y1), "C4 is on screen");
    drag(x0 + 2, y0, x1 - 2, y0);
    t = &app->proj.song[0].track[0];
    CHECK(t->nnotes == 1 && t->notes[0].start == 0 && t->notes[0].len == 96 && t->notes[0].pitch == 60 && t->notes[0].vel == 100,
          "a drag draws a note as long as the drag (%d)", t->nnotes ? t->notes[0].len : -1);
    /* a click alone: the length last used, on the grid */
    st_songed_point(app, 100, 64, &x0, &y0);
    press_at(x0, y0);
    t = &app->proj.song[0].track[0];
    CHECK(t->nnotes == 2 && t->notes[1].start == 96 && t->notes[1].len == 96 && t->notes[1].pitch == 64, "a click draws the last length, snapped");
    /* move the first note a beat later and two notes up */
    st_songed_point(app, 24, 60, &x0, &y0);
    st_songed_point(app, 24 + 48, 62, &x1, &y1);
    drag(x0, y0, x1, y1);
    t = &app->proj.song[0].track[0];
    int moved = st_song_note_at(t, 60, 62);
    CHECK(moved >= 0 && t->notes[moved].start == 48 && t->notes[moved].len == 96, "drag a note to move it");
    /* resize the E (at 96) from its right end to one beat */
    st_songed_point(app, 192, 64, &x0, &y0);
    st_songed_point(app, 144, 64, &x1, &y1);
    drag(x0 - 2, y0, x1, y0);
    t = &app->proj.song[0].track[0];
    int e = st_song_note_at(t, 100, 64);
    CHECK(e >= 0 && t->notes[e].len == 48, "drag its right end to resize it (%d)", e >= 0 ? t->notes[e].len : -1);
    /* undo puts it back; redo again */
    st_app_undo(app);
    t = &app->proj.song[0].track[0];
    e = st_song_note_at(t, 100, 64);
    CHECK(e >= 0 && t->notes[e].len == 96, "undo");
    st_app_redo(app);
    /* right-click deletes */
    st_songed_point(app, 100, 64, &x0, &y0);
    hover(x0, y0);
    st_ui_mouse_button(app->ui, x0, y0, MU_MOUSE_RIGHT, true); frame();
    st_ui_mouse_button(app->ui, x0, y0, MU_MOUSE_RIGHT, false); frame();
    t = &app->proj.song[0].track[0];
    CHECK(t->nnotes == 1 && st_song_note_at(t, 100, 64) < 0, "right-click deletes");
    /* a few more, then a box selection with Shift, copy, paste at the cursor, Delete */
    for (int i = 0; i < 4; i++) { st_songed_point(app, 192 + i * 24, 65 + i, &x0, &y0); press_at(x0, y0); }
    t = &app->proj.song[0].track[0];
    CHECK(t->nnotes == 5, "four more notes");
    st_songed_point(app, 190, 70, &x0, &y0);
    st_songed_point(app, 300, 64, &x1, &y1);
    st_ui_key(app->ui, MU_KEY_SHIFT, true);
    drag(x0, y0, x1, y1);
    st_ui_key(app->ui, MU_KEY_SHIFT, false);
    frame();
    int nsel = 0;
    for (int i = 0; i < t->nnotes; i++) nsel += app->se.sel[i];
    CHECK(nsel == 4 && app->song_focus, "Shift-drag selects (%d)", nsel);
    st_app_shortcut(app, 'c', false);
    frame();
    app->se.cursor = 768;
    st_app_shortcut(app, 'v', false);
    frame();
    t = &app->proj.song[0].track[0];
    CHECK(t->nnotes == 9 && st_song_note_at(t, 768, 65) >= 0 && st_song_note_at(t, 768 + 72, 68) >= 0, "Cmd+C, Cmd+V at the cursor");
    CHECK(st_app_key(app, ST_KEY_UP) && (frame(), 1), "arrows move the selection");
    t = &app->proj.song[0].track[0];
    CHECK(st_song_note_at(t, 768, 66) >= 0, "up a semitone");
    st_app_key(app, ST_KEY_DELETE);
    frame();
    t = &app->proj.song[0].track[0];
    CHECK(t->nnotes == 5, "Delete deletes the selection");
    /* the velocity lane */
    st_rect vr;
    st_ui_find(app->ui, "Velocity lane", &vr);
    st_songed_point(app, 48, 62, &x0, &y0);
    drag(x0 + 1, vr.y + vr.h - 4, x0 + 1, vr.y + vr.h / 2);
    t = &app->proj.song[0].track[0];
    moved = st_song_note_at(t, 60, 62);
    CHECK(moved >= 0 && t->notes[moved].vel > 50 && t->notes[moved].vel < 80, "the velocity lane sets loudness (%d)", moved >= 0 ? t->notes[moved].vel : -1);
    /* the ruler: a click is the cursor; a drag is the loop */
    st_rect rr;
    st_ui_find(app->ui, "Song ruler", &rr);
    st_songed_point(app, 144, 60, &x0, &y0);
    press_at(x0 + 1, rr.y + rr.h / 2);
    CHECK(app->se.cursor == 144, "a click on the ruler puts the cursor there (%d)", app->se.cursor);
    st_songed_point(app, 192, 60, &x0, &y0);
    st_songed_point(app, 384, 60, &x1, &y1);
    drag(x0 + 1, rr.y + 4, x1 + 1, rr.y + 4);
    st_song *s = &app->proj.song[0];
    CHECK(s->loop && s->loop_start == 192 && s->loop_end == 384, "a drag on the ruler sets the loop (%d..%d)", s->loop_start, s->loop_end);
    /* tracks and instruments */
    CHECK(click("+ Track") && app->proj.song[0].ntracks == 2 && app->se.track == 1, "+ Track");
    CHECK(click("Noise##src") && app->proj.song[0].track[1].inst.source == ST_SRC_NOISE && app->proj.song[0].track[1].inst.sustain == 0,
          "an instrument: Noise (a drum-like sound)");
    st_songed_point(app, 0, 60, &x0, &y0);
    press_at(x0 + 1, y0);
    CHECK(app->proj.song[0].track[1].nnotes == 1 && app->proj.song[0].track[0].nnotes == 5, "notes go to the chosen track");
    CHECK(click("S##solo0") && app->proj.song[0].track[0].solo, "solo");
    click("S##solo0");
    CHECK(click("Lead · Square##trk0") && app->se.track == 0, "choose a track");
    /* the strip: drag across bars 1-2, copy, paste at bar 5, every track */
    st_rect ar;
    st_ui_find(app->ui, "Arrangement", &ar);
    int len = st_song_length(&app->proj.song[0]);
    drag(ar.x + 2, ar.y + 4, ar.x + ar.w * 384 / len + 1, ar.y + 4);
    CHECK(app->se.arr_from == 0 && app->se.arr_to == 384, "drag across bars on the strip (%d..%d)", app->se.arr_from, app->se.arr_to);
    CHECK(click("Copy bars"), "Copy bars");
    app->se.cursor = 768;
    int before0 = app->proj.song[0].track[0].nnotes, before1 = app->proj.song[0].track[1].nnotes;
    CHECK(click("Paste bars"), "Paste bars");
    CHECK(app->proj.song[0].track[0].nnotes > before0 && app->proj.song[0].track[1].nnotes == before1 + 1 &&
          st_song_note_at(&app->proj.song[0].track[1], 768, 60) >= 0, "pasted into every track at bar 5");
    CHECK(click("Clear bars") && app->proj.song[0].track[1].nnotes == before1, "Clear bars");
    /* playing: the engine's player, from the cursor; an edit while it plays takes over where it was */
    app->se.cursor = 0;
    CHECK(click("Play##song") && st_song_is_playing(app), "Play");
    static int16_t mix[2 * 4096];
    for (int i = 0; i < 6; i++) kb_audio_mix(mix, 3675);   /* half a second: a beat */
    frame();
    double b0 = kb_song_beat();
    CHECK(b0 > 0.9 && b0 < 1.1, "it plays (beat %.2f)", b0);
    st_songed_point(app, 300, 72, &x0, &y0);
    press_at(x0, y0);
    frame();
    CHECK(st_song_is_playing(app) && kb_song_beat() >= b0 && kb_song_current() == app->se.ks, "an edit while playing carries on from there");
    if (getenv("KB_STUDIO_SHOT")) {
        frames(2);
        char shot[800];
        snprintf(shot, sizeof shot, "%s.song.png", getenv("KB_STUDIO_SHOT"));
        kb_png_write(shot, app->canvas.px, app->canvas.w, app->canvas.h);
    }
    CHECK(click("Stop##song") && !st_song_is_playing(app), "Stop");
    /* the computer keyboard: step input at the cursor (Record on, stopped) */
    app->se.cursor = 1152;
    app->se.snap = 24;
    CHECK(click("Record: off") && app->se.record, "Record");
    app->song_focus = true;
    app->piano_keys = 1u << 4;   /* E from the octave (C3 = 48): E3 */
    frame();
    app->piano_keys = 0;
    frame();
    app->piano_keys = 1u << 7;
    frame();
    app->piano_keys = 0;
    frame();
    t = &app->proj.song[0].track[0];
    CHECK(st_song_note_at(t, 1152, 52) >= 0 && st_song_note_at(t, 1176, 55) >= 0 && app->se.cursor == 1200, "step input: a grid step each, the cursor moves on");
    /* live: while playing, at the playhead, as long as the key is held */
    app->se.cursor = 0;
    st_song_play(app, false);
    for (int i = 0; i < 6; i++) kb_audio_mix(mix, 3675);   /* beat 1 */
    app->piano_keys = 1u << 12;   /* C4 */
    frame();
    for (int i = 0; i < 6; i++) kb_audio_mix(mix, 3675);   /* a beat held */
    app->piano_keys = 0;
    frame();
    t = &app->proj.song[0].track[0];
    int rec = st_song_note_at(t, 50, 60);
    CHECK(rec >= 0 && t->notes[rec].start == 48 && t->notes[rec].len == 48, "live recording: where and how long it was played (%d, %d)",
          rec >= 0 ? t->notes[rec].start : -1, rec >= 0 ? t->notes[rec].len : -1);
    st_song_stop(app);
    click("Record: on");
    /* leaving the page stops it */
    st_song_play(app, false);
    st_app_tab(app, ST_TAB_GAME);
    frames(2);
    CHECK(!st_song_is_playing(app) && !kb_song_playing(), "leaving the page stops the music");
    /* a tune becomes a song */
    st_app_tab(app, ST_TAB_SOUND);
    frames(2);
    CHECK(click("+ Tune") && app->view == ST_VIEW_TUNE, "a tune");
    app->proj.tune[0].note[0][0] = 60;
    frame();
    CHECK(click("Make a song from this tune") && app->proj.nsong == 2 && app->view == ST_VIEW_SONG && app->sel_song == 1 &&
          app->proj.song[1].ntracks == 4, "Make a song from this tune");
    /* saved and opened again: the songs come back */
    char dir[1100];
    snprintf(dir, sizeof dir, "%s", app->dir);
    st_project kept;
    st_project_copy(&kept, &app->proj);
    CHECK(st_app_save(app) && st_app_open(app, dir) && st_project_equal(&kept, &app->proj), "saved and opened again, the same");
    st_project_free(&kept);
    st_app_destroy(app);
}

/* ------------------------------------------------------------------ audio: trim, loop, note; FLAC; MIDI */
/* a Standard MIDI File, built byte by byte */
typedef struct { uint8_t b[8192]; size_t n; } mbuf;
static void mput(mbuf *m, int v) { if (m->n < sizeof m->b) m->b[m->n++] = (uint8_t)v; }
static void mvlq(mbuf *m, uint32_t v) {
    uint8_t t[5];
    int k = 0;
    do { t[k++] = v & 0x7F; v >>= 7; } while (v);
    while (k--) mput(m, t[k] | (k ? 0x80 : 0));
}
static void m32(mbuf *m, uint32_t v) { mput(m, v >> 24); mput(m, v >> 16); mput(m, v >> 8); mput(m, v); }
static void m16(mbuf *m, unsigned v) { mput(m, v >> 8); mput(m, v); }
/* a track chunk around the bytes of `ev` */
static void mtrack(mbuf *m, const mbuf *ev) {
    mput(m, 'M'); mput(m, 'T'); mput(m, 'r'); mput(m, 'k');
    m32(m, (uint32_t)ev->n);
    for (size_t i = 0; i < ev->n; i++) mput(m, ev->b[i]);
}

static const st_snote *find_note(const st_strack *t, int start, int pitch) {
    for (int i = 0; i < t->nnotes; i++) if (t->notes[i].start == start && t->notes[i].pitch == pitch) return &t->notes[i];
    return NULL;
}

static void test_audio_edit(void) {
    char err[400], dir[700], path[1200], dst[900];
    /* FLAC: decoded, made mono at 22,050 Hz */
    {
        static const struct { const char *file; double seconds; } F[] = { { "tone.flac", 0.5 }, { "chord.flac", 1.0 } };
        for (size_t i = 0; i < 2; i++) {
            snprintf(path, sizeof path, "%s/%s", KB_TEST_DATA_DIR, F[i].file);
            snprintf(dst, sizeof dst, "%s/flac-%zu.wav", tmp, i);
            int frames = 0;
            err[0] = 0;
            bool ok = st_audio_import(path, dst, false, false, &frames, err, sizeof err);
            CHECK(ok && fabs((double)frames / ST_SOUND_RATE - F[i].seconds) < 0.02, "%s imports: %d frames %s", F[i].file, frames, err);
            size_t len;
            char *bytes = ok ? slurp(dst, &len) : NULL;
            kb_sound *ks = bytes ? kb_sound_load_wav_mem(bytes, len, err, sizeof err) : NULL;
            CHECK(ks && ks->channels == 1 && ks->rate == ST_SOUND_RATE, "%s: mono at 22,050 Hz", F[i].file);
            if (ks && i == 0) {
                double hz = 0;
                int note = st_audio_find_note(ks->data, (int)ks->frames, ST_SOUND_RATE, &hz);
                CHECK(note == 69 && fabs(hz - 440) < 3, "a 440 Hz FLAC tone is A4, note 69 (%d, %.1f Hz)", note, hz);
            }
            kb_sound_free(ks);
            free(bytes);
        }
        CHECK(strstr(st_audio_formats, "FLAC") != NULL, "FLAC is among the formats listed");
        /* a damaged FLAC: its header and nothing more */
        snprintf(path, sizeof path, "%s/broken.flac", tmp);
        FILE *f = fopen(path, "wb");
        if (f) { fwrite("fLaC\0\0\0\x22", 1, 8, f); fclose(f); }
        int frames = 0;
        CHECK(!st_audio_import(path, dst, false, false, &frames, err, sizeof err) && err[0], "a damaged FLAC is refused: %s", err);
    }
    /* the note of a sound: tones are found, noise and silence have none */
    {
        int n = ST_SOUND_RATE;
        int16_t *pcm = malloc(sizeof *pcm * (size_t)n);
        static const struct { double hz; int note; } T[] = { { 440.0, 69 }, { 261.63, 60 }, { 110.0, 45 }, { 880.0, 81 }, { 196.0, 55 } };
        for (size_t k = 0; k < sizeof T / sizeof T[0]; k++) {
            for (int i = 0; i < n; i++) pcm[i] = (int16_t)(12000 * sin(2 * M_PI * T[k].hz * i / ST_SOUND_RATE) + 3000 * sin(4 * M_PI * T[k].hz * i / ST_SOUND_RATE));
            double hz = 0;
            int note = st_audio_find_note(pcm, n, ST_SOUND_RATE, &hz);
            CHECK(note == T[k].note && fabs(hz - T[k].hz) < T[k].hz * 0.01, "%.0f Hz with an overtone is note %d (%d, %.1f Hz)", T[k].hz, T[k].note, note, hz);
        }
        for (int i = 0; i < n; i++) pcm[i] = (int16_t)(12000.0 * sin(2 * M_PI * 440.0 * i / ST_SOUND_RATE) > 0 ? 9000 : -9000);
        CHECK(st_audio_find_note(pcm, n, ST_SOUND_RATE, NULL) == 69, "a square wave too");
        uint32_t r = 12345;
        for (int i = 0; i < n; i++) { r = r * 1103515245u + 12345u; pcm[i] = (int16_t)((int)(r >> 16) - 32768); }
        CHECK(st_audio_find_note(pcm, n, ST_SOUND_RATE, NULL) < 0, "noise has no note");
        memset(pcm, 0, sizeof *pcm * (size_t)n);
        CHECK(st_audio_find_note(pcm, n, ST_SOUND_RATE, NULL) < 0 && st_audio_find_note(pcm, 10, ST_SOUND_RATE, NULL) < 0 &&
              st_audio_find_note(NULL, 0, ST_SOUND_RATE, NULL) < 0, "nor do silence and nothing");
        free(pcm);
    }
    /* trim, loop and note: kept in the project, read back, compared, and used when the game is made */
    snprintf(dir, sizeof dir, "%s/audioedit.kbproj", tmp);
    char sounds[800];
    snprintf(sounds, sizeof sounds, "%s/sounds", dir);
    kb_platform_mkdirs(sounds);
    int n = ST_SOUND_RATE * 2;   /* two seconds: a ramp, so a part is easy to recognise */
    int16_t *pcm = malloc(sizeof *pcm * (size_t)n);
    for (int i = 0; i < n; i++) pcm[i] = (int16_t)(i / 2 - 22050);
    size_t wl;
    uint8_t *wav = st_wav_encode(pcm, n, ST_SOUND_RATE, &wl);
    snprintf(path, sizeof path, "%s/ramp.wav", sounds);
    FILE *f = fopen(path, "wb");
    if (f) { fwrite(wav, 1, wl, f); fclose(f); }
    free(wav);
    st_project p;
    st_project_init(&p, "Audio Edit");
    int ai = st_project_add_audio(&p, "ramp", "ramp", n);
    CHECK(ai == 0 && p.audio[0].root == 60 && p.audio[0].trim_start == 0 && p.audio[0].trim_end == 0 && p.audio[0].loop_end == 0,
          "new audio: all of it, no loop, middle C");
    CHECK(st_audio_length(&p.audio[0]) == n, "its length is the whole file");
    p.audio[0].trim_start = 11025;
    p.audio[0].trim_end = 33075;
    p.audio[0].loop_start = 5512;
    p.audio[0].loop_end = 16537;
    p.audio[0].root = 67;
    CHECK(st_audio_length(&p.audio[0]) == 22050, "trimmed: one second");
    int got = 0;
    int16_t *part = st_audio_read(dir, &p.audio[0], &got);
    CHECK(part && got == 22050 && part[0] == pcm[11025] && part[got - 1] == pcm[33074], "reading it gives the part used");
    free(part);
    CHECK(st_project_save(&p, dir, err, sizeof err), "saved: %s", err);
    char pj[900];
    snprintf(pj, sizeof pj, "%s/project.json", dir);
    size_t jl;
    char *json = slurp(pj, &jl);
    CHECK(json && strstr(json, "\"trim\"") && strstr(json, "\"loop\"") && strstr(json, "\"root\""), "trim, loop and note are written");
    free(json);
    st_project q;
    memset(&q, 0, sizeof q);
    CHECK(st_project_load(&q, dir, err, sizeof err), "loaded: %s", err);
    CHECK(st_project_equal(&p, &q) && q.audio[0].trim_start == 11025 && q.audio[0].loop_end == 16537 && q.audio[0].root == 67, "read back the same");
    q.audio[0].loop_end++;
    CHECK(!st_project_equal(&p, &q), "a different loop is a change");
    q.audio[0].loop_end--;
    q.audio[0].root = 60;
    CHECK(!st_project_equal(&p, &q), "and a different note");
    st_project_free(&q);
    /* the game: the part used, and the loop in seconds */
    char out[800], notes[2000];
    snprintf(out, sizeof out, "%s/audioedit-game", tmp);
    CHECK(st_project_export(&p, dir, out, false, notes, sizeof notes, err, sizeof err), "the game is made: %s", err);
    snprintf(path, sizeof path, "%s/sounds/ramp.wav", out);
    size_t sl;
    char *sb = slurp(path, &sl);
    kb_sound *ks = sb ? kb_sound_load_wav_mem(sb, sl, err, sizeof err) : NULL;
    CHECK(ks && ks->frames == 22050 && ks->data[0] == pcm[11025], "its WAV is the trimmed part (%d frames)", ks ? (int)ks->frames : -1);
    kb_sound_free(ks);
    free(sb);
    snprintf(path, sizeof path, "%s/game.lua", out);
    char *lua = slurp(path, &sl);
    char *lp = lua ? strstr(lua, "loops = {") : NULL;
    double ls = 0, le = 0;
    char *rp = lp ? strstr(lp, "ramp") : NULL;
    CHECK(rp && sscanf(strchr(rp, '{') ? strchr(rp, '{') + 1 : "", " %lf , %lf", &ls, &le) == 2 && fabs(ls - 0.25) < 0.001 && fabs(le - 0.75) < 0.001,
          "game.lua loops it from 0.25 to 0.75 seconds (%.3f, %.3f)", ls, le);
    free(lua);
    /* loading: a trim that does not fit the file is not trusted */
    json = slurp(pj, &jl);
    if (json) {
        char *t = strstr(json, "\"trim\"");
        if (t) {
            char *e = strchr(t, ']');
            size_t pre = (size_t)(t - json);
            char *nj = malloc(jl + 64);
            snprintf(nj, jl + 64, "%.*s\"trim\": [5, 99999999%s", (int)pre, json, e);
            f = fopen(pj, "wb");
            if (f) { fputs(nj, f); fclose(f); }
            free(nj);
        }
        free(json);
    }
    err[0] = 0;
    CHECK(st_project_load(&q, dir, err, sizeof err) && q.audio[0].trim_start == 5 && q.audio[0].trim_end == 0, "a trim past the end goes to the end: %s", err);
    st_project_free(&q);
    st_project_free(&p);
    free(pcm);

    /* MIDI: format 1, 96 ticks a beat, 100 bpm in 3/4; a piano melody, a bass, drums */
    st_project_init(&p, "Midi");
    mbuf m = { 0 }, ev = { 0 };
    mput(&m, 'M'); mput(&m, 'T'); mput(&m, 'h'); mput(&m, 'd');
    m32(&m, 6); m16(&m, 1); m16(&m, 4); m16(&m, 96);
    /* track 1: tempo and time signature (and a later tempo change) */
    mvlq(&ev, 0); mput(&ev, 0xFF); mput(&ev, 0x51); mput(&ev, 3); mput(&ev, 0x09); mput(&ev, 0x27); mput(&ev, 0xC0);   /* 600000 us: 100 bpm */
    mvlq(&ev, 0); mput(&ev, 0xFF); mput(&ev, 0x58); mput(&ev, 4); mput(&ev, 3); mput(&ev, 2); mput(&ev, 24); mput(&ev, 8);
    mvlq(&ev, 288); mput(&ev, 0xFF); mput(&ev, 0x51); mput(&ev, 3); mput(&ev, 0x07); mput(&ev, 0xA1); mput(&ev, 0x20);
    mvlq(&ev, 0); mput(&ev, 0xFF); mput(&ev, 0x2F); mput(&ev, 0);
    mtrack(&m, &ev);
    /* track 2: channel 1, piano (program 0); C4 for a beat, then E4 for half a beat using running status and a
     * note-on of velocity 0 as its end; a sysex in between */
    ev.n = 0;
    mvlq(&ev, 0); mput(&ev, 0xC0); mput(&ev, 0);
    mvlq(&ev, 0); mput(&ev, 0x90); mput(&ev, 60); mput(&ev, 100);
    mvlq(&ev, 96); mput(&ev, 0x80); mput(&ev, 60); mput(&ev, 0);
    mvlq(&ev, 0); mput(&ev, 0xF0); mvlq(&ev, 3); mput(&ev, 1); mput(&ev, 2); mput(&ev, 0xF7);
    mvlq(&ev, 0); mput(&ev, 0x90); mput(&ev, 64); mput(&ev, 80);
    mvlq(&ev, 48); mput(&ev, 64); mput(&ev, 0);   /* running status */
    mvlq(&ev, 0); mput(&ev, 0xFF); mput(&ev, 0x2F); mput(&ev, 0);
    mtrack(&m, &ev);
    /* track 3: channel 2, a bass (program 33): A2 from beat 2 for two beats; a note left sounding at the end */
    ev.n = 0;
    mvlq(&ev, 0); mput(&ev, 0xC1); mput(&ev, 33);
    mvlq(&ev, 96); mput(&ev, 0x91); mput(&ev, 45); mput(&ev, 90);
    mvlq(&ev, 192); mput(&ev, 0x81); mput(&ev, 45); mput(&ev, 64);
    mvlq(&ev, 0); mput(&ev, 0x91); mput(&ev, 47); mput(&ev, 70);
    mvlq(&ev, 24); mput(&ev, 0xFF); mput(&ev, 0x2F); mput(&ev, 0);
    mtrack(&m, &ev);
    /* an unknown chunk is skipped */
    mput(&m, 'X'); mput(&m, 'y'); mput(&m, 'z'); mput(&m, 'w'); m32(&m, 2); mput(&m, 0); mput(&m, 0);
    /* track 4: channel 10, drums: a kick on beat 1, a snare on beat 2, a closed hi-hat on beat 3 */
    ev.n = 0;
    mvlq(&ev, 0); mput(&ev, 0x99); mput(&ev, 36); mput(&ev, 120);
    mvlq(&ev, 10); mput(&ev, 0x89); mput(&ev, 36); mput(&ev, 0);
    mvlq(&ev, 86); mput(&ev, 0x99); mput(&ev, 38); mput(&ev, 110);
    mvlq(&ev, 10); mput(&ev, 0x89); mput(&ev, 38); mput(&ev, 0);
    mvlq(&ev, 86); mput(&ev, 0x99); mput(&ev, 42); mput(&ev, 90);
    mvlq(&ev, 10); mput(&ev, 0x89); mput(&ev, 42); mput(&ev, 0);
    mvlq(&ev, 0); mput(&ev, 0xFF); mput(&ev, 0x2F); mput(&ev, 0);
    mtrack(&m, &ev);
    char msg[400];
    int si = st_project_song_from_midi(&p, m.b, m.n, "midi song", msg, sizeof msg);
    CHECK(si == 0 && p.nsong == 1 && !strcmp(p.song[0].name, "midi song"), "the MIDI file is a song: %s", msg);
    if (si == 0) {
        const st_song *sg = &p.song[0];
        CHECK(sg->bpm == 100 && sg->beats_per_bar == 3, "100 beats a minute, 3/4 (%d, %d)", sg->bpm, sg->beats_per_bar);
        CHECK(sg->ntracks == 3, "three tracks, one a channel (%d)", sg->ntracks);
        CHECK(sg->ntempos == 1 && sg->tempo[0].tick == 144 && sg->tempo[0].bpm == 120 && !strstr(msg, "tempo"), "its tempo change is kept: 120 from beat 4: %s", msg);
        const st_strack *pn = sg->ntracks > 0 ? &sg->track[0] : NULL, *bs = sg->ntracks > 1 ? &sg->track[1] : NULL, *dr = sg->ntracks > 2 ? &sg->track[2] : NULL;
        CHECK(pn && !strcmp(pn->name, "Piano") && pn->inst.source == ST_SRC_SQUARE && pn->nnotes == 2, "channel 1: a piano, two notes");
        const st_snote *c4 = pn ? find_note(pn, 0, 60) : NULL, *e4 = pn ? find_note(pn, 48, 64) : NULL;
        CHECK(c4 && c4->len == 48 && c4->vel == 100 && e4 && e4->len == 24 && e4->vel == 80, "C4 for a beat, E4 for half a beat (48 ticks a beat)");
        CHECK(bs && !strcmp(bs->name, "Bass") && bs->inst.source == ST_SRC_TRIANGLE && bs->nnotes == 2, "channel 2: a bass, a triangle wave");
        const st_snote *a2 = bs ? find_note(bs, 48, 45) : NULL, *b2 = bs ? find_note(bs, 144, 47) : NULL;
        CHECK(a2 && a2->len == 96 && b2 && b2->len == 12, "A2 for two beats; a note sounding at the end stops there");
        CHECK(dr && !strcmp(dr->name, "Drums") && dr->inst.source == ST_SRC_NOISE && dr->nnotes == 3, "channel 10: drums, a noise track");
        const st_snote *kick = dr ? find_note(dr, 0, 36) : NULL, *snare = dr ? find_note(dr, 48, 64) : NULL, *hat = dr ? find_note(dr, 96, 100) : NULL;
        CHECK(kick && snare && hat, "kick low, snare in the middle, hi-hat high");
        CHECK(sg->bars == 2 && sg->loop, "two bars of 3/4 (the last note ends in the second), looping (%d)", sg->bars);
        char probs[1000];
        st_song_problems(&p, sg, probs, sizeof probs);
        CHECK(!probs[0], "it plays: %s", probs);
    }
    CHECK(st_project_song_from_midi(&p, m.b, m.n, "midi song", msg, sizeof msg) < 0 && p.nsong == 1, "a name taken is refused: %s", msg);
    /* refused, and nothing changed: not MIDI, other formats and timings, damaged */
    {
        uint8_t b[64];
        memcpy(b, m.b, 14);
        CHECK(st_project_song_from_midi(&p, (const uint8_t *)"RIFF....WAVEfmt ", 16, "x", msg, sizeof msg) < 0 && strstr(msg, "MThd"), "not MIDI: %s", msg);
        b[9] = 2;
        CHECK(st_project_song_from_midi(&p, b, 14, "x", msg, sizeof msg) < 0 && strstr(msg, "format"), "format 2: %s", msg);
        b[9] = 1; b[12] = 0xE7; b[13] = 40;
        CHECK(st_project_song_from_midi(&p, b, 14, "x", msg, sizeof msg) < 0 && strstr(msg, "SMPTE"), "SMPTE timing: %s", msg);
        b[12] = 0; b[13] = 96;
        CHECK(st_project_song_from_midi(&p, b, 14, "x", msg, sizeof msg) < 0 && strstr(msg, "no notes"), "no tracks: %s", msg);
        CHECK(st_project_song_from_midi(&p, m.b, m.n - 5, "x", msg, sizeof msg) < 0 && strstr(msg, "cut short"), "cut short: %s", msg);
        CHECK(p.nsong == 1, "nothing was added");
    }
    /* untrusted: every cut-off length and thousands of changed bytes are refused or read, never a crash (the sanitizer
     * builds check the memory) */
    {
        int songs = 0, refused = 0;
        for (size_t cut = 0; cut < m.n; cut++) {
            int r = st_project_song_from_midi(&p, m.b, cut, "cut", msg, sizeof msg);
            if (r >= 0) { st_project_delete_song(&p, r); songs++; } else refused++;
        }
        uint32_t rs = 99;
        uint8_t *mb = malloc(m.n);
        for (int k = 0; k < 4000; k++) {
            memcpy(mb, m.b, m.n);
            for (int j = 0; j < 1 + k % 4; j++) { rs = rs * 1664525u + 1013904223u; mb[(rs >> 8) % m.n] = (uint8_t)(rs >> 24); }
            int r = st_project_song_from_midi(&p, mb, m.n, "fuzz", msg, sizeof msg);
            if (r >= 0) {
                const st_song *sg = &p.song[r];
                bool sane = sg->ntracks >= 1 && sg->ntracks <= ST_SONG_TRACKS && sg->bars >= 1 && sg->bars <= ST_SONG_MAX_BARS && sg->bpm >= 20 && sg->bpm <= 400;
                if (!sane) { CHECK(sane, "a changed file read gives a sane song"); break; }
                st_project_delete_song(&p, r);
                songs++;
            } else refused++;
        }
        free(mb);
        CHECK(p.nsong == 1 && songs + refused == (int)m.n + 4000, "%d cut and changed files: %d read, %d refused", (int)m.n + 4000, songs, refused);
    }
    /* more than eight instruments: the eight with the most notes are kept */
    {
        mbuf big = { 0 };
        mput(&big, 'M'); mput(&big, 'T'); mput(&big, 'h'); mput(&big, 'd');
        m32(&big, 6); m16(&big, 0); m16(&big, 1); m16(&big, 480);
        ev.n = 0;
        for (int c = 0; c < 10; c++)
            for (int k = 0; k <= c; k++) {   /* channel c has c + 1 notes */
                mvlq(&ev, 0); mput(&ev, 0x90 | c); mput(&ev, 60 + k); mput(&ev, 100);
                mvlq(&ev, 240); mput(&ev, 0x80 | c); mput(&ev, 60 + k); mput(&ev, 0);
            }
        mvlq(&ev, 0); mput(&ev, 0xFF); mput(&ev, 0x2F); mput(&ev, 0);
        mtrack(&big, &ev);
        si = st_project_song_from_midi(&p, big.b, big.n, "busy", msg, sizeof msg);
        CHECK(si >= 0 && p.song[si].ntracks == 8 && strstr(msg, "8 of its 10"), "ten instruments: eight kept, and said: %s", msg);
        int fewest = 99;
        for (int k = 0; si >= 0 && k < p.song[si].ntracks; k++) if (p.song[si].track[k].nnotes < fewest) fewest = p.song[si].track[k].nnotes;
        CHECK(fewest == 3, "the two with fewest notes were left out (%d)", fewest);
        CHECK(si >= 0 && p.song[si].bpm == 120 && p.song[si].beats_per_bar == 4, "no tempo: 120, 4/4");
    }
    st_project_free(&p);
}

static void test_ui_audio_edit(void) {
    char projects[700];
    snprintf(projects, sizeof projects, "%s/projects12", tmp);
    app = st_app_create(fonts, 1.0f, projects);
    if (!app) return;
    clock_s = 700;
    kb_audio_reset();
    frame();
    CHECK(st_app_new_project(app, "Sampler"), "project");
    /* a file: a second of A4, then a second of A3 */
    int n = ST_SOUND_RATE * 2;
    int16_t *pcm = malloc(sizeof *pcm * (size_t)n);
    for (int i = 0; i < n; i++) pcm[i] = (int16_t)((i < n / 2 ? 14000 : 6000) * sin(2 * M_PI * (i < n / 2 ? 440.0 : 220.0) * i / ST_SOUND_RATE));
    size_t len;
    uint8_t *wav = st_wav_encode(pcm, n, ST_SOUND_RATE, &len);
    free(pcm);
    char path[700];
    snprintf(path, sizeof path, "%s/Two Notes.wav", tmp);
    FILE *f = fopen(path, "wb");
    if (f) { fwrite(wav, 1, len, f); fclose(f); }
    free(wav);
    st_app_tab(app, ST_TAB_SOUND);
    frames(2);
    CHECK(click("Import audio") && click("Import file"), "the import form");
    type(path);
    CHECK(click("Import##audio") && app->proj.naudio == 1 && app->sel_audio == 0, "imported");
    st_audio *au = &app->proj.audio[0];
    CHECK(au->root == 69, "its note was found when imported: A4 at the loudest place (%d)", au->root);
    frames(2);
    st_rect r;
    CHECK(st_ui_find(app->ui, "Audio wave", &r) && r.w > 100, "its picture");
    int total = au->frames;
    /* drag across the second half: use only that */
    int y = r.y + r.h / 2;
    drag(r.x + r.w / 2 + 1, y, r.x + r.w - 1, y);
    CHECK(app->audio_sel_from >= 0 && app->audio_sel_to > app->audio_sel_from + total / 3, "a part is chosen (%d to %d)", app->audio_sel_from, app->audio_sel_to);
    CHECK(click("Use only this part"), "Use only this part");
    au = &app->proj.audio[0];
    CHECK(abs(au->trim_start - total / 2) < total / 50 && au->trim_end >= 0 && st_audio_length(au) < total * 52 / 100, "the second half is used (%d to %d)",
          au->trim_start, au->trim_end);
    CHECK(click("Find the note") && app->proj.audio[0].root == 57 && strstr(app->status, "A3"), "and it sounds like A3: %s", app->status);
    CHECK(click("Undo") && app->proj.audio[0].root == 69 && click("Undo") && app->proj.audio[0].trim_start == 0, "both undo");
    frames(2);
    /* loop the second half of the whole file (all of it is used now) */
    st_ui_find(app->ui, "Audio wave", &r);
    CHECK(click("Loop this part") && app->status_error, "nothing chosen: it says to choose a part");
    drag(r.x + r.w / 2 + 1, y, r.x + r.w - 2, y);
    CHECK(click("Loop this part"), "Loop this part");
    au = &app->proj.audio[0];
    CHECK(au->loop_end > au->loop_start && abs(au->loop_start - total / 2) < total / 50, "it loops the second second (%d to %d)", au->loop_start, au->loop_end);
    CHECK(click("Play looped##audio") && app->preview && mixed_peak() > 1000, "it plays looped");
    clock_s += 3;   /* longer than the file: a looped sound is still playing */
    frames(2);
    CHECK(kb_audio_active_voices() > 0 && mixed_peak() > 1000, "still playing after the end, looping");
    CHECK(click("Stop##audio") && mixed_peak() == 0, "and stops");
    /* using it all keeps a loop where it was in the sound */
    drag(r.x + r.w / 4, y, r.x + r.w - 2, y);
    CHECK(click("Use only this part"), "trim again");
    au = &app->proj.audio[0];
    CHECK(au->loop_end == 0, "a trim drops the old loop");
    CHECK(click("Undo") && click("Undo") == true, "undo the trim, and the loop");
    au = &app->proj.audio[0];
    CHECK(au->loop_end == 0 && au->trim_start == 0, "back to all of it, no loop");
    CHECK(click("Redo") && app->proj.audio[0].loop_end > 0, "the loop comes back");
    CHECK(click("No loop") && app->proj.audio[0].loop_end == 0, "No loop");
    /* a song's sample instrument takes its note */
    CHECK(click("+ Song") && app->proj.nsong == 1, "a song");
    /* a MIDI file through the same import box: a song */
    snprintf(path, sizeof path, "%s/tune.mid", tmp);
    {
        mbuf m = { 0 }, ev = { 0 };
        mput(&m, 'M'); mput(&m, 'T'); mput(&m, 'h'); mput(&m, 'd');
        m32(&m, 6); m16(&m, 0); m16(&m, 1); m16(&m, 48);
        for (int k = 0; k < 8; k++) { mvlq(&ev, 0); mput(&ev, 0x90); mput(&ev, 60 + k); mput(&ev, 100); mvlq(&ev, 24); mput(&ev, 0x80); mput(&ev, 60 + k); mput(&ev, 0); }
        mvlq(&ev, 0); mput(&ev, 0xFF); mput(&ev, 0x2F); mput(&ev, 0);
        mtrack(&m, &ev);
        f = fopen(path, "wb");
        if (f) { fwrite(m.b, 1, m.n, f); fclose(f); }
    }
    st_app_tab(app, ST_TAB_SOUND);
    frames(2);
    CHECK(click("Import audio") && click("Import file"), "the import form again");
    clear_field();
    type(path);
    CHECK(click("Import##audio") && app->proj.nsong == 2 && app->view == ST_VIEW_SONG && app->sel_song == 1 && app->proj.naudio == 1,
          "a MIDI file becomes a song, shown in the song editor: %s", app->status);
    CHECK(!strcmp(app->proj.song[1].name, "tune") && app->proj.song[1].ntracks == 1 && app->proj.song[1].track[0].nnotes == 8, "named after the file, its notes");
    CHECK(click("Undo") && app->proj.nsong == 1 && click("Redo") && app->proj.nsong == 2, "the import is one step to undo");
    /* a damaged one is refused and changes nothing */
    f = fopen(path, "wb");
    if (f) { fwrite("MThd\0\0\0\6\0\0\0\1\0\x30MTrk\0\0\1\0", 1, 22, f); fclose(f); }
    st_app_tab(app, ST_TAB_SOUND);
    frames(2);
    CHECK(click("Import audio") && click("Import file"), "and again");
    clear_field();
    type(path);
    CHECK(click("Import##audio") && app->status_error && app->proj.nsong == 2 && strstr(app->status, "cut short"), "a damaged one is refused: %s", app->status);
    char dir[1100];
    snprintf(dir, sizeof dir, "%s", app->dir);
    st_project kept;
    st_project_copy(&kept, &app->proj);
    CHECK(st_app_save(app) && st_app_open(app, dir) && st_project_equal(&kept, &app->proj), "saved and opened again, the same");
    st_project_free(&kept);
    st_app_destroy(app);
}

/* ------------------------------------------------------------------ effects: particles, transitions, palette */
static int count_rgb(const st_play *pl, uint32_t rgb) {
    int n = 0;
    for (int i = 0; i < ST_PLAY_W * ST_PLAY_H; i++) n += (pl->argb[i] & 0xFFFFFF) == (rgb & 0xFFFFFF);
    return n;
}
static int count_rgb_in(const st_play *pl, uint32_t rgb, int x0, int y0, int x1, int y1) {
    int n = 0;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) n += (pl->argb[y * ST_PLAY_W + x] & 0xFFFFFF) == (rgb & 0xFFFFFF);
    return n;
}
static void steps(st_play *pl, int n, unsigned buttons) { for (int i = 0; i < n; i++) { st_play_step(pl, buttons); st_play_read_log(pl); } }
static int add_act(st_project *p, int e, int kind) { int k = st_event_add_action(&p->ev[e], kind); return k; }

static void test_effects(void) {
    /* the model: presets, ranges, renames following, deleting clearing */
    st_project p;
    st_project_init(&p, "Effects");
    for (int k = 0; k < ST_PFXP_COUNT; k++) {
        char nm[32];
        snprintf(nm, sizeof nm, "fx %d", k);
        int i = st_project_add_pfx(&p, nm, k);
        st_pfx c = p.pfx[i];
        st_pfx_clamp(&c);
        CHECK(i == k && st_pfx_equal(&c, &p.pfx[i]), "preset %s is in range", st_pfx_preset_names[k]);
    }
    CHECK(st_project_add_pfx(&p, "fx 0", 0) < 0 && st_project_add_pfx(&p, "", 0) < 0, "names are unique and not empty");
    while (p.npfx < ST_MAX_PFX) { char nm[32]; snprintf(nm, sizeof nm, "more %d", p.npfx); st_project_add_pfx(&p, nm, 0); }
    CHECK(st_project_add_pfx(&p, "one too many", 0) < 0, "up to %d", ST_MAX_PFX);
    st_pfx wild;
    memset(&wild, 0, sizeof wild);
    wild.kind = 9; wild.count = -5; wild.rate = 9999; wild.angle = -90; wild.spread = 400; wild.speed_min = 50; wild.speed_max = 10;
    wild.life_min = 0; wild.life_max = 900; wild.size = 30; wild.ncolors = 7; wild.colors[0] = 9;
    st_pfx_clamp(&wild);
    CHECK(wild.kind == ST_PFX_WEATHER && wild.count == 1 && wild.rate == 600 && wild.angle == 270 && wild.spread == 180 && wild.speed_max == 50 &&
          wild.life_min == 1 && wild.life_max == 200 && wild.size == 8 && wild.ncolors == 4 && wild.colors[0] == 4, "settings out of range are brought in");
    uint32_t seed = 5;
    for (int k = 0; k < 200; k++) {
        st_pfx m = p.pfx[k % ST_PFXP_COUNT], c;
        st_pfx_mutate(&m, &seed);
        c = m;
        st_pfx_clamp(&c);
        if (!st_pfx_equal(&c, &m)) { CHECK(false, "a mutation stays in range"); break; }
    }
    /* the engine's numbers: pixels a second become pixels a tick, degrees radians, tenths of a second ticks */
    st_pfx f;
    memset(&f, 0, sizeof f);
    f.angle = 90; f.spread = 45; f.speed_min = 60; f.speed_max = 120; f.gravity = 3600; f.drag = 0; f.life_min = 5; f.life_max = 10;
    f.size = 2; f.jitter = 3; f.ncolors = 2; f.colors[0] = 4; f.colors[1] = 1;
    kb_particle_cfg c = st_pfx_cfg(&f);
    CHECK(fabs(c.angle - M_PI / 2) < 1e-5 && fabs(c.spread - M_PI / 4) < 1e-5 && fabs(c.speed_min - 1) < 1e-6 && fabs(c.speed_max - 2) < 1e-6 &&
          fabs(c.gravity - 1) < 1e-6 && c.drag == 0 && c.life_min == 30 && c.life_max == 60 && c.size == 2 && c.ncolors == 2 && c.colors[1] == 1,
          "the engine's settings");
    f.drag = 50;
    c = st_pfx_cfg(&f);
    CHECK(fabs(pow(1.0 - c.drag, 60) - 0.5) < 1e-4, "half the speed lost in a second is %.5f a tick", (double)c.drag);
    /* timing: a burst at once, a stream at its rate for its time, weather for ever, from the edge it moves away from */
    st_pfx_run run = { 0 };
    f.kind = ST_PFX_BURST; f.count = 33;
    CHECK(st_pfx_due(&f, &run) == 33 && run.done && st_pfx_due(&f, &run) == 0, "a burst: all at once, once");
    memset(&run, 0, sizeof run);
    f.kind = ST_PFX_STREAM; f.rate = 45; f.duration = 20;
    int total = 0, ticks = 0;
    while (!run.done && ticks < 1000) { total += st_pfx_due(&f, &run); ticks++; }
    CHECK(ticks == 120 && total == 90, "a stream of 45 a second for 2 seconds: %d particles in %d ticks", total, ticks);
    memset(&run, 0, sizeof run);
    f.kind = ST_PFX_WEATHER; f.duration = 20;
    for (int k = 0; k < 600; k++) st_pfx_due(&f, &run);
    CHECK(!run.done, "weather keeps on");
    float ex, ey;
    f.angle = 95; st_pfx_edge(&f, 0.5, &ex, &ey);
    CHECK(ex == 120 && ey < 0, "falling: from the top");
    f.angle = 270; st_pfx_edge(&f, 0.25, &ex, &ey);
    CHECK(ex == 60 && ey == 240, "rising: from the bottom");
    f.angle = 180; st_pfx_edge(&f, 0.5, &ex, &ey);
    CHECK(ex == 240 && ey == 120, "going left: from the right");
    st_project_free(&p);

    /* a game: particles, a transition, a flash, a fade and a colour cycle, played */
    st_project_init(&p, "Effects Game");
    st_project_add_tileset(&p, "tiles", 16);
    st_project_add_map(&p, "One", 15, 15, 0);
    st_project_add_map(&p, "Two", 15, 15, 0);
    int spr = st_project_add_sprite(&p, "hero", 8, 8);
    int o = st_project_add_objtype(&p, "hero", ST_BEH_TOPDOWN);
    p.obj[o].sprite = spr;
    st_map_add_instance(&p.map[0], o, 40, 200);
    st_map_add_instance(&p.map[1], o, 40, 200);
    int sp = st_project_add_pfx(&p, "sparkle", ST_PFXP_SPARKLE);
    p.pfx[sp].ncolors = 1; p.pfx[sp].colors[0] = 4; p.pfx[sp].count = 60; p.pfx[sp].life_min = 10; p.pfx[sp].life_max = 10;
    p.pfx[sp].gravity = 0; p.pfx[sp].drag = 100;    /* they stay where they start, for a second */
    p.pfx[sp].jitter = 6;
    int sm = st_project_add_pfx(&p, "smoke", ST_PFXP_SMOKE);
    p.pfx[sm].ncolors = 1; p.pfx[sm].colors[0] = 2;
    int rn = st_project_add_pfx(&p, "rain", ST_PFXP_RAIN);
    p.pfx[rn].ncolors = 1; p.pfx[rn].colors[0] = 3;
    p.map[1].trans = ST_TRANS_IRIS; p.map[1].trans_colour = 4; p.map[1].trans_time = 3;
    snprintf(p.map[1].weather, ST_NAME_MAX, "rain");
    int e = st_project_add_event(&p, ST_OWN_GAME, 0, ST_TRIG_START);   /* smoke from the player */
    int k = add_act(&p, e, ST_ACT_PARTICLES);
    snprintf(p.ev[e].act[k].ref, ST_NAME_MAX, "smoke");
    p.ev[e].act[k].b = -4;
    e = st_project_add_event(&p, ST_OWN_MAP, 0, ST_TRIG_BUTTON);        /* A: a sparkle in the middle of the map */
    p.ev[e].param = 0;
    k = add_act(&p, e, ST_ACT_PARTICLES);
    snprintf(p.ev[e].act[k].ref, ST_NAME_MAX, "sparkle");
    p.ev[e].act[k].a = 120; p.ev[e].act[k].b = 100; p.ev[e].act[k].c = 1;
    e = st_project_add_event(&p, ST_OWN_MAP, 0, ST_TRIG_BUTTON);        /* B: to map Two */
    p.ev[e].param = 1;
    k = add_act(&p, e, ST_ACT_GO_MAP);
    snprintf(p.ev[e].act[k].ref, ST_NAME_MAX, "Two");
    e = st_project_add_event(&p, ST_OWN_MAP, 0, ST_TRIG_TIMER);         /* a script's mistake is named */
    p.ev[e].param = 5;
    k = add_act(&p, e, ST_ACT_LUA);
    snprintf(p.ev[e].act[k].text, ST_TEXT_MAX, "game.particles(\"nope\", 1, 1)");
    e = st_project_add_event(&p, ST_OWN_MAP, 1, ST_TRIG_START);         /* map Two: a flash */
    k = add_act(&p, e, ST_ACT_FLASH);
    p.ev[e].act[k].a = 1; p.ev[e].act[k].b = 5;
    e = st_project_add_event(&p, ST_OWN_MAP, 1, ST_TRIG_BUTTON);        /* SELECT: fade out to slot 0 */
    p.ev[e].param = 7;
    k = add_act(&p, e, ST_ACT_FADE);
    p.ev[e].act[k].a = 0; p.ev[e].act[k].b = 0; p.ev[e].act[k].c = 5;
    e = st_project_add_event(&p, ST_OWN_MAP, 1, ST_TRIG_BUTTON);        /* UP: back in */
    p.ev[e].param = 2;
    k = add_act(&p, e, ST_ACT_FADE);
    p.ev[e].act[k].a = 1; p.ev[e].act[k].c = 3;
    e = st_project_add_event(&p, ST_OWN_MAP, 1, ST_TRIG_BUTTON);        /* DOWN: turn slots 1..3 round */
    p.ev[e].param = 3;
    k = add_act(&p, e, ST_ACT_CYCLE);
    p.ev[e].act[k].a = 1; p.ev[e].act[k].b = 3; p.ev[e].act[k].c = 2;
    e = st_project_add_event(&p, ST_OWN_MAP, 1, ST_TRIG_BUTTON);        /* LEFT: stop the rain and the cycle */
    p.ev[e].param = 4;
    k = add_act(&p, e, ST_ACT_STOP_PARTICLES);
    k = add_act(&p, e, ST_ACT_CYCLE);
    p.ev[e].act[k].c = 0;
    char *lua = st_events_lua(&p, -1, 0);
    CHECK(lua && strstr(lua, "if game.player then game.particles(\"smoke\", game.player, 0, -4) end") &&
          strstr(lua, "game.particles(\"sparkle\", 120, 100)") && strstr(lua, "game.flash(1, 0.5)") && strstr(lua, "game.fade_out(0.5, 0)") &&
          strstr(lua, "game.fade_in(0.3)") && strstr(lua, "game.cycle(1, 3, 2)") && strstr(lua, "game.stop_particles()") &&
          strstr(lua, "game.cycle_stop()"), "the events as Lua");
    free(lua);
    char dir[700], cart[800], err[300], notes[400], path[900];
    snprintf(dir, sizeof dir, "%s/effects.kbproj", tmp);
    snprintf(cart, sizeof cart, "%s/effects_cart", tmp);
    CHECK(st_project_save(&p, dir, err, sizeof err), "saved: %s", err);
    st_project q;
    memset(&q, 0, sizeof q);
    CHECK(st_project_load(&q, dir, err, sizeof err) && st_project_equal(&p, &q), "particles and map effects read back the same: %s", err);
    st_project_free(&q);
    CHECK(st_project_export(&p, dir, cart, true, notes, sizeof notes, err, sizeof err), "exported: %s", err);
    snprintf(path, sizeof path, "%s/game.lua", cart);
    size_t n = 0;
    char *g = slurp(path, &n);
    CHECK(g && strstr(g, "transition = \"iris\", trans_colour = 4, trans_frames = 18") && strstr(g, "weather = \"rain\"") &&
          strstr(g, "[\"sparkle\"] = { kind = \"burst\", count = 60"), "game.lua has the effects");
    {   /* the game gets the preview's numbers */
        kb_particle_cfg rc = st_pfx_cfg(&p.pfx[rn]);
        char want[200];
        snprintf(want, sizeof want, "speed_min = %.6f, speed_max = %.6f", (double)rc.speed_min, (double)rc.speed_max);
        CHECK(g && strstr(g, want), "the rain's speeds as the preview has them: %s", want);
    }
    free(g);
    const uint32_t *pal = p.pal[0].c;
    st_play *pl = st_play_open(cart, NULL, err, sizeof err);
    CHECK(pl != NULL, "plays: %s", err);
    if (pl) {
        steps(pl, 40, 0);
        CHECK(count_rgb(pl, pal[2]) > 3, "smoke rises from the player (%d pixels)", count_rgb(pl, pal[2]));
        CHECK(count_rgb_in(pl, pal[4], 100, 80, 140, 120) == 0, "no sparkle yet");
        steps(pl, 1, KB_BTN_MASK(KB_BTN_A));
        steps(pl, 3, 0);
        int sparkle = count_rgb_in(pl, pal[4], 100, 80, 140, 120);
        CHECK(sparkle > 20 && count_rgb_in(pl, pal[4], 0, 0, 240, 80) == 0, "A: a sparkle where the event says, not above it (%d pixels)", sparkle);
        steps(pl, 70, 0);
        CHECK(count_rgb_in(pl, pal[4], 90, 70, 150, 130) == 0, "gone after its second");
        CHECK(log_has(pl, "no particles called \"nope\""), "a wrong name in Lua is named in the log");
        /* B: the circle closes in white, the map changes behind it, and it opens */
        steps(pl, 1, KB_BTN_MASK(KB_BTN_B));
        steps(pl, 9, 0);
        int half = count_rgb(pl, pal[4]);
        char ans[2000];
        CHECK(half > 5000 && half < 240 * 240 && st_play_ask(pl, "watch", ans, sizeof ans) && strstr(ans, "Map\tOne"),
              "halfway out the circle covers part of the screen, still on map One (%d pixels)", half);
        steps(pl, 9, 0);
        CHECK(count_rgb(pl, pal[4]) > 240 * 240 * 95 / 100, "then all of it");
        steps(pl, 18, 0);
        CHECK(st_play_ask(pl, "watch", ans, sizeof ans) && strstr(ans, "Map\tTwo"), "and opens on map Two");
        CHECK(count_rgb(pl, pal[2]) == 0, "the smoke stayed on map One");
        /* the flash (slot 1, half a second) was there as the map started, and fades */
        steps(pl, 40, 0);
        CHECK(count_rgb(pl, pal[1]) == 0, "the flash has faded");
        CHECK(count_rgb(pl, pal[3]) > 10, "rain over map Two (%d pixels)", count_rgb(pl, pal[3]));
        /* SELECT: every colour fades to slot 0's; UP: back */
        steps(pl, 1, KB_BTN_MASK(KB_BTN_SELECT));
        steps(pl, 35, 0);
        CHECK(count_rgb(pl, pal[0]) == 240 * 240, "faded out: the whole screen is slot 0's colour");
        steps(pl, 1, KB_BTN_MASK(KB_BTN_UP));
        steps(pl, 25, 0);
        CHECK(count_rgb(pl, pal[3]) > 10 && count_rgb(pl, pal[0]) < 240 * 240, "faded back in: the rain shows again");
        /* DOWN: slots 1 to 3 turn round, so the rain shows in their colours by turns */
        CHECK(count_rgb(pl, pal[1]) == 0 && count_rgb(pl, pal[2]) == 0, "nothing in slots 1 and 2 yet");
        steps(pl, 1, KB_BTN_MASK(KB_BTN_DOWN));
        int seen1 = 0, seen2 = 0;
        for (int i = 0; i < 8; i++) { steps(pl, 1, 0); seen1 += count_rgb(pl, pal[1]) > 0; seen2 += count_rgb(pl, pal[2]) > 0; }
        CHECK(seen1 > 0 && seen2 > 0, "cycling: the rain in slot 1's colour, then slot 2's (%d, %d frames)", seen1, seen2);
        /* LEFT: the rain stops (what is falling falls on) and the colours go back */
        steps(pl, 1, KB_BTN_MASK(KB_BTN_LEFT));
        steps(pl, 2, 0);
        CHECK(count_rgb(pl, pal[3]) > 0, "the rain already falling falls on");
        CHECK(count_rgb(pl, pal[1]) + count_rgb(pl, pal[2]) == 0, "in its own colour again: stopping the cycles puts the colours back");
        steps(pl, 120, 0);
        CHECK(count_rgb(pl, pal[1]) + count_rgb(pl, pal[2]) + count_rgb(pl, pal[3]) == 0, "then none, and no cycling");
        CHECK(!st_play_failed(pl), "no error: %s", st_play_error(pl) ? st_play_error(pl) : "");
        st_play_close(pl);
    }
    st_project_free(&p);
}

/* ------------------------------------------------------------------ the HUD */
/* a game whose HUD has one of everything, on a plain map with a few walls */
static void hud_project(st_project *p) {
    st_project_init(p, "Hud Game");
    int ts = st_project_add_tileset(p, "tiles", 16);
    p->ts[ts].solid[0] = 1;
    int m = st_project_add_map(p, "Room", 30, 15, ts);
    p->map[m].bg = 1;
    for (int x = 0; x < 30; x++) { p->map[m].cells[1][14 * 30 + x] = 1; p->map[m].cells[1][x] = 1; }
    for (int y = 4; y < 10; y++) p->map[m].cells[1][y * 30 + 12] = 1;
    int spr = st_project_add_sprite(p, "hero", 8, 8);
    int heart = st_project_add_sprite(p, "heart", 7, 6);
    for (int i = 0; i < 42; i++) p->spr[heart].px[i] = (uint8_t)((i % 7 + i / 7) % 3 ? 3 : ST_CLEAR);
    int empty = st_project_add_sprite(p, "empty heart", 7, 6);
    for (int i = 0; i < 42; i++) p->spr[empty].px[i] = (uint8_t)(i % 7 == 0 || i % 7 == 6 ? 2 : ST_CLEAR);
    int o = st_project_add_objtype(p, "hero", ST_BEH_TOPDOWN);
    p->obj[o].sprite = spr;
    st_map_add_instance(&p->map[m], o, 120, 200);
    int coin = st_project_add_objtype(p, "coin", ST_BEH_COLLECTIBLE);
    st_map_add_instance(&p->map[m], coin, 300, 100);
    st_map_add_instance(&p->map[m], coin, 330, 100);
    st_project_add_var(p, "health", 7);
    st_project_add_var(p, "key", 0);
    p->menus.lives = 3;
    p->look.font = ST_FONT_SANS;
    st_hud_make_custom(p);   /* score, lives */
    int i = st_hud_add(p, ST_HUD_TEXT);
    p->hud.item[i].x = 150; p->hud.item[i].y = 4; p->hud.item[i].edge = 0;
    snprintf(p->hud.item[i].text, ST_TEXT_MAX, "ROOM 1");
    i = st_hud_add(p, ST_HUD_NUMBER);   /* a timer, in the game's font */
    snprintf(p->hud.item[i].name, ST_NAME_MAX, "timer");
    snprintf(p->hud.item[i].text, ST_TEXT_MAX, "TIME ");
    p->hud.item[i].value = ST_HV_MAP_TIME; p->hud.item[i].clock = true; p->hud.item[i].game_font = true;
    p->hud.item[i].x = 150; p->hud.item[i].y = 16;
    i = st_hud_add(p, ST_HUD_NUMBER);   /* coins left, three digits, twice as big */
    snprintf(p->hud.item[i].text, ST_TEXT_MAX, "LEFT ");
    p->hud.item[i].value = ST_HV_LEFT; p->hud.item[i].digits = 3; p->hud.item[i].scale = 2;
    p->hud.item[i].x = 4; p->hud.item[i].y = 200;
    i = st_hud_add(p, ST_HUD_BAR);      /* health out of 10 */
    snprintf(p->hud.item[i].name, ST_NAME_MAX, "health bar");
    p->hud.item[i].x = 60; p->hud.item[i].y = 30; p->hud.item[i].w = 50;
    i = st_hud_add(p, ST_HUD_ICONS);    /* lives as hearts, five places */
    p->hud.item[i].sprite = heart; p->hud.item[i].sprite2 = empty; p->hud.item[i].max = 5;
    p->hud.item[i].x = 4; p->hud.item[i].y = 40;
    i = st_hud_add(p, ST_HUD_PICTURE);  /* the key, only once it is found */
    snprintf(p->hud.item[i].name, ST_NAME_MAX, "key icon");
    p->hud.item[i].sprite = heart; p->hud.item[i].x = 120; p->hud.item[i].y = 40;
    snprintf(p->hud.item[i].cond_var, ST_NAME_MAX, "key");
    p->hud.item[i].cond_op = ST_OP_EQ; p->hud.item[i].cond_val = 1;
    i = st_hud_add(p, ST_HUD_MINIMAP);
    p->hud.item[i].x = 170; p->hud.item[i].y = 160; p->hud.item[i].w = 60; p->hud.item[i].h = 40;
    int e = st_project_add_event(p, ST_OWN_MAP, m, ST_TRIG_BUTTON);   /* A: a script hides the key icon */
    p->ev[e].param = 0;
    int k = st_event_add_action(&p->ev[e], ST_ACT_LUA);
    snprintf(p->ev[e].act[k].text, ST_TEXT_MAX, "game.hud_show(\"key icon\", false)");
}

static void test_hud(void) {
    st_project p;
    st_project_init(&p, "Hud");
    CHECK(!p.hud.custom && p.hud.n == 0, "a new project has the automatic HUD");
    p.menus.lives = 2;
    st_project_add_var(&p, "gems", 0);
    p.var[0].show = true;
    st_project_add_var(&p, "secret", 0);
    st_hud_make_custom(&p);
    CHECK(p.hud.custom && p.hud.n == 3 && p.hud.item[0].value == ST_HV_SCORE && p.hud.item[1].value == ST_HV_LIVES &&
          p.hud.item[2].value == ST_HV_VAR && !strcmp(p.hud.item[2].var, "gems") && !strcmp(p.hud.item[2].text, "GEMS ") &&
          p.hud.item[2].y == 24, "making your own starts as the automatic one: score, lives, gems");
    for (int k = 0; k < ST_HUD_KIND_COUNT; k++) {
        int i = st_hud_add(&p, k);
        st_hud c = p.hud.item[i];
        st_hud_clamp(&c);
        CHECK(i >= 0 && p.hud.item[i].kind == k && st_hud_equal(&c, &p.hud.item[i]), "a new %s is in range", st_hud_kind_names[k]);
    }
    CHECK(strcmp(p.hud.item[3].name, p.hud.item[4].name) && st_hud_duplicate(&p, 3) == 9 && !strcmp(p.hud.item[9].name, "words 2") &&
          p.hud.item[9].y == p.hud.item[3].y + 12, "names are different; a copy is a little lower");
    st_hud_move(&p, 9, -1);
    CHECK(!strcmp(p.hud.item[8].name, "words 2"), "moved earlier");
    st_hud_delete(&p, 8);
    CHECK(p.hud.n == 9, "deleted");
    while (st_hud_add(&p, ST_HUD_TEXT) >= 0) {}
    CHECK(p.hud.n == ST_MAX_HUD, "up to %d items", ST_MAX_HUD);
    while (p.hud.n > 9) st_hud_delete(&p, p.hud.n - 1);
    snprintf(p.hud.item[5].cond_var, ST_NAME_MAX, "secret");
    snprintf(p.var[0].name, ST_NAME_MAX, "jewels");
    st_project_rename_var_refs(&p, "gems", "jewels");
    snprintf(p.var[1].name, ST_NAME_MAX, "hidden");
    st_project_rename_var_refs(&p, "secret", "hidden");
    CHECK(!strcmp(p.hud.item[2].var, "jewels") && !strcmp(p.hud.item[5].cond_var, "hidden"), "a variable's rename is followed");
    /* values and words */
    st_hud_now now;
    st_hud_start(&p, -1, &now);
    now.score = 42; now.map_secs = 125;
    st_hud h;
    memset(&h, 0, sizeof h);
    h.kind = ST_HUD_NUMBER;
    snprintf(h.text, sizeof h.text, "S ");
    char w[64];
    st_hud_words(&p, &h, &now, w, sizeof w);
    CHECK(!strcmp(w, "S 42"), "a number: %s", w);
    h.digits = 5;
    st_hud_words(&p, &h, &now, w, sizeof w);
    CHECK(!strcmp(w, "S 00042"), "five digits: %s", w);
    now.score = -7;
    st_hud_words(&p, &h, &now, w, sizeof w);
    CHECK(!strcmp(w, "S -00007"), "below 0: %s", w);
    h.value = ST_HV_MAP_TIME; h.clock = true;
    st_hud_words(&p, &h, &now, w, sizeof w);
    CHECK(!strcmp(w, "S 2:05"), "a clock: %s", w);
    CHECK(now.lives == 2, "lives as the game starts");
    st_project_free(&p);

    /* the game: everything drawn, and the editor's preview the same pixels */
    hud_project(&p);
    char dir[700], cart[800], err[300], notes[400];
    snprintf(dir, sizeof dir, "%s/hud.kbproj", tmp);
    snprintf(cart, sizeof cart, "%s/hud_cart", tmp);
    CHECK(st_project_save(&p, dir, err, sizeof err), "saved: %s", err);
    st_project q;
    memset(&q, 0, sizeof q);
    CHECK(st_project_load(&q, dir, err, sizeof err) && st_project_equal(&p, &q), "the HUD reads back the same: %s", err);
    /* a sprite deleted: the HUD's sprites follow */
    st_project_delete_sprite(&q, 0);
    CHECK(q.hud.item[6].sprite == 0 && q.hud.item[6].sprite2 == 1, "a sprite deleted before them: the icons' numbers follow");
    st_project_delete_sprite(&q, 0);
    CHECK(q.hud.item[6].sprite == -1 && q.hud.item[6].sprite2 == 0 && q.hud.item[7].sprite == -1, "their sprite deleted: none");
    st_project_free(&q);
    CHECK(st_project_export(&p, dir, cart, true, notes, sizeof notes, err, sizeof err), "exported: %s", err);
    st_play *pl = st_play_open(cart, NULL, err, sizeof err);
    CHECK(pl != NULL, "plays: %s", err);
    if (pl) {
        steps(pl, 2, 0);
        /* the preview: the same screen drawn by st_hud_draw */
        static uint8_t pix[240 * 240];
        kb_surface s;
        kb_surface_wrap(&s, pix, 240, 240, 240);
        kb_draw_state_push();
        kb_draw_state_reset();
        kb_target(&s);
        st_talk_backdrop(&p);
        st_hud_now now2;
        st_hud_start(&p, 0, &now2);
        st_hud_draw(&p, &now2);
        kb_draw_state_pop();
        const uint32_t *pal = p.pal[p.map[0].pal].c;
        int differ = 0, hud_px = 0, first = -1;
        for (int y = 0; y < 240; y++)
            for (int x = 0; x < 240; x++) {
                if (x >= 110 && x < 136 && y >= 186 && y < 206) continue;   /* the player's sprite */
                uint32_t want = pal[pix[y * 240 + x]] & 0xFFFFFF, got = pl->argb[y * 240 + x] & 0xFFFFFF;
                if (want != got) { differ++; if (first < 0) first = y * 240 + x; }
                hud_px += pix[y * 240 + x] != 1;
            }
        CHECK(differ == 0 && hud_px > 400, "the editor's preview is the game's screen, pixel for pixel (%d differ, first at %d, %d)", differ,
              first % 240, first / 240);
        /* the parts: the key icon hidden, five heart places (three full), a bar 7/10 full, the mini-map */
        CHECK(count_rgb_in(pl, pal[3], 120, 40, 128, 46) == 0, "the key icon is hidden while key is 0");
        CHECK(count_rgb_in(pl, pal[3], 4, 40, 4 + 3 * 9, 46) > 20 && count_rgb_in(pl, pal[3], 4 + 3 * 9, 40, 4 + 5 * 9, 46) == 0 &&
              count_rgb_in(pl, pal[2], 4 + 3 * 9, 40, 4 + 5 * 9, 46) > 6, "three hearts full, two empty");
        CHECK(count_rgb_in(pl, pal[3], 60, 30, 95, 36) == 35 * 6 && count_rgb_in(pl, pal[3], 95, 30, 110, 36) == 0, "health 7 of 10: 35 of 50 pixels");
        CHECK(count_rgb_in(pl, pal[3], 170, 160, 230, 200) > 60 && count_rgb_in(pl, pal[4], 170, 160, 230, 200) == 9,
              "the mini-map: the walls and a 3×3 player dot");
        /* the game moves on: the timer, coins collected, the key found, a script hiding an item */
        static char out[2000];
        snprintf(out, sizeof out, "restore mode\tmap\nmap\tRoom\t1\nplayer\t300\t100\nvar\tkey\t1\nvar\thealth\t2");
        st_play_ask(pl, out, NULL, 0);
        steps(pl, 130, 0);
        CHECK(count_rgb_in(pl, pal[3], 120, 40, 128, 46) > 20, "key = 1: the key icon shows");
        CHECK(count_rgb_in(pl, pal[3], 60, 30, 70, 36) == 60 && count_rgb_in(pl, pal[3], 70, 30, 110, 36) == 0, "health 2: 10 pixels of the bar");
        {
            st_hud_now n3;
            st_hud_start(&p, 0, &n3);
            n3.map_secs = 2; n3.left = 1;
            char t1[64], t2[64];
            st_hud_words(&p, &p.hud.item[3], &n3, t1, sizeof t1);
            st_hud_words(&p, &p.hud.item[4], &n3, t2, sizeof t2);
            CHECK(!strcmp(t1, "TIME 0:02") && !strcmp(t2, "LEFT 001"), "%s, %s", t1, t2);
            /* draw those two as the editor would, and compare with the game's corner */
            static uint8_t pix2[240 * 240];
            kb_surface s2;
            kb_surface_wrap(&s2, pix2, 240, 240, 240);
            kb_draw_state_push();
            kb_draw_state_reset();
            kb_target(&s2);
            kb_cls(1);
            st_hud_draw(&p, &n3);
            kb_draw_state_pop();
            int bad = 0;
            for (int y = 16; y < 26; y++) for (int x = 150; x < 200; x++) bad += (pal[pix2[y * 240 + x]] & 0xFFFFFF) != (pl->argb[y * 240 + x] & 0xFFFFFF);
            for (int y = 200; y < 214; y++) for (int x = 4; x < 120; x++) bad += (pal[pix2[y * 240 + x]] & 0xFFFFFF) != (pl->argb[y * 240 + x] & 0xFFFFFF);
            CHECK(bad == 0, "after two seconds and a coin: TIME 0:02 and LEFT 001 as the editor draws them (%d differ)", bad);
        }
        steps(pl, 1, KB_BTN_MASK(KB_BTN_A));
        steps(pl, 2, 0);
        CHECK(count_rgb_in(pl, pal[3], 120, 40, 128, 46) == 0, "game.hud_show(\"key icon\", false) hides it");
        CHECK(!st_play_failed(pl), "no error: %s", st_play_error(pl) ? st_play_error(pl) : "");
        st_play_close(pl);
    }
    st_project_free(&p);
}

static void test_ui_effects(void) {
    char projects[700];
    snprintf(projects, sizeof projects, "%s/projects13", tmp);
    app = st_app_create(fonts, 1.0f, projects);
    if (!app) return;
    clock_s = 800;
    frame();
    CHECK(st_app_new_project(app, "Sparks"), "project");
    st_app_tab(app, ST_TAB_ART);
    frames(2);
    CHECK(click("+ Particles") && app->proj.npfx == 1 && app->view == ST_VIEW_PARTICLES && !strcmp(app->proj.pfx[0].name, "sparkle"),
          "Art tab → + Particles: a sparkle");
    frames(20);
    CHECK(app->pfx_ps && app->pfx_ps->count > 0 && st_ui_find(app->ui, "Particles preview", NULL), "its preview runs on the engine's particles");
    /* the preview is the engine's drawing: some of the picture is the sparkle's colours */
    CHECK(click("Explosion##pfxp") && app->proj.pfx[0].count == 40 && app->proj.pfx[0].size == 2, "Start from: Explosion");
    CHECK(click("Undo") && app->proj.pfx[0].count == 16 && click("Redo") && app->proj.pfx[0].count == 40, "undo and redo");
    CHECK(click("A stream##pfxk") && app->proj.pfx[0].kind == ST_PFX_STREAM && st_ui_find(app->ui, "pfx rate", NULL) &&
          st_ui_find(app->ui, "pfx duration", NULL) && !st_ui_find(app->ui, "pfx count", NULL), "a stream: particles a second, and for how long");
    CHECK(click("pfx rate"), "its rate");
    clear_field();
    type("120");
    key(MU_KEY_RETURN);
    CHECK(app->proj.pfx[0].rate == 120, "120 a second (%d)", app->proj.pfx[0].rate);
    frames(30);
    int streaming = app->pfx_ps->count;
    CHECK(streaming > 30, "the preview streams (%d flying)", streaming);
    CHECK(click("pfx speed max"), "the top speed");
    clear_field();
    type("5");
    key(MU_KEY_RETURN);
    CHECK(app->proj.pfx[0].speed_max == app->proj.pfx[0].speed_min, "a top speed under the lowest is raised to it (%d, %d)",
          app->proj.pfx[0].speed_min, app->proj.pfx[0].speed_max);
    CHECK(click("Particle colour 2 1") && app->proj.pfx[0].colors[1] == 1, "the second colour is slot 1");
    CHECK(click("- Colour##pfx") && app->proj.pfx[0].ncolors == 3, "one colour fewer");
    CHECK(click("+ Colour##pfx") && app->proj.pfx[0].ncolors == 4, "and one more");
    st_pfx before = app->proj.pfx[0];
    CHECK(click("Mutate##pfx") && !st_pfx_equal(&before, &app->proj.pfx[0]), "Mutate changes it");
    CHECK(click("Undo") && st_pfx_equal(&before, &app->proj.pfx[0]), "Undo brings it back");
    st_rect r;
    st_ui_find(app->ui, "Particles preview", &r);
    press_at(r.x + r.w / 8, r.y + r.h / 8);
    CHECK(app->pfx_x < 50 && app->pfx_y < 50, "a click on the preview moves where they start (%.0f, %.0f)", (double)app->pfx_x, (double)app->pfx_y);
    if (getenv("KB_STUDIO_SHOT")) {
        frames(10);
        char shot[800];
        snprintf(shot, sizeof shot, "%s.particles.png", getenv("KB_STUDIO_SHOT"));
        kb_png_write(shot, app->canvas.px, app->canvas.w, app->canvas.h);
    }
    CHECK(click("Weather##pfxk") && app->proj.pfx[0].kind == ST_PFX_WEATHER, "weather");
    CHECK(click("Preview background 4") && app->pfx_bg == 4, "the preview's background");
    /* a map uses it, and follows a rename */
    int ts = st_project_add_tileset(&app->proj, "tiles", 16);
    st_project_add_map(&app->proj, "Field", 15, 15, ts);
    CHECK(click("Particles name"), "its name");
    clear_field();
    type("drizzle");
    key(MU_KEY_RETURN);
    CHECK(!strcmp(app->proj.pfx[0].name, "drizzle"), "renamed: %s", app->proj.pfx[0].name);
    st_app_tab(app, ST_TAB_WORLD);
    frames(2);
    CHECK(click("Map settings"), "the map's settings");
    CHECK(click("Arriving: None (at once)##maptrans") && click("Circle##trans4") && app->proj.map[0].trans == ST_TRANS_IRIS &&
          app->proj.map[0].trans_time == 4, "a map arrives with a circle, 0.4 seconds each way");
    CHECK(click("Transition colour 2") && app->proj.map[0].trans_colour == 2, "in slot 2's colour");
    CHECK(click("Particles: (none)##mapweather") && click("drizzle##mapw0") && !strcmp(app->proj.map[0].weather, "drizzle"), "its particles: drizzle");
    if (getenv("KB_STUDIO_SHOT")) {
        frames(10);
        char shot[800];
        snprintf(shot, sizeof shot, "%s.mapfx.png", getenv("KB_STUDIO_SHOT"));
        kb_png_write(shot, app->canvas.px, app->canvas.w, app->canvas.h);
    }
    st_app_tab(app, ST_TAB_ART);
    frames(2);
    CHECK(click("drizzle  (weather)##pfx0") && click("Particles name"), "rename again");
    clear_field();
    type("rain");
    key(MU_KEY_RETURN);
    CHECK(!strcmp(app->proj.map[0].weather, "rain"), "the map follows the rename: %s", app->proj.map[0].weather);
    /* an event that shows them, flashes, fades and cycles */
    st_app_events(app, ST_OWN_GAME, 0);
    frames(2);
    CHECK(click("+ Event") && click("When the game starts##newtrig0") && app->proj.nev == 1, "a game event");
    CHECK(click("+ Action##evadd0") && click("Show particles##addk21") && app->proj.ev[0].act[0].kind == ST_ACT_PARTICLES, "Show particles");
    CHECK(click("(choose particles)##ev0_a0_ref") && click("rain##refi0") && !strcmp(app->proj.ev[0].act[0].ref, "rain"), "which: rain");
    frames(2);
    CHECK(!st_ui_find(app->ui, "at the player##ev0_a0_where", NULL), "weather has no place to choose");
    st_project_add_pfx(&app->proj, "puff", ST_PFXP_DUST);
    frames(2);
    CHECK(click("rain##ev0_a0_ref") && click("puff##refi1") && click("at the player##ev0_a0_where") && app->proj.ev[0].act[0].c == 1,
          "a burst: at the player, or at a place");
    CHECK(click("puff##ev0_a0_ref") && click("rain##refi0"), "back to the rain");
    CHECK(click("+ Action##evadd0") && click("Flash the screen##addk23") && click("ev0_a1 colour 2") && app->proj.ev[0].act[1].a == 2,
          "Flash the screen in slot 2");
    CHECK(click("+ Action##evadd0") && click("Fade the screen##addk24") && click("out to##ev0_a2_fade") && app->proj.ev[0].act[2].a == 1,
          "Fade the screen back in");
    CHECK(click("+ Action##evadd0") && click("Cycle colours##addk25") && app->proj.ev[0].act[3].c == 8, "Cycle colours");
    if (getenv("KB_STUDIO_SHOT")) {
        frames(4);
        char shot[800];
        snprintf(shot, sizeof shot, "%s.fxevents.png", getenv("KB_STUDIO_SHOT"));
        kb_png_write(shot, app->canvas.px, app->canvas.w, app->canvas.h);
    }
    CHECK(click("+ Action##evadd0") && click("Stop particles##addk22") && click("(all of them)##ev0_a4_ref") && click("rain##refi1") &&
          !strcmp(app->proj.ev[0].act[4].ref, "rain"), "Stop particles: rain");
    char *lua = st_events_lua(&app->proj, ST_OWN_GAME, 0);
    CHECK(lua && strstr(lua, "game.particles(\"rain\")   -- weather") && strstr(lua, "game.flash(2, 0.2)") && strstr(lua, "game.fade_in(0.5)") &&
          strstr(lua, "game.cycle(1, 3, 8)") && strstr(lua, "game.stop_particles(\"rain\")"), "and as Lua");
    free(lua);
    /* deleting the effect clears what used it */
    st_app_tab(app, ST_TAB_ART);
    frames(2);
    CHECK(click("rain  (weather)##pfx0") && click_seen("Delete particles") && app->proj.npfx == 1 && !app->proj.map[0].weather[0] &&
          !app->proj.ev[0].act[0].ref[0], "deleted: the map and the action no longer name it");
    CHECK(click("Undo") && app->proj.npfx == 2 && !strcmp(app->proj.map[0].weather, "rain"), "undo brings it all back");
    char dir[1100];
    snprintf(dir, sizeof dir, "%s", app->dir);
    st_project kept;
    st_project_copy(&kept, &app->proj);
    CHECK(st_app_save(app) && st_app_open(app, dir) && st_project_equal(&kept, &app->proj), "saved and opened again, the same");
    st_project_free(&kept);
    st_app_destroy(app);
}

static void test_ui_hud(void) {
    char projects[700];
    snprintf(projects, sizeof projects, "%s/projects14", tmp);
    app = st_app_create(fonts, 1.0f, projects);
    if (!app) return;
    clock_s = 900;
    frame();
    CHECK(st_app_new_project(app, "Overlay"), "project");
    st_project_add_var(&app->proj, "health", 5);
    st_project_add_var(&app->proj, "key", 0);
    app->proj.var[0].show = true;
    int ts = st_project_add_tileset(&app->proj, "tiles", 16);
    st_project_add_map(&app->proj, "Field", 15, 15, ts);
    st_project_add_sprite(&app->proj, "heart", 8, 8);
    st_app_tab(app, ST_TAB_GAME);
    frames(2);
    CHECK(click("HUD (automatic)") && app->view == ST_VIEW_HUD && st_ui_find(app->ui, "HUD preview", NULL), "Game tab → HUD: the automatic one, previewed");
    CHECK(click("Make my own HUD") && app->proj.hud.custom && app->proj.hud.n == 2 && !strcmp(app->proj.hud.item[1].var, "health"),
          "Make my own HUD: the score and health, as before");
    CHECK(click("Undo") && !app->proj.hud.custom && click("Redo") && app->proj.hud.custom, "undo and redo");
    CHECK(click("+ Bar##hudadd") && app->proj.hud.n == 3 && app->sel_hud == 2 && app->proj.hud.item[2].kind == ST_HUD_BAR &&
          !strcmp(app->proj.hud.item[2].var, "health"), "+ Bar: health, chosen");
    /* drag it on the preview */
    st_rect r;
    st_ui_find(app->ui, "HUD preview", &r);
    st_hud *b = &app->proj.hud.item[2];
    int x0 = r.x + (b->x + 5) * r.w / 240, y0 = r.y + (b->y + 2) * r.h / 240;
    drag(x0, y0, x0 + 40 * r.w / 240, y0 + 100 * r.h / 240);
    b = &app->proj.hud.item[2];
    CHECK(abs(b->x - 44) <= 1 && abs(b->y - (4 + 24 + 100)) <= 1, "dragged 40 right and 100 down (%d, %d)", b->x, b->y);
    CHECK(click("Undo") && app->proj.hud.item[2].x == 4 && click("Redo"), "the drag is one undo step");
    /* clicking another item on the preview chooses it */
    st_hud *sc = &app->proj.hud.item[0];
    press_at(r.x + (sc->x + 3) * r.w / 240, r.y + (sc->y + 3) * r.h / 240);
    CHECK(app->sel_hud == 0, "a click on the score chooses it");
    CHECK(click("HUD digits"), "its digits");
    clear_field();
    type("6");
    key(MU_KEY_RETURN);
    CHECK(app->proj.hud.item[0].digits == 6, "six digits");
    CHECK(click("HUD shadow 0") && app->proj.hud.item[0].edge == 0 && click("none##HUD shadow") && app->proj.hud.item[0].edge == -1, "a shadow, and none");
    CHECK(click("The score##hudvalue") && click("Seconds on this map##hudv3") && app->proj.hud.item[0].value == ST_HV_MAP_TIME, "it shows the time");
    CHECK(click("As a clock: off##hud") && app->proj.hud.item[0].clock, "as a clock");
    /* the bar: shown only when key is 1; try values in the preview */
    CHECK(click("bar  (Bar)##hudi2"), "choose the bar");
    frames(1);
    CHECK(click("always##hudif") && click("key##hudc4") && !strcmp(app->proj.hud.item[2].cond_var, "key"), "shown only if key ...");
    CHECK(click("HUD condition value"), "... is");
    clear_field();
    type("1");
    key(MU_KEY_RETURN);
    CHECK(app->proj.hud.item[2].cond_val == 1, "... 1");
    CHECK(click("HUD try"), "try a value");
    clear_field();
    type("9");
    key(MU_KEY_RETURN);
    CHECK(app->hud_try.vars[0] == 9 && app->proj.hud.item[2].cond_val == 1, "the preview's health is 9, the project unchanged");
    CHECK(st_ui_find(app->ui, "bar  (Bar)  - hidden now##hudi2", NULL), "the list says the bar is hidden now (key is 0)");
    CHECK(click("HUD ink 2"), "the bar's colour");
    CHECK(app->proj.hud.item[2].ink == 2, "slot 2");
    /* icons from a sprite, copy, order, delete */
    CHECK(click("+ Icons##hudadd") && app->proj.hud.item[3].sprite == 0, "icons start with the first sprite");
    CHECK(click("Copy##hud") && app->proj.hud.n == 5 && app->sel_hud == 4, "a copy");
    CHECK(click("Up##hud") && app->sel_hud == 3 && click("Delete##hud") && app->proj.hud.n == 4, "moved up, deleted");
    CHECK(click("+ Mini-map##hudadd") && app->proj.hud.item[4].kind == ST_HUD_MINIMAP && click("HUD edge 1") && app->proj.hud.item[4].edge == 1,
          "a mini-map, its player dot in slot 1");
    if (getenv("KB_STUDIO_SHOT")) {
        frames(4);
        char shot[800];
        snprintf(shot, sizeof shot, "%s.hud.png", getenv("KB_STUDIO_SHOT"));
        kb_png_write(shot, app->canvas.px, app->canvas.w, app->canvas.h);
    }
    st_app_show(app, ST_VIEW_VARS);
    frames(2);
    int before = app->proj.hud.n;
    CHECK(click("On the HUD: no##varshow1") && app->proj.hud.n == before + 1 && !strcmp(app->proj.hud.item[before].var, "key") &&
          !strcmp(app->proj.hud.item[before].text, "KEY "), "Variables: key on the HUD adds an item showing it");
    CHECK(click("On the HUD: yes##varshow1") && app->proj.hud.n == before, "and takes it away");
    char dir[1100];
    snprintf(dir, sizeof dir, "%s", app->dir);
    st_project kept;
    st_project_copy(&kept, &app->proj);
    CHECK(st_app_save(app) && st_app_open(app, dir) && st_project_equal(&kept, &app->proj), "saved and opened again, the same");
    st_project_free(&kept);
    st_app_show(app, ST_VIEW_HUD);
    frames(2);
    CHECK(click("Use the automatic HUD again") && !app->proj.hud.custom, "back to the automatic HUD");
    st_app_destroy(app);
}

/* ------------------------------------------------------------------ cutscenes */
static const char *watch_value(st_play *pl, const char *key, char *out, int cap) {
    static char ans[4000];
    out[0] = 0;
    if (!st_play_ask(pl, "watch", ans, sizeof ans)) return out;
    char *line = ans;
    while (line && *line) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = 0;
        char *t1 = strchr(line, '\t'), *t2 = t1 ? strchr(t1 + 1, '\t') : NULL;
        if (t1 && t2 && (size_t)(t2 - t1 - 1) == strlen(key) && !strncmp(t1 + 1, key, strlen(key))) { snprintf(out, (size_t)cap, "%s", t2 + 1); return out; }
        line = nl ? nl + 1 : NULL;
    }
    return out;
}

/* an object's place, from "objects": the first of that type */
static bool object_at(st_play *pl, const char *type, int *x, int *y) {
    static char ans[8000];
    if (!st_play_ask(pl, "objects", ans, sizeof ans)) return false;
    char *line = ans;
    while (line && *line) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = 0;
        char ty[64];
        int i, xx, yy;
        if (sscanf(line, "%d\t%63[^\t]\t%d\t%d", &i, ty, &xx, &yy) == 4 && !strcmp(ty, type)) { *x = xx; *y = yy; return true; }
        line = nl ? nl + 1 : NULL;
    }
    return false;
}

static void test_scenes(void) {
    st_project p;
    st_project_init(&p, "Scenes");
    int ts = st_project_add_tileset(&p, "tiles", 16);
    int m0 = st_project_add_map(&p, "Hall", 40, 15, ts);
    int m1 = st_project_add_map(&p, "Yard", 15, 15, ts);
    int guide = st_project_add_objtype(&p, "guide", ST_BEH_NONE);
    int cat = st_project_add_objtype(&p, "cat", ST_BEH_NONE);
    int si = st_project_add_scene(&p, "Intro", m0);
    CHECK(si == 0 && p.nscene == 1 && p.scene[0].map == m0 && p.scene[0].length == 50 && p.scene[0].bars && p.scene[0].skip,
          "a new cutscene: 5 seconds, bars, START skips");
    CHECK(st_project_add_scene(&p, "Intro", 0) < 0 && st_project_add_scene(&p, "", 0) < 0, "names are its own");
    st_scene *s = &p.scene[0];
    /* keys stay in time order, one at a time */
    CHECK(st_scene_add_key(s->cam, &s->ncam, 20, 400, 120) == 0 && st_scene_add_key(s->cam, &s->ncam, 0, 120, 120) == 0 &&
          st_scene_add_key(s->cam, &s->ncam, 10, 200, 100) == 1 && s->ncam == 3 && s->cam[2].t == 20, "camera keys in time order");
    CHECK(st_scene_add_key(s->cam, &s->ncam, 10, 210, 90) == 1 && s->ncam == 3 && s->cam[1].x == 210, "a key at the same time replaces it");
    st_scene_delete_key(s->cam, &s->ncam, 1);
    s->cam[1].smooth = true;
    double x, y;
    CHECK(st_scene_pos(s->cam, s->ncam, -5, &x, &y) && x == 120 && st_scene_pos(s->cam, s->ncam, 99, &x, &y) && x == 400,
          "before the first key: there; after the last: there");
    st_scene_pos(s->cam, s->ncam, 10, &x, &y);
    CHECK(fabs(x - 260) < 1e-9, "smooth: halfway in time is halfway there (%.3f)", x);
    st_scene_pos(s->cam, s->ncam, 5, &x, &y);
    CHECK(fabs(x - (120 + 280 * 0.15625)) < 1e-9, "a quarter of the time: 15.6%% of the way, easing in (%.3f)", x);
    s->cam[1].smooth = false;
    st_scene_pos(s->cam, s->ncam, 5, &x, &y);
    CHECK(fabs(x - 190) < 1e-9, "not smooth: a quarter of the way (%.3f)", x);
    CHECK(!st_scene_pos(s->cam, 0, 5, &x, &y), "no keys: no place");
    int cx, cy;
    st_scene_camera(&p, s, 0, 0, 0, &cx, &cy);
    CHECK(cx == 0 && cy == 0, "the camera stays inside the map (%d, %d)", cx, cy);
    st_scene_camera(&p, s, 20, 0, 0, &cx, &cy);
    CHECK(cx == 280 && cy == 0, "looking at x 400: the screen starts at 280 (%d, %d)", cx, cy);
    s->ncam = 0;
    st_scene_camera(&p, s, 0, 600, 100, &cx, &cy);
    CHECK(cx == 400, "no camera keys: on the player, kept inside (%d)", cx);
    st_scene_add_key(s->cam, &s->ncam, 0, 120, 120);
    st_scene_add_key(s->cam, &s->ncam, 20, 400, 120);
    s->cam[1].smooth = true;
    /* objects and cues */
    int g = st_scene_add_actor(s, guide);
    st_scene_add_key(s->act[g].key, &s->act[g].nkeys, 0, 300, 200);
    st_scene_add_key(s->act[g].key, &s->act[g].nkeys, 20, 200, 200);
    int c2 = st_scene_add_actor(s, cat);
    st_scene_add_key(s->act[c2].key, &s->act[c2].nkeys, 0, 100, 200);
    for (int k = 0; k < 7; k++) CHECK(st_scene_add_actor(s, cat) >= 0 || s->nact == ST_SCENE_ACTORS, "up to %d objects", ST_SCENE_ACTORS);
    while (s->nact > 2) st_scene_delete_actor(s, s->nact - 1);
    int c = st_scene_add_cue(s, 10, ST_CUE_SET_VAR);
    snprintf(s->cue[c].ref, ST_NAME_MAX, "seen");
    c = st_scene_add_cue(s, 5, ST_CUE_MESSAGE);
    snprintf(s->cue[c].text, ST_TEXT_MAX, "Welcome!");
    c = st_scene_add_cue(s, 15, ST_CUE_WAIT);
    c = st_scene_add_cue(s, 10, ST_CUE_DIALOGUE);
    CHECK(s->ncue == 4 && s->cue[0].kind == ST_CUE_MESSAGE && s->cue[1].kind == ST_CUE_SET_VAR && s->cue[2].kind == ST_CUE_DIALOGUE &&
          s->cue[3].kind == ST_CUE_WAIT && s->cue[1].a == 1, "cues in time order (a new one after others at its time)");
    st_scene_delete_cue(s, 2);
    s->length = 30;
    CHECK(st_scene_end(s) == 30, "it lasts 3 seconds");
    st_scene_add_cue(s, 45, ST_CUE_SHAKE);
    CHECK(st_scene_end(s) == 45, "a cue later than its length makes it longer");
    st_scene_delete_cue(s, s->ncue - 1);
    /* the names it uses are followed */
    int d = st_project_add_dialogue(&p, "Hello");
    c = st_scene_add_cue(s, 25, ST_CUE_DIALOGUE);
    snprintf(s->cue[c].ref, ST_NAME_MAX, "Hello");
    st_project_add_var(&p, "seen", 0);
    snprintf(p.var[0].name, ST_NAME_MAX, "noticed");
    st_project_rename_var_refs(&p, "seen", "noticed");
    st_project_rename_dialogue(&p, d, "Greeting");
    CHECK(!strcmp(s->cue[1].ref, "noticed") && !strcmp(s->cue[c].ref, "Greeting"), "renamed variables and dialogue are followed");
    st_project_delete_dialogue(&p, d);
    CHECK(!s->cue[c].ref[0], "a deleted dialogue: the cue names none");
    st_scene_delete_cue(s, c);
    st_project_add_var(&p, "seen", 0);
    st_project_add_var(&p, "done", 0);
    st_project_add_var(&p, "skipped", 0);
    /* an action plays it; renames follow, deleting clears */
    int e = st_project_add_event(&p, ST_OWN_GAME, 0, ST_TRIG_START);
    int k = st_event_add_action(&p.ev[e], ST_ACT_CUTSCENE);
    snprintf(p.ev[e].act[k].ref, ST_NAME_MAX, "Intro");
    k = st_event_add_action(&p.ev[e], ST_ACT_SET_VAR);
    snprintf(p.ev[e].act[k].ref, ST_NAME_MAX, "done");
    p.ev[e].act[k].a = 1;
    st_project_rename_scene(&p, 0, "Opening");
    CHECK(!strcmp(p.ev[e].act[0].ref, "Opening"), "a rename is followed by Play a cutscene");
    char *lua = st_events_lua(&p, -1, 0);
    CHECK(lua && strstr(lua, "game.cutscene(\"Opening\")"), "as Lua: game.cutscene");
    free(lua);
    st_project_rename_scene(&p, 0, "Intro");
    /* a deleted object or map */
    st_project q;
    st_project_copy(&q, &p);
    st_project_delete_objtype(&q, guide);
    CHECK(q.scene[0].nact == 1 && q.scene[0].act[0].obj == cat - 1, "a deleted object type leaves the cutscene; the others' numbers follow");
    st_project_delete_map(&q, m0);
    CHECK(q.scene[0].map == -1, "its map deleted: no map");
    st_project_free(&q);
    st_project_delete_map(&p, m1);
    /* round trip */
    char dir[700], cart[800], err[300], notes[400];
    snprintf(dir, sizeof dir, "%s/scenes.kbproj", tmp);
    snprintf(cart, sizeof cart, "%s/scenes_cart", tmp);
    /* a second cutscene, to skip: it sets a variable late */
    int sk = st_project_add_scene(&p, "Short", m0);
    st_scene *s2 = &p.scene[sk];
    int ga = st_scene_add_actor(s2, guide);
    st_scene_add_key(s2->act[ga].key, &s2->act[ga].nkeys, 0, 200, 200);
    st_scene_add_key(s2->act[ga].key, &s2->act[ga].nkeys, 30, 500, 200);
    c = st_scene_add_cue(s2, 25, ST_CUE_SET_VAR);
    snprintf(s2->cue[c].ref, ST_NAME_MAX, "skipped");
    s2->cue[c].a = 5;
    s2->bars = false;
    e = st_project_add_event(&p, ST_OWN_MAP, m0, ST_TRIG_BUTTON);
    p.ev[e].param = 1;   /* B */
    k = st_event_add_action(&p.ev[e], ST_ACT_CUTSCENE);
    snprintf(p.ev[e].act[k].ref, ST_NAME_MAX, "Short");
    /* the map: a column pattern, so where the camera looks shows; a player and a guide */
    p.ts[ts].ntiles = 2;
    uint8_t *tp = realloc(p.ts[ts].px, 2 * 16 * 16);
    if (tp) {
        p.ts[ts].px = tp;
        for (int i = 0; i < 2 * 256; i++) tp[i] = (uint8_t)(i < 256 ? 3 : 4);
    }
    st_map *mp = &p.map[m0];
    mp->bg = 1;
    for (int yy = 2; yy < 11; yy++)
        for (int xx = 0; xx < 40; xx++) mp->cells[0][yy * 40 + xx] = (uint16_t)(xx % 3 == 0 ? 1 : xx % 7 == 0 ? 2 : 0);
    int hero = st_project_add_objtype(&p, "hero", ST_BEH_TOPDOWN);
    st_map_add_instance(mp, hero, 40, 200);
    st_map_add_instance(mp, guide, 300, 200);
    CHECK(st_project_save(&p, dir, err, sizeof err), "saved: %s", err);
    memset(&q, 0, sizeof q);
    CHECK(st_project_load(&q, dir, err, sizeof err) && st_project_equal(&p, &q), "cutscenes read back the same: %s", err);
    st_project_free(&q);
    CHECK(st_project_export(&p, dir, cart, true, notes, sizeof notes, err, sizeof err), "exported: %s", err);
    s = &p.scene[0];   /* (adding Short moved them) */
    st_play *pl = st_play_open(cart, NULL, err, sizeof err);
    CHECK(pl != NULL, "plays: %s", err);
    if (pl) {
        char v[200];
        steps(pl, 2, 0);
        CHECK(log_has(pl, "cutscene Intro starts") && !strcmp(watch_value(pl, "Mode", v, sizeof v), "in a cutscene"), "the game starts with the cutscene");
        /* frames 1..: the guide walks, the camera glides; both as the Studio's sums say */
        steps(pl, 58, BTN(RIGHT));
        int gx = -1, gy = -1, hx = -1, hy = -1;
        object_at(pl, "guide", &gx, &gy);
        object_at(pl, "hero", &hx, &hy);
        bool walked = false;
        for (int f = 55; f <= 65; f++) {
            st_scene_pos(s->act[g].key, s->act[g].nkeys, f / 6.0, &x, &y);
            if ((int)floor(x) == gx) walked = true;
        }
        CHECK(walked && gx > 200 && gx < 300, "the guide walks from 300 to 200 (at %d about a second in)", gx);
        CHECK(hx == 40, "the player stands still, whatever is pressed (%d)", hx);
        /* the camera: the map's columns where the Studio's camera puts them */
        const uint32_t *pal = p.pal[mp->pal].c;
        bool framed = false;
        for (int f = 55; f <= 65 && !framed; f++) {
            st_scene_camera(&p, s, f / 6.0, 40, 200, &cx, &cy);
            int bad = 0;
            for (int yy = 40; yy < 170; yy += 3)
                for (int xx = 0; xx < 240; xx++) {
                    int mx = xx + cx, my = yy + cy;
                    int col = mx / 16, row = my / 16;
                    int want = row >= 2 && row < 11 ? (col % 3 == 0 ? 3 : col % 7 == 0 ? 4 : 1) : 1;
                    bad += (pl->argb[yy * 240 + xx] & 0xFFFFFF) != (pal[want] & 0xFFFFFF);
                }
            framed = bad == 0;
        }
        CHECK(framed, "the camera looks where the Studio's sums say");
        CHECK(count_rgb_in(pl, pal[0], 0, 0, 240, 20) == 240 * 20 && count_rgb_in(pl, pal[0], 0, 220, 240, 240) > 240 * 15, "dark bars top and bottom");
        CHECK(!strcmp(watch_value(pl, "noticed", v, sizeof v), "1"), "a cue set noticed to 1 at one second");
        steps(pl, 120, 0);
        CHECK(strstr(watch_value(pl, "Cutscene", v, sizeof v), "waiting for A") != NULL, "at 1.5 seconds it waits for A: %s", v);
        CHECK(!strcmp(watch_value(pl, "done", v, sizeof v), "0"), "the event that played it waits too");
        steps(pl, 1, BTN(A));
        steps(pl, 100, 0);
        CHECK(log_has(pl, "cutscene Intro ends") && !strcmp(watch_value(pl, "done", v, sizeof v), "1") &&
              !strcmp(watch_value(pl, "Mode", v, sizeof v), "playing"), "A: it goes on to its end; the event carries on (done = 1)");
        object_at(pl, "guide", &gx, &gy);
        CHECK(gx == 200, "the guide stays where the cutscene left it (%d)", gx);
        steps(pl, 10, BTN(RIGHT));
        object_at(pl, "hero", &hx, &hy);
        CHECK(hx > 40, "the player moves again (%d)", hx);
        /* B: another, skipped with START: it ends where it would have, and its variable is set */
        steps(pl, 1, BTN(B));
        steps(pl, 10, 0);
        CHECK(log_has(pl, "cutscene Short starts"), "B plays Short");
        steps(pl, 1, BTN(START));
        steps(pl, 2, 0);
        object_at(pl, "guide", &gx, &gy);
        CHECK(log_has(pl, "cutscene Short skipped") && !strcmp(watch_value(pl, "skipped", v, sizeof v), "5") && gx == 500,
              "START skips: the variable set, the guide at its last key (%d)", gx);
        CHECK(!st_play_failed(pl), "no error: %s", st_play_error(pl) ? st_play_error(pl) : "");
        st_play_close(pl);
    }
    st_project_free(&p);
}

static void test_ui_scenes(void) {
    char projects[700];
    snprintf(projects, sizeof projects, "%s/projects15", tmp);
    app = st_app_create(fonts, 1.0f, projects);
    if (!app) return;
    clock_s = 1000;
    frame();
    CHECK(st_app_new_project(app, "Film"), "project");
    st_project *p = &app->proj;
    int ts = st_project_add_tileset(p, "tiles", 16);
    st_project_add_map(p, "Hall", 40, 15, ts);
    int spr = st_project_add_sprite(p, "guide", 8, 8);
    for (int i = 0; i < 64; i++) p->spr[spr].px[i] = 4;
    int guide = st_project_add_objtype(p, "guide", ST_BEH_NONE);
    p->obj[guide].sprite = spr;
    st_map_add_instance(&p->map[0], guide, 100, 120);
    st_project_add_dialogue(p, "Hello");
    st_app_tab(app, ST_TAB_GAME);
    frames(2);
    CHECK(click("+ Cutscene") && app->proj.nscene == 1 && app->view == ST_VIEW_SCENE && st_ui_find(app->ui, "Scene preview", NULL),
          "Game tab → + Cutscene: its page, a preview");
    CHECK(click("+ Camera key") && app->proj.scene[0].ncam == 1 && app->scene_row == 0 && app->scene_key == 0, "a camera key at 0 s");
    /* the playhead: a click on the ruler */
    st_rect ruler;
    CHECK(st_ui_find(app->ui, "Scene row -1", &ruler), "the ruler");
    press_at(ruler.x + ruler.w / 2, ruler.y + ruler.h / 2);
    double mid = app->scene_t;
    CHECK(mid > 20 && mid < 40, "a click on the ruler moves the playhead (%.1f)", mid);
    CHECK(click("+ Camera key") && app->proj.scene[0].ncam == 2 && app->scene_key == 1, "a second camera key at the playhead");
    /* drag on the preview moves the chosen key (the camera: the view follows the mouse) */
    st_rect r;
    st_ui_find(app->ui, "Scene preview", &r);
    int kx = app->proj.scene[0].cam[1].x;
    drag(r.x + r.w / 2, r.y + r.h / 2, r.x + r.w / 2 - 60 * r.w / 240, r.y + r.h / 2);
    CHECK(app->proj.scene[0].cam[1].x == kx + 60, "dragging the view left looks 60 pixels further right (%d → %d)", kx, app->proj.scene[0].cam[1].x);
    CHECK(click("Undo") && app->proj.scene[0].cam[1].x == kx && click("Redo"), "the drag is one undo step");
    CHECK(click("Smooth: off##scenekey") && app->proj.scene[0].cam[1].smooth, "smooth");
    /* an object: it starts where it is placed */
    CHECK(click("+ Object##scene") && click("guide##sceneobj0") && app->proj.scene[0].nact == 1 && app->proj.scene[0].act[0].key[0].x == 100 &&
          app->scene_row == 1, "+ Object: the guide, its first key where it stands");
    CHECK(click("+ Key here##scene") && app->proj.scene[0].act[0].nkeys == 2, "a key at the playhead");
    st_ui_find(app->ui, "Scene preview", &r);
    drag(r.x + r.w / 2, r.y + r.h / 2, r.x + r.w / 2 + 30 * r.w / 240, r.y + r.h / 2);
    CHECK(app->proj.scene[0].act[0].key[1].x == 130, "dragged on the preview: it walks to 130 (%d)", app->proj.scene[0].act[0].key[1].x);
    /* retimed by dragging along its row */
    st_rect kr;
    CHECK(st_ui_find(app->ui, "Scene key 1 1", &kr), "the key on the timeline");
    int t0 = app->proj.scene[0].act[0].key[1].t;
    drag(kr.x + kr.w / 2, kr.y + kr.h / 2, kr.x + kr.w / 2 + ruler.w / 6, kr.y + kr.h / 2);
    int t1 = app->proj.scene[0].act[0].key[1].t;
    CHECK(t1 > t0 + 3, "dragged right: later (%d → %d tenths)", t0, t1);
    /* a cue */
    press_at(ruler.x + ruler.w / 4, ruler.y + ruler.h / 2);
    CHECK(click("+ Cue##scene") && click("Show dialogue##scenecue0") && app->proj.scene[0].ncue == 1 && app->scene_cue == 0, "a dialogue cue");
    CHECK(click("(choose a dialogue)##cuedlg") && click("Hello##cuedlg0") && !strcmp(app->proj.scene[0].cue[0].ref, "Hello"), "which: Hello");
    CHECK(click("+ Cue##scene") && click("Show a message##scenecue1") && app->proj.scene[0].ncue == 2, "a message too");
    CHECK(click("Scene cue text"), "its words");
    clear_field();
    type("Look!");
    key(MU_KEY_RETURN);
    CHECK(!strcmp(app->proj.scene[0].cue[app->scene_cue].text, "Look!"), "typed");
    CHECK(click("Bars: on##scene") && !app->proj.scene[0].bars && click("Skip: START##scene") && !app->proj.scene[0].skip, "no bars, no skipping");
    /* play: the playhead moves on */
    CHECK(click("Start##scene") && app->scene_t == 0 && click("Play##scene") && app->scene_playing, "Play");
    clock_s += 1.0;
    frames(2);
    CHECK(app->scene_t > 9 && app->scene_t < 12, "a second later the playhead is at a second (%.1f)", app->scene_t);
    CHECK(click("Stop##scene") && !app->scene_playing, "Stop");
    if (getenv("KB_STUDIO_SHOT")) {
        frames(4);
        char shot[800];
        snprintf(shot, sizeof shot, "%s.scene.png", getenv("KB_STUDIO_SHOT"));
        kb_png_write(shot, app->canvas.px, app->canvas.w, app->canvas.h);
    }
    /* an event plays it; the name followed; deleting clears */
    st_app_events(app, ST_OWN_GAME, 0);
    frames(2);
    CHECK(click("+ Event") && click("When the game starts##newtrig0") && click("+ Action##evadd0") && click("Play a cutscene##addk26") &&
          click("(choose a cutscene)##ev0_a0_ref") && click("Cutscene##refi0") && !strcmp(app->proj.ev[0].act[0].ref, "Cutscene"),
          "Play a cutscene: which");
    st_app_tab(app, ST_TAB_GAME);
    frames(2);
    CHECK(click("Cutscene##scene0") && click("Cutscene name"), "its name");
    clear_field();
    type("Welcome");
    key(MU_KEY_RETURN);
    CHECK(!strcmp(app->proj.scene[0].name, "Welcome") && !strcmp(app->proj.ev[0].act[0].ref, "Welcome"), "renamed: the action follows");
    char dir[1100];
    snprintf(dir, sizeof dir, "%s", app->dir);
    st_project kept;
    st_project_copy(&kept, &app->proj);
    CHECK(st_app_save(app) && st_app_open(app, dir) && st_project_equal(&kept, &app->proj), "saved and opened again, the same");
    st_project_free(&kept);
    st_app_tab(app, ST_TAB_GAME);
    frames(2);
    CHECK(click("Welcome##scene0") && click("Delete cutscene") && app->proj.nscene == 0 && !app->proj.ev[0].act[0].ref[0], "deleted: the action names none");
    CHECK(click("Undo") && app->proj.nscene == 1, "undo");
    st_app_destroy(app);
}

/* ------------------------------------------------------------------ Lua: the API, autocomplete, checks, eject */
/* sound files from anywhere: a damaged one is refused, or read without harm, and leaves nothing behind (the sanitizer builds
 * check the memory; before the check, some of these stopped the Studio or never came back) */
static bool sound_from(const uint8_t *b, size_t n, const char *name, int *frames) {
    char src[800], dst[800], err[400] = "";
    snprintf(src, sizeof src, "%s/%s", tmp, name);
    snprintf(dst, sizeof dst, "%s/damaged.wav", tmp);
    remove(dst);
    FILE *f = fopen(src, "wb");
    if (!f) return false;
    fwrite(b, 1, n, f);
    fclose(f);
    *frames = 0;
    bool ok = st_audio_import(src, dst, false, false, frames, err, sizeof err);
    if (ok ? *frames < 1 : (!err[0] || exists(dst))) CHECK(false, "%s: read with sound in it, or refused with a reason and no file (%s)", name, err);
    return ok;
}
static void test_damaged_sounds(void) {
    char path[800];
    size_t n;
    int frames;
    snprintf(path, sizeof path, "%s/tone.xm", KB_TEST_DATA_DIR);
    uint8_t *xm = (uint8_t *)slurp(path, &n);
    CHECK(xm && n == 1320, "tone.xm (%zu bytes)", n);
    if (xm && n == 1320) {
        enum { ROW0 = 345, CELL = 5, SAMPLE = 1248 };   /* its cells: note, instrument, volume, effect, its number */
        uint8_t b[1320];
#define FRESH memcpy(b, xm, n)
        FRESH;
        b[ROW0 + CELL + 3] = 0x0D; b[ROW0 + CELL + 4] = 0x99;
        CHECK(sound_from(b, n, "break.xm", &frames), "XM: a break to row 99 of 64");
        FRESH;
        b[ROW0 + CELL + 3] = 0x0E; b[ROW0 + CELL + 4] = 0x93;
        CHECK(sound_from(b, n, "retrigger.xm", &frames) && frames > 80000, "XM: a channel's sound started again before it had one");
        b[ROW0 + CELL + 4] = 0xD0;
        CHECK(sound_from(b, n, "delay.xm", &frames) && frames > 80000, "XM: a note delayed with no note");
        FRESH;
        b[66] = 200;
        CHECK(sound_from(b, n, "restart.xm", &frames) && frames > 80000, "XM: starting again past its end");
        FRESH;
        b[74] = 0; b[SAMPLE + 16] = (uint8_t)-60; b[ROW0 + 4] = 0x47;
        CHECK(sound_from(b, n, "low.xm", &frames) && frames > 80000, "XM: a note below the lowest");
        FRESH;
        b[64] = 0; b[65] = 1;
        CHECK(sound_from(b, n, "long.xm", &frames), "XM: 256 positions");
        FRESH;
        b[SAMPLE + 3] = 0xFF;
        CHECK(sound_from(b, n, "sample.xm", &frames) && frames > 80000, "XM: a sample of 4 GB in a small file keeps what is there");
        FRESH;
        b[ROW0 - 4] = 1;
        CHECK(!sound_from(b, n, "rows.xm", &frames), "XM: more notes than rows is refused");
        uint32_t rs = 7;
        int read = 0;
        for (int k = 0; k < 120; k++) {
            FRESH;
            for (int j = 0; j < 1 + k % 5; j++) { rs = rs * 1664525u + 1013904223u; b[(rs >> 8) % (j % 2 ? n : 120)] = (uint8_t)(rs >> 24); }
            read += sound_from(b, k % 3 ? n : (rs >> 6) % n, "changed.xm", &frames);
        }
        CHECK(read < 120, "XM: 120 changed and cut files, %d read", read);
#undef FRESH
    }
    free(xm);
    snprintf(path, sizeof path, "%s/tone.mod", KB_TEST_DATA_DIR);
    uint8_t *mod = (uint8_t *)slurp(path, &n);
    CHECK(mod && n == 2140, "tone.mod (%zu bytes)", n);
    if (mod && n == 2140) {
        uint8_t b[1084 + 64 * 16 * 4 + 32];
        memcpy(b, mod, n);
        b[1084 + 4 + 2] = 0x0D; b[1084 + 4 + 3] = 0x99;
        CHECK(sound_from(b, n, "break.mod", &frames), "MOD: a break to row 99 of 64");
        memcpy(b, mod, n);
        b[952 + 100] = 200;
        CHECK(!sound_from(b, n, "order.mod", &frames), "MOD: pattern 200 is refused");
        memcpy(b, mod, n);
        b[20 + 26] = 0x40;
        CHECK(sound_from(b, n, "loop.mod", &frames), "MOD: a loop that starts past its sample");
        /* sixteen channels: the tag is "16CH" */
        memset(b, 0, sizeof b);
        memcpy(b, mod, 1080);
        memcpy(b + 1080, "16CH", 4);
        memcpy(b + 1084, mod + 1084, 4);
        memcpy(b + 1084 + 64 * 16 * 4, mod + 2108, 32);
        CHECK(sound_from(b, sizeof b, "sixteen.mod", &frames) && frames > 160000, "MOD: sixteen channels are read (%d frames)", frames);
        uint32_t rs = 11;
        int read = 0;
        for (int k = 0; k < 120; k++) {
            memcpy(b, mod, n);
            for (int j = 0; j < 1 + k % 5; j++) { rs = rs * 1664525u + 1013904223u; b[(rs >> 8) % n] = (uint8_t)(rs >> 24); }
            read += sound_from(b, k % 3 ? n : (rs >> 6) % n, "changed.mod", &frames);
        }
        CHECK(read < 120, "MOD: 120 changed and cut files, %d read", read);
    }
    free(mod);
    /* longer than a sound can be in a game (20 minutes): said when it is imported, not when the game is made */
    uint32_t len = 21 * 60 * 4000;   /* 8-bit, 4000 Hz */
    uint8_t *w = malloc(44 + len);
    static const uint8_t head[44] = { 'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0, 1, 0,
                                      0xA0, 0x0F, 0, 0, 0xA0, 0x0F, 0, 0, 1, 0, 8, 0, 'd', 'a', 't', 'a', 0, 0, 0, 0 };
    if (w) {
        memcpy(w, head, 44);
        for (int k = 0; k < 4; k++) w[40 + k] = (uint8_t)(len >> (8 * k));
        for (uint32_t i = 0; i < len; i++) w[44 + i] = (uint8_t)(i % 9 < 4 ? 100 : 160);
        CHECK(!sound_from(w, 44 + len, "long.wav", &frames), "a sound of 21 minutes is refused");
        len = 19 * 60 * 4000;
        for (int k = 0; k < 4; k++) w[40 + k] = (uint8_t)(len >> (8 * k));
        snprintf(path, sizeof path, "%s/damaged.wav", tmp);
        char err[200] = "";
        kb_sound *ks = sound_from(w, 44 + len, "long.wav", &frames) ? kb_sound_load_wav_file(path, err, sizeof err) : NULL;
        CHECK(ks && (int)ks->frames == frames, "one of 19 is imported and can be read back: %s", err);
        kb_sound_free(ks);
        remove(path);
    }
    free(w);
}

static void test_api(void) {
    {   /* a script that ends in the middle of a string, as while it is typed: nothing past its end is looked at */
        static const char *const ends[] = { "x = \"kb", "x = 'a\\", "x = [[kb", "x = [[kb]", "--[[ kb", "x = \"" };
        for (size_t i = 0; i < sizeof ends / sizeof ends[0]; i++) {
            size_t l = strlen(ends[i]);
            char *code = malloc(l + 64);   /* what comes after it would be a warning */
            memcpy(code, ends[i], l + 1);
            strcpy(code + l + 1, " kb.nosuch() ");
            st_api_warning w[4];
            CHECK(st_api_lint(code, w, 4) == 0, "%s: no warnings from past its end", ends[i]);
            free(code);
        }
    }
    CHECK(st_api_count() > 180, "the API has %d entries", st_api_count());
    static const char *const want[] = { "kb.rectfill", "kb.text", "kb.btnp", "kb.particles", "kb.cycle", "kb.scene.go", "snd:play", "song:play",
                                        "map:solid_at", "game.particles", "game.cutscene", "game.hud_show", "self.x", "on_update", "math.floor" };
    for (size_t i = 0; i < sizeof want / sizeof want[0]; i++) {
        int e = st_api_find(want[i]);
        CHECK(e >= 0 && st_api_get(e)->doc[0] && strchr(st_api_get(e)->sig, want[i][0]), "%s: %s", want[i], e >= 0 ? st_api_get(e)->doc : "missing");
    }
    /* every kb.* function the console registers is described (docs/LUA_API.md) */
    {
        char lp[800];
        snprintf(lp, sizeof lp, "%s/runtime/kb_lua.c", KB_SOURCE_DIR);
        size_t ln;
        char *src = slurp(lp, &ln);
        char *t = src ? strstr(src, "static const luaL_Reg kbf[] = {") : NULL;
        char *end = t ? strstr(t, "{ NULL, NULL }") : NULL;
        int kbn = 0, kbmiss = 0;
        for (char *q = t; q && q < end && (q = strstr(q, "{ \"")) && q < end; q++) {
            char nm[64], full[80];
            if (sscanf(q + 3, "%63[a-z_0-9]", nm) != 1) continue;
            snprintf(full, sizeof full, "kb.%s", nm);
            kbn++;
            if (!st_api_known(full)) { kbmiss++; CHECK(false, "%s is in docs/LUA_API.md's tables", full); }
        }
        free(src);
        CHECK(kbn > 60 && kbmiss == 0, "all %d kb.* functions are described", kbn);
    }
    /* every game.* function the runtime defines is described */
    char path[800];
    snprintf(path, sizeof path, "%s/studio/runtime/main.lua", KB_SOURCE_DIR);
    size_t n;
    char *rt = slurp(path, &n);
    int games = 0, missing = 0;
    for (char *q = rt; q && (q = strstr(q, "\nfunction game.")); q++) {
        char name[64];
        if (sscanf(q + 10, "%63[a-z_.]", name) != 1) continue;
        games++;
        if (st_api_find(name) < 0) { missing++; CHECK(false, "%s is described for autocomplete (studio/learn/api_game.txt)", name); }
    }
    for (char *q = rt; q && (q = strstr(q, "\ngame.")); q++) {   /* game.hurt = hurt, ... */
        char name[64];
        if (sscanf(q + 1, "%63[a-z_.]", name) == 1 && strstr(q, " = ") && strstr(q, " = ") < strchr(q + 1, '\n')) {
            games++;
            if (st_api_find(name) < 0) { missing++; CHECK(false, "%s is described for autocomplete", name); }
        }
    }
    free(rt);
    CHECK(games > 45 && missing == 0, "all %d of the runtime's game.* are described", games);
    /* completing */
    int out[8];
    int k = st_api_complete("game.par", out, 8);
    CHECK(k == 1 && !strcmp(st_api_get(out[0])->name, "game.particles"), "game.par → game.particles");
    k = st_api_complete("kb.", out, 8);
    CHECK(k == 8, "kb. → the first eight of many");
    k = st_api_complete(":pla", out, 8);
    CHECK(k == 1 && strstr(st_api_get(out[0])->name, ":play"), "a method: :pla → %s (one, though sounds and songs both have it)", k ? st_api_get(out[0])->name : "-");
    CHECK(st_api_complete("zzz", out, 8) == 0 && st_api_complete("", out, 8) == 0, "nothing for nonsense");
    /* the call the cursor is in */
    const char *code = "kb.rectfill(10, math.floor(y / 2), \"a, b\", ";
    int arg = -1, e = st_api_call_at(code, (int)strlen(code), &arg);
    CHECK(e >= 0 && !strcmp(st_api_get(e)->name, "kb.rectfill") && arg == 3, "inside kb.rectfill( at its 4th argument (commas in calls and strings skipped): %d", arg);
    const char *c2 = "local s = snd:play(";
    e = st_api_call_at(c2, (int)strlen(c2), &arg);
    CHECK(e >= 0 && strstr(st_api_get(e)->name, ":play") && arg == 0, "a method call: any object's play");
    CHECK(st_api_call_at("x = 1 -- kb.text(", 17, &arg) < 0 && st_api_call_at("s = \"kb.text(", 13, &arg) < 0, "not in comments or strings");
    char word[64];
    st_api_word_before("  local a = game.var", 20, word, sizeof word);
    CHECK(!strcmp(word, "game.var"), "the word before the cursor: %s", word);
    /* names that are not Kirabako's */
    st_api_warning w[8];
    const char *lint = "kb.retfill(1, 2, 3, 4, 0)\n-- kb.nope in a comment\nlocal s = \"game.nope\"\ngame.data.coins = 3\n"
                       "print(game.data.coins, game.player.x)\ngame.varr(\"a\")\ngame.mine = 4\nkb.scene.go(\"x\")\n--[[ kb.no\nkb.no ]]\nkb.zap()\n";
    k = st_api_lint(lint, w, 8);
    CHECK(k == 3 && w[0].line == 1 && strstr(w[0].msg, "did you mean kb.rectfill") && w[1].line == 6 && strstr(w[1].msg, "game.var") && w[2].line == 11,
          "three warnings: kb.retfill (line 1), game.varr (6), kb.zap (11); comments, strings, game.data, game.player and your own fields left alone (%d)", k);
    CHECK(st_api_lint("for i = 1, 3 do kb.text(\"x\", 1, 1, 4) end\n", w, 8) == 0, "good code: none");
}

static void test_ui_lua(void) {
    char projects[700];
    snprintf(projects, sizeof projects, "%s/projects16", tmp);
    app = st_app_create(fonts, 1.0f, projects);
    if (!app) return;
    clock_s = 1100;
    frame();
    CHECK(st_app_new_project(app, "Coder"), "project");
    int si = st_project_add_script(&app->proj, "mover", "");
    app->sel_script = si;
    st_app_show(app, ST_VIEW_SCRIPT);
    frames(2);
    CHECK(click("Code editor") && st_app_code_focused(app), "the code editor");
    CHECK(st_ui_find(app->ui, "Code help", NULL), "a help line under the code");
    type("kb.rectf");
    frame();
    CHECK(app->code.ac_open && st_ui_find(app->ui, "Complete kb.rectfill", NULL), "typing kb.rectf: the list shows kb.rectfill");
    st_app_key(app, ST_KEY_TAB); frame();
    CHECK(!strcmp(app->proj.script[si].code, "kb.rectfill(") && !app->code.ac_open, "Tab: kb.rectfill( [%s]", app->proj.script[si].code);
    frame();
    CHECK(strstr(app->code.help, "kb.rectfill(") && strstr(app->code.help, "ectangle"), "the help line: how it is written and what it does: %s", app->code.help);
    type("1, 2, 3, 4, 0)");
    st_app_key(app, ST_KEY_RETURN); frame();
    type("game.");
    frame();
    CHECK(app->code.ac_open && app->code.ac_n == 8, "game. : a list");
    int first = app->code.ac_item[0];
    st_app_key(app, ST_KEY_DOWN); frame();
    st_app_key(app, ST_KEY_DOWN); frame();
    st_app_key(app, ST_KEY_UP); frame();
    CHECK(app->code.ac_sel == 1 && app->code.ac_item[0] == first, "Down, Down, Up: the second");
    CHECK(st_app_key(app, ST_KEY_ESCAPE), "Escape goes to the list");
    frame();
    CHECK(!app->code.ac_open && !st_app_key(app, ST_KEY_ESCAPE), "and closes it (another Escape is not the editor's)");
    type("varr(\"x\")");
    frame();
    frame();
    CHECK(app->code.nwarn == 1 && app->code.warn_line[0] == 2 && st_ui_find(app->ui, "Code marker 2", NULL), "game.varr: a yellow marker on line 2");
    CHECK(strstr(app->code.help, "did you mean game.var"), "and the help line says what is meant: %s", app->code.help);
    st_app_key(app, ST_KEY_RETURN); frame();
    type("local x = (");
    frame();
    frame();
    CHECK(!app->code.ok && st_ui_find(app->ui, "Code marker 3", NULL) && !strncmp(app->code.help, "Line 3", 6), "a mistake: a red marker on line 3, said on the help line: %s", app->code.help);
    CHECK(click("Undo"), "undo the mistake");
    /* an error when it ran: Play in editor's log names the script's line */
    int ts = st_project_add_tileset(&app->proj, "tiles", 16);
    st_project_add_map(&app->proj, "Room", 15, 15, ts);
    st_app_play_start(app, -1, 0, 0);
    CHECK(app->play != NULL, "Play in editor");
    if (app->play) {
        char file[64];
        st_script_file_name(&app->proj, si, file, sizeof file);
        snprintf(app->play->log[app->play->nlog++], ST_PLAY_LINE, "hero on_update: scripts/%s.lua:1: attempt to index a nil value", file);
        frames(2);
        CHECK(app->code.nrt == 1 && app->code.rt_line[0] == 1 && st_ui_find(app->ui, "Code marker 1", NULL), "an error when it ran: a red marker on line 1");
        app->code.cursor = app->code.anchor = 0;   /* on line 1 */
        frames(2);
        CHECK(strstr(app->code.help, "When it ran") && strstr(app->code.help, "nil value"), "the help line says what happened: %s", app->code.help);
        st_app_play_stop(app);
    }
    if (getenv("KB_STUDIO_SHOT")) {
        click("Code editor");
        st_app_key(app, ST_KEY_END); frame();
        st_app_key(app, ST_KEY_RETURN); frame();
        type("kb.te");
        frames(3);
        char shot[800];
        snprintf(shot, sizeof shot, "%s.lua.png", getenv("KB_STUDIO_SHOT"));
        kb_png_write(shot, app->canvas.px, app->canvas.w, app->canvas.h);
    }
    /* eject to code */
    snprintf(app->export_dir, sizeof app->export_dir, "%s/ejects", tmp);
    st_app_show(app, ST_VIEW_EXPORT);
    frames(2);
    CHECK(click("Eject to code") && app->ejected[0] && !app->status_error && strstr(app->status, "checked"), "Export → Eject to code, checked as the console reads cartridges: %s", app->status);
    {
        char perr[300];
        st_play *ep = st_play_open(app->ejected, NULL, perr, sizeof perr);
        CHECK(ep != NULL, "the ejected cartridge plays: %s", perr);
        if (ep) {
            for (int i = 0; i < 30; i++) st_play_step(ep, 0);
            CHECK(!st_play_failed(ep), "and runs: %s", st_play_error(ep) ? st_play_error(ep) : "");
            st_play_close(ep);
        }
    }
    char path[1300];
    snprintf(path, sizeof path, "%s/README.md", app->ejected);
    size_t n;
    char *readme = slurp(path, &n);
    CHECK(readme && strstr(readme, "kirabako-run .") && strstr(readme, "events.lua"), "a README says what each file is and how to run it");
    free(readme);
    snprintf(path, sizeof path, "%s/main.lua", app->ejected);
    CHECK(exists(path), "the runtime is there as main.lua");
    snprintf(path, sizeof path, "%s/game.lua", app->ejected);
    char *g = slurp(path, &n);
    CHECK(g && strstr(g, "debug = false"), "not the debug build");
    free(g);
    CHECK(click("Eject to code") && app->status_error && strstr(app->status, "already there"), "a second eject does not write over it: %s", app->status);
    st_app_destroy(app);
}

/* ------------------------------------------------------------------ standalone games */
static void spit_in(const char *path, const char *text) { mkparent(path); spit(path, text); }   /* making its folders */
static uint32_t be32(const uint8_t *b) { return (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3]; }

static void spit_bytes(const char *path, const uint8_t *b, size_t n) {
    mkparent(path);
    FILE *f = fopen(path, "wb");
    if (f) { fwrite(b, 1, n, f); fclose(f); }
}

/* a file that starts like a program of some kind (enough for st_binary_kind) */
static void fake_program(const char *path, const char *kind) {
    if (!strcmp(kind, "windows-x86_64") || !strcmp(kind, "windows-dll")) {
        /* the parts of a Windows program that are looked at: its header, that it is a console program, and the icon */
        uint8_t w[1024] = { 'M', 'Z' };
        char ico[900];
        size_t n = 0;
        w[60] = 0x80;
        memcpy(w + 0x80, "PE\0\0", 4);
        w[0x84] = 0x64; w[0x85] = 0x86;
        w[0x80 + 22] = 0x22; w[0x80 + 23] = !strcmp(kind, "windows-dll") ? 0x20 : 0;
        w[0x80 + 24 + 68] = 3;
        snprintf(ico, sizeof ico, "%s/platform/windows/kirabako.ico", KB_SOURCE_DIR);
        char *pic = slurp(ico, &n);
        uint8_t *all = calloc(1, sizeof w + n);
        memcpy(all, w, sizeof w);
        if (pic) memcpy(all + sizeof w, pic, n);
        spit_bytes(path, all, sizeof w + n);
        free(all);
        free(pic);
        return;
    }
    uint8_t h[64] = { 0 };
    if (!strcmp(kind, "macos-arm64") || !strcmp(kind, "macos-x86_64")) {
        h[0] = 0xCF; h[1] = 0xFA; h[2] = 0xED; h[3] = 0xFE;
        if (!strcmp(kind, "macos-arm64")) { h[4] = 0x0C; h[7] = 0x01; } else { h[4] = 0x07; h[7] = 0x01; }
    } else if (!strcmp(kind, "macos-universal")) {
        h[0] = 0xCA; h[1] = 0xFE; h[2] = 0xBA; h[3] = 0xBE; h[7] = 2;
    } else if (!strcmp(kind, "java")) {
        h[0] = 0xCA; h[1] = 0xFE; h[2] = 0xBA; h[3] = 0xBE; h[6] = 0; h[7] = 52;   /* a Java class file: version 52 */
    } else {
        h[0] = 0x7F; h[1] = 'E'; h[2] = 'L'; h[3] = 'F'; h[5] = 1; h[16] = 3;
        if (!strcmp(kind, "linux-arm64")) { h[4] = 2; h[18] = 0xB7; }
        else if (!strcmp(kind, "linux-armhf")) { h[4] = 1; h[18] = 0x28; }
        else if (!strcmp(kind, "linux-x86_64")) { h[4] = 2; h[18] = 0x3E; }
        else if (!strcmp(kind, "elf-object")) { h[4] = 2; h[18] = 0xB7; h[16] = 1; }
    }
    spit_bytes(path, h, sizeof h);
    chmod(path, 0755);
}

#ifndef _WIN32
/* stand-ins for macOS's otool, install_name_tool and codesign, so the library bundling can be followed here */
static void fake_mac_tools(const char *bin, const char *libdir, const char *log, bool missing) {
    char path[900], text[3000];
    snprintf(path, sizeof path, "%s/otool", bin);
    snprintf(text, sizeof text,
             "#!/bin/sh\n"
             "f=\"$2\"; b=$(basename \"$f\")\n"
             "if [ \"$1\" = -L ]; then\n"
             "  echo \"$f:\"\n"
             "  case \"$b\" in\n"
             "  libSDL2-2.0.0.dylib) printf '\\t%s/lib/libSDL2-2.0.0.dylib (compatibility version 3001.0.0)\\n\\t@rpath/libextra.dylib (compatibility version 1.0.0)\\n\\t/usr/lib/libiconv.2.dylib (compatibility version 7.0.0)\\n' ;;\n"
             "  libextra.dylib) printf '\\t@rpath/libextra.dylib (compatibility version 1.0.0)\\n\\t/usr/lib/libSystem.B.dylib (compatibility version 1.0.0)\\n' ;;\n"
             "  *) printf '\\t%s/lib/libSDL2-2.0.0.dylib (compatibility version 3001.0.0)\\n\\t/System/Library/Frameworks/Cocoa.framework/Versions/A/Cocoa (compatibility version 1.0.0)\\n\\t/usr/lib/libSystem.B.dylib (compatibility version 1.0.0)\\n%s' ;;\n"
             "  esac\n"
             "elif [ \"$1\" = -l ]; then\n"
             "  case \"$b\" in libSDL2-2.0.0.dylib) printf 'Load command 14\\n          cmd LC_RPATH\\n      cmdsize 40\\n         path @loader_path/../extra (offset 12)\\n' ;; esac\n"
             "fi\n"
             "exit 0\n",
             libdir, libdir, missing ? "\\t/opt/nowhere/libgone.dylib (compatibility version 1.0.0)\\n" : "");
    spit_in(path, text);
    chmod(path, 0755);
    const char *tools[] = { "install_name_tool", "codesign" };
    for (int i = 0; i < 2; i++) {
        snprintf(path, sizeof path, "%s/%s", bin, tools[i]);
        snprintf(text, sizeof text, "#!/bin/sh\necho \"%s $*\" >> '%s'\nexit 0\n", tools[i], log);
        spit_in(path, text);
        chmod(path, 0755);
    }
}

#endif

static void test_standalone(void) {
    char dir[900], out[900], err[700], path[1400], players[900];
    /* what a program is */
    static const char *const KINDS[] = { "macos-arm64", "macos-x86_64", "macos-universal", "linux-arm64", "linux-armhf", "linux-x86_64", "windows-x86_64" };
    for (size_t i = 0; i < sizeof KINDS / sizeof *KINDS; i++) {
        char k[32];
        snprintf(path, sizeof path, "%s/kinds/%s", tmp, KINDS[i]);
        fake_program(path, KINDS[i]);
        CHECK(st_binary_kind(path, k, sizeof k) && !strcmp(k, KINDS[i]), "a %s program: %s", KINDS[i], k);
    }
    char k[32] = "x";
    snprintf(path, sizeof path, "%s/kinds/java", tmp);
    fake_program(path, "java");
    CHECK(!st_binary_kind(path, k, sizeof k) && !k[0], "a Java class file is not a Mac program");
    snprintf(path, sizeof path, "%s/kinds/obj", tmp);
    fake_program(path, "elf-object");
    CHECK(!st_binary_kind(path, k, sizeof k), "an object file is not a program");
    snprintf(path, sizeof path, "%s/kinds/dll", tmp);
    fake_program(path, "windows-dll");
    CHECK(!st_binary_kind(path, k, sizeof k), "nor is a DLL");
    snprintf(path, sizeof path, "%s/kinds/readme.txt", tmp);
    spit_in(path, "hello");
    CHECK(!st_binary_kind(path, k, sizeof k) && !st_binary_kind(NULL, k, sizeof k), "nor is text, or nothing");
    char own_kind[32] = "";
    CHECK(st_binary_kind(KB_RUN, own_kind, sizeof own_kind), "the player built here: %s", own_kind);
#ifdef __APPLE__
    CHECK(!strncmp(own_kind, "macos-", 6), "a macOS program");
    const char *other = "linux-arm64";
#elif defined(_WIN32)
    CHECK(!strcmp(own_kind, "windows-x86_64"), "a Windows program");
    const char *other = "macos-arm64";
#else
    CHECK(!strncmp(own_kind, "linux-", 6), "a Linux program");
    const char *other = "macos-arm64";
#endif
    /* the players: this computer's, then the Players folder's by name, one of each kind */
    snprintf(players, sizeof players, "%s/Players", tmp);
    snprintf(path, sizeof path, "%s/b-other", players);
    fake_program(path, other);
    snprintf(path, sizeof path, "%s/a-armhf", players);
    fake_program(path, "linux-armhf");
    snprintf(path, sizeof path, "%s/c-same-as-own", players);
    fake_program(path, own_kind);
    snprintf(path, sizeof path, "%s/d-other-again", players);
    fake_program(path, other);
    snprintf(path, sizeof path, "%s/notes.txt", players);
    spit_in(path, "players for other computers");
    snprintf(path, sizeof path, "%s/sub/x", players);
    spit_in(path, "x");
    st_player pl[8];
    int n = st_players(KB_RUN, players, pl, 8);
    CHECK(n == 3 && pl[0].own && !strcmp(pl[0].kind, own_kind), "three players, this computer's first (%d)", n);
    CHECK(n == 3 && strstr(pl[1].path, "a-armhf") && strstr(pl[2].path, "b-other") && !pl[1].own, "then by name, one of each kind");
    CHECK(st_players(NULL, "/nowhere", pl, 8) == 0, "none at all");

    /* a game to share: Star Patrol, with an icon */
    st_project p;
    memset(&p, 0, sizeof p);
    snprintf(dir, sizeof dir, "%s/studio/assets/examples/Star Patrol.kbproj", KB_SOURCE_DIR);
    st_publish *r = calloc(1, sizeof *r);
    snprintf(out, sizeof out, "%s/share", tmp);
    if (!r || !st_project_load(&p, dir, err, sizeof err)) { CHECK(false, "load: %s", err); free(r); return; }
    memset(p.icon, ST_CLEAR, sizeof p.icon);
    for (int i = 0; i < 16; i++) p.icon[i * 16 + i] = 4;
    p.has_icon = true;
    snprintf(p.version, sizeof p.version, "1.2 beta");
    st_standalone sa;
    CHECK(!st_make_linux(&p, "/nowhere/x.kbx", KB_RUN, out, &sa, err, sizeof err) && strstr(err, "Export"), "not exported yet: %s", err);
    CHECK(st_publish_game(&p, dir, out, r, err, sizeof err) && r->kbx[0], "exported: %s", r->kbx);
    char env_path[4000], fakebin[900], fakelib[900], log[900];
    snprintf(env_path, sizeof env_path, "%s", getenv("PATH") ? getenv("PATH") : "/usr/bin:/bin");
    snprintf(fakebin, sizeof fakebin, "%s/fakebin", tmp);
    snprintf(fakelib, sizeof fakelib, "%s/fakelibs", tmp);
    snprintf(log, sizeof log, "%s/tools.log", tmp);

    /* the program for this computer, run as a person would: no arguments, the game found beside it */
    char exe[1400];
#ifdef __APPLE__
    bool ok = st_make_mac_app(&p, r->kbx, KB_RUN, out, &sa, err, sizeof err);
    snprintf(exe, sizeof exe, "%s/Contents/MacOS/star-patrol", sa.main);
#elif defined(_WIN32)
    bool ok = st_make_windows(&p, r->kbx, KB_RUN, out, &sa, err, sizeof err);
    snprintf(exe, sizeof exe, "%s", sa.main);
    snprintf(path, sizeof path, "%s/home/saves", tmp);
    setenv("KIRABAKO_SAVE_DIR", path, 1);
#else
    bool ok = st_make_linux(&p, r->kbx, KB_RUN, out, &sa, err, sizeof err);
    snprintf(exe, sizeof exe, "%s", sa.main);
#endif
    CHECK(ok, "made for this computer: %s", ok ? sa.folder : err);
    if (ok) {
        char cmd[4000], home[900], log2[900];
        snprintf(home, sizeof home, "%s/home", tmp);
        snprintf(log2, sizeof log2, "%s/run.txt", tmp);
        snprintf(cmd, sizeof cmd, "cd / && env HOME='%s' XDG_DATA_HOME= '%s' --headless --frames 120 --validate-every-frame > '%s' 2>&1", home, exe, log2);
        int rc = system(cmd);
        char *txt = slurp(log2, NULL);
        CHECK(rc == 0 && txt && strstr(txt, "started cartridge") && strstr(txt, "PASS"), "it plays the game inside it: %s", txt ? txt : "-");
        free(txt);
#ifdef __APPLE__
        snprintf(path, sizeof path, "%s/Library/Application Support/Kirabako/saves", home);
        CHECK(strstr(sa.notes, "signed"), "libraries put inside and signed on this Mac: %s", sa.notes);
#elif defined(_WIN32)
        snprintf(path, sizeof path, "%s/home/saves", tmp);
        setenv("KIRABAKO_SAVE_DIR", "", 1);
#else
        snprintf(path, sizeof path, "%s/.local/share/kirabako/saves", home);
#endif
        CHECK(exists(path), "with a folder for saved games in the user's own folder");
    }
    /* Linux */
    char linux_player[900];
    snprintf(linux_player, sizeof linux_player, "%s/kinds/linux-arm64", tmp);
    ok = st_make_linux(&p, r->kbx, linux_player, out, &sa, err, sizeof err);
    snprintf(path, sizeof path, "%s/share/star-patrol-linux-arm64", tmp);
    CHECK(ok && !strcmp(sa.folder, path) && !strcmp(sa.kind, "linux-arm64"), "a Linux folder: %s", ok ? sa.folder : err);
    if (ok) {
        struct stat st;
        CHECK(stat(sa.main, &st) == 0 && (st.st_mode & 0111) && strstr(sa.main, "/star-patrol"), "the player as star-patrol, runnable");
        snprintf(path, sizeof path, "%s/game.kbx", sa.folder);
        kb_cart_result cr;
        kb_cart *c = kb_cart_open(path, &cr, err, sizeof err);
        CHECK(c && !strcmp(kb_cart_info(c)->name, "Star Patrol"), "the game beside it as game.kbx");
        if (c) kb_cart_close(c);
        size_t n2 = 0;
        snprintf(path, sizeof path, "%s/icon.png", sa.folder);
        char *png = slurp(path, &n2);
        CHECK(png && n2 > 24 && !memcmp(png, "\x89PNG", 4) && be32((const uint8_t *)png + 16) == 128, "an icon.png, 128 pixels");
        free(png);
        snprintf(path, sizeof path, "%s/READ ME.txt", sa.folder);
        char *rd = slurp(path, NULL);
        CHECK(rd && strstr(rd, "Star Patrol 1.2 beta") && strstr(rd, "64-bit ARM") && strstr(rd, "libsdl2-2.0-0") && strstr(rd, "./star-patrol"),
              "a READ ME: what it is, what it runs on, how to start it, SDL2");
        free(rd);
    }
    /* a Windows program, made on any computer */
    char win_player[900];
    snprintf(win_player, sizeof win_player, "%s/kinds/windows-x86_64", tmp);
    CHECK(!st_make_windows(&p, r->kbx, linux_player, out, &sa, err, sizeof err) && strstr(err, "not a player for Windows"), "a Linux player makes no Windows program: %s", err);
    char was_name[ST_NAME_MAX];
    snprintf(was_name, sizeof was_name, "%s", p.name);
    snprintf(p.name, sizeof p.name, "Star Patrol: Why?");
    ok = st_make_windows(&p, r->kbx, win_player, out, &sa, err, sizeof err);
    CHECK(ok && strstr(sa.main, "/Star Patrol- Why-.exe"), "a Windows folder, a name Windows allows: %s", ok ? sa.main : err);
    if (ok) {
        size_t n0 = 0, n1 = 0;
        uint8_t *a = (uint8_t *)slurp(win_player, &n0), *b = (uint8_t *)slurp(sa.main, &n1);
        CHECK(a && b && n0 == n1 && a[0x80 + 92] == 3 && b[0x80 + 92] == 2, "the same program, without a console window");
        /* the first picture is 16 x 16: header, then the bottom row of the icon first; ours is a diagonal in colour 4 */
        size_t at = 1024 + 6 + 16 * 6 + 40;
        int right = 0;
        for (int y = 0; b && y < 16; y++)
            for (int x = 0; x < 16; x++) {
                const uint8_t *q = b + at + (size_t)(((15 - y) * 16 + x) * 4);
                uint32_t rgb = (uint32_t)q[2] << 16 | (uint32_t)q[1] << 8 | q[0];
                if (x == y ? q[3] == 255 && rgb == (p.pal[p.icon_pal].c[4] & 0xffffffu) : q[3] == 0) right++;
            }
        CHECK(right == 256, "the game's icon in place of Kirabako's (%d of 256 pixels)", right);
        CHECK(b && st_windows_icon(b, n1, p.icon, p.pal[0].c) == 0 && st_windows_icon(a, n0, p.icon, p.pal[0].c) == 6, "at all six sizes");
        free(a);
        free(b);
        snprintf(path, sizeof path, "%s/game.kbx", sa.folder);
        CHECK(kb_cart_candidate(path), "the game beside it");
        snprintf(path, sizeof path, "%s/READ ME.txt", sa.folder);
        char *rd = slurp(path, NULL);
        CHECK(rd && strstr(rd, "Windows 10") && strstr(rd, "Run anyway") && strstr(rd, "%APPDATA%\\Kirabako\\saves"), "a READ ME: Windows, opening it the first time, saves");
        free(rd);
    }
    snprintf(p.name, sizeof p.name, "%s", was_name);
#ifdef _WIN32
    char mac_player[900];
    snprintf(mac_player, sizeof mac_player, "%s/kinds/macos-arm64", tmp);
    ok = st_make_mac_app(&p, r->kbx, mac_player, out, &sa, err, sizeof err);
    CHECK(ok && strstr(sa.notes, "away from a Mac"), "a Mac app made on Windows says what is missing: %s", ok ? sa.notes : err);
#else
    /* a Mac app, made away from a Mac with stand-in tools */
    snprintf(path, sizeof path, "%s/lib/libSDL2-2.0.0.dylib", fakelib);
    spit_in(path, "not really SDL");
    snprintf(path, sizeof path, "%s/extra/libextra.dylib", fakelib);
    spit_in(path, "not really a library");
    fake_mac_tools(fakebin, fakelib, log, false);
    char newpath[5000];
    snprintf(newpath, sizeof newpath, "%s:%s", fakebin, env_path);
    setenv("PATH", newpath, 1);
    setenv("KIRABAKO_STUDIO_MAC_TOOLS", "1", 1);
    char mac_player[900];
    snprintf(mac_player, sizeof mac_player, "%s/kinds/macos-arm64", tmp);
    CHECK(!st_make_mac_app(&p, r->kbx, linux_player, out, &sa, err, sizeof err) && strstr(err, "not a player for macOS"), "a Linux player makes no Mac app: %s", err);
    CHECK(!st_make_linux(&p, r->kbx, mac_player, out, &sa, err, sizeof err) && strstr(err, "not a player for Linux"), "nor the other way");
    ok = st_make_mac_app(&p, r->kbx, mac_player, out, &sa, err, sizeof err);
    snprintf(path, sizeof path, "%s/share/star-patrol-macos-arm64/Star Patrol.app", tmp);
    CHECK(ok && !strcmp(sa.main, path), "a Mac app: %s", ok ? sa.main : err);
    if (ok) {
        snprintf(path, sizeof path, "%s/Contents/MacOS/star-patrol", sa.main);
        CHECK(exists(path), "the player inside as Contents/MacOS/star-patrol");
        snprintf(path, sizeof path, "%s/Contents/Resources/game.kbx", sa.main);
        CHECK(kb_cart_candidate(path), "the game in Resources");
        snprintf(path, sizeof path, "%s/Contents/Info.plist", sa.main);
        char *pl2 = slurp(path, NULL);
        CHECK(pl2 && strstr(pl2, "<key>CFBundleExecutable</key><string>star-patrol</string>") && strstr(pl2, "<string>Star Patrol</string>") &&
              strstr(pl2, "<key>CFBundleShortVersionString</key><string>1.2</string>") && strstr(pl2, "<key>CFBundleIconFile</key><string>icon</string>"),
              "an Info.plist: the program, the name, the version as macOS wants it, the icon");
        char want[200];
        snprintf(want, sizeof want, "<key>CFBundleIdentifier</key><string>%s</string>", p.id);
        CHECK(pl2 && strstr(pl2, want), "the game's ID as the app's (%s)", p.id);
        free(pl2);
        size_t n3 = 0;
        snprintf(path, sizeof path, "%s/Contents/Resources/icon.icns", sa.main);
        uint8_t *ic = (uint8_t *)slurp(path, &n3);
        bool icns_ok = ic && n3 > 8 && !memcmp(ic, "icns", 4) && be32(ic + 4) == n3;
        int sizes = 0;
        for (size_t o = 8; icns_ok && o + 8 <= n3; ) {
            uint32_t len = be32(ic + o + 4);
            if (len < 8 + 24 || o + len > n3 || memcmp(ic + o + 8, "\x89PNG", 4)) { icns_ok = false; break; }
            uint32_t w = be32(ic + o + 8 + 16);
            if ((!memcmp(ic + o, "ic07", 4) && w == 128) || (!memcmp(ic + o, "ic08", 4) && w == 256) ||
                (!memcmp(ic + o, "ic09", 4) && w == 512) || (!memcmp(ic + o, "ic10", 4) && w == 1024)) sizes++;
            o += len;
        }
        CHECK(icns_ok && sizes == 4, "an .icns with PNGs at 128, 256, 512 and 1024 (%d)", sizes);
        free(ic);
        snprintf(path, sizeof path, "%s/Contents/Frameworks/libSDL2-2.0.0.dylib", sa.main);
        CHECK(exists(path), "SDL2 put inside");
        snprintf(path, sizeof path, "%s/Contents/Frameworks/libextra.dylib", sa.main);
        CHECK(exists(path), "and the library it needs (found through its @rpath, @loader_path/../extra)");
        char *lg = slurp(log, NULL);
        char w1[3000], w2[3000], w3[2000];
        snprintf(w1, sizeof w1, "install_name_tool -change %s/lib/libSDL2-2.0.0.dylib @executable_path/../Frameworks/libSDL2-2.0.0.dylib %s/Contents/MacOS/star-patrol", fakelib, sa.main);
        snprintf(w2, sizeof w2, "install_name_tool -change @rpath/libextra.dylib @executable_path/../Frameworks/libextra.dylib %s/Contents/Frameworks/libSDL2-2.0.0.dylib", sa.main);
        snprintf(w3, sizeof w3, "codesign --force --sign - %s\n", sa.main);
        CHECK(lg && strstr(lg, w1) && strstr(lg, w2) && strstr(lg, "install_name_tool -id @executable_path/../Frameworks/libextra.dylib"), "pointed at them: %s", lg ? lg : "-");
        CHECK(lg && strstr(lg, w3) && strstr(lg, "codesign --force --sign - ") < strstr(lg, w3) && !strstr(lg, "Cocoa") && !strstr(lg, "libSystem"),
              "signed: the libraries, then the app; macOS's own libraries left alone");
        CHECK(lg && strlen(lg) - (size_t)(strstr(lg, w3) - lg) == strlen(w3), "the app signed last");
        free(lg);
        CHECK(strstr(sa.notes, "2 libraries put inside") && strstr(sa.notes, "signed ad hoc"), "notes: %s", sa.notes);
        snprintf(path, sizeof path, "%s/READ ME.txt", sa.folder);
        char *rd = slurp(path, NULL);
        CHECK(rd && strstr(rd, "Apple silicon") && strstr(rd, "Open Anyway") && strstr(rd, "Application Support"), "a READ ME: Macs it is for, opening it the first time, saves");
        free(rd);
    }
    /* a library that is not on this Mac: the app is still made, and the notes say why it may not travel */
    remove(log);
    fake_mac_tools(fakebin, fakelib, log, true);
    ok = st_make_mac_app(&p, r->kbx, mac_player, out, &sa, err, sizeof err);
    CHECK(ok && strstr(sa.notes, "only work on this Mac") && strstr(sa.notes, "libgone"), "a missing library: %s", sa.notes);
    setenv("PATH", env_path, 1);
    unsetenv("KIRABAKO_STUDIO_MAC_TOOLS");
#ifndef __APPLE__
    ok = st_make_mac_app(&p, r->kbx, mac_player, out, &sa, err, sizeof err);
    snprintf(path, sizeof path, "%s/Contents/Frameworks", sa.main);
    CHECK(ok && !exists(path) && strstr(sa.notes, "away from a Mac"), "made again away from a Mac without the tools: replaced, and said: %s", sa.notes);
#endif
#endif
    /* a folder of the same name that the Studio did not make is left alone */
    snprintf(path, sizeof path, "%s/share/star-patrol-linux-armhf/mine.txt", tmp);
    spit_in(path, "keep me");
    snprintf(path, sizeof path, "%s/kinds/linux-armhf", tmp);
    CHECK(!st_make_linux(&p, r->kbx, path, out, &sa, err, sizeof err) && strstr(err, "did not make"), "someone else's folder is not replaced: %s", err);

    /* the RG CubeXX */
    char overlay[900];
    snprintf(overlay, sizeof overlay, "%s/overlay", tmp);
    spit_in(overlay, "an ext4 image, really");
    ok = st_make_cubexx(&p, r->kbx, overlay, true, out, &sa, err, sizeof err);
    snprintf(path, sizeof path, "%s/share/star-patrol-rg-cubexx/SHARE/kirabako/star-patrol.kbx", tmp);
    CHECK(ok && !strcmp(sa.main, path) && kb_cart_candidate(path) && !strcmp(sa.kind, "rg-cubexx"), "a CubeXX folder: the game for SHARE/kirabako: %s", ok ? sa.main : err);
    char *at = NULL;
    if (ok) {
        snprintf(path, sizeof path, "%s/SHARE/kirabako/autostart.txt", sa.folder);
        at = slurp(path, NULL);
        char want[200];
        snprintf(want, sizeof want, "%s\n", p.id);
        CHECK(at && !strcmp(at, want), "autostart.txt names it: %s", at ? at : "-");
        snprintf(path, sizeof path, "%s/KNULLI/boot/overlay", sa.folder);
        char *ov = slurp(path, NULL);
        CHECK(ov && !strcmp(ov, "an ext4 image, really"), "Kirabako for KNULLI's boot folder");
        free(ov);
        snprintf(path, sizeof path, "%s/READ ME.txt", sa.folder);
        char *rd = slurp(path, NULL);
        CHECK(rd && strstr(rd, "boot/overlay") && strstr(rd, "SHARE") && strstr(rd, "switched on") && strstr(rd, "right-hand slot"), "a READ ME for both drives, and the autostart");
        free(rd);
    }
    free(at);
    /* put on a CubeXX card's SHARE drive */
    char vol[900];
    snprintf(vol, sizeof vol, "%s/cubevol/SHARE", tmp);
    snprintf(path, sizeof path, "%s/roms/x", vol);
    spit_in(path, "x");
    snprintf(path, sizeof path, "%s/kirabako/autostart.txt", vol);
    st_place share = { .kind = ST_PLACE_CUBEXX };
    snprintf(share.name, sizeof share.name, "SHARE");
    snprintf(share.dest, sizeof share.dest, "%s/kirabako", vol);
    char said[1400];
    CHECK(ok && st_cubexx_install(&sa, &share, said, sizeof said, err, sizeof err) && strstr(said, "autostart"), "copied to SHARE: %s", said);
    snprintf(path, sizeof path, "%s/kirabako/star-patrol.kbx", vol);
    CHECK(kb_cart_candidate(path), "the game is on it");
    snprintf(path, sizeof path, "%s/kirabako/autostart.txt", vol);
    CHECK(exists(path), "with autostart.txt");
    /* made again without the autostart and without Kirabako: putting it on the card takes its autostart away */
    ok = st_make_cubexx(&p, r->kbx, NULL, false, out, &sa, err, sizeof err);
    snprintf(path, sizeof path, "%s/KNULLI", sa.folder);
    CHECK(ok && !exists(path), "without Kirabako: no KNULLI folder");
    CHECK(ok && st_cubexx_install(&sa, &share, said, sizeof said, err, sizeof err), "copied again");
    snprintf(path, sizeof path, "%s/kirabako/autostart.txt", vol);
    CHECK(!exists(path), "this game's autostart.txt is gone");
    spit_in(path, "studio.another-game\n");
    CHECK(st_cubexx_install(&sa, &share, said, sizeof said, err, sizeof err) && exists(path), "another game's autostart.txt is left alone");
    st_place card = share;
    card.kind = ST_PLACE_CARD;
    CHECK(!st_cubexx_install(&sa, &card, said, sizeof said, err, sizeof err) && strstr(err, "not an RG CubeXX"), "only on a CubeXX's SHARE drive");
    CHECK(!st_make_cubexx(&p, r->kbx, "/nowhere/overlay", false, out, &sa, err, sizeof err) && strstr(err, "not found"), "a missing overlay is said");
    st_project_free(&p);
    free(r);
}

/* the Export page's Make for sharing */
static void test_ui_standalone(void) {
    char projects[700], path[1400];
    snprintf(projects, sizeof projects, "%s/projects17", tmp);
    app = st_app_create(fonts, 1.0f, projects);
    if (!app) return;
    clock_s = 1200;
    frame();
    CHECK(st_app_new_project(app, "Share Me"), "project");
    snprintf(app->runner, sizeof app->runner, "%s", KB_RUN);
    snprintf(app->players_dir, sizeof app->players_dir, "%s/Players17", tmp);
    snprintf(app->overlay, sizeof app->overlay, "%s/overlay17", tmp);
    spit_in(app->overlay, "overlay");
    snprintf(app->export_dir, sizeof app->export_dir, "%s/exports17", tmp);
    st_app_show(app, ST_VIEW_EXPORT);
    frames(2);
    CHECK(!st_ui_find(app->ui, "RG CubeXX card folder", NULL), "Make for sharing: export first");
    CHECK(click_seen("Export##go") && app->pub && app->pub->kbx[0], "exported");
    frames(2);
    char own_kind[32] = "";
    st_binary_kind(KB_RUN, own_kind, sizeof own_kind);
    bool mac_here = !strncmp(own_kind, "macos-", 6);
    const char *own_label = !strcmp(own_kind, "macos-arm64") ? "Mac app (Apple silicon)" : !strcmp(own_kind, "macos-x86_64") ? "Mac app (Intel)" :
                            !strcmp(own_kind, "linux-arm64") ? "Linux (64-bit ARM)" :
                            !strcmp(own_kind, "windows-x86_64") ? "Windows (64-bit PC)" : "Linux (64-bit PC)";
    char label[120];
    snprintf(label, sizeof label, "%s##share0", own_label);
    CHECK(st_ui_find(app->ui, label, NULL), "a button for this computer's player: %s", own_label);
    CHECK(st_ui_find(app->ui, mac_here ? "Linux##" : "Mac app##", NULL) == false, "none for the other kind yet");
    /* a player for the other kind, put in the Players folder */
    snprintf(path, sizeof path, "%s/kirabako-run", app->players_dir);
    fake_program(path, mac_here ? "linux-arm64" : "macos-arm64");
    frames(2);
    snprintf(label, sizeof label, "%s##share1", mac_here ? "Linux (64-bit ARM)" : "Mac app (Apple silicon)");
    CHECK(st_ui_find(app->ui, label, NULL), "and then one for it: %s", label);
    snprintf(label, sizeof label, "%s##share0", own_label);
    CHECK(click_seen(label) && app->made && !app->status_error, "made for this computer: %s", app->status);
    CHECK(app->made && exists(app->made->main) && strstr(app->made->folder, "share-me-"), "in the export folder: %s", app->made ? app->made->folder : "-");
    CHECK(st_ui_find(app->ui, "Show it", NULL) || !app->reveal, "Show it");
    /* the CubeXX, starting at switch-on */
    CHECK(click_seen("Starts at switch-on: no") && app->share_autostart, "starts at switch-on");
    frame();
    CHECK(click_seen("RG CubeXX card folder") && app->made && !strcmp(app->made->kind, "rg-cubexx"), "a CubeXX folder: %s", app->status);
    snprintf(path, sizeof path, "%s/SHARE/kirabako/autostart.txt", app->made ? app->made->folder : "");
    CHECK(exists(path), "with autostart.txt");
    snprintf(path, sizeof path, "%s/KNULLI/boot/overlay", app->made ? app->made->folder : "");
    CHECK(exists(path), "and Kirabako");
    CHECK(click_seen("With Kirabako: yes") && !app->share_with_os, "without Kirabako");
    frame();
    CHECK(click_seen("RG CubeXX card folder") && !exists(path), "made again without it");
    /* a CubeXX card in the computer */
    char vols[900], share[900];
    snprintf(share, sizeof share, "%s/vol17/SHARE", tmp);
    snprintf(path, sizeof path, "%s/system/x", share);
    spit_in(path, "x");
    snprintf(vols, sizeof vols, "%s", share);
    setenv("KIRABAKO_STUDIO_VOLUMES", vols, 1);
    app->places_t = 0;
    frames(2);
    CHECK(click_seen("Put it on SHARE##shareon0"), "Put it on SHARE");
    snprintf(path, sizeof path, "%s/kirabako/share-me.kbx", share);
    CHECK(kb_cart_candidate(path) && strstr(app->made_msg, "autostart"), "on the card, with its autostart: %s", app->made_msg);
    if (getenv("KB_STUDIO_SHOT")) {
        frames(3);
        char shot[800];
        snprintf(shot, sizeof shot, "%s.share.png", getenv("KB_STUDIO_SHOT"));
        kb_png_write(shot, app->canvas.px, app->canvas.w, app->canvas.h);
    }
    unsetenv("KIRABAKO_STUDIO_VOLUMES");
    st_app_destroy(app);
}

/* ------------------------------------------------------------------ 3D: maps, materials, models (Milestone 11, stage 7) */
static const char CUBE_OBJ[] =
    "# a box 2 wide, 4 high, 2 deep, z up, standing on z = 0\n"
    "v -1 -1 0\nv 1 -1 0\nv 1 1 0\nv -1 1 0\nv -1 -1 4\nv 1 -1 4\nv 1 1 4\nv -1 1 4\n"
    "f 1 3 2\nf 1 4 3\nf 5 6 7\nf 5 7 8\nf 1 2 6\nf 1 6 5\nf 2 3 7\nf 2 7 6\nf 3 4 8\nf 3 8 7\nf 4 1 5\nf 4 5 8\n";

/* the 3D player's place, from Play's Watch ("x 1.0 y 1.0 z 1.0") */
static bool player3d(st_play *pl, float *x, float *y, float *z) {
    char ans[4000];
    if (!st_play_ask(pl, "watch", ans, sizeof ans)) return false;
    const char *c = strstr(ans, "Player\tx ");
    return c && sscanf(c, "Player\tx %f y %f z %f", x, y, z) == 3;
}

static void shot3d(const st_play *pl, const char *name) {
    if (!getenv("KB_STUDIO_SHOT")) return;
    char path[800];
    snprintf(path, sizeof path, "%s.%s.png", getenv("KB_STUDIO_SHOT"), name);
    kb_png_write(path, pl->argb, ST_PLAY_W, ST_PLAY_H);
}

static void test_world3d(void) {
    st_project p;
    st_project_init(&p, "Blocks");
    /* a 3D map: a floor of the first material, materials to start with, the player on the floor in the middle */
    int m = st_project_add_map3d(&p, "Garden", 16, 12, 8);
    st_world *w = m >= 0 ? p.map[m].w3 : NULL;
    CHECK(w && p.nmat3 == 6 && st_world_count(w) == 16 * 12 && st_world_get(w, 3, 0, 4) == 1 && st_world_get(w, 3, 1, 4) == 0 &&
          w->spawn_x == 80 && w->spawn_z == 60 && w->spawn_y == 10 && w->player_mat == 5 && p.map[m].w == 16 && p.map[m].h == 12,
          "a new 3D map: a floor, six materials, the start in the middle");
    if (!w) { st_project_free(&p); return; }
    CHECK(st_project_add_map3d(&p, "Too big", 65, 4, 4) < 0 && st_project_add_map3d(&p, "Too high", 4, 4, 17) < 0, "64 × 64 × 16 at most");
    CHECK(st_world_get(w, -1, 0, 0) == 0 && st_world_get(w, 16, 0, 0) == 0 && st_world_floor_at(w, 2, 2, 7) == 1, "outside is empty; the floor's top is 1");
    /* a ray from above meets the floor's top; from the side, a wall's side */
    int cell[3], nrm[3];
    float t;
    CHECK(st_world_ray(w, kb_v3(4.5f, 10, 5.5f), kb_v3(0, -1, 0), 100, cell, nrm, &t) && cell[0] == 4 && cell[1] == 0 && cell[2] == 5 && nrm[1] == 1 &&
          fabsf(t - 9) < 0.01f, "a ray down meets the floor's top (%d %d %d, %.2f)", cell[0], cell[1], cell[2], (double)t);
    st_world_set(w, 8, 1, 6, 2);
    st_world_set(w, 8, 2, 6, 2);
    CHECK(st_world_ray(w, kb_v3(2.5f, 1.5f, 6.5f), kb_v3(1, 0, 0), 100, cell, nrm, &t) && cell[0] == 8 && cell[1] == 1 && nrm[0] == -1,
          "a ray across meets the stone's side, facing it");
    CHECK(!st_world_ray(w, kb_v3(2.5f, 5, 6.5f), kb_v3(1, 0, 0), 100, cell, nrm, &t), "and over it, nothing");
    CHECK(st_world_floor_at(w, 8, 6, 7) == 3, "on the stones, the floor is 3 high");
    /* meshes: only the faces that show */
    kb3d_mesh *grass = st_world_mesh(w, 0, 0, 0), *stone = st_world_mesh(w, 1, 0, 0);
    int want_grass = (16 * 12 - 1) * 2 + (16 + 16 + 12 + 12) * 2;   /* tops but the one under the stones, and the edges' sides */
    CHECK(grass && grass->ntri == want_grass, "the floor: %d triangles (want %d)", grass ? grass->ntri : 0, want_grass);
    CHECK(stone && stone->ntri == (1 + 4 * 2) * 2, "two stones on each other: a top and eight sides (%d triangles)", stone ? stone->ntri : 0);
    CHECK(!st_world_mesh(w, 2, 0, 0) && !st_world_mesh(w, 0, 1, 0), "no mesh for a material or a chunk with no blocks");
    {   /* every face of the floor points out: its normals agree with the order of its corners */
        int bad = 0;
        for (int k = 0; grass && k < grass->ntri; k++) {
            kb3d_vertex *a0 = &grass->v[grass->idx[k * 3]], *a1 = &grass->v[grass->idx[k * 3 + 1]], *a2 = &grass->v[grass->idx[k * 3 + 2]];
            kb_vec3 n = kb_v3_cross(kb_v3_sub(a1->p, a0->p), kb_v3_sub(a2->p, a0->p));
            bad += kb_v3_dot(n, a0->n) <= 0;
        }
        CHECK(bad == 0, "the floor's faces face outwards (%d wrong)", bad);
    }
    /* an OBJ of a mesh reads back as the same mesh */
    char *obj = grass ? st_mesh_obj(grass, "test") : NULL;
    char e[200] = "";
    kb3d_mesh *back = obj ? kb3d_mesh_load_obj(obj, strlen(obj), e, sizeof e) : NULL;
    bool same = back && back->ntri == grass->ntri;
    for (int k = 0; same && k < grass->nv; k++)
        same = fabsf(back->v[k].p.x - grass->v[k].p.x) < 1e-3f && fabsf(back->v[k].p.y - grass->v[k].p.y) < 1e-3f &&
               fabsf(back->v[k].u - grass->v[k].u) < 1e-3f && fabsf(back->v[k].v - grass->v[k].v) < 1e-3f && fabsf(back->v[k].n.y - grass->v[k].n.y) < 1e-3f;
    CHECK(same, "the floor as an OBJ file reads back the same: %s", e);
    free(obj);
    kb3d_mesh_free(back);
    kb3d_mesh_free(grass);
    kb3d_mesh_free(stone);
    /* the shapes stand on the ground and fit one block */
    int fit = 0;
    for (int s = 0; s < ST_SHAPE_COUNT; s++) {
        kb3d_mesh *sm = st_shape_mesh(s);
        kb_vec3 lo, hi;
        if (sm) kb3d_mesh_bounds(sm, &lo, &hi);
        fit += sm && fabsf(lo.y) < 1e-4f && hi.y <= 1.0001f && hi.x - lo.x <= 1.0001f && hi.z - lo.z <= 1.0001f &&
               fmaxf(hi.y - lo.y, fmaxf(hi.x - lo.x, hi.z - lo.z)) > 0.999f && fabsf(lo.x + hi.x) < 1e-3f;
        kb3d_mesh_free(sm);
    }
    CHECK(fit == ST_SHAPE_COUNT, "every shape stands on y = 0, centred, its longest side one block (%d of %d)", fit, ST_SHAPE_COUNT);
    /* models: checked on import, fitted, turned up, deleted */
    char err[300];
    CHECK(st_project_add_model(&p, "junk", "hello", 5, err, sizeof err) < 0 && strstr(err, "not a model"), "a file that is not a model: %s", err);
    int md = st_project_add_model(&p, "Box", CUBE_OBJ, strlen(CUBE_OBJ), err, sizeof err);
    CHECK(md == 0 && p.model[0].ntris == 12 && p.model[0].size == 10, "an OBJ model: 12 triangles");
    p.model[0].z_up = true;
    p.model[0].size = 20;
    kb3d_mesh *mm = st_model_mesh(&p.model[0], err, sizeof err);
    kb_vec3 lo = kb_v3(0, 0, 0), hi = kb_v3(0, 0, 0);
    if (mm) kb3d_mesh_bounds(mm, &lo, &hi);
    CHECK(mm && fabsf(lo.y) < 1e-4f && fabsf(hi.y - 2) < 1e-3f && fabsf(hi.x - lo.x - 1) < 1e-3f && fabsf(hi.z - lo.z - 1) < 1e-3f,
          "made z up, it stands up: 2 blocks high, 1 across (%.2f..%.2f)", (double)lo.y, (double)hi.y);
    kb3d_mesh_free(mm);
    /* things, and a map event for reaching a trigger */
    int gem = st_world_add_thing(w, ST_SHAPE_GEM, -1, 85, 10, 85);
    int box = st_world_add_thing(w, -1, md, 25, 10, 25);
    int trig = st_world_add_thing(w, ST_SHAPE_BLOCK, -1, 125, 10, 25);
    w->thing[gem].role = ST_ROLE_PICKUP;
    w->thing[gem].mat = 4;
    w->thing[trig].role = ST_ROLE_TRIGGER;
    snprintf(w->thing[trig].name, sizeof w->thing[trig].name, "door");
    CHECK(gem == 0 && box == 1 && trig == 2 && w->nthing == 3, "three things");
    int ev = st_project_add_event(&p, ST_OWN_MAP, m, ST_TRIG_REACH);
    CHECK(ev >= 0 && st_project_add_event(&p, ST_OWN_GAME, 0, ST_TRIG_REACH) < 0 && st_project_add_event(&p, ST_OWN_OBJECT, 0, ST_TRIG_REACH) < 0,
          "reaching a trigger is a map's event only");
    p.ev[ev].param = trig;
    char *lua = st_events_lua(&p, -1, 0);
    CHECK(lua && strstr(lua, "-- When the player gets to a place (door)") && strstr(lua, "when = \"reach\", thing = 3"), "its Lua names the trigger");
    free(lua);
    /* round trip, with undo's copy */
    char dir[700];
    snprintf(dir, sizeof dir, "%s/blocks.kbproj", tmp);
    CHECK(st_project_save(&p, dir, err, sizeof err), "saved: %s", err);
    char path[900];
    snprintf(path, sizeof path, "%s/models/box.obj", dir);
    CHECK(exists(path), "the model is in models/");
    st_project q;
    memset(&q, 0, sizeof q);
    CHECK(st_project_load(&q, dir, err, sizeof err) && st_project_equal(&p, &q), "a 3D map, its things, materials and models read back the same: %s", err);
    CHECK(q.map[0].w3 && q.map[0].w3->nthing == 3 && q.model[0].z_up && q.model[0].size == 20 && q.mat3[4].kind == ST_MAT_RAMP, "every part of it");
    st_world_set(q.map[0].w3, 0, 7, 0, 3);
    CHECK(!st_project_equal(&p, &q), "a block more is a change");
    st_project_free(&q);
    st_project c;
    CHECK(st_project_copy(&c, &p) && st_project_equal(&c, &p) && c.map[0].w3 != p.map[0].w3 && c.model[0].obj != p.model[0].obj, "undo's copy is a deep copy");
    st_project_free(&c);
    /* a damaged world names what is wrong */
    snprintf(path, sizeof path, "%s/maps/garden.json", dir);
    size_t n = 0;
    char *txt = slurp(path, &n);
    char *row = txt ? strstr(txt, "\"aaaaaaaaaaaaaaaa\"") : NULL;
    if (row) row[3] = 'z';   /* a material that is not there */
    if (txt) spit(path, txt);
    free(txt);
    memset(&q, 0, sizeof q);
    CHECK(row && !st_project_load(&q, dir, err, sizeof err) && strstr(err, "maps/garden.json") && strstr(err, "blocks"), "a block of a material not there: %s", err);
    st_project_free(&q);
    /* deleting a material: its blocks go, the others' numbers move down; things on it take the first */
    st_project d;
    st_project_copy(&d, &p);
    st_project_delete_mat3(&d, 0);
    CHECK(d.nmat3 == 5 && st_world_get(d.map[0].w3, 3, 0, 4) == 0 && st_world_get(d.map[0].w3, 8, 1, 6) == 1 && d.map[0].w3->thing[0].mat == 3 &&
          d.map[0].w3->player_mat == 4, "deleting the grass: the floor goes, the stones are material 1 now");
    st_project_delete_model(&d, 0);
    CHECK(d.nmodel == 0 && d.map[0].w3->thing[1].shape == ST_SHAPE_BLOCK, "deleting the model: things made from it become blocks");
    st_project_delete_thing(&d, 0, 0);
    CHECK(d.map[0].w3->nthing == 2 && d.ev[0].param == 1, "deleting a thing before the trigger: the event follows it");
    st_project_delete_thing(&d, 0, 1);
    CHECK(d.ev[0].param == -1, "deleting the trigger: the event has none");
    int tex = st_project_add_sprite(&d, "bricks", 8, 8);
    int tm = st_project_add_mat3(&d, "Brick wall", ST_MAT_TEXTURE);
    d.mat3[tm].sprite = tex;
    st_project_delete_sprite(&d, tex);
    CHECK(d.mat3[tm].sprite == -1, "deleting a texture's sprite: the material has none");
    CHECK(st_world_resize(d.map[0].w3, 4, 4, 2) && d.map[0].w3->spawn_x <= 40 && st_world_count(d.map[0].w3) == 0, "resizing keeps what fits");
    st_project_free(&d);
    /* the materials the game makes: a glow's table never goes below its dimmest colour */
    kb3d_material km;
    kb3d_shade_lut lut;
    kb_surface *ts = NULL;
    st_mat3_engine(&p, 3, &km, &lut, &ts);
    CHECK(km.lut == &lut && lut.steps == 2 && lut.out[0][4] == 3 && lut.out[2][0] == 4 && !ts, "Light glows: 3 in shadow, 4 in light");
    st_project_free(&p);
}

/* a little 3D game: a floor with walls, a gem ahead of the start, a sign, a hazard, a trigger that runs an event, a goal */
static void world3d_game(st_project *p) {
    st_project_init(p, "Block Game");
    int m = st_project_add_map3d(p, "Hall", 12, 20, 6);
    st_world *w = p->map[m].w3;
    for (int z = 0; z < 20; z++) { st_world_set(w, 0, 1, z, 2); st_world_set(w, 11, 1, z, 2); }   /* stone walls left and right */
    w->spawn_x = 60; w->spawn_z = 20; w->spawn_y = 10; w->spawn_turn = 0;    /* facing +z, down the hall */
    w->sky = ST_SKY_FADE; w->sky_top = 1; w->sky_low = 3;
    int g = st_world_add_thing(w, ST_SHAPE_GEM, -1, 60, 10, 45);
    w->thing[g].role = ST_ROLE_PICKUP; w->thing[g].value = 5; w->thing[g].mat = 4;
    int t = st_world_add_thing(w, ST_SHAPE_BLOCK, -1, 60, 10, 90);
    w->thing[t].role = ST_ROLE_TRIGGER;
    snprintf(w->thing[t].name, sizeof w->thing[t].name, "halfway");
    int goal = st_world_add_thing(w, ST_SHAPE_RING, -1, 60, 10, 175);
    w->thing[goal].role = ST_ROLE_GOAL;
    int e = st_project_add_event(p, ST_OWN_MAP, m, ST_TRIG_REACH);
    p->ev[e].param = t;
    int k = st_event_add_action(&p->ev[e], ST_ACT_LUA);
    snprintf(p->ev[e].act[k].text, ST_TEXT_MAX, "game.log(\"halfway there\")");
    k = st_event_add_action(&p->ev[e], ST_ACT_SCORE);
    p->ev[e].act[k].a = 100;
}

static void test_world3d_game(void) {
    st_project p;
    world3d_game(&p);
    char dir[700], cart[800], err[300], notes[400], path[900];
    snprintf(dir, sizeof dir, "%s/blockgame.kbproj", tmp);
    snprintf(cart, sizeof cart, "%s/blockgame_cart", tmp);
    CHECK(st_project_export(&p, dir, cart, true, notes, sizeof notes, err, sizeof err), "a 3D game exports: %s", err);
    static const char *const files[] = { "world3d.lua", "meshes/map1-1-0-0.obj", "meshes/map1-2-0-0.obj", "meshes/map1-1-0-1.obj",
                                         "meshes/shape-gem.obj", "meshes/shape-ring.obj", "meshes/shape-person.obj" };
    int have = 0;
    for (size_t i = 0; i < sizeof files / sizeof files[0]; i++) {
        snprintf(path, sizeof path, "%s/%s", cart, files[i]);
        have += exists(path);
        if (!exists(path)) printf("  (missing %s)\n", files[i]);
    }
    snprintf(path, sizeof path, "%s/meshes/shape-block.obj", cart);
    CHECK(have == (int)(sizeof files / sizeof files[0]) && !exists(path), "its meshes: blocks in chunks per material, the shapes used (not the trigger's)");
    snprintf(path, sizeof path, "%s/game.lua", cart);
    char *g = slurp(path, NULL);
    CHECK(g && strstr(g, "materials3d = {") && strstr(g, "w3 = { w = 12, d = 20, h = 6") && strstr(g, "role = \"trigger\"") &&
          strstr(g, "start = { 6.00, 1.00, 2.00, 0.0000 }") && strstr(g, "camera = { kind = \"follow\""), "game.lua describes the 3D map");
    free(g);
    {   /* the cartridge is one the console accepts: every file, the meshes included, checked as the console reads it */
        int nfiles = 0, problems = kb_cart_check(cart, NULL, NULL, &nfiles);
        CHECK(problems == 0 && nfiles > 10, "the console's check finds no problem in %d files (%d)", nfiles, problems);
    }
    st_play *pl = st_play_open(cart, NULL, err, sizeof err);
    CHECK(pl != NULL, "it plays: %s", err);
    if (pl) {
        const uint32_t *pal = p.pal[0].c;
        steps(pl, 20, 0);
        shot3d(pl, "w3start");
        CHECK(!st_play_failed(pl), "no error: %s", st_play_error(pl) ? st_play_error(pl) : "");
        CHECK(count_rgb_in(pl, pal[1], 0, 0, 240, 20) > 0 && count_rgb_in(pl, pal[3], 0, 0, 240, 120) > 0, "the sky fades from slot 1 to slot 3");
        float x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0;
        CHECK(player3d(pl, &x0, &y0, &z0) && fabsf(x0 - 6) < 0.01f && fabsf(y0 - 1) < 0.01f && fabsf(z0 - 2) < 0.01f,
              "the player stands at the start (%.2f %.2f %.2f)", (double)x0, (double)y0, (double)z0);
        steps(pl, 30, KB_BTN_MASK(KB_BTN_UP));
        player3d(pl, &x1, &y1, &z1);
        CHECK(z1 > z0 + 1.5f && fabsf(x1 - x0) < 0.01f && fabsf(y1 - 1) < 0.01f, "Up walks it down the hall (z %.2f to %.2f)", (double)z0, (double)z1);
        steps(pl, 1, KB_BTN_MASK(KB_BTN_A));
        steps(pl, 10, 0);
        player3d(pl, &x1, &y1, &z1);
        CHECK(y1 > 1.5f, "A jumps (up to %.2f)", (double)y1);
        steps(pl, 60, 0);
        player3d(pl, &x1, &y1, &z1);
        CHECK(fabsf(y1 - 1) < 0.01f, "and it lands on the floor again (%.3f)", (double)y1);
        CHECK(log_has(pl, "score 5"), "it took the gem on the way: score 5");
        steps(pl, 36, KB_BTN_MASK(KB_BTN_RIGHT));   /* a quarter turn: 2.6 radians a second */
        steps(pl, 90, KB_BTN_MASK(KB_BTN_UP));
        player3d(pl, &x1, &y1, &z1);
        CHECK(x1 > 0.99f + 0.3f && x1 < 1.35f, "turned right and walked: the stone wall stops it (x %.2f)", (double)x1);
        steps(pl, 72, KB_BTN_MASK(KB_BTN_LEFT));    /* back to the middle, facing down the hall */
        steps(pl, 70, KB_BTN_MASK(KB_BTN_UP));
        steps(pl, 36, KB_BTN_MASK(KB_BTN_RIGHT));
        steps(pl, 90, KB_BTN_MASK(KB_BTN_UP));
        shot3d(pl, "w3hall");
        CHECK(log_has(pl, "halfway there") && log_has(pl, "score 105"), "the trigger ran its event (score 105)");
        steps(pl, 200, KB_BTN_MASK(KB_BTN_UP));
        CHECK(log_has(pl, "won with score 105"), "the ring at the end is the goal: won");
        CHECK(!st_play_failed(pl), "no error: %s", st_play_error(pl) ? st_play_error(pl) : "");
        st_play_close(pl);
    }
    /* falling off the edge: back to the start, a death counted */
    st_world *w = p.map[0].w3;
    for (int z = 8; z < 12; z++) for (int x = 1; x < 11; x++) st_world_set(w, x, 0, z, 0);   /* a hole across the hall */
    p.menus.lives = 0;
    CHECK(st_project_export(&p, dir, cart, true, notes, sizeof notes, err, sizeof err), "exported again: %s", err);
    pl = st_play_open(cart, NULL, err, sizeof err);
    if (pl) {
        steps(pl, 120, KB_BTN_MASK(KB_BTN_UP));
        steps(pl, 40, 0);
        float x = 0, y = 0, z = 0;
        player3d(pl, &x, &y, &z);
        CHECK(log_has(pl, "the player is hurt") && fabsf(z - 2) < 0.01f, "into the hole: hurt, and back at the start (z %.2f)", (double)z);
        st_play_close(pl);
    }
    /* the other cameras play too: around the player (B turns it), standing still, through its eyes */
    for (int cam = ST_CAM_ORBIT; cam < ST_CAM_COUNT; cam++) {
        p.map[0].w3->camera = cam;
        p.map[0].w3->cam_x = 60; p.map[0].w3->cam_y = 50; p.map[0].w3->cam_z = -20;
        p.map[0].w3->sky = cam == ST_CAM_FIRST ? ST_SKY_STARS : ST_SKY_HILLS;
        CHECK(st_project_export(&p, dir, cart, true, notes, sizeof notes, err, sizeof err), "exported with the camera %s: %s", st_cam_ids[cam], err);
        pl = st_play_open(cart, NULL, err, sizeof err);
        if (!pl) continue;
        steps(pl, 30, KB_BTN_MASK(KB_BTN_UP));
        float x = 0, y = 0, z = 0;
        player3d(pl, &x, &y, &z);
        CHECK(z > 3.5f, "%s: Up walks away from the camera (z %.2f)", st_cam_ids[cam], (double)z);
        steps(pl, 20, KB_BTN_MASK(KB_BTN_B) | KB_BTN_MASK(KB_BTN_LEFT));
        float x2 = 0, y2 = 0, z2 = 0;
        player3d(pl, &x2, &y2, &z2);
        CHECK(cam != ST_CAM_ORBIT || (x2 == x && z2 == z), "around the player, B and Left turn the camera, not the player");
        steps(pl, 20, KB_BTN_MASK(KB_BTN_LEFT));
        char nm[40];
        snprintf(nm, sizeof nm, "w3cam-%s", st_cam_ids[cam]);
        shot3d(pl, nm);
        CHECK(!st_play_failed(pl), "%s: no error %s", st_cam_ids[cam], st_play_error(pl) ? st_play_error(pl) : "");
        st_play_close(pl);
    }
    st_project_free(&p);
}

static void studio_shot(const char *name) {
    if (!getenv("KB_STUDIO_SHOT")) return;
    frames(3);
    char path[800];
    snprintf(path, sizeof path, "%s.%s.png", getenv("KB_STUDIO_SHOT"), name);
    kb_png_write(path, app->canvas.px, app->canvas.w, app->canvas.h);
}

/* where a point of the 3D map is in the editor's picture (its camera as st_world_ui.c makes it), on the screen */
static bool w3_screen(const st_rect *r, float x, float y, float z, int *sx, int *sy) {
    kb_vec3 at = kb_v3(app->w3_tx, app->w3_ty, app->w3_tz);
    float cp = cosf(app->w3_pitch);
    kb_vec3 eye = kb_v3(at.x + app->w3_dist * cp * sinf(app->w3_yaw), at.y + app->w3_dist * sinf(app->w3_pitch), at.z + app->w3_dist * cp * cosf(app->w3_yaw));
    kb_mat4 v = kb_m4_look_at(eye, at, kb_v3(0, 1, 0)), pr = kb_m4_perspective(60.0f * 3.14159265f / 180.0f, 1, 0.05f, 70), m = kb_m4_mul(&pr, &v);
    float in[4] = { x, y, z, 1 }, out[4] = { 0 };
    for (int row = 0; row < 4; row++) for (int c = 0; c < 4; c++) out[row] += m.m[c * 4 + row] * in[c];
    if (out[3] <= 0) return false;
    float px = (out[0] / out[3] + 1) * 120, py = (1 - out[1] / out[3]) * 120;
    *sx = r->x + (int)(px * (float)r->w / 240.0f);
    *sy = r->y + (int)(py * (float)r->h / 240.0f);
    return px >= 0 && px < 240 && py >= 0 && py < 240;
}

static void test_ui_world3d(void) {
    char projects[700];
    snprintf(projects, sizeof projects, "%s/projects3d", tmp);
    app = st_app_create(fonts, 1.0f, projects);
    if (!app) return;
    clock_s = 900;
    frame();
    CHECK(st_app_new_project(app, "Cubes"), "project");
    st_app_tab(app, ST_TAB_WORLD);
    frames(2);
    CHECK(st_ui_find(app->ui, "+ 3D map", NULL), "World tab: + 3D map, even with no tiles");
    CHECK(click("+ 3D map") && app->proj.nmap == 1 && app->proj.map[0].w3 && app->proj.nmat3 == 6 && app->view == ST_VIEW_MAP,
          "a 3D map 16 × 16 with a floor, and six materials");
    frames(2);
    st_rect r;
    CHECK(st_ui_find(app->ui, "3D view", &r) && r.w >= 240 && r.w == r.h, "its picture: square, at least the console's size (%d)", r.w);
    CHECK(st_ui_find(app->ui, "Grass##w3mat0", NULL) && st_ui_find(app->ui, "Build##w3", NULL), "the tools and the materials to build with");
    studio_shot("w3editor");
    /* Build: a click on the floor puts a block on it, where the mouse points */
    st_world *w = app->proj.map[0].w3;
    int before = st_world_count(w), sx = 5, sz = 4, px = 0, py = 0;
    CHECK(click("Stone##w3mat1") && app->w3_mat == 1, "build with stone");
    CHECK(w3_screen(&r, sx + 0.5f, 1, sz + 0.5f, &px, &py), "the floor's cell (5, 4) is in the picture");
    press_at(px, py);
    w = app->proj.map[0].w3;
    CHECK(st_world_count(w) == before + 1 && st_world_get(w, sx, 1, sz) == 2, "a click on the floor: a stone on it, there (%d blocks)", st_world_count(w));
    w3_screen(&r, sx + 0.5f, 2, sz + 0.5f, &px, &py);
    press_at(px, py);
    w = app->proj.map[0].w3;
    CHECK(st_world_count(w) == before + 2 && st_world_get(w, sx, 2, sz) == 2, "a click on its top: another on it");
    CHECK(click("Undo") && st_world_count(app->proj.map[0].w3) == before + 1 && click("Redo") && st_world_count(app->proj.map[0].w3) == before + 2,
          "undo and redo");
    CHECK(click("Remove##w3"), "Remove");
    press_at(px, py);
    CHECK(st_world_count(app->proj.map[0].w3) == before + 1 && !st_world_get(app->proj.map[0].w3, sx, 2, sz), "a click takes the top one away");
    CHECK(click("Paint##w3") && click("Gold##w3mat4") && app->w3_tool == 2, "Paint with gold");
    w3_screen(&r, sx + 0.5f, 2, sz + 0.5f, &px, &py);
    press_at(px, py);
    CHECK(st_world_get(app->proj.map[0].w3, sx, 1, sz) == 5, "the stone is gold now");
    /* the layer: building in the open, higher up */
    CHECK(click("Build##w3") && click("+##w3layer") && click("+##w3layer") && app->w3_layer == 3, "the grid up to layer 3");
    CHECK(w3_screen(&r, 10.5f, 3, 8.5f, &px, &py), "(10, 8) on layer 3 is in the picture");
    press_at(px, py);
    w = app->proj.map[0].w3;
    CHECK(st_world_get(w, 10, 3, 8) == 5, "a click on the grid in the open: a block there on layer 3");
    /* things: a gem as a pickup, then chosen and changed */
    CHECK(click("Put things##w3") && click("Gem##w3put") && click("As: Scenery##w3role") && click("Pickup (adds to the score)##w3rolei1") &&
          app->w3_role == ST_ROLE_PICKUP, "Put things: a gem, as a pickup");
    CHECK(click("-##w3layer") && click("-##w3layer") && app->w3_layer == 1, "the grid back down");
    w3_screen(&r, 12.3f, 1, 9.6f, &px, &py);
    press_at(px, py);
    w = app->proj.map[0].w3;
    CHECK(w->nthing == 1 && w->thing[0].x == 125 && w->thing[0].z == 95 && w->thing[0].shape == ST_SHAPE_GEM && w->thing[0].role == ST_ROLE_PICKUP && w->thing[0].spin && w->thing[0].y == 10 &&
          w->thing[0].x % 10 == 5 && app->w3_sel == 0, "a spinning gem on the floor, in the middle of its cell (%d %d %d)", w->thing[0].x, w->thing[0].y, w->thing[0].z);
    CHECK(click("Thing##w3p") && click("thing size"), "its size");
    clear_field();
    type("150");
    key(MU_KEY_RETURN);
    CHECK(app->proj.map[0].w3->thing[0].size == 150, "150 percent");
    CHECK(click("Role: Pickup (adds to the score)##thingrole") && click("Trigger (invisible; events)##throle5") &&
          app->proj.map[0].w3->thing[0].role == ST_ROLE_TRIGGER, "now a trigger");
    CHECK(click("Thing name"), "named");
    type("door");
    key(MU_KEY_RETURN);
    CHECK(!strcmp(app->proj.map[0].w3->thing[0].name, "door"), "door");
    /* World: size, sky, camera, player */
    CHECK(click("World##w3p") && click("Sky: Fading to the horizon##w3sky") && click("Night with stars##w3skyi3") &&
          app->proj.map[0].w3->sky == ST_SKY_STARS, "a night sky");
    CHECK(click("Sky top 0") && app->proj.map[0].w3->sky_top == 0 && click("Moon: yes##w3") && !app->proj.map[0].w3->sun, "black, no moon");
    CHECK(click("Camera: Behind the player (turns with it)##w3cam") && click("Through the player's eyes##w3cami3") &&
          app->proj.map[0].w3->camera == ST_CAM_FIRST, "first person");
    CHECK(click("3D map H"), "its height");
    clear_field();
    type("12");
    key(MU_KEY_RETURN);
    CHECK(click("Resize##w3") && app->proj.map[0].w3->h == 12 && st_world_get(app->proj.map[0].w3, sx, 1, sz) == 5, "12 high now, the blocks kept");
    CHECK(click("Game view: off") && app->w3_game_view, "Game view");
    studio_shot("w3game");
    CHECK(click("Game view: on") && !app->w3_game_view, "and back");
    /* Choose and drag the thing */
    CHECK(click("Build##w3p") && click("Choose##w3"), "Choose");
    /* events: reach the door */
    CHECK(click("Map##w3p") && click("Events for this map (0)"), "the map's events");
    CHECK(click("+ Event") && click("When the player gets to a place##newtrig6") && app->proj.nev == 1 && app->proj.ev[0].trigger == ST_TRIG_REACH &&
          app->proj.ev[0].param == 0, "When the player gets to a place: the door, the only one");
    CHECK(st_ui_find(app->ui, "door##evreach0", NULL), "named by its name");
    /* materials */
    CHECK(click("Grass##mat3l0") && app->view == ST_VIEW_MAT3 && st_ui_find(app->ui, "Material preview", NULL), "a material's page, with its preview");
    CHECK(click("Hard bands (toon)##mat3k3") && app->proj.mat3[0].kind == ST_MAT_TOON, "Grass in hard bands");
    CHECK(click("Material lo 0") && app->proj.mat3[0].lo == 0, "from slot 0");
    studio_shot("w3material");
    CHECK(click("+ Material") && app->proj.nmat3 == 7 && app->sel_mat3 == 6, "+ Material");
    CHECK(click("A sprite as its texture##mat3k4") && app->proj.mat3[6].kind == ST_MAT_TEXTURE && app->proj.mat3[6].sprite == -1, "a texture, no sprite yet");
    CHECK(click("Delete material") && app->proj.nmat3 == 6, "deleted");
    /* models */
    char obj[800];
    snprintf(obj, sizeof obj, "%s/crate.obj", tmp);
    spit(obj, CUBE_OBJ);
    CHECK(click("Import model (.obj)") && app->view == ST_VIEW_MODEL && click("Model file"), "the import page");
    type(obj);
    CHECK(click("Import##model") && app->proj.nmodel == 1 && !strcmp(app->proj.model[0].name, "crate") && app->sel_model == 0, "crate.obj imported");
    CHECK(click("Made with y up##model") && app->proj.model[0].z_up, "z up");
    studio_shot("w3model");
    char label[80];
    snprintf(label, sizeof label, "%s  3D %d×%d×12##map0", app->proj.map[0].name, app->proj.map[0].w3->w, app->proj.map[0].w3->d);
    CHECK(click(label) && app->view == ST_VIEW_MAP, "the map again");
    CHECK(click("Build##w3p") && click("Put things##w3") && click("Model: crate##w3putm0") && app->w3_shape == -1 && app->w3_model == 0, "put crates");
    w3_screen(&r, 3.5f, 1, 10.5f, &px, &py);
    press_at(px, py);
    w = app->proj.map[0].w3;
    CHECK(w->nthing == 2 && w->thing[1].x == 35 && w->thing[1].shape == -1 && w->thing[1].model == 0, "a crate on the map");
    /* saved, read back, played */
    CHECK(st_app_save(app), "saved");
    st_project q;
    memset(&q, 0, sizeof q);
    char err[300];
    CHECK(st_project_load(&q, app->dir, err, sizeof err) && st_project_equal(&q, &app->proj), "read back the same: %s", err);
    st_project_free(&q);
    CHECK(st_app_play(app), "Play");
    for (int i = 0; i < 40 && app->play; i++) frame();
    CHECK(app->play && !st_play_failed(app->play), "it plays in the editor: %s", app->play && st_play_error(app->play) ? st_play_error(app->play) : "");
    studio_shot("w3play");
    st_app_play_stop(app);
    st_app_destroy(app);
}

/* 3D, the second part: shaped ground, clouds, things with events of their own */
static void test_ground3d(void) {
    st_project p;
    char err[300], dir[700], cart[800], notes[400];
    st_project_init(&p, "Hills");
    int m = st_project_add_map3d(&p, "Valley", 20, 24, 8);
    st_world *w = p.map[m].w3;
    st_world_set(w, 2, 0, 2, 0);                 /* a gap in the floor */
    st_world_set(w, 5, 0, 5, 2);                 /* a stone in it */
    CHECK(st_world_ground_at(w, 5, 5) < 0, "no shaped ground at first");
    CHECK(st_world_make_ground(w) && st_world_count(w) == 0 && st_world_ground_cell(w, 5, 5) == 2 && st_world_ground_cell(w, 2, 2) == 0 &&
          fabsf(st_world_ground_at(w, 5.5f, 5.5f) - 1) < 1e-5f && st_world_ground_at(w, 2.5f, 2.5f) < 0 && st_world_ground_at(w, 20.5f, 3) < 0,
          "it takes the bottom blocks' place: their materials, one high, the gap a hole");
    int tree = st_world_add_thing(w, ST_SHAPE_TREE, -1, 100, 10, 100), bird = st_world_add_thing(w, ST_SHAPE_BALL, -1, 100, 40, 100);
    for (int i = 0; i < 4; i++) st_world_shape(w, ST_GROUND_RAISE, 10, 10, 6, 5);
    float top = st_world_ground_at(w, 10, 10);
    CHECK(fabsf(top - 3) < 1e-5f && st_world_ground_at(w, 13, 10) > 1 && st_world_ground_at(w, 13, 10) < top && st_world_ground_at(w, 15, 10) == 1,
          "raised: 3 high in the middle, less at the rim, the rest as it was (%.2f)", (double)top);
    CHECK(w->thing[tree].y == 30 && w->thing[bird].y == 40, "the tree went up with it, the bird in the air did not");
    st_world_shape(w, ST_GROUND_LEVEL, 10, 10, 3, 25);
    CHECK(fabsf(st_world_ground_at(w, 10.2f, 10.2f) - 2.5f) < 1e-5f && w->thing[tree].y == 25, "levelled to 2.5");
    st_world_shape(w, ST_GROUND_LOWER, 17, 20, 3, 255);
    CHECK(st_world_ground_at(w, 17, 20) == 0, "lowered no further than the bottom");
    float t = 0;
    CHECK(st_world_ground_ray(w, kb_v3(10.2f, 9, 10.2f), kb_v3(0, -1, 0), 50, &t) && fabsf(t - 6.5f) < 0.01f, "a ray down meets it (%.3f)", (double)t);
    CHECK(!st_world_ground_ray(w, kb_v3(2.5f, 9, 2.5f), kb_v3(0, -1, 0), 50, &t), "and goes through the hole");
    /* its mesh faces up and out, and is where the height is */
    int bad = 0, tris = 0;
    for (int mat = 0; mat < 2; mat++)
        for (int k = 0; k < 4; k++) {
            kb3d_mesh *g = st_ground_mesh(w, mat, k % 2, k / 2);
            for (int i = 0; g && i < g->ntri; i++, tris++) {
                const kb3d_vertex *a = &g->v[g->idx[i * 3]], *b = &g->v[g->idx[i * 3 + 1]], *c = &g->v[g->idx[i * 3 + 2]];
                bad += kb_v3_dot(kb_v3_cross(kb_v3_sub(b->p, a->p), kb_v3_sub(c->p, a->p)), a->n) <= 0;
                float mx = (a->p.x + b->p.x + c->p.x) / 3, mz = (a->p.z + b->p.z + c->p.z) / 3;
                if (a->n.y > 0.1f) bad += fabsf((a->p.y + b->p.y + c->p.y) / 3 - st_world_ground_at(w, mx, mz)) > 1e-3f;
            }
            kb3d_mesh_free(g);
        }
    CHECK(bad == 0 && tris > (20 * 24 - 1) * 2, "its %d triangles face out and lie at its height (%d wrong)", tris, bad);
    w->clouds = 2;
    w->cloud = 4;
    /* things' events */
    int e1 = st_project_add_event(&p, ST_OWN_THING, ST_THING_OWNER(m, bird), ST_TRIG_TIMER);
    int e0 = st_project_add_event(&p, ST_OWN_THING, ST_THING_OWNER(m, tree), ST_TRIG_TALK);
    CHECK(e0 >= 0 && e1 >= 0 && st_project_add_event(&p, ST_OWN_THING, ST_THING_OWNER(m, tree), ST_TRIG_REACH) < 0, "things have events: timers, talking (not reach)");
    CHECK(!st_action_allowed(ST_OWN_THING, ST_ACT_SPAWN) && st_action_allowed(ST_OWN_THING, ST_ACT_REMOVE), "2D actions are not offered");
    snprintf(dir, sizeof dir, "%s/hills.kbproj", tmp);
    CHECK(st_project_save(&p, dir, err, sizeof err), "saved: %s", err);
    st_project q;
    memset(&q, 0, sizeof q);
    CHECK(st_project_load(&q, dir, err, sizeof err) && st_project_equal(&p, &q) && q.map[0].w3->gh && q.map[0].w3->clouds == 2 &&
          q.ev[0].owner == ST_THING_OWNER(0, bird), "ground, clouds and things' events read back the same: %s", err);
    q.map[0].w3->gh[7]++;
    CHECK(!st_project_equal(&p, &q), "a height changed is a change");
    st_project_delete_thing(&q, 0, tree);
    CHECK(q.nev == 1 && q.ev[0].owner == ST_THING_OWNER(0, 0), "a thing deleted: its events go, the next thing keeps its own");
    CHECK(st_world_resize(q.map[0].w3, 24, 10, 8) && st_world_ground_at(q.map[0].w3, 23.5f, 3.5f) == 1 && st_world_ground_at(q.map[0].w3, 3, 11) < 0,
          "resized: new land level with the edge");
    st_project_delete_mat3(&q, 1);
    CHECK(st_world_ground_cell(q.map[0].w3, 5, 5) == 1, "ground of a deleted material takes the first");
    st_world_remove_ground(q.map[0].w3);
    CHECK(!q.map[0].w3->gh && st_world_get(q.map[0].w3, 5, 0, 5) == 1 && st_world_get(q.map[0].w3, 2, 0, 2) == 0, "back to flat blocks");
    st_project_add_map3d(&q, "Second", 8, 8, 4);
    st_world_add_thing(q.map[1].w3, ST_SHAPE_BALL, -1, 20, 10, 20);
    st_project_add_event(&q, ST_OWN_THING, ST_THING_OWNER(1, 0), ST_TRIG_START);
    st_project_delete_map(&q, 0);
    CHECK(q.nev == 1 && q.ev[0].owner == ST_THING_OWNER(0, 0) && q.ev[0].trigger == ST_TRIG_START, "a map deleted: its things' events go, the next map's follow");
    st_project_free(&q);
    st_project_free(&p);

    /* played: up a slope, stopped by a cliff, someone to talk to, a lift, a thing touched and removed, thrown in the air */
    st_project_init(&p, "Hill walk");
    m = st_project_add_map3d(&p, "Valley", 20, 24, 8);
    w = p.map[m].w3;
    st_world_make_ground(w);
    for (int x = 0; x <= 20; x++)
        for (int z = 8; z <= 24; z++) w->gh[z * 21 + x] = (uint8_t)(10 + (z < 14 ? (z - 8) * 5 : 30));   /* half a block up a block, to 4 */
    for (int z = 0; z <= 24; z++) for (int x = 0; x <= 4; x++) w->gh[z * 21 + x] = 60;                       /* a cliff on the left */
    w->spawn_x = 100; w->spawn_y = 10; w->spawn_z = 30; w->spawn_turn = 0;
    w->clouds = 3;
    int man = st_world_add_thing(w, ST_SHAPE_PERSON, -1, 100, 40, 190);
    int coin = st_world_add_thing(w, ST_SHAPE_BALL, -1, 100, 10, 60);
    w->thing[coin].solid = false;
    int cart3 = st_world_add_thing(w, ST_SHAPE_BLOCK, -1, 160, 10, 40);
    snprintf(w->thing[cart3].name, sizeof w->thing[cart3].name, "cart");
    int e = st_project_add_event(&p, ST_OWN_THING, ST_THING_OWNER(m, man), ST_TRIG_TALK);
    int k = st_event_add_action(&p.ev[e], ST_ACT_SCORE);
    p.ev[e].act[k].a = 7;
    e = st_project_add_event(&p, ST_OWN_THING, ST_THING_OWNER(m, coin), ST_TRIG_TOUCH);
    k = st_event_add_action(&p.ev[e], ST_ACT_SCORE);
    p.ev[e].act[k].a = 100;
    st_event_add_action(&p.ev[e], ST_ACT_REMOVE);
    e = st_project_add_event(&p, ST_OWN_THING, ST_THING_OWNER(m, cart3), ST_TRIG_START);
    k = st_event_add_action(&p.ev[e], ST_ACT_SPEED);
    p.ev[e].act[k].b = 10;                        /* a block a second, deep: up the slope with the ground */
    e = st_project_add_event(&p, ST_OWN_MAP, m, ST_TRIG_BUTTON);
    p.ev[e].param = 1;                            /* B: thrown up, told where the cart is */
    k = st_event_add_action(&p.ev[e], ST_ACT_SPEED);
    p.ev[e].act[k].c = 120;
    k = st_event_add_action(&p.ev[e], ST_ACT_LUA);
    snprintf(p.ev[e].act[k].text, ST_TEXT_MAX, "kb.log(\"cart \" .. math.floor(game.thing(\"cart\").y * 10))");
    e = st_project_add_event(&p, ST_OWN_GAME, 0, ST_TRIG_START);
    k = st_event_add_action(&p.ev[e], ST_ACT_TELEPORT);
    p.ev[e].act[k].a = 500;
    char *lua = st_events_lua(&p, -1, 0);
    CHECK(lua && strstr(lua, "E.things[1][3] = {") && strstr(lua, "self.vx, self.vy, self.vz = 0.0, 0.0, 1.0") && strstr(lua, "game.player and game.flat()"),
          "their Lua: E.things, blocks a second; the game's pixels for flat maps only");
    free(lua);
    snprintf(dir, sizeof dir, "%s/hillwalk.kbproj", tmp);
    snprintf(cart, sizeof cart, "%s/hillwalk_cart", tmp);
    CHECK(st_project_export(&p, dir, cart, true, notes, sizeof notes, err, sizeof err), "exports: %s", err);
    int nfiles = 0;
    CHECK(kb_cart_check(cart, NULL, NULL, &nfiles) == 0, "the console's check finds no problem");
    st_play *pl = st_play_open(cart, NULL, err, sizeof err);
    CHECK(pl != NULL, "plays: %s", err);
    if (pl) {
        float x = 0, y = 0, z = 0;
        steps(pl, 10, 0);
        player3d(pl, &x, &y, &z);
        CHECK(fabsf(x - 10) < 0.01f && fabsf(y - 1) < 0.01f, "stands on the ground at the start (%.2f, %.2f)", (double)x, (double)y);
        shot3d(pl, "w3hill");
        steps(pl, 60, KB_BTN_MASK(KB_BTN_UP));
        steps(pl, 25, 0);
        player3d(pl, &x, &y, &z);
        CHECK(log_has(pl, "score 100"), "touching the ball: 100, and it is gone");
        steps(pl, 60, KB_BTN_MASK(KB_BTN_UP));
        player3d(pl, &x, &y, &z);
        CHECK(z > 10 && fabsf(y - (z < 14 ? 1 + (z - 8) * 0.5f : 4)) < 0.11f, "walks up the slope, feet on it (y %.2f at z %.2f)", (double)y, (double)z);
        steps(pl, 140, KB_BTN_MASK(KB_BTN_UP));
        player3d(pl, &x, &y, &z);
        CHECK(fabsf(y - 4) < 0.01f && z < 18.5f && z > 17.8f, "up on top, stopped by the person (z %.2f)", (double)z);
        steps(pl, 1, KB_BTN_MASK(KB_BTN_A));
        steps(pl, 4, 0);
        player3d(pl, &x, &y, &z);
        CHECK(fabsf(y - 4) < 0.01f, "A talks, it does not jump");
        steps(pl, 40, 0);
        CHECK(log_has(pl, "score 107"), "and the talk's event ran");
        steps(pl, 1, KB_BTN_MASK(KB_BTN_B));
        steps(pl, 12, 0);
        player3d(pl, &x, &y, &z);
        CHECK(y > 5.5f, "B's event throws the player up (%.2f)", (double)y);
        CHECK(log_has(pl, "cart 17") || log_has(pl, "cart 18") || log_has(pl, "cart 19"), "the cart rolled up the slope with the ground");
        steps(pl, 120, 0);
        steps(pl, 36, KB_BTN_MASK(KB_BTN_RIGHT));
        steps(pl, 150, KB_BTN_MASK(KB_BTN_UP));
        player3d(pl, &x, &y, &z);
        CHECK(x < 5.2f && x > 3.9f && y < 5, "the cliff is too steep to walk up (x %.2f, y %.2f)", (double)x, (double)y);
        shot3d(pl, "w3hill2");
        CHECK(!st_play_failed(pl), "no error: %s", st_play_error(pl) ? st_play_error(pl) : "");
        st_play_close(pl);
    }
    p.map[0].w3->camera = ST_CAM_FIRST;   /* the clouds, seen looking level */
    p.map[0].w3->sky_top = 2;
    if (st_project_export(&p, dir, cart, true, notes, sizeof notes, err, sizeof err) && (pl = st_play_open(cart, NULL, err, sizeof err))) {
        steps(pl, 10, 0);
        shot3d(pl, "w3clouds");
        CHECK(count_rgb_in(pl, p.pal[0].c[4], 0, 20, 240, 100) > 300, "clouds in the sky, in slot 4");
        st_play_close(pl);
    }
    p.map[0].w3->camera = ST_CAM_FOLLOW;
    /* a lift: the player standing on a moving solid thing goes with it */
    w = p.map[0].w3;
    st_world_remove_ground(w);
    while (w->nthing) st_project_delete_thing(&p, 0, 0);
    int lift = st_world_add_thing(w, ST_SHAPE_BLOCK, -1, 100, 10, 30);
    w->spawn_y = 20;
    e = st_project_add_event(&p, ST_OWN_THING, ST_THING_OWNER(0, lift), ST_TRIG_START);
    st_event_add_action(&p.ev[e], ST_ACT_WAIT);
    k = st_event_add_action(&p.ev[e], ST_ACT_SPEED);
    p.ev[e].act[k].c = 10;
    CHECK(st_project_export(&p, dir, cart, true, notes, sizeof notes, err, sizeof err), "exports: %s", err);
    pl = st_play_open(cart, NULL, err, sizeof err);
    if (pl) {
        float x = 0, y = 0, z = 0;
        steps(pl, 180, 0);
        player3d(pl, &x, &y, &z);
        CHECK(y > 3.5f && y < 4.3f && fabsf(z - 3) < 0.01f, "the lift carries the player up (%.2f)", (double)y);
        CHECK(!st_play_failed(pl), "no error: %s", st_play_error(pl) ? st_play_error(pl) : "");
        st_play_close(pl);
    }
    st_project_free(&p);
}

static void test_ui_ground3d(void) {
    char projects[700];
    snprintf(projects, sizeof projects, "%s/projectsground", tmp);
    app = st_app_create(fonts, 1.0f, projects);
    if (!app) return;
    clock_s = 950;
    frame();
    CHECK(st_app_new_project(app, "Dunes"), "project");
    st_app_tab(app, ST_TAB_WORLD);
    frames(2);
    CHECK(click("+ 3D map") && click("Shape ground##w3") && click("Make shaped ground") && app->proj.map[0].w3->gh, "Shape ground: made");
    frames(2);
    st_rect r;
    int px = 0, py = 0;
    st_ui_find(app->ui, "3D view", &r);
    w3_screen(&r, 8, 1, 8, &px, &py);
    press_at(px, py);
    float up = st_world_ground_at(app->proj.map[0].w3, 8, 8);
    CHECK(up > 1.2f, "a press raises it (%.2f)", (double)up);
    hover(px, py);
    frame();
    st_ui_mouse_button(app->ui, px, py, MU_MOUSE_LEFT, true);
    frames(30);
    st_ui_mouse_button(app->ui, px, py, MU_MOUSE_LEFT, false);
    frame();
    float held = st_world_ground_at(app->proj.map[0].w3, 8, 8);
    CHECK(held > up + 0.8f, "held, it goes on rising (%.2f)", (double)held);
    CHECK(click("Undo") && fabsf(st_world_ground_at(app->proj.map[0].w3, 8, 8) - up) < 0.01f, "one Undo takes the whole stroke back");
    CHECK(click("Redo"), "Redo");
    app->w3_yaw = 0.6f; app->w3_pitch = 0.45f; app->w3_dist = 22;
    studio_shot("w3ground");
    app->w3_view_map = 0;
    frames(2);
    CHECK(click("Paint##w3") && click("Stone##w3mat1"), "Paint");
    w3_screen(&r, 12.5f, 1, 12.5f, &px, &py);
    press_at(px, py);
    CHECK(st_world_ground_cell(app->proj.map[0].w3, 12, 12) == 2, "a cell of it in stone");
    CHECK(click("Remove##w3"), "Remove");
    press_at(px, py);
    CHECK(st_world_ground_cell(app->proj.map[0].w3, 12, 12) == 0, "and a hole");
    CHECK(click("Build##w3"), "Build");
    w3_screen(&r, 4.5f, 1, 12.5f, &px, &py);
    press_at(px, py);
    CHECK(st_world_get(app->proj.map[0].w3, 4, 1, 12) == 2, "a block on the ground");
    CHECK(click("Put things##w3") && click("Person##w3put"), "a person");
    w3_screen(&r, 12.5f, 1, 4.5f, &px, &py);
    press_at(px, py);
    CHECK(app->proj.map[0].w3->nthing == 1 && app->proj.map[0].w3->thing[0].y == 10, "put on the ground");
    CHECK(click("World##w3p") && click("Clouds: none##w3clouds") && click("some##w3cloudi2") && app->proj.map[0].w3->clouds == 2, "some clouds");
    CHECK(click("Thing##w3p") && click("Events for this thing (0)") && app->view == ST_VIEW_EVENTS && app->ev_kind == ST_OWN_THING, "the person's events");
    CHECK(click("+ Event") && click("When the player talks to it##newtrig5") && app->proj.nev == 1 && app->proj.ev[0].owner_kind == ST_OWN_THING, "talking");
    int act = st_event_add_action(&app->proj.ev[0], ST_ACT_MOVE);
    frames(2);
    char key3[40];
    snprintf(key3, sizeof key3, "ev0_a%d_c", act);
    CHECK(st_ui_find(app->ui, key3, NULL), "Move has across, deep and up");
    studio_shot("w3thingev");
    CHECK(click("Back to the map") && app->view == ST_VIEW_MAP && app->w3_sel == 0, "back, the person still chosen");
    CHECK(click("Copy##thing") && app->proj.nev == 2 && app->proj.ev[1].owner == ST_THING_OWNER(0, 1), "a copy has the events too");
    CHECK(click("Delete##thing") && app->proj.nev == 1, "deleted with them");
    CHECK(st_app_play(app), "Play");
    for (int i = 0; i < 40 && app->play; i++) frame();
    CHECK(app->play && !st_play_failed(app->play), "it plays: %s", app->play && st_play_error(app->play) ? st_play_error(app->play) : "");
    st_app_play_stop(app);
    st_app_destroy(app);
}

/* ------------------------------------------------------------------ languages, the player's settings, the speed meter */
static void tap(st_play *pl, int button) {   /* press, let go, and long enough for a menu that just opened */
    steps(pl, 1, KB_BTN_MASK(button));
    steps(pl, 11, 0);
}
static int text_at(const st_ltext *t, int n, const char *src) {
    for (int i = 0; i < n; i++) if (!strcmp(t[i].src, src)) return i;
    return -1;
}
static double lum_of(uint32_t c) {
    double v[3] = { ((c >> 16) & 255) / 255.0, ((c >> 8) & 255) / 255.0, (c & 255) / 255.0 };
    for (int i = 0; i < 3; i++) v[i] = v[i] <= 0.03928 ? v[i] / 12.92 : pow((v[i] + 0.055) / 1.055, 2.4);
    return 0.2126 * v[0] + 0.7152 * v[1] + 0.0722 * v[2];
}

static void test_languages(void) {
    /* fonts: accents in each of them, except Tiny */
    uint8_t c1[256], c2[256];
    int differ_n = 0;
    for (int f = 0; f < ST_FONT_COUNT; f++) {
        st_pfont_glyph(f, 0xE9, c1);
        st_pfont_glyph(f, 'e', c2);
        if (memcmp(c1, c2, (size_t)(st_pfont_cell_w(f) * st_pfont_cell_h(f)))) differ_n++;
        else CHECK(f == ST_FONT_TINY, "only Tiny shows E for é (font %d)", f);
    }
    CHECK(differ_n == ST_FONT_COUNT - 1, "é is its own letter in the other fonts (%d)", differ_n);
    int blank = 0, unknown = 0;
    st_pfont_glyph(ST_FONT_TINY, '?', c2);
    for (int i = ST_FONT_CHARS; i < st_pfont_count(); i++) {
        int ink = 0;
        st_pfont_glyph(ST_FONT_TINY, st_pfont_char(i), c1);
        for (int k = 0; k < 4 * 6; k++) ink += c1[k];
        if (!ink) blank++;
        if (!memcmp(c1, c2, 24) && st_pfont_char(i) != 0xBF) unknown++;
    }
    CHECK(!blank && !unknown, "Tiny has a letter for every accented one (%d empty, %d as ?)", blank, unknown);
    CHECK(st_pfont_width(ST_FONT_MONO, "é") == 5 && st_pfont_width(ST_FONT_SANS, "été") == st_pfont_width(ST_FONT_SANS, "ete"), "an accented letter counts once");
    char lines[8][ST_DLG_TEXT];
    int n = st_talk_wrap(ST_FONT_MONO, "ééééééééééééé", 60, lines, 8);
    CHECK(n == 2 && !strcmp(lines[1], "ééé"), "a long word is cut between letters, never inside one (%d: %s)", n, n > 1 ? lines[1] : "");

    /* every text of the game, once */
    st_project p, q;
    talk_project(&p);
    p.menus.lives = 3;
    p.menus.saves = 2;
    int e = st_project_add_event(&p, ST_OWN_GAME, 0, ST_TRIG_BUTTON);
    p.ev[e].param = 7;   /* SELECT */
    int k = add_act(&p, e, ST_ACT_MESSAGE);
    snprintf(p.ev[e].act[k].text, ST_TEXT_MAX, "You have {score} seeds");
    st_project_add_script(&p, "helper", "-- game.message(\"not this\")\nfunction f() game.message(\"Mind the \\\"gap\\\"\") game.say('Hi') game.message(\"n: \" .. 3) end\nlocal t = game.tr(\"Open\")\n");
    snprintf(p.opt.does[0], ST_NAME_MAX, "Jump");
    st_ltext *t = st_lang_texts(&p, &n);
    CHECK(t && text_at(t, n, "Will you help me?") >= 0 && text_at(t, n, "Sage") >= 0 && text_at(t, n, "You have {score} seeds") >= 0, "dialogue, names and messages are listed");
    CHECK(text_at(t, n, "Mind the \"gap\"") >= 0 && text_at(t, n, "Hi") >= 0 && text_at(t, n, "Open") >= 0, "words in scripts too");
    CHECK(text_at(t, n, "not this") < 0 && text_at(t, n, "n: ") < 0 && text_at(t, n, "n:") < 0, "but not comments, or words joined to something");
    CHECK(text_at(t, n, "Jump") >= 0 && text_at(t, n, "PAUSED") >= 0 && t[text_at(t, n, "PAUSED")].builtin && text_at(t, n, "GAME OVER") >= 0, "and the menus' own");
    int twice = 0;
    for (int i = 0; i < n; i++) if (text_at(t, n, t[i].src) != i) twice++;
    CHECK(!twice, "each once");
    free(t);
    p.menus.pause = false;
    t = st_lang_texts(&p, &n);
    CHECK(text_at(t, n, "PAUSED") < 0, "without a pause menu, its words are not asked for");
    free(t);
    p.menus.pause = true;

    /* adding one: the ready-made words come with it */
    int fr = st_project_add_lang(&p, "Français"), own = st_project_add_lang(&p, "Mine");
    CHECK(fr == 0 && own == 1 && st_project_add_lang(&p, "Mine") < 0 && st_project_add_lang(&p, "English") < 0, "two languages; not twice, nor the project's own");
    n = st_lang_fill(&p, fr);
    CHECK(n > 25 && !strcmp(st_lang_get(&p.lang[fr], "Continue"), "Continuer") && !st_lang_fill(&p, fr), "French has the menus' words (%d)", n);
    CHECK(!st_lang_fill(&p, own), "a language the Studio does not know starts empty");
    for (int l = 0; l < ST_LANG_READY; l++) {   /* every ready-made word can be shown and keeps to a menu's width */
        st_project r;
        talk_project(&r);
        r.menus.lives = 1;
        r.menus.saves = 2;
        int li = st_project_add_lang(&r, st_lang_ready[l]);
        st_lang_fill(&r, li);
        int bad = 0, wide = 0;
        for (int i = 0; i < r.lang[li].n; i++) {
            char why[200];
            st_lang_problem(&r, r.lang[li].tr[i].src, r.lang[li].tr[i].text, why, sizeof why);
            if (why[0]) { bad++; printf("  (%s: %s)\n", r.lang[li].tr[i].text, why); }
            if (kb_text_width(r.lang[li].tr[i].text) > 200) wide++;
        }
        CHECK(!bad && !wide, "%s: all its letters are in the fonts and nothing is too wide", st_lang_ready[l]);
        st_project_free(&r);
    }
    CHECK(st_lang_set(&p.lang[fr], "Will you help me?", "Tu m'aides ?") && st_lang_set(&p.lang[fr], "You have {score} seeds", "Tu as {score} graines"), "written");
    CHECK(st_lang_set(&p.lang[fr], "Hello there, traveller. This first line is long enough to need two lines.", "Été à la forêt : ça brûle, là-bas, près du château où le garçon dort."), "a line with accents");
    char why[200];
    st_lang_problem(&p, "You have {score} seeds", "Tu as des graines", why, sizeof why);
    CHECK(strstr(why, "{score} is missing"), "a value left out is noticed: %s", why);
    st_lang_problem(&p, "Hi", "Привет", why, sizeof why);
    CHECK(strstr(why, "no \"П\""), "a letter the fonts lack is noticed: %s", why);
    st_lang_problem(&p, "Hi", "Čau, świecie", why, sizeof why);
    CHECK(!why[0], "Czech and Polish letters are fine");

    /* copied, compared, saved and loaded */
    p.opt.speed = false;
    p.opt.contrast_pal = 0;
    CHECK(st_project_copy(&q, &p) && st_project_equal(&p, &q), "a copy is the same");
    st_lang_set(&q.lang[fr], "Hi", "Salut");
    CHECK(!st_project_equal(&p, &q) && !st_lang_get(&p.lang[fr], "Hi")[0], "until one translation changes; the other keeps its own");
    st_project_free(&q);
    char dir[700], err[300], notes[300];
    snprintf(dir, sizeof dir, "%s/Words.kbproj", tmp);
    CHECK(st_project_save(&p, dir, err, sizeof err) && st_project_load(&q, dir, err, sizeof err) && st_project_equal(&p, &q), "saved and loaded the same: %s", err);
    st_project_free(&q);

    /* the translator's table */
    char table[760];
    snprintf(table, sizeof table, "%s/words.tsv", tmp);
    CHECK(st_lang_write_table(&p, table, err, sizeof err), "table: %s", err);
    char *s = slurp(table, NULL);
    CHECK(s && !strncmp(s, "Where\tEnglish\tFrançais\tMine\n", 28) && strstr(s, "\tWill you help me?\tTu m'aides ?\t\n") && strstr(s, "\"Mind the \"\"gap\"\"\""), "a line a text, a column a language");
    free(s);
    CHECK(st_lang_read_table(&p, table, err, sizeof err) == 0, "read back unchanged: nothing changes");
    spit(table, "\xEF\xBB\xBFMine\tNotes\tEnglish\r\nAufi\tx\tOpen\r\n\"Obacht \"\"da\"\"\"\t\t\"Mind the \"\"gap\"\"\"\r\n\t\tHi\r\n");   /* as a spreadsheet writes it, columns moved */
    CHECK(st_lang_read_table(&p, table, err, sizeof err) == 2 && !strcmp(st_lang_get(&p.lang[own], "Open"), "Aufi") &&
          !strcmp(st_lang_get(&p.lang[own], "Mind the \"gap\""), "Obacht \"da\""), "columns are found by their names, quotes undone");
    spit(table, "Text\tMine\nOpen\tx\n");
    CHECK(st_lang_read_table(&p, table, err, sizeof err) < 0 && strstr(err, "first line"), "a table without the columns is refused: %s", err);
    CHECK(st_lang_read_table(&p, "/nowhere/at/all.tsv", err, sizeof err) < 0, "or one that is not there");

    /* in the game: it asks first, remembers, and everything is in that language */
    char cart[700], saves[700];
    snprintf(cart, sizeof cart, "%s/wordscart", tmp);
    snprintf(saves, sizeof saves, "%s/wordsaves", tmp);
    p.look.font = ST_FONT_SANS;
    p.look.speed = 0;
    p.title.on = true;
    CHECK(st_project_export(&p, NULL, cart, true, notes, sizeof notes, err, sizeof err), "exported: %s", err);
    st_play *pl = st_play_open(cart, saves, err, sizeof err);
    if (pl) {
        steps(pl, 12, 0);
        CHECK(log_has(pl, "studio: menu title") || log_has(pl, "menu title"), "the first time, it asks for the language");
        shot3d(pl, "langask");
        tap(pl, KB_BTN_DOWN);
        tap(pl, KB_BTN_A);
        CHECK(log_has(pl, "menu Français"), "Français chosen");
        tap(pl, KB_BTN_A);   /* off the title */
        tap(pl, KB_BTN_START);
        shot3d(pl, "langpause");
        tap(pl, KB_BTN_START);
        steps(pl, 30, 0);
        steps(pl, 6, KB_BTN_MASK(KB_BTN_RIGHT));
        tap(pl, KB_BTN_A);
        shot3d(pl, "langtalk");
        CHECK(!st_play_failed(pl), "no error: %s", st_play_error(pl));
        char out[200];
        CHECK(watch_value(pl, "Mode", out, sizeof out)[0] && !strcmp(out, "talking"), "talking (%s)", out);
        st_play_close(pl);
    }
    pl = st_play_open(cart, saves, err, sizeof err);
    if (pl) {
        steps(pl, 12, 0);
        CHECK(!log_has(pl, "menu title"), "the next time it does not ask");
        st_play_close(pl);
    }
    /* the words themselves, asked in a script */
    int sc = st_project_find_script(&p, "helper");
    free(p.script[sc].code);
    p.script[sc].code = strdup("function on_start(self)\n  game.log(game.language() .. '|' .. game.tr('Will you help me?') .. '|' .. game.tr(' SCORE ') .. '|' .. game.tr('Nobody wrote this') .. '|' .. game.fill('You have {score} seeds'))\nend\n");
    snprintf(p.obj[0].script, sizeof p.obj[0].script, "%s", p.script[sc].name);
    CHECK(st_project_export(&p, NULL, cart, true, notes, sizeof notes, err, sizeof err), "exported: %s", err);
    pl = st_play_open(cart, saves, err, sizeof err);
    if (pl) {
        steps(pl, 15, 0);
        tap(pl, KB_BTN_A);
        CHECK(log_has(pl, "Français|Tu m'aides ?| SCORE |Nobody wrote this|Tu as 0 graines"), "scripts: game.tr, and words nobody translated stay");
        st_play_close(pl);
    }
    /* a palette deleted, a language deleted */
    st_project_delete_lang(&p, fr);
    CHECK(p.nlang == 1 && !strcmp(p.lang[0].name, "Mine") && !strcmp(st_lang_get(&p.lang[0], "Open"), "Aufi"), "one language deleted, the other whole");
    st_project_free(&p);
}

/* a script's own colours keep the player's high contrast; a map tried again gives back the score and the variables */
static void test_scripts_and_the_player(void) {
    st_project p;
    talk_project(&p);
    p.map[0].ninst = 1;
    p.menus.pause = true;
    p.opt.on = p.opt.contrast = true;
    int coins = st_project_add_var(&p, "gems", 0);
    CHECK(coins >= 0, "a variable");
    int e = st_project_add_event(&p, ST_OWN_GAME, 0, ST_TRIG_BUTTON);
    p.ev[e].param = 0;
    static const char *const does[3] = { "kb.palette({'#301020','#5a3040','#907060','#d0b080','#ffe0a0'})", "game.add_score(5) game.add_var('gems', 2)",
                                         "game.log('got ' .. game.score())" };
    for (int i = 0; i < 3; i++) snprintf(p.ev[e].act[add_act(&p, e, ST_ACT_LUA)].text, ST_TEXT_MAX, "%s", does[i]);
    e = st_project_add_event(&p, ST_OWN_MAP, 0, ST_TRIG_START);
    snprintf(p.ev[e].act[add_act(&p, e, ST_ACT_LUA)].text, ST_TEXT_MAX, "game.log('in: '..game.score()..' '..game.var('gems'))");
    char cart[700], saves[700], file[1000], err[300], notes[300];
    snprintf(cart, sizeof cart, "%s/triescart", tmp);
    snprintf(saves, sizeof saves, "%s/triessaves", tmp);
    CHECK(st_project_export(&p, NULL, cart, true, notes, sizeof notes, err, sizeof err), "exported: %s", err);
    static const uint32_t made[5] = { 0x301020, 0x5a3040, 0x907060, 0xd0b080, 0xffe0a0 };
    uint32_t hc[5];
    st_high_contrast(made, hc);
    for (int high = 0; high < 2; high++) {
        if (high) {   /* chosen in the game's Settings, some other day */
            kb_cart *c = kb_cart_open(cart, NULL, err, sizeof err);
            CHECK(c != NULL, "the cartridge: %s", err);
            if (!c) break;
            kb_platform_mkdirs(saves);
            snprintf(file, sizeof file, "%s/%s.sav", saves, kb_cart_info(c)->id);
            kb_cart_close(c);
            spit(file, "{slots={},settings={contrast=true}}");
        }
        st_play *pl = st_play_open(cart, high ? saves : NULL, err, sizeof err);
        CHECK(pl != NULL, "starts: %s", err);
        if (!pl) break;
        steps(pl, 20, 0);
        CHECK(log_has(pl, "in: 0 0"), "a new game");
        tap(pl, KB_BTN_A);
        steps(pl, 3, 0);
        CHECK(log_has(pl, "got 5"), "something picked up");
        unsigned other = 0;
        for (int i = 0; i < 240 * 240; i++) {
            uint32_t c = pl->argb[i] & 0xFFFFFF;
            bool known = false;
            for (int j = 0; j < 5; j++) known = known || c == (high ? hc[j] : made[j]);
            other += !known;
        }
        CHECK(!other, "%s: %u pixels in other colours", high ? "high contrast also for a script's palette" : "a script's palette as it is", other);
        tap(pl, KB_BTN_START);
        tap(pl, KB_BTN_DOWN);
        tap(pl, KB_BTN_A);
        steps(pl, 5, 0);
        int starts = 0;
        for (int i = 0; i < pl->nlog; i++) starts += strstr(pl->log[i], "in: 0 0") != NULL;
        CHECK(log_has(pl, "menu Restart this map") && starts == 2, "the map again: the score and the variables too (%d)", starts);
        CHECK(!st_play_failed(pl), "no error: %s", st_play_error(pl));
        st_play_close(pl);
    }
    st_project_free(&p);
}

static void test_player_settings(void) {
    /* high contrast: evenly spaced, the same order, whatever the palette */
    int bad = 0, order = 0;
    for (int i = 0; i < kb_theme_count(); i++) {
        uint32_t in[5], out[5];
        for (int k = 0; k < 5; k++) in[k] = kb_theme_get(i)->colors[k].r * 65536u + kb_theme_get(i)->colors[k].g * 256u + kb_theme_get(i)->colors[k].b;
        st_high_contrast(in, out);
        double l[5];
        for (int k = 0; k < 5; k++) l[k] = lum_of(out[k]);
        for (int x = 0; x < 5; x++) for (int y = 0; y < 5; y++) {
            if (x != y && (l[x] > l[y] ? (l[x] + .05) / (l[y] + .05) : (l[y] + .05) / (l[x] + .05)) < 2.0) bad++;
            if (lum_of(in[x]) > lum_of(in[y]) && l[x] < l[y]) order++;
        }
    }
    CHECK(!bad && !order, "high contrast: any two of the five at least 2:1 apart, darker stays darker, in every theme (%d, %d)", bad, order);

    st_project p;
    talk_project(&p);
    p.map[0].ninst = 1;   /* nobody to talk to: A is only A */
    int e = st_project_add_event(&p, ST_OWN_GAME, 0, ST_TRIG_BUTTON);   /* A: noted; B: a flash and a shake */
    p.ev[e].param = 0;
    int k = add_act(&p, e, ST_ACT_LUA);
    snprintf(p.ev[e].act[k].text, ST_TEXT_MAX, "game.log('A at ' .. kb.frame())");
    e = st_project_add_event(&p, ST_OWN_GAME, 0, ST_TRIG_BUTTON);
    p.ev[e].param = 7;
    k = add_act(&p, e, ST_ACT_FLASH);
    p.ev[e].act[k].a = 4;
    p.ev[e].act[k].b = 20;
    snprintf(p.opt.does[0], ST_NAME_MAX, "Jump");
    snprintf(p.opt.does[5], ST_NAME_MAX, "Pause");
    char cart[700], saves[700], err[300], notes[300], out[200];
    snprintf(cart, sizeof cart, "%s/setcart", tmp);
    snprintf(saves, sizeof saves, "%s/setsaves", tmp);
    CHECK(st_project_export(&p, NULL, cart, true, notes, sizeof notes, err, sizeof err), "exported: %s", err);
    st_play *pl = st_play_open(cart, saves, err, sizeof err);
    if (!pl) { CHECK(false, "starts: %s", err); st_project_free(&p); return; }
    int x0, y0, x1, y1;
    steps(pl, 30, 0);
    obj_at(pl, "hero", &x0, &y0);
    steps(pl, 30, KB_BTN_MASK(KB_BTN_RIGHT));
    obj_at(pl, "hero", &x1, &y1);
    int full = x1 - x0;
    steps(pl, 40, KB_BTN_MASK(KB_BTN_LEFT));
    steps(pl, 20, 0);
    /* START, Settings (third), Speed: two to the right is 50 */
    tap(pl, KB_BTN_START);
    tap(pl, KB_BTN_DOWN);
    tap(pl, KB_BTN_DOWN);
    tap(pl, KB_BTN_A);
    CHECK(log_has(pl, "menu Settings") && log_has(pl, "menu SETTINGS"), "the pause menu opens the settings");
    shot3d(pl, "settings");
    tap(pl, KB_BTN_RIGHT);
    CHECK(log_has(pl, "menu Speed: 75%"), "75 percent");
    tap(pl, KB_BTN_A);
    CHECK(log_has(pl, "menu Speed: 50%"), "50 percent");
    uint32_t after = 0;
    tap(pl, KB_BTN_DOWN);
    tap(pl, KB_BTN_A);
    uint32_t hc[5];
    st_high_contrast(p.pal[0].c, hc);
    for (int i = 0; i < 240 * 240; i++) {
        uint32_t c = pl->argb[i] & 0xFFFFFF;
        bool known = false;
        for (int j = 0; j < 5; j++) if (c == hc[j]) known = true;
        if (!known) after++;
    }
    CHECK(log_has(pl, "Colours: high contrast") && !after, "high contrast: the whole screen changes at once (%u pixels did not)", (unsigned)after);
    shot3d(pl, "contrast");
    tap(pl, KB_BTN_DOWN);
    tap(pl, KB_BTN_LEFT);
    CHECK(log_has(pl, "Flashes, shaking: off"), "no flashes");
    tap(pl, KB_BTN_DOWN);
    tap(pl, KB_BTN_A);
    CHECK(log_has(pl, "Words typed out: off"), "words at once");
    tap(pl, KB_BTN_DOWN);
    tap(pl, KB_BTN_DOWN);
    tap(pl, KB_BTN_A);
    CHECK(log_has(pl, "menu CONTROLS"), "the controls");
    shot3d(pl, "controls");
    tap(pl, KB_BTN_A);          /* Jump: press the button for it */
    shot3d(pl, "controlsask");
    tap(pl, KB_BTN_R);
    CHECK(log_has(pl, "button A is now R"), "Jump goes on R");
    tap(pl, KB_BTN_B);          /* back to the settings, then to the pause menu, then the game */
    tap(pl, KB_BTN_B);
    tap(pl, KB_BTN_B);
    CHECK(!strcmp(watch_value(pl, "Mode", out, sizeof out), "playing"), "B goes back out (%s)", out);
    pl->nlog = 0;
    tap(pl, KB_BTN_A);
    CHECK(!log_has(pl, "A at"), "A does nothing now");
    tap(pl, KB_BTN_R);
    CHECK(log_has(pl, "A at"), "R does what A did");
    steps(pl, 80, 0);
    obj_at(pl, "hero", &x0, &y0);
    steps(pl, 30, KB_BTN_MASK(KB_BTN_RIGHT));
    obj_at(pl, "hero", &x1, &y1);
    CHECK(x1 - x0 >= full / 2 - 2 && x1 - x0 <= full / 2 + 2, "at half speed it walks half as far (%d, %d before)", x1 - x0, full);
    /* a press in a frame that is skipped is not lost */
    int seen = 0;
    for (int i = 0; i < 6; i++) {
        pl->nlog = 0;
        steps(pl, 1, KB_BTN_MASK(KB_BTN_R));
        steps(pl, 2 + i % 2, 0);   /* on even frames and on odd ones */
        if (log_has(pl, "A at")) seen++;
    }
    CHECK(seen == 6, "one-frame presses all count at half speed (%d of 6)", seen);
    tap(pl, KB_BTN_SELECT);
    int white = count_rgb_in(pl, hc[4], 0, 0, 240, 240);
    CHECK(white < 240 * 240 / 4, "the flash stays away (%d)", white);
    CHECK(!st_play_failed(pl), "no error: %s", st_play_error(pl));
    st_play_close(pl);
    /* started again: all of it remembered */
    pl = st_play_open(cart, saves, err, sizeof err);
    if (pl) {
        steps(pl, 30, 0);
        tap(pl, KB_BTN_R);
        CHECK(log_has(pl, "A at"), "started again: the button is remembered");
        CHECK(count_rgb_in(pl, hc[1], 0, 0, 240, 240) + count_rgb_in(pl, hc[2], 0, 0, 240, 240) > 100, "and the colours");
        st_play_close(pl);
    }
    /* a damaged save: every button still does something */
    char file[1200], cmd[1500];
    snprintf(cmd, sizeof cmd, "find '%s' -type f | head -1 > '%s/savename'", saves, tmp);
    snprintf(file, sizeof file, "%s/savename", tmp);
    if (!system(cmd)) {
        char *nm = slurp(file, NULL);
        if (nm) {
            nm[strcspn(nm, "\n")] = 0;
            spit(nm, "{settings={keys={A='R',B='R',C=5},speed=3,contrast='x',lang=7}}");
            pl = st_play_open(cart, saves, err, sizeof err);
            if (pl) {
                steps(pl, 30, 0);
                tap(pl, KB_BTN_A);
                CHECK(!st_play_failed(pl) && log_has(pl, "A at"), "a damaged save: the buttons are as they were made (%s)", st_play_error(pl));
                st_play_close(pl);
            }
            free(nm);
        }
    }
    /* off, and no languages: no Settings anywhere */
    p.opt.on = false;
    CHECK(st_project_export(&p, NULL, cart, true, notes, sizeof notes, err, sizeof err), "exported: %s", err);
    pl = st_play_open(cart, NULL, err, sizeof err);
    if (pl) {
        steps(pl, 30, 0);
        tap(pl, KB_BTN_START);
        tap(pl, KB_BTN_DOWN);
        tap(pl, KB_BTN_DOWN);
        tap(pl, KB_BTN_A);
        CHECK(log_has(pl, "menu Start again") && !log_has(pl, "menu SETTINGS"), "switched off: the pause menu is as before");
        st_play_close(pl);
    }
    /* the title's own item, and a long message over two lines */
    p.opt.on = p.title.on = p.menus.title_menu = true;
    st_menus_add_item(&p.menus, ST_ITEM_SETTINGS);
    CHECK(st_project_export(&p, NULL, cart, true, notes, sizeof notes, err, sizeof err), "exported: %s", err);
    pl = st_play_open(cart, NULL, err, sizeof err);
    if (pl) {
        steps(pl, 12, 0);
        tap(pl, KB_BTN_DOWN);
        tap(pl, KB_BTN_A);
        CHECK(log_has(pl, "menu SETTINGS"), "a title menu item opens them");
        tap(pl, KB_BTN_B);
        tap(pl, KB_BTN_A);
        CHECK(log_has(pl, "menu Start") && !strcmp(watch_value(pl, "Mode", out, sizeof out), "playing"), "and back to the title, whose first item starts the game (%s)", out);
        st_play_close(pl);
    }
    st_project_free(&p);
}

static void test_speed(void) {
    char dir[700], err[300], notes[300];
    snprintf(dir, sizeof dir, "%s/speeds", tmp);
    mkdir(dir, 0755);
    st_devices v;
    st_devices_load(&v, dir);
    CHECK(v.ready && !v.d[ST_DEV_CUBEXX].measured && !v.d[ST_DEV_PI3].measured && v.d[ST_DEV_HERE].measured && v.d[ST_DEV_HERE].logic > 0.01 &&
          v.d[ST_DEV_HERE].drawing > 0.01, "this computer timed (%.2f %.2f %.2f), the consoles guessed", v.d[ST_DEV_HERE].logic, v.d[ST_DEV_HERE].drawing, v.d[ST_DEV_HERE].screen);
    CHECK(ST_DEV_PI3 == 0 && !v.d[0].measured, "the Studio starts with the slowest console, the Raspberry Pi 3B");
    for (int i = 1; i < ST_DEV_HERE; i++)
        CHECK(v.d[i].logic < v.d[0].logic && v.d[i].drawing < v.d[0].drawing && v.d[i].screen < v.d[0].screen, "%s is faster than it", v.d[i].name);
    v.d[ST_DEV_CUBEXX].logic = 10 * v.d[ST_DEV_HERE].logic;
    v.d[ST_DEV_CUBEXX].drawing = 5 * v.d[ST_DEV_HERE].drawing;
    v.d[ST_DEV_CUBEXX].screen = 3;
    v.d[ST_DEV_CUBEXX].measured = true;
    CHECK(fabs(st_perf_frame(&v, ST_DEV_CUBEXX, 0.5, 1) - 13) < 0.001 && fabs(st_perf_frame(&v, ST_DEV_HERE, 0.5, 1) - 1.5) < 0.001,
          "ten times slower at logic, five at drawing, 3 ms to show it: 13 ms");
    st_devices w;
    CHECK(st_devices_save(&v, dir), "kept");
    st_devices_load(&w, dir);
    CHECK(w.d[ST_DEV_CUBEXX].measured && fabs(w.d[ST_DEV_CUBEXX].screen - 3) < 0.01 && !w.d[ST_DEV_PI3].measured, "and found again");
    char path[760];
    snprintf(path, sizeof path, "%s/device-speeds.txt", dir);
    spit(path, "version 1\ncubexx nonsense\npi3 -4 0 1\ncubexx 1e99 1 1\n");
    st_devices_load(&w, dir);
    CHECK(!w.d[ST_DEV_CUBEXX].measured && !w.d[ST_DEV_PI3].measured, "a damaged file: the guesses");
    /* advice */
    st_advice adv[ST_PERF_ADVICE];
    st_play_cost c = { .frames = 100, .update_ms = 10, .draw_ms = 20, .worst_update = .1, .worst_draw = .2, .pixels = 100 * 57600, .calls = 20000, .steps = 1000 };
    CHECK(st_perf_advice(&v, ST_DEV_CUBEXX, &c, adv, ST_PERF_ADVICE) == 0, "a light screen: nothing to say");
    c.draw_ms = 500;
    c.pixels = 100 * 57600.0 * 5;
    c.is_3d = true;
    c.tris = 100 * 4000;
    int n = st_perf_advice(&v, ST_DEV_CUBEXX, &c, adv, ST_PERF_ADVICE);
    CHECK(n >= 3 && adv[0].serious && strstr(adv[0].text, "drawing") && strstr(adv[1].text, "4000 triangles") && strstr(adv[2].text, "5.0 screens") && strstr(adv[2].text, "fog"),
          "a heavy 3D one: too slow, and what to do (%d: %s)", n, n ? adv[0].text : "");
    c = (st_play_cost){ .frames = 100, .update_ms = 400, .draw_ms = 20, .worst_update = 4, .worst_draw = .2, .steps = 100 * 900 };
    n = st_perf_advice(&v, ST_DEV_CUBEXX, &c, adv, ST_PERF_ADVICE);
    CHECK(n == 2 && strstr(adv[0].text, "works out") && strstr(adv[1].text, "900 thousand Lua steps"), "heavy scripts: said so (%d)", n);
    /* a running game: its screens, apart */
    st_project p;
    talk_project(&p);
    p.title.on = true;
    p.map[0].ninst = 1;
    char cart[700];
    snprintf(cart, sizeof cart, "%s/speedcart", tmp);
    CHECK(st_project_export(&p, NULL, cart, true, notes, sizeof notes, err, sizeof err), "exported: %s", err);
    st_play *pl = st_play_open(cart, NULL, err, sizeof err);
    if (pl) {
        steps(pl, 40, 0);
        tap(pl, KB_BTN_A);
        steps(pl, 100, 0);
        CHECK(pl->nscreens == 2 && !strcmp(pl->screen[0].name, "Title screen") && !strcmp(pl->screen[1].name, "Town") && pl->screen_at == 1,
              "the title and the map timed apart (%d)", pl->nscreens);
        const st_play_cost *t = &pl->screen[1];
        CHECK(t->frames >= 80 && t->frames < 130 && t->pixels / t->frames > 57600 && t->pixels / t->frames < 57600 * 3 && t->steps / t->frames >= 1 && t->max_memory > 10000 &&
              t->update_ms > 0 && t->draw_ms > 0, "what a frame of it takes: %.1f screens, %.0f thousand steps", t->pixels / t->frames / 57600, t->steps / t->frames);
        st_play_costs_reset(pl);
        CHECK(pl->nscreens == 0 && pl->screen_at < 0, "timed again from nothing");
        st_play_close(pl);
    }
    st_project_free(&p);
}

static void test_ui_player_pages(void) {
    char projects[700];
    snprintf(projects, sizeof projects, "%s/projectsplayer", tmp);
    app = st_app_create(fonts, 1.0f, projects);
    if (!app) return;
    clock_s = 1000;
    frame();
    CHECK(click("Platformer##tpl"), "from a template");
    snprintf(app->new_name, sizeof app->new_name, "Reader");
    frame();
    CHECK(click("Create") && app->has_project, "Create");
    st_app_tab(app, ST_TAB_GAME);
    frames(2);
    CHECK(click("Player settings") && app->view == ST_VIEW_PLAYER, "Game tab → Player settings");
    studio_shot("playerpage");
    CHECK(app->proj.opt.on && click("Speed: on") && !app->proj.opt.speed, "the speed not offered");
    CHECK(click("does A"), "what A does");
    clear_field();
    type("Talk");
    CHECK(!strcmp(app->proj.opt.does[0], "Talk"), "typed (%s)", app->proj.opt.does[0]);
    char pal0[80];
    snprintf(pal0, sizeof pal0, "%s##hcp0", app->proj.pal[0].name);
    CHECK(click("Made from each palette##hcpal") && click(pal0) && app->proj.opt.contrast_pal == 0, "a palette of the project's for high contrast");
    CHECK(click("Undo") && click("Redo"), "undo and redo");
    CHECK(click("Languages (1)") && app->view == ST_VIEW_LANGS, "Game tab → Languages");
    CHECK(click("+ Language") && click("Français") && app->proj.nlang == 1 && app->proj.lang[0].n > 10, "+ Language, Français: with the menus' words (%d)", app->proj.nlang ? app->proj.lang[0].n : -1);
    frames(2);
    CHECK(click("All texts##langs") && app->lang_missing, "missing only");
    int had = app->proj.lang[0].n;
    CHECK(click("tr0"), "the first of them");
    type("Été");
    CHECK(app->proj.lang[0].n == had + 1 && !strcmp(app->proj.lang[0].tr[had].text, "Été"), "written, with its accents");
    CHECK(at("tr0", &(int){ 0 }, &(int){ 0 }), "it stays while it is written");
    studio_shot("langpage");
    CHECK(click("Undo") && app->proj.lang[0].n == had, "one Undo for the whole word (%d)", app->proj.lang[0].n);
    CHECK(click("New language name"), "another language");
    clear_field();
    type("Svenska");
    CHECK(click("Add this one") && app->proj.nlang == 2 && app->sel_lang == 1 && app->proj.lang[1].n == 0, "Svenska, empty");
    CHECK(click("Français##lang0") && app->sel_lang == 0, "back to French");
    CHECK(click("Find a text"), "find");
    type("PAUSED");
    frames(2);
    CHECK(click("Missing only##langs"), "all texts");
    frames(2);
    CHECK(at("tr0", &(int){ 0 }, &(int){ 0 }) && !at("tr2", &(int){ 0 }, &(int){ 0 }), "only what matches");
    CHECK(click_seen("Save the table"), "the table saved");
    char path[1200];
    snprintf(path, sizeof path, "%s/translations.tsv", app->dir);
    CHECK(exists(path), "next to the project: %s", path);
    CHECK(click_seen("Read it back") && !app->status_error, "and read: %s", app->status);
    CHECK(click("Play in Français##langs") && app->play, "played in French");
    frames(30);
    CHECK(app->play && !st_play_failed(app->play) && app->play_lang == 2, "in French, without asking");
    CHECK(click("Speed##play") && app->play_tab == 3 && app->perf.ready, "the Speed tab");
    frames(60);
    CHECK(app->perf_dev == ST_DEV_PI3 && at("Raspberry Pi 3B##perf", &(int){ 0 }, &(int){ 0 }), "it starts with the slowest console");
    CHECK(app->play->nscreens >= 1 && at("RG CubeXX##perf", &(int){ 0 }, &(int){ 0 }) && at("Frame bar##perf", &(int){ 0 }, &(int){ 0 }), "the screen's times, and the other consoles");
    studio_shot("speedtab");
    CHECK(click("Raspberry Pi 3B##perf") && app->perf_dev == ST_DEV_PI3, "the Pi");
    st_devices_load(&app->perf, app->projects_dir);
    snprintf(app->perf_num[0], sizeof app->perf_num[0], "7,5");
    snprintf(app->perf_num[1], sizeof app->perf_num[1], "6");
    snprintf(app->perf_num[2], sizeof app->perf_num[2], "2.5");
    frames(2);
    int fx = 0, fy = 0;
    at("Frame bar##perf", &fx, &fy);
    hover(fx, fy);
    st_ui_scroll(app->ui, 2000);   /* to the end of the panel */
    frames(4);
    CHECK(click("Use these##perf") && app->perf.d[ST_DEV_PI3].measured && fabs(app->perf.d[ST_DEV_PI3].logic - 7.5) < 0.001, "the console's own numbers used (%s)", app->status);
    snprintf(path, sizeof path, "%s/device-speeds.txt", app->projects_dir);
    CHECK(exists(path), "and written down for every project");
    st_app_play_stop(app);
    frame();
    CHECK(click_seen("Delete##lang") && app->proj.nlang == 1, "a language deleted");
    CHECK(click("Menus & text") && click("Pause##mp"), "the pause preview, with Settings in it");
    st_app_destroy(app);
    app = NULL;
}

/* the two samples made with everything: a circuit driven to the end, a song played through */
static st_play *demo_play(const st_project *p, const char *name) {
    char cart[700], err[300], notes[300];
    snprintf(cart, sizeof cart, "%s/demo-%s", tmp, name);
    if (!st_project_export(p, NULL, cart, true, notes, sizeof notes, err, sizeof err)) { CHECK(false, "%s exports: %s", name, err); return NULL; }
    kb_audio_reset();
    st_play *pl = st_play_open(cart, NULL, err, sizeof err);
    CHECK(pl != NULL, "%s starts: %s", name, err);
    return pl;
}
static void heard(st_play *pl, int n, unsigned buttons) {   /* frames with the sound running, so a song moves on */
    static int16_t mix[2 * 735];
    for (int i = 0; i < n; i++) { st_play_step(pl, buttons); st_play_read_log(pl); kb_audio_mix(mix, 735); }
}
static void seen(const st_play *pl, const char *name) {
    if (!getenv("KB_STUDIO_SHOT")) return;
    char path[800];
    snprintf(path, sizeof path, "%s.%s.png", getenv("KB_STUDIO_SHOT"), name);
    kb_png_write(path, pl->argb, ST_PLAY_W, ST_PLAY_H);
}

static void test_map_scripts(void) {
    st_project p, q;
    memset(&q, 0, sizeof q);
    talk_project(&p);
    int sc = st_project_add_script(&p, "rules",
        "local n = 0\n"
        "function on_start() game.log('begins ' .. game.map_name()) local s = game.song_notes('tune', 'Steps') game.log('steps ' .. #s .. ' ' .. s[2].beat .. ' ' .. s[2].pitch .. ' ' .. tostring(game.song_notes('tune', 'None'))) end\n"
        "function on_update() n = n + 1 if n == 10 then game.log('ten') end end\n"
        "function on_draw() kb.rectfill(0, 40, 4, 4, 3) end\n"
        "function on_hud() kb.rectfill(100, 100, 40, 20, 4) end\n");
    snprintf(p.map[0].script, ST_NAME_MAX, "%s", p.script[sc].name);
    int si = st_project_add_song(&p, "tune");
    int tr = st_song_add_track(&p.song[si], "Steps", ST_SRC_SINE);
    p.song[si].track[tr].mute = true;
    st_song_add_note(&p.song[si].track[tr], 0, 12, 72, 100);
    st_song_add_note(&p.song[si].track[tr], 72, 12, 74, 100);
    char dir[700], err[300];
    snprintf(dir, sizeof dir, "%s/Rules.kbproj", tmp);
    CHECK(st_project_save(&p, dir, err, sizeof err) && st_project_load(&q, dir, err, sizeof err) && st_project_equal(&p, &q) && !strcmp(q.map[0].script, "rules"), "a map's script is kept: %s", err);
    st_project_free(&q);
    st_play *pl = demo_play(&p, "rules");
    if (pl) {
        steps(pl, 20, 0);
        CHECK(log_has(pl, "begins Town") && log_has(pl, "steps 2 1.5 74 nil") && log_has(pl, "ten"), "on_start and on_update run; the notes of a muted track");
        CHECK(count_rgb_in(pl, p.pal[0].c[4] & 0xFFFFFF, 100, 100, 140, 120) == 800, "on_hud draws over the game");
        st_play_close(pl);
    }
    CHECK(edit_script(&p, "rules", "function on_update() ", "function on_update() local x = nil + 1 "), "(a mistake in it)");
    pl = demo_play(&p, "rules2");
    if (pl) {
        steps(pl, 5, 0);
        CHECK(!st_play_failed(pl) && log_has(pl, "map script on_update"), "a mistake is told, and the game goes on");
        st_play_close(pl);
    }
    st_project_delete_script(&p, st_project_find_script(&p, "rules"));
    CHECK(!p.map[0].script[0], "the script deleted, the map has none");
    st_project_free(&p);
}

static void test_driving(void) {
    st_project p, q;
    memset(&q, 0, sizeof q);
    st_project_init(&p, "Drive");
    p.title.on = false;
    int m = st_project_add_map3d(&p, "Track", 60, 60, 4);
    st_world *w = p.map[m].w3;
    CHECK(st_world_make_ground(w), "ground");
    for (int z = 0; z < 60; z++) for (int x = 20; x < 40; x++) w->gm[z * 60 + x] = 3;   /* the road: material 2 (from 0), 20 wide */
    w->drive = true;
    w->road_mat = 2;
    w->speed = 80;
    w->accel = 50;
    w->spawn_x = 300; w->spawn_z = 50; w->spawn_y = 10; w->spawn_turn = 0;
    st_world_set(w, 30, 1, 57, 1);
    char dir[700], err[300];
    snprintf(dir, sizeof dir, "%s/Drive.kbproj", tmp);
    CHECK(st_project_save(&p, dir, err, sizeof err) && st_project_load(&q, dir, err, sizeof err) && st_project_equal(&p, &q) && q.map[0].w3->drive && q.map[0].w3->road_mat == 2 && q.map[0].w3->accel == 50,
          "driving is kept: %s", err);
    st_project_free(&q);
    int sc = st_project_add_script(&p, "tell", "function on_update() local p = game.player if kb.frame() % 10 == 0 then game.set_var('v', math.floor((p.v or 0) * 100)) game.set_var('off', p.offroad and 1 or 0) game.set_var('boost', math.floor(p.boost * 100)) end end\n");
    snprintf(p.map[0].script, ST_NAME_MAX, "%s", p.script[sc].name);
    st_project_add_var(&p, "v", 0);
    st_project_add_var(&p, "off", 0);
    st_project_add_var(&p, "boost", 0);
    st_play *pl = demo_play(&p, "drive");
    if (pl) {
        float x, y, z, x1, y1, z1;
        char v[40];
        steps(pl, 20, 0);
        player3d(pl, &x, &y, &z);
        steps(pl, 60, KB_BTN_MASK(KB_BTN_A));
        player3d(pl, &x1, &y1, &z1);
        CHECK(z1 - z > 1.8f && z1 - z < 3.2f && fabsf(x1 - x) < 0.05f, "a second of gas: it gathers speed (%.2f blocks)", (double)(z1 - z));
        steps(pl, 60, KB_BTN_MASK(KB_BTN_A));
        CHECK(atoi(watch_value(pl, "v", v, sizeof v)) >= 780 && atoi(v) <= 800, "to its top speed (%s)", v);
        steps(pl, 40, KB_BTN_MASK(KB_BTN_B));
        CHECK(atoi(watch_value(pl, "v", v, sizeof v)) < 150, "the brake (%s)", v);
        steps(pl, 60, KB_BTN_MASK(KB_BTN_B));
        CHECK(atoi(watch_value(pl, "v", v, sizeof v)) < -100, "then backwards (%s)", v);
        steps(pl, 90, KB_BTN_MASK(KB_BTN_A));
        steps(pl, 50, KB_BTN_MASK(KB_BTN_A) | KB_BTN_MASK(KB_BTN_L) | KB_BTN_MASK(KB_BTN_LEFT));
        steps(pl, 11, KB_BTN_MASK(KB_BTN_A));
        CHECK(atoi(watch_value(pl, "boost", v, sizeof v)) > 30, "a long drift let go: a burst of speed (%s)", v);
        steps(pl, 260, KB_BTN_MASK(KB_BTN_A));
        CHECK(!strcmp(watch_value(pl, "off", v, sizeof v), "1") && atoi(watch_value(pl, "v", v, sizeof v)) < 380, "on the grass it is slow (%s)", v);
        CHECK(!st_play_failed(pl), "no error: %s", st_play_error(pl));
        st_play_close(pl);
    }
    st_project_free(&p);
}

static void test_samples(void) {
    st_project p;
    if (open_demo(&p, "Pebble Cup")) {
        CHECK(p.nmap == 2 && p.map[0].w3 && p.map[1].w3 && p.map[0].w3->drive && p.nmodel == 1 && p.nscript == 1 && !strcmp(p.map[1].script, "race"),
              "Pebble Cup: two circuits, one kart, one script for both");
        /* a driver that steers for the middle of the road ahead */
        CHECK(edit_script(&p, "race", "function on_update()\n",
            "local real, bot = kb.btn, {}\n"
            "function kb.btn(b) if bot[b] ~= nil then return bot[b] end return real(b) end\n"
            "function on_update()\n"
            "  do local p = game.player local x, z = road(me.u + 1.1, 0) local want = math.atan(x - p.x, z - p.z)\n"
            "  local d = (want - p.turn + math.pi) % (2 * math.pi) - math.pi\n"
            "  bot.A, bot.LEFT, bot.RIGHT, bot.R = true, d > 0.06, d < -0.06, math.abs(d) > 0.45 end\n"), "(a test version that drives itself)");
        st_play *pl = demo_play(&p, "racer");
        if (pl) {
            steps(pl, 20, 0);
            tap(pl, KB_BTN_A);
            steps(pl, 700, 0);
            seen(pl, "racer");
            CHECK(log_has(pl, "race: Meadow Ring") && log_has(pl, "race: go"), "the first circuit: three, two, one, go");
            for (int i = 0; i < 60 && !log_has(pl, "race: finished"); i++) { pl->nlog = 0; steps(pl, 60, 0); }
            CHECK(log_has(pl, "race: finished 1ST"), "three laps, driven well: first");
            pl->nlog = 0;
            steps(pl, 100, 0);
            tap(pl, KB_BTN_A);
            steps(pl, 60, 0);
            CHECK(log_has(pl, "race: Moonlit Loop"), "then the second circuit");
            for (int i = 0; i < 75 && !log_has(pl, "race: finished"); i++) { pl->nlog = 0; steps(pl, 60, 0); }
            CHECK(log_has(pl, "race: finished"), "driven to the end too");
            steps(pl, 100, 0);
            tap(pl, KB_BTN_A);
            steps(pl, 60, 0);
            CHECK(log_has(pl, "won with score 20") || log_has(pl, "score 17"), "and the cup is over");
            CHECK(!st_play_failed(pl), "no error: %s", st_play_error(pl));
            /* what it asks of a console, kept in hand */
            for (int i = 0; i < pl->nscreens; i++)
                if (pl->screen[i].is_3d) CHECK(pl->screen[i].max_tris < 3000 && pl->screen[i].pixels / pl->screen[i].frames < 57600 * 3.5, "%s: at most %.0f triangles, %.1f screens of pixels",
                                               pl->screen[i].name, pl->screen[i].max_tris, pl->screen[i].pixels / pl->screen[i].frames / 57600);
            st_play_close(pl);
        }
        st_project_free(&p);
        /* standing still: the rivals finish, the race does not */
        if (open_demo(&p, "Pebble Cup")) {
            pl = demo_play(&p, "racer-still");
            if (pl) {
                steps(pl, 20, 0);
                tap(pl, KB_BTN_A);
                steps(pl, 1500, 0);
                CHECK(!st_play_failed(pl) && !log_has(pl, "race: finished") && !log_has(pl, "race: lap"), "nobody at the wheel: no laps");
                st_play_close(pl);
            }
            st_project_free(&p);
        }
    }
    if (open_demo(&p, "Lantern Parade")) {
        CHECK(p.nsong == 2 && p.song[0].ntracks == 6 && p.song[0].track[4].mute && p.song[0].track[5].nnotes > p.song[0].track[4].nnotes && p.song[0].track[4].nnotes > 30,
              "Lantern Parade: two songs, their steps in muted tracks (%d easy, %d hard)", p.song[0].track[4].nnotes, p.song[0].track[5].nnotes);
        CHECK(edit_script(&p, "parade", "local AUTO = false", "local AUTO = true"), "(a test version that plays itself)");
        st_play *pl = demo_play(&p, "parade");
        if (pl) {
            heard(pl, 20, 0);
            tap(pl, KB_BTN_A);
            heard(pl, 20, 0);
            heard(pl, 1, KB_BTN_MASK(KB_BTN_DOWN));
            heard(pl, 10, 0);
            heard(pl, 1, KB_BTN_MASK(KB_BTN_RIGHT));
            heard(pl, 10, 0);
            heard(pl, 1, KB_BTN_MASK(KB_BTN_A));
            heard(pl, 900, 0);
            seen(pl, "parade");
            CHECK(log_has(pl, "parade: Firecracker Alley, Hard"), "the second song, Hard");
            heard(pl, 1, KB_BTN_MASK(KB_BTN_START));   /* a pause: the song waits */
            heard(pl, 120, 0);
            CHECK(!kb_song_playing(), "paused, the song is quiet");
            heard(pl, 1, KB_BTN_MASK(KB_BTN_START));
            heard(pl, 2400, 0);
            CHECK(log_has(pl, "parade: through, grade S, 100%") && log_has(pl, "missed 0"), "played on the beat to the end: S");
            CHECK(!st_play_failed(pl), "no error: %s", st_play_error(pl));
            st_play_close(pl);
        }
        CHECK(edit_script(&p, "parade", "local AUTO = true", "local AUTO = false"), "(and one nobody plays)");
        pl = demo_play(&p, "parade-out");
        if (pl) {
            heard(pl, 20, 0);
            tap(pl, KB_BTN_A);
            heard(pl, 20, 0);
            heard(pl, 1, KB_BTN_MASK(KB_BTN_A));
            heard(pl, 1800, 0);
            CHECK(log_has(pl, "parade: out, grade F"), "nobody playing: the lanterns go out");
            st_play_close(pl);
        }
        st_project_free(&p);
    }
}

static void test_ui_map_script(void) {
    char projects[700];
    snprintf(projects, sizeof projects, "%s/projectsscript", tmp);
    app = st_app_create(fonts, 1.0f, projects);
    if (!app) return;
    clock_s = 1100;
    frame();
    CHECK(st_app_new_project(app, "Rally"), "project");
    st_app_tab(app, ST_TAB_WORLD);
    frames(2);
    CHECK(click("+ 3D map"), "+ 3D map");
    app->w3_panel = 2;   /* World */
    frames(3);
    studio_shot("w3world");
    st_rect r;
    int x = 0, y = 0;
    for (int i = 0; i < 30 && !(st_ui_find(app->ui, "The player: walks##w3", &r) && r.y > 100 && r.y < H - 120); i++) {   /* down the panel */
        if (!at("Sky ground 0", &x, &y) && !at("w3 light turn", &x, &y)) { x = W - 120; }
        hover(W - 120, H / 2);
        st_ui_scroll(app->ui, 120);
        frames(2);
    }
    CHECK(click("The player: walks##w3") && app->proj.map[0].w3->drive, "The player: drives");
    frames(2);
    CHECK(st_ui_find(app->ui, "w3 accel", NULL) && !st_ui_find(app->ui, "w3 jump", NULL), "with how fast it picks up, not how high it jumps");
    app->w3_panel = 3;   /* Map */
    frames(3);
    CHECK(click_seen("New script for this map") && app->view == ST_VIEW_SCRIPT && app->proj.map[0].script[0] && strstr(app->proj.script[app->sel_script].code, "on_hud"),
          "New script for this map: made, chosen and opened");
    char err[300];
    int line = 0;
    CHECK(st_lua_check(app->proj.script[app->sel_script].code, strlen(app->proj.script[app->sel_script].code), "x", err, sizeof err, &line), "it is good Lua: %s", err);
    CHECK(click("Undo") && !app->proj.map[0].script[0], "Undo");
    st_app_destroy(app);
    app = NULL;
}

/* ------------------------------------------------------------------ moving backgrounds, animated tiles, 47-tile sets, sprite particles, title transitions */
/* what a map shows at (cx, cy) `secs` after it began, as palette slots: no objects */
static void map_picture(const st_project *p, const st_map *m, int cx, int cy, double secs, double game_secs, uint8_t *pix) {
    const st_tileset *t = &p->ts[m->tileset];
    memset(pix, m->bg, 240 * 240);
    st_backs_draw(p, m, false, cx, cy, secs, pix, 240, 240, 0, 0);
    for (int l = 0; l < ST_LAYERS; l++)
        for (int y = 0; y < 240; y++)
            for (int x = 0; x < 240; x++) {
                int mx = x + cx, my = y + cy;
                if (mx < 0 || my < 0 || mx >= m->w * t->size || my >= m->h * t->size) continue;
                int c = m->cells[l][(my / t->size) * m->w + mx / t->size];
                if (!c) continue;
                uint8_t v = t->px[((size_t)st_tileset_shown(t, c - 1, game_secs) * (size_t)t->size + (size_t)(my % t->size)) * (size_t)t->size + (size_t)(mx % t->size)];
                if (v < 5) pix[y * 240 + x] = v;
            }
    st_backs_draw(p, m, true, cx, cy, secs, pix, 240, 240, 0, 0);
}
/* pixels that differ between the game's screen and a picture, leaving out a box round (ox, oy) */
static int differ_but(const st_play *pl, const uint8_t *pix, const uint32_t *pal, int ox, int oy, int r) {
    int n = 0;
    for (int y = 0; y < 240; y++)
        for (int x = 0; x < 240; x++) {
            if (abs(x - ox) <= r && abs(y - oy) <= r) continue;
            n += (pl->argb[y * ST_PLAY_W + x] & 0xFFFFFF) != (pal[pix[y * 240 + x]] & 0xFFFFFF);
        }
    return n;
}

static void moving_project(st_project *p) {
    st_project_init(p, "Moving");
    int ts = st_project_add_tileset(p, "ground", 16);
    st_tileset *t = &p->ts[ts];
    memset(st_tile(t, 0), 2, 256);
    int water = st_tileset_add_tile(t, -1);
    memset(st_tile(t, water), 1, 256);
    int f2 = st_tileset_add_frame(t, water);
    memset(st_tile(t, f2), 3, 256);
    for (int y = 0; y < 8; y++) memset(st_tile(t, f2) + y * 16, ST_CLEAR, 16);
    int m = st_project_add_map(p, "Wide", 40, 20, ts);
    st_map *mp = &p->map[m];
    mp->show_name = false;
    for (int x = 0; x < 40; x++) { mp->cells[1][18 * 40 + x] = (uint16_t)(water + 1); mp->cells[1][19 * 40 + x] = 1; }
    int o = st_project_add_objtype(p, "hero", ST_BEH_TOPDOWN);
    p->obj[o].behaviour = ST_BEH_TOPDOWN;
    p->obj[o].sprite = -1;
    st_map_add_instance(mp, o, 320, 250);
}

static void test_moving_art(void) {
    /* 47 auto-tiles: each neighbourhood its own piece, corners included */
    bool ok = true;
    int seen_n = 0;
    for (int i = 0; i < 47; i++) ok = ok && st_auto47_index(st_auto47_mask(i)) == i;
    for (int m = 0; m < 256; m++) if (st_auto47_index(m) > seen_n) seen_n = st_auto47_index(m);
    CHECK(ok && seen_n == 46, "47 neighbourhoods, numbered both ways");
    st_project p, q;
    char dir[700], err[300];
    st_project_init(&p, "Corners");
    int ts = st_project_add_tileset(&p, "g", 16);
    st_tileset *t = &p.ts[ts];
    memset(st_tile(t, 0), 2, 256);
    t->solid[0] = 1;
    int first = st_tileset_make_auto47(t, 0);
    CHECK(first == 1 && t->ntiles == 48 && t->auto_n[0] == 47 && st_tileset_auto_middle(t, 0) == 47, "47 tiles made");
    CHECK(st_tile(t, 47)[0] == 2 && st_tile(t, 47)[255] == 2 && t->solid[47], "the middle is the tile itself, solid like it");
    int m = st_project_add_map(&p, "m", 8, 8, ts);
    st_map *mp = &p.map[m];
    for (int y = 2; y <= 4; y++) for (int x = 2; x <= 4; x++) st_map_paint(mp, t, 1, x, y, 48);
    CHECK(st_map_get(mp, 1, 3, 3) == 48, "a 3×3 block: its middle has every neighbour");
    CHECK(st_map_get(mp, 1, 2, 2) == first + st_auto47_index(2 | 4 | 32) + 1, "its top left corner: right, below and between them");
    st_map_paint(mp, t, 1, 4, 4, 0);
    CHECK(st_map_get(mp, 1, 3, 3) == first + st_auto47_index(255 & ~32) + 1, "a corner rubbed out: the middle gets an inner corner");
    const uint8_t *in = st_tile(t, st_map_get(mp, 1, 3, 3) - 1);
    CHECK(in[255] == 0 && in[0] == 2 && in[15] == 2, "drawn at that corner only");
    st_map_fill(mp, t, 0, 0, 0, 48);
    CHECK(st_map_get(mp, 0, 0, 0) == first + st_auto47_index(2 | 4 | 32) + 1 && st_map_get(mp, 0, 4, 4) == 48, "fill shapes them");
    /* animating the set: 47 more tiles, drawn by turns */
    int f2 = st_tileset_add_frame(t, 10);
    CHECK(f2 == 48 && t->ntiles == 95 && t->nanims == 1 && t->anim[0].width == 47 && t->anim[0].frame[0] == 1, "a frame of the whole set");
    CHECK(st_tileset_shown(t, 10, 0) == 10 && st_tileset_shown(t, 10, 1.01 / 6) == 57 && st_tileset_shown(t, 10, 2.01 / 6) == 10 && st_tileset_shown(t, 0, 5) == 0,
          "each tile shows its own second frame in turn");
    snprintf(dir, sizeof dir, "%s/corners.kbproj", tmp);
    memset(&q, 0, sizeof q);
    CHECK(st_project_save(&p, dir, err, sizeof err) && st_project_load(&q, dir, err, sizeof err) && st_project_equal(&p, &q), "saved and read back the same: %s", err);
    st_project_free(&q);
    st_tileset_delete_frame(&p, 0, 0, 1);
    CHECK(t->ntiles == 48 && t->nanims == 0 && t->nautos == 1, "deleting its only other frame ends the animation (%d tiles, %d)", t->ntiles, t->nanims);
    st_tileset_add_frame(t, 47);
    st_project_delete_tile(&p, 0, 0);
    CHECK(t->nanims == 1 && t->anim[0].frame[0] == 0 && t->anim[0].frame[1] == 47 && t->autos[0] == 0, "a tile gone before them: all move down");
    st_project_free(&p);

    /* the background's place: rounding is the same left and right of 0, and copies start at or left of the screen */
    st_back b = { .move_x = 50, .rep_x = true };
    int x, y;
    st_back_place(&b, 100, 50, 61, 0, 0, &x, &y);
    CHECK(x == -30 && y == 0, "half the camera's 61: %d", x);
    b.drift_x = 10;
    st_back_place(&b, 100, 50, 0, 0, 3.05, &x, &y);
    CHECK(x == 30 - 100, "drifted 30 to the right: the copy to its left starts it (%d)", x);

    /* the ready-made ones, all of them, and the game's screen the same as the Studio's picture of it, pixel for pixel */
    moving_project(&p);
    const uint32_t *pal = p.pal[0].c;
    for (int k = 0; k < ST_BACKP_COUNT; k++) {
        mp = &p.map[0];
        while (mp->nback) st_map_delete_back(mp, 0);
        while (p.nspr) st_project_delete_sprite(&p, p.nspr - 1);
        CHECK(st_project_back_preset(&p, 0, k) && mp->nback == 2 && p.nspr == 2, "%s: two pictures", st_back_preset_names[k]);
        if (k == ST_BACKP_FOREST) { mp->back[1].front = true; mp->back[0].drift_x = 13; }
        char nm[40];
        snprintf(nm, sizeof nm, "back%d", k);
        st_play *pl = demo_play(&p, nm);
        if (!pl) continue;
        int px = 0, py = 0, best = 99999;
        static uint8_t pix[240 * 240];
        steps(pl, 50, KB_BTN_MASK(KB_BTN_RIGHT));
        CHECK(obj_at(pl, "hero", &px, &py) && px > 340, "the hero walked (%d)", px);
        int cx = px - 120, cy = py - 120;
        cx = cx < 0 ? 0 : cx > 400 ? 400 : cx;
        cy = cy < 0 ? 0 : cy > 80 ? 80 : cy;
        for (int d = -3; d <= 1; d++) {   /* (the picture is of one of these frames) */
            map_picture(&p, mp, cx, cy, (50 + d) / 60.0, (50 + d) / 60.0, pix);
            int n = differ_but(pl, pix, pal, px - cx, py - cy, 12);
            if (n < best) best = n;
        }
        CHECK(best == 0, "%s: the game shows what the Studio draws (%d pixels differ)", st_back_preset_names[k], best);
        char shot[60];
        snprintf(shot, sizeof shot, "back-%s", st_back_preset_names[k]);
        seen(pl, shot);
        st_play_close(pl);
    }
    /* deleting a sprite takes its backgrounds along; files keep them */
    snprintf(dir, sizeof dir, "%s/moving.kbproj", tmp);
    p.map[0].back[0].y = -7; p.map[0].back[0].drift_y = 3; p.map[0].back[1].rep_y = true;
    memset(&q, 0, sizeof q);
    CHECK(st_project_save(&p, dir, err, sizeof err) && st_project_load(&q, dir, err, sizeof err) && st_project_equal(&p, &q), "backgrounds and animated tiles read back the same: %s", err);
    st_project_free(&q);
    st_project_delete_sprite(&p, 0);
    CHECK(p.map[0].nback == 1 && p.map[0].back[0].sprite == 0, "a sprite deleted: its background goes, the other follows its sprite");
    st_map_delete_back(&p.map[0], 0);
    /* water: the tile's two frames by turns, and what is solid stays so */
    st_play *pl = demo_play(&p, "water");
    if (pl) {
        steps(pl, 4, 0);
        CHECK(count_rgb_in(pl, pal[1], 0, 210, 240, 224) > 3000 && count_rgb_in(pl, pal[3], 0, 200, 240, 224) == 0, "water, first frame");
        steps(pl, 10, 0);
        CHECK(count_rgb_in(pl, pal[3], 0, 216, 240, 224) > 1500, "water, second frame");
        st_play_close(pl);
    }
    /* particles drawn as a sprite */
    int heart = st_project_add_sprite(&p, "heart", 8, 8);
    memset(p.spr[heart].px, 4, 64);
    int fx = st_project_add_pfx(&p, "hearts", ST_PFXP_SPARKLE);
    p.pfx[fx].sprite = heart;
    st_pfx_preset(&p.pfx[fx], ST_PFXP_CONFETTI);
    CHECK(p.pfx[fx].sprite == heart, "a preset keeps the picture");
    p.pfx[fx].colors[0] = p.pfx[fx].colors[1] = p.pfx[fx].colors[2] = p.pfx[fx].colors[3] = 1;
    int e = st_project_add_event(&p, ST_OWN_MAP, 0, ST_TRIG_TIMER);
    p.ev[e].param = 5;
    int k = add_act(&p, e, ST_ACT_PARTICLES);
    snprintf(p.ev[e].act[k].ref, ST_NAME_MAX, "hearts");
    p.ev[e].act[k].a = 0;
    p.map[0].bg = 0;
    /* and transitions into the title and end screens */
    p.title.on = p.ending.on = true;
    p.title.bg = 2; p.ending.bg = 3;
    p.title.trans = ST_TRANS_WIPE; p.title.trans_colour = 4; p.title.trans_time = 5;
    p.ending.trans = ST_TRANS_WIPE; p.ending.trans_colour = 4; p.ending.trans_time = 5;
    e = st_project_add_event(&p, ST_OWN_MAP, 0, ST_TRIG_BUTTON);
    p.ev[e].param = 7;
    add_act(&p, e, ST_ACT_WIN);
    memset(&q, 0, sizeof q);
    CHECK(st_project_save(&p, dir, err, sizeof err) && st_project_load(&q, dir, err, sizeof err) && st_project_equal(&p, &q), "a picture for particles and the screens' transitions read back the same: %s", err);
    st_project_free(&q);
    pl = demo_play(&p, "hearts");
    if (pl) {
        steps(pl, 2, 0);
        CHECK(count_rgb(pl, pal[4]) > 40000, "the title opens from a cover (%d)", count_rgb(pl, pal[4]));
        steps(pl, 40, 0);
        CHECK(count_rgb(pl, pal[2]) > 40000, "then it is there");
        steps(pl, 1, KB_BTN_MASK(KB_BTN_A));
        steps(pl, 50, 0);
        int n = count_rgb(pl, pal[4]);
        CHECK(n > 64 * 4, "hearts fly, each an 8×8 picture (%d pixels)", n);
        steps(pl, 1, KB_BTN_MASK(KB_BTN_SELECT));
        steps(pl, 28, 0);
        CHECK(count_rgb(pl, pal[4]) > 45000, "winning: the screen is covered first (%d)", count_rgb(pl, pal[4]));
        steps(pl, 34, 0);
        CHECK(count_rgb(pl, pal[3]) > 40000, "then the end screen");
        steps(pl, 1, KB_BTN_MASK(KB_BTN_A));
        steps(pl, 70, 0);
        CHECK(count_rgb(pl, pal[2]) > 40000, "A: back to the title, the same way");
        CHECK(!log_has(pl, "error") && !log_has(pl, "stopped"), "no errors");
        st_play_close(pl);
    }
    st_project_free(&p);
}

static int see_x = W - 100;   /* where the mouse is for scrolling: the column to scroll */
static bool see(const char *label) {   /* scrolls the right-hand column until it is in the middle of the window */
    st_rect r;
    for (int i = 0; i < 80; i++) {
        if (st_ui_find(app->ui, label, &r) && r.y > 90 && r.y + r.h < H - 60) return true;
        hover(see_x, H / 2);
        st_ui_scroll(app->ui, st_ui_find(app->ui, label, &r) && r.y <= 90 ? -60 : 60);
        frames(2);
    }
    return false;
}
/* ------------------------------------------------------------------ moving platforms, shots, checkpoints, areas, Otherwise, new triggers, best scores */
static int new_event(st_project *p, int kind, int owner, int trig, int param) {
    int e = st_project_add_event(p, kind, owner, trig);
    if (e >= 0) p->ev[e].param = param;
    return e;
}
static void set_var_act(st_project *p, int e, const char *var, int v, bool add) {
    int k = add_act(p, e, add ? ST_ACT_ADD_VAR : ST_ACT_SET_VAR);
    snprintf(p->ev[e].act[k].ref, ST_NAME_MAX, "%s", var);
    p->ev[e].act[k].a = v;
}
static int var_now(st_play *pl, const char *name) { char v[100]; return atoi(watch_value(pl, name, v, sizeof v)); }

static void arcade_project(st_project *p) {   /* a long flat map; objects are 8×8 boxes, the plank 32×8 */
    st_project_init(p, "Arcade");
    int ts = st_project_add_tileset(p, "ground", 16);
    st_tileset *t = &p->ts[ts];
    memset(st_tile(t, 0), 2, 256);
    t->solid[0] = 1;
    int crate = st_tileset_add_tile(t, 0);
    t->flags[crate] = 1u << 6;   /* breakable */
    int m = st_project_add_map(p, "Long", 40, 15, ts);
    for (int x = 0; x < 40; x++) p->map[m].cells[1][14 * 40 + x] = 1;
    int plank = st_project_add_sprite(p, "plank", 32, 8);
    p->spr[plank].ox = p->spr[plank].oy = 0;
    p->spr[plank].hx = p->spr[plank].hy = 0;
    p->spr[plank].hw = 32; p->spr[plank].hh = 8;
    static const struct { const char *name; int beh; } types[] = { { "hero", ST_BEH_PLATFORMER }, { "lift", ST_BEH_LIFT }, { "star", ST_BEH_SHOT },
        { "bat", ST_BEH_PATROL }, { "ball", ST_BEH_SHOT }, { "gun", ST_BEH_NONE }, { "flag", ST_BEH_CHECKPOINT } };
    for (int i = 0; i < 7; i++) { int o = st_project_add_objtype(p, types[i].name, types[i].beh); p->obj[o].sprite = i == 1 ? plank : -1; }
    static const char *const vars[] = { "gone", "last", "place", "true", "yes", "no" };
    for (int i = 0; i < 6; i++) p->var[st_project_add_var(p, vars[i], 0)].show = false;
}

static void test_new_behaviours(void) {
    CHECK(st_builtin_flags[6] && !strcmp(st_builtin_flags[6], "breakable"), "breakable is flag 6 (%s)", st_builtin_flags[6]);
    st_project p, q;
    char dir[700], err[300];
    int x, y;
    /* a platform there and back: carries whoever stands on it; walls stop them, not it */
    arcade_project(&p);
    st_map *m = &p.map[0];
    st_map_add_instance(m, 1, 96, 180);
    st_map_add_instance(m, 0, 112, 179);
    st_play *pl = demo_play(&p, "lift");
    if (pl) {
        steps(pl, 61, 0);
        CHECK(obj_at(pl, "hero", &x, &y) && abs(x - 142) <= 1 && y == 179, "carried 30 pixels in a second, standing still on it (%d, %d)", x, y);
        CHECK(obj_at(pl, "lift", &x, &y) && abs(x - 126) <= 1 && y == 180, "by the platform (%d, %d)", x, y);
        steps(pl, 190, 0);
        CHECK(obj_at(pl, "lift", &x, &y) && x <= 99 && obj_at(pl, "hero", &x, &y) && x <= 115 && y == 179, "and back again (%d)", x);
        steps(pl, 1, KB_BTN_MASK(KB_BTN_A));
        steps(pl, 12, KB_BTN_MASK(KB_BTN_A));
        CHECK(obj_at(pl, "hero", &x, &y) && y < 160, "A jumps from it (%d)", y);
        steps(pl, 60, 0);
        CHECK(obj_at(pl, "hero", &x, &y) && y == 179, "and lands on it again (%d)", y);
        st_play_close(pl);
    }
    p.obj[1].way = ST_WAY_UPDOWN;
    pl = demo_play(&p, "lift2");
    if (pl) {
        steps(pl, 61, 0);
        CHECK(obj_at(pl, "hero", &x, &y) && abs(y - 149) <= 1 && x == 112, "up: 30 pixels (%d, %d)", x, y);
        steps(pl, 128, 0);
        int ly = 0, lx = 0;
        CHECK(obj_at(pl, "hero", &x, &y) && obj_at(pl, "lift", &lx, &ly) && y + 1 == ly, "down with it, feet on its top (%d, %d)", y, ly);
        st_play_close(pl);
    }
    p.obj[1].way = ST_WAY_CIRCLE;
    pl = demo_play(&p, "lift3");
    if (pl) {
        double worst = 0;
        for (int i = 0; i < 40; i++) {
            steps(pl, 10, 0);
            if (obj_at(pl, "lift", &x, &y)) { double d = fabs(hypot(x - 96, y - 180) - 32); if (d > worst) worst = d; }
        }
        CHECK(worst < 1.6, "round in a circle, 32 from its middle (%.1f off at worst)", worst);
        st_play_close(pl);
    }
    snprintf(dir, sizeof dir, "%s/arcade.kbproj", tmp);
    p.obj[3].health = 4;
    memset(&q, 0, sizeof q);
    CHECK(st_project_save(&p, dir, err, sizeof err) && st_project_load(&q, dir, err, sizeof err) && st_project_equal(&p, &q) && q.obj[1].way == 2 && q.obj[3].health == 4,
          "ways and hits read back the same: %s", err);
    st_project_free(&q);
    st_project_free(&p);

    /* shots: two at most at once, an enemy that takes two hits, what happens when it is gone, the last one gone */
    arcade_project(&p);
    m = &p.map[0];
    st_map_add_instance(m, 0, 40, 223);
    st_map_add_instance(m, 3, 150, 223);
    p.obj[3].speed = 0;
    p.obj[3].health = 2;
    int e = new_event(&p, ST_OWN_OBJECT, 0, ST_TRIG_BUTTON, 1);
    int k = add_act(&p, e, ST_ACT_SHOOT);
    CHECK(p.ev[e].act[k].b == 3, "three at once, to begin with");
    snprintf(p.ev[e].act[k].ref, ST_NAME_MAX, "star");
    p.ev[e].act[k].b = 2;
    e = new_event(&p, ST_OWN_OBJECT, 3, ST_TRIG_REMOVED, 0);
    set_var_act(&p, e, "gone", 1, true);
    k = add_act(&p, e, ST_ACT_WAIT);
    p.ev[e].act[k].a = 2;
    set_var_act(&p, e, "gone", 1, true);
    e = new_event(&p, ST_OWN_MAP, 0, ST_TRIG_NONE_LEFT, 3);
    set_var_act(&p, e, "last", 1, true);
    char *lua = st_events_lua(&p, -1, 0);
    CHECK(lua && strstr(lua, "game.shoot(\"star\", self, \"facing\", 2)") && strstr(lua, "when = \"removed\"") && strstr(lua, "when = \"none_left\", object = \"bat\""), "as Lua");
    free(lua);
    pl = demo_play(&p, "shots");
    if (pl) {
        steps(pl, 5, 0);
        for (int i = 0; i < 3; i++) { steps(pl, 1, KB_BTN_MASK(KB_BTN_B)); steps(pl, 3, 0); }
        CHECK(count_objects(pl, "star") == 2, "B three times: two in the air (%d)", count_objects(pl, "star"));
        CHECK(obj_at(pl, "star", &x, &y) && x > 60 && abs(y - 223) <= 1, "to the right, level (%d, %d)", x, y);
        steps(pl, 60, 0);
        CHECK(count_objects(pl, "star") == 0 && count_objects(pl, "bat") == 0, "both hit it: gone");
        CHECK(var_now(pl, "gone") == 2 && var_now(pl, "last") == 1, "When it is gone (and its Wait) and When the last one is gone, once each (%d, %d)", var_now(pl, "gone"), var_now(pl, "last"));
        CHECK(!log_has(pl, "error"), "no errors");
        st_play_close(pl);
    }
    /* one hit is not enough; a wall stops a shot, a breakable tile breaks */
    m->cells[1][13 * 40 + 6] = 2;
    pl = demo_play(&p, "shots2");
    if (pl) {
        steps(pl, 5, 0);
        steps(pl, 1, KB_BTN_MASK(KB_BTN_B));
        steps(pl, 40, 0);
        char ans[200] = "";
        CHECK(count_objects(pl, "star") == 0 && count_objects(pl, "bat") == 1, "the crate stopped it");
        (void)ans;
        CHECK(count_rgb_in(pl, p.pal[0].c[2], 96, 208, 112, 224) == 0, "and broke");
        steps(pl, 1, KB_BTN_MASK(KB_BTN_B));
        steps(pl, 60, 0);
        CHECK(count_objects(pl, "bat") == 1, "one hit of two: it is still there");
        st_play_close(pl);
    }
    /* renaming an object: what shoots and makes it follows; two of one name are refused */
    CHECK(st_project_rename_object(&p, 2, "comet") && !strcmp(p.ev[0].act[0].ref, "comet") && !st_project_rename_object(&p, 2, "bat"), "renamed with its actions");
    st_project_delete_objtype(&p, 2);
    CHECK(p.ev[2].trigger == ST_TRIG_NONE_LEFT && p.ev[2].param == 2, "an object before it deleted: the event still means the bats (%d)", p.ev[2].param);
    st_project_free(&p);

    /* a gun that aims at the player; a flag to start again from; areas; Otherwise; the moment something is true */
    arcade_project(&p);
    m = &p.map[0];
    st_map_add_instance(m, 0, 40, 223);
    st_map_add_instance(m, 6, 100, 223);
    st_map_add_instance(m, 5, 300, 180);
    p.obj[4].way = ST_HITS_PLAYER;
    e = new_event(&p, ST_OWN_OBJECT, 5, ST_TRIG_BUTTON, 7);   /* (SELECT, so the test says when) */
    k = add_act(&p, e, ST_ACT_SHOOT);
    snprintf(p.ev[e].act[k].ref, ST_NAME_MAX, "ball");
    p.ev[e].act[k].a = ST_AIM_PLAYER;
    int a1 = st_map_add_area(m, 9, 0, 2, 15), a2 = st_map_add_area(m, 38, 10, 20, 20);
    CHECK(a1 == 0 && a2 == 1 && m->area[1].w == 2 && m->area[1].h == 5 && st_map_area_at(m, 9, 3) == 0 && st_map_area_at(m, 8, 3) == -1, "areas, kept inside the map");
    CHECK(st_map_add_area(m, 50, 0, 2, 2) == -1, "none outside it");
    e = new_event(&p, ST_OWN_MAP, 0, ST_TRIG_REACH, 0);
    set_var_act(&p, e, "place", 1, true);
    e = new_event(&p, ST_OWN_MAP, 0, ST_TRIG_BECOMES, 0);
    snprintf(p.ev[e].cond_var, ST_NAME_MAX, "place");
    p.ev[e].cond_op = ST_OP_GE; p.ev[e].cond_val = 1;
    set_var_act(&p, e, "true", 1, true);
    e = new_event(&p, ST_OWN_GAME, 0, ST_TRIG_BUTTON, 2);
    snprintf(p.ev[e].cond_var, ST_NAME_MAX, "place");
    p.ev[e].cond_op = ST_OP_GE; p.ev[e].cond_val = 1;
    set_var_act(&p, e, "yes", 1, true);
    add_act(&p, e, ST_ACT_ELSE);
    set_var_act(&p, e, "no", 1, true);
    lua = st_events_lua(&p, ST_OWN_GAME, 0);
    CHECK(lua && strstr(lua, "  if game.var(\"place\") >= 1 then\n") && strstr(lua, "\n  else\n") && !strstr(lua, "return end"), "Otherwise is Lua's else: %s", lua);
    free(lua);
    memset(&q, 0, sizeof q);
    CHECK(st_project_save(&p, dir, err, sizeof err) && st_project_load(&q, dir, err, sizeof err) && st_project_equal(&p, &q), "areas and events read back the same: %s", err);
    st_project_free(&q);
    pl = demo_play(&p, "places");
    if (pl) {
        steps(pl, 5, 0);
        steps(pl, 1, KB_BTN_MASK(KB_BTN_UP));
        steps(pl, 2, 0);
        CHECK(var_now(pl, "no") == 1 && var_now(pl, "yes") == 0, "Otherwise: it is not so yet");
        steps(pl, 90, KB_BTN_MASK(KB_BTN_RIGHT));
        CHECK(log_has(pl, "checkpoint 100 223"), "past the flag");
        CHECK(var_now(pl, "place") == 1 && var_now(pl, "true") == 1, "got to the area once; the moment it was true, once (%d, %d)", var_now(pl, "place"), var_now(pl, "true"));
        steps(pl, 1, KB_BTN_MASK(KB_BTN_UP));
        steps(pl, 2, 0);
        CHECK(var_now(pl, "no") == 1 && var_now(pl, "yes") == 1, "now it is so");
        play_state st;
        get_state(pl, &st);
        int before = st.deaths;
        steps(pl, 1, KB_BTN_MASK(KB_BTN_SELECT));
        steps(pl, 2, 0);
        CHECK(count_objects(pl, "ball") == 1, "the gun shoots");
        steps(pl, 90, 0);
        get_state(pl, &st);
        CHECK(st.deaths == before + 1 && obj_at(pl, "hero", &x, &y) && x == 100 && y == 223, "aimed at the player: hurt, and starts again at the flag (%d deaths, %d, %d)", st.deaths, x, y);
        CHECK(!log_has(pl, "error"), "no errors");
        st_play_close(pl);
    }
    st_project_delete_area(&p, 0, 0);
    CHECK(p.map[0].narea == 1 && p.ev[1].param == -1, "an area deleted: its event has none");
    CHECK(st_project_rename_map(&p, 0, "Longer") && !strcmp(p.map[0].name, "Longer"), "a map renamed");
    st_project_free(&p);

    /* a raft for a player seen from above: over the water that hurts */
    arcade_project(&p);
    m = &p.map[0];
    st_objtype_defaults(&p.obj[0], ST_BEH_TOPDOWN);
    p.ts[0].solid[0] = 0;
    p.ts[0].flags[0] = 1u << 3;   /* hazard, all over */
    for (int i = 0; i < 40 * 15; i++) m->cells[1][i] = 1;
    p.spr[0].h = 8;
    st_map_add_instance(m, 1, 96, 100);
    st_map_add_instance(m, 0, 112, 107);
    pl = demo_play(&p, "raft");
    if (pl) {
        steps(pl, 60, 0);
        play_state st;
        get_state(pl, &st);
        CHECK(!strcmp(st_builtin_flags[3], "hazard") && st.deaths == 0 && obj_at(pl, "hero", &x, &y) && x > 138, "a raft carries the player over (%d deaths, %d)", st.deaths, x);
        steps(pl, 30, KB_BTN_MASK(KB_BTN_DOWN));
        get_state(pl, &st);
        CHECK(st.deaths == 1, "stepping off it hurts (%d)", st.deaths);
        st_play_close(pl);
    }
    st_project_free(&p);
}

static void test_best_scores(void) {
    st_project p;
    char cart[800], saves[800], err[300], notes[300];
    arcade_project(&p);
    st_map_add_instance(&p.map[0], 0, 40, 223);
    p.title.on = p.ending.on = true;
    p.ending.scores = true;
    int e = new_event(&p, ST_OWN_GAME, 0, ST_TRIG_BUTTON, 7);
    int k = add_act(&p, e, ST_ACT_SCORE);
    p.ev[e].act[k].a = 120;
    add_act(&p, e, ST_ACT_WIN);
    snprintf(cart, sizeof cart, "%s/best_cart", tmp);
    snprintf(saves, sizeof saves, "%s/best_saves", tmp);
    mkdir(saves, 0755);
    CHECK(st_project_export(&p, NULL, cart, true, notes, sizeof notes, err, sizeof err), "exported: %s", err);
    for (int run = 0; run < 2; run++) {
        st_play *pl = st_play_open(cart, saves, err, sizeof err);
        CHECK(pl != NULL, "starts: %s", err);
        if (!pl) break;
        steps(pl, 20, 0);
        tap(pl, KB_BTN_A);          /* the game */
        tap(pl, KB_BTN_SELECT);     /* 120, and won */
        steps(pl, 20, 0);
        tap(pl, KB_BTN_A);          /* the table: letters */
        steps(pl, 10, 0);
        if (run == 0) seen(pl, "best");
        tap(pl, KB_BTN_DOWN);       /* A -> B */
        tap(pl, KB_BTN_A);
        tap(pl, KB_BTN_A);
        tap(pl, KB_BTN_A);
        CHECK(log_has(pl, run == 0 ? "best score 1: BAA 120" : "best score 2: CAA 120"), "run %d: its letters, kept (%s)", run + 1, pl->nlog ? pl->log[pl->nlog - 1] : "");
        steps(pl, 20, 0);
        if (run == 1) seen(pl, "best2");
        tap(pl, KB_BTN_A);
        steps(pl, 5, 0);
        CHECK(!log_has(pl, "error") && !st_play_failed(pl), "and back to the title");
        st_play_close(pl);
    }
    st_project_free(&p);
}

/* Find (Cmd+K): anything in the project by a part of its name, and words inside scripts, dialogue and events */
static void test_ui_find(void) {
    char projects[700];
    snprintf(projects, sizeof projects, "%s/projectsfind", tmp);
    app = st_app_create(fonts, 1.0f, projects);
    if (!app) return;
    clock_s = 1400;
    frame();
    st_app_shortcut(app, 'k', false);
    CHECK(!app->find_open, "no project, nothing to find");
    CHECK(st_app_new_project(app, "Needles"), "project");
    st_project *p = &app->proj;
    st_project_add_sprite(p, "lantern", 16, 16);
    st_project_add_sprite(p, "old lamp", 16, 16);
    int ts = st_project_add_tileset(p, "cave tiles", 16);
    st_project_add_map(p, "Cave", 20, 20, ts);
    st_project_add_map(p, "Lamp room", 20, 20, ts);
    st_map_add_area(&p->map[1], 10, 10, 2, 2);
    snprintf(p->map[1].area[0].name, ST_NAME_MAX, "lamp post");
    st_project_add_objtype(p, "keeper", ST_BEH_NONE);
    st_project_add_var(p, "lamps_lit", 0);
    int e = st_project_add_event(p, ST_OWN_OBJECT, 0, ST_TRIG_TOUCH);
    int k = st_event_add_action(&p->ev[e], ST_ACT_ADD_VAR);
    snprintf(p->ev[e].act[k].ref, ST_NAME_MAX, "lamps_lit");
    st_project_add_script(p, "helper", "local n = 0\n\nfunction lit(a)\n  n = n + 1   -- one more lamp\nend\n");
    frames(2);
    CHECK(click("Find##top") && app->find_open, "Find in the top bar");
    CHECK(st_ui_find(app->ui, "Game settings##find1", NULL), "nothing typed: the pages");
    type("lamp");
    frame();
    studio_shot("find");
    CHECK(st_ui_find(app->ui, "Lamp room##find0", NULL) && st_ui_find(app->ui, "lamps_lit##find1", NULL) && st_ui_find(app->ui, "old lamp##find2", NULL) &&
          st_ui_find(app->ui, "lamp post, on Lamp room##find3", NULL) && st_ui_find(app->ui, "keeper: Add to a variable: lamps_lit##find4", NULL) &&
          st_ui_find(app->ui, "helper, line 4: n = n + 1   -- one more lamp##find5", NULL), "names that start with it, that have it, then events and lines of scripts");
    st_app_key(app, ST_KEY_DOWN);
    st_app_key(app, ST_KEY_DOWN);
    key(MU_KEY_RETURN);
    CHECK(!app->find_open && app->view == ST_VIEW_SPRITE && app->sel_spr == 1, "Down, Down, Enter: the sprite old lamp");
    st_app_shortcut(app, 'k', false);
    frames(2);
    type("one more");
    key(MU_KEY_RETURN);
    frames(2);
    CHECK(app->view == ST_VIEW_SCRIPT && app->code.cursor == (int)(strstr(p->script[0].code, "  n = n + 1") - p->script[0].code), "a line of a script: the cursor is there (%d)", app->code.cursor);
    st_app_shortcut(app, 'k', false);
    frames(2);
    type("keeper: add");
    CHECK(!st_ui_find(app->ui, "keeper##find0", NULL), "no such name");
    clear_field();
    type("lamps_lit");
    frame();
    CHECK(click("keeper: Add to a variable: lamps_lit##find1") && app->view == ST_VIEW_EVENTS && app->ev_kind == ST_OWN_OBJECT && app->ev_owner == 0, "which event uses the variable: opened");
    st_app_shortcut(app, 'k', false);
    frames(2);
    type("post");
    key(MU_KEY_RETURN);
    frames(2);
    CHECK(app->view == ST_VIEW_MAP && app->sel_map == 1 && app->layer == ST_LAYERS + 1 && app->sel_area == 0, "an area, on its map");
    st_app_shortcut(app, 'k', false);
    frame();
    CHECK(app->find_open && st_app_key(app, ST_KEY_ESCAPE) && !app->find_open, "Esc closes");
    st_app_destroy(app);
    app = NULL;
}

/* imported audio as a small Ogg file in a finished game */
static void test_compact_audio(void) {
    int n = ST_SOUND_RATE * 6;
    int16_t *pcm = malloc(sizeof(int16_t) * (size_t)n);
    for (int i = 0; i < n; i++) pcm[i] = (int16_t)(12000 * sin(2 * 3.14159265 * 440 * i / ST_SOUND_RATE));
    size_t len = 0, len2 = 0;
    uint8_t *ogg = st_ogg_encode(pcm, n, ST_SOUND_RATE, 40, &len), *again = st_ogg_encode(pcm, n, ST_SOUND_RATE, 40, &len2);
    char err[300] = "";
    kb_sound *s = ogg ? kb_sound_load_ogg_mem(ogg, len, err, sizeof err) : NULL;
    CHECK(s && (int)s->frames == n && s->channels == 1 && s->rate == ST_SOUND_RATE, "an Ogg file as long as the sound, to the frame: %s", err);
    CHECK(ogg && again && len == len2 && !memcmp(ogg, again, len) && len < (size_t)n * 2 / 6, "the same every time, and small (%d of %d bytes)", (int)len, n * 2);
    double diff = 0;
    for (int i = 0; s && i < n; i++) diff += fabs((double)s->data[i] - pcm[i]);
    CHECK(s && diff / n < 700, "it sounds as it did (%.0f away on average)", diff / n);
    CHECK(!st_ogg_encode(pcm, 0, ST_SOUND_RATE, 40, &len2), "nothing: no file");
    kb_sound_free(s);
    free(again);
    free(ogg);
    st_project p, q;
    st_project_init(&p, "Loud");
    char dir[700], cart[800], path[900], notes[300];
    snprintf(dir, sizeof dir, "%s/loud.kbproj", tmp);
    snprintf(path, sizeof path, "%s/sounds/theme.wav", dir);
    mkparent(path);
    uint8_t *wav = st_wav_encode(pcm, n, ST_SOUND_RATE, &len);
    spit_bytes(path, wav, len);
    free(wav);
    free(pcm);
    int a = st_project_add_audio(&p, "theme", "theme", n);
    p.audio[a].compact = true;
    p.audio[a].trim_end = n / 2;
    int m = st_project_add_map(&p, "m", 15, 15, st_project_add_tileset(&p, "t", 16));
    snprintf(p.map[m].music, sizeof p.map[m].music, "theme");
    memset(&q, 0, sizeof q);
    CHECK(st_project_save(&p, dir, err, sizeof err) && st_project_load(&q, dir, err, sizeof err) && st_project_equal(&p, &q), "read back the same: %s", err);
    st_project_free(&q);
    snprintf(cart, sizeof cart, "%s/loud_cart", tmp);
    CHECK(st_project_export(&p, dir, cart, false, notes, sizeof notes, err, sizeof err), "a finished game: %s", err);
    snprintf(path, sizeof path, "%s/sounds/theme.ogg", cart);
    char *got = slurp(path, &len);
    CHECK(got && len > 1000 && len < (size_t)n / 6, "its music is a small Ogg file, only the part used (%d bytes)", (int)len);
    free(got);
    snprintf(path, sizeof path, "%s/sounds/theme.wav", cart);
    CHECK(!exists(path), "and no WAV");
    kb_audio_reset();
    st_play *pl = st_play_open(cart, NULL, err, sizeof err);
    if (pl) {
        heard(pl, 30, 0);
        CHECK(!st_play_failed(pl) && kb_audio_active_voices() > 0, "it plays");
        st_play_close(pl);
    }
    snprintf(cart, sizeof cart, "%s/loud_cart2", tmp);
    snprintf(path, sizeof path, "%s/sounds/theme.wav", cart);
    CHECK(st_project_export(&p, dir, cart, true, notes, sizeof notes, err, sizeof err) && exists(path), "a test run keeps the WAV");
    /* a song that plays notes with it needs it whole */
    int so = st_project_add_song(&p, "tune");
    p.song[so].track[0].inst.source = ST_SRC_SAMPLE;
    snprintf(p.song[so].track[0].inst.sample, ST_NAME_MAX, "theme");
    CHECK(!st_audio_as_ogg(&p, a), "a song's sample stays as it is");
    st_project_free(&p);
}

/* tempo changes in the song editor, and a MIDI file with very many of them */
static void test_ui_tempo(void) {
    char projects[700];
    snprintf(projects, sizeof projects, "%s/projectstempo", tmp);
    app = st_app_create(fonts, 1.0f, projects);
    if (!app) return;
    clock_s = 1250;
    frame();
    CHECK(st_app_new_project(app, "Faster"), "project");
    st_app_tab(app, ST_TAB_SOUND);
    frames(2);
    CHECK(click("+ Song"), "a song");
    frames(2);
    st_song *s = &app->proj.song[0];
    see_x = 440;
    CHECK(see("+ Tempo change at the cursor") && click("+ Tempo change at the cursor") && s->ntempos == 0, "at the start: the song's own tempo is meant");
    app->se.cursor = 4 * 4 * 48;
    frames(2);
    CHECK(see("+ Tempo change at the cursor") && click("+ Tempo change at the cursor") && s->ntempos == 1 && s->tempo[0].tick == 768 && s->tempo[0].bpm == 140, "a change at bar 5: 20 faster (%d changes, cursor %d, %s)", app->proj.song[0].ntempos, app->se.cursor, app->status);
    CHECK(fabs(st_song_seconds(s, st_song_length(s)) - (16 * 0.5 + 16 * 60.0 / 140)) < 1e-9, "its time counts both");
    frames(2);
    CHECK(see("Tempo at 0") && click("Tempo at 0"), "its tempo");
    clear_field();
    type("90");
    key(MU_KEY_RETURN);
    CHECK(s->tempo[0].bpm == 90, "90 a minute (%d)", s->tempo[0].bpm);
    studio_shot("tempo");
    char dir[700], err[300];
    snprintf(dir, sizeof dir, "%s/tempo.kbproj", tmp);
    st_project q;
    memset(&q, 0, sizeof q);
    CHECK(st_project_save(&app->proj, dir, err, sizeof err) && st_project_load(&q, dir, err, sizeof err) && st_project_equal(&app->proj, &q), "read back the same: %s", err);
    st_project_free(&q);
    CHECK(see("Delete##tc0") && click("Delete##tc0") && app->proj.song[0].ntempos == 0 && click("Undo") && app->proj.song[0].ntempos == 1, "Delete, and Undo");
    st_app_destroy(app);
    app = NULL;
    see_x = W - 100;
    /* a slow-down in 200 steps from 200 to 100: kept in at most 32, ending at 100 */
    st_project p;
    st_project_init(&p, "Slow");
    mbuf m = { 0 }, ev = { 0 };
    mput(&m, 'M'); mput(&m, 'T'); mput(&m, 'h'); mput(&m, 'd');
    m32(&m, 6); m16(&m, 1); m16(&m, 2); m16(&m, 48);
    for (int i = 0; i <= 200; i++) {
        uint32_t us = (uint32_t)(60000000.0 / (200 - i * 0.5));
        mvlq(&ev, i ? 4 : 0); mput(&ev, 0xFF); mput(&ev, 0x51); mput(&ev, 3); mput(&ev, us >> 16 & 255); mput(&ev, us >> 8 & 255); mput(&ev, us & 255);
    }
    mtrack(&m, &ev);
    ev.n = 0;
    mvlq(&ev, 0); mput(&ev, 0x90); mput(&ev, 60); mput(&ev, 100);
    mvlq(&ev, 960); mput(&ev, 0x80); mput(&ev, 60); mput(&ev, 0);
    mtrack(&m, &ev);
    char msg[400];
    int si = st_project_song_from_midi(&p, m.b, m.n, "slow", msg, sizeof msg);
    CHECK(si == 0 && p.song[0].bpm == 200 && p.song[0].ntempos > 12 && p.song[0].ntempos <= ST_SONG_TEMPOS && p.song[0].tempo[p.song[0].ntempos - 1].bpm == 100 &&
          strstr(msg, "biggest"), "thinned out: %d changes, ending at 100: %s", si == 0 ? p.song[0].ntempos : -1, msg);
    st_project_free(&p);
}

static void set_number(const char *field, const char *v) {
    CHECK(see(field) && click(field), "field %s", field);
    clear_field();
    type(v);
    key(MU_KEY_RETURN);
}

/* the map editor's Areas layer, and an object's new settings */
static void test_ui_areas(void) {
    char projects[700];
    snprintf(projects, sizeof projects, "%s/projectsarea", tmp);
    app = st_app_create(fonts, 1.0f, projects);
    if (!app) return;
    clock_s = 1300;
    frame();
    CHECK(st_app_new_project(app, "Places"), "project");
    st_app_tab(app, ST_TAB_ART);
    frames(2);
    CHECK(click("+ Tile set"), "tiles");
    st_app_tab(app, ST_TAB_WORLD);
    frames(2);
    CHECK(click("+ Map") && click("Areas##layer") && app->layer == ST_LAYERS + 1, "the Areas layer");
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    CHECK(map_px(2, 3, &x0, &y0) && map_px(5, 6, &x1, &y1), "cells on screen");
    drag(x0, y0, x1, y1);
    st_map *m = &app->proj.map[0];
    CHECK(m->narea == 1 && m->area[0].x == 2 && m->area[0].y == 3 && m->area[0].w == 4 && m->area[0].h == 4 && app->sel_area == 0, "a drag marks one (%d: %d,%d %dx%d)", m->narea, m->area[0].x,
          m->area[0].y, m->area[0].w, m->area[0].h);
    map_px(8, 8, &x0, &y0);
    map_px(9, 8, &x1, &y1);
    drag(x0, y0, x1, y1);
    CHECK(m->narea == 2 && app->sel_area == 1, "another");
    map_px(4, 4, &x0, &y0);
    press_at(x0, y0);
    CHECK(m->narea == 2 && app->sel_area == 0, "a click picks it (%d)", app->sel_area);
    CHECK(click("Area name"), "its name");
    clear_field();
    type("door");
    key(MU_KEY_RETURN);
    CHECK(!strcmp(m->area[0].name, "door"), "door: %s", m->area[0].name);
    studio_shot("areas");
    CHECK(click("+ Event here") && app->view == ST_VIEW_EVENTS && app->proj.nev == 1 && app->proj.ev[0].trigger == ST_TRIG_REACH && app->proj.ev[0].param == 0, "+ Event here");
    frames(2);
    CHECK(click("door##evreach0") && click("area 2##reachi1") && app->proj.ev[0].param == 1, "another area");
    CHECK(click("(always)##evcond0") && click("score##condi0") && click("+ Action##evadd0") && click("Add to the score##addk0") && click("+ Action##evadd0") &&
          click("Otherwise##addk27") && app->proj.ev[0].nact == 2, "Otherwise");
    CHECK(click("+ Action##evadd0") && click("Shoot##addk28") && click("the way it faces##ev0_a2_aim") && click("up##aimi2") && app->proj.ev[0].act[2].a == ST_AIM_UP, "Shoot up");
    CHECK(click("+ Event") && click("When the last one is gone##newtrig9"), "a new trigger");
    studio_shot("events2");
    st_app_show(app, ST_VIEW_MAP);
    frames(2);
    CHECK(click("Erase##map"), "Erase");
    map_px(8, 8, &x0, &y0);
    press_at(x0, y0);
    CHECK(m->narea == 1 && app->proj.ev[0].param == -1, "takes one away, and its event has none");
    CHECK(click("Undo") && app->proj.map[0].narea == 2 && app->proj.ev[0].param == 1, "Undo");
    app->layer = 1;
    st_app_tab(app, ST_TAB_OBJECTS);
    frames(2);
    CHECK(click("+ Object") && click("Moving platform##beh") && app->proj.obj[0].range == 64 && click("up and down##way") && app->proj.obj[0].way == 1, "a moving platform, up and down");
    set_number("travel", "100");
    CHECK(app->proj.obj[0].range == 100, "100 pixels");
    CHECK(click("Shot##beh") && click("the player##way") && app->proj.obj[0].way == ST_HITS_PLAYER && app->proj.obj[0].speed == 160, "a shot that hits the player");
    studio_shot("shot");
    CHECK(click("Enemy: patrol##beh"), "an enemy");
    set_number("health", "3");
    CHECK(app->proj.obj[0].health == 3, "that takes three hits");
    st_app_show(app, ST_VIEW_SCREENS);
    frames(2);
    CHECK(click("End screen##card") && click_seen("Best scores: no") && app->proj.ending.scores, "Best scores: yes");
    st_app_destroy(app);
    app = NULL;
}

static void test_ui_moving_art(void) {
    char projects[700];
    snprintf(projects, sizeof projects, "%s/projectsmove", tmp);
    app = st_app_create(fonts, 1.0f, projects);
    if (!app) return;
    clock_s = 1200;
    frame();
    CHECK(st_app_new_project(app, "Sky"), "project");
    st_app_tab(app, ST_TAB_ART);
    frames(2);
    CHECK(click("+ Tile set") && app->view == ST_VIEW_TILESET, "a tile set");
    st_tileset *t = &app->proj.ts[0];
    memset(st_tile(t, 0), 2, (size_t)t->size * (size_t)t->size);
    int n0 = t->ntiles;
    CHECK(see("Animate this tile") && click("Animate this tile") && t->nanims == 1 && app->sel_tile == n0, "Animate this tile: a second frame, picked");
    CHECK(st_app_animating(app), "the page moves by itself");
    frames(2);
    CHECK(see("+ Frame##tile") && click("+ Frame##tile") && t->anim[0].nframes == 3, "+ Frame");
    set_number("Tile speed", "12");
    CHECK(t->anim[0].fps == 12, "12 frames a second (%d)", t->anim[0].fps);
    CHECK(see("2##tframe") && click("2##tframe") && app->sel_tile == t->anim[0].frame[1], "frame 2 to draw on");
    studio_shot("tileanim");
    CHECK(see("Delete frame##tile") && click("Delete frame##tile") && t->anim[0].nframes == 2, "Delete frame");
    app->sel_tile = 0;
    frames(2);
    CHECK(see("Make 47 auto-tiles (with corners)") && click("Make 47 auto-tiles (with corners)") && t->nautos == 1 && t->auto_n[0] == 47, "47 auto-tiles");
    CHECK(app->sel_tile == st_tileset_auto_middle(t, 0), "the middle one is picked");
    st_app_tab(app, ST_TAB_WORLD);
    frames(2);
    CHECK(click("+ Map") && app->view == ST_VIEW_MAP, "a map");
    CHECK(click("Map settings"), "its settings");
    frames(2);
    CHECK(see("Ready-made##backs") && click("Ready-made##backs") && click("Hills##backp"), "Ready-made: hills");
    st_map *m = &app->proj.map[0];
    CHECK(m->nback == 2 && app->proj.nspr == 2 && app->sel_back == 0, "two pictures, and their sprites (%d)", m->nback);
    CHECK(click("Undo") && m->nback == 0 && app->proj.nspr == 0 && click("Redo") && m->nback == 2, "undo and redo");
    frames(3);
    studio_shot("backs");
    set_number("Back follow x", "35");
    set_number("Back drift x", "-6");
    CHECK(m->back[0].move_x == 35 && m->back[0].drift_x == -6 && st_app_animating(app), "it follows 35%% and drifts (%d, %d)", m->back[0].move_x, m->back[0].drift_x);
    CHECK(see("In front: no") && click("In front: no") && m->back[0].front, "in front");
    CHECK(see("Nearer##back") && click("Nearer##back") && m->back[1].front && app->sel_back == 1, "nearer: the second now");
    CHECK(see("+ From a sprite##backs") && click("+ From a sprite##backs"), "+ From a sprite");
    char item[100];
    snprintf(item, sizeof item, "%s (%d×%d)##backs0", app->proj.spr[0].name, app->proj.spr[0].w, app->proj.spr[0].h);
    CHECK(click(item) && m->nback == 3 && m->back[2].sprite == 0, "any sprite");
    CHECK(see("Delete##back") && click("Delete##back") && m->nback == 2, "Delete");
    CHECK(see("Moving##map") && click("Moving##map") && app->map_still && !st_app_animating(app), "Moving off: the map stands still while you draw");
    /* particles as a sprite; the screens' transitions */
    st_app_tab(app, ST_TAB_ART);
    frames(2);
    CHECK(click("+ Particles") && click("(squares)##pfxspr"), "Drawn as");
    snprintf(item, sizeof item, "%s##pfxspr0", app->proj.spr[0].name);
    CHECK(click(item) && app->proj.pfx[0].sprite == 0 && !st_ui_find(app->ui, "Particle colour 1 0", NULL), "a sprite: no colours to choose");
    frames(10);
    CHECK(app->pfx_ps && app->pfx_ps->sheet, "the preview draws it");
    st_app_show(app, ST_VIEW_SCREENS);
    frames(2);
    CHECK(click_seen("Arriving: None (at once)##titletrans") && click("Wipe##trans3"), "the title's transition");
    CHECK(app->proj.title.trans == 3 && app->proj.title.trans_time == 4, "chosen (%d, %d)", app->proj.title.trans, app->proj.title.trans_time);
    st_app_destroy(app);
    app = NULL;
}

/* KB_ONLY=text: only the tests whose names have it, while working on one part */
#define RUN(f) do { const char *only = getenv("KB_ONLY"); if (!only || strstr(#f, only)) f(); } while (0)

/* what was saved must open again, and a save that fails must leave the old files alone */
static void test_save_safety(void) {
    char dir[700], err[300] = "";
    st_project p, q;
    /* a map of 500×500: its file is over the 1 MB the engine's JSON reader takes */
    snprintf(dir, sizeof dir, "%s/safe big.kbproj", tmp);
    st_project_init(&p, "Big");
    int ts = st_project_add_tileset(&p, "t", 8);
    for (int i = 0; i < 400; i++) st_tileset_add_tile(&p.ts[ts], -1);
    CHECK(st_project_add_map(&p, "field", 500, 500, ts) == 0, "a big map");
    for (int l = 0; l < ST_LAYERS; l++) for (int i = 0; i < 250000; i++) p.map[0].cells[l][i] = (uint16_t)(1 + (i + l) % 400);
    CHECK(st_project_save(&p, dir, err, sizeof err), "saves: %s", err);
    memset(&q, 0, sizeof q);
    bool ok = st_project_load(&q, dir, err, sizeof err);
    CHECK(ok && st_project_equal(&p, &q), "and opens again: %s", err);
    if (ok) st_project_free(&q);
    st_project_free(&p);
    /* the most events: more values than the engine's reader takes */
    snprintf(dir, sizeof dir, "%s/safe events.kbproj", tmp);
    st_project_init(&p, "Rules");
    for (int e = 0; e < ST_MAX_EVENTS; e++) {
        int i = st_project_add_event(&p, ST_OWN_GAME, 0, ST_TRIG_START);
        for (int k = 0; i >= 0 && k < ST_MAX_ACTIONS; k++) st_event_add_action(&p.ev[i], ST_ACT_MESSAGE);
    }
    CHECK(p.nev == ST_MAX_EVENTS && st_project_save(&p, dir, err, sizeof err), "%d events save: %s", p.nev, err);
    memset(&q, 0, sizeof q);
    ok = st_project_load(&q, dir, err, sizeof err);
    CHECK(ok && st_project_equal(&p, &q), "and open again: %s", err);
    if (ok) st_project_free(&q);
    st_project_free(&p);
    /* half a letter at the end of a name (from a cut) is left out, not written into a file nobody can read */
    snprintf(dir, sizeof dir, "%s/safe name.kbproj", tmp);
    st_project_init(&p, "Name");
    st_project_add_sprite(&p, "caf", 8, 8);
    snprintf(p.spr[0].name, sizeof p.spr[0].name, "caf\xC3");
    snprintf(p.developer, sizeof p.developer, "\xE3\x81Robin");
    CHECK(st_project_save(&p, dir, err, sizeof err), "saves: %s", err);
    memset(&q, 0, sizeof q);
    ok = st_project_load(&q, dir, err, sizeof err);
    CHECK(ok && !strcmp(q.spr[0].name, "caf") && !strcmp(q.developer, "Robin"), "and opens: %s", err);
    if (ok) st_project_free(&q);
    /* a project that an older version saved with half a letter opens too */
    char path[800];
    snprintf(path, sizeof path, "%s/project.json", dir);
    size_t len = 0;
    char *text = slurp(path, &len), *at_name = text ? strstr(text, "Robin") : NULL;
    if (at_name) at_name[4] = '\xC3';
    if (text) spit(path, text);
    free(text);
    memset(&q, 0, sizeof q);
    ok = st_project_load(&q, dir, err, sizeof err);
    CHECK(ok && !strcmp(q.developer, "Robi"), "a damaged letter does not lock the project: %s", err);
    if (ok) st_project_free(&q);
    st_project_free(&p);
#ifndef _WIN32
    /* the disk fills up in the middle of a save */
    snprintf(dir, sizeof dir, "%s/safe full.kbproj", tmp);
    st_project_init(&p, "Full");
    ts = st_project_add_tileset(&p, "t", 8);
    st_project_add_sprite(&p, "one", 8, 8);
    st_project_add_map(&p, "field", 20, 20, ts);
    CHECK(st_project_save(&p, dir, err, sizeof err), "a small project: %s", err);
    st_project_copy(&q, &p);
    memset(st_sprite_frame(&p.spr[0], 0), 3, 64);
    snprintf(p.spr[0].name, sizeof p.spr[0].name, "two");
    st_map_resize(&p.map[0], 200, 200);
    struct rlimit was, small;
    getrlimit(RLIMIT_FSIZE, &was);
    small = was;
    small.rlim_cur = 20000;   /* no file may be larger, as if the disk were full */
    void (*old)(int) = signal(SIGXFSZ, SIG_IGN);
    setrlimit(RLIMIT_FSIZE, &small);
    ok = st_project_save(&p, dir, err, sizeof err);
    setrlimit(RLIMIT_FSIZE, &was);
    signal(SIGXFSZ, old);
    CHECK(!ok && err[0], "the save fails and says why: %s", err);
    st_project r;
    memset(&r, 0, sizeof r);
    ok = st_project_load(&r, dir, err, sizeof err);
    CHECK(ok && st_project_equal(&r, &q), "the project on the disk is still the old one, whole: %s", err);
    if (ok) st_project_free(&r);
    snprintf(path, sizeof path, "%s/sprites/two.png.tmp", dir);
    CHECK(!exists(path), "and no half files are left");
    CHECK(st_project_save(&p, dir, err, sizeof err), "with room again it saves: %s", err);
    memset(&r, 0, sizeof r);
    ok = st_project_load(&r, dir, err, sizeof err);
    CHECK(ok && st_project_equal(&r, &p), "and is the new one");
    if (ok) st_project_free(&r);
    st_project_free(&p);
    st_project_free(&q);
#endif
}

/* small windows, pasting and dropping files, closing without saving, and names while they are typed */
/* a number typed into a box belongs to what the box was for, whatever is clicked to leave it */
/* what new users ran into: boxes without a selection, menus off the window, tabs that led to Art, renamed scripts */
static void test_ui_new_users(void) {
    char projects[700];
    snprintf(projects, sizeof projects, "%s/projectsnew", tmp);
    app = st_app_create(fonts, 1.0f, projects);
    if (!app) return;
    app->clip_set = clip_store;
    app->clip_get = clip_load;
    clock_s = 1900;
    st_rect r;
    int x, y;

    /* the first box anybody sees: a click selects "My Game", and typing replaces it */
    frames(2);
    CHECK(click("Name"), "the new game's name");
    type("Moon \xC3\xA9");
    CHECK(!strcmp(app->new_name, "Moon \xC3\xA9"), "typing after a click replaces the name: %s", app->new_name);
    st_app_box_key(app, ST_KEY_LEFT, false, false); frame();
    type("X");
    st_app_box_key(app, ST_KEY_BACKSPACE, false, false); st_app_box_key(app, ST_KEY_DELETE, false, false); type("a");
    CHECK(!strcmp(app->new_name, "Moon a"), "arrows, Backspace and Delete, by whole characters: %s", app->new_name);
    st_app_box_key(app, ST_KEY_LEFT | ST_KEY_SHIFT, true, false); frame();
    st_app_shortcut(app, 'x', false); frame();
    CHECK(!strcmp(app->new_name, "Moon "), "cut a word: \"%s\"", app->new_name);
    st_app_box_key(app, ST_KEY_HOME, false, false); st_app_shortcut(app, 'v', false); frames(3);
    CHECK(!strcmp(app->new_name, "aMoon "), "and paste it in front: \"%s\"", app->new_name);
    st_app_shortcut(app, 'a', false); st_app_shortcut(app, 'c', false); frame();
    type("Moon walk");
    char *had = clip_load();
    CHECK(!strcmp(app->new_name, "Moon walk") && had && !strcmp(had, "aMoon "), "select all, copy, type over: %s", app->new_name);
    free(had);
    CHECK(st_ui_find(app->ui, "Name", &r), "the box");
    int wx = r.x + 60, wy = r.y + r.h / 2;       /* on "walk" */
    clock_s += 2;
    press_at(wx, wy); type("|");
    CHECK(strchr(app->new_name, '|') && app->new_name[strlen(app->new_name) - 1] != '|', "a second click puts the cursor there: %s", app->new_name);
    st_app_box_key(app, ST_KEY_BACKSPACE, false, false); frame();
    clock_s += 2;
    for (int i = 0; i < 2; i++) {   /* quicker than frames of the other clicks */
        st_ui_mouse_button(app->ui, wx, wy, MU_MOUSE_LEFT, true); frame();
        st_ui_mouse_button(app->ui, wx, wy, MU_MOUSE_LEFT, false); frame();
    }
    type("run");
    CHECK(!strcmp(app->new_name, "Moon run"), "a double click takes the word: %s", app->new_name);
    st_ui_mouse_button(app->ui, r.x + r.w - 4, wy, MU_MOUSE_LEFT, true); frame();
    for (int k = r.x + r.w - 4; k >= r.x; k -= 20) { st_ui_mouse_move(app->ui, k, wy); frame(); }
    st_ui_mouse_move(app->ui, r.x, wy); frame();
    st_ui_mouse_button(app->ui, r.x, wy, MU_MOUSE_LEFT, false); frame();
    type("Z");
    CHECK(!strcmp(app->new_name, "Z"), "dragging selects: %s", app->new_name);

    CHECK(st_app_new_project(app, "New users"), "a project");
    st_project *p = &app->proj;
    st_project_add_objtype(p, "hero", ST_BEH_PLATFORMER);
    st_project_add_objtype(p, "crab", ST_BEH_PATROL);
    st_project_add_tileset(p, "ground", 16);
    st_project_add_map(p, "one", 20, 15, 0);
    st_project_add_map(p, "two", 20, 15, 0);

    /* numbers: a click and a number; Tab goes on to the next box, Shift+Tab back */
    st_app_tab(app, ST_TAB_OBJECTS);
    app->sel_obj = 1;
    frames(2);
    CHECK(click("speed"), "a number");
    type("8");
    st_app_box_key(app, ST_KEY_TAB, false, false); frames(2);
    CHECK(p->obj[1].speed == 8, "typing replaces a number, Tab takes it (%d)", p->obj[1].speed);
    CHECK(app->ui->mu.box != 0, "and goes on to the next box");
    st_app_box_key(app, ST_KEY_TAB | ST_KEY_SHIFT, false, false); frames(2);
    type("9"); key(MU_KEY_RETURN); frame();
    CHECK(p->obj[1].speed == 9, "Shift+Tab comes back (%d)", p->obj[1].speed);

    /* a tab whose events page was open comes back to it, and never leads to another tab */
    st_app_events(app, ST_OWN_OBJECT, 1);
    st_app_tab(app, ST_TAB_GAME); frames(2);
    st_app_tab(app, ST_TAB_OBJECTS); frames(2);
    CHECK(app->tab == ST_TAB_OBJECTS && app->view == ST_VIEW_EVENTS && app->ev_kind == ST_OWN_OBJECT && app->ev_owner == 1, "Objects opens (view %d)", app->view);
    st_app_events(app, ST_OWN_MAP, 1);
    st_app_events(app, ST_OWN_GAME, 0); frames(2);
    st_app_tab(app, ST_TAB_WORLD); frames(2);
    CHECK(app->tab == ST_TAB_WORLD && app->view == ST_VIEW_EVENTS && app->ev_kind == ST_OWN_MAP && app->ev_owner == 1, "World opens (view %d)", app->view);
    st_app_tab(app, ST_TAB_OBJECTS); frames(2);
    CHECK(app->view == ST_VIEW_EVENTS && app->ev_kind == ST_OWN_OBJECT && app->ev_owner == 1, "each tab with its own events");
    st_app_tab(app, ST_TAB_GAME); frames(2);
    CHECK(app->view == ST_VIEW_EVENTS && app->ev_kind == ST_OWN_GAME, "the game's too");
    st_project_delete_objtype(p, 1); frame();
    st_app_tab(app, ST_TAB_OBJECTS); frames(2);
    CHECK(app->tab == ST_TAB_OBJECTS && app->view == ST_VIEW_OBJECT, "the object is gone: its page, not Art (view %d)", app->view);

    /* a renamed script stays with its maps */
    app->sel_map = 0;
    CHECK(st_app_map_script(app, 0) >= 0, "a map's script");
    snprintf(p->map[1].script, sizeof p->map[1].script, "%s", p->map[0].script);
    st_app_show(app, ST_VIEW_SCRIPT); frames(2);
    CHECK(click("Script name"), "its name");
    type("tide");
    CHECK(!strcmp(p->script[app->sel_script].name, "tide") && !strcmp(p->map[0].script, "tide") && !strcmp(p->map[1].script, "tide"),
          "maps follow a renamed script: %s, %s", p->map[0].script, p->map[1].script);

    /* a menu taller than the room below it: inside the window, songs first, the rest by the wheel, Escape closes it */
    for (int i = 0; i < 40; i++) { char n[20]; snprintf(n, sizeof n, "fx %d", i); st_project_add_sfx(p, n); }
    st_project_add_song(p, "my song");
    st_app_show(app, ST_VIEW_SCREENS); frames(2);
    CHECK(click_seen("(no music)##titlemusic"), "the title's music menu");
    frames(3);
    char song[40], last[40];
    snprintf(song, sizeof song, "my song  (song)##snd%d", p->nsfx);
    snprintf(last, sizeof last, "fx 39  (effect)##snd%d", 39);
    CHECK(st_ui_find(app->ui, song, &r) && r.y >= 0 && r.y + r.h <= H, "a song is in reach (y %d)", r.y);
    CHECK(st_ui_find(app->ui, last, &r) && r.y > H, "the last effect is further down (y %d)", r.y);
    CHECK(at(song, &x, &y), "the song");
    hover(x, y);
    for (int i = 0; i < 40; i++) { st_ui_scroll(app->ui, 120); frame(); }
    CHECK(st_ui_find(app->ui, last, &r) && r.y >= 0 && r.y + r.h <= H, "until the menu is scrolled (y %d)", r.y);
    CHECK(st_app_key(app, ST_KEY_ESCAPE), "Escape closes the menu"); frames(2);
    CHECK(!st_ui_find(app->ui, last, &r), "it is closed");
    CHECK(click_seen("(no music)##titlemusic"), "again"); frames(3);
    CHECK(click(song) && !strcmp(p->title.music, "my song"), "the song is chosen: %s", p->title.music);
    st_app_destroy(app);
}

static void test_ui_typed_numbers(void) {
    char projects[700], label[64];
    snprintf(projects, sizeof projects, "%s/projectstyped", tmp);
    app = st_app_create(fonts, 1.0f, projects);
    if (!app) return;
    clock_s = 1700;
    CHECK(st_app_new_project(app, "Typed"), "a project");
    for (int i = 0; i < 3; i++) st_project_add_objtype(&app->proj, i == 0 ? "one" : i == 1 ? "two" : "three", ST_BEH_PATROL);
    st_app_tab(app, ST_TAB_OBJECTS);
    app->sel_obj = 0;
    frames(2);
    int before = app->proj.obj[1].speed;
    CHECK(click("speed"), "the first object's speed");
    clear_field();
    type("77");
    CHECK(click("two##obj1") && app->sel_obj == 1, "another object is clicked, with no Return");
    CHECK(app->proj.obj[0].speed == 77 && app->proj.obj[1].speed == before, "the first has the number typed (%d), the second its own (%d)",
          app->proj.obj[0].speed, app->proj.obj[1].speed);
    CHECK(click("speed"), "the second's");
    clear_field();
    type("55");
    st_app_shortcut(app, 's', false);
    CHECK(app->proj.obj[1].speed == 55 && !app->dirty, "Save takes what is typed too (%d)", app->proj.obj[1].speed);
    CHECK(click("speed"), "again");
    clear_field();
    type("44");
    st_app_shortcut(app, 'z', false);
    frames(2);
    CHECK(app->proj.obj[1].speed == 55, "Undo takes it back (%d)", app->proj.obj[1].speed);
    CHECK(click("speed"), "again");
    clear_field();
    type("33");
    st_app_show(app, ST_VIEW_GUIDE);   /* the page goes away under it */
    frames(2);
    app->sel_obj = 2;
    before = app->proj.obj[2].speed;
    st_app_show(app, ST_VIEW_OBJECT);
    frames(2);
    CHECK(app->proj.obj[2].speed == before, "and it does not turn up in a third (%d)", app->proj.obj[2].speed);
    /* many boxes: each keeps its own (there was room for 256) */
    st_event *e = NULL;
    for (int i = 0; i < 60; i++) {
        int k = st_project_add_event(&app->proj, ST_OWN_OBJECT, i / 20, ST_TRIG_TIMER);
        e = &app->proj.ev[k];
        for (int j = 0; j < 8; j++) e->act[st_event_add_action(e, ST_ACT_SCORE)].a = 1000 + k * 10 + j;
    }
    for (int i = 0; i < 3; i++) { st_app_events(app, ST_OWN_OBJECT, i); frames(3); }
    const char *found = NULL;
    int last = -1;
    for (int i = 0; i < app->ui->nreg; i++) {   /* the last score box that can be clicked */
        int ev, act;
        char rest[32];
        if (sscanf(app->ui->reg[i].label, "ev%d_a%d_%31s", &ev, &act, rest) == 3 && app->ui->reg[i].r.y > 150 && app->ui->reg[i].r.y < H - 90) {
            snprintf(label, sizeof label, "%s", app->ui->reg[i].label);
            found = label;
            last = ev * 8 + act;
        }
    }
    CHECK(found && last > 256, "a box after the first 256 (%d)", last);
    if (found) {
        CHECK(click(found), "%s", found);
        clear_field();
        type("5");
        frames(3);
        press_at(W - 8, H / 2);
        int wrong = 0;
        for (int i = 0; i < 480; i++) wrong += app->proj.ev[i / 8].act[i % 8].a != (i == last ? 5 : 1000 + i / 8 * 10 + i % 8);
        CHECK(wrong == 0, "only the one typed in changed (%d are wrong)", wrong);
    }
    /* a damaged model is refused, with nothing to undo */
    snprintf(app->model_path, sizeof app->model_path, "%s/bad.obj", tmp);
    spit(app->model_path, "v 0 0 0\nf 1 2 3\n");
    app->sel_model = -1;
    st_app_save(app);
    st_app_show(app, ST_VIEW_MODEL);
    frames(2);
    int steps_before = app->hist.nundo;
    CHECK(click("Import##model") && app->proj.nmodel == 0 && app->hist.nundo == steps_before && !app->dirty, "a bad OBJ file changes nothing: %s", app->status);
    /* the title menu's page shows every kind of item there is (Settings stopped the Studio) */
    app->proj.menus.title_menu = true;
    for (int k = 0; k < ST_ITEM_COUNT; k++) {
        app->proj.menus.nitems = 0;
        st_menus_add_item(&app->proj.menus, k);
        st_app_show(app, ST_VIEW_MENUS);
        frames(2);
        CHECK(app->view == ST_VIEW_MENUS && app->proj.menus.item[0].kind == k, "a title menu with \"%s\"", st_item_names[k]);
    }
    st_app_destroy(app);
    app = NULL;
    /* names longer than a cartridge's: the game is still made */
    st_project p;
    char out[800], notes[600] = "", err[400] = "", path[900];
    st_project_init(&p, "The Very Long and Winding Adventures of X\xC3\xA9");
    snprintf(p.developer, sizeof p.developer, "A developer with a name past forty bytes \xC3\xA9");
    snprintf(p.version, sizeof p.version, "12345.1.2");
    snprintf(out, sizeof out, "%s/longname", tmp);
    CHECK(st_project_export(&p, NULL, out, false, notes, sizeof notes, err, sizeof err), "a long name: made (%s)", err);
    snprintf(path, sizeof path, "%s/manifest.json", out);
    size_t len = 0;
    char *text = slurp(path, &len);
    kb_cart_manifest *m = calloc(1, sizeof *m);
    CHECK(text && m && kb_cart_manifest_parse(text, len, m, err, sizeof err) == KB_CART_OK && !strcmp(m->version, "1.0.0"), "and the console takes it: %s", err);
    CHECK(strstr(notes, "39") != NULL, "which is said: %s", notes);
    free(m);
    free(text);
    st_project_free(&p);
}

/* the only tile set deleted: its maps are empty, and the game still runs on them */
static void test_no_tiles(void) {
    st_project p;
    st_play *pl = play_template("Platformer", &p);
    st_play_close(pl);
    st_project_delete_tileset(&p, 0);
    char cart[700], err[400] = "", notes[2000];
    snprintf(cart, sizeof cart, "%s/notiles", tmp);
    CHECK(p.nts == 0 && st_project_export(&p, NULL, cart, true, notes, sizeof notes, err, sizeof err), "a platformer with no tiles is made: %s", err);
    pl = st_play_open(cart, NULL, err, sizeof err);
    if (pl) {
        hold(pl, 0, 40);
        hold(pl, BTN(A), 2);
        hold(pl, BTN(RIGHT), 120);
    }
    CHECK(pl && !st_play_failed(pl) && !log_has(pl, "error"), "and runs: %s", pl ? st_play_error(pl) : err);
    st_play_close(pl);
    st_project_free(&p);
}

/* the console draws sprites of up to 256 pixels: a game with one that big runs, a bigger one is said when it is made */
static void test_big_sprite(void) {
    st_project p;
    char out[700], err[400] = "", notes[300];
    st_project_init(&p, "Big sprite");
    int s = st_project_add_sprite(&p, "banner", 256, 256);
    p.title.sprite = s;
    p.title.on = true;
    snprintf(out, sizeof out, "%s/bigsprite", tmp);
    CHECK(st_project_export(&p, NULL, out, false, notes, sizeof notes, err, sizeof err), "256×256 is made: %s", err);
    st_play *pl = st_play_open(out, NULL, err, sizeof err);
    if (pl) hold(pl, 0, 20);
    CHECK(pl && !st_play_failed(pl), "and runs: %s", pl ? st_play_error(pl) : err);
    st_play_close(pl);
    st_sprite_resize(&p.spr[s], 257, 16);
    CHECK(!st_project_export(&p, NULL, out, false, notes, sizeof notes, err, sizeof err) && strstr(err, "banner") && strstr(err, "257"), "257 is not: %s", err);
    st_project_free(&p);
}

/* a big game: the console's check does not refuse it for the project's own files, which the game does not read */
static void test_big_game(void) {
    st_project p;
    st_play *pl = play_template("Platformer", &p);
    st_play_close(pl);
    int m = st_project_add_map(&p, "Huge", 1024, 1024, 0);
    CHECK(m >= 0, "a map of 1024 by 1024 cells");
    for (int i = 0; m >= 0 && i < 1024 * 1024; i++) p.map[m].cells[1][i] = (uint16_t)(1 + i % 9);
    for (int i = 0; i < 250; i++) {
        int k = st_project_add_event(&p, ST_OWN_GAME, 0, ST_TRIG_TIMER);
        for (int j = 0; k >= 0 && j < 16; j++) st_event_add_action(&p.ev[k], ST_ACT_SCORE);
    }
    char out[700], err[400] = "";
    snprintf(out, sizeof out, "%s/biggame", tmp);
    st_publish *r = calloc(1, sizeof *r);
    CHECK(r && st_publish_game(&p, NULL, out, r, err, sizeof err) && r->problems == 0 && r->kbx[0], "is made: %s%s", err, r && r->nlines ? r->line[0] : "");
    pl = r ? st_play_open(r->kbx, NULL, err, sizeof err) : NULL;
    if (pl) hold(pl, 0, 60);
    CHECK(pl && !st_play_failed(pl), "and runs: %s", pl ? st_play_error(pl) : err);
    st_play_close(pl);
    /* started on the huge map (reading it took more steps than the console gives a game) */
    p.title.on = false;
    p.menus.title_menu = false;
    st_map swap = p.map[0];
    p.map[0] = p.map[m];
    p.map[m] = swap;
    pl = r && st_publish_game(&p, NULL, out, r, err, sizeof err) ? st_play_open(r->folder, NULL, err, sizeof err) : NULL;
    if (pl) hold(pl, 0, 60);
    CHECK(pl && !st_play_failed(pl), "and starts on the huge map: %s", pl ? st_play_error(pl) : err);
    st_play_close(pl);
    free(r);
    st_project_free(&p);
}

/* every sprite, script and map has a file of its own, whatever they are called and however many there are */
static void test_file_names(void) {
    st_project p, q;
    char dir[700], err[300] = "", nm[ST_NAME_MAX], a[48], b[48];
    /* "sprite" deleted and made again after "sprite 2": both were called sprite-2, and the project could not be saved */
    st_project_init(&p, "Names");
    st_project_add_sprite(&p, "sprite", 8, 8);
    st_project_add_sprite(&p, "sprite 2", 8, 8);
    st_project_delete_sprite(&p, 0);
    st_project_unique_sprite_name(&p, "sprite", nm, sizeof nm);
    st_project_add_sprite(&p, nm, 8, 8);
    memset(st_sprite_frame(&p.spr[0], 0), 1, 64);
    memset(st_sprite_frame(&p.spr[1], 0), 3, 64);
    st_sprite_file_name(&p, 0, a, sizeof a);
    st_sprite_file_name(&p, 1, b, sizeof b);
    CHECK(strcmp(a, b), "\"%s\" and \"%s\" have files of their own: %s, %s", p.spr[0].name, p.spr[1].name, a, b);
    snprintf(dir, sizeof dir, "%s/names.kbproj", tmp);
    memset(&q, 0, sizeof q);
    CHECK(st_project_save(&p, dir, err, sizeof err) && st_project_load(&q, dir, err, sizeof err) && st_project_equal(&p, &q), "saved and opened the same %s", err);
    st_project_free(&q);
    st_project_free(&p);
    /* as many as there can be (saving took twice as long with each one more: 40 never ended) */
    st_project_init(&p, "Many");
    for (int i = 0; i < ST_MAX_SPRITES; i++) {
        st_project_unique_sprite_name(&p, i % 3 ? "sprite" : "enemy 2", nm, sizeof nm);
        int s = st_project_add_sprite(&p, nm, 4, 4);
        if (s >= 0) memset(st_sprite_frame(&p.spr[s], 0), i % 5, 16);
    }
    for (int i = 0; i < ST_MAX_SCRIPTS; i++) st_project_add_script(&p, i % 2 ? "s 2" : "s", i % 3 ? "x = 1" : "y = 2");
    snprintf(dir, sizeof dir, "%s/many.kbproj", tmp);
    CHECK(p.nspr == ST_MAX_SPRITES && st_project_save(&p, dir, err, sizeof err) && st_project_load(&q, dir, err, sizeof err) && st_project_equal(&p, &q),
          "%d sprites and %d scripts are saved and opened the same %s", p.nspr, p.nscript, err);
    st_project_free(&q);
    st_project_free(&p);
}

static void test_ui_care(void) {
    char projects[700], path[1100];
    snprintf(projects, sizeof projects, "%s/projectscare", tmp);
    app = st_app_create(fonts, 1.0f, projects);
    if (!app) return;
    clock_s = 1600;
    app->clip_get = clip_load;
    app->clip_set = clip_store;
    frame();
    /* a name of 2-byte letters longer than the box takes: the project still opens */
    CHECK(click("Name"), "the name");
    clear_field();
    for (int i = 0; i < 40; i++) type("\xC3\xA9");
    CHECK(click("Create") && app->has_project, "a project with a long name of accented letters");
    snprintf(path, sizeof path, "%s", app->dir);
    CHECK(click("Close") && !app->has_project && st_app_open(app, path), "opens again");
    frames(2);
    CHECK(click("Close"), "closed");
    CHECK(st_app_new_project(app, "Create"), "a project called Create");
    frames(2);
    CHECK(click("Close"), "closed");
    frames(2);
    app->new_template = 0;
    snprintf(app->new_name, sizeof app->new_name, "Care");
    CHECK(click("Create") && !strcmp(app->proj.name, "Care"), "Create makes the new project, not opens the one with its name (%s)", app->proj.name);
    st_app_tab(app, ST_TAB_ART);
    frames(2);
    CHECK(click("+ Tile set"), "tiles");
    st_app_tab(app, ST_TAB_WORLD);
    frames(2);
    CHECK(click("+ Map"), "a map");
    /* the smallest window: nothing of the top bar under anything else */
    char as[1100];
    snprintf(as, sizeof as, "%s/.autosave", app->dir);
    CHECK(st_app_save(app) && st_project_save(&app->proj, as, path, 300), "saved, and an autosave to recover");
    for (int i = 0; i < 3; i++) { clock_s += 0.1; st_app_frame(app, 900, 600, clock_s); }
    static const char *const bar[] = { "Play", "Play here", "1  Game##tab", "2  Art##tab", "3  Sound##tab", "4  World##tab", "5  Objects##tab",
                                       "6  Scripts##tab", "Save", "Undo", "Redo", "Find##top", "Recover", "Help: on", "Close" };
    int end = 0;
    for (size_t i = 0; i < sizeof bar / sizeof bar[0]; i++) {
        st_rect r;
        CHECK(st_ui_find(app->ui, bar[i], &r), "%s is there", bar[i]);
        CHECK(r.x >= end && r.x + r.w <= 900, "%s has its own place (%d to %d, after %d)", bar[i], r.x, r.x + r.w, end);
        end = r.x + r.w;
    }
    frames(2);
    /* a sprite with many frames keeps its settings on the screen */
    st_app_tab(app, ST_TAB_ART);
    frames(2);
    CHECK(click("+ Sprite"), "a sprite");
    for (int i = 0; i < 15; i++) st_sprite_add_frame(&app->proj.spr[0], 0);
    for (int i = 0; i < 3; i++) { clock_s += 0.1; st_app_frame(app, 1280, 800, clock_s); }
    st_rect nr;
    CHECK(st_ui_find(app->ui, "Sprite name", &nr) && nr.x + nr.w <= 1280, "16 frames do not push the settings out of the window (%d)", nr.x + nr.w);
    frames(2);
    /* undo of a new size shows in the Size boxes */
    CHECK(click("Sprite W"), "the width");
    clear_field();
    type("32");
    key(MU_KEY_RETURN);
    CHECK(click("Resize##sprite") && app->proj.spr[0].w == 32, "resized");
    CHECK(click("Undo") && app->proj.spr[0].w == 16, "undone");
    frame();
    CHECK(app->size_w == 16, "and the box says 16 (%d)", app->size_w);
    /* undo while a line is being drawn waits */
    int x0, y0, undos = app->hist.nundo;
    CHECK(sprite_px(3, 3, &x0, &y0), "canvas");
    hover(x0, y0);
    st_ui_mouse_button(app->ui, x0, y0, MU_MOUSE_LEFT, true); frame();
    st_app_shortcut(app, 'z', false);
    frame();
    CHECK(app->hist.nundo == undos + 1, "undo is not taken in the middle of a stroke");
    st_ui_mouse_button(app->ui, x0, y0, MU_MOUSE_LEFT, false); frame();
    /* files: dropped on the window, or their path pasted */
    st_app_drop(app, "/no where/h\xC3\xA9ro.PNG");
    CHECK(app->view == ST_VIEW_TILESET && !strcmp(app->import_path, "/no where/h\xC3\xA9ro.PNG"), "a dropped picture goes to the tile set's Image file");
    undos = app->hist.nundo;
    frames(2);
    CHECK(click_seen("Image file"), "the box");
    clear_field();
    clip_store("/Users/robin/My Art/tiles.png\n");
    st_app_shortcut(app, 'v', false);
    frames(3);
    CHECK(!strcmp(app->import_path, "/Users/robin/My Art/tiles.png"), "a pasted path: %s", app->import_path);
    CHECK(app->hist.nundo == undos, "a path is not a change to the project");
    st_app_drop(app, "/a/b.lua");
    CHECK(app->view == ST_VIEW_IMPORT && !strcmp(app->lua_path, "/a/b.lua"), "a dropped script");
    st_app_drop(app, "/a/b.mid");
    CHECK(app->view == ST_VIEW_AUDIO && app->sel_audio == -1 && !strcmp(app->sound_path, "/a/b.mid"), "a dropped song");
    st_app_drop(app, "/a/b.obj");
    CHECK(app->view == ST_VIEW_MODEL && !strcmp(app->model_path, "/a/b.obj"), "a dropped model");
    st_app_drop(app, "/a/b.docx");
    CHECK(app->status_error, "something else: %s", app->status);
    /* a flag's name can be emptied and typed anew, through a name that is taken */
    CHECK(st_app_new_flag(app) >= 0 && st_app_new_flag(app) >= 0, "two flags");
    st_app_show(app, ST_VIEW_FLAGS);
    frames(2);
    CHECK(click("Flag name 0"), "its name");
    clear_field();
    type("ice");
    key(MU_KEY_RETURN);
    CHECK(!strcmp(app->proj.flag[0].name, "ice"), "ice: %s", app->proj.flag[0].name);
    CHECK(click("Flag name 1"), "the other's name");
    clear_field();
    for (const char *c = "icecap"; *c; c++) type((char[]){ *c, 0 });
    key(MU_KEY_RETURN);
    CHECK(!strcmp(app->proj.flag[1].name, "icecap"), "icecap: %s", app->proj.flag[1].name);
    /* Close asks once, then closes; the changes can be recovered */
    snprintf(path, sizeof path, "%s", app->dir);
    CHECK(app->dirty && click("Close") && app->has_project && app->status_error, "Close with changes says so");
    CHECK(click("Close") && !app->has_project, "a second press closes");
    CHECK(st_app_open(app, path) && app->proj.nflag == 0, "what was saved is there");
    frames(2);
    CHECK(click("Recover") && app->proj.nflag == 2, "and the changes can be recovered");
    app->dirty = false;
    st_app_destroy(app);
    app = NULL;
}

/* pictures past the 64th were not drawn (tiles in the grid, objects on a map), and a big map of small solid tiles
 * filled the UI's command list, which stopped the program */
static void test_ui_large(void) {
    char projects[700];
    snprintf(projects, sizeof projects, "%s/projectslarge", tmp);
    app = st_app_create(fonts, 1.0f, projects);
    if (!app) return;
    clock_s = 1500;
    frame();
    CHECK(st_app_new_project(app, "Large"), "project");
    st_app_tab(app, ST_TAB_ART);
    app->new_tile = 8;
    frames(2);
    CHECK(click("+ Tile set"), "8-pixel tiles");
    st_tileset *t = &app->proj.ts[0];
    for (int i = 0; i < 99; i++) st_tileset_add_tile(t, -1);
    for (int i = 0; i < t->ntiles; i++) {
        memset(st_tile(t, i), i % 5, 64);
        t->solid[i] = 1;
        t->flags[i] = 1;
    }
    frames(2);
    uint32_t want[5];
    for (int k = 0; k < 5; k++) want[k] = 0xFF000000u | app->proj.pal[t->pal].c[k];
    int wrong = 0;
    for (int i = 0; i < 100; i++) {
        char label[20];
        int x, y;
        snprintf(label, sizeof label, "Tile %d", i);
        if (!at(label, &x, &y) || y > H - 60) continue;
        wrong += app->canvas.px[(size_t)y * W + (size_t)x] != want[i % 5];
    }
    CHECK(wrong == 0, "every tile in the grid is drawn (%d are not)", wrong);
    st_app_tab(app, ST_TAB_WORLD);
    app->new_map_w = app->new_map_h = 500;
    frames(2);
    CHECK(click("+ Map"), "a 500x500 map");
    st_map *m = &app->proj.map[0];
    for (int i = 0; i < m->w * m->h; i++) m->cells[1][i] = (uint16_t)(1 + i % 100);
    int o = st_project_add_objtype(&app->proj, "gem", ST_BEH_NONE), s = st_project_add_sprite(&app->proj, "gem", 8, 8);
    memset(st_sprite_frame(&app->proj.spr[s], 0), 4, 64);
    app->proj.obj[o].sprite = s;
    for (int i = 0; i < 150; i++) st_map_add_instance(m, o, 8 * (i % 30) + 4, 8 * (i / 30) + 7);
    CHECK(click("1×") && click("Collision") && app->show_coll, "its solid tiles shown");
    CHECK(click("Collision") && click("2×") && click("Grid##map") && click("Screens"), "and not");
    app->view_x = app->view_y = 0;
    frames(2);
    int missing = 0;
    for (int i = 0; i < 150; i++) {
        st_rect r;
        if (!st_ui_find(app->ui, "Map view", &r)) break;
        int x = r.x + (8 * (i % 30) + 4) * 2, y = r.y + (8 * (i / 30) + 4) * 2;
        missing += app->canvas.px[(size_t)y * W + (size_t)x] != want[4];
    }
    CHECK(missing == 0, "every object is drawn on the map (%d are not)", missing);
    st_app_destroy(app);
    app = NULL;
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    snprintf(fonts, sizeof fonts, "%s/studio/assets/fonts", KB_SOURCE_DIR);
    snprintf(tmp, sizeof tmp, SYS_TMP "/kb_studio_test_%d", (int)getpid());
    mkdir(tmp, 0755);
    RUN(test_canvas_font);
    RUN(test_project_files);
    RUN(test_ui_session);
    RUN(test_tiles_maps);
    RUN(test_sizes);
    RUN(test_flags_scripts);
    RUN(test_objects_game);
    RUN(test_events);
    RUN(test_sounds);
    RUN(test_example);
    RUN(test_ui_maps);
    RUN(test_ui_events);
    RUN(test_ui_sound);
    RUN(test_demos);
    RUN(test_export);
    RUN(test_ui_export);
    RUN(test_ui_play);
    RUN(test_talk);
    RUN(test_ui_talk);
    RUN(test_learn);
    RUN(test_ui_learn);
    RUN(test_templates);
    RUN(test_ui_templates);
    RUN(test_evref);
    RUN(test_tutorial);
    RUN(test_ui_tutorial);
    RUN(test_songs);
    RUN(test_song_game);
    RUN(test_ui_song);
    RUN(test_audio_edit);
    RUN(test_damaged_sounds);
    RUN(test_ui_audio_edit);
    RUN(test_effects);
    RUN(test_ui_effects);
    RUN(test_hud);
    RUN(test_ui_hud);
    RUN(test_scenes);
    RUN(test_ui_scenes);
    RUN(test_api);
    RUN(test_ui_lua);
    RUN(test_standalone);
    RUN(test_ui_standalone);
    RUN(test_world3d);
    RUN(test_world3d_game);
    RUN(test_ui_world3d);
    RUN(test_ground3d);
    RUN(test_ui_ground3d);
    RUN(test_languages);
    RUN(test_player_settings);
    RUN(test_scripts_and_the_player);
    RUN(test_speed);
    RUN(test_ui_player_pages);
    RUN(test_map_scripts);
    RUN(test_driving);
    RUN(test_samples);
    RUN(test_ui_map_script);
    RUN(test_moving_art);
    RUN(test_ui_moving_art);
    RUN(test_ui_tempo);
    RUN(test_compact_audio);
    RUN(test_new_behaviours);
    RUN(test_best_scores);
    RUN(test_ui_areas);
    RUN(test_ui_find);
    RUN(test_ui_large);
    RUN(test_save_safety);
    RUN(test_ui_care);
    RUN(test_ui_typed_numbers);
    RUN(test_ui_new_users);
    RUN(test_no_tiles);
    RUN(test_file_names);
    RUN(test_big_game);
    RUN(test_big_sprite);
    char cmd[700];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", tmp);
    if (!getenv("KB_KEEP_TMP") && system(cmd) != 0) printf("  (could not remove %s)\n", tmp);
    printf("Kirabako Studio: %d checks, %s\n", checks, fails ? "FAILED" : "all passed");
    return fails ? 1 : 0;
}

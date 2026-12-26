/* Kirabako — how fast this machine is, in three numbers: a fixed piece of Lua work, a fixed piece of drawing, and
 * copying a finished picture to a 720 × 720 screen in memory, each in milliseconds. The console's benchmark prints
 * them; Kirabako Studio's performance meter compares a console's with this computer's to estimate how long a frame
 * takes there. Always the same work: numbers from different versions of this file must not be compared, so a change
 * to it needs a new KB_MARK_VERSION. */
#define _POSIX_C_SOURCE 200809L
#include "kb_runtime.h"
#include "kirabako/kb_handheld.h"

#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now_ms(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}

/* what games do most: tables of objects moved by numbers, functions called, words put together */
static const char LOGIC[] =
    "local things = {}\n"
    "for i = 1, 200 do things[i] = { x = i * 7 % 240, y = i * 13 % 240, vx = i % 5 - 2, vy = i % 3 - 1, name = 'thing' .. i } end\n"
    "local function near(a, b) local dx, dy = a.x - b.x, a.y - b.y return dx * dx + dy * dy < 256 end\n"
    "return function()\n"
    "  local hits, words = 0, {}\n"
    "  for step = 1, 40 do\n"
    "    for i, t in ipairs(things) do\n"
    "      t.x, t.y = (t.x + t.vx) % 240, (t.y + t.vy) % 240\n"
    "      if near(t, things[i % #things + 1]) then hits = hits + 1 end\n"
    "    end\n"
    "    words[#words + 1] = things[step].name .. ' ' .. math.floor(things[step].x)\n"
    "  end\n"
    "  return hits, table.concat(words)\n"
    "end\n";

static double logic_ms(void) {
    lua_State *L = luaL_newstate();
    if (!L) return 0;
    luaL_requiref(L, LUA_GNAME, luaopen_base, 1);
    luaL_requiref(L, LUA_STRLIBNAME, luaopen_string, 1);
    luaL_requiref(L, LUA_TABLIBNAME, luaopen_table, 1);
    luaL_requiref(L, LUA_MATHLIBNAME, luaopen_math, 1);
    lua_settop(L, 0);
    double best = 0;
    if (luaL_loadstring(L, LOGIC) == LUA_OK && lua_pcall(L, 0, 1, 0) == LUA_OK) {
        for (int i = 0; i < 12; i++) {
            lua_pushvalue(L, 1);
            double t0 = now_ms();
            if (lua_pcall(L, 0, 0, 0) != LUA_OK) break;
            double ms = now_ms() - t0;
            if (i == 1 || (i > 1 && ms < best)) best = ms;   /* the first one warms the caches */
        }
    }
    lua_close(L);
    return best;
}

/* a screen of tiles, sprites over it, a scaled picture, shapes and triangles, on a picture of its own */
static double drawing_ms(void) {
    kb_surface *page = kb_surface_create(KB_SCREEN_W, KB_SCREEN_H), *art = kb_surface_create(64, 64);
    double best = 0;
    if (page && art) {
        for (int i = 0; i < 64 * 64; i++) art->pixels[(size_t)(i / 64) * (size_t)art->pitch + (size_t)(i % 64)] =
            (i * 7 + i / 64) % 9 == 0 ? (uint8_t)KB_TRANSPARENT : (uint8_t)((i / 5 + i / 64) % 5);
        kb_draw_state_push();
        kb_draw_state_reset();
        kb_target(page);
        for (int run = 0; run < 12; run++) {
            double t0 = now_ms();
            for (int n = 0; n < 4; n++) {
                kb_cls((kb_color)n);
                for (int y = 0; y < 15; y++)
                    for (int x = 0; x < 15; x++) kb_blit(art, (x * 16) % 64, (y * 16) % 64, 16, 16, x * 16, y * 16, 0);
                for (int k = 0; k < 40; k++) kb_blit(art, 0, 0, 32, 32, (k * 53) % 220, (k * 31) % 220, k & 1);
                kb_blit_scaled(art, 0, 0, 64, 64, 40, 40, 160, 160, 0);
                for (int k = 0; k < 120; k++)
                    kb_trifill((k * 37) % 240, (k * 17) % 240, (k * 37) % 240 + 24, (k * 17) % 240 + 6, (k * 37) % 240 + 8, (k * 17) % 240 + 26,
                               (kb_color)(k % KB_PALETTE_SIZE));
            }
            double ms = now_ms() - t0;
            if (run == 1 || (run > 1 && ms < best)) best = ms;
        }
        kb_target(NULL);
        kb_draw_state_pop();
    }
    kb_surface_destroy(page);
    kb_surface_destroy(art);
    return best;
}

static double screen_ms(void) {
    static const kb_fb_format F32 = { 32, 16, 8, 8, 8, 0, 8, 0 };
    kb_layout lay;
    double best = 0;
    uint8_t *fb = malloc((size_t)720 * 720 * 4);
    uint32_t *argb = calloc((size_t)KB_SCREEN_W * KB_SCREEN_H, sizeof *argb);
    if (fb && argb && kb_layout_compute(720, 720, KB_SCALE_INTEGER, 0, 0, &lay)) {
        for (int i = 0; i < 12; i++) {
            double t0 = now_ms();
            kb_resolve_argb(kb_screen(), argb);
            kb_fb_present(argb, &lay, KB_ORIENT_0, &F32, fb, 720 * 4);
            double ms = now_ms() - t0;
            if (i == 1 || (i > 1 && ms < best)) best = ms;
        }
    }
    free(fb);
    free(argb);
    return best;
}

void kb_speed_mark(kb_speed *out) {
    out->logic = logic_ms();
    out->drawing = drawing_ms();
    out->screen = screen_ms();
}

/* Kirabako — indexed surfaces, console framebuffer and the colour resolver. */
#include "kirabako/kb_surface.h"
#include "kirabako/kb_debug.h"
#include "kirabako/kb_palette.h"
#include "kirabako/kb_gfx2d.h"
#include "kirabako/kb_3d.h"

#include <stdlib.h>
#include <string.h>
#if defined(__aarch64__) && defined(__ARM_NEON) && defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
#include <arm_neon.h>
#define KB_NEON 1
#endif

static int        g_live;
int kb_surface_live_count(void) { return g_live; }

static uint8_t    g_screen_mem[KB_SCREEN_W * KB_SCREEN_H];
static kb_surface g_screen = { KB_SCREEN_W, KB_SCREEN_H, KB_SCREEN_W, g_screen_mem, false };

kb_surface *kb_screen(void) { return &g_screen; }

kb_surface *kb_surface_create(int w, int h) {
    if (w <= 0 || h <= 0 || w > KB_SURFACE_MAX_DIM || h > KB_SURFACE_MAX_DIM) return NULL;
    kb_surface *s = (kb_surface *)calloc(1, sizeof *s);
    if (!s) return NULL;
    s->pixels = (uint8_t *)malloc((size_t)w * (size_t)h);
    if (!s->pixels) { free(s); return NULL; }
    memset(s->pixels, KB_TRANSPARENT, (size_t)w * (size_t)h);
    s->w = w; s->h = h; s->pitch = w; s->owns_pixels = true;
    g_live++;
    return s;
}

void kb_surface_destroy(kb_surface *s) {
    if (!s || s == &g_screen) return;
    kb_gfx__forget(s);
    kb3d__forget(s);
    if (s->owns_pixels) { free(s->pixels); g_live--; }
    free(s);
}

bool kb_surface_wrap(kb_surface *s, uint8_t *mem, int w, int h, int pitch) {
    if (!s || !mem || w <= 0 || h <= 0 || pitch < w || w > KB_SURFACE_MAX_DIM || h > KB_SURFACE_MAX_DIM) return false;
    s->w = w; s->h = h; s->pitch = pitch; s->pixels = mem; s->owns_pixels = false;
    return true;
}

kb_surface *kb_surface_from_indices(const uint8_t *idx, int w, int h) {
    if (!idx) return NULL;
    for (long i = 0; i < (long)w * h; i++)
        if (!kb_color_is_valid(idx[i])) { kb_violation_report(KB_VSRC_SURFACE, idx[i]); return NULL; }
    kb_surface *s = kb_surface_create(w, h);
    if (s) memcpy(s->pixels, idx, (size_t)w * (size_t)h);
    return s;
}

uint32_t kb_resolve_argb(const kb_surface *fb, uint32_t *out) {
    uint8_t map[KB_PALETTE_SIZE];
    kb_palette_get_map(map);
    uint32_t invalid = kb_resolve_argb_ex(fb, kb_palette_get(), map, kb_palette_backdrop(), out);
    return invalid;
}

uint32_t kb_resolve_argb_ex(const kb_surface *fb, const kb_palette *p, const uint8_t *map_in, kb_color backdrop, uint32_t *out) {
    if (!fb || !out || !p) return 0;
    uint8_t map[KB_PALETTE_SIZE];
    for (int i = 0; i < KB_PALETTE_SIZE; i++) map[i] = (map_in && map_in[i] < KB_PALETTE_SIZE) ? map_in[i] : (uint8_t)i;
    if (!kb_color_is_opaque(backdrop)) backdrop = 0;

    /* 256-entry LUT: valid indices → mapped palette colour; transparent and every
     * invalid byte → backdrop. There is no code path that yields any other RGB. */
    uint32_t lut[256];
    const uint32_t bd = 0xFF000000u | kb_rgb_pack(p->colors[map[backdrop]]);
    for (int i = 0; i < 256; i++) lut[i] = bd;
    for (int i = 0; i < KB_PALETTE_SIZE; i++) lut[i] = 0xFF000000u | kb_rgb_pack(p->colors[map[i]]);

#ifdef KB_NEON
    uint8_t b16[16] = { 0 }, g16[16] = { 0 }, r16[16] = { 0 };
    for (int i = 0; i < KB_PALETTE_SIZE; i++) { b16[i] = (uint8_t)lut[i]; g16[i] = (uint8_t)(lut[i] >> 8); r16[i] = (uint8_t)(lut[i] >> 16); }
    const uint8x16_t tb = vld1q_u8(b16), tg = vld1q_u8(g16), tr = vld1q_u8(r16);
#endif
    uint32_t invalid = 0;
    for (int y = 0; y < fb->h; y++) {
        const uint8_t *row = fb->pixels + (size_t)y * (size_t)fb->pitch;
        uint32_t *o = out + (size_t)y * (size_t)fb->w;
        int x = 0;
#ifdef KB_NEON
        /* 16 pixels at a time: a number that is not a colour is outside the tables and gets the backdrop */
        uint32x4_t wrong = vdupq_n_u32(0);
        for (; x + 16 <= fb->w; x += 16) {
            uint8x16_t v = vld1q_u8(row + x), other = vcgeq_u8(v, vdupq_n_u8(KB_PALETTE_SIZE));
            uint8x16x4_t px = { { vbslq_u8(other, vdupq_n_u8((uint8_t)bd), vqtbl1q_u8(tb, v)),
                                  vbslq_u8(other, vdupq_n_u8((uint8_t)(bd >> 8)), vqtbl1q_u8(tg, v)),
                                  vbslq_u8(other, vdupq_n_u8((uint8_t)(bd >> 16)), vqtbl1q_u8(tr, v)), vdupq_n_u8(0xFF) } };
            vst4q_u8((uint8_t *)(o + x), px);
            uint8x16_t bad = vbicq_u8(other, vceqq_u8(v, vdupq_n_u8(KB_TRANSPARENT)));
            wrong = vpadalq_u16(wrong, vpaddlq_u8(vshrq_n_u8(bad, 7)));
        }
        invalid += vaddvq_u32(wrong);
#endif
        for (; x < fb->w; x++) {
            uint8_t v = row[x];
            invalid += (v >= KB_PALETTE_SIZE) & (v != KB_TRANSPARENT);
            o[x] = lut[v];
        }
    }
    if (invalid) kb_violation_report(KB_VSRC_FRAMEBUFFER, invalid);
    return invalid;
}

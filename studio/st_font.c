/* Kirabako Studio: TrueType text (see st_font.h). */
#include "st_font.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

#define GLYPH_CACHE 0x2600   /* Latin, punctuation, arrows, geometric shapes */

typedef struct glyph {
    uint8_t *mask;
    int w, h, xoff, yoff, advance;
} glyph;

struct st_font {
    unsigned char *data;
    stbtt_fontinfo info;
    float scale;
    int ascent, height;
    glyph *cache[GLYPH_CACHE];
};

st_font *st_font_from_memory(const unsigned char *ttf, size_t len, float px) {
    if (!ttf || len < 12 || px < 4) return NULL;
    st_font *f = calloc(1, sizeof *f);
    if (!f) return NULL;
    f->data = malloc(len);
    if (!f->data) { free(f); return NULL; }
    memcpy(f->data, ttf, len);
    int off = stbtt_GetFontOffsetForIndex(f->data, 0);
    if (off < 0 || !stbtt_InitFont(&f->info, f->data, off)) { free(f->data); free(f); return NULL; }
    f->scale = stbtt_ScaleForPixelHeight(&f->info, px);
    int asc, desc, gap;
    stbtt_GetFontVMetrics(&f->info, &asc, &desc, &gap);
    f->ascent = (int)lroundf((float)asc * f->scale);
    f->height = (int)lroundf((float)(asc - desc + gap) * f->scale);
    return f;
}

st_font *st_font_load(const char *path, float px) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return NULL;
    st_font *f = NULL;
    if (fseek(fp, 0, SEEK_END) == 0) {
        long n = ftell(fp);
        if (n > 0 && n < (32L << 20) && fseek(fp, 0, SEEK_SET) == 0) {
            unsigned char *buf = malloc((size_t)n);
            if (buf && fread(buf, 1, (size_t)n, fp) == (size_t)n) f = st_font_from_memory(buf, (size_t)n, px);
            free(buf);
        }
    }
    fclose(fp);
    return f;
}

void st_font_free(st_font *f) {
    if (!f) return;
    for (int i = 0; i < GLYPH_CACHE; i++) {
        if (f->cache[i]) { free(f->cache[i]->mask); free(f->cache[i]); }
    }
    free(f->data);
    free(f);
}

int st_font_height(const st_font *f) { return f ? f->height : 0; }

/* next code point of UTF-8 text; malformed bytes come out as U+FFFD one byte at a time */
static unsigned next_cp(const unsigned char **p, const unsigned char *end) {
    const unsigned char *s = *p;
    unsigned c = *s++;
    int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (c >= 0x80 && extra == 0) { *p = s; return 0xFFFD; }
    if (extra) {
        unsigned cp = c & (0x3F >> extra);
        for (int i = 0; i < extra; i++) {
            if (s >= end || (*s & 0xC0) != 0x80) { *p = *p + 1; return 0xFFFD; }
            cp = (cp << 6) | (*s++ & 0x3F);
        }
        c = cp;
    }
    *p = s;
    return c;
}

static glyph *get_glyph(st_font *f, unsigned cp) {
    if (cp >= GLYPH_CACHE) cp = '?';
    if (f->cache[cp]) return f->cache[cp];
    glyph *g = calloc(1, sizeof *g);
    if (!g) return NULL;
    int adv, lsb;
    stbtt_GetCodepointHMetrics(&f->info, (int)cp, &adv, &lsb);
    g->advance = (int)lroundf((float)adv * f->scale);
    g->mask = stbtt_GetCodepointBitmap(&f->info, f->scale, f->scale, (int)cp, &g->w, &g->h, &g->xoff, &g->yoff);
    f->cache[cp] = g;
    return g;
}

int st_font_width(st_font *f, const char *text, int len) {
    if (!f || !text) return 0;
    const unsigned char *p = (const unsigned char *)text, *end = p + (len < 0 ? strlen(text) : (size_t)len);
    int w = 0;
    while (p < end) {
        glyph *g = get_glyph(f, next_cp(&p, end));
        if (g) w += g->advance;
    }
    return w;
}

int st_font_draw(st_font *f, st_canvas *c, int x, int y, const char *text, int len, uint32_t argb) {
    if (!f || !text) return x;
    const unsigned char *p = (const unsigned char *)text, *end = p + (len < 0 ? strlen(text) : (size_t)len);
    while (p < end) {
        glyph *g = get_glyph(f, next_cp(&p, end));
        if (!g) continue;
        if (g->mask) st_canvas_mask(c, x + g->xoff, y + f->ascent + g->yoff, g->mask, g->w, g->h, argb);
        x += g->advance;
    }
    return x;
}

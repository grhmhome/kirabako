/* kirabako-convert — turn ordinary assets into cartridge-ready ones.
 *
 *   image   any PNG → a five-colour indexed PNG in a chosen palette (nearest colour or brightness,
 *           optional ordered or error-diffusion dithering, optional resize)
 *   sheet   several PNGs → one sprite sheet with fixed-size cells
 *   tiled   a Tiled map (.json) → the CSV that kb.map() loads
 *   audio   a WAV file → 16-bit PCM WAV at a chosen rate, mono if asked (smaller cartridges)
 *   palette show a palette and the line to paste into manifest.json
 *
 * Everything runs on the development machine; nothing here is part of the console. */
#define _DEFAULT_SOURCE
#include "kirabako/kb_platform.h"
#include "kirabako/kirabako.h"
#include "kirabako/kb_image.h"
#include "kirabako/kb_json.h"
#include "tool_util.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ files */
/* a file as the cartridge it is in names it: my-game/assets/a.png is "assets/a.png" for kb.image */
static const char *in_cart(const char *path) {
    static char full[PATH_MAX];   /* the whole path, so it is right from inside the cartridge's folders too */
    char folder[PATH_MAX];
    const char *rel;
    return realpath(path, full) && tool_cart_of(full, folder, sizeof folder, &rel) ? rel : path;
}

static uint8_t *read_file(const char *path, size_t *len, size_t max) {
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "kirabako-convert: cannot open %s\n", path); return NULL; }
    size_t cap = 65536, n = 0;
    uint8_t *d = malloc(cap);
    while (d) {
        if (n == cap) {
            if (cap >= max) { fprintf(stderr, "kirabako-convert: %s is too large\n", path); free(d); d = NULL; break; }
            uint8_t *q = realloc(d, cap * 2);
            if (!q) { free(d); d = NULL; break; }
            d = q; cap *= 2;
        }
        size_t r = fread(d + n, 1, cap - n, f);
        if (r == 0) break;
        n += r;
    }
    fclose(f);
    if (d) *len = n;
    return d;
}
static bool write_file(const char *path, const void *d, size_t n) {
    FILE *f = fopen(path, "wb");
    if (!f) { fprintf(stderr, "kirabako-convert: cannot write %s: %s\n", path, errno == ENOENT ? "its folder does not exist" : strerror(errno)); return false; }
    bool ok = fwrite(d, 1, n, f) == n;
    if (fclose(f) != 0) ok = false;
    if (!ok) fprintf(stderr, "kirabako-convert: writing %s failed\n", path);
    return ok;
}

/* ------------------------------------------------------------------ palettes */
static bool parse_hex(const char *s, uint32_t *out) {
    while (*s == ' ' || *s == '"' || *s == '[') s++;
    if (*s == '#') s++;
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

static bool palette_from_theme(const char *name, uint32_t pal[5]) {
    int t = kb_theme_find(name);
    if (t < 0) return false;
    const kb_palette *p = kb_theme_get(t);
    for (int i = 0; i < 5; i++) pal[i] = ((uint32_t)p->colors[i].r << 16) | ((uint32_t)p->colors[i].g << 8) | p->colors[i].b;
    return true;
}

/* "Kawaii", "#112233,#445566,...", or a cartridge's manifest.json */
static bool parse_palette(const char *spec, uint32_t pal[5], char *name, size_t namecap) {
    size_t sl = strlen(spec);
    if (sl > 5 && !strcmp(spec + sl - 5, ".json")) {
        size_t len;
        uint8_t *d = read_file(spec, &len, KB_JSON_MAX_INPUT);
        if (!d) return false;
        kb_json_doc doc;
        bool ok = kb_json_parse((const char *)d, len, &doc);
        free(d);
        if (!ok) { fprintf(stderr, "kirabako-convert: %s: %s (line %d)\n", spec, doc.error, doc.error_line); kb_json_free(&doc); return false; }
        const kb_json *p = kb_json_get(doc.root, "palette");
        ok = false;
        if (p && p->type == KB_JSON_STRING) {
            ok = palette_from_theme(p->string, pal);
            snprintf(name, namecap, "%s", p->string);
        } else if (p && p->type == KB_JSON_ARRAY && p->length == 5) {
            ok = true;
            for (int i = 0; i < 5; i++) ok = ok && parse_hex(kb_json_string(kb_json_at(p, (size_t)i), ""), &pal[i]);
            snprintf(name, namecap, "%s", "the manifest's palette");
        } else if (!p) {
            ok = palette_from_theme("Kawaii", pal);
            snprintf(name, namecap, "Kawaii (the default)");
        }
        kb_json_free(&doc);
        if (!ok) fprintf(stderr, "kirabako-convert: %s: \"palette\" must be a theme name or five \"#RRGGBB\" colours\n", spec);
        return ok;
    }
    if (strchr(spec, '#') || strchr(spec, ',')) {
        char tmp[256];
        snprintf(tmp, sizeof tmp, "%s", spec);
        int n = 0;
        for (char *tok = strtok(tmp, ","); tok; tok = strtok(NULL, ",")) {
            if (n == 5 || !parse_hex(tok, &pal[n])) { n = -1; break; }
            n++;
        }
        if (n != 5) { fprintf(stderr, "kirabako-convert: palette: expected five #RRGGBB colours separated by commas\n"); return false; }
        snprintf(name, namecap, "custom");
        return true;
    }
    if (!palette_from_theme(spec, pal)) {
        fprintf(stderr, "kirabako-convert: no theme called \"%s\" (themes:", spec);
        for (int i = 0; i < kb_theme_count(); i++) fprintf(stderr, " %s", kb_theme_get(i)->name);
        fprintf(stderr, ")\n");
        return false;
    }
    snprintf(name, namecap, "%s", kb_theme_get(kb_theme_find(spec))->name);
    return true;
}

/* ------------------------------------------------------------------ image conversion */
typedef enum { MAP_NEAREST, MAP_BRIGHTNESS } map_mode;
typedef enum { DITHER_NONE, DITHER_ORDERED, DITHER_DIFFUSE } dither_mode;

typedef struct {
    uint32_t    pal[5];
    char        pal_name[64];
    map_mode    map;
    dither_mode dither;
    int         w, h;           /* resize to this (0 = keep) */
    int         alpha;          /* below this alpha a pixel is see-through */
} img_opts;

static const int BAYER4[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };

/* colour space for comparisons: nearest uses weighted RGB, brightness uses luma only */
static void target(const img_opts *o, int i, float *r, float *g, float *b) {
    if (o->map == MAP_BRIGHTNESS) { *r = *g = *b = (float)i * 255.0f / 4.0f; return; }
    *r = (float)((o->pal[i] >> 16) & 0xFF); *g = (float)((o->pal[i] >> 8) & 0xFF); *b = (float)(o->pal[i] & 0xFF);
}
static int closest(const img_opts *o, float r, float g, float b) {
    if (o->map == MAP_BRIGHTNESS) {
        float l = (r * 299.0f + g * 587.0f + b * 114.0f) / 1000.0f;
        int i = (int)floorf((l * 4.0f + 127.0f) / 255.0f);
        return i < 0 ? 0 : i > 4 ? 4 : i;
    }
    int best = 0;
    float bd = 1e30f;
    for (int i = 0; i < 5; i++) {
        float tr, tg, tb;
        target(o, i, &tr, &tg, &tb);
        float dr = r - tr, dg = g - tg, db = b - tb;
        /* a common perceptual weighting ("redmean"-like): green matters most, then blue, then red */
        float d = 2.0f * dr * dr + 4.0f * dg * dg + 3.0f * db * db;
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}

/* box-filter shrink / nearest-pixel enlarge, alpha-aware */
static uint32_t *resize(const uint32_t *src, int sw, int sh, int dw, int dh) {
    uint32_t *d = malloc((size_t)dw * (size_t)dh * sizeof *d);
    if (!d) return NULL;
    for (int y = 0; y < dh; y++)
        for (int x = 0; x < dw; x++) {
            int x0 = x * sw / dw, x1 = (x + 1) * sw / dw, y0 = y * sh / dh, y1 = (y + 1) * sh / dh;
            if (x1 <= x0) x1 = x0 + 1;
            if (y1 <= y0) y1 = y0 + 1;
            double r = 0, g = 0, b = 0, a = 0;
            int n = 0;
            for (int yy = y0; yy < y1; yy++)
                for (int xx = x0; xx < x1; xx++) {
                    uint32_t p = src[(size_t)yy * (size_t)sw + (size_t)xx];
                    double pa = (double)(p >> 24) / 255.0;
                    r += ((p >> 16) & 0xFF) * pa; g += ((p >> 8) & 0xFF) * pa; b += (p & 0xFF) * pa; a += pa;
                    n++;
                }
            uint32_t out = 0;
            if (a > 0) {
                out = ((uint32_t)(a / n * 255.0 + 0.5) << 24) | ((uint32_t)(r / a + 0.5) << 16) | ((uint32_t)(g / a + 0.5) << 8) | (uint32_t)(b / a + 0.5);
            }
            d[(size_t)y * (size_t)dw + (size_t)x] = out;
        }
    return d;
}

/* argb (w*h) → slots 0..4, or 5 for see-through. Returns true if any pixel is see-through. */
static bool quantise(const img_opts *o, const uint32_t *argb, int w, int h, uint8_t *out) {
    bool any_clear = false;
    float *err = NULL;
    if (o->dither == DITHER_DIFFUSE) err = calloc((size_t)(w + 2) * 2 * 3, sizeof *err);
    for (int y = 0; y < h; y++) {
        float *cur = err ? err + (size_t)(y & 1) * (size_t)(w + 2) * 3 : NULL;
        float *nxt = err ? err + (size_t)((y + 1) & 1) * (size_t)(w + 2) * 3 : NULL;
        if (nxt) memset(nxt, 0, (size_t)(w + 2) * 3 * sizeof *nxt);
        for (int x = 0; x < w; x++) {
            uint32_t p = argb[(size_t)y * (size_t)w + (size_t)x];
            if ((int)(p >> 24) < o->alpha) { out[(size_t)y * (size_t)w + (size_t)x] = 5; any_clear = true; continue; }
            float r = (float)((p >> 16) & 0xFF), g = (float)((p >> 8) & 0xFF), b = (float)(p & 0xFF);
            if (o->dither == DITHER_ORDERED) {
                /* push the colour by up to ±half a step before choosing (a fixed 4×4 pattern, like the console's) */
                float t = ((float)BAYER4[y & 3][x & 3] + 0.5f) / 16.0f - 0.5f;
                float spread = 255.0f / 4.0f;
                r += t * spread; g += t * spread; b += t * spread;
            } else if (cur) {
                /* carried error, kept within the colour range: a five-colour palette cannot show every hue, and
                 * unbounded error would smear far-off colours across the picture */
                r += cur[(x + 1) * 3]; g += cur[(x + 1) * 3 + 1]; b += cur[(x + 1) * 3 + 2];
                r = r < 0 ? 0 : r > 255 ? 255 : r;
                g = g < 0 ? 0 : g > 255 ? 255 : g;
                b = b < 0 ? 0 : b > 255 ? 255 : b;
            }
            int i = closest(o, r, g, b);
            out[(size_t)y * (size_t)w + (size_t)x] = (uint8_t)i;
            if (cur) {   /* Floyd–Steinberg: 7/16 right, 3/16 down-left, 5/16 down, 1/16 down-right */
                float tr, tg, tb;
                target(o, i, &tr, &tg, &tb);
                const float damp = 0.8f;   /* a little less than all of the error: calmer flat areas */
                float e[3] = { (r - tr) * damp, (g - tg) * damp, (b - tb) * damp };
                for (int c = 0; c < 3; c++) {
                    cur[(x + 2) * 3 + c] += e[c] * 7.0f / 16.0f;
                    nxt[x * 3 + c] += e[c] * 3.0f / 16.0f;
                    nxt[(x + 1) * 3 + c] += e[c] * 5.0f / 16.0f;
                    nxt[(x + 2) * 3 + c] += e[c] * 1.0f / 16.0f;
                }
            }
        }
    }
    free(err);
    return any_clear;
}

static bool load_png(const char *path, uint32_t **argb, int *w, int *h) {
    size_t len;
    uint8_t *d = read_file(path, &len, 64u << 20);
    if (!d) return false;
    char err[160];
    uint8_t *ix = NULL;
    bool ok = kb_png_decode(d, len, argb, &ix, w, h, err, sizeof err);
    free(d);
    free(ix);
    if (!ok) fprintf(stderr, "kirabako-convert: %s: %s\n", path, err);
    return ok;
}

static bool save_indexed(const char *path, const img_opts *o, const uint8_t *idx, int w, int h, bool clear) {
    uint32_t pal[6];
    memcpy(pal, o->pal, sizeof o->pal);
    if (o->map == MAP_BRIGHTNESS) for (int i = 0; i < 5; i++) { uint32_t g = (uint32_t)(i * 255 / 4); pal[i] = g << 16 | g << 8 | g; }
    pal[5] = 0xFF00FF;
    size_t n;
    uint8_t *png = kb_png_encode_indexed(idx, w, h, pal, clear ? 6 : 5, clear ? 5 : -1, &n);
    if (!png) { fprintf(stderr, "kirabako-convert: could not encode %s\n", path); return false; }
    bool ok = write_file(path, png, n);
    free(png);
    return ok;
}

static void report(const char *path, const uint8_t *idx, int w, int h) {
    long count[6] = { 0 };
    for (size_t i = 0; i < (size_t)w * (size_t)h; i++) count[idx[i] < 6 ? idx[i] : 5]++;
    printf("%s: %dx%d  slot 0:%ld 1:%ld 2:%ld 3:%ld 4:%ld  see-through:%ld\n", path, w, h, count[0], count[1], count[2], count[3],
           count[4], count[5]);
}

static int parse_size(const char *s, int *w, int *h) {
    if (sscanf(s, "%dx%d", w, h) != 2 || *w < 1 || *h < 1 || *w > KB_IMAGE_MAX_DIM || *h > KB_IMAGE_MAX_DIM) {
        fprintf(stderr, "kirabako-convert: size must look like 16x16 (1..%d)\n", KB_IMAGE_MAX_DIM);
        return -1;
    }
    return 0;
}

/* common image options; returns 1 if argv[*i] was one of them, 0 if not, -1 on error */
static int image_option(int argc, char **argv, int *i, img_opts *o) {
    const char *a = argv[*i];
    const char *v = *i + 1 < argc ? argv[*i + 1] : NULL;
    if (!strcmp(a, "--palette") || !strcmp(a, "--map") || !strcmp(a, "--dither") || !strcmp(a, "--size") || !strcmp(a, "--alpha")) {
        if (!v) { fprintf(stderr, "kirabako-convert: %s needs a value\n", a); return -1; }
        (*i)++;
        if (!strcmp(a, "--palette")) return parse_palette(v, o->pal, o->pal_name, sizeof o->pal_name) ? 1 : -1;
        if (!strcmp(a, "--map")) {
            if (!strcmp(v, "nearest")) o->map = MAP_NEAREST;
            else if (!strcmp(v, "brightness")) o->map = MAP_BRIGHTNESS;
            else { fprintf(stderr, "kirabako-convert: --map is nearest or brightness\n"); return -1; }
            return 1;
        }
        if (!strcmp(a, "--dither")) {
            if (!strcmp(v, "none")) o->dither = DITHER_NONE;
            else if (!strcmp(v, "ordered")) o->dither = DITHER_ORDERED;
            else if (!strcmp(v, "diffuse")) o->dither = DITHER_DIFFUSE;
            else { fprintf(stderr, "kirabako-convert: --dither is none, ordered or diffuse\n"); return -1; }
            return 1;
        }
        if (!strcmp(a, "--size")) return parse_size(v, &o->w, &o->h) == 0 ? 1 : -1;
        o->alpha = atoi(v);
        if (o->alpha < 0 || o->alpha > 256) { fprintf(stderr, "kirabako-convert: --alpha is 0..256\n"); return -1; }
        return 1;
    }
    return 0;
}

static void default_opts(img_opts *o) {
    memset(o, 0, sizeof *o);
    palette_from_theme("Kawaii", o->pal);
    snprintf(o->pal_name, sizeof o->pal_name, "Kawaii");
    o->alpha = 128;
}

static int cmd_image(int argc, char **argv) {
    img_opts o;
    default_opts(&o);
    const char *in = NULL, *out = NULL;
    for (int i = 2; i < argc; i++) {
        int r = image_option(argc, argv, &i, &o);
        if (r < 0) return 2;
        if (r) continue;
        if (argv[i][0] == '-') { fprintf(stderr, "kirabako-convert: unknown option %s\n", argv[i]); return 2; }
        if (!in) in = argv[i];
        else if (!out) out = argv[i];
        else { fprintf(stderr, "kirabako-convert: image takes one input and one output\n"); return 2; }
    }
    if (!in || !out) { fprintf(stderr, "usage: kirabako-convert image IN.png OUT.png [options]\n"); return 2; }
    uint32_t *px;
    int w, h;
    if (!load_png(in, &px, &w, &h)) return 1;
    if (o.w) {
        uint32_t *r = resize(px, w, h, o.w, o.h);
        free(px);
        if (!r) return 1;
        px = r; w = o.w; h = o.h;
    }
    uint8_t *idx = malloc((size_t)w * (size_t)h);
    if (!idx) { free(px); return 1; }
    bool clear = quantise(&o, px, w, h, idx);
    free(px);
    bool ok = save_indexed(out, &o, idx, w, h, clear);
    if (ok) report(out, idx, w, h);
    free(idx);
    return ok ? 0 : 1;
}

static int cmd_sheet(int argc, char **argv) {
    img_opts o;
    default_opts(&o);
    const char *out = NULL;
    int cw = 0, ch = 0, cols = 0;
    const char *ins[1024];
    int nin = 0;
    for (int i = 2; i < argc; i++) {
        int r = image_option(argc, argv, &i, &o);
        if (r < 0) return 2;
        if (r) continue;
        if (!strcmp(argv[i], "--cell") && i + 1 < argc) { if (parse_size(argv[++i], &cw, &ch)) return 2; continue; }
        if (!strcmp(argv[i], "--cols") && i + 1 < argc) { cols = atoi(argv[++i]); continue; }
        if (argv[i][0] == '-') { fprintf(stderr, "kirabako-convert: unknown option %s\n", argv[i]); return 2; }
        if (!out) out = argv[i];
        else if (nin < 1024) ins[nin++] = argv[i];
    }
    if (!out || !nin || !cw) { fprintf(stderr, "usage: kirabako-convert sheet OUT.png --cell WxH [--cols N] [options] IN.png...\n"); return 2; }
    if (cols <= 0) { cols = 1; while (cols * cols < nin) cols++; }
    int rows = (nin + cols - 1) / cols;
    int W = cols * cw, H = rows * ch;
    if (W > KB_IMAGE_MAX_DIM || H > KB_IMAGE_MAX_DIM) { fprintf(stderr, "kirabako-convert: the sheet would be %dx%d (max %d)\n", W, H, KB_IMAGE_MAX_DIM); return 1; }
    uint8_t *sheet = malloc((size_t)W * (size_t)H);
    if (!sheet) return 1;
    memset(sheet, 5, (size_t)W * (size_t)H);
    bool clear = false;
    for (int n = 0; n < nin; n++) {
        uint32_t *px;
        int w, h;
        if (!load_png(ins[n], &px, &w, &h)) { free(sheet); return 1; }
        if (o.w) {
            uint32_t *r = resize(px, w, h, o.w, o.h);
            free(px);
            if (!r) { free(sheet); return 1; }
            px = r; w = o.w; h = o.h;
        }
        if (w > cw || h > ch) {
            fprintf(stderr, "kirabako-convert: %s is %dx%d, bigger than a %dx%d cell (use --size)\n", ins[n], w, h, cw, ch);
            free(px); free(sheet);
            return 1;
        }
        uint8_t *idx = malloc((size_t)w * (size_t)h);
        if (!idx) { free(px); free(sheet); return 1; }
        quantise(&o, px, w, h, idx);
        int ox = (n % cols) * cw, oy = (n / cols) * ch;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) sheet[(size_t)(oy + y) * (size_t)W + (size_t)(ox + x)] = idx[(size_t)y * (size_t)w + (size_t)x];
        printf("  cell %d: %s\n", n, ins[n]);
        free(idx);
        free(px);
    }
    for (size_t i = 0; i < (size_t)W * (size_t)H; i++) if (sheet[i] == 5) { clear = true; break; }
    bool ok = save_indexed(out, &o, sheet, W, H, clear);
    if (ok) {
        report(out, sheet, W, H);
        printf("load it with kb.sheet(\"%s\", %d, %d)\n", in_cart(out), cw, ch);
    }
    free(sheet);
    return ok ? 0 : 1;
}

/* ------------------------------------------------------------------ Tiled maps */
static int cmd_tiled(int argc, char **argv) {
    const char *in = NULL, *out = NULL, *layer = NULL;
    for (int i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "--layer") && i + 1 < argc) layer = argv[++i];
        else if (argv[i][0] == '-') { fprintf(stderr, "kirabako-convert: unknown option %s\n", argv[i]); return 2; }
        else if (!in) in = argv[i];
        else if (!out) out = argv[i];
    }
    if (!in || !out) { fprintf(stderr, "usage: kirabako-convert tiled MAP.json OUT.csv [--layer NAME]\n"); return 2; }
    size_t len;
    uint8_t *d = read_file(in, &len, KB_JSON_MAX_INPUT);
    if (!d) return 1;
    kb_json_doc doc;
    bool ok = kb_json_parse((const char *)d, len, &doc);
    free(d);
    if (!ok) {
        fprintf(stderr, "kirabako-convert: %s: %s (line %d)%s\n", in, doc.error, doc.error_line,
                len >= KB_JSON_MAX_INPUT ? " — maps up to 1 MB" : "");
        kb_json_free(&doc);
        return 1;
    }
    int rc = 1;
    const kb_json *root = doc.root;
    if (kb_json_bool(kb_json_get(root, "infinite"), false)) {
        fprintf(stderr, "kirabako-convert: %s is an infinite map; turn off Map > Map Properties > Infinite in Tiled\n", in);
        goto done;
    }
    long firstgid = 1;
    const kb_json *ts = kb_json_get(root, "tilesets");
    if (ts && ts->type == KB_JSON_ARRAY && ts->length > 0) {
        firstgid = (long)kb_json_number(kb_json_get(kb_json_at(ts, 0), "firstgid"), 1);
        if (ts->length > 1) printf("note: %zu tilesets; tile numbers count from the first one's firstgid (%ld)\n", ts->length, firstgid);
    }
    const kb_json *layers = kb_json_get(root, "layers"), *L = NULL;
    for (size_t i = 0; layers && i < layers->length; i++) {
        const kb_json *l = kb_json_at(layers, i);
        if (strcmp(kb_json_string(kb_json_get(l, "type"), ""), "tilelayer")) continue;
        if (!layer || !strcmp(kb_json_string(kb_json_get(l, "name"), ""), layer)) { L = l; break; }
    }
    if (!L) { fprintf(stderr, "kirabako-convert: %s has no tile layer%s%s\n", in, layer ? " called " : "", layer ? layer : ""); goto done; }
    const kb_json *data = kb_json_get(L, "data");
    int w = (int)kb_json_number(kb_json_get(L, "width"), 0), h = (int)kb_json_number(kb_json_get(L, "height"), 0);
    if (strcmp(kb_json_string(kb_json_get(L, "encoding"), "csv"), "csv") || !data || data->type != KB_JSON_ARRAY) {
        fprintf(stderr, "kirabako-convert: save the map with Tile Layer Format \"CSV\" (not Base64) in Tiled\n");
        goto done;
    }
    if (w < 1 || h < 1 || w > 1024 || h > 1024 || data->length != (size_t)w * (size_t)h) {
        fprintf(stderr, "kirabako-convert: layer size %dx%d does not match its data (%zu cells; maps up to 1024x1024)\n", w, h, data->length);
        goto done;
    }
    /* the header names the input file without its folder, so its length is bounded */
    const char *in_base = strrchr(in, '/') ? strrchr(in, '/') + 1 : in;
    char header[256];
    int hl = snprintf(header, sizeof header, "# from %.100s, layer \"%.60s\" (%dx%d)\n", in_base,
                      kb_json_string(kb_json_get(L, "name"), ""), w, h);
    if (hl < 0 || hl >= (int)sizeof header) goto done;
    /* every cell is at most 5 characters plus a separator ("1023," or "-1,"), every row ends in a new line */
    size_t cap = (size_t)hl + (size_t)w * (size_t)h * 6 + (size_t)h + 1, n = 0;
    char *csv = malloc(cap);
    if (!csv) goto done;
    memcpy(csv, header, (size_t)hl);
    n = (size_t)hl;
    long flipped = 0, big = 0;
    const kb_json *c = data->child;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++, c = c->next) {
            double g = kb_json_number(c, 0);
            uint32_t gid = g < 0 || g > 4294967295.0 ? 0 : (uint32_t)g;
            if (gid & 0xE0000000u) { flipped++; gid &= 0x1FFFFFFFu; }
            long t = gid == 0 ? -1 : (long)gid - firstgid;
            if (t > 1023) { big++; t = -1; }
            int k = snprintf(csv + n, cap - n, x ? ",%ld" : "%ld", t);
            if (k < 0 || (size_t)k >= cap - n) { free(csv); goto done; }   /* cannot happen with the size above */
            n += (size_t)k;
        }
        csv[n++] = '\n';
    }
    if (flipped) printf("note: %ld flipped or rotated tiles were stored unflipped (the console's maps do not flip tiles)\n", flipped);
    if (big) printf("note: %ld tiles numbered above 1023 were left empty\n", big);
    if (write_file(out, csv, n)) {
        printf("%s: %dx%d cells; load it with kb.map(\"%s\", %d, %d)\n", out, w, h, in_cart(out),
               (int)kb_json_number(kb_json_get(root, "tilewidth"), 8), (int)kb_json_number(kb_json_get(root, "tileheight"), 8));
        rc = 0;
    }
    free(csv);
done:
    kb_json_free(&doc);
    return rc;
}

/* ------------------------------------------------------------------ audio */
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static int cmd_audio(int argc, char **argv) {
    const char *in = NULL, *out = NULL;
    int rate = 0;
    bool mono = false;
    double gain = 1.0;
    for (int i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "--rate") && i + 1 < argc) rate = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--mono")) mono = true;
        else if (!strcmp(argv[i], "--gain") && i + 1 < argc) gain = atof(argv[++i]);
        else if (argv[i][0] == '-') { fprintf(stderr, "kirabako-convert: unknown option %s\n", argv[i]); return 2; }
        else if (!in) in = argv[i];
        else if (!out) out = argv[i];
    }
    if (!in || !out) { fprintf(stderr, "usage: kirabako-convert audio IN.wav OUT.wav [--rate HZ] [--mono] [--gain X]\n"); return 2; }
    if (rate && (rate < 4000 || rate > 48000)) { fprintf(stderr, "kirabako-convert: --rate is 4000..48000\n"); return 2; }
    if (!(gain > 0 && gain <= 16)) { fprintf(stderr, "kirabako-convert: --gain is above 0, up to 16\n"); return 2; }
    size_t len;
    uint8_t *d = read_file(in, &len, 256u << 20);
    if (!d) return 1;
    int rc = 1;
    if (len < 12 || memcmp(d, "RIFF", 4) || memcmp(d + 8, "WAVE", 4)) { fprintf(stderr, "kirabako-convert: %s is not a WAV file\n", in); goto done; }
    int fmt = 0, ch = 0, bits = 0;
    uint32_t srate = 0;
    const uint8_t *pcm = NULL;
    size_t pcm_len = 0;
    for (size_t p = 12; p + 8 <= len;) {
        uint32_t cl = le32(d + p + 4);
        if (cl > len - p - 8) cl = (uint32_t)(len - p - 8);
        if (!memcmp(d + p, "fmt ", 4) && cl >= 16) {
            fmt = le16(d + p + 8); ch = le16(d + p + 10); srate = le32(d + p + 12); bits = le16(d + p + 22);
            if (fmt == 0xFFFE && cl >= 26) fmt = le16(d + p + 32);   /* WAVE_FORMAT_EXTENSIBLE: the sub-format */
        } else if (!memcmp(d + p, "data", 4)) { pcm = d + p + 8; pcm_len = cl; }
        p += 8 + (size_t)cl + (cl & 1);
    }
    bool okfmt = (fmt == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32)) || (fmt == 3 && bits == 32);
    if (!pcm || !okfmt || ch < 1 || ch > 8 || srate < 1000 || srate > 384000) {
        fprintf(stderr, "kirabako-convert: %s: only PCM (8/16/24/32-bit) or 32-bit float WAV, 1..8 channels\n", in);
        goto done;
    }
    int bps = bits / 8;
    size_t frames = pcm_len / (size_t)(bps * ch);
    int och = mono || ch == 1 ? 1 : 2;
    if (!rate) rate = (int)srate;
    /* to float frames (channels beyond two are folded into left/right) */
    float *src = malloc(frames * 2 * sizeof *src);
    if (!src) goto done;
    for (size_t f = 0; f < frames; f++) {
        float acc[2] = { 0, 0 };
        for (int c = 0; c < ch; c++) {
            const uint8_t *s = pcm + (f * (size_t)ch + (size_t)c) * (size_t)bps;
            float v;
            if (fmt == 3) { uint32_t u = le32(s); float fv; memcpy(&fv, &u, 4); v = fv; }
            else if (bits == 8) v = ((float)s[0] - 128.0f) / 128.0f;
            else if (bits == 16) v = (float)(int16_t)le16(s) / 32768.0f;
            else if (bits == 24) v = (float)((int32_t)((uint32_t)s[0] << 8 | (uint32_t)s[1] << 16 | (uint32_t)s[2] << 24) >> 8) / 8388608.0f;
            else v = (float)(int32_t)le32(s) / 2147483648.0f;
            acc[ch == 1 ? 0 : (c & 1)] += v;
        }
        if (ch == 1) acc[1] = acc[0];
        else if (ch > 2) { acc[0] /= (float)((ch + 1) / 2); acc[1] /= (float)(ch / 2); }
        src[f * 2] = acc[0]; src[f * 2 + 1] = acc[1];
    }
    /* linear resampling (a simple low-pass by averaging when shrinking a lot) */
    size_t oframes = (size_t)((double)frames * rate / srate);
    size_t bytes = 44 + oframes * (size_t)och * 2;
    uint8_t *o = malloc(bytes);
    if (!o) { free(src); goto done; }
    double step = (double)srate / rate;
    int taps = step > 1.5 ? (int)step : 1;
    long clipped = 0;
    for (size_t f = 0; f < oframes; f++) {
        double pos = (double)f * step;
        float s[2] = { 0, 0 };
        for (int t = 0; t < taps; t++) {
            double pp = pos + t - (taps - 1) * 0.5;
            if (pp < 0) pp = 0;
            size_t i0 = (size_t)pp;
            if (i0 >= frames) i0 = frames - 1;
            size_t i1 = i0 + 1 < frames ? i0 + 1 : i0;
            float fr = (float)(pp - (double)i0);
            for (int c = 0; c < 2; c++) s[c] += src[i0 * 2 + c] + (src[i1 * 2 + c] - src[i0 * 2 + c]) * fr;
        }
        for (int c = 0; c < 2; c++) s[c] = s[c] / (float)taps * (float)gain;
        float outv[2] = { s[0], s[1] };
        if (och == 1) outv[0] = (s[0] + s[1]) * 0.5f;
        for (int c = 0; c < och; c++) {
            float v = outv[c];
            if (v > 1.0f) { v = 1.0f; clipped++; }
            if (v < -1.0f) { v = -1.0f; clipped++; }
            int16_t q = (int16_t)lrintf(v * 32767.0f);
            uint8_t *dst = o + 44 + (f * (size_t)och + (size_t)c) * 2;
            dst[0] = (uint8_t)q; dst[1] = (uint8_t)((uint16_t)q >> 8);
        }
    }
    free(src);
    uint32_t dlen = (uint32_t)(oframes * (size_t)och * 2);
    memcpy(o, "RIFF", 4);
    uint32_t v32 = 36 + dlen;
    for (int k = 0; k < 4; k++) o[4 + k] = (uint8_t)(v32 >> (8 * k));
    memcpy(o + 8, "WAVEfmt ", 8);
    const uint32_t f16 = 16, br = (uint32_t)rate * (uint32_t)och * 2;
    for (int k = 0; k < 4; k++) o[16 + k] = (uint8_t)(f16 >> (8 * k));
    o[20] = 1; o[21] = 0; o[22] = (uint8_t)och; o[23] = 0;
    for (int k = 0; k < 4; k++) o[24 + k] = (uint8_t)((uint32_t)rate >> (8 * k));
    for (int k = 0; k < 4; k++) o[28 + k] = (uint8_t)(br >> (8 * k));
    o[32] = (uint8_t)(och * 2); o[33] = 0; o[34] = 16; o[35] = 0;
    memcpy(o + 36, "data", 4);
    for (int k = 0; k < 4; k++) o[40 + k] = (uint8_t)(dlen >> (8 * k));
    if (write_file(out, o, bytes)) {
        printf("%s: %d Hz, %s, 16-bit, %.2f s, %zu KB (was %zu KB)%s\n", out, rate, och == 1 ? "mono" : "stereo",
               (double)oframes / rate, bytes / 1024, len / 1024, clipped ? " — some samples clipped, try a lower --gain" : "");
        rc = 0;
    }
    free(o);
done:
    free(d);
    return rc;
}

/* ------------------------------------------------------------------ palette */
static int cmd_palette(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: kirabako-convert palette NAME | \"#RRGGBB,...\" | manifest.json\n"); return 2; }
    uint32_t pal[5];
    char name[64];
    if (!parse_palette(argv[2], pal, name, sizeof name)) return 1;
    printf("%s\n", name);
    for (int i = 0; i < 5; i++) {
        int r = (int)(pal[i] >> 16), g = (int)(pal[i] >> 8 & 0xFF), b = (int)(pal[i] & 0xFF);
        printf("  slot %d  #%06x  brightness %3d\n", i, pal[i], (r * 299 + g * 587 + b * 114) / 1000);
    }
    printf("\"palette\": [\"#%06x\", \"#%06x\", \"#%06x\", \"#%06x\", \"#%06x\"]\n", pal[0], pal[1], pal[2], pal[3], pal[4]);
    return 0;
}

static void usage(void) {
    puts("kirabako-convert " KB_VERSION_STRING " — make assets cartridge-ready\n"
         "\n"
         "  kirabako-convert image IN.png OUT.png [options]\n"
         "  kirabako-convert sheet OUT.png --cell WxH [--cols N] [options] IN.png...\n"
         "  kirabako-convert tiled MAP.json OUT.csv [--layer NAME]\n"
         "  kirabako-convert audio IN.wav OUT.wav [--rate HZ] [--mono] [--gain X]\n"
         "  kirabako-convert palette NAME | \"#RRGGBB,...\" | manifest.json\n"
         "\n"
         "image / sheet options:\n"
         "  --palette P      a theme name (default Kawaii), five colours \"#1a1c2c,#3b5d38,...\", or a manifest.json\n"
         "  --map M          nearest (closest palette colour, default) or brightness (dark→light slots, any palette)\n"
         "  --dither D       none (default), ordered (4x4 pattern, the console's look) or diffuse (error diffusion)\n"
         "  --size WxH       resize first (averaging when shrinking)\n"
         "  --alpha N        pixels with alpha below N become see-through (default 128)\n"
         "\n"
         "Output pictures are indexed PNGs whose entries 0-4 are the palette slots, so they load exactly.");
}

int main(int argc, char **argv) {
    kb_platform_args(&argc, &argv);
    if (argc < 2 || !strcmp(argv[1], "--help") || !strcmp(argv[1], "-h")) { usage(); return argc < 2 ? 2 : 0; }
    if (!strcmp(argv[1], "image")) return cmd_image(argc, argv);
    if (!strcmp(argv[1], "sheet")) return cmd_sheet(argc, argv);
    if (!strcmp(argv[1], "tiled")) return cmd_tiled(argc, argv);
    if (!strcmp(argv[1], "audio")) return cmd_audio(argc, argv);
    if (!strcmp(argv[1], "palette")) return cmd_palette(argc, argv);
    fprintf(stderr, "kirabako-convert: unknown command %s (try --help)\n", argv[1]);
    return 2;
}

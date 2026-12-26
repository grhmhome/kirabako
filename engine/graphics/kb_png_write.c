/* Kirabako — writing pictures: zlib deflate (LZ77 + the fixed Huffman code) and indexed PNG files.
 * Used by the SDK tools (kirabako-convert, kirabako-new) and screenshots. Output is plain, valid PNG that any
 * art program opens; the five palette entries come first so the file loads with exact slots. */
#include "kirabako/kb_image.h"

#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ bit output (LSB first, as deflate wants) */
typedef struct { uint8_t *p; size_t n, cap; uint32_t acc; int nbits; bool oom; } bitw;

static void put_byte(bitw *b, uint8_t v) {
    if (b->oom) return;
    if (b->n == b->cap) {
        size_t nc = b->cap ? b->cap * 2 : 4096;
        uint8_t *q = realloc(b->p, nc);
        if (!q) { b->oom = true; return; }
        b->p = q; b->cap = nc;
    }
    b->p[b->n++] = v;
}
static void put_bits(bitw *b, uint32_t v, int n) {   /* n <= 24 */
    b->acc |= v << b->nbits;
    b->nbits += n;
    while (b->nbits >= 8) { put_byte(b, (uint8_t)b->acc); b->acc >>= 8; b->nbits -= 8; }
}
static void flush_bits(bitw *b) { if (b->nbits > 0) put_byte(b, (uint8_t)b->acc); b->acc = 0; b->nbits = 0; }
/* Huffman codes are defined most-significant bit first */
static void put_code(bitw *b, uint32_t code, int len) {
    uint32_t r = 0;
    for (int i = 0; i < len; i++) r |= ((code >> i) & 1u) << (len - 1 - i);
    put_bits(b, r, len);
}

/* the fixed literal/length code (RFC 1951 §3.2.6) */
static void put_sym(bitw *b, int s) {
    if (s < 144) put_code(b, 0x30u + (uint32_t)s, 8);
    else if (s < 256) put_code(b, 0x190u + (uint32_t)(s - 144), 9);
    else if (s < 280) put_code(b, (uint32_t)(s - 256), 7);
    else put_code(b, 0xC0u + (uint32_t)(s - 280), 8);
}

static const uint16_t LBASE[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
static const uint8_t LEXT[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
static const uint16_t DBASE[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
static const uint8_t DEXT[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

static void put_match(bitw *b, int len, int dist) {
    int li = 28;
    while (LBASE[li] > len) li--;
    put_sym(b, 257 + li);
    if (LEXT[li]) put_bits(b, (uint32_t)(len - LBASE[li]), LEXT[li]);
    int di = 29;
    while (DBASE[di] > dist) di--;
    put_code(b, (uint32_t)di, 5);
    if (DEXT[di]) put_bits(b, (uint32_t)(dist - DBASE[di]), DEXT[di]);
}

#define WIN 32768
#define HBITS 15
#define MAXCHAIN 48

uint8_t *kb_deflate_zlib(const uint8_t *in, size_t len, size_t *out_len) {
    if (out_len) *out_len = 0;
    bitw b;
    memset(&b, 0, sizeof b);
    int32_t *head = malloc(sizeof(int32_t) << HBITS);
    int32_t *prev = malloc(sizeof(int32_t) * WIN);
    if (!head || !prev) { free(head); free(prev); return NULL; }
    for (int i = 0; i < (1 << HBITS); i++) head[i] = -1;
    put_byte(&b, 0x78); put_byte(&b, 0x9C);          /* zlib: deflate, 32 KB window, (0x789C % 31 == 0) */
    put_bits(&b, 1, 1);                              /* BFINAL */
    put_bits(&b, 1, 2);                              /* BTYPE 01: fixed Huffman */
    size_t i = 0;
    while (i < len) {
        int best = 0, bdist = 0;
        if (i + 3 <= len) {
            uint32_t h = ((uint32_t)in[i] * 506832829u ^ (uint32_t)in[i + 1] * 2654435761u ^ (uint32_t)in[i + 2] * 40503u) >> (32 - HBITS);
            int32_t cand = head[h];
            size_t maxlen = len - i < 258 ? len - i : 258;
            for (int chain = 0; cand >= 0 && chain < MAXCHAIN; chain++) {
                size_t d = i - (size_t)cand;
                if (d > WIN - 1) break;
                if (in[cand + best] == in[i + best]) {
                    size_t l = 0;
                    while (l < maxlen && in[cand + l] == in[i + l]) l++;
                    if ((int)l > best) { best = (int)l; bdist = (int)d; if (l == maxlen) break; }
                }
                cand = prev[cand % WIN];
            }
            prev[i % WIN] = head[h];
            head[h] = (int32_t)i;
        }
        if (best >= 3) {
            put_match(&b, best, bdist);
            /* hash the bytes the match covered, so later matches can find them */
            for (size_t k = i + 1; k < i + (size_t)best && k + 3 <= len; k++) {
                uint32_t h = ((uint32_t)in[k] * 506832829u ^ (uint32_t)in[k + 1] * 2654435761u ^ (uint32_t)in[k + 2] * 40503u) >> (32 - HBITS);
                prev[k % WIN] = head[h];
                head[h] = (int32_t)k;
            }
            i += (size_t)best;
        } else {
            put_sym(&b, in[i]);
            i++;
        }
    }
    put_sym(&b, 256);
    flush_bits(&b);
    uint32_t s1 = 1, s2 = 0;                          /* Adler-32 */
    for (size_t k = 0; k < len; k++) { s1 = (s1 + in[k]) % 65521u; s2 = (s2 + s1) % 65521u; }
    uint32_t ad = (s2 << 16) | s1;
    for (int k = 3; k >= 0; k--) put_byte(&b, (uint8_t)(ad >> (k * 8)));
    free(head);
    free(prev);
    if (b.oom) { free(b.p); return NULL; }
    if (out_len) *out_len = b.n;
    return b.p;
}

/* ------------------------------------------------------------------ PNG */
static uint32_t crc_tab[256];
static void crc_setup(void) {
    if (crc_tab[1]) return;
    for (uint32_t n = 0; n < 256; n++) {
        uint32_t c = n;
        for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        crc_tab[n] = c;
    }
}
static uint32_t crc_of(const uint8_t *p, size_t n, uint32_t c) {
    for (size_t i = 0; i < n; i++) c = crc_tab[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    return c;
}

typedef struct { uint8_t *p; size_t n, cap; bool oom; } buf;
static void bput(buf *o, const void *d, size_t n) {
    if (o->oom) return;
    if (o->n + n > o->cap) {
        size_t nc = o->cap ? o->cap : 1024;
        while (nc < o->n + n) nc *= 2;
        uint8_t *q = realloc(o->p, nc);
        if (!q) { o->oom = true; return; }
        o->p = q; o->cap = nc;
    }
    memcpy(o->p + o->n, d, n);
    o->n += n;
}
static void bput32(buf *o, uint32_t v) { uint8_t b[4] = { (uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v }; bput(o, b, 4); }
static void chunk(buf *o, const char *type, const uint8_t *data, size_t n) {
    bput32(o, (uint32_t)n);
    bput(o, type, 4);
    if (n) bput(o, data, n);
    uint32_t c = crc_of((const uint8_t *)type, 4, 0xFFFFFFFFu);
    c = crc_of(data, n, c) ^ 0xFFFFFFFFu;
    bput32(o, c);
}

uint8_t *kb_png_encode_indexed(const uint8_t *idx, int w, int h, const uint32_t *pal, int npal, int transparent,
                               size_t *out_len) {
    if (out_len) *out_len = 0;
    if (!idx || !pal || w <= 0 || h <= 0 || w > KB_IMAGE_MAX_DIM || h > KB_IMAGE_MAX_DIM || npal < 1 || npal > 256) return NULL;
    for (size_t i = 0; i < (size_t)w * (size_t)h; i++) if (idx[i] >= npal) return NULL;
    crc_setup();
    /* scanlines with filter 0 (palette images compress best unfiltered) */
    size_t row = (size_t)w + 1, rawn = row * (size_t)h;
    uint8_t *raw = malloc(rawn);
    if (!raw) return NULL;
    for (int y = 0; y < h; y++) {
        raw[(size_t)y * row] = 0;
        memcpy(raw + (size_t)y * row + 1, idx + (size_t)y * (size_t)w, (size_t)w);
    }
    size_t zn;
    uint8_t *z = kb_deflate_zlib(raw, rawn, &zn);
    free(raw);
    if (!z) return NULL;
    buf o;
    memset(&o, 0, sizeof o);
    static const uint8_t SIG[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
    bput(&o, SIG, 8);
    uint8_t ihdr[13] = { (uint8_t)(w >> 24), (uint8_t)(w >> 16), (uint8_t)(w >> 8), (uint8_t)w,
                         (uint8_t)(h >> 24), (uint8_t)(h >> 16), (uint8_t)(h >> 8), (uint8_t)h, 8, 3, 0, 0, 0 };
    chunk(&o, "IHDR", ihdr, 13);
    uint8_t plte[768];
    for (int i = 0; i < npal; i++) {
        plte[i * 3] = (uint8_t)(pal[i] >> 16); plte[i * 3 + 1] = (uint8_t)(pal[i] >> 8); plte[i * 3 + 2] = (uint8_t)pal[i];
    }
    chunk(&o, "PLTE", plte, (size_t)npal * 3);
    if (transparent >= 0 && transparent < npal) {
        uint8_t trns[256];
        for (int i = 0; i <= transparent; i++) trns[i] = i == transparent ? 0 : 255;
        chunk(&o, "tRNS", trns, (size_t)transparent + 1);
    }
    chunk(&o, "IDAT", z, zn);
    chunk(&o, "IEND", NULL, 0);
    free(z);
    if (o.oom) { free(o.p); return NULL; }
    if (out_len) *out_len = o.n;
    return o.p;
}

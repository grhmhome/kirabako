/* PNG decoding (with an original inflate implementation) and five-colour conversion. See kb_image.h. */
#include "kirabako/kb_image.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ inflate (RFC 1950/1951) */
typedef struct bits {
    const uint8_t *in;
    size_t inlen, pos;
    uint32_t buf;
    int cnt;
    uint8_t *out;
    size_t outcap, outpos;
} bits;

static int getbits(bits *b, int n, uint32_t *v) {
    while (b->cnt < n) {
        if (b->pos >= b->inlen) return 0;
        b->buf |= (uint32_t)b->in[b->pos++] << b->cnt;
        b->cnt += 8;
    }
    *v = b->buf & ((1u << n) - 1u);
    b->buf >>= n;
    b->cnt -= n;
    return 1;
}

typedef struct huff { short count[16]; short symbol[320]; } huff;

/* canonical Huffman table from code lengths; returns 0 on an over-subscribed set */
static int build(huff *h, const uint8_t *lens, int n) {
    memset(h->count, 0, sizeof h->count);
    for (int s = 0; s < n; s++) h->count[lens[s]]++;
    if (h->count[0] == n) return 1;   /* no codes: allowed (decoding will then fail if used) */
    int left = 1;
    for (int l = 1; l < 16; l++) { left <<= 1; left -= h->count[l]; if (left < 0) return 0; }
    short offs[16];
    offs[1] = 0;
    for (int l = 1; l < 15; l++) offs[l + 1] = (short)(offs[l] + h->count[l]);
    for (int s = 0; s < n; s++) if (lens[s]) h->symbol[offs[lens[s]]++] = (short)s;
    return 1;
}

static int decode(bits *b, const huff *h) {
    int code = 0, first = 0, index = 0;
    for (int l = 1; l < 16; l++) {
        uint32_t bit;
        if (!getbits(b, 1, &bit)) return -1;
        code |= (int)bit;
        int count = h->count[l];
        if (code - count < first) return h->symbol[index + (code - first)];
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    return -1;
}

static const short LBASE[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
static const short LEXT[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
static const short DBASE[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
static const short DEXT[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

static int codes(bits *b, const huff *lit, const huff *dist) {
    for (;;) {
        int sym = decode(b, lit);
        if (sym < 0) return 0;
        if (sym < 256) {
            if (b->outpos >= b->outcap) return 0;
            b->out[b->outpos++] = (uint8_t)sym;
        } else if (sym == 256) return 1;
        else {
            sym -= 257;
            if (sym >= 29) return 0;
            uint32_t e;
            if (!getbits(b, LEXT[sym], &e)) return 0;
            size_t len = (size_t)LBASE[sym] + e;
            int ds = decode(b, dist);
            if (ds < 0 || ds >= 30) return 0;
            if (!getbits(b, DEXT[ds], &e)) return 0;
            size_t d = (size_t)DBASE[ds] + e;
            if (d > b->outpos || len > b->outcap - b->outpos) return 0;
            for (size_t i = 0; i < len; i++, b->outpos++) b->out[b->outpos] = b->out[b->outpos - d];
        }
    }
}

static int fixed_block(bits *b) {
    static huff lit, dist;
    static int ready;
    if (!ready) {
        uint8_t l[288];
        for (int i = 0; i < 144; i++) l[i] = 8;
        for (int i = 144; i < 256; i++) l[i] = 9;
        for (int i = 256; i < 280; i++) l[i] = 7;
        for (int i = 280; i < 288; i++) l[i] = 8;
        build(&lit, l, 288);
        for (int i = 0; i < 30; i++) l[i] = 5;
        build(&dist, l, 30);
        ready = 1;
    }
    return codes(b, &lit, &dist);
}

static int dynamic_block(bits *b) {
    static const uint8_t ORDER[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
    uint32_t hlit, hdist, hclen;
    if (!getbits(b, 5, &hlit) || !getbits(b, 5, &hdist) || !getbits(b, 4, &hclen)) return 0;
    hlit += 257; hdist += 1; hclen += 4;
    if (hlit > 286 || hdist > 30) return 0;
    uint8_t lens[320];
    memset(lens, 0, sizeof lens);
    for (uint32_t i = 0; i < hclen; i++) { uint32_t v; if (!getbits(b, 3, &v)) return 0; lens[ORDER[i]] = (uint8_t)v; }
    huff lencode, lit, dist;
    if (!build(&lencode, lens, 19)) return 0;
    uint32_t n = 0;
    memset(lens, 0, sizeof lens);
    while (n < hlit + hdist) {
        int sym = decode(b, &lencode);
        if (sym < 0) return 0;
        if (sym < 16) { lens[n++] = (uint8_t)sym; continue; }
        uint32_t rep, v;
        uint8_t val = 0;
        if (sym == 16) { if (n == 0) return 0; val = lens[n - 1]; if (!getbits(b, 2, &v)) return 0; rep = 3 + v; }
        else if (sym == 17) { if (!getbits(b, 3, &v)) return 0; rep = 3 + v; }
        else { if (!getbits(b, 7, &v)) return 0; rep = 11 + v; }
        if (n + rep > hlit + hdist) return 0;
        while (rep--) lens[n++] = val;
    }
    if (lens[256] == 0) return 0;   /* no end-of-block code */
    if (!build(&lit, lens, (int)hlit) || !build(&dist, lens + hlit, (int)hdist)) return 0;
    return codes(b, &lit, &dist);
}

bool kb_inflate_zlib(const uint8_t *in, size_t inlen, uint8_t *out, size_t outcap, size_t *outlen) {
    if (!in || inlen < 6 || !out) return false;
    uint8_t cmf = in[0], flg = in[1];
    if ((cmf & 0x0F) != 8 || (cmf >> 4) > 7 || ((cmf << 8) | flg) % 31 != 0 || (flg & 0x20)) return false;
    bits b = { in, inlen - 4, 2, 0, 0, out, outcap, 0 };
    uint32_t last;
    do {
        uint32_t type;
        if (!getbits(&b, 1, &last) || !getbits(&b, 2, &type)) return false;
        if (type == 0) {
            b.buf = 0; b.cnt = 0;   /* to a byte boundary */
            if (b.pos + 4 > b.inlen) return false;
            size_t len = (size_t)b.in[b.pos] | ((size_t)b.in[b.pos + 1] << 8);
            size_t nlen = (size_t)b.in[b.pos + 2] | ((size_t)b.in[b.pos + 3] << 8);
            b.pos += 4;
            if ((len ^ 0xFFFF) != nlen || b.pos + len > b.inlen || len > b.outcap - b.outpos) return false;
            memcpy(b.out + b.outpos, b.in + b.pos, len);
            b.pos += len;
            b.outpos += len;
        } else if (type == 1) { if (!fixed_block(&b)) return false; }
        else if (type == 2) { if (!dynamic_block(&b)) return false; }
        else return false;
    } while (!last);
    /* Adler-32 of the output must match the trailer */
    uint32_t a = 1, s2 = 0;
    for (size_t i = 0; i < b.outpos; i++) { a = (a + out[i]) % 65521u; s2 = (s2 + a) % 65521u; }
    const uint8_t *t = in + inlen - 4;
    uint32_t want = ((uint32_t)t[0] << 24) | ((uint32_t)t[1] << 16) | ((uint32_t)t[2] << 8) | t[3];
    if (((s2 << 16) | a) != want) return false;
    if (outlen) *outlen = b.outpos;
    return true;
}

/* ------------------------------------------------------------------ PNG */
static uint32_t rd32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }

static uint32_t crc_table[256];
static void crc_init(void) {
    if (crc_table[1]) return;
    for (uint32_t n = 0; n < 256; n++) {
        uint32_t c = n;
        for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        crc_table[n] = c;
    }
}
static uint32_t crc(const uint8_t *p, size_t n) {
    crc_init();
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) c = crc_table[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

static bool perr(char *err, size_t n, const char *m) { if (err && n) snprintf(err, n, "%s", m); return false; }

static uint8_t paeth(int a, int b, int c) {
    int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    return (uint8_t)(pa <= pb && pa <= pc ? a : pb <= pc ? b : c);
}

bool kb_png_decode(const uint8_t *d, size_t len, uint32_t **argb_out, uint8_t **index_out, int *wo, int *ho, char *err, size_t errlen) {
    static const uint8_t SIG[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    if (argb_out) *argb_out = NULL;
    if (index_out) *index_out = NULL;
    if (!d || len < 8 + 25 || memcmp(d, SIG, 8)) return perr(err, errlen, "not a PNG file");
    size_t pos = 8;
    uint32_t w = 0, h = 0;
    int depth = 0, ctype = -1, interlace = 0;
    uint32_t pal[256];
    int npal = 0;
    bool trns = false;
    int trns_grey = -1, trns_r = -1, trns_g = -1, trns_b = -1;
    for (int i = 0; i < 256; i++) pal[i] = 0xFF000000u;
    uint8_t *idat = NULL;
    size_t idat_len = 0;
    bool seen_end = false, ok = false;
    while (pos + 12 <= len) {
        uint32_t clen = rd32(d + pos);
        if (clen > len - pos - 12) { perr(err, errlen, "truncated chunk"); goto done; }
        const uint8_t *type = d + pos + 4, *cd = d + pos + 8;
        if (crc(type, clen + 4) != rd32(cd + clen)) { perr(err, errlen, "chunk checksum mismatch"); goto done; }
        if (!memcmp(type, "IHDR", 4)) {
            if (clen != 13 || ctype != -1) { perr(err, errlen, "bad header"); goto done; }
            w = rd32(cd); h = rd32(cd + 4); depth = cd[8]; ctype = cd[9]; interlace = cd[12];
            if (cd[10] != 0 || cd[11] != 0) { perr(err, errlen, "unknown compression"); goto done; }
            if (w == 0 || h == 0 || w > KB_IMAGE_MAX_DIM || h > KB_IMAGE_MAX_DIM || (size_t)w * h > KB_IMAGE_MAX_PIXELS) { perr(err, errlen, "image too large"); goto done; }
            bool okdepth = (ctype == 0 && (depth == 1 || depth == 2 || depth == 4 || depth == 8 || depth == 16)) ||
                           (ctype == 3 && (depth == 1 || depth == 2 || depth == 4 || depth == 8)) ||
                           ((ctype == 2 || ctype == 4 || ctype == 6) && (depth == 8 || depth == 16));
            if (!okdepth) { perr(err, errlen, "unsupported colour type/depth"); goto done; }
            if (interlace > 1) { perr(err, errlen, "bad interlace"); goto done; }
        } else if (ctype == -1) { perr(err, errlen, "missing header"); goto done; }
        else if (!memcmp(type, "PLTE", 4)) {
            if (clen % 3 || clen / 3 > 256 || clen == 0) { perr(err, errlen, "bad palette"); goto done; }
            npal = (int)(clen / 3);
            for (int i = 0; i < npal; i++) pal[i] = 0xFF000000u | ((uint32_t)cd[i * 3] << 16) | ((uint32_t)cd[i * 3 + 1] << 8) | cd[i * 3 + 2];
        } else if (!memcmp(type, "tRNS", 4)) {
            trns = true;
            if (ctype == 3) { for (uint32_t i = 0; i < clen && i < 256; i++) pal[i] = (pal[i] & 0x00FFFFFFu) | ((uint32_t)cd[i] << 24); }
            else if (ctype == 0 && clen >= 2) trns_grey = (cd[0] << 8) | cd[1];
            else if (ctype == 2 && clen >= 6) { trns_r = (cd[0] << 8) | cd[1]; trns_g = (cd[2] << 8) | cd[3]; trns_b = (cd[4] << 8) | cd[5]; }
        } else if (!memcmp(type, "IDAT", 4)) {
            if (idat_len + clen > 64u * 1024 * 1024) { perr(err, errlen, "image data too large"); goto done; }
            uint8_t *n = realloc(idat, idat_len + clen + 1);
            if (!n) { perr(err, errlen, "out of memory"); goto done; }
            idat = n;
            memcpy(idat + idat_len, cd, clen);
            idat_len += clen;
        } else if (!memcmp(type, "IEND", 4)) { seen_end = true; break; }
        else if (!(type[0] & 0x20)) { perr(err, errlen, "unknown critical chunk"); goto done; }
        pos += 12 + clen;
    }
    (void)trns;
    if (!seen_end || !idat) { perr(err, errlen, "incomplete PNG"); goto done; }
    if (ctype == 3 && npal == 0) { perr(err, errlen, "indexed PNG without a palette"); goto done; }
    {
        int ch = ctype == 0 ? 1 : ctype == 2 ? 3 : ctype == 3 ? 1 : ctype == 4 ? 2 : 4;
        size_t bpp_bits = (size_t)ch * (size_t)depth;
        size_t bpp = (bpp_bits + 7) / 8;
        /* total raw size over all interlace passes */
        static const int AX[7] = { 0, 4, 0, 2, 0, 1, 0 }, AY[7] = { 0, 0, 4, 0, 2, 0, 1 }, DX[7] = { 8, 8, 4, 4, 2, 2, 1 }, DY[7] = { 8, 8, 8, 4, 4, 2, 2 };
        int passes = interlace ? 7 : 1;
        size_t raw_total = 0;
        for (int p = 0; p < passes; p++) {
            uint32_t pw = interlace ? (w - (uint32_t)AX[p] + (uint32_t)DX[p] - 1) / (uint32_t)DX[p] : w;
            uint32_t ph = interlace ? (h - (uint32_t)AY[p] + (uint32_t)DY[p] - 1) / (uint32_t)DY[p] : h;
            if (w <= (uint32_t)AX[p]) pw = 0;
            if (h <= (uint32_t)AY[p]) ph = 0;
            if (pw && ph) raw_total += (size_t)ph * (1 + ((size_t)pw * bpp_bits + 7) / 8);
        }
        uint8_t *raw = malloc(raw_total + 1);
        uint32_t *px = malloc(sizeof(uint32_t) * (size_t)w * h);
        uint8_t *ix = ctype == 3 ? malloc((size_t)w * h) : NULL;
        size_t got = 0;
        if (!raw || !px || (ctype == 3 && !ix)) { free(raw); free(px); free(ix); perr(err, errlen, "out of memory"); goto done; }
        if (!kb_inflate_zlib(idat, idat_len, raw, raw_total, &got) || got != raw_total) {
            free(raw); free(px); free(ix); perr(err, errlen, "corrupt image data"); goto done;
        }
        size_t off = 0;
        for (int p = 0; p < passes; p++) {
            uint32_t pw = interlace ? (w - (uint32_t)AX[p] + (uint32_t)DX[p] - 1) / (uint32_t)DX[p] : w;
            uint32_t ph = interlace ? (h - (uint32_t)AY[p] + (uint32_t)DY[p] - 1) / (uint32_t)DY[p] : h;
            if (w <= (uint32_t)AX[p]) pw = 0;
            if (h <= (uint32_t)AY[p]) ph = 0;
            if (!pw || !ph) continue;
            size_t stride = ((size_t)pw * bpp_bits + 7) / 8;
            uint8_t *prev = NULL;
            for (uint32_t y = 0; y < ph; y++) {
                uint8_t f = raw[off];
                uint8_t *row = raw + off + 1;
                if (f > 4) { free(raw); free(px); free(ix); perr(err, errlen, "bad filter"); goto done; }
                for (size_t i = 0; i < stride; i++) {
                    int a = i >= bpp ? row[i - bpp] : 0, b = prev ? prev[i] : 0, c = (prev && i >= bpp) ? prev[i - bpp] : 0;
                    switch (f) {
                    case 1: row[i] = (uint8_t)(row[i] + a); break;
                    case 2: row[i] = (uint8_t)(row[i] + b); break;
                    case 3: row[i] = (uint8_t)(row[i] + ((a + b) >> 1)); break;
                    case 4: row[i] = (uint8_t)(row[i] + paeth(a, b, c)); break;
                    default: break;
                    }
                }
                for (uint32_t x = 0; x < pw; x++) {
                    uint32_t X = interlace ? (uint32_t)AX[p] + x * (uint32_t)DX[p] : x, Y = interlace ? (uint32_t)AY[p] + y * (uint32_t)DY[p] : y;
                    uint32_t out = 0;
                    int s16 = depth == 16;
                    if (ctype == 3 || (ctype == 0 && depth < 8)) {
                        size_t bit = (size_t)x * (size_t)depth;
                        int v = (row[bit / 8] >> (8 - depth - (int)(bit % 8))) & ((1 << depth) - 1);
                        if (ctype == 3) {
                            if (v >= npal) { free(raw); free(px); free(ix); perr(err, errlen, "palette index out of range"); goto done; }
                            out = pal[v];
                            ix[(size_t)Y * w + X] = (uint8_t)v;
                        } else {
                            int g = v * 255 / ((1 << depth) - 1);
                            out = 0xFF000000u | ((uint32_t)g * 0x010101u);
                            if (v == trns_grey) out &= 0x00FFFFFFu;
                        }
                    } else {
                        const uint8_t *q = row + (size_t)x * bpp;
                        int r, g, bl, al = 255, raw16 = 0;
                        if (ctype == 0) { r = g = bl = q[0]; raw16 = s16 ? (q[0] << 8 | q[1]) : q[0]; if (raw16 == trns_grey) al = 0; }
                        else if (ctype == 4) { r = g = bl = q[0]; al = s16 ? q[2] : q[1]; }
                        else {
                            r = q[0]; g = s16 ? q[2] : q[1]; bl = s16 ? q[4] : q[2];
                            if (ctype == 6) al = s16 ? q[6] : q[3];
                            else {
                                int R = s16 ? (q[0] << 8 | q[1]) : q[0], G = s16 ? (q[2] << 8 | q[3]) : q[1], Bv = s16 ? (q[4] << 8 | q[5]) : q[2];
                                if (R == trns_r && G == trns_g && Bv == trns_b) al = 0;
                            }
                        }
                        out = ((uint32_t)al << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)bl;
                    }
                    px[(size_t)Y * w + X] = out;
                }
                prev = row;
                off += 1 + stride;
            }
        }
        free(raw);
        if (argb_out) *argb_out = px; else free(px);
        if (index_out) *index_out = ix; else free(ix);
        if (wo) *wo = (int)w;
        if (ho) *ho = (int)h;
        ok = true;
    }
done:
    free(idat);
    return ok;
}

uint8_t kb_image_index_for(uint32_t argb) {
    if ((argb >> 24) < 128) return KB_TRANSPARENT;
    int r = (argb >> 16) & 0xFF, g = (argb >> 8) & 0xFF, b = argb & 0xFF;
    int luma = (r * 299 + g * 587 + b * 114) / 1000;   /* 0..255 */
    return (uint8_t)((luma * 4 + 127) / 255);           /* 0, 64, 128, 191, 255 → 0..4 */
}

kb_surface *kb_image_from_png(const uint8_t *data, size_t len, char *err, size_t errlen) {
    uint32_t *px = NULL;
    uint8_t *ix = NULL;
    int w = 0, h = 0;
    if (!kb_png_decode(data, len, &px, &ix, &w, &h, err, errlen)) return NULL;
    bool direct = ix != NULL;
    if (direct)
        for (size_t i = 0; i < (size_t)w * h; i++) if (ix[i] > 4 && (px[i] >> 24) >= 128) { direct = false; break; }
    kb_surface *s = kb_surface_create(w, h);
    if (!s) { free(px); free(ix); if (err && errlen) snprintf(err, errlen, "out of memory"); return NULL; }
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            size_t i = (size_t)y * w + x;
            uint8_t v = (px[i] >> 24) < 128 ? KB_TRANSPARENT : direct ? ix[i] : kb_image_index_for(px[i]);
            s->pixels[y * s->pitch + x] = v;
        }
    free(px);
    free(ix);
    return s;
}

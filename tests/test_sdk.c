/* SDK support in the engine: the deflate encoder and the indexed PNG writer the tools use. Every file written is
 * read back with the console's own decoder (and its zlib reader), which checks CRCs and structure. */
#include "kb_test.h"
#include "kirabako/kb_image.h"

#include <stdlib.h>
#include <string.h>

static uint32_t rng = 12345u;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }

static void roundtrip(const uint8_t *data, size_t n) {
    size_t zn = 0;
    uint8_t *z = kb_deflate_zlib(data, n, &zn);
    CHECK(z != NULL);
    if (!z) return;
    uint8_t *back = malloc(n + 1);
    size_t got = 0;
    CHECK(kb_inflate_zlib(z, zn, back, n + 1, &got));
    CHECK_EQ(got, n);
    CHECK(n == 0 || memcmp(back, data, n) == 0);
    free(back);
    free(z);
}

static void test_deflate(void) {
    roundtrip((const uint8_t *)"", 0);
    roundtrip((const uint8_t *)"a", 1);
    roundtrip((const uint8_t *)"abcabcabcabcabcabcabcabc", 24);
    static uint8_t buf[300000];
    /* long runs (lengths up to 258, distance 1) */
    memset(buf, 7, sizeof buf);
    roundtrip(buf, sizeof buf);
    size_t zn;
    uint8_t *z = kb_deflate_zlib(buf, sizeof buf, &zn);
    CHECK(z && zn < 2000);   /* it really compresses */
    free(z);
    /* random bytes (no matches), and a mix with matches far back (distances near 32 KB) */
    for (size_t i = 0; i < sizeof buf; i++) buf[i] = (uint8_t)rnd();
    roundtrip(buf, sizeof buf);
    for (size_t i = 40000; i < sizeof buf; i++) if ((rnd() & 15) != 0) buf[i] = buf[i - 32000 - (rnd() % 700)];
    roundtrip(buf, sizeof buf);
    /* small alphabets, like palette images */
    for (size_t i = 0; i < sizeof buf; i++) buf[i] = (uint8_t)(rnd() % 5);
    roundtrip(buf, sizeof buf);
    for (int len = 1; len < 600; len += 37) roundtrip(buf + len, (size_t)len * 13);
}

static void test_png_indexed(void) {
    const uint32_t pal[6] = { 0x1a1c2c, 0x3b5d38, 0x7ba05b, 0xa7d8ef, 0xfff1d0, 0xff00ff };
    int w = 37, h = 23;
    uint8_t idx[37 * 23];
    for (int i = 0; i < w * h; i++) idx[i] = (uint8_t)((i * 7 + i / 11) % 6);
    size_t n;
    uint8_t *png = kb_png_encode_indexed(idx, w, h, pal, 6, 5, &n);
    CHECK(png != NULL);
    if (!png) return;
    uint32_t *argb = NULL;
    uint8_t *ix = NULL;
    int ow, oh;
    char err[128];
    CHECK(kb_png_decode(png, n, &argb, &ix, &ow, &oh, err, sizeof err));
    CHECK_EQ(ow, w); CHECK_EQ(oh, h);
    CHECK(ix != NULL);
    for (int i = 0; ix && i < w * h; i++) {
        CHECK_EQ(ix[i], idx[i]);
        uint32_t want = idx[i] == 5 ? 0u : (0xFF000000u | pal[idx[i]]);
        if (idx[i] == 5) CHECK_EQ(argb[i] >> 24, 0);
        else CHECK_EQ(argb[i], want);
    }
    free(argb); free(ix);
    /* the console loads it with slots 0..4 exact and entry 5 see-through */
    kb_surface *s = kb_image_from_png(png, n, err, sizeof err);
    CHECK(s != NULL);
    for (int i = 0; s && i < w * h; i++) CHECK_EQ(s->pixels[(i / w) * s->pitch + i % w], idx[i] == 5 ? KB_TRANSPARENT : idx[i]);
    kb_surface_destroy(s);
    free(png);
    /* refused: an index outside the palette, a silly size */
    idx[3] = 9;
    CHECK(kb_png_encode_indexed(idx, w, h, pal, 6, 5, &n) == NULL);
    CHECK(kb_png_encode_indexed(idx, 0, h, pal, 6, 5, &n) == NULL);
    CHECK(kb_png_encode_indexed(idx, w, h, pal, 0, -1, &n) == NULL);
}

int main(void) {
    RUN(test_deflate);
    RUN(test_png_indexed);
    TEST_MAIN_END();
}

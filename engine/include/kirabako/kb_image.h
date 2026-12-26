/* Kirabako — loading pictures: PNG decoding and conversion to five-colour surfaces.
 *
 * Cartridge art is untrusted input, so the decoder checks everything (chunk CRCs, sizes, filter types,
 * zlib structure) and caps image size. Colours become palette indices in one of two ways:
 *   - indexed PNG whose used palette slots are all 0..4: the slot number IS the Kirabako index (exact
 *     control: draw with a 5-entry palette in your art program);
 *   - anything else: each pixel's brightness picks the index (black 0, dark 1, mid 2, light 3, white 4),
 *     so art drawn in five greys maps exactly and coloured art still works.
 * Pixels with alpha below 128 become transparent (KB_TRANSPARENT). */
#ifndef KIRABAKO_KB_IMAGE_H
#define KIRABAKO_KB_IMAGE_H

#include "kb_surface.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KB_IMAGE_MAX_DIM    2048
#define KB_IMAGE_MAX_PIXELS (KB_IMAGE_MAX_DIM * KB_IMAGE_MAX_DIM)

/* zlib stream → out (at most outcap bytes). Returns false on corrupt data or if it would not fit. */
bool kb_inflate_zlib(const uint8_t *in, size_t inlen, uint8_t *out, size_t outcap, size_t *outlen);

/* Decode a PNG to 0xAARRGGBB pixels (caller frees *argb). If the PNG is indexed, *index (optional) gets
 * a w*h array of palette slots (caller frees), else NULL. */
bool kb_png_decode(const uint8_t *data, size_t len, uint32_t **argb, uint8_t **index, int *w, int *h,
                   char *err, size_t errlen);

/* Brightness → Kirabako index 0..4 (or KB_TRANSPARENT for alpha < 128). */
uint8_t kb_image_index_for(uint32_t argb);

/* PNG bytes → new surface (see the rules above). NULL with err set on failure. */
kb_surface *kb_image_from_png(const uint8_t *data, size_t len, char *err, size_t errlen);

/* ---- writing (SDK tools) ---- */
/* zlib stream (deflate with LZ77 and the fixed Huffman code) of in[0..len). Caller frees. NULL if out of memory. */
uint8_t *kb_deflate_zlib(const uint8_t *in, size_t len, size_t *out_len);
/* An 8-bit indexed PNG of w*h palette indices (each < npal). pal holds npal 0xRRGGBB colours; entry
 * `transparent` (or -1 for none) is written fully see-through. Caller frees. NULL on bad input or no memory. */
uint8_t *kb_png_encode_indexed(const uint8_t *idx, int w, int h, const uint32_t *pal, int npal, int transparent,
                               size_t *out_len);

#ifdef __cplusplus
}
#endif
#endif

/* Kirabako — indexed surfaces and the console framebuffer. */
#ifndef KIRABAKO_KW_SURFACE_H
#define KIRABAKO_KW_SURFACE_H

#include "kb_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KB_SURFACE_MAX_DIM 4096

/* An 8-bit indexed image. Every byte is a palette index 0..4 or KB_TRANSPARENT. */
typedef struct kb_surface {
    int      w, h, pitch;
    uint8_t *pixels;
    bool     owns_pixels;
} kb_surface;

/* New surface filled with KB_TRANSPARENT. NULL on bad size or OOM. */
kb_surface *kb_surface_create(int w, int h);
void        kb_surface_destroy(kb_surface *s);
/* Wrap caller-owned memory. Returns false on bad arguments. */
bool        kb_surface_wrap(kb_surface *s, uint8_t *mem, int w, int h, int pitch);
/* Create a surface from a row-major index array (values outside 0..4/0xFF are rejected → NULL). */
kb_surface *kb_surface_from_indices(const uint8_t *idx, int w, int h);

/* The console framebuffer (240×240). Always valid after kb_engine_init(). */
kb_surface *kb_screen(void);

/* Resolve a framebuffer into 0xFFRRGGBB pixels using the active palette, display map and
 * backdrop. This is the ONLY place pixel RGB is produced. Bytes that are not valid indices
 * are shown as the backdrop colour; the function returns how many such bytes it found. */
uint32_t kb_resolve_argb(const kb_surface *fb, uint32_t *out_argb);

struct kb_palette;
/* Same, with an explicit palette (map NULL = identity). Used for host-side images such as the
 * simulator debugger panel, which has its own five-colour palette. */
uint32_t kb_resolve_argb_ex(const kb_surface *fb, const struct kb_palette *p, const uint8_t *map,
                            kb_color backdrop, uint32_t *out_argb);

/* Live kb_surface objects created with kb_surface_create / _from_indices. */
int kb_surface_live_count(void);

#ifdef __cplusplus
}
#endif
#endif

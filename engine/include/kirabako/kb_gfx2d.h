/* Kirabako — 2D drawing. All functions take palette indices, never RGB.
 *
 * Colour arguments are validated: anything other than 0..4 (or KB_TRANSPARENT where
 * meaningful) is rejected, nothing is drawn, and a palette violation is logged
 * with the calling primitive as its source (see kb_debug.h).
 */
#ifndef KIRABAKO_KW_GFX2D_H
#define KIRABAKO_KW_GFX2D_H

#include "kb_surface.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Draw state ---- */
void        kb_target(kb_surface *s);            /* NULL → console screen */
kb_surface *kb_get_target(void);
void kb_gfx__forget(const kb_surface *s);   /* called by kb_surface_destroy(): drawing goes back to the screen */
void        kb_clip(int x, int y, int w, int h);  /* in target pixels, intersected with target */
void        kb_clip_reset(void);
void        kb_camera(int x, int y);              /* subtracted from all draw coordinates */
void        kb_camera_get(int *x, int *y);
/* Draw-time remap (like swapping inks): pixels of colour `from` are drawn as `to`.
 * `to` may be KB_TRANSPARENT to hide a colour in sprites. */
void        kb_draw_pal(kb_color from, kb_color to);
void        kb_draw_pal_reset(void);
/* 4×4 fill pattern: bit (15 - (y%4)*4 - x%4) set → draw `alt` instead of the colour.
 * alt may be KB_TRANSPARENT. pattern 0 disables. Applies to shapes, not blits/text. */
void        kb_fillp(uint16_t pattern, kb_color alt);
void        kb_fillp_reset(void);
/* Ordered-dither pattern for a level 0..16 (0 = none of alt, 16 = all alt). */
uint16_t    kb_dither_pattern(int level);
/* Reset clip, camera, remap and fill pattern. Target is reset to the screen. */
void        kb_draw_state_reset(void);
/* Save / restore the whole draw state (stack depth 8). */
void        kb_draw_state_push(void);
void        kb_draw_state_pop(void);
/* Number of 2D draw calls since the last reset (debugger statistic). */
uint32_t    kb_gfx_draw_calls(void);
uint64_t    kb_gfx_pixels(void);              /* pixels gone over since the reset (240 × 240 = one whole screen) */
void        kb_gfx_draw_calls_reset(void);

/* ---- Primitives ---- */
void     kb_cls(kb_color c);                       /* clears the clip area; KB_TRANSPARENT allowed */
void     kb_pset(int x, int y, kb_color c);
kb_color kb_pget(int x, int y);                    /* KB_TRANSPARENT if outside the target */
void     kb_line(int x0, int y0, int x1, int y1, kb_color c);
void     kb_hline(int x0, int x1, int y, kb_color c);
void     kb_vline(int x, int y0, int y1, kb_color c);
void     kb_rect(int x, int y, int w, int h, kb_color c);
void     kb_rectfill(int x, int y, int w, int h, kb_color c);
void     kb_circ(int cx, int cy, int r, kb_color c);
void     kb_circfill(int cx, int cy, int r, kb_color c);
void     kb_trifill(int x0, int y0, int x1, int y1, int x2, int y2, kb_color c);

/* ---- Blits (index copies; transparent source pixels are skipped; nearest-neighbour only) ---- */
enum { KB_FLIP_NONE = 0, KB_FLIP_H = 1, KB_FLIP_V = 2 };
void kb_blit(const kb_surface *src, int sx, int sy, int sw, int sh, int dx, int dy, int flip);
void kb_blit_scaled(const kb_surface *src, int sx, int sy, int sw, int sh,
                    int dx, int dy, int dw, int dh, int flip);
/* Rotate (radians, clockwise on screen) and scale around the source rect centre,
 * placing that centre at (cx, cy). */
void kb_blit_rotated(const kb_surface *src, int sx, int sy, int sw, int sh,
                     float cx, float cy, float angle, float scale, int flip);

/* ---- Text (built-in 5×7 "Kirabako Mono" font, 6×8 cell) ---- */
#define KB_FONT_CELL_W 6
#define KB_FONT_CELL_H 8
/* Text is UTF-8: ASCII, the accented letters of the languages written in Latin letters, and a few signs. */
int kb_text(const char *s, int x, int y, kb_color c);   /* returns width in pixels; '\n' supported */
int kb_text_width(const char *s);
int kb_text_centered(const char *s, int cx, int y, kb_color c);
/* Text with every font pixel drawn as a scale×scale block (scale 1..8). Returns width. */
int kb_text_scaled(const char *s, int x, int y, kb_color c, int scale);
int kb_text_width_scaled(const char *s, int scale);
int kb_text_next(const char **s);              /* the character at *s (Unicode), *s moved past it */
const uint8_t *kb_font_glyph(int ch);          /* its 8 rows (bit 4 = left of 5); '?' when the font has no such letter */
int kb_font_ext_count(void);                   /* the letters beyond ASCII: how many, each one, and which one ch is (-1: none) */
int kb_font_ext_char(int i);
int kb_font_ext_index(int ch);

#ifdef __cplusplus
}
#endif
#endif

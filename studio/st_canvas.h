/* Kirabako Studio: a software ARGB canvas. The whole Studio window is drawn into one of these (by st_ui), then the
 * SDL front end shows it; tests draw into one with no window at all. Colours are 0xAARRGGBB. */
#ifndef ST_CANVAS_H
#define ST_CANVAS_H
#include <stdbool.h>
#include <stdint.h>

typedef struct st_rect { int x, y, w, h; } st_rect;

typedef struct st_canvas {
    uint32_t *px;
    int w, h;
    st_rect clip;
} st_canvas;

bool st_canvas_resize(st_canvas *c, int w, int h);   /* keeps nothing; false if out of memory */
void st_canvas_free(st_canvas *c);
void st_canvas_clip(st_canvas *c, st_rect r);        /* intersected with the canvas */
void st_canvas_noclip(st_canvas *c);
void st_canvas_fill(st_canvas *c, st_rect r, uint32_t argb);   /* alpha-blended when alpha < 255 */
void st_canvas_frame(st_canvas *c, st_rect r, int thickness, uint32_t argb);
/* coverage mask (0..255 per pixel, row stride = w) tinted with argb, top-left at x,y */
void st_canvas_mask(st_canvas *c, int x, int y, const uint8_t *mask, int w, int h, uint32_t argb);
/* palette-indexed image (index 0..4; 10..14 = slot 0..4 faint, for onion skins; anything else transparent) scaled to fill r, nearest neighbour.
 * checker: draw a light/dark checkerboard under transparent pixels (cell = one image pixel when it is large) */
void st_canvas_indexed(st_canvas *c, st_rect r, const uint8_t *idx, int w, int h, const uint32_t pal[5], bool checker);
/* a full-colour image (0xAARRGGBB, alpha ignored) scaled to fill r, nearest neighbour */
void st_canvas_argb(st_canvas *c, st_rect r, const uint32_t *px, int w, int h);
void st_canvas_line(st_canvas *c, int x0, int y0, int x1, int y1, uint32_t argb);

st_rect st_rect_intersect(st_rect a, st_rect b);
bool    st_rect_contains(st_rect r, int x, int y);
#endif

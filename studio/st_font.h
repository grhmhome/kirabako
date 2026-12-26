/* Kirabako Studio: TrueType text through stb_truetype, rendered at the window's real pixel size (crisp on Retina).
 * Glyphs are rasterised once, when first used. Text is UTF-8. */
#ifndef ST_FONT_H
#define ST_FONT_H
#include <stdbool.h>
#include <stddef.h>
#include "st_canvas.h"

typedef struct st_font st_font;

st_font *st_font_load(const char *path, float pixel_height);           /* NULL if unreadable or not a font */
st_font *st_font_from_memory(const unsigned char *ttf, size_t len, float pixel_height);   /* copies the data */
void     st_font_free(st_font *f);
int      st_font_height(const st_font *f);                              /* line height in pixels */
int      st_font_width(st_font *f, const char *text, int len);          /* len < 0: up to the NUL */
/* draws text with its top-left at x,y; returns the x after the last glyph */
int      st_font_draw(st_font *f, st_canvas *c, int x, int y, const char *text, int len, uint32_t argb);
#endif

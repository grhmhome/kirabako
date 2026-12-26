/* Kirabako Studio: the fonts dialogue boxes and menus can use. "Kirabako Mono" is the console's own 5×7 font (the
 * game draws it with kb.text); the others are made here and go into the cartridge as a picture of 96 characters
 * and the accented letters (fonts/<id>.png, 16 to a row) with the distance from each to the next:
 *   Sans   the console's letters, each only as wide as it is (proportional)
 *   Bold   the same, every stroke two pixels wide
 *   Tall   the console's letters twice as tall, for few words in big boxes
 *   Tiny   an original 3×5 font in capitals, for a lot of text in a small box (too small for accents: E for É)
 * The Studio's previews draw text with the same data (st_font_text), so they show what the game will. */
#ifndef ST_FONTS_H
#define ST_FONTS_H
#include <stdint.h>

#define ST_FONT_FIRST 32      /* characters 32..127 (127 and anything else draws as '?') */
#define ST_FONT_CHARS 96
/* after them the console font's letters beyond ASCII (kb_font_ext_char), so the picture holds this many in all */
int st_pfont_count(void);
int st_pfont_char(int i);        /* the i-th character of the picture */

int st_pfont_cell_w(int font);
int st_pfont_cell_h(int font);
int st_pfont_line_h(int font);   /* cell height + 2 */
/* the character's picture in a cell_w × cell_h cell (1 = ink, 0 = nothing), drawn from its left edge; returns how
 * far the next character starts */
int st_pfont_glyph(int font, int ch, uint8_t *cell);
int st_pfont_advance(int font, int ch);
int st_pfont_width(int font, const char *s);   /* the widest line of s ('\n' starts a line) */
/* draws s with the engine (kb_pset) into the current target at x, y in slot ink; returns the width */
int st_pfont_text(int font, const char *s, int x, int y, int ink);
/* the cartridge's picture of a font: 16 cells to a row, 0..4 slots and ST_CLEAR (255) see-through; malloc'd */
uint8_t *st_pfont_sheet(int font, int ink, int *w, int *h);
#endif

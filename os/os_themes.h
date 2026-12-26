/* Kirabako OS — palettes of your own as system themes. Every palette is taken, whatever its colours are. */
#ifndef KIRABAKO_OS_THEMES_H
#define KIRABAKO_OS_THEMES_H

#include "kirabako/kirabako.h"

#define OS_OWN_MAX 128

typedef struct os_own_palette {
    kb_palette p;          /* its colours from dark to light, as the menus need them */
    char       path[400];  /* the file it is in ("" = only in the settings) */
    int        line;       /* its line in Palette Studio's list; -1 = a file of its own */
} os_own_palette;

/* The palettes saved in Palette Studio, then the palette files (.hex .gpl .pal .txt .json) of <data folder>/palettes
 * and of the folders in KIRABAKO_PALETTE_DIRS. Returns how many. */
int  os_own_palettes(os_own_palette *out, int max);
/* Another name, on the card too: in Palette Studio's list, or as the name of the file. If a file has that name
 * already, a number is added. `name` is updated to what the palette is called now. False if it could not be written. */
bool os_own_rename(os_own_palette *e, const char *name);
/* The colours in the text of a palette file: one RRGGBB per line, GIMP (.gpl), JASC (.pal), paint.net (.txt) or JSON.
 * More than five: five of them, evenly from the darkest to the lightest; fewer: some are used twice. False only if
 * there is no colour in it at all. */
bool os_palette_read(const char *text, size_t len, kb_palette *out);
void os_theme_order(kb_palette *p);
/* Make this palette the system theme and remember it. In os.c. */
void os_use_palette(const kb_palette *p);

#endif

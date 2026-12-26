/* Kirabako OS — UI toolkit for the 240×240, five-colour shell.
 * Colour roles assume the theme is ordered dark → light (all built-in themes are). */
#ifndef KIRABAKO_OS_UI_H
#define KIRABAKO_OS_UI_H

#include "kirabako/kirabako.h"

enum { UI_INK = 0, UI_DARK = 1, UI_MID = 2, UI_LIGHT = 3, UI_PAPER = 4 };

/* Text colour (INK or PAPER) with the most contrast on `bg` in the current palette.
 * Dark themes (e.g. Midnight) need light text on the mid tone; light themes need dark text. */
kb_color ui_ink_on(kb_color bg);
#define UI_ON_MID ui_ink_on(UI_MID)
/* Text in tone `want` on `bg`, if it can be read there in the current palette; otherwise the next tone further from `bg`
 * that can. Any five colours may be the system theme, also five of which three look the same. */
kb_color ui_tone(kb_color bg, kb_color want);
#define UI_SOFT          ui_tone(UI_PAPER, UI_DARK)    /* on the page: second in importance */
#define UI_FAINT         ui_tone(UI_PAPER, UI_MID)     /* ... third */
#define UI_ON_LIGHT      ui_tone(UI_LIGHT, UI_INK)
#define UI_SOFT_ON_LIGHT ui_tone(UI_LIGHT, UI_DARK)
#define UI_ON_DARK       ui_tone(UI_DARK, UI_PAPER)    /* the title and hint bars */
#define UI_SOFT_ON_DARK  ui_tone(UI_DARK, UI_LIGHT)

void ui_background(int frame);
void ui_header(const char *title, const char *right);
void ui_hints(const char *text);
void ui_rrect(int x, int y, int w, int h, kb_color fill, kb_color border);
void ui_icon(const char *const *art, int x, int y, int scale);
/* Word-wrapped text; returns lines used. */
int  ui_text_wrap(const char *text, int x, int y, int max_chars, int max_lines, kb_color c);
/* Battery, 20 x 9 pixels: outline and tip in `ink`, the charge inside; while charging, a bolt just left of it (6 more pixels). */
void ui_battery(int x, int y, int pct, bool charging, kb_color ink);
void ui_slider(int x, int y, int w, int value, int max, bool selected);
void ui_scrollbar(int x, int y, int h, int first, int visible, int total);
/* Draw a vertical list row (selected rows are highlighted). */
void ui_row(int y, int h, bool selected);

/* ---- sounds ---- */
typedef enum { UI_SND_MOVE = 0, UI_SND_SELECT, UI_SND_BACK, UI_SND_ERROR, UI_SND_TOGGLE, UI_SND_JINGLE0, UI_SND_COUNT = UI_SND_JINGLE0 + 4 } ui_sound;
void ui_sounds_init(void);
void ui_sounds_free(void);
void ui_play(ui_sound s);

/* ---- modal widgets ---- */
#define UI_MENU_MAX 40
typedef struct ui_menu {
    char title[32];
    char opt[UI_MENU_MAX][24];
    int  n, sel, first;
} ui_menu;
void ui_menu_open(ui_menu *m, const char *title);
void ui_menu_add(ui_menu *m, const char *opt);
/* returns -2 = still open, -1 = cancelled, >= 0 chosen index */
int  ui_menu_update(ui_menu *m);
void ui_menu_draw(const ui_menu *m);

#define UI_KB_MAX 20
typedef struct ui_keyboard {
    char title[32];
    char text[UI_KB_MAX + 1];
    int  row, col;
    bool lower;
    int  blink;
} ui_keyboard;
void ui_kb_open(ui_keyboard *k, const char *title, const char *initial);
/* returns 0 = open, 1 = confirmed (text in k->text), -1 = cancelled */
int  ui_kb_update(ui_keyboard *k);
void ui_kb_draw(const ui_keyboard *k);

typedef struct ui_confirm { char text[96]; int sel; } ui_confirm;   /* sel 0 = No, 1 = Yes */
void ui_confirm_open(ui_confirm *c, const char *text);
int  ui_confirm_update(ui_confirm *c);   /* 0 open, 1 yes, -1 no */
void ui_confirm_draw(const ui_confirm *c);

void ui_message_draw(const char *text);

/* Controller diagram (shared by the controller tester and developer mode). */
void ui_controller(int x, int y, kb_buttons held);

#endif

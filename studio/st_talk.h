/* Kirabako Studio: dialogue boxes and menus drawn the way the game draws them (studio/runtime/main.lua, "dialogue
 * and menus"), for the Studio's previews. Everything here draws with the engine into its current target, in palette
 * slots, so the Studio shows it in the game's palette. The layout numbers are the runtime's; change both together. */
#ifndef ST_TALK_H
#define ST_TALK_H
#include <stdbool.h>
#include "st_project.h"

#define ST_TALK_MARGIN 6     /* from the screen's edge */
#define ST_TALK_PAD    6     /* inside a box */
#define ST_TALK_FACE   32    /* a portrait's square */

/* a box in the look's style, background and border */
void st_talk_box(const st_look *l, int x, int y, int w, int h);
/* the same, and the project's own picture when the look's box is one */
void st_talk_box_in(const st_project *p, int x, int y, int w, int h);
/* text broken into lines no wider than `width` pixels in the font ('\n' breaks too; a word longer than a line is
 * cut); returns the number of lines (at most max), each at most ST_DLG_TEXT bytes */
int  st_talk_wrap(int font, const char *text, int width, char (*lines)[ST_DLG_TEXT], int max);
int  st_talk_rows(int font);           /* lines of text a dialogue box holds */
/* the box of a dialogue's line (its first page, all of it typed out), and its choices (with `sel` chosen) when it
 * is the last line; text is the line's words with {variables} already filled in */
void st_talk_dialogue(const st_project *p, const st_dialogue *d, int line, const char *text, int sel);
/* a menu: an optional title, the items, `sel` chosen; in the middle of the screen, or low on it for the title */
void st_talk_menu(const st_project *p, const char *title, const char *const *items, int n, int sel, bool low);
/* a map's top-left screen (or one colour without maps), behind a preview */
void st_talk_backdrop(const st_project *p);
int  st_talk_palette(const st_project *p);   /* the palette previews use: the first map's */
#endif

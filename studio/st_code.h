/* Kirabako Studio: a Lua code editor widget (line numbers, colouring, cursor and selection, clipboard, a live
 * syntax check with the engine's Lua). */
#ifndef ST_CODE_H
#define ST_CODE_H
#include <stdbool.h>
#include "microui.h"

/* keys the code editor needs beyond microui's own (sent by the window, queued for one frame) */
enum { ST_KEY_LEFT = 1, ST_KEY_RIGHT, ST_KEY_UP, ST_KEY_DOWN, ST_KEY_HOME, ST_KEY_END, ST_KEY_PGUP, ST_KEY_PGDN,
       ST_KEY_BACKSPACE, ST_KEY_DELETE, ST_KEY_RETURN, ST_KEY_TAB, ST_KEY_SELECT_ALL, ST_KEY_COPY, ST_KEY_CUT, ST_KEY_PASTE,
       ST_KEY_SPACE,     /* Space: only for the music editor (elsewhere it is typed) */
       ST_KEY_ESCAPE };  /* closes the autocomplete list */
#define ST_KEY_SHIFT 0x100   /* or-ed into a key: extend the selection */

typedef struct st_code_state {
    int cursor, anchor, scroll, script;   /* byte offsets; first visible line; which script they belong to */
    unsigned id;                          /* the editor's microui id (to know when it has the focus) */
    double last_edit;
    unsigned checked;                     /* hash of the text last checked */
    bool ok;
    int err_line;
    char err[200];
    /* autocomplete: names that start with what is being typed (st_api.h) */
    bool ac_open;
    int ac_n, ac_sel, ac_item[8];
    char ac_prefix[64];                   /* what they complete ("kb.rec", or ":pl" for a method) */
    /* warnings (names that are not Kirabako's) for the text last checked, and errors from the last play */
    int nwarn;
    int warn_line[16];
    char warn[16][200];
    int nrt;
    int rt_line[8];
    char rt[8][160];
    char help[560];                       /* the help line under the code */
} st_code_state;

struct st_app;
struct st_script;
/* the editor for one script, filling r; edits go through the app's undo */
void st_code_editor(struct st_app *a, int script, mu_Rect r);
void st_code_goto(struct st_app *a, int script, int line);   /* the cursor to the start of a line (1..), in view */
#endif

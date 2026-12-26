/* Kirabako Studio: what Lua code can call, for the code editor — autocomplete, the help line for the call the cursor
 * is in, and the warnings for names that do not exist. Read from docs/LUA_API.md (the console's kb.* and the methods
 * of what they return) and studio/learn/api_game.txt (the Studio's game.*, self.*, the hooks and some of Lua's own),
 * both built into the Studio. */
#ifndef ST_API_H
#define ST_API_H
#include <stdbool.h>

typedef struct st_api_entry {
    char name[64];     /* what is typed: "kb.rectfill", "game.var", "snd:play", "self.x", "math.floor" */
    char sig[200];     /* how it is written: "kb.rectfill(x, y, w, h, c)" */
    char doc[320];     /* what it does (one or two sentences, plain text) */
} st_api_entry;

int st_api_count(void);
const st_api_entry *st_api_get(int i);
int st_api_find(const char *name);   /* -1: not an entry */
/* entries that start with prefix ("kb.rec", "game.", ":pl" for any method), at most max, alphabetical; how many */
int st_api_complete(const char *prefix, int *out, int max);
/* is name ("kb.scene" or "kb.rectfill") a function, a table holding some, or a constant of the API? */
bool st_api_known(const char *name);
/* the entry nearest to a mistyped name with the same start ("kb.retfill" → "kb.rectfill"), or -1 */
int st_api_nearest(const char *name);

/* in code: the name (a dotted chain) ending at pos, and where it starts; "" when pos is not after a name */
int st_api_word_before(const char *code, int pos, char *out, int cap);
/* the function whose call the cursor is inside on its line ("kb.rect(10, |" → kb.rect), its argument number (0 the
 * first) in *arg; -1 when none is known */
int st_api_call_at(const char *code, int pos, int *arg);
bool st_api_in_text(const char *code, int pos);   /* inside a string or a comment (on its line) */

/* warnings: kb.* and game.* names that do not exist, outside strings and comments; each a line and a message */
typedef struct st_api_warning { int line; char msg[200]; } st_api_warning;
int st_api_lint(const char *code, st_api_warning *out, int max);
#endif

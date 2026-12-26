/* Kirabako Studio: Learn Lua. The lessons and the cheat sheet (written in studio/learn/lessons.txt and
 * cheatsheet.txt, built into the Studio), the little cartridges a lesson's example runs as, plain-words help for Lua's
 * error messages, and the same lessons as a Markdown guide (docs/LEARN_LUA.md). */
#ifndef ST_LEARN_H
#define ST_LEARN_H
#include <stdbool.h>
#include "st_project.h"

typedef enum { ST_LESSON_SCREEN, ST_LESSON_GAME } st_lesson_kind;
#define ST_LESSON_TRIES  4
#define ST_LESSON_PLACES 6

typedef struct st_lesson {
    char part[64], title[96];
    char keys[160];              /* what the buttons do in its example */
    char what_for[256];          /* what this is used for in games */
    char tries[ST_LESSON_TRIES][200];
    int ntries;
    char *words;                 /* the explanation: paragraphs with a blank line between them */
    char *code;                  /* the example */
    int kind;                    /* st_lesson_kind */
    int player;                  /* game lessons: ST_BEH_TOPDOWN or ST_BEH_PLATFORMER */
    char thing[ST_NAME_MAX];     /* game lessons: the object whose script the code is */
    int place[ST_LESSON_PLACES][2];   /* ... and where copies of it stand, in 16-pixel cells */
    int nplace;
} st_lesson;

typedef struct st_cheat {
    const char *section;
    char code[160], meaning[200];
} st_cheat;

int  st_learn_lessons(const st_lesson **out);   /* how many; read from the built-in text the first time */
int  st_learn_cheats(const st_cheat **out);
/* writes the cartridge the example runs as into dir: a screen lesson is the code as main.lua; a game lesson is a
 * small Studio game (a player, the lesson's object with the code as its script, a "ball" type for spawning),
 * exported as a debug cartridge. pal: the five colours to use. */
bool st_learn_cartridge(const st_lesson *l, const char *code, const st_palette *pal, const char *dir, char *err, int errlen);
/* what a Lua error message means, in plain words ("" when there is nothing to add) */
const char *st_learn_hint(const char *lua_error);
char *st_learn_markdown(void);                  /* the guide: every lesson, then the cheat sheet (malloc'd) */
#endif

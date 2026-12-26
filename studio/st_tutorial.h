/* Kirabako Studio: the first-game tutorial. Its words are studio/learn/tutorial.txt (built into the Studio); the
 * Studio shows them a step at a time in the Tutorial window, checks the project to tick each step off, and points at
 * the button to press. kirabako-studio-guides writes the same steps as docs/STUDIO_TUTORIAL.md. */
#ifndef ST_TUTORIAL_H
#define ST_TUTORIAL_H
#include <stdbool.h>
#include "st_project.h"

#define ST_TUT_TEXT 1600
typedef struct st_tut_step {
    char id[24];             /* the check (st_tutorial_done); "read" ticks itself */
    char chapter[64];        /* the chapter's title */
    char title[96];
    char go[16];             /* the page Show me opens */
    char point[96];          /* the buttons to point at, "A | B" ("" none) */
    int minutes;
    char words[ST_TUT_TEXT]; /* paragraphs, one a line */
} st_tut_step;

typedef struct st_tut_chapter { char title[64], about[160]; int first, count; } st_tut_chapter;

int st_tutorial_steps(const st_tut_step **out);          /* parsed once */
int st_tutorial_chapters(const st_tut_chapter **out);

/* things the project does not say, set by the Studio while it runs */
enum { ST_TUT_PLAYED = 1, ST_TUT_EXPORTED = 2 };
/* has the project got what the step asks for? ("read" steps: always; an unknown id: never) */
bool st_tutorial_done(const st_project *p, const char *id, unsigned session);
/* the step to show: the first one not done. Steps the project cannot show (Play, Export) count as done once a
 * later step is. Returns the number of steps when all are done. */
int st_tutorial_next(const st_project *p, unsigned session);
bool st_tutorial_step_done(const st_project *p, int step, unsigned session);   /* the same rule for one step */
int st_tutorial_minutes(void);   /* the whole tutorial */

char *st_tutorial_markdown(void);   /* docs/STUDIO_TUTORIAL.md (malloc'd) */
#endif

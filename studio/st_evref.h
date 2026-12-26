/* Kirabako Studio: the event reference. What every trigger, the condition and every action does, written next to the
 * event definitions (st_project.h) and shown in the Studio (Events page → Reference) and as docs/STUDIO_EVENTS.md
 * (kirabako-studio-guides). The Lua for each is made by the events compiler itself (st_events_lua), from a small
 * example project, so the reference always shows what the Studio really writes. */
#ifndef ST_EVREF_H
#define ST_EVREF_H
#include <stdbool.h>

typedef struct st_evdoc {
    const char *what;       /* what it does, in plain words */
    const char *settings;   /* what to choose or type ("" when nothing) */
    const char *example;    /* an example of using it in a game */
} st_evdoc;

const st_evdoc *st_evref_trigger(int trigger);   /* NULL out of range */
const st_evdoc *st_evref_action(int kind);       /* NULL out of range */
extern const char ST_EVREF_INTRO[];              /* how events work, a few paragraphs ("\n" between them) */
extern const char ST_EVREF_OWNERS[];             /* game, map and object events */
extern const char ST_EVREF_CONDITION[];          /* "Only if" */

/* the Lua the Studio writes: a whole example event for a trigger, the lines of an example action (malloc'd; NULL
 * when out of memory). The examples use a variable "coins", an object "coin", a map "Cave", a dialogue "Hello",
 * a sound "collect" and a tune "Theme". */
char *st_evref_trigger_lua(int trigger);
char *st_evref_action_lua(int kind);

char *st_evref_markdown(void);   /* the whole reference as docs/STUDIO_EVENTS.md (malloc'd) */
#endif

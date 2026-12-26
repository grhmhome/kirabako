/* Kirabako Studio: Play in editor. Runs a project's debug cartridge (exported to <project>/.play) inside the
 * Studio, on the engine the console uses, a fixed 60 ticks a second like the console: it can be paused, stepped a
 * frame at a time, timed, and asked about its variables and objects (through the runtime's studio_debug). */
#ifndef ST_PLAY_INCLUDED
#define ST_PLAY_INCLUDED
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ST_PLAY_W      240
#define ST_PLAY_H      240
#define ST_PLAY_TIMES  120          /* frame times kept for the meter */
#define ST_PLAY_LOG    200          /* log lines kept */
#define ST_PLAY_LINE   160

#define ST_PLAY_SCREENS 40          /* maps (and the title and end screens) measured apart */
#define ST_PLAY_WINDOW  10          /* frames between asking which one is showing */

/* what one screen of the game asks of the machine: sums over `frames` frames, and the most any one frame took */
typedef struct st_play_cost {
    char name[48];                  /* the map's name, "Title screen", "End screen" */
    bool is_3d;
    int frames;
    double update_ms, draw_ms;      /* on this computer */
    double worst_update, worst_draw;    /* the slowest frame's two parts */
    double pixels, tris, calls, steps;  /* pixels gone over; triangles drawn; drawings; thousands of Lua instructions */
    double max_pixels, max_tris, max_calls, max_steps;
    size_t max_memory;              /* bytes of Lua memory, pictures and sounds */
} st_play_cost;

typedef struct st_play {
    struct kb_session *s;
    uint32_t argb[ST_PLAY_W * ST_PLAY_H];   /* the last frame drawn, as the console would show it */
    bool paused;
    double acc, last;               /* the clock: seconds not yet run as ticks, and when it was last looked at */
    bool clock_started;
    uint64_t ticks;                 /* ticks run since the game started */
    float ms[ST_PLAY_TIMES];        /* milliseconds each of the last frames took (update + draw) */
    int ms_at, ms_n;
    int draw_calls;                 /* in the last frame */
    st_play_cost now;               /* the last frames, until the game says which screen they were on */
    char now_name[48];              /* that screen, as last asked */
    bool now_3d;
    st_play_cost screen[ST_PLAY_SCREENS];
    int nscreens, screen_at;        /* the screen showing (index, -1 none yet) */
    char log[ST_PLAY_LOG][ST_PLAY_LINE];   /* the game's log (game.log, print, script errors), oldest first */
    int nlog;
    long log_seq;                   /* the last log line read from the game */
} st_play;

/* starts the cartridge folder (or .kbx) at path; save_dir is where kb.save() writes (made when needed). NULL with
 * the reason in err when it cannot start at all; a game whose own code fails starts in the failed state. */
st_play *st_play_open(const char *path, const char *save_dir, char *err, int errlen);
void     st_play_close(st_play *p);
/* runs the ticks the clock (now, in seconds) says are due, at most 4 (none while paused), then draws when any ran;
 * buttons is the KB_BTN_MASK set held down. Returns the ticks run. */
int      st_play_advance(st_play *p, double now, unsigned buttons);
void     st_play_step(st_play *p, unsigned buttons);   /* one tick and a frame, paused or not */
void     st_play_redraw(st_play *p);                   /* draws again without a tick (after asking it to show boxes) */
void     st_play_pause(st_play *p, bool paused);
/* asks the running game's studio_debug(cmd); its answer in out. False if the game cannot answer. */
bool     st_play_ask(st_play *p, const char *cmd, char *out, size_t cap);
void     st_play_read_log(st_play *p);                 /* takes the game's new log lines */
void     st_play_note(st_play *p, const char *line);   /* adds a line of the Studio's own to the log */
bool        st_play_failed(const st_play *p);
bool        st_play_quit(const st_play *p);            /* the game asked to quit */
const char *st_play_error(const st_play *p);
size_t      st_play_memory(const st_play *p);          /* bytes of Lua memory the game uses */
/* forgets what the screens cost so far (the game changed, or the person asks) */
void        st_play_costs_reset(st_play *p);
void        st_play_times(const st_play *p, float *avg, float *max);   /* over the frames kept */
#endif

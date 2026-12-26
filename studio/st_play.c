/* Kirabako Studio: Play in editor (see st_play.h). The game runs on the Studio's own copy of the engine: the
 * framebuffer, palette, input and mixer are the engine's (one game at a time), and the Studio's other drawing
 * never touches the framebuffer, so the two share it safely. */
#define _POSIX_C_SOURCE 200809L
#include "st_play.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "kb_runtime.h"
#include "kirabako/kb_cart.h"
#include "kirabako/kb_core.h"
#include "kirabako/kb_3d.h"
#include "kirabako/kb_gfx2d.h"
#include "kirabako/kb_input.h"
#include "kirabako/kb_palette.h"
#include "kirabako/kb_surface.h"

#define TICK (1.0 / 60.0)

static double clock_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}

static void make_dirs(const char *path) {
    char p[1200];
    snprintf(p, sizeof p, "%s", path);
    for (char *c = p + 1; *c; c++) {
        if (*c != '/') continue;
        *c = 0;
        mkdir(p, 0755);
        *c = '/';
    }
    mkdir(p, 0755);
}

st_play *st_play_open(const char *path, const char *save_dir, char *err, int errlen) {
    if (errlen > 0) err[0] = 0;
    kb_cart_result r;
    char why[300];
    kb_cart *c = kb_cart_open(path, &r, why, sizeof why);
    if (!c) { snprintf(err, (size_t)errlen, "%s", why); return NULL; }
    st_play *p = calloc(1, sizeof *p);
    if (!p) { kb_cart_close(c); snprintf(err, (size_t)errlen, "out of memory"); return NULL; }
    if (save_dir && save_dir[0]) make_dirs(save_dir);
    kb_engine_init();   /* a fresh console: palette, drawing state, buttons, sounds */
    kb_session_opts o = kb_session_opts_default();
    o.exact_steps = true;   /* the cost meter shows the real number of instructions */
    o.save_dir = save_dir && save_dir[0] ? save_dir : NULL;
    o.presence_check = 1 << 30;   /* the folder is the Studio's own: nobody takes this card out */
    p->s = kb_session_start(c, &o, why, sizeof why);
    if (!p->s) { snprintf(err, (size_t)errlen, "%s", why); free(p); return NULL; }
    p->screen_at = -1;
    return p;
}

void st_play_close(st_play *p) {
    if (!p) return;
    kb_session_end(p->s);   /* stops its sounds and resets the drawing state */
    free(p);
}

static void tick(st_play *p, unsigned buttons) {
    kb_input_update((kb_buttons)buttons);
    kb_palette_cycle_tick();
    kb_session_update(p->s);
    p->ticks++;
}

static void draw(st_play *p) {
    kb_gfx_draw_calls_reset();
    kb3d_reset_stats();
    kb_session_draw(p->s);
    p->draw_calls = (int)kb_gfx_draw_calls();
    kb_resolve_argb(kb_screen(), p->argb);
}

static void add_cost(st_play_cost *to, const st_play_cost *c) {
    to->frames += c->frames;
    to->update_ms += c->update_ms;
    to->draw_ms += c->draw_ms;
    to->pixels += c->pixels;
    to->tris += c->tris;
    to->calls += c->calls;
    to->steps += c->steps;
    if (c->worst_update + c->worst_draw > to->worst_update + to->worst_draw) {
        to->worst_update = c->worst_update;
        to->worst_draw = c->worst_draw;
    }
    if (c->max_pixels > to->max_pixels) to->max_pixels = c->max_pixels;
    if (c->max_tris > to->max_tris) to->max_tris = c->max_tris;
    if (c->max_calls > to->max_calls) to->max_calls = c->max_calls;
    if (c->max_steps > to->max_steps) to->max_steps = c->max_steps;
    if (c->max_memory > to->max_memory) to->max_memory = c->max_memory;
}

/* the frames since the last look go to the screen they were on: the game says which one shows every few frames, and
 * frames during which it changed (loading the next map is slow once, not every frame) are left out */
static void file_costs(st_play *p) {
    char answer[128];
    if (!st_play_ask(p, "screen", answer, sizeof answer)) { memset(&p->now, 0, sizeof p->now); return; }
    char *tab = strchr(answer, '\t');
    bool is3 = tab && !strcmp(tab + 1, "3d");
    if (tab) *tab = 0;
    char name[sizeof p->now_name];
    snprintf(name, sizeof name, "%.*s", (int)sizeof name - 1, answer);
    if (name[0] && !strcmp(name, p->now_name)) {
        int at = -1;
        for (int i = 0; i < p->nscreens; i++) if (!strcmp(p->screen[i].name, name)) at = i;
        if (at < 0 && p->nscreens < ST_PLAY_SCREENS) {
            at = p->nscreens++;
            memset(&p->screen[at], 0, sizeof p->screen[at]);
            snprintf(p->screen[at].name, sizeof p->screen[at].name, "%s", name);
            p->screen[at].is_3d = is3;
        }
        if (at >= 0) add_cost(&p->screen[at], &p->now);
        p->screen_at = at;
    }
    snprintf(p->now_name, sizeof p->now_name, "%s", name);
    memset(&p->now, 0, sizeof p->now);
}

void st_play_costs_reset(st_play *p) {
    if (!p) return;
    p->nscreens = 0;
    p->screen_at = -1;
    p->now_name[0] = 0;
    memset(&p->now, 0, sizeof p->now);
}

static void timed_frame(st_play *p, int ticks, unsigned buttons) {
    double t0 = clock_ms();
    double steps = 0;
    for (int i = 0; i < ticks; i++) { tick(p, buttons); steps += kb_session_lua_steps(p->s, false); }
    double t1 = clock_ms();
    draw(p);
    double t2 = clock_ms();
    int n = ticks > 0 ? ticks : 1;
    st_play_cost c = { .frames = 1 };
    c.update_ms = c.worst_update = (t1 - t0) / n;
    c.draw_ms = c.worst_draw = t2 - t1;
    c.pixels = c.max_pixels = (double)kb_gfx_pixels() + kb3d_get_stats()->pixels;
    c.tris = c.max_tris = kb3d_get_stats()->tris_drawn;
    c.calls = c.max_calls = p->draw_calls;
    c.steps = c.max_steps = steps / n + kb_session_lua_steps(p->s, true);
    c.max_memory = st_play_memory(p);
    add_cost(&p->now, &c);
    if (p->now.frames >= ST_PLAY_WINDOW) file_costs(p);
    p->ms[p->ms_at] = (float)((t2 - t0) / n);
    p->ms_at = (p->ms_at + 1) % ST_PLAY_TIMES;
    if (p->ms_n < ST_PLAY_TIMES) p->ms_n++;
}

int st_play_advance(st_play *p, double now, unsigned buttons) {
    if (!p) return 0;
    if (!p->clock_started || p->paused) {
        p->clock_started = true;
        p->last = now;
        p->acc = p->paused ? 0 : TICK;   /* the first frame straight away */
        if (p->paused) return 0;
    }
    double dt = now - p->last;
    p->last = now;
    if (dt < 0) dt = 0;
    p->acc += dt;
    if (p->acc > 4 * TICK) p->acc = 4 * TICK;   /* the Studio was busy: let the game fall behind, not race */
    int n = (int)(p->acc / TICK + 1e-9);
    if (n <= 0) return 0;
    p->acc -= n * TICK;
    timed_frame(p, n, buttons);
    return n;
}

void st_play_step(st_play *p, unsigned buttons) {
    if (!p) return;
    timed_frame(p, 1, buttons);
    p->last = 0;
    p->clock_started = false;   /* the clock starts again from the next look at it */
}

void st_play_redraw(st_play *p) { if (p) draw(p); }

void st_play_pause(st_play *p, bool paused) {
    if (!p) return;
    p->paused = paused;
    p->clock_started = false;
    if (!paused) kb_input_update(0);   /* no button stays "just pressed" from before the pause */
}

bool st_play_ask(st_play *p, const char *cmd, char *out, size_t cap) {
    if (out && cap) out[0] = 0;
    if (!p) return false;
    return kb_session_call(p->s, "studio_debug", cmd, out, cap);
}

void st_play_note(st_play *p, const char *line) {
    if (!p) return;
    if (p->nlog == ST_PLAY_LOG) {
        memmove(p->log[0], p->log[1], sizeof p->log[0] * (ST_PLAY_LOG - 1));
        p->nlog--;
    }
    snprintf(p->log[p->nlog++], ST_PLAY_LINE, "%s", line);
}

void st_play_read_log(st_play *p) {
    if (!p) return;
    char cmd[40];
    snprintf(cmd, sizeof cmd, "log %ld", p->log_seq);
    static char answer[16384];
    if (!st_play_ask(p, cmd, answer, sizeof answer)) return;
    /* "seq<TAB>N" then "<n><TAB>text" a line */
    char *line = answer;
    while (line && *line) {
        char *next = strchr(line, '\n');
        if (next) *next++ = 0;
        char *tab = strchr(line, '\t');
        if (tab) {
            *tab = 0;
            if (!strcmp(line, "seq")) {
                long seq = strtol(tab + 1, NULL, 10);
                if (seq < p->log_seq) p->log_seq = 0;   /* the game started again */
            } else {
                long n = strtol(line, NULL, 10);
                if (n > p->log_seq) { st_play_note(p, tab + 1); p->log_seq = n; }
            }
        }
        line = next;
    }
}

bool st_play_failed(const st_play *p) { return !p || kb_session_failed(p->s); }
bool st_play_quit(const st_play *p) { return p && kb_session_quit_requested(p->s); }
const char *st_play_error(const st_play *p) { return p ? kb_session_error(p->s) : ""; }
size_t st_play_memory(const st_play *p) { return p ? kb_session_lua_memory(p->s) : 0; }

void st_play_times(const st_play *p, float *avg, float *max) {
    float sum = 0, top = 0;
    int n = p ? p->ms_n : 0;
    for (int i = 0; i < n; i++) {
        sum += p->ms[i];
        if (p->ms[i] > top) top = p->ms[i];
    }
    if (avg) *avg = n ? sum / (float)n : 0;
    if (max) *max = top;
}

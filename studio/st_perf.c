/* Kirabako Studio: how fast a game will run on a console (see st_perf.h). */
#include "st_perf.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kb_runtime.h"

/* Guesses, not measurements. All three are Cortex-A53 machines. Bunker 9 and Ring Garden, timed on a real RG CubeXX
 * (1.5 GHz), take ten to eleven times as long there as on the server computer where these jobs take 0.73, 0.46 and
 * 0.11 ms; the others are that by their clock: 1.0 GHz in the Compute Module 0, 1.2 GHz in the Pi 3B. */
static const st_device GUESS[ST_DEV_COUNT] = {
    [ST_DEV_KIRABAKO] = { "kirabako", "Kirabako handheld", 11.4, 7.2, 4.5, false },
    [ST_DEV_CUBEXX] = { "cubexx", "RG CubeXX", 7.6, 4.8, 3.0, false },
    [ST_DEV_PI3] = { "pi3", "Raspberry Pi 3B", 9.5, 6.0, 3.8, false },
    [ST_DEV_HERE] = { "here", "This computer", 1.0, 1.0, 1.0, true },
};

void st_device_guess(st_device *d, int which) {
    if (which >= 0 && which < ST_DEV_HERE) *d = GUESS[which];
}

static void path_of(char *out, size_t cap, const char *dir) { snprintf(out, cap, "%s/device-speeds.txt", dir); }

void st_devices_load(st_devices *v, const char *projects_dir) {
    memcpy(v->d, GUESS, sizeof GUESS);
    kb_speed here;
    kb_speed_mark(&here);
    v->d[ST_DEV_HERE].logic = here.logic > 0.001 ? here.logic : 1;
    v->d[ST_DEV_HERE].drawing = here.drawing > 0.001 ? here.drawing : 1;
    v->d[ST_DEV_HERE].screen = here.screen;
    v->ready = true;
    char path[1200], line[200];
    path_of(path, sizeof path, projects_dir);
    FILE *f = fopen(path, "r");
    if (!f) return;
    int version = 0;
    while (fgets(line, sizeof line, f)) {
        char id[12];
        double a, b, c;
        if (sscanf(line, "version %d", &version) == 1) continue;
        if (version != KB_MARK_VERSION || sscanf(line, "%11s %lf %lf %lf", id, &a, &b, &c) != 4) continue;
        if (!(a > 0.001 && b > 0.001 && c >= 0 && a < 1e5 && b < 1e5 && c < 1e4)) continue;
        for (int i = 0; i < ST_DEV_HERE; i++) {
            if (strcmp(v->d[i].id, id)) continue;
            v->d[i].logic = a;
            v->d[i].drawing = b;
            v->d[i].screen = c;
            v->d[i].measured = true;
        }
    }
    fclose(f);
}

bool st_devices_save(const st_devices *v, const char *projects_dir) {
    char path[1200];
    path_of(path, sizeof path, projects_dir);
    FILE *f = fopen(path, "w");
    if (!f) return false;
    fprintf(f, "# Kirabako Studio: how fast your consoles are (each one's Developer Mode, BENCHMARK): logic, drawing, screen\n"
               "version %d\n", KB_MARK_VERSION);
    for (int i = 0; i < ST_DEV_HERE; i++)
        if (v->d[i].measured) fprintf(f, "%s %.3f %.3f %.3f\n", v->d[i].id, v->d[i].logic, v->d[i].drawing, v->d[i].screen);
    return fclose(f) == 0;
}

double st_perf_frame(const st_devices *v, int which, double update_ms, double draw_ms) {
    const st_device *to = &v->d[which], *here = &v->d[ST_DEV_HERE];
    if (which == ST_DEV_HERE) return update_ms + draw_ms;
    return update_ms * to->logic / here->logic + draw_ms * to->drawing / here->drawing + to->screen;
}
double st_perf_average(const st_devices *v, int which, const st_play_cost *c) {
    return c->frames ? st_perf_frame(v, which, c->update_ms / c->frames, c->draw_ms / c->frames) : 0;
}
double st_perf_worst(const st_devices *v, int which, const st_play_cost *c) {
    return st_perf_frame(v, which, c->worst_update, c->worst_draw);
}

int st_perf_advice(const st_devices *v, int which, const st_play_cost *c, st_advice *out, int max) {
    int n = 0;
    if (!c->frames || max < 1) return 0;
    double f = c->frames, avg = st_perf_average(v, which, c), worst = st_perf_worst(v, which, c);
    double logic = st_perf_frame(v, which, c->update_ms / f, 0) - (which == ST_DEV_HERE ? 0 : v->d[which].screen);
    double drawing = avg - logic - (which == ST_DEV_HERE ? 0 : v->d[which].screen);
    double screens = c->pixels / f / ST_SCREENFUL, tris = c->tris / f, calls = c->calls / f, steps = c->steps / f;
    bool slow = avg > ST_FRAME_MS;
#define SAY(bad, ...) do { if (n < max) { out[n].serious = (bad); snprintf(out[n].text, sizeof out[n].text, __VA_ARGS__); n++; } } while (0)
    if (slow)
        SAY(true, "Too slow: about %.0f pictures a second instead of 60. Most of the time goes on %s.", 1000.0 / avg,
            logic > drawing ? "what the game works out (scripts, events, objects)" : "drawing");
    else if (worst > ST_FRAME_MS && f >= 60)
        SAY(false, "Fast enough on the whole, but its slowest frame takes %.0f ms: a stutter now and then.", worst);
    /* drawing */
    if (tris > 1500)
        SAY(slow && drawing > logic, "%.0f triangles a frame. Bring the fog nearer (the map's Map panel, Fog to: what it hides is not drawn), use fewer "
            "round shapes and simpler models.", tris);
    if (screens > 3)
        SAY(slow && drawing > logic, c->is_3d
            ? "Every frame draws %.1f screens of pixels: near things drawn over far ones. Bring the fog nearer, or put the camera where "
              "walls do not hide each other."
            : "Every frame draws %.1f screens of pixels. Clear tiles nobody sees behind the main layer, and use fewer large or scaled "
              "pictures over each other.", screens);
    if (!c->is_3d && calls > 900)
        SAY(slow && drawing > logic, "%.0f separate drawings a frame. Things that never move are cheaper as map tiles than as objects or as "
            "drawing in a script; so are smaller particle effects.", calls);
    /* logic */
    if (steps > 300)
        SAY(slow && logic >= drawing, "%.0f thousand Lua steps a frame. Do the heavy work less often: an event that runs every second "
            "instead of always, on_update that returns early when the player is far away.", steps);
    /* memory: a cartridge may use 64 MB */
    double mb = (double)c->max_memory / (1024.0 * 1024.0);
    if (mb > 40)
        SAY(mb > 60, "%.0f MB of memory of the 64 MB a game may use. Long audio files take the most: make them songs, or trim them.", mb);
#undef SAY
    return n;
}

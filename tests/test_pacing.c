/* Pictures in step with the screen: the handheld backend on an in-memory screen that takes a picture every
 * 16.672 ms (59.98 a second, like the RG CubeXX), with games that need different amounts of time. Linux only.
 *
 *   test_pacing          the checks (generous: a busy build machine must not fail them)
 *   test_pacing -v       also prints what was measured */
#define _GNU_SOURCE
#include "kirabako/kirabako.h"
#include "kirabako/kb_handheld.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6; }

#define FRAMES 420
#define SKIP 180            /* the first three seconds: the screen's pace is still being measured */
static struct { double work, extra; int every, n, ticks, single, tick0; double t0, t1; } G;

static void upd(void *u) { (void)u; G.ticks++; }
static void drw(void *u) {
    (void)u;
    if (G.n == SKIP) { G.t0 = now_ms(); G.tick0 = G.ticks; G.single = 0; }
    static int last;
    if (G.n > SKIP && G.ticks - last == 1) G.single++;
    last = G.ticks;
    G.n++;
    kb_cls((kb_color)(G.n & 1));
    double w = G.work + (G.every && G.n % G.every == 0 ? G.extra : 0), t = now_ms();
    while (now_ms() - t < w) {}
    if (G.n == FRAMES) { G.t1 = now_ms(); kb_quit(); }
}

/* pictures a second, and how many of 100 came exactly one step of the game after the one before */
static void game(double work, int every, double extra, double *fps, double *even, double *speed) {
    memset(&G, 0, sizeof G);
    G.work = work; G.every = every; G.extra = extra;
    kb_config cfg = kb_config_default(kb_hal_linuxdev());
    kb_app app = { "pacing", NULL, NULL, upd, drw, NULL };
    kb_run(&app, &cfg);
    int n = FRAMES - SKIP - 1;
    *fps = n * 1000.0 / (G.t1 - G.t0 - G.work);
    *even = 100.0 * G.single / n;
    *speed = (G.ticks - G.tick0) * 1000.0 / (G.t1 - G.t0 - G.work);
}

int main(int argc, char **argv) {
    bool talk = argc > 1 && !strcmp(argv[1], "-v");
    setenv("KIRABAKO_FBDEV", "mem:720x720", 1);
    setenv("KIRABAKO_FAKE_VSYNC", "16672", 1);
    setenv("KIRABAKO_INPUT_DIR", "/nonexistent", 1);
    setenv("KIRABAKO_ALSA_DEVICE", "kirabako-test-no-such-device", 1);
    static const struct { double work; int every; double extra; double fps; } T[] = {
        { 2, 0, 0, 57 }, { 8, 0, 0, 57 }, { 14.5, 0, 0, 55 }, { 9, 10, 10, 55 }, { 20, 0, 0, 40 } };
    int bad = 0;
    for (int one = talk ? 1 : 0; one >= 0; one--) {
        if (one) setenv("KIRABAKO_SHOW_THREAD", "0", 1); else unsetenv("KIRABAKO_SHOW_THREAD");
        for (size_t i = 0; i < sizeof T / sizeof *T; i++) {
            double fps, even, speed;
            game(T[i].work, T[i].every, T[i].extra, &fps, &even, &speed);
            if (talk) printf("%-11s work %4.1f ms%s: %5.1f pictures a second, %5.1f%% of them one step on, game speed %5.1f\n", one ? "one thread" : "two threads",
                             T[i].work, T[i].every ? " (+10 every 10th)" : "", fps, even, speed);
            if (!one && (fps < T[i].fps || fps > 61.5 || speed < 56 || speed > 62)) { printf("FAIL: work %.1f: %.1f pictures, speed %.1f\n", T[i].work, fps, speed); bad++; }
        }
    }
    printf("test_pacing: %d failures\n", bad);
    return bad != 0;
}

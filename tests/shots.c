/* kirabako-shots: renders review screenshots of the built-in demos and games (headless, no window).
 * Usage: kirabako-shots <output-dir>   → writes <title>-<n>.png (240×240) */
#include "kb_test.h"
#include "demos.h"
#include "os_builtins.h"

#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define BM(x) KB_BTN_MASK(KB_BTN_##x)

static const char *g_dir;
static int16_t g_mix[2048];
static int g_shots;

static void step(const kb_app *a, kb_buttons b) {
    kb_input_update(b);
    kb_palette_cycle_tick();
    if (a->update) a->update(a->user);
    kb_target(NULL);
    kb_draw_state_reset();
    if (a->draw) a->draw(a->user);
    kb_audio_mix(g_mix, 735);
}
static void run(const kb_app *a, kb_buttons b, int n) { for (int i = 0; i < n; i++) step(a, b); }
static void tap(const kb_app *a, kb_buttons b) { step(a, b); run(a, 0, 24); }

static void shot(const char *name, int n) {
    char path[512];
    snprintf(path, sizeof path, "%s/%s-%d.png", g_dir, name, n);
    kb_frame_report r = kbt_frame();
    if (kb_png_write(path, kbt_argb, KB_SCREEN_W, KB_SCREEN_H) != 0 || !r.ok) fprintf(stderr, "problem with %s (colours %d)\n", path, r.unique_opaque);
    else { printf("%s (%d colours)\n", path, r.unique_opaque); g_shots++; }
}

static void shut(kb_app *a) { if (a->shutdown) a->shutdown(a->user); kb_audio_stop_all(); kb_palette_cycle_clear(); kb_palette_map_reset(); }

int main(int argc, char **argv) {
    (void)kbt_failures; (void)kbt_checks; (void)kbt_current;   /* shared harness globals, unused here */
    g_dir = argc > 1 ? argv[1] : ".";
    kb_app a;
    kb_engine_init();
    a = os_app_plasma(); a.init(0);
    run(&a, 0, 90); shot("plasma", 1);
    tap(&a, BM(A)); run(&a, 0, 100); shot("plasma", 2);
    tap(&a, BM(A)); tap(&a, BM(C)); run(&a, 0, 100); shot("plasma", 3);
    shut(&a);
    kb_engine_init();
    a = os_app_tunnel(); a.init(0);
    run(&a, 0, 140); shot("tunnel", 1);
    run(&a, BM(LEFT), 30); run(&a, 0, 100); shot("tunnel", 2);
    shut(&a);
    kb_engine_init();
    a = os_app_teapot(); a.init(0);
    run(&a, 0, 120); shot("teapot", 1);
    tap(&a, BM(C)); run(&a, 0, 60); shot("teapot", 2);
    tap(&a, BM(C)); run(&a, 0, 60); shot("teapot", 3);
    tap(&a, BM(A)); run(&a, 0, 60); shot("teapot", 4);
    shut(&a);
    kb_engine_init();
    a = os_app_rings(); a.init(0);
    run(&a, 0, 150); shot("rings", 1);
    tap(&a, BM(B)); run(&a, 0, 100); shot("rings", 2);
    shut(&a);
    kb_engine_init();
    a = os_app_blockfall(); a.init(0);
    for (int i = 0; i < 900; i++) step(&a, (i % 37 == 5) ? BM(UP) : (i % 11 == 3) ? BM(LEFT) : (i % 17 == 2) ? BM(A) : (i % 23 == 1) ? BM(RIGHT) : 0);
    run(&a, 0, 20); shot("blockfall", 1);
    shut(&a);
    kb_engine_init();
    a = os_app_mochi_quest(); a.init(0);
    run(&a, 0, 30); shot("quest", 1);
    run(&a, BM(UP), 30); tap(&a, BM(A)); shot("quest", 2);
    quest_debug_teleport(1, 7 * 16 + 8.0f, 9 * 16 + 8.0f, 1); run(&a, 0, 40); shot("quest", 3);
    quest_debug_teleport(6, 7 * 16 + 8.0f, 10 * 16 + 8.0f, 1); run(&a, 0, 50); shot("quest", 4);
    quest_debug_teleport(2, 7 * 16 + 8.0f, 6 * 16 + 8.0f, 1); run(&a, 0, 10); step(&a, BM(C)); run(&a, 0, 4); shot("quest", 5);
    shut(&a);
    kb_engine_init();
    a = os_app_deep_delve(); a.init(0);
    delve_debug_god();
    run(&a, 0, 30); shot("delve", 1);
    tap(&a, BM(UP)); tap(&a, BM(UP)); tap(&a, BM(RIGHT)); shot("delve", 2);
    delve_debug_set(6, 5, 1, false, false); run(&a, 0, 30); shot("delve", 3);
    delve_debug_set(6, 3, 2, false, false); run(&a, 0, 30); shot("delve", 4);
    delve_debug_set(8, 3, 0, false, false); run(&a, 0, 30); shot("delve", 5);
    delve_debug_set(2, 8, 2, true, false); run(&a, 0, 40); shot("delve", 6);
    step(&a, BM(C)); run(&a, 0, 4); shot("delve", 7);
    shut(&a);
    kb_engine_init();
    a = os_app_bunker9(); a.init(0);
    bunker_debug_god();
    run(&a, 0, 30); shot("bunker", 1);
    bunker_debug_set(5.5f, 3.5f, (float)M_PI * 0.5f, false); run(&a, BM(UP), 20); run(&a, 0, 30); shot("bunker", 2);
    bunker_debug_set(10.5f, 4.6f, 0.0f, false); run(&a, 0, 50); step(&a, BM(A)); step(&a, BM(A)); shot("bunker", 3);
    bunker_debug_set(12.5f, 13.5f, (float)M_PI * 0.75f, false); run(&a, 0, 30); shot("bunker", 4);
    bunker_debug_set(5.5f, 19.5f, -(float)M_PI * 0.5f, true); run(&a, 0, 60); shot("bunker", 5);
    bunker_debug_set(20.0f, 13.5f, (float)M_PI, false); run(&a, 0, 30); shot("bunker", 6);
    shut(&a);
    kb_engine_init();
    a = os_app_palette_studio(); a.init(0);
    run(&a, 0, 10); shot("studio", 1);
    tap(&a, BM(RIGHT)); tap(&a, BM(RIGHT)); run(&a, BM(A), 120); tap(&a, BM(C)); shot("studio", 2);
    tap(&a, BM(C)); tap(&a, BM(START)); shot("studio", 3);
    run(&a, BM(DOWN), 1); run(&a, 0, 4); run(&a, BM(DOWN), 1); run(&a, 0, 4); run(&a, BM(DOWN), 1); run(&a, 0, 4);
    run(&a, BM(DOWN), 1); run(&a, 0, 4); tap(&a, BM(A)); shot("studio", 4);
    shut(&a);
    printf("%d screenshots\n", g_shots);
    return g_shots == 0;
}

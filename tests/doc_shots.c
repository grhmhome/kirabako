/* kirabako-doc-shots: the pictures of Kirabako OS and Kirabako Studio on the project's pages, made without a window.
 * Usage: kirabako-doc-shots OUTDIR SOURCE_DIR   (scripts/make-screenshots.sh calls it) */
#include "kb_test.h"
#include "os.h"
#include "st_app.h"
#include "kirabako/kb_platform.h"

#define BM(x) KB_BTN_MASK(KB_BTN_##x)

static const char *out_dir;
static kb_app os;

static void step(kb_buttons b) {
    static int16_t mix[2048];
    kb_input_update(b);
    kb_palette_cycle_tick();
    os.update(os.user);
    kb_target(NULL);
    kb_draw_state_reset();
    os.draw(os.user);
    kb_audio_mix(mix, 735);
}
static void run(int n) { for (int i = 0; i < n; i++) step(0); }
static void tap(kb_buttons b) { step(b); step(b); run(24); }
static void os_shot(const char *name) {
    char p[512];
    kb_frame_report r = kbt_frame();
    snprintf(p, sizeof p, "%s/os-%s.png", out_dir, name);
    if (!r.ok || kb_png_write(p, kbt_argb, KB_SCREEN_W, KB_SCREEN_H) != 0) fprintf(stderr, "problem with %s\n", p);
}
static void start_os(const char *data, const char *card) {
    os_config cfg = { .data_dir = data, .games_dirs = card, .allow_native = true };
    kb_engine_init();
    os = os_app(&cfg);
    os.init(os.user);
    run(60);
}

static st_app *app;
static double now = 1.0;
static void st_shot(const char *name) {
    for (int i = 0; i < 6; i++) { now += 1.0 / 60; st_app_frame(app, 1440, 900, now); }
    char p[512];
    snprintf(p, sizeof p, "%s/studio-%s.png", out_dir, name);
    if (kb_png_write(p, app->canvas.px, app->canvas.w, app->canvas.h) != 0) fprintf(stderr, "problem with %s\n", p);
}

int main(int argc, char **argv) {
    (void)kbt_failures; (void)kbt_checks; (void)kbt_current;
    if (argc < 3) { fprintf(stderr, "usage: kirabako-doc-shots OUTDIR SOURCE_DIR\n"); return 2; }
    out_dir = argv[1];
    char data[512], games[512], fonts[512];
    snprintf(data, sizeof data, "%s/tmp-os", out_dir);
    snprintf(games, sizeof games, "%s/games/cartridges", argv[2]);
    snprintf(fonts, sizeof fonts, "%s/studio/assets/fonts", argv[2]);
    kb_platform_mkdirs(data);

    start_os(data, games);
    os_shot("home");
    tap(BM(A)); os_shot("library");
    tap(BM(A)); os_shot("games");
    tap(BM(B)); tap(BM(B)); tap(BM(DOWN)); tap(BM(DOWN)); tap(BM(A));   /* Settings, on Controller */
    tap(BM(DOWN)); tap(BM(DOWN)); tap(BM(A)); run(20); os_shot("theme-1");
    for (int i = 0; i < 5; i++) tap(BM(DOWN));
    os_shot("theme-2");
    for (int i = 0; i < 6; i++) tap(BM(DOWN));
    os_shot("theme-3");
    os.shutdown(os.user);

    kb_engine_init();
    app = st_app_create(fonts, 1.0f, "Kirabako Projects");
    if (!app) { fprintf(stderr, "no Studio (fonts in %s?)\n", fonts); return 1; }
    snprintf(app->examples_dir, sizeof app->examples_dir, "%s/studio/assets/examples", argv[2]);
    snprintf(app->templates_dir, sizeof app->templates_dir, "%s/studio/assets/templates", argv[2]);
    st_shot("start");
    if (!st_app_open_example(app, "Lantern Meadow.kbproj")) fprintf(stderr, "no example\n");
    static const char *const tab[ST_TAB_COUNT] = { "game", "art", "sound", "world", "objects", "scripts" };
    for (int t = 0; t < ST_TAB_COUNT; t++) { st_app_tab(app, (st_tab)t); st_shot(tab[t]); }
    return 0;
}

/* Any-size displays: the console picture is always square, centred, inside the display, with black
 * borders elsewhere; pixel-perfect mode uses whole-number scales. Plus OS Display settings. */
#include "kb_test.h"
#include "os.h"

static void check_layout(int w, int h, kb_scale_mode m, int panel) {
    kb_layout L;
    CHECK(kb_layout_compute(w, h, m, panel, 0, &L));
    CHECK(L.size >= 1);
    /* inside the display */
    CHECK(L.x >= 0 && L.y >= 0);
    CHECK(L.x + L.size + L.panel_w <= w);
    CHECK(L.y + L.size <= h);
    /* centred (borders equal to within one pixel) */
    int left = L.x, right = w - (L.x + L.size + L.panel_w), top = L.y, bottom = h - (L.y + L.size);
    CHECK(right - left == 0 || right - left == 1);
    CHECK(bottom - top == 0 || bottom - top == 1);
    if (m == KB_SCALE_INTEGER && !L.downscaled) {
        CHECK(L.size % KB_SCREEN_W == 0);
        CHECK_EQ(L.integer_scale, L.size / KB_SCREEN_W);
        /* the next whole-number scale would not fit */
        long nxt = (long)(L.integer_scale + 1);
        CHECK(nxt * (KB_SCREEN_W + panel) > w || nxt * KB_SCREEN_H > h);
    }
    if (m == KB_SCALE_FIT && !panel) {
        int mn = w < h ? w : h;
        CHECK(L.size == mn || L.size == mn - 1);   /* fills the short side */
    }
    CHECK_EQ(L.downscaled, L.size < KB_SCREEN_W);
    if (panel) { CHECK_EQ(L.panel_x, L.x + L.size); CHECK(L.panel_w > 0 || L.size < 3); }
}

static void test_common_displays(void) {
    static const int sizes[][2] = {
        { 240, 240 }, { 320, 240 }, { 480, 320 }, { 640, 480 }, { 800, 480 }, { 480, 800 }, { 720, 720 },
        { 1024, 600 }, { 1280, 720 }, { 1280, 800 }, { 1366, 768 }, { 1920, 1080 }, { 1080, 1920 }, { 2560, 1440 },
        { 3440, 1440 }, { 3840, 2160 }, { 7680, 4320 }, { 128, 128 }, { 160, 128 }, { 239, 600 }, { 1, 1 },
    };
    for (size_t i = 0; i < sizeof sizes / sizeof sizes[0]; i++)
        for (int m = 0; m < KB_SCALE_MODE_COUNT; m++) {
            check_layout(sizes[i][0], sizes[i][1], (kb_scale_mode)m, 0);
            check_layout(sizes[i][0], sizes[i][1], (kb_scale_mode)m, 160);
        }
    kb_layout L;
    /* spot values people will actually see */
    kb_layout_compute(1280, 720, KB_SCALE_INTEGER, 0, 0, &L);   /* ClockworkPi uConsole */
    CHECK(L.size == 720 && L.x == 280 && L.y == 0 && L.integer_scale == 3);
    kb_layout_compute(1920, 1080, KB_SCALE_INTEGER, 0, 0, &L);  /* 1080p TV: 4x, 960 square */
    CHECK(L.size == 960 && L.x == 480 && L.y == 60 && L.integer_scale == 4);
    kb_layout_compute(1920, 1080, KB_SCALE_FIT, 0, 0, &L);      /* fill: 1080 square (4.5x) */
    CHECK(L.size == 1080 && L.x == 420 && L.y == 0 && L.integer_scale == 0);
    kb_layout_compute(800, 480, KB_SCALE_INTEGER, 0, 0, &L);    /* common Pi touchscreen */
    CHECK(L.size == 480 && L.x == 160 && L.y == 0);
    kb_layout_compute(480, 800, KB_SCALE_INTEGER, 0, 0, &L);    /* portrait */
    CHECK(L.size == 480 && L.x == 0 && L.y == 160);
    kb_layout_compute(240, 240, KB_SCALE_INTEGER, 0, 0, &L);
    CHECK(L.size == 240 && L.x == 0 && L.y == 0 && !L.downscaled);
    kb_layout_compute(128, 128, KB_SCALE_INTEGER, 0, 0, &L);    /* tiny: shrinks, flagged */
    CHECK(L.size == 128 && L.downscaled);
    CHECK(!kb_layout_compute(0, 100, KB_SCALE_INTEGER, 0, 0, &L));
    CHECK(!kb_layout_compute(100, -1, KB_SCALE_FIT, 0, 0, &L));
}

static void test_random_displays(void) {
    for (int i = 0; i < 20000; i++) {
        int w = kbt_range(1, 8000), h = kbt_range(1, 8000);
        check_layout(w, h, (kb_scale_mode)(i & 1), (i % 3 == 0) ? 160 : 0);
        if (kbt_failures) break;
    }
}

static void test_engine_reports_layout(void) {
    kb_hal *hal = kb_hal_headless();
    kb_hal_headless_set_output(hal, 1280, 720);
    kb_app app = { "x", NULL, NULL, NULL, NULL, NULL };
    kb_config cfg = kb_config_default(hal);
    cfg.max_frames = 2;
    cfg.fixed_step_no_sleep = true;
    kb_run(&app, &cfg);
    const kb_layout *L = kb_display_layout();
    CHECK(L->out_w == 1280 && L->out_h == 720 && L->size == 720 && L->x == 280);
    cfg.present.scale_mode = KB_SCALE_FIT;
    kb_hal_headless_set_output(hal, 1920, 1080);
    kb_run(&app, &cfg);
    CHECK(L->size == 1080 && L->x == 420);
    kb_hal_headless_set_output(hal, 0, 0);
}

static kb_buttons S[400];
static int SN;
static void tap(kb_buttons m) { S[SN++] = m; S[SN++] = m; S[SN++] = 0; S[SN++] = 0; }

static void test_os_display_settings(void) {
    const char *dir = "test_display_data";
    kb_platform_mkdirs(dir);
    remove("test_display_data/settings.cfg");
    kb_hal *hal = kb_hal_headless();
    kb_hal_headless_set_output(hal, 1280, 720);
    SN = 0;
#define B(x) KB_BTN_MASK(KB_BTN_##x)
    tap(B(DOWN)); tap(B(DOWN)); tap(B(A));      /* Settings */
    tap(B(DOWN)); tap(B(DOWN)); tap(B(DOWN)); tap(B(A));   /* Display */
    tap(B(RIGHT));                               /* scaling → fill */
    tap(B(DOWN)); tap(B(RIGHT));                 /* rotation → 90 */
    tap(B(B));                                   /* save */
    kb_hal_headless_script(hal, S, SN);
    kb_config cfg = kb_config_default(hal);
    cfg.max_frames = (uint64_t)SN + 3;
    cfg.fixed_step_no_sleep = true;
    cfg.validate = KB_VALIDATE_EVERY_FRAME;
    os_config oc = { .data_dir = dir };
    kb_app app = os_app(&oc);
    kb_run(&app, &cfg);
    CHECK_EQ(kb_get_stats()->failed_frames, 0);
    CHECK_EQ(os_current_scene(), OS_SCENE_SETTINGS);
    CHECK_EQ(os_settings_get()->scale, KB_SCALE_FIT);
    CHECK_EQ(os_settings_get()->rotation, KB_ORIENT_90);
    CHECK_EQ(kb_present_options()->scale_mode, KB_SCALE_FIT);
    CHECK_EQ(kb_hal_headless_last_opts(hal)->orientation, KB_ORIENT_90);
    size_t n;
    char *t = os_file_read("test_display_data/settings.cfg", 4096, &n);
    CHECK(t && strstr(t, "scale = fill") && strstr(t, "rotation = 90"));
    free(t);
    /* next boot restores it */
    SN = 0;
    S[SN++] = 0;
    kb_hal_headless_script(hal, S, SN);
    cfg.max_frames = 3;
    cfg.present.scale_mode = KB_SCALE_INTEGER;
    cfg.present.orientation = KB_ORIENT_0;
    app = os_app(&oc);
    kb_run(&app, &cfg);
    CHECK_EQ(kb_present_options()->scale_mode, KB_SCALE_FIT);
    CHECK_EQ(kb_present_options()->orientation, KB_ORIENT_90);
    CHECK(kb_display_layout()->size == 720);
    kb_hal_headless_script(hal, NULL, 0);
    kb_hal_headless_set_output(hal, 0, 0);
    /* settings parser tolerance */
    os_settings s;
    os_settings_defaults(&s);
    const char *junk = "scale = stretch\nrotation = 45\n";
    os_settings_load(&s, junk, strlen(junk));
    CHECK(s.scale == KB_SCALE_INTEGER && s.rotation == KB_ORIENT_0);
    os_settings_defaults(&s);
    os_settings_apply(&s);
}

int main(void) {
    kb_log_set_stderr(false);
    RUN(test_common_displays);
    RUN(test_random_displays);
    RUN(test_engine_reports_layout);
    RUN(test_os_display_settings);
    TEST_MAIN_END();
}

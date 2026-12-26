/* Main loop on the headless HAL: scripted input, validation, cycling tick, screenshots. */
#include "kb_test.h"
#include <string.h>

typedef struct { int inits, updates, draws, shutdowns, a_presses; bool corrupt; } probe;

static bool p_init(void *u) { ((probe *)u)->inits++; return true; }
static void p_update(void *u) {
    probe *p = (probe *)u;
    p->updates++;
    if (kb_btnp(KB_BTN_A)) p->a_presses++;
}
static void p_draw(void *u) {
    probe *p = (probe *)u;
    p->draws++;
    kb_cls(0);
    for (int i = 0; i < 5; i++) kb_rectfill(i * 48, 0, 48, 240, (kb_color)i);
    if (p->corrupt && p->draws == 5) kb_screen()->pixels[100] = 42;   /* simulated rogue native write */
}
static void p_shutdown(void *u) { ((probe *)u)->shutdowns++; }

static void test_run_headless(void) {
    probe p = { 0 };
    kb_app app = { "probe", &p, p_init, p_update, p_draw, p_shutdown };
    static kb_buttons script[10];
    script[3] = KB_BTN_MASK(KB_BTN_A);
    script[4] = KB_BTN_MASK(KB_BTN_A);
    script[7] = KB_BTN_MASK(KB_BTN_A);
    kb_hal *hal = kb_hal_headless();
    kb_hal_headless_script(hal, script, 10);
    kb_config cfg = kb_config_default(hal);
    cfg.max_frames = 10;
    cfg.fixed_step_no_sleep = true;
    cfg.validate = KB_VALIDATE_EVERY_FRAME;
    cfg.screenshot_at_exit = "test_core_frame.png";
    CHECK_EQ(kb_run(&app, &cfg), 0);
    CHECK_EQ(p.inits, 1);
    CHECK_EQ(p.updates, 10);
    CHECK_EQ(p.draws, 10);
    CHECK_EQ(p.shutdowns, 1);
    CHECK_EQ(p.a_presses, 2);
    const kb_stats *st = kb_get_stats();
    CHECK_EQ(st->frame, 10);
    CHECK_EQ(st->validated_frames, 10);
    CHECK_EQ(st->failed_frames, 0);
    CHECK_EQ(st->last_report.unique_opaque, 5);
    const uint32_t *f = kb_hal_headless_last_frame(hal);
    CHECK(f != NULL);
    if (f) CHECK_EQ(f[0] & 0xFFFFFF, kb_rgb_pack(kb_theme_get(0)->colors[0]));
    FILE *png = fopen("test_core_frame.png", "rb");
    CHECK(png != NULL);
    if (png) {
        unsigned char sig[8] = { 0 };
        CHECK_EQ(fread(sig, 1, 8, png), 8);
        CHECK(sig[0] == 137 && sig[1] == 'P' && sig[2] == 'N' && sig[3] == 'G');
        fseek(png, 0, SEEK_END);
        CHECK(ftell(png) > 240 * 240 * 3);
        fclose(png);
    }
    kb_hal_headless_script(hal, NULL, 0);
}

static void test_validator_catches_rogue_frame(void) {
    probe p = { 0 };
    p.corrupt = true;
    kb_app app = { "rogue", &p, p_init, p_update, p_draw, p_shutdown };
    kb_config cfg = kb_config_default(kb_hal_headless());
    cfg.max_frames = 8;
    cfg.fixed_step_no_sleep = true;
    cfg.validate = KB_VALIDATE_EVERY_FRAME;
    kb_run(&app, &cfg);
    const kb_stats *st = kb_get_stats();
    CHECK_EQ(st->failed_frames, 1);              /* exactly the corrupted frame */
    CHECK(kb_violations()->count[KB_VSRC_FRAMEBUFFER] >= 1);
}

static bool cyc_init(void *u) { (void)u; kb_palette_cycle_add(0, 4, 1, 1); return true; }
static void cyc_draw(void *u) { (void)u; kb_cls(0); }

static void test_loop_ticks_palette_cycles(void) {
    kb_app app = { "cycle", NULL, cyc_init, NULL, cyc_draw, NULL };
    kb_config cfg = kb_config_default(kb_hal_headless());
    cfg.max_frames = 3;
    cfg.fixed_step_no_sleep = true;
    kb_run(&app, &cfg);
    const uint32_t *f = kb_hal_headless_last_frame(kb_hal_headless());
    /* map rotated 3 steps forward: index 0 now shows slot 2 */
    CHECK(f != NULL);
    if (f) CHECK_EQ(f[0] & 0xFFFFFF, kb_rgb_pack(kb_theme_get(0)->colors[2]));
}

static void test_hud_is_palette_safe(void) {
    kb_cls(2);
    kb_draw_dev_hud();
    kb_frame_report r = kbt_frame();
    CHECK(r.ok);
    CHECK(r.unique_opaque <= 5);
}

static void test_memory_text(void) {
    char b[64];
    kb_platform_format_memory(8602, 1048576, b, sizeof b);   CHECK(strcmp(b, "8.4 MB of 1 GB") == 0);
    kb_platform_format_memory(8602, 16777216, b, sizeof b);  CHECK(strcmp(b, "8.4 MB of 16 GB") == 0);
    kb_platform_format_memory(8602, 1572864, b, sizeof b);   CHECK(strcmp(b, "8.4 MB of 1.5 GB") == 0);
    kb_platform_format_memory(8602, 524288, b, sizeof b);    CHECK(strcmp(b, "8.4 MB of 512 MB") == 0);
    kb_platform_format_memory(8602, -1, b, sizeof b);        CHECK(strcmp(b, "8.4 MB") == 0);
    kb_platform_format_memory(-1, -1, b, sizeof b);          CHECK(strcmp(b, "unknown") == 0);
    /* this machine: the total is known and bigger than what this test uses */
    long total = kb_platform_total_kb(), used = kb_platform_rss_kb();
    CHECK(total > 0);
    CHECK(used > 0 && used < total);
#ifdef __linux__
    CHECK(total % (256L * 1024) == 0);   /* rounded to whole 256 MB */
#endif
}

int main(void) {
    kb_log_set_stderr(false);
    RUN(test_run_headless);
    RUN(test_validator_catches_rogue_frame);
    RUN(test_loop_ticks_palette_cycles);
    RUN(test_hud_is_palette_safe);
    RUN(test_memory_text);
    TEST_MAIN_END();
}

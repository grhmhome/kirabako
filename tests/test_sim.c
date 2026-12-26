/* Simulator-level behaviour on the headless HAL: power/reset/pause/mute/effects via host requests,
 * the debugger panel (palette-safe, every page) and key rebinding end to end. */
#include "kb_test.h"
#include "palette_lab.h"
#include "sim_panel.h"

static void check_panel_image(const uint32_t *argb) {
    uint32_t cols[16], cnt[16];
    int u = kb_count_unique_rgb(argb, SIM_PANEL_W * SIM_PANEL_H, cols, cnt, 16);
    CHECK(u >= 2 && u <= 5);
    const kb_palette *p = sim_panel_palette();
    for (int k = 0; k < u && k < 16; k++) {
        bool in = false;
        for (int i = 0; i < 5; i++) if (kb_rgb_pack(p->colors[i]) == cols[k]) in = true;
        CHECK(in);
    }
}

typedef struct { int inits, shutdowns, updates; } counter;
static bool c_init(void *u) { ((counter *)u)->inits++; return true; }
static void c_update(void *u) { ((counter *)u)->updates++; }
static void c_draw(void *u) { (void)u; kb_cls(1); kb_text("x", 1, 1, 4); }
static void c_shutdown(void *u) { ((counter *)u)->shutdowns++; }

static void test_power_reset_pause_mute_effects(void) {
    static uint32_t host[40];
    memset(host, 0, sizeof host);
    host[5] = KB_HOST_RESET;
    host[8] = KB_HOST_PAUSE;    /* frames 8..11 paused */
    host[12] = KB_HOST_PAUSE;
    host[15] = KB_HOST_POWER;   /* off for frames 15..19 */
    host[20] = KB_HOST_POWER;   /* back on */
    host[22] = KB_HOST_MUTE;
    host[23] = KB_HOST_CYCLE_EFFECT | KB_HOST_CYCLE_SCALE | KB_HOST_ROTATE | KB_HOST_FULLSCREEN | KB_HOST_TOGGLE_HUD;
    counter c = { 0 };
    kb_app app = { "counter", &c, c_init, c_update, c_draw, c_shutdown };
    kb_hal *hal = kb_hal_headless();
    kb_hal_headless_script_host(hal, host, 40);
    kb_config cfg = kb_config_default(hal);
    cfg.max_frames = 30;
    cfg.fixed_step_no_sleep = true;
    kb_audio_set_mute(false);
    kb_run(&app, &cfg);
    CHECK_EQ(c.inits, 3);       /* start, reset, power-on */
    CHECK_EQ(c.shutdowns, 3);   /* reset, power-off, exit */
    CHECK_EQ(c.updates, 30 - 4 - 5);   /* 4 paused frames, 5 powered-off frames */
    CHECK(kb_audio_muted());
    const kb_present_opts *o = kb_hal_headless_last_opts(hal);
    CHECK_EQ(o->effect, KB_EFFECT_SCANLINES);
    CHECK_EQ(o->scale_mode, KB_SCALE_FIT);
    CHECK_EQ(o->orientation, KB_ORIENT_90);
    CHECK(o->fullscreen);
    CHECK(kb_get_stats()->hud);
    CHECK(kb_get_stats()->powered);
    kb_audio_set_mute(false);
    kb_hal_headless_script_host(hal, NULL, 0);
}

static void test_panel_pages_are_palette_safe(void) {
    static sim_panel p;
    CHECK(sim_panel_init(&p, NULL));
    kb_present_opts o;
    memset(&o, 0, sizeof o);
    kb_palette_set(kb_theme_get(30));
    for (int pg = 0; pg < SIM_PAGE_COUNT; pg++) {
        p.page = pg;
        p.raw_buttons = (kb_buttons)(pg * 0x2A5);
        kb_log(KB_LOG_ERROR, "log line %d with a fairly long message that will be truncated", pg);
        sim_panel_render(&p, kb_hal_headless(), &o);
        check_panel_image(p.argb);
    }
    /* rendering the panel must not disturb the game's draw state or screen */
    kb_cls(2);
    kb_camera(7, 9);
    sim_panel_render(&p, kb_hal_headless(), &o);
    int cx, cy;
    kb_camera_get(&cx, &cy);
    CHECK(cx == 7 && cy == 9);
    CHECK(kb_get_target() == kb_screen());
    CHECK_EQ(kbt_count_index(2), KB_SCREEN_W * KB_SCREEN_H);
    CHECK_EQ(kb_surface_live_count(), 0);   /* panel is not counted as a game surface */
    sim_panel_shutdown(&p);
}

static void test_rebinding_end_to_end(void) {
    static const char *keys[40];
    static uint32_t host[40];
    static kb_buttons pad[40];
    memset(keys, 0, sizeof keys); memset(host, 0, sizeof host);
    for (int i = 0; i < 40; i++) pad[i] = KB_BTN_MASK(KB_BTN_A);   /* held throughout */
    static const char *const names[KB_BTN_COUNT] = { "I", "K", "J", "L", "Space", "Left Ctrl", "V", "Q", "E", "Tab", "Backspace" };
    host[2] = KB_HOST_REBIND;
    for (int b = 0; b < KB_BTN_COUNT; b++) keys[3 + b] = names[b];
    const char *path = "test_sim_input.cfg";
    remove(path);
    static sim_panel p;
    CHECK(sim_panel_init(&p, path));
    counter c = { 0 };
    kb_app app = { "counter", &c, c_init, c_update, c_draw, c_shutdown };
    kb_hal *hal = kb_hal_headless();
    kb_hal_headless_script(hal, pad, 40);
    kb_hal_headless_script_host(hal, host, 40);
    kb_hal_headless_script_keys(hal, keys, 40);
    kb_config cfg = kb_config_default(hal);
    cfg.max_frames = 3 + KB_BTN_COUNT + 2;
    cfg.fixed_step_no_sleep = true;
    cfg.hooks = sim_panel_hooks(&p);
    kb_run(&app, &cfg);
    CHECK(!p.rebinding);
    CHECK(p.visible && p.page == SIM_PAGE_INPUT);
    CHECK(!kb_btn(KB_BTN_A));   /* controller suppressed right after rebinding */
    kb_keymap_entry e[64];
    int n = hal->get_bindings(hal, e, 64);
    CHECK_EQ(n, KB_BTN_COUNT);
    for (int i = 0; i < n; i++) CHECK(strcmp(e[i].key, names[e[i].button]) == 0);
    FILE *f = fopen(path, "rb");
    CHECK(f != NULL);
    if (f) {
        char buf[2048];
        size_t len = fread(buf, 1, sizeof buf, f);
        fclose(f);
        kb_keymap_entry back[64];
        char err[64];
        CHECK_EQ(kb_keymap_parse(buf, len, back, 64, err, sizeof err), KB_BTN_COUNT);
        CHECK(strcmp(back[KB_BTN_SELECT].key, "Backspace") == 0);
    }
    /* Escape cancels and leaves bindings alone */
    memset(keys, 0, sizeof keys); memset(host, 0, sizeof host);
    host[1] = KB_HOST_REBIND; keys[2] = "X"; keys[3] = "Escape";
    kb_config cfg2 = cfg;
    cfg2.max_frames = 6;
    kb_run(&app, &cfg2);
    CHECK(!p.rebinding);
    n = hal->get_bindings(hal, e, 64);   /* (re-init of the HAL reloaded defaults) */
    for (int i = 0; i < n; i++) CHECK(strcmp(e[i].key, "X") != 0 || e[i].button == KB_BTN_B);   /* "X" was not applied to UP */
    CHECK(strcmp(p.status, "REBIND CANCELLED") == 0);
    kb_hal_headless_script(hal, NULL, 0);
    kb_hal_headless_script_host(hal, NULL, 0);
    kb_hal_headless_script_keys(hal, NULL, 0);
    kb_keymap_entry d[16];
    hal->set_bindings(hal, d, kb_keymap_defaults(d, 16));
    sim_panel_shutdown(&p);
    remove(path);
}

static void test_palette_lab_runs_with_audio_and_stays_valid(void) {
    static palette_lab lab;
    palette_lab_init_state(&lab, kb_theme_find("Neon"));
    static kb_buttons pad[600];
    for (int i = 0; i < 600; i++) {
        pad[i] = 0;
        if (i % 40 == 1) pad[i] |= KB_BTN_MASK(KB_BTN_R);
        if (i == 50 || i == 300) pad[i] |= KB_BTN_MASK(KB_BTN_A);
        if (i == 100) pad[i] |= KB_BTN_MASK(KB_BTN_B);
        if (i == 200) pad[i] |= KB_BTN_MASK(KB_BTN_C);
        if (i > 400 && i < 450) pad[i] |= KB_BTN_MASK(KB_BTN_LEFT) | KB_BTN_MASK(KB_BTN_UP);
    }
    kb_hal *hal = kb_hal_headless();
    kb_hal_headless_script(hal, pad, 600);
    kb_app app = palette_lab_app(&lab);
    kb_config cfg = kb_config_default(hal);
    cfg.max_frames = 600;
    cfg.fixed_step_no_sleep = true;
    cfg.validate = KB_VALIDATE_EVERY_FRAME;
    int16_t mixbuf[2 * 735];
    /* mix audio "between frames" like a device would, by running the loop in chunks */
    kb_run(&app, &cfg);
    kb_audio_mix(mixbuf, 735);
    const kb_stats *st = kb_get_stats();
    CHECK_EQ(st->validated_frames, 600);
    CHECK_EQ(st->failed_frames, 0);
    CHECK_EQ(kb_violations()->total, 0);
    CHECK(lab.blip == NULL);   /* sounds freed on shutdown */
    CHECK_EQ(kb_audio_active_voices(), 0);
    CHECK_EQ(kb_surface_live_count(), 0);
    kb_hal_headless_script(hal, NULL, 0);
}

int main(void) {
    kb_log_set_stderr(false);
    RUN(test_power_reset_pause_mute_effects);
    RUN(test_panel_pages_are_palette_safe);
    RUN(test_rebinding_end_to_end);
    RUN(test_palette_lab_runs_with_audio_and_stays_valid);
    TEST_MAIN_END();
}

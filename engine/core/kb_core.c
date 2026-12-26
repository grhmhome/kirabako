/* Kirabako — engine lifecycle, fixed-timestep main loop, developer HUD. */
#include "kirabako/kirabako.h"

#include <stdio.h>
#include <string.h>

static struct {
    bool            running;
    bool            powered;
    bool            paused;
    kb_stats        stats;
    kb_present_opts present;
    kb_layout       layout;
    uint32_t        argb[KB_SCREEN_W * KB_SCREEN_H];
} C;

kb_config kb_config_default(kb_hal *hal) {
    kb_config c;
    memset(&c, 0, sizeof c);
    c.hal = hal;
    c.hal_config.title = "Kirabako";
    c.hal_config.window_scale = 3;
    c.hal_config.vsync = true;
    c.hal_config.audio = true;
    c.present.scale_mode = KB_SCALE_INTEGER;
    c.validate = KB_VALIDATE_SAMPLED;
    c.screenshot_dir = ".";
    return c;
}

void kb_engine_init(void) {
    kb_palette_reset_all();
    kb_draw_state_reset();
    kb_input_reset();
    kb_violations_clear();
    kb_audio_stop_all();   /* volumes/mute are user settings and survive a reset */
    memset(kb_screen()->pixels, 0, (size_t)KB_SCREEN_W * KB_SCREEN_H);
}

void kb_engine_shutdown(void) {}

void kb_quit(void) { C.running = false; }
const kb_stats *kb_get_stats(void) { return &C.stats; }
kb_present_opts *kb_present_options(void) { return &C.present; }
const kb_layout *kb_display_layout(void) { return &C.layout; }

static void update_layout(kb_hal *hal) {
    int w = KB_SCREEN_W, h = KB_SCREEN_H;
    if (hal->output_size && !hal->output_size(hal, &w, &h)) { w = KB_SCREEN_W; h = KB_SCREEN_H; }
    /* the layout the OS reports describes the device's display only; the simulator's debugger panel is
     * a host window feature drawn beside it, so it is not part of this layout */
    kb_layout_compute(w, h, C.present.scale_mode, 0, 0, &C.layout);
}

/* ------------------------------------------------------------- developer HUD */
void kb_draw_dev_hud(void) {
    const kb_palette *p = kb_palette_get();
    uint8_t map[KB_PALETTE_SIZE];
    kb_palette_get_map(map);
    /* Pick darkest and brightest slots so the HUD is readable in any game palette. */
    int dark = 0, light = 0;
    for (int i = 1; i < KB_PALETTE_SIZE; i++) {
        if (kb_rgb_luma(p->colors[map[i]]) < kb_rgb_luma(p->colors[map[dark]])) dark = i;
        if (kb_rgb_luma(p->colors[map[i]]) > kb_rgb_luma(p->colors[map[light]])) light = i;
    }
    kb_surface *prev = kb_get_target();
    int cx, cy;
    kb_camera_get(&cx, &cy);
    kb_target(NULL);
    kb_camera(0, 0);
    kb_fillp_reset();
    kb_draw_pal_reset();

    char line[48];
    kb_rectfill(0, 0, 112, 36, (kb_color)dark);
    kb_rect(0, 0, 112, 36, (kb_color)light);
    snprintf(line, sizeof line, "%4.1f FPS %5.2fms", C.stats.fps, C.stats.frame_ms_avg);
    kb_text(line, 3, 3, (kb_color)light);
    if (C.stats.has_report) {
        snprintf(line, sizeof line, "COLORS %d/5 %s", C.stats.last_report.unique_opaque, C.stats.last_report.ok ? "OK" : "BAD");
        kb_text(line, 3, 12, (kb_color)light);
    }
    const kb_violation_log *v = kb_violations();
    snprintf(line, sizeof line, "VIOL %u %s", (unsigned)v->total, v->total ? kb_vsource_name(v->last_source) : "");
    kb_text(line, 3, 21, (kb_color)light);
    for (int i = 0; i < KB_PALETTE_SIZE; i++) {
        kb_rectfill(78 + i * 6, 28, 5, 5, (kb_color)i);
        kb_rect(78 + i * 6, 28, 5, 5, (kb_color)light);
    }
    kb_target(prev);
    kb_camera(cx, cy);
}

/* ---------------------------------------------------------------- main loop */
static void take_screenshot(const kb_config *cfg) {
    char path[512];
    snprintf(path, sizeof path, "%s/kirabako-%06llu.png", cfg->screenshot_dir ? cfg->screenshot_dir : ".",
             (unsigned long long)C.stats.frame);
    if (kb_png_write(path, C.argb, KB_SCREEN_W, KB_SCREEN_H) == 0) kb_log(KB_LOG_INFO, "screenshot saved: %s", path);
    else kb_log(KB_LOG_ERROR, "screenshot failed: %s", path);
}

static bool app_start(const kb_app *app) {
    kb_engine_init();
    C.paused = false;
    if (app->init && !app->init(app->user)) { kb_log(KB_LOG_ERROR, "application init failed"); return false; }
    return true;
}

static void app_stop(const kb_app *app) { if (app->shutdown) app->shutdown(app->user); }

int kb_run(const kb_app *app, const kb_config *cfg) {
    if (!app || !cfg || !cfg->hal) return 1;
    kb_hal *hal = cfg->hal;
    memset(&C.stats, 0, sizeof C.stats);
    C.stats.hud = cfg->start_hud;
    C.present = cfg->present;
    C.present.fullscreen = cfg->hal_config.fullscreen;
    if (!hal->init(hal, &cfg->hal_config)) return 2;
    update_layout(hal);
    kb_log(KB_LOG_INFO, "display %dx%d: picture %dx%d at %d,%d (%s)", C.layout.out_w, C.layout.out_h, C.layout.size, C.layout.size,
           C.layout.x, C.layout.y, kb_scale_mode_name(C.present.scale_mode));
    C.stats.audio_device = false;
    if (cfg->hal_config.audio && hal->audio_open) {
        C.stats.audio_device = hal->audio_open(hal);
        if (!C.stats.audio_device) kb_log(KB_LOG_WARN, "no audio device; continuing silently");
    }
    if (!app_start(app)) { if (hal->audio_close) hal->audio_close(hal); hal->shutdown(hal); return 3; }
    C.running = true;
    C.powered = true;
    C.stats.powered = true;
    C.stats.rss_kb = kb_platform_rss_kb();

    const uint64_t tick_us = 1000000u / KB_TICK_HZ;
    uint64_t last = hal->ticks_us(hal), acc = 0, fps_t0 = last, fps_frames = 0;
    double ms_acc = 0;
    int ms_n = 0;

    while (C.running) {
        kb_hal_input in;
        memset(&in, 0, sizeof in);
        hal->poll(hal, &in);
        if (cfg->hooks.host) cfg->hooks.host(cfg->hooks.user, hal, &in);
        if (in.host & KB_HOST_QUIT) break;
        kb_system_keys_update(in.sys);
        if (in.host & KB_HOST_FULLSCREEN) C.present.fullscreen = !C.present.fullscreen;
        if (in.host & KB_HOST_TOGGLE_HUD) C.stats.hud = !C.stats.hud;
        if (in.host & KB_HOST_CYCLE_SCALE) C.present.scale_mode = (kb_scale_mode)((C.present.scale_mode + 1) % KB_SCALE_MODE_COUNT);
        if (in.host & KB_HOST_CYCLE_EFFECT) C.present.effect = (kb_effect)((C.present.effect + 1) % KB_EFFECT_COUNT);
        if (in.host & KB_HOST_MUTE) { kb_audio_set_mute(!kb_audio_muted()); kb_log(KB_LOG_INFO, "audio %s", kb_audio_muted() ? "muted" : "unmuted"); }
        if (in.host & KB_HOST_ROTATE) C.present.orientation = (kb_orientation)((C.present.orientation + 1) % 4);
        if (in.host & KB_HOST_PAUSE) C.paused = !C.paused;
        if (in.host & KB_HOST_SCREENSHOT) take_screenshot(cfg);
        if (in.host & KB_HOST_POWER) {
            if (C.powered) { app_stop(app); kb_audio_stop_all(); C.powered = false; kb_log(KB_LOG_INFO, "power off"); }
            else { C.powered = app_start(app); kb_log(KB_LOG_INFO, "power on"); }
        }
        if ((in.host & KB_HOST_RESET) && C.powered) { app_stop(app); C.powered = app_start(app); kb_log(KB_LOG_INFO, "reset"); }
        C.stats.powered = C.powered;

        if (!C.powered) {   /* console off: host shows a black window (panel still works) */
            if (cfg->hooks.frame) cfg->hooks.frame(cfg->hooks.user, hal, NULL, &C.present);
            hal->present(hal, NULL, &C.present);
            C.stats.frame++;
            if (cfg->max_frames && C.stats.frame >= cfg->max_frames) break;
            hal->sleep_us(hal, tick_us);
            last = hal->ticks_us(hal);
            acc = 0;
            continue;
        }

        int steps;
        if (cfg->fixed_step_no_sleep) {
            steps = 1;
        } else {
            uint64_t now = hal->ticks_us(hal), dt = now - last;
            last = now;
            /* A screen that shows 60 pictures a second never shows exactly 60, and the clock is read a little earlier
             * or later each time. Counted as it is, a game would now and then run twice for one picture and not at all
             * for the next: a visible jerk. So time that is about one picture (or two, ...) counts as exactly that. */
            uint64_t shot = hal->refresh_us ? hal->refresh_us(hal) : 0;
            if (shot && shot * 50 > tick_us * 49 && shot * 50 < tick_us * 51) {
                uint64_t n = (dt + shot / 2) / shot, near = n * shot;
                if (n >= 1 && n <= 4 && (dt > near ? dt - near : near - dt) < 2500) dt = n * tick_us;
            }
            acc += dt;
            if (acc > 4 * tick_us) { C.stats.dropped_ticks += (uint32_t)(acc / tick_us - 4); acc = 4 * tick_us; }
            steps = (int)(acc / tick_us);
            acc -= (uint64_t)steps * tick_us;
            if (steps == 0) { hal->sleep_us(hal, tick_us - acc); continue; }
        }

        uint64_t t0 = hal->ticks_us(hal);
        for (int i = 0; i < steps; i++) {
            kb_input_update(in.buttons);
            if (!C.paused) {
                kb_palette_cycle_tick();
                if (app->update) app->update(app->user);
            }
            C.stats.tick++;
        }
        kb_gfx_draw_calls_reset();
        if (app->draw) app->draw(app->user);
        C.stats.draw_calls = kb_gfx_draw_calls();
        if (C.stats.hud) kb_draw_dev_hud();
        kb_resolve_argb(kb_screen(), C.argb);
        bool validate = cfg->validate == KB_VALIDATE_EVERY_FRAME ||
                        (cfg->validate == KB_VALIDATE_SAMPLED && (C.stats.frame % KB_TICK_HZ) == 0) || C.stats.hud;
        if (validate) {
            kb_validate_frame(kb_screen(), C.argb, &C.stats.last_report);
            C.stats.has_report = true;
            C.stats.validated_frames++;
            if (!C.stats.last_report.ok) C.stats.failed_frames++;
            if (!C.stats.last_report.ok)
                kb_log(KB_LOG_ERROR, "palette violation: %d colours, %u invalid indices",
                       C.stats.last_report.unique_opaque, (unsigned)C.stats.last_report.invalid_indices);
        }
        uint64_t t1 = hal->ticks_us(hal);
        C.stats.frame_ms = (double)(t1 - t0) / 1000.0;
        ms_acc += C.stats.frame_ms;
        ms_n++;

        C.stats.surfaces = kb_surface_live_count();
        C.stats.audio_voices = kb_audio_active_voices();
        C.stats.audio_peak = kb_audio_peak();
        if (cfg->hooks.frame) cfg->hooks.frame(cfg->hooks.user, hal, C.argb, &C.present);
        update_layout(hal);
        hal->present(hal, C.argb, &C.present);
        C.stats.frame++;
        fps_frames++;
        if (t1 - fps_t0 >= 1000000u) {
            C.stats.fps = (double)fps_frames * 1e6 / (double)(t1 - fps_t0);
            C.stats.frame_ms_avg = ms_acc / (ms_n ? ms_n : 1);
            fps_t0 = t1; fps_frames = 0; ms_acc = 0; ms_n = 0;
            C.stats.rss_kb = kb_platform_rss_kb();
            char title[128];
            snprintf(title, sizeof title, "%s — %.0f FPS — %s", app->title ? app->title : "Kirabako",
                     C.stats.fps, kb_palette_get()->name);
            if (hal->set_title) hal->set_title(hal, title);
        }
        if (cfg->max_frames && C.stats.frame >= cfg->max_frames) break;
    }

    if (cfg->screenshot_at_exit && C.stats.frame > 0) {
        if (kb_png_write(cfg->screenshot_at_exit, C.argb, KB_SCREEN_W, KB_SCREEN_H) != 0)
            kb_log(KB_LOG_ERROR, "could not write %s", cfg->screenshot_at_exit);
    }
    if (C.powered) app_stop(app);
    kb_audio_stop_all();
    if (C.stats.audio_device && hal->audio_close) hal->audio_close(hal);
    hal->shutdown(hal);
    return 0;
}

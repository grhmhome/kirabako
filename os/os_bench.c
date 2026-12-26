/* Kirabako OS — benchmarks (see os_bench.h). */
#include "os_bench.h"
#include "os_builtins.h"
#include "kb_runtime.h"
#include "os_carts.h"
#include "kirabako/kb_handheld.h"

#include <stdlib.h>

#include <stdio.h>
#include <string.h>
#include <time.h>

double os_bench_now_ms(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}

int os_bench_builtin_list(int *idx, int max) {
    static const char *const heavy[] = { "builtin.deep-delve", "builtin.bunker-9", "builtin.utah-teapot", "builtin.ring-garden",
                                         "builtin.star-tunnel", "builtin.dither-plasma" };
    int n = 0;
    for (size_t k = 0; k < sizeof heavy / sizeof *heavy && n < max; k++)
        for (int i = 0; i < os_builtin_count(); i++)
            if (!strcmp(os_builtin_get(i)->info.id, heavy[k])) { idx[n++] = i; break; }
    return n;
}

static void tally(os_bench_result *r, double ms) {
    r->avg_ms += ms;
    if (ms > r->worst_ms) r->worst_ms = ms;
    r->frames++;
}

bool os_bench_builtin(int bi, int frames, os_bench_result *out) {
    memset(out, 0, sizeof *out);
    const os_builtin *b = os_builtin_get(bi);
    if (!b) { snprintf(out->error, sizeof out->error, "no such title"); return false; }
    snprintf(out->name, sizeof out->name, "%s", b->info.name);
    kb_app a = b->make();
    kb3d_reset();
    if (a.init && !a.init(a.user)) { snprintf(out->error, sizeof out->error, "did not start"); return false; }
    static int16_t mix[2048];
    for (int i = 0; i < frames; i++) {
        /* walk forward, turn now and then, press A: the 3D titles render while moving */
        kb_buttons btn = KB_BTN_MASK(KB_BTN_UP);
        if ((i / 40) % 3 == 1) btn |= KB_BTN_MASK(KB_BTN_RIGHT);
        if (i % 9 == 0) btn |= KB_BTN_MASK(KB_BTN_A);
        kb_input_update(btn);
        double t0 = os_bench_now_ms();
        if (a.update) a.update(a.user);
        kb_target(NULL);
        kb_draw_state_reset();
        if (a.draw) a.draw(a.user);
        tally(out, os_bench_now_ms() - t0);
        kb_audio_mix(mix, 735);
    }
    if (a.shutdown) a.shutdown(a.user);
    kb_audio_stop_all();
    kb3d_reset();
    kb_input_update(0);
    if (out->frames) out->avg_ms /= out->frames;
    out->ok = true;
    return true;
}

bool os_bench_cartridge(const char *path, int frames, os_bench_result *out) {
    memset(out, 0, sizeof *out);
    char err[160] = "";
    kb_cart_result cr;
    kb_cart *c = kb_cart_open(path, &cr, err, sizeof err);
    const char *base = strrchr(path, '/');
    snprintf(out->name, sizeof out->name, "%s", base ? base + 1 : path);
    if (!c) { snprintf(out->error, sizeof out->error, "%.79s", err); return false; }
    snprintf(out->name, sizeof out->name, "%s", kb_cart_info(c)->name);
    kb_session_opts o = kb_session_opts_default();
    o.seed = 1;
    kb_session *s = kb_session_start(c, &o, err, sizeof err);   /* takes the cartridge */
    if (!s) { snprintf(out->error, sizeof out->error, "%.79s", err); return false; }
    static int16_t mix[2048];
    for (int i = 0; i < frames && !kb_session_failed(s) && !kb_session_quit_requested(s); i++) {
        kb_input_update(0);
        double t0 = os_bench_now_ms();
        kb_session_update(s);
        kb_target(NULL);
        kb_session_draw(s);
        tally(out, os_bench_now_ms() - t0);
        kb_audio_mix(mix, 735);
    }
    if (kb_session_failed(s)) snprintf(out->error, sizeof out->error, "%.79s", kb_session_error(s));
    else out->ok = true;
    kb_session_end(s);
    kb_audio_stop_all();
    if (out->frames) out->avg_ms /= out->frames;
    return out->ok;
}

void os_bench_format(const os_bench_result *r, char *buf, size_t cap) {
    if (!r->ok) { snprintf(buf, cap, "%-16.16s failed: %s", r->name, r->error); return; }
    double fps = r->avg_ms > 0 ? 1000.0 / r->avg_ms : 999;
    snprintf(buf, cap, "%-16.16s avg %6.2f ms  worst %6.2f ms  %s%3.0f FPS", r->name, r->avg_ms, r->worst_ms,
             fps >= 60 ? ">=" : " ~", fps >= 60 ? 60.0 : fps);
}

void os_bench_speed(char *buf, size_t cap) {
    kb_speed m;
    kb_speed_mark(&m);
    snprintf(buf, cap, "for Kirabako Studio: logic %.2f  drawing %.2f  screen %.2f", m.logic, m.drawing, m.screen);
}

void os_bench_run_all(const char *games_dirs, int frames, FILE *out) {
    char line[160];
    fprintf(out, "kirabako benchmark %s (%s-%s): update + draw per frame, %d frames each\n", KB_VERSION_STRING, KIRABAKO_PLATFORM,
            KIRABAKO_ARCH, frames);
    int idx[8];
    int nb = os_bench_builtin_list(idx, 8);
    for (int i = 0; i < nb; i++) {
        os_bench_result r;
        kb_audio_stop_all();
        os_bench_builtin(idx[i], frames, &r);
        os_bench_format(&r, line, sizeof line);
        fprintf(out, "  %s\n", line);
        fflush(out);
    }
    if (games_dirs && *games_dirs) {
        os_found_cart *found = calloc(OS_INSTALLED_MAX, sizeof *found);
        char dirs[2048];
        snprintf(dirs, sizeof dirs, "%s", games_dirs);
        for (char *d = strtok(dirs, ":"); d && found; d = strtok(NULL, ":")) {
            int n = os_scan_cartridges(d, found, OS_INSTALLED_MAX, NULL);
            for (int i = 0; i < n; i++) {
                if (found[i].status != KB_CART_OK || found[i].info.runtime != KB_CART_RT_LUA) continue;
                os_bench_result r;
                os_bench_cartridge(found[i].path, frames, &r);
                os_bench_format(&r, line, sizeof line);
                fprintf(out, "  %s\n", line);
                fflush(out);
            }
        }
        free(found);
    }
    /* the screen copy: index → colour, then 3x into a 720 x 720 page (what a frame costs on top), in the two usual
     * framebuffer formats, every line (3D games) and with nothing changed (menus, still screens) */
    kb_layout lay;
    if (kb_layout_compute(720, 720, KB_SCALE_INTEGER, 0, 0, &lay)) {
        static uint32_t argb[KB_SCREEN_W * KB_SCREEN_H], prev[KB_SCREEN_W * KB_SCREEN_H];
        uint8_t *fb = malloc((size_t)720 * 720 * 4);
        if (fb) {
            static const kb_fb_format F16 = { 16, 11, 5, 5, 6, 0, 5, 0 }, F32 = { 32, 16, 8, 8, 8, 0, 8, 0 };
            const kb_fb_format *fmts[2] = { &F16, &F32 };
            kb_resolve_argb(kb_screen(), argb);
            for (int k = 0; k < 2; k++) {
                int n = frames;
                double t0 = os_bench_now_ms();
                for (int i = 0; i < n; i++) {
                    kb_resolve_argb(kb_screen(), argb);
                    kb_fb_present(argb, &lay, KB_ORIENT_0, fmts[k], fb, 720 * fmts[k]->bpp / 8);
                }
                double full = (os_bench_now_ms() - t0) / n;
                kb_fb_prev_reset(prev);
                kb_fb_present_diff(argb, prev, &lay, KB_ORIENT_0, fmts[k], fb, 720 * fmts[k]->bpp / 8);
                t0 = os_bench_now_ms();
                for (int i = 0; i < n; i++) {
                    kb_resolve_argb(kb_screen(), argb);
                    kb_fb_present_diff(argb, prev, &lay, KB_ORIENT_0, fmts[k], fb, 720 * fmts[k]->bpp / 8);
                }
                double still = (os_bench_now_ms() - t0) / n;
                fprintf(out, "  screen copy %2d-bit avg %6.2f ms every line, %5.2f ms when nothing changed (720x720 in memory)\n",
                        fmts[k]->bpp, full, still);
            }
            free(fb);
        }
    }
    os_bench_speed(line, sizeof line);
    fprintf(out, "  %s\n", line);
    fprintf(out, "60 FPS needs update + draw + screen copy under 16.7 ms.\n");
}

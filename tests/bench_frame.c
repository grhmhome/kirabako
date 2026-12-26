/* kirabako-bench — measures CPU cost per frame of the Palette Lab scene, the colour resolver,
 * the validator, and update+draw of every built-in demo and game (average and worst frame). Run it on the target (e.g. Raspberry Pi 3B) to get real numbers; the 60 FPS
 * budget is 16.67 ms per frame. Not a test: it never fails. */
#include "kirabako/kirabako.h"
#include "palette_lab.h"
#include "os_builtins.h"
#include "os_bench.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static double now_ms(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}

/* The 3D renderer alone: fixed scenes, best of five runs (less noise than averages). */
static void bench_3d(int frames) {
    int n = frames / 10 < 60 ? 60 : frames / 10;
    kb3d_mesh *tea = kb3d_mesh_teapot(8), *cube = kb3d_mesh_cube(2.0f), *floor = kb3d_mesh_plane(40, 40, 10);
    kb_surface *tex = kb_surface_create(16, 16);
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) tex->pixels[y * tex->pitch + x] = (uint8_t)(((x >> 2) + (y >> 2)) % 5);
    const char *names[4] = { "teapot, Gouraud", "teapot, flat", "textured cubes", "fogged floor + cubes" };
    printf("  3D renderer (%d frames per scene, best of 5):\n", n);
    for (int sc = 0; sc < 4; sc++) {
        double best = 1e9;
        uint32_t tris = 0, px = 0;
        for (int run = 0; run < 5; run++) {
            kb_engine_init();
            kb3d_reset_stats();
            double t0 = now_ms();
            for (int i = 0; i < n; i++) {
                float a = (float)i * 0.03f;
                kb_mat4 view = kb_m4_look_at(kb_v3(kb_sinf(a) * 5.0f, 2.0f, kb_cosf(a) * 5.0f), kb_v3(0, 0.6f, 0), kb_v3(0, 1, 0));
                kb_mat4 proj = kb_m4_perspective(1.0f, 1.0f, 0.1f, 60.0f);
                kb_cls(0);
                kb3d_fog(sc == 3 ? 4.0f : 0.0f, sc == 3 ? 20.0f : 0.0f);
                kb3d_begin(&view, &proj);
                if (sc <= 1) {
                    kb3d_material m = kb3d_material_ramp(1, 4);
                    m.flat = sc == 1;
                    kb_mat4 M = kb_m4_identity();
                    kb3d_draw(tea, &M, &m);
                } else {
                    kb3d_material m = kb3d_material_textured(tex);
                    if (sc == 3) { kb3d_material fm = kb3d_material_textured(tex); kb_mat4 F = kb_m4_translate(0, -1, 0); kb3d_draw(floor, &F, &fm); }
                    for (int k = 0; k < 9; k++) {
                        kb_mat4 T = kb_m4_translate((float)(k % 3) * 2.5f - 2.5f, 0, (float)(k / 3) * 2.5f - 2.5f), Ry = kb_m4_rotate_y(a + (float)k);
                        kb_mat4 M = kb_m4_mul(&T, &Ry);
                        kb3d_draw(cube, &M, &m);
                    }
                }
            }
            double t = (now_ms() - t0) / n;
            if (t < best) best = t;
            tris = kb3d_get_stats()->tris_drawn / (uint32_t)n;
            px = kb3d_get_stats()->pixels / (uint32_t)n;
        }
        printf("    %-22s %7.3f ms/frame  (%u triangles, %u pixels per frame)\n", names[sc], best, (unsigned)tris, (unsigned)px);
    }
    kb3d_mesh_free(tea); kb3d_mesh_free(cube); kb3d_mesh_free(floor);
    kb_surface_destroy(tex);
}

int main(int argc, char **argv) {
    int frames = argc > 1 ? atoi(argv[1]) : 2000;
    if (frames < 10) frames = 10;
    static uint32_t argb[KB_SCREEN_W * KB_SCREEN_H];
    kb_log_set_stderr(false);
    kb_engine_init();
    static palette_lab lab;
    palette_lab_init_state(&lab, 0);
    kb_app app = palette_lab_app(&lab);
    app.init(app.user);

    double t0 = now_ms();
    for (int i = 0; i < frames; i++) { app.update(app.user); app.draw(app.user); }
    double t1 = now_ms();
    for (int i = 0; i < frames; i++) kb_resolve_argb(kb_screen(), argb);
    double t2 = now_ms();
    kb_frame_report r;
    for (int i = 0; i < frames; i++) kb_validate_frame(kb_screen(), argb, &r);
    double t3 = now_ms();
    app.shutdown(app.user);

    double d = (t1 - t0) / frames, res = (t2 - t1) / frames, val = (t3 - t2) / frames;
    printf("kirabako-bench %s-%s, %d frames\n", KIRABAKO_PLATFORM, KIRABAKO_ARCH, frames);
    printf("  palette-lab update+draw : %7.3f ms/frame\n", d);
    printf("  resolve (index->RGB)    : %7.3f ms/frame\n", res);
    printf("  validate (full)         : %7.3f ms/frame\n", val);
    printf("  total                   : %7.3f ms/frame (%.1f%% of 60 FPS budget)\n",
           d + res + val, (d + res + val) / 16.6667 * 100.0);

    /* every built-in title, driven by a fixed input pattern (walk, turn, fire) */
    int tf = frames / 4 < 120 ? 120 : frames / 4;
    printf("  per title (%d frames, update+draw; resolve+present come on top):\n", tf);
    for (int b = 0; b < os_builtin_count(); b++) {
        const os_builtin *bi = os_builtin_get(b);
        kb_engine_init();
        kb_app a = bi->make();
        if (a.init && !a.init(a.user)) { printf("    %-14s init failed\n", bi->info.name); continue; }
        double worst = 0, sum = 0;
        static int16_t mix[2048];
        for (int i = 0; i < tf; i++) {
            kb_buttons btn = KB_BTN_MASK(KB_BTN_UP);
            if ((i / 40) % 3 == 1) btn |= KB_BTN_MASK(KB_BTN_RIGHT);
            if (i % 9 == 0) btn |= KB_BTN_MASK(KB_BTN_A);
            kb_input_update(btn);
            double f0 = now_ms();
            if (a.update) a.update(a.user);
            kb_target(NULL);
            kb_draw_state_reset();
            if (a.draw) a.draw(a.user);
            double f1 = now_ms() - f0;
            sum += f1;
            if (f1 > worst) worst = f1;
            kb_audio_mix(mix, 735);
        }
        if (a.shutdown) a.shutdown(a.user);
        kb_audio_stop_all();
        printf("    %-14s avg %7.3f ms  worst %7.3f ms\n", bi->info.name, sum / tf, worst);
    }
    bench_3d(frames);
    /* the example cartridges (Lua), title / attract mode; then the screen-copy cost on a 720 x 720 handheld */
#ifdef KB_SOURCE_DIR
    printf("  example cartridges and the screen copy:\n");
    kb_engine_init();
    os_bench_run_all(KB_SOURCE_DIR "/games/cartridges", tf, stdout);
#endif
    return 0;
}

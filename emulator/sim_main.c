/* Kirabako — desktop simulator entry point (kirabako-sim).
 *
 * Boots the Kirabako OS on the virtual 240×240 console (or the Palette Lab directly with --lab). */
#include "kirabako/kb_platform.h"
#include "kirabako/kirabako.h"
#include "os.h"
#include "palette_lab.h"
#include "sim_panel.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* "300", and nothing else: no sign, no letters after it */
static bool whole_number(const char *s, uint64_t least, uint64_t most, uint64_t *out) {
    uint64_t v = 0;
    if (!s[0]) return false;
    for (; *s; s++) {
        if (*s < '0' || *s > '9' || v > (UINT64_MAX - (uint64_t)(*s - '0')) / 10) return false;
        v = v * 10 + (uint64_t)(*s - '0');
    }
    *out = v;
    return v >= least && v <= most;
}

static void usage(void) {
    printf("kirabako-sim %s (%s-%s)\n"
           "usage: kirabako-sim [options]\n"
           "  --lab                   run the Palette Lab directly instead of the OS\n"
           "  --dev                   boot into developer mode (as if START+SELECT were held)\n"
           "  --card PATH             put a virtual SD card in the slot: a cartridge folder, a .kbx file,\n"
           "                          or a folder holding several (Cmd/Ctrl+I removes / reinserts it;\n"
           "                          you can also drop a folder or .kbx onto the window)\n"
           "  --play                  start the cartridge in the slot at once (with --card)\n"
           "  --games-dir DIR         installed cartridges shown in the Library (default: DATA/cartridges)\n"
           "  --no-native             refuse native (compiled C) cartridges (they run by default; env KIRABAKO_ALLOW_NATIVE=0)\n"
           "  --data-dir DIR          where the OS keeps settings/library (default: per-user config dir;\n"
           "                          headless runs save nothing unless this is given)\n"
           "  --theme NAME            Palette Lab start theme (with --lab)\n"
           "  --scale N               initial window scale (default 3 = 720x720, shrunk to fit your screen)\n"
           "  --display WxH           simulate a display of W x H pixels (e.g. 1280x720, 800x480, 480x800)\n"
           "  --scale-mode MODE       pixel-perfect | fill  (in the OS, Settings > Display decides)\n"
           "  --fullscreen            start fullscreen\n"
           "  --no-vsync              disable vsync\n"
           "  --input-config FILE     key mapping file (Button=Key lines)\n"
           "  --screenshot-dir DIR    where F12 screenshots go (default .)\n"
           "  --hud                   start with the developer HUD visible\n"
           "  --panel                 start with the debugger panel open (F2)\n"
           "  --panel-page N          open the debugger on page N (0 stats,1 input,2 log,3 help)\n"
           "  --effect MODE           none | scanlines | crt\n"
           "  --no-audio              do not open an audio device\n"
           "  --mute                  start muted\n"
           "  --panel-screenshot FILE write the debugger panel as PNG on exit\n"
           "  --headless              no window (tests/CI)\n"
           "  --frames N              exit after N frames\n"
           "  --screenshot FILE       write the final frame as PNG on exit\n"
           "  --validate-every-frame  validate the palette every frame; exit 1 on any violation\n"
           "  --export-palettes DIR   write the 36 themes as .hex files and exit\n"
           "  --list-themes           print the built-in themes and exit\n"
           "hotkeys: F1 HUD  F2 debugger  F3 debugger page  F4 rebind keys  F5 reset\n"
           "         F6 scale mode  F7 scanlines/CRT  F8 rotate  F9 pause  F10 power\n"
           "         F11 / Alt+Enter fullscreen  F12 screenshot  Cmd/Ctrl+M mute\n"
           "key bindings are saved in the per-user config dir (input.cfg); override with --input-config\n",
           KB_VERSION_STRING, KIRABAKO_PLATFORM, KIRABAKO_ARCH);
}

static int export_palettes(const char *dir) {
    for (int i = 0; i < kb_theme_count(); i++) {
        const kb_palette *p = kb_theme_get(i);
        char name[64], path[512], buf[64];
        size_t k = 0;
        for (const char *c = p->name; *c && k < sizeof name - 1; c++) name[k++] = *c == ' ' ? '-' : (char)tolower((unsigned char)*c);
        name[k] = '\0';
        snprintf(path, sizeof path, "%s/%s.hex", dir, name);
        int n = kb_palette_save_hex(p, buf, sizeof buf);
        FILE *f = fopen(path, "wb");
        if (!f || n < 0 || fwrite(buf, 1, (size_t)n, f) != (size_t)n) {
            fprintf(stderr, "cannot write %s\n", path);
            if (f) fclose(f);
            return 1;
        }
        fclose(f);
        printf("%s\n", path);
    }
    return 0;
}

int main(int argc, char **argv) {
    kb_platform_args(&argc, &argv);
    bool headless = false, validate_all = false, hud = false, panel = false, mute = false;
    const char *theme = NULL, *panel_png = NULL;
    int panel_page = 0, display_w = 0, display_h = 0;
    bool lab_mode = false, dev = false, play = false;
    const char *data_dir = NULL, *card = NULL, *games_dir = NULL;
    bool allow_native = false, deny_native = false;
    kb_config cfg = kb_config_default(NULL);
    cfg.hal_config.title = "Kirabako Simulator";

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        const char *next = (i + 1 < argc) ? argv[i + 1] : NULL;
#define NEED() do { if (!next) { fprintf(stderr, "%s needs a value\n", a); return 2; } i++; } while (0)
        if (!strcmp(a, "--help") || !strcmp(a, "-h")) { usage(); return 0; }
        else if (!strcmp(a, "--version")) { printf("%s\n", KB_VERSION_STRING); return 0; }
        else if (!strcmp(a, "--headless")) headless = true;
        else if (!strcmp(a, "--fullscreen")) cfg.hal_config.fullscreen = true;
        else if (!strcmp(a, "--no-vsync")) cfg.hal_config.vsync = false;
        else if (!strcmp(a, "--hud")) hud = true;
        else if (!strcmp(a, "--panel")) panel = true;
        else if (!strcmp(a, "--lab")) lab_mode = true;
        else if (!strcmp(a, "--play")) play = true;
        else if (!strcmp(a, "--dev")) dev = true;
        else if (!strcmp(a, "--data-dir")) { NEED(); data_dir = next; }
        else if (!strcmp(a, "--card")) { NEED(); card = next; }
        else if (!strcmp(a, "--games-dir")) { NEED(); games_dir = next; }
        else if (!strcmp(a, "--allow-native")) allow_native = true;   /* (the default; kept for old scripts) */
        else if (!strcmp(a, "--no-native")) deny_native = true;
        else if (!strcmp(a, "--panel-page")) { NEED(); panel = true; panel_page = atoi(next); }
        else if (!strcmp(a, "--no-audio")) cfg.hal_config.audio = false;
        else if (!strcmp(a, "--mute")) mute = true;
        else if (!strcmp(a, "--panel-screenshot")) { NEED(); panel_png = next; }
        else if (!strcmp(a, "--effect")) {
            NEED();
            if (!strcmp(next, "none")) cfg.present.effect = KB_EFFECT_NONE;
            else if (!strcmp(next, "scanlines")) cfg.present.effect = KB_EFFECT_SCANLINES;
            else if (!strcmp(next, "crt")) cfg.present.effect = KB_EFFECT_CRT;
            else { fprintf(stderr, "unknown effect '%s'\n", next); return 2; }
        }
        else if (!strcmp(a, "--validate-every-frame")) { validate_all = true; cfg.validate = KB_VALIDATE_EVERY_FRAME; }
        else if (!strcmp(a, "--theme")) { NEED(); theme = next; }
        else if (!strcmp(a, "--scale")) { uint64_t v; NEED(); if (!whole_number(next, 1, 32, &v)) { fprintf(stderr, "%s: a whole number from 1 to 32, not \"%s\"\n", a, next); return 2; } cfg.hal_config.window_scale = (int)v; }
        else if (!strcmp(a, "--display")) {
            NEED();
            int w = 0, h = 0;
            if (sscanf(next, "%dx%d", &w, &h) != 2 || w < 16 || h < 16 || w > 8192 || h > 8192) { fprintf(stderr, "--display wants WxH, e.g. 1280x720\n"); return 2; }
            cfg.hal_config.window_w = w; cfg.hal_config.window_h = h;
            if (headless) kb_hal_headless_set_output(kb_hal_headless(), w, h);
            display_w = w; display_h = h;
        }
        else if (!strcmp(a, "--scale-mode")) {
            NEED();
            if (!strcmp(next, "pixel-perfect") || !strcmp(next, "integer")) cfg.present.scale_mode = KB_SCALE_INTEGER;
            else if (!strcmp(next, "fill") || !strcmp(next, "fit")) cfg.present.scale_mode = KB_SCALE_FIT;
            else { fprintf(stderr, "unknown scale mode '%s'\n", next); return 2; }
        }
        else if (!strcmp(a, "--frames")) { uint64_t v; NEED(); if (!whole_number(next, 0, 1000000000000, &v)) { fprintf(stderr, "%s: a whole number from 0 to 1000000000000, not \"%s\"\n", a, next); return 2; } cfg.max_frames = v; }
        else if (!strcmp(a, "--screenshot")) { NEED(); cfg.screenshot_at_exit = next; }
        else if (!strcmp(a, "--screenshot-dir")) { NEED(); cfg.screenshot_dir = next; }
        else if (!strcmp(a, "--input-config")) { NEED(); cfg.hal_config.input_config_path = next; }
        else if (!strcmp(a, "--export-palettes")) { NEED(); return export_palettes(next); }
        else if (!strcmp(a, "--list-themes")) {
            for (int t = 0; t < kb_theme_count(); t++) {
                const kb_palette *p = kb_theme_get(t);
                printf("%2d %-12s", t + 1, p->name);
                for (int c = 0; c < KB_PALETTE_SIZE; c++) printf(" #%06x", (unsigned)kb_rgb_pack(p->colors[c]));
                printf("\n");
            }
            return 0;
        }
        else { fprintf(stderr, "unknown option %s (try --help)\n", a); return 2; }
#undef NEED
    }

    if (headless) {
        cfg.hal = kb_hal_headless();
        if (display_w) kb_hal_headless_set_output(cfg.hal, display_w, display_h);
        cfg.fixed_step_no_sleep = true;
        if (!cfg.max_frames) cfg.max_frames = 300;
    } else {
#ifdef KIRABAKO_HAVE_SDL2
        cfg.hal = kb_hal_sdl2();
#else
        fprintf(stderr, "This build has no SDL2 backend; run with --headless or install SDL2 and rebuild.\n");
        return 2;
#endif
    }

    int theme_index = theme ? kb_theme_find(theme) : KB_THEME_DEFAULT;
    if (theme && theme_index < 0) { fprintf(stderr, "unknown theme '%s' (try --list-themes)\n", theme); return 2; }

    /* per-user key bindings: load if present, and save rebinding results there */
    static char cfg_dir[512], keys_path[600];
    if (!headless && kb_platform_config_dir(cfg_dir, sizeof cfg_dir)) {
        snprintf(keys_path, sizeof keys_path, "%s/input.cfg", cfg_dir);
        if (!cfg.hal_config.input_config_path && kb_platform_file_exists(keys_path))
            cfg.hal_config.input_config_path = keys_path;
    }
    static sim_panel dbg;
    if (!sim_panel_init(&dbg, cfg.hal_config.input_config_path ? cfg.hal_config.input_config_path : keys_path)) return 1;
    dbg.visible = panel;
    if (panel) cfg.hal_config.panel_width = SIM_PANEL_W;
    dbg.page = panel_page < 0 ? 0 : panel_page % SIM_PAGE_COUNT;
    cfg.hooks = sim_panel_hooks(&dbg);
    if (mute) kb_audio_set_mute(true);
    /* An app launched from Finder runs with cwd "/", so F12 screenshots need a real home. */
#ifdef __APPLE__
    static char shots[600];
    if (!headless && !strcmp(cfg.screenshot_dir, ".")) {
        const char *home = getenv("HOME");
        if (home) {
            snprintf(shots, sizeof shots, "%s/Pictures/Kirabako", home);
            if (kb_platform_mkdirs(shots)) cfg.screenshot_dir = shots;
        }
    }
#elif defined(_WIN32)
    static char shots[1000];
    char pictures[900];
    if (!headless && !strcmp(cfg.screenshot_dir, ".") && kb_win_known_folder(KB_WIN_PICTURES, pictures, sizeof pictures)) {
        snprintf(shots, sizeof shots, "%s/Kirabako", pictures);
        if (kb_platform_mkdirs(shots)) cfg.screenshot_dir = shots;
    }
#endif

    static palette_lab lab;
    kb_app app;
    if (lab_mode) {
        palette_lab_init_state(&lab, theme_index);
        app = palette_lab_app(&lab);
        lab.hud = hud;   /* drawn by the lab itself so it appears in screenshots too */
    } else {
        os_config oc;
        memset(&oc, 0, sizeof oc);
        oc.data_dir = data_dir ? data_dir : (!headless && cfg_dir[0] ? cfg_dir : NULL);
        if (oc.data_dir && !kb_platform_mkdirs(oc.data_dir)) { fprintf(stderr, "cannot create %s\n", oc.data_dir); return 1; }
        oc.force_dev_mode = dev;
        oc.play_card = play && card;
        oc.games_dirs = games_dir;
        oc.allow_native = allow_native || (getenv("KIRABAKO_ALLOW_NATIVE") && !strcmp(getenv("KIRABAKO_ALLOW_NATIVE"), "1"));
        oc.deny_native = deny_native || (getenv("KIRABAKO_ALLOW_NATIVE") && !strcmp(getenv("KIRABAKO_ALLOW_NATIVE"), "0"));
        app = os_app(&oc);
        dbg.card_insert = os_card_insert;
        dbg.card_remove = os_card_remove;
        if (card) {
            snprintf(dbg.card_path, sizeof dbg.card_path, "%s", card);
            dbg.card_in = true;
            os_card_insert(card);
        }
        cfg.start_hud = hud;
    }
    int rc = kb_run(&app, &cfg);
    if (panel_png) {
        sim_panel_render(&dbg, cfg.hal, &cfg.present);
        if (kb_png_write(panel_png, dbg.argb, SIM_PANEL_W, SIM_PANEL_H) != 0) fprintf(stderr, "cannot write %s\n", panel_png);
    }
    sim_panel_shutdown(&dbg);
    if (rc != 0) return rc;

    if (validate_all) {
        const kb_stats *st = kb_get_stats();
        const kb_violation_log *v = kb_violations();
        bool pass = st->has_report && st->validated_frames == st->frame && st->failed_frames == 0 && v->total == 0;
        printf("frames=%llu validated=%u failed=%u unique_colors(last)=%d violations=%u -> %s\n",
               (unsigned long long)st->frame, (unsigned)st->validated_frames, (unsigned)st->failed_frames,
               st->last_report.unique_opaque, (unsigned)v->total, pass ? "PASS" : "FAIL");
        if (!pass) return 1;
    }
    return 0;
}

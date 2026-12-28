/* Kirabako OS — console shell: boot, main menu, library, settings, SD-card slot, developer mode and
 * the software runner. Everything is drawn in the selected OS theme (five colours); launched
 * software gets its own palette and the OS palette is restored on exit (spec §4.5). */
#define _DEFAULT_SOURCE
#include "os.h"
#include "kirabako/kb_math.h"
#include "os_ui.h"
#include "os_carts.h"
#include "os_themes.h"
#include "kb_runtime.h"
#include "os_bench.h"

#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

typedef enum { M_NONE = 0, M_MENU, M_KB, M_CONFIRM } modal_kind;
typedef enum { A_NONE = 0, A_MENU, A_RENAME_ITEM, A_RENAME_FOLDER, A_NEW_FOLDER, A_DELETE_FOLDER, A_POWEROFF, A_REBOOT, A_FRONTEND, A_LAUNCH_CART, A_NATIVE_ON, A_RENAME_THEME } action;
typedef enum {
    C_LAUNCH = 1, C_INFO, C_RENAME_ITEM, C_MOVE, C_RESTORE, C_OPEN_FOLDER, C_RENAME_FOLDER, C_DELETE_FOLDER,
    C_NEW_FOLDER, C_MOVE_TO = 100
} code;

enum { DEV_SYS = 0, DEV_PALETTE, DEV_PATTERNS, DEV_STRESS, DEV_INPUT, DEV_AUDIO, DEV_LOG, DEV_BENCH, DEV_CART, DEV_EXIT, DEV_COUNT };
static const char *const DEV_NAMES[DEV_COUNT] = {
    "SYSTEM INFO", "PALETTE INSPECTOR", "TEST PATTERNS", "2D STRESS TEST", "INPUT MONITOR",
    "AUDIO TEST", "ERROR LOG", "BENCHMARK", "CARTRIDGES", "EXIT TO OS",
};

static struct {
    os_config  cfg;
    char       data_dir[512];
    os_scene   scene, app_return;
    os_library lib;
    os_settings set;
    int        frame, startup_t, about_hold;
    /* cursors */
    int main_sel, root_sel, root_first, folder, item_sel, item_first, info_item;
    int settings_sel, sound_sel, theme_sel, theme_first, dev_sel, dev_view, dev_sub, display_sel, device_sel, clock_sel;
    /* handheld services (battery, brightness, power) */
    kb_device_info dev_info;
    int        dev_info_t;
    bool       low_told[2];            /* the "battery low" notices at 10% and 5% */
    kb_clock   clock_edit;             /* Settings > Device > Date and time */
    /* the console's own keys (volume, MENU) and the note they put on the screen */
    uint32_t   sys_prev;
    int        sys_rep, menu_t;
    bool       menu_used, osd_save;
    int        osd_t, osd_kind;        /* OSD_* */
    /* modal */
    modal_kind modal;
    action     act;
    int        act_arg;
    int        mcode[UI_MENU_MAX];
    ui_menu    menu;
    ui_keyboard kb;
    ui_confirm conf;
    char       msg[192];
    int        msg_t;
    bool       save_told;              /* that saving does not work */
    /* running software */
    kb_app     app;
    char       app_id[OS_ID_MAX];
    bool       play_card;              /* start the card's cartridge as soon as it is read (--play) */
    char       autostart[OS_ID_MAX];   /* a games folder's autostart.txt: started once, at switch-on */
    int        home_hold, banner;
    bool       wait_release;
    /* developer mode: BENCHMARK */
    struct { int kind; int index; char path[512]; } bench_q[16];   /* kind 0 = built-in, 1 = cartridge */
    os_bench_result bench_r[16];
    int        bench_n, bench_done;
    char       bench_speed[80];   /* this machine's three numbers, once everything has run ("" before) */
    /* tester */
    /* palettes of one's own in the theme list (before the built-in themes) */
    os_own_palette own[OS_OWN_MAX + 1];
    int        nown;
    /* how the running software does: written to the log when it ends */
    struct { uint64_t frames, slow, first; double ms, worst, low, t0; } perf;
    char       ev[6][24];
    int        nev, tester_hold;
    os_cart_info cart;           /* what the SD Card screen shows */
    bool       cart_override;    /* os_set_cart_info() test hook in charge */
    /* SD-card slot */
    char       card_root[PATH_MAX];   /* card in the slot ("" = none) */
    char       virtual_card[PATH_MAX];/* simulator: inserted folder/.kbx; overrides card_dirs */
    bool       virtual_mode;
    os_found_cart *slot;              /* OS_SLOT_MAX_CARTS */
    int        slot_n, slot_sel, slot_broken, slot_timer, slot_poll;
    char       card_fs[32];
    /* installed cartridges (games folders) */
    os_found_cart *inst;              /* OS_INSTALLED_MAX */
    int        ninst;
    char       games_dirs[1024];
    /* a running cartridge */
    kb_session *session;
    char       pending_path[PATH_MAX], running_path[PATH_MAX];
    int        pending_item;
    /* developer mode */
    uint32_t   argb[KB_SCREEN_W * KB_SCREEN_H];
    kb_frame_report dev_report;
    int        stress_n;
    uint32_t   rng;
    kb_sound  *tone_l, *tone_r, *noise;
} O;

/* ------------------------------------------------------------- persistence */
static bool data_path(const char *name, char *out, size_t cap) {
    if (!O.data_dir[0]) return false;
    return snprintf(out, cap, "%s/%s", O.data_dir, name) < (int)cap;
}
bool os_data_file(const char *name, char *out, size_t cap) {
    if (!name || !*name || strchr(name, '/') || strstr(name, "..")) return false;   /* plain file names only */
    return data_path(name, out, cap);
}

static void message(const char *m);
/* a full or write-protected card: said on the screen once, not at every change */
static void save_failed(const char *path) {
    kb_log(KB_LOG_WARN, "could not save %s", path);
    if (O.save_told) return;
    O.save_told = true;
    message("Settings can't be saved: the memory card is full or write-protected.");
}

static void save_settings(void) {
    char p[600], buf[2048];
    int n = os_settings_save(&O.set, buf, sizeof buf);
    if (n > 0 && data_path("settings.cfg", p, sizeof p) && !os_file_write(p, buf, (size_t)n)) save_failed(p);
}

static void save_library(void) {
    static char buf[160 * 1024];
    char p[600];
    int n = os_lib_save(&O.lib, buf, sizeof buf);
    if (n > 0 && data_path("library.cfg", p, sizeof p) && !os_file_write(p, buf, (size_t)n)) save_failed(p);
}

static void load_all(void) {
    char p[600];
    size_t len;
    char *t;
    if (data_path("settings.cfg", p, sizeof p) && (t = os_file_read(p, 16 * 1024, &len))) { os_settings_load(&O.set, t, len); free(t); }
    if (data_path("library.cfg", p, sizeof p) && (t = os_file_read(p, 256 * 1024, &len))) {
        if (!os_lib_load(&O.lib, t, len)) kb_log(KB_LOG_WARN, "library.cfg unreadable; using defaults");
        free(t);
    }
}

/* ------------------------------------------------- volume, brightness, MENU, battery notice */
/* On a console whose whole system is Kirabako these keys are ours, in the menus and in every game:
 *   volume keys = volume, MENU + volume keys = brightness, MENU held = back to the home screen;
 *   without volume keys: MENU (HOME) + up/down = volume, + left/right = brightness. */
enum { OSD_VOLUME = 0, OSD_BRIGHTNESS, OSD_BATTERY };
static void osd_show(int kind, int frames) { O.osd_kind = kind; O.osd_t = frames; }

static void set_brightness(int v) {
    v = v < 3 ? 3 : v > 100 ? 100 : v;
    if (v == O.dev_info.brightness_pct) return;
    kb_device_set_brightness(v);
    O.dev_info.brightness_pct = v;
    if (O.dev_info.own_system) O.set.brightness = v;
}
static int brightness_step(int v, int d) {   /* tens, with a very dark step below 10 for playing in the dark */
    if (d > 0) return v < 10 ? 10 : v / 10 * 10 + 10;
    return v <= 10 ? 3 : (v + 9) / 10 * 10 - 10;
}

static void system_keys_tick(void) {
    if (O.osd_t > 0 && --O.osd_t == 0 && O.osd_save) { O.osd_save = false; save_settings(); }
    if (!O.dev_info.own_system) return;
    uint32_t now = kb_system_keys(), was = O.sys_prev;
    O.sys_prev = now;
#define UP_DOWN(up, down) (((now & (up)) ? 1 : 0) - ((now & (down)) ? 1 : 0))
    int keys = UP_DOWN(KB_SYS_VOLUME_UP, KB_SYS_VOLUME_DOWN), sound = UP_DOWN(KB_SYS_SOUND_UP, KB_SYS_SOUND_DOWN), lamp = UP_DOWN(KB_SYS_LIGHT_UP, KB_SYS_LIGHT_DOWN);
#undef UP_DOWN
    int d = keys ? keys : sound ? sound : lamp;
    bool bright = keys ? (now & KB_SYS_MENU) != 0 : !sound;
    int fired = 0;
    if (!d || ((now ^ was) & ~(uint32_t)KB_SYS_MENU)) O.sys_rep = 0;
    if (d && (now & KB_SYS_MENU)) O.menu_used = true;
    if (d) { if (O.sys_rep == 0 || (O.sys_rep >= 24 && (O.sys_rep - 24) % 7 == 0)) fired = d; O.sys_rep++; }
    if (fired && bright) {
        set_brightness(brightness_step(O.dev_info.brightness_pct, fired));
        O.osd_save = true;
        osd_show(OSD_BRIGHTNESS, 75);
    } else if (fired) {
        int v = O.set.mute ? (fired > 0 ? O.set.master : 0) : O.set.master + fired;
        if (O.set.mute && fired > 0) O.set.mute = false;
        O.set.master = v < 0 ? 0 : v > OS_VOL_STEPS ? OS_VOL_STEPS : v;
        kb_audio_set_master((float)O.set.master / OS_VOL_STEPS);
        kb_audio_set_mute(O.set.mute);
        O.osd_save = true;
        osd_show(OSD_VOLUME, 75);
    }
    if (!(now & KB_SYS_MENU)) { O.menu_t = 0; O.menu_used = false; }
    else if (!O.menu_used) O.menu_t++;
}

/* fresh battery numbers: every two seconds in the menus, every ten in software */
static void device_tick(int every) {
    if (!O.dev_info.present || ++O.dev_info_t < every) return;
    O.dev_info_t = 0;
    int b = O.dev_info.brightness_pct;
    kb_device_query(&O.dev_info);
    O.dev_info.brightness_pct = b;
    const kb_device_info *i = &O.dev_info;
    if (!i->has_battery || !i->own_system) return;
    if (i->charging || i->battery_full || i->battery_pct > 12) { O.low_told[0] = O.low_told[1] = false; return; }
    int k = i->battery_pct <= 5 ? 1 : i->battery_pct <= 10 ? 0 : -1;
    if (k >= 0 && !O.low_told[k]) { O.low_told[0] = true; if (k) O.low_told[1] = true; osd_show(OSD_BATTERY, 240); }
}

/* the darkest and the lightest colour of whatever palette is showing */
static void overlay_colors(int *dk, int *lt) {
    const kb_palette *p = kb_palette_get();
    uint8_t map[KB_PALETTE_SIZE];
    kb_palette_get_map(map);
    *dk = *lt = 0;
    for (int i = 1; i < KB_PALETTE_SIZE; i++) {
        if (kb_rgb_luma(p->colors[map[i]]) < kb_rgb_luma(p->colors[map[*dk]])) *dk = i;
        if (kb_rgb_luma(p->colors[map[i]]) > kb_rgb_luma(p->colors[map[*lt]])) *lt = i;
    }
}

static void osd_draw(void) {
    if (O.osd_t <= 0) return;
    int dk, lt;
    overlay_colors(&dk, &lt);
    kb_draw_state_push();
    kb_draw_state_reset();
    kb_rectfill(50, 24, 140, 26, (kb_color)dk);
    kb_rect(50, 24, 140, 26, (kb_color)lt);
    char t[32];
    int bars = -1;
    if (O.osd_kind == OSD_VOLUME) {
        snprintf(t, sizeof t, O.set.mute ? "MUTED" : "VOLUME %d", O.set.master * 10);
        bars = O.set.mute ? 0 : O.set.master;
    } else if (O.osd_kind == OSD_BRIGHTNESS) {
        snprintf(t, sizeof t, "BRIGHTNESS %d", O.dev_info.brightness_pct);
        bars = O.dev_info.brightness_pct / 10;
    } else snprintf(t, sizeof t, "BATTERY LOW  %d%%", O.dev_info.battery_pct);
    kb_text_centered(t, 120, bars >= 0 ? 28 : 33, (kb_color)lt);
    for (int i = 0; i < 10 && bars >= 0; i++) {
        if (i < bars) kb_rectfill(62 + i * 12, 39, 9, 6, (kb_color)lt);
        else kb_rect(62 + i * 12, 39, 9, 6, (kb_color)lt);
    }
    kb_draw_state_pop();
}

/* -------------------------------------------------------------- utilities */
static void message(const char *m) {
    snprintf(O.msg, sizeof O.msg, "%s", m);
    int t = 60 + 3 * (int)strlen(O.msg);   /* long enough to read; A or B closes it sooner */
    O.msg_t = t > 150 ? t : 150;
}
void os_message(const char *text) { message(text); }
static void go(os_scene s) { O.scene = s; }
/* native (C) cartridges: on out of the box; the system can force them on or off, developer mode can turn them off */
static bool native_forced(void) { return O.cfg.allow_native || O.cfg.deny_native; }
static bool native_allowed(void) { return !O.cfg.deny_native && (O.cfg.allow_native || O.set.native); }

static void open_menu(const char *title) { ui_menu_open(&O.menu, title); O.modal = M_MENU; O.act = A_MENU; }
static void menu_add(const char *opt, int c) { O.mcode[O.menu.n] = c; ui_menu_add(&O.menu, opt); }

static int folder_items(int f, int *out) { return os_lib_folder_items(&O.lib, f, out, OS_MAX_ITEMS); }

static void remember(void) { O.lib.last_folder = O.scene == OS_SCENE_FOLDER ? O.folder : -1; O.lib.last_index = O.scene == OS_SCENE_FOLDER ? O.item_sel : O.root_sel; }

static void list_nav(int *sel, int *first, int n, int visible) {
    if (n <= 0) { *sel = 0; *first = 0; return; }
    if (kb_btn_repeat(KB_BTN_UP))   { *sel = (*sel + n - 1) % n; ui_play(UI_SND_MOVE); }
    if (kb_btn_repeat(KB_BTN_DOWN)) { *sel = (*sel + 1) % n; ui_play(UI_SND_MOVE); }
    if (kb_btn_repeat(KB_BTN_LEFT) && n > visible)  { *sel = *sel - visible < 0 ? 0 : *sel - visible; ui_play(UI_SND_MOVE); }
    if (kb_btn_repeat(KB_BTN_RIGHT) && n > visible) { *sel = *sel + visible >= n ? n - 1 : *sel + visible; ui_play(UI_SND_MOVE); }
    if (*sel >= n) *sel = n - 1;
    if (*sel < *first) *first = *sel;
    if (*sel >= *first + visible) *first = *sel - visible + 1;
    if (*first > n - visible) *first = n - visible > 0 ? n - visible : 0;
}

/* ------------------------------------------------------- software runner */
static void engine_clean(void) {
    kb_audio_stop_all();
    kb_palette_cycle_clear();
    kb_palette_cycle_pause(false);
    kb_palette_map_reset();
    kb_palette_set_backdrop(0);
    kb_draw_state_reset();
}

/* How fast is a game? Counted while it runs, one line in the log when it ends (on the RG CubeXX the log is a file on
 * the card), and the processor may run at full speed meanwhile. */
static void perf_start(void) {
    memset(&O.perf, 0, sizeof O.perf);
    kb_device_game_speed(true);
}
static void perf_frame(void) {   /* before a picture is drawn: the figures are those of the one before it */
    const kb_stats *st = kb_get_stats();
    if (!O.perf.first) { O.perf.first = st->frame + 1; return; }
    if (st->frame < O.perf.first + 180) return;   /* loading, and the first seconds: say nothing about the game */
    if (!O.perf.frames) O.perf.t0 = os_bench_now_ms();
    O.perf.frames++;
    O.perf.ms += st->frame_ms;
    if (st->frame_ms > O.perf.worst) O.perf.worst = st->frame_ms;
    if (st->frame_ms > 1000.0 / KB_TICK_HZ) O.perf.slow++;
    if (st->fps > 0 && (O.perf.low <= 0 || st->fps < O.perf.low)) O.perf.low = st->fps;
}
static void perf_end(void) {
    kb_device_game_speed(false);
    if (O.perf.frames < 120) return;
    double s = (os_bench_now_ms() - O.perf.t0) / 1000.0;
    kb_log(KB_LOG_INFO, "speed: %.1f pictures/s, slowest second %.0f, over %.0f s", s > 0 ? (double)O.perf.frames / s : 0, O.perf.low, s);
    kb_log(KB_LOG_INFO, "speed: %.1f ms a picture, longest %.0f, %llu of %llu over 16.7", O.perf.ms / (double)O.perf.frames, O.perf.worst,
           (unsigned long long)O.perf.slow, (unsigned long long)O.perf.frames);
    O.perf.frames = 0;
}

/* ---- C software that takes the console down with it ----
 * Whatever goes wrong in it ends Kirabako too, and the launcher starts Kirabako again. A small file says which software
 * was running: the player is told, and software that starts by itself is not started again and again. It names the
 * kernel's start, because with the power simply gone the file stays behind as well. */
static bool boot_id(char *out, size_t cap) {
    size_t n = 0;
    char *t = os_file_read("/proc/sys/kernel/random/boot_id", cap - 1, &n);
    if (t) snprintf(out, cap, "%.*s", (int)strcspn(t, "\n"), t);
    free(t);
    return n > 0;
}
static void native_running(const char *name) {   /* NULL: it has ended */
    char p[600], id[64];
    if (!data_path("tmp/running", p, sizeof p)) return;
    if (!name) { remove(p); return; }
    FILE *f = boot_id(id, sizeof id) ? fopen(p, "wb") : NULL;
    if (f) { fprintf(f, "%s\n%s\n", id, name); fclose(f); }
}
static void native_crashed(void) {   /* at the start: did it? And away with what it could not clear up */
    char p[600], id[64];
    size_t n;
    if (!data_path("tmp/running", p, sizeof p)) return;
    char *t = os_file_read(p, 200, &n), *name = t ? strchr(t, '\n') : NULL;
    if (name && boot_id(id, sizeof id) && (size_t)(name - t) == strlen(id) && !strncmp(t, id, strlen(id))) {
        char m[160];
        name[1 + strcspn(name + 1, "\n")] = '\0';
        kb_log(KB_LOG_ERROR, "%s crashed", name + 1);
        snprintf(m, sizeof m, "%.40s crashed. Kirabako had to start again.", name + 1);
        message(m);
        O.autostart[0] = '\0';
    }
    free(t);
    remove(p);
    data_path("tmp", p, sizeof p);
    DIR *d = opendir(p);
    if (!d) return;
    for (struct dirent *e; (e = readdir(d));) {
        static const char *const file[] = { "cart.so", "cart.dylib", "cart.dll" };
        char q[900];
        if (strncmp(e->d_name, "kirabako-native-", 16)) continue;
        for (int i = 0; i < 3; i++) if (snprintf(q, sizeof q, "%s/%s/%s", p, e->d_name, file[i]) < (int)sizeof q) unlink(q);
        if (snprintf(q, sizeof q, "%s/%s", p, e->d_name) < (int)sizeof q) rmdir(q);
    }
    closedir(d);
}

static void start_cartridge(const char *path, int item);
static void ask_launch_cartridge(const os_found_cart *fc, int item);
static int  installed_find(const char *id);
static bool refresh_installed(void);

static void launch(int item) {
    if (item < 0 || item >= O.lib.nitems) return;
    const os_item *it = &O.lib.items[item];
    const os_builtin *b = it->builtin >= 0 ? os_builtin_get(it->builtin) : NULL;
    if (!b) {
        int k = installed_find(it->id);
        if (k < 0 || !kb_cart_candidate(O.inst[k].path)) { ui_play(UI_SND_ERROR); message("This software is no longer in the games folder."); return; }
        ask_launch_cartridge(&O.inst[k], item);
        return;
    }
    os_lib_mark_played(&O.lib, item);
    remember();
    save_library();
    engine_clean();
    kb_palette_set(kb_theme_get(KB_THEME_DEFAULT));   /* neutral start; the software sets its own palette */
    O.app = b->make();
    O.app_return = O.scene;
    if (O.app.init && !O.app.init(O.app.user)) {
        engine_clean();
        ui_play(UI_SND_ERROR);
        message("The software failed to start.");
        kb_log(KB_LOG_ERROR, "launch failed: %s", it->id);
        memset(&O.app, 0, sizeof O.app);
        return;
    }
    snprintf(O.app_id, sizeof O.app_id, "%s", it->id);
    kb_log(KB_LOG_INFO, "launched %s", it->id);
    O.home_hold = 0;
    O.banner = 150;
    perf_start();
    go(OS_SCENE_APP);
}

static void return_home(void) {
    perf_end();
    if (O.session) {
        kb_session_end(O.session);
        O.session = NULL;
        native_running(NULL);
        /* many games do not look at what kb.save() returns, and a card may fail after it has */
        if (kb_runtime_save_lost()) message("The game could not be saved: the memory card is full or write-protected.");
    }
    if (O.app.shutdown) O.app.shutdown(O.app.user);
    memset(&O.app, 0, sizeof O.app);
    kb_log(KB_LOG_INFO, "returned to OS from %s", O.app_id);
    O.app_id[0] = '\0';
    engine_clean();
    kb_palette_set(kb_os_palette());   /* the OS gets its own theme back */
    go(O.app_return);
    O.wait_release = true;
    ui_play(UI_SND_BACK);
}

static void app_update(void) {
    bool combo = (kb_btn(KB_BTN_START) && kb_btn(KB_BTN_SELECT)) || O.menu_t > 0;
    O.home_hold = combo ? O.home_hold + 1 : 0;
    if (O.home_hold >= OS_HOME_HOLD_FRAMES) { return_home(); return; }
    if (O.banner > 0) O.banner--;
    if (O.session) {
        kb_session_update(O.session);
        /* software that was just reading a file when its card went stops with an error of its own: same thing */
        if (kb_session_card_removed(O.session) ||
            (kb_session_failed(O.session) && O.frame % 8 == 0 && !kb_cart_candidate(O.running_path))) {
            /* like pulling a game card: the software closes and the console says why */
            return_home();
            ui_play(UI_SND_ERROR);
            message("The software was closed because the SD card was removed.");
            return;
        }
        if (kb_session_quit_requested(O.session)) return_home();
        return;
    }
    if (O.app.update) O.app.update(O.app.user);
}

static void app_draw(void) {
    if (O.session) kb_session_draw(O.session);
    else if (O.app.draw) O.app.draw(O.app.user);
    perf_frame();
    if (O.set.show_fps) {
        int d, l;
        char t[16];
        overlay_colors(&d, &l);
        snprintf(t, sizeof t, "%.0f", kb_get_stats()->fps);
        int w = kb_text_width(t);
        kb_draw_state_push();
        kb_draw_state_reset();
        kb_rectfill(240 - w - 5, 0, w + 5, 11, (kb_color)d);
        kb_text(t, 240 - w - 2, 2, (kb_color)l);
        kb_draw_state_pop();
    }
    if (O.session && kb_session_failed(O.session)) O.banner = 0;   /* the error screen says it itself */
    if (O.banner <= 0 && O.home_hold < 8) return;
    /* overlay drawn in the software's own palette: pick its darkest/lightest slots */
    int dk, lt;
    overlay_colors(&dk, &lt);
    kb_draw_state_push();
    kb_draw_state_reset();
    if (O.home_hold >= 8) {
        kb_rectfill(40, 108, 160, 24, (kb_color)dk);
        kb_rect(40, 108, 160, 24, (kb_color)lt);
        kb_text_centered("RETURNING HOME...", 120, 112, (kb_color)lt);
        kb_rectfill(46, 123, 148 * O.home_hold / OS_HOME_HOLD_FRAMES, 4, (kb_color)lt);
    } else if (O.banner > 0 && O.banner < 140) {
        kb_rectfill(0, 228, 240, 12, (kb_color)dk);
        char t[40];
        snprintf(t, sizeof t, "HOLD %s FOR HOME", O.dev_info.own_system ? O.dev_info.home_key : "START+SELECT");
        kb_text_centered(t, 120, 230, (kb_color)lt);
    }
    kb_draw_state_pop();
}

/* ------------------------------------------------------------- main menu */
static void icon_library(int cx, int cy) {
    static const kb_color c[3] = { UI_DARK, UI_MID, UI_INK };
    for (int i = 0; i < 3; i++) {
        int x = cx - 17 + i * 12, y = cy - 15 + (i == 1 ? -3 : 0);
        ui_rrect(x, y, 11, 30 + (i == 1 ? 3 : 0), c[i], UI_INK);
        kb_rectfill(x + 2, y + 5, 7, 6, UI_PAPER);
        kb_hline(x + 2, x + 8, y + 20, UI_LIGHT);
    }
}

static void icon_card(int cx, int cy, bool big) {
    int s = big ? 2 : 1;
    int w = 26 * s, h = 32 * s, x = cx - w / 2, y = cy - h / 2;
    ui_rrect(x, y, w, h, UI_DARK, UI_INK);
    kb_trifill(x + w - 8 * s, y - 1, x + w, y - 1, x + w, y + 8 * s, UI_PAPER);   /* notched corner */
    kb_line(x + w - 8 * s, y, x + w - 1, y + 8 * s - 1, UI_INK);
    for (int i = 0; i < 4; i++) kb_rectfill(x + 4 * s + i * 4 * s, y + 3 * s, 2 * s, 6 * s, UI_LIGHT);
    ui_rrect(x + 3 * s, y + 13 * s, w - 6 * s, 15 * s, UI_PAPER, UI_INK);
    kb_text_centered("\x7f", cx + 1, y + 17 * s, UI_MID);
}

/* 33×33 pixel-art gear (8 flat teeth): 0 outline, 1 body, '.' empty (the hole shows the tile behind it) */
static const char *const GEAR_ART[33] = {
    ".................................",
    ".............0000000.............",
    ".............0111110.............",
    ".......0.....0111110.....0.......",
    "......010....0111110....010......",
    ".....01110...0111110...01110.....",
    "....0111110001111111000111110....",
    "...011111111111111111111111110...",
    "....0111111111111111111111110....",
    ".....01111111111111111111110.....",
    "......011111110000011111110......",
    "......01111110.....01111110......",
    "......0111110.......0111110......",
    ".00000111110.........01111100000.",
    ".0111111110...........0111111110.",
    ".0111111110...........0111111110.",
    ".0111111110...........0111111110.",
    ".0111111110...........0111111110.",
    ".0111111110...........0111111110.",
    ".00000111110.........01111100000.",
    "......0111110.......0111110......",
    "......01111110.....01111110......",
    "......011111110000011111110......",
    ".....01111111111111111111110.....",
    "....0111111111111111111111110....",
    "...011111111111111111111111110...",
    "....0111110001111111000111110....",
    ".....01110...0111110...01110.....",
    "......010....0111110....010......",
    ".......0.....0111110.....0.......",
    ".............0111110.............",
    ".............0000000.............",
    ".................................",
};

static void icon_gear(int cx, int cy) {
    static const kb_color ink[2] = { UI_INK, UI_DARK };
    for (int y = 0; y < 33; y++)
        for (int x = 0; x < 33; x++) {
            char ch = GEAR_ART[y][x];
            if (ch == '0' || ch == '1') kb_pset(cx - 16 + x, cy - 16 + y, ink[ch - '0']);
        }
}

const char *os_cart_state_name(os_cart_state s) {
    static const char *const n[OS_CART_STATE_COUNT] = { "No card", "Card inserted", "Scanning...", "Ready to play",
                                                        "Not a Kirabako card", "Unsupported format", "Read error",
                                                        "Safe to remove" };
    return ((int)s >= 0 && s < OS_CART_STATE_COUNT) ? n[s] : "?";
}

static void main_update(void) {
    if (kb_btn_repeat(KB_BTN_UP) || kb_btn_repeat(KB_BTN_LEFT))    { O.main_sel = (O.main_sel + 2) % 3; ui_play(UI_SND_MOVE); }
    if (kb_btn_repeat(KB_BTN_DOWN) || kb_btn_repeat(KB_BTN_RIGHT)) { O.main_sel = (O.main_sel + 1) % 3; ui_play(UI_SND_MOVE); }
    if (kb_btnp(KB_BTN_A)) {
        ui_play(UI_SND_SELECT);
        if (O.main_sel == 0) {
            if (refresh_installed()) save_library();
            /* remember the last selected location */
            if (O.lib.last_folder >= 0 && O.lib.last_folder < O.lib.nfolders) {
                O.folder = O.lib.last_folder; O.root_sel = O.folder; O.item_sel = O.lib.last_index; O.item_first = 0;
                go(OS_SCENE_FOLDER);
            } else { O.root_sel = O.lib.last_index; go(OS_SCENE_LIBRARY); }
        } else if (O.main_sel == 1) go(OS_SCENE_CART);
        else { O.settings_sel = 0; go(OS_SCENE_SETTINGS); }
    }
}

/* right end of the home screen's title bar: MUTED, the time, the battery */
static void status_draw(void) {
    int x = 235;
    char b[24];
    if (O.dev_info.has_battery) {
        int pct = O.dev_info.battery_pct;
        snprintf(b, sizeof b, "%d%%", pct);
        x -= kb_text_width(b);
        kb_text(b, x, 5, UI_ON_DARK);
        x -= 23;
        /* nearly empty: the battery blinks */
        if (pct > 10 || O.dev_info.charging || O.dev_info.battery_full || O.frame / 30 % 2) ui_battery(x, 4, pct, O.dev_info.charging, UI_ON_DARK);
        x -= O.dev_info.charging ? 14 : 8;
    }
    kb_clock c;
    bool known = kb_clock_get(&c);
    kb_clock_text(known ? &c : NULL, O.set.clock24, b, sizeof b);
    x -= kb_text_width(b);
    kb_text(b, x, 5, UI_ON_DARK);
    if (O.set.mute) kb_text("MUTED", x - 8 - kb_text_width("MUTED"), 5, UI_SOFT_ON_DARK);
}

static void main_draw(void) {
    ui_background(O.frame);
    ui_header("KIRABAKO", NULL);
    status_draw();
    static const char *const label[3] = { "LIBRARY", "SD CARD", "SETTINGS" };
    char sub[3][40];
    snprintf(sub[0], sizeof sub[0], "%d programs", O.lib.nitems);
    snprintf(sub[1], sizeof sub[1], "%s", O.cart.state == OS_CART_VALID && O.cart.name[0] ? O.cart.name : os_cart_state_name(O.cart.state));
    snprintf(sub[2], sizeof sub[2], "Theme: %s", kb_os_palette()->name);
    for (int i = 0; i < 3; i++) {
        bool sel = O.main_sel == i;
        int off = sel ? -2 : 0, x = 12 + off, y = 26 + i * 66 + off;
        if (sel) ui_rrect(15, 29 + i * 66, 216, 58, UI_INK, UI_INK);
        ui_rrect(x, y, 216, 58, sel ? UI_MID : UI_LIGHT, UI_INK);
        ui_rrect(x + 6, y + 6, 46, 46, UI_PAPER, UI_INK);
        if (i == 0) icon_library(x + 29, y + 29);
        else if (i == 1) icon_card(x + 29, y + 29, false);
        else icon_gear(x + 29, y + 29);
        kb_text_scaled(label[i], x + 62, y + 13, sel ? UI_ON_MID : UI_ON_LIGHT, 2);
        kb_text(sub[i], x + 62, y + 36, sel ? UI_ON_MID : UI_SOFT_ON_LIGHT);
        if (i == 1 && O.cart.state != OS_CART_NONE) kb_circfill(x + 204, y + 10, 3, O.cart.state == OS_CART_VALID ? UI_INK : UI_DARK);
    }
    ui_hints("\x80\x81 CHOOSE   A OPEN");
}

/* -------------------------------------------------------------- library */
#define ROOT_VIS 10
static void root_update(void) {
    int n = O.lib.nfolders + 1;   /* + "New folder" */
    list_nav(&O.root_sel, &O.root_first, n, ROOT_VIS);
    O.lib.last_folder = -1; O.lib.last_index = O.root_sel;
    bool on_folder = O.root_sel < O.lib.nfolders;
    if (kb_btnp(KB_BTN_A)) {
        ui_play(UI_SND_SELECT);
        if (on_folder) { O.folder = O.root_sel; O.item_sel = 0; O.item_first = 0; go(OS_SCENE_FOLDER); }
        else { ui_kb_open(&O.kb, "NEW FOLDER", ""); O.modal = M_KB; O.act = A_NEW_FOLDER; }
    }
    if (kb_btnp(KB_BTN_C)) {
        ui_play(UI_SND_SELECT);
        if (on_folder) {
            open_menu(O.lib.folders[O.root_sel].name);
            menu_add("Open", C_OPEN_FOLDER);
            if (!O.lib.folders[O.root_sel].system) { menu_add("Rename", C_RENAME_FOLDER); menu_add("Delete folder", C_DELETE_FOLDER); }
            menu_add("New folder", C_NEW_FOLDER);
            O.act_arg = O.root_sel;
        } else { ui_kb_open(&O.kb, "NEW FOLDER", ""); O.modal = M_KB; O.act = A_NEW_FOLDER; }
    }
    if (kb_btnp(KB_BTN_SELECT)) { O.lib.sort = (os_sort)((O.lib.sort + 1) % OS_SORT_COUNT); ui_play(UI_SND_TOGGLE); save_library(); }
    if (kb_btnp(KB_BTN_B)) { ui_play(UI_SND_BACK); save_library(); go(OS_SCENE_MAIN); }
}

static void folder_icon(int x, int y, bool system) {
    kb_rectfill(x, y + 2, 7, 3, UI_DARK);
    ui_rrect(x, y + 4, 16, 11, system ? UI_LIGHT : UI_DARK, UI_INK);
    kb_hline(x + 2, x + 13, y + 7, system ? UI_MID : UI_MID);
}

static void root_draw(void) {
    ui_background(O.frame);
    char r[24];
    snprintf(r, sizeof r, "SORT %s", os_sort_name(O.lib.sort));
    ui_header("LIBRARY", r);
    int n = O.lib.nfolders + 1;
    for (int i = 0; i < ROOT_VIS && O.root_first + i < n; i++) {
        int k = O.root_first + i, y = 22 + i * 20;
        bool sel = k == O.root_sel;
        ui_row(y, 19, sel);
        if (k < O.lib.nfolders) {
            folder_icon(12, y + 1, O.lib.folders[k].system);
            kb_text(O.lib.folders[k].name, 34, y + 6, sel ? UI_ON_MID : UI_INK);
            char c[12];
            snprintf(c, sizeof c, "%d", os_lib_folder_count(&O.lib, k));
            kb_text(c, 222 - kb_text_width(c), y + 6, sel ? UI_ON_MID : UI_SOFT);
        } else {
            kb_text("+", 17, y + 6, sel ? UI_ON_MID : UI_SOFT);
            kb_text("New folder", 34, y + 6, sel ? UI_ON_MID : UI_SOFT);
        }
    }
    ui_scrollbar(234, 22, 200, O.root_first, ROOT_VIS, n);
    ui_hints("A OPEN  C EDIT  SEL SORT  B BACK");
}

#define FOLDER_VIS 7
static void folder_update(void) {
    int idx[OS_MAX_ITEMS];
    int n = folder_items(O.folder, idx);
    list_nav(&O.item_sel, &O.item_first, n, FOLDER_VIS);
    O.lib.last_folder = O.folder; O.lib.last_index = O.item_sel;
    if (n && kb_btnp(KB_BTN_A)) { ui_play(UI_SND_SELECT); launch(idx[O.item_sel]); return; }
    if (n && kb_btnp(KB_BTN_C)) {
        int k = idx[O.item_sel];
        ui_play(UI_SND_SELECT);
        open_menu(O.lib.items[k].name);
        menu_add("Launch", C_LAUNCH);
        menu_add("Info", C_INFO);
        menu_add("Rename", C_RENAME_ITEM);
        menu_add("Move to...", C_MOVE);
        if (strcmp(O.lib.items[k].name, O.lib.items[k].original_name)) menu_add("Restore name", C_RESTORE);
        O.act_arg = k;
    }
    if (kb_btnp(KB_BTN_SELECT)) { O.lib.sort = (os_sort)((O.lib.sort + 1) % OS_SORT_COUNT); ui_play(UI_SND_TOGGLE); save_library(); }
    if (kb_btnp(KB_BTN_B)) { ui_play(UI_SND_BACK); O.root_sel = O.folder; save_library(); go(OS_SCENE_LIBRARY); }
}

static const char *type_tag(os_sw_type t) {
    static const char *const n[] = { "GAME", "APP", "DEMO", "UTIL" };
    return ((int)t >= 0 && t < OS_SW_TYPE_COUNT) ? n[t] : "?";
}

static void folder_draw(void) {
    ui_background(O.frame);
    int idx[OS_MAX_ITEMS];
    int n = folder_items(O.folder, idx);
    char r[24];
    snprintf(r, sizeof r, "%d \x84 %s", n, os_sort_name(O.lib.sort));
    ui_header(O.lib.folders[O.folder].name, r);
    if (!n) {
        ui_rrect(20, 70, 200, 70, UI_PAPER, UI_MID);
        kb_text_centered("Nothing here yet", 120, 84, UI_INK);
        ui_text_wrap("Move software here with C > Move to... in another folder.", 30, 100, 30, 3, UI_SOFT);
        ui_hints("B BACK");
        return;
    }
    for (int i = 0; i < FOLDER_VIS && O.item_first + i < n; i++) {
        int k = idx[O.item_first + i], y = 22 + i * 20;
        bool sel = O.item_first + i == O.item_sel;
        ui_row(y, 19, sel);
        ui_icon(O.lib.items[k].icon, 12, y + 2, 1);
        kb_text(O.lib.items[k].name, 34, y + 6, sel ? UI_ON_MID : UI_INK);
        kb_text(type_tag(O.lib.items[k].type), 222 - kb_text_width(type_tag(O.lib.items[k].type)), y + 6, sel ? UI_ON_MID : UI_SOFT);
    }
    ui_scrollbar(234, 22, FOLDER_VIS * 20, O.item_first, FOLDER_VIS, n);
    const os_item *it = &O.lib.items[idx[O.item_sel < n ? O.item_sel : 0]];
    ui_rrect(6, 166, 228, 58, UI_PAPER, UI_INK);
    char b[64];
    snprintf(b, sizeof b, "%s  v%s", it->developer, it->version);
    kb_text(b, 12, 170, UI_SOFT);
    ui_text_wrap(it->description, 12, 181, 36, 4, UI_INK);
    ui_hints("A PLAY  C MENU  SEL SORT  B BACK");
}

static void info_update(void) {
    if (kb_btnp(KB_BTN_A)) { ui_play(UI_SND_SELECT); launch(O.info_item); return; }
    if (kb_btnp(KB_BTN_B)) { ui_play(UI_SND_BACK); go(OS_SCENE_FOLDER); }
}

static void info_draw(void) {
    ui_background(O.frame);
    const os_item *it = &O.lib.items[O.info_item];
    ui_header("SOFTWARE INFO", type_tag(it->type));
    ui_rrect(10, 26, 72, 72, UI_PAPER, UI_INK);
    ui_icon(it->icon, 14, 30, 4);
    kb_text_scaled(it->name, 90, 30, UI_INK, kb_text_width(it->name) * 2 <= 144 ? 2 : 1);
    char b[64];
    int y = 52;
    snprintf(b, sizeof b, "BY %s", it->developer); kb_text(b, 90, y, UI_SOFT); y += 10;
    snprintf(b, sizeof b, "VERSION %s", it->version); kb_text(b, 90, y, UI_SOFT); y += 10;
    snprintf(b, sizeof b, "%s", os_sw_type_name(it->type)); kb_text(b, 90, y, UI_SOFT); y += 10;
    snprintf(b, sizeof b, "IN %s", O.lib.folders[it->folder].name); kb_text(b, 90, y, UI_SOFT);
    ui_rrect(10, 106, 220, 116, UI_PAPER, UI_INK);
    ui_text_wrap(it->description, 18, 114, 34, 9, UI_INK);
    if (strcmp(it->name, it->original_name)) { snprintf(b, sizeof b, "Originally: %s", it->original_name); kb_text(b, 18, 208, UI_FAINT); }
    ui_hints("A PLAY   B BACK");
}

/* ------------------------------------------------------------- SD card */
static void slot_close(void) { O.slot_n = 0; O.slot_sel = 0; O.slot_broken = 0; }

/* Mirror the slot into the SD Card screen's display info. */
static void slot_publish(os_cart_state st) {
    if (O.cart_override) return;
    memset(&O.cart, 0, sizeof O.cart);
    O.cart.state = st;
    if (st == OS_CART_VALID && O.slot_n > 0) {
        const os_found_cart *fc = &O.slot[O.slot_sel];
        os_name_sanitize(fc->info.name, O.cart.name, sizeof O.cart.name);
        if (fc->status == KB_CART_OK) snprintf(O.cart.detail, sizeof O.cart.detail, "v%.23s  %.39s", fc->info.version, fc->info.developer);
        else snprintf(O.cart.detail, sizeof O.cart.detail, "Can't run here: %s", fc->reason);
        O.cart.icon = fc->has_icon ? fc->icon : NULL;
    } else if (st == OS_CART_INVALID) {
        if (O.slot_broken == 1) {   /* the scan leaves the one it could not use in the first place */
            const char *file = strrchr(O.slot[0].path, '/');
            snprintf(O.cart.detail, sizeof O.cart.detail, "%.30s: %s", file ? file + 1 : O.slot[0].path, O.slot[0].reason);
        } else if (O.slot_broken) snprintf(O.cart.detail, sizeof O.cart.detail, "%d damaged cartridges", O.slot_broken);
        else snprintf(O.cart.detail, sizeof O.cart.detail, "No Kirabako software on it");
    } else if (st == OS_CART_UNSUPPORTED_FS) {
        snprintf(O.cart.detail, sizeof O.cart.detail, "%.20s - use FAT32 or exFAT", O.card_fs[0] ? O.card_fs : "unknown");
    } else if (st == OS_CART_READ_ERROR) {
        snprintf(O.cart.detail, sizeof O.cart.detail, "The card could not be read");
    } else if (st == OS_CART_EJECTED) {
        snprintf(O.cart.detail, sizeof O.cart.detail, "The card can be taken out");
    }
}

static void slot_scan(void) {
    slot_close();
    if (!os_card_fs_supported(O.card_root, O.card_fs, sizeof O.card_fs)) { slot_publish(OS_CART_UNSUPPORTED_FS); return; }
    struct stat st;
    if (stat(O.card_root, &st) != 0) { slot_publish(OS_CART_READ_ERROR); return; }
    if (S_ISDIR(st.st_mode) && access(O.card_root, R_OK | X_OK) != 0) { slot_publish(OS_CART_READ_ERROR); return; }
    O.slot_n = os_scan_cartridges(O.card_root, O.slot, OS_SLOT_MAX_CARTS, &O.slot_broken);
    kb_log(KB_LOG_INFO, "SD card %s: %d cartridge(s), %d damaged", O.card_root, O.slot_n, O.slot_broken);
    slot_publish(O.slot_n > 0 ? OS_CART_VALID : OS_CART_INVALID);
}

/* Called every OS frame (not while software runs): notices cards coming and going. */
static void slot_tick(void) {
    if (O.cart_override) return;
    if (--O.slot_poll <= 0) {
        O.slot_poll = 30;
        char root[PATH_MAX] = "";
        bool present = O.virtual_mode ? os_card_present_at(O.virtual_card)
                                      : (O.cfg.card_dirs && os_card_resolve(O.cfg.card_dirs, root, sizeof root));
        if (O.virtual_mode && present) snprintf(root, sizeof root, "%s", O.virtual_card);
        if (!present) {
            if (O.cart.state != OS_CART_NONE) {
                kb_log(KB_LOG_INFO, "SD card removed");
                slot_close();
                O.card_root[0] = '\0';
                slot_publish(OS_CART_NONE);
            }
        } else if (O.cart.state == OS_CART_NONE || strcmp(root, O.card_root)) {
            snprintf(O.card_root, sizeof O.card_root, "%s", root);
            O.slot_timer = 20;
            slot_publish(OS_CART_INSERTED);
            ui_play(UI_SND_TOGGLE);
        } else if (O.cart.state == OS_CART_VALID) {
            /* a cartridge folder deleted or replaced while the card stays in: scan again */
            for (int i = 0; i < O.slot_n; i++)
                if (!kb_cart_candidate(O.slot[i].path)) { slot_scan(); break; }
        }
    }
    if (O.cart.state == OS_CART_INSERTED && --O.slot_timer <= 0) { O.slot_timer = 24; slot_publish(OS_CART_SCANNING); }
    else if (O.cart.state == OS_CART_SCANNING && --O.slot_timer <= 0) slot_scan();
}

static void eject_card(void) {
    slot_close();
    sync();   /* flush anything written to the card (saves live on the system card, but be safe) */
    slot_publish(OS_CART_EJECTED);
    kb_log(KB_LOG_INFO, "SD card ejected: safe to remove");
}

static void cart_update(void) {
    os_cart_state st = O.cart.state;
    if (st == OS_CART_VALID && O.slot_n > 1 && !O.cart_override) {
        int before = O.slot_sel;
        if (kb_btn_repeat(KB_BTN_LEFT) || kb_btn_repeat(KB_BTN_UP)) O.slot_sel = (O.slot_sel + O.slot_n - 1) % O.slot_n;
        if (kb_btn_repeat(KB_BTN_RIGHT) || kb_btn_repeat(KB_BTN_DOWN)) O.slot_sel = (O.slot_sel + 1) % O.slot_n;
        int far = (kb_btn_repeat(KB_BTN_R) ? 10 : 0) - (kb_btn_repeat(KB_BTN_L) ? 10 : 0);   /* a card with many */
        if (far) O.slot_sel = O.slot_sel + far < 0 ? 0 : O.slot_sel + far >= O.slot_n ? O.slot_n - 1 : O.slot_sel + far;
        if (before != O.slot_sel) { ui_play(UI_SND_MOVE); slot_publish(OS_CART_VALID); }
    }
    if (kb_btnp(KB_BTN_A)) {
        if (st == OS_CART_VALID && O.slot_n > 0 && !O.cart_override) { ui_play(UI_SND_SELECT); ask_launch_cartridge(&O.slot[O.slot_sel], -1); }
        else if ((st == OS_CART_EJECTED || st == OS_CART_INVALID || st == OS_CART_READ_ERROR) && !O.cart_override && O.card_root[0]) {
            ui_play(UI_SND_SELECT);
            O.slot_timer = 24;
            slot_publish(OS_CART_SCANNING);
        } else ui_play(UI_SND_ERROR);
    }
    if (kb_btnp(KB_BTN_SELECT) && !O.cart_override && st != OS_CART_NONE && st != OS_CART_EJECTED) { ui_play(UI_SND_BACK); eject_card(); }
    if (kb_btnp(KB_BTN_B)) { ui_play(UI_SND_BACK); go(OS_SCENE_MAIN); }
}

static void cart_draw(void) {
    ui_background(O.frame);
    os_cart_state s = O.cart.state;
    bool mine = !O.cart_override;
    bool damaged = mine && s == OS_CART_INVALID && O.slot_broken > 0;
    bool refused = mine && s == OS_CART_VALID && O.slot_n > 0 && O.slot[O.slot_sel].status != KB_CART_OK;
    const char *state = damaged ? (O.slot_broken == 1 ? "Damaged cartridge" : "Damaged cartridges") : refused ? "Can't run here" : os_cart_state_name(s);
    ui_header("SD CARD", state);
    ui_rrect(20, 30, 200, 150, UI_PAPER, UI_INK);
    if (s == OS_CART_INVALID || s == OS_CART_UNSUPPORTED_FS || s == OS_CART_READ_ERROR) {
        kb_text_scaled("?", 120 - kb_text_width_scaled("?", 9) / 2, 44, UI_SOFT, 9);   /* the big question mark */
    } else if (s == OS_CART_VALID && O.cart.icon) {
        ui_icon(O.cart.icon, 88, 40, 4);
    } else {
        int bob = s == OS_CART_NONE ? (int)lroundf(kb_sinf((float)O.frame * 0.06f) * 4.0f) : 0;
        icon_card(120, 102 + bob, true);
        if (s == OS_CART_SCANNING) {
            int k = (O.frame / 8) % 4;
            for (int i = 0; i < 3; i++) kb_circfill(108 + i * 12, 160, 2, i < k ? UI_INK : UI_LIGHT);
        }
    }
    char b[48];
    if (s == OS_CART_VALID && O.slot_broken > 0 && mine) {
        snprintf(b, sizeof b, "%d damaged, left out", O.slot_broken);
        kb_text_centered(b, 120, 154, UI_FAINT);
    }
    if (s == OS_CART_VALID && O.slot_n > 1 && mine) {
        snprintf(b, sizeof b, "\x82 %d OF %d \x83", O.slot_sel + 1, O.slot_n);
        kb_text_centered(b, 120, 166, UI_SOFT);
    }
    const char *title = s == OS_CART_VALID && O.cart.name[0] ? O.cart.name : state;
    int big = kb_text_width(title) <= 116 ? 2 : 1;
    kb_text_scaled(title, 120 - kb_text_width_scaled(title, big) / 2, big == 2 ? 186 : 190, UI_INK, big);
    const char *detail = O.cart.detail[0] ? O.cart.detail : s == OS_CART_NONE ? "Insert a Kirabako SD card" : "";
    /* one line, or two that break at a space */
    char d1[40];
    size_t cut = strlen(detail);
    if (cut > 38) { cut = 38; while (cut > 20 && detail[cut] != ' ') cut--; if (detail[cut] != ' ') cut = 38; }
    snprintf(d1, sizeof d1, "%.*s", (int)cut, detail);
    kb_text_centered(d1, 120, 206, UI_SOFT);
    if (detail[cut]) { snprintf(d1, sizeof d1, "%.38s", detail + cut + (detail[cut] == ' ')); kb_text_centered(d1, 120, 216, UI_SOFT); }
    ui_hints(refused ? "SELECT EJECT  B BACK" : s == OS_CART_VALID ? (mine && O.slot_n > 10 ? "A PLAY  L/R 10 ON  SEL EJECT  B BACK" : "A PLAY  SELECT EJECT  B BACK")
             : s == OS_CART_EJECTED ? "A USE AGAIN  B BACK" : s == OS_CART_NONE ? "B BACK"
             : s == OS_CART_INVALID || s == OS_CART_READ_ERROR ? "A TRY AGAIN  SELECT EJECT  B BACK" : "SELECT EJECT  B BACK");
}

/* ------------------------------------------------------- installed cartridges */
static int installed_find(const char *id) {
    for (int i = 0; i < O.ninst; i++) if (!strcmp(O.inst[i].info.id, id)) return i;
    return -1;
}

static os_sw_type sw_type_of(const char *t) {
    return !strcmp(t, "app") ? OS_SW_APP : !strcmp(t, "demo") ? OS_SW_DEMO : OS_SW_GAME;
}

/* as much of s as fits, never half a character */
static void utf8_copy(char *out, size_t cap, const char *s) {
    size_t n = strlen(s);
    if (n >= cap) { n = cap - 1; while (n && ((unsigned char)s[n] & 0xC0) == 0x80) n--; }
    memcpy(out, s, n);
    out[n] = '\0';
}

/* Rescan the games folders and bring the library up to date. Returns true if the library changed. */
static bool refresh_installed(void) {
    O.ninst = 0;
    const char *p = O.games_dirs;
    while (*p && O.ninst < OS_INSTALLED_MAX) {
        const char *e = strchr(p, OS_LIST_SEP);
        size_t n = e ? (size_t)(e - p) : strlen(p);
        char dir[PATH_MAX];
        if (n > 0 && n < sizeof dir) {
            memcpy(dir, p, n);
            dir[n] = '\0';
            int broken = 0;
            int got = os_scan_cartridges(dir, O.inst + O.ninst, OS_INSTALLED_MAX - O.ninst, &broken);
            /* the same id twice: the first folder wins; in one folder, the newer version (an update copied next to
             * the old file) */
            for (int i = O.ninst; i < O.ninst + got; ) {
                int dup = 0;
                while (dup < i && strcmp(O.inst[dup].info.id, O.inst[i].info.id)) dup++;
                if (dup == i) { i++; continue; }
                bool newer = dup >= O.ninst && os_version_cmp(O.inst[i].info.version, O.inst[dup].info.version) > 0;
                kb_log(KB_LOG_WARN, "duplicate cartridge id %s ignored (%s)", O.inst[i].info.id, O.inst[newer ? dup : i].path);
                if (newer) O.inst[dup] = O.inst[i];
                memmove(&O.inst[i], &O.inst[i + 1], (size_t)(O.ninst + got - i - 1) * sizeof *O.inst);
                got--;
            }
            O.ninst += got;
            if (broken) kb_log(KB_LOG_WARN, "%s: %d damaged cartridge(s) skipped", dir, broken);
        }
        if (!e) break;
        p = e + 1;
    }
    os_found_moved(O.inst, O.ninst);
    bool changed = false;
    /* installed software that is gone */
    for (int k = O.lib.nitems - 1; k >= 0; k--)
        if (O.lib.items[k].builtin < 0 && installed_find(O.lib.items[k].id) < 0) { os_lib_item_remove(&O.lib, k); changed = true; }
    for (int i = 0; i < O.ninst; i++) {
        const os_found_cart *fc = &O.inst[i];
        int k = os_lib_item_find(&O.lib, fc->info.id);
        os_item it;
        memset(&it, 0, sizeof it);
        snprintf(it.id, sizeof it.id, "%s", fc->info.id);
        os_name_sanitize(fc->info.name, it.name, sizeof it.name);
        os_name_sanitize(fc->info.developer, it.developer, sizeof it.developer);
        snprintf(it.version, sizeof it.version, "%.11s", fc->info.version);
        utf8_copy(it.description, sizeof it.description, fc->info.description);
        it.type = sw_type_of(fc->info.type);
        it.builtin = -1;
        if (k < 0) {
            static const char *const folder_for[OS_SW_TYPE_COUNT] = { "Games", "Applications", "Demos", "Utilities" };
            k = os_lib_add_item(&O.lib, &it, folder_for[it.type]);
            if (k >= 0) changed = true;
        } else if (O.lib.items[k].builtin < 0) os_lib_item_refresh(&O.lib, k, &it);   /* perhaps another version by now */
        if (k >= 0 && O.lib.items[k].builtin < 0) O.lib.items[k].icon = fc->has_icon ? fc->icon : NULL;   /* re-point: entries may have moved */
    }
    return changed;
}

/* ------------------------------------------------------- launching cartridges */
static void ask_launch_cartridge(const os_found_cart *fc, int item) {
    if (fc->status != KB_CART_OK) {
        char m[160];
        snprintf(m, sizeof m, "This console can't run it: %s", fc->reason);
        ui_play(UI_SND_ERROR);
        message(m);
        return;
    }
    if (fc->info.runtime == KB_CART_RT_NATIVE && !native_allowed()) {
        ui_play(UI_SND_ERROR);
        message("Native (C) software is turned off (developer mode, Cartridges).");
        return;
    }
    snprintf(O.pending_path, sizeof O.pending_path, "%s", fc->path);
    O.pending_item = item;
    char t[96], nm[OS_NAME_MAX];
    os_name_sanitize(fc->info.name, nm, sizeof nm);
    snprintf(t, sizeof t, "Play %s?", nm);   /* C and Lua cartridges alike */
    ui_confirm_open(&O.conf, t);
    O.conf.sel = 1;
    O.modal = M_CONFIRM;
    O.act = A_LAUNCH_CART;
}

static void start_cartridge(const char *path, int item) {
    char err[200] = "";
    kb_cart_result r;
    kb_cart *c = kb_cart_open(path, &r, err, sizeof err);
    if (!c) {
        ui_play(UI_SND_ERROR);
        kb_log(KB_LOG_ERROR, "%s could not be opened: %s", path, err);
        char m[160];
        if (r == KB_CART_NOT_FOUND) snprintf(m, sizeof m, "The cartridge is gone. Put it back and try again.");
        else snprintf(m, sizeof m, "Can't open it: %.120s", err);
        message(m);
        return;
    }
    char saves[600] = "", tmp[600] = "";
    data_path("saves", saves, sizeof saves);
    data_path("tmp", tmp, sizeof tmp);
    if (tmp[0]) mkdir(tmp, 0700);
    kb_session_opts o = kb_session_opts_default();
    o.save_dir = saves[0] ? saves : NULL;
    o.temp_dir = tmp[0] ? tmp : NULL;
    o.allow_native = native_allowed();
    o.seed = (uint64_t)time(NULL) * 2654435761u ^ (uint64_t)O.frame;
    if (item >= 0) { os_lib_mark_played(&O.lib, item); remember(); save_library(); }
    engine_clean();
    kb_palette_set(kb_theme_get(KB_THEME_DEFAULT));
    char id[OS_ID_MAX];
    snprintf(id, sizeof id, "%s", kb_cart_info(c)->id);
    if (kb_cart_info(c)->runtime == KB_CART_RT_NATIVE) {
        char nm[OS_NAME_MAX];
        os_name_sanitize(kb_cart_info(c)->name, nm, sizeof nm);
        native_running(nm);
        kb_log(KB_LOG_INFO, "starting native cartridge %s", id);   /* the RG CubeXX launchers look for this line */
    }
    O.session = kb_session_start(c, &o, err, sizeof err);   /* takes the cartridge */
    if (!O.session) {
        native_running(NULL);
        engine_clean();
        kb_palette_set(kb_os_palette());
        ui_play(UI_SND_ERROR);
        kb_log(KB_LOG_ERROR, "%s could not start: %s", id, err);
        char m[160];
        snprintf(m, sizeof m, "Can't start it: %.130s", err);
        message(m);
        return;
    }
    snprintf(O.app_id, sizeof O.app_id, "%s", id);
    if (path != O.running_path) snprintf(O.running_path, sizeof O.running_path, "%s", path);
    O.app_return = O.scene;
    O.home_hold = 0;
    O.banner = 150;
    perf_start();
    go(OS_SCENE_APP);
}

void os_set_cart_info(const os_cart_info *ci) {
    if (!ci) { memset(&O.cart, 0, sizeof O.cart); O.cart_override = false; O.slot_poll = 0; return; }
    O.cart_override = true;
    O.cart = *ci;
    O.cart.name[OS_NAME_MAX - 1] = '\0';
    O.cart.detail[sizeof O.cart.detail - 1] = '\0';
}

/* ------------------------------------------------------------- settings */
/* Settings rows. "Device" (battery, brightness, sleep, power) appears only on a handheld. */
enum { SR_CONTROLLER, SR_SOUND, SR_THEME, SR_DISPLAY, SR_DEVICE, SR_ABOUT };
static const char *const SETTINGS_NAMES[] = { "Controller", "Sound", "Theme", "Display", "Device", "About" };
static int settings_rows(int *rows) {
    int n = 0;
    rows[n++] = SR_CONTROLLER; rows[n++] = SR_SOUND; rows[n++] = SR_THEME; rows[n++] = SR_DISPLAY;
    if (O.dev_info.present) rows[n++] = SR_DEVICE;
    rows[n++] = SR_ABOUT;
    return n;
}

static void theme_open(void);

static void settings_update(void) {
    int first = 0, rows[6], n = settings_rows(rows);
    list_nav(&O.settings_sel, &first, n, n);
    if (kb_btnp(KB_BTN_A)) {
        ui_play(UI_SND_SELECT);
        switch (rows[O.settings_sel]) {
        case SR_CONTROLLER: O.nev = 0; O.tester_hold = 0; O.wait_release = true; go(OS_SCENE_TESTER); break;
        case SR_SOUND: O.sound_sel = 0; go(OS_SCENE_SOUND); break;
        case SR_THEME: theme_open(); break;
        case SR_DISPLAY: O.display_sel = 0; go(OS_SCENE_DISPLAY); break;
        case SR_DEVICE: O.device_sel = 0; kb_device_query(&O.dev_info); go(OS_SCENE_DEVICE); break;
        default: go(OS_SCENE_ABOUT);
        }
    }
    if (kb_btnp(KB_BTN_B)) { ui_play(UI_SND_BACK); go(OS_SCENE_MAIN); }
}

static void settings_draw(void) {
    ui_background(O.frame);
    ui_header("SETTINGS", NULL);
    int rows[6], n = settings_rows(rows);
    const kb_layout *L = kb_display_layout();
    int step = n > 5 ? 34 : 41, box = step - 4;
    for (int i = 0; i < n; i++) {
        char sub[48];
        switch (rows[i]) {
        case SR_CONTROLLER: snprintf(sub, sizeof sub, "Test every button"); break;
        case SR_SOUND: snprintf(sub, sizeof sub, "Volume %d%s", O.set.master * 10, O.set.mute ? "  (muted)" : ""); break;
        case SR_THEME: snprintf(sub, sizeof sub, "%s (%s)", kb_os_palette()->name, O.set.own ? "yours" : kb_theme_family(O.set.theme)); break;
        case SR_DISPLAY: snprintf(sub, sizeof sub, "%dx%d screen, %s", L->out_w, L->out_h, O.set.scale == KB_SCALE_FIT ? "fill" : "pixel-perfect"); break;
        case SR_DEVICE:
            if (O.dev_info.has_battery) snprintf(sub, sizeof sub, "Battery %d%%, %s", O.dev_info.battery_pct, O.dev_info.charging ? "charging" : "sleep, power");
            else snprintf(sub, sizeof sub, "Brightness, sleep, power");
            break;
        default: snprintf(sub, sizeof sub, "Kirabako OS %s", KB_VERSION_STRING); break;
        }
        int y = 22 + i * step;
        bool sel = O.settings_sel == i;
        if (sel) ui_rrect(13, y + 3, 216, box, UI_INK, UI_INK);
        ui_rrect(sel ? 10 : 12, sel ? y : y + 1, 216, box, sel ? UI_MID : UI_LIGHT, UI_INK);
        kb_text_scaled(SETTINGS_NAMES[rows[i]], 22, y + 4, sel ? UI_ON_MID : UI_ON_LIGHT, 2);
        kb_text(sub, 22, y + (step > 40 ? 24 : 21), sel ? UI_ON_MID : UI_SOFT_ON_LIGHT);
    }
    ui_hints("A OPEN   B BACK");
}

static void tester_update(void) {
    kb_input_event e;
    while (kb_input_next_event(&e)) {
        memmove(O.ev[1], O.ev[0], sizeof O.ev[0] * 5);
        snprintf(O.ev[0], sizeof O.ev[0], "%-6s %s", kb_button_name((kb_button)e.button), e.down ? "PRESS" : "release");
        if (O.nev < 6) O.nev++;
    }
    bool combo = kb_btn(KB_BTN_START) && kb_btn(KB_BTN_SELECT);
    O.tester_hold = combo ? O.tester_hold + 1 : 0;
    if (O.tester_hold >= OS_HOME_HOLD_FRAMES) { ui_play(UI_SND_BACK); O.wait_release = true; go(OS_SCENE_SETTINGS); }
}

static void tester_draw(void) {
    ui_background(O.frame);
    kb_buttons b = kb_input_state();
    int held = 0;
    for (int i = 0; i < KB_BTN_COUNT; i++) held += (b >> i) & 1;
    char r[24];
    snprintf(r, sizeof r, "HELD %d", held);
    ui_header("CONTROLLER TESTER", r);
    ui_controller(20, 26, b);
    ui_rrect(20, 132, 200, 66, UI_PAPER, UI_INK);
    if (!O.nev) kb_text_centered("Press any button", 120, 160, UI_SOFT);
    for (int i = 0; i < O.nev; i++) kb_text(O.ev[i], 28, 137 + i * 10, i == 0 ? UI_INK : UI_FAINT);
    kb_text("HOLD START+SELECT TO EXIT", 20, 204, UI_SOFT);
    kb_rect(20, 214, 200, 7, UI_INK);
    kb_rectfill(21, 215, 198 * O.tester_hold / OS_HOME_HOLD_FRAMES, 5, UI_MID);
}

static void sound_update(void) {
    int first = 0;
    list_nav(&O.sound_sel, &first, 5, 5);
    int *v = O.sound_sel == 0 ? &O.set.master : O.sound_sel == 1 ? &O.set.music : O.sound_sel == 2 ? &O.set.sfx : NULL;
    int d = (kb_btn_repeat(KB_BTN_RIGHT) ? 1 : 0) - (kb_btn_repeat(KB_BTN_LEFT) ? 1 : 0);
    if (v && d) {
        int nv = *v + d;
        if (nv >= 0 && nv <= OS_VOL_STEPS) { *v = nv; os_settings_apply(&O.set); ui_play(UI_SND_TOGGLE); }
    }
    if (O.sound_sel == 3 && (kb_btnp(KB_BTN_A) || d)) { O.set.mute = !O.set.mute; os_settings_apply(&O.set); ui_play(UI_SND_TOGGLE); }
    if (O.sound_sel == 4 && kb_btnp(KB_BTN_A)) {
        for (int i = 0; i < 4; i++) ui_play((ui_sound)(UI_SND_JINGLE0 + i));
        ui_play(UI_SND_SELECT);
    }
    if (kb_btnp(KB_BTN_B)) { ui_play(UI_SND_BACK); save_settings(); go(OS_SCENE_SETTINGS); }
}

static void sound_draw(void) {
    ui_background(O.frame);
    ui_header("SOUND", O.set.mute ? "MUTED" : NULL);
    static const char *const rows[5] = { "Master", "Music", "Effects", "Mute", "Audio test" };
    int vals[3] = { O.set.master, O.set.music, O.set.sfx };
    for (int i = 0; i < 5; i++) {
        int y = 28 + i * 30;
        bool sel = O.sound_sel == i;
        ui_rrect(12, y, 216, 26, sel ? UI_MID : UI_PAPER, UI_INK);
        kb_color tc = sel ? UI_ON_MID : UI_INK;
        kb_text(rows[i], 22, y + 10, tc);
        if (i < 3) {
            ui_slider(96, y + 8, 100, vals[i], OS_VOL_STEPS, sel);
            char b[8];
            snprintf(b, sizeof b, "%d", vals[i] * 10);
            kb_text(b, 218 - kb_text_width(b), y + 10, tc);
        } else if (i == 3) kb_text(O.set.mute ? "ON" : "OFF", 196, y + 10, tc);
        else kb_text("A: PLAY", 178, y + 10, tc);
    }
    /* level meter */
    int peak = kb_audio_peak();
    kb_text("LEVEL", 14, 184, UI_SOFT);
    kb_rect(50, 183, 176, 9, UI_INK);
    kb_rectfill(51, 184, 174 * peak / 32767, 7, UI_MID);
    ui_hints("\x82\x83 ADJUST  A TOGGLE  B SAVE");
}

#define THEME_VIS 15
/* the list: palettes of one's own first (if there are any), then the built-in themes */
static int theme_count(void) { return O.nown + kb_theme_count(); }
static const kb_palette *theme_at(int i) { return i < O.nown ? &O.own[i].p : kb_theme_get(i - O.nown); }
static bool theme_chosen(int i) {
    if (i >= O.nown) return !O.set.own && i - O.nown == O.set.theme;
    return O.set.own && !strcmp(O.own[i].p.name, O.set.own_theme.name) && !memcmp(O.own[i].p.colors, O.set.own_theme.colors, sizeof O.own[i].p.colors);
}

static void theme_list(void) {
    O.nown = os_own_palettes(O.own, OS_OWN_MAX);
    bool there = !O.set.own;
    for (int i = 0; i < O.nown; i++) there = there || theme_chosen(i);
    if (!there) {   /* the palette in use was deleted or changed since: it stays in the list until another is chosen */
        memset(&O.own[O.nown], 0, sizeof O.own[O.nown]);
        O.own[O.nown].p = O.set.own_theme;
        O.own[O.nown++].line = -1;
    }
}

static void theme_open(void) {
    theme_list();
    O.theme_sel = O.nown + O.set.theme;
    for (int i = 0; i < theme_count(); i++) if (theme_chosen(i)) { O.theme_sel = i; break; }
    O.theme_first = O.theme_sel > 8 ? O.theme_sel - 8 : 0;
    go(OS_SCENE_THEME);
}

/* C on a palette of one's own */
static bool theme_rename(const char *name) {
    if (O.scene != OS_SCENE_THEME || O.theme_sel >= O.nown) return false;
    bool chosen = theme_chosen(O.theme_sel);
    os_own_palette e = O.own[O.theme_sel];
    if (!os_own_rename(&e, name)) return false;
    if (chosen) {
        O.set.own_theme = e.p;
        kb_os_palette_set_custom(&O.set.own_theme);
        save_settings();
    }
    theme_list();
    for (int i = 0; i < O.nown; i++) if (O.own[i].line == e.line && !strcmp(O.own[i].path, e.path)) O.theme_sel = i;
    if (O.theme_sel < O.theme_first) O.theme_first = O.theme_sel;
    if (O.theme_sel >= O.theme_first + THEME_VIS) O.theme_first = O.theme_sel - THEME_VIS + 1;
    return true;
}

void os_use_palette(const kb_palette *p) {
    int t = kb_theme_find(p->name);
    O.set.own = t < 0 || memcmp(kb_theme_get(t)->colors, p->colors, sizeof p->colors) != 0;
    if (O.set.own) { O.set.own_theme = *p; os_theme_order(&O.set.own_theme); }
    else O.set.theme = t;
    os_settings_apply(&O.set);
    save_settings();
}

static void theme_update(void) {
    list_nav(&O.theme_sel, &O.theme_first, theme_count(), THEME_VIS);
    if (kb_btnp(KB_BTN_A)) {
        const kb_palette *p = theme_at(O.theme_sel);
        if (O.theme_sel < O.nown) {
            O.set.own = true;
            O.set.own_theme = *p;
        } else {
            O.set.own = false;
            O.set.theme = O.theme_sel - O.nown;
        }
        os_settings_apply(&O.set);
        save_settings();
        ui_play(UI_SND_SELECT);
        go(OS_SCENE_SETTINGS);
    }
    if (kb_btnp(KB_BTN_C) && O.theme_sel < O.nown) {
        ui_play(UI_SND_SELECT);
        ui_kb_open(&O.kb, "RENAME THEME", theme_at(O.theme_sel)->name);
        O.modal = M_KB;
        O.act = A_RENAME_THEME;
        return;
    }
    if (kb_btnp(KB_BTN_B)) { ui_play(UI_SND_BACK); go(OS_SCENE_SETTINGS); }   /* palette reverts: preview only */
}

static void theme_draw(void) {
    ui_background(O.frame);
    char r[16];
    snprintf(r, sizeof r, "%d/%d", O.theme_sel + 1, theme_count());
    ui_header("THEME", r);
    ui_rrect(4, 21, 118, 205, UI_PAPER, UI_INK);
    for (int i = 0; i < THEME_VIS && O.theme_first + i < theme_count(); i++) {
        int t = O.theme_first + i, y = 24 + i * 13;
        bool sel = t == O.theme_sel;
        char name[16];
        snprintf(name, sizeof name, "%.14s", theme_at(t)->name);
        if (sel) ui_rrect(7, y, 110, 12, UI_MID, UI_INK);
        kb_text(theme_chosen(t) ? "\x7f" : " ", 10, y + 3, sel ? UI_ON_MID : UI_SOFT);
        kb_text(name, 19, y + 3, sel ? UI_ON_MID : UI_INK);
        if ((t == 0 && O.nown) || t == O.nown || t == O.nown + KB_THEME_FRUIT_COUNT) kb_text(t < O.nown ? "Y" : t == O.nown ? "F" : "M", 108, y + 3, sel ? UI_ON_MID : UI_FAINT);
    }
    ui_scrollbar(118, 24, THEME_VIS * 13, O.theme_first, THEME_VIS, theme_count());
    /* preview card: the whole screen IS the preview (the OS palette follows the cursor) */
    const kb_palette *p = theme_at(O.theme_sel);
    ui_rrect(126, 21, 110, 205, UI_PAPER, UI_INK);
    { char name[24]; snprintf(name, sizeof name, "%.16s", p->name); kb_text(name, 132, 27, UI_INK); }
    kb_text(O.theme_sel < O.nown ? "Yours" : kb_theme_family(O.theme_sel - O.nown), 132, 37, UI_FAINT);
    for (int i = 0; i < KB_PALETTE_SIZE; i++) {
        int y = 50 + i * 26;
        kb_rectfill(132, y, 30, 22, (kb_color)i);
        kb_rect(132, y, 30, 22, UI_INK);
        char b[12];
        snprintf(b, sizeof b, "%06X", (unsigned)kb_rgb_pack(p->colors[i]));
        kb_text(b, 168, y + 8, UI_INK);
    }
    kb_text("A APPLY", 132, 186, UI_INK);
    kb_text("B CANCEL", 132, 198, UI_SOFT);
    if (O.theme_sel < O.nown) kb_text("C RENAME", 132, 210, UI_SOFT);
    ui_hints("\x80\x81 BROWSE  \x82\x83 PAGE");
}

/* Display: the picture is always square and centred; other display shapes get black borders. */
static void display_update(void) {
    int first = 0;
    list_nav(&O.display_sel, &first, 4, 4);
    int d = (kb_btn_repeat(KB_BTN_RIGHT) || kb_btnp(KB_BTN_A) ? 1 : 0) - (kb_btn_repeat(KB_BTN_LEFT) ? 1 : 0);
    if (d) {
        if (O.display_sel == 0) O.set.scale = (kb_scale_mode)((O.set.scale + KB_SCALE_MODE_COUNT + d) % KB_SCALE_MODE_COUNT);
        else if (O.display_sel == 2) O.set.clock24 = !O.set.clock24;
        else if (O.display_sel == 3) O.set.show_fps = !O.set.show_fps;
        else O.set.rotation = (kb_orientation)((O.set.rotation + 4 + d) % 4);
        os_settings_apply(&O.set);
        ui_play(UI_SND_TOGGLE);
    }
    if (kb_btnp(KB_BTN_B)) { ui_play(UI_SND_BACK); save_settings(); go(OS_SCENE_SETTINGS); }
}

static void display_draw(void) {
    ui_background(O.frame);
    ui_header("DISPLAY", NULL);
    static const char *const rows[4] = { "Scaling", "Rotation", "Clock", "Frame rate" };
    char v[4][24];
    snprintf(v[0], sizeof v[0], "%s", O.set.scale == KB_SCALE_FIT ? "\x82 Fill screen \x83" : "\x82 Pixel-perfect \x83");
    snprintf(v[1], sizeof v[1], "\x82 %d degrees \x83", 90 * (int)O.set.rotation);
    snprintf(v[2], sizeof v[2], "\x82 %s \x83", O.set.clock24 ? "24 hours" : "12 hours");
    snprintf(v[3], sizeof v[3], "\x82 %s \x83", O.set.show_fps ? "shown in games" : "hidden");
    for (int i = 0; i < 4; i++) {
        int y = 22 + i * 23;
        bool sel = O.display_sel == i;
        ui_rrect(12, y, 216, 20, sel ? UI_MID : UI_PAPER, UI_INK);
        kb_text(rows[i], 22, y + 7, sel ? UI_ON_MID : UI_INK);
        kb_text(v[i], 218 - kb_text_width(v[i]), y + 7, sel ? UI_ON_MID : UI_INK);
    }
    /* what the console sees of the physical display, with a to-scale diagram */
    const kb_layout *L = kb_display_layout();
    ui_rrect(12, 113, 216, 111, UI_PAPER, UI_INK);
    char b[64];
    int y = 118;
#define LINE(...) do { snprintf(b, sizeof b, __VA_ARGS__); kb_text(b, 20, y, UI_INK); y += 10; } while (0)
    LINE("Screen   %d x %d", L->out_w, L->out_h);
    if (L->integer_scale) LINE("Picture  %d x %d  (%dx)", L->size, L->size, L->integer_scale);
    else LINE("Picture  %d x %d  (%.2fx)", L->size, L->size, (double)L->scale);
    int bx = L->out_w - L->size, by = L->out_h - L->size;
    if (bx > 1 && by > 1) LINE("Borders  all sides");
    else if (bx > 1) LINE("Borders  %d px left/right", bx / 2);
    else if (by > 1) LINE("Borders  %d px top/bottom", by / 2);
    else LINE("Borders  none");
#undef LINE
    if (L->downscaled) kb_text("Screen is smaller than 240: detail lost", 20, y, UI_SOFT);
    /* diagram: the screen shape with the square picture inside, scaled into a 120×68 box */
    int bw = 120, bh = 68;
    float s = (float)bw / (float)L->out_w < (float)bh / (float)L->out_h ? (float)bw / (float)L->out_w : (float)bh / (float)L->out_h;
    int dw = (int)(L->out_w * s), dh = (int)(L->out_h * s), dx = 120 - dw / 2, dy = 151;
    if (dw < 2) dw = 2;
    if (dh < 2) dh = 2;
    kb_rectfill(dx, dy, dw, dh, UI_INK);
    int ps = (int)(L->size * s), px = dx + (int)(L->x * s), py = dy + (int)(L->y * s);
    if (ps < 2) ps = 2;
    kb_rectfill(px, py, ps, ps, UI_MID);
    kb_rect(px, py, ps, ps, UI_LIGHT);
    kb_text_centered("\x7f", px + ps / 2 + 1, py + ps / 2 - 3, UI_PAPER);
    ui_hints("\x80\x81 CHOOSE  \x82\x83 CHANGE  B SAVE");
}

/* Device: brightness, sleep, restart, power off, and handing over to the base system's own menu. */
enum { DV_BRIGHT, DV_CLOCK, DV_SLEEP, DV_REBOOT, DV_POWEROFF, DV_FRONTEND };
static int device_rows(int *rows) {
    int n = 0;
    if (O.dev_info.has_brightness) rows[n++] = DV_BRIGHT;
    if (kb_clock_can_set()) rows[n++] = DV_CLOCK;
    if (O.dev_info.can_sleep) rows[n++] = DV_SLEEP;
    if (O.dev_info.can_reboot) rows[n++] = DV_REBOOT;
    if (O.dev_info.can_poweroff) rows[n++] = DV_POWEROFF;
    if (O.dev_info.can_switch_frontend) rows[n++] = DV_FRONTEND;
    return n;
}

static void device_update(void) {
    int rows[6], n = device_rows(rows), first = 0;
    if (n == 0) { if (kb_btnp(KB_BTN_B) || kb_btnp(KB_BTN_A)) { ui_play(UI_SND_BACK); go(OS_SCENE_SETTINGS); } return; }
    if (O.device_sel >= n) O.device_sel = n - 1;
    list_nav(&O.device_sel, &first, n, n);
    int row = rows[O.device_sel];
    if (row == DV_BRIGHT) {
        int d = (kb_btn_repeat(KB_BTN_RIGHT) ? 10 : 0) - (kb_btn_repeat(KB_BTN_LEFT) ? 10 : 0);
        if (d) {
            int v = O.dev_info.brightness_pct + d;
            v = v < 10 ? 10 : v > 100 ? 100 : v;
            if (v != O.dev_info.brightness_pct) { set_brightness(v); ui_play(UI_SND_TOGGLE); }
        }
    } else if (kb_btnp(KB_BTN_A)) {
        ui_play(UI_SND_SELECT);
        if (row == DV_CLOCK) {
            if (!kb_clock_get(&O.clock_edit)) O.clock_edit = (kb_clock){ 2026, 1, 1, 12, 0 };
            O.clock_sel = 0;
            go(OS_SCENE_CLOCK);
        } else if (row == DV_SLEEP) {
            save_library(); save_settings();
            kb_audio_stop_all();
            if (!kb_device_sleep()) message("The device could not go to sleep.");
            O.wait_release = true;   /* the wake-up press must not act on the menu */
        } else if (row == DV_REBOOT) { ui_confirm_open(&O.conf, "Restart the console now?"); O.modal = M_CONFIRM; O.act = A_REBOOT; }
        else if (row == DV_POWEROFF) { ui_confirm_open(&O.conf, "Turn the console off now?"); O.modal = M_CONFIRM; O.act = A_POWEROFF; }
        else if (row == DV_FRONTEND) {
            char t[96];
            snprintf(t, sizeof t, "Open %s now? Kirabako comes back when the console restarts.", O.dev_info.frontend_name);
            ui_confirm_open(&O.conf, t);
            O.modal = M_CONFIRM; O.act = A_FRONTEND;
        }
    }
    if (kb_btnp(KB_BTN_B)) { ui_play(UI_SND_BACK); save_settings(); go(OS_SCENE_SETTINGS); }
}

static void device_confirmed(action a) {
    save_library(); save_settings();
    bool ok = true;
    if (a == A_POWEROFF) ok = kb_device_poweroff();
    else if (a == A_REBOOT) ok = kb_device_reboot();
    else if (a == A_FRONTEND) { ok = kb_device_request_frontend(); if (ok) kb_quit(); }
    if (!ok) { ui_play(UI_SND_ERROR); message("That did not work on this device."); }
}

static void device_draw(void) {
    ui_background(O.frame);
    char r[24] = "";
    if (O.dev_info.has_battery) snprintf(r, sizeof r, "%s%d%%", O.dev_info.charging ? "+" : "", O.dev_info.battery_pct);
    ui_header("DEVICE", r[0] ? r : NULL);
    int rows[6], n = device_rows(rows);
    for (int i = 0; i < n; i++) {
        int y = 24 + i * 26;
        bool sel = O.device_sel == i;
        ui_rrect(12, y, 216, 23, sel ? UI_MID : UI_PAPER, UI_INK);
        kb_color ink = sel ? UI_ON_MID : UI_INK;
        char v[40];
        switch (rows[i]) {
        case DV_BRIGHT:
            kb_text("Brightness", 22, y + 8, ink);
            ui_slider(110, y + 7, 90, O.dev_info.brightness_pct, 100, sel);
            snprintf(v, sizeof v, "%d", O.dev_info.brightness_pct);
            kb_text(v, 218 - kb_text_width(v), y + 8, ink);
            break;
        case DV_CLOCK: {
            kb_clock c;
            bool known = kb_clock_get(&c);
            kb_text("Date and time", 22, y + 8, ink);
            kb_clock_text(known ? &c : NULL, O.set.clock24, v, sizeof v);
            kb_text(v, 218 - kb_text_width(v), y + 8, ink);
            break;
        }
        case DV_SLEEP: kb_text("Sleep", 22, y + 8, ink); kb_text("power button too", 218 - kb_text_width("power button too"), y + 8, ink); break;
        case DV_REBOOT: kb_text("Restart", 22, y + 8, ink); break;
        case DV_POWEROFF: kb_text("Power off", 22, y + 8, ink); kb_text("or hold power 2 s", 218 - kb_text_width("or hold power 2 s"), y + 8, ink); break;
        default:
            snprintf(v, sizeof v, "Open %s", O.dev_info.frontend_name);
            kb_text(v, 22, y + 8, ink);
            kb_text("emulators", 218 - kb_text_width("emulators"), y + 8, ink);
            break;
        }
    }
    int y0 = 24 + n * 26 + 6;
    ui_rrect(12, y0, 216, 222 - y0, UI_PAPER, UI_INK);
    char b[80];
    int y = y0 + 7;
#define LINE(...) do { snprintf(b, sizeof b, __VA_ARGS__); kb_text(b, 20, y, UI_INK); y += 11; } while (0)
    LINE("%s", O.dev_info.model);
    if (O.dev_info.has_battery)
        LINE("Battery  %d%%  %s", O.dev_info.battery_pct, O.dev_info.charging ? "charging" : O.dev_info.battery_full ? "full" : "on battery");
    else LINE("Battery  not reported");
    const char *sys = getenv("KIRABAKO_SYSTEM_VERSION");
    if (O.dev_info.own_system) LINE("System   %.28s", sys && *sys ? sys : KB_VERSION_STRING);
    else if (!O.dev_info.wifi_present) LINE("Wi-Fi    no adapter");
    else if (O.dev_info.wifi_up) LINE("Wi-Fi    connected %s", O.dev_info.wifi_ip);
    else LINE("Wi-Fi    not connected");
    const kb_layout *L = kb_display_layout();
    LINE("Screen   %dx%d, picture %dx", L->out_w, L->out_h, L->integer_scale ? L->integer_scale : 1);
#undef LINE
    ui_hints(n && rows[O.device_sel] == DV_BRIGHT ? "\x82\x83 ADJUST   B BACK" : "A SELECT   B BACK");
}

/* Date and time: for a console without a network to ask. */
static void clock_update(void) {
    int first = 0;
    kb_clock *c = &O.clock_edit;
    list_nav(&O.clock_sel, &first, 5, 5);
    int d = (kb_btn_repeat(KB_BTN_RIGHT) ? 1 : 0) - (kb_btn_repeat(KB_BTN_LEFT) ? 1 : 0);
    if (d) {
        switch (O.clock_sel) {
        case 0: c->year += d; c->year = c->year < 2025 ? 2099 : c->year > 2099 ? 2025 : c->year; break;
        case 1: c->month = (c->month - 1 + 12 + d) % 12 + 1; break;
        case 2: { int n = kb_clock_days(c->year, c->month); c->day = (c->day - 1 + n + d) % n + 1; break; }
        case 3: c->hour = (c->hour + 24 + d) % 24; break;
        default: c->minute = (c->minute + 60 + d) % 60; break;
        }
        int n = kb_clock_days(c->year, c->month);
        if (c->day > n) c->day = n;
        ui_play(UI_SND_MOVE);
    }
    if (kb_btnp(KB_BTN_A)) {
        if (kb_clock_set(c)) { ui_play(UI_SND_SELECT); go(OS_SCENE_DEVICE); }
        else { ui_play(UI_SND_ERROR); message("The clock could not be set."); }
    }
    if (kb_btnp(KB_BTN_B)) { ui_play(UI_SND_BACK); go(OS_SCENE_DEVICE); }
}

static void clock_draw(void) {
    static const char *const mon[12] = { "January", "February", "March", "April", "May", "June", "July", "August",
                                         "September", "October", "November", "December" };
    static const char *const day[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
    static const char *const rows[5] = { "Year", "Month", "Day", "Hour", "Minute" };
    const kb_clock *c = &O.clock_edit;
    ui_background(O.frame);
    ui_header("DATE AND TIME", NULL);
    char b[48];
    ui_rrect(12, 24, 216, 48, UI_PAPER, UI_INK);
    kb_clock_text(c, O.set.clock24, b, sizeof b);
    kb_text_scaled(b, 120 - kb_text_width(b), 31, UI_INK, 2);
    snprintf(b, sizeof b, "%s, %s %d, %d", day[kb_clock_weekday(c->year, c->month, c->day)], mon[(c->month + 11) % 12], c->day, c->year);
    kb_text_centered(b, 120, 55, UI_SOFT);
    for (int i = 0; i < 5; i++) {
        int y = 80 + i * 28;
        bool sel = O.clock_sel == i;
        ui_rrect(12, y, 216, 24, sel ? UI_MID : UI_PAPER, UI_INK);
        kb_color ink = sel ? UI_ON_MID : UI_INK;
        char v[24];
        if (i == 0) snprintf(v, sizeof v, "%d", c->year);
        else if (i == 1) snprintf(v, sizeof v, "%s", mon[(c->month + 11) % 12]);
        else if (i == 2) snprintf(v, sizeof v, "%d", c->day);
        else if (i == 4) snprintf(v, sizeof v, "%02d", c->minute);
        else if (O.set.clock24) snprintf(v, sizeof v, "%02d", c->hour);
        else snprintf(v, sizeof v, "%d %s", c->hour % 12 ? c->hour % 12 : 12, c->hour < 12 ? "AM" : "PM");
        snprintf(b, sizeof b, "\x82 %s \x83", v);
        kb_text(rows[i], 22, y + 9, ink);
        kb_text(b, 218 - kb_text_width(b), y + 9, ink);
    }
    ui_hints("\x82\x83 CHANGE   A SAVE   B CANCEL");
}

/* About: B/A go back; holding L+R here for a second and a half opens developer mode (for consoles where holding
 * buttons at power-on is awkward) */
static void about_update(void) {
    if (kb_btn(KB_BTN_L) && kb_btn(KB_BTN_R)) {
        if (++O.about_hold >= OS_DEV_ABOUT_FRAMES) {
            O.about_hold = 0;
            kb_log(KB_LOG_INFO, "developer mode (from Settings > About)");
            ui_play(UI_SND_SELECT);
            O.dev_view = -1; O.dev_sel = 0; O.wait_release = true;
            go(OS_SCENE_DEV);
        }
        return;
    }
    O.about_hold = 0;
    if (kb_btnp(KB_BTN_B) || kb_btnp(KB_BTN_A)) { ui_play(UI_SND_BACK); go(OS_SCENE_SETTINGS); }
}

static void about_draw(void) {
    ui_background(O.frame);
    ui_header("ABOUT", NULL);
    ui_rrect(10, 26, 220, 196, UI_PAPER, UI_INK);
    kb_text_scaled("KIRABAKO OS", 20, 34, UI_INK, 2);
    char b[96];
    int y = 56;
    const kb_stats *st = kb_get_stats();
#define LINE(...) do { snprintf(b, sizeof b, __VA_ARGS__); kb_text(b, 20, y, UI_INK); y += 11; } while (0)
    LINE("Version      %s", KB_VERSION_STRING);
    LINE("Platform     %s-%s", KIRABAKO_PLATFORM, KIRABAKO_ARCH);
    LINE("Console      240x240, 5 colours");
    LINE("Screen       %dx%d", kb_display_layout()->out_w, kb_display_layout()->out_h);
    LINE("Themes       %d", kb_theme_count());
    LINE("Software     %d installed", O.lib.nitems);
    LINE("Folders      %d", O.lib.nfolders);
    {
        static long total_kb = -2;   /* the machine's memory does not change: read it once */
        if (total_kb == -2) total_kb = kb_platform_total_kb();
        char mem[48];
        kb_platform_format_memory(st->rss_kb, total_kb, mem, sizeof mem);
        LINE("Memory       %s", mem);
    }
    LINE("Audio        %s", st->audio_device ? "on" : "no device");
#undef LINE
    y += 4;
    ui_text_wrap(O.data_dir[0] ? O.data_dir : "(settings are not saved in this session)", 20, y, 34, 3, UI_SOFT);
    if (O.about_hold > 0) {   /* L+R held: show progress */
        int w = O.about_hold * 200 / OS_DEV_ABOUT_FRAMES;
        kb_rectfill(20, 190, w, 8, UI_INK);
        kb_text("DEVELOPER MODE...", 20, 202, UI_INK);
    } else ui_text_wrap("Hold L+R here, or START+SELECT while the console starts, for developer mode.", 20, 190, 34, 3, UI_FAINT);
    ui_hints("B BACK");
}

/* ------------------------------------------------------------ developer */
static uint32_t dev_rand(void) { O.rng ^= O.rng << 13; O.rng ^= O.rng >> 17; O.rng ^= O.rng << 5; return O.rng; }

/* BENCHMARK: the heavy built-in titles and every installed Lua cartridge, one per update so the screen can show
 * progress between them; results also go to the log (on the RG CubeXX: /userdata/system/logs/kirabako.log) */
#define BENCH_FRAMES 240
static void bench_queue(void) {
    kb_device_game_speed(true);
    int idx[8];
    int nb = os_bench_builtin_list(idx, 8);
    O.bench_n = O.bench_done = 0;
    O.bench_speed[0] = 0;
    for (int i = 0; i < nb && O.bench_n < 16; i++) { O.bench_q[O.bench_n].kind = 0; O.bench_q[O.bench_n].index = idx[i]; O.bench_n++; }
    for (int i = 0; i < O.ninst && O.bench_n < 16; i++)
        if (O.inst[i].status == KB_CART_OK && O.inst[i].info.runtime == KB_CART_RT_LUA) {
            O.bench_q[O.bench_n].kind = 1;
            if (snprintf(O.bench_q[O.bench_n].path, sizeof O.bench_q[O.bench_n].path, "%s", O.inst[i].path) < (int)sizeof O.bench_q[O.bench_n].path)
                O.bench_n++;
        }
    kb_log(KB_LOG_INFO, "benchmark: %d items, %d frames each (update + draw)", O.bench_n, BENCH_FRAMES);
}
static void bench_step(void) {
    if (O.bench_done >= O.bench_n) return;
    bool muted = kb_audio_muted();
    kb_audio_set_mute(true);
    os_bench_result *r = &O.bench_r[O.bench_done];
    if (O.bench_q[O.bench_done].kind == 0) os_bench_builtin(O.bench_q[O.bench_done].index, BENCH_FRAMES, r);
    else os_bench_cartridge(O.bench_q[O.bench_done].path, BENCH_FRAMES, r);
    engine_clean();
    kb3d_reset();
    kb_palette_set(kb_os_palette());
    kb_audio_set_mute(muted);
    char line[120];
    os_bench_format(r, line, sizeof line);
    kb_log(KB_LOG_INFO, "benchmark: %s", line);
    if (++O.bench_done == O.bench_n) {
        kb_speed m;
        kb_speed_mark(&m);
        snprintf(O.bench_speed, sizeof O.bench_speed, "LOGIC %.2f DRAWING %.2f SCREEN %.2f", m.logic, m.drawing, m.screen);
        kb_log(KB_LOG_INFO, "benchmark, for Kirabako Studio: %s", O.bench_speed);
        kb_device_game_speed(false);
    }
}

static void dev_update(void) {
    if (O.dev_view < 0) {
        int first = 0;
        list_nav(&O.dev_sel, &first, DEV_COUNT, DEV_COUNT);
        if (kb_btnp(KB_BTN_A)) {
            ui_play(UI_SND_SELECT);
            if (O.dev_sel == DEV_EXIT) go(OS_SCENE_MAIN);
            else {
                O.dev_view = O.dev_sel; O.dev_sub = 0; O.wait_release = O.dev_sel == DEV_INPUT;
                if (O.dev_sel == DEV_BENCH) bench_queue();
            }
        }
        if (kb_btnp(KB_BTN_B)) { ui_play(UI_SND_BACK); go(OS_SCENE_MAIN); }
        return;
    }
    if (O.dev_view == DEV_INPUT) {   /* B must be testable: exit with START+SELECT */
        O.tester_hold = kb_btn(KB_BTN_START) && kb_btn(KB_BTN_SELECT) ? O.tester_hold + 1 : 0;
        if (O.tester_hold >= OS_HOME_HOLD_FRAMES) { O.tester_hold = 0; O.dev_view = -1; O.wait_release = true; }
        return;
    }
    if (O.dev_view == DEV_BENCH) {
        if (O.bench_done < O.bench_n) { bench_step(); return; }
        if (kb_btnp(KB_BTN_A)) { ui_play(UI_SND_SELECT); bench_queue(); return; }
    }
    if (kb_btnp(KB_BTN_LEFT))  O.dev_sub--;
    if (kb_btnp(KB_BTN_RIGHT)) O.dev_sub++;
    if (O.dev_view == DEV_STRESS) {
        if (kb_btn_repeat(KB_BTN_UP)) O.stress_n = O.stress_n < 20000 ? O.stress_n * 2 : O.stress_n;
        if (kb_btn_repeat(KB_BTN_DOWN)) O.stress_n = O.stress_n > 50 ? O.stress_n / 2 : O.stress_n;
    }
    if (O.dev_view == DEV_LOG) O.dev_sub += (kb_btn_repeat(KB_BTN_UP) ? 1 : 0) - (kb_btn_repeat(KB_BTN_DOWN) ? 1 : 0);
    if (O.dev_view == DEV_CART && kb_btnp(KB_BTN_A) && !native_forced()) {
        if (O.set.native) {   /* off at once */
            O.set.native = false;
            save_settings();
            ui_play(UI_SND_BACK);
            message("Native (C) software is off: only Lua cartridges run.");
        } else {              /* on only after a warning */
            ui_confirm_open(&O.conf, "Native software is NOT sandboxed: it could read or delete files. Allow it?");
            O.conf.sel = 0;
            O.modal = M_CONFIRM;
            O.act = A_NATIVE_ON;
        }
        return;
    }
    if (O.dev_view == DEV_AUDIO && kb_btnp(KB_BTN_A)) {
        int m = ((O.dev_sub % 4) + 4) % 4;
        if (m == 0) kb_audio_play(O.tone_l, KB_BUS_SFX, 1, -1, false);
        if (m == 1) kb_audio_play(O.tone_r, KB_BUS_SFX, 1, 1, false);
        if (m == 2) kb_audio_play(O.noise, KB_BUS_SFX, 1, 0, false);
        if (m == 3) for (int i = 0; i < 4; i++) ui_play((ui_sound)(UI_SND_JINGLE0 + i));
    }
    if (kb_btnp(KB_BTN_B)) { ui_play(UI_SND_BACK); O.dev_view = -1; }
}

static void dev_patterns(int m) {
    switch (((m % 5) + 5) % 5) {
    case 0: for (int i = 0; i < 5; i++) kb_rectfill(i * 48, 20, 48, 206, (kb_color)i); break;
    case 1: for (int y = 20; y < 226; y++) for (int x = 0; x < 240; x++) kb_pset(x, y, ((x ^ y) & 1) ? UI_INK : UI_PAPER); break;
    case 2:
        for (int s = 0; s < 4; s++) for (int l = 0; l <= 16; l++) {
            kb_fillp(kb_dither_pattern(l), (kb_color)(s + 1));
            kb_rectfill(4 + l * 14, 24 + s * 50, 14, 46, (kb_color)s);
        }
        kb_fillp_reset();
        break;
    case 3:
        kb_cls(UI_PAPER);
        for (int x = 0; x < 240; x += 20) kb_vline(x, 20, 225, UI_LIGHT);
        for (int y = 20; y < 226; y += 20) kb_hline(0, 239, y, UI_LIGHT);
        for (int r = 10; r < 110; r += 20) kb_circ(120, 122, r, UI_DARK);
        kb_line(0, 20, 239, 225, UI_INK); kb_line(239, 20, 0, 225, UI_INK);
        break;
    default:
        kb_cls(UI_PAPER);
        for (int c = 32; c <= 132; c++) { char s[2] = { (char)c, 0 }; kb_text(s, 6 + ((c - 32) % 38) * 6, 26 + ((c - 32) / 38) * 12, UI_INK); }
        kb_text_scaled("Kirabako 2x", 6, 70, UI_INK, 2);
        kb_text_scaled("3x", 6, 92, UI_DARK, 3);
        break;
    }
}

/* one message of the log, from row `row` of the list that starts at y0 (0 = only count); returns the rows it takes */
#define LOG_ROWS 20
static int log_line(const char *p, int y0, int row) {
    kb_color ink = !strncmp(p, "[error]", 7) || !strncmp(p, "[warn]", 6) ? UI_INK : UI_SOFT;
    int rows = 0;
    do {
        const char *q = p;
        for (int k = 0; k < 38 && *q; k++) kb_text_next(&q);
        if (y0 && row + rows >= 0 && row + rows < LOG_ROWS) {
            char l[160];
            snprintf(l, sizeof l, "%.*s", (int)(q - p), p);
            for (char *c = l; *c; c++) if (*c == '\n') *c = ' ';
            kb_text(l, 4, y0 + (row + rows) * 10, ink);
        }
        rows++;
        p = q;
    } while (*p);
    return rows;
}

static void dev_draw(void) {
    /* palette inspector analyses the previous frame (still in the framebuffer) before redrawing */
    if (O.dev_view == DEV_PALETTE) {
        kb_resolve_argb(kb_screen(), O.argb);
        kb_validate_frame(kb_screen(), O.argb, &O.dev_report);
    }
    kb_cls(UI_PAPER);
    const kb_stats *st = kb_get_stats();
    char b[96];
    if (O.dev_view < 0) {
        ui_header("DEVELOPER MODE", "\x84");
        for (int i = 0; i < DEV_COUNT; i++) {
            int y = 22 + i * 20;
            ui_row(y, 18, i == O.dev_sel);
            kb_text(DEV_NAMES[i], 16, y + 6, i == O.dev_sel ? UI_ON_MID : UI_INK);
        }
        ui_hints("A OPEN   B EXIT");
        return;
    }
    ui_header(DEV_NAMES[O.dev_view], NULL);
    int y = 24;
#define LINE(...) do { snprintf(b, sizeof b, __VA_ARGS__); kb_text(b, 8, y, UI_INK); y += 10; } while (0)
    switch (O.dev_view) {
    case DEV_SYS:
        LINE("FPS          %.1f", st->fps);
        LINE("FRAME (CPU)  %.2f ms avg, %.2f last", st->frame_ms_avg, st->frame_ms);
        LINE("FRAMES       %llu  TICKS %llu", (unsigned long long)st->frame, (unsigned long long)st->tick);
        LINE("DROPPED      %u ticks", (unsigned)st->dropped_ticks);
        {
            char mem[48];
            kb_platform_format_memory(st->rss_kb, kb_platform_total_kb(), mem, sizeof mem);
            LINE("MEMORY       %s", mem);
        }
        LINE("SURFACES     %d", st->surfaces);
        LINE("DRAW CALLS   %u", (unsigned)st->draw_calls);
        LINE("AUDIO        %d/%d voices, %s", st->audio_voices, KB_AUDIO_CHANNELS, st->audio_device ? "device ok" : "no device");
        LINE("VALIDATED    %u frames, %u failed", (unsigned)st->validated_frames, (unsigned)st->failed_frames);
        LINE("PLATFORM     %s-%s", KIRABAKO_PLATFORM, KIRABAKO_ARCH);
        LINE("ENGINE       %s", KB_VERSION_STRING);
        LINE("LOG LINES    %d", kb_log_count());
        break;
    case DEV_PALETTE: {
        const kb_palette *p = kb_palette_get();
        uint8_t map[5];
        kb_palette_get_map(map);
        for (int i = 0; i < 5; i++) {
            kb_rectfill(8 + i * 46, 24, 42, 30, (kb_color)i);
            kb_rect(8 + i * 46, 24, 42, 30, UI_INK);
            snprintf(b, sizeof b, "%d", i); kb_text(b, 11 + i * 46, 27, i < 2 ? UI_PAPER : UI_INK);
            snprintf(b, sizeof b, "%06X", (unsigned)kb_rgb_pack(p->colors[i])); kb_text(b, 8 + i * 46, 58, UI_INK);
            uint32_t tot = KB_SCREEN_W * KB_SCREEN_H;
            snprintf(b, sizeof b, "%u%%", (unsigned)(O.dev_report.index_histogram[i] * 100u / tot)); kb_text(b, 8 + i * 46, 68, UI_SOFT);
        }
        y = 82;
        LINE("PALETTE      %s", p->name);
        LINE("UNIQUE RGB   %d / 5  %s", O.dev_report.unique_opaque, O.dev_report.ok ? "OK" : "VIOLATION");
        LINE("INVALID IDX  %u   OUTSIDE PAL %u", (unsigned)O.dev_report.invalid_indices, (unsigned)O.dev_report.outside_palette);
        LINE("TRANSPARENT  %u px  BACKDROP %d", (unsigned)O.dev_report.transparent_pixels, kb_palette_backdrop());
        LINE("DISPLAY MAP  %d %d %d %d %d", map[0], map[1], map[2], map[3], map[4]);
        const kb_violation_log *v = kb_violations();
        LINE("VIOLATIONS   %u total", (unsigned)v->total);
        for (int s = 0; s < KB_VSRC_COUNT && y < 216; s++)
            if (v->count[s]) LINE("  %-12s %u", kb_vsource_name(s), (unsigned)v->count[s]);
        break;
    }
    case DEV_PATTERNS:
        dev_patterns(O.dev_sub);
        ui_header(DEV_NAMES[O.dev_view], "\x82\x83");
        break;
    case DEV_STRESS: {
        if (!O.stress_n) O.stress_n = 400;
        for (int i = 0; i < O.stress_n; i++) {
            kb_color c = (kb_color)(dev_rand() % 5);
            int x = (int)(dev_rand() % 240), yy = 20 + (int)(dev_rand() % 206);
            switch (dev_rand() % 4) {
            case 0: kb_line(x, yy, (int)(dev_rand() % 240), 20 + (int)(dev_rand() % 206), c); break;
            case 1: kb_rectfill(x, yy, 1 + (int)(dev_rand() % 30), 1 + (int)(dev_rand() % 30), c); break;
            case 2: kb_circfill(x, yy, (int)(dev_rand() % 12), c); break;
            default: kb_trifill(x, yy, x + 20, yy, x + 10, yy + 18, c); break;
            }
        }
        ui_rrect(4, 20, 170, 24, UI_PAPER, UI_INK);
        snprintf(b, sizeof b, "%d PRIMS  %.2f ms  %.0f FPS", O.stress_n, st->frame_ms_avg, st->fps);
        kb_text(b, 9, 24, UI_INK);
        kb_text("\x80\x81 x2 / /2", 9, 34, UI_SOFT);
        break;
    }
    case DEV_INPUT:
        ui_controller(20, 30, kb_input_state());
        snprintf(b, sizeof b, "STATE 0x%03X", (unsigned)kb_input_state());
        kb_text(b, 20, 140, UI_INK);
        kb_text("HOLD START+SELECT TO EXIT", 20, 204, UI_SOFT);
        kb_rect(20, 214, 200, 7, UI_INK);
        kb_rectfill(21, 215, 198 * O.tester_hold / OS_HOME_HOLD_FRAMES, 5, UI_MID);
        break;
    case DEV_AUDIO: {
        static const char *const m[4] = { "LEFT TONE", "RIGHT TONE", "NOISE", "JINGLE (MUSIC BUS)" };
        int k = ((O.dev_sub % 4) + 4) % 4;
        snprintf(b, sizeof b, "\x82 %s \x83   A: PLAY", m[k]); kb_text(b, 8, y, UI_INK); y += 14;
        LINE("VOICES   %d / %d", kb_audio_active_voices(), KB_AUDIO_CHANNELS);
        LINE("MASTER   %d%%  MUSIC %d%%  SFX %d%%", (int)(kb_audio_master() * 100), (int)(kb_audio_bus_volume(KB_BUS_MUSIC) * 100), (int)(kb_audio_bus_volume(KB_BUS_SFX) * 100));
        LINE("MUTED    %s   DEVICE %s", kb_audio_muted() ? "yes" : "no", st->audio_device ? "yes" : "no");
        kb_rect(8, y + 4, 224, 12, UI_INK);
        kb_rectfill(9, y + 5, 222 * kb_audio_peak() / 32767, 10, UI_MID);
        break;
    }
    case DEV_LOG: {
        /* whole messages, over as many rows as they need; the newest at the bottom, UP goes back */
        int n = kb_log_count(), total = 0;
        for (int i = 0; i < n; i++) total += log_line(kb_log_line(i), 0, 0);
        int most = total > LOG_ROWS ? total - LOG_ROWS : 0;
        O.dev_sub = O.dev_sub < 0 ? 0 : O.dev_sub > most ? most : O.dev_sub;
        int first = most - O.dev_sub, row = -first;
        for (int i = 0; i < n; i++) row += log_line(kb_log_line(i), y, row);
        ui_scrollbar(236, 24, LOG_ROWS * 10, first, LOG_ROWS, total);
        if (!n) kb_text("(log is empty)", 8, y, UI_FAINT);
        break;
    }
    case DEV_BENCH: {
        snprintf(b, sizeof b, "UPDATE+DRAW, %d FRAMES EACH", BENCH_FRAMES);
        kb_text(b, 8, y, UI_SOFT); y += 11;
        kb_text("NAME            AVG(MS) WORST FPS", 8, y, UI_FAINT); y += 12;
        for (int i = 0; i < O.bench_n && y < 196; i++, y += 11) {
            const os_bench_result *r = &O.bench_r[i];
            if (i >= O.bench_done) {
                const char *nm = O.bench_q[i].kind == 0 ? os_builtin_get(O.bench_q[i].index)->info.name : strrchr(O.bench_q[i].path, '/') ? strrchr(O.bench_q[i].path, '/') + 1 : O.bench_q[i].path;
                snprintf(b, sizeof b, "%-15.15s %s", nm, i == O.bench_done ? "RUNNING..." : "-");
                kb_text(b, 8, y, i == O.bench_done ? UI_INK : UI_FAINT);
            } else if (!r->ok) {
                snprintf(b, sizeof b, "%-15.15s FAILED", r->name);
                kb_text(b, 8, y, UI_INK);
            } else {
                double fps = r->avg_ms > 0 ? 1000.0 / r->avg_ms : 999.0;
                snprintf(b, sizeof b, "%-15.15s %6.2f %5.1f %3.0f", r->name, r->avg_ms, r->worst_ms, fps > 999 ? 999.0 : fps);
                kb_text(b, 8, y, fps >= 60 ? UI_INK : UI_SOFT);
            }
        }
        if (O.bench_speed[0]) {   /* what Kirabako Studio's performance meter asks for */
            kb_text("FOR KIRABAKO STUDIO:", 8, 204, UI_FAINT);
            kb_text(O.bench_speed, 8, 214, UI_INK);
        }
        if (O.bench_done >= O.bench_n) ui_hints("A AGAIN   B BACK");
        else ui_hints("MEASURING...");
        break;
    }
    default: {
        snprintf(b, sizeof b, "SLOT     %s", os_cart_state_name(O.cart.state)); kb_text(b, 8, y, UI_INK); y += 11;
        snprintf(b, sizeof b, "CARD     %.28s", O.card_root[0] ? O.card_root : "-"); kb_text(b, 8, y, UI_INK); y += 11;
        snprintf(b, sizeof b, "FOUND    %d  DAMAGED %d", O.slot_n, O.slot_broken); kb_text(b, 8, y, UI_INK); y += 11;
        snprintf(b, sizeof b, "INSTALLED %d", O.ninst); kb_text(b, 8, y, UI_INK); y += 11;
        snprintf(b, sizeof b, "MACHINE  %s", kb_cart_host_arch()); kb_text(b, 8, y, UI_INK); y += 11;
        snprintf(b, sizeof b, "NATIVE   %s", O.cfg.deny_native ? "OFF (BY THE SYSTEM)" : O.cfg.allow_native ? "ON (BY THE SYSTEM)" : O.set.native ? "ON (C, NOT SANDBOXED)" : "OFF"); kb_text(b, 8, y, UI_INK); y += 11;
        snprintf(b, sizeof b, "LUA      5.4  MEM %uMB", (unsigned)(KB_LUA_DEFAULT_MEMORY >> 20)); kb_text(b, 8, y, UI_INK); y += 15;
        int shown = 0;
        for (int i = 0; i < O.slot_n && shown < 6; i++, shown++) {
            snprintf(b, sizeof b, "%c %.22s %.8s", O.slot[i].status == KB_CART_OK ? '+' : 'x', O.slot[i].info.name, O.slot[i].info.version);
            kb_text(b, 8, y, UI_SOFT); y += 10;
        }
        for (int i = 0; i < O.ninst && shown < 12; i++, shown++) {
            snprintf(b, sizeof b, "%c %.22s %.8s", O.inst[i].status == KB_CART_OK ? '*' : 'x', O.inst[i].info.name, O.inst[i].info.version);
            kb_text(b, 8, y, UI_FAINT); y += 10;
        }
        break;
    }
    }
#undef LINE
    if (O.dev_view != DEV_INPUT && O.dev_view != DEV_BENCH) ui_hints(O.dev_view == DEV_STRESS || O.dev_view == DEV_AUDIO || O.dev_view == DEV_PATTERNS ? "\x82\x83 MODE   B BACK" :
                 O.dev_view == DEV_LOG ? "\x80\x81 SCROLL   B BACK" :
                 O.dev_view == DEV_CART && !native_forced() ? (O.set.native ? "A NATIVE OFF   B BACK" : "A NATIVE ON   B BACK") : "B BACK");
}

/* ------------------------------------------------------------------ start-up */
/* No splash screen: the OS opens on the home screen at once. START+SELECT held from power-on opens
 * developer mode; letting go earlier (or pressing anything else) ends the window. */
static void startup_check(void) {
    if (O.startup_t < 0) return;
    bool combo = kb_btn(KB_BTN_START) && kb_btn(KB_BTN_SELECT);
    if (!combo) { O.startup_t = -1; return; }
    if (++O.startup_t >= OS_DEV_HOLD_FRAMES) {
        O.startup_t = -1;
        O.autostart[0] = '\0';   /* developer mode at switch-on: no autostart */
        kb_log(KB_LOG_INFO, "developer mode");
        O.dev_view = -1; O.dev_sel = 0; O.wait_release = true;
        go(OS_SCENE_DEV);
    }
}

/* -------------------------------------------------------------- modals */
static void finish_menu(int r) {
    O.modal = M_NONE;
    if (r < 0) return;
    int c = O.mcode[r], k = O.act_arg;
    if (c >= C_MOVE_TO) {
        os_lib_item_move(&O.lib, k, c - C_MOVE_TO);
        save_library();
        char m[64];
        snprintf(m, sizeof m, "Moved to %s.", O.lib.folders[c - C_MOVE_TO].name);
        message(m);
        return;
    }
    switch (c) {
    case C_LAUNCH: launch(k); break;
    case C_INFO: O.info_item = k; go(OS_SCENE_INFO); break;
    case C_RENAME_ITEM: ui_kb_open(&O.kb, "RENAME", O.lib.items[k].name); O.modal = M_KB; O.act = A_RENAME_ITEM; break;
    case C_RESTORE: os_lib_item_rename(&O.lib, k, ""); save_library(); break;
    case C_MOVE:
        open_menu("MOVE TO");
        for (int f = 0; f < O.lib.nfolders; f++) if (f != O.lib.items[k].folder) menu_add(O.lib.folders[f].name, C_MOVE_TO + f);
        O.act_arg = k;
        break;
    case C_OPEN_FOLDER: O.folder = k; O.item_sel = 0; O.item_first = 0; go(OS_SCENE_FOLDER); break;
    case C_RENAME_FOLDER: ui_kb_open(&O.kb, "RENAME FOLDER", O.lib.folders[k].name); O.modal = M_KB; O.act = A_RENAME_FOLDER; break;
    case C_DELETE_FOLDER: {
        char t[96];
        int n = os_lib_folder_count(&O.lib, k);
        if (n) snprintf(t, sizeof t, "Delete \"%s\"? Its %d program%s will move to Unsorted.", O.lib.folders[k].name, n, n == 1 ? "" : "s");
        else snprintf(t, sizeof t, "Delete the empty folder \"%s\"?", O.lib.folders[k].name);
        ui_confirm_open(&O.conf, t);
        O.modal = M_CONFIRM; O.act = A_DELETE_FOLDER;
        break;
    }
    case C_NEW_FOLDER: ui_kb_open(&O.kb, "NEW FOLDER", ""); O.modal = M_KB; O.act = A_NEW_FOLDER; break;
    default: break;
    }
}

static void finish_kb(int r) {
    O.modal = M_NONE;
    if (r <= 0) return;
    char name[OS_NAME_MAX];
    os_name_sanitize(O.kb.text, name, sizeof name);
    bool ok = false;
    if (O.act == A_RENAME_THEME) {
        if (!name[0]) { ui_play(UI_SND_ERROR); message("A name can't be empty."); }
        else if (!theme_rename(name)) { ui_play(UI_SND_ERROR); message("The new name could not be written to the card."); }
        return;
    }
    if (O.act == A_RENAME_ITEM) ok = os_lib_item_rename(&O.lib, O.act_arg, name);
    else if (O.act == A_RENAME_FOLDER) ok = os_lib_folder_rename(&O.lib, O.act_arg, name);
    else if (O.act == A_NEW_FOLDER) {
        int f = os_lib_folder_create(&O.lib, name);
        ok = f >= 0;
        if (ok) O.root_sel = f;
    }
    if (ok) save_library();
    else { ui_play(UI_SND_ERROR); message(name[0] ? "That name is already used or not allowed." : "A name can't be empty."); }
}

static void modal_update(void) {
    int r;
    switch (O.modal) {
    case M_MENU: if ((r = ui_menu_update(&O.menu)) != -2) finish_menu(r); break;
    case M_KB: if ((r = ui_kb_update(&O.kb)) != 0) finish_kb(r); break;
    case M_CONFIRM:
        if ((r = ui_confirm_update(&O.conf)) != 0) {
            O.modal = M_NONE;
            if (r > 0 && (O.act == A_POWEROFF || O.act == A_REBOOT || O.act == A_FRONTEND)) device_confirmed(O.act);
            if (r > 0 && O.act == A_LAUNCH_CART) start_cartridge(O.pending_path, O.pending_item);
            if (r > 0 && O.act == A_NATIVE_ON) {
                O.set.native = true;
                save_settings();
                kb_log(KB_LOG_WARN, "native (unsandboxed) software allowed by the user");
                message("Native (C) software runs again.");
            }
            if (r > 0 && O.act == A_DELETE_FOLDER) {
                int moved = os_lib_folder_delete(&O.lib, O.act_arg);
                if (moved >= 0) {
                    save_library();
                    if (O.root_sel >= O.lib.nfolders) O.root_sel = O.lib.nfolders - 1;
                    if (O.scene == OS_SCENE_FOLDER) go(OS_SCENE_LIBRARY);
                    char m[64];
                    snprintf(m, sizeof m, moved ? "Folder deleted. %d moved to Unsorted." : "Folder deleted.", moved);
                    message(m);
                }
            }
        }
        break;
    default: O.modal = M_NONE;
    }
}

/* -------------------------------------------------------------- the app */
/* ------------------------------------------------------- autostart */
/* A games folder may hold autostart.txt with a cartridge's ID on its first line (Kirabako Studio writes one for a
 * game made to start when the console is switched on). The first folder that has one wins. */
static void read_autostart(void) {
    O.autostart[0] = '\0';
    const char *p = O.games_dirs;
    while (*p && !O.autostart[0]) {
        const char *e = strchr(p, OS_LIST_SEP);
        size_t n = e ? (size_t)(e - p) : strlen(p);
        char f[PATH_MAX];
        if (n > 0 && n + sizeof "/autostart.txt" <= sizeof f) {
            memcpy(f, p, n);
            snprintf(f + n, sizeof f - n, "/autostart.txt");
            FILE *fp = fopen(f, "rb");
            if (fp) {
                char line[OS_ID_MAX + 2] = "";
                if (fgets(line, sizeof line, fp)) {
                    size_t k = 0;
                    while (line[k] && line[k] != '\n' && line[k] != '\r' && k < OS_ID_MAX - 1) k++;
                    while (k > 0 && (line[k - 1] == ' ' || line[k - 1] == '\t')) k--;
                    size_t b = 0;
                    while (b < k && (line[b] == ' ' || line[b] == '\t')) b++;
                    if (k > b) { memcpy(O.autostart, line + b, k - b); O.autostart[k - b] = '\0'; }
                }
                fclose(fp);
            }
        }
        if (!e) break;
        p = e + 1;
    }
}

/* At switch-on, once the developer-mode keys are not being held: start the autostart cartridge (no question asked;
 * holding START + SELECT still comes back to this menu). A missing, damaged or native one is only logged. */
static void autostart_check(void) {
    if (O.play_card && O.startup_t < 0 && O.modal == M_NONE && O.slot_n > 0 && !O.cart_override) {
        const os_found_cart *c = &O.slot[O.slot_sel];
        O.play_card = false;
        if (c->status == KB_CART_OK && (c->info.runtime != KB_CART_RT_NATIVE || native_allowed())) {
            kb_log(KB_LOG_INFO, "playing the card: %s", c->info.id);
            start_cartridge(c->path, -1);
        } else kb_log(KB_LOG_WARN, "the card's game cannot be played here (%s)", c->status != KB_CART_OK ? c->reason : "native");
        return;
    }
    if (!O.autostart[0] || O.startup_t >= 0 || O.modal != M_NONE) return;
    char id[OS_ID_MAX];
    snprintf(id, sizeof id, "%s", O.autostart);
    O.autostart[0] = '\0';
    int i = installed_find(id);
    if (i < 0) { kb_log(KB_LOG_WARN, "autostart: no installed cartridge has the ID %s", id); return; }
    const os_found_cart *fc = &O.inst[i];
    if (fc->status != KB_CART_OK || (fc->info.runtime == KB_CART_RT_NATIVE && !native_allowed())) {
        kb_log(KB_LOG_WARN, "autostart: %s cannot be started here (%s)", id, fc->status != KB_CART_OK ? fc->reason : "native");
        return;
    }
    kb_log(KB_LOG_INFO, "autostart: %s", id);
    start_cartridge(fc->path, os_lib_item_find(&O.lib, id));
}

static bool os_init(void *u) {
    (void)u;
    os_lib_init_defaults(&O.lib);
    os_builtins_register(&O.lib);
    os_settings_defaults(&O.set);
    if (!O.slot) O.slot = calloc(OS_SLOT_MAX_CARTS, sizeof *O.slot);
    if (!O.inst) O.inst = calloc(OS_INSTALLED_MAX, sizeof *O.inst);
    if (!O.slot || !O.inst) return false;
    O.games_dirs[0] = '\0';
    if (O.cfg.games_dirs) snprintf(O.games_dirs, sizeof O.games_dirs, "%s", O.cfg.games_dirs);
    else if (O.data_dir[0]) {
        snprintf(O.games_dirs, sizeof O.games_dirs, "%s/cartridges", O.data_dir);
        mkdir(O.games_dirs, 0755);
    }
    refresh_installed();     /* before load_all, so saved names/folders apply to installed software too */
    read_autostart();
    O.play_card = O.cfg.play_card;
    O.session = NULL;
    slot_close();
    O.card_root[0] = '\0';
    O.slot_poll = 0;
    if (!O.cart_override) memset(&O.cart, 0, sizeof O.cart);
    load_all();
    os_settings_apply(&O.set);
    ui_sounds_init();
    O.tone_l = kb_sound_tone(KB_WAVE_SINE, 440.0f, 0.4f, 0.6f);
    O.tone_r = kb_sound_tone(KB_WAVE_SINE, 660.0f, 0.4f, 0.6f);
    O.noise = kb_sound_tone(KB_WAVE_NOISE, 4000.0f, 0.3f, 0.5f);
    O.rng = 0xC0FFEEu;
    O.frame = 0; O.startup_t = 0; O.modal = M_NONE; O.msg_t = 0; O.dev_view = -1; O.stress_n = 400;
    O.main_sel = 0; O.wait_release = false; O.save_told = false;
    kb_device_reset();
    kb_device_query(&O.dev_info);
    O.dev_info_t = 0;
    O.low_told[0] = O.low_told[1] = false;
    O.sys_prev = 0; O.sys_rep = 0; O.menu_t = 0; O.menu_used = false; O.osd_t = 0; O.osd_save = false;
    if (O.dev_info.own_system && O.dev_info.has_brightness && O.set.brightness > 0) set_brightness(O.set.brightness);
    native_crashed();
    /* the launcher has something to say (an update went in, or did not) */
    const char *notice = getenv("KIRABAKO_NOTICE");
    if (notice && *notice) message(notice);
    memset(&O.app, 0, sizeof O.app);
    O.app_id[0] = '\0';
    if (O.cfg.force_dev_mode) { O.autostart[0] = '\0'; O.dev_view = -1; O.dev_sel = 0; O.startup_t = -1; go(OS_SCENE_DEV); }
    else go(OS_SCENE_MAIN);
    kb_log(KB_LOG_INFO, "Kirabako OS %s: %d programs, %d folders, theme %s", KB_VERSION_STRING, O.lib.nitems, O.lib.nfolders, kb_os_palette()->name);
    return true;
}

static void os_update(void *u) {
    (void)u;
    O.frame++;
    system_keys_tick();
    device_tick(O.scene == OS_SCENE_APP ? 600 : 120);
    if (O.scene == OS_SCENE_APP) { app_update(); return; }
    slot_tick();
    if (O.scene == OS_SCENE_MAIN) { startup_check(); autostart_check(); if (O.scene != OS_SCENE_MAIN) return; }
    if (O.wait_release) { if (kb_input_state() == 0) O.wait_release = false; else return; }
    if (O.msg_t > 0) { O.msg_t--; if (kb_btnp(KB_BTN_A) || kb_btnp(KB_BTN_B)) O.msg_t = 0; return; }
    if (O.modal != M_NONE) { modal_update(); return; }
    switch (O.scene) {
    case OS_SCENE_MAIN: main_update(); break;
    case OS_SCENE_LIBRARY: root_update(); break;
    case OS_SCENE_FOLDER: folder_update(); break;
    case OS_SCENE_INFO: info_update(); break;
    case OS_SCENE_CART: cart_update(); break;
    case OS_SCENE_SETTINGS: settings_update(); break;
    case OS_SCENE_TESTER: tester_update(); break;
    case OS_SCENE_SOUND: sound_update(); break;
    case OS_SCENE_THEME: theme_update(); break;
    case OS_SCENE_ABOUT: about_update(); break;
    case OS_SCENE_DISPLAY: display_update(); break;
    case OS_SCENE_DEVICE: device_update(); break;
    case OS_SCENE_CLOCK: clock_update(); break;
    case OS_SCENE_DEV: dev_update(); break;
    default: break;
    }
}

static void os_draw(void *u) {
    (void)u;
    if (O.scene == OS_SCENE_APP) { app_draw(); osd_draw(); return; }
    /* the OS always draws in its own theme; the theme chooser previews the highlighted one */
    /* the theme list shows itself in the theme under the cursor; its keyboard is in the one in use, to be readable */
    kb_palette_set(O.scene == OS_SCENE_THEME && O.modal != M_KB ? theme_at(O.theme_sel) : kb_os_palette());
    switch (O.scene) {
    case OS_SCENE_MAIN: main_draw(); break;
    case OS_SCENE_LIBRARY: root_draw(); break;
    case OS_SCENE_FOLDER: folder_draw(); break;
    case OS_SCENE_INFO: info_draw(); break;
    case OS_SCENE_CART: cart_draw(); break;
    case OS_SCENE_SETTINGS: settings_draw(); break;
    case OS_SCENE_TESTER: tester_draw(); break;
    case OS_SCENE_SOUND: sound_draw(); break;
    case OS_SCENE_THEME: theme_draw(); break;
    case OS_SCENE_ABOUT: about_draw(); break;
    case OS_SCENE_DISPLAY: display_draw(); break;
    case OS_SCENE_DEVICE: device_draw(); break;
    case OS_SCENE_CLOCK: clock_draw(); break;
    case OS_SCENE_DEV: dev_draw(); break;
    default: kb_cls(0); break;
    }
    if (O.modal == M_MENU) ui_menu_draw(&O.menu);
    else if (O.modal == M_KB) ui_kb_draw(&O.kb);
    else if (O.modal == M_CONFIRM) ui_confirm_draw(&O.conf);
    if (O.msg_t > 0) ui_message_draw(O.msg);
    osd_draw();
}

static void os_shutdown(void *u) {
    (void)u;
    if (O.scene == OS_SCENE_APP) perf_end();
    if (O.session) { kb_session_end(O.session); O.session = NULL; native_running(NULL); }
    if (O.scene == OS_SCENE_APP && O.app.shutdown) O.app.shutdown(O.app.user);
    memset(&O.app, 0, sizeof O.app);
    save_library();
    save_settings();
    ui_sounds_free();
    kb_sound_free(O.tone_l); kb_sound_free(O.tone_r); kb_sound_free(O.noise);
    O.tone_l = O.tone_r = O.noise = NULL;
}

kb_app os_app(const os_config *cfg) {
    memset(&O.cfg, 0, sizeof O.cfg);
    O.data_dir[0] = '\0';
    if (cfg) {
        O.cfg = *cfg;
        if (cfg->data_dir) snprintf(O.data_dir, sizeof O.data_dir, "%s", cfg->data_dir);
    }
    O.cfg.data_dir = O.data_dir[0] ? O.data_dir : NULL;
    kb_app a = { "Kirabako OS", NULL, os_init, os_update, os_draw, os_shutdown };
    return a;
}

os_scene os_current_scene(void) { return O.scene; }
const char *os_scene_name(os_scene s) {
    static const char *const n[OS_SCENE_COUNT] = { "main", "library", "folder", "info", "cart", "settings",
                                                   "tester", "sound", "theme", "about", "dev", "app", "display", "device", "clock" };
    return ((int)s >= 0 && s < OS_SCENE_COUNT) ? n[s] : "?";
}
const char *os_running_app_id(void) { return O.scene == OS_SCENE_APP && O.app_id[0] ? O.app_id : NULL; }
os_library *os_library_get(void) { return &O.lib; }
const os_settings *os_settings_get(void) { return &O.set; }
bool os_modal_active(void) { return O.modal != M_NONE || O.msg_t > 0; }

const os_cart_info *os_cart_info_get(void) { return &O.cart; }
void os_card_insert(const char *path) {
    if (!path || !path[0]) { os_card_remove(); return; }
    snprintf(O.virtual_card, sizeof O.virtual_card, "%s", path);
    O.virtual_mode = true;
    O.slot_poll = 0;
    kb_log(KB_LOG_INFO, "virtual SD card inserted: %s", path);
}
void os_card_remove(void) {
    O.virtual_card[0] = '\0';
    O.virtual_mode = true;   /* the slot stays virtual (and empty) until another card goes in */
    O.slot_poll = 0;
}
const char *os_card_path(void) { return O.card_root; }
int os_installed_count(void) { return O.ninst; }

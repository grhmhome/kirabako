/* kirabako — Kirabako OS on a Linux handheld (framebuffer + evdev + ALSA; no SDL, no window system).
 *
 * The launcher (platform/rg-cubexx/overlay/etc/init.d/S31emulationstation on the RG CubeXX) sets the
 * device environment described in kirabako/kb_device.h and restarts this program if it ever crashes.
 * Exit status: 0 = clean quit (power off, or the user chose the base system's menu), 1 = could not start. */
#include "kirabako/kirabako.h"
#include "os.h"
#include "os_bench.h"
#include "input_test.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void usage(void) {
    printf("kirabako %s (%s-%s) — Kirabako OS for Linux handhelds\n"
           "usage: kirabako [options]\n"
           "  --data-dir DIR       settings + library folder (default: $KIRABAKO_CONFIG_DIR or ~/.config/kirabako)\n"
           "  --dev                boot into developer mode\n"
           "  --games-dir DIRS     installed cartridges, ':'-separated (default: DATA/cartridges; env KIRABAKO_GAMES_DIRS)\n"
           "  --card-dirs DIRS     where a cartridge SD card is mounted; DIR/* = any mounted subfolder\n"
           "                       (default \"/media/*:/mnt/sdcard2\"; env KIRABAKO_CARD_DIRS)\n"
           "  --no-native          refuse native (compiled C) cartridges; they run by default (env KIRABAKO_ALLOW_NATIVE=0)\n"
           "  --scale-mode MODE    pixel-perfect | fill (the OS Display setting overrides this)\n"
           "  --no-audio           do not open the sound device\n"
           "  --frames N           quit after N frames (testing)\n"
           "  --screenshot FILE    write the last frame as PNG on exit (testing)\n"
           "  --validate-every-frame  check every frame against the five-colour rule; exit 2 on a violation\n"
           "  --input-test [SECONDS]  list input devices, then show every button press and the Kirabako button it\n"
           "                       becomes (default 30 seconds); the codes are what pad.cfg uses\n"
           "  --bench [FRAMES]     measure the heavy built-in titles and every installed Lua cartridge without\n"
           "                       using the screen, print the results and quit (default 300 frames each)\n"
           "environment: KIRABAKO_FBDEV (default /dev/fb0), KIRABAKO_INPUT_DIR (default /dev/input),\n"
           "             KIRABAKO_PADMAP (button overrides file), KIRABAKO_ALSA_DEVICE (default \"default\"),\n"
           "             KIRABAKO_DEVICE_MODEL and KIRABAKO_CMD_* (see kb_device.h)\n",
           KB_VERSION_STRING, KIRABAKO_PLATFORM, KIRABAKO_ARCH);
}

int main(int argc, char **argv) {
#ifdef __linux__
    kb_config cfg = kb_config_default(kb_hal_linuxdev());
    cfg.hal_config.title = "Kirabako";
    cfg.hal_config.fullscreen = true;
    cfg.present.scale_mode = KB_SCALE_INTEGER;
    cfg.validate = KB_VALIDATE_OFF;   /* the once-a-second check that a picture has five colours takes time a game may need */
    os_config oc;
    memset(&oc, 0, sizeof oc);
    const char *data_dir = NULL;
    bool validate_all = false;
    int bench = 0;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *next = i + 1 < argc ? argv[i + 1] : NULL;
#define NEED() do { if (!next) { fprintf(stderr, "%s needs a value\n", a); return 1; } i++; } while (0)
        if (!strcmp(a, "--help") || !strcmp(a, "-h")) { usage(); return 0; }
        else if (!strcmp(a, "--version")) { printf("kirabako %s\n", KB_VERSION_STRING); return 0; }
        else if (!strcmp(a, "--data-dir")) { NEED(); data_dir = next; }
        else if (!strcmp(a, "--dev")) oc.force_dev_mode = true;
        else if (!strcmp(a, "--games-dir")) { NEED(); oc.games_dirs = next; }
        else if (!strcmp(a, "--card-dirs")) { NEED(); oc.card_dirs = next; }
        else if (!strcmp(a, "--allow-native")) oc.allow_native = true;
        else if (!strcmp(a, "--no-native")) oc.deny_native = true;
        else if (!strcmp(a, "--no-audio")) cfg.hal_config.audio = false;
        else if (!strcmp(a, "--frames")) { NEED(); cfg.max_frames = (uint64_t)strtoull(next, NULL, 10); }
        else if (!strcmp(a, "--screenshot")) { NEED(); cfg.screenshot_at_exit = next; }
        else if (!strcmp(a, "--validate-every-frame")) { validate_all = true; cfg.validate = KB_VALIDATE_EVERY_FRAME; }
        else if (!strcmp(a, "--input-test")) {
            int secs = 30;
            if (next && next[0] >= '0' && next[0] <= '9') { secs = atoi(next); i++; }
            const char *dir = getenv("KIRABAKO_INPUT_DIR");
            return kb_input_test(dir && *dir ? dir : "/dev/input", secs < 1 ? 1 : secs > 600 ? 600 : secs);
        }
        else if (!strcmp(a, "--bench")) { bench = 300; if (next && next[0] >= '0' && next[0] <= '9') { bench = atoi(next); i++; } }
        else if (!strcmp(a, "--scale-mode")) {
            NEED();
            if (!strcmp(next, "fill") || !strcmp(next, "fit")) cfg.present.scale_mode = KB_SCALE_FIT;
            else cfg.present.scale_mode = KB_SCALE_INTEGER;
        } else { fprintf(stderr, "unknown option %s (try --help)\n", a); return 1; }
#undef NEED
    }
    static char dir[512];
    if (data_dir) snprintf(dir, sizeof dir, "%s", data_dir);
    else if (!kb_platform_config_dir(dir, sizeof dir)) dir[0] = '\0';
    if (dir[0] && !kb_platform_mkdirs(dir)) { fprintf(stderr, "cannot create %s; settings will not be saved\n", dir); dir[0] = '\0'; }
    oc.data_dir = dir[0] ? dir : NULL;
    /* cartridge locations: flags win, then the environment (set by the launcher script), then defaults */
    if (!oc.games_dirs) oc.games_dirs = getenv("KIRABAKO_GAMES_DIRS");
    if (!oc.card_dirs) oc.card_dirs = getenv("KIRABAKO_CARD_DIRS");
    if (!oc.card_dirs) oc.card_dirs = "/media/*:/mnt/sdcard2";
    const char *an = getenv("KIRABAKO_ALLOW_NATIVE");
    if (an && !strcmp(an, "1")) oc.allow_native = true;
    if (an && !strcmp(an, "0")) oc.deny_native = true;
    if (bench > 0) {   /* no display, input or sound device needed */
        kb_log_set_stderr(false);
        kb_engine_init();
        /* run from a terminal there is no launcher to name the games folders: look where each device keeps them */
        os_bench_run_all(oc.games_dirs ? oc.games_dirs
                                       : "/opt/kirabako/cartridges:/var/lib/kirabako/cartridges:/boot/firmware/kirabako/cartridges:"
                                         "/usr/share/kirabako/cartridges:/userdata/kirabako",
                         bench < 10 ? 10 : bench, stdout);
        return 0;
    }
    kb_log_set_stderr(true);
    kb_app app = os_app(&oc);
    int rc = kb_run(&app, &cfg);
    if (rc != 0) return 1;
    if (validate_all && kb_get_stats()->failed_frames) return 2;
    return 0;
#else
    (void)argc; (void)argv;
    usage();
    fprintf(stderr, "this build is for Linux handhelds; use kirabako-sim on this computer\n");
    return 1;
#endif
}

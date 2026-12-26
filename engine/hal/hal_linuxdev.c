/* Linux handheld backend: /dev/fb0 + evdev + ALSA (libasound loaded at run time).
 *
 * Needs no SDL and no GPU, so it runs on any Linux handheld whose kernel exposes a framebuffer:
 * Anbernic H700 devices (RG CubeXX, RG35XX family) under the vendor kernel or KNULLI, and the
 * Raspberry Pi with fbdev emulation. Hardware keys that the host system already handles
 * (power, volume, brightness) are left to it: devices are never grabbed exclusively. */
#ifdef __linux__
#define _GNU_SOURCE
#include "kirabako/kirabako.h"
#include "kirabako/kb_handheld.h"

#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <linux/kd.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#ifndef FBIO_WAITFORVSYNC
#define FBIO_WAITFORVSYNC _IOW('F', 0x20, __u32)
#endif

#define MAX_DEVS 12
#define BITS_LONG (sizeof(long) * 8)
#define NLONGS(n) (((n) + BITS_LONG - 1) / BITS_LONG)
#define TEST_BIT(b, a) (((a)[(b) / BITS_LONG] >> ((b) % BITS_LONG)) & 1UL)

typedef struct pad_dev { int fd; char path[320], name[80]; kb_padmap map; kb_pad_state st; } pad_dev;

/* the few libasound entry points we need (ABI-stable since alsa-lib 1.0) */
typedef struct snd_pcm snd_pcm_t;
typedef struct alsa_api {
    void *lib;
    int  (*open)(snd_pcm_t **, const char *, int, int);
    int  (*set_params)(snd_pcm_t *, int, int, unsigned, unsigned, int, unsigned);
    long (*writei)(snd_pcm_t *, const void *, unsigned long);
    int  (*recover)(snd_pcm_t *, int, int);
    int  (*close)(snd_pcm_t *);
    const char *(*strerror)(int);
} alsa_api;

typedef struct ldev {
    /* framebuffer */
    int fb_fd;
    uint8_t *fb;
    size_t fb_len;
    int w, h, stride, pages, page;
    kb_fb_format fmt;
    bool vsync, pan, fb_mem;
    int tty_fd;                 /* console switched to graphics mode so kernel text can't draw over us */
    kb_layout last_layout;
    bool cleared, first_shown;  /* first_shown: the boot-time line has been logged */
    /* what each page shows, so unchanged lines are not written again (framebuffer writes are the costly part) */
    uint32_t *prev[2];
    int prev_orient, refresh_t;
    /* the picture is put on the screen by a thread of its own (see "showing pictures") */
    bool show_thread, show_stop, show_waiting, show_busy, show_black;
    pthread_t show_th;
    pthread_mutex_t show_m;
    pthread_cond_t show_new, show_done;
    uint32_t *show_argb, *shown_argb;   /* the picture that waits, and the one being put on the screen */
    kb_present_opts show_opts;
    uint64_t work_from, slept;          /* when the game got going again, and how much of the time since it slept */
    int heavy;                          /* pictures for which the game is still treated as a heavy one */
    uint32_t fake_vsync;                /* tests: an in-memory screen with this many microseconds between pictures */
    uint32_t refresh_us;                /* measured time between two pictures of this screen, 0 = not known yet */
    uint64_t flip_t;
    int refresh_n;
    bool own_keys;              /* volume and MENU are Kirabako's (KIRABAKO_SYSTEM_KEYS) */
    kb_buttons eaten;           /* D-pad directions used with MENU: not the game's until let go */
    uint32_t sys, sys_hit;      /* KB_SYS_* held; pressed since the last frame, even if let go again */
    /* input */
    pad_dev dev[MAX_DEVS];
    int ndev, rescan_t, last_entries;
    char input_dir[256];
    char padmap_text[4096];
    size_t padmap_len;
    /* audio */
    alsa_api al;
    snd_pcm_t *pcm;
    pthread_t th;
    pthread_mutex_t mix;
    volatile int audio_run;
    bool audio_thread;
} ldev;

static uint64_t now_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}

static ldev g_ld;
static volatile sig_atomic_t g_quit;
static void on_signal(int s) { (void)s; g_quit = 1; }

/* ------------------------------------------------------------------ input */
static int count_entries(const char *dir) {
    DIR *d = opendir(dir);
    if (!d) return 0;
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d))) if (!strncmp(e->d_name, "event", 5)) n++;
    closedir(d);
    return n;
}

static void close_devs(ldev *L) {
    for (int i = 0; i < L->ndev; i++) if (L->dev[i].fd >= 0) close(L->dev[i].fd);
    L->ndev = 0;
}

/* the console's own keys: the volume keys anywhere, MENU only on the built-in pad and only while pad.cfg leaves it alone */
static void sys_key(ldev *L, const pad_dev *p, const struct input_event *e) {
    if (!L->own_keys || e->type != EV_KEY || e->value > 1) return;
    uint32_t bit = e->code == KEY_VOLUMEUP ? KB_SYS_VOLUME_UP : e->code == KEY_VOLUMEDOWN ? KB_SYS_VOLUME_DOWN : 0;
    if (e->code && e->code == kb_padmap_menu_code(&p->map)) bit = KB_SYS_MENU;
    if (e->value) { L->sys |= bit; L->sys_hit |= bit; } else L->sys &= ~bit;
}

static void open_devs(ldev *L) {
    close_devs(L);
    L->sys = 0;
    DIR *d = opendir(L->input_dir);
    if (!d) { kb_log(KB_LOG_WARN, "no input directory %s", L->input_dir); return; }
    struct dirent *e;
    while ((e = readdir(d)) && L->ndev < MAX_DEVS) {
        if (strncmp(e->d_name, "event", 5)) continue;
        pad_dev *p = &L->dev[L->ndev];
        memset(p, 0, sizeof *p);
        snprintf(p->path, sizeof p->path, "%.250s/%.60s", L->input_dir, e->d_name);
        p->fd = open(p->path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (p->fd < 0) continue;
        unsigned long keys[NLONGS(KEY_CNT)], abs[NLONGS(ABS_CNT)];
        memset(keys, 0, sizeof keys);
        memset(abs, 0, sizeof abs);
        if (ioctl(p->fd, EVIOCGBIT(EV_KEY, sizeof keys), keys) < 0) { close(p->fd); continue; }
        ioctl(p->fd, EVIOCGBIT(EV_ABS, sizeof abs), abs);
        if (ioctl(p->fd, EVIOCGNAME(sizeof p->name - 1), p->name) < 0) snprintf(p->name, sizeof p->name, "?");
        int kind = kb_input_kind(keys, NLONGS(KEY_CNT), abs, NLONGS(ABS_CNT));
        bool gamepad = kind == KB_INPUT_GAMEPAD || kind == KB_INPUT_JOYSTICK;
        if (kind == KB_INPUT_IGNORE) {   /* power key, volume keys, lid... (named in the log, to help with odd pads) */
            kb_log(KB_LOG_INFO, "input: %s \"%s\" ignored (no game buttons; see kirabako --input-test)", p->path, p->name);
            close(p->fd);
            continue;
        }
        kb_padmap_for_device(p->name, kind, &p->map);
        /* the built-in pad sits on the host bus (not USB/Bluetooth); the launcher names its profile */
        struct input_id id;
        const char *prof = getenv("KIRABAKO_PAD_PROFILE");
        if (gamepad && prof && !strcmp(prof, "anbernic-h700") && ioctl(p->fd, EVIOCGID, &id) == 0 && id.bustype == BUS_HOST)
            kb_padmap_anbernic_h700(&p->map);
        if (L->padmap_len && strcmp(p->map.name, "keyboard")) {
            char err[128];
            if (kb_padmap_parse(&p->map, L->padmap_text, L->padmap_len, err, sizeof err) < 0) kb_log(KB_LOG_WARN, "pad map: %s", err);
        }
        if (p->map.stick_x >= 0) {
            struct input_absinfo ai;
            if (ioctl(p->fd, EVIOCGABS(p->map.stick_x), &ai) == 0) { p->st.abs_min[0] = ai.minimum; p->st.abs_max[0] = ai.maximum; }
            if (ioctl(p->fd, EVIOCGABS(p->map.stick_y), &ai) == 0) { p->st.abs_min[1] = ai.minimum; p->st.abs_max[1] = ai.maximum; }
        }
        /* buttons already held when the device is opened send no event until they are let go: read their state now
         * (so START+SELECT held from power-on reaches developer mode), and where the D-pad and stick are */
        unsigned long held[NLONGS(KEY_CNT)];
        memset(held, 0, sizeof held);
        if (ioctl(p->fd, EVIOCGKEY(sizeof held), held) >= 0)
            for (int k = 0; k < p->map.ncodes; k++) {
                int c = p->map.keys[k].code;
                if (c >= 0 && c < KEY_CNT && TEST_BIT(c, held)) kb_pad_event(&p->st, &p->map, EV_KEY, c, 1);
            }
        int axes[4] = { p->map.stick_x, p->map.stick_y, ABS_HAT0X, ABS_HAT0Y };
        for (int k = 0; k < 4; k++) {
            struct input_absinfo ai;
            if (axes[k] >= 0 && TEST_BIT(axes[k], abs) && ioctl(p->fd, EVIOCGABS(axes[k]), &ai) == 0)
                kb_pad_event(&p->st, &p->map, EV_ABS, axes[k], ai.value);
        }
        kb_log(KB_LOG_INFO, "input: %s \"%s\" → %s map", p->path, p->name, p->map.name);
        L->ndev++;
    }
    closedir(d);
    L->last_entries = count_entries(L->input_dir);
}

/* ------------------------------------------------------------------ framebuffer */
/* "mem:WxH[xBPP]": an in-memory framebuffer (tests, and running without a display) */
static bool fb_open_mem(ldev *L, const char *spec) {
    int w = 0, h = 0, bpp = 32;
    if (sscanf(spec, "mem:%dx%dx%d", &w, &h, &bpp) < 2 || w < 1 || h < 1 || w > 8192 || h > 8192 ||
        (bpp != 16 && bpp != 24 && bpp != 32)) {
        kb_log(KB_LOG_ERROR, "bad KIRABAKO_FBDEV '%s' (use mem:720x720 or mem:640x480x16)", spec);
        return false;
    }
    L->w = w; L->h = h; L->stride = w * (bpp / 8); L->pages = 1; L->pan = false; L->vsync = false;
    L->fmt.bpp = bpp;
    if (bpp == 16) { L->fmt.r_off = 11; L->fmt.r_len = 5; L->fmt.g_off = 5; L->fmt.g_len = 6; L->fmt.b_off = 0; L->fmt.b_len = 5; }
    else { L->fmt.r_off = 16; L->fmt.r_len = 8; L->fmt.g_off = 8; L->fmt.g_len = 8; L->fmt.b_off = 0; L->fmt.b_len = 8; }
    L->fb_len = (size_t)L->stride * (size_t)h;
    L->fb = calloc(1, L->fb_len);
    L->fb_mem = true;
    if (!L->fb) return false;
    kb_log(KB_LOG_INFO, "framebuffer in memory: %dx%d, %d bpp", w, h, bpp);
    return true;
}

static bool fb_open(ldev *L) {
    const char *path = getenv("KIRABAKO_FBDEV");
    if (!path || !*path) path = "/dev/fb0";
    if (!strncmp(path, "mem:", 4)) return fb_open_mem(L, path);
    L->fb_fd = open(path, O_RDWR | O_CLOEXEC);
    if (L->fb_fd < 0) { kb_log(KB_LOG_ERROR, "open %s: %s", path, strerror(errno)); return false; }
    struct fb_var_screeninfo var;
    struct fb_fix_screeninfo fix;
    if (ioctl(L->fb_fd, FBIOGET_VSCREENINFO, &var) < 0 || ioctl(L->fb_fd, FBIOGET_FSCREENINFO, &fix) < 0) {
        kb_log(KB_LOG_ERROR, "%s is not a framebuffer: %s", path, strerror(errno));
        close(L->fb_fd); L->fb_fd = -1;
        return false;
    }
    if (var.bits_per_pixel != 16 && var.bits_per_pixel != 24 && var.bits_per_pixel != 32) {
        /* ask for 32 bpp; keep whatever the driver gives if it refuses */
        var.bits_per_pixel = 32;
        ioctl(L->fb_fd, FBIOPUT_VSCREENINFO, &var);
        ioctl(L->fb_fd, FBIOGET_VSCREENINFO, &var);
        ioctl(L->fb_fd, FBIOGET_FSCREENINFO, &fix);
    }
    if (var.bits_per_pixel != 16 && var.bits_per_pixel != 24 && var.bits_per_pixel != 32) {
        kb_log(KB_LOG_ERROR, "unsupported framebuffer depth %u bpp", var.bits_per_pixel);
        close(L->fb_fd); L->fb_fd = -1;
        return false;
    }
    L->w = (int)var.xres; L->h = (int)var.yres;
    L->stride = (int)fix.line_length;
    L->fmt.bpp = (int)var.bits_per_pixel;
    L->fmt.r_off = (int)var.red.offset;   L->fmt.r_len = (int)var.red.length;
    L->fmt.g_off = (int)var.green.offset; L->fmt.g_len = (int)var.green.length;
    L->fmt.b_off = (int)var.blue.offset;  L->fmt.b_len = (int)var.blue.length;
    if (L->fmt.r_len == 0 && L->fmt.g_len == 0) {   /* some drivers leave these empty: assume XRGB/RGB565 */
        if (L->fmt.bpp == 16) { L->fmt.r_off = 11; L->fmt.r_len = 5; L->fmt.g_off = 5; L->fmt.g_len = 6; L->fmt.b_off = 0; L->fmt.b_len = 5; }
        else { L->fmt.r_off = 16; L->fmt.r_len = 8; L->fmt.g_off = 8; L->fmt.g_len = 8; L->fmt.b_off = 0; L->fmt.b_len = 8; }
    }
    /* the bits no colour uses are the pixel's alpha. The Allwinner display driver blends the screen's layer by it, and
     * a picture written with alpha 0 can come out black: write it as fully opaque */
    if (L->fmt.bpp == 32) {
        uint32_t used = 0;
        const int f[3][2] = { { L->fmt.r_off, L->fmt.r_len }, { L->fmt.g_off, L->fmt.g_len }, { L->fmt.b_off, L->fmt.b_len } };
        for (int i = 0; i < 3; i++) used |= (f[i][1] >= 32 ? 0xFFFFFFFFu : (1u << f[i][1]) - 1u) << f[i][0];
        L->fmt.opaque = ~used;
    }
    L->pages = var.yres_virtual >= 2 * var.yres ? 2 : 1;
    size_t page_len = (size_t)L->stride * (size_t)L->h;
    L->fb_len = fix.smem_len ? fix.smem_len : page_len * (size_t)L->pages;
    if (L->fb_len < page_len * (size_t)L->pages) L->pages = 1;
    if (L->fb_len < page_len) { kb_log(KB_LOG_ERROR, "framebuffer too small"); close(L->fb_fd); L->fb_fd = -1; return false; }
    L->fb = mmap(NULL, L->fb_len, PROT_READ | PROT_WRITE, MAP_SHARED, L->fb_fd, 0);
    if (L->fb == MAP_FAILED) { kb_log(KB_LOG_ERROR, "mmap framebuffer: %s", strerror(errno)); L->fb = NULL; close(L->fb_fd); L->fb_fd = -1; return false; }
    /* page flipping only if the driver lets us pan */
    L->pan = false;
    if (L->pages == 2) {
        var.yoffset = 0;
        L->pan = ioctl(L->fb_fd, FBIOPAN_DISPLAY, &var) == 0;
        if (!L->pan) L->pages = 1;
    }
    __u32 zero = 0;
    L->vsync = ioctl(L->fb_fd, FBIO_WAITFORVSYNC, &zero) == 0;
    ioctl(L->fb_fd, FBIOBLANK, FB_BLANK_UNBLANK);
    L->page = 0;
    L->cleared = false;
    /* keep the text console (and its blinking cursor) off the framebuffer while we own it */
    /* /dev/tty0 (the active console) needs root; a service that owns its own console (systemd TTYPath=, as on the
     * Raspberry Pi) uses its controlling terminal instead */
    static const char *const ttys[] = { "/dev/tty0", "/dev/tty" };
    for (int t = 0; t < 2 && L->tty_fd < 0; t++) {
        L->tty_fd = open(ttys[t], O_RDWR | O_CLOEXEC);
        if (L->tty_fd >= 0 && ioctl(L->tty_fd, KDSETMODE, KD_GRAPHICS) != 0) { close(L->tty_fd); L->tty_fd = -1; }
    }
    if (L->tty_fd < 0) kb_log(KB_LOG_WARN, "could not switch the text console to graphics mode (its cursor may show)");
    kb_log(KB_LOG_INFO, "framebuffer %s: %dx%d, %d bpp (R%d:%d G%d:%d B%d:%d), %d page(s)%s", path, L->w, L->h, L->fmt.bpp,
           L->fmt.r_off, L->fmt.r_len, L->fmt.g_off, L->fmt.g_len, L->fmt.b_off, L->fmt.b_len, L->pages, L->vsync ? ", vsync" : "");
    return true;
}

static void show_start(ldev *L);
static void show_stop(ldev *L);

static bool ld_init(kb_hal *h, const kb_hal_config *cfg) {
    (void)cfg;
    ldev *L = (ldev *)h->impl;
    if (L->fb_mem) free(L->fb);   /* in-memory page kept from the previous run */
    memset(L, 0, sizeof *L);
    L->fb_fd = -1;
    L->tty_fd = -1;
    g_quit = 0;
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL);
    if (!fb_open(L)) return false;
    const char *own = getenv("KIRABAKO_SYSTEM_KEYS");
    L->own_keys = own && !strcmp(own, "1");
    const char *dir = getenv("KIRABAKO_INPUT_DIR");
    snprintf(L->input_dir, sizeof L->input_dir, "%s", dir && *dir ? dir : "/dev/input");
    const char *pm = getenv("KIRABAKO_PADMAP");
    if (pm && *pm) {
        FILE *f = fopen(pm, "rb");
        if (f) { L->padmap_len = fread(L->padmap_text, 1, sizeof L->padmap_text - 1, f); fclose(f); kb_log(KB_LOG_INFO, "pad map overrides from %s", pm); }
    }
    open_devs(L);
    pthread_mutex_init(&L->mix, NULL);
    const char *fv = getenv("KIRABAKO_FAKE_VSYNC");
    if (fv && L->fb_mem) { long v = strtol(fv, NULL, 10); L->fake_vsync = v >= 5000 && v <= 50000 ? (uint32_t)v : 0; }
    L->work_from = now_us();
    show_start(L);
    return true;
}

static void ld_shutdown(kb_hal *h) {
    ldev *L = (ldev *)h->impl;
    show_stop(L);
    close_devs(L);
    for (int i = 0; i < 2; i++) { free(L->prev[i]); L->prev[i] = NULL; }
    if (L->fb) {
        if (!L->fb_mem) {   /* an in-memory page stays readable for tests until the next init */
            kb_fb_clear(&L->fmt, L->fb, L->stride, L->w, L->h * L->pages);   /* leave a black screen behind */
            munmap(L->fb, L->fb_len);
            L->fb = NULL;
        }
    }
    if (L->fb_fd >= 0) close(L->fb_fd);
    L->fb_fd = -1;
    if (L->tty_fd >= 0) { ioctl(L->tty_fd, KDSETMODE, KD_TEXT); close(L->tty_fd); L->tty_fd = -1; }
    pthread_mutex_destroy(&L->mix);
}

static void ld_poll(kb_hal *h, kb_hal_input *out) {
    ldev *L = (ldev *)h->impl;
    if (++L->rescan_t >= 120) {   /* hot-plug: a pad appeared or went away */
        L->rescan_t = 0;
        if (count_entries(L->input_dir) != L->last_entries) open_devs(L);
    }
    kb_buttons b = 0;
    for (int i = 0; i < L->ndev; i++) {
        pad_dev *p = &L->dev[i];
        struct input_event ev[32];
        for (;;) {
            ssize_t n = read(p->fd, ev, sizeof ev);
            if (n <= 0) {
                if (n < 0 && errno == ENODEV) { close(p->fd); p->fd = -1; L->last_entries = -1; }
                break;
            }
            for (size_t k = 0; k < (size_t)n / sizeof ev[0]; k++) {
                kb_pad_event(&p->st, &p->map, ev[k].type, ev[k].code, ev[k].value);
                sys_key(L, p, &ev[k]);
            }
        }
        if (p->fd >= 0) b |= kb_pad_buttons(&p->st);
    }
    out->sys = L->sys | L->sys_hit;
    L->sys_hit = 0;
    out->buttons = kb_home_dpad(b, &out->sys, &L->eaten);
    if (g_quit) out->host |= KB_HOST_QUIT;
}

/* The time between two pictures, from pictures that followed each other without a gap (a gap would be twice as long). */
static void measure_refresh(ldev *L) {
    uint64_t t = now_us();
    uint32_t d = L->flip_t ? (uint32_t)(t - L->flip_t) : 0;
    L->flip_t = t;
    if (d < 14000 || d > 19500) return;
    if (!L->refresh_n) L->refresh_us = 0;
    if (L->refresh_n < 120) {   /* the first two seconds: a plain average; it is not used before it is good */
        static uint64_t sum;
        sum = L->refresh_n ? sum + d : d;
        if (++L->refresh_n == 120) {
            __atomic_store_n(&L->refresh_us, (uint32_t)(sum / 120), __ATOMIC_RELAXED);
            kb_log(KB_LOG_INFO, "screen: %.2f pictures a second", 1e6 / (double)(sum / 120));
        }
    }
}

/* ------------------------------------------------------------------ showing pictures
 * Copying a picture to the screen and waiting for the screen to take it is done by a second thread, so on another
 * processor core. What that is good for: a game that needs 15 of its 16.7 milliseconds would miss every other picture
 * (and run at 30 a second) if copying and waiting came on top.
 *
 * A light game still waits here until its picture is on the screen: it then reads the buttons right after, as late as
 * possible, and what it draws is seen one picture later. A heavy one goes on at once with the next picture. */
#define HEAVY_US 11000       /* a game that worked longer than this on a picture is a heavy one ... */
#define HEAVY_FRAMES 90      /* ... until it has been light for so many pictures */

static void show_picture(ldev *L, const uint32_t *argb, const kb_present_opts *o) {
    if (!L->fb) return;
    kb_layout lay;
    if (!kb_layout_compute(L->w, L->h, o ? o->scale_mode : KB_SCALE_INTEGER, 0, 0, &lay)) return;
    kb_orientation orient = o ? o->orientation : KB_ORIENT_0;
    for (int i = 0; i < 2; i++)
        if (!L->prev[i]) { L->prev[i] = malloc(sizeof(uint32_t) * KB_SCREEN_W * KB_SCREEN_H); kb_fb_prev_reset(L->prev[i]); }
    if (!L->cleared || lay.size != L->last_layout.size || lay.x != L->last_layout.x || lay.y != L->last_layout.y ||
        (int)orient != L->prev_orient) {
        kb_fb_clear(&L->fmt, L->fb, L->stride, L->w, L->h * L->pages);
        L->cleared = true;
        L->last_layout = lay;
        L->prev_orient = (int)orient;
        kb_fb_prev_reset(L->prev[0]);
        kb_fb_prev_reset(L->prev[1]);
    }
    int target = L->pan ? (L->page ^ 1) : 0;
    uint8_t *page = L->fb + (size_t)target * (size_t)L->stride * (size_t)L->h;
    /* every two seconds each page is drawn whole anyway, in case something else wrote to the screen */
    if (++L->refresh_t >= 120) { L->refresh_t = 0; kb_fb_prev_reset(L->prev[0]); kb_fb_prev_reset(L->prev[1]); }
    if (argb) kb_fb_present_diff(argb, L->prev[target], &lay, orient, &L->fmt, page, L->stride);
    else {   /* console powered off: black picture */
        kb_fb_prev_reset(L->prev[target]);
        for (int y = 0; y < lay.size; y++)
            memset(page + (size_t)(lay.y + y) * (size_t)L->stride + (size_t)lay.x * (size_t)(L->fmt.bpp / 8), 0,
                   (size_t)lay.size * (size_t)(L->fmt.bpp / 8));
    }
    if (L->vsync && !L->pan) { __u32 z = 0; if (ioctl(L->fb_fd, FBIO_WAITFORVSYNC, &z) < 0) L->vsync = false; }
    if (L->pan) {
        struct fb_var_screeninfo var;
        if (ioctl(L->fb_fd, FBIOGET_VSCREENINFO, &var) == 0) {
            var.yoffset = (unsigned)(target * L->h);
            /* the RG CubeXX's driver returns from this once the new page is on the screen. Elsewhere it may return at
             * once: wait here too, or the next picture is drawn over the page that is still showing. (On the Cube the
             * second request returns at once: its driver does not know it.) */
            if (ioctl(L->fb_fd, FBIOPAN_DISPLAY, &var) == 0) {
                L->page = target;
                if (L->vsync) { __u32 z = 0; if (ioctl(L->fb_fd, FBIO_WAITFORVSYNC, &z) < 0) L->vsync = false; }
            }
            else L->pan = false;
        }
    }
    if (L->fake_vsync) {
        uint64_t t = now_us(), next = (t / L->fake_vsync + 1) * L->fake_vsync;
        struct timespec ts = { 0, (long)(next - t) * 1000L };
        nanosleep(&ts, NULL);
    }
    measure_refresh(L);
    if (argb && !L->first_shown) {
        /* how long the whole start took, kernel included: the number to watch when making the boot faster */
        L->first_shown = true;
        struct timespec bt;
        if (clock_gettime(CLOCK_BOOTTIME, &bt) == 0)
            kb_log(KB_LOG_INFO, "first picture on screen %.2f s after the kernel started", (double)bt.tv_sec + (double)bt.tv_nsec / 1e9);
    }
}

static void *show_main(void *u) {
    ldev *L = (ldev *)u;
    pthread_mutex_lock(&L->show_m);
    for (;;) {
        while (!L->show_waiting && !L->show_stop) pthread_cond_wait(&L->show_new, &L->show_m);
        if (L->show_stop) break;
        uint32_t *t = L->shown_argb; L->shown_argb = L->show_argb; L->show_argb = t;
        kb_present_opts o = L->show_opts;
        bool black = L->show_black;
        L->show_waiting = false;
        L->show_busy = true;
        pthread_cond_broadcast(&L->show_done);
        pthread_mutex_unlock(&L->show_m);
        show_picture(L, black ? NULL : L->shown_argb, &o);
        pthread_mutex_lock(&L->show_m);
        L->show_busy = false;
        pthread_cond_broadcast(&L->show_done);
    }
    pthread_mutex_unlock(&L->show_m);
    return NULL;
}

static void show_start(ldev *L) {
    const char *e = getenv("KIRABAKO_SHOW_THREAD");   /* 0: everything in one thread */
    if (e && !strcmp(e, "0")) return;
    if (!L->fake_vsync && (L->fb_mem || !(L->pan || L->vsync))) return;   /* nothing to wait for */
    L->show_argb = malloc(sizeof(uint32_t) * KB_SCREEN_W * KB_SCREEN_H);
    L->shown_argb = malloc(sizeof(uint32_t) * KB_SCREEN_W * KB_SCREEN_H);
    pthread_mutex_init(&L->show_m, NULL);
    pthread_cond_init(&L->show_new, NULL);
    pthread_cond_init(&L->show_done, NULL);
    L->show_thread = L->show_argb && L->shown_argb && pthread_create(&L->show_th, NULL, show_main, L) == 0;
    if (!L->show_thread) { free(L->show_argb); free(L->shown_argb); L->show_argb = L->shown_argb = NULL; }
}

static void show_stop(ldev *L) {
    if (!L->show_thread) return;
    pthread_mutex_lock(&L->show_m);
    while (L->show_waiting) pthread_cond_wait(&L->show_done, &L->show_m);
    L->show_stop = true;
    pthread_cond_broadcast(&L->show_new);
    pthread_mutex_unlock(&L->show_m);
    pthread_join(L->show_th, NULL);
    pthread_mutex_destroy(&L->show_m);
    pthread_cond_destroy(&L->show_new);
    pthread_cond_destroy(&L->show_done);
    free(L->show_argb); free(L->shown_argb);
    L->show_argb = L->shown_argb = NULL;
    L->show_thread = false;
}

static void ld_present(kb_hal *h, const uint32_t *argb, const kb_present_opts *o) {
    ldev *L = (ldev *)h->impl;
    if (!L->show_thread) { show_picture(L, argb, o); return; }
    uint64_t worked = now_us() - L->work_from;
    worked = worked > L->slept ? worked - L->slept : 0;
    L->heavy = worked > HEAVY_US ? HEAVY_FRAMES : L->heavy > 0 ? L->heavy - 1 : 0;
    pthread_mutex_lock(&L->show_m);
    while (L->show_waiting) pthread_cond_wait(&L->show_done, &L->show_m);
    if (argb) memcpy(L->show_argb, argb, sizeof(uint32_t) * KB_SCREEN_W * KB_SCREEN_H);
    L->show_black = argb == NULL;
    memset(&L->show_opts, 0, sizeof L->show_opts);
    if (o) { L->show_opts.scale_mode = o->scale_mode; L->show_opts.orientation = o->orientation; }
    else L->show_opts.scale_mode = KB_SCALE_INTEGER;
    L->show_waiting = true;
    pthread_cond_signal(&L->show_new);
    if (!L->heavy) while (L->show_waiting || L->show_busy) pthread_cond_wait(&L->show_done, &L->show_m);
    pthread_mutex_unlock(&L->show_m);
    L->work_from = now_us();
    L->slept = 0;
}

static uint32_t ld_refresh(kb_hal *h) { return __atomic_load_n(&((ldev *)h->impl)->refresh_us, __ATOMIC_RELAXED); }

static uint64_t ld_ticks(kb_hal *h) { (void)h; return now_us(); }

static void ld_sleep(kb_hal *h, uint64_t us) {
    ldev *L = (ldev *)h->impl;
    uint64_t t0 = now_us();
    struct timespec ts = { (time_t)(us / 1000000u), (long)(us % 1000000u) * 1000L };
    while (nanosleep(&ts, &ts) < 0 && errno == EINTR && !g_quit) {}
    L->slept += now_us() - t0;
}

static void ld_title(kb_hal *h, const char *t) { (void)h; (void)t; }

static bool ld_output_size(kb_hal *h, int *w, int *hh) {
    ldev *L = (ldev *)h->impl;
    if (!L->fb) return false;
    *w = L->w; *hh = L->h;
    return true;
}

/* ------------------------------------------------------------------ audio */
static void mix_lock(void *u) { pthread_mutex_lock((pthread_mutex_t *)u); }
static void mix_unlock(void *u) { pthread_mutex_unlock((pthread_mutex_t *)u); }

#define PCM_LATENCY_US 50000
/* S16_LE = 2, RW_INTERLEAVED = 3, stereo, 44.1 kHz, allow resampling */
static int pcm_open(ldev *L, const char *dev) {
    int err = L->al.open(&L->pcm, dev, 0 /* PLAYBACK */, 0);
    if (err < 0) { L->pcm = NULL; return err; }
    err = L->al.set_params(L->pcm, 2, 3, 2, KB_AUDIO_RATE, 1, PCM_LATENCY_US);
    if (err < 0) { L->al.close(L->pcm); L->pcm = NULL; }
    return err;
}
static const char *pcm_name(void) {
    const char *dev = getenv("KIRABAKO_ALSA_DEVICE");
    return dev && *dev ? dev : "default";
}

static void *audio_main(void *u) {
    ldev *L = (ldev *)u;
    static int16_t buf[512 * 2];
    int bad = 0;
    while (L->audio_run) {
        pthread_mutex_lock(&L->mix);
        kb_audio_mix(buf, 512);
        pthread_mutex_unlock(&L->mix);
        long n = L->pcm ? L->al.writei(L->pcm, buf, 512) : -1;
        if (n >= 0) { bad = 0; continue; }
        if (L->pcm && L->al.recover(L->pcm, (int)n, 1) >= 0 && ++bad < 50) continue;
        /* some drivers do not come back from the console's sleep: start over with a freshly opened device */
        if (L->pcm) { L->al.close(L->pcm); L->pcm = NULL; }
        struct timespec ts = { 0, 200000000L };
        nanosleep(&ts, NULL);
        if (pcm_open(L, pcm_name()) >= 0) kb_log(KB_LOG_INFO, "audio: device opened again");
        bad = 0;
    }
    return NULL;
}

/* Unload libasound. Its global configuration cache is freed first (it would otherwise stay allocated,
 * which leak checkers report), and only once no PCM handle is open. */
static void alsa_unload(alsa_api *a) {
    if (!a->lib) return;
    int (*free_global)(void);
    *(void **)&free_global = dlsym(a->lib, "snd_config_update_free_global");
    if (free_global) free_global();
    dlclose(a->lib);
    a->lib = NULL;
}

static bool ld_audio_open(kb_hal *h) {
    ldev *L = (ldev *)h->impl;
    alsa_api *a = &L->al;
    a->lib = dlopen("libasound.so.2", RTLD_NOW | RTLD_LOCAL);
    if (!a->lib) { kb_log(KB_LOG_WARN, "libasound.so.2 not found: no sound"); return false; }
    *(void **)&a->open = dlsym(a->lib, "snd_pcm_open");
    *(void **)&a->set_params = dlsym(a->lib, "snd_pcm_set_params");
    *(void **)&a->writei = dlsym(a->lib, "snd_pcm_writei");
    *(void **)&a->recover = dlsym(a->lib, "snd_pcm_recover");
    *(void **)&a->close = dlsym(a->lib, "snd_pcm_close");
    *(void **)&a->strerror = dlsym(a->lib, "snd_strerror");
    if (!a->open || !a->set_params || !a->writei || !a->recover || !a->close) { alsa_unload(a); return false; }
    const char *dev = pcm_name();
    int err = pcm_open(L, dev);
    if (err < 0) {
        kb_log(KB_LOG_WARN, "ALSA %s: %s", dev, a->strerror ? a->strerror(err) : "error");
        alsa_unload(a);
        return false;
    }
    kb_audio_set_lock(mix_lock, mix_unlock, &L->mix);
    L->audio_run = 1;
    if (pthread_create(&L->th, NULL, audio_main, L) != 0) {
        kb_audio_set_lock(NULL, NULL, NULL);
        a->close(L->pcm); L->pcm = NULL; alsa_unload(a);
        return false;
    }
    L->audio_thread = true;
    kb_log(KB_LOG_INFO, "audio: ALSA \"%s\", %d Hz stereo", dev, KB_AUDIO_RATE);
    return true;
}

static void ld_audio_close(kb_hal *h) {
    ldev *L = (ldev *)h->impl;
    if (L->audio_thread) { L->audio_run = 0; pthread_join(L->th, NULL); L->audio_thread = false; }
    kb_audio_set_lock(NULL, NULL, NULL);
    if (L->pcm) { L->al.close(L->pcm); L->pcm = NULL; }
    alsa_unload(&L->al);
}

static kb_hal g_hal = { "linuxdev", ld_init, ld_shutdown, ld_poll, ld_present, ld_ticks, ld_sleep, ld_title,
                        ld_audio_open, ld_audio_close, NULL, NULL, ld_output_size, ld_refresh, &g_ld };

kb_hal *kb_hal_linuxdev(void) { return &g_hal; }

const uint8_t *kb_hal_linuxdev_fb(int *w, int *h, int *stride, kb_fb_format *fmt) {
    if (!g_ld.fb) return NULL;
    if (w) *w = g_ld.w;
    if (h) *h = g_ld.h;
    if (stride) *stride = g_ld.stride;
    if (fmt) *fmt = g_ld.fmt;
    return g_ld.fb + (g_ld.pan ? (size_t)g_ld.page * (size_t)g_ld.stride * (size_t)g_ld.h : 0);
}
int kb_hal_linuxdev_pad_count(void) { return g_ld.ndev; }

#endif /* __linux__ */

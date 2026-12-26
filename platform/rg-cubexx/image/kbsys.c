/* kbsys: the small jobs of the Kirabako-only system on the Anbernic RG CubeXX that need more than a shell script.
 *
 *   kbsys daemon              power button (short = sleep, held 2 s = off), the second card slot, an empty battery,
 *                             and a dark screen while the console only charges
 *   kbsys brightness [N]      set the screen to N percent (1..100), or print the percentage
 *   kbsys screen off|on       turn the screen dark, and back to the brightness it had
 *   kbsys message TEXT        a plain message on the screen, for when Kirabako itself cannot start ('|' = new line)
 *   kbsys dirty DEVICE        exit status 0 if that FAT drive was not closed properly the last time
 *
 * Files and folders can be moved for tests with KBSYS_ROOT (put in front of /dev, /sys, /run, /media and /etc). */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <poll.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "kb_font_data.h"

static const char *R = "";
static char *path(const char *fmt, ...) {
    static char ring[8][512];
    static int k;
    char *p = ring[k++ % 8];
    int n = snprintf(p, 512, "%s", R);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(p + n, 512 - (size_t)n, fmt, ap);
    va_end(ap);
    return p;
}

static void say(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "kbsys: ");
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
}

static bool read_text(const char *p, char *out, size_t cap) {
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    ssize_t n = read(fd, out, cap - 1);
    close(fd);
    if (n < 0) return false;
    while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == ' ')) n--;
    out[n] = '\0';
    return true;
}
static long read_long(const char *p, long dflt) {
    char b[64], *e;
    if (!read_text(p, b, sizeof b)) return dflt;
    long v = strtol(b, &e, 10);
    return e == b ? dflt : v;
}
static bool write_text(const char *p, const char *t) {
    int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) return false;
    bool ok = write(fd, t, strlen(t)) == (ssize_t)strlen(t);
    close(fd);
    return ok;
}

/* ------------------------------------------------------------------ screen brightness, 0..255 */
/* The Allwinner display driver: ioctl numbers DISP_LCD_SET_BRIGHTNESS / GET_BRIGHTNESS, arguments { screen, value }. */
enum { LCD_SET_BRIGHTNESS = 0x102, LCD_GET_BRIGHTNESS = 0x103 };

static bool backlight(char *dir, size_t cap) {
    DIR *d = opendir(path("/sys/class/backlight"));
    if (!d) return false;
    struct dirent *e;
    bool ok = false;
    while (!ok && (e = readdir(d))) if (e->d_name[0] != '.') { snprintf(dir, cap, "%s", path("/sys/class/backlight/%s", e->d_name)); ok = true; }
    closedir(d);
    return ok;
}
static int level_get(void) {
    char dir[512], p[600];
    if (backlight(dir, sizeof dir)) {
        snprintf(p, sizeof p, "%s/brightness", dir);
        long v = read_long(p, -1);
        snprintf(p, sizeof p, "%s/max_brightness", dir);
        long m = read_long(p, 255);
        return v < 0 || m <= 0 ? -1 : (int)(v * 255 / m);
    }
    int fd = open(path("/dev/disp"), O_RDWR | O_CLOEXEC);
    if (fd < 0) return -1;
    unsigned long arg[4] = { 0, 0, 0, 0 };
    int v = ioctl(fd, LCD_GET_BRIGHTNESS, arg);
    close(fd);
    return v;
}
static bool level_set(int v) {
    char dir[512], p[600], t[32];
    if (backlight(dir, sizeof dir)) {
        snprintf(p, sizeof p, "%s/max_brightness", dir);
        long m = read_long(p, 255);
        snprintf(p, sizeof p, "%s/brightness", dir);
        snprintf(t, sizeof t, "%ld\n", v * m / 255);
        return write_text(p, t);
    }
    int fd = open(path("/dev/disp"), O_RDWR | O_CLOEXEC);
    if (fd < 0) { say("no way to set the brightness (/dev/disp: %s)", strerror(errno)); return false; }
    unsigned long arg[4] = { 0, (unsigned long)v, 0, 0 };
    bool ok = ioctl(fd, LCD_SET_BRIGHTNESS, arg) >= 0;
    close(fd);
    return ok;
}
static int to_level(int pct) { int v = (pct * 255 + 50) / 100; return v < 3 ? 3 : v > 255 ? 255 : v; }

static void screen(bool on) {
    char t[16];
    char *keep = path("/run/kbsys-level");
    if (!on) {
        int v = level_get();
        if (v > 0) { snprintf(t, sizeof t, "%d\n", v); write_text(keep, t); }
        level_set(0);
        write_text(path("/sys/class/graphics/fb0/blank"), "4\n");
    } else {
        write_text(path("/sys/class/graphics/fb0/blank"), "0\n");
        long v = read_long(keep, 128);
        level_set(v < 3 ? 3 : v > 255 ? 255 : (int)v);
        unlink(keep);
    }
}

/* ------------------------------------------------------------------ message */
static int message(const char *text) {
    int fd = open(path("/dev/fb0"), O_RDWR | O_CLOEXEC);
    if (fd < 0) { say("fb0: %s", strerror(errno)); return 1; }
    struct fb_var_screeninfo v;
    struct fb_fix_screeninfo f;
    if (ioctl(fd, FBIOGET_VSCREENINFO, &v) || ioctl(fd, FBIOGET_FSCREENINFO, &f) || v.bits_per_pixel != 32) { say("fb0: not a 32-bit screen"); close(fd); return 1; }
    size_t len = f.smem_len ? f.smem_len : (size_t)f.line_length * v.yres;
    uint8_t *m = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (m == MAP_FAILED) { say("fb0: %s", strerror(errno)); close(fd); return 1; }
    int w = (int)v.xres, h = (int)v.yres, s = w / 240 < 1 ? 1 : w / 240;
    const uint32_t paper = 0xFFFFF6FAu, ink = 0xFF4A0F28u;   /* readable whichever way round red and blue are */
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) ((uint32_t *)(void *)(m + (size_t)y * f.line_length))[x] = paper;
    int lines = 1;
    for (const char *p = text; *p; p++) lines += *p == '|';
    int y0 = (h / s - lines * 12) / 2;
    for (const char *p = text; ; y0 += 12) {
        const char *e = strchrnul(p, '|');
        int x0 = (w / s - (int)(e - p) * 6) / 2;
        for (; p < e; p++, x0 += 6) {
            int c = (unsigned char)*p < KB_FONT_FIRST || (unsigned char)*p > 126 ? '?' : (unsigned char)*p;
            for (int j = 0; j < 8 * s; j++)
                for (int i = 0; i < 5 * s; i++) {
                    int px = x0 * s + i, py = y0 * s + j;
                    if (px < 0 || py < 0 || px >= w || py >= h) continue;
                    if (kb_font_data[c - KB_FONT_FIRST][j / s] >> (4 - i / s) & 1) ((uint32_t *)(void *)(m + (size_t)py * f.line_length))[px] = ink;
                }
        }
        if (!*e) break;
        p = e + 1;
    }
    v.xoffset = v.yoffset = 0;
    ioctl(fd, FBIOPAN_DISPLAY, &v);
    munmap(m, len);
    close(fd);
    return 0;
}

/* The FAT "volume is dirty" flag that Linux sets while a drive is mounted for writing and clears when it is closed. */
static int dirty(const char *dev) {
    uint8_t b[512];
    int fd = open(dev, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 2;
    ssize_t n = read(fd, b, sizeof b);
    close(fd);
    if (n != sizeof b || b[510] != 0x55 || b[511] != 0xAA) return 2;
    bool fat32 = b[22] == 0 && b[23] == 0;
    return (b[fat32 ? 65 : 37] & 1) ? 0 : 1;
}

/* ------------------------------------------------------------------ daemon */
static double now_on(clockid_t c) { struct timespec t; clock_gettime(c, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
/* how long the console has been asleep in total since it was switched on: grows with every sleep */
static double slept(void) { return now_on(CLOCK_BOOTTIME) - now_on(CLOCK_MONOTONIC); }

#define MAX_IN 16
static struct pollfd in[MAX_IN];
static int nin, in_entries;
static int count_inputs(void) {
    DIR *d = opendir(path("/dev/input"));
    int n = 0;
    struct dirent *e;
    if (!d) return 0;
    while ((e = readdir(d))) n += !strncmp(e->d_name, "event", 5);
    closedir(d);
    return n;
}
static void open_inputs(void) {
    for (int i = 0; i < nin; i++) close(in[i].fd);
    nin = 0;
    in_entries = count_inputs();
    DIR *d = opendir(path("/dev/input"));
    struct dirent *e;
    if (!d) return;
    while (nin < MAX_IN && (e = readdir(d))) {
        if (strncmp(e->d_name, "event", 5)) continue;
        int fd = open(path("/dev/input/%s", e->d_name), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        unsigned char keys[KEY_CNT / 8 + 1];
        memset(keys, 0, sizeof keys);
        char name[128] = "?";
        ioctl(fd, EVIOCGNAME(sizeof name - 1), name);
        ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys);
        say("input %s \"%s\"%s", e->d_name, name, keys[KEY_POWER / 8] >> (KEY_POWER % 8) & 1 ? " (power button)" : "");
        in[nin].fd = fd; in[nin].events = POLLIN; nin++;
    }
    closedir(d);
}

static bool run_power(const char *what) {
    char c[600];
    snprintf(c, sizeof c, "%s %s", path("/etc/kirabako/power"), what);
    say("power: %s", what);
    return system(c) == 0;
}

/* ---- the second card slot: any card that is not the one the console started from, mounted read-only */
static char slot[32];          /* "mmcblk1" while a card is mounted */
static bool try_mount(const char *dev, const char *at) {
    static const char *const fs[] = { "vfat", "exfat", "ext4" };
    static const char *const opt[] = { "utf8=1,shortname=mixed", "", "" };
    for (int i = 0; i < 3; i++) if (mount(dev, at, fs[i], MS_RDONLY | MS_NOATIME | MS_NOSUID | MS_NODEV | MS_NOEXEC, opt[i]) == 0) { say("card: %s is %s", dev, fs[i]); return true; }
    return false;
}
static void slot_tick(const char *boot_disk) {
    static char tried[32];
    if (slot[0]) {
        if (access(path("/sys/block/%s", slot), F_OK) == 0) return;
        umount2(path("/media/%s", slot), MNT_DETACH);
        rmdir(path("/media/%s", slot));
        say("card: %s is gone", slot);
        slot[0] = '\0'; tried[0] = '\0';
        return;
    }
    DIR *d = opendir(path("/sys/block"));
    if (!d) return;
    struct dirent *e;
    char disk[32] = "";
    while ((e = readdir(d))) {
        /* only whole cards: mmcblk1, not the boot areas (mmcblk1boot0) of built-in memory */
        if (strncmp(e->d_name, "mmcblk", 6) || strspn(e->d_name + 6, "0123456789") != strlen(e->d_name + 6) || !strcmp(e->d_name, boot_disk)) continue;
        snprintf(disk, sizeof disk, "%.31s", e->d_name);
    }
    closedir(d);
    if (!disk[0]) { tried[0] = '\0'; return; }
    if (!strcmp(disk, tried)) return;   /* looked at already: nothing readable on it */
    snprintf(tried, sizeof tried, "%s", disk);
    char at[512];
    snprintf(at, sizeof at, "%s", path("/media/%s", disk));
    mkdir(path("/media"), 0755);
    mkdir(at, 0755);
    for (int p = 1; p <= 8; p++) {
        char *dev = path("/dev/%sp%d", disk, p);
        if (access(dev, F_OK) == 0 && try_mount(dev, at)) { snprintf(slot, sizeof slot, "%s", disk); return; }
    }
    if (try_mount(path("/dev/%s", disk), at)) { snprintf(slot, sizeof slot, "%s", disk); return; }
    say("card: nothing readable on %s", disk);
    rmdir(at);
}

/* ---- battery: switch off properly before it gives out, whatever percentage it claims */
static bool charger_in(void) {
    DIR *d = opendir(path("/sys/class/power_supply"));
    if (!d) return false;
    struct dirent *e;
    bool on = false;
    while ((e = readdir(d))) {
        char t[32];
        if (e->d_name[0] == '.') continue;
        if (read_text(path("/sys/class/power_supply/%s/type", e->d_name), t, sizeof t) && strcmp(t, "Battery") &&
            read_long(path("/sys/class/power_supply/%s/online", e->d_name), 0) == 1) on = true;
    }
    closedir(d);
    return on;
}
static void battery_tick(void) {
    static int low;
    const char *b = "/sys/class/power_supply/axp2202-battery";
    char st[32];
    long uv = read_long(path("%s/voltage_now", b), 0);
    if (uv > 0 && uv < 10000) uv *= 1000;
    bool empty = uv > 2000000 && uv < 3300000 && read_text(path("%s/status", b), st, sizeof st) && !strcmp(st, "Discharging") && !charger_in();
    low = empty ? low + 1 : 0;
    if (low == 3) { say("battery empty (%ld mV): switching off", uv / 1000); run_power("off"); }
}

static void daemon_main(void) {
    const char *boot_disk = getenv("KB_BOOT_DISK");
    if (!boot_disk) boot_disk = "mmcblk0";
    open_inputs();
    double t0 = now_on(CLOCK_MONOTONIC), down = -1, deaf = 0, last_key = t0, slept0 = slept(), next = 0, next_bat = t0 + 20;
    bool dark = false, charge_start = charger_in();
    for (;;) {
        double t = now_on(CLOCK_MONOTONIC);
        int wait = down >= 0 ? 50 : 1000;
        int n = poll(in, (nfds_t)nin, wait);
        if (n < 0 && errno != EINTR) usleep(200000);
        if (nin == 0) usleep(300000);
        t = now_on(CLOCK_MONOTONIC);
        /* just woken: the press that did it, and anything else from that moment, is not a command */
        if (slept() - slept0 > 0.2 || access(path("/run/sleeping"), F_OK) == 0) { slept0 = slept(); deaf = t + 1.0; down = -1; }
        for (int i = 0; i < nin; i++) {
            if (in[i].revents & (POLLERR | POLLHUP | POLLNVAL)) in_entries = -1;
            struct input_event ev[32];
            ssize_t r;
            while ((r = read(in[i].fd, ev, sizeof ev)) > 0)
                for (size_t k = 0; k < (size_t)r / sizeof ev[0]; k++) {
                    if (ev[k].type != EV_KEY) continue;
                    last_key = t;
                    if (ev[k].code != KEY_POWER || t < deaf) continue;
                    if (ev[k].value == 1) down = t;
                    else if (ev[k].value == 0 && down >= 0) {
                        down = -1;
                        if (dark) continue;   /* it only lights the screen again */
                        if (!run_power("sleep")) say("the console did not go to sleep");
                        t = now_on(CLOCK_MONOTONIC);
                        slept0 = slept(); deaf = t + 1.0; last_key = t;
                    }
                }
        }
        if (down >= 0 && t - down >= 2.0) { run_power("off"); down = -1; deaf = t + 60; }
        /* switched on by plugging the charger in, and nobody touches it: charge in the dark until a button is pressed */
        if (charge_start && !dark && t - t0 >= 60 && last_key <= t0) { dark = true; screen(false); say("only charging: screen off"); }
        if (dark && last_key > t0) { dark = false; screen(true); }
        if (last_key > t0) charge_start = false;
        if (t >= next) {
            next = t + 2;
            slot_tick(boot_disk);
            if (count_inputs() != in_entries) open_inputs();
        }
        if (t >= next_bat) { next_bat = t + 10; battery_tick(); }
    }
}

int main(int argc, char **argv) {
    const char *r = getenv("KBSYS_ROOT"), *c = argc > 1 ? argv[1] : "", *a = argc > 2 ? argv[2] : NULL;
    if (r) R = r;
    if (!strcmp(c, "daemon")) { daemon_main(); return 0; }
    if (!strcmp(c, "brightness")) {
        if (a) return level_set(to_level(atoi(a))) ? 0 : 1;
        int v = level_get();
        if (v < 0) return 1;
        printf("%d\n", (v * 100 + 127) / 255);
        return 0;
    }
    if (!strcmp(c, "screen") && a) { screen(!strcmp(a, "on")); return 0; }
    if (!strcmp(c, "message") && a) return message(a);
    if (!strcmp(c, "dirty") && a) return dirty(a);
    fprintf(stderr, "usage: kbsys daemon | brightness [N] | screen on|off | message TEXT | dirty DEVICE\n");
    return 2;
}

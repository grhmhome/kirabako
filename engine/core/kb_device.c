/* Handheld device services (see kb_device.h). POSIX; inert unless KIRABAKO_DEVICE_MODEL is set. */
#define _DEFAULT_SOURCE
#define _DARWIN_C_SOURCE
#include "kirabako/kb_device.h"
#include "kirabako/kb_debug.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifndef _WIN32
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <sys/socket.h>
#endif

static struct {
    bool loaded, present;
    char model[40], sysfs[256], frontend[24], flag[512];
    char cmd_sleep[256], cmd_off[256], cmd_reboot[256], cmd_bright[256], cmd_bright_get[256], cmd_clock[256];
    bool own_system;
    char home_key[8];
    char cpu_games[24], cpu_menus[24];
    int  brightness;          /* last set value, -1 unknown */
    char last_cmd[320];
} D;

static void env_copy(char *dst, size_t cap, const char *name, const char *dflt) {
    const char *v = getenv(name);
    snprintf(dst, cap, "%s", v && *v ? v : dflt);
}

void kb_device_reset(void) {
    memset(&D, 0, sizeof D);
    D.loaded = true;
    env_copy(D.model, sizeof D.model, "KIRABAKO_DEVICE_MODEL", "");
    D.present = D.model[0] != '\0';
    env_copy(D.sysfs, sizeof D.sysfs, "KIRABAKO_SYSFS", "/sys");
    env_copy(D.cmd_sleep, sizeof D.cmd_sleep, "KIRABAKO_CMD_SLEEP", "");
    env_copy(D.cmd_off, sizeof D.cmd_off, "KIRABAKO_CMD_POWEROFF", "");
    env_copy(D.cmd_reboot, sizeof D.cmd_reboot, "KIRABAKO_CMD_REBOOT", "");
    env_copy(D.cmd_bright, sizeof D.cmd_bright, "KIRABAKO_CMD_BRIGHTNESS", "");
    env_copy(D.cmd_bright_get, sizeof D.cmd_bright_get, "KIRABAKO_CMD_BRIGHTNESS_GET", "");
    env_copy(D.cmd_clock, sizeof D.cmd_clock, "KIRABAKO_CMD_SETCLOCK", "");
    env_copy(D.cpu_games, sizeof D.cpu_games, "KIRABAKO_CPU_GAMES", "");
    env_copy(D.cpu_menus, sizeof D.cpu_menus, "KIRABAKO_CPU_MENUS", "");
    char own[8];
    env_copy(own, sizeof own, "KIRABAKO_SYSTEM_KEYS", "");
    D.own_system = D.present && !strcmp(own, "1");
    env_copy(D.home_key, sizeof D.home_key, "KIRABAKO_HOME_KEY", "MENU");
    env_copy(D.frontend, sizeof D.frontend, "KIRABAKO_FRONTEND_NAME", "");
    env_copy(D.flag, sizeof D.flag, "KIRABAKO_FRONTEND_FLAG", "");
    D.brightness = -1;
}

static void ensure(void) { if (!D.loaded) kb_device_reset(); }
bool kb_device_present(void) { ensure(); return D.present; }
const char *kb_device_last_command(void) { return D.last_cmd; }

static bool read_line(const char *path, char *out, size_t cap) {
    FILE *f = fopen(path, "r");
    if (!f) return false;
    bool ok = fgets(out, (int)cap, f) != NULL;
    fclose(f);
    if (!ok) return false;
    size_t n = strlen(out);
    while (n && (out[n - 1] == '\n' || out[n - 1] == '\r' || out[n - 1] == ' ')) out[--n] = '\0';
    return true;
}

static bool read_int(const char *path, long *v) {
    char b[64];
    if (!read_line(path, b, sizeof b)) return false;
    char *e;
    long x = strtol(b, &e, 10);
    if (e == b) return false;
    *v = x;
    return true;
}

/* first backlight device: brightness and max_brightness paths */
static bool backlight(char *cur, size_t ccap, char *max, size_t mcap) {
    char dir[300];
    snprintf(dir, sizeof dir, "%s/class/backlight", D.sysfs);
    DIR *d = opendir(dir);
    if (!d) return false;
    struct dirent *e;
    bool found = false;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        snprintf(cur, ccap, "%.280s/%.60s/brightness", dir, e->d_name);
        snprintf(max, mcap, "%.280s/%.60s/max_brightness", dir, e->d_name);
        long a, b;
        if (read_int(cur, &a) && read_int(max, &b) && b > 0) { found = true; break; }
    }
    closedir(d);
    return found;
}

static void battery(kb_device_info *o) {
    char dir[300];
    snprintf(dir, sizeof dir, "%s/class/power_supply", D.sysfs);
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char p[600], b[64];
        snprintf(p, sizeof p, "%.280s/%.60s/type", dir, e->d_name);
        if (!read_line(p, b, sizeof b) || strcmp(b, "Battery")) continue;
        long cap;
        snprintf(p, sizeof p, "%.280s/%.60s/capacity", dir, e->d_name);
        if (!read_int(p, &cap)) continue;
        o->has_battery = true;
        o->battery_pct = cap < 0 ? 0 : cap > 100 ? 100 : (int)cap;
        snprintf(p, sizeof p, "%.280s/%.60s/status", dir, e->d_name);
        if (read_line(p, b, sizeof b)) { o->charging = !strcmp(b, "Charging"); o->battery_full = !strcmp(b, "Full"); }
        break;
    }
    closedir(d);
}

static void wifi(kb_device_info *o) {
    char dir[300], p[400], b[32];
    snprintf(dir, sizeof dir, "%s/class/net", D.sysfs);
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    char ifname[64] = "";
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        snprintf(p, sizeof p, "%.280s/%.60s/wireless", dir, e->d_name);
        DIR *w = opendir(p);
        if (w || !strncmp(e->d_name, "wlan", 4)) {
            if (w) closedir(w);
            snprintf(ifname, sizeof ifname, "%.60s", e->d_name);
            break;
        }
    }
    closedir(d);
    if (!ifname[0]) return;
    o->wifi_present = true;
    snprintf(p, sizeof p, "%.280s/%.60s/operstate", dir, ifname);
    o->wifi_up = read_line(p, b, sizeof b) && !strcmp(b, "up");
    if (!o->wifi_up) return;
#ifndef _WIN32   /* (no handheld runs Windows; the tests feed this file made-up folders) */
    struct ifaddrs *ifa = NULL;
    if (getifaddrs(&ifa) != 0) return;
    for (struct ifaddrs *a = ifa; a; a = a->ifa_next) {
        if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET || strcmp(a->ifa_name, ifname)) continue;
        inet_ntop(AF_INET, &((struct sockaddr_in *)(void *)a->ifa_addr)->sin_addr, o->wifi_ip, sizeof o->wifi_ip);
        break;
    }
    freeifaddrs(ifa);
#endif
}

void kb_device_query(kb_device_info *o) {
    ensure();
    memset(o, 0, sizeof *o);
    if (!D.present) return;
    o->present = true;
    snprintf(o->model, sizeof o->model, "%s", D.model);
    battery(o);
    char cur[400], max[400];
    bool bl = backlight(cur, sizeof cur, max, sizeof max);
    o->has_brightness = D.cmd_bright[0] || bl;
    if (D.brightness < 0 && D.cmd_bright_get[0]) {   /* ask the system once, e.g. "knulli-brightness" prints 0..100 */
        FILE *p = popen(D.cmd_bright_get, "r");
        if (p) {
            int v;
            if (fscanf(p, "%d", &v) == 1 && v >= 0 && v <= 100) D.brightness = v;
            pclose(p);
        }
    }
    if (D.brightness >= 0) o->brightness_pct = D.brightness;
    else if (bl) {
        long a = 0, b = 1;
        read_int(cur, &a); read_int(max, &b);
        o->brightness_pct = b > 0 ? (int)((a * 100 + b / 2) / b) : 0;
        D.brightness = o->brightness_pct;
    } else o->brightness_pct = 50;
    o->can_sleep = D.cmd_sleep[0] != '\0';
    o->can_poweroff = D.cmd_off[0] != '\0';
    o->can_reboot = D.cmd_reboot[0] != '\0';
    o->own_system = D.own_system;
    snprintf(o->home_key, sizeof o->home_key, "%s", D.home_key);
    o->can_switch_frontend = D.frontend[0] && D.flag[0];
    snprintf(o->frontend_name, sizeof o->frontend_name, "%s", D.frontend);
    wifi(o);
}

static bool run(const char *cmd) {
    snprintf(D.last_cmd, sizeof D.last_cmd, "%s", cmd);
    kb_log(KB_LOG_INFO, "device: %s", cmd);
    int r = system(cmd);
    return r == 0;
}

bool kb_device_set_brightness(int pct) {
    ensure();
    if (!D.present) return false;
    if (pct < 1) pct = 1;
    if (pct > 100) pct = 100;
    D.brightness = pct;
    if (D.cmd_bright[0]) {
        char c[300];
        const char *pc = strstr(D.cmd_bright, "%d");
        if (pc && !strchr(pc + 2, '%')) snprintf(c, sizeof c, "%.*s%d%s", (int)(pc - D.cmd_bright), D.cmd_bright, pct, pc + 2);
        else snprintf(c, sizeof c, "%s %d", D.cmd_bright, pct);
        return run(c);
    }
    char cur[400], max[400];
    if (!backlight(cur, sizeof cur, max, sizeof max)) return false;
    long m = 0;
    read_int(max, &m);
    FILE *f = fopen(cur, "w");
    if (!f) return false;
    fprintf(f, "%ld\n", (m * pct + 50) / 100);
    snprintf(D.last_cmd, sizeof D.last_cmd, "write %.300s", cur);
    return fclose(f) == 0;
}

/* The kernel chooses the speed by how busy the processor was lately. A game that is busy for ten of every sixteen
 * milliseconds looks like one that could do with a slower processor, and then misses pictures. */
void kb_device_game_speed(bool game) {
    ensure();
    if (!D.present || !D.cpu_games[0] || !D.cpu_menus[0]) return;
    char dir[300];
    if (snprintf(dir, sizeof dir, "%s/devices/system/cpu/cpufreq", D.sysfs) >= (int)sizeof dir) return;
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        char p[640];
        if (strncmp(e->d_name, "policy", 6) || snprintf(p, sizeof p, "%s/%s/scaling_governor", dir, e->d_name) >= (int)sizeof p) continue;
        FILE *f = fopen(p, "w");
        if (!f) continue;
        fputs(game ? D.cpu_games : D.cpu_menus, f);
        if (fclose(f) != 0) kb_log(KB_LOG_WARN, "the processor's speed could not be set");
    }
    closedir(d);
}

bool kb_device_sleep(void) { ensure(); return D.present && D.cmd_sleep[0] && run(D.cmd_sleep); }
bool kb_device_poweroff(void) { ensure(); return D.present && D.cmd_off[0] && run(D.cmd_off); }
bool kb_device_reboot(void) { ensure(); return D.present && D.cmd_reboot[0] && run(D.cmd_reboot); }

bool kb_device_request_frontend(void) {
    ensure();
    if (!D.present || !D.flag[0] || !D.frontend[0]) return false;
    FILE *f = fopen(D.flag, "w");
    if (!f) return false;
    fputs("frontend\n", f);
    snprintf(D.last_cmd, sizeof D.last_cmd, "flag %.300s", D.flag);
    return fclose(f) == 0;
}

/* ------------------------------------------------------------------ date and time */
int kb_clock_days(int y, int m) {
    static const int d[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (m < 1 || m > 12) return 0;
    return m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0) ? 29 : d[m - 1];
}

int kb_clock_weekday(int y, int m, int d) {   /* Sakamoto */
    static const int t[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    if (m < 1 || m > 12) return 0;
    if (m < 3) y--;
    return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}

static bool clock_valid(const kb_clock *c) {
    return c->year >= 2025 && c->year <= 2099 && c->month >= 1 && c->month <= 12 && c->day >= 1 &&
           c->day <= kb_clock_days(c->year, c->month) && c->hour >= 0 && c->hour <= 23 && c->minute >= 0 && c->minute <= 59;
}

bool kb_clock_get(kb_clock *out) {
    memset(out, 0, sizeof *out);
    const char *fake = getenv("KIRABAKO_FAKE_TIME");
    if (fake && *fake) {
        if (sscanf(fake, "%d-%d-%d %d:%d", &out->year, &out->month, &out->day, &out->hour, &out->minute) != 5) return false;
        return clock_valid(out);
    }
    time_t t = time(NULL);
    struct tm *tm = localtime(&t);
    if (!tm) return false;
    out->year = tm->tm_year + 1900; out->month = tm->tm_mon + 1; out->day = tm->tm_mday;
    out->hour = tm->tm_hour; out->minute = tm->tm_min;
    return clock_valid(out);
}

bool kb_clock_can_set(void) { ensure(); return D.present && D.cmd_clock[0]; }

bool kb_clock_set(const kb_clock *c) {
    if (!kb_clock_can_set() || !clock_valid(c)) return false;
    char cmd[320];
    snprintf(cmd, sizeof cmd, "%s '%04d-%02d-%02d %02d:%02d'", D.cmd_clock, c->year, c->month, c->day, c->hour, c->minute);
    return run(cmd);
}

void kb_clock_text(const kb_clock *c, bool h24, char *out, size_t cap) {
    if (!c) snprintf(out, cap, "--:--");
    else if (h24) snprintf(out, cap, "%02d:%02d", c->hour, c->minute);
    else snprintf(out, cap, "%d:%02d %s", c->hour % 12 ? c->hour % 12 : 12, c->minute, c->hour < 12 ? "AM" : "PM");
}

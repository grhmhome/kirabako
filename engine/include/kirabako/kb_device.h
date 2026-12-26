/* Kirabako — handheld device services: battery, screen brightness, sleep, power, Wi-Fi status.
 *
 * Everything here is optional. On a desktop (simulator, tests) kb_device_present() is false and the
 * OS hides these settings. On a handheld the launcher configures it through environment variables,
 * so the same binary works on any Linux base system that offers the usual sysfs files and commands:
 *
 *   KIRABAKO_DEVICE_MODEL        "Anbernic RG CubeXX"        (presence of this turns the services on)
 *   KIRABAKO_SYSFS               sysfs root, default /sys     (tests point this at a fake tree)
 *   KIRABAKO_CMD_SLEEP           e.g. "knulli-suspend"        (blocks until the device wakes up)
 *   KIRABAKO_CMD_POWEROFF        e.g. "knulli-shutdown -s"
 *   KIRABAKO_CMD_REBOOT          e.g. "knulli-shutdown -r"
 *   KIRABAKO_CMD_BRIGHTNESS      e.g. "knulli-brightness %d"  (%d = 1..100); if unset, sysfs backlight
 *   KIRABAKO_CMD_BRIGHTNESS_GET  e.g. "knulli-brightness"     (prints the current 0..100)
 *   KIRABAKO_CMD_SETCLOCK        sets date and time; run with "YYYY-MM-DD HH:MM" as its last argument
 *   KIRABAKO_SYSTEM_KEYS         "1": nothing else on this system handles the volume and MENU keys, so Kirabako does
 *                                (and it remembers the brightness)
 *   KIRABAKO_HOME_KEY           what is printed on that MENU button (default "MENU"; the Kirabako handheld: "HOME")
 *   KIRABAKO_CPU_GAMES           the kernel's cpufreq governor while a game runs, e.g. "performance"
 *   KIRABAKO_CPU_MENUS           ... and the rest of the time, e.g. "schedutil" (both must be set, or nothing is changed)
 *   KIRABAKO_FAKE_TIME           "YYYY-MM-DD HH:MM" or "unknown" instead of the real time (tests, screenshots)
 *   KIRABAKO_FRONTEND_NAME       e.g. "KNULLI"   name of the system's own menu that Kirabako can hand over to
 *   KIRABAKO_FRONTEND_FLAG       file to create before quitting so the launcher starts that menu instead
 */
#ifndef KIRABAKO_KB_DEVICE_H
#define KIRABAKO_KB_DEVICE_H

#include "kb_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct kb_device_info {
    bool present;
    char model[40];
    bool has_battery;
    int  battery_pct;          /* 0..100 */
    bool charging, battery_full;
    bool has_brightness;
    int  brightness_pct;       /* 1..100 (last value set or read) */
    bool can_sleep, can_poweroff, can_reboot, can_switch_frontend;
    char frontend_name[24];
    char home_key[8];         /* what is printed on that MENU button: KIRABAKO_HOME_KEY, "MENU" unless told */
    bool own_system;           /* the whole system is Kirabako: volume, MENU and brightness are its job */
    bool wifi_present, wifi_up;
    char wifi_ip[48];          /* "" if none */
} kb_device_info;

/* Re-read the environment (call once at start-up; tests call it after changing variables). */
void kb_device_reset(void);
bool kb_device_present(void);
/* Fresh readings (cheap: a few small sysfs reads; call at most a few times per second). */
void kb_device_query(kb_device_info *out);
bool kb_device_set_brightness(int pct);
/* These run the configured command. Sleep returns after the device wakes up. */
/* A game starts / has ended: switches the processor between KIRABAKO_CPU_GAMES and KIRABAKO_CPU_MENUS. */
void kb_device_game_speed(bool game);
bool kb_device_sleep(void);
bool kb_device_poweroff(void);
bool kb_device_reboot(void);
/* Create the frontend flag file; the caller then quits so the launcher can start the other menu. */
bool kb_device_request_frontend(void);
/* ---- date and time (every host; local time) ---- */
typedef struct kb_clock { int year, month, day, hour, minute; } kb_clock;   /* month and day from 1 */
/* false when the console does not know the time: a clock that was never set starts in 1970 or 2000 */
bool kb_clock_get(kb_clock *out);
bool kb_clock_can_set(void);
bool kb_clock_set(const kb_clock *c);          /* false for a date that does not exist */
int  kb_clock_days(int year, int month);       /* days in a month */
int  kb_clock_weekday(int year, int month, int day);   /* 0 = Sunday */
/* "10:35 PM" or "22:35"; "--:--" for NULL */
void kb_clock_text(const kb_clock *c, bool h24, char *out, size_t cap);
/* For tests: the last command line that was (or would have been) run. */
const char *kb_device_last_command(void);

#ifdef __cplusplus
}
#endif
#endif

/* Kirabako Studio: how fast a game will run on a console. The Studio times each screen of the game as it plays on
 * this computer; a console's three speed numbers (runtime/kb_mark.c: the same fixed jobs, timed there) turn that into
 * an estimate of a frame there. The numbers of the consoles start as guesses from what is
 * known of their processors, and say so, until the ones measured on the console itself are typed in: they are kept in
 * a file of the person's own (<projects folder>/device-speeds.txt), not in the project. */
#ifndef ST_PERF_H
#define ST_PERF_H
#include <stdbool.h>
#include <stddef.h>

#include "st_play.h"

/* the first is the one the Studio starts with: Kirabako's own handheld (Raspberry Pi Compute Module 0), the slowest
 * console Kirabako is made for. A game that is fast enough there is fast enough on all of them. */
typedef enum { ST_DEV_KIRABAKO, ST_DEV_CUBEXX, ST_DEV_PI3, ST_DEV_HERE, ST_DEV_COUNT } st_device_id;
typedef struct st_device {
    char id[12], name[28];
    double logic, drawing, screen;      /* milliseconds each of kb_speed_mark's jobs takes there */
    bool measured;                      /* typed in from the console's benchmark (this computer: always) */
} st_device;
typedef struct st_devices { bool ready; st_device d[ST_DEV_COUNT]; } st_devices;

/* the guesses, this computer's own numbers (measured now: about a tenth of a second) and the file's, if there is one */
void st_devices_load(st_devices *v, const char *projects_dir);
bool st_devices_save(const st_devices *v, const char *projects_dir);
void st_device_guess(st_device *d, int which);       /* back to the guess */

#define ST_FRAME_MS (1000.0 / 60.0)
#define ST_SCREENFUL (240.0 * 240.0)
/* milliseconds a frame would take on device `which`: its logic, its drawing, and showing it */
double st_perf_frame(const st_devices *v, int which, double update_ms, double draw_ms);
double st_perf_average(const st_devices *v, int which, const st_play_cost *c);
double st_perf_worst(const st_devices *v, int which, const st_play_cost *c);

/* what to do about a screen: the worst first. serious: the game will slow down because of it */
#define ST_PERF_ADVICE 6
typedef struct st_advice { bool serious; char text[320]; } st_advice;
int  st_perf_advice(const st_devices *v, int which, const st_play_cost *c, st_advice *out, int max);
#endif

/* Kirabako OS — measuring how fast software runs on this machine (developer mode's BENCHMARK page,
 * `kirabako --bench` on handhelds, and kirabako-bench on desktops).
 *
 * A run plays the software for a number of frames with fixed input (no input for cartridges, so their title or
 * attract mode plays) and times update + draw of each frame. Copying the picture to the display comes on top.
 * Running changes engine state (palette, sounds, 3D settings): callers restore their own afterwards. */
#ifndef KIRABAKO_OS_BENCH_H
#define KIRABAKO_OS_BENCH_H

#include "kirabako/kirabako.h"

#include <stdio.h>

typedef struct os_bench_result {
    char   name[40];
    int    frames;
    double avg_ms, worst_ms;
    bool   ok;
    char   error[80];
} os_bench_result;

double os_bench_now_ms(void);
/* the heavy built-in titles worth measuring (3D and full-screen effects); fills idx[], returns how many */
int    os_bench_builtin_list(int *idx, int max);
bool   os_bench_builtin(int builtin_index, int frames, os_bench_result *out);
bool   os_bench_cartridge(const char *path, int frames, os_bench_result *out);
/* Everything, printed to `out`: the heavy built-in titles, every Lua cartridge in the ':'-separated games
 * folders, and the cost of copying a frame to a 720 × 720 32-bit framebuffer (the RG CubeXX's screen).
 * Used by `kirabako --bench` on handhelds and kirabako-bench on desktops. */
void   os_bench_run_all(const char *games_dirs, int frames, FILE *out);
/* the three numbers Kirabako Studio's performance meter asks for (Play, Performance): how fast this machine is */
void   os_bench_speed(char *buf, size_t cap);
/* one line for logs and terminals: "Comet Circuit   avg  9.81 ms  worst 14.20 ms  ~60 FPS" */
void   os_bench_format(const os_bench_result *r, char *buf, size_t cap);

#endif

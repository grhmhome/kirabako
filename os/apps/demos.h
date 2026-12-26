/* Kirabako built-in demos and games (each returns a kb_app; state is static inside its module). */
#ifndef KIRABAKO_DEMOS_H
#define KIRABAKO_DEMOS_H
#include "kirabako/kirabako.h"

kb_app os_app_plasma(void);
kb_app os_app_tunnel(void);
kb_app os_app_teapot(void);
kb_app os_app_rings(void);
kb_app os_app_blockfall(void);
kb_app os_app_mochi_quest(void);
kb_app os_app_deep_delve(void);
kb_app os_app_bunker9(void);

/* Test hooks (used by tests/test_games.c; not part of the SDK). */
void blockfall_debug(int *score, int *lines, bool *over);
void blockfall_debug_fill_row(int row, int gap_x);
bool blockfall_debug_paused(void);
void star_debug(int *score, int *misses, bool *over, bool *paused);
void star_debug_drop(bool heart);                      /* a star (or a heart) about to reach the basket line, far from it */
void quest_debug_hurt(int hearts);
void quest_debug(int *scr, float *px, float *py, int *hp, bool *key, bool *won);
void quest_debug_teleport(int scr, float px, float py, int dir);
void delve_debug(int *x, int *z, int *dir, int *hp, bool *won, bool *dead);
void delve_debug_set(int x, int z, int dir, bool key, bool gem);
int  delve_debug_alive(void);
void delve_debug_god(void);
int  delve_debug_depth(void);
void bunker_debug(float *x, float *z, float *ang, int *hp, int *ammo, int *kills, bool *won, bool *dead);
void bunker_debug_set(float x, float z, float ang, bool key);
void bunker_debug_god(void);
bool bunker_debug_fits(float x, float z);
void bunker_debug_kill(void);

#endif

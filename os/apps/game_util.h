/* Shared helpers for the built-in games (not part of the public SDK yet). */
#ifndef KIRABAKO_GAME_UTIL_H
#define KIRABAKO_GAME_UTIL_H
#include "kirabako/kirabako.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* xorshift RNG */
typedef struct gu_rng { uint32_t s; } gu_rng;
uint32_t gu_rand(gu_rng *r);
int      gu_range(gu_rng *r, int lo, int hi);   /* inclusive */
float    gu_frand(gu_rng *r);                   /* 0..1 */

/* Procedural textures (indices only). Each returns a new surface or NULL. */
kb_surface *gu_tex_bricks(int w, int h, kb_color brick, kb_color mortar, kb_color light, uint32_t seed);
kb_surface *gu_tex_noise(int w, int h, kb_color lo, kb_color hi, uint32_t seed);
kb_surface *gu_tex_tiles(int w, int h, kb_color tile, kb_color edge, kb_color light);
kb_surface *gu_tex_panel(int w, int h, kb_color base, kb_color rivet, kb_color seam);
kb_surface *gu_tex_door(int w, int h, kb_color wood, kb_color band, kb_color dark);

/* Begin drawing into a fresh transparent sprite surface; end restores the screen target. */
kb_surface *gu_canvas_begin(int w, int h);
void        gu_canvas_end(void);

/* Grid worlds: map is w*h chars, row-major, z rows going "south". A wall face is emitted on every side
 * of a cell for which is_wall(c) that touches a cell for which is_open(c) (call once per wall texture).
 * Cell (x, z) spans [x, x+1] × [z, z+1]; walls go from y=0 to y=height. */
typedef bool (*gu_cell_pred)(char c);
kb3d_mesh *gu_grid_walls(const char *map, int w, int h, gu_cell_pred is_wall, gu_cell_pred is_open, float height);
/* Grid line of sight between two world points (x, z); blocked by cells where is_wall(c). */
bool gu_grid_los(const char *map, int w, int h, gu_cell_pred is_wall, float x0, float z0, float x1, float z1);

/* Little chiptune helper: plays a looping note list on the music bus, one note per `frames`. 0 = rest. */
typedef struct gu_tune { kb_sound *notes[16]; const uint8_t *seq; int len, pos, timer, frames; bool on; } gu_tune;
void gu_tune_init(gu_tune *t, const float *freqs, int nfreq, kb_wave wave, float dur, float vol, const uint8_t *seq, int len, int frames);
void gu_tune_tick(gu_tune *t);
void gu_tune_free(gu_tune *t);

/* Small numbers kept between sessions (best scores, play counts) in "scores.txt" in the console's data folder,
 * one "key=number" line each. Without a data folder (tests) reads give 0 and writes do nothing. */
int  gu_record_get(const char *key);
void gu_record_set(const char *key, int value);
/* A different random seed each time a game is opened: `base` mixed with how often it was played. */
uint32_t gu_seed(const char *key, uint32_t base);

/* HUD: hearts (filled/empty) with the built-in heart glyph. */
void gu_hearts(int x, int y, int have, int max, kb_color full, kb_color empty);

#endif

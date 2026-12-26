/* Kirabako — 2D game framework: sprite sheets, animation, tilemaps, collision, particles, random
 * numbers and screen transitions. Plain C, used directly by native software and wrapped by the Lua
 * runtime (docs/LUA_API.md). Everything draws through kb_gfx2d, so the five-colour rule holds. */
#ifndef KIRABAKO_KB_GAME_H
#define KIRABAKO_KB_GAME_H

#include "kb_surface.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ sprite sheets */
/* A picture cut into equal cells, numbered left to right, top to bottom from 0. */
typedef struct kb_sheet {
    kb_surface *image;
    int  cell_w, cell_h, cols, rows;
    bool owns_image;
} kb_sheet;

/* NULL if the cell size is not 1..256 or does not fit the image at least once. With take_ownership the
 * sheet destroys the image with itself. */
kb_sheet *kb_sheet_create(kb_surface *image, int cell_w, int cell_h, bool take_ownership);
void      kb_sheet_destroy(kb_sheet *s);
int       kb_sheet_count(const kb_sheet *s);
/* Draw cell n (w×h cells starting there, for big sprites) at x,y. Out-of-range n draws nothing. */
void      kb_spr(const kb_sheet *s, int n, int x, int y, int flip);
void      kb_spr_ex(const kb_sheet *s, int n, int x, int y, int w_cells, int h_cells, int flip);

/* ------------------------------------------------------------------ animation */
#define KB_ANIM_MAX_FRAMES 64
typedef struct kb_anim {
    int16_t frames[KB_ANIM_MAX_FRAMES];
    int     nframes;
    int     ticks_per_frame;   /* ≥ 1 */
    bool    loop;
    int     tick;              /* ticks into the current frame */
    int     index;             /* current position in frames[] */
    bool    done;              /* a non-looping animation reached its last frame */
} kb_anim;

/* false if nframes is not 1..KB_ANIM_MAX_FRAMES or ticks_per_frame < 1. */
bool kb_anim_init(kb_anim *a, const int *frames, int nframes, int ticks_per_frame, bool loop);
void kb_anim_update(kb_anim *a);    /* call once per update tick */
int  kb_anim_frame(const kb_anim *a);
void kb_anim_reset(kb_anim *a);

/* ------------------------------------------------------------------ tilemaps */
#define KB_TILEMAP_MAX_DIM   1024
#define KB_TILEMAP_MAX_TILE  1023        /* tile values 0..1023; -1 = empty */
typedef struct kb_tilemap {
    int      w, h;                       /* in cells */
    int      tile_w, tile_h;             /* cell size in pixels */
    int16_t *cells;
    uint8_t  solid[(KB_TILEMAP_MAX_TILE + 1) / 8];
    int16_t *looks;                      /* what each tile is drawn as (NULL: as itself); see kb_tilemap_show */
} kb_tilemap;

kb_tilemap *kb_tilemap_create(int w, int h, int tile_w, int tile_h);   /* filled with -1 */
/* CSV: one row per line, comma-separated integers (-1 or empty field = empty). Rows may differ in length;
 * the map is as wide as the longest. Blank lines and lines starting with '#' are skipped. */
kb_tilemap *kb_tilemap_load_csv(const char *text, size_t len, int tile_w, int tile_h, char *err, size_t errlen);
void        kb_tilemap_destroy(kb_tilemap *m);
int         kb_tilemap_get(const kb_tilemap *m, int cx, int cy);        /* -1 outside the map */
void        kb_tilemap_set(kb_tilemap *m, int cx, int cy, int tile);    /* ignored outside / invalid */
void        kb_tilemap_set_solid(kb_tilemap *m, int tile, bool solid);
bool        kb_tilemap_tile_solid(const kb_tilemap *m, int tile);
/* Every cell with `tile` is drawn as tile `as` from now on (-1: not at all; itself: as before): animated tiles.
 * The cells keep their number, so what is solid does not change. */
void        kb_tilemap_show(kb_tilemap *m, int tile, int as);
/* Draw cells (cx,cy,cw,ch) with their top-left at x,y. Empty cells are skipped. */
void        kb_tilemap_draw(const kb_tilemap *m, const kb_sheet *s, int cx, int cy, int cw, int ch, int x, int y);

/* ------------------------------------------------------------------ collision */
bool kb_overlap(float ax, float ay, float aw, float ah, float bx, float by, float bw, float bh);
bool kb_circles_overlap(float ax, float ay, float ar, float bx, float by, float br);
bool kb_point_in_rect(float px, float py, float x, float y, float w, float h);
/* Is the map pixel solid (outside the map counts as solid when edges_solid)? */
bool kb_map_solid_at(const kb_tilemap *m, float px, float py, bool edges_solid);
/* Does the box (x,y,w,h in map pixels) touch any solid tile? */
bool kb_map_box_hits(const kb_tilemap *m, float x, float y, float w, float h, bool edges_solid);
/* Move a box by (dx,dy) through the map: X first then Y, stopping flush against solid tiles. *x,*y are
 * updated; hit_x / hit_y (optional) report which axes were blocked. A box that already overlaps solid
 * tiles moves freely out of them rather than getting stuck. */
void kb_map_move(const kb_tilemap *m, float *x, float *y, float w, float h, float dx, float dy,
                 bool edges_solid, bool *hit_x, bool *hit_y);

/* ------------------------------------------------------------------ random numbers */
/* xorshift128+ — deterministic for a given seed on every platform. */
typedef struct kb_rng { uint64_t s[2]; } kb_rng;
void     kb_rng_seed(kb_rng *r, uint64_t seed);
uint32_t kb_rng_u32(kb_rng *r);
double   kb_rng_float(kb_rng *r);                 /* [0, 1) */
int      kb_rng_range(kb_rng *r, int lo, int hi); /* inclusive; lo..hi in either order */

/* ------------------------------------------------------------------ particles */
typedef struct kb_particle {
    float   x, y, vx, vy;
    float   gravity, drag;
    int16_t life, max_life;
    uint8_t size, ncolors;
    uint8_t colors[4];      /* shown in order over the particle's life */
} kb_particle;

typedef struct kb_particle_cfg {
    float   angle, spread;           /* radians: direction (0 = right, π/2 = down) and ± spread */
    float   speed_min, speed_max;    /* pixels per tick */
    float   gravity;                 /* added to vy each tick */
    float   drag;                    /* velocity multiplied by (1 - drag) each tick, 0..1 */
    int     life_min, life_max;      /* ticks */
    int     size;                    /* 1 = pixel, n = n×n square, 1..8 */
    uint8_t colors[4];
    int     ncolors;                 /* 1..4 */
    float   jitter;                  /* random spawn offset ± pixels */
} kb_particle_cfg;

kb_particle_cfg kb_particle_cfg_default(void);   /* white sparks in all directions */

typedef struct kb_particles {
    kb_particle *p;
    int          count, max;
    kb_rng       rng;
    const kb_sheet *sheet;       /* drawn as this sheet's cells 0..frames-1 over each one's life (NULL: squares) */
    int          frames;
} kb_particles;

kb_particles *kb_particles_create(int max, uint64_t seed);   /* max 1..8192 */
void          kb_particles_destroy(kb_particles *ps);
/* Spawns up to count particles (fewer when full). Returns how many were spawned. Invalid colours in cfg
 * make it spawn nothing (logged as a palette violation). */
int           kb_particles_emit(kb_particles *ps, float x, float y, int count, const kb_particle_cfg *cfg);
void          kb_particles_update(kb_particles *ps);
void          kb_particles_draw(const kb_particles *ps);
void          kb_particles_clear(kb_particles *ps);
/* Draw every particle as a picture from now on: the sheet's cells 0..frames-1, one after another over its life,
 * centred on it (NULL: coloured squares again). The sheet must outlive the particles. */
void          kb_particles_sheet(kb_particles *ps, const kb_sheet *sheet, int frames);

/* ------------------------------------------------------------------ transitions */
typedef enum kb_transition_kind { KB_TRANS_NONE = 0, KB_TRANS_DITHER, KB_TRANS_WIPE, KB_TRANS_IRIS } kb_transition_kind;
/* Cover the screen to amount t (0 = nothing, 1 = fully covered) with colour c. */
void kb_transition_draw(kb_transition_kind kind, float t, kb_color c);
kb_transition_kind kb_transition_from_name(const char *name);   /* "none", "dither", "wipe", "iris"; -1 if unknown */

#ifdef __cplusplus
}
#endif
#endif

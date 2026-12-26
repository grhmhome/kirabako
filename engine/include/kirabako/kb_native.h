/* Kirabako — native (compiled C) cartridges.
 *
 * A native cartridge is a shared library (.so on Linux, .dylib on macOS) built for one machine. It does
 * NOT link against the engine: everything it may call arrives in a kb_native_api table, so one cartridge
 * keeps working across engine updates that keep the same ABI number.
 *
 * Native code runs with the same rights as the console software itself. It is NOT sandboxed. Consoles
 * run native cartridges out of the box, like Lua ones; the user can turn them off (developer mode →
 * Cartridges, --no-native, or KIRABAKO_ALLOW_NATIVE=0). Lua cartridges are the sandboxed choice.
 *
 * A cartridge exports exactly two functions:
 *
 *     KB_NATIVE_EXPORT int  kirabako_native_abi(void) { return KB_NATIVE_ABI; }
 *     KB_NATIVE_EXPORT bool kirabako_native_start(const kb_native_api *kb, kb_app *app);
 *
 * kirabako_native_start fills *app with the usual init/update/draw/shutdown callbacks (see kb_core.h)
 * and keeps the api pointer for later calls. See sdk/native-template/ for a complete example. */
#ifndef KIRABAKO_KB_NATIVE_H
#define KIRABAKO_KB_NATIVE_H

#include <stddef.h>
#include "kb_types.h"
#include "kb_surface.h"
#include "kb_palette.h"
#include "kb_input.h"
#include "kb_audio.h"
#include "kb_song.h"
#include "kb_game.h"
#include "kb_hal.h"
#include "kb_core.h"
#include "kb_3d.h"
#include "kb_math.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KB_NATIVE_ABI 1

#if defined(__GNUC__) || defined(__clang__)
#define KB_NATIVE_EXPORT __attribute__((visibility("default")))
#else
#define KB_NATIVE_EXPORT
#endif

typedef struct kb_native_api {
    uint32_t    abi;                 /* KB_NATIVE_ABI */
    uint32_t    size;                /* sizeof(kb_native_api) of the host; later ABIs only append */
    const char *engine_version;      /* "0.1.0" */

    /* ---- drawing (kb_gfx2d.h) ---- */
    void     (*cls)(kb_color c);
    void     (*pset)(int x, int y, kb_color c);
    kb_color (*pget)(int x, int y);
    void     (*line)(int x0, int y0, int x1, int y1, kb_color c);
    void     (*rect)(int x, int y, int w, int h, kb_color c);
    void     (*rectfill)(int x, int y, int w, int h, kb_color c);
    void     (*circ)(int cx, int cy, int r, kb_color c);
    void     (*circfill)(int cx, int cy, int r, kb_color c);
    void     (*trifill)(int x0, int y0, int x1, int y1, int x2, int y2, kb_color c);
    int      (*text)(const char *s, int x, int y, kb_color c);
    int      (*text_scaled)(const char *s, int x, int y, kb_color c, int scale);
    int      (*text_width)(const char *s);
    void     (*camera)(int x, int y);
    void     (*clip)(int x, int y, int w, int h);
    void     (*clip_reset)(void);
    void     (*draw_pal)(kb_color from, kb_color to);
    void     (*draw_pal_reset)(void);
    void     (*fillp)(uint16_t pattern, kb_color alt);
    void     (*fillp_reset)(void);
    uint16_t (*dither_pattern)(int level);
    void     (*target)(kb_surface *s);
    void     (*blit)(const kb_surface *src, int sx, int sy, int sw, int sh, int dx, int dy, int flip);
    void     (*blit_scaled)(const kb_surface *src, int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh, int flip);
    void     (*blit_rotated)(const kb_surface *src, int sx, int sy, int sw, int sh, float cx, float cy, float angle, float scale, int flip);
    kb_surface *(*surface_create)(int w, int h);
    void     (*surface_destroy)(kb_surface *s);

    /* ---- palette ---- */
    void     (*palette_set)(const kb_palette *p);
    kb_palette (*palette_make)(const char *name, uint32_t c0, uint32_t c1, uint32_t c2, uint32_t c3, uint32_t c4);
    const kb_palette *(*theme)(const char *name);          /* NULL if unknown */
    int      (*palette_cycle_add)(int first, int last, int frames_per_step, int dir);
    void     (*palette_cycle_clear)(void);
    void     (*palette_set_backdrop)(kb_color c);

    /* ---- input ---- */
    bool     (*btn)(kb_button b);
    bool     (*btnp)(kb_button b);
    bool     (*btnr)(kb_button b);

    /* ---- audio ---- */
    kb_sound *(*sound_tone)(kb_wave wave, float freq, float duration, float volume);
    kb_sound *(*sound_sweep)(kb_wave wave, float f0, float f1, float duration, float volume);
    void     (*sound_free)(kb_sound *s);
    kb_voice (*play)(const kb_sound *s, kb_bus bus, float volume, float pan, bool loop);
    void     (*stop)(kb_voice v);
    void     (*stop_all)(void);

    /* ---- this cartridge's files (paths relative to the cartridge, e.g. "assets/hero.png") ---- */
    bool        (*read)(const char *path, uint8_t **data, size_t *len);   /* free *data with api->free */
    void        (*free)(void *p);
    kb_surface *(*load_image)(const char *path);                          /* PNG → five-colour surface */
    kb_sound   *(*load_sound)(const char *path);                          /* WAV or OGG */
    void        (*log)(const char *message);
    void        (*quit)(void);                                            /* back to the OS */

    /* ---- framework (kb_game.h) ---- */
    kb_sheet   *(*sheet_create)(kb_surface *image, int cell_w, int cell_h, bool take_ownership);
    void        (*sheet_destroy)(kb_sheet *s);
    void        (*spr)(const kb_sheet *s, int n, int x, int y, int flip);
    void        (*spr_ex)(const kb_sheet *s, int n, int x, int y, int w_cells, int h_cells, int flip);
    bool        (*anim_init)(kb_anim *a, const int *frames, int nframes, int ticks_per_frame, bool loop);
    void        (*anim_update)(kb_anim *a);
    int         (*anim_frame)(const kb_anim *a);
    kb_tilemap *(*tilemap_load)(const char *path, int tile_w, int tile_h);      /* CSV in the cartridge */
    kb_tilemap *(*tilemap_create)(int w, int h, int tile_w, int tile_h);
    void        (*tilemap_destroy)(kb_tilemap *m);
    void        (*tilemap_draw)(const kb_tilemap *m, const kb_sheet *s, int cx, int cy, int cw, int ch, int x, int y);
    void        (*map_move)(const kb_tilemap *m, float *x, float *y, float w, float h, float dx, float dy, bool edges_solid, bool *hit_x, bool *hit_y);
    bool        (*map_box_hits)(const kb_tilemap *m, float x, float y, float w, float h, bool edges_solid);
    kb_particles *(*particles_create)(int max, uint64_t seed);
    void        (*particles_destroy)(kb_particles *ps);
    int         (*particles_emit)(kb_particles *ps, float x, float y, int count, const kb_particle_cfg *cfg);
    void        (*particles_update)(kb_particles *ps);
    void        (*particles_draw)(const kb_particles *ps);
    void        (*transition_draw)(kb_transition_kind kind, float t, kb_color c);

    /* ---- deterministic maths (kb_math.h): use these instead of sinf/cosf so frames match everywhere ---- */
    float       (*sinf_)(float x);
    float       (*cosf_)(float x);
    float       (*atan2f_)(float y, float x);
    double      (*pow_)(double x, double y);

    /* ---- 3D (kb_3d.h) ---- */
    kb_mat4     (*m4_mul)(const kb_mat4 *a, const kb_mat4 *b);
    kb_mat4     (*m4_translate)(float x, float y, float z);
    kb_mat4     (*m4_scale)(float x, float y, float z);
    kb_mat4     (*m4_rotate_x)(float rad);
    kb_mat4     (*m4_rotate_y)(float rad);
    kb_mat4     (*m4_rotate_z)(float rad);
    kb_mat4     (*m4_perspective)(float fovy_rad, float aspect, float znear, float zfar);
    kb_mat4     (*m4_look_at)(kb_vec3 eye, kb_vec3 target, kb_vec3 up);
    kb3d_mesh  *(*mesh_cube)(float size);
    kb3d_mesh  *(*mesh_sphere)(float r, int segments, int rings);
    kb3d_mesh  *(*mesh_torus)(float R, float r, int segments, int sides);
    kb3d_mesh  *(*mesh_plane)(float w, float d, float uv_repeat);
    kb3d_mesh  *(*mesh_teapot)(int tess);
    kb3d_mesh  *(*mesh_load)(const char *path);                                 /* OBJ in the cartridge */
    void        (*mesh_free)(kb3d_mesh *m);
    kb3d_material (*material_ramp)(uint8_t lo, uint8_t hi);
    kb3d_material (*material_textured)(const kb_surface *tex);
    void        (*begin3d)(const kb_mat4 *view, const kb_mat4 *proj);
    void        (*viewport3d)(int x, int y, int w, int h);
    void        (*light3d)(kb_vec3 dir_to_light, float ambient, float diffuse);
    void        (*fog3d)(float start, float end);
    void        (*draw3d)(const kb3d_mesh *m, const kb_mat4 *model, const kb3d_material *mat);
    void        (*billboard3d)(kb_vec3 center, float w, float h, bool anchor_bottom, const kb_surface *spr,
                               int sx, int sy, int sw, int sh, float brightness);
    bool        (*project3d)(kb_vec3 p, float *sx, float *sy, float *depth);

    /* ---- added later in ABI 1: test with KB_NATIVE_HAS(api, name) before calling (an older console
     *      gives a shorter table) ---- */
    /* the cartridge's save (up to KB_NATIVE_SAVE_MAX bytes): the same file a Lua cartridge's kb.save writes */
    bool        (*save_write)(const void *data, size_t len);             /* false: too big, no save folder, disk */
    bool        (*save_read)(uint8_t **data, size_t *len);               /* false: nothing saved; free with api->free */
    /* songs (kb_song.h): notes played by the synthesiser, one song at a time on the music bus */
    kb_song    *(*song_load)(const char *path);                          /* JSON in the cartridge; NULL on error (logged) */
    void        (*song_free)(kb_song *s);                                /* stops it first if it is playing */
    void        (*song_play)(const kb_song *s, float volume, double from_beat);   /* the song must stay loaded while it plays */
    void        (*song_stop)(void);
    bool        (*song_playing)(void);
    double      (*song_beat)(void);                                      /* -1 when none plays */
    void        (*song_mute)(int track, bool mute);                      /* 0-based, for the playing song */
    void        (*song_volume)(float v);
    bool        (*song_jump_marker)(const char *name);
    /* voices and buses */
    bool        (*voice_playing)(kb_voice v);
    void        (*voice_volume)(kb_voice v, float volume);
    void        (*voice_pitch)(kb_voice v, float ratio);                 /* 1.0 = normal */
    void        (*bus_volume)(kb_bus bus, float volume);
} kb_native_api;

#define KB_NATIVE_SAVE_MAX (64 * 1024)
/* True when the console's table has `member` (entries added after the first release of ABI 1). */
#define KB_NATIVE_HAS(api, member) \
    ((api)->size >= offsetof(kb_native_api, member) + sizeof(((kb_native_api *)0)->member))

typedef int  (*kb_native_abi_fn)(void);
typedef bool (*kb_native_start_fn)(const kb_native_api *api, kb_app *app);

/* Host side: check that a shared-library image is for this machine (ELF/Mach-O, CPU, library type).
 * host is kb_cart_host_arch(). Returns false with a reason. */
bool kb_native_check_binary(const uint8_t *data, size_t len, const char *host, char *err, size_t errlen);

#ifdef __cplusplus
}
#endif
#endif

/* Kirabako — the five-colour palette system.
 *
 * The display has exactly KB_PALETTE_SIZE (5) opaque colour slots. Pixels store
 * slot indices; RGB only exists after kb_resolve_argb(). Cycling and animation
 * rearrange or replace the five slots and can never add a sixth colour.
 */
#ifndef KIRABAKO_KW_PALETTE_H
#define KIRABAKO_KW_PALETTE_H

#include "kb_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KB_PALETTE_NAME_MAX 32

typedef struct kb_palette {
    char   name[KB_PALETTE_NAME_MAX];
    kb_rgb colors[KB_PALETTE_SIZE];
} kb_palette;

/* Build a palette from five 0xRRGGBB values. */
kb_palette kb_palette_make(const char *name, uint32_t c0, uint32_t c1, uint32_t c2, uint32_t c3, uint32_t c4);

/* ---- Active display palette (what the console screen shows) ---- */
void              kb_palette_set(const kb_palette *p);
const kb_palette *kb_palette_get(void);
void              kb_palette_set_entry(int slot, kb_rgb rgb);   /* palette animation: replace one slot */
kb_rgb            kb_palette_entry(int slot);

/* Display map: pixel index i is shown using palette slot map[i]. Identity by default.
 * kb_palette_set_map() rejects anything that is not a valid slot index. */
void kb_palette_map_reset(void);
bool kb_palette_set_map(const uint8_t map[KB_PALETTE_SIZE]);
void kb_palette_get_map(uint8_t map[KB_PALETTE_SIZE]);
/* Rotate map entries first..last by one step (dir > 0 forward, < 0 backward). */
void kb_palette_rotate(int first, int last, int dir);

/* Transparent pixels in the final framebuffer are shown with this slot. Default 0. */
void     kb_palette_set_backdrop(kb_color slot);
kb_color kb_palette_backdrop(void);

/* ---- Palette cycling (engine feature, ticked once per frame by the core loop) ---- */
#define KB_MAX_CYCLES 4
/* Returns a handle >= 0, or -1 if parameters are invalid or all cycle slots are used. */
int  kb_palette_cycle_add(int first, int last, int frames_per_step, int dir);
void kb_palette_cycle_remove(int handle);
void kb_palette_cycle_clear(void);
void kb_palette_cycle_pause(bool paused);
void kb_palette_cycle_tick(void);

/* Reset all display palette state (palette = Kawaii theme, identity map, no cycles). */
void kb_palette_reset_all(void);

/* ---- Helpers ---- */
/* Interpolate two palettes slot-by-slot (palette fades). Result still has exactly five slots. */
void    kb_palette_lerp(const kb_palette *a, const kb_palette *b, float t, kb_palette *out);
/* Nearest palette slot to an arbitrary RGB colour (perceptually weighted). Used by quantisers. */
uint8_t kb_palette_nearest(const kb_palette *p, kb_rgb c);
/* Relative luminance 0..255 (Rec.709 weights). */
float   kb_rgb_luma(kb_rgb c);
/* Number of distinct RGB values in a palette (1..5). */
int     kb_palette_unique_count(const kb_palette *p);

/* Lospec-style ".hex" format: one RRGGBB per line, '#' optional, blank lines and ';'/'//' comments ignored.
 * Exactly five colours are required. Returns 0 on success, -1 with a message in err. */
int kb_palette_load_hex(const char *text, size_t len, kb_palette *out, char *err, size_t errlen);
/* Writes five lines; returns bytes written (excluding NUL) or -1 if cap is too small. */
int kb_palette_save_hex(const kb_palette *p, char *buf, size_t cap);

/* ---- Built-in OS themes: 18 "Fruit" themes (the original spec set) + 18 "Mood" themes ---- */
#define KB_THEME_FRUIT_COUNT 18
int               kb_theme_count(void);
const char       *kb_theme_family(int index);       /* "Fruit" or "Mood" */
const kb_palette *kb_theme_get(int index);          /* NULL if out of range */
int               kb_theme_find(const char *name);  /* case-insensitive, -1 if missing */
#define KB_THEME_DEFAULT 0                           /* "Kawaii" */

/* ---- OS palette (independent of whatever palette a game is using) ---- */
void              kb_os_palette_set_theme(int theme_index);
int               kb_os_palette_theme(void);
/* A palette that is not one of the built-in themes (copied; NULL or kb_os_palette_set_theme() goes back to a theme). */
void              kb_os_palette_set_custom(const kb_palette *p);
bool              kb_os_palette_is_custom(void);
/* SDK: request the current OS palette, for games that deliberately want to match the OS. */
const kb_palette *kb_os_palette(void);

#ifdef __cplusplus
}
#endif
#endif

/* Kirabako — hardware abstraction layer.
 *
 * Engine and game code never call SDL, DRM or OS APIs directly; they go through a
 * kb_hal backend. Backends: "sdl2" (macOS + Linux/Pi), "headless" (tests, CI).
 */
#ifndef KIRABAKO_KW_HAL_H
#define KIRABAKO_KW_HAL_H

#include <stdio.h>
#include "kb_input.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The console picture is ALWAYS square, centred, with black borders on any other display shape.
 *   INTEGER ("pixel-perfect"): the largest whole-number multiple of 240 that fits (1×, 2×, 3×…).
 *   FIT ("fill screen"):       the largest square that fits; console pixels may differ by one
 *                              screen pixel in size. */
typedef enum kb_scale_mode { KB_SCALE_INTEGER = 0, KB_SCALE_FIT, KB_SCALE_MODE_COUNT } kb_scale_mode;
typedef enum kb_orientation { KB_ORIENT_0 = 0, KB_ORIENT_90, KB_ORIENT_180, KB_ORIENT_270 } kb_orientation;

/* Presentation effects are drawn by the host AFTER validation and never touch the console
 * framebuffer (see docs/ARCHITECTURE.md §3). */
typedef enum kb_effect { KB_EFFECT_NONE = 0, KB_EFFECT_SCANLINES, KB_EFFECT_CRT, KB_EFFECT_COUNT } kb_effect;

typedef struct kb_present_opts {
    kb_scale_mode  scale_mode;
    kb_orientation orientation;
    kb_effect      effect;
    bool           fullscreen;
    /* Optional host-side side panel (simulator debugger), shown right of the console. */
    bool            panel_visible;
    const uint32_t *panel;        /* panel_w * panel_h ARGB */
    int             panel_w, panel_h;
} kb_present_opts;

const char *kb_scale_mode_name(kb_scale_mode m);

/* Where everything goes on a physical display of out_w × out_h pixels. */
typedef struct kb_layout {
    int   out_w, out_h;           /* physical output (pixels) */
    int   x, y, size;             /* the square console picture */
    int   integer_scale;          /* 1, 2, 3… when the picture is an exact multiple of 240, else 0 */
    float scale;                  /* size / 240 */
    int   panel_x, panel_y, panel_w, panel_h;   /* optional side panel (0 × 0 if none) */
    bool  downscaled;             /* display smaller than 240 px: picture shrinks and loses detail */
} kb_layout;

/* panel_w: side-panel width in console pixels (0 = none); it is scaled like the console.
 * Returns false for non-positive output sizes. */
bool kb_layout_compute(int out_w, int out_h, kb_scale_mode mode, int panel_w, int panel_h, kb_layout *out);
const char *kb_effect_name(kb_effect e);

typedef struct kb_hal_config {
    const char *title;
    int         window_scale;     /* initial window = 240 * scale (clamped to the desktop) */
    int         window_w, window_h; /* explicit initial window size (simulate another display), 0 = auto */
    bool        fullscreen;
    bool        vsync;
    const char *input_config_path; /* optional key mapping file */
    bool        audio;            /* open an audio device if the backend has one */
    int         panel_width;      /* side panel width (console px) to reserve if it starts visible, else 0 */
} kb_hal_config;

/* Host-level requests coming from the platform (window close, simulator hotkeys). */
enum {
    KB_HOST_QUIT          = 1u << 0,
    KB_HOST_FULLSCREEN    = 1u << 1,
    KB_HOST_SCREENSHOT    = 1u << 2,
    KB_HOST_TOGGLE_HUD    = 1u << 3,
    KB_HOST_RESET         = 1u << 4,
    KB_HOST_CYCLE_SCALE   = 1u << 5,
    KB_HOST_CYCLE_EFFECT  = 1u << 6,
    KB_HOST_POWER         = 1u << 7,
    KB_HOST_PAUSE         = 1u << 8,
    KB_HOST_ROTATE        = 1u << 9,
    KB_HOST_TOGGLE_PANEL  = 1u << 10,
    KB_HOST_PANEL_PAGE    = 1u << 11,
    KB_HOST_REBIND        = 1u << 12,
    KB_HOST_MUTE          = 1u << 13,
    KB_HOST_CARD          = 1u << 14,   /* simulator: insert / remove the virtual SD card */
    KB_HOST_DROP          = 1u << 15,   /* simulator: a file or folder was dropped (dropped_path) */
};

/* The console's own keys, next to the game buttons (a handheld's volume keys and MENU). Only a system that is all
 * Kirabako's reports them; elsewhere the base system or the desktop handles its own keys. */
enum { KB_SYS_VOLUME_UP = 1u << 0, KB_SYS_VOLUME_DOWN = 1u << 1, KB_SYS_MENU = 1u << 2,
       /* a console without volume keys: HOME + the D-pad (kb_home_dpad) */
       KB_SYS_SOUND_UP = 1u << 3, KB_SYS_SOUND_DOWN = 1u << 4, KB_SYS_LIGHT_UP = 1u << 5, KB_SYS_LIGHT_DOWN = 1u << 6 };

typedef struct kb_hal_input {
    kb_buttons buttons;   /* current controller state */
    uint32_t   sys;       /* KB_SYS_* keys held */
    uint32_t   host;      /* KB_HOST_* edge-triggered requests */
    char       key_pressed[24]; /* name of a non-hotkey key pressed during this poll, or "" (for rebinding) */
    char       dropped_path[1024]; /* with KB_HOST_DROP */
} kb_hal_input;

typedef struct kb_keymap_entry { int button; char key[24]; } kb_keymap_entry;

typedef struct kb_hal kb_hal;
struct kb_hal {
    const char *name;
    bool     (*init)(kb_hal *h, const kb_hal_config *cfg);
    void     (*shutdown)(kb_hal *h);
    void     (*poll)(kb_hal *h, kb_hal_input *out);
    /* argb: KB_SCREEN_W*KB_SCREEN_H resolved pixels (already ≤5 colours). */
    void     (*present)(kb_hal *h, const uint32_t *argb, const kb_present_opts *opts);
    uint64_t (*ticks_us)(kb_hal *h);
    void     (*sleep_us)(kb_hal *h, uint64_t us);
    void     (*set_title)(kb_hal *h, const char *title);
    /* Optional (may be NULL): audio device that pulls from kb_audio_mix(). */
    bool     (*audio_open)(kb_hal *h);
    void     (*audio_close)(kb_hal *h);
    /* Optional (may be NULL): replace / read keyboard bindings. */
    bool     (*set_bindings)(kb_hal *h, const kb_keymap_entry *e, int n);
    int      (*get_bindings)(kb_hal *h, kb_keymap_entry *out, int max);
    /* Optional: current physical output size in pixels. */
    bool     (*output_size)(kb_hal *hal, int *w, int *h);
    /* Optional: microseconds between two pictures of the screen that present() keeps pace with; 0 = not known. */
    uint32_t (*refresh_us)(kb_hal *hal);
    void     *impl;
};

kb_hal *kb_hal_headless(void);
/* For the headless backend: script controller state per frame (NULL = none). */
void    kb_hal_headless_script(kb_hal *h, const kb_buttons *per_frame, int frames);
/* For the headless backend: script host requests (KB_HOST_*) per frame. */
void    kb_hal_headless_script_host(kb_hal *h, const uint32_t *per_frame, int frames);
/* For the headless backend: script the system keys held (KB_SYS_*) per frame. */
void    kb_hal_headless_script_sys(kb_hal *h, const uint32_t *per_frame, int frames);
/* For the headless backend: script key presses (names) per frame; NULL entries = none. */
void    kb_hal_headless_script_keys(kb_hal *h, const char *const *per_frame, int frames);
/* For the headless backend: copy of the last presented frame (NULL before first present). */
const uint32_t *kb_hal_headless_last_frame(kb_hal *h);
/* For the headless backend: pretend the display is w × h pixels (default 240 × 240). */
void    kb_hal_headless_set_output(kb_hal *h, int w, int hgt);
/* Mix a frame's worth of audio at each present (off by default): sounds end and songs advance in step with frames. */
void    kb_hal_headless_set_audio(kb_hal *h, bool mix);
/* For the headless backend: also write that sound (raw 16-bit stereo, KB_AUDIO_RATE) to a file; NULL: stop. */
void    kb_hal_headless_record(kb_hal *h, FILE *pcm);
/* For the headless backend: last presentation options seen (panel pointer included). */
const kb_present_opts *kb_hal_headless_last_opts(kb_hal *h);

#ifdef KIRABAKO_HAVE_SDL2
kb_hal *kb_hal_sdl2(void);
#endif

/* Default keyboard bindings (spec §5) and a parser for "Button=Key" mapping files. */
int  kb_keymap_defaults(kb_keymap_entry *out, int max);
/* Parses "A=Z" lines (comments '#'); returns entries parsed or -1 on error. */
int  kb_keymap_parse(const char *text, size_t len, kb_keymap_entry *out, int max, char *err, size_t errlen);
/* Writes a mapping file; returns bytes written or -1 if cap is too small. */
int  kb_keymap_format(const kb_keymap_entry *e, int n, char *buf, size_t cap);

#ifdef __cplusplus
}
#endif
#endif

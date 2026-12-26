/* Kirabako — engine lifecycle and main loop. */
#ifndef KIRABAKO_KW_CORE_H
#define KIRABAKO_KW_CORE_H

#include "kb_debug.h"
#include "kb_hal.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KB_TICK_HZ 60

typedef struct kb_app {
    const char *title;
    void       *user;
    bool (*init)(void *user);       /* return false to abort */
    void (*update)(void *user);     /* fixed 60 Hz */
    void (*draw)(void *user);       /* once per presented frame */
    void (*shutdown)(void *user);
} kb_app;

/* Host integration hooks (used by the simulator's debugger panel). All optional. */
typedef struct kb_host_hooks {
    void *user;
    /* After each poll, before the core acts on it: may consume host flags or buttons. */
    void (*host)(void *user, kb_hal *hal, kb_hal_input *in);
    /* After the frame is resolved and validated, before present: may set panel fields. */
    void (*frame)(void *user, kb_hal *hal, const uint32_t *argb, kb_present_opts *present);
} kb_host_hooks;

typedef enum kb_validate_mode { KB_VALIDATE_OFF = 0, KB_VALIDATE_SAMPLED, KB_VALIDATE_EVERY_FRAME } kb_validate_mode;

typedef struct kb_config {
    kb_hal          *hal;               /* required */
    kb_hal_config    hal_config;
    kb_present_opts  present;
    kb_validate_mode validate;          /* SAMPLED = once per second */
    uint64_t         max_frames;        /* 0 = run until quit */
    bool             fixed_step_no_sleep; /* deterministic: one update per frame, no timing (tests/headless) */
    const char      *screenshot_dir;    /* where host screenshots go (default ".") */
    const char      *screenshot_at_exit; /* if set, write final frame PNG here */
    kb_host_hooks    hooks;
    bool             start_hud;         /* developer HUD visible from the first frame */
} kb_config;

kb_config kb_config_default(kb_hal *hal);

/* Initialise engine state without a main loop (used by tests and tools). */
void kb_engine_init(void);
void kb_engine_shutdown(void);

int  kb_run(const kb_app *app, const kb_config *cfg);   /* returns 0 on clean exit */
void kb_quit(void);

typedef struct kb_stats {
    uint64_t frame;          /* presented frames */
    uint64_t tick;           /* update ticks */
    double   fps;
    double   frame_ms;       /* CPU time spent in update+draw+resolve of last frame */
    double   frame_ms_avg;
    uint32_t dropped_ticks;  /* ticks discarded because the machine fell behind */
    uint32_t validated_frames;
    uint32_t failed_frames;  /* validated frames that broke the five-colour rule */
    bool     hud;            /* developer HUD visible */
    kb_frame_report last_report;
    bool     has_report;
    uint32_t draw_calls;     /* 2D API calls in the last app draw */
    int      surfaces;       /* live kb_surface objects (the console's "textures") */
    int      audio_voices;   /* active mixer voices */
    int      audio_peak;     /* 0..32767 */
    bool     audio_device;   /* an audio device is open */
    long     rss_kb;         /* process resident memory, -1 if unknown */
    bool     powered;
} kb_stats;

const kb_stats *kb_get_stats(void);
kb_present_opts *kb_present_options(void);
/* Where the picture currently sits on the physical display (updated every frame). */
const kb_layout *kb_display_layout(void);

/* Draw a compact developer HUD (FPS, frame time, unique colours, palette) into the screen. */
void kb_draw_dev_hud(void);

/* Write a 240×240 PNG of an ARGB buffer. Returns 0 on success. */
int  kb_png_write(const char *path, const uint32_t *argb, int w, int h);

#ifdef __cplusplus
}
#endif
#endif

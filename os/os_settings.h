/* Kirabako OS — persisted system settings. */
#ifndef KIRABAKO_OS_SETTINGS_H
#define KIRABAKO_OS_SETTINGS_H

#include "kirabako/kirabako.h"

#define OS_VOL_STEPS 10

typedef struct os_settings {
    int  theme;            /* built-in theme index */
    bool own;              /* own_theme instead: a palette of one's own (a copy, so it stays if the palette is deleted) */
    kb_palette own_theme;
    int  master, music, sfx;   /* 0..OS_VOL_STEPS */
    bool mute;
    kb_scale_mode  scale;      /* pixel-perfect (default) or fill screen; always square */
    kb_orientation rotation;   /* 0/90/180/270 for displays mounted sideways */
    bool show_fps;             /* pictures a second in the corner of every running game */
    bool clock24;              /* 22:35 instead of 10:35 PM */
    int  brightness;           /* 1..100, 0 = never set here (only kept where Kirabako is the whole system) */
    bool native;               /* native (compiled C, NOT sandboxed) cartridges run: on unless turned off in developer mode */
} os_settings;

void os_settings_defaults(os_settings *s);
/* Push settings into the engine (OS palette theme, audio volumes, mute, display scaling/rotation). */
void os_settings_apply(const os_settings *s);
int  os_settings_save(const os_settings *s, char *buf, size_t cap);
/* Tolerant "key = value" parser; unknown keys and bad values are ignored. Theme stored by name. */
void os_settings_load(os_settings *s, const char *text, size_t len);

#endif

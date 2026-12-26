#ifndef KIRABAKO_PALETTE_LAB_H
#define KIRABAKO_PALETTE_LAB_H

#include "kirabako/kirabako.h"

typedef struct palette_lab {
    kb_surface *mochi;
    int   theme;
    float x, y, vx, vy, angle;
    float fade_t;
    int   cycle_handle;
    bool  paused, hud;
    uint32_t frames;
    /* audio */
    kb_sound *blip, *chirp, *rise, *boop, *notes[8];
    bool  music;
    int   music_step, music_timer;
    kb_voice music_voice;
} palette_lab;

void   palette_lab_init_state(palette_lab *L, int theme);
kb_app palette_lab_app(palette_lab *L);

#endif

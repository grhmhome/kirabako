/* Kirabako Studio: particle effects (see st_project.h) — the presets, ranges, renames, and the engine's settings.
 *
 * The designer's preview and the game run an effect the same way: st_pfx_cfg gives the engine's particle settings
 * (written into game.lua as they are), st_pfx_due how many start each tick, st_pfx_edge where weather starts them.
 * studio/runtime/main.lua does the last two in Lua; tests/test_studio.c checks both give the same. */
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "st_project.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

const char *const st_pfx_kind_ids[ST_PFX_KIND_COUNT] = { "burst", "stream", "weather" };
const char *const st_pfx_kind_names[ST_PFX_KIND_COUNT] = { "A burst", "A stream", "Weather" };
const char *const st_pfx_preset_names[ST_PFXP_COUNT] = { "Sparkle", "Explosion", "Dust", "Smoke", "Fire", "Rain", "Snow",
                                                         "Confetti", "Bubbles", "Magic trail" };
const char *const st_trans_ids[ST_TRANS_COUNT] = { "none", "fade", "dither", "wipe", "iris" };
const char *const st_trans_names[ST_TRANS_COUNT] = { "None (at once)", "Fade", "Dissolve", "Wipe", "Circle" };

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* kind, count, rate, duration, angle, spread, speed min/max, gravity, drag, life min/max, size, jitter, colours */
static const struct {
    int kind, count, rate, duration, angle, spread, smin, smax, gravity, drag, lmin, lmax, size, jitter, ncolors;
    uint8_t colors[4];
} PRESETS[ST_PFXP_COUNT] = {
    [ST_PFXP_SPARKLE] = { ST_PFX_BURST, 16, 30, 0, 270, 180, 30, 90, 60, 30, 3, 6, 1, 2, 3, { 4, 3, 2, 0 } },
    [ST_PFXP_EXPLOSION] = { ST_PFX_BURST, 40, 30, 0, 0, 180, 60, 180, 0, 80, 3, 8, 2, 3, 4, { 4, 3, 2, 1 } },
    [ST_PFXP_DUST] = { ST_PFX_BURST, 8, 30, 0, 270, 60, 10, 40, 0, 70, 3, 5, 1, 4, 2, { 2, 1, 0, 0 } },
    [ST_PFXP_SMOKE] = { ST_PFX_STREAM, 12, 12, 0, 270, 20, 10, 25, -10, 20, 10, 20, 3, 3, 2, { 2, 1, 0, 0 } },
    [ST_PFXP_FIRE] = { ST_PFX_STREAM, 10, 40, 0, 270, 20, 20, 50, -30, 40, 3, 7, 2, 4, 4, { 4, 3, 2, 1 } },
    [ST_PFXP_RAIN] = { ST_PFX_WEATHER, 10, 90, 0, 100, 3, 240, 300, 0, 0, 10, 12, 1, 0, 1, { 3, 0, 0, 0 } },
    [ST_PFXP_SNOW] = { ST_PFX_WEATHER, 10, 20, 0, 95, 25, 15, 35, 0, 0, 80, 100, 1, 0, 1, { 4, 0, 0, 0 } },
    [ST_PFXP_CONFETTI] = { ST_PFX_BURST, 50, 30, 0, 270, 50, 90, 200, 180, 40, 15, 25, 2, 2, 4, { 4, 3, 2, 1 } },
    [ST_PFXP_BUBBLES] = { ST_PFX_WEATHER, 10, 6, 0, 270, 10, 20, 40, -5, 0, 70, 90, 2, 0, 2, { 3, 4, 0, 0 } },
    [ST_PFXP_MAGIC] = { ST_PFX_STREAM, 10, 30, 0, 270, 180, 5, 20, -20, 50, 4, 8, 1, 5, 3, { 4, 3, 2, 0 } },
};

void st_pfx_preset(st_pfx *f, int preset) {
    preset = clampi(preset, 0, ST_PFXP_COUNT - 1);
    char name[ST_NAME_MAX];
    int sprite = f->sprite;   /* (the name and the picture stay) */
    memcpy(name, f->name, sizeof name);
    memset(f, 0, sizeof *f);
    memcpy(f->name, name, sizeof name);
    f->sprite = sprite;
    f->kind = PRESETS[preset].kind;
    f->count = PRESETS[preset].count;
    f->rate = PRESETS[preset].rate;
    f->duration = PRESETS[preset].duration;
    f->angle = PRESETS[preset].angle;
    f->spread = PRESETS[preset].spread;
    f->speed_min = PRESETS[preset].smin;
    f->speed_max = PRESETS[preset].smax;
    f->gravity = PRESETS[preset].gravity;
    f->drag = PRESETS[preset].drag;
    f->life_min = PRESETS[preset].lmin;
    f->life_max = PRESETS[preset].lmax;
    f->size = PRESETS[preset].size;
    f->jitter = PRESETS[preset].jitter;
    f->ncolors = PRESETS[preset].ncolors;
    memcpy(f->colors, PRESETS[preset].colors, 4);
}

void st_pfx_clamp(st_pfx *f) {
    f->kind = clampi(f->kind, 0, ST_PFX_KIND_COUNT - 1);
    f->count = clampi(f->count, 1, 500);
    f->rate = clampi(f->rate, 1, 600);
    f->duration = clampi(f->duration, 0, 6000);
    f->angle = ((f->angle % 360) + 360) % 360;
    f->spread = clampi(f->spread, 0, 180);
    f->speed_min = clampi(f->speed_min, 0, 600);
    f->speed_max = clampi(f->speed_max, 0, 600);
    if (f->speed_max < f->speed_min) f->speed_max = f->speed_min;
    f->gravity = clampi(f->gravity, -600, 600);
    f->drag = clampi(f->drag, 0, 100);
    f->life_min = clampi(f->life_min, 1, 200);
    f->life_max = clampi(f->life_max, 1, 200);
    if (f->life_max < f->life_min) f->life_max = f->life_min;
    f->size = clampi(f->size, 1, 8);
    f->jitter = clampi(f->jitter, 0, 120);
    f->ncolors = clampi(f->ncolors, 1, 4);
    for (int i = 0; i < 4; i++) f->colors[i] = (uint8_t)(i < f->ncolors ? clampi(f->colors[i], 0, 4) : 0);
}

bool st_pfx_equal(const st_pfx *a, const st_pfx *b) {
    return !strcmp(a->name, b->name) && a->kind == b->kind && a->count == b->count && a->rate == b->rate && a->duration == b->duration &&
           a->angle == b->angle && a->spread == b->spread && a->speed_min == b->speed_min && a->speed_max == b->speed_max &&
           a->gravity == b->gravity && a->drag == b->drag && a->life_min == b->life_min && a->life_max == b->life_max &&
           a->size == b->size && a->jitter == b->jitter && a->sprite == b->sprite && a->ncolors == b->ncolors && !memcmp(a->colors, b->colors, (size_t)(a->ncolors < 0 ? 0 : a->ncolors > 4 ? 4 : a->ncolors));
}

/* xorshift, so a mutation is the same everywhere for the same seed */
static uint32_t next(uint32_t *s) {
    uint32_t x = *s ? *s : 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return *s = x;
}
/* v moved by up to ±pct percent (at least ±1) */
static int nudge(uint32_t *s, int v, int pct) {
    int span = abs(v) * pct / 100;
    if (span < 1) span = 1;
    return v + (int)(next(s) % (uint32_t)(2 * span + 1)) - span;
}

void st_pfx_mutate(st_pfx *f, uint32_t *seed) {
    f->count = nudge(seed, f->count, 25);
    f->rate = nudge(seed, f->rate, 25);
    f->angle = nudge(seed, f->angle, 5) + (int)(next(seed) % 21) - 10;
    f->spread = nudge(seed, f->spread, 20);
    f->speed_min = nudge(seed, f->speed_min, 25);
    f->speed_max = nudge(seed, f->speed_max, 25);
    f->gravity = nudge(seed, f->gravity, 30);
    f->drag = nudge(seed, f->drag, 20);
    f->life_min = nudge(seed, f->life_min, 20);
    f->life_max = nudge(seed, f->life_max, 20);
    if (next(seed) % 4 == 0) f->size = nudge(seed, f->size, 1);
    f->jitter = nudge(seed, f->jitter, 30);
    st_pfx_clamp(f);
}

kb_particle_cfg st_pfx_cfg(const st_pfx *f) {
    kb_particle_cfg c = kb_particle_cfg_default();
    c.angle = (float)(f->angle * M_PI / 180.0);
    c.spread = (float)(f->spread * M_PI / 180.0);
    c.speed_min = (float)(f->speed_min / 60.0);
    c.speed_max = (float)(f->speed_max / 60.0);
    c.gravity = (float)(f->gravity / 3600.0);
    /* a percentage lost each second, as a fraction lost each tick: (1 - d)^60 = 1 - percent */
    c.drag = f->drag >= 100 ? 1.0f : (float)(1.0 - pow(1.0 - f->drag / 100.0, 1.0 / 60.0));
    c.life_min = f->life_min * 6;
    c.life_max = f->life_max * 6;
    c.size = clampi(f->size, 1, 8);
    c.jitter = (float)f->jitter;
    c.ncolors = clampi(f->ncolors, 1, 4);
    for (int i = 0; i < 4; i++) c.colors[i] = (uint8_t)clampi(i < c.ncolors ? f->colors[i] : 0, 0, 4);
    return c;
}

int st_pfx_due(const st_pfx *f, st_pfx_run *r) {
    if (r->done) return 0;
    if (f->kind == ST_PFX_BURST) {
        r->done = true;
        return clampi(f->count, 1, 500);
    }
    r->acc += clampi(f->rate, 1, 600) / 60.0;
    int n = (int)floor(r->acc);
    r->acc -= n;
    r->ticks++;
    if (f->kind == ST_PFX_STREAM && f->duration > 0 && r->ticks >= f->duration * 6) r->done = true;
    return n;
}

void st_pfx_edge(const st_pfx *f, double r, float *x, float *y) {
    double a = f->angle * M_PI / 180.0, dx = cos(a), dy = sin(a);
    int pad = clampi(f->size, 1, 8);
    if (fabs(dy) >= fabs(dx)) {   /* mostly up or down: along the top (falling) or the bottom (rising) */
        *x = (float)(r * 240.0);
        *y = (float)(dy >= 0 ? -pad : 240);
    } else {                      /* mostly sideways: along the left or the right */
        *x = (float)(dx >= 0 ? -pad : 240);
        *y = (float)(r * 240.0);
    }
}

/* ------------------------------------------------------------------ in the project */
int st_project_find_pfx(const st_project *p, const char *name) {
    for (int i = 0; i < p->npfx; i++)
        if (!strcmp(p->pfx[i].name, name)) return i;
    return -1;
}

int st_project_add_pfx(st_project *p, const char *name, int preset) {
    if (!name || !*name || p->npfx >= ST_MAX_PFX || st_project_find_pfx(p, name) >= 0 || strlen(name) >= ST_NAME_MAX) return -1;
    st_pfx *f = &p->pfx[p->npfx];
    memset(f, 0, sizeof *f);
    snprintf(f->name, sizeof f->name, "%s", name);
    f->sprite = -1;
    st_pfx_preset(f, preset);
    return p->npfx++;
}

/* every place that names an effect: actions and maps' weather */
static void refs(st_project *p, const char *old, const char *name) {
    for (int i = 0; i < p->nev; i++)
        for (int k = 0; k < p->ev[i].nact; k++) {
            st_action *a = &p->ev[i].act[k];
            if ((a->kind == ST_ACT_PARTICLES || a->kind == ST_ACT_STOP_PARTICLES) && !strcmp(a->ref, old))
                snprintf(a->ref, sizeof a->ref, "%s", name);
        }
    for (int m = 0; m < p->nmap; m++)
        if (!strcmp(p->map[m].weather, old)) snprintf(p->map[m].weather, sizeof p->map[m].weather, "%s", name);
    st_scenes_rename(p, ST_CUE_PARTICLES, old, name);
}

void st_project_delete_pfx(st_project *p, int i) {
    if (i < 0 || i >= p->npfx) return;
    char old[ST_NAME_MAX];
    memcpy(old, p->pfx[i].name, sizeof old);
    memmove(&p->pfx[i], &p->pfx[i + 1], sizeof p->pfx[0] * (size_t)(p->npfx - i - 1));
    p->npfx--;
    memset(&p->pfx[p->npfx], 0, sizeof p->pfx[0]);
    refs(p, old, "");
}

bool st_project_rename_pfx(st_project *p, int i, const char *name) {
    if (i < 0 || i >= p->npfx || !name || !*name || strlen(name) >= ST_NAME_MAX) return false;
    int at = st_project_find_pfx(p, name);
    if (at >= 0) return at == i;
    char old[ST_NAME_MAX];
    memcpy(old, p->pfx[i].name, sizeof old);
    snprintf(p->pfx[i].name, sizeof p->pfx[i].name, "%s", name);
    refs(p, old, name);
    return true;
}

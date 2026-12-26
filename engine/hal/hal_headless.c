/* Kirabako — headless HAL: no window, scripted input, captures frames. For tests/CI. */
#include "kirabako/kb_hal.h"
#include "kirabako/kb_types.h"
#include "kirabako/kb_audio.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define HL_MAX_BIND 64

typedef struct headless {
    const kb_buttons *script;
    int       script_len;
    const uint32_t *host_script;
    int       host_len;
    const uint32_t *sys_script;
    int       sys_len;
    const char *const *key_script;
    int       key_len;
    int       polls;
    uint32_t  frame[KB_SCREEN_W * KB_SCREEN_H];
    bool      have_frame;
    kb_present_opts last_opts;
    kb_keymap_entry binds[HL_MAX_BIND];
    int       nbinds;
    int       out_w, out_h;
    bool      mix;               /* each frame mixes a frame's worth of audio (and throws it away) */
    FILE     *rec;
} headless;

static headless g_impl;

static bool hl_init(kb_hal *h, const kb_hal_config *cfg) {
    (void)cfg;
    headless *s = (headless *)h->impl;
    s->polls = 0; s->have_frame = false;
    s->nbinds = kb_keymap_defaults(s->binds, HL_MAX_BIND);
    return true;
}
static void hl_shutdown(kb_hal *h) { (void)h; }
static void hl_poll(kb_hal *h, kb_hal_input *out) {
    headless *s = (headless *)h->impl;
    int i = s->polls++;
    out->buttons = (s->script && i < s->script_len) ? s->script[i] : 0;
    out->sys = (s->sys_script && i < s->sys_len) ? s->sys_script[i] : 0;
    out->host = (s->host_script && i < s->host_len) ? s->host_script[i] : 0;
    out->key_pressed[0] = '\0';
    if (s->key_script && i < s->key_len && s->key_script[i])
        snprintf(out->key_pressed, sizeof out->key_pressed, "%s", s->key_script[i]);
}
static void hl_present(kb_hal *h, const uint32_t *argb, const kb_present_opts *o) {
    headless *s = (headless *)h->impl;
    if (s->mix) {   /* sixty frames a second: 735 sound frames each, so sounds end and songs move on as with a speaker */
        static int16_t pcm[2 * 735];
        kb_audio_mix(pcm, 735);
        if (s->rec) fwrite(pcm, 4, 735, s->rec);
    }
    if (argb) { memcpy(s->frame, argb, sizeof s->frame); s->have_frame = true; }
    if (o) s->last_opts = *o;
}
static uint64_t hl_ticks(kb_hal *h) {
    (void)h;
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}
static void hl_sleep(kb_hal *h, uint64_t us) { (void)h; (void)us; }
static void hl_title(kb_hal *h, const char *t) { (void)h; (void)t; }
static bool hl_set_bindings(kb_hal *h, const kb_keymap_entry *e, int n) {
    headless *s = (headless *)h->impl;
    if (!e || n < 0 || n > HL_MAX_BIND) return false;
    memcpy(s->binds, e, sizeof(kb_keymap_entry) * (size_t)n);
    s->nbinds = n;
    return true;
}
static int hl_get_bindings(kb_hal *h, kb_keymap_entry *out, int max) {
    headless *s = (headless *)h->impl;
    int n = s->nbinds < max ? s->nbinds : max;
    if (out && n > 0) memcpy(out, s->binds, sizeof(kb_keymap_entry) * (size_t)n);
    return n;
}

static bool hl_output_size(kb_hal *h, int *w, int *hh) {
    headless *s = (headless *)h->impl;
    *w = s->out_w > 0 ? s->out_w : KB_SCREEN_W;
    *hh = s->out_h > 0 ? s->out_h : KB_SCREEN_H;
    return true;
}

static kb_hal g_headless = { "headless", hl_init, hl_shutdown, hl_poll, hl_present, hl_ticks, hl_sleep, hl_title,
                             NULL, NULL, hl_set_bindings, hl_get_bindings, hl_output_size, NULL, &g_impl };

void kb_hal_headless_record(kb_hal *h, FILE *pcm) { ((headless *)h->impl)->rec = pcm; }
void kb_hal_headless_set_audio(kb_hal *h, bool mix) { ((headless *)h->impl)->mix = mix; }

void kb_hal_headless_set_output(kb_hal *h, int w, int hgt) {
    headless *s = (headless *)h->impl;
    s->out_w = w; s->out_h = hgt;
}

kb_hal *kb_hal_headless(void) { return &g_headless; }

void kb_hal_headless_script(kb_hal *h, const kb_buttons *per_frame, int frames) {
    headless *s = (headless *)h->impl;
    s->script = per_frame; s->script_len = frames < 0 ? 0 : frames;
}
void kb_hal_headless_script_sys(kb_hal *h, const uint32_t *per_frame, int frames) {
    headless *s = (headless *)h->impl;
    s->sys_script = per_frame; s->sys_len = frames;
}
void kb_hal_headless_script_host(kb_hal *h, const uint32_t *per_frame, int frames) {
    headless *s = (headless *)h->impl;
    s->host_script = per_frame; s->host_len = frames < 0 ? 0 : frames;
}
void kb_hal_headless_script_keys(kb_hal *h, const char *const *per_frame, int frames) {
    headless *s = (headless *)h->impl;
    s->key_script = per_frame; s->key_len = frames < 0 ? 0 : frames;
}
const uint32_t *kb_hal_headless_last_frame(kb_hal *h) {
    headless *s = (headless *)h->impl;
    return s->have_frame ? s->frame : NULL;
}
const kb_present_opts *kb_hal_headless_last_opts(kb_hal *h) { return &((headless *)h->impl)->last_opts; }

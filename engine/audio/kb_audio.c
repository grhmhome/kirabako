/* Kirabako — software mixer, WAV loader, tone synth. */
#include "kirabako/kb_audio.h"
#include "kirabako/kb_song.h"
#include "kirabako/kb_debug.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

typedef struct voice {
    const kb_sound *snd;
    uint64_t pos;        /* 32.32 fixed-point source frame position */
    uint64_t step;       /* 32.32 increment per output frame */
    float    vol, pan, pitch;
    kb_bus   bus;
    bool     loop;
    uint32_t id;         /* 0 = free */
} voice;

static struct {
    voice    v[KB_AUDIO_CHANNELS];
    uint32_t next_id;
    float    master, bus[KB_BUS_COUNT];
    bool     mute;
    int      peak;
    void   (*lock)(void *);
    void   (*unlock)(void *);
    void    *lock_ud;
    bool     inited;
} A;

static void ensure(void) {
    if (!A.inited) {
        A.inited = true; A.master = 1.0f; A.bus[0] = A.bus[1] = 1.0f; A.next_id = 1;
    }
}
static void lk(void) { if (A.lock) A.lock(A.lock_ud); }
static void ul(void) { if (A.unlock) A.unlock(A.lock_ud); }
static float clamp01(float x) { return !(x > 0.0f) ? 0.0f : x > 1.0f ? 1.0f : x; }
void kb_audio__lock(void) { ensure(); lk(); }
void kb_audio__unlock(void) { ul(); }

void kb_audio_set_lock(void (*lock)(void *), void (*unlock)(void *), void *ud) {
    ensure();
    A.lock = lock; A.unlock = unlock; A.lock_ud = ud;
}

void kb_audio_reset(void) {
    ensure();
    lk();
    memset(A.v, 0, sizeof A.v);
    A.master = 1.0f; A.bus[0] = A.bus[1] = 1.0f; A.mute = false; A.peak = 0;
    kb_song__reset();
    ul();
}

static uint64_t make_step(const kb_sound *s, float pitch) {
    double r = (double)s->rate / (double)KB_AUDIO_RATE * (double)pitch;
    if (!(r > 0.0)) r = 1.0;
    if (r > 16.0) r = 16.0;
    return (uint64_t)(r * 4294967296.0);
}

kb_voice kb_audio_play(const kb_sound *s, kb_bus bus, float volume, float pan, bool loop) {
    ensure();
    if (!s || !s->data || !s->frames || (int)bus < 0 || bus >= KB_BUS_COUNT) return 0;
    lk();
    int slot = -1;
    for (int i = 0; i < KB_AUDIO_CHANNELS; i++) if (!A.v[i].id) { slot = i; break; }
    if (slot < 0) {   /* steal the non-looping SFX voice that has played longest */
        uint64_t best = 0;
        for (int i = 0; i < KB_AUDIO_CHANNELS; i++)
            if (!A.v[i].loop && A.v[i].pos >= best) { best = A.v[i].pos; slot = i; }
        if (slot < 0) { ul(); return 0; }
    }
    voice *v = &A.v[slot];
    if (!A.next_id) A.next_id = 1;
    v->snd = s; v->pos = 0; v->pitch = 1.0f; v->step = make_step(s, 1.0f);
    v->vol = clamp01(volume);
    v->pan = pan < -1.0f ? -1.0f : pan > 1.0f ? 1.0f : (pan == pan ? pan : 0.0f);
    v->bus = bus; v->loop = loop; v->id = A.next_id++;
    kb_voice id = v->id;
    ul();
    return id;
}

static voice *find(kb_voice id) {
    if (!id) return NULL;
    for (int i = 0; i < KB_AUDIO_CHANNELS; i++) if (A.v[i].id == id) return &A.v[i];
    return NULL;
}

void kb_audio_stop(kb_voice id) { ensure(); lk(); voice *v = find(id); if (v) v->id = 0; ul(); }
void kb_audio_stop_all(void) { ensure(); lk(); for (int i = 0; i < KB_AUDIO_CHANNELS; i++) A.v[i].id = 0; ul(); }
void kb_audio_stop_bus(kb_bus b) { ensure(); lk(); for (int i = 0; i < KB_AUDIO_CHANNELS; i++) if (A.v[i].bus == b) A.v[i].id = 0; ul(); }
bool kb_audio_is_playing(kb_voice id) { ensure(); lk(); bool r = find(id) != NULL; ul(); return r; }
void kb_audio_set_voice_volume(kb_voice id, float vol) { ensure(); lk(); voice *v = find(id); if (v) v->vol = clamp01(vol); ul(); }
void kb_audio_set_pitch(kb_voice id, float ratio) {
    ensure(); lk();
    voice *v = find(id);
    if (v && ratio > 0.01f && ratio < 16.0f) { v->pitch = ratio; v->step = make_step(v->snd, ratio); }
    ul();
}
int kb_audio_active_voices(void) {
    ensure(); lk();
    int n = 0;
    for (int i = 0; i < KB_AUDIO_CHANNELS; i++) n += A.v[i].id != 0;
    ul();
    return n;
}

void  kb_audio_set_master(float v) { ensure(); A.master = clamp01(v); }
float kb_audio_master(void) { ensure(); return A.master; }
void  kb_audio_set_bus_volume(kb_bus b, float v) { ensure(); if ((int)b >= 0 && b < KB_BUS_COUNT) A.bus[b] = clamp01(v); }
float kb_audio_bus_volume(kb_bus b) { ensure(); return ((int)b >= 0 && b < KB_BUS_COUNT) ? A.bus[b] : 0.0f; }
void  kb_audio_set_mute(bool m) { ensure(); A.mute = m; }
bool  kb_audio_muted(void) { ensure(); return A.mute; }
int   kb_audio_peak(void) { return A.peak; }

/* Called with the device lock already held by the HAL (SDL holds it around its callback). */
void kb_audio_mix(int16_t *out, int frames) {
    ensure();
    if (!out || frames <= 0) return;
    int peak = 0;
    const float g_master = A.mute ? 0.0f : A.master;
    static float song[2 * 256];   /* songs (kb_song.c), made a block at a time */
    int song_left = 0, song_at = 0;
    bool song_on = false;
    for (int f = 0; f < frames; f++) {
        float l = 0.0f, r = 0.0f;
        if (song_left == 0) {
            int n = frames - f < 256 ? frames - f : 256;
            memset(song, 0, sizeof(float) * 2 * (size_t)n);
            song_on = kb_song__mix(song, n);
            song_left = n;
            song_at = 0;
        }
        if (song_on) { l += song[song_at * 2] * A.bus[KB_BUS_MUSIC]; r += song[song_at * 2 + 1] * A.bus[KB_BUS_MUSIC]; }
        song_at++;
        song_left--;
        for (int i = 0; i < KB_AUDIO_CHANNELS; i++) {
            voice *v = &A.v[i];
            if (!v->id) continue;
            const kb_sound *s = v->snd;
            uint64_t idx = v->pos >> 32;
            bool part = v->loop && s->loop_end > s->loop_start && s->loop_end <= s->frames;   /* a loop of one part */
            if (part && idx >= s->loop_end) {
                v->pos -= (uint64_t)(s->loop_end - s->loop_start) << 32;
                if ((v->pos >> 32) >= s->loop_end) v->pos = (uint64_t)s->loop_start << 32;   /* a step bigger than the loop */
                idx = v->pos >> 32;
            } else if (idx >= s->frames) {
                if (v->loop) { v->pos %= ((uint64_t)s->frames << 32); idx = v->pos >> 32; }
                else { v->id = 0; continue; }
            }
            /* linear interpolation between idx and idx+1 */
            float t = (float)(uint32_t)v->pos / 4294967296.0f;
            uint64_t nx = part && idx + 1 >= s->loop_end ? s->loop_start : idx + 1 < s->frames ? idx + 1 : (v->loop ? 0 : idx);
            float sl, sr;
            if (s->channels == 2) {
                float a0 = s->data[idx * 2], a1 = s->data[nx * 2], b0 = s->data[idx * 2 + 1], b1 = s->data[nx * 2 + 1];
                sl = a0 + (a1 - a0) * t; sr = b0 + (b1 - b0) * t;
            } else {
                float a0 = s->data[idx], a1 = s->data[nx];
                sl = sr = a0 + (a1 - a0) * t;
            }
            float g = v->vol * A.bus[v->bus];
            /* constant-power-ish linear pan */
            float gl = g * (v->pan > 0.0f ? 1.0f - v->pan : 1.0f);
            float gr = g * (v->pan < 0.0f ? 1.0f + v->pan : 1.0f);
            l += sl * gl; r += sr * gr;
            v->pos += v->step;
        }
        l *= g_master; r *= g_master;
        int il = (int)lrintf(l), ir = (int)lrintf(r);
        if (il > 32767) il = 32767;
        if (il < -32768) il = -32768;
        if (ir > 32767) ir = 32767;
        if (ir < -32768) ir = -32768;
        out[f * 2] = (int16_t)il; out[f * 2 + 1] = (int16_t)ir;
        int al = il < 0 ? -il : il, ar = ir < 0 ? -ir : ir;
        if (al > peak) peak = al;
        if (ar > peak) peak = ar;
    }
    A.peak = peak > 32767 ? 32767 : peak;
}

/* ------------------------------------------------------------------- sounds */
static kb_sound *sound_alloc(uint32_t frames, uint8_t ch, uint32_t rate) {
    if (!frames || frames > KB_SOUND_MAX_FRAMES || (ch != 1 && ch != 2)) return NULL;
    kb_sound *s = (kb_sound *)calloc(1, sizeof *s);
    if (!s) return NULL;
    s->data = (int16_t *)calloc((size_t)frames * ch, sizeof(int16_t));
    if (!s->data) { free(s); return NULL; }
    s->frames = frames; s->channels = ch; s->rate = rate;
    return s;
}

void kb_sound_free(kb_sound *s) {
    if (!s) return;
    ensure();
    lk();
    for (int i = 0; i < KB_AUDIO_CHANNELS; i++) if (A.v[i].id && A.v[i].snd == s) A.v[i].id = 0;
    ul();
    free(s->data);
    free(s);
}

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

kb_sound *kb_sound_load_wav_mem(const void *data, size_t len, char *err, size_t errlen) {
#define FAIL(...) do { if (err && errlen) snprintf(err, errlen, __VA_ARGS__); return NULL; } while (0)
    const uint8_t *b = (const uint8_t *)data;
    if (!b || len < 12) FAIL("not a WAV file (too short)");
    if (len > KB_WAV_MAX_BYTES) FAIL("WAV file larger than %u MB", KB_WAV_MAX_BYTES >> 20);
    if (memcmp(b, "RIFF", 4) || memcmp(b + 8, "WAVE", 4)) FAIL("not a RIFF/WAVE file");
    size_t p = 12;
    bool have_fmt = false;
    uint16_t fmt = 0, ch = 0, bits = 0;
    uint32_t rate = 0;
    const uint8_t *pcm = NULL;
    uint32_t pcm_len = 0;
    while (p + 8 <= len) {
        uint32_t sz = rd32(b + p + 4);
        const uint8_t *body = b + p + 8;
        size_t avail = len - (p + 8);
        if (sz > avail) sz = (uint32_t)avail;          /* truncated file: use what exists */
        if (!memcmp(b + p, "fmt ", 4)) {
            if (sz < 16) FAIL("fmt chunk too small");
            fmt = rd16(body); ch = rd16(body + 2); rate = rd32(body + 4); bits = rd16(body + 14);
            if (fmt == 0xFFFE && sz >= 26) fmt = rd16(body + 24);   /* WAVE_FORMAT_EXTENSIBLE → subformat */
            have_fmt = true;
        } else if (!memcmp(b + p, "data", 4)) {
            pcm = body; pcm_len = sz;
        }
        size_t adv = 8 + (size_t)sz + (sz & 1);
        if (adv > len - p) break;
        p += adv;
    }
    if (!have_fmt) FAIL("missing fmt chunk");
    if (!pcm) FAIL("missing data chunk");
    if (fmt != 1) FAIL("unsupported WAV encoding %u (PCM only)", fmt);
    if (ch != 1 && ch != 2) FAIL("unsupported channel count %u", ch);
    if (bits != 8 && bits != 16) FAIL("unsupported bit depth %u (8 or 16)", bits);
    if (rate < 4000 || rate > 192000) FAIL("unsupported sample rate %u", rate);
    uint32_t bpf = (uint32_t)ch * (bits / 8u);
    uint32_t frames = pcm_len / bpf;
    if (!frames) FAIL("no audio frames");
    if (frames > KB_SOUND_MAX_FRAMES) FAIL("sound too long");
    kb_sound *s = sound_alloc(frames, (uint8_t)ch, rate);
    if (!s) FAIL("out of memory");
    size_t n = (size_t)frames * ch;
    if (bits == 16) for (size_t i = 0; i < n; i++) s->data[i] = (int16_t)rd16(pcm + i * 2);
    else            for (size_t i = 0; i < n; i++) s->data[i] = (int16_t)(((int)pcm[i] - 128) * 256);
    return s;
#undef FAIL
}

kb_sound *kb_sound_load_wav_file(const char *path, char *err, size_t errlen) {
    if (!path) return NULL;
    FILE *f = fopen(path, "rb");
    if (!f) { if (err) snprintf(err, errlen, "cannot open %s", path); return NULL; }
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long sz = ftell(f);
    if (sz <= 0 || (unsigned long)sz > KB_WAV_MAX_BYTES) { fclose(f); if (err) snprintf(err, errlen, "bad file size"); return NULL; }
    rewind(f);
    uint8_t *buf = (uint8_t *)malloc((size_t)sz);
    if (!buf) { fclose(f); return NULL; }
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    kb_sound *s = kb_sound_load_wav_mem(buf, got, err, errlen);
    free(buf);
    return s;
}

kb_sound *kb_sound_sweep(kb_wave wave, float f0, float f1, float duration, float volume) {
    if (!(duration > 0.0f) || duration > 30.0f || !(f0 > 0.0f) || !(f1 > 0.0f) || f0 > 20000.0f || f1 > 20000.0f) return NULL;
    uint32_t frames = (uint32_t)(duration * KB_AUDIO_RATE);
    kb_sound *s = sound_alloc(frames ? frames : 1, 1, KB_AUDIO_RATE);
    if (!s) return NULL;
    double phase = 0.0;
    uint32_t noise = 0x12345678u;
    float amp = clamp01(volume) * 32767.0f * 0.8f;
    uint32_t atk = KB_AUDIO_RATE / 400, rel = KB_AUDIO_RATE / 40;   /* 2.5 ms / 25 ms */
    float held = 0.0f;
    for (uint32_t i = 0; i < s->frames; i++) {
        double t = (double)i / s->frames;
        double f = f0 + (f1 - f0) * t;
        phase += f / KB_AUDIO_RATE;
        phase -= floor(phase);
        float x;
        switch (wave) {
        case KB_WAVE_SQUARE:   x = phase < 0.5 ? 0.6f : -0.6f; break;
        case KB_WAVE_TRIANGLE: x = (float)(phase < 0.5 ? 4.0 * phase - 1.0 : 3.0 - 4.0 * phase); break;
        case KB_WAVE_SAW:      x = (float)(2.0 * phase - 1.0) * 0.6f; break;
        case KB_WAVE_SINE:     x = (float)sin(2.0 * M_PI * phase); break;
        default: {
            /* sample-and-hold noise, re-sampled at the requested frequency */
            if (phase < f / KB_AUDIO_RATE) { noise ^= noise << 13; noise ^= noise >> 17; noise ^= noise << 5; held = (float)(int32_t)noise / 2147483648.0f; }
            x = held * 0.6f;
        }
        }
        float env = 1.0f;
        if (i < atk) env = (float)i / atk;
        if (s->frames - i < rel) { float e2 = (float)(s->frames - i) / rel; if (e2 < env) env = e2; }
        s->data[i] = (int16_t)lrintf(x * env * amp);
    }
    return s;
}

kb_sound *kb_sound_tone(kb_wave wave, float freq, float duration, float volume) {
    return kb_sound_sweep(wave, freq, freq, duration, volume);
}

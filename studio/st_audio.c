/* Kirabako Studio: sound made from settings (effects and tunes), WAV files, and importing sound files (decoded by st_decode.c).
 * Everything is 16-bit mono at ST_SOUND_RATE. The game plays the WAV files the Studio writes, so a sound is the same
 * in the Studio, the simulator and on the console. */
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "st_project.h"
#include "kirabako/kb_audio.h"

#define TWO_PI 6.283185307179586

double st_note_hz(int note) { return 440.0 * pow(2.0, (note - 69) / 12.0); }

/* one oscillator step: phase in [0, 1); noise holds a random value for each period */
typedef struct { double phase; uint32_t rng; double held; } osc;

static double osc_next(osc *o, int wave, double hz, double duty) {
    double step = hz / ST_SOUND_RATE;
    double p = o->phase;
    o->phase += step;
    bool wrapped = false;
    while (o->phase >= 1.0) { o->phase -= 1.0; wrapped = true; }
    switch (wave) {
    case ST_WAVE_SQUARE: return p < duty ? 1.0 : -1.0;
    case ST_WAVE_TRIANGLE: return p < 0.5 ? 4.0 * p - 1.0 : 3.0 - 4.0 * p;
    case ST_WAVE_SAW: return 2.0 * p - 1.0;
    case ST_WAVE_SINE: return sin(TWO_PI * p);
    default:   /* noise: a new random level twice per period, so the pitch still colours it */
        if (wrapped || (p < 0.5 && o->phase >= 0.5) || o->held == 0.0) {
            uint32_t x = o->rng ? o->rng : 0x2545F491u;
            x ^= x << 13; x ^= x >> 17; x ^= x << 5;
            o->rng = x;
            o->held = (double)(int32_t)x / 2147483648.0;
        }
        return o->held;
    }
}

static int16_t to16(double v) {
    v *= 32767.0;
    if (v > 32767.0) v = 32767.0;
    if (v < -32768.0) v = -32768.0;
    return (int16_t)lrint(v);
}

int16_t *st_sfx_render(const st_sfx *s, int *frames) {
    int ms = s->attack + s->hold + s->decay;
    if (ms < 1) ms = 1;
    int n = (int)((long)ST_SOUND_RATE * ms / 1000);
    if (n < 1) n = 1;
    int16_t *out = malloc((size_t)n * sizeof *out);
    if (!out) return NULL;
    osc o = { 0, 0x1234567u, 0 };
    double f0 = s->freq > 0 ? s->freq : 1, f1 = s->freq_end > 0 ? s->freq_end : f0;
    double total = n, a = s->attack * (ST_SOUND_RATE / 1000.0), h = s->hold * (ST_SOUND_RATE / 1000.0);
    double d = s->decay * (ST_SOUND_RATE / 1000.0), duty = (s->duty < 5 ? 5 : s->duty > 95 ? 95 : s->duty) / 100.0;
    double arp_at = s->arp_time * (ST_SOUND_RATE / 1000.0), vol = s->volume / 100.0 * 0.8;
    for (int i = 0; i < n; i++) {
        double t = i / total;
        double hz = f0 * pow(f1 / f0, t);   /* slides evenly in pitch */
        if (s->arp && s->arp_time > 0 && i >= arp_at) hz *= pow(2.0, s->arp / 12.0);
        if (s->vib_depth) hz *= pow(2.0, s->vib_depth / 10.0 * sin(TWO_PI * s->vib_speed / 10.0 * i / ST_SOUND_RATE) / 12.0);
        double env = i < a ? i / a : i < a + h ? 1.0 : d > 0 && n - 1 > a + h ? (n - 1 - i) / (n - 1 - a - h) : 0.0;   /* ends at 0 */
        if (env < 0) env = 0;
        out[i] = to16(osc_next(&o, s->wave, hz, duty) * env * vol);
    }
    *frames = n;
    return out;
}

int st_tune_note_start(const st_tune *t, int ch, int step) {
    for (int k = step; k >= 0; k--) {
        int v = t->note[ch][k];
        if (v >= ST_NOTE_LOW) return k;
        if (v != ST_NOTE_HOLD) return -1;
    }
    return -1;
}

int st_tune_note_end(const st_tune *t, int ch, int start) {
    int k = start + 1;
    while (k < t->steps && t->note[ch][k] == ST_NOTE_HOLD) k++;
    return k;
}

void st_tune_set_length(st_tune *t, int ch, int start, int len) {
    if (start < 0 || start >= t->steps || t->note[ch][start] < ST_NOTE_LOW) return;
    if (len < 1) len = 1;
    if (start + len > t->steps) len = t->steps - start;
    int old_end = st_tune_note_end(t, ch, start), end = start + len;
    for (int k = start + 1; k < end; k++) { t->note[ch][k] = ST_NOTE_HOLD; t->fx[ch][k] = ST_FX_NONE; }
    for (int k = end; k < old_end; k++) t->note[ch][k] = ST_NOTE_REST;          /* shorter */
    for (int k = end; k < t->steps && t->note[ch][k] == ST_NOTE_HOLD; k++)      /* the rest of a note it covered */
        t->note[ch][k] = ST_NOTE_REST;
}

void st_tune_clear(st_tune *t, int ch) {
    for (int c = 0; c < ST_TUNE_CHANNELS; c++)
        if (ch < 0 || c == ch) { memset(t->note[c], 0, sizeof t->note[c]); memset(t->fx[c], 0, sizeof t->fx[c]); }
}

/* how far (in semitones) an effect moves the note `age` seconds into it (`len` seconds long) */
static double fx_pitch(int fx, double age, double len) {
    static const int major[3] = { 0, 4, 7 }, minor[3] = { 0, 3, 7 };
    switch (fx) {
    case ST_FX_TRILL: return ((int)(age * 16.0) & 1) ? 2.0 : 0.0;                 /* with the note above, 16 a second */
    case ST_FX_VIBRATO: return 0.35 * sin(2.0 * 3.14159265358979 * 6.0 * age) * (age < 0.08 ? age / 0.08 : 1.0);
    case ST_FX_SLIDE_UP: return 12.0 * age / len;                                   /* up an octave over the note */
    case ST_FX_SLIDE_DOWN: return -12.0 * age / len;
    case ST_FX_BEND: return age < 0.1 ? -2.0 * (1.0 - age / 0.1) : 0.0;            /* from a tone below */
    case ST_FX_MAJOR: return major[(int)(age * 30.0) % 3];                          /* a chord, played very fast */
    case ST_FX_MINOR: return minor[(int)(age * 30.0) % 3];
    default: return 0.0;
    }
}

int16_t *st_tune_render(const st_tune *t, int *frames) {
    int bpm = t->bpm < 30 ? 30 : t->bpm, steps = t->steps < 1 ? 1 : t->steps;
    double step_len = 60.0 / bpm / 4.0 * ST_SOUND_RATE;
    int n = (int)lround(step_len * steps);
    if (n < 1) n = 1;
    float *mix = calloc((size_t)n, sizeof *mix);
    int16_t *out = malloc((size_t)n * sizeof *out);
    if (!mix || !out) { free(mix); free(out); return NULL; }
    for (int c = 0; c < ST_TUNE_CHANNELS; c++) {
        osc o = { 0, 0x51ED270Bu + (uint32_t)c * 7919u, 0 };
        double vol = t->volume[c] / 100.0 * 0.3, decay = t->decay[c] * (ST_SOUND_RATE / 1000.0);
        double attack = 0.003 * ST_SOUND_RATE, release = 0.006 * ST_SOUND_RATE;
        int note = 0, fx = ST_FX_NONE;
        long started = 0;
        double len = 1;
        for (int k = 0; k < steps; k++) {
            int v = t->note[c][k];
            if (v >= ST_NOTE_LOW) {
                note = v;
                started = lround(k * step_len);
                fx = t->fx[c][k] < ST_FX_COUNT ? t->fx[c][k] : ST_FX_NONE;
                len = (st_tune_note_end(t, c, k) - k) * step_len / ST_SOUND_RATE;
            } else if (v == ST_NOTE_REST) note = 0;
            if (!note) continue;
            /* does the note go on in the next step? if not, it fades out quickly at the end of this one */
            int next = k + 1 < steps ? t->note[c][k + 1] : ST_NOTE_REST;
            bool goes_on = next == ST_NOTE_HOLD;
            long from = lround(k * step_len), to = lround((k + 1) * step_len);
            if (to > n) to = n;
            double hz = st_note_hz(note);
            for (long i = from; i < to; i++) {
                double age = (double)(i - started), env = age < attack ? age / attack : 1.0;
                if (decay > 0) env *= age < decay ? 1.0 - age / decay : 0.0;
                if (fx == ST_FX_SHORT) {                    /* cut off after 60 ms */
                    double cut = 0.06 * ST_SOUND_RATE;
                    if (age > cut) env *= age < cut + release ? 1.0 - (age - cut) / release : 0.0;
                } else if (fx == ST_FX_ECHO) {              /* struck again every half step, each time softer */
                    double seg = step_len / 2;
                    int nseg = (int)(age / seg);
                    double in = age - nseg * seg;
                    env = (in < attack ? in / attack : 1.0) * pow(0.55, nseg);
                    if (seg - in < release) env *= (seg - in) / release;
                }
                if (!goes_on && to - i < release) env *= (to - i) / release;
                double f = fx == ST_FX_NONE || fx == ST_FX_SHORT || fx == ST_FX_ECHO ? hz
                         : hz * pow(2.0, fx_pitch(fx, age / ST_SOUND_RATE, len) / 12.0);
                mix[i] += (float)(osc_next(&o, t->wave[c], f, 0.5) * env * vol);
            }
        }
    }
    for (int i = 0; i < n; i++) out[i] = to16(mix[i]);
    free(mix);
    *frames = n;
    return out;
}

static void le16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void le32(uint8_t *p, uint32_t v) { le16(p, v & 0xFFFF); le16(p + 2, v >> 16); }

uint8_t *st_wav_encode(const int16_t *pcm, int frames, int rate, size_t *len) {
    size_t data = (size_t)frames * 2;
    uint8_t *w = malloc(44 + data);
    if (!w) return NULL;
    memcpy(w, "RIFF", 4);
    le32(w + 4, (uint32_t)(36 + data));
    memcpy(w + 8, "WAVEfmt ", 8);
    le32(w + 16, 16);
    le16(w + 20, 1);              /* PCM */
    le16(w + 22, 1);              /* mono */
    le32(w + 24, (uint32_t)rate);
    le32(w + 28, (uint32_t)rate * 2);
    le16(w + 32, 2);
    le16(w + 34, 16);
    memcpy(w + 36, "data", 4);
    le32(w + 40, (uint32_t)data);
    for (int i = 0; i < frames; i++) le16(w + 44 + 2 * i, (uint16_t)pcm[i]);
    *len = 44 + data;
    return w;
}

bool st_audio_import(const char *src, const char *dst, bool trim, bool normalise, int *frames, char *err, int errlen) {
    FILE *f = fopen(src, "rb");
    if (!f) { snprintf(err, (size_t)errlen, "cannot open %s", src); return false; }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size <= 0 || (unsigned long)size > KB_WAV_MAX_BYTES) { fclose(f); snprintf(err, (size_t)errlen, "%s is empty or larger than %u MB", src, KB_WAV_MAX_BYTES >> 20); return false; }
    uint8_t *bytes = malloc((size_t)size);
    bool ok = bytes && fread(bytes, 1, (size_t)size, f) == (size_t)size;
    fclose(f);
    if (!ok) { free(bytes); snprintf(err, (size_t)errlen, "cannot read %s", src); return false; }
    char why[160] = "";
    kb_sound *s = st_decode_audio(bytes, (size_t)size, src, why, sizeof why);
    free(bytes);
    if (!s) { snprintf(err, (size_t)errlen, "Cannot import %s: %s", src, why); return false; }
    /* mono, then 22,050 Hz (straight-line steps between samples) */
    double ratio = (double)s->rate / ST_SOUND_RATE;
    long n = (long)floor((double)s->frames / ratio);
    if (n < 1) n = 1;
    float *m = malloc((size_t)n * sizeof *m);
    if (!m) { kb_sound_free(s); snprintf(err, (size_t)errlen, "out of memory"); return false; }
    for (long i = 0; i < n; i++) {
        double pos = i * ratio;
        uint32_t a = (uint32_t)pos, b = a + 1 < s->frames ? a + 1 : a;
        double fr = pos - a, va = 0, vb = 0;
        for (int c = 0; c < s->channels; c++) {
            va += s->data[(size_t)a * s->channels + (size_t)c];
            vb += s->data[(size_t)b * s->channels + (size_t)c];
        }
        m[i] = (float)((va + (vb - va) * fr) / s->channels / 32768.0);
    }
    kb_sound_free(s);
    long from = 0, to = n;
    float peak = 0;
    for (long i = 0; i < n; i++) if (fabsf(m[i]) > peak) peak = fabsf(m[i]);
    if (trim && peak > 0) {   /* quieter than 1% of the loudest point counts as silence */
        while (from < to && fabsf(m[from]) < peak * 0.01f) from++;
        while (to > from && fabsf(m[to - 1]) < peak * 0.01f) to--;
        if (to <= from) { from = 0; to = n; }
    }
    long most = ((long)KB_WAV_MAX_BYTES - 44) / 2;   /* the biggest WAV the Studio and the console read */
    if (most > (long)KB_SOUND_MAX_FRAMES) most = (long)KB_SOUND_MAX_FRAMES;
    if (to - from > most) {
        free(m);
        snprintf(err, (size_t)errlen, "Cannot import %s: it is %ld minutes long; a sound can be up to %ld", src, (to - from) / ST_SOUND_RATE / 60, most / ST_SOUND_RATE / 60);
        return false;
    }
    double gain = normalise && peak > 0 ? 0.95 / peak : 1.0;
    int count = (int)(to - from);
    int16_t *pcm = malloc((size_t)count * sizeof *pcm);
    if (!pcm) { free(m); snprintf(err, (size_t)errlen, "out of memory"); return false; }
    for (int i = 0; i < count; i++) pcm[i] = to16(m[from + i] * gain);
    free(m);
    size_t len;
    uint8_t *wav = st_wav_encode(pcm, count, ST_SOUND_RATE, &len);
    free(pcm);
    if (!wav) { snprintf(err, (size_t)errlen, "out of memory"); return false; }
    FILE *o = fopen(dst, "wb");
    ok = o && fwrite(wav, 1, len, o) == len;
    if (o && fclose(o) != 0) ok = false;
    free(wav);
    if (!ok) { snprintf(err, (size_t)errlen, "cannot write %s", dst); return false; }
    *frames = count;
    return true;
}

/* ------------------------------------------------------------------ an audio file's part, its note */
int st_audio_length(const st_audio *a) {
    int end = a->trim_end > 0 && a->trim_end <= a->frames ? a->trim_end : a->frames;
    int n = end - a->trim_start;
    return n > 0 ? n : 0;
}

int16_t *st_audio_read(const char *project_dir, const st_audio *a, int *frames) {
    char path[1300], err[160];
    snprintf(path, sizeof path, "%s/sounds/%s.wav", project_dir, a->file);
    kb_sound *s = kb_sound_load_wav_file(path, err, sizeof err);
    if (!s) return NULL;
    int total = (int)s->frames;
    int from = a->trim_start < total ? a->trim_start : total;
    int to = a->trim_end > 0 && a->trim_end <= total ? a->trim_end : total;
    int n = to > from ? to - from : 0;
    int16_t *out = n ? malloc(sizeof *out * (size_t)n) : NULL;
    if (out)
        for (int i = 0; i < n; i++) {   /* mono: a stereo file (not made by the Studio) is mixed down */
            size_t k = (size_t)(from + i);
            out[i] = s->channels == 2 ? (int16_t)(((int)s->data[k * 2] + s->data[k * 2 + 1]) / 2) : s->data[k];
        }
    kb_sound_free(s);
    if (frames) *frames = out ? n : 0;
    return out;
}

/* YIN's difference function on the loudest stretch: the first clear dip is one period of the note */
int st_audio_find_note(const int16_t *pcm, int frames, int rate, double *hz) {
    if (hz) *hz = 0;
    const int W = 2048;
    int tmin = rate / 2000, tmax = rate / 30;   /* 30 Hz .. 2 kHz */
    if (!pcm || rate <= 0 || frames < W + tmax + 2 || tmin < 2) return -1;
    long best = -1;
    int from = 0;
    for (int s = 0; s + W + tmax < frames; s += W / 2) {   /* the loudest window, away from a quiet start */
        long e = 0;
        for (int i = s; i < s + W; i += 4) e += labs((long)pcm[i]);
        if (e > best) { best = e; from = s; }
    }
    if (best < (long)W / 4 * 300) return -1;   /* near silence */
    double *d = malloc(sizeof *d * (size_t)(tmax + 1));
    if (!d) return -1;
    d[0] = 1;
    double sum = 0;
    for (int t = 1; t <= tmax; t++) {
        double acc = 0;
        for (int i = from; i < from + W; i++) {
            double x = (double)pcm[i] - (double)pcm[i + t];
            acc += x * x;
        }
        sum += acc;
        d[t] = sum > 0 ? acc * t / sum : 1;   /* cumulative mean normalised */
    }
    int tau = -1;
    for (int t = tmin; t < tmax; t++)
        if (d[t] < 0.15) {
            while (t + 1 < tmax && d[t + 1] < d[t]) t++;
            tau = t;
            break;
        }
    if (tau < 0) {   /* no clear dip: the deepest, if deep enough */
        int bt = tmin;
        for (int t = tmin; t < tmax; t++) if (d[t] < d[bt]) bt = t;
        if (d[bt] < 0.35) tau = bt;
    }
    double t = tau;
    if (tau > tmin && tau < tmax) {   /* between samples */
        double a = d[tau - 1], b = d[tau], c = d[tau + 1], den = a - 2 * b + c;
        if (den != 0) t = tau + 0.5 * (a - c) / den;
    }
    free(d);
    if (tau < 0) return -1;
    double f = rate / t;
    if (hz) *hz = f;
    int note = (int)lround(69.0 + 12.0 * log2(f / 440.0));
    return note < 0 ? -1 : note > 127 ? 127 : note;
}

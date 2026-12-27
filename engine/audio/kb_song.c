/* Kirabako — songs: the JSON reader, the sequencer and the synthesiser (see kb_song.h). */
#include "kirabako/kb_song.h"
#include "kirabako/kb_json.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

const char *const kb_song_source_ids[KB_SRC_COUNT] = { "square", "triangle", "saw", "sine", "noise", "sample" };

#define AMP        6000.0f   /* a full-velocity note at full volume (sample units): eight of them still fit */
#define CTRL       32        /* frames between pitch updates (slides and vibrato change smoothly enough) */
#define PREVIEW    8
#define SINE_N     1024

/* ------------------------------------------------------------------ the player */
typedef struct svoice {
    bool on, released;
    int track;                 /* the song's track, or -1 for a preview voice */
    int id;                    /* preview voices: the caller's id */
    int pitch;
    float gain;                /* velocity and volume */
    double age, rel_age;       /* seconds since the note started / was let go */
    float env, rel_from;
    double phase, inc;         /* oscillators: 0..1 and the step a frame */
    double spos, sstep;        /* samples: position and step, in sample frames */
    uint16_t lfsr;
    uint32_t end_tick;
    uint64_t order;
    int ctrl;                  /* frames until the next pitch update */
    kb_song_instrument pinst;  /* preview voices: their own copy of the instrument (last: start_voice keeps it) */
} svoice;

typedef struct player {
    const kb_song *song;
    float volume, bpm;         /* bpm 0: the song's */
    double tick;               /* where it is, in ticks */
    uint32_t processed;        /* the next tick whose notes have not been started */
    bool seq;                  /* still reading notes (false once a song without a loop has ended) */
    bool mute[KB_SONG_TRACKS];
    int next[KB_SONG_TRACKS];  /* each track's next note */
    svoice v[KB_SONG_TRACKS][KB_SONG_POLY];
    svoice pv[PREVIEW];
    uint64_t order;
    bool metro, click_on;
    double click_age;
    float click_hz;
} player;

static player G;
static float SINE[SINE_N + 1];
static bool sine_ready;

static void sine_init(void) {
    if (sine_ready) return;
    for (int i = 0; i <= SINE_N; i++) SINE[i] = (float)sin(2.0 * M_PI * i / SINE_N);
    sine_ready = true;
}
static float sine_at(double phase) {
    double x = phase * SINE_N;
    int i = (int)x;
    if (i < 0) i = 0;
    if (i >= SINE_N) i = SINE_N - 1;
    float t = (float)(x - i);
    return SINE[i] + (SINE[i + 1] - SINE[i]) * t;
}

float kb_song_bpm_at(const kb_song *s, double tick) {
    float b = s->bpm;
    for (int i = 0; i < s->ntempos && s->tempo[i].tick <= tick; i++) b = s->tempo[i].bpm;
    return b;
}
/* the tempo where it is: the song's, or in proportion to the one that was asked for */
static double song_bpm(const player *p) {
    if (!p->song) return p->bpm > 0 ? p->bpm : 120.0;
    double b = kb_song_bpm_at(p->song, floor(p->tick + 1e-9));
    return p->bpm > 0 && p->song->bpm > 0 ? b * p->bpm / p->song->bpm : b;
}
static uint32_t song_end(const kb_song *s) {
    if (s->loop && s->loop_end > s->loop_start && s->loop_end <= s->length) return s->loop_end;
    return s->length;
}

/* the first note of a track that starts at or after tick t */
static int first_from(const kb_song_track *tr, uint32_t t) {
    int lo = 0, hi = tr->nnotes;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (tr->notes[mid].start < t) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

static void release(svoice *v) {
    if (v->on && !v->released) { v->released = true; v->rel_age = 0; v->rel_from = v->env; }
}
static void release_all(player *p) {
    for (int k = 0; k < KB_SONG_TRACKS; k++)
        for (int i = 0; i < KB_SONG_POLY; i++) release(&p->v[k][i]);
}

static void seek(player *p, uint32_t t) {
    p->tick = t;
    p->processed = t;
    for (int k = 0; k < KB_SONG_TRACKS; k++) p->next[k] = p->song && k < p->song->ntracks ? first_from(&p->song->track[k], t) : 0;
}

static void start_voice(svoice *v, int track, int pitch, int vel, float volume, uint64_t order) {
    memset(v, 0, offsetof(svoice, pinst));
    v->on = true;
    v->track = track;
    v->pitch = pitch;
    v->gain = (float)vel / 127.0f * volume;
    v->lfsr = 0x4a3bu;
    v->order = order;
    v->ctrl = 0;
}

static void note_on(player *p, int k, const kb_song_note *n) {
    svoice *slot = NULL;
    for (int i = 0; i < KB_SONG_POLY && !slot; i++) if (!p->v[k][i].on) slot = &p->v[k][i];
    if (!slot) {   /* the oldest gives way */
        slot = &p->v[k][0];
        for (int i = 1; i < KB_SONG_POLY; i++) if (p->v[k][i].order < slot->order) slot = &p->v[k][i];
    }
    start_voice(slot, k, n->pitch, n->vel, 1.0f, ++p->order);
    slot->end_tick = n->start + (n->len ? n->len : 1);
}

/* the notes that start and end on tick t */
static void do_tick(player *p, uint32_t t) {
    const kb_song *s = p->song;
    uint32_t end = song_end(s);
    if (t >= end) {
        if (s->loop && end > s->loop_start) {
            release_all(p);
            seek(p, s->loop_start);
            t = s->loop_start;
        } else {
            release_all(p);
            p->seq = false;
            return;
        }
    }
    for (int k = 0; k < s->ntracks; k++) {
        for (int i = 0; i < KB_SONG_POLY; i++) {
            svoice *v = &p->v[k][i];
            if (v->on && !v->released && v->end_tick <= t) release(v);
        }
        const kb_song_track *tr = &s->track[k];
        while (p->next[k] < tr->nnotes && tr->notes[p->next[k]].start <= t) {
            const kb_song_note *n = &tr->notes[p->next[k]++];
            if (!p->mute[k] && !tr->mute && n->start + n->len > t) note_on(p, k, n);
        }
    }
    if (p->metro && t % KB_SONG_PPQ == 0) {
        p->click_age = 0;
        p->click_on = true;
        int bpb = s->beats_per_bar > 0 ? s->beats_per_bar : 4;
        p->click_hz = (t / KB_SONG_PPQ) % (uint32_t)bpb == 0 ? 1760.0f : 1175.0f;
    }
    p->processed = t + 1;
}

static void update_pitch(svoice *v, const kb_song_instrument *in) {
    double semi = v->pitch;
    if (in->slide != 0 && in->slide_time > 0 && v->age < in->slide_time) semi += in->slide * (1.0 - v->age / in->slide_time);
    if (in->vibrato > 0 && in->vibrato_hz > 0 && v->age > in->vibrato_delay)
        semi += in->vibrato * sin(2.0 * M_PI * in->vibrato_hz * (v->age - in->vibrato_delay));
    if (in->source == KB_SRC_SAMPLE) {
        const kb_sound *s = in->sample;
        v->sstep = s ? (double)s->rate / KB_AUDIO_RATE * pow(2.0, (semi - in->root) / 12.0) : 0;
    } else {
        double hz = 440.0 * pow(2.0, (semi - 69.0) / 12.0);
        v->inc = hz / KB_AUDIO_RATE * (in->source == KB_SRC_NOISE ? 8.0 : 1.0);
        if (v->inc > 0.49 && in->source != KB_SRC_NOISE) v->inc = 0.49;
    }
    v->ctrl = CTRL;
}

static float envelope(svoice *v, const kb_song_instrument *in) {
    float a = in->attack > 0.001f ? in->attack : 0.001f, d = in->decay > 0 ? in->decay : 0, s = in->sustain;
    if (s < 0) s = 0;
    if (s > 1) s = 1;
    float e;
    if (v->released) {
        float r = in->release > 0.005f ? in->release : 0.005f;
        e = v->rel_from * (float)(1.0 - v->rel_age / r);
        if (e <= 0) { v->on = false; return 0; }
        return e;
    }
    if (v->age < a) e = (float)(v->age / a);
    else if (v->age < a + d) e = 1.0f - (1.0f - s) * (float)((v->age - a) / d);
    else {
        e = s;
        if (s <= 0) { v->on = false; return 0; }   /* a drum-like sound that has faded out */
    }
    v->env = e;
    return e;
}

/* one frame of one voice (mono, before its gain), and its clock moves on */
static float voice_frame(svoice *v, const kb_song_instrument *in) {
    if (v->ctrl <= 0) update_pitch(v, in);
    v->ctrl--;
    float e = envelope(v, in);
    if (!v->on) return 0;
    float w = 0;
    switch (in->source) {
    case KB_SRC_SQUARE: {
        float pw = in->pulse > 0.05f ? (in->pulse < 0.95f ? in->pulse : 0.95f) : 0.05f;
        w = v->phase < pw ? 1.0f : -1.0f;
        break;
    }
    case KB_SRC_TRIANGLE: w = v->phase < 0.5 ? (float)(4.0 * v->phase - 1.0) : (float)(3.0 - 4.0 * v->phase); break;
    case KB_SRC_SAW: w = (float)(2.0 * v->phase - 1.0); break;
    case KB_SRC_SINE: w = sine_at(v->phase); break;
    case KB_SRC_NOISE: w = (v->lfsr & 1u) ? 1.0f : -1.0f; break;
    case KB_SRC_SAMPLE: {
        const kb_sound *s = in->sample;
        if (!s || !s->data || s->frames < 2) { v->on = false; return 0; }
        bool looping = !v->released && in->loop_end > in->loop_start + 1 && in->loop_end <= s->frames;
        if (looping && v->spos >= in->loop_end) {
            const double part = (double)(in->loop_end - in->loop_start);
            v->spos -= part;
            if (v->spos >= in->loop_end) v->spos = in->loop_start + fmod(v->spos - in->loop_start, part);   /* a step longer than the loop */
        }
        if (v->spos >= (double)(s->frames - 1)) { v->on = false; return 0; }
        uint32_t i = (uint32_t)v->spos;
        float t = (float)(v->spos - i);
        float a0, a1;
        if (s->channels == 2) {
            a0 = 0.5f * ((float)s->data[i * 2] + (float)s->data[i * 2 + 1]);
            a1 = 0.5f * ((float)s->data[i * 2 + 2] + (float)s->data[i * 2 + 3]);
        } else {
            a0 = s->data[i];
            a1 = s->data[i + 1];
        }
        w = (a0 + (a1 - a0) * t) / 32768.0f * 1.6f;   /* samples are usually louder than the waves: about level */
        v->spos += v->sstep;
        break;
    }
    default: break;
    }
    if (in->source != KB_SRC_SAMPLE) {
        v->phase += v->inc;
        if (v->phase >= 1.0) {
            v->phase -= floor(v->phase);
            if (in->source == KB_SRC_NOISE) {
                uint16_t b = (uint16_t)(((v->lfsr >> 0) ^ (v->lfsr >> 1)) & 1u);
                v->lfsr = (uint16_t)((v->lfsr >> 1) | (b << 14));
            }
        }
    }
    double dt = 1.0 / KB_AUDIO_RATE;
    v->age += dt;
    if (v->released) v->rel_age += dt;
    return w * e;
}

static bool player_busy(const player *p) {
    if (p->song && p->seq) return true;
    for (int k = 0; k < KB_SONG_TRACKS; k++)
        for (int i = 0; i < KB_SONG_POLY; i++) if (p->v[k][i].on) return true;
    for (int i = 0; i < PREVIEW; i++) if (p->pv[i].on) return true;
    return p->click_on;
}

/* adds frames to buf; returns false when there was nothing */
static bool player_mix(player *p, float *buf, int frames) {
    if (!player_busy(p)) {
        if (p->song && !p->seq) p->song = NULL;   /* a song without a loop is over once its last note has faded */
        return false;
    }
    sine_init();
    const kb_song *s = p->song;
    double tpf = s ? song_bpm(p) * KB_SONG_PPQ / 60.0 / KB_AUDIO_RATE : 0;   /* ticks a frame */
    for (int f = 0; f < frames; f++) {
        if (s && p->seq) {
            uint32_t cur = (uint32_t)p->tick;
            for (int guard = 0; p->seq && p->processed <= cur && guard < 64; guard++) {
                do_tick(p, p->processed);
                cur = (uint32_t)p->tick;   /* back at the loop's start after a loop */
                if (s->ntempos) tpf = song_bpm(p) * KB_SONG_PPQ / 60.0 / KB_AUDIO_RATE;
            }
            p->tick += tpf;
        }
        float l = 0, r = 0;
        if (s) {
            for (int k = 0; k < s->ntracks && k < KB_SONG_TRACKS; k++) {
                const kb_song_track *tr = &s->track[k];
                float gl = tr->volume * (tr->pan > 0 ? 1.0f - tr->pan : 1.0f), gr = tr->volume * (tr->pan < 0 ? 1.0f + tr->pan : 1.0f);
                for (int i = 0; i < KB_SONG_POLY; i++) {
                    svoice *v = &p->v[k][i];
                    if (!v->on) continue;
                    float x = voice_frame(v, &tr->inst) * v->gain * AMP;
                    l += x * gl;
                    r += x * gr;
                }
            }
        }
        for (int i = 0; i < PREVIEW; i++) {
            svoice *v = &p->pv[i];
            if (!v->on) continue;
            float x = voice_frame(v, &v->pinst) * v->gain * AMP;
            l += x;
            r += x;
        }
        if (p->click_on) {
            float c = (float)(sin(2.0 * M_PI * p->click_hz * p->click_age) * exp(-p->click_age * 90.0)) * 5000.0f;
            l += c;
            r += c;
            p->click_age += 1.0 / KB_AUDIO_RATE;
            if (p->click_age >= 0.05) p->click_on = false;
        }
        buf[f * 2] += l * p->volume;
        buf[f * 2 + 1] += r * p->volume;
    }
    return true;
}

static void player_start(player *p, const kb_song *s, float volume, double from_beat) {
    memset(p->v, 0, sizeof p->v);
    p->song = s;
    p->volume = volume < 0 ? 0 : volume > 1 ? 1 : volume;
    p->bpm = 0;
    p->seq = s != NULL;
    p->click_on = false;
    memset(p->mute, 0, sizeof p->mute);
    if (!s) return;
    double t = from_beat * KB_SONG_PPQ;
    if (!(t >= 0)) t = 0;
    if (t >= song_end(s)) t = s->loop ? s->loop_start : 0;
    seek(p, (uint32_t)t);
}

/* ------------------------------------------------------------------ the global player (under the audio lock) */
void kb_song_play(const kb_song *s, float volume, double from_beat) {
    kb_audio__lock();
    bool metro = G.metro;
    player_start(&G, s, volume, from_beat);
    G.metro = metro;
    kb_audio__unlock();
}
void kb_song_stop(void) {
    kb_audio__lock();
    G.song = NULL;
    G.seq = false;
    memset(G.v, 0, sizeof G.v);
    kb_audio__unlock();
}
bool kb_song_playing(void) {
    kb_audio__lock();
    bool r = G.song != NULL;
    kb_audio__unlock();
    return r;
}
const kb_song *kb_song_current(void) {
    kb_audio__lock();
    const kb_song *s = G.song;
    kb_audio__unlock();
    return s;
}
double kb_song_beat(void) {
    kb_audio__lock();
    double b = G.song ? G.tick / KB_SONG_PPQ : -1;
    kb_audio__unlock();
    return b;
}
void kb_song_jump(double beat) {
    kb_audio__lock();
    if (G.song) {
        release_all(&G);
        double t = beat * KB_SONG_PPQ;
        if (!(t >= 0)) t = 0;
        if (t >= song_end(G.song)) t = song_end(G.song) - 1;
        seek(&G, (uint32_t)t);
        G.seq = true;
    }
    kb_audio__unlock();
}
bool kb_song_jump_marker(const char *name) {
    const kb_song *s = kb_song_current();
    int m = s ? kb_song_find_marker(s, name) : -1;
    if (m < 0) return false;
    kb_song_jump((double)s->marker[m].tick / KB_SONG_PPQ);
    return true;
}
void kb_song_set_tempo(float bpm) {
    kb_audio__lock();
    G.bpm = bpm >= 20 && bpm <= 400 ? bpm : 0;
    kb_audio__unlock();
}
float kb_song_tempo(void) {
    kb_audio__lock();
    float b = (float)song_bpm(&G);
    kb_audio__unlock();
    return b;
}
void kb_song_mute(int track, bool mute) {
    if (track < 0 || track >= KB_SONG_TRACKS) return;
    kb_audio__lock();
    G.mute[track] = mute;
    if (mute) for (int i = 0; i < KB_SONG_POLY; i++) release(&G.v[track][i]);
    kb_audio__unlock();
}
bool kb_song_muted(int track) { return track >= 0 && track < KB_SONG_TRACKS && G.mute[track]; }
void kb_song_set_volume(float v) {
    kb_audio__lock();
    G.volume = v < 0 ? 0 : v > 1 ? 1 : v;
    kb_audio__unlock();
}
void kb_song_swap(const kb_song *s) {
    kb_audio__lock();
    if (G.song && s) {
        G.song = s;
        for (int k = s->ntracks; k < KB_SONG_TRACKS; k++)
            for (int i = 0; i < KB_SONG_POLY; i++) G.v[k][i].on = false;
        uint32_t end = song_end(s);
        if (G.tick >= end) { release_all(&G); G.tick = s->loop ? s->loop_start : 0; G.processed = (uint32_t)G.tick; }
        for (int k = 0; k < KB_SONG_TRACKS; k++) G.next[k] = k < s->ntracks ? first_from(&s->track[k], G.processed) : 0;
        G.seq = true;
    }
    kb_audio__unlock();
}
void kb_song_metronome(bool on) {
    kb_audio__lock();
    G.metro = on;
    kb_audio__unlock();
}
void kb_song_note_on(const kb_song_instrument *inst, int pitch, int vel, float volume, int id) {
    if (!inst || pitch < 0 || pitch > 127) return;
    kb_audio__lock();
    svoice *slot = NULL;
    for (int i = 0; i < PREVIEW && !slot; i++) if (G.pv[i].on && G.pv[i].id == id && !G.pv[i].released) slot = &G.pv[i];
    for (int i = 0; i < PREVIEW && !slot; i++) if (!G.pv[i].on) slot = &G.pv[i];
    if (!slot) {
        slot = &G.pv[0];
        for (int i = 1; i < PREVIEW; i++) if (G.pv[i].order < slot->order) slot = &G.pv[i];
    }
    start_voice(slot, -1, pitch, vel < 1 ? 1 : vel > 127 ? 127 : vel, volume < 0 ? 0 : volume > 1 ? 1 : volume, ++G.order);
    slot->pinst = *inst;
    slot->id = id;
    if (G.volume <= 0 && !G.song) G.volume = 1;
    kb_audio__unlock();
}
void kb_song_note_off(int id) {
    kb_audio__lock();
    for (int i = 0; i < PREVIEW; i++) if (G.pv[i].on && G.pv[i].id == id) release(&G.pv[i]);
    kb_audio__unlock();
}
void kb_song_notes_off(void) {
    kb_audio__lock();
    for (int i = 0; i < PREVIEW; i++) release(&G.pv[i]);
    kb_audio__unlock();
}

void kb_song_notes_silence(void) {
    kb_audio__lock();
    for (int i = 0; i < PREVIEW; i++) G.pv[i].on = false;
    kb_audio__unlock();
}

bool kb_song__mix(float *buf, int frames) { return player_mix(&G, buf, frames); }
void kb_song__reset(void) {
    memset(&G, 0, sizeof G);
    G.volume = 1;
}

int kb_song_render(const kb_song *s, int16_t *out, int frames) {
    if (!s || !out || frames <= 0) return 0;
    player *p = calloc(1, sizeof *p);
    float *buf = calloc(1024 * 2, sizeof *buf);
    if (!p || !buf) { free(p); free(buf); return 0; }
    player_start(p, s, 1.0f, 0);
    int done = 0;
    while (done < frames) {
        int n = frames - done < 1024 ? frames - done : 1024;
        memset(buf, 0, sizeof(float) * 2 * (size_t)n);
        if (!player_mix(p, buf, n)) break;
        for (int i = 0; i < n * 2; i++) {
            float x = buf[i];
            out[done * 2 + i] = (int16_t)(x > 32767 ? 32767 : x < -32768 ? -32768 : lrintf(x));
        }
        done += n;
    }
    free(p);
    free(buf);
    return done;
}

/* ------------------------------------------------------------------ songs */
void kb_song_free(kb_song *s) {
    if (!s) return;
    kb_audio__lock();
    if (G.song == s) { G.song = NULL; G.seq = false; memset(G.v, 0, sizeof G.v); }
    kb_audio__unlock();
    for (int k = 0; k < KB_SONG_TRACKS; k++) {
        free(s->track[k].notes);
        if (s->owned[k]) kb_sound_free(s->owned[k]);
    }
    free(s);
}

double kb_song_beats(const kb_song *s) { return s ? (double)s->length / KB_SONG_PPQ : 0; }
double kb_song_seconds_at(const kb_song *s, double beat) {
    if (!s || s->bpm <= 0 || !(beat > 0)) return 0;
    double at = 0, sec = 0, bpm = s->bpm;
    for (int i = 0; i < s->ntempos; i++) {
        double b = (double)s->tempo[i].tick / KB_SONG_PPQ;
        if (b >= beat) break;
        sec += (b - at) * 60.0 / bpm;
        at = b;
        bpm = s->tempo[i].bpm;
    }
    return sec + (beat - at) * 60.0 / bpm;
}
double kb_song_seconds(const kb_song *s) { return kb_song_seconds_at(s, kb_song_beats(s)); }
int kb_song_find_marker(const kb_song *s, const char *name) {
    if (!s || !name) return -1;
    for (int i = 0; i < s->nmarkers; i++) if (!strcmp(s->marker[i].name, name)) return i;
    return -1;
}

static int note_cmp(const void *x, const void *y) {
    const kb_song_note *a = x, *b = y;
    if (a->start != b->start) return a->start < b->start ? -1 : 1;
    return (int)a->pitch - (int)b->pitch;
}

#define FAIL(...) do { if (err && errlen) snprintf(err, errlen, __VA_ARGS__); goto fail; } while (0)

static double num(const kb_json *o, const char *key, double def, double lo, double hi) {
    double v = kb_json_number(kb_json_get(o, key), def);
    if (!(v >= lo)) v = lo;
    if (v > hi) v = hi;
    return v;
}

/* "start len pitch vel start len pitch vel ..." */
static bool parse_notes(kb_song_track *tr, const char *text, char *err, size_t errlen) {
    long vals[4];
    int nv = 0, cap = 0;
    for (const char *c = text; ; ) {
        while (*c == ' ' || *c == '\n' || *c == '\t' || *c == ',') c++;
        if (!*c) break;
        if (*c < '0' || *c > '9') { snprintf(err, errlen, "track \"%s\": notes are numbers", tr->name); return false; }
        long v = 0;
        while (*c >= '0' && *c <= '9') {
            v = v * 10 + (*c++ - '0');
            if (v > 100000000L) { snprintf(err, errlen, "track \"%s\": a number in the notes is too big", tr->name); return false; }
        }
        vals[nv++] = v;
        if (nv < 4) continue;
        nv = 0;
        if (vals[0] >= KB_SONG_MAX_TICKS || vals[1] < 1 || vals[1] > KB_SONG_MAX_TICKS || vals[2] > 127 || vals[3] < 1 || vals[3] > 127) {
            snprintf(err, errlen, "track \"%s\": note %d is out of range (start, length, pitch 0..127, velocity 1..127)", tr->name,
                     tr->nnotes + 1);
            return false;
        }
        if (tr->nnotes == KB_SONG_MAX_NOTES) { snprintf(err, errlen, "track \"%s\": more than %d notes", tr->name, KB_SONG_MAX_NOTES); return false; }
        if (tr->nnotes == cap) {
            cap = cap ? cap * 2 : 64;
            kb_song_note *n = realloc(tr->notes, sizeof *n * (size_t)cap);
            if (!n) { snprintf(err, errlen, "out of memory"); return false; }
            tr->notes = n;
        }
        tr->notes[tr->nnotes++] = (kb_song_note){ (uint32_t)vals[0], (uint32_t)vals[1], (uint8_t)vals[2], (uint8_t)vals[3] };
    }
    if (nv) { snprintf(err, errlen, "track \"%s\": the notes are four numbers each", tr->name); return false; }
    if (tr->nnotes > 1) qsort(tr->notes, (size_t)tr->nnotes, sizeof *tr->notes, note_cmp);
    return true;
}

kb_song *kb_song_load_json(const char *text, size_t len, kb_song_sample_fn load, void *ud, char *err, size_t errlen) {
    kb_json_doc doc;
    memset(&doc, 0, sizeof doc);
    kb_song *s = calloc(1, sizeof *s);
    if (!s) { if (err && errlen) snprintf(err, errlen, "out of memory"); return NULL; }
    if (!kb_json_parse(text, len, &doc)) FAIL("line %d: %s", doc.error_line, doc.error);
    const kb_json *root = doc.root;
    if (!root || root->type != KB_JSON_OBJECT) FAIL("a song is a JSON object");
    if (kb_json_number(kb_json_get(root, "kirabako_song"), 0) != 1) FAIL("not a Kirabako song (\"kirabako_song\": 1)");
    s->bpm = (float)num(root, "bpm", 120, 20, 400);
    s->beats_per_bar = (int)num(root, "beats_per_bar", 4, 1, 16);
    s->length = (uint32_t)num(root, "length", KB_SONG_PPQ * 16, 1, KB_SONG_MAX_TICKS);
    s->loop = kb_json_bool(kb_json_get(root, "loop"), false);
    s->loop_start = (uint32_t)num(root, "loop_start", 0, 0, s->length - 1);
    s->loop_end = (uint32_t)num(root, "loop_end", 0, 0, s->length);
    if (s->loop_end && s->loop_end <= s->loop_start) s->loop_end = 0;
    const kb_json *ms = kb_json_get(root, "markers");
    if (ms && ms->type == KB_JSON_ARRAY)
        for (const kb_json *m = ms->child; m && s->nmarkers < KB_SONG_MARKERS; m = m->next) {
            kb_song_marker *mk = &s->marker[s->nmarkers++];
            snprintf(mk->name, sizeof mk->name, "%s", kb_json_string(kb_json_get(m, "name"), ""));
            mk->tick = (uint32_t)num(m, "tick", 0, 0, s->length - 1);
        }
    const kb_json *tc = kb_json_get(root, "tempos");
    if (tc && tc->type == KB_JSON_ARRAY)
        for (const kb_json *m = tc->child; m && s->ntempos < KB_SONG_TEMPOS; m = m->next) {
            kb_song_tempo_change c = { (uint32_t)num(m, "tick", 0, 0, s->length - 1), (float)num(m, "bpm", 120, 20, 400) };
            int at = s->ntempos++;
            for (; at > 0 && s->tempo[at - 1].tick > c.tick; at--) s->tempo[at] = s->tempo[at - 1];
            s->tempo[at] = c;
        }
    const kb_json *ts = kb_json_get(root, "tracks");
    if (!ts || ts->type != KB_JSON_ARRAY) FAIL("a song needs \"tracks\" (a list)");
    if (ts->length > KB_SONG_TRACKS) FAIL("more than %d tracks", KB_SONG_TRACKS);
    for (const kb_json *t = ts->child; t; t = t->next) {
        int k = s->ntracks++;
        kb_song_track *tr = &s->track[k];
        snprintf(tr->name, sizeof tr->name, "%s", kb_json_string(kb_json_get(t, "name"), ""));
        tr->volume = (float)num(t, "volume", 0.8, 0, 1);
        tr->pan = (float)num(t, "pan", 0, -1, 1);
        tr->mute = kb_json_bool(kb_json_get(t, "mute"), false);
        const kb_json *in = kb_json_get(t, "instrument");
        kb_song_instrument *ins = &tr->inst;
        const char *wave = kb_json_string(kb_json_get(in, "wave"), "square");
        ins->source = -1;
        for (int w = 0; w < KB_SRC_COUNT; w++) if (!strcmp(wave, kb_song_source_ids[w])) ins->source = w;
        if (ins->source < 0) FAIL("track \"%s\": unknown wave \"%s\"", tr->name, wave);
        ins->pulse = (float)num(in, "pulse", 0.5, 0.05, 0.95);
        ins->attack = (float)num(in, "attack", 0.005, 0, 10);
        ins->decay = (float)num(in, "decay", 0.1, 0, 10);
        ins->sustain = (float)num(in, "sustain", 0.7, 0, 1);
        ins->release = (float)num(in, "release", 0.1, 0, 10);
        ins->slide = (float)num(in, "slide", 0, -48, 48);
        ins->slide_time = (float)num(in, "slide_time", 0, 0, 10);
        ins->vibrato = (float)num(in, "vibrato", 0, 0, 12);
        ins->vibrato_hz = (float)num(in, "vibrato_hz", 5, 0, 50);
        ins->vibrato_delay = (float)num(in, "vibrato_delay", 0, 0, 10);
        ins->root = (int)num(in, "root", 60, 0, 127);
        if (ins->source == KB_SRC_SAMPLE) {
            const char *path = kb_json_string(kb_json_get(in, "sample"), "");
            if (!path[0]) FAIL("track \"%s\": a sample instrument needs \"sample\"", tr->name);
            if (!load) FAIL("track \"%s\": cannot load the sample %s here", tr->name, path);
            char e2[160] = "";
            kb_sound *snd = load(ud, path, e2, sizeof e2);
            if (!snd) FAIL("track \"%s\": sample %s: %s", tr->name, path, e2);
            s->owned[k] = snd;
            ins->sample = snd;
            ins->loop_start = (uint32_t)num(in, "loop_start", 0, 0, snd->frames);
            ins->loop_end = (uint32_t)num(in, "loop_end", 0, 0, snd->frames);
        }
        const char *notes = kb_json_string(kb_json_get(t, "notes"), "");
        char e3[160] = "";
        if (!parse_notes(tr, notes, e3, sizeof e3)) FAIL("%s", e3);
    }
    kb_json_free(&doc);
    return s;
fail:
    kb_json_free(&doc);
    kb_song_free(s);
    return NULL;
}

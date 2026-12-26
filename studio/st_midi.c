/* Kirabako Studio: a MIDI file (Standard MIDI File, format 0 or 1) made into a song.
 *
 * Each MIDI channel with notes becomes a track (up to 8: those with the most notes), its instrument chosen from the
 * channel's General MIDI program (a piano a soft square, a bass a triangle, strings a sawtooth, ...); channel 10,
 * the drums, becomes a noise track with kicks low, snares in the middle and cymbals high. The tempo and its changes
 * are kept (a slow-down written as very many small ones is thinned out); of the time signatures, the first. The file is untrusted input: every
 * length is checked, and a damaged file is refused with what is wrong. */
#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "st_project.h"

#define MAX_EVENTS 4000000L          /* a bound on the work a hostile file can ask for */
#define MAX_COLLECT (ST_SONG_TRACKS * ST_SONG_MAX_NOTES * 2)

typedef struct { uint32_t start, len; uint8_t pitch, vel, chan; } mnote;
typedef struct {
    mnote *n;
    long count, cap;
    bool overflow;
} notes;

static bool push(notes *ns, uint32_t start, uint32_t end, int pitch, int vel, int chan) {
    if (ns->count >= MAX_COLLECT) { ns->overflow = true; return true; }
    if (ns->count == ns->cap) {
        long cap = ns->cap ? ns->cap * 2 : 1024;
        mnote *m = realloc(ns->n, sizeof *m * (size_t)cap);
        if (!m) return false;
        ns->n = m;
        ns->cap = cap;
    }
    ns->n[ns->count++] = (mnote){ start, end > start ? end - start : 1, (uint8_t)pitch, (uint8_t)(vel < 1 ? 1 : vel), (uint8_t)chan };
    return true;
}

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static unsigned be16(const uint8_t *p) { return (unsigned)p[0] << 8 | p[1]; }

/* a variable-length number (at most four bytes); false past the end */
static bool vlq(const uint8_t *d, size_t end, size_t *at, uint32_t *out) {
    uint32_t v = 0;
    for (int k = 0; k < 4; k++) {
        if (*at >= end) return false;
        uint8_t b = d[(*at)++];
        v = (v << 7) | (b & 0x7F);
        if (!(b & 0x80)) { *out = v; return true; }
    }
    return false;
}

/* General MIDI programs, in groups of eight: a name and how it is played here */
static const struct { const char *name; int source, pulse, attack, decay, sustain, release; } GM[16] = {
    { "Piano", ST_SRC_SQUARE, 30, 2, 400, 35, 200 },     { "Bells", ST_SRC_SINE, 50, 1, 600, 0, 300 },
    { "Organ", ST_SRC_SQUARE, 50, 5, 50, 90, 80 },       { "Guitar", ST_SRC_SAW, 50, 2, 300, 30, 150 },
    { "Bass", ST_SRC_TRIANGLE, 50, 2, 150, 80, 80 },     { "Strings", ST_SRC_SAW, 50, 80, 200, 80, 300 },
    { "Ensemble", ST_SRC_SAW, 50, 100, 200, 75, 350 },   { "Brass", ST_SRC_SQUARE, 40, 25, 150, 75, 150 },
    { "Reed", ST_SRC_SQUARE, 20, 15, 100, 80, 120 },     { "Flute", ST_SRC_SINE, 50, 30, 100, 85, 150 },
    { "Lead", ST_SRC_SQUARE, 50, 5, 100, 75, 120 },      { "Pad", ST_SRC_SAW, 50, 250, 300, 70, 500 },
    { "Effects", ST_SRC_SINE, 50, 50, 300, 60, 400 },    { "World", ST_SRC_TRIANGLE, 50, 2, 250, 40, 150 },
    { "Percussion", ST_SRC_TRIANGLE, 50, 1, 150, 0, 60 }, { "Sound effects", ST_SRC_NOISE, 50, 10, 300, 40, 200 },
};

/* General MIDI drum keys as noise pitches: low thuds low, cymbals high */
static int drum_pitch(int key) {
    switch (key) {
    case 35: case 36: return 36;                                   /* kicks */
    case 37: case 38: case 39: case 40: return 64;                 /* snares, rimshot, clap */
    case 42: case 44: return 100;                                  /* closed and pedal hi-hats */
    case 46: return 94;                                            /* open hi-hat */
    case 41: case 43: return 46;                                   /* low toms */
    case 45: case 47: return 52;
    case 48: case 50: return 58;                                   /* high toms */
    case 49: case 52: case 55: case 57: return 106;                /* crashes */
    case 51: case 53: case 59: return 110;                         /* rides */
    default: return key;
    }
}

static void add_msg(char *msg, int cap, const char *text) {
    size_t n = strlen(msg);
    if (n && n + 2 < (size_t)cap) { msg[n++] = ' '; msg[n] = 0; }
    snprintf(msg + n, (size_t)cap - n, "%s", text);
}

int st_project_song_from_midi(st_project *p, const uint8_t *d, size_t len, const char *name, char *msg, int msglen) {
    msg[0] = 0;
#define FAIL(...) do { snprintf(msg, (size_t)msglen, __VA_ARGS__); goto fail; } while (0)
    notes ns = { 0 };
    if (len < 14 || memcmp(d, "MThd", 4)) FAIL("not a MIDI file (it does not start with MThd)");
    uint32_t hl = be32(d + 4);
    if (hl < 6 || hl > len - 8) FAIL("a damaged MIDI file (its header)");
    unsigned format = be16(d + 8), ntracks = be16(d + 10), division = be16(d + 12);
    if (format > 1) FAIL("a MIDI file of format %u (only formats 0 and 1, the usual ones, can be read)", format);
    if (division & 0x8000) FAIL("a MIDI file timed in SMPTE frames (not beats): it cannot be read");
    if (division == 0) FAIL("a damaged MIDI file (no ticks a beat)");
    struct { uint32_t tick; double us; } tempo[512];   /* every tempo in the file, sorted: they may be in any track */
    int ntempo = 0;
    bool more_tempos = false;         /* some were left out */
    int ts_num = 0, ts_den = 4;
    int program[16];
    for (int c = 0; c < 16; c++) program[c] = -1;
    long events = 0;
    size_t at = 8 + hl;
    for (unsigned tr = 0; tr < ntracks && at + 8 <= len; ) {
        uint32_t clen = be32(d + at + 4);
        bool is_track = !memcmp(d + at, "MTrk", 4);
        if (clen > len - at - 8) FAIL("a damaged MIDI file (track %u is cut short)", tr + 1);
        size_t pos = at + 8, end = at + 8 + clen;
        at = end;
        if (!is_track) continue;   /* other chunks are skipped */
        tr++;
        uint32_t open[16][128];   /* a sounding note's start + 1 (0: none) and its velocity */
        uint8_t openv[16][128];
        memset(open, 0, sizeof open);
        uint32_t tick = 0;
        uint8_t status = 0;
        while (pos < end) {
            if (++events > MAX_EVENTS) FAIL("a MIDI file with too many events");
            uint32_t delta;
            if (!vlq(d, end, &pos, &delta)) FAIL("a damaged MIDI file (a time in track %u)", tr);
            tick += delta;
            if (tick > 0x7FFFFFFFu) FAIL("a MIDI file far too long");
            if (pos >= end) break;
            uint8_t b = d[pos];
            if (b & 0x80) { status = b; pos++; }
            else if (status < 0x80 || status >= 0xF0) FAIL("a damaged MIDI file (data with no event in track %u)", tr);
            if (status == 0xFF) {   /* meta */
                if (pos >= end) break;
                uint8_t type = d[pos++];
                uint32_t ml;
                if (!vlq(d, end, &pos, &ml) || ml > end - pos) FAIL("a damaged MIDI file (a meta event in track %u)", tr);
                if (type == 0x51 && ml == 3) {
                    double us = (double)((uint32_t)d[pos] << 16 | (uint32_t)d[pos + 1] << 8 | d[pos + 2]);
                    int k = 0;
                    while (k < ntempo && tempo[k].tick < tick) k++;
                    if (us <= 0) {
                        /* nothing: a tempo of no time a beat */
                    } else if (k < ntempo && tempo[k].tick == tick) tempo[k].us = us;
                    else if (ntempo < 512) {
                        memmove(&tempo[k + 1], &tempo[k], sizeof tempo[0] * (size_t)(ntempo - k));
                        tempo[k].tick = tick;
                        tempo[k].us = us;
                        ntempo++;
                    } else more_tempos = true;
                }
                if (type == 0x58 && ml >= 2 && ts_num == 0) { ts_num = d[pos]; ts_den = 1 << (d[pos + 1] < 6 ? d[pos + 1] : 6); }
                pos += ml;
                status = 0;   /* meta and sysex end running status */
                if (type == 0x2F) break;
                continue;
            }
            if (status == 0xF0 || status == 0xF7) {   /* sysex: skipped */
                uint32_t sl;
                if (!vlq(d, end, &pos, &sl) || sl > end - pos) FAIL("a damaged MIDI file (a sysex in track %u)", tr);
                pos += sl;
                status = 0;
                continue;
            }
            if (status > 0xF0) FAIL("a damaged MIDI file (an unexpected event in track %u)", tr);
            int kind = status & 0xF0, ch = status & 0x0F;
            int need = kind == 0xC0 || kind == 0xD0 ? 1 : 2;
            if (pos + (size_t)need > end) FAIL("a damaged MIDI file (an event cut short in track %u)", tr);
            int a1 = d[pos] & 0x7F, a2 = need == 2 ? d[pos + 1] & 0x7F : 0;
            pos += (size_t)need;
            bool on = kind == 0x90 && a2 > 0, off = kind == 0x80 || (kind == 0x90 && a2 == 0);
            if (on || off) {
                if (open[ch][a1]) {   /* the same key again (or let go): the sounding one ends here */
                    if (!push(&ns, open[ch][a1] - 1, tick, a1, openv[ch][a1], ch)) FAIL("out of memory");
                    open[ch][a1] = 0;
                }
                if (on) { open[ch][a1] = tick + 1; openv[ch][a1] = (uint8_t)a2; }
            } else if (kind == 0xC0 && program[ch] < 0) program[ch] = a1;
        }
        for (int c = 0; c < 16; c++)   /* notes still sounding when the track ends */
            for (int k = 0; k < 128; k++)
                if (open[c][k] && !push(&ns, open[c][k] - 1, tick, k, openv[c][k], c)) FAIL("out of memory");
    }
    if (!ns.count) FAIL("the MIDI file has no notes");
    /* which channels: the eight with the most notes, in channel order */
    long per[16] = { 0 };
    for (long i = 0; i < ns.count; i++) per[ns.n[i].chan]++;
    bool keep[16] = { false };
    int kept = 0, used = 0;
    for (int c = 0; c < 16; c++) used += per[c] > 0;
    for (int k = 0; k < ST_SONG_TRACKS; k++) {
        int best = -1;
        for (int c = 0; c < 16; c++) if (per[c] && !keep[c] && (best < 0 || per[c] > per[best])) best = c;
        if (best < 0) break;
        keep[best] = true;
        kept++;
    }
    int si = st_project_add_song(p, name);
    if (si < 0) FAIL("a project can have up to %d songs (or the name \"%s\" is taken)", ST_MAX_SONGS, name);
    st_song *s = &p->song[si];
    st_song_delete_track(s, 0);
    double bpm = ntempo ? 60000000.0 / tempo[0].us : 120.0;   /* (one that comes a little late still is the first) */
    s->bpm = bpm < 20 ? 20 : bpm > 400 ? 400 : (int)(bpm + 0.5);
    if (ts_num > 0) {
        int q = ts_num * 4;   /* a bar in quarter notes, the song's beats */
        s->beats_per_bar = q % ts_den == 0 ? q / ts_den : ts_num;
        if (s->beats_per_bar < 1) s->beats_per_bar = 1;
        if (s->beats_per_bar > 16) s->beats_per_bar = 16;
    }
    int track_of[16];
    for (int c = 0; c < 16; c++) track_of[c] = -1;
    for (int c = 0; c < 16; c++) {
        if (!keep[c]) continue;
        int g = program[c] < 0 ? 0 : program[c] / 8;
        bool drums = c == 9;
        int k = st_song_add_track(s, drums ? "Drums" : GM[g].name, drums ? ST_SRC_NOISE : GM[g].source);
        if (k < 0) break;
        track_of[c] = k;
        if (!drums) {
            st_instrument *in = &s->track[k].inst;
            in->pulse = GM[g].pulse;
            in->attack = GM[g].attack;
            in->decay = GM[g].decay;
            in->sustain = GM[g].sustain;
            in->release = GM[g].release;
        }
        for (int j = 0; j < k; j++)   /* two tracks of the same kind: numbered */
            if (!strcmp(s->track[j].name, s->track[k].name)) { snprintf(s->track[k].name, ST_NAME_MAX, "%s %d", drums ? "Drums" : GM[g].name, k + 1); break; }
    }
    long maxend = 0;
    bool full = false, too_long = false;
    long limit = (long)ST_SONG_MAX_BARS * s->beats_per_bar * ST_SONG_PPQ;
    for (long i = 0; i < ns.count; i++) {
        const mnote *m = &ns.n[i];
        int k = track_of[m->chan];
        if (k < 0) continue;
        long start = (long)(((uint64_t)m->start * ST_SONG_PPQ + division / 2) / division);
        long l = (long)(((uint64_t)m->len * ST_SONG_PPQ + division / 2) / division);
        if (l < 1) l = 1;
        if (start >= limit) { too_long = true; continue; }
        if (start + l > limit) l = limit - start;
        int pitch = m->chan == 9 ? drum_pitch(m->pitch) : m->pitch;
        if (st_song_add_note(&s->track[k], (int)start, (int)l, pitch, m->vel) < 0) { full = true; continue; }
        if (start + l > maxend) maxend = start + l;
    }
    int bar = s->beats_per_bar * ST_SONG_PPQ;
    s->bars = (int)((maxend + bar - 1) / bar);
    if (s->bars < 1) s->bars = 1;
    if (s->bars > ST_SONG_MAX_BARS) s->bars = ST_SONG_MAX_BARS;
    /* the tempo's changes: those that change it by a whole beat a minute, and when there are too many, the bigger ones */
    for (int step = 1, tries = 0; tries < 12; step = step * 3 / 2 + 1, tries++) {
        s->ntempos = 0;
        int last = s->bpm;
        bool fits = true;
        for (int k = 1; k < ntempo && fits; k++) {
            long at = (long)(((uint64_t)tempo[k].tick * ST_SONG_PPQ + division / 2) / division);
            double q = 60000000.0 / tempo[k].us;
            int b = q < 20 ? 20 : q > 400 ? 400 : (int)(q + 0.5);
            bool final = k == ntempo - 1 && b != last;   /* where it ends up is always kept */
            if ((abs(b - last) < step && !final) || at >= st_song_length(s)) continue;
            fits = st_song_set_tempo(s, (int)at, b) >= 0;
            last = b;
        }
        if (fits) { if (step > 1) more_tempos = true; break; }
        s->ntempos = 0;
    }
    char t[200];
    if (kept < used) { snprintf(t, sizeof t, "Kept %d of its %d instruments (those with the most notes).", kept, used); add_msg(msg, msglen, t); }
    if (more_tempos) { snprintf(t, sizeof t, "Its tempo changes very often: the %d biggest changes were kept.", s->ntempos); add_msg(msg, msglen, t); }
    if (too_long) add_msg(msg, msglen, "Notes past bar 999 were left out.");
    if (full || ns.overflow) { snprintf(t, sizeof t, "A track holds up to %d notes: some were left out.", ST_SONG_MAX_NOTES); add_msg(msg, msglen, t); }
    free(ns.n);
    return si;
fail:
    free(ns.n);
    return -1;
#undef FAIL
}

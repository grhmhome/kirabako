/* Songs for the example games, written as notes in text and laid out as a person would in the music editor: a lead, a
 * bass, a chord pattern and drums, each its own track. */
#ifndef EX_SONG_H
#define EX_SONG_H
#include "ex_kit.h"

#define EX_BAR (4 * ST_SONG_PPQ)

/* "C5:2 F#5:1 -:4": notes (or a rest) and how many eighths each lasts; a string a bar */
static inline void ex_line(st_strack *t, int bar, const char *notes) {
    int at = bar * EX_BAR, end = at + EX_BAR;
    for (const char *c = notes; *c;) {
        while (*c == ' ') c++;
        if (!*c) break;
        int pitch = -1;
        if (*c == '-') c++;
        else {
            static const int step[7] = { 9, 11, 0, 2, 4, 5, 7 };   /* A B C D E F G */
            if (*c < 'A' || *c > 'G') ex_die(notes);
            pitch = step[*c++ - 'A'];
            if (*c == '#') { pitch++; c++; }
            pitch += (*c++ - '0' + 1) * 12;
        }
        if (*c++ != ':') ex_die(notes);
        int len = (*c++ - '0') * ST_SONG_PPQ / 2;
        if (pitch >= 0 && st_song_add_note(t, at, len - 4, pitch, 100) < 0) ex_die("a note that does not fit");
        at += len;
    }
    if (at != end) ex_die(notes);
}

typedef struct { int root; bool minor; } ex_chord;   /* root: a MIDI note around C3 (48) */

/* the tracks under the lead: 1 bass, 2 chords, 3 drums; style 0 a light step, 1 driving */
static inline void ex_backing(st_song *s, int style) {
    int b = st_song_add_track(s, "Bass", ST_SRC_TRIANGLE), c = st_song_add_track(s, "Chords", ST_SRC_SQUARE), d = st_song_add_track(s, "Drums", ST_SRC_NOISE);
    if (b != 1 || c != 2 || d != 3) ex_die("cannot add tracks");
    s->track[1].volume = 80;
    s->track[2].volume = 20;
    s->track[2].inst.pulse = 25;
    s->track[2].inst.decay = style ? 80 : 160;
    s->track[2].inst.sustain = 15;
    s->track[3].volume = 40;
    s->track[3].inst.decay = 60;
    s->track[3].inst.sustain = 0;
}
static inline void ex_backing_bar(st_song *s, int bar, ex_chord ch, int style, bool fill) {
    const int E = ST_SONG_PPQ / 2, at = bar * EX_BAR;
    static const int light[8] = { 0, -1, 7, -1, 12, -1, 7, -1 }, drive[8] = { 0, 0, 12, 0, 7, 0, 12, 7 };
    for (int i = 0; i < 8; i++) {
        int n = style ? drive[i] : light[i];
        if (n >= 0) st_song_add_note(&s->track[1], at + i * E, (style ? E : 2 * E) - 6, ch.root - 12 + n, i ? 85 : 110);
    }
    const int tones[3] = { ch.root + 12, ch.root + (ch.minor ? 15 : 16), ch.root + 19 };
    if (style) for (int i = 0; i < 16; i++) st_song_add_note(&s->track[2], at + i * E / 2, E / 2, tones[i % 3], i % 4 ? 70 : 100);
    else for (int i = 1; i < 8; i += 2) for (int k = 0; k < 3; k++) st_song_add_note(&s->track[2], at + i * E, E - 4, tones[k], 85);
    for (int i = 0; i < 8; i++) st_song_add_note(&s->track[3], at + i * E, E / 2, 100, i % 2 ? 45 : 65);
    st_song_add_note(&s->track[3], at, E, 38, 125);
    st_song_add_note(&s->track[3], at + 4 * E + (style ? 0 : E), E, 38, 115);
    st_song_add_note(&s->track[3], at + 2 * E, E, 66, 110);
    st_song_add_note(&s->track[3], at + 6 * E, E, 66, 110);
    if (fill) for (int i = 0; i < 4; i++) st_song_add_note(&s->track[3], at + 7 * E + i * E / 4, E / 4, 70, 70 + i * 12);
}

static inline st_song *ex_song(st_project *p, const char *name, int bpm, int bars, bool loop) {
    int i = st_project_add_song(p, name);
    if (i < 0) ex_die("cannot add a song");
    st_song *s = &p->song[i];
    s->bpm = bpm;
    s->bars = bars;
    s->loop = loop;
    s->track[0].volume = 55;
    s->track[0].inst.pulse = 25;
    s->track[0].inst.vib_depth = 2;
    s->track[0].inst.vib_delay = 180;
    return s;
}
#endif

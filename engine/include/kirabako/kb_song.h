/* Kirabako — songs: notes played by a small synthesiser in the mixer, so music costs kilobytes, not megabytes.
 *
 * A song has up to 8 tracks. Each track has an instrument (a waveform — square with a pulse width, triangle,
 * sawtooth, sine, noise — or a PCM sample with a root note and loop points), an ADSR envelope, a pitch slide and
 * vibrato, a volume and a pan, and notes: start and length in ticks (KB_SONG_PPQ ticks a beat), a MIDI pitch and a
 * velocity. Songs have a tempo, beats in a bar, a length, an optional loop and named markers ("chorus") to jump to.
 *
 * One song plays at a time, on the music bus, from the mixer (kb_audio_mix): its position is exact, which is what
 * a rhythm game needs (kb_song_beat). Songs are loaded from JSON (songs/<name>.json in a cartridge; the format is
 * in docs/LUA_API.md and written by Kirabako Studio). A few "preview" voices let an editor play single notes. */
#ifndef KIRABAKO_KB_SONG_H
#define KIRABAKO_KB_SONG_H

#include "kb_audio.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KB_SONG_PPQ        48        /* ticks a beat: 1/32 notes and 1/16 triplets land on whole ticks */
#define KB_SONG_TRACKS     8
#define KB_SONG_MARKERS    16
#define KB_SONG_MAX_NOTES  8192      /* a track */
#define KB_SONG_MAX_TICKS  (KB_SONG_PPQ * 4 * 1000)   /* a thousand 4/4 bars */
#define KB_SONG_POLY       8         /* notes sounding at once in a track (chords); the oldest gives way */
#define KB_SONG_NAME       32
#define KB_SONG_TEMPOS     32        /* tempo changes inside a song */

typedef enum kb_song_source {
    KB_SRC_SQUARE = 0, KB_SRC_TRIANGLE, KB_SRC_SAW, KB_SRC_SINE, KB_SRC_NOISE, KB_SRC_SAMPLE, KB_SRC_COUNT
} kb_song_source;
extern const char *const kb_song_source_ids[KB_SRC_COUNT];   /* "square", "triangle", "saw", "sine", "noise", "sample" */

typedef struct kb_song_instrument {
    int   source;                         /* kb_song_source */
    float pulse;                          /* square: the part of each wave that is high, 0.05..0.95 (0.5 a plain square) */
    float attack, decay, sustain, release;/* seconds, seconds, level 0..1, seconds */
    float slide, slide_time;              /* the note starts `slide` semitones away and reaches its pitch in slide_time s */
    float vibrato, vibrato_hz, vibrato_delay;   /* depth in semitones, speed, seconds before it starts */
    const kb_sound *sample;               /* KB_SRC_SAMPLE: the sound (mono or stereo, any rate) */
    int   root;                           /* the MIDI note the sample plays at its own speed */
    uint32_t loop_start, loop_end;        /* sample frames; held notes repeat this part (loop_end 0: no loop) */
} kb_song_instrument;

typedef struct kb_song_note { uint32_t start, len; uint8_t pitch, vel; } kb_song_note;   /* ticks; MIDI 0..127; 1..127 */

typedef struct kb_song_track {
    char name[KB_SONG_NAME];
    kb_song_instrument inst;
    float volume, pan;                    /* 0..1, -1 (left) .. 1 (right) */
    bool  mute;
    int   nnotes;
    kb_song_note *notes;                  /* sorted by start */
} kb_song_track;

typedef struct kb_song_marker { char name[KB_SONG_NAME]; uint32_t tick; } kb_song_marker;

typedef struct kb_song_tempo_change { uint32_t tick; float bpm; } kb_song_tempo_change;

typedef struct kb_song {
    float    bpm;                         /* 20..400, from the start */
    int      ntempos;
    kb_song_tempo_change tempo[KB_SONG_TEMPOS];   /* later changes, sorted by tick */
    int      beats_per_bar;               /* 1..16 */
    uint32_t length;                      /* ticks; the song ends (or loops) here */
    bool     loop;
    uint32_t loop_start, loop_end;        /* ticks; loop_end 0: the length */
    int      ntracks;
    kb_song_track track[KB_SONG_TRACKS];
    int      nmarkers;
    kb_song_marker marker[KB_SONG_MARKERS];
    kb_sound *owned[KB_SONG_TRACKS];      /* samples loaded with the song, freed with it */
} kb_song;

/* Loads a sample a song names (a path in the cartridge). Return NULL with err set on failure. */
typedef kb_sound *(*kb_song_sample_fn)(void *ud, const char *path, char *err, size_t errlen);

/* Parse a song. Samples are loaded with `load` (NULL: a song naming samples fails). Untrusted input: every
 * number is checked and limited. */
kb_song *kb_song_load_json(const char *text, size_t len, kb_song_sample_fn load, void *ud, char *err, size_t errlen);
void     kb_song_free(kb_song *s);                /* stops it first if it is playing */
double   kb_song_beats(const kb_song *s);         /* its length in beats */
double   kb_song_seconds(const kb_song *s);       /* at its own tempo (and its changes) */
double   kb_song_seconds_at(const kb_song *s, double beat);   /* from the start to a beat */
float    kb_song_bpm_at(const kb_song *s, double tick);
int      kb_song_find_marker(const kb_song *s, const char *name);   /* -1 if none */

/* ---- the player (one song at a time, on the music bus) ---- */
void   kb_song_play(const kb_song *s, float volume, double from_beat);   /* the song must stay alive while it plays */
void   kb_song_stop(void);
bool   kb_song_playing(void);
const kb_song *kb_song_current(void);
double kb_song_beat(void);                 /* where it is, in beats from the start (-1 when nothing plays) */
void   kb_song_jump(double beat);          /* sounding notes stop; the next ones play from there */
bool   kb_song_jump_marker(const char *name);
void   kb_song_set_tempo(float bpm);       /* 0: the song's own. A song that changes tempo keeps its changes, in proportion */
float  kb_song_tempo(void);                /* beats a minute now */
void   kb_song_mute(int track, bool mute); /* 0-based; for the playing song */
bool   kb_song_muted(int track);
void   kb_song_set_volume(float v);
/* For an editor: put an edited copy in place of the playing song without stopping (same position; the old one
 * can be freed after this returns). */
void   kb_song_swap(const kb_song *s);
void   kb_song_metronome(bool on);         /* a click on every beat, a higher one on each bar */
/* Single notes on the preview voices (an editor's keyboard): id is the caller's, to stop it again. */
void   kb_song_note_on(const kb_song_instrument *inst, int pitch, int vel, float volume, int id);
void   kb_song_note_off(int id);
void   kb_song_notes_off(void);
void   kb_song_notes_silence(void);        /* preview voices stop at once (before freeing a sample they play) */

/* Render a song offline into interleaved stereo frames, on a player of its own (tests, an editor's waveform):
 * returns the frames written (fewer when the song ends first). */
int    kb_song_render(const kb_song *s, int16_t *out, int frames);

/* ---- for the mixer (kb_audio.c) ---- */
/* Adds this many stereo frames of song and preview voices to buf (interleaved floats, sample units).
 * Returns false when nothing is playing (buf untouched). Called with the audio lock held. */
bool   kb_song__mix(float *buf, int frames);
void   kb_song__reset(void);

#ifdef __cplusplus
}
#endif
#endif

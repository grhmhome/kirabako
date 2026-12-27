/* Songs: the JSON reader (with bad input), the synthesiser (pitch, pulse width, envelope, velocity, pan, samples),
 * the sequencer (timing, loops, markers, tempo, mute) and the player in the mixer. */
#include "kb_test.h"
#include "kirabako/kb_song.h"
#include <math.h>

#define RATE KB_AUDIO_RATE
static int16_t pcm[2 * RATE * 6];

static kb_song *load(const char *json) {
    char err[200] = "";
    kb_song *s = kb_song_load_json(json, strlen(json), NULL, NULL, err, sizeof err);
    if (!s) printf("  (song: %s)\n", err);
    return s;
}
static bool rejects(const char *json, const char *want) {
    char err[200] = "";
    kb_song *s = kb_song_load_json(json, strlen(json), NULL, NULL, err, sizeof err);
    if (s) { kb_song_free(s); return false; }
    if (want && !strstr(err, want)) { printf("  (error \"%s\" lacks \"%s\")\n", err, want); return false; }
    return true;
}

/* a song with one track: wave, the instrument's settings after the wave (NULL: on at once, held, a 10 ms release), the notes */
static kb_song *one(const char *wave, const char *extra, const char *notes, int bpm, int length, const char *more) {
    char json[2000];
    snprintf(json, sizeof json,
             "{\"kirabako_song\":1,\"bpm\":%d,\"length\":%d%s,\"tracks\":[{\"name\":\"t\",\"volume\":1,\"instrument\":"
             "{\"wave\":\"%s\"%s},\"notes\":\"%s\"}]}",
             bpm, length, more ? more : "", wave, extra ? extra : ",\"attack\":0,\"decay\":0,\"sustain\":1,\"release\":0.01", notes);
    return load(json);
}

static int first_sound(const int16_t *x, int frames, int ch, int threshold) {
    for (int i = 0; i < frames; i++) if (abs(x[i * 2 + ch]) > threshold) return i;
    return -1;
}
static int last_sound(const int16_t *x, int frames, int ch, int threshold) {
    for (int i = frames - 1; i >= 0; i--) if (abs(x[i * 2 + ch]) > threshold) return i;
    return -1;
}
static int peak(const int16_t *x, int from, int to, int ch) {
    int p = 0;
    for (int i = from; i < to; i++) if (abs(x[i * 2 + ch]) > p) p = abs(x[i * 2 + ch]);
    return p;
}

static void test_parse(void) {
    kb_song *s = load("{\"kirabako_song\":1,\"bpm\":140,\"beats_per_bar\":3,\"length\":576,\"loop\":true,\"loop_start\":96,"
                      "\"markers\":[{\"name\":\"verse\",\"tick\":0},{\"name\":\"chorus\",\"tick\":288}],"
                      "\"tracks\":[{\"name\":\"Lead\",\"volume\":0.5,\"pan\":-0.5,\"mute\":true,"
                      "\"instrument\":{\"wave\":\"triangle\",\"pulse\":0.25,\"attack\":0.01,\"vibrato\":0.5},"
                      "\"notes\":\"96 48 64 100  0 48 60 127, 48 24 62 90\"},"
                      "{\"name\":\"Bass\",\"instrument\":{\"wave\":\"saw\"},\"notes\":\"\"}]}");
    CHECK(s != NULL);
    if (!s) return;
    CHECK(fabsf(s->bpm - 140) < 0.01f);
    CHECK_EQ(s->beats_per_bar, 3);
    CHECK_EQ(s->length, 576);
    CHECK(s->loop);
    CHECK_EQ(s->loop_start, 96);
    CHECK_EQ(s->ntracks, 2);
    CHECK_EQ(s->nmarkers, 2);
    CHECK_EQ(kb_song_find_marker(s, "chorus"), 1);
    CHECK_EQ(kb_song_find_marker(s, "bridge"), -1);
    const kb_song_track *t = &s->track[0];
    CHECK(!strcmp(t->name, "Lead") && t->mute && fabsf(t->volume - 0.5f) < 0.001f && fabsf(t->pan + 0.5f) < 0.001f);
    CHECK_EQ(t->inst.source, KB_SRC_TRIANGLE);
    CHECK_EQ(t->nnotes, 3);
    CHECK(t->notes[0].start == 0 && t->notes[0].pitch == 60 && t->notes[0].vel == 127);   /* sorted by start */
    CHECK(t->notes[1].start == 48 && t->notes[1].len == 24 && t->notes[2].start == 96);
    CHECK_EQ(s->track[1].nnotes, 0);
    CHECK(fabs(kb_song_beats(s) - 12.0) < 1e-9);
    CHECK(fabs(kb_song_seconds(s) - 12.0 * 60 / 140) < 1e-6);
    kb_song_free(s);
    /* numbers out of range are limited, not trusted */
    s = load("{\"kirabako_song\":1,\"bpm\":9000,\"beats_per_bar\":0,\"length\":96,\"tracks\":[]}");
    CHECK(s && fabsf(s->bpm - 400) < 0.01f && s->beats_per_bar == 1);
    kb_song_free(s);
}

static void test_rejects(void) {
    CHECK(rejects("", NULL));
    CHECK(rejects("[1,2]", "object"));
    CHECK(rejects("{\"bpm\":120,\"tracks\":[]}", "kirabako_song"));
    CHECK(rejects("{\"kirabako_song\":1}", "tracks"));
    CHECK(rejects("{\"kirabako_song\":1,\"tracks\":[{\"instrument\":{\"wave\":\"organ\"}}]}", "organ"));
    CHECK(rejects("{\"kirabako_song\":1,\"tracks\":[{\"instrument\":{\"wave\":\"square\"},\"notes\":\"0 48 60\"}]}", "four"));
    CHECK(rejects("{\"kirabako_song\":1,\"tracks\":[{\"instrument\":{\"wave\":\"square\"},\"notes\":\"0 48 200 100\"}]}", "range"));
    CHECK(rejects("{\"kirabako_song\":1,\"tracks\":[{\"instrument\":{\"wave\":\"square\"},\"notes\":\"0 0 60 100\"}]}", "range"));
    CHECK(rejects("{\"kirabako_song\":1,\"tracks\":[{\"instrument\":{\"wave\":\"square\"},\"notes\":\"0 48 60 0\"}]}", "range"));
    CHECK(rejects("{\"kirabako_song\":1,\"tracks\":[{\"instrument\":{\"wave\":\"square\"},\"notes\":\"0 48 -1 100\"}]}", "numbers"));
    CHECK(rejects("{\"kirabako_song\":1,\"tracks\":[{\"instrument\":{\"wave\":\"square\"},\"notes\":\"999999999999 1 1 1\"}]}", "big"));
    CHECK(rejects("{\"kirabako_song\":1,\"tracks\":[{\"instrument\":{\"wave\":\"sample\",\"sample\":\"a.wav\"}}]}", "sample"));
    CHECK(rejects("{\"kirabako_song\":1,\"tracks\":[{},{},{},{},{},{},{},{},{}]}", "tracks"));
    /* a cut-off file never crashes */
    const char *good = "{\"kirabako_song\":1,\"bpm\":120,\"length\":96,\"tracks\":[{\"name\":\"a\",\"instrument\":{\"wave\":\"noise\"},\"notes\":\"0 48 60 100 48 48 62 100\"}]}";
    int parsed = 0;
    for (size_t n = 0; n < strlen(good); n++) {
        char err[200];
        kb_song *s = kb_song_load_json(good, n, NULL, NULL, err, sizeof err);
        parsed += s != NULL;
        kb_song_free(s);
    }
    CHECK_EQ(parsed, 0);
}

static void test_timing_and_envelope(void) {
    /* 120 beats a minute: a beat is half a second. One note on beat 2 (tick 48), a beat long. */
    kb_song *s = one("square", NULL, "48 48 69 127", 120, 192, NULL);
    if (!s) return;
    int n = kb_song_render(s, pcm, RATE * 3);
    int on = first_sound(pcm, n, 0, 100), off = last_sound(pcm, n, 0, 100);
    CHECK(abs(on - RATE / 2) <= 2);                        /* starts on the beat, to the frame */
    CHECK(abs(off - RATE) < RATE / 100 + 10);              /* stops a beat later (plus a 10 ms release) */
    CHECK(n < RATE * 3);                                   /* a song without a loop ends: rendering stops */
    CHECK(n >= RATE * 2);                                  /* ... after its length (4 beats) */
    int p = peak(pcm, on, on + 2000, 0);
    CHECK(p > 5500 && p < 6500);                           /* a full-velocity note at full volume */
    kb_song_free(s);
}

static int crossings(const int16_t *x, int from, int to) {
    int c = 0;
    for (int i = from + 1; i < to; i++) c += (x[(i - 1) * 2] < 0) != (x[i * 2] < 0);
    return c;
}

static void test_pitch_and_waves(void) {
    static const char *const waves[] = { "square", "triangle", "saw", "sine" };
    for (int w = 0; w < 4; w++) {
        kb_song *s = one(waves[w], NULL, "0 96 69 127", 120, 96, NULL);   /* A (440 Hz) for a second */
        if (!s) continue;
        int n = kb_song_render(s, pcm, RATE);
        int c = crossings(pcm, RATE / 10, RATE / 10 + RATE / 2);          /* half a second: 220 waves, 440 crossings */
        CHECK(n == RATE && c > 430 && c < 450);
        kb_song_free(s);
    }
    /* an octave up doubles it */
    kb_song *s = one("sine", NULL, "0 96 81 127", 120, 96, NULL);
    kb_song_render(s, pcm, RATE);
    int c = crossings(pcm, RATE / 10, RATE / 10 + RATE / 2);
    CHECK(c > 870 && c < 890);
    kb_song_free(s);
    /* pulse width: a quarter of each wave high */
    s = one("square", ",\"pulse\":0.25,\"attack\":0,\"sustain\":1", "0 96 57 127", 120, 96, NULL);
    kb_song_render(s, pcm, RATE);
    int hi = 0;
    for (int i = RATE / 10; i < RATE / 2; i++) hi += pcm[i * 2] > 0;
    double frac = (double)hi / (RATE / 2 - RATE / 10);
    CHECK(frac > 0.23 && frac < 0.27);
    kb_song_free(s);
    /* noise is noisy: many sign changes, no steady pitch */
    s = one("noise", NULL, "0 96 60 127", 120, 96, NULL);
    kb_song_render(s, pcm, RATE);
    c = crossings(pcm, RATE / 10, RATE / 10 + RATE / 2);
    CHECK(c > 200 && peak(pcm, 0, RATE / 2, 0) > 5000);
    kb_song_free(s);
}

static void test_velocity_pan_volume(void) {
    kb_song *s = one("square", NULL, "0 96 60 64", 120, 96, NULL);
    kb_song_render(s, pcm, RATE / 2);
    int p = peak(pcm, 0, RATE / 2, 0);
    CHECK(p > 2800 && p < 3300);   /* velocity 64 of 127: about half */
    kb_song_free(s);
    s = load("{\"kirabako_song\":1,\"length\":96,\"tracks\":[{\"volume\":0.5,\"pan\":-1,\"instrument\":{\"wave\":\"square\",\"attack\":0,"
             "\"sustain\":1},\"notes\":\"0 96 60 127\"}]}");
    if (s) {
        kb_song_render(s, pcm, RATE / 2);
        int l = peak(pcm, 0, RATE / 2, 0), r = peak(pcm, 0, RATE / 2, 1);
        CHECK(l > 2800 && l < 3300 && r == 0);   /* half volume, all on the left */
        kb_song_free(s);
    }
}

static void test_adsr_and_slide(void) {
    /* attack 0.1 s up to full, decay 0.1 s down to half: level at 0.05 s ~ half, at 0.3 s ~ half of full */
    kb_song *s = one("square", ",\"attack\":0.1,\"decay\":0.1,\"sustain\":0.5", "0 96 60 127", 120, 96, NULL);
    kb_song_render(s, pcm, RATE);
    int a = peak(pcm, RATE / 20 - 200, RATE / 20 + 200, 0), top = peak(pcm, RATE / 10 - 300, RATE / 10 + 100, 0), sus = peak(pcm, RATE * 3 / 10, RATE * 4 / 10, 0);
    CHECK(a > 2700 && a < 3300);
    CHECK(top > 5600);
    CHECK(sus > 2800 && sus < 3200);
    kb_song_free(s);
    /* sustain 0: a drum-like note that fades out by itself, long before the note ends */
    s = one("noise", ",\"attack\":0,\"decay\":0.05,\"sustain\":0", "0 96 60 127", 120, 96, NULL);
    kb_song_render(s, pcm, RATE);
    CHECK(last_sound(pcm, RATE, 0, 50) < RATE / 15);
    kb_song_free(s);
    /* a slide from an octave below: slower at the start than at the end */
    s = one("sine", ",\"slide\":-12,\"slide_time\":0.5,\"attack\":0,\"sustain\":1", "0 96 69 127", 120, 96, NULL);
    kb_song_render(s, pcm, RATE);
    int early = crossings(pcm, 0, RATE / 10), late = crossings(pcm, RATE * 6 / 10, RATE * 7 / 10);
    CHECK(early < 60 && late > 85 && late < 92);
    kb_song_free(s);
}

static void test_chords_and_tracks(void) {
    kb_song *s = load("{\"kirabako_song\":1,\"length\":96,\"tracks\":["
                      "{\"volume\":1,\"instrument\":{\"wave\":\"square\",\"attack\":0,\"sustain\":1},\"notes\":\"0 96 60 127 0 96 64 127 0 96 67 127\"},"
                      "{\"volume\":1,\"instrument\":{\"wave\":\"square\",\"attack\":0,\"sustain\":1},\"notes\":\"\"}]}");
    if (!s) return;
    kb_song_render(s, pcm, RATE / 2);
    int p = peak(pcm, 0, RATE / 2, 0);
    CHECK(p > 15000);   /* three notes at once add up */
    kb_song_free(s);
    /* more notes at once than a track can sound: the oldest gives way, nothing breaks */
    char notes[600] = "";
    for (int i = 0; i < 12; i++) { char one_note[40]; snprintf(one_note, sizeof one_note, "%d 96 %d 20 ", i, 50 + i); strcat(notes, one_note); }
    s = one("sine", NULL, notes, 120, 96, NULL);
    CHECK(kb_song_render(s, pcm, RATE / 2) == RATE / 2);
    kb_song_free(s);
}

static void test_loop(void) {
    /* two beats long, looping: the note on beat 1 sounds again two beats later */
    kb_song *s = one("square", NULL, "0 12 60 127", 120, 96, ",\"loop\":true");
    if (!s) return;
    int n = kb_song_render(s, pcm, RATE * 3);
    CHECK_EQ(n, RATE * 3);   /* a looping song never ends */
    int second = first_sound(pcm + 2 * (RATE / 2), n - RATE / 2, 0, 100) + RATE / 2;
    CHECK(abs(second - RATE) <= 2);
    int third = first_sound(pcm + 2 * (RATE + RATE / 2), n - RATE - RATE / 2, 0, 100) + RATE + RATE / 2;
    CHECK(abs(third - 2 * RATE) <= 2);
    kb_song_free(s);
    /* a loop of the second half: after the first time through, only beat 2 repeats */
    s = one("square", NULL, "0 12 60 127 48 12 72 127", 120, 96, ",\"loop\":true,\"loop_start\":48");
    n = kb_song_render(s, pcm, RATE * 2);
    int c1 = crossings(pcm, RATE + 100, RATE + 2000);   /* at 1 s: the high note again */
    CHECK(c1 > 35);
    kb_song_free(s);
}

static void test_tempo_changes(void) {
    /* 120 a minute, from beat 1 twice as fast, from beat 3 as slow as 60; written out of order */
    kb_song *s = one("square", NULL, "0 12 60 127 48 12 60 127 96 12 60 127 144 12 60 127", 120, 192, ",\"tempos\":[{\"tick\":144,\"bpm\":60},{\"tick\":48,\"bpm\":240}]");
    if (!s) return;
    CHECK(s->ntempos == 2 && s->tempo[0].tick == 48 && s->tempo[1].tick == 144);
    CHECK(fabs(kb_song_seconds(s) - 2.0) < 1e-9);          /* 0.5 + 0.25 + 0.25 + 1 */
    CHECK(fabs(kb_song_seconds_at(s, 2) - 0.75) < 1e-9 && fabs(kb_song_seconds_at(s, 0.5) - 0.25) < 1e-9 && kb_song_seconds_at(s, 0) == 0);
    int n = kb_song_render(s, pcm, RATE * 3);
    const double at[4] = { 0, 0.5, 0.75, 1.0 };
    for (int i = 1; i < 4; i++) {                          /* each note starts on its beat's time, to a few frames */
        int from = (int)((at[i] - 0.05) * RATE), on = first_sound(pcm + 2 * from, n - from, 0, 100) + from;
        CHECK(abs(on - (int)(at[i] * RATE)) <= 4);
    }
    CHECK(n >= 2 * RATE && n < 2 * RATE + RATE / 5);
    kb_song_free(s);
    /* asking for another tempo keeps the changes in proportion; a loop goes back to the first tempo */
    kb_audio_reset();
    s = one("square", NULL, "0 12 60 127", 120, 96, ",\"loop\":true,\"tempos\":[{\"tick\":48,\"bpm\":240}]");
    static int16_t buf[2 * 441];
    kb_song_play(s, 1, 0);
    kb_song_set_tempo(60);
    CHECK(fabsf(kb_song_tempo() - 60) < 0.01f);
    for (int i = 0; i < 105; i++) kb_audio_mix(buf, 441);   /* 1.05 s: beat 1 was at 1 s */
    CHECK(fabsf(kb_song_tempo() - 120) < 0.01f && kb_song_beat() > 1.05 && kb_song_beat() < 1.15);
    kb_song_set_tempo(0);
    CHECK(fabsf(kb_song_tempo() - 240) < 0.01f);
    for (int i = 0; i < 30; i++) kb_audio_mix(buf, 441);
    CHECK(kb_song_beat() < 1 && fabsf(kb_song_tempo() - 120) < 0.01f);
    kb_song_stop();
    kb_song_free(s);
}

static kb_sound *ramp_sound(uint32_t frames) {
    kb_sound *s = calloc(1, sizeof *s);
    s->data = malloc(sizeof(int16_t) * frames);
    for (uint32_t i = 0; i < frames; i++) s->data[i] = (int16_t)((i / 50) % 2 ? 20000 : -20000);   /* a 441 Hz square */
    s->frames = frames;
    s->channels = 1;
    s->rate = RATE;
    return s;
}
static int loads;
static kb_sound *loader(void *ud, const char *path, char *err, size_t errlen) {
    (void)ud;
    loads++;
    if (strcmp(path, "sounds/samples/beep.wav")) { snprintf(err, errlen, "no such file"); return NULL; }
    return ramp_sound(RATE / 10);   /* a tenth of a second */
}

static void test_samples(void) {
    const char *json = "{\"kirabako_song\":1,\"length\":192,\"tracks\":[{\"volume\":1,\"instrument\":{\"wave\":\"sample\",\"sample\":"
                       "\"sounds/samples/beep.wav\",\"root\":60,\"attack\":0,\"sustain\":1,\"release\":0.01},\"notes\":\"0 96 60 127 96 96 72 127\"}]}";
    char err[200] = "";
    loads = 0;
    kb_song *s = kb_song_load_json(json, strlen(json), loader, NULL, err, sizeof err);
    CHECK(s != NULL && loads == 1);
    if (!s) { printf("  (%s)\n", err); return; }
    CHECK(s->owned[0] && s->track[0].inst.sample == s->owned[0]);
    kb_song_render(s, pcm, RATE * 2);
    int first_len = last_sound(pcm, RATE / 2, 0, 100);   /* the root note plays the sample at its own speed */
    CHECK(abs(first_len - RATE / 10) < 60);
    int second_on = first_sound(pcm + RATE, RATE, 0, 100) + RATE / 2;   /* an octave up: twice as fast, half as long */
    int second_end = last_sound(pcm + 2 * (RATE / 2) * 2, RATE / 2, 0, 100);
    (void)second_on;
    CHECK(abs(second_end - RATE / 20) < 60);
    kb_song_free(s);
    /* a looped sample keeps sounding while the note is held */
    json = "{\"kirabako_song\":1,\"length\":96,\"tracks\":[{\"volume\":1,\"instrument\":{\"wave\":\"sample\",\"sample\":"
           "\"sounds/samples/beep.wav\",\"root\":60,\"attack\":0,\"sustain\":1,\"release\":0.01,\"loop_start\":1000,\"loop_end\":4000},"
           "\"notes\":\"0 96 60 127\"}]}";
    s = kb_song_load_json(json, strlen(json), loader, NULL, err, sizeof err);
    CHECK(s != NULL);
    if (s) {
        kb_song_render(s, pcm, RATE);
        CHECK(peak(pcm, RATE * 8 / 10, RATE * 9 / 10, 0) > 3000);
        kb_song_free(s);
    }
    /* also when the loop is a single short wave and the note so high that one step is longer than the loop */
    json = "{\"kirabako_song\":1,\"length\":96,\"tracks\":[{\"volume\":1,\"instrument\":{\"wave\":\"sample\",\"sample\":"
           "\"sounds/samples/beep.wav\",\"root\":60,\"attack\":0,\"sustain\":1,\"release\":0.01,\"loop_start\":1000,\"loop_end\":1008},"
           "\"notes\":\"0 96 108 127\"}]}";
    s = kb_song_load_json(json, strlen(json), loader, NULL, err, sizeof err);
    CHECK(s != NULL);
    if (s) {
        kb_song_render(s, pcm, RATE);
        CHECK(peak(pcm, RATE * 8 / 10, RATE * 9 / 10, 0) > 3000);
        kb_song_free(s);
    }
    /* a missing sample is an error with its name */
    json = "{\"kirabako_song\":1,\"tracks\":[{\"instrument\":{\"wave\":\"sample\",\"sample\":\"sounds/x.wav\"}}]}";
    s = kb_song_load_json(json, strlen(json), loader, NULL, err, sizeof err);
    CHECK(!s && strstr(err, "sounds/x.wav") && strstr(err, "no such file"));
}

static int16_t mix[2 * 4096];
static void run_mixer(int frames) {
    while (frames > 0) {
        int n = frames < 4096 ? frames : 4096;
        kb_audio_mix(mix, n);
        frames -= n;
    }
}

static void test_player(void) {
    kb_audio_reset();
    kb_song *s = load("{\"kirabako_song\":1,\"bpm\":120,\"length\":768,\"loop\":true,"
                      "\"markers\":[{\"name\":\"chorus\",\"tick\":384}],"
                      "\"tracks\":[{\"volume\":1,\"instrument\":{\"wave\":\"square\",\"attack\":0,\"sustain\":1},\"notes\":\"0 768 60 127\"},"
                      "{\"volume\":1,\"instrument\":{\"wave\":\"square\",\"attack\":0,\"sustain\":1},\"notes\":\"0 768 67 127\"}]}");
    if (!s) return;
    CHECK(!kb_song_playing() && kb_song_beat() < 0);
    kb_song_play(s, 1.0f, 0);
    CHECK(kb_song_playing() && kb_song_current() == s);
    run_mixer(RATE);   /* one second: two beats */
    CHECK(fabs(kb_song_beat() - 2.0) < 0.01);
    CHECK(kb_audio_peak() > 9000);                 /* both tracks */
    kb_song_mute(1, true);
    run_mixer(RATE / 5);
    kb_audio_mix(mix, 1000);
    CHECK(kb_audio_peak() < 7000 && kb_song_muted(1));   /* one track */
    kb_song_mute(1, false);
    kb_song_set_tempo(240);
    double b0 = kb_song_beat();
    run_mixer(RATE / 2);
    CHECK(fabs(kb_song_beat() - b0 - 2.0) < 0.01 && fabsf(kb_song_tempo() - 240) < 0.01f);   /* twice as fast */
    kb_song_set_tempo(0);
    CHECK(kb_song_jump_marker("chorus") && fabs(kb_song_beat() - 8.0) < 1e-9);
    CHECK(!kb_song_jump_marker("bridge"));
    kb_song_jump(15.9);
    run_mixer(RATE / 4);
    CHECK(kb_song_beat() < 1.0);                   /* past the end it loops */
    kb_audio_set_bus_volume(KB_BUS_MUSIC, 0);
    kb_audio_mix(mix, 512);
    CHECK_EQ(kb_audio_peak(), 0);                  /* the music volume applies */
    kb_audio_set_bus_volume(KB_BUS_MUSIC, 1);
    kb_song_stop();
    CHECK(!kb_song_playing());
    kb_audio_mix(mix, 512);
    CHECK_EQ(kb_audio_peak(), 0);
    /* freeing a playing song stops it */
    kb_song_play(s, 0.5f, 4);
    CHECK(fabs(kb_song_beat() - 4.0) < 1e-9);
    kb_song_free(s);
    CHECK(!kb_song_playing());
    run_mixer(1000);
    /* a song without a loop: over once it ends */
    s = one("square", NULL, "0 24 60 127", 120, 48, NULL);
    kb_song_play(s, 1.0f, 0);
    run_mixer(RATE);
    CHECK(!kb_song_playing());
    kb_song_free(s);
}

static void test_swap_metronome_preview(void) {
    kb_audio_reset();
    kb_song *a = one("square", NULL, "0 384 60 127", 120, 384, ",\"loop\":true");
    kb_song *b = one("square", NULL, "0 384 72 127", 120, 384, ",\"loop\":true");
    if (!a || !b) return;
    kb_song_play(a, 1, 0);
    run_mixer(RATE);
    double before = kb_song_beat();
    kb_song_swap(b);
    CHECK(kb_song_current() == b && fabs(kb_song_beat() - before) < 1e-9);   /* the same place */
    kb_song_free(a);
    run_mixer(1000);
    CHECK(kb_song_playing());
    kb_song_stop();
    kb_song_free(b);
    /* the metronome: a click on every beat of an empty song */
    kb_song *e = one("square", NULL, "", 120, 384, ",\"loop\":true");
    kb_song_metronome(true);
    kb_song_play(e, 1, 0);
    kb_audio_mix(mix, 1000);
    CHECK(kb_audio_peak() > 2000);
    run_mixer(RATE / 4);
    kb_audio_mix(mix, 1000);
    CHECK(kb_audio_peak() == 0);                   /* quiet between beats */
    run_mixer(RATE / 4 - 2000);   /* to the next beat (half a second in) */
    kb_audio_mix(mix, 1000);
    CHECK(kb_audio_peak() > 2000);                 /* the next beat */
    kb_song_metronome(false);
    kb_song_stop();
    kb_song_free(e);
    /* preview notes: on until let go */
    kb_song_instrument in = { .source = KB_SRC_TRIANGLE, .attack = 0, .sustain = 1, .release = 0.01f };
    kb_song_note_on(&in, 60, 127, 1, 7);
    run_mixer(RATE / 2);
    kb_audio_mix(mix, 512);
    CHECK(kb_audio_peak() > 4000);
    kb_song_note_off(7);
    run_mixer(RATE / 10);
    kb_audio_mix(mix, 512);
    CHECK_EQ(kb_audio_peak(), 0);
}

int main(void) {
    kb_log_set_stderr(false);
    RUN(test_parse);
    RUN(test_rejects);
    RUN(test_timing_and_envelope);
    RUN(test_pitch_and_waves);
    RUN(test_velocity_pan_volume);
    RUN(test_adsr_and_slide);
    RUN(test_chords_and_tracks);
    RUN(test_loop);
    RUN(test_tempo_changes);
    RUN(test_samples);
    RUN(test_player);
    RUN(test_swap_metronome_preview);
    TEST_MAIN_END();
}

/* Mixer, volumes, voices, resampling, synth and WAV parsing (including malformed input). */
#include "kb_test.h"
#include <math.h>

static int16_t buf[2 * 4096];

static int peak_of(int frames) {
    int p = 0;
    for (int i = 0; i < frames * 2; i++) { int a = buf[i] < 0 ? -buf[i] : buf[i]; if (a > p) p = a; }
    return p;
}

/* A constant-value mono sound makes volume maths exact. */
static kb_sound *dc(int16_t v, uint32_t frames, uint32_t rate) {
    kb_sound *s = (kb_sound *)calloc(1, sizeof *s);
    s->data = (int16_t *)malloc(sizeof(int16_t) * frames);
    for (uint32_t i = 0; i < frames; i++) s->data[i] = v;
    s->frames = frames; s->channels = 1; s->rate = rate;
    return s;
}

static void test_silence_and_basic_mix(void) {
    kb_audio_reset();
    kb_audio_mix(buf, 512);
    CHECK_EQ(peak_of(512), 0);
    kb_sound *s = dc(10000, 1000, KB_AUDIO_RATE);
    kb_voice v = kb_audio_play(s, KB_BUS_SFX, 1.0f, 0.0f, false);
    CHECK(v != 0);
    CHECK(kb_audio_is_playing(v));
    kb_audio_mix(buf, 100);
    CHECK_EQ(buf[0], 10000); CHECK_EQ(buf[1], 10000); CHECK_EQ(buf[199], 10000);
    CHECK_EQ(kb_audio_peak(), 10000);
    kb_audio_mix(buf, 1000);            /* runs past the end */
    CHECK(!kb_audio_is_playing(v));
    CHECK_EQ(buf[2 * 999], 0);
    CHECK_EQ(kb_audio_active_voices(), 0);
    kb_sound_free(s);
}

static void test_volumes_pan_mute(void) {
    kb_audio_reset();
    kb_sound *s = dc(8000, 100000, KB_AUDIO_RATE);
    kb_voice v = kb_audio_play(s, KB_BUS_MUSIC, 0.5f, 0.0f, true);
    kb_audio_mix(buf, 4);
    CHECK_EQ(buf[0], 4000);
    kb_audio_set_master(0.5f);
    kb_audio_mix(buf, 4);
    CHECK_EQ(buf[0], 2000);
    kb_audio_set_bus_volume(KB_BUS_MUSIC, 0.5f);
    kb_audio_mix(buf, 4);
    CHECK_EQ(buf[0], 1000);
    kb_audio_set_bus_volume(KB_BUS_SFX, 0.0f);   /* other bus: no effect */
    kb_audio_mix(buf, 4);
    CHECK_EQ(buf[0], 1000);
    kb_audio_set_mute(true);
    kb_audio_mix(buf, 4);
    CHECK_EQ(peak_of(4), 0);
    CHECK(kb_audio_is_playing(v));               /* muted, not stopped */
    kb_audio_set_mute(false);
    kb_audio_set_master(1.0f); kb_audio_set_bus_volume(KB_BUS_MUSIC, 1.0f);
    kb_audio_set_voice_volume(v, 1.0f);
    kb_audio_stop(v);
    v = kb_audio_play(s, KB_BUS_SFX, 1.0f, 1.0f, false);   /* hard right */
    kb_audio_set_bus_volume(KB_BUS_SFX, 1.0f);
    kb_audio_mix(buf, 4);
    CHECK_EQ(buf[0], 0); CHECK_EQ(buf[1], 8000);
    kb_audio_set_master(7.0f);                   /* clamped */
    CHECK(kb_audio_master() == 1.0f);
    kb_audio_stop_all();
    CHECK_EQ(kb_audio_active_voices(), 0);
    kb_sound_free(s);
}

static void test_clipping(void) {
    kb_audio_reset();
    kb_sound *s = dc(30000, 1000, KB_AUDIO_RATE);
    for (int i = 0; i < 4; i++) kb_audio_play(s, KB_BUS_SFX, 1.0f, 0.0f, false);
    kb_audio_mix(buf, 10);
    CHECK_EQ(buf[0], 32767);   /* saturates instead of wrapping */
    kb_sound_free(s);
    CHECK_EQ(kb_audio_active_voices(), 0);   /* freeing a sound stops its voices */
}

static void test_resampling_and_loop(void) {
    kb_audio_reset();
    kb_sound *s = dc(5000, 100, KB_AUDIO_RATE / 2);   /* 22,050 Hz: plays twice as long */
    kb_voice v = kb_audio_play(s, KB_BUS_SFX, 1.0f, 0.0f, false);
    kb_audio_mix(buf, 199);
    CHECK(kb_audio_is_playing(v));
    kb_audio_mix(buf, 2);
    CHECK(!kb_audio_is_playing(v));
    v = kb_audio_play(s, KB_BUS_SFX, 1.0f, 0.0f, true);
    for (int i = 0; i < 20; i++) kb_audio_mix(buf, 4096);
    CHECK(kb_audio_is_playing(v));
    CHECK_EQ(buf[2 * 4095], 5000);
    kb_audio_set_pitch(v, 2.0f);
    kb_audio_set_pitch(v, 0.0f);   /* ignored */
    kb_audio_mix(buf, 16);
    CHECK_EQ(buf[0], 5000);
    kb_sound_free(s);
}

/* loop points: an intro played once, then only the loop part again and again */
static void test_loop_points(void) {
    kb_audio_reset();
    kb_sound *s = dc(0, 1000, KB_AUDIO_RATE);
    for (int i = 0; i < 1000; i++) s->data[i] = (int16_t)(i < 400 ? 1000 : 2000 + i);   /* intro 1000s, then a ramp */
    s->loop_start = 400;
    s->loop_end = 600;
    kb_voice v = kb_audio_play(s, KB_BUS_SFX, 1.0f, 0.0f, true);
    kb_audio_mix(buf, 400);
    CHECK_EQ(buf[0], 1000);              /* the intro */
    CHECK_EQ(buf[2 * 399], 1000);
    kb_audio_mix(buf, 200);
    CHECK_EQ(buf[0], 2400);              /* the loop's start */
    CHECK_EQ(buf[2 * 198], 2598);
    kb_audio_mix(buf, 200);
    CHECK_EQ(buf[0], 2400);              /* again: frames 600..999 are never reached */
    int hi = 0;
    for (int i = 0; i < 200; i++) if (buf[2 * i] > hi) hi = buf[2 * i];
    CHECK(hi < 2600);
    CHECK(kb_audio_is_playing(v));
    /* played without looping, it plays through to the end */
    kb_audio_stop(v);
    v = kb_audio_play(s, KB_BUS_SFX, 1.0f, 0.0f, false);
    kb_audio_mix(buf, 999);
    CHECK_EQ(buf[2 * 998], 2998);
    kb_audio_mix(buf, 4);
    CHECK(!kb_audio_is_playing(v));
    /* nonsense loop points (past the end, backwards) loop the whole sound */
    s->loop_start = 900;
    s->loop_end = 5000;
    v = kb_audio_play(s, KB_BUS_SFX, 1.0f, 0.0f, true);
    kb_audio_mix(buf, 1000);
    kb_audio_mix(buf, 10);
    CHECK_EQ(buf[0], 1000);
    kb_sound_free(s);
}

static void test_voice_limit_and_stale_handles(void) {
    kb_audio_reset();
    kb_sound *s = dc(1, 100000, KB_AUDIO_RATE);
    kb_voice first = 0;
    for (int i = 0; i < KB_AUDIO_CHANNELS; i++) {
        kb_voice v = kb_audio_play(s, KB_BUS_SFX, 1.0f, 0.0f, false);
        CHECK(v != 0);
        if (!i) first = v;
    }
    CHECK_EQ(kb_audio_active_voices(), KB_AUDIO_CHANNELS);
    kb_voice extra = kb_audio_play(s, KB_BUS_SFX, 1.0f, 0.0f, false);   /* steals one */
    CHECK(extra != 0);
    CHECK_EQ(kb_audio_active_voices(), KB_AUDIO_CHANNELS);
    kb_audio_stop_all();
    CHECK(!kb_audio_is_playing(first));
    kb_audio_stop(first);   /* stale: harmless */
    for (int i = 0; i < KB_AUDIO_CHANNELS; i++) kb_audio_play(s, KB_BUS_MUSIC, 1.0f, 0.0f, true);
    CHECK_EQ(kb_audio_play(s, KB_BUS_SFX, 1.0f, 0.0f, false), 0);       /* all looping: no steal */
    kb_audio_stop_bus(KB_BUS_MUSIC);
    CHECK_EQ(kb_audio_active_voices(), 0);
    CHECK_EQ(kb_audio_play(NULL, KB_BUS_SFX, 1, 0, false), 0);
    CHECK_EQ(kb_audio_play(s, (kb_bus)9, 1, 0, false), 0);
    kb_sound_free(s);
}

static void test_synth(void) {
    kb_audio_reset();
    for (int w = KB_WAVE_SQUARE; w <= KB_WAVE_NOISE; w++) {
        kb_sound *s = kb_sound_tone((kb_wave)w, 440.0f, 0.1f, 1.0f);
        CHECK(s != NULL);
        if (!s) continue;
        CHECK_EQ(s->frames, 4410);
        CHECK_EQ(s->data[0], 0);   /* envelope starts at silence: no click */
        int p = 0;
        for (uint32_t i = 0; i < s->frames; i++) { int a = s->data[i] < 0 ? -s->data[i] : s->data[i]; if (a > p) p = a; }
        CHECK(p > 10000 && p <= 32767);
        kb_sound_free(s);
    }
    CHECK(kb_sound_tone(KB_WAVE_SINE, 440.0f, 0.0f, 1.0f) == NULL);
    CHECK(kb_sound_tone(KB_WAVE_SINE, NAN, 0.1f, 1.0f) == NULL);
    CHECK(kb_sound_sweep(KB_WAVE_SINE, 100.0f, 1e9f, 0.1f, 1.0f) == NULL);
    kb_sound_free(NULL);
}

/* ---- WAV ---- */
static size_t make_wav(uint8_t *out, uint16_t fmt, uint16_t ch, uint32_t rate, uint16_t bits, const void *pcm, uint32_t n) {
    size_t p = 0;
#define W32(v) do { uint32_t _v = (v); out[p++] = (uint8_t)_v; out[p++] = (uint8_t)(_v >> 8); out[p++] = (uint8_t)(_v >> 16); out[p++] = (uint8_t)(_v >> 24); } while (0)
#define W16(v) do { uint16_t _v = (v); out[p++] = (uint8_t)_v; out[p++] = (uint8_t)(_v >> 8); } while (0)
    memcpy(out + p, "RIFF", 4); p += 4; W32(36 + n + 8 + 4);   /* includes a LIST chunk */
    memcpy(out + p, "WAVE", 4); p += 4;
    memcpy(out + p, "LIST", 4); p += 4; W32(3); memcpy(out + p, "abc\0", 4); p += 4;   /* odd size → pad byte */
    memcpy(out + p, "fmt ", 4); p += 4; W32(16);
    W16(fmt); W16(ch); W32(rate); W32(rate * ch * bits / 8); W16((uint16_t)(ch * bits / 8)); W16(bits);
    memcpy(out + p, "data", 4); p += 4; W32(n);
    memcpy(out + p, pcm, n); p += n;
    return p;
#undef W32
#undef W16
}

static void test_wav_valid(void) {
    uint8_t file[512], err[128];
    int16_t st[4] = { 1000, -2000, 3000, -4000 };
    size_t n = make_wav(file, 1, 2, 22050, 16, st, sizeof st);
    kb_sound *s = kb_sound_load_wav_mem(file, n, (char *)err, sizeof err);
    CHECK(s != NULL);
    if (s) {
        CHECK_EQ(s->channels, 2); CHECK_EQ(s->frames, 2); CHECK_EQ(s->rate, 22050);
        CHECK_EQ(s->data[0], 1000); CHECK_EQ(s->data[3], -4000);
        kb_sound_free(s);
    }
    uint8_t u8[3] = { 128, 255, 0 };
    n = make_wav(file, 1, 1, 8000, 8, u8, 3);
    s = kb_sound_load_wav_mem(file, n, (char *)err, sizeof err);
    CHECK(s != NULL);
    if (s) {
        CHECK_EQ(s->frames, 3); CHECK_EQ(s->data[0], 0); CHECK_EQ(s->data[1], 127 * 256); CHECK_EQ(s->data[2], -32768);
        kb_sound_free(s);
    }
}

static void test_wav_rejects(void) {
    uint8_t file[512];
    char err[128];
    int16_t pcm[8] = { 0 };
    size_t n;
    CHECK(kb_sound_load_wav_mem("RIFF", 4, err, sizeof err) == NULL);
    n = make_wav(file, 3, 1, 44100, 32, pcm, 16);   /* float */
    CHECK(kb_sound_load_wav_mem(file, n, err, sizeof err) == NULL);
    CHECK(strstr(err, "PCM") != NULL);
    n = make_wav(file, 1, 1, 44100, 24, pcm, 15);
    CHECK(kb_sound_load_wav_mem(file, n, err, sizeof err) == NULL);
    n = make_wav(file, 1, 0, 44100, 16, pcm, 16);
    CHECK(kb_sound_load_wav_mem(file, n, err, sizeof err) == NULL);
    n = make_wav(file, 1, 6, 44100, 16, pcm, 16);
    CHECK(kb_sound_load_wav_mem(file, n, err, sizeof err) == NULL);
    n = make_wav(file, 1, 1, 100, 16, pcm, 16);
    CHECK(kb_sound_load_wav_mem(file, n, err, sizeof err) == NULL);
    n = make_wav(file, 1, 1, 44100, 16, pcm, 16);
    memcpy(file + 8, "AVI ", 4);
    CHECK(kb_sound_load_wav_mem(file, n, err, sizeof err) == NULL);
    /* data chunk claims 4 GB: clamped to what exists, still loads */
    n = make_wav(file, 1, 1, 44100, 16, pcm, 16);
    file[n - 16 - 4] = 0xFF; file[n - 16 - 3] = 0xFF; file[n - 16 - 2] = 0xFF; file[n - 16 - 1] = 0xFF;
    kb_sound *s = kb_sound_load_wav_mem(file, n, err, sizeof err);
    CHECK(s != NULL);
    if (s) { CHECK_EQ(s->frames, 8); kb_sound_free(s); }
    CHECK(kb_sound_load_wav_file("/definitely/not/here.wav", err, sizeof err) == NULL);
}

static void test_wav_fuzz(void) {
    uint8_t base[512], f[512];
    char err[128];
    int16_t pcm[64];
    for (int i = 0; i < 64; i++) pcm[i] = (int16_t)(i * 512);
    size_t n = make_wav(base, 1, 2, 44100, 16, pcm, sizeof pcm);
    int loaded = 0;
    for (int it = 0; it < 20000; it++) {
        memcpy(f, base, n);
        int flips = 1 + (int)(kbt_rand() % 8);
        for (int k = 0; k < flips; k++) f[kbt_rand() % n] = (uint8_t)kbt_rand();
        size_t len = (kbt_rand() % 4 == 0) ? kbt_rand() % (n + 1) : n;
        kb_sound *s = kb_sound_load_wav_mem(f, len, err, sizeof err);
        if (s) {
            loaded++;
            CHECK(s->frames > 0 && (s->channels == 1 || s->channels == 2));
            kb_audio_play(s, KB_BUS_SFX, 1.0f, 0.0f, false);
            kb_audio_mix(buf, 64);
            kb_sound_free(s);
        }
    }
    CHECK(loaded > 0);   /* some mutations still parse; none may crash (run under ASan in CI) */
}

int main(void) {
    kb_log_set_stderr(false);
    RUN(test_silence_and_basic_mix);
    RUN(test_volumes_pan_mute);
    RUN(test_clipping);
    RUN(test_resampling_and_loop);
    RUN(test_loop_points);
    RUN(test_voice_limit_and_stale_handles);
    RUN(test_synth);
    RUN(test_wav_valid);
    RUN(test_wav_rejects);
    RUN(test_wav_fuzz);
    TEST_MAIN_END();
}

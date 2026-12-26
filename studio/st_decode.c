/* Kirabako Studio: decoding the audio formats the console itself does not play, for importing them (they become
 * WAV files in the project): MP3 (dr_mp3), FLAC (dr_flac), XM and MOD tracker modules (jar_xm, jar_mod; played
 * through once).
 * The third-party code is compiled here only, with its warnings off (see CMakeLists.txt). */
#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kirabako/kb_audio.h"
#include "st_project.h"

#define DR_MP3_IMPLEMENTATION
#define DR_MP3_NO_STDIO
#include "dr_mp3.h"
#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_STDIO
#define DR_FLAC_NO_OGG
#include "dr_flac.h"
#define JAR_XM_IMPLEMENTATION
#include "jar_xm.h"
#define JAR_MOD_IMPLEMENTATION
#include "jar_mod.h"

#define MODULE_RATE   ST_SOUND_RATE          /* modules are played straight at the Studio's rate */
#define MODULE_MAX_S  600                    /* a module that never ends is cut at ten minutes */
#define CHUNK         256

static kb_sound *new_sound(int16_t *data, uint32_t frames, int channels, uint32_t rate) {
    kb_sound *s = calloc(1, sizeof *s);
    if (!s) { free(data); return NULL; }
    s->data = data;
    s->frames = frames;
    s->channels = (uint8_t)channels;
    s->rate = rate;
    return s;
}

static int16_t clamp16(float v) {
    v *= 32767.0f;
    return (int16_t)(v > 32767.0f ? 32767 : v < -32768.0f ? -32768 : v);
}

static kb_sound *decode_mp3(const uint8_t *bytes, size_t size, char *why, size_t whylen) {
    drmp3_config cfg;
    drmp3_uint64 frames = 0;
    int16_t *pcm = drmp3_open_memory_and_read_pcm_frames_s16(bytes, size, &cfg, &frames, NULL);
    if (!pcm || frames == 0 || cfg.channels < 1) {
        drmp3_free(pcm, NULL);
        snprintf(why, whylen, "no MP3 audio in it");
        return NULL;
    }
    if (frames > UINT32_MAX / 4) frames = UINT32_MAX / 4;
    int ch = cfg.channels > 2 ? 2 : (int)cfg.channels;
    int16_t *data = malloc((size_t)frames * (size_t)ch * sizeof *data);   /* the engine's sounds are freed with free() */
    if (!data) { drmp3_free(pcm, NULL); snprintf(why, whylen, "out of memory"); return NULL; }
    for (drmp3_uint64 i = 0; i < frames; i++)
        for (int c = 0; c < ch; c++) data[i * (size_t)ch + (size_t)c] = pcm[i * cfg.channels + (size_t)c];
    drmp3_free(pcm, NULL);
    return new_sound(data, (uint32_t)frames, ch, cfg.sampleRate);
}

static kb_sound *decode_flac(const uint8_t *bytes, size_t size, char *why, size_t whylen) {
    unsigned int channels = 0, rate = 0;
    drflac_uint64 frames = 0;
    int16_t *pcm = drflac_open_memory_and_read_pcm_frames_s16(bytes, size, &channels, &rate, &frames, NULL);
    if (!pcm || frames == 0 || channels < 1 || rate < 1000 || rate > 384000) {
        drflac_free(pcm, NULL);
        snprintf(why, whylen, "no FLAC audio in it (or a kind dr_flac cannot read)");
        return NULL;
    }
    if (frames > UINT32_MAX / 8) frames = UINT32_MAX / 8;
    int ch = channels > 2 ? 2 : (int)channels;   /* more than two channels: the first two */
    int16_t *data = malloc((size_t)frames * (size_t)ch * sizeof *data);
    if (!data) { drflac_free(pcm, NULL); snprintf(why, whylen, "out of memory"); return NULL; }
    for (drflac_uint64 i = 0; i < frames; i++)
        for (int c = 0; c < ch; c++) data[i * (size_t)ch + (size_t)c] = pcm[i * channels + (size_t)c];
    drflac_free(pcm, NULL);
    return new_sound(data, (uint32_t)frames, ch, rate);
}

/* grows a stereo buffer while a module plays */
typedef struct { int16_t *data; size_t frames, cap; } buf;
static bool add(buf *b, const int16_t *lr, size_t n) {
    if (b->frames + n > b->cap) {
        size_t cap = b->cap ? b->cap * 2 : (size_t)MODULE_RATE * 8;
        while (cap < b->frames + n) cap *= 2;
        int16_t *d = realloc(b->data, cap * 2 * sizeof *d);
        if (!d) return false;
        b->data = d;
        b->cap = cap;
    }
    memcpy(b->data + b->frames * 2, lr, n * 2 * sizeof *lr);
    b->frames += n;
    return true;
}

static kb_sound *decode_xm(const uint8_t *bytes, size_t size, char *why, size_t whylen) {
    jar_xm_context_t *ctx = NULL;
    int r = jar_xm_create_context_safe(&ctx, (const char *)bytes, size, MODULE_RATE);
    if (r != 0 || !ctx) { snprintf(why, whylen, r == 2 ? "out of memory" : "the XM module is damaged"); return NULL; }
    jar_xm_set_max_loop_count(ctx, 1);
    buf b = { 0 };
    float f[CHUNK * 2];
    int16_t s[CHUNK * 2];
    bool ok = true;
    /* jar_xm notices the song has looped a few rows late, so the end is where the song last went back (to an
     * earlier order position or row) before it noticed */
    size_t back = 0;
    long pos = (long)ctx->current_table_index * 1024 + ctx->current_row;
    while (ok && jar_xm_get_loop_count(ctx) == 0 && b.frames < (size_t)MODULE_RATE * MODULE_MAX_S) {
        jar_xm_generate_samples(ctx, f, CHUNK / 4);
        for (int i = 0; i < CHUNK / 2; i++) s[i] = clamp16(f[i]);
        long now = (long)ctx->current_table_index * 1024 + ctx->current_row;
        if (now < pos) back = b.frames;
        pos = now;
        ok = add(&b, s, CHUNK / 4);
    }
    if (back > 0 && jar_xm_get_loop_count(ctx) > 0) b.frames = back;
    jar_xm_free_context(ctx);
    if (!ok || !b.frames) { free(b.data); snprintf(why, whylen, ok ? "the XM module is silent" : "out of memory"); return NULL; }
    return new_sound(b.data, (uint32_t)b.frames, 2, MODULE_RATE);
}

static kb_sound *decode_mod(const char *path, char *why, size_t whylen) {
    jar_mod_context_t *ctx = calloc(1, sizeof *ctx);
    if (!ctx) { snprintf(why, whylen, "out of memory"); return NULL; }
    jar_mod_init(ctx);
    jar_mod_setcfg(ctx, MODULE_RATE, 16, 1, 1, 0);
    if (!jar_mod_load_file(ctx, path)) {
        jar_mod_unload(ctx);
        free(ctx);
        snprintf(why, whylen, "the MOD module is damaged or not one jar_mod knows");
        return NULL;
    }
    buf b = { 0 };
    int16_t s[CHUNK * 2];
    bool ok = true;
    unsigned long loops = ctx->loopcount;
    while (ok && ctx->loopcount == loops && b.frames < (size_t)MODULE_RATE * MODULE_MAX_S) {
        jar_mod_fillbuffer(ctx, s, CHUNK, 0);
        ok = add(&b, s, CHUNK);
    }
    jar_mod_unload(ctx);
    free(ctx);
    if (!ok || !b.frames) { free(b.data); snprintf(why, whylen, "out of memory"); return NULL; }
    return new_sound(b.data, (uint32_t)b.frames, 2, MODULE_RATE);
}

static bool is_mod(const uint8_t *b, size_t n) {
    static const char *const tags[] = { "M.K.", "M!K!", "M&K!", "FLT4", "FLT8", "4CHN", "6CHN", "8CHN", "CD81", "OKTA", "OCTA" };
    if (n < 1084) return false;
    for (size_t i = 0; i < sizeof tags / sizeof tags[0]; i++)
        if (!memcmp(b + 1080, tags[i], 4)) return true;
    return b[1080 + 1] == 'C' && b[1080 + 2] == 'H' && b[1080] >= '1' && b[1080] <= '9';   /* "16CH" and the like */
}

static bool is_mp3(const uint8_t *b, size_t n, const char *path) {
    if (n >= 3 && !memcmp(b, "ID3", 3)) return true;
    if (n >= 2 && b[0] == 0xFF && (b[1] & 0xE0) == 0xE0) return true;   /* a frame's sync word */
    const char *dot = strrchr(path, '.');
    return dot && (!strcmp(dot, ".mp3") || !strcmp(dot, ".MP3"));
}

const char *const st_audio_formats = "WAV, Ogg Vorbis, MP3, FLAC, XM or MOD";

kb_sound *st_decode_audio(const uint8_t *bytes, size_t size, const char *path, char *why, size_t whylen) {
    if (size >= 4 && (!memcmp(bytes, "RIFF", 4) || !memcmp(bytes, "OggS", 4))) return kb_sound_load_mem(bytes, size, why, whylen);
    if (size >= 17 && !memcmp(bytes, "Extended Module: ", 17)) return decode_xm(bytes, size, why, whylen);
    if (size >= 4 && !memcmp(bytes, "fLaC", 4)) return decode_flac(bytes, size, why, whylen);
    if (is_mod(bytes, size)) return decode_mod(path, why, whylen);
    if (is_mp3(bytes, size, path)) return decode_mp3(bytes, size, why, whylen);
    snprintf(why, whylen, "not a %s file", st_audio_formats);
    return NULL;
}

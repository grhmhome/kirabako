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
    if (v != v) return 0;   /* not a number: a damaged module */
    v *= 32767.0f;
    return (int16_t)(v > 32767.0f ? 32767 : v < -32768.0f ? -32768 : v);
}

/* grows a stereo buffer while a file is read or a module plays */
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

/* MP3 and FLAC are read a part at a time and only so far: a few megabytes of them can hold many hours */
#define DECODE_MAX_S  1800                   /* half an hour (a project's sound can be 20 minutes) */
#define PART          4096

/* the next part of a file (at most PART frames of `channels`); how many frames, 0 at its end */
typedef size_t (*next_part)(void *from, int16_t *out);
static size_t mp3_part(void *from, int16_t *out) { return (size_t)drmp3_read_pcm_frames_s16(from, PART, out); }
static size_t flac_part(void *from, int16_t *out) { return (size_t)drflac_read_pcm_frames_s16(from, PART, out); }

/* all of it as stereo (more than two channels: the first two; one: both the same); NULL and `why` if not */
static kb_sound *read_parts(next_part next, void *from, int channels, uint32_t rate, const char *none, char *why, size_t whylen) {
    int16_t *in = malloc((size_t)PART * (size_t)channels * sizeof *in), lr[PART * 2];
    buf b = { 0 };
    bool ok = in != NULL, longer = false;
    size_t n;
    while (ok && !longer && (n = next(from, in)) > 0) {
        for (size_t i = 0; i < n; i++) {
            lr[i * 2] = in[i * (size_t)channels];
            lr[i * 2 + 1] = in[i * (size_t)channels + (channels > 1)];
        }
        ok = add(&b, lr, n);
        longer = b.frames / rate >= DECODE_MAX_S;
    }
    free(in);
    if (!ok || longer || !b.frames) {
        free(b.data);
        if (longer) snprintf(why, whylen, "it is longer than %d minutes", DECODE_MAX_S / 60);
        else snprintf(why, whylen, "%s", ok ? none : "out of memory");
        return NULL;
    }
    return new_sound(b.data, (uint32_t)b.frames, 2, rate);
}

static kb_sound *decode_mp3(const uint8_t *bytes, size_t size, char *why, size_t whylen) {
    static const char none[] = "no MP3 audio in it";
    drmp3 *mp3 = malloc(sizeof *mp3);
    if (!mp3) { snprintf(why, whylen, "out of memory"); return NULL; }
    kb_sound *s = NULL;
    if (drmp3_init_memory(mp3, bytes, size, NULL)) {
        if (mp3->channels >= 1 && mp3->sampleRate >= 1000) s = read_parts(mp3_part, mp3, (int)mp3->channels, mp3->sampleRate, none, why, whylen);
        else snprintf(why, whylen, "%s", none);
        drmp3_uninit(mp3);
    } else snprintf(why, whylen, "%s", none);
    free(mp3);
    return s;
}

static kb_sound *decode_flac(const uint8_t *bytes, size_t size, char *why, size_t whylen) {
    static const char none[] = "no FLAC audio in it (or a kind dr_flac cannot read)";
    drflac *flac = drflac_open_memory(bytes, size, NULL);
    kb_sound *s = NULL;
    if (flac && flac->channels >= 1 && flac->sampleRate >= 1000 && flac->sampleRate <= 384000)
        s = read_parts(flac_part, flac, flac->channels, flac->sampleRate, none, why, whylen);
    else snprintf(why, whylen, "%s", none);
    drflac_close(flac);
    return s;
}

/* ---- modules from anywhere: jar_xm and jar_mod trust the numbers in the file they are given (positions, lengths, loops,
 * rows to jump to), so those are put right first, in a copy of the file, or the file is refused. What cannot be known
 * before it plays (a note cut and started again on a channel that never had a sound) is watched while it plays. */
static uint32_t rd16(const uint8_t *b, size_t n, size_t at) { return at + 2 <= n ? (uint32_t)(b[at] | b[at + 1] << 8) : 0; }
static uint32_t rd32(const uint8_t *b, size_t n, size_t at) { return rd16(b, n, at) | rd16(b, n, at + 2) << 16; }
static void wr16(uint8_t *b, size_t n, size_t at, uint32_t v) { if (at + 2 <= n) { b[at] = (uint8_t)v; b[at + 1] = (uint8_t)(v >> 8); } }

#define XM_ROWS         256            /* the most a pattern has, and the most a jump can name */
#define XM_MAX_CHANNELS 128
#define XM_MAX_SAMPLES  128            /* of an instrument (trackers write up to 32) */

/* the file's own sizes: false when they do not fit it. A sample cut short by the end of the file keeps what is there. */
static bool xm_check(uint8_t *b, size_t n) {
    if (n < 80) return false;
    uint32_t head = rd32(b, n, 60), length = rd16(b, n, 64), channels = rd16(b, n, 68), patterns = rd16(b, n, 70), instruments = rd16(b, n, 72);
    uint32_t tempo = rd16(b, n, 76), bpm = rd16(b, n, 78);
    if (head < 20 || head > n - 60 || length > 256 || channels < 1 || channels > XM_MAX_CHANNELS || patterns < 1 || patterns > 256 || instruments > 255) return false;
    if (length < 1) length = 1;
    if (length > 255) length = 255;                               /* jar_xm counts positions in a byte */
    wr16(b, n, 64, length);
    if (rd16(b, n, 66) >= length) wr16(b, n, 66, 0);              /* where it starts again */
    wr16(b, n, 76, tempo < 1 ? 6 : tempo > 31 ? 31 : tempo);
    wr16(b, n, 78, bpm < 32 ? 125 : bpm > 512 ? 512 : bpm);
    size_t at = 60 + (size_t)head;
    for (uint32_t i = 0; i < patterns; i++) {
        uint32_t hl = rd32(b, n, at), rows = rd16(b, n, at + 5), packed = rd16(b, n, at + 7);
        if (at + 9 > n || hl < 9 || hl > n - at || packed > n - at - hl || rows < 1 || rows > XM_ROWS) return false;
        at += hl;
        uint32_t cells = 0, j = 0;
        while (j < packed) {
            uint8_t c = b[at + j];
            uint32_t len = 5;
            if (c & 0x80) { len = 1; for (int k = 0; k < 5; k++) len += c >> k & 1; }
            j += len;
            cells++;
        }
        if (cells > rows * channels || j > 65535) return false;
        at += packed;
    }
    for (uint32_t i = 0; i < instruments && at < n; i++) {        /* (instruments missing at the end are empty ones) */
        uint32_t hl = rd32(b, n, at), ns = rd16(b, n, at + 27);
        if (ns > XM_MAX_SAMPLES || hl > n - at) return false;
        uint32_t sh = ns ? rd32(b, n, at + 29) : 0;
        at += hl;
        if (!ns) continue;
        if (hl < 33 || sh < 18 || sh > 4096 || (size_t)sh * ns > n - at) return false;
        size_t data = at + (size_t)sh * ns;
        for (uint32_t k = 0; k < ns; k++, at += sh) {
            uint32_t len = rd32(b, n, at);
            if (len > n - data) len = (uint32_t)(n - data);
            if (b[at + 14] & 0x10) len &= ~1u;                    /* 16-bit: whole ones */
            wr16(b, n, at, len);
            wr16(b, n, at + 2, len >> 16);
            data += len;
        }
        at = data;
    }
    return true;
}

/* what jar_xm made of it, before it plays; *slots and *loops are its new tables (freed after it) */
static bool xm_tame(jar_xm_context_t *ctx, jar_xm_pattern_slot_t **slots, uint8_t **loops) {
    jar_xm_module_t *m = &ctx->module;
    bool amiga = m->frequency_type == jar_xm_AMIGA_FREQUENCIES;
    int low = 0;                                                  /* the furthest down a sample moves its notes */
    for (int i = 0; i < m->num_instruments; i++) {
        jar_xm_instrument_t *in = &m->instruments[i];
        jar_xm_envelope_t *env[2] = { &in->volume_envelope, &in->panning_envelope };
        for (int e = 0; e < 2; e++) {
            if (env[e]->sustain_point >= env[e]->num_points) env[e]->sustain_enabled = false;
            if (env[e]->loop_start_point >= env[e]->num_points || env[e]->loop_end_point >= env[e]->num_points ||
                env[e]->loop_start_point > env[e]->loop_end_point) env[e]->loop_enabled = false;
            if (!env[e]->sustain_enabled) env[e]->sustain_point = 0;
            if (!env[e]->loop_enabled) env[e]->loop_start_point = env[e]->loop_end_point = 0;
        }
        for (int k = 0; k < in->num_samples; k++) {
            jar_xm_sample_t *s = &in->samples[k];
            if (s->relative_note < low) low = s->relative_note;
            if (s->loop_start >= s->length) s->loop_type = jar_xm_NO_LOOP;
            else if (s->loop_length > s->length - s->loop_start) s->loop_length = s->length - s->loop_start;
            if (!s->loop_length) s->loop_type = jar_xm_NO_LOOP;
            if (s->loop_type == jar_xm_NO_LOOP) s->loop_start = s->loop_length = 0;
            s->loop_end = s->loop_start + s->loop_length;
        }
        for (int k = 0; k < NUM_NOTES && amiga; k++) {            /* a note below the lowest there is makes no sound */
            int j = in->sample_of_notes[k];
            if (j < in->num_samples && k + in->samples[j].relative_note + in->samples[j].finetune / 128.0f < 0) in->sample_of_notes[k] = 255;
        }
    }
    /* every pattern as long as the longest can be: a jump to a row it does not have finds nothing there, and goes on */
    size_t each = (size_t)XM_ROWS * m->num_channels;
    *slots = calloc(m->num_patterns * each, sizeof **slots);
    *loops = calloc(256 * MAX_NUM_ROWS, 1);
    if (!*slots || !*loops) return false;
    ctx->row_loop_count = *loops;
    for (int i = 0; i < m->num_patterns; i++) {
        jar_xm_pattern_slot_t *to = *slots + i * each;
        size_t used = (size_t)m->patterns[i].num_rows * m->num_channels;
        memcpy(to, m->patterns[i].slots, used * sizeof *to);
        m->patterns[i].slots = to;
        for (size_t k = 0; k < used; k++) {
            jar_xm_pattern_slot_t *s = &to[k];
            if (s->effect_type == 0xE && s->effect_param == 0xD0) s->effect_type = s->effect_param = 0;   /* late by nothing */
            if (amiga && s->note >= 1 && s->note + low - 2 < 0) { /* could slide or be tuned to below the lowest note */
                if (s->effect_type == 3 || s->effect_type == 5 || (s->effect_type == 0xE && s->effect_param >> 4 == 5)) s->effect_type = s->effect_param = 0;
                if (s->volume_column >> 4 == 0xF) s->volume_column = 0;
            }
        }
    }
    return true;
}

/* before a tick: an effect that starts the channel's sound again needs one */
static void xm_before(jar_xm_context_t *ctx) {
    static jar_xm_pattern_slot_t nothing;
    if (ctx->current_tick == 0) return;                           /* (a new row is read first) */
    for (int i = 0; i < ctx->module.num_channels; i++) {
        jar_xm_channel_context_t *ch = &ctx->channels[i];
        if (ch->sample || !ch->current) continue;
        int e = ch->current->effect_type, x = ch->current->effect_param >> 4;
        if (e == 27 || (e == 0xE && (x == 9 || (x == 0xD && !ch->current->note && !ch->current->instrument)))) ch->current = &nothing;
    }
}

/* after a tick: periods where the sums on them end, steps that are numbers */
static void xm_after(jar_xm_context_t *ctx) {
    for (int i = 0; i < ctx->module.num_channels; i++) {
        jar_xm_channel_context_t *ch = &ctx->channels[i];
        if (ctx->module.frequency_type == jar_xm_AMIGA_FREQUENCIES) {
            if (!(ch->period <= 32000.0f)) ch->period = 32000.0f;
            if (!(ch->tone_portamento_target_period <= 32000.0f)) ch->tone_portamento_target_period = 32000.0f;
        }
        if (!(ch->step >= 0.0f && ch->step < 1e6f)) ch->step = 0.0f;
    }
}

static kb_sound *decode_xm(const uint8_t *bytes, size_t size, char *why, size_t whylen) {
    jar_xm_context_t *ctx = NULL;
    jar_xm_pattern_slot_t *slots = NULL;
    uint8_t *loops = NULL, *copy = malloc(size);
    if (!copy) { snprintf(why, whylen, "out of memory"); return NULL; }
    memcpy(copy, bytes, size);
    int r = xm_check(copy, size) ? jar_xm_create_context_safe(&ctx, (const char *)copy, size, MODULE_RATE) : 1;
    free(copy);
    if (r != 0 || !ctx) { snprintf(why, whylen, r == 2 ? "out of memory" : "the XM module is damaged"); return NULL; }
    if (!xm_tame(ctx, &slots, &loops)) {
        jar_xm_free_context(ctx);
        free(slots);
        free(loops);
        snprintf(why, whylen, "out of memory");
        return NULL;
    }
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
        for (int done = 0; done < CHUNK / 4;) {                   /* a tick starts only at the first frame of a part */
            int part = 1;
            bool tick = ctx->remaining_samples_in_tick <= 0;
            if (tick) xm_before(ctx);
            else while (done + part < CHUNK / 4 && ctx->remaining_samples_in_tick - (float)part > 0) part++;
            jar_xm_generate_samples(ctx, f + done * 2, (size_t)part);
            if (tick) xm_after(ctx);
            done += part;
        }
        for (int i = 0; i < CHUNK / 2; i++) s[i] = clamp16(f[i]);
        long now = (long)ctx->current_table_index * 1024 + ctx->current_row;
        if (now < pos) back = b.frames;
        pos = now;
        ok = add(&b, s, CHUNK / 4);
    }
    if (back > 0 && jar_xm_get_loop_count(ctx) > 0) b.frames = back;
    jar_xm_free_context(ctx);
    free(slots);
    free(loops);
    if (!ok || !b.frames) { free(b.data); snprintf(why, whylen, ok ? "the XM module is silent" : "out of memory"); return NULL; }
    return new_sound(b.data, (uint32_t)b.frames, 2, MODULE_RATE);
}

#define MOD_PAD (256 * 1024)           /* more than the furthest a sample's 16-bit start and loop can reach past it */

/* the same for a MOD: its tag one jar_mod knows, its order and its samples' loops inside what there is */
static bool mod_check(uint8_t *b, size_t n) {
    uint8_t *tag = b + 1080;
    if (!memcmp(tag, "M&K!", 4)) memcpy(tag, "M.K.", 4);
    if (!memcmp(tag, "CD81", 4) || !memcmp(tag, "OKTA", 4) || !memcmp(tag, "OCTA", 4)) memcpy(tag, "8CHN", 4);
    size_t channels = 0, patterns = 0;
    for (int i = 0; modlist[i].numberofchannels; i++) if (!memcmp(tag, modlist[i].signature, 4)) channels = (size_t)modlist[i].numberofchannels;
    if (!channels) return false;
    if (b[950] < 1) b[950] = 1;                                   /* how many positions it plays */
    if (b[950] > 128) b[950] = 128;
    for (int i = 0; i < 128; i++) {
        if (b[952 + i] > 127) return false;
        if (b[952 + i] >= patterns) patterns = (size_t)b[952 + i] + 1;
    }
    if (patterns * 256 * channels > n - 1084) return false;
    for (size_t k = 0; k < patterns * 64 * channels; k++) {       /* a break to a row past the end: the next pattern's first */
        uint8_t *c = b + 1084 + k * 4;
        if ((c[2] & 0x0F) == 0xD && (c[3] >> 4) * 10 + (c[3] & 0x0F) > 63) c[3] = 0;
    }
    for (int i = 0; i < 31; i++) {                                /* in words, the high byte first */
        uint8_t *s = b + 20 + 30 * i;
        int len = s[22] << 8 | s[23], from = s[26] << 8 | s[27], loop = s[28] << 8 | s[29];
        if (len > 32767) len = 32767;                             /* jar_mod counts bytes in 16 bits */
        if (from >= len) { from = 0; loop = 1; }
        if (loop > len - from) loop = len - from;
        s[22] = (uint8_t)(len >> 8); s[23] = (uint8_t)len;
        s[26] = (uint8_t)(from >> 8); s[27] = (uint8_t)from;
        s[28] = (uint8_t)(loop >> 8); s[29] = (uint8_t)loop;
    }
    return true;
}

static kb_sound *decode_mod(const uint8_t *bytes, size_t size, char *why, size_t whylen) {
    jar_mod_context_t *ctx = calloc(1, sizeof *ctx);
    uint8_t *copy = calloc(size + MOD_PAD, 1);                    /* (it plays from this) */
    if (!ctx || !copy) { free(ctx); free(copy); snprintf(why, whylen, "out of memory"); return NULL; }
    memcpy(copy, bytes, size);
    jar_mod_init(ctx);
    jar_mod_setcfg(ctx, MODULE_RATE, 16, 1, 1, 0);
    if (!mod_check(copy, size) || !jar_mod_load(ctx, copy, (int)size)) {
        free(ctx);
        free(copy);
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
    free(ctx);
    free(copy);
    if (!ok || !b.frames) { free(b.data); snprintf(why, whylen, "out of memory"); return NULL; }
    return new_sound(b.data, (uint32_t)b.frames, 2, MODULE_RATE);
}

static bool is_mod(const uint8_t *b, size_t n) {
    static const char *const tags[] = { "M.K.", "M!K!", "M&K!", "FLT4", "FLT8", "4CHN", "6CHN", "8CHN", "CD81", "OKTA", "OCTA" };
    if (n < 1084) return false;
    for (size_t i = 0; i < sizeof tags / sizeof tags[0]; i++)
        if (!memcmp(b + 1080, tags[i], 4)) return true;
    const uint8_t *t = b + 1080;   /* "2CHN", "16CH" and the like */
    return t[0] >= '1' && t[0] <= '9' && ((t[1] == 'C' && t[2] == 'H' && t[3] == 'N') || (t[1] >= '0' && t[1] <= '9' && t[2] == 'C' && t[3] == 'H'));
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
    if (is_mod(bytes, size)) return decode_mod(bytes, size, why, whylen);
    if (is_mp3(bytes, size, path)) return decode_mp3(bytes, size, why, whylen);
    snprintf(why, whylen, "not a %s file", st_audio_formats);
    return NULL;
}

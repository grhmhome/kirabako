/* Kirabako — Ogg Vorbis loading (stb_vorbis, vendored in third_party/stb_vorbis) and format sniffing.
 * Cartridge audio is untrusted: decoding is bounded by KB_SOUND_MAX_FRAMES and the input size. */
#include "kirabako/kb_audio.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#define STB_VORBIS_HEADER_ONLY
#include "../../third_party/stb_vorbis/stb_vorbis.c"

#define FAIL(...) do { if (err && errlen) snprintf(err, errlen, __VA_ARGS__); goto fail; } while (0)

kb_sound *kb_sound_load_ogg_mem(const void *data, size_t len, char *err, size_t errlen) {
    stb_vorbis *v = NULL;
    kb_sound *s = NULL;
    int16_t *buf = NULL;
    if (!data || len < 28 || len > KB_WAV_MAX_BYTES || len > 0x7FFFFFFF) FAIL("not an Ogg Vorbis file");
    if (memcmp(data, "OggS", 4)) FAIL("not an Ogg Vorbis file");
    int verr = 0;
    v = stb_vorbis_open_memory((const unsigned char *)data, (int)len, &verr, NULL);
    if (!v) FAIL("Ogg Vorbis: unreadable (error %d)", verr);
    stb_vorbis_info info = stb_vorbis_get_info(v);
    if (info.channels < 1 || info.sample_rate < 4000 || info.sample_rate > 192000) FAIL("Ogg Vorbis: unsupported format");
    int ch = info.channels >= 2 ? 2 : 1;           /* more than two channels are mixed down to stereo */
    size_t cap = 0, frames = 0;
    for (;;) {
        if (frames + 4096 > cap) {
            size_t nc = cap ? cap * 2 : 65536;
            if (nc > KB_SOUND_MAX_FRAMES) nc = KB_SOUND_MAX_FRAMES;
            if (nc <= frames) FAIL("Ogg Vorbis: longer than %d minutes", KB_SOUND_MAX_FRAMES / KB_AUDIO_RATE / 60);
            int16_t *nb = realloc(buf, nc * (size_t)ch * sizeof(int16_t));
            if (!nb) FAIL("out of memory");
            buf = nb;
            cap = nc;
        }
        int want = (int)(cap - frames < 4096 ? cap - frames : 4096);
        int got = stb_vorbis_get_samples_short_interleaved(v, ch, buf + frames * (size_t)ch, want * ch);
        if (got <= 0) break;
        frames += (size_t)got;
    }
    if (frames == 0) FAIL("Ogg Vorbis: no audio");
    s = calloc(1, sizeof *s);
    if (!s) FAIL("out of memory");
    int16_t *fit = realloc(buf, frames * (size_t)ch * sizeof(int16_t));   /* the room that was not needed goes back */
    s->data = fit ? fit : buf;
    buf = NULL;
    s->frames = (uint32_t)frames;
    s->channels = (uint8_t)ch;
    s->rate = info.sample_rate;
    stb_vorbis_close(v);
    return s;
fail:
    free(buf);
    free(s);
    if (v) stb_vorbis_close(v);
    return NULL;
}

kb_sound *kb_sound_load_mem(const void *data, size_t len, char *err, size_t errlen) {
    if (data && len >= 4 && !memcmp(data, "OggS", 4)) return kb_sound_load_ogg_mem(data, len, err, errlen);
    if (data && len >= 4 && !memcmp(data, "RIFF", 4)) return kb_sound_load_wav_mem(data, len, err, errlen);
    if (err && errlen) snprintf(err, errlen, "unknown sound format (use WAV or OGG)");
    return NULL;
}

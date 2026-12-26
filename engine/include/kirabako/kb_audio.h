/* Kirabako — audio: software mixer, sounds, WAV loading, tone synth.
 *
 * Output: 44,100 Hz stereo signed 16-bit. KB_AUDIO_CHANNELS voices mix into two buses
 * (music, sfx) under a master volume. The mixer is pure C and deterministic; the HAL only
 * supplies a device that pulls samples (SDL audio on desktop/Pi, nothing when headless).
 */
#ifndef KIRABAKO_KW_AUDIO_H
#define KIRABAKO_KW_AUDIO_H

#include "kb_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KB_AUDIO_RATE       44100
#define KB_AUDIO_CHANNELS   16
#define KB_SOUND_MAX_FRAMES (KB_AUDIO_RATE * 60 * 10)   /* 10 min cap per decoded sound */
#define KB_WAV_MAX_BYTES    (64u * 1024u * 1024u)

typedef struct kb_sound {
    int16_t *data;       /* interleaved if stereo */
    uint32_t frames;
    uint8_t  channels;   /* 1 or 2 */
    uint32_t rate;       /* source sample rate, resampled on playback */
    /* a looping voice repeats only this part (source frames; loop_end 0: the whole sound): an intro, then the loop */
    uint32_t loop_start, loop_end;
} kb_sound;

typedef enum kb_bus { KB_BUS_SFX = 0, KB_BUS_MUSIC = 1, KB_BUS_COUNT } kb_bus;
typedef enum kb_wave { KB_WAVE_SQUARE = 0, KB_WAVE_TRIANGLE, KB_WAVE_SAW, KB_WAVE_SINE, KB_WAVE_NOISE } kb_wave;

/* A voice handle. 0 is never a valid voice. Handles go stale when the voice ends. */
typedef uint32_t kb_voice;

/* ---- sounds ---- */
kb_sound *kb_sound_load_wav_mem(const void *data, size_t len, char *err, size_t errlen);
kb_sound *kb_sound_load_wav_file(const char *path, char *err, size_t errlen);
/* Ogg Vorbis (decoded fully into memory; >2 channels are mixed to stereo). */
kb_sound *kb_sound_load_ogg_mem(const void *data, size_t len, char *err, size_t errlen);
/* WAV or OGG, chosen by the file's first bytes. */
kb_sound *kb_sound_load_mem(const void *data, size_t len, char *err, size_t errlen);
/* Synthesise a tone: freq Hz, duration seconds, volume 0..1, with a short click-free envelope. */
kb_sound *kb_sound_tone(kb_wave wave, float freq, float duration, float volume);
/* Glide from f0 to f1 (chirps, boops). */
kb_sound *kb_sound_sweep(kb_wave wave, float f0, float f1, float duration, float volume);
/* Frees the sound; any voice playing it is stopped first. */
void      kb_sound_free(kb_sound *s);

/* ---- playback ---- */
kb_voice kb_audio_play(const kb_sound *s, kb_bus bus, float volume, float pan, bool loop);   /* loop: see loop_start */
void     kb_audio_stop(kb_voice v);
void     kb_audio_stop_all(void);
void     kb_audio_stop_bus(kb_bus bus);
bool     kb_audio_is_playing(kb_voice v);
void     kb_audio_set_voice_volume(kb_voice v, float volume);
void     kb_audio_set_pitch(kb_voice v, float ratio);     /* 1.0 = normal */
int      kb_audio_active_voices(void);

/* ---- volumes (0..1) ---- */
void  kb_audio_set_master(float v);
float kb_audio_master(void);
void  kb_audio_set_bus_volume(kb_bus bus, float v);
float kb_audio_bus_volume(kb_bus bus);
void  kb_audio_set_mute(bool mute);
bool  kb_audio_muted(void);

/* ---- engine / HAL side ---- */
/* Mix `frames` stereo frames into out (interleaved L,R). Called from the audio device thread. */
void kb_audio_mix(int16_t *out, int frames);
/* Optional lock used around state changes when a real device thread exists. */
void kb_audio_set_lock(void (*lock)(void *), void (*unlock)(void *), void *ud);
/* Reset voices and volumes to defaults (master 1, buses 1, unmuted). Keeps the lock hooks. */
void kb_audio_reset(void);
/* Peak level of the last mix call (0..32767), for meters. */
int  kb_audio_peak(void);
/* The lock above, for the engine's other audio parts (songs). Not re-entrant. */
void kb_audio__lock(void);
void kb_audio__unlock(void);

#ifdef __cplusplus
}
#endif
#endif

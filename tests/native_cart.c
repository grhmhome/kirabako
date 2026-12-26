/* A tiny native cartridge used by test_runtime: draws a box that moves with the D-pad, loads a CSV map
 * through the API, and quits when START is pressed. Built as a shared library; it links nothing from
 * the engine — every call goes through the kb_native_api table. */
#include "kirabako/kb_native.h"
#include <stdio.h>
#include <string.h>

static const kb_native_api *kb;
static int x = 100, frames;
static kb_tilemap *map;
static kb_song *song;
static kb_sound *beep;
static kb_voice voice;

static bool init(void *u) {
    (void)u;
    map = kb->tilemap_load("assets/map.csv", 8, 8);
    kb->log("native cart started");
    /* the entries added later in ABI 1: saves, songs, voices */
    if (KB_NATIVE_HAS(kb, bus_volume)) {
        uint8_t *d;
        size_t n;
        char m[128];
        if (kb->save_read(&d, &n)) { snprintf(m, sizeof m, "save read %d: %.40s", (int)n, (const char *)d); kb->free(d); }
        else snprintf(m, sizeof m, "no save");
        kb->log(m);
        static uint8_t big[KB_NATIVE_SAVE_MAX + 1];
        kb->log(kb->save_write(big, sizeof big) ? "big save written" : "big save refused");
        song = kb->song_load("songs/tune.json");
        kb->log(song ? "song loaded" : "song missing");
        kb->log(kb->song_load("songs/nope.json") ? "bad song loaded" : "bad song refused");
        if (song) kb->song_play(song, 1.0f, 0.0);
        beep = kb->sound_tone(KB_WAVE_SQUARE, 440.0f, 2.0f, 0.5f);
        voice = kb->play(beep, KB_BUS_SFX, 1.0f, 0.0f, false);
        kb->voice_volume(voice, 0.25f);
        kb->voice_pitch(voice, 2.0f);
        kb->bus_volume(KB_BUS_MUSIC, 0.5f);
    }
    return map != NULL;
}
static void update(void *u) {
    (void)u;
    frames++;
    if (kb->btn(KB_BTN_RIGHT)) x++;
    if (KB_NATIVE_HAS(kb, bus_volume)) {
        char m[96];
        if (frames == 60) { snprintf(m, sizeof m, "beat %.2f playing %d voice %d", kb->song_beat(), kb->song_playing(), kb->voice_playing(voice)); kb->log(m); }
        if (frames == 61) { kb->song_mute(1, true); kb->log(kb->song_jump_marker("b") ? "jumped" : "no marker"); }
        if (frames == 62) { snprintf(m, sizeof m, "after jump %.2f", kb->song_beat()); kb->log(m); }
        if (kb->btnp(KB_BTN_A)) { snprintf(m, sizeof m, "native:%d", frames); kb->log(kb->save_write(m, strlen(m)) ? "saved" : "save failed"); }
    }
    if (kb->btnp(KB_BTN_START)) kb->quit();
}
static void draw(void *u) {
    (void)u;
    kb->cls(1);
    kb->rectfill(x, 100, 20, 20, 4);
    kb->text("NATIVE", 4, 4, 3);
}
static void shutdown(void *u) {
    (void)u;
    kb->tilemap_destroy(map);
    map = NULL;
    if (song) { kb->song_free(song); song = NULL; }
    if (beep) { kb->stop(voice); kb->sound_free(beep); beep = NULL; }
}

KB_NATIVE_EXPORT int kirabako_native_abi(void) { return KB_NATIVE_ABI; }

KB_NATIVE_EXPORT bool kirabako_native_start(const kb_native_api *api, kb_app *app) {
    /* the first ABI 1 table ends at project3d; entries added since are checked with KB_NATIVE_HAS where used */
    if (!api || api->abi != KB_NATIVE_ABI || !KB_NATIVE_HAS(api, project3d)) return false;
    kb = api;
    x = 100;
    frames = 0;
    song = NULL;
    beep = NULL;
    app->title = "Native Test";
    app->init = init;
    app->update = update;
    app->draw = draw;
    app->shutdown = shutdown;
    return true;
}

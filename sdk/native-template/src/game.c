/* A native Kirabako cartridge: a bouncing box you can push with the D-pad.
 * Native code is compiled for one machine and is NOT sandboxed (see docs/CARTRIDGES.md).
 * It talks to the console only through the kb_native_api table — it does not link the engine. */
#include "kirabako/kb_native.h"

static const kb_native_api *kb;
static float x = 110, y = 110, vx = 1.2f, vy = 0.8f;
static kb_sound *boop;

static bool init(void *u) {
    (void)u;
    boop = kb->sound_tone(KB_WAVE_TRIANGLE, 330.0f, 0.06f, 0.5f);
    kb->log("native template started");
    return true;
}

static void update(void *u) {
    (void)u;
    if (kb->btn(KB_BTN_LEFT)) vx -= 0.1f;
    if (kb->btn(KB_BTN_RIGHT)) vx += 0.1f;
    if (kb->btn(KB_BTN_UP)) vy -= 0.1f;
    if (kb->btn(KB_BTN_DOWN)) vy += 0.1f;
    x += vx;
    y += vy;
    if (x < 0 || x > 220) { vx = -vx; x = x < 0 ? 0 : 220; kb->play(boop, KB_BUS_SFX, 0.6f, 0.0f, false); }
    if (y < 12 || y > 220) { vy = -vy; y = y < 12 ? 12 : 220; kb->play(boop, KB_BUS_SFX, 0.6f, 0.0f, false); }
    if (kb->btnp(KB_BTN_START)) kb->quit();
}

static void draw(void *u) {
    (void)u;
    kb->cls(1);
    kb->rectfill((int)x, (int)y, 20, 20, 4);
    kb->rect((int)x - 2, (int)y - 2, 24, 24, 3);
    kb->text("NATIVE TEMPLATE", 4, 2, 3);
}

static void shutdown(void *u) {
    (void)u;
    kb->sound_free(boop);
    boop = NULL;
}

KB_NATIVE_EXPORT int kirabako_native_abi(void) { return KB_NATIVE_ABI; }

KB_NATIVE_EXPORT bool kirabako_native_start(const kb_native_api *api, kb_app *app) {
    /* the first ABI 1 table ends at project3d; entries added since are checked with KB_NATIVE_HAS where used */
    if (!api || api->abi != KB_NATIVE_ABI || !KB_NATIVE_HAS(api, project3d)) return false;
    kb = api;
    app->title = "Native Template";
    app->init = init;
    app->update = update;
    app->draw = draw;
    app->shutdown = shutdown;
    return true;
}

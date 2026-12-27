/* Kirabako runtime — cartridge sessions and the error screen (see kb_runtime.h). */
#include "kb_runtime_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SETERR(...) do { if (err && errlen) snprintf(err, errlen, __VA_ARGS__); } while (0)

struct kb_session {
    kb_cart        *cart;
    kb_session_opts opts;
    kb_lua         *lua;
    kb_native      *native;
    kb_app          app;            /* native */
    bool            app_started;
    char            error[640];
    bool            failed, card_removed;
    uint64_t        ticks;
    int             check_every;
};

bool kb_session_call(kb_session *s, const char *fn, const char *arg, char *out, size_t outlen) {
    if (out && outlen) out[0] = 0;
    if (!s || !s->lua || s->failed) return false;
    return kb_lua_call_text(s->lua, fn, arg, out, outlen);
}

kb_session_opts kb_session_opts_default(void) {
    kb_session_opts o;
    memset(&o, 0, sizeof o);
    o.seed = 0x6b69726162616b6full;
    o.allow_native = true;   /* C cartridges run out of the box, like Lua ones (a host can turn them off) */
    return o;
}

static void fail(kb_session *s, const char *msg) {
    if (s->failed) return;
    s->failed = true;
    snprintf(s->error, sizeof s->error, "%s", msg && msg[0] ? msg : "unknown error");
    kb_audio_stop_all();
    kb_log(KB_LOG_ERROR, "%s stopped: %.300s", kb_cart_info(s->cart)->id, s->error);
}

static void apply_manifest_palette(const kb_cart_manifest *m) {
    if (m->has_palette) kb_palette_set(&m->palette);
}

kb_session *kb_session_start(kb_cart *cart, const kb_session_opts *opts, char *err, size_t errlen) {
    if (!cart) { SETERR("no cartridge"); return NULL; }
    const kb_cart_manifest *m = kb_cart_info(cart);
    if (kb_cart_status(cart) != KB_CART_OK) { SETERR("this console cannot run %s", m->name); kb_cart_close(cart); return NULL; }
    kb_session *s = calloc(1, sizeof *s);
    if (!s) { SETERR("out of memory"); kb_cart_close(cart); return NULL; }
    s->cart = cart;
    kb_rt_save_begin();
    s->opts = opts ? *opts : kb_session_opts_default();
    s->check_every = s->opts.presence_check > 0 ? s->opts.presence_check : 30;
    apply_manifest_palette(m);
    kb3d_reset();
    if (m->runtime == KB_CART_RT_NATIVE) {
        if (!s->opts.allow_native) {
            SETERR("%s is native software. It is not sandboxed, so it only runs when native software is allowed "
                   "(it was turned off: developer mode, Cartridges; --no-native; or KIRABAKO_ALLOW_NATIVE=0)", m->name);
            kb_cart_close(cart);
            free(s);
            return NULL;
        }
        s->native = kb_native_load(cart, &s->opts, &s->app, err, errlen);
        if (!s->native) { kb_cart_close(cart); free(s); return NULL; }
        if (s->app.init && !s->app.init(s->app.user)) fail(s, "the program failed to start");
        else s->app_started = true;
        kb_log(KB_LOG_INFO, "started native cartridge %s %s", m->id, m->version);
        return s;
    }
    s->lua = kb_lua_create(cart, &s->opts);
    if (!s->lua) { SETERR("out of memory starting Lua"); kb_cart_close(cart); free(s); return NULL; }
    if (!kb_lua_start(s->lua)) fail(s, kb_lua_error(s->lua));
    kb_log(KB_LOG_INFO, "started cartridge %s %s", m->id, m->version);
    return s;
}

void kb_session_update(kb_session *s) {
    if (!s) return;
    s->ticks++;
    if (!s->failed && s->ticks % (uint64_t)s->check_every == 0 && !kb_cart_present(s->cart)) {
        s->card_removed = true;
        fail(s, "The cartridge was removed while it was running.");
    }
    if (s->failed) return;
    if (s->lua) { if (!kb_lua_update(s->lua)) fail(s, kb_lua_error(s->lua)); }
    else if (s->app.update) s->app.update(s->app.user);
}

void kb_session_draw(kb_session *s) {
    if (!s) return;
    /* software always runs update() before its first draw(), however the frame loop is timed (the OS can start a
     * cartridge in its update and draw in the same frame; a real clock can give a frame with no update tick) */
    if (!s->failed && s->ticks == 0) { kb_cls(0); return; }
    if (!s->failed) {
        if (s->lua) { if (!kb_lua_draw(s->lua)) fail(s, kb_lua_error(s->lua)); }
        else if (s->app.draw) s->app.draw(s->app.user);
    }
    if (s->failed)
        kb_runtime_draw_error(s->card_removed ? "CARTRIDGE REMOVED" : "SOFTWARE STOPPED", kb_cart_info(s->cart)->name,
                              s->card_removed ? "Put the card back in and start the software again from the SD Card screen." : s->error,
                              "HOLD START+SELECT: HOME");
}

void kb_session_end(kb_session *s) {
    if (!s) return;
    if (s->native) {
        if (s->app_started && s->app.shutdown) s->app.shutdown(s->app.user);
        kb_native_unload(s->native);
    }
    kb_lua_destroy(s->lua);
    kb_rt_save_finish();
    kb_audio_stop_all();
    kb3d_reset();
    kb_draw_state_reset();
    kb_cart_close(s->cart);
    free(s);
}

bool kb_session_failed(const kb_session *s) { return s && s->failed; }
const char *kb_session_error(const kb_session *s) { return s && s->failed ? s->error : ""; }
bool kb_session_quit_requested(const kb_session *s) {
    return s && (s->lua ? kb_lua_quit_requested(s->lua) : kb_native_quit_requested(s->native));
}
bool kb_session_card_removed(const kb_session *s) { return s && s->card_removed; }
const kb_cart_manifest *kb_session_info(const kb_session *s) { return s ? kb_cart_info(s->cart) : NULL; }
uint64_t kb_session_ticks(const kb_session *s) { return s ? s->ticks : 0; }
uint32_t kb_session_lua_steps(const kb_session *s, bool drawing) { return s && s->lua ? kb_lua_steps(s->lua, drawing) : 0; }
size_t kb_session_lua_memory(const kb_session *s) { return s && s->lua ? kb_lua_memory(s->lua) : 0; }

/* ------------------------------------------------------------------ error screen */
/* Word-wrap to `cols` characters, drawing at most max_lines lines. Returns lines drawn. */
static int wrap_text(const char *msg, int x, int y, int cols, int max_lines, kb_color c) {
    char line[64];
    int lines = 0;
    const char *p = msg;
    while (*p && lines < max_lines) {
        if (*p == '\n') { p++; continue; }
        int n = 0, last_space = -1;
        while (p[n] && p[n] != '\n' && n < cols) { if (p[n] == ' ') last_space = n; n++; }
        int take = n;
        if (p[n] && p[n] != '\n' && last_space > cols / 3) take = last_space;
        if (take >= (int)sizeof line) take = (int)sizeof line - 1;
        memcpy(line, p, (size_t)take);
        line[take] = '\0';
        if (lines == max_lines - 1 && p[take]) { if (take > 3) { line[take - 3] = line[take - 2] = line[take - 1] = '.'; } }
        kb_text(line, x, y + lines * 9, c);
        lines++;
        p += take;
        while (*p == ' ') p++;
    }
    return lines;
}

void kb_runtime_draw_error(const char *title, const char *name, const char *message, const char *hint) {
    /* fixed high-contrast palette so the message is readable whatever the software set */
    static const kb_palette err_pal = { "error", { { 0x14, 0x10, 0x1c }, { 0x3a, 0x2e, 0x4a }, { 0xb0, 0x4a, 0x5a }, { 0xe8, 0xd8, 0xc8 }, { 0xff, 0xf6, 0xea } } };
    kb_palette_cycle_clear();
    kb_palette_map_reset();
    kb_palette_set(&err_pal);
    kb_palette_set_backdrop(0);
    kb_draw_state_push();
    kb_draw_state_reset();
    kb_cls(0);
    kb_rectfill(0, 0, KB_SCREEN_W, 22, 2);
    kb_text_centered(title ? title : "ERROR", KB_SCREEN_W / 2, 8, 4);
    if (name && name[0]) kb_text_centered(name, KB_SCREEN_W / 2, 32, 3);
    kb_rect(6, 46, KB_SCREEN_W - 12, 164, 1);
    wrap_text(message ? message : "", 12, 54, 36, 17, 4);
    if (hint) {
        kb_rectfill(0, 220, KB_SCREEN_W, 20, 1);
        kb_text_centered(hint, KB_SCREEN_W / 2, 226, 3);
    }
    kb_draw_state_pop();
}

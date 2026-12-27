/* Kirabako runtime internals shared by the session, the Lua runtime and the native loader. */
#ifndef KIRABAKO_RUNTIME_INTERNAL_H
#define KIRABAKO_RUNTIME_INTERNAL_H

#include "kb_runtime.h"
#include "kirabako/kb_native.h"

/* assets from a cartridge */
kb_surface *kb_rt_load_image(kb_cart *cart, const char *path, char *err, size_t errlen);
kb_sound   *kb_rt_load_sound(kb_cart *cart, const char *path, char *err, size_t errlen);
struct kb_song;
struct kb_song *kb_rt_load_song(kb_cart *cart, const char *path, char *err, size_t errlen);   /* its samples from the cartridge too */
kb_tilemap *kb_rt_load_map(kb_cart *cart, const char *path, int tw, int th, char *err, size_t errlen);
/* save data: <save_dir>/<id>.sav, written atomically. Waiting for the card is done by a thread (kb_rt_assets.c);
 * kb_rt_save_finish() returns once everything saved is on the card (the end of a session does this) */
bool  kb_rt_save(const char *save_dir, const char *id, const void *data, size_t len, char *err, size_t errlen);
void  kb_rt_save_finish(void);
void  kb_rt_save_begin(void);   /* a new session: kb_runtime_save_lost() starts over */
char *kb_rt_load_save(const char *save_dir, const char *id, size_t *len);   /* malloc'd or NULL */

/* ---- Lua ---- */
typedef struct kb_lua kb_lua;
kb_lua     *kb_lua_create(kb_cart *cart, const kb_session_opts *o);   /* NULL only when out of memory */
bool        kb_lua_start(kb_lua *L);          /* run the entry script, then init() */
bool        kb_lua_update(kb_lua *L);
bool        kb_lua_draw(kb_lua *L);
const char *kb_lua_error(const kb_lua *L);
bool        kb_lua_quit_requested(const kb_lua *L);
size_t      kb_lua_memory(const kb_lua *L);
uint32_t    kb_lua_steps(const kb_lua *L, bool drawing);   /* thousands of instructions the last update / draw ran */
bool        kb_lua_call_text(kb_lua *L, const char *fn, const char *arg, char *out, size_t outlen);
void        kb_lua_destroy(kb_lua *L);

/* ---- native ---- */
typedef struct kb_native kb_native;
kb_native  *kb_native_load(kb_cart *cart, const kb_session_opts *o, kb_app *app, char *err, size_t errlen);
bool        kb_native_quit_requested(const kb_native *n);
void        kb_native_unload(kb_native *n);

#endif

/* Kirabako — the cartridge runtime: runs a cartridge (Lua or native) as a session inside the OS or the
 * standalone kirabako-run player. A session that hits an error stops calling the software and shows an
 * error screen instead; it never takes the console down (except native code, which is not sandboxed). */
#ifndef KIRABAKO_RUNTIME_H
#define KIRABAKO_RUNTIME_H

#include "kirabako/kirabako.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KB_LUA_DEFAULT_MEMORY   (64u * 1024u * 1024u)   /* bytes per Lua cartridge */
#define KB_LUA_DEFAULT_BUDGET   20000u                  /* thousands of Lua instructions per callback */
#define KB_SAVE_MAX_BYTES       (64 * 1024)

typedef struct kb_session_opts {
    const char *save_dir;          /* kb.save()/kb.load() files go here (NULL: saving unavailable) */
    const char *temp_dir;          /* native cartridges are unpacked here (NULL: system temp folder) */
    bool        allow_native;      /* run native (C, unsandboxed) cartridges at all (default: yes) */
    uint64_t    seed;              /* starting seed for kb.rnd */
    size_t      lua_memory;        /* 0 = KB_LUA_DEFAULT_MEMORY */
    uint32_t    lua_budget;        /* 0 = KB_LUA_DEFAULT_BUDGET; init() gets ten times this */
    bool        exact_steps;       /* kb_session_lua_steps() counts every instruction (makes Lua about half as fast) */
    int         presence_check;    /* frames between "is the card still there" checks; 0 = 30 */
} kb_session_opts;

kb_session_opts kb_session_opts_default(void);

typedef struct kb_session kb_session;

/* Start a cartridge. Takes ownership of cart in every case. Returns NULL (reason in err) if it cannot be
 * started at all: unsupported, native not allowed, wrong machine. A cartridge whose own code fails while
 * starting still returns a session, in the failed state, so its error can be shown. */
kb_session *kb_session_start(kb_cart *cart, const kb_session_opts *opts, char *err, size_t errlen);
void        kb_session_update(kb_session *s);
void        kb_session_draw(kb_session *s);
void        kb_session_end(kb_session *s);

/* After kb_session_end(): what the software saved last did not get onto the card (full, write-protected, broken).
 * The software may have been told too late, or not have said so to the player. */
bool        kb_runtime_save_lost(void);

bool        kb_session_failed(const kb_session *s);
const char *kb_session_error(const kb_session *s);          /* "" when running fine */
bool        kb_session_quit_requested(const kb_session *s); /* the software called kb.quit() */
bool        kb_session_card_removed(const kb_session *s);
const kb_cart_manifest *kb_session_info(const kb_session *s);
uint64_t    kb_session_ticks(const kb_session *s);
size_t      kb_session_lua_memory(const kb_session *s);     /* bytes in use (0 for native) */

/* thousands of Lua instructions the last kb_session_update() / kb_session_draw() ran: a rough count, unless the
 * session was started with exact_steps */
uint32_t    kb_session_lua_steps(const kb_session *s, bool drawing);

/* How fast this machine is (kb_mark.c): three fixed jobs, in milliseconds (well under a second in all). */
#define KB_MARK_VERSION 1
typedef struct kb_speed { double logic, drawing, screen; } kb_speed;
void        kb_speed_mark(kb_speed *out);

/* For developer tools (Kirabako Studio's Play in editor): calls the cartridge's global Lua function `fn` with the
 * text `arg` and copies the text it returns into out (cut to fit). The usual instruction budget applies; an error
 * in it is reported in out and does NOT stop the session. False when the session is not Lua, has stopped, or has
 * no such function, or the call failed. */
bool        kb_session_call(kb_session *s, const char *fn, const char *arg, char *out, size_t outlen);

/* The error screen, drawn in a fixed readable palette (also used by the OS for launch failures). */
void        kb_runtime_draw_error(const char *title, const char *name, const char *message, const char *hint);

#ifdef __cplusplus
}
#endif
#endif

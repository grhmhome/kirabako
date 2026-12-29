/* Kirabako — cartridges: the software format shared by SD cards and installed software.
 *
 * A cartridge is either a folder or a single ".kbx" archive with the same contents:
 *
 *   MY_GAME/
 *     manifest.json        what it is and how to run it (see docs/CARTRIDGES.md)
 *     game/main.lua        entry point (Lua cartridges)
 *     assets/...           sprites (PNG), maps (CSV), audio (WAV/OGG), anything else
 *     icon.png             optional 16×16 icon
 *
 * Cartridges are untrusted input. Everything here is bounded and checked: manifest size and fields,
 * file paths (no absolute paths, "..", odd characters or symlinks escaping the folder), file sizes,
 * archive structure and CRCs. Nothing is ever executed by opening or scanning a cartridge. */
#ifndef KIRABAKO_KB_CART_H
#define KIRABAKO_KB_CART_H

#include "kb_palette.h"
#include "kb_input.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KB_CART_FORMAT         1               /* manifest "kirabako" value this engine understands */
#define KB_CART_MAX_MANIFEST   (64 * 1024)
#define KB_CART_MAX_FILE       (16 * 1024 * 1024)
#define KB_CART_MAX_ARCHIVE    (256u * 1024 * 1024)
#define KB_CART_MAX_ENTRIES    4096
#define KB_CART_MAX_PATH       127

typedef enum kb_cart_result {
    KB_CART_OK = 0,
    KB_CART_NOT_FOUND,       /* nothing at that path */
    KB_CART_READ_ERROR,      /* I/O error, damaged archive */
    KB_CART_NO_MANIFEST,     /* not a Kirabako cartridge */
    KB_CART_BAD_MANIFEST,    /* manifest.json is malformed or missing required fields */
    KB_CART_UNSUPPORTED,     /* well-formed, but this console can't run it (format, engine, runtime, architecture) */
} kb_cart_result;

typedef enum kb_cart_runtime { KB_CART_RT_LUA = 0, KB_CART_RT_NATIVE } kb_cart_runtime;

typedef struct kb_cart_manifest {
    int              format;
    char             id[64];            /* reverse-DNS style, e.g. "dev.kirabako.hopper" */
    char             name[40];
    char             developer[40];
    char             version[24];
    char             description[256];
    char             type[12];          /* "game", "app" or "demo" */
    kb_cart_runtime  runtime;
    char             entry[KB_CART_MAX_PATH + 1];   /* Lua: script path; native: path for this machine */
    char             engine[16];        /* minimum engine version, "0.1.0" */
    bool             has_palette;       /* "palette" given (theme name or five colours) */
    kb_palette       palette;
    char             icon[KB_CART_MAX_PATH + 1];    /* "" if none */
    kb_buttons       controls;          /* buttons the software uses (informational) */
    bool             audio;
    char             architectures[96]; /* "any" for Lua, else the native targets listed */
} kb_cart_manifest;

/* This machine's native target, e.g. "macos-arm64", "linux-arm64". */
const char *kb_cart_host_arch(void);
const char *kb_cart_result_name(kb_cart_result r);

/* Parse + validate manifest text. OK, BAD_MANIFEST or UNSUPPORTED (with a reason in err). For native
 * cartridges, entry is set from the "native" table for this machine (UNSUPPORTED if there is none). */
kb_cart_result kb_cart_manifest_parse(const char *json, size_t len, kb_cart_manifest *m, char *err, size_t errlen);

/* Cartridge-relative paths: letters, digits, '.', '_', '-', '/' separators; no "..", no empty or "."
 * segments, no leading '/', at most KB_CART_MAX_PATH bytes. */
bool kb_cart_path_ok(const char *rel);

typedef struct kb_cart kb_cart;

/* Open a folder or .kbx archive and read its manifest. Returns NULL unless the result is OK or
 * UNSUPPORTED (an unsupported cartridge can still be shown with its name and icon). */
kb_cart *kb_cart_open(const char *path, kb_cart_result *result, char *err, size_t errlen);
void     kb_cart_close(kb_cart *c);
const kb_cart_manifest *kb_cart_info(const kb_cart *c);
kb_cart_result kb_cart_status(const kb_cart *c);   /* OK or UNSUPPORTED */
const char *kb_cart_location(const kb_cart *c);    /* the path it was opened from */
bool     kb_cart_is_archive(const kb_cart *c);

/* Read a whole file (NUL-terminated for convenience; *len excludes it). Caller frees *data. */
bool kb_cart_read(kb_cart *c, const char *rel, uint8_t **data, size_t *len, char *err, size_t errlen);
bool kb_cart_exists(kb_cart *c, const char *rel);
/* The name of file i of a .kbx archive, from 0; NULL after the last one, and for a cartridge folder. */
const char *kb_cart_entry(const kb_cart *c, int i);
/* The icon as 16 rows of 16 characters '0'..'4' or '.', from icon.png (scaled to 16×16). */
bool kb_cart_icon16(kb_cart *c, char rows[16][17]);
/* Still there and unchanged since opening (card not pulled out or replaced)? */
bool kb_cart_present(const kb_cart *c);

/* Is this path a cartridge candidate (a folder holding manifest.json, or a *.kbx file)? */
bool kb_cart_candidate(const char *path);

/* Pack a cartridge folder into a .kbx archive (validates the manifest and every path first). Hidden files and .kbx files
 * (cartridges packed earlier, such as this one's own last result) are left out. */
bool kb_cart_pack(const char *folder, const char *out_kbx, char *err, size_t errlen);

/* Checks a cartridge (folder or .kbx) the way the console reads it: the manifest, every file name, every asset
 * decoded (PNG, WAV/OGG, CSV, songs and other JSON, OBJ), every Lua file compiled, every native library's machine
 * (in the runtime library, which has Lua: runtime/kb_cart_check.c). Each finding goes to `fn` (may be NULL): OK and OTHER per file
 * (`text`: what it is), WARNING (rel ""), PROBLEM (what is wrong). Returns the number of problems; *files (may be
 * NULL) gets the number of files checked. Used by kirabako-pack and Kirabako Studio. */
typedef enum { KB_CHECK_OK, KB_CHECK_OTHER, KB_CHECK_WARNING, KB_CHECK_PROBLEM } kb_check_kind;
typedef void (*kb_cart_check_fn)(void *ud, kb_check_kind kind, const char *rel, const char *text);
int kb_cart_check(const char *path, kb_cart_check_fn fn, void *ud, int *files);

#ifdef __cplusplus
}
#endif
#endif

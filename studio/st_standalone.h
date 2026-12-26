/* Kirabako Studio: games for people without a Kirabako — a Mac app, and Linux and Windows programs, that hold the player
 * (kirabako-run) and the game, and a folder for an RG CubeXX's card. Made from the .kbx an Export wrote.
 * No drawing here (st_export_ui.c). */
#ifndef ST_STANDALONE_H
#define ST_STANDALONE_H
#include <stdbool.h>
#include "st_project.h"
#include "st_publish.h"

/* What kind of program a file is, from its first bytes: "macos-arm64", "macos-x86_64", "macos-universal",
 * "linux-arm64", "linux-armhf", "linux-x86_64", "linux-x86", "windows-x86_64". False (and "") for anything else. */
bool st_binary_kind(const char *path, char *kind, int cap);

/* A player a game can be bundled with */
typedef struct st_player {
    char path[1100];
    char kind[24];                   /* st_binary_kind */
    bool own;                        /* the one Play uses on this computer */
} st_player;

/* The players there are: this computer's own (`own`, may be NULL), then the programs in `players_dir` (the
 * "Players" folder beside the projects: a kirabako-run built on a Raspberry Pi, say), one of each kind (the own
 * one first, then by file name). */
int st_players(const char *own, const char *players_dir, st_player *out, int max);

typedef struct st_standalone {
    char folder[1100];               /* what to share: the folder made, <out>/<slug>-<kind> */
    char main[1100];                 /* the .app, the program, or the .kbx on the card */
    char kind[24];                   /* the player's kind, or "rg-cubexx" */
    char notes[700];                 /* what was done beyond copying (libraries put inside, signing), or left */
} st_standalone;

/* A Mac app: <out>/<slug>-<kind>/<Name>.app with the player as Contents/MacOS/<slug>, the game as
 * Contents/Resources/game.kbx, an icon made from the game's (when it has one), an Info.plist and a READ ME.txt.
 * On a Mac (or with KIRABAKO_STUDIO_MAC_TOOLS=1), the libraries the player needs that are not part of macOS (SDL2)
 * are copied into Contents/Frameworks and pointed at with install_name_tool, and everything is signed ad hoc
 * (codesign -s -): there is no Apple developer account, so it is not notarised. `kbx` is the export's packed file;
 * `player` must be a macOS program. An earlier one there is replaced; a folder that is not one is refused. */
bool st_make_mac_app(const st_project *p, const char *kbx, const char *player, const char *out_dir, st_standalone *r,
                     char *err, int errlen);

/* A Linux program: <out>/<slug>-<kind>/ with the player as <slug>, the game as game.kbx, icon.png (128 x 128, when
 * the game has an icon) and a READ ME.txt. `player` must be a Linux program; it needs SDL2 on the computer that runs
 * it (most Linux desktops have it). */
bool st_make_linux(const st_project *p, const char *kbx, const char *player, const char *out_dir, st_standalone *r,
                   char *err, int errlen);

/* A Windows program: <out>/<slug>-<kind>/ with the player as <Name>.exe, the game as game.kbx and a READ ME.txt. The
 * copy opens no console window and has the game's icon (when it has one) in place of Kirabako's. A player made by this
 * project has SDL2 inside it; one that needs SDL2.dll gets the one beside it. Works on every system: no Windows
 * needed. `player` must be a Windows program. */
bool st_make_windows(const st_project *p, const char *kbx, const char *player, const char *out_dir, st_standalone *r,
                     char *err, int errlen);
/* Puts a 16 x 16 icon in place of Kirabako's in a Windows program's bytes, at each size it has: how many were found */
int st_windows_icon(uint8_t *exe, size_t n, const uint8_t icon[ST_ICON * ST_ICON], const uint32_t pal[5]);

/* For an RG CubeXX: <out>/<slug>-rg-cubexx/ holding SHARE/kirabako/<slug>.kbx (for the card's SHARE drive), with
 * `autostart` also SHARE/kirabako/autostart.txt (the console starts the game when it is switched on), with an
 * `overlay` (Kirabako for KNULLI, platform/rg-cubexx/dist/overlay; NULL or "" for none) also KNULLI/boot/overlay
 * (for a card that has no Kirabako yet), and a READ ME.txt. */
bool st_make_cubexx(const st_project *p, const char *kbx, const char *overlay, bool autostart, const char *out_dir,
                    st_standalone *r, char *err, int errlen);

/* Puts a CubeXX folder's SHARE files on a mounted SHARE drive (an ST_PLACE_CUBEXX place): the .kbx through
 * st_copy_cartridge, then autostart.txt if the folder has one (or removes an autostart.txt there that names this
 * game, when it has none). `out` says what was done. */
bool st_cubexx_install(const st_standalone *r, const st_place *to, char *out, int outlen, char *err, int errlen);

/* The Mac app's icon: an .icns of PNGs at 128, 256, 512 and 1024 pixels from a 16 x 16 icon (slots 0-4 or
 * ST_CLEAR) in a palette, the pixels kept square. Malloc'd, NULL on no memory. */
uint8_t *st_icns_from_icon(const uint8_t icon[ST_ICON * ST_ICON], const uint32_t pal[5], size_t *len);

/* The libraries a Mac program needs that must go inside its app, from `otool -L` output (its first line is the
 * file's own name and is skipped): paths not in /usr/lib or /System. Each is written to out[i] (cap bytes). */
int st_otool_deps(const char *otool_L, char out[][1100], int max);
/* The LC_RPATH folders from `otool -l` output */
int st_otool_rpaths(const char *otool_l, char out[][1100], int max);
#endif

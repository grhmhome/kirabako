/* Kirabako Studio: making a game ready for consoles — a checked cartridge folder and a .kbx file, and copying the
 * .kbx to an SD card, the RG CubeXX's SHARE partition or the simulator's Library. No drawing here (st_export_ui.c). */
#ifndef ST_PUBLISH_H
#define ST_PUBLISH_H
#include <stdbool.h>
#include "st_project.h"

#define ST_PUBLISH_LINES 64
typedef struct st_publish {
    char folder[1100];               /* the cartridge folder: <out>/<slug> */
    char kbx[1100];                  /* the packed file: <out>/<slug>.kbx ("" when not packed) */
    int files, problems;             /* what the console's check found */
    int nlines;                      /* the problems (or, with none, nothing); each "file: what is wrong" */
    char line[ST_PUBLISH_LINES][200];
    char notes[300];                 /* what the export changed (an ID or version that had to be fixed) */
} st_publish;

/* Exports the project (whose folder is `src`, for its audio files) into <out_dir>/<slug>, replacing an earlier
 * export there, checks it the way the console reads cartridges, and when nothing is wrong packs <slug>.kbx next to
 * it. False with `err` when it could not be written; a check that finds problems returns true with problems > 0
 * (and no .kbx). */
bool st_publish_game(const st_project *p, const char *src, const char *out_dir, st_publish *r, char *err, int errlen);

/* Eject to code: the project as a normal SDK cartridge folder, <out_dir>/<slug>-code, to keep working on in a text
 * editor with the SDK's tools (kirabako-run, kirabako-pack). The same files as an export (main.lua the Studio's game
 * runtime, game.lua the project's data, events.lua its events as commented Lua, scripts/, the pictures and sounds),
 * plus a README.md saying what each is. The Studio project is not changed. Refuses a folder that is already there
 * (an eject is not repeated over code that may have been edited). Checked as the console reads cartridges: the
 * problems found (none, normally) are in r. */
bool st_publish_eject(const st_project *p, const char *src, const char *out_dir, st_publish *r, char *err, int errlen);

/* A place a .kbx can go */
typedef enum { ST_PLACE_CARD, ST_PLACE_CUBEXX, ST_PLACE_LIBRARY } st_place_kind;
typedef struct st_place {
    st_place_kind kind;
    char name[128];                  /* the volume's name, or "Simulator Library" */
    char dest[1100];                 /* the folder the file goes in */
} st_place;

/* The places that exist now: mounted cards and drives (macOS /Volumes, Linux /media and /run/media; the system
 * disk is left out), then the simulator's Library. A volume with "Games" and "Kirabako" folders (the card a CubeXX
 * starts Kirabako from; games go in Games), one with "roms" and "system" folders, or called SHARE, is
 * taken as an RG CubeXX card's SHARE partition (games go in its kirabako folder); any other card gets the file at
 * its top if it already has cartridges there, otherwise in a kirabako folder (the console looks in both).
 * KIRABAKO_STUDIO_VOLUMES (":"-separated folders) replaces the volume search (for tests). */
int st_places(st_place *out, int max);

/* Copies a .kbx into a place (making its folder), through a temporary name so a half-copied file is never left
 * with the real name, then opens the copy as the console would. `out` gets the copy's path. */
bool st_copy_cartridge(const char *kbx, const st_place *to, char *out, int outlen, char *err, int errlen);
#endif

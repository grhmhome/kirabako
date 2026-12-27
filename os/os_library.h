/* Kirabako OS — software library model: folders, items, renaming, moving, sorting, persistence.
 * Pure logic (no drawing), so it is fully unit-testable. */
#ifndef KIRABAKO_OS_LIBRARY_H
#define KIRABAKO_OS_LIBRARY_H

#include "kirabako/kirabako.h"

#define OS_MAX_FOLDERS  32
#define OS_MAX_ITEMS    560     /* the built-in software and OS_INSTALLED_MAX cartridges */
#define OS_NAME_MAX     21      /* 20 visible characters + NUL */
#define OS_ID_MAX       64
#define OS_DESC_MAX     200
#define OS_UNSORTED     "Unsorted"

typedef enum os_sw_type { OS_SW_GAME = 0, OS_SW_APP, OS_SW_DEMO, OS_SW_UTILITY, OS_SW_TYPE_COUNT } os_sw_type;
typedef enum os_sort { OS_SORT_NAME = 0, OS_SORT_TYPE, OS_SORT_RECENT, OS_SORT_COUNT } os_sort;

typedef struct os_item {
    char        id[OS_ID_MAX];          /* stable identity, e.g. "builtin.palette-lab" */
    char        name[OS_NAME_MAX];      /* display name (may be renamed by the user) */
    char        original_name[OS_NAME_MAX];
    char        developer[OS_NAME_MAX];
    char        version[12];
    char        description[OS_DESC_MAX];
    os_sw_type  type;
    int         folder;                 /* index into folders */
    uint32_t    last_played;            /* library play counter value, 0 = never */
    const char *const *icon;            /* 16 rows × 16 chars of '0'..'4' / '.', or NULL */
    int         builtin;                /* index in the built-in registry, -1 for installed software */
} os_item;

typedef struct os_folder {
    char name[OS_NAME_MAX];
    bool system;                        /* "Unsorted": cannot be renamed or deleted */
} os_folder;

/* What the owner decided about software that is not here at the moment (its file was taken off the card, or could
 * not be read): the folder, the name and when it was played. It gets them back when it returns. */
#define OS_MAX_AWAY     512     /* as many as can be installed: the games folder may be missing for once */
typedef struct os_away {
    char     id[OS_ID_MAX];
    char     name[OS_NAME_MAX];         /* "" = not renamed */
    int      folder;
    uint32_t last_played;
} os_away;

typedef struct os_library {
    os_folder folders[OS_MAX_FOLDERS];
    int       nfolders;
    os_item   items[OS_MAX_ITEMS];
    int       nitems;
    os_sort   sort;
    uint32_t  play_counter;
    int       last_folder;              /* -1 = library root */
    int       last_index;
    os_away   away[OS_MAX_AWAY];        /* oldest first */
    int       naway;
} os_library;

const char *os_sw_type_name(os_sw_type t);
const char *os_sort_name(os_sort s);
os_sw_type  os_sw_type_default_folder_hint(os_sw_type t);

/* Names: printable ASCII 32..126 except tab, trimmed, 1..20 chars. */
bool os_name_valid(const char *s);
/* Copy a cleaned version of s (invalid chars dropped, trimmed, truncated). */
void os_name_sanitize(const char *s, char *out, size_t cap);

void os_lib_init_defaults(os_library *lib);               /* Games, Applications, Demos, Utilities, Unsorted */
int  os_lib_folder_find(const os_library *lib, const char *name);   /* case-insensitive */
int  os_lib_folder_unsorted(const os_library *lib);
int  os_lib_folder_create(os_library *lib, const char *name);       /* index or -1 (invalid, duplicate, full) */
bool os_lib_folder_rename(os_library *lib, int folder, const char *name);
/* Deletes a folder. Its software is NEVER deleted: it moves to Unsorted. Returns items moved, or -1. */
int  os_lib_folder_delete(os_library *lib, int folder);
int  os_lib_folder_count(const os_library *lib, int folder);

/* Add software if its id is not present yet. Software that was here before goes back to its folder and name (os_away);
 * anything else into default_folder (created if needed), else Unsorted. */
int  os_lib_add_item(os_library *lib, const os_item *proto, const char *default_folder);
int  os_lib_item_find(const os_library *lib, const char *id);
/* Remove an item (installed software that is gone; it is remembered in away). Later items shift down by one. */
bool os_lib_item_remove(os_library *lib, int item);
/* The same software, now with what p says (an updated cartridge): name, developer, version, description, type.
 * Its folder and a name given by the owner stay. */
void os_lib_item_refresh(os_library *lib, int item, const os_item *p);
bool os_lib_item_rename(os_library *lib, int item, const char *name);  /* "" restores the original name */
bool os_lib_item_move(os_library *lib, int item, int folder);
void os_lib_mark_played(os_library *lib, int item);
/* Items of a folder in the current sort order. Returns count. */
int  os_lib_folder_items(const os_library *lib, int folder, int *out, int max);

/* Persistence (text, tab-separated). Load applies saved folders/names/positions onto the current
 * library: unknown ids (software that is not installed now) go to away, missing ids keep defaults. */
int  os_lib_save(const os_library *lib, char *buf, size_t cap);
bool os_lib_load(os_library *lib, const char *text, size_t len);

/* Small file helpers (atomic write via temp file + rename). */
bool  os_file_write(const char *path, const char *data, size_t len);
char *os_file_read(const char *path, size_t max, size_t *len_out);   /* malloc'd, NUL-terminated; NULL on error */

#endif

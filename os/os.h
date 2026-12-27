/* Kirabako OS — the console shell. It is itself a kb_app; software it launches runs inside it. */
#ifndef KIRABAKO_OS_H
#define KIRABAKO_OS_H

#include "os_builtins.h"
#include "os_library.h"
#include "os_settings.h"

/* between the folders of a list: ':', but ';' on Windows, where a path has a ':' in it */
#ifdef _WIN32
#define OS_LIST_SEP ';'
#else
#define OS_LIST_SEP ':'
#endif

typedef struct os_config {
    const char *data_dir;        /* settings.cfg + library.cfg live here; NULL = no persistence */
    bool        force_dev_mode;  /* as if START+SELECT were held while switching on */
    const char *games_dirs;      /* installed cartridges (OS_LIST_SEP-separated); NULL = <data_dir>/cartridges */
    const char *card_dirs;       /* where a cartridge SD card appears (':'-separated; an entry ending
                                  * in a slash and star means "any mounted subfolder"); NULL = no physical slot (simulator: virtual card) */
    bool        play_card;       /* start the cartridge in the slot at once (kirabako-sim --play) */
    bool        allow_native;    /* native (compiled C, unsandboxed) cartridges always allowed (--allow-native) */
    bool        deny_native;     /* ... or always refused (--no-native, KIRABAKO_ALLOW_NATIVE=0); otherwise the user's setting (on) */
} os_config;

typedef enum os_scene {
    OS_SCENE_MAIN = 0, OS_SCENE_LIBRARY, OS_SCENE_FOLDER, OS_SCENE_INFO, OS_SCENE_CART,
    OS_SCENE_SETTINGS, OS_SCENE_TESTER, OS_SCENE_SOUND, OS_SCENE_THEME, OS_SCENE_ABOUT, OS_SCENE_DEV,
    OS_SCENE_APP, OS_SCENE_DISPLAY, OS_SCENE_DEVICE, OS_SCENE_CLOCK, OS_SCENE_COUNT
} os_scene;

/* SD-card cartridge slot states (spec §4.3). */
typedef enum os_cart_state {
    OS_CART_NONE = 0, OS_CART_INSERTED, OS_CART_SCANNING, OS_CART_VALID, OS_CART_INVALID,
    OS_CART_UNSUPPORTED_FS, OS_CART_READ_ERROR, OS_CART_EJECTED, OS_CART_STATE_COUNT
} os_cart_state;

typedef struct os_cart_info {
    os_cart_state state;
    char name[OS_NAME_MAX];
    char detail[128];
    const char *const *icon;     /* optional 16×16 icon art */
} os_cart_info;

/* Home combo: hold START + SELECT this many frames inside software to return to the OS. */
#define OS_HOME_HOLD_FRAMES 60
/* Boot splash length in frames; START+SELECT held at the end enters developer mode. */
/* The OS opens on the home screen. Holding START+SELECT from power-on for this long opens developer mode. */
#define OS_DEV_HOLD_FRAMES 45
#define OS_DEV_ABOUT_FRAMES 90   /* hold L+R on Settings > About */

kb_app            os_app(const os_config *cfg);
os_scene          os_current_scene(void);
const char       *os_scene_name(os_scene s);
const char       *os_running_app_id(void);      /* NULL when no software is running */
os_library       *os_library_get(void);
const os_settings *os_settings_get(void);
bool              os_modal_active(void);
/* Test hook: show a fixed slot state instead of the real slot (NULL returns to the real slot). */
void              os_set_cart_info(const os_cart_info *ci);
const os_cart_info *os_cart_info_get(void);
/* Virtual SD card (simulator): a folder or .kbx file becomes the card in the slot. */
void              os_card_insert(const char *path);
void              os_card_remove(void);
const char       *os_card_path(void);           /* "" when the slot is empty */
int               os_installed_count(void);     /* installed cartridges found in the games folders */
const char       *os_cart_state_name(os_cart_state s);
/* A file in the OS data folder, for built-in apps that keep things (Palette Studio). false when this session
 * has no data folder (nothing is saved). */
bool              os_data_file(const char *name, char *out, size_t cap);
/* Built-in software that is ending has something to tell the player: shown on the home screen. */
void os_message(const char *text);

#endif

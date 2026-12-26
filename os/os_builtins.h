/* Kirabako OS — software built into the system image (installed software and cartridges arrive in M4). */
#ifndef KIRABAKO_OS_BUILTINS_H
#define KIRABAKO_OS_BUILTINS_H

#include "os_library.h"

typedef struct os_builtin {
    os_item     info;            /* id, name, developer, version, description, type, icon */
    const char *default_folder;
    kb_app    (*make)(void);     /* returns the app (state is static inside the module) */
} os_builtin;

int               os_builtin_count(void);
const os_builtin *os_builtin_get(int i);
/* Register every built-in into the library (idempotent). */
void              os_builtins_register(os_library *lib);

/* individual apps */
kb_app os_app_palette_lab(void);
kb_app os_app_sketch_pad(void);
kb_app os_app_star_catcher(void);
kb_app os_app_palette_studio(void);

#endif

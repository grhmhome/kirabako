/* Kirabako simulator — debugger side panel (F2) with pages (F3) and key rebinding (F4).
 * Drawn with the engine itself into a 160×240 surface using its own five-colour palette, then
 * shown beside the console by the HAL. It never touches the console framebuffer. */
#ifndef KIRABAKO_SIM_PANEL_H
#define KIRABAKO_SIM_PANEL_H

#include "kirabako/kirabako.h"

#define SIM_PANEL_W 160
#define SIM_PANEL_H 240

typedef enum { SIM_PAGE_STATS = 0, SIM_PAGE_INPUT, SIM_PAGE_LOG, SIM_PAGE_HELP, SIM_PAGE_COUNT } sim_page;

typedef struct sim_panel {
    bool        visible;
    int         page;
    bool        rebinding;
    int         rebind_step;                  /* index into KB_BTN_COUNT */
    kb_keymap_entry pending[KB_BTN_COUNT];
    int         suppress_frames;              /* ignore controller briefly after rebinding */
    kb_buttons  raw_buttons;                  /* controller state as seen by the host */
    char        save_path[512];               /* where rebinding saves input.cfg */
    char        status[48];
    int         status_frames;
    /* virtual SD card: Ctrl/Cmd+I inserts / removes card_path; dropping a folder or .kbx inserts it */
    char        card_path[1024];
    bool        card_in;
    void      (*card_insert)(const char *path);
    void      (*card_remove)(void);
    kb_surface *surf;                         /* wraps pixels[] (not counted as a game surface) */
    kb_surface  surf_storage;
    uint8_t     pixels[SIM_PANEL_W * SIM_PANEL_H];
    uint32_t    argb[SIM_PANEL_W * SIM_PANEL_H];
} sim_panel;

/* Five-colour palette of the debugger chrome. */
const kb_palette *sim_panel_palette(void);

bool sim_panel_init(sim_panel *p, const char *save_path);
void sim_panel_shutdown(sim_panel *p);
/* Install as kb_config.hooks. */
kb_host_hooks sim_panel_hooks(sim_panel *p);
/* Render the current page into p->argb (also done automatically by the frame hook). */
void sim_panel_render(sim_panel *p, kb_hal *hal, const kb_present_opts *opts);

#endif

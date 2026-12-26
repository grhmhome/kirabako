/* Kirabako Studio: helpers shared by the editors inside the app (st_app.c, st_maped.c). Not a public interface. */
#ifndef ST_APP_INT_H
#define ST_APP_INT_H
/* the key for shortcuts, as it is called on this computer */
#ifdef __APPLE__
#define ST_CMD "Cmd"
#else
#define ST_CMD "Ctrl"
#endif
#include "st_app.h"
#include "st_evref.h"
#include "st_tutorial.h"

typedef enum { ST_MTOOL_PAINT, ST_MTOOL_ERASE, ST_MTOOL_FILL, ST_MTOOL_RECT, ST_MTOOL_PICK, ST_MTOOL_COUNT } st_map_tool;

void  st_app_change(st_app *a);            /* before every change: one undo step */
void  st_app_change_grouped(st_app *a);    /* one undo step per drag / typing session */
int   st_label_w(st_app *a);
void  st_text_field(st_app *a, const char *label, char *model, int cap);
bool  st_number_field(st_app *a, const char *key, int *v, int lo, int hi);   /* typed; part of the project (undo) */
bool  st_int_box(st_app *a, const char *key, int *v, int lo, int hi);        /* typed; not part of the project */
void  st_help(st_app *a, st_view view);    /* the "How this works" box at the top of an editor (if help is on) */
void  st_paragraph(st_app *a, const char *text);
int   st_space_left(st_app *a, int below);   /* height from the next row to the editor's bottom, less `below` */
int   st_row_h(st_app *a);
mu_Rect st_fit(mu_Rect box, int w, int h);   /* a w×h image centred in box: whole-pixel zoom, or shrunk to fit */   /* wrapped text across the whole width */
mu_Rect st_pixel_canvas(st_app *a, const st_sprite *geom, uint8_t *f, const uint8_t *prev, const uint32_t *pal, mu_Rect area,
                        const char *key);
void  st_pixel_tools(st_app *a, const uint32_t *pal, int extra, const int *extra_w);
void  st_palette_menu(st_app *a, int *pal, const char *key, int width);
const uint32_t *st_pal_colours(const st_app *a, int pal);

int   st_app_new_flag(st_app *a);           /* a new custom flag with a script; its bit or -1 */
int   st_app_object_script(st_app *a, int obj);   /* a new script for the object from the template; its index or -1 */
int   st_app_map_script(st_app *a, int map);      /* the same for a map */
void  st_tileset_editor(st_app *a);
void  st_path_field(st_app *a, const char *label, char *model, int cap);   /* a file's path: a row of its own, no undo */
bool  st_inline_text(st_app *a, const char *key, char *model, int cap);   /* a text box in the next layout cell (undo) */
bool  st_edit_text(st_app *a, const char *key, const char *current, char *out, int cap);   /* keeps what is typed while focused */
bool  st_tenths_field(st_app *a, const char *key, int *v, int lo, int hi); /* seconds typed with one decimal, kept in tenths */
void  st_events_editor(st_app *a);          /* st_events_ui.c */
void  st_variables_page(st_app *a);
void  st_screens_page(st_app *a);
void  st_sfx_editor(st_app *a);             /* st_sound_ui.c */
void  st_tune_editor(st_app *a);
void  st_song_editor(st_app *a);            /* st_song_ui.c */
void  st_audio_page(st_app *a);
void  st_particles_page(st_app *a);         /* st_fx_ui.c */
void  st_hud_page(st_app *a);               /* st_hud_ui.c */
void  st_scene_page(st_app *a);             /* st_scene_ui.c */
bool  st_typed_number(st_app *a, const char *key, int *v, int lo, int hi);   /* typed; not part of the project */
void  st_export_page(st_app *a);
bool  st_menu(st_app *a, const char *label, const char *popup);              /* a button opening a popup; true while open */
bool  st_menu_item(st_app *a, const char *label, bool on, int width);       /* a popup's line; true when chosen */
void  st_note(st_app *a, const char *text);                                 /* dim text in the next cell */
void  st_slot_row(st_app *a, const char *label, int *slot, const uint32_t *pal, const char *keyfmt);   /* five colour slots */
void  st_sound_menu(st_app *a, char *model, const char *label, const char *popup, bool music, int width);   /* (none) + every sound */
void  st_map_editor(st_app *a);
/* how the screen changes: a menu, then its colour and time; key: added to the menu's name to tell two apart */
void  st_transition_fields(st_app *a, const char *label, const char *key, int *trans, int *colour, int *time, int pal, const char *off);
void  st_find_open(st_app *a);
bool  st_find_key(st_app *a, int key);     /* arrows and Escape while it is open; true: it used the key */
void  st_find_window(st_app *a, int W, int H, int topH);
bool  st_map_settings(st_app *a, int inner);   /* a map's settings column (2D and 3D); true: went to its events */
void  st_world_editor(st_app *a);           /* st_world_ui.c: a 3D map */
void  st_mat3_page(st_app *a);
void  st_model_page(st_app *a);
void  st_world_ui_free(st_app *a);          /* the meshes the 3D pages keep */
void  st_world_new_map(st_app *a);          /* + 3D map */
void  st_object_editor(st_app *a);
void  st_play_window(st_app *a, int W, int H, int topH);   /* st_play_ui.c */
void  st_dialogue_page(st_app *a);          /* st_talk_ui.c */
void  st_card_picture(st_app *a, const st_card *c, bool ending, uint8_t *pix);   /* the title / end screen, 240×240 */
void  st_menus_page(st_app *a);
void  st_menu_picture(st_app *a, const char *title, const char *const *items, int n, int sel, int pal, const char *label, int size);   /* a menu over the first map */
void  st_player_page(st_app *a);            /* st_player_ui.c */
void  st_langs_page(st_app *a);
void  st_perf_tab(st_app *a, int w);        /* Play in editor's Performance tab */
void  st_learn_page(st_app *a);             /* st_learn_ui.c */
void  st_cheat_window(st_app *a, int W, int H, int topH);
void  st_tutorial_window(st_app *a, int W, int H, int topH);   /* st_guides_ui.c */
void  st_tutorial_highlight(st_app *a);     /* after the frame is drawn: the glowing box round the button to press */
void  st_evref_window(st_app *a, int W, int H, int topH);
#endif

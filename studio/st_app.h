/* Kirabako Studio: the application. Everything the window shows is drawn by st_app_frame into app->canvas; the
 * SDL front end (st_main_sdl.c) only passes input in and shows the canvas, and tests drive the same calls with no
 * window. */
#ifndef ST_APP_H
#define ST_APP_H
#include <stdbool.h>
#include "st_canvas.h"
#include "st_code.h"
#include "st_project.h"
#include "st_perf.h"
#include "st_ui.h"

/* the five tabs along the top, in the order a game is made; each shows its own list on the left */
typedef enum { ST_TAB_GAME, ST_TAB_ART, ST_TAB_SOUND, ST_TAB_WORLD, ST_TAB_OBJECTS, ST_TAB_SCRIPTS, ST_TAB_COUNT } st_tab;
/* what the big editor area shows; each view belongs to one tab (st_view_tab) */
typedef enum { ST_VIEW_GUIDE, ST_VIEW_SETTINGS, ST_VIEW_PALETTE, ST_VIEW_FLAGS,    /* Game */
               ST_VIEW_SCREENS, ST_VIEW_VARS,                                      /* Game: title & ending, variables */
               ST_VIEW_SPRITE, ST_VIEW_TILESET,                                    /* Art */
               ST_VIEW_SFX, ST_VIEW_TUNE, ST_VIEW_AUDIO,                           /* Sound */
               ST_VIEW_MAP,                                                        /* World */
               ST_VIEW_OBJECT,                                                     /* Objects */
               ST_VIEW_SCRIPT, ST_VIEW_IMPORT,                                     /* Scripts */
               ST_VIEW_EVENTS,                                                     /* the events of ev_kind / ev_owner */
               ST_VIEW_EXPORT,                                                     /* Game: making the cartridge */
               ST_VIEW_DIALOGUE, ST_VIEW_MENUS,                                    /* Game: dialogue; menus & text */
               ST_VIEW_LEARN,                                                      /* Scripts: Learn Lua */
               ST_VIEW_SONG,                                                       /* Sound: the piano-roll music editor */
               ST_VIEW_PARTICLES,                                                  /* Art: the particle designer */
               ST_VIEW_HUD,                                                        /* Game: the HUD editor */
               ST_VIEW_SCENE,                                                      /* Game: the cutscene editor */
               ST_VIEW_MAT3, ST_VIEW_MODEL,                                        /* World: 3D materials and models */
               ST_VIEW_PLAYER, ST_VIEW_LANGS,                                      /* Game: the player's settings; languages */
               ST_VIEW_COUNT } st_view;

/* the music editor's state (st_song_ui.c): not part of the project */
#define ST_PIANO_KEYS 25                   /* the computer keyboard's two rows as two octaves and a note */
struct kb_song;
struct kb_sound;
typedef struct st_songed {
    int song, track;                       /* what the state below is for (it resets when they change) */
    int snap;                              /* ticks a grid step (ST_SONG_PPQ / 4: sixteenths) */
    int zoom, key_h;                       /* pixels a beat; pixels a note row */
    int scroll_tick, top_pitch;            /* the view: the first tick on the left, the note at the top */
    int cursor;                            /* where Play starts, Paste puts notes and step input writes (ticks) */
    bool metronome, follow, record, keys_on;
    int drag;                              /* what the mouse is doing (st_song_ui.c) */
    int drag_note, drag_tick, drag_pitch, drag_len, drag_x, drag_y, drag_moved;
    int box_t0, box_p0;                    /* a box selection's corner (tick, pitch) */
    int last_len;                          /* the length a new note gets */
    unsigned char *sel;                    /* which notes of the track are selected (parallel to its notes) */
    int selcap;
    st_snote *clip;                        /* copied notes of one track, their starts from 0 */
    int nclip, clip_span;
    st_snote *bars_clip[ST_SONG_TRACKS];   /* Copy bars: every track's notes in the range */
    int bars_n[ST_SONG_TRACKS], bars_span;
    int arr_from, arr_to;                  /* the bars chosen on the arrangement strip (ticks; -1 none) */
    struct kb_song *ks;                    /* what is playing (made from the song), or NULL */
    uint64_t ks_hash;
    struct { char file[64]; struct kb_sound *snd; } cache[ST_MAX_AUDIO];   /* samples, loaded once */
    int ncache;
    unsigned piano_prev;                   /* the keys held last frame */
    int rec_start[ST_PIANO_KEYS], rec_note[ST_PIANO_KEYS];   /* notes being recorded (tick, index; -1) */
    int octave;                            /* the note of the computer keyboard's Z (C3 = 48) */
} st_songed;
typedef enum { ST_TOOL_PENCIL, ST_TOOL_ERASER, ST_TOOL_LINE, ST_TOOL_RECT, ST_TOOL_FILLED, ST_TOOL_ELLIPSE, ST_TOOL_FILL,
               ST_TOOL_PICK, ST_TOOL_COUNT } st_tool;

typedef struct st_app {
    st_ui *ui;
    st_canvas canvas;
    char projects_dir[1024];
    char examples_dir[1024];        /* example projects shipped with the Studio (next to its fonts) */
    char templates_dir[1024];       /* the templates New project can start from (next to the examples) */
    int new_template;               /* the Start screen's choice: 0 empty, then ST_TEMPLATES[n - 1] */

    bool has_project, dirty;
    st_project proj;
    st_history hist;
    char dir[1024];                 /* the open project's folder */
    double now, last_change, last_autosave;

    st_tab tab;
    st_view view, tab_view[ST_TAB_COUNT];   /* the view shown, and the one each tab comes back to */
    struct { int kind, owner; } tab_ev[ST_TAB_COUNT];   /* whose events, where that is the events page */
    bool help;                      /* the "How this works" boxes are shown */
    int help_h;                     /* height the help box took at the top of the editor this frame */
    bool map_settings;              /* the map's right-hand column shows the map's settings, not tiles and objects */
    int ev_kind, ev_owner;          /* whose events the events page shows (st_owner; map or object index) */
    bool show_lua;                  /* the events page shows its Lua */
    int card_edit;                  /* the screens page: 0 the title screen, 1 the end screen */
    int new_spr_w, new_spr_h, new_tile, new_map_w, new_map_h;   /* the sizes typed on the left for new things */
    int size_w, size_h, size_spr;   /* the sprite editor's Size boxes, for sprite size_spr - 1 */
    int sel_pal, sel_slot, sel_spr, frame, anim, color, tool;
    bool grid, onion, playing;
    /* tile sets and maps */
    int sel_ts, sel_tile, sel_map, layer, map_tool, map_zoom, brush;   /* brush: cell to paint (tile + 1); layer 3 = objects */
    int sel_obj, obj_brush;         /* object type being edited / being placed */
    int sel_sfx, sel_tune, sel_audio;   /* the sound effect, tune and audio file being edited */
    int tune_ch, tune_low, tune_page;   /* the tune editor: channel, lowest note shown, first step shown / 32 */
    int tune_fx;                        /* the effect clicking a note gives it (ST_FX_NONE: clicks place notes) */
    char export_dir[1024];              /* Export: where cartridges are written (default <projects_dir>/Exports) */
    struct st_publish *pub;             /* the last export's result (NULL before one) */
    int icon_ink;                       /* the icon editor's colour: 0-4, or ST_CLEAR */
    char copied[600];                   /* what the last copy to a card did */
    double close_asked;                 /* when Close was pressed with changes not saved (0: not) */
    double places_t;                    /* when the list of cards was last looked at */
    int nplaces;
    struct st_place *places;            /* ST_MAX_PLACES of them */
    int tune_drag;                      /* the note whose end is being dragged (its first step), or -1 */
    /* Play in editor (st_play_ui.c) */
    struct st_play *play;               /* the game running in the editor (NULL: none) */
    struct st_project *play_proj;       /* the project the running game was made from (a change reloads it) */
    double play_check, play_ask_t;      /* when the project was last compared; when the game was last asked (-1: now) */
    bool play_focus;                    /* the keyboard plays the game */
    bool play_fresh;                    /* started this frame (the click that started it keeps the keyboard there) */
    bool play_boxes, play_reload;       /* collision boxes shown; edits reload the game */
    int play_zoom, play_tab, play_obj;  /* 1-3 (0: fit); Watch / Objects / Log / Speed; the object looked at (1-based, -1) */
    int play_x, play_y;                 /* where its window is (-1: not placed yet) */
    int play_w, play_h;                 /* the size its corner was dragged to (0: as play_zoom says) */
    st_devices perf;                    /* the consoles' speeds (loaded when the Performance tab first shows) */
    int perf_dev, perf_sel;             /* the console estimated for (st_device_id); the screen looked at (-1: the one showing) */
    char perf_num[3][16];               /* that console's numbers, as typed */
    int perf_num_for;                   /* which console they were filled in for + 1 */
    /* languages (st_player_ui.c) */
    int sel_lang;                       /* the language being written */
    bool lang_missing;                  /* only texts without a translation are listed */
    int lang_page;
    char lang_find[64], new_lang[ST_NAME_MAX], lang_path[1024];
    int play_lang;                      /* the language Play starts in + 2 (1: the project's own; 0: as the player chose), until it stops */
    unsigned play_keys;                 /* the game's buttons held on the keyboard (KB_BTN_MASK), set by the window */
    int sel_song;                       /* the song being edited */
    /* 3D (st_world_ui.c): the 3D map editor, materials and models */
    int w3_tool, w3_mat, w3_layer;      /* st_w3tool; the material blocks are built with; the height built on in the open */
    int w3_shape, w3_model, w3_role;    /* what Put things puts (shape, or -1 and the model) and its role */
    int w3_sel, w3_panel;               /* the thing chosen (-1 none); the right-hand column's page */
    float w3_yaw, w3_pitch, w3_dist;    /* the editor's camera: turned round, looking down, how far from what it looks at */
    float w3_tx, w3_ty, w3_tz;          /* what it looks at */
    int w3_view_map;                    /* the map the camera was set for + 1 (another map puts it back) */
    bool w3_game_view;                  /* the view through the game's camera, from the start */
    int w3_ground, w3_brush, w3_step;   /* Shape ground: st_ground_mode, the brush's size (blocks), tenths a stroke */
    int w3_level, w3_held;              /* the height Level levels to; frames the brush has been held */
    bool w3_moving;                     /* a thing being dragged with Choose */
    int w3_tris;                        /* triangles the last picture drew */
    int sel_mat3, sel_model;            /* the material and model pages' choice (-1 for the import page) */
    float w3_spin;                      /* the previews' turn */
    char model_path[1024];              /* the import form */
    struct st_w3cache *w3c;             /* meshes made from the project, made again when it changes */
    /* the particle designer (st_fx_ui.c): its preview runs the effect on the engine's particles */
    int sel_pfx;                        /* the effect being designed */
    kb_particles *pfx_ps;               /* the preview's particles (made when first shown) */
    st_pfx_run pfx_run;                 /* the effect running in it */
    int pfx_shown;                      /* which effect it runs (index + 1; 0 none yet) */
    float pfx_x, pfx_y;                 /* where it starts them (a click on the preview moves it) */
    double pfx_clock, pfx_again;        /* preview time run so far; when a finished effect starts again */
    bool pfx_repeat;                    /* start it again when it is over */
    int pfx_bg;                         /* the preview's background slot */
    uint32_t pfx_seed;                  /* Mutate's */
    kb_rng pfx_rng;                     /* where weather starts particles */
    char ejected[1100];                 /* the folder the last Eject to code made */
    /* Make for sharing (st_standalone.h) */
    char runner[1100];                  /* this computer's player (set by the window; "" none) */
    char players_dir[1100];             /* more players (built elsewhere): <projects_dir>/Players */
    char overlay[1100];                 /* Kirabako for the RG CubeXX (platform/rg-cubexx/dist/overlay; "" none) */
    bool share_autostart, share_with_os;    /* the CubeXX folder: start the game at switch-on; include Kirabako */
    struct st_standalone *made;         /* the last one made (NULL: none) */
    char made_msg[700];                 /* what the last Make or copy did */
    /* the cutscene editor (st_scene_ui.c) */
    int sel_scene;                      /* the cutscene */
    double scene_t;                     /* the playhead (tenths of a second) */
    bool scene_playing;
    double scene_clock;                 /* when the playhead last moved on */
    int scene_row, scene_key, scene_cue;   /* chosen: row (0 camera, 1.. objects, then cues), key on it, or cue (-1 none) */
    int scene_drag;                     /* what the mouse holds */
    double scene_span;                  /* the timeline's tenths across (when the drag began) */
    int scene_x0, scene_w;              /* the timeline's left edge and width */
    int scene_mx, scene_my, scene_kx, scene_ky;   /* a drag on the preview: where it began, and the key's place */
    /* the HUD editor (st_hud_ui.c) */
    int sel_hud;                        /* the item chosen */
    bool hud_drag;                      /* dragging it on the preview */
    int hud_dx, hud_dy;                 /* where on it the drag took hold */
    st_hud_now hud_try;                 /* the values the preview shows (Try changes them; not part of the project) */
    bool hud_try_set;                   /* hud_try has been filled in */
    st_songed se;                       /* the music editor */
    bool song_focus;                    /* the music editor has the keyboard (space, Delete, arrows, the piano keys) */
    unsigned piano_keys;                /* the piano keys held (bit n: n semitones above the octave), set by the window */
    char play_watch[4096], play_objects[8192], play_object[4096];   /* the game's last answers */
    int map_vw, map_vh;                 /* the map editor's view, in map pixels (Play here starts in its middle) */
    /* Learn Lua (st_learn_ui.c) */
    int lesson;                         /* the lesson shown */
    char **learn_edits;                 /* each lesson's example as changed (NULL: not opened yet) */
    struct st_play *learn_play;         /* the example running */
    int learn_running;                  /* the lesson whose example is running + 1 (0 none) */
    unsigned learn_ran;                 /* a hash of the code running */
    bool learn_focus;                   /* the keyboard goes to the example */
    char learn_err[400];                /* what went wrong with the example ("" nothing) */
    bool cheat_open;                    /* the cheat sheet window is open */
    bool find_open, find_focus;         /* the Find window (Cmd+K / Ctrl+K); its text gets the keyboard */
    char find_text[64];
    int find_sel;                       /* the result chosen with the arrows */
    bool evref_open;                    /* the event reference window is open */
    int evref_x, evref_y;               /* where it is (-1: not placed yet) */
    int evref_w, evref_h;               /* the size its corner was dragged to (0: its usual one) */
    char evref_find[64];
    bool tut_open;                      /* the tutorial window is open */
    int tut_step;                       /* the step it shows */
    int tut_x, tut_y;                   /* where it is (-1: not placed yet) */
    int tut_w, tut_h;
    unsigned tut_session;               /* ST_TUT_PLAYED, ST_TUT_EXPORTED: what this session has done */
    char cheat_find[64];                /* what it is filtered by */
    int cheat_x, cheat_y;               /* where its window is (-1: not placed yet) */
    int cheat_w, cheat_h;
    int sel_dlg, dlg_line, dlg_sel;     /* the dialogue edited; the line its preview shows; the choice shown chosen */
    char new_dlg[ST_NAME_MAX];          /* the name typed for a new dialogue */
    int menu_preview;                   /* Menus & text: 0 dialogue, 1 pause, 2 game over, 3 the title's menu */
    struct kb_sound *preview;       /* what the Studio is playing (st_app_preview) */
    double preview_t0;              /* when it started */
    int preview_tune;               /* the tune being played + 1 (for the playhead), 0 none */
    int grid_x, grid_y, grid_cw, grid_ch, grid_step0, grid_top;   /* the tune grid last drawn: cells, first step, top note */
    char sound_path[1024];          /* the Sound tab's import form */
    bool import_trim, import_normalise;
    int audio_sel_from, audio_sel_to;   /* the part of an audio file chosen on its picture (frames of the file; -1) */
    bool audio_drag;
    int view_x, view_y;             /* map pixel at the view's top-left */
    bool show_coll, show_screens, map_stroking;
    bool map_still;                 /* the map view does not move its animated tiles and backgrounds */
    int sel_area;                   /* the area picked in the map editor's Areas layer, -1 none */
    int sel_back;                   /* the moving background whose settings are open (Map settings) */
    double view_t0;                 /* when the map view began (its backgrounds drift from there) */
    int mx0, my0, mlx, mly;         /* map stroke start and last cell */
    int new_w, new_h, size_for;     /* the Size boxes, for map size_for - 1 */
    char import_path[1024];
    uint8_t *mapbuf;                /* the visible part of the map, composed each frame */
    size_t mapbuf_cap;

    /* one undo step per drag or per text-editing session */
    unsigned edit_focus;
    /* a stroke on the sprite canvas */
    bool stroking;
    int sx, sy, lx, ly;
    uint8_t *stroke_base, *composite;   /* one sprite frame each, grown as needed (sprites can be large) */
    size_t scratch_cap;
    int *flood_stack;
    size_t flood_cap;

    /* microui knows sliders by the address of their value, so each gets a fixed one; typed number boxes keep
     * their text here while they are being edited */
    struct st_field { char key[64]; float v; char text[ST_NAME_MAX]; bool editing; unsigned drawn; mu_Rect r; } **fields;
    int nfields, cap_fields, next_field;   /* as many as were ever shown; where the next one asked for probably is */
    struct st_field *typing;        /* the box being typed in (NULL: none) */
    unsigned frame_no;

    /* scripts and the code editor */
    int sel_script;                 /* -1: the import page */
    st_code_state code;
    int *code_lines, code_lines_cap;
    int keys[32], nkeys;            /* editor keys this frame (ST_KEY_*) */
    /* runs an exported cartridge folder (set by the window: starts kirabako-run); NULL: only export */
    bool (*run_game)(const char *cart_dir, char *err, int errlen);
    /* the same in the simulator: the whole console, with the game in its card slot, already started (NULL: no simulator) */
    bool (*run_sim)(const char *cart_dir, char *err, int errlen);
    void (*reveal)(const char *path);   /* shows a file in Finder (set by the window; NULL: not available) */
    char *(*clip_get)(void);        /* clipboard, set by the window (the result is freed with free) */
    void (*clip_set)(const char *text);
    char lua_path[1024];

    char new_name[ST_NAME_MAX], open_path[1024], hex[16];
    char status[400];
    double status_until;
    bool status_error;
} st_app;

/* font_dir: the Studio's fonts; projects_dir: where new projects go (created when needed) */
st_app *st_app_create(const char *font_dir, float scale, const char *projects_dir);
void    st_app_destroy(st_app *app);
/* draws one frame of w×h pixels into app->canvas; now is a clock in seconds (for animation and autosave) */
void    st_app_frame(st_app *app, int w, int h, double now);
bool    st_app_animating(const st_app *app);    /* true while something on screen moves by itself */

/* the commands the buttons and shortcuts run (also used directly by tests) */
bool st_app_new_project(st_app *app, const char *name);   /* creates <projects_dir>/<name>.kbproj and opens it */
/* the same from a template (a folder name in templates_dir, NULL for an empty project): a copy with your name and its own ID */
bool st_app_new_from_template(st_app *app, const char *name, const char *template_folder);
/* the templates, in the Start screen's order */
typedef struct { const char *folder, *label, *about; } st_template_info;
#define ST_TEMPLATE_COUNT 5
extern const st_template_info ST_TEMPLATES[ST_TEMPLATE_COUNT];
bool st_app_open(st_app *app, const char *dir);
/* copies an example project (a folder name in examples_dir) into the projects folder and opens the copy */
bool st_app_open_example(st_app *app, const char *name);
bool st_app_save(st_app *app);
void st_app_undo(st_app *app);
void st_app_redo(st_app *app);
void st_app_close(st_app *app);
bool st_app_play(st_app *app);         /* Play in editor from the start (the title screen) */
bool st_app_play_here(st_app *app);    /* on the map being edited, the player in the middle of the view */
bool st_app_play_sim(st_app *app);     /* exports to <project>/.play-sim and starts it in the simulator (run_sim) */
bool st_app_play_window(st_app *app);  /* exports to <project>/.play and runs it in its own window (run_game) */
/* Play in editor: map -1 is the normal start; else the map (0-based) with the player at x, y (x -1: its own place) */
bool st_app_play_start(st_app *app, int map, int x, int y);
void st_app_play_stop(st_app *app);
bool st_app_play_reload(st_app *app);  /* a new game from the project, started where the player was */
bool st_app_game_keys(const st_app *app);   /* the keyboard is a game's (Play, or a Learn Lua example): not the editor's */
void st_learn_stop(st_app *app);            /* stops the Learn Lua example */
/* the game's buttons from the keys held, in this order: Up, Down, Left, Right, Z, X, C, A, S, Return, Right Shift */
#define ST_GAME_KEY_COUNT 11
unsigned st_app_game_buttons(const bool *held);
void st_app_show(st_app *app, st_view view);   /* switches to the view (and its tab) */
void st_app_tutorial(st_app *app, bool open);  /* opens or closes the Tutorial window */
void st_app_tutorial_show_me(st_app *app);     /* the page for the tutorial's step */
void st_app_events(st_app *app, int owner_kind, int owner);   /* shows the events of the game, a map or an object */
/* plays 16-bit mono samples at ST_SOUND_RATE through the engine's mixer (heard when the window has opened an audio
 * device; headless, kb_audio_mix shows it playing); NULL stops */
void st_app_preview(st_app *app, const int16_t *pcm, int frames, int tune);
/* the same, looping frames loop_start..loop_end after playing the start once (loop_end <= loop_start: the whole) */
void st_app_preview_loop(st_app *app, const int16_t *pcm, int frames, int loop_start, int loop_end);
void st_app_tab(st_app *app, st_tab tab);      /* switches tab, back to the view it showed last */
st_tab st_view_tab(st_view view);
/* Cmd/Ctrl + key: 'z' undo (with shift: redo), 'y' redo, 's' save, 'n' close to the start screen, 'v' paste into a text box */
void st_app_drop(st_app *app, const char *path);   /* a file dropped on the window */
void st_app_shortcut(st_app *app, char key, bool shift);
void st_app_message(st_app *app, bool error, const char *fmt, ...);
/* a key for the code editor (ST_KEY_*, | ST_KEY_SHIFT); true if the code editor has the focus and took it */
bool st_app_key(st_app *app, int key);
/* a key for the text box being typed in (ST_KEY_*, | ST_KEY_SHIFT; word: Ctrl, Alt on a Mac; line: Cmd on a Mac); false if there is none */
bool st_app_box_key(st_app *app, int key, bool word, bool line);
bool st_app_code_focused(const st_app *app);
/* the music editor (st_song_ui.c) */
void st_song_play(st_app *app, bool from_cursor);   /* plays the song being edited (from the cursor or the start) */
void st_song_stop(st_app *app);
bool st_song_is_playing(const st_app *app);
void st_songed_reset(st_app *app);                  /* forgets the editor's state and samples (another project) */
void st_songed_drop_samples(st_app *app);           /* an audio file's trim changed: samples are read again */
/* where a tick and note are on the screen (the piano roll as last drawn); false if not visible */
bool st_songed_point(const st_app *app, int tick, int pitch, int *x, int *y);
/* the piano keys held now (bit n = semitone n from the octave's C; see st_main_sdl.c for the keys) */
extern const char st_piano_letters[ST_PIANO_KEYS + 1];
#endif

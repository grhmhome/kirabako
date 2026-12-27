/* Kirabako Studio: the project model and its files.
 *
 * A project is a folder, MyGame.kbproj/:
 *   project.json        name, id, developer, version, palettes (five 0xRRGGBB colours each), sprite list
 *   sprites/<file>.json size, frame count, origin, hit box, named animations
 *   sprites/<file>.png  the frames side by side, as an indexed PNG: entries 0..4 are the five palette slots
 *                       (in the colours of the sprite's palette), entry 5 is transparent
 *   tilesets/<file>.json tile size, palette, solid per tile, flags per tile, auto-tile sets; .png 16 tiles a row
 *   scripts/<file>.lua  Lua scripts (custom tile flags name theirs in project.json)
 *   maps/<file>.json    size, tile set, palette, background slot, each layer as rows of comma-separated cells,
 *                       and the placed objects ([type, x, y])
 *   project.json also lists the object types (name, sprite, behaviour and its settings)
 * Everything is plain text or PNG so it diffs and opens elsewhere. Saving the same project twice gives the same
 * bytes. Loading treats the files as untrusted (sizes, counts and names are checked). */
#ifndef ST_PROJECT_H
#define ST_PROJECT_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "kirabako/kb_game.h"
#include "kirabako/kb_image.h"
#include "st_world.h"

#define ST_NAME_MAX      48
#define ST_MAX_PALETTES  16
#define ST_MAX_SPRITES   128
#define ST_MAX_FRAMES    64
#define ST_MAX_ANIMS     16
/* Sizes have no Studio limit of their own: the ceilings are the console's. A sprite (all its frames) and a tile
 * set are each saved as one picture, at most KB_IMAGE_MAX_DIM pixels on a side; a map is at most
 * KB_TILEMAP_MAX_DIM cells on a side with tiles of 1 to 256 pixels. The project's default sizes (st_project.def_*)
 * are what new sprites, tile sets and maps start with. */
#define ST_SPRITE_MAX    KB_IMAGE_MAX_DIM   /* largest sprite side */
#define ST_SPRITE_DRAWN  256                /* the largest the console draws (kb.sheet's cells): what can be typed, and exported */
#define ST_CLEAR         255      /* a transparent pixel */

typedef struct st_palette { char name[ST_NAME_MAX]; uint32_t c[5]; } st_palette;

typedef struct st_anim {
    char name[ST_NAME_MAX];
    int first, count;    /* frames first .. first+count-1 */
    int fps;             /* 1..60 */
    bool loop;
} st_anim;

typedef struct st_sprite {
    char name[ST_NAME_MAX];
    int w, h, nframes;
    uint8_t *px;         /* nframes * w * h palette slots (0..4) or ST_CLEAR */
    int ox, oy;          /* origin */
    int hx, hy, hw, hh;  /* hit box */
    int pal;             /* the project palette it is drawn and saved in (pixels are slots, so any palette fits) */
    st_anim anims[ST_MAX_ANIMS];
    int nanims;
} st_sprite;

/* tile sets: square tiles (any size from ST_TILE_MIN to ST_TILE_MAX). Each tile is solid or not (collision on/off) and has any number of
 * optional flags: built-in ones (one-way, ladder, water, ...) and the project's own, whose meaning is Lua code.
 * Flags are bits of a tile's mask: bit k = st_builtin_flags[k] for k < ST_BUILTIN_FLAGS, then the custom flags.
 * A run of 16 tiles can be an auto-tile set: tile first+m is the one to use when the neighbours in the same set
 * are m = up 1 | right 2 | down 4 | left 8. A run of 47 is one that also looks at the corners (up-right 16, down-right
 * 32, down-left 64, up-left 128; a corner counts only when both sides next to it do): tile first + st_auto47_index(m).
 * A tile (or a whole auto-tile set) can be animated: on the map it is drawn as each of its frames in turn, while the
 * map keeps the first one's number (so what is solid does not change). */
#define ST_MAX_TILESETS  16
#define ST_TILE_MIN      1        /* square tiles, any size the engine's maps take */
#define ST_TILE_MAX      256
#define ST_MAX_TILES     (KB_TILEMAP_MAX_TILE + 1)
#define ST_MAX_AUTOS     8
#define ST_MAX_TANIMS    16
#define ST_TANIM_FRAMES  8
#define ST_BUILTIN_FLAGS 8
#define ST_MAX_CUSTOM_FLAGS 24
extern const char *const st_builtin_flags[ST_BUILTIN_FLAGS];  /* one-way ladder water hazard slippery bouncy breakable goal */

typedef struct st_tanim {
    int width;                    /* how many tiles in a row are animated together: 1, or an auto-tile set's 16 or 47 */
    int nframes, fps;             /* frames 2..ST_TANIM_FRAMES (1: not moving yet); frames a second 1..30 */
    int frame[ST_TANIM_FRAMES];   /* the first tile of each frame; frame[0] is the one painted on maps */
} st_tanim;

typedef struct st_tileset {
    char name[ST_NAME_MAX];
    int size, ntiles, pal;
    uint8_t *px;                  /* ntiles * size * size slots or ST_CLEAR */
    uint8_t solid[ST_MAX_TILES];  /* collision: 1 = solid */
    uint32_t flags[ST_MAX_TILES];
    int autos[ST_MAX_AUTOS];      /* first tile of each auto-tile set */
    int auto_n[ST_MAX_AUTOS];     /* how many tiles it has: 16 or 47 */
    int nautos;
    st_tanim anim[ST_MAX_TANIMS];
    int nanims;
} st_tileset;

/* the project's own tile flags: a name and the script that says what the flag does */
typedef struct st_flagdef { char name[ST_NAME_MAX]; char script[ST_NAME_MAX]; } st_flagdef;

/* Lua scripts (scripts/<file>.lua) */
#define ST_MAX_SCRIPTS 64
#define ST_SCRIPT_MAX  (256 * 1024)
typedef struct st_script { char name[ST_NAME_MAX]; char *code; } st_script;

/* maps: w × h cells on three layers; a cell is 0 (empty) or tile number + 1 */
#define ST_MAX_MAPS   64
#define ST_MAP_MAX    KB_TILEMAP_MAX_DIM
#define ST_LAYERS     3
extern const char *const st_layer_names[ST_LAYERS];      /* "back", "main", "front" */
/* objects: types (a sprite, a ready-made behaviour, its settings) and instances placed on maps */
#define ST_MAX_OBJTYPES 64
#define ST_MAX_INSTANCES 512
typedef enum { ST_BEH_NONE, ST_BEH_PLATFORMER, ST_BEH_TOPDOWN, ST_BEH_PATROL, ST_BEH_CHASER, ST_BEH_COLLECTIBLE,
               ST_BEH_HAZARD,
               ST_BEH_LIFT,         /* a moving platform: carries whoever stands on it (way: st_way; range: how far) */
               ST_BEH_SHOT,         /* flies until it hits something (way: whom it hurts; range: how far, 0 no end) */
               ST_BEH_CHECKPOINT,   /* the player starts again from here */
               ST_BEH_COUNT } st_behaviour;
typedef enum { ST_WAY_ACROSS, ST_WAY_UPDOWN, ST_WAY_CIRCLE, ST_WAY_COUNT } st_way;
typedef enum { ST_HITS_ENEMIES, ST_HITS_PLAYER, ST_HITS_BOTH, ST_HITS_COUNT } st_hits;
extern const char *const st_way_names[ST_WAY_COUNT];         /* "across", "up and down", "round in a circle" */
extern const char *const st_hits_names[ST_HITS_COUNT];       /* "enemies", "the player", "both" */
extern const char *const st_behaviour_ids[ST_BEH_COUNT];     /* "none", "platformer", "topdown", ... (in files) */
extern const char *const st_behaviour_names[ST_BEH_COUNT];   /* shown in the editor */
typedef struct st_objtype {
    char name[ST_NAME_MAX];
    int sprite;                  /* index into the sprites, -1 none */
    int behaviour;
    int speed, jump, gravity;    /* pixels a second; jump height in pixels; gravity in pixels a second² / 10 */
    int value, range;            /* collectible score; chaser sight, a platform's travel, a shot's flight in pixels */
    int way;                     /* a platform's st_way; a shot's st_hits */
    int health;                  /* enemies: how many hits (stomps, shots) they take, 1.. */
    char anim_idle[ST_NAME_MAX], anim_move[ST_NAME_MAX];   /* sprite animations by name ("" = first frame) */
    char script[ST_NAME_MAX];    /* optional Lua script ("" = none): on_start, on_update, on_touch */
} st_objtype;
typedef struct st_instance { int type, x, y; } st_instance;   /* x, y: where the sprite's origin goes, in map pixels */

/* moving backgrounds: pictures (sprites) behind the map (or in front of it), each moving with the camera by its own
 * share: 0% stays on the screen like the sky, 100% moves with the map, between them it seems far away. A picture
 * can repeat sideways and up and down, and drift by itself (clouds). A sprite with an animation plays its first one. */
#define ST_MAX_BACKS 6
typedef struct st_back {
    int sprite;                   /* -1 none */
    int x, y;                     /* where it is when the camera is at the map's top left corner, in screen pixels */
    int move_x, move_y;           /* percent of the camera's movement (0..200) */
    int drift_x, drift_y;         /* pixels a second, by itself (-240..240) */
    bool rep_x, rep_y;            /* repeats sideways, up and down */
    bool front;                   /* over the map and the objects (fog, leaves, a window frame) */
} st_back;
/* ready-made ones: draws the sprites and adds the pictures to a map (Art of the Studio's own) */
typedef enum { ST_BACKP_STARS, ST_BACKP_CLOUDS, ST_BACKP_HILLS, ST_BACKP_CITY, ST_BACKP_FOREST, ST_BACKP_SEA, ST_BACKP_CAVE, ST_BACKP_COUNT } st_back_preset_id;
extern const char *const st_back_preset_names[ST_BACKP_COUNT];

/* a named part of a 2D map, in cells: map events can start when the player gets to it (ST_TRIG_REACH, param: its index) */
#define ST_MAX_AREAS 32
typedef struct st_area { char name[ST_NAME_MAX]; int x, y, w, h; } st_area;

typedef struct st_map {
    char name[ST_NAME_MAX];
    int w, h, tileset, pal, bg;   /* bg: the palette slot behind everything */
    uint16_t *cells[ST_LAYERS];
    st_instance *inst;            /* ninst placed objects (NULL when none) */
    int ninst;
    char music[ST_NAME_MAX];      /* a tune or audio file that loops while the map is played ("" = carry on) */
    bool show_name;               /* its name is shown for a moment when it starts */
    int trans, trans_colour, trans_time;   /* how the screen changes as the game comes to this map (st_trans): the
                                              colour slot it covers with and tenths of a second each way */
    char weather[ST_NAME_MAX];    /* particles running while the map is played (rain, snow, ...; "" none) */
    char script[ST_NAME_MAX];     /* optional Lua script ("" none): on_start, on_update, on_draw (2D), on_hud */
    st_back back[ST_MAX_BACKS];   /* moving backgrounds, the furthest first */
    int nback;
    st_world *w3;                 /* a 3D map: its blocks, things, sky, camera (NULL: a 2D map, the tile layers) */
    int narea;
    st_area area[ST_MAX_AREAS];
} st_map;
/* screen transitions, as the game comes to a map */
typedef enum { ST_TRANS_NONE, ST_TRANS_FADE, ST_TRANS_DITHER, ST_TRANS_WIPE, ST_TRANS_IRIS, ST_TRANS_COUNT } st_trans;
extern const char *const st_trans_ids[ST_TRANS_COUNT];     /* "none", "fade", "dither", "wipe", "iris" */
extern const char *const st_trans_names[ST_TRANS_COUNT];   /* "None (at once)", "Fade", ... */

/* the title screen (before the first map) and the end screen (after the last one) */
#define ST_TEXT_MAX 64
typedef struct st_card {
    bool on;
    char title[ST_TEXT_MAX];     /* big text; {score} and {variable} are filled in */
    char line[ST_TEXT_MAX];      /* smaller text under it */
    char prompt[ST_TEXT_MAX];    /* blinking at the bottom, e.g. "Press A to start" */
    int sprite;                  /* a picture: a sprite (-1 none), its animation ("" first frame), how many times bigger */
    char anim[ST_NAME_MAX];
    int scale;                   /* 1..8 */
    int size;                    /* the title's text size, 1..4 */
    int pal, bg, ink;            /* palette, background slot, text slot */
    bool score;                  /* show the score (end screen) */
    char music[ST_NAME_MAX];     /* a tune or audio file that loops on this screen ("" none) */
    int trans, trans_colour, trans_time;   /* how the screen changes as this screen comes (as on st_map) */
    bool scores;                 /* the end screen: the best scores after it, kept on the console */
} st_card;

/* variables: whole numbers the events (and scripts, with game.var) read and change */
#define ST_MAX_VARS 32
typedef struct st_var { char name[ST_NAME_MAX]; int value; bool show; } st_var;   /* value at the start; show: on screen */

/* visual events: "when <trigger> [only if <variable> <op> <number>] do <actions>", for the game, a map or an object
 * type. Actions refer to variables, objects and maps by name (ref). */
#define ST_MAX_EVENTS  256
#define ST_MAX_ACTIONS 16
typedef enum { ST_OWN_GAME, ST_OWN_MAP, ST_OWN_OBJECT, ST_OWN_THING } st_owner;
/* a 3D map's thing as an event's owner: the map's index and the thing's in one number */
#define ST_THING_OWNER(map, thing) ((map) * ST_MAX_THINGS + (thing))
#define ST_THING_MAP(owner)        ((owner) / ST_MAX_THINGS)
#define ST_THING_INDEX(owner)      ((owner) % ST_MAX_THINGS)
typedef enum { ST_TRIG_START, ST_TRIG_FRAME, ST_TRIG_TIMER, ST_TRIG_BUTTON, ST_TRIG_TOUCH, ST_TRIG_TALK,
               ST_TRIG_REACH,          /* map events: the player gets to an area (2D) or a trigger thing (3D); param: its index, -1 none */
               ST_TRIG_BECOMES,        /* the moment the event's condition becomes true (needs one) */
               ST_TRIG_REMOVED,        /* objects: it is gone (defeated, collected, removed) */
               ST_TRIG_NONE_LEFT,      /* maps, the game: the last object of a type is gone (param: the type's index, -1 none) */
               ST_TRIG_COUNT } st_trigger;
typedef enum { ST_ACT_SCORE, ST_ACT_SET_VAR, ST_ACT_ADD_VAR, ST_ACT_MESSAGE, ST_ACT_SOUND, ST_ACT_MOVE, ST_ACT_SPEED,
               ST_ACT_TELEPORT, ST_ACT_SPAWN, ST_ACT_REMOVE, ST_ACT_HURT, ST_ACT_NEXT_MAP, ST_ACT_GO_MAP, ST_ACT_WIN,
               ST_ACT_SET_TILE, ST_ACT_WAIT, ST_ACT_SHAKE, ST_ACT_LUA, ST_ACT_MUSIC, ST_ACT_DIALOGUE, ST_ACT_SAVE,
               /* effects (Milestone 11): ref the particles, a b c as below */
               ST_ACT_PARTICLES,       /* a, b: offset (object: from it, following it; game/map: c 0 the player, 1 map pixels) */
               ST_ACT_STOP_PARTICLES,  /* ref: which ("" all) */
               ST_ACT_FLASH,           /* a: colour slot, b: tenths of a second */
               ST_ACT_FADE,            /* a: 0 fade out to colour b, 1 fade back in; c: tenths of a second */
               ST_ACT_CYCLE,           /* a..b: the colour slots turned round, c: frames a step (0 stops every cycle) */
               ST_ACT_CUTSCENE,        /* ref: the cutscene; the event waits until it is over */
               ST_ACT_ELSE,            /* "Otherwise": the actions after it run when the event's condition is not true */
               ST_ACT_SHOOT,           /* ref: a shot (object); a: st_aim; b: at most so many from it at once (0: any number) */
               ST_ACT_CHECKPOINT,      /* the player starts again from where they are now */
               ST_ACT_COUNT } st_action_kind;
typedef enum { ST_AIM_FACING, ST_AIM_PLAYER, ST_AIM_UP, ST_AIM_DOWN, ST_AIM_LEFT, ST_AIM_RIGHT, ST_AIM_COUNT } st_aim;
extern const char *const st_aim_ids[ST_AIM_COUNT];          /* "facing", "player", "up", ... (game.shoot) */
extern const char *const st_aim_names[ST_AIM_COUNT];        /* "the way it faces", "at the player", ... */
typedef enum { ST_OP_EQ, ST_OP_NE, ST_OP_LT, ST_OP_GT, ST_OP_LE, ST_OP_GE, ST_OP_COUNT } st_op;
#define ST_BUTTON_COUNT 8
#define ST_SOUND_COUNT  8
extern const char *const st_trigger_ids[ST_TRIG_COUNT];     /* "start", "frame", "timer", "button", "touch", "talk", "reach" (in files) */
extern const char *const st_action_ids[ST_ACT_COUNT];       /* "score", "set_var", ... (in files) */
extern const char *const st_action_names[ST_ACT_COUNT];     /* shown in the editor */
extern const char *const st_op_ids[ST_OP_COUNT];            /* "=", "≠" is "~=", "<", ">", "<=", ">=" */
extern const char *const st_button_ids[ST_BUTTON_COUNT];    /* "A", "B", "UP", ... (the engine's names) */
extern const char *const st_op_names[ST_OP_COUNT];          /* "is", "is not", "is less than", ... (shown) */
extern const char *const st_button_names[ST_BUTTON_COUNT];  /* "A", "B", "Up", ... (shown) */
extern const char *const st_sound_ids[ST_SOUND_COUNT];      /* built-in sounds: "jump", "coin", ... */
typedef struct st_action {
    int kind;
    int a, b, c;                 /* numbers: amounts, offsets, tenths of a second, cells, a tile number */
    char ref[ST_NAME_MAX];       /* a variable, object or map name */
    char text[ST_TEXT_MAX];      /* a message, or one line of Lua */
} st_action;
typedef struct st_event {
    int owner_kind, owner;       /* st_owner; the map's or object type's index, or ST_THING_OWNER */
    int trigger, param;          /* timer: tenths of a second; button: index into st_button_ids */
    char cond_var[ST_NAME_MAX];  /* "" always; "score" or a variable's name */
    int cond_op, cond_val;
    int nact;
    st_action act[ST_MAX_ACTIONS];
} st_event;

/* sound: effects designed in the Studio (made from their settings), imported audio files (sounds/<file>.wav in the
 * project, 22,050 Hz mono), and tunes (a step sequencer: four channels of sixteenth notes). The three kinds share
 * one set of names, which events, maps and screens use. */
#define ST_MAX_SFX        64
#define ST_MAX_AUDIO      32
#define ST_MAX_TUNES      32
#define ST_TUNE_CHANNELS  4
#define ST_TUNE_MAX_STEPS 256
#define ST_SOUND_RATE     22050
#define ST_NOTE_REST      0          /* a tune cell: nothing */
#define ST_NOTE_HOLD      1          /* the note before goes on */
#define ST_NOTE_LOW       24         /* C1 .. */
#define ST_NOTE_HIGH      96         /* .. C7 (MIDI note numbers) */
/* what a tune's note does while it plays (set on the note's first step, it lasts the whole note) */
typedef enum { ST_FX_NONE, ST_FX_TRILL, ST_FX_VIBRATO, ST_FX_SLIDE_UP, ST_FX_SLIDE_DOWN, ST_FX_BEND, ST_FX_MAJOR, ST_FX_MINOR,
               ST_FX_SHORT, ST_FX_ECHO, ST_FX_COUNT } st_fx;
extern const char *const st_fx_ids[ST_FX_COUNT];     /* "", "trill", "vibrato", "slide-up", ... (project.json) */
extern const char *const st_fx_names[ST_FX_COUNT];   /* "None", "Trill", "Vibrato", ... */
extern const char *const st_fx_marks[ST_FX_COUNT];   /* "", "tr", "~", "/", ... (drawn on the note) */
typedef enum { ST_WAVE_SQUARE, ST_WAVE_TRIANGLE, ST_WAVE_SAW, ST_WAVE_SINE, ST_WAVE_NOISE, ST_WAVE_COUNT } st_wave;
extern const char *const st_wave_ids[ST_WAVE_COUNT];        /* "square", "triangle", "saw", "sine", "noise" */
typedef enum { ST_PRESET_JUMP, ST_PRESET_COIN, ST_PRESET_HIT, ST_PRESET_POWERUP, ST_PRESET_EXPLOSION, ST_PRESET_LASER,
               ST_PRESET_BLIP, ST_PRESET_RANDOM, ST_PRESET_COUNT } st_preset;
extern const char *const st_preset_names[ST_PRESET_COUNT];  /* "Jump", "Coin", ... */
typedef struct st_sfx {
    char name[ST_NAME_MAX];
    int wave;                    /* st_wave */
    int freq, freq_end;          /* pitch at the start and at the end, in Hz (a slide when they differ) */
    int attack, hold, decay;     /* milliseconds: fade in, full volume, fade out */
    int duty;                    /* square wave: the pulse width in percent (5..95) */
    int vib_depth, vib_speed;    /* vibrato: tenths of a semitone; tenths of a hertz */
    int arp, arp_time;           /* a jump of `arp` semitones after arp_time milliseconds (0: none) */
    int volume;                  /* percent */
} st_sfx;
typedef struct st_audio {
    char name[ST_NAME_MAX];
    char file[64];               /* the project's sounds/<file>.wav (lower case, digits, - and _) */
    int frames;                  /* length at ST_SOUND_RATE (of the whole file) */
    int trim_start, trim_end;    /* the part used (frames of the file; trim_end 0: to the end); the file is kept whole */
    int loop_start, loop_end;    /* played looping (music, a held sample): repeats this part after the rest once
                                    (frames from the start of the part used; equal: the whole sound loops) */
    int root;                    /* the note it sounds (MIDI; 60 middle C) — a sample instrument plays it at its own speed */
    bool compact;                /* games get it as a small Ogg file (the project keeps the WAV) */
} st_audio;
/* the frames of the audio actually used (its trim) */
int  st_audio_length(const st_audio *a);
/* the note a sound is, from its pitch (MIDI, rounded; -1 when it has no clear pitch); *hz the frequency found */
int  st_audio_find_note(const int16_t *pcm, int frames, int rate, double *hz);
/* reads the project's audio file (16-bit mono WAV), only its trimmed part; malloc'd, NULL on failure */
int16_t *st_audio_read(const char *project_dir, const st_audio *a, int *frames);
/* 16-bit mono sound as an Ogg Vorbis file (quality 0..100; 40: good, about a sixth of the WAV); malloc'd, NULL on failure */
uint8_t *st_ogg_encode(const int16_t *pcm, int frames, int rate, int quality, size_t *len);
/* a game gets this audio as Ogg: it is marked so, and no song plays notes with it (those need the plain WAV) */
typedef struct st_tune {
    char name[ST_NAME_MAX];
    int bpm, steps;              /* beats a minute (a beat is four steps); length in steps */
    int wave[ST_TUNE_CHANNELS], volume[ST_TUNE_CHANNELS], decay[ST_TUNE_CHANNELS];   /* decay: ms a note fades over, 0 held */
    uint8_t note[ST_TUNE_CHANNELS][ST_TUNE_MAX_STEPS];   /* ST_NOTE_REST, ST_NOTE_HOLD or a MIDI note */
    uint8_t fx[ST_TUNE_CHANNELS][ST_TUNE_MAX_STEPS];     /* st_fx of the note starting on that step */
} st_tune;

/* cutscenes (Game tab → Cutscenes, st_scene.c): a timeline on one map. The camera and objects move between keys
 * (a time and a place; "smooth" eases into it), and cues happen at their time: dialogue (the timeline waits for it),
 * a message, a sound, music, waiting for A, a variable set, a shake, a flash, particles, a line of Lua. While one
 * plays the game stands still. Times are tenths of a second; places are the map's pixels (the camera's is the middle
 * of the screen). st_scene_at gives where everything is at a time, as studio/runtime/main.lua does. */
#define ST_MAX_SCENES 32
#define ST_SCENE_KEYS 48
#define ST_SCENE_ACTORS 6
#define ST_SCENE_CUES 64
typedef struct st_skey { int t, x, y; bool smooth; } st_skey;
typedef struct st_sactor { int obj; int nkeys; st_skey key[ST_SCENE_KEYS]; } st_sactor;   /* obj: an object type */
typedef enum { ST_CUE_DIALOGUE, ST_CUE_MESSAGE, ST_CUE_SOUND, ST_CUE_MUSIC, ST_CUE_WAIT, ST_CUE_SET_VAR, ST_CUE_SHAKE,
               ST_CUE_FLASH, ST_CUE_PARTICLES, ST_CUE_LUA, ST_CUE_COUNT } st_cue_kind;
extern const char *const st_cue_ids[ST_CUE_COUNT];     /* "dialogue", "message", ... */
extern const char *const st_cue_names[ST_CUE_COUNT];   /* "Show dialogue", "Show a message", ... */
typedef struct st_cue {
    int t, kind;
    char ref[ST_NAME_MAX];       /* the dialogue, sound, music, variable or particles */
    char text[ST_TEXT_MAX];      /* a message's words, a line of Lua */
    int a, b;                    /* message: tenths shown; set: the value; shake: tenths; flash: colour, tenths;
                                    particles: x, y (map pixels) */
} st_cue;
typedef struct st_scene {
    char name[ST_NAME_MAX];
    int map;                     /* where it happens */
    int length;                  /* tenths of a second (at least as long as its last key or cue) */
    bool bars;                   /* dark bars at the top and bottom, like a film */
    bool skip;                   /* START skips to the end */
    bool hide_hud;
    int ncam;                    /* no camera keys: the camera stays on the player */
    st_skey cam[ST_SCENE_KEYS];
    int nact;
    st_sactor act[ST_SCENE_ACTORS];
    int ncue;
    st_cue cue[ST_SCENE_CUES];   /* in time order */
} st_scene;

/* the HUD (Game tab → HUD, st_hud.c): what is drawn over the game — words, numbers (the score, lives, a variable, a
 * timer), bars, rows of icons (hearts), pictures and a mini-map — each placed on the 240×240 screen and shown always
 * or only when a variable says so. Until the project makes its own (custom), the game shows the automatic one: the
 * score once there is one, lives, and the variables marked "show". st_hud_draw draws it as the game does
 * (studio/runtime/main.lua, "the HUD"): change both together. */
#define ST_MAX_HUD 32
typedef enum { ST_HUD_TEXT, ST_HUD_NUMBER, ST_HUD_BAR, ST_HUD_ICONS, ST_HUD_PICTURE, ST_HUD_MINIMAP, ST_HUD_KIND_COUNT } st_hud_kind;
extern const char *const st_hud_kind_ids[ST_HUD_KIND_COUNT];     /* "text", "number", "bar", "icons", "picture", "minimap" */
extern const char *const st_hud_kind_names[ST_HUD_KIND_COUNT];   /* "Words", "Number", "Bar", "Icons", "Picture", "Mini-map" */
typedef enum { ST_HV_SCORE, ST_HV_LIVES, ST_HV_VAR, ST_HV_MAP_TIME, ST_HV_GAME_TIME, ST_HV_LEFT, ST_HV_COUNT } st_hud_value;
extern const char *const st_hud_value_ids[ST_HV_COUNT];          /* "score", "lives", "var", "map_time", "game_time", "left" */
extern const char *const st_hud_value_names[ST_HV_COUNT];        /* "The score", "Lives left", ... */
typedef struct st_hud {
    char name[ST_NAME_MAX];      /* for the list (and game.hud_show in scripts) */
    int kind;                    /* st_hud_kind */
    int x, y;                    /* its top left on the screen */
    int w, h;                    /* a bar's or a mini-map's size */
    char text[ST_TEXT_MAX];      /* words: what it says; a number: the words before it ("SCORE ") */
    int value;                   /* a number, bar or icons: what it shows (st_hud_value) */
    char var[ST_NAME_MAX];       /* ST_HV_VAR: which variable */
    int max;                     /* a bar: full at this; icons: how many places */
    int digits;                  /* a number: at least this many digits, with 0s in front (0: as it is) */
    bool clock;                  /* a number: as minutes:seconds (for a timer) */
    int sprite, sprite2;         /* icons: one for each (sprite2 for the places not filled, -1 none); a picture */
    int spacing;                 /* icons: pixels between them */
    int ink, back, edge;         /* palette slots (-1 none): words/fill/walls; a bar's empty part or a mini-map's
                                    floor; a shadow behind words, a bar's edge, the mini-map's player dot */
    bool game_font;              /* words and numbers in the game's font (Menus & text), else the console's */
    int scale;                   /* the console's font: 1..4 times as big */
    char cond_var[ST_NAME_MAX];  /* shown only if this ("score", "lives" or a variable; "" always) */
    int cond_op, cond_val;       /* st_op */
} st_hud;
typedef struct st_huds {
    bool custom;                 /* the project's own HUD (else the automatic one) */
    int n;
    st_hud item[ST_MAX_HUD];     /* drawn in this order (later ones on top) */
} st_huds;

/* particle effects (Art tab → Particles, st_fx.c): sparkles, explosions, smoke, fire, rain, snow... played by the
 * engine's particles (kb_game.h). Settings are in friendly units (pixels a second, tenths of a second); st_pfx_cfg
 * turns them into the engine's (per tick), the same numbers the game gets, so the designer's preview is the game. */
#define ST_MAX_PFX 32
typedef enum { ST_PFX_BURST, ST_PFX_STREAM, ST_PFX_WEATHER, ST_PFX_KIND_COUNT } st_pfx_kind;
extern const char *const st_pfx_kind_ids[ST_PFX_KIND_COUNT];     /* "burst", "stream", "weather" */
extern const char *const st_pfx_kind_names[ST_PFX_KIND_COUNT];   /* "A burst", "A stream", "Weather" */
typedef enum { ST_PFXP_SPARKLE, ST_PFXP_EXPLOSION, ST_PFXP_DUST, ST_PFXP_SMOKE, ST_PFXP_FIRE, ST_PFXP_RAIN, ST_PFXP_SNOW,
               ST_PFXP_CONFETTI, ST_PFXP_BUBBLES, ST_PFXP_MAGIC, ST_PFXP_COUNT } st_pfx_preset_id;
extern const char *const st_pfx_preset_names[ST_PFXP_COUNT];     /* "Sparkle", "Explosion", ... */
typedef struct st_pfx {
    char name[ST_NAME_MAX];
    int kind;                    /* st_pfx_kind: all at once, a steady stream at a place, or across the whole screen */
    int count;                   /* a burst: particles at once (1..500) */
    int rate;                    /* a stream or weather: particles a second (1..600) */
    int duration;                /* a stream: tenths of a second it runs (0: until stopped or the map changes) */
    int angle, spread;           /* degrees: which way (0 right, 90 down, 180 left, 270 up) and how far either side (0..180) */
    int speed_min, speed_max;    /* pixels a second (0..600) */
    int gravity;                 /* pixels a second gained each second, downwards (-600..600; less than 0 rises) */
    int drag;                    /* percent of its speed lost each second (0..100) */
    int life_min, life_max;      /* tenths of a second (1..200) */
    int size;                    /* 1 a pixel, up to 8×8 */
    int jitter;                  /* each starts up to this many pixels from the place (0..120) */
    int ncolors;                 /* 1..4 */
    uint8_t colors[4];           /* palette slots, one after another over each particle's life */
    int sprite;                  /* drawn as this sprite's frames over each one's life instead of squares (-1 none) */
} st_pfx;
void st_pfx_preset(st_pfx *f, int preset);    /* the preset's settings (the name kept) */
void st_pfx_mutate(st_pfx *f, uint32_t *seed);/* a little different, still in range */
void st_pfx_clamp(st_pfx *f);                 /* every setting into its range */
bool st_pfx_equal(const st_pfx *a, const st_pfx *b);
kb_particle_cfg st_pfx_cfg(const st_pfx *f);  /* the engine's settings (per tick, radians) */
/* a running effect, as the game runs it (studio/runtime/main.lua does the same): call once a tick; returns how many
 * particles to start this tick and sets *done when it is over. A burst starts all at once. */
typedef struct st_pfx_run { double acc; int ticks; bool done; } st_pfx_run;
int  st_pfx_due(const st_pfx *f, st_pfx_run *r);
/* where weather starts a particle: along the screen edge it moves away from (the top for falling rain); r in [0, 1) */
void st_pfx_edge(const st_pfx *f, double r, float *x, float *y);

/* songs (Sound tab → Songs): the piano-roll music editor's. Up to 8 tracks, each with an instrument (a waveform or
 * a sample) and notes in ticks (ST_SONG_PPQ a beat). Saved as songs/<name>.json, in the format the engine plays
 * (kb_song.h, docs/LUA_API.md), so a cartridge gets them as they are and they cost kilobytes. */
#define ST_MAX_SONGS      32
#define ST_SONG_TRACKS    8
#define ST_SONG_MARKERS   16
#define ST_SONG_TEMPOS    32
#define ST_SONG_PPQ       48
#define ST_SONG_MAX_NOTES 8192
#define ST_SONG_MAX_BARS  999
typedef enum { ST_SRC_SQUARE, ST_SRC_TRIANGLE, ST_SRC_SAW, ST_SRC_SINE, ST_SRC_NOISE, ST_SRC_SAMPLE, ST_SRC_COUNT } st_source;
extern const char *const st_source_names[ST_SRC_COUNT];    /* "Square", "Triangle", "Sawtooth", "Sine", "Noise", "Sample" */
typedef struct st_instrument {
    int source;                  /* st_source */
    int pulse;                   /* square: the high part of each wave, percent (5..95; 50 a plain square) */
    int attack, decay, sustain, release;   /* ms, ms, percent, ms */
    int slide, slide_ms;         /* the note starts `slide` semitones away and reaches its pitch in slide_ms */
    int vib_depth, vib_speed, vib_delay;   /* vibrato: tenths of a semitone; tenths of a hertz; ms before it starts */
    char sample[ST_NAME_MAX];    /* ST_SRC_SAMPLE: a project audio (Sound tab → Audio) */
    int root;                    /* the MIDI note the sample is (it plays at its own speed for that note) */
    int loop_start, loop_end;    /* sample frames repeated while a note is held (equal: no loop) */
} st_instrument;
typedef struct st_snote { int start, len, pitch, vel; } st_snote;   /* ticks; MIDI 0..127; 1..127 */
typedef struct st_strack {
    char name[ST_NAME_MAX];
    st_instrument inst;
    int volume, pan;             /* percent; -100 (left) .. 100 (right) */
    bool mute, solo;
    int nnotes, cap;
    st_snote *notes;             /* sorted by start, then pitch */
} st_strack;
typedef struct st_tempo { int tick, bpm; } st_tempo;
typedef struct st_marker { char name[ST_NAME_MAX]; int tick; } st_marker;
typedef struct st_song {
    char name[ST_NAME_MAX];
    int bpm, beats_per_bar, bars;   /* its length: bars × beats_per_bar beats */
    bool loop;
    int loop_start, loop_end;       /* ticks; loop_end 0: the end */
    int ntracks;
    st_strack track[ST_SONG_TRACKS];
    int nmarkers;
    st_marker marker[ST_SONG_MARKERS];
    int ntempos;
    st_tempo tempo[ST_SONG_TEMPOS];  /* tempo changes inside the song, sorted by tick */
} st_song;

/* dialogue: conversations shown in a box, a line at a time (who speaks, their portrait, the words typed out letter
 * by letter). The last line can offer up to four choices; a choice can set a variable and go on to another
 * dialogue. Events show one with "Show dialogue" (and wait for it), scripts with game.dialogue(name). */
#define ST_MAX_DIALOGUES 64
#define ST_DLG_LINES     16
#define ST_DLG_CHOICES   4
#define ST_DLG_TEXT      200
typedef struct st_dlg_line {
    char who[ST_NAME_MAX];       /* the speaker's name ("" none) */
    int portrait;                /* a sprite (its first frame) beside the words, -1 none */
    char text[ST_DLG_TEXT];      /* {score} and {variable} are filled in; long text goes on over more boxes */
} st_dlg_line;
typedef struct st_dlg_choice {
    char text[ST_TEXT_MAX];
    char next[ST_NAME_MAX];      /* the dialogue that follows ("" the talk ends) */
    char var[ST_NAME_MAX];       /* a variable set when it is chosen ("" none) */
    int value;
} st_dlg_choice;
typedef struct st_dialogue {
    char name[ST_NAME_MAX];
    int nlines, nchoices;
    st_dlg_line line[ST_DLG_LINES];
    st_dlg_choice choice[ST_DLG_CHOICES];
} st_dialogue;

/* how dialogue boxes and menus look */
typedef enum { ST_FONT_MONO, ST_FONT_SANS, ST_FONT_BOLD, ST_FONT_TALL, ST_FONT_TINY, ST_FONT_COUNT } st_font_id;
extern const char *const st_font_ids[ST_FONT_COUNT];      /* "mono", "sans", "bold", "tall", "tiny" (in files) */
extern const char *const st_font_names[ST_FONT_COUNT];    /* "Kirabako Mono", ... */
/* a box: drawn in one of four ways, not at all (the words alone), or from a sprite of your own cut in nine: its
 * corners (a third of its width and height each) stay as drawn, its edges and middle repeat to fill the box */
typedef enum { ST_BOX_PLAIN, ST_BOX_ROUND, ST_BOX_DOUBLE, ST_BOX_SHADOW, ST_BOX_NONE, ST_BOX_PICTURE, ST_BOX_COUNT } st_box_style;
extern const char *const st_box_ids[ST_BOX_COUNT];        /* "plain", "round", "double", "shadow", "none", "picture" */
extern const char *const st_box_names[ST_BOX_COUNT];
typedef struct st_look {
    int font, box;               /* st_font_id, st_box_style */
    int box_sprite;              /* ST_BOX_PICTURE: the sprite (its first frame) the box is made from, -1 none */
    int bg, border, ink, accent; /* palette slots: inside the box, its edge, the words, the chosen menu item */
    int speed;                   /* letters a second as the words are typed out (0: all at once) */
    bool top;                    /* dialogue at the top of the screen (else the bottom) */
    char blip[ST_NAME_MAX];      /* a sound as letters appear and the menu moves ("" none) */
} st_look;
/* the ready-made menus. The title menu's items are the project's own: each has its words and what it does. */
#define ST_MAX_MENU_ITEMS 8
#define ST_MAX_SAVES      4
typedef enum { ST_ITEM_NEW, ST_ITEM_CONTINUE, ST_ITEM_LOAD, ST_ITEM_DIALOGUE, ST_ITEM_LUA, ST_ITEM_QUIT, ST_ITEM_SETTINGS, ST_ITEM_COUNT } st_item_kind;
extern const char *const st_item_ids[ST_ITEM_COUNT];     /* "new", "continue", "load", "dialogue", "lua", "quit", "settings" (in files) */
extern const char *const st_item_names[ST_ITEM_COUNT];   /* "Start a new game", ... */
typedef struct st_title_item {
    char text[ST_TEXT_MAX];      /* what the menu shows */
    int kind;                    /* st_item_kind */
    char ref[ST_NAME_MAX];       /* Show a dialogue: which */
    char lua[ST_TEXT_MAX];       /* Run Lua: one line (an option: game.set_var("hard", 1)) */
} st_title_item;
typedef struct st_menus {
    bool pause;                  /* START pauses the game: Continue, Restart this map, (Save the game), Quit */
    int lives;                   /* 0: any number of tries; else after this many the game is over (Try again / Quit) */
    bool title_menu;             /* the title screen shows the menu below instead of its prompt */
    int nitems;
    st_title_item item[ST_MAX_MENU_ITEMS];
    int saves;                   /* save slots, 0 (no saving) to ST_MAX_SAVES */
    bool autosave;               /* the game is saved each time a map starts (with save slots) */
} st_menus;
void st_menus_defaults(st_menus *m);                 /* pause on, no lives, no title menu, one item: Start */
int  st_menus_add_item(st_menus *m, int kind);       /* words for the kind; -1 when full */
void st_menus_delete_item(st_menus *m, int i);
void st_menus_move_item(st_menus *m, int i, int dir);

/* the game's own Settings menu, for the player (Game tab → Player settings): from the pause menu, from the title's
 * menu (an item) or with SELECT on a title screen without one. What the player chooses is kept with the saved games. */
#define ST_PAD_COUNT 7
extern const char *const st_pad_ids[ST_PAD_COUNT];       /* "A", "B", "C", "L", "R", "START", "SELECT" */
typedef struct st_options {
    bool on;                     /* the game has a Settings menu */
    bool controls;               /* which button does what can be changed */
    bool contrast;               /* a high-contrast palette */
    bool speed;                  /* the game can be slowed to 75 or 50 percent */
    bool calm;                   /* flashes and shaking can be turned off */
    bool text;                   /* words at once instead of typed; messages that stay longer */
    int contrast_pal;            /* the palette used for high contrast, -1: made from each map's own colours */
    char does[ST_PAD_COUNT][ST_NAME_MAX];   /* what each button does in this game, for the Controls menu ("" not said) */
} st_options;
void st_options_defaults(st_options *o);             /* everything offered */
/* a palette with its five colours pushed apart: from darkest to lightest they become evenly spaced steps (each about
 * twice as bright as the one before, black to white), keeping their hue and which is lighter than which */
void st_high_contrast(const uint32_t in[5], uint32_t out[5]);

/* languages (Game tab → Languages, st_lang.c): every text the player reads, in other languages. A translation belongs
 * to the words it translates, wherever they are used, so the same words are translated once. */
#define ST_MAX_LANGS 8
#define ST_MAX_TR    2000
#define ST_TR_TEXT   320
typedef struct st_tr {
    char src[ST_DLG_TEXT];       /* the words in the project's own language */
    char text[ST_TR_TEXT];       /* in this one */
} st_tr;
typedef struct st_lang {
    char name[ST_NAME_MAX];      /* as its speakers write it: the player chooses it by this */
    int n;
    st_tr *tr;                   /* n of them, in the order they were written (NULL when none) */
} st_lang;

#define ST_ICON 16                 /* the cartridge's icon: 16 x 16 pixels, ST_CLEAR or a palette slot */
#define ST_DESC_MAX 256
typedef enum { ST_KIND_GAME, ST_KIND_APP, ST_KIND_DEMO, ST_KIND_COUNT } st_kind;   /* the console's Library folder */
extern const char *const st_kind_ids[ST_KIND_COUNT];    /* "game", "app", "demo" (the manifest's type) */
struct st_project;
/* the icon from a sprite's frame: shrunk to fit 16 x 16 if bigger, in the middle, in the sprite's palette */
void st_project_icon_from_sprite(struct st_project *p, int sprite, int frame);

typedef struct st_project {
    char name[ST_NAME_MAX], id[64], developer[ST_NAME_MAX], version[16];
    char description[ST_DESC_MAX];      /* the cartridge's description (the console's Info screen) */
    int kind;                           /* st_kind */
    bool has_icon;                      /* false: the console draws its own */
    uint8_t icon[ST_ICON * ST_ICON];
    int icon_pal;                       /* the palette the icon is drawn in (in the Studio and its PNG) */
    st_palette pal[ST_MAX_PALETTES];
    int npal;
    st_sprite spr[ST_MAX_SPRITES];
    int nspr;
    st_tileset ts[ST_MAX_TILESETS];
    int nts;
    st_map map[ST_MAX_MAPS];
    int nmap;
    st_flagdef flag[ST_MAX_CUSTOM_FLAGS];
    int nflag;
    st_script script[ST_MAX_SCRIPTS];
    int nscript;
    st_objtype obj[ST_MAX_OBJTYPES];
    int nobj;
    /* what new things start as: sprite width × height, tile size, map width × height in cells */
    int def_spr_w, def_spr_h, def_tile, def_map_w, def_map_h;
    st_card title, ending;
    st_var var[ST_MAX_VARS];
    int nvar;
    st_event *ev;                /* nev events, in sheet order (NULL when none) */
    int nev;
    st_sfx sfx[ST_MAX_SFX];
    int nsfx;
    st_audio audio[ST_MAX_AUDIO];
    int naudio;
    st_tune tune[ST_MAX_TUNES];
    int ntune;
    st_dialogue *dlg;            /* ndlg dialogues (NULL when none) */
    int ndlg;
    st_song *song;               /* nsong songs (NULL when none); each track's notes are its own allocation */
    int nsong;
    st_look look;
    st_menus menus;
    st_pfx pfx[ST_MAX_PFX];      /* particle effects */
    int npfx;
    st_huds hud;
    st_scene *scene;             /* cutscenes */
    int nscene;
    st_mat3 mat3[ST_MAX_MATS3];  /* 3D materials */
    int nmat3;
    st_model model[ST_MAX_MODELS];   /* imported 3D models (each one's OBJ text is its own allocation) */
    int nmodel;
    st_options opt;                  /* the player's settings menu */
    char lang_name[ST_NAME_MAX];     /* the language the project is written in */
    bool lang_ask;                   /* with more than one: the game asks which the first time it starts */
    st_lang lang[ST_MAX_LANGS];
    int nlang;
} st_project;

int         st_project_add_lang(st_project *p, const char *name);   /* its index; -1: full, no name or already there */
void        st_project_delete_lang(st_project *p, int i);
const char *st_lang_get(const st_lang *l, const char *src);         /* the translation, "" when there is none */
bool        st_lang_set(st_lang *l, const char *src, const char *text);   /* "" takes it away; false: full */
/* every text the player can read, once each, with where it is first used: the project's own words and the ready-made
 * menus' (builtin). malloc'd; *n of them */
typedef struct st_ltext { char src[ST_DLG_TEXT]; char where[80]; bool builtin; } st_ltext;
st_ltext   *st_lang_texts(const st_project *p, int *n);
/* the languages whose ready-made menu words the Studio knows; st_lang_fill writes those the project lacks */
#define ST_LANG_READY 5
extern const char *const st_lang_ready[ST_LANG_READY];   /* "Français", "Deutsch", "Español", "Italiano", "Português" */
bool        st_lang_is_builtin(const char *src);         /* one of the ready-made menus' words */
int         st_lang_fill(st_project *p, int lang);       /* how many it wrote (0: not a language it knows) */
/* what is wrong with a translation: a {variable} left out or a letter the fonts lack; "" when fine */
void        st_lang_problem(const st_project *p, const char *src, const char *text, char *out, size_t cap);
/* a table for a translator, any spreadsheet opens it: a line a text, tabs between: where, the words, each language */
bool        st_lang_write_table(const st_project *p, const char *path, char *err, int errlen);
/* reads such a table back: columns are found by the language's name in the first line; returns texts changed or -1 */
int         st_lang_read_table(st_project *p, const char *path, char *err, int errlen);

void st_project_init(st_project *p, const char *name);   /* one palette (the first built-in theme), no sprites */
void st_project_free(st_project *p);
bool st_project_copy(st_project *dst, const st_project *src);   /* deep copy; dst must be freed or empty */
bool st_project_equal(const st_project *a, const st_project *b);

/* sprites and palettes: return the new index or -1 (full, bad size, out of memory) */
int  st_project_add_sprite(st_project *p, const char *name, int w, int h);
void st_project_delete_sprite(st_project *p, int i);
int  st_project_add_palette(st_project *p, const st_palette *src);
void st_project_delete_palette(st_project *p, int i);      /* never deletes the last one; its sprites go to palette 0 */
int  st_sprite_add_frame(st_sprite *s, int copy_of);       /* copy_of < 0: an empty frame; inserted after copy_of */
void st_sprite_delete_frame(st_sprite *s, int f);          /* never deletes the last frame */
void st_sprite_move_frame(st_sprite *s, int f, int dir);   /* dir -1 / +1 */
uint8_t *st_sprite_frame(st_sprite *s, int f);
bool     st_sprite_resize(st_sprite *s, int w, int h);       /* every frame keeps its top-left part */
/* how many cells a picture of `count` cells of cell_w pixels puts in a row (at most `pref`), so it stays within
 * KB_IMAGE_MAX_DIM; and how many frames / tiles fit in one picture */
int      st_sheet_cols(int cell_w, int count, int pref);
int      st_sprite_max_frames(int w, int h);
int      st_tileset_capacity(int size);

/* tile sets: return the new index or -1 */
int      st_project_add_tileset(st_project *p, const char *name, int size);   /* size ST_TILE_MIN..ST_TILE_MAX */
void     st_project_delete_tileset(st_project *p, int i);    /* maps using it switch to tile set 0 or are emptied */
uint8_t *st_tile(st_tileset *t, int tile);
int      st_tileset_add_tile(st_tileset *t, int copy_of);    /* appended; -1 when full */
void     st_project_delete_tile(st_project *p, int ts, int tile);   /* maps' cells are renumbered */
/* 16 tiles made from `base`: the same art with a slot-0 edge on every side without a neighbour; -1 when full */
int      st_tileset_make_auto(st_tileset *t, int base);
int      st_tileset_auto_of(const st_tileset *t, int tile);  /* the auto set a tile belongs to, or -1 */
int      st_auto47_index(int mask);                          /* which of the 47 tiles goes with these neighbours (0..255) */
int      st_auto47_mask(int index);                          /* and back: the neighbours tile `index` is for */
int      st_tileset_auto_middle(const st_tileset *t, int a); /* an auto set's tile with neighbours all round (the brush) */
int      st_tileset_make_auto47(st_tileset *t, int base);    /* 47 auto-tiles made from a tile; the first one, -1: no room */
int      st_tileset_anim_of(const st_tileset *t, int tile);  /* the animation a tile starts (or, in a set, is painted by), or -1 */
int      st_tileset_anim_with(const st_tileset *t, int tile, int *frame);       /* the animation any of whose frames has it */
/* animates the tile (or the auto-tile set it is in) or adds a frame to its animation: a copy of the last frame at the
 * end of the tile set, ready to be changed; returns the new frame's first tile, -1 when there is no room */
int      st_tileset_add_frame(st_tileset *t, int tile);
void     st_tileset_delete_frame(st_project *p, int ts, int anim, int frame);   /* with its tiles; the first cannot go */
int      st_tileset_shown(const st_tileset *t, int tile, double seconds);       /* the tile drawn for it at that time */
int      st_map_add_back(st_map *m, int sprite);             /* a moving background; its index, -1 when there are enough */
void     st_map_delete_back(st_map *m, int i);
void     st_map_move_back(st_map *m, int i, int by);
bool     st_project_back_preset(st_project *p, int map, int preset);   /* false when there is no room for its sprites */
/* where the picture's first copy is on the screen, for a camera at (cx, cy), `seconds` after the map began */
void     st_back_place(const st_back *b, int w, int h, int cx, int cy, double seconds, int *x, int *y);
int      st_back_frame(const st_sprite *s, double seconds);
/* a map's moving backgrounds (or the ones in front) into a picture of palette slots, bw × bh, whose corner is the
 * screen's pixel (sx, sy): the console's screen is 0, 0, 240 × 240 */
void     st_backs_draw(const st_project *p, const st_map *m, bool front, int cx, int cy, double seconds, uint8_t *buf, int bw, int bh, int sx, int sy);
bool     st_map_moves(const st_project *p, const st_map *m);   /* anything on it that moves by itself: tiles, backgrounds */
/* slice an image (0xAARRGGBB, any size) into new tiles, mapping colours to the nearest of `pal`; returns how many */
int      st_tileset_import(st_tileset *t, const uint32_t *argb, int w, int h, const uint32_t pal[5]);

/* copies frame `frame` of a sprite into new tiles, cut into tile-sized squares (padded with see-through pixels),
 * left to right, top to bottom; returns the first new tile or -1 (not enough room) */
int      st_tileset_add_sprite(st_tileset *t, const st_sprite *s, int frame);
/* a flag's name for a tile mask bit (built-in or custom), or NULL */
const char *st_flag_name(const st_project *p, int bit);
int      st_flag_bit(const st_project *p, const char *name);    /* -1 if unknown */
/* custom flags: the new bit or -1; deleting one clears it from every tile and moves later ones down */
int      st_project_add_flag(st_project *p, const char *name, const char *script);
void     st_project_delete_flag(st_project *p, int custom_index);
/* scripts: the new index or -1; code is copied (NULL: empty) */
int      st_project_add_script(st_project *p, const char *name, const char *code);
void     st_project_delete_script(st_project *p, int i);
int      st_project_find_script(const st_project *p, const char *name);
void     st_project_rename_script(st_project *p, int i, const char *name);   /* maps, objects and flags that use it follow */
bool     st_script_set_code(st_script *s, const char *code, size_t len);   /* false if too long / no memory */
/* checks Lua syntax with the engine's Lua; true if it compiles, else err (with the line) and *line (1-based) */
bool     st_lua_check(const char *code, size_t len, const char *name, char *err, int errlen, int *line);

/* object types and placed objects */
/* sounds */
int  st_project_add_sfx(st_project *p, const char *name);     /* a blip; -1 when full or the name is taken */
int  st_project_add_audio(st_project *p, const char *name, const char *file, int frames);
/* a finished game gets this audio as Ogg: it is marked so, and no song plays notes with it (those need the plain WAV) */
bool st_audio_as_ogg(const st_project *p, int i);
int  st_project_add_tune(st_project *p, const char *name);    /* 120 bpm, 32 steps, empty */
void st_project_delete_sfx(st_project *p, int i);
void st_project_delete_audio(st_project *p, int i);           /* its file stays until the project folder is tidied */
void st_project_delete_tune(st_project *p, int i);
bool st_project_sound_taken(const st_project *p, const char *name);
void st_project_unique_sound_name(const st_project *p, const char *base, char *out, int cap);
void st_project_rename_sound(st_project *p, const char *old, const char *name);   /* events, maps, screens follow */
int  st_project_sound_kind(const st_project *p, const char *name, int *index);    /* 0 none, 1 effect, 2 audio, 3 tune, 4 song */
void st_sfx_preset(st_sfx *s, int preset, uint32_t seed);     /* a ready-made kind of sound, varied by seed */
void st_sfx_mutate(st_sfx *s, uint32_t seed);                 /* small random changes */
void st_tune_defaults(st_tune *t);
/* rendering (st_audio.c): 16-bit mono at ST_SOUND_RATE, malloc'd; NULL when out of memory or empty */
int16_t *st_sfx_render(const st_sfx *s, int *frames);
int16_t *st_tune_render(const st_tune *t, int *frames);       /* one time through */
/* decodes WAV and Ogg Vorbis (the engine), MP3, and XM / MOD modules (played through once); NULL and `why` if not */
struct kb_sound;
struct kb_sound *st_decode_audio(const uint8_t *bytes, size_t size, const char *path, char *why, size_t whylen);
extern const char *const st_audio_formats;                    /* "WAV, Ogg Vorbis, MP3, XM or MOD" */
int  st_tune_note_start(const st_tune *t, int ch, int step);  /* the first step of the note sounding at `step`, or -1 */
int  st_tune_note_end(const st_tune *t, int ch, int start);   /* the step after the note starting at `start` */
/* makes the note starting at `start` `len` steps long (holds after it); what it now covers is replaced, and it ends
 * exactly there (a note it cut into loses the rest of its length) */
void st_tune_set_length(st_tune *t, int ch, int start, int len);
void st_tune_clear(st_tune *t, int ch);                       /* every note of one channel (-1: all channels) */
uint8_t *st_wav_encode(const int16_t *pcm, int frames, int rate, size_t *len);   /* a 16-bit mono WAV file */
double   st_note_hz(int note);
/* a WAV or Ogg Vorbis file made into 22,050 Hz mono 16-bit (trim: cut silence at both ends; normalise: as loud as
 * it can be without clipping), written as a WAV to `dst`; frames = its length */
bool st_audio_import(const char *src, const char *dst, bool trim, bool normalise, int *frames, char *err, int errlen);

/* cutscenes (st_scene.c) */
int  st_project_add_scene(st_project *p, const char *name, int map);   /* -1: full, no name or taken */
void st_project_delete_scene(st_project *p, int i);                     /* Play a cutscene actions are cleared */
bool st_project_rename_scene(st_project *p, int i, const char *name);   /* the actions follow */
int  st_project_find_scene(const st_project *p, const char *name);
int  st_scene_add_key(st_skey *keys, int *n, int t, int x, int y);      /* kept in time order; one at a time: replaced */
void st_scene_delete_key(st_skey *keys, int *n, int i);
int  st_scene_add_cue(st_scene *s, int t, int kind);                    /* kept in time order (after others at t) */
void st_scene_delete_cue(st_scene *s, int i);
int  st_scene_add_actor(st_scene *s, int obj);                          /* -1: full */
void st_scene_delete_actor(st_scene *s, int i);
void st_scene_sort(st_scene *s);                                        /* keys and cues back in time order (after retiming) */
int  st_scene_end(const st_scene *s);                                   /* tenths: its length or its last key or cue */
bool st_scene_equal(const st_scene *a, const st_scene *b);
/* where keys put something at time t (tenths, fractions too); false when there are no keys. The same sums as the game. */
bool st_scene_pos(const st_skey *keys, int n, double t, double *x, double *y);
/* the camera's top left at t (centred on the camera keys, or on (px, py), kept inside the map like the game's) */
void st_scene_camera(const st_project *p, const st_scene *s, double t, int px, int py, int *cx, int *cy);
/* names the cutscenes use, followed when they change (st_project.c calls these) */
void st_scenes_rename(st_project *p, int kind, const char *old, const char *name);   /* kind: ST_CUE_*; music and sound together */
void st_scenes_object_deleted(st_project *p, int obj);
void st_scenes_map_deleted(st_project *p, int map);

/* the HUD (st_hud.c) */
int  st_hud_add(st_project *p, int kind);            /* a new item of that kind, ready to show; -1 when full */
void st_hud_delete(st_project *p, int i);
void st_hud_move(st_project *p, int i, int dir);     /* earlier (-1, drawn below) or later (+1, on top) */
int  st_hud_duplicate(st_project *p, int i);         /* a copy a little lower down; -1 when full */
void st_hud_make_custom(st_project *p);              /* the project's own HUD, starting as the automatic one */
void st_hud_clamp(st_hud *h);
bool st_hud_equal(const st_hud *a, const st_hud *b);
/* what the values are now (the Studio's preview: as the game starts) */
typedef struct st_hud_now {
    int score, lives;            /* lives left (-1: the game has no lives) */
    int map_secs, game_secs, left;
    int vars[ST_MAX_VARS];       /* in the project's order */
    int player_x, player_y;      /* map pixels (-1: no player) */
    int map;                     /* the map being played */
    char hidden[ST_MAX_HUD];     /* hidden by a script (game.hud_show(name, false)) */
} st_hud_now;
void st_hud_start(const st_project *p, int map, st_hud_now *now);   /* the values as the game starts on that map */
int  st_hud_value_of(const st_project *p, const st_hud *h, const st_hud_now *now);
bool st_hud_shown(const st_project *p, int i, const st_hud_now *now);
void st_hud_words(const st_project *p, const st_hud *h, const st_hud_now *now, char *out, int cap);   /* words, numbers */
/* draws the HUD (the project's own, or the automatic one) into the engine's current target, as the game does; the
 * mini-map from the map's main layer. Returns false when there is nothing to draw. */
bool st_hud_draw(const st_project *p, const st_hud_now *now);
/* where an item is drawn on the screen (for clicking and dragging it in the editor) */
void st_hud_bounds(const st_project *p, int i, const st_hud_now *now, int *x, int *y, int *w, int *h);

/* particle effects (st_fx.c) */
int  st_project_add_pfx(st_project *p, const char *name, int preset);   /* -1: full, no name, or the name is taken */
void st_project_delete_pfx(st_project *p, int i);                       /* actions and maps using it are cleared */
bool st_project_rename_pfx(st_project *p, int i, const char *name);     /* actions and maps follow */
int  st_project_find_pfx(const st_project *p, const char *name);

/* songs (st_song.c) */
int  st_project_add_song(st_project *p, const char *name);    /* 120 bpm, 4/4, 8 bars, looping, one square-wave track; -1 */
void st_project_delete_song(st_project *p, int i);
int  st_project_find_song(const st_project *p, const char *name);
void st_instrument_defaults(st_instrument *in, int source);   /* a sensible sound for the source */
int  st_song_add_track(st_song *s, const char *name, int source);   /* -1 when there are 8 */
void st_song_delete_track(st_song *s, int k);
void st_song_move_track(st_song *s, int k, int dir);
int  st_song_length(const st_song *s);                         /* ticks */
double st_song_seconds(const st_song *s, int tick);             /* from the start to there, tempo changes counted */
int  st_song_set_tempo(st_song *s, int tick, int bpm);         /* a tempo change there (the one there changed); its index, -1 full */
void st_song_delete_tempo(st_song *s, int i);
int  st_song_add_note(st_strack *t, int start, int len, int pitch, int vel);   /* its index (kept sorted); -1 */
void st_song_delete_note(st_strack *t, int i);
int  st_song_note_at(const st_strack *t, int tick, int pitch); /* the note sounding there (the latest start), -1 */
void st_song_sort(st_strack *t);                               /* after notes were moved */
void st_song_free(st_song *s);                                 /* its tracks' notes */
bool st_song_copy(st_song *dst, const st_song *src);           /* deep */
bool st_song_equal(const st_song *a, const st_song *b);
/* the song as the engine's JSON: samples named by their file in the project and the cartridge (sounds/<file>.wav).
 * malloc'd; NULL when out of memory */
char *st_song_json(const st_project *p, const st_song *s);
/* reads a song saved by st_song_json into p->song (its name given); false with err */
bool st_song_read(st_project *p, const char *name, const char *json, size_t len, char *err, int errlen);
/* a new song made from a tune of the note grid: its four channels as four tracks (-1 if it cannot be made) */
int  st_project_song_from_tune(st_project *p, int tune, const char *name);
/* a MIDI file (format 0 or 1) made into a new song (st_midi.c): the song's index, or -1 with msg saying why; on
 * success msg says what was simplified ("" when nothing) */
int  st_project_song_from_midi(st_project *p, const uint8_t *data, size_t len, const char *name, char *msg, int msglen);
/* problems that stop a song from playing in the game ("" when none): a missing sample, notes past the end, ... */
void st_song_problems(const st_project *p, const st_song *s, char *out, int cap);

/* title and end screens */
void st_card_defaults(st_card *c, bool ending, const char *title);
/* dialogue: the new index or -1 (full, or the name is empty or taken); one line to start with */
int  st_project_add_dialogue(st_project *p, const char *name);
void st_project_delete_dialogue(st_project *p, int i);       /* choices, events and How to play that went to it stop */
int  st_project_find_dialogue(const st_project *p, const char *name);
bool st_project_rename_dialogue(st_project *p, int i, const char *name);   /* choices, events, How to play follow */
int  st_dialogue_add_line(st_dialogue *d, int after);        /* a copy of who speaks and the portrait; -1 when full */
void st_dialogue_delete_line(st_dialogue *d, int i);         /* never the last one */
void st_dialogue_move_line(st_dialogue *d, int i, int dir);
int  st_dialogue_add_choice(st_dialogue *d);                 /* -1 when full */
void st_dialogue_delete_choice(st_dialogue *d, int i);
void st_look_defaults(st_look *l);
void st_project_rename_var_refs(st_project *p, const char *old, const char *name);   /* events and choices follow */
/* variables */
int  st_project_add_var(st_project *p, const char *name, int value);   /* -1 if the name is taken, empty or too many */
void st_project_delete_var(st_project *p, int i);
int  st_project_find_var(const st_project *p, const char *name);
/* events */
int  st_project_add_event(st_project *p, int owner_kind, int owner, int trigger);   /* -1 when full */
void st_project_delete_event(st_project *p, int i);
void st_project_move_event(st_project *p, int i, int dir);   /* among the same owner's events */
int  st_event_add_action(st_event *e, int kind);             /* defaults for the kind; -1 when full */
void st_event_delete_action(st_event *e, int i);
void st_event_move_action(st_event *e, int i, int dir);
int  st_project_count_events(const st_project *p, int owner_kind, int owner);
bool st_trigger_allowed(int owner_kind, int trigger);        /* "the player touches it" is for objects */
bool st_action_allowed(int owner_kind, int kind);            /* "Remove this object" is for objects */
/* events as Lua (what the game runs; also shown in the Studio): every event, or only one owner's (owner_kind >= 0) */
char *st_events_lua(const st_project *p, int owner_kind, int owner);   /* malloc'd; NULL when out of memory */
const char *st_trigger_label(int owner_kind, int trigger);              /* "When the map starts", ... */

int  st_project_add_objtype(st_project *p, const char *name, int behaviour);   /* defaults for the behaviour */
void st_objtype_defaults(st_objtype *o, int behaviour);   /* speed, jump, gravity, value, range for a behaviour */
void st_project_delete_objtype(st_project *p, int i);    /* its placed objects go too */
int  st_map_add_instance(st_map *m, int type, int x, int y);   /* -1 when full */
void st_map_delete_instance(st_map *m, int i);
int  st_map_instance_at(const st_project *p, const st_map *m, int x, int y);   /* topmost whose sprite covers x, y; -1 */

/* maps */
int  st_project_add_map(st_project *p, const char *name, int w, int h, int tileset);
void st_project_delete_map(st_project *p, int i);
bool st_map_resize(st_map *m, int w, int h);                 /* keeps the top-left part */
int  st_map_add_area(st_map *m, int x, int y, int w, int h);  /* cells; named "area N"; -1 when full or outside the map */
void st_project_delete_area(st_project *p, int map, int i);  /* events that waited for it have none */
int  st_map_area_at(const st_map *m, int x, int y);          /* the last one that covers the cell, -1 */
/* a new name for an object type or a map, followed by the actions that name it; false: another one has it */
bool st_project_rename_object(st_project *p, int i, const char *name);
bool st_project_rename_map(st_project *p, int i, const char *name);
uint16_t st_map_get(const st_map *m, int layer, int x, int y);   /* 0 outside the map */
/* sets a cell (cell = tile + 1, or 0 to erase); tiles of auto-tile sets pick their shape and reshape their neighbours */
void st_map_paint(st_map *m, const st_tileset *t, int layer, int x, int y, uint16_t cell);
void st_map_fill(st_map *m, const st_tileset *t, int layer, int x, int y, uint16_t cell);   /* flood fill */

/* a unique name based on `base` ("sprite", "sprite 2", ...) */
void st_project_unique_sprite_name(const st_project *p, const char *base, char *out, int cap);
/* the file name a sprite is saved under (lower case letters, digits, '-', '_') */
void st_sprite_file_name(const st_project *p, int i, char *out, int cap);
void st_slug(const char *name, const char *fallback, char *out, int cap);   /* lower case, digits, '-' */
void st_tileset_file_name(const st_project *p, int i, char *out, int cap);
void st_map_file_name(const st_project *p, int i, char *out, int cap);
void st_song_file_name(const st_project *p, int i, char *out, int cap);   /* songs/<file>.json in the project and the cartridge */
void st_script_file_name(const st_project *p, int i, char *out, int cap);

/* the project as a Kirabako cartridge folder: its files, manifest.json, the Studio game runtime (main.lua) and
 * game.lua (the game as data). debug: the runtime logs the player's position every half second (for tests).
 * notes gets what was changed to make a valid cartridge (an ID or version fixed up), or "". */
/* src: the project's folder (for imported audio files; NULL when there are none) */
bool st_project_export(const st_project *p, const char *src, const char *dir, bool debug, char *notes, int noteslen, char *err, int errlen);

/* folder ↔ project. err gets a readable reason on failure. */
bool st_project_save(const st_project *p, const char *dir, char *err, int errlen);
bool st_project_load(st_project *p, const char *dir, char *err, int errlen);

/* undo/redo: snapshots of the whole project (projects are small; pixels are the bulk) */
#define ST_HISTORY 64
typedef struct st_history {
    st_project *undo[ST_HISTORY], *redo[ST_HISTORY];
    int nundo, nredo;
} st_history;
void st_history_push(st_history *h, const st_project *before);   /* call before every change */
bool st_history_undo(st_history *h, st_project *cur);
bool st_history_redo(st_history *h, st_project *cur);
void st_history_clear(st_history *h);
#endif

/* Kirabako Studio: 3D (Milestone 11, stage 7). Included by st_project.h.
 *
 * Materials say how a surface is shaded in the five colours (a ramp, one colour, a glow, hard "toon" bands, or a
 * sprite as a texture), exactly as the engine's kb.material does. Models are OBJ files imported into the project,
 * fitted to a size in cells and stood on their base. A 3D map is a grid of blocks (cells of one material each, or
 * empty) plus things placed on it (built-in shapes or models: scenery, pickups, a goal, hazards, signs, invisible
 * triggers), the player's start, the sky, fog and light, and how the camera follows the player.
 *
 * Units: one cell is one unit of the engine's 3D space. Things and the start are placed in tenths of a cell. Saved in
 * the map's JSON ("world") and project.json ("materials3d", "models"); models' OBJ text in models/<file>.obj.
 * st_world_mesh / st_shape_mesh / st_model_mesh build exactly the meshes the exported game draws (the export writes
 * them as OBJ files), so what the editor shows is the game. */
#ifndef ST_WORLD_H
#define ST_WORLD_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "kirabako/kb_3d.h"

struct st_project;
struct kb_json;

#define ST_MAX_MATS3   32
#define ST_MAX_MODELS  32
#define ST_MODEL_MAX   (1024 * 1024)       /* bytes of OBJ text a model can be */
#define ST_W3_SIDE     64                  /* most cells across and deep */
#define ST_W3_HIGH     16                  /* most cells high */
#define ST_MAX_THINGS  256
#define ST_W3_CHUNK    16                  /* blocks are drawn (and exported) in squares of 16 × 16 columns */

/* ---- materials ---- */
typedef enum { ST_MAT_RAMP, ST_MAT_COLOUR, ST_MAT_GLOW, ST_MAT_TOON, ST_MAT_TEXTURE, ST_MAT_KIND_COUNT } st_mat_kind;
extern const char *const st_mat_kind_ids[ST_MAT_KIND_COUNT];     /* "ramp", "colour", "glow", "toon", "texture" */
extern const char *const st_mat_kind_names[ST_MAT_KIND_COUNT];   /* "Shaded (dark to light)", ... */
typedef struct st_mat3 {
    char name[48];
    int kind;                   /* st_mat_kind */
    int lo, hi;                 /* palette slots: shaded from lo (in shadow) to hi (in full light); one colour: hi;
                                   a glow: never darker than lo; toon: lo, the middle and hi in hard bands */
    int sprite;                 /* a texture: the sprite whose first frame is drawn on every face (-1 none) */
    int steps, floor;           /* a texture: how many colours full shadow takes off (0..8); never below this slot */
    bool flat;                  /* one shade a face (a cut-gem look) instead of smooth */
    bool dither;                /* light between two colours is dithered (else hard bands) */
    bool unlit;                 /* ignores the light (fog still darkens it) */
    bool two_sided;             /* back faces are drawn too */
} st_mat3;
void st_mat3_defaults(st_mat3 *m, int kind);

/* ---- models ---- */
typedef struct st_model {
    char name[48];
    char *obj;                  /* the OBJ text as imported */
    size_t len;
    bool z_up;                  /* made with z pointing up (Blender's default export turns this on itself) */
    bool as_made;               /* keep the model's own origin (else it stands on its base, centred) */
    int size;                   /* its longest side, in tenths of a cell (10 = one block) */
    int ntris;                  /* triangles (found on import) */
} st_model;

/* ---- the built-in shapes ---- */
typedef enum { ST_SHAPE_BLOCK, ST_SHAPE_BALL, ST_SHAPE_GEM, ST_SHAPE_SPIKE, ST_SHAPE_RING, ST_SHAPE_TREE, ST_SHAPE_PERSON,
               ST_SHAPE_TEAPOT, ST_SHAPE_COUNT } st_shape;
extern const char *const st_shape_ids[ST_SHAPE_COUNT];     /* "block", "ball", "gem", ... (in files and cartridges) */
extern const char *const st_shape_names[ST_SHAPE_COUNT];   /* "Block", "Ball", ... */

/* ---- 3D maps ---- */
typedef enum { ST_ROLE_SCENERY, ST_ROLE_PICKUP, ST_ROLE_GOAL, ST_ROLE_HAZARD, ST_ROLE_SIGN, ST_ROLE_TRIGGER, ST_ROLE_COUNT } st_role;
extern const char *const st_role_ids[ST_ROLE_COUNT];       /* "scenery", "pickup", "goal", "hazard", "sign", "trigger" */
extern const char *const st_role_names[ST_ROLE_COUNT];
typedef enum { ST_CAM_FOLLOW, ST_CAM_ORBIT, ST_CAM_FIXED, ST_CAM_FIRST, ST_CAM_COUNT } st_cam;
extern const char *const st_cam_ids[ST_CAM_COUNT];         /* "follow", "orbit", "fixed", "first" */
extern const char *const st_cam_names[ST_CAM_COUNT];
typedef enum { ST_SKY_PLAIN, ST_SKY_FADE, ST_SKY_HILLS, ST_SKY_STARS, ST_SKY_COUNT } st_sky;
extern const char *const st_sky_ids[ST_SKY_COUNT];         /* "plain", "fade", "hills", "stars" */
extern const char *const st_sky_names[ST_SKY_COUNT];

typedef struct st_thing {
    char name[48];              /* events and scripts find it by this ("" fine) */
    int shape;                  /* st_shape, or -1: a model */
    int model;                  /* the model (shape -1) */
    int mat;                    /* the material (-1: the first one; models and shapes need one) */
    int x, y, z;                /* where its base stands, tenths of a cell */
    int turn;                   /* degrees about the up axis */
    int size;                   /* percent */
    int role;                   /* st_role */
    int value;                  /* a pickup's score */
    bool spin;                  /* turns slowly by itself */
    bool solid;                 /* the player can't walk through it (scenery) */
    char text[64];              /* a sign's words */
} st_thing;

typedef struct st_world {
    int w, d, h;                /* cells across (x), deep (z) and high (y) */
    uint8_t *block;             /* w*d*h: 0 empty, else material + 1; cell (x, y, z) at (y * d + z) * w + x */
    st_thing *thing;            /* nthing (NULL when none) */
    int nthing;
    int spawn_x, spawn_y, spawn_z, spawn_turn;   /* the player's start (tenths of a cell) and the way it faces */
    int sky, sky_top, sky_low;  /* st_sky; palette slots at the top and at the horizon */
    uint8_t *gh;                /* the shaped ground (NULL: none): (w+1)*(d+1) corner heights, tenths of a cell, corner
                                   (x, z) at z * (w + 1) + x; each cell is two triangles split from (x, z) to (x+1, z+1) */
    uint8_t *gm;                /* its w*d cells: 0 a hole, else material + 1 */
    int clouds;                 /* 0 none .. 3 many; cloud: their slot; cloud_speed: pixels they drift in ten seconds */
    int cloud, cloud_speed;
    int ground;                 /* the slot below the horizon where there are no blocks (-1: the sky's low colour) */
    bool sun;                   /* a sun (or a moon) in the sky, where the light comes from */
    int fog_near, fog_far;      /* cells: everything darkens from near to far (far 0: no fog) */
    int light_turn, light_up;   /* degrees: the way the light comes from, and its height above the horizon */
    int ambient;                /* percent of the light even shadow gets */
    int camera;                 /* st_cam */
    int cam_dist, cam_height;   /* tenths of a cell: how far behind / above the player (follow, orbit) */
    int cam_fov;                /* degrees */
    int cam_x, cam_y, cam_z;    /* fixed: where the camera stands (tenths) */
    int player_shape, player_model, player_mat, player_size;   /* what the player looks like (shape -1: model) */
    bool drive;                 /* the player drives (follow camera): gas, brake, steering, drifting; else it walks */
    int accel;                  /* driving: tenths of a cell a second gained each second */
    int road_mat;               /* driving: this material is the road, anything else is slow (-1: all of it is road) */
    int speed, jump, gravity;   /* tenths of a cell a second; jump height in tenths; tenths a second each second */
} st_world;

st_world *st_world_new(int w, int d, int h);           /* empty, sensible settings; NULL on bad size / memory */
void      st_world_free(st_world *w);
st_world *st_world_dup(const st_world *w);
bool      st_world_equal(const st_world *a, const st_world *b);
bool      st_world_resize(st_world *w, int nw, int nd, int nh);   /* keeps what fits; things moved inside */
uint8_t   st_world_get(const st_world *w, int x, int y, int z);   /* 0 outside */
void      st_world_set(st_world *w, int x, int y, int z, uint8_t v);
int       st_world_count(const st_world *w);           /* blocks */
/* a thing: returns its index or -1 (full) */
int       st_world_add_thing(st_world *w, int shape, int model, int x, int y, int z);
void      st_world_delete_thing(st_world *w, int i);
/* the shaped ground. make: lays it one block high in place of the blocks of the bottom layer (their materials kept;
 * a map with none there gets ground everywhere). shape: raises, lowers, levels (to `amount` tenths) or smooths the
 * corners within `size` (1..12) of a point; things and the start standing on the ground go up and down with it.
 * at: its height there in cells, -1 where there is none (no ground, a hole, off the map). ray: where a ray meets it */
typedef enum { ST_GROUND_RAISE, ST_GROUND_LOWER, ST_GROUND_LEVEL, ST_GROUND_SMOOTH, ST_GROUND_MODES } st_ground_mode;
bool      st_world_make_ground(st_world *w);
void      st_world_remove_ground(st_world *w);
bool      st_world_shape(st_world *w, int mode, float x, float z, int size, int amount);
float     st_world_ground_at(const st_world *w, float x, float z);
bool      st_world_ground_ray(const st_world *w, kb_vec3 o, kb_vec3 dir, float max_t, float *t);
uint8_t   st_world_ground_cell(const st_world *w, int x, int z);   /* 0 outside, a hole or no ground */
/* the floor under a point: the top of the highest block in its column at or below y (cells; 0 if none) */
int       st_world_floor_at(const st_world *w, int x, int z, int below_y);
/* the first block a ray meets (DDA); its cell and the face's normal (which cell is free next to it). false: none */
bool      st_world_ray(const st_world *w, kb_vec3 o, kb_vec3 dir, float max_t, int cell[3], int normal[3], float *t);

/* meshes, in the game's units (blocks: one unit a cell; shapes and models: as placed by st_thing_matrix) */
kb3d_mesh *st_shape_mesh(int shape);                    /* standing on y = 0, fitting a 1 × 1 × 1 cell */
kb3d_mesh *st_model_mesh(const st_model *m, char *err, int errlen);   /* fitted to its size, stood on its base */
/* the faces of one material's blocks in one chunk (cx, cz: chunk numbers) that show (a block next to them hides
 * them); NULL when none or out of memory */
kb3d_mesh *st_world_mesh(const st_world *w, int mat, int cx, int cz);
/* the shaped ground's cells of one material in one chunk, smooth-shaded, with sides where it ends */
kb3d_mesh *st_ground_mesh(const st_world *w, int mat, int cx, int cz);
kb_mat4   st_thing_matrix(const st_thing *t);            /* where, which way and how big */
char     *st_mesh_obj(const kb3d_mesh *m, const char *comment);   /* as OBJ text (malloc'd) */
/* the triangles a 3D map draws when all of it is in view (blocks' faces that show, and every thing) */
int       st_world_triangles(const struct st_project *p, const st_world *w);

/* the material for the engine (lut and texture filled in when needed; tex is made from the sprite and must be freed
 * with kb_surface_destroy when not NULL) */
struct st_project;
void st_mat3_engine(const struct st_project *p, int mat, kb3d_material *out, kb3d_shade_lut *lut, kb_surface **tex);

/* JSON: the "world" object of a map file (malloc'd text), and reading it back (nmat / nmodel: what can be named) */
char *st_world_json(const st_world *w);
struct kb_json;
st_world *st_world_read(const struct kb_json *j, int nmat, int nmodel, char *err, int errlen);

/* the project's 3D parts. Each returns the new index or -1 (full, bad size, out of memory; err says which) */
int  st_project_add_map3d(struct st_project *p, const char *name, int w, int d, int h);   /* with a floor */
int  st_project_add_mat3(struct st_project *p, const char *name, int kind);
void st_project_delete_mat3(struct st_project *p, int i);    /* its blocks go; things using it take the first one */
/* an OBJ file (checked by loading it); sized so its longest side is one block */
int  st_project_add_model(struct st_project *p, const char *name, const char *obj, size_t len, char *err, int errlen);
void st_project_delete_model(struct st_project *p, int i);   /* things made from it become blocks */
void st_project_delete_thing(struct st_project *p, int map, int i);   /* its events go; "reach" events are fixed */
/* the materials every 3D project starts with when the first 3D map is made (when it has none) */
void st_project_default_mats3(struct st_project *p);
#endif

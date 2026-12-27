/* Kirabako — software 3D renderer (five-colour safe).
 *
 * Triangles are transformed, clipped against the near plane, back-face culled, rasterised with a
 * depth buffer and shaded per vertex (Gouraud) or per face. Light never produces RGB: it picks a
 * palette index from a ramp (built-in themes are ordered dark → light) and the in-between values are
 * rendered with 4×4 ordered dithering. Textures are indexed kb_surfaces; lighting darkens a texel by
 * stepping down the ramp. Every pixel written is an index 0..4.
 */
#ifndef KIRABAKO_KB_3D_H
#define KIRABAKO_KB_3D_H

#include "kb_surface.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct kb_vec3 { float x, y, z; } kb_vec3;
typedef struct kb_mat4 { float m[16]; } kb_mat4;   /* column-major: m[col * 4 + row] */

static inline kb_vec3 kb_v3(float x, float y, float z) { kb_vec3 v = { x, y, z }; return v; }
kb_vec3 kb_v3_add(kb_vec3 a, kb_vec3 b);
kb_vec3 kb_v3_sub(kb_vec3 a, kb_vec3 b);
kb_vec3 kb_v3_scale(kb_vec3 a, float s);
float   kb_v3_dot(kb_vec3 a, kb_vec3 b);
kb_vec3 kb_v3_cross(kb_vec3 a, kb_vec3 b);
float   kb_v3_len(kb_vec3 a);
kb_vec3 kb_v3_norm(kb_vec3 a);

kb_mat4 kb_m4_identity(void);
kb_mat4 kb_m4_mul(const kb_mat4 *a, const kb_mat4 *b);   /* a * b */
kb_mat4 kb_m4_translate(float x, float y, float z);
kb_mat4 kb_m4_scale(float x, float y, float z);
kb_mat4 kb_m4_rotate_x(float rad);
kb_mat4 kb_m4_rotate_y(float rad);
kb_mat4 kb_m4_rotate_z(float rad);
kb_mat4 kb_m4_perspective(float fovy_rad, float aspect, float znear, float zfar);
kb_mat4 kb_m4_ortho(float l, float r, float b, float t, float znear, float zfar);
kb_mat4 kb_m4_look_at(kb_vec3 eye, kb_vec3 target, kb_vec3 up);
kb_vec3 kb_m4_point(const kb_mat4 *m, kb_vec3 p);
kb_vec3 kb_m4_dir(const kb_mat4 *m, kb_vec3 d);

/* ---- meshes ---- */
typedef struct kb3d_vertex { kb_vec3 p, n; float u, v; } kb3d_vertex;
typedef struct kb3d_mesh {
    kb3d_vertex *v;
    uint16_t    *idx;     /* 3 per triangle, counter-clockwise = front */
    int          nv, ntri;
} kb3d_mesh;

kb3d_mesh *kb3d_mesh_new(int nv, int ntri);
void       kb3d_mesh_free(kb3d_mesh *m);
kb3d_mesh *kb3d_mesh_cube(float size);
kb3d_mesh *kb3d_mesh_plane(float w, float d, float uv_repeat);         /* XZ plane, facing +Y */
kb3d_mesh *kb3d_mesh_sphere(float r, int segments, int rings);
kb3d_mesh *kb3d_mesh_torus(float R, float r, int segments, int sides);
/* The Utah teapot: 32 Bézier patches tessellated tess×tess each (tess 2..10), y up, ~3 units wide. */
kb3d_mesh *kb3d_mesh_teapot(int tess);

/* Wavefront OBJ text: v, vt, vn and f lines (triangles or polygons up to 32 corners, v/vt/vn, v//vn and
 * negative indices); everything else (o, g, s, usemtl, mtllib...) is ignored. Without normals, smooth normals
 * are computed. Texture v is flipped (OBJ counts upwards). Untrusted input is fine: sizes are capped. */
#define KB3D_OBJ_MAX_BYTES     (8 * 1024 * 1024)
#define KB3D_OBJ_MAX_VERTICES  65535
#define KB3D_OBJ_MAX_TRIANGLES 131072
#define KB3D_OBJ_MAX_POLY      32
kb3d_mesh *kb3d_mesh_load_obj(const char *text, size_t len, char *err, size_t errlen);
void       kb3d_mesh_compute_normals(kb3d_mesh *m);   /* smooth, area-weighted */
void       kb3d_mesh_bounds(const kb3d_mesh *m, kb_vec3 *min, kb_vec3 *max);

/* ---- shade look-up tables ----
 * Light is quantised into levels 0 (darkest) .. steps (full light). For each level the table says which
 * palette index a surface colour becomes: out[level][colour]. Between two levels, 4×4 ordered dithering mixes
 * them, so a ramp of only five colours still shades smoothly. The renderer turns light into a level with
 * integer arithmetic and reads the table: there is no per-pixel floating-point shading maths.
 *   ramp:     level k → lo + k                     (untextured surfaces; steps = hi - lo)
 *   texture:  level k → max(floor, texel - (steps - k))   (darker light removes whole palette steps)
 *   custom:   any table, e.g. hard "toon" bands, a glowing colour that never darkens, a colour that shifts hue
 *             in shadow. Every entry must be 0..4. */
#define KB3D_MAX_STEPS 8
typedef struct kb3d_shade_lut {
    uint8_t steps;                                     /* 0..KB3D_MAX_STEPS */
    uint8_t out[KB3D_MAX_STEPS + 1][KB_PALETTE_SIZE];  /* [light level][surface colour] → palette index */
} kb3d_shade_lut;

void kb3d_lut_ramp(kb3d_shade_lut *lut, uint8_t lo, uint8_t hi);
void kb3d_lut_texture(kb3d_shade_lut *lut, int steps, uint8_t floor_index);
bool kb3d_lut_valid(const kb3d_shade_lut *lut);
/* The palette index a surface of `colour` gets at light I (0..1) on pixel (x, y) through `lut`. */
kb_color kb3d_lut_shade(const kb3d_shade_lut *lut, float I, int colour, int x, int y, bool dither);

/* ---- materials ---- */
typedef struct kb3d_material {
    uint8_t ramp_lo, ramp_hi;      /* palette indices for darkest / brightest shade (ramp_lo <= ramp_hi) */
    const kb_surface *texture;     /* optional; transparent texels are not drawn (alpha test) */
    float   tex_steps;             /* how many ramp steps the darkest light removes from a texel (default 3) */
    bool    two_sided;             /* draw back faces too (lit from the other side) */
    bool    unlit;                 /* ignore lights (fog still applies) */
    bool    flat;                  /* one shade per face instead of Gouraud */
    bool    no_dither;             /* hard bands instead of ordered dithering (for comparison) */
    const kb3d_shade_lut *lut;     /* optional custom table (see above). Untextured surfaces use column ramp_hi */
} kb3d_material;

kb3d_material kb3d_material_ramp(uint8_t lo, uint8_t hi);
kb3d_material kb3d_material_textured(const kb_surface *tex);

/* ---- frame ---- */
/* Back to defaults: light from above-front (ambient 0.25, diffuse 0.75), no fog, whole-target viewport. */
void kb3d_reset(void);
void kb3d__forget(const kb_surface *s);   /* called by kb_surface_destroy(): a pass drawing on it is over */
/* Start a 3D pass into the current kb_target() (max 240×240). Clears the depth buffer. */
void kb3d_begin(const kb_mat4 *view, const kb_mat4 *proj);
void kb3d_viewport(int x, int y, int w, int h);           /* default: whole target */
void kb3d_clear_depth(void);
void kb3d_light(kb_vec3 dir_to_light, float ambient, float diffuse);   /* world space */
/* Distance darkening: full brightness up to `start`, fully dark at `end` (view-space units). end <= start disables. */
void kb3d_fog(float start, float end);
void kb3d_draw(const kb3d_mesh *m, const kb_mat4 *model, const kb3d_material *mat);
/* The same, for a mesh whose bounds are known (kb3d_mesh_bounds(): box[0] the least, box[1] the greatest corner). A mesh
 * that is wholly outside the view then costs next to nothing. */
void kb3d_draw_boxed(const kb3d_mesh *m, const kb_mat4 *model, const kb3d_material *mat, const kb_vec3 box[2]);
/* Camera-facing sprite at world position `center` (bottom-centre if anchor_bottom), world size w×h.
 * Depth-tested; transparent texels skipped; fog darkens it like the scene. */
void kb3d_billboard(kb_vec3 center, float w, float h, bool anchor_bottom, const kb_surface *spr,
                    int sx, int sy, int sw, int sh, float brightness);
/* Project a world point to target pixels; returns false if behind the camera. */
bool kb3d_project(kb_vec3 p, float *sx, float *sy, float *depth);
/* Depth-buffer read (normalised device depth -1 near .. 1 far; +inf where nothing was drawn). */
float kb3d_depth_at(int x, int y);

typedef struct kb3d_stats { uint32_t tris_in, tris_culled, tris_clipped, tris_drawn, pixels; } kb3d_stats;
const kb3d_stats *kb3d_get_stats(void);
void kb3d_reset_stats(void);

/* Bayer threshold 0..15 for pixel (x, y) — shared by 2D effects that dither by hand. */
int kb_bayer4(int x, int y);
/* Pick an index for a continuous level in [lo, hi] with ordered dithering at pixel (x, y). */
kb_color kb_dither_level(float level, int x, int y, uint8_t lo, uint8_t hi);

#ifdef __cplusplus
}
#endif
#endif

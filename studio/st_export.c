/* Kirabako Studio: a project as a cartridge folder (see st_project_export in st_project.h).
 *
 *   manifest.json   the cartridge's identity (from Project settings) and the first map's palette
 *   main.lua        the Studio game runtime (studio/runtime/main.lua, built into the Studio)
 *   game.lua        the game as Lua data: palettes, sprites, tile sets, maps, object types, custom flags, variables,
 *                   the title and end screens
 *   events.lua      the visual events as Lua (when there are any)
 *   world3d.lua     the runtime's 3D part, and meshes/ (OBJ meshes and textures): for games with 3D maps
 *   sprites/ tilesets/ maps/ scripts/  the project's own files (the runtime loads the PNGs and scripts) */
#define _POSIX_C_SOURCE 200809L
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "st_project.h"
#include "st_json.h"
#include "st_fonts.h"
#include "kirabako/kb_platform.h"
#include "kirabako/kb_image.h"
#include "kbs_runtime.h"   /* KBS_RUNTIME: studio/runtime/main.lua, made by CMake */

typedef struct buf { char *s; size_t n, cap; bool bad; } buf;
static void add(buf *b, const char *fmt, ...) {
    if (b->bad) return;
    for (;;) {
        va_list ap;
        va_start(ap, fmt);
        int k = vsnprintf(b->s ? b->s + b->n : NULL, b->s ? b->cap - b->n : 0, fmt, ap);
        va_end(ap);
        if (k < 0) { b->bad = true; return; }
        if (b->s && b->n + (size_t)k < b->cap) { b->n += (size_t)k; return; }
        size_t nc = (b->cap ? b->cap * 2 : 4096) + (size_t)k;
        char *ns = realloc(b->s, nc);
        if (!ns) { b->bad = true; return; }
        b->s = ns;
        b->cap = nc;
    }
}
static void lstr(buf *b, const char *s) {   /* a Lua string literal */
    add(b, "\"");
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') add(b, "\\%c", c);
        else if (c < 0x20 || c == 0x7F) add(b, "\\%03d", c);
        else add(b, "%c", c);
    }
    add(b, "\"");
}
static void add_char(buf *b, int cp) {   /* a character as UTF-8 (of the fonts' own: below U+10000) */
    if (cp < 0x80) add(b, "%c", cp);
    else if (cp < 0x800) add(b, "%c%c", 0xC0 | (cp >> 6), 0x80 | (cp & 63));
    else add(b, "%c%c%c", 0xE0 | (cp >> 12), 0x80 | ((cp >> 6) & 63), 0x80 | (cp & 63));
}
static void jstr(buf *b, const char *s) {   /* a JSON string literal */
    add(b, "\"");
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') add(b, "\\%c", c);
        else if (c < 0x20) add(b, "\\u%04x", c);
        else if (c < 0x80) add(b, "%c", c);
        else {   /* never half a character */
            int n = st_utf8_len(s);
            if (!n) continue;
            add(b, "%.*s", n, s);
            s += n - 1;
        }
    }
    add(b, "\"");
}

static bool write_all(const char *dir, const char *name, const char *data, size_t len, char *err, int errlen) {
    char path[1200];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "wb");
    bool ok = f && fwrite(data, 1, len, f) == len;
    if (f && fclose(f) != 0) ok = false;
    if (!ok) snprintf(err, (size_t)errlen, "cannot write %s", path);
    return ok;
}

/* where a sound goes in the cartridge: effects and tunes are made into WAV files, imported audio is copied */
/* a sound's file in the cartridge. small: a finished game, whose long audio is Ogg (a test run keeps the WAV: at once) */
static void sound_path(const st_project *p, int kind, int i, bool small, char *out, size_t cap) {
    char slug[48];
    if (kind == 2) { snprintf(out, cap, "sounds/%s.%s", p->audio[i].file, small && st_audio_as_ogg(p, i) ? "ogg" : "wav"); return; }
    st_slug(kind == 1 ? p->sfx[i].name : p->tune[i].name, "sound", slug, sizeof slug);
    snprintf(out, cap, "sounds/%s/%d-%s.wav", kind == 1 ? "fx" : "tunes", i + 1, slug);
}

static bool write_sound(const char *dir, const char *rel, const int16_t *pcm, int frames, char *err, int errlen) {
    size_t len;
    uint8_t *wav = st_wav_encode(pcm, frames, ST_SOUND_RATE, &len);
    if (!wav) { snprintf(err, (size_t)errlen, "out of memory"); return false; }
    bool ok = write_all(dir, rel, (const char *)wav, len, err, errlen);
    free(wav);
    return ok;
}

static bool copy_file(const char *from, const char *to, char *err, int errlen) {
    FILE *in = fopen(from, "rb"), *out = in ? fopen(to, "wb") : NULL;
    bool ok = in && out;
    char b[8192];
    size_t n;
    while (ok && (n = fread(b, 1, sizeof b, in)) > 0) ok = fwrite(b, 1, n, out) == n;
    if (in) fclose(in);
    if (out && fclose(out) != 0) ok = false;
    if (!ok) snprintf(err, (size_t)errlen, "cannot copy %s into the game", from);
    return ok;
}

/* every sound of the project, as WAV files in the cartridge */
static bool export_sounds(const st_project *p, const char *src, const char *dir, bool small, char *err, int errlen) {
    if (!p->nsfx && !p->naudio && !p->ntune) return true;
    char path[1300];
    const char *sub[3] = { "sounds", "sounds/fx", "sounds/tunes" };
    for (int k = 0; k < 3; k++) {
        snprintf(path, sizeof path, "%s/%s", dir, sub[k]);
        if (!kb_platform_mkdirs(path)) { snprintf(err, (size_t)errlen, "cannot create %s", path); return false; }
    }
    char rel[160];
    for (int i = 0; i < p->nsfx; i++) {
        int n = 0;
        int16_t *pcm = st_sfx_render(&p->sfx[i], &n);
        sound_path(p, 1, i, small, rel, sizeof rel);
        bool ok = pcm && write_sound(dir, rel, pcm, n, err, errlen);
        free(pcm);
        if (!ok) { if (!pcm) snprintf(err, (size_t)errlen, "out of memory"); return false; }
    }
    for (int i = 0; i < p->ntune; i++) {
        int n = 0;
        int16_t *pcm = st_tune_render(&p->tune[i], &n);
        sound_path(p, 3, i, small, rel, sizeof rel);
        bool ok = pcm && write_sound(dir, rel, pcm, n, err, errlen);
        free(pcm);
        if (!ok) { if (!pcm) snprintf(err, (size_t)errlen, "out of memory"); return false; }
    }
    for (int i = 0; i < p->naudio; i++) {
        if (!src) { snprintf(err, (size_t)errlen, "the audio \"%s\" needs the project's folder", p->audio[i].name); return false; }
        char from[1300];
        snprintf(from, sizeof from, "%s/sounds/%s.wav", src, p->audio[i].file);
        sound_path(p, 2, i, small, rel, sizeof rel);
        snprintf(path, sizeof path, "%s/%s", dir, rel);
        if (small && st_audio_as_ogg(p, i)) {
            int n = 0;
            size_t len = 0;
            int16_t *pcm = st_audio_read(src, &p->audio[i], &n);
            uint8_t *ogg = pcm && n > 0 ? st_ogg_encode(pcm, n, ST_SOUND_RATE, 40, &len) : NULL;
            free(pcm);
            bool ok = ogg && write_all(dir, rel, (const char *)ogg, len, err, errlen);
            if (!ogg) snprintf(err, (size_t)errlen, "cannot read the audio \"%s\"", p->audio[i].name);
            free(ogg);
            if (!ok) return false;
        } else if (p->audio[i].trim_start || p->audio[i].trim_end) {   /* trimmed: only the part used goes into the game */
            int n = 0;
            int16_t *pcm = st_audio_read(src, &p->audio[i], &n);
            bool ok = pcm && n > 0 && write_sound(dir, rel, pcm, n, err, errlen);
            free(pcm);
            if (!ok) { if (!pcm || !n) snprintf(err, (size_t)errlen, "cannot read the audio \"%s\"", p->audio[i].name); return false; }
        } else if (strcmp(from, path) && !copy_file(from, path, err, errlen)) return false;
    }
    return true;
}

/* ---- 3D maps */
static double tenths(int v) { return (double)v / 10.0; }
static double rad(int deg) { return (double)deg * 3.14159265358979 / 180.0; }

/* a thing's mesh in the cartridge ("" for none) */
static void thing_mesh(const st_project *p, int shape, int model, char *out, size_t cap) {
    if (shape >= 0 && shape < ST_SHAPE_COUNT) snprintf(out, cap, "meshes/shape-%s.obj", st_shape_ids[shape]);
    else if (model >= 0 && model < p->nmodel) snprintf(out, cap, "meshes/model-%d.obj", model + 1);
    else out[0] = 0;
}

static void materials3d_lua(buf *g, const st_project *p) {
    add(g, "  materials3d = {\n");
    for (int i = 0; i < p->nmat3; i++) {
        const st_mat3 *m = &p->mat3[i];
        int lo = m->lo < 0 ? 0 : m->lo > 4 ? 4 : m->lo, hi = m->hi < 0 ? 0 : m->hi > 4 ? 4 : m->hi;
        if (lo > hi) { int t = lo; lo = hi; hi = t; }
        add(g, "    { ");
        switch (m->kind) {
        case ST_MAT_COLOUR: add(g, "color = %d", hi); break;
        case ST_MAT_GLOW: add(g, "colors = { 1, 4 }, lut = { %d, %d, %d }", lo, hi, hi); break;
        case ST_MAT_TOON: add(g, "colors = { 1, 4 }, lut = { %d, %d, %d }", lo, (lo + hi + 1) / 2, hi); break;
        case ST_MAT_TEXTURE:
            if (m->sprite >= 0 && m->sprite < p->nspr) add(g, "colors = { 1, 4 }, texture = \"meshes/tex-%d.png\", steps = %d, floor = %d", i + 1,
                                                           m->steps < 0 ? 0 : m->steps > 8 ? 8 : m->steps, m->floor < 0 ? 0 : m->floor > 4 ? 4 : m->floor);
            else add(g, "colors = { 1, 4 }");
            break;
        default: add(g, "colors = { %d, %d }", lo, hi); break;
        }
        add(g, ", flat = %s, dither = %s, unlit = %s, two_sided = %s },\n", m->flat ? "true" : "false",
            m->dither && m->kind != ST_MAT_TOON ? "true" : "false", m->unlit ? "true" : "false", m->two_sided ? "true" : "false");
    }
    add(g, "  },\n");
}

static const char LETTERS[] = "abcdefghijklmnopqrstuvwxyzABCDEF";   /* a material, in the game's rows of blocks and ground */
static void world_lua(buf *g, const st_project *p, int mi) {
    const st_world *w = p->map[mi].w3;
    add(g, ",\n      w3 = { w = %d, d = %d, h = %d,\n        blocks = {", w->w, w->d, w->h);
    char *row = malloc((size_t)w->w + 1);
    if (!row) { g->bad = true; return; }
        for (int y = 0; y < w->h; y++)
        for (int z = 0; z < w->d; z++) {
            for (int x = 0; x < w->w; x++) {
                uint8_t v = st_world_get(w, x, y, z);
                row[x] = v ? LETTERS[(v - 1) & 31] : '.';
            }
            row[w->w] = 0;
            add(g, "%s\"%s\",", (y * w->d + z) % 4 ? " " : "\n          ", row);
        }
    add(g, "\n        },");
    if (w->gh) {   /* the shaped ground: corner heights (tenths) and the cells' materials */
        add(g, "\n        ground = {");
        for (int z = 0; z <= w->d; z++) {
            add(g, "\n          \"");
            for (int x = 0; x <= w->w; x++) add(g, "%s%d", x ? "," : "", w->gh[z * (w->w + 1) + x]);
            add(g, "\",");
        }
        add(g, "\n        },\n        ground_cells = {");
        for (int z = 0; z < w->d; z++) {
            for (int x = 0; x < w->w; x++) {
                uint8_t v = st_world_ground_cell(w, x, z);
                row[x] = v ? LETTERS[(v - 1) & 31] : '.';
            }
            row[w->w] = 0;
            add(g, "%s\"%s\",", z % 4 ? " " : "\n          ", row);
        }
        add(g, "\n        },");
    }
    free(row);
    add(g, "\n        chunks = {");
    for (int mat = 0; mat < p->nmat3; mat++)
        for (int cz = 0; cz * ST_W3_CHUNK < w->d; cz++)
            for (int cx = 0; cx * ST_W3_CHUNK < w->w; cx++) {
                for (int g3 = 0; g3 < 2; g3++) {   /* blocks, then the ground */
                    kb3d_mesh *m = g3 ? st_ground_mesh(w, mat, cx, cz) : st_world_mesh(w, mat, cx, cz);
                    if (!m) continue;
                    kb3d_mesh_free(m);
                    add(g, " { file = \"meshes/%s%d-%d-%d-%d.obj\", mat = %d, x = %d, z = %d },", g3 ? "ground" : "map", mi + 1, mat + 1, cx, cz,
                        mat + 1, cx * ST_W3_CHUNK, cz * ST_W3_CHUNK);
                }
            }
    add(g, " },\n        things = {\n");
    for (int i = 0; i < w->nthing; i++) {
        const st_thing *t = &w->thing[i];
        char mesh[64];
        thing_mesh(p, t->shape, t->model, mesh, sizeof mesh);
        add(g, "          { name = ");
        lstr(g, t->name);
        if (t->role != ST_ROLE_TRIGGER && mesh[0]) add(g, ", mesh = \"%s\"", mesh);
        add(g, ", mat = %d, x = %.2f, y = %.2f, z = %.2f, turn = %.4f, size = %.2f, role = \"%s\", value = %d, spin = %s, solid = %s, text = ",
            t->mat >= 0 && t->mat < p->nmat3 ? t->mat + 1 : 1, tenths(t->x), tenths(t->y), tenths(t->z), rad(t->turn), (double)t->size / 100.0,
            st_role_ids[t->role >= 0 && t->role < ST_ROLE_COUNT ? t->role : 0], t->value, t->spin ? "true" : "false", t->solid ? "true" : "false");
        lstr(g, t->text);
        add(g, " },\n");
    }
    char pmesh[64];
    thing_mesh(p, w->player_shape, w->player_model, pmesh, sizeof pmesh);
    add(g, "        },\n        start = { %.2f, %.2f, %.2f, %.4f },\n", tenths(w->spawn_x), tenths(w->spawn_y), tenths(w->spawn_z), rad(w->spawn_turn));
    add(g, "        sky = { kind = \"%s\", top = %d, low = %d, ground = %d, sun = %s, clouds = %d, cloud = %d, cloud_speed = %d },\n", st_sky_ids[w->sky >= 0 && w->sky < ST_SKY_COUNT ? w->sky : 0],
        w->sky_top, w->sky_low, w->ground, w->sun ? "true" : "false", w->clouds, w->cloud, w->cloud_speed);
    add(g, "        fog = { %d, %d },\n        light = { turn = %.4f, up = %.4f, ambient = %.2f },\n", w->fog_near,
        w->fog_far > w->fog_near ? w->fog_far : 0, rad(w->light_turn), rad(w->light_up), (double)w->ambient / 100.0);
    add(g, "        camera = { kind = \"%s\", dist = %.2f, height = %.2f, fov = %d, x = %.2f, y = %.2f, z = %.2f },\n",
        st_cam_ids[w->camera >= 0 && w->camera < ST_CAM_COUNT ? w->camera : 0], tenths(w->cam_dist), tenths(w->cam_height), w->cam_fov,
        tenths(w->cam_x), tenths(w->cam_y), tenths(w->cam_z));
    add(g, "        player = { %s%s%s mat = %d, size = %.2f, speed = %.2f, jump = %.2f, gravity = %.2f", pmesh[0] ? "mesh = \"" : "", pmesh,
        pmesh[0] ? "\"," : "", w->player_mat >= 0 && w->player_mat < p->nmat3 ? w->player_mat + 1 : (p->nmat3 >= 6 ? 6 : 1),
        (double)w->player_size / 100.0, tenths(w->speed), tenths(w->jump), tenths(w->gravity));
    if (w->drive) {
        add(g, ", drive = true, accel = %.2f", tenths(w->accel));
        if (w->road_mat >= 0 && w->road_mat < p->nmat3) add(g, ", road = \"%c\"", LETTERS[w->road_mat & 31]);
    }
    add(g, " } }");
}

/* meshes/: each 3D map's blocks (a mesh per material and 16 × 16 columns), the shapes and models things use (as the
 * Studio fits them), the materials' textures, and world3d.lua */
static bool export_3d(const st_project *p, const char *dir, char *err, int errlen) {
    bool any = false;
    for (int i = 0; i < p->nmap; i++) any = any || p->map[i].w3;
    if (!any) return true;
    char path[1200];
    snprintf(path, sizeof path, "%s/meshes", dir);
    if (!kb_platform_mkdirs(path)) { snprintf(err, (size_t)errlen, "cannot create %s", path); return false; }
    if (!write_all(dir, "world3d.lua", (const char *)KBS_WORLD3D, sizeof KBS_WORLD3D - 1, err, errlen)) return false;
    bool used_shape[ST_SHAPE_COUNT] = { false }, used_model[ST_MAX_MODELS] = { false };
    for (int i = 0; i < p->nmap; i++) {
        const st_world *w = p->map[i].w3;
        if (!w) continue;
        if (w->player_shape >= 0 && w->player_shape < ST_SHAPE_COUNT) used_shape[w->player_shape] = true;
        else if (w->player_model >= 0 && w->player_model < p->nmodel) used_model[w->player_model] = true;
        for (int k = 0; k < w->nthing; k++) {
            const st_thing *t = &w->thing[k];
            if (t->role == ST_ROLE_TRIGGER) continue;
            if (t->shape >= 0 && t->shape < ST_SHAPE_COUNT) used_shape[t->shape] = true;
            else if (t->model >= 0 && t->model < p->nmodel) used_model[t->model] = true;
        }
        for (int mat = 0; mat < p->nmat3; mat++)
            for (int cz = 0; cz * ST_W3_CHUNK < w->d; cz++)
                for (int g3 = 0; g3 < 2 * ((w->w + ST_W3_CHUNK - 1) / ST_W3_CHUNK); g3++) {   /* blocks, then the ground, along the row */
                    int cx = g3 / 2;
                    kb3d_mesh *m = g3 % 2 ? st_ground_mesh(w, mat, cx, cz) : st_world_mesh(w, mat, cx, cz);
                    if (!m) continue;
                    char name[96], note[160];
                    snprintf(name, sizeof name, "meshes/%s%d-%d-%d-%d.obj", g3 % 2 ? "ground" : "map", i + 1, mat + 1, cx, cz);
                    snprintf(note, sizeof note, "map %d, material %d, columns %d-%d across and %d-%d deep", i + 1, mat + 1, cx * ST_W3_CHUNK,
                             cx * ST_W3_CHUNK + ST_W3_CHUNK - 1, cz * ST_W3_CHUNK, cz * ST_W3_CHUNK + ST_W3_CHUNK - 1);
                    char *obj = st_mesh_obj(m, note);
                    kb3d_mesh_free(m);
                    bool ok = obj && write_all(dir, name, obj, strlen(obj), err, errlen);
                    if (!obj) snprintf(err, (size_t)errlen, "out of memory");
                    free(obj);
                    if (!ok) return false;
                }
    }
    for (int s = 0; s < ST_SHAPE_COUNT; s++) {
        if (!used_shape[s]) continue;
        kb3d_mesh *m = st_shape_mesh(s);
        char name[96];
        snprintf(name, sizeof name, "meshes/shape-%s.obj", st_shape_ids[s]);
        char *obj = m ? st_mesh_obj(m, st_shape_names[s]) : NULL;
        kb3d_mesh_free(m);
        bool ok = obj && write_all(dir, name, obj, strlen(obj), err, errlen);
        if (!obj) snprintf(err, (size_t)errlen, "out of memory");
        free(obj);
        if (!ok) return false;
    }
    for (int k = 0; k < p->nmodel; k++) {
        if (!used_model[k]) continue;
        char e2[200], name[96];
        kb3d_mesh *m = st_model_mesh(&p->model[k], e2, sizeof e2);
        if (!m) { snprintf(err, (size_t)errlen, "The model \"%s\" cannot be read: %s", p->model[k].name, e2); return false; }
        snprintf(name, sizeof name, "meshes/model-%d.obj", k + 1);
        char *obj = st_mesh_obj(m, p->model[k].name);
        kb3d_mesh_free(m);
        bool ok = obj && write_all(dir, name, obj, strlen(obj), err, errlen);
        if (!obj) snprintf(err, (size_t)errlen, "out of memory");
        free(obj);
        if (!ok) return false;
    }
    for (int i = 0; i < p->nmat3; i++) {   /* textures: the sprite's first frame, its slots as the PNG's colours (5: see-through) */
        const st_mat3 *m = &p->mat3[i];
        if (m->kind != ST_MAT_TEXTURE || m->sprite < 0 || m->sprite >= p->nspr) continue;
        const st_sprite *sp = &p->spr[m->sprite];
        uint8_t *idx = malloc((size_t)sp->w * (size_t)sp->h);
        if (!idx) { snprintf(err, (size_t)errlen, "out of memory"); return false; }
        for (int k = 0; k < sp->w * sp->h; k++) idx[k] = sp->px[k] < 5 ? sp->px[k] : 5;
        const st_palette *pl = &p->pal[sp->pal >= 0 && sp->pal < p->npal ? sp->pal : 0];
        uint32_t pal[6] = { pl->c[0], pl->c[1], pl->c[2], pl->c[3], pl->c[4], 0 };
        size_t plen = 0;
        uint8_t *png = kb_png_encode_indexed(idx, sp->w, sp->h, pal, 6, 5, &plen);
        free(idx);
        char name[64];
        snprintf(name, sizeof name, "meshes/tex-%d.png", i + 1);
        bool ok = png && write_all(dir, name, (const char *)png, plen, err, errlen);
        if (!png) snprintf(err, (size_t)errlen, "cannot make a texture");
        free(png);
        if (!ok) return false;
    }
    return true;
}

static void music_field(buf *g, const st_project *p, const char *name) {
    if (name[0] && st_project_sound_kind(p, name, NULL)) { add(g, ", music = "); lstr(g, name); }
}

static bool version_ok(const char *v) {   /* 1.2.3 */
    int parts = 0;
    while (*v) {
        if (!isdigit((unsigned char)*v)) return false;
        int digits = 0;
        while (isdigit((unsigned char)*v)) { v++; digits++; }
        parts++;
        if (digits > 4) return false;
        if (*v == '.' && v[1]) v++;
        else if (*v) return false;
    }
    return parts == 3;
}

/* can the console's JSON reader, which has room for less than the Studio's, read the file? */
static bool console_reads(const char *path) {
    char *text = malloc((size_t)KB_JSON_MAX_INPUT + 1);
    FILE *f = text ? fopen(path, "rb") : NULL;
    size_t n = f ? fread(text, 1, (size_t)KB_JSON_MAX_INPUT + 1, f) : 0;
    if (f) fclose(f);
    bool ok = false;
    if (n > 0 && n <= KB_JSON_MAX_INPUT) {
        kb_json_doc doc;
        ok = kb_json_parse(text, n, &doc);
        kb_json_free(&doc);
    }
    free(text);
    return ok;
}

/* a name as the console takes it: at most cap - 1 bytes, cut at a whole character, no control characters; true when cut */
static bool manifest_text(const char *text, const char *none, char *out, size_t cap) {
    size_t n = 0, len = strlen(text);
    if (len >= cap) {
        len = cap - 1;
        while (len > 0 && ((unsigned char)text[len] & 0xC0) == 0x80) len--;   /* text[len] starts a character */
    }
    for (size_t i = 0; i < len; i++) if ((unsigned char)text[i] >= 0x20) out[n++] = text[i];
    out[n] = 0;
    if (!n) snprintf(out, cap, "%s", none);
    return text[len] != 0;
}

bool st_project_export(const st_project *p, const char *src, const char *dir, bool debug, char *notes, int noteslen, char *err, int errlen) {
    if (notes && noteslen) notes[0] = 0;
    for (int i = 0; i < p->nspr; i++)      /* (from a project made before the Studio kept to this) */
        if (p->spr[i].w > ST_SPRITE_DRAWN || p->spr[i].h > ST_SPRITE_DRAWN) {
            snprintf(err, (size_t)errlen, "The sprite \"%s\" is %d×%d pixels: the console draws sprites of up to %d×%d. Make it smaller on the Art tab, or make two of it",
                     p->spr[i].name, p->spr[i].w, p->spr[i].h, ST_SPRITE_DRAWN, ST_SPRITE_DRAWN);
            return false;
        }
    for (int i = 0; i < p->nsong; i++) {   /* a song that cannot play stops the export, with what to fix */
        char why[300];
        st_song_problems(p, &p->song[i], why, sizeof why);
        if (why[0]) { snprintf(err, (size_t)errlen, "%s", why); return false; }
    }
    if (!st_project_save(p, dir, err, errlen)) return false;
    /* the project's files the game does not read (it has all of it in game.lua) are left out when they are more than the
     * console's check takes: it would refuse the game for them */
    for (int i = -1; i < p->nmap; i++) {
        char file[48], path[1400];
        if (i >= 0) st_map_file_name(p, i, file, sizeof file);
        if (i >= 0) snprintf(path, sizeof path, "%s/maps/%s.json", dir, file);
        else snprintf(path, sizeof path, "%s/project.json", dir);
        if (!console_reads(path)) remove(path);
    }
    /* ---- manifest: a valid id, version and developer whatever was typed */
    char id[64] = { 0 };
    int n = 0;
    for (const char *c = p->id; *c && n < 63; c++) {
        char ch = (char)tolower((unsigned char)*c);
        if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '.' || ch == '-' || ch == '_') id[n++] = ch;
    }
    if (!n) snprintf(id, sizeof id, "studio.game");
    const char *version = version_ok(p->version) ? p->version : "1.0.0";
    char cart_name[40], developer[40];   /* the longest the console takes */
    bool cut = manifest_text(p->name, "My Game", cart_name, sizeof cart_name) | manifest_text(p->developer, "Unknown", developer, sizeof developer);
    if (notes && noteslen) {
        char t[300] = "";
        if (strcmp(id, p->id)) snprintf(t + strlen(t), sizeof t - strlen(t), "ID used: %s. ", id);
        if (strcmp(version, p->version)) snprintf(t + strlen(t), sizeof t - strlen(t), "Version used: 1.0.0 (versions look like 1.2.3). ");
        if (cut) snprintf(t + strlen(t), sizeof t - strlen(t), "The name and developer are shown up to 39 letters long. ");
        snprintf(notes, (size_t)noteslen, "%s", t);
    }
    int start_pal = p->nmap ? p->map[0].pal : 0;
    if (start_pal < 0 || start_pal >= p->npal) start_pal = 0;
    buf m = { 0 };
    add(&m, "{\n  \"kirabako\": 1,\n  \"id\": ");
    jstr(&m, id);
    add(&m, ",\n  \"name\": ");
    jstr(&m, cart_name);
    add(&m, ",\n  \"developer\": ");
    jstr(&m, developer);
    add(&m, ",\n  \"version\": \"%s\",\n  \"description\": ", version);
    {   /* the console shows up to 255 bytes; cut at a whole character */
        const char *about = p->description[0] ? p->description : "Made with Kirabako Studio.";
        char desc[ST_DESC_MAX];
        size_t n2 = strlen(about);
        if (n2 > ST_DESC_MAX - 1) {
            n2 = ST_DESC_MAX - 1;
            while (n2 > 0 && ((unsigned char)about[n2] & 0xC0) == 0x80) n2--;   /* about[n2] starts a character */
        }
        memcpy(desc, about, n2);
        desc[n2] = 0;
        jstr(&m, desc);
    }
    add(&m, ",\n  \"type\": \"%s\",\n  \"runtime\": \"lua\",\n  \"entry\": \"main.lua\",\n  \"engine\": \"0.1.0\",\n"
            "  \"palette\": [", st_kind_ids[p->kind >= 0 && p->kind < ST_KIND_COUNT ? p->kind : 0]);
    for (int k = 0; k < 5; k++) add(&m, "%s\"#%06x\"", k ? ", " : "", (unsigned)(p->pal[start_pal].c[k] & 0xFFFFFF));
    add(&m, "],\n  \"controls\": [\"UP\", \"DOWN\", \"LEFT\", \"RIGHT\", \"A\", \"B\", \"START\"],\n  \"audio\": true%s\n}\n",
        p->has_icon ? ",\n  \"icon\": \"icon.png\"" : "");
    bool ok = !m.bad && write_all(dir, "manifest.json", m.s, m.n, err, errlen);
    free(m.s);
    if (!ok) return false;
    if (!write_all(dir, "main.lua", (const char *)KBS_RUNTIME, sizeof KBS_RUNTIME - 1, err, errlen)) return false;
    if (p->has_icon) {   /* icon.png: 16 x 16, its slots as the PNG's colours 0-4 (5: see-through), in the icon's palette */
        int ip = p->icon_pal >= 0 && p->icon_pal < p->npal ? p->icon_pal : 0;
        uint8_t idx[ST_ICON * ST_ICON];
        for (int i = 0; i < ST_ICON * ST_ICON; i++) idx[i] = p->icon[i] < 5 ? p->icon[i] : 5;
        uint32_t pal[6] = { p->pal[ip].c[0], p->pal[ip].c[1], p->pal[ip].c[2], p->pal[ip].c[3], p->pal[ip].c[4], 0 };
        size_t plen = 0;
        uint8_t *png = kb_png_encode_indexed(idx, ST_ICON, ST_ICON, pal, 6, 5, &plen);
        bool wrote = png && write_all(dir, "icon.png", (const char *)png, plen, err, errlen);
        free(png);
        if (!wrote) { if (!png) snprintf(err, (size_t)errlen, "cannot make the icon"); return false; }
    }

    /* ---- game.lua */
    buf g = { 0 };
    add(&g, "-- Made by Kirabako Studio from the project \"%s\". The runtime is main.lua.\nreturn {\n  debug = %s,\n  start_map = 1,\n",
        "", debug ? "true" : "false");   /* (the project name is in manifest.json) */
    add(&g, "  palettes = {\n");
    for (int i = 0; i < p->npal; i++) {
        add(&g, "    { ");
        for (int k = 0; k < 5; k++) add(&g, "%s\"#%06x\"", k ? ", " : "", (unsigned)(p->pal[i].c[k] & 0xFFFFFF));
        add(&g, " },\n");
    }
    add(&g, "  },\n  sprites = {\n");
    for (int i = 0; i < p->nspr; i++) {
        const st_sprite *s = &p->spr[i];
        char file[48];
        st_sprite_file_name(p, i, file, sizeof file);
        add(&g, "    { name = ");
        lstr(&g, s->name);
        add(&g, ", file = \"sprites/%s.png\", w = %d, h = %d, frames = %d, ox = %d, oy = %d, hit = { %d, %d, %d, %d }, anims = {",
            file, s->w, s->h, s->nframes, s->ox, s->oy, s->hx, s->hy, s->hw, s->hh);
        for (int k = 0; k < s->nanims; k++) {
            const st_anim *a = &s->anims[k];
            add(&g, " [");
            lstr(&g, a->name);
            add(&g, "] = { first = %d, count = %d, fps = %d, loop = %s },", a->first, a->count, a->fps, a->loop ? "true" : "false");
        }
        add(&g, " } },\n");
    }
    add(&g, "  },\n  tilesets = {\n");
    for (int i = 0; i < p->nts; i++) {
        const st_tileset *t = &p->ts[i];
        char file[48];
        st_tileset_file_name(p, i, file, sizeof file);
        add(&g, "    { name = ");
        lstr(&g, t->name);
        add(&g, ", file = \"tilesets/%s.png\", size = %d, solid = {", file, t->size);
        for (int k = 0; k < t->ntiles; k++)
            if (t->solid[k]) add(&g, " [%d] = true,", k);
        add(&g, " }, flags = {");
        for (int k = 0; k < t->ntiles; k++) {
            if (!t->flags[k]) continue;
            add(&g, " [%d] = {", k);
            for (int bit = 0; bit < 32; bit++) {
                const char *nm = (t->flags[k] >> bit) & 1u ? st_flag_name(p, bit) : NULL;
                if (!nm) continue;
                add(&g, " [");
                lstr(&g, nm);
                add(&g, "] = true,");
            }
            add(&g, " },");
        }
        add(&g, " }");
        if (t->nanims) {   /* animated tiles: { first tile, tiles wide, frames a second, { each frame's first tile } } */
            add(&g, ", anims = {");
            for (int k = 0; k < t->nanims; k++) {
                const st_tanim *a = &t->anim[k];
                add(&g, " { %d, %d, %d, {", a->frame[0], a->width, a->fps);
                for (int f = 0; f < a->nframes; f++) add(&g, "%s%d", f ? ", " : " ", a->frame[f]);
                add(&g, " } },");
            }
            add(&g, " }");
        }
        add(&g, " },\n");
    }
    add(&g, "  },\n  maps = {\n");
    for (int i = 0; i < p->nmap; i++) {
        const st_map *mp = &p->map[i];
        add(&g, "    { name = ");
        lstr(&g, mp->name);
        add(&g, ", w = %d, h = %d, tileset = %d, pal = %d, bg = %d, show_name = %s", mp->w, mp->h, mp->tileset + 1, mp->pal + 1, mp->bg,
            mp->show_name ? "true" : "false");
        music_field(&g, p, mp->music);
        if (mp->trans > ST_TRANS_NONE && mp->trans < ST_TRANS_COUNT)   /* how the screen changes as the game comes here */
            add(&g, ", transition = \"%s\", trans_colour = %d, trans_frames = %d", st_trans_ids[mp->trans], mp->trans_colour < 0 || mp->trans_colour > 4 ? 0 : mp->trans_colour,
                (mp->trans_time < 1 ? 4 : mp->trans_time) * 6);
        if (mp->nback && !mp->w3) {   /* moving backgrounds, the furthest first */
            add(&g, ",\n      backs = {");
            for (int k = 0; k < mp->nback; k++) {
                const st_back *q = &mp->back[k];
                if (q->sprite < 0 || q->sprite >= p->nspr) continue;
                add(&g, "\n        { sprite = %d, x = %d, y = %d, mx = %d, my = %d, dx = %d, dy = %d, rx = %s, ry = %s, front = %s", q->sprite + 1, q->x, q->y,
                    q->move_x, q->move_y, q->drift_x, q->drift_y, q->rep_x ? "true" : "false", q->rep_y ? "true" : "false", q->front ? "true" : "false");
                const st_sprite *qs = &p->spr[q->sprite];
                if (qs->nanims > 0 && qs->anims[0].count > 1) add(&g, ", anim = { %d, %d, %d }", qs->anims[0].first, qs->anims[0].count, qs->anims[0].fps);
                add(&g, " },");
            }
            add(&g, " }");
        }
        if (mp->narea && !mp->w3) {   /* named places, in cells */
            add(&g, ",\n      areas = {");
            for (int k = 0; k < mp->narea; k++) {
                add(&g, " { name = ");
                lstr(&g, mp->area[k].name);
                add(&g, ", %d, %d, %d, %d },", mp->area[k].x, mp->area[k].y, mp->area[k].w, mp->area[k].h);
            }
            add(&g, " }");
        }
        if (mp->weather[0] && st_project_find_pfx(p, mp->weather) >= 0) {
            add(&g, ", weather = ");
            lstr(&g, mp->weather);
        }
        int msi = mp->script[0] ? st_project_find_script(p, mp->script) : -1;
        if (msi >= 0) {
            char file[48];
            st_script_file_name(p, msi, file, sizeof file);
            add(&g, ", script = \"scripts/%s.lua\"", file);
        }
        add(&g, ",\n      layers = {\n");
        for (int l = 0; l < (mp->w3 ? 0 : ST_LAYERS); l++) {   /* (a 3D map has no tiles) */
            add(&g, "        [\"%s\"] = {\n", st_layer_names[l]);
            for (int y = 0; y < mp->h; y++) {
                add(&g, "          \"");
                for (int x = 0; x < mp->w; x++) add(&g, "%s%u", x ? "," : "", (unsigned)mp->cells[l][(size_t)y * (size_t)mp->w + (size_t)x]);
                add(&g, "\",\n");
            }
            add(&g, "        },\n");
        }
        add(&g, "      },\n      objects = {");
        for (int k = 0; k < mp->ninst; k++) add(&g, " { %d, %d, %d },", mp->inst[k].type + 1, mp->inst[k].x, mp->inst[k].y);
        add(&g, " }");
        if (mp->w3) world_lua(&g, p, i);
        add(&g, " },\n");
    }
    add(&g, "  },\n");
    if (p->nmat3) materials3d_lua(&g, p);
    add(&g, "  types = {\n");
    for (int i = 0; i < p->nobj; i++) {
        const st_objtype *o = &p->obj[i];
        add(&g, "    { name = ");
        lstr(&g, o->name);
        char spr[16];
        if (o->sprite >= 0 && o->sprite < p->nspr) snprintf(spr, sizeof spr, "%d", o->sprite + 1);
        else snprintf(spr, sizeof spr, "nil");
        add(&g, ", behaviour = \"%s\", sprite = %s, speed = %d, jump = %d, gravity = %d, value = %d, range = %d, idle = ",
            st_behaviour_ids[o->behaviour], spr, o->speed, o->jump, o->gravity, o->value, o->range);
        lstr(&g, o->anim_idle);
        add(&g, ", move = ");
        lstr(&g, o->anim_move);
        int si = o->script[0] ? st_project_find_script(p, o->script) : -1;
        if (si >= 0) {
            char file[48];
            st_script_file_name(p, si, file, sizeof file);
            add(&g, ", script = \"scripts/%s.lua\"", file);
        }
        if (o->way) add(&g, ", way = %d", o->way);
        if (o->health > 1) add(&g, ", health = %d", o->health);
        add(&g, " },\n");
    }
    add(&g, "  },\n  flags = {\n");
    for (int i = 0; i < p->nflag; i++) {
        add(&g, "    { name = ");
        lstr(&g, p->flag[i].name);
        int si = st_project_find_script(p, p->flag[i].script);
        if (si >= 0) {
            char file[48];
            st_script_file_name(p, si, file, sizeof file);
            add(&g, ", script = \"scripts/%s.lua\"", file);
        }
        add(&g, " },\n");
    }
    add(&g, "  },\n  vars = {\n");
    for (int i = 0; i < p->nvar; i++) {
        add(&g, "    { name = ");
        lstr(&g, p->var[i].name);
        add(&g, ", value = %d, show = %s },\n", p->var[i].value, p->var[i].show ? "true" : "false");
    }
    add(&g, "  },\n");
    const st_card *cards[2] = { &p->title, &p->ending };
    for (int k = 0; k < 2; k++) {
        const st_card *c = cards[k];
        if (!c->on) continue;
        add(&g, "  %s = { title = ", k ? "ending" : "title");
        lstr(&g, c->title);
        add(&g, ", line = ");
        lstr(&g, c->line);
        add(&g, ", prompt = ");
        lstr(&g, c->prompt);
        if (c->sprite >= 0 && c->sprite < p->nspr) add(&g, ", sprite = %d, anim = ", c->sprite + 1);
        else add(&g, ", sprite = nil, anim = ");
        lstr(&g, c->anim);
        add(&g, ", scale = %d, size = %d, pal = %d, bg = %d, ink = %d, score = %s", c->scale, c->size, c->pal + 1, c->bg, c->ink,
            c->score ? "true" : "false");
        music_field(&g, p, c->music);
        if (c->trans > ST_TRANS_NONE)
            add(&g, ", transition = \"%s\", trans_colour = %d, trans_frames = %d", st_trans_ids[c->trans], c->trans_colour, c->trans_time * 6);
        if (k == 1 && c->scores) add(&g, ", scores = true");
        add(&g, " },\n");
    }
    /* dialogue: how it looks, the menus, the font, every dialogue by name */
    const st_look *lk = &p->look;
    add(&g, "  look = { font = \"%s\", box = \"%s\", bg = %d, border = %d, ink = %d, accent = %d, speed = %d, top = %s, blip = ",
        st_font_ids[lk->font], st_box_ids[lk->box], lk->bg, lk->border, lk->ink, lk->accent, lk->speed, lk->top ? "true" : "false");
    lstr(&g, lk->blip[0] && st_project_sound_kind(p, lk->blip, NULL) ? lk->blip : "");
    if (lk->box == ST_BOX_PICTURE && lk->box_sprite >= 0 && lk->box_sprite < p->nspr) add(&g, ", box_sprite = %d", lk->box_sprite + 1);
    const st_menus *mn = &p->menus;
    add(&g, " },\n  menus = { pause = %s, lives = %d, title_menu = %s, saves = %d, autosave = %s, items = {", mn->pause ? "true" : "false",
        mn->lives, mn->title_menu && p->title.on && mn->nitems > 0 ? "true" : "false", mn->saves, mn->autosave && mn->saves > 0 ? "true" : "false");
    for (int i = 0; i < mn->nitems; i++) {
        const st_title_item *it = &mn->item[i];
        if (it->kind == ST_ITEM_LUA) {   /* the line must be Lua the game can run */
            char lerr[256];
            int line = 0;
            if (!st_lua_check(it->lua, strlen(it->lua), "title menu", lerr, sizeof lerr, &line)) {
                snprintf(err, (size_t)errlen, "The title menu's item \"%s\" (Run Lua) is not valid Lua: %s", it->text, lerr);
                free(g.s);
                return false;
            }
        }
        add(&g, "\n    { text = ");
        lstr(&g, it->text);
        add(&g, ", kind = \"%s\", ref = ", st_item_ids[it->kind]);
        lstr(&g, it->kind == ST_ITEM_DIALOGUE && st_project_find_dialogue(p, it->ref) >= 0 ? it->ref : "");
        add(&g, ", lua = ");
        lstr(&g, it->kind == ST_ITEM_LUA ? it->lua : "");
        add(&g, " },");
    }
    add(&g, " } },\n");
    if (lk->font != ST_FONT_MONO) {
        add(&g, "  font = { file = \"fonts/%s.png\", cw = %d, ch = %d, adv = {", st_font_ids[lk->font], st_pfont_cell_w(lk->font),
            st_pfont_cell_h(lk->font));
        for (int i = 0; i < st_pfont_count(); i++) add(&g, "%s%d", i ? ", " : " ", st_pfont_advance(lk->font, st_pfont_char(i)));
        add(&g, " },\n    chars = \"");   /* the letters after the first 96 */
        for (int i = ST_FONT_CHARS; i < st_pfont_count(); i++) add_char(&g, st_pfont_char(i));
        add(&g, "\" },\n");
    }
    /* the player's settings and the languages */
    const st_options *op = &p->opt;
    if (op->on) {
#define YN(x) ((x) ? "true" : "false")
        add(&g, "  options = { controls = %s, contrast = %s, one_contrast = %s, speed = %s, calm = %s, text = %s, does = {", YN(op->controls),
            YN(op->contrast), YN(op->contrast_pal >= 0 && op->contrast_pal < p->npal), YN(op->speed), YN(op->calm), YN(op->text));
        for (int i = 0; i < ST_PAD_COUNT; i++) {
            if (!op->does[i][0]) continue;
            add(&g, " %s = ", st_pad_ids[i]);
            lstr(&g, op->does[i]);
            add(&g, ",");
        }
        add(&g, " } },\n");
        if (op->contrast) {
            add(&g, "  contrast = {");   /* each palette's high-contrast one */
            for (int i = 0; i < p->npal; i++) {
                uint32_t c[5];
                if (op->contrast_pal >= 0 && op->contrast_pal < p->npal) memcpy(c, p->pal[op->contrast_pal].c, sizeof c);
                else st_high_contrast(p->pal[i].c, c);
                add(&g, " { \"#%06x\", \"#%06x\", \"#%06x\", \"#%06x\", \"#%06x\" },", (unsigned)c[0] & 0xFFFFFF, (unsigned)c[1] & 0xFFFFFF,
                    (unsigned)c[2] & 0xFFFFFF, (unsigned)c[3] & 0xFFFFFF, (unsigned)c[4] & 0xFFFFFF);
            }
            add(&g, " },\n");
        }
#undef YN
    }
    if (p->nlang) {
        add(&g, "  langs = { base = ");
        lstr(&g, p->lang_name);
        add(&g, ", ask = %s,\n", p->lang_ask ? "true" : "false");
        for (int i = 0; i < p->nlang; i++) {
            add(&g, "    { name = ");
            lstr(&g, p->lang[i].name);
            add(&g, ", words = {\n");
            for (int k = 0; k < p->lang[i].n; k++) {
                add(&g, "      [");
                lstr(&g, p->lang[i].tr[k].src);
                add(&g, "] = ");
                lstr(&g, p->lang[i].tr[k].text);
                add(&g, ",\n");
            }
            add(&g, "    } },\n");
        }
        add(&g, "  },\n");
    }
    add(&g, "  dialogues = {\n");
    for (int i = 0; i < p->ndlg; i++) {
        const st_dialogue *d = &p->dlg[i];
        add(&g, "    [");
        lstr(&g, d->name);
        add(&g, "] = { name = ");
        lstr(&g, d->name);
        add(&g, ", lines = {\n");
        for (int k = 0; k < d->nlines; k++) {
            const st_dlg_line *ln = &d->line[k];
            add(&g, "      { who = ");
            lstr(&g, ln->who);
            if (ln->portrait >= 0 && ln->portrait < p->nspr) add(&g, ", portrait = %d", ln->portrait + 1);
            add(&g, ", text = ");
            lstr(&g, ln->text);
            add(&g, " },\n");
        }
        add(&g, "    }, choices = {");
        for (int k = 0; k < d->nchoices; k++) {
            const st_dlg_choice *c = &d->choice[k];
            add(&g, "\n      { text = ");
            lstr(&g, c->text);
            add(&g, ", next = ");
            lstr(&g, st_project_find_dialogue(p, c->next) >= 0 ? c->next : "");
            add(&g, ", var = ");
            lstr(&g, c->var[0] && (st_project_find_var(p, c->var) >= 0 || !strcmp(c->var, "score")) ? c->var : "");
            add(&g, ", value = %d },", c->value);
        }
        add(&g, " } },\n");
    }
    add(&g, "  },\n");
    add(&g, "  sounds = {\n");   /* every sound by name: its WAV file */
    for (int kind = 1; kind <= 3; kind++) {
        int count = kind == 1 ? p->nsfx : kind == 2 ? p->naudio : p->ntune;
        for (int i = 0; i < count; i++) {
            char rel[160];
            sound_path(p, kind, i, !debug, rel, sizeof rel);
            add(&g, "    [");
            lstr(&g, kind == 1 ? p->sfx[i].name : kind == 2 ? p->audio[i].name : p->tune[i].name);
            add(&g, "] = \"%s\",\n", rel);
        }
    }
    add(&g, "  },\n  loops = {\n");   /* audio that loops one part: seconds from the start of the sound */
    for (int i = 0; i < p->naudio; i++) {
        const st_audio *au = &p->audio[i];
        if (au->loop_end <= au->loop_start) continue;
        add(&g, "    [");
        lstr(&g, au->name);
        add(&g, "] = { %.5f, %.5f },\n", (double)au->loop_start / ST_SOUND_RATE, (double)au->loop_end / ST_SOUND_RATE);
    }
    add(&g, "  },\n  songs = {\n");   /* songs by name: the engine plays their notes (kb.song) */
    for (int i = 0; i < p->nsong; i++) {
        char file[48];
        st_song_file_name(p, i, file, sizeof file);
        add(&g, "    [");
        lstr(&g, p->song[i].name);
        add(&g, "] = \"songs/%s.json\",\n", file);
    }
    add(&g, "  },\n  cutscenes = {\n");   /* keys' times in tenths (the Studio's sums), length and cues in frames; map pixels */
    for (int i = 0; i < p->nscene; i++) {
        const st_scene *sc = &p->scene[i];
        add(&g, "    [");
        lstr(&g, sc->name);
        add(&g, "] = { map = %d, length = %d, bars = %s, skip = %s, hide_hud = %s,\n      camera = {", sc->map >= 0 && sc->map < p->nmap ? sc->map + 1 : 0,
            st_scene_end(sc) * 6, sc->bars ? "true" : "false", sc->skip ? "true" : "false", sc->hide_hud ? "true" : "false");
        for (int k = 0; k < sc->ncam; k++)
            add(&g, " { %d, %d, %d%s },", sc->cam[k].t, sc->cam[k].x, sc->cam[k].y, sc->cam[k].smooth ? ", true" : "");
        add(&g, " },\n      objects = {");
        for (int a = 0; a < sc->nact; a++) {
            if (sc->act[a].obj < 0 || sc->act[a].obj >= p->nobj || !sc->act[a].nkeys) continue;
            add(&g, " { type = %d, keys = {", sc->act[a].obj + 1);
            for (int k = 0; k < sc->act[a].nkeys; k++)
                add(&g, " { %d, %d, %d%s },", sc->act[a].key[k].t, sc->act[a].key[k].x, sc->act[a].key[k].y, sc->act[a].key[k].smooth ? ", true" : "");
            add(&g, " } },");
        }
        add(&g, " },\n      cues = {\n");
        for (int c = 0; c < sc->ncue; c++) {
            const st_cue *q = &sc->cue[c];
            add(&g, "        { t = %d, kind = \"%s\", ref = ", q->t * 6, st_cue_ids[q->kind]);
            lstr(&g, q->ref);
            add(&g, ", text = ");
            lstr(&g, q->text);
            add(&g, ", a = %d, b = %d },\n", q->a, q->b);
        }
        add(&g, "      } },\n");
    }
    if (p->hud.custom) {   /* the project's own HUD (else the game draws the automatic one) */
        add(&g, "  },\n  hud = {\n");
        for (int i = 0; i < p->hud.n; i++) {
            const st_hud *h = &p->hud.item[i];
            add(&g, "    { name = ");
            lstr(&g, h->name);
            add(&g, ", kind = \"%s\", x = %d, y = %d, w = %d, h = %d, text = ", st_hud_kind_ids[h->kind], h->x, h->y, h->w, h->h);
            lstr(&g, h->text);
            add(&g, ", value = \"%s\", var = ", st_hud_value_ids[h->value]);
            lstr(&g, h->var);
            add(&g, ", max = %d, digits = %d, clock = %s, spacing = %d, ink = %d, back = %d, edge = %d, game_font = %s, scale = %d", h->max,
                h->digits, h->clock ? "true" : "false", h->spacing, h->ink, h->back, h->edge, h->game_font ? "true" : "false", h->scale);
            if (h->sprite >= 0 && h->sprite < p->nspr) add(&g, ", sprite = %d", h->sprite + 1);
            if (h->sprite2 >= 0 && h->sprite2 < p->nspr) add(&g, ", sprite2 = %d", h->sprite2 + 1);
            if (h->cond_var[0]) {
                add(&g, ", cond = { var = ");
                lstr(&g, h->cond_var);
                add(&g, ", op = \"%s\", value = %d }", st_op_ids[h->cond_op], h->cond_val);
            }
            add(&g, " },\n");
        }
    }
    add(&g, "  },\n  particles = {\n");   /* particle effects: the engine's settings (per tick), as the designer previews them */
    for (int i = 0; i < p->npfx; i++) {
        const st_pfx *f = &p->pfx[i];
        kb_particle_cfg c = st_pfx_cfg(f);
        add(&g, "    [");
        lstr(&g, f->name);
        add(&g, "] = { kind = \"%s\", count = %d, rate = %d, ticks = %d,\n      cfg = { angle = %.6f, spread = %.6f, speed_min = %.6f, "
                "speed_max = %.6f, gravity = %.6f, drag = %.6f, life_min = %d, life_max = %d, size = %d, jitter = %.1f, colors = {",
            st_pfx_kind_ids[f->kind], f->count, f->rate, f->kind == ST_PFX_STREAM ? f->duration * 6 : 0, (double)c.angle, (double)c.spread,
            (double)c.speed_min, (double)c.speed_max, (double)c.gravity, (double)c.drag, c.life_min, c.life_max, c.size, (double)c.jitter);
        for (int k = 0; k < c.ncolors; k++) add(&g, "%s%d", k ? ", " : " ", c.colors[k]);
        add(&g, " } }");
        if (f->sprite >= 0 && f->sprite < p->nspr) add(&g, ", sprite = %d", f->sprite + 1);
        add(&g, " },\n");
    }
    add(&g, "  },\n  events = %s,\n}\n", p->nev ? "true" : "false");
    if (g.bad) { free(g.s); snprintf(err, (size_t)errlen, "out of memory"); return false; }
    ok = write_all(dir, "game.lua", g.s, g.n, err, errlen);
    free(g.s);
    if (!ok || !export_sounds(p, src, dir, !debug, err, errlen) || !export_3d(p, dir, err, errlen)) return false;
    if (lk->font != ST_FONT_MONO) {   /* fonts/<id>.png: the characters, ink in slot 4 (the game recolours it) */
        char fdir[1100];
        snprintf(fdir, sizeof fdir, "%s/fonts", dir);
        if (!kb_platform_mkdirs(fdir)) { snprintf(err, (size_t)errlen, "cannot create %s", fdir); return false; }
        int fw = 0, fh = 0;
        uint8_t *sheet = st_pfont_sheet(lk->font, 4, &fw, &fh);
        if (!sheet) { snprintf(err, (size_t)errlen, "out of memory"); return false; }
        for (int i = 0; i < fw * fh; i++) if (sheet[i] > 4) sheet[i] = 5;
        const st_palette *fp = &p->pal[0];
        uint32_t fpal[6] = { fp->c[0], fp->c[1], fp->c[2], fp->c[3], fp->c[4], 0 };
        size_t plen = 0;
        uint8_t *png = kb_png_encode_indexed(sheet, fw, fh, fpal, 6, 5, &plen);
        free(sheet);
        char name[64];
        snprintf(name, sizeof name, "fonts/%s.png", st_font_ids[lk->font]);
        bool wrote = png && write_all(dir, name, (const char *)png, plen, err, errlen);
        free(png);
        if (!wrote) { if (!png) snprintf(err, (size_t)errlen, "cannot make the font picture"); return false; }
    }
    /* ---- events.lua: the visual events as Lua */
    if (p->nev) {
        char *ev = st_events_lua(p, -1, 0);
        if (!ev) { snprintf(err, (size_t)errlen, "out of memory"); return false; }
        int line = 0;
        char lerr[256];
        if (!st_lua_check(ev, strlen(ev), "events.lua", lerr, sizeof lerr, &line)) {
            snprintf(err, (size_t)errlen, "The events do not make valid Lua (check the Run Lua actions): %s", lerr);
            free(ev);
            return false;
        }
        ok = write_all(dir, "events.lua", ev, strlen(ev), err, errlen);
        free(ev);
    }
    return ok;
}

/* Kirabako runtime — native cartridges: binary checks, unpacking, dlopen and the API table.
 * Native code is NOT sandboxed; kb_session_start only gets here when the user allowed it. */
#define _DEFAULT_SOURCE
#define _DARWIN_C_SOURCE
#include "kb_runtime_internal.h"

#include <dlfcn.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define SETERR(...) do { if (err && errlen) snprintf(err, errlen, __VA_ARGS__); } while (0)

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

static uint64_t le64(const uint8_t *p) { return (uint64_t)le32(p) | ((uint64_t)le32(p + 4) << 32); }

/* Everything the loader will map is in the file. It does not look itself: half a file (a copy to the card that was
 * interrupted) would crash the whole console, not fail to load. */
static bool elf_complete(const uint8_t *d, size_t n) {
    bool wide = d[4] == 2;
    uint64_t at = wide ? le64(d + 32) : le32(d + 28);
    size_t size = le16(d + (wide ? 54 : 42)), count = le16(d + (wide ? 56 : 44));
    if (count == 0) return true;   /* the loader refuses that */
    if (size < (wide ? 56u : 32u) || at > n || size * count > n - at) return false;
    for (size_t i = 0; i < count; i++) {
        const uint8_t *h = d + at + i * size;
        uint64_t off = wide ? le64(h + 8) : le32(h + 4), len = wide ? le64(h + 32) : le32(h + 16);
        if (le32(h) == 1 && (off > n || len > n - off)) return false;   /* 1: a part to load */
    }
    return true;
}

bool kb_native_check_binary(const uint8_t *d, size_t n, const char *host, char *err, size_t errlen) {
    if (!d || n < 64 || !host) { SETERR("not a program library"); return false; }
    bool want_macos = !strncmp(host, "macos-", 6), want_linux = !strncmp(host, "linux-", 6), want_windows = !strncmp(host, "windows-", 8);
    const char *cpu = strchr(host, '-');
    cpu = cpu ? cpu + 1 : "";
    if (!memcmp(d, "\x7f" "ELF", 4)) {
        if (!want_linux) { SETERR("a Linux library cannot run on %s", host); return false; }
        if (d[5] != 1) { SETERR("big-endian libraries are not supported"); return false; }
        uint16_t type = le16(d + 16), mach = le16(d + 18);
        if (type != 3) { SETERR("not a shared library (ELF type %u)", type); return false; }
        const char *got = mach == 183 ? "arm64" : mach == 62 ? "x86_64" : mach == 40 ? "armhf" : "other";
        int cls = d[4];
        if (strcmp(got, cpu) || (cls == 2) != (mach == 183 || mach == 62)) { SETERR("built for %s, this console is %s", got, cpu); return false; }
        if (!elf_complete(d, n)) { SETERR("damaged: part of the program is missing"); return false; }
        return true;
    }
    if (d[0] == 'M' && d[1] == 'Z') {
        uint32_t pe = le32(d + 60);
        if (pe > n - 24 || n < 88 || memcmp(d + pe, "PE\0\0", 4)) { SETERR("not a program library"); return false; }
        if (!want_windows) { SETERR("a Windows library cannot run on %s", host); return false; }
        uint16_t mach = le16(d + pe + 4), flags = le16(d + pe + 22);
        if (!(flags & 0x2000)) { SETERR("not a DLL"); return false; }
        const char *got = mach == 0x8664 ? "x86_64" : mach == 0xAA64 ? "arm64" : "other";
        if (strcmp(got, cpu)) { SETERR("built for %s, this console is %s", got, cpu); return false; }
        return true;
    }
    uint32_t magic = le32(d);
    if (magic == 0xFEEDFACFu) {
        if (!want_macos) { SETERR("a macOS library cannot run on %s", host); return false; }
        uint32_t cputype = le32(d + 4), filetype = le32(d + 12);
        if (filetype != 6 && filetype != 8) { SETERR("not a dynamic library (Mach-O type %u)", filetype); return false; }
        const char *got = cputype == 0x0100000Cu ? "arm64" : cputype == 0x01000007u ? "x86_64" : "other";
        if (strcmp(got, cpu)) { SETERR("built for %s, this console is %s", got, cpu); return false; }
        return true;
    }
    if (magic == 0xBEBAFECAu || magic == 0xCAFEBABEu) { SETERR("universal (fat) libraries are not supported: list one file per target"); return false; }
    SETERR("not a program library");
    return false;
}

/* ------------------------------------------------------------------ the API table */
static struct {
    kb_cart   *cart;
    kb_native *active;
    char       save_dir[512];
    bool       has_save_dir;
} G;

struct kb_native {
    void *handle;
    char  dir[PATH_MAX];
    char  file[PATH_MAX];
    bool  quit;
};

static bool api_read(const char *path, uint8_t **data, size_t *len) {
    char err[160];
    if (!G.cart) return false;
    if (!kb_cart_read(G.cart, path, data, len, err, sizeof err)) { kb_log(KB_LOG_WARN, "native read %s: %s", path ? path : "", err); return false; }
    return true;
}
static kb_surface *api_load_image(const char *path) {
    char err[160];
    kb_surface *s = G.cart ? kb_rt_load_image(G.cart, path, err, sizeof err) : NULL;
    if (!s) kb_log(KB_LOG_WARN, "native image %s: %s", path ? path : "", err);
    return s;
}
static kb_sound *api_load_sound(const char *path) {
    char err[160];
    kb_sound *s = G.cart ? kb_rt_load_sound(G.cart, path, err, sizeof err) : NULL;
    if (!s) kb_log(KB_LOG_WARN, "native sound %s: %s", path ? path : "", err);
    return s;
}
static kb_tilemap *api_tilemap_load(const char *path, int tw, int th) {
    char err[160];
    kb_tilemap *m = G.cart ? kb_rt_load_map(G.cart, path, tw, th, err, sizeof err) : NULL;
    if (!m) kb_log(KB_LOG_WARN, "native map %s: %s", path ? path : "", err);
    return m;
}
static void api_log(const char *m) { kb_log(KB_LOG_INFO, "[%s] %.400s", G.cart ? kb_cart_info(G.cart)->id : "?", m ? m : ""); }
static void api_quit(void) { if (G.active) G.active->quit = true; }
static void api_free(void *p) { free(p); }
static const kb_palette *api_theme(const char *name) { int t = kb_theme_find(name); return t < 0 ? NULL : kb_theme_get(t); }

/* ---- saves: the same file as Lua's kb.save, per cartridge id ---- */
static bool api_save_write(const void *data, size_t len) {
    char err[160];
    if (!G.cart || !G.has_save_dir || (!data && len) || len > KB_SAVE_MAX_BYTES) return false;
    bool ok = kb_rt_save(G.save_dir, kb_cart_info(G.cart)->id, data ? data : "", len, err, sizeof err);
    if (!ok) kb_log(KB_LOG_WARN, "%s: save failed: %s", kb_cart_info(G.cart)->id, err);
    return ok;
}
static bool api_save_read(uint8_t **data, size_t *len) {
    if (!data || !len) return false;
    *data = NULL; *len = 0;
    if (!G.cart || !G.has_save_dir) return false;
    char *d = kb_rt_load_save(G.save_dir, kb_cart_info(G.cart)->id, len);
    if (!d) return false;
    *data = (uint8_t *)d;
    return true;
}
/* ---- songs ---- */
static kb_song *api_song_load(const char *path) {
    char err[200];
    kb_song *s = G.cart ? kb_rt_load_song(G.cart, path, err, sizeof err) : NULL;
    if (!s) kb_log(KB_LOG_WARN, "native song %s: %s", path ? path : "", G.cart ? err : "no cartridge");
    return s;
}
static void api_song_play(const kb_song *s, float volume, double from_beat) { if (s) kb_song_play(s, volume, from_beat); }
static void api_song_mute(int track, bool mute) { if (track >= 0 && track < KB_SONG_TRACKS) kb_song_mute(track, mute); }
static bool api_song_jump_marker(const char *name) { return name && kb_song_jump_marker(name); }
static void api_bus_volume(kb_bus bus, float v) { if (bus >= 0 && bus < KB_BUS_COUNT) kb_audio_set_bus_volume(bus, v); }

static kb3d_mesh *api_mesh_load(const char *path) {
    uint8_t *d;
    size_t n;
    char err[160];
    if (!G.cart || !kb_cart_read(G.cart, path, &d, &n, err, sizeof err)) { kb_log(KB_LOG_WARN, "native model %s: %s", path ? path : "", G.cart ? err : "no cartridge"); return NULL; }
    kb3d_mesh *m = kb3d_mesh_load_obj((const char *)d, n, err, sizeof err);
    free(d);
    if (!m) kb_log(KB_LOG_WARN, "native model %s: %s", path, err);
    return m;
}

static const kb_native_api API = {
    .abi = KB_NATIVE_ABI, .size = sizeof(kb_native_api), .engine_version = KB_VERSION_STRING,
    .cls = kb_cls, .pset = kb_pset, .pget = kb_pget, .line = kb_line, .rect = kb_rect, .rectfill = kb_rectfill,
    .circ = kb_circ, .circfill = kb_circfill, .trifill = kb_trifill, .text = kb_text, .text_scaled = kb_text_scaled,
    .text_width = kb_text_width, .camera = kb_camera, .clip = kb_clip, .clip_reset = kb_clip_reset,
    .draw_pal = kb_draw_pal, .draw_pal_reset = kb_draw_pal_reset, .fillp = kb_fillp, .fillp_reset = kb_fillp_reset,
    .dither_pattern = kb_dither_pattern, .target = kb_target, .blit = kb_blit, .blit_scaled = kb_blit_scaled,
    .blit_rotated = kb_blit_rotated, .surface_create = kb_surface_create, .surface_destroy = kb_surface_destroy,
    .palette_set = kb_palette_set, .palette_make = kb_palette_make, .theme = api_theme,
    .palette_cycle_add = kb_palette_cycle_add, .palette_cycle_clear = kb_palette_cycle_clear,
    .palette_set_backdrop = kb_palette_set_backdrop,
    .btn = kb_btn, .btnp = kb_btnp, .btnr = kb_btnr,
    .sound_tone = kb_sound_tone, .sound_sweep = kb_sound_sweep, .sound_free = kb_sound_free, .play = kb_audio_play,
    .stop = kb_audio_stop, .stop_all = kb_audio_stop_all,
    .read = api_read, .free = api_free, .load_image = api_load_image, .load_sound = api_load_sound, .log = api_log, .quit = api_quit,
    .sheet_create = kb_sheet_create, .sheet_destroy = kb_sheet_destroy, .spr = kb_spr, .spr_ex = kb_spr_ex,
    .anim_init = kb_anim_init, .anim_update = kb_anim_update, .anim_frame = kb_anim_frame,
    .tilemap_load = api_tilemap_load, .tilemap_create = kb_tilemap_create, .tilemap_destroy = kb_tilemap_destroy,
    .tilemap_draw = kb_tilemap_draw, .map_move = kb_map_move, .map_box_hits = kb_map_box_hits,
    .particles_create = kb_particles_create, .particles_destroy = kb_particles_destroy, .particles_emit = kb_particles_emit,
    .particles_update = kb_particles_update, .particles_draw = kb_particles_draw, .transition_draw = kb_transition_draw,
    .sinf_ = kb_sinf, .cosf_ = kb_cosf, .atan2f_ = kb_atan2f, .pow_ = kb_pow,
    .m4_mul = kb_m4_mul, .m4_translate = kb_m4_translate, .m4_scale = kb_m4_scale, .m4_rotate_x = kb_m4_rotate_x,
    .m4_rotate_y = kb_m4_rotate_y, .m4_rotate_z = kb_m4_rotate_z, .m4_perspective = kb_m4_perspective, .m4_look_at = kb_m4_look_at,
    .mesh_cube = kb3d_mesh_cube, .mesh_sphere = kb3d_mesh_sphere, .mesh_torus = kb3d_mesh_torus, .mesh_plane = kb3d_mesh_plane,
    .mesh_teapot = kb3d_mesh_teapot, .mesh_load = api_mesh_load, .mesh_free = kb3d_mesh_free,
    .material_ramp = kb3d_material_ramp, .material_textured = kb3d_material_textured,
    .begin3d = kb3d_begin, .viewport3d = kb3d_viewport, .light3d = kb3d_light, .fog3d = kb3d_fog, .draw3d = kb3d_draw,
    .billboard3d = kb3d_billboard, .project3d = kb3d_project,
    .save_write = api_save_write, .save_read = api_save_read,
    .song_load = api_song_load, .song_free = kb_song_free, .song_play = api_song_play, .song_stop = kb_song_stop,
    .song_playing = kb_song_playing, .song_beat = kb_song_beat, .song_mute = api_song_mute, .song_volume = kb_song_set_volume,
    .song_jump_marker = api_song_jump_marker,
    .voice_playing = kb_audio_is_playing, .voice_volume = kb_audio_set_voice_volume, .voice_pitch = kb_audio_set_pitch,
    .bus_volume = api_bus_volume,
};

/* ------------------------------------------------------------------ loading */
static void cleanup_files(kb_native *n) {
    if (n->file[0]) unlink(n->file);
    if (n->dir[0]) rmdir(n->dir);
    n->file[0] = n->dir[0] = '\0';
}

kb_native *kb_native_load(kb_cart *cart, const kb_session_opts *o, kb_app *app, char *err, size_t errlen) {
    const kb_cart_manifest *m = kb_cart_info(cart);
    if (G.active) { SETERR("another native cartridge is already running"); return NULL; }
    uint8_t *bin;
    size_t len;
    if (!kb_cart_read(cart, m->entry, &bin, &len, err, errlen)) return NULL;
    if (!kb_native_check_binary(bin, len, kb_cart_host_arch(), err, errlen)) { free(bin); return NULL; }
    kb_native *n = calloc(1, sizeof *n);
    if (!n) { free(bin); SETERR("out of memory"); return NULL; }
    /* copy the checked bytes into a private folder and load that copy: the card can be pulled, and a
     * folder cartridge's file cannot be swapped between the check and dlopen */
    const char *bases[] = { o ? o->temp_dir : NULL, getenv("TMPDIR"), "/tmp" };   /* the next one when a card is full or write-protected */
    const char *ext = !strncmp(kb_cart_host_arch(), "macos", 5) ? ".dylib" : !strncmp(kb_cart_host_arch(), "windows", 7) ? ".dll" : ".so";
    bool ok = false;
    int why = 0;
    for (size_t i = 0; !ok && i < sizeof bases / sizeof *bases; i++) {
        if (!bases[i] || !bases[i][0] || strlen(bases[i]) > 512) continue;
        snprintf(n->dir, sizeof n->dir, "%s/kirabako-native-XXXXXX", bases[i]);
        if (!mkdtemp(n->dir)) { why = errno; n->dir[0] = 0; continue; }
        if (snprintf(n->file, sizeof n->file, "%s/cart%s", n->dir, ext) >= (int)sizeof n->file) { n->file[0] = 0; cleanup_files(n); continue; }
        FILE *f = fopen(n->file, "wb");
        ok = f && fwrite(bin, 1, len, f) == len;
        if (!ok) why = errno;
        if (f && fclose(f) != 0) { if (ok) why = errno; ok = false; }
        if (!ok) cleanup_files(n);
    }
    free(bin);
    if (!ok) { SETERR("no room to unpack the program: %s", why ? strerror(why) : "no temporary folder"); free(n); return NULL; }
    chmod(n->file, 0500);
    n->handle = dlopen(n->file, RTLD_NOW | RTLD_LOCAL);
    if (!n->handle) {
        const char *e = dlerror();
        const char *own = e ? strstr(e, n->file) : NULL, *rest = own ? strstr(own, ": ") : NULL;
        SETERR("cannot load: %.120s", rest ? rest + 2 : e ? e : "?");   /* the temporary file's name says nothing to anybody */
        cleanup_files(n);
        free(n);
        return NULL;
    }
    union { void *p; kb_native_abi_fn f; } abi_u;
    union { void *p; kb_native_start_fn f; } start_u;
    abi_u.p = dlsym(n->handle, "kirabako_native_abi");
    start_u.p = dlsym(n->handle, "kirabako_native_start");
    if (!abi_u.p || !start_u.p) { SETERR("not a Kirabako program (missing kirabako_native_abi / kirabako_native_start)"); goto fail; }
    int abi = abi_u.f();
    if (abi != KB_NATIVE_ABI) { SETERR("made for native ABI %d; this console has ABI %d", abi, KB_NATIVE_ABI); goto fail; }
    G.cart = cart;
    G.active = n;
    G.has_save_dir = o && o->save_dir && o->save_dir[0] && strlen(o->save_dir) < sizeof G.save_dir;
    if (G.has_save_dir) snprintf(G.save_dir, sizeof G.save_dir, "%s", o->save_dir); else G.save_dir[0] = 0;
    memset(app, 0, sizeof *app);
    if (!start_u.f(&API, app)) { SETERR("the program refused to start"); G.cart = NULL; G.active = NULL; goto fail; }
    cleanup_files(n);   /* already mapped; nothing left on disk */
    return n;
fail:
    dlclose(n->handle);
    cleanup_files(n);
    free(n);
    return NULL;
}

bool kb_native_quit_requested(const kb_native *n) { return n && n->quit; }

void kb_native_unload(kb_native *n) {
    if (!n) return;
    kb_song_stop();          /* a song the cartridge loaded must not keep playing after it has gone */
    if (n->handle) dlclose(n->handle);
    cleanup_files(n);
    if (G.active == n) { G.active = NULL; G.cart = NULL; G.has_save_dir = false; G.save_dir[0] = 0; }
    free(n);
}

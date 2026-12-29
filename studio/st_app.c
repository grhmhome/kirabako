/* Kirabako Studio: the application (see st_app.h). */
#define _POSIX_C_SOURCE 200809L
#include <strings.h>
#include "st_app_int.h"
#include "st_json.h"
#include <dirent.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "kirabako/kb_palette.h"
#include "kirabako/kb_platform.h"
#include "kirabako/kb_audio.h"
#include "st_play.h"
#include "st_learn.h"

#define AUTOSAVE_EVERY 30.0   /* seconds between autosaves while there are unsaved changes */

static const char *const TOOL_NAMES[ST_TOOL_COUNT] = { "Pencil", "Eraser", "Line", "Rectangle", "Filled", "Ellipse", "Fill", "Pick" };

/* ------------------------------------------------------------------ helpers */
void st_app_message(st_app *a, bool error, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(a->status, sizeof a->status, fmt, ap);
    va_end(ap);
    a->status_error = error;
    a->status_until = a->now + (error ? 8.0 : 4.0);
}

static void change(st_app *a) {   /* call before every change to the project */
    if (!a->has_project) return;
    st_history_push(&a->hist, &a->proj);
    a->dirty = true;
    a->last_change = a->now;
}

/* drags and text editing make one undo step each: the step starts when a widget takes the focus */
static void change_grouped(st_app *a) {
    if (!a->has_project) return;
    unsigned f = a->ui->mu.focus;
    if (f == 0 || f != a->edit_focus) {
        change(a);
        a->edit_focus = f;
    } else {
        a->dirty = true;
        a->last_change = a->now;
    }
}

static bool exists(const char *path) {
    struct stat st;
    return stat(path, &st) == 0;
}

/* copies a project folder (files, and folders of files); false if anything could not be copied */
static bool copy_tree(const char *from, const char *to) {
    if (!kb_platform_mkdirs(to)) return false;
    DIR *d = opendir(from);
    if (!d) return false;
    bool ok = true;
    struct dirent *e;
    while (ok && (e = readdir(d))) {
        if (e->d_name[0] == '.') continue;   /* also leaves out .autosave and .play */
        char src[1400], dst[1400];
        snprintf(src, sizeof src, "%s/%s", from, e->d_name);
        snprintf(dst, sizeof dst, "%s/%s", to, e->d_name);
        struct stat st;
        if (stat(src, &st) != 0) { ok = false; break; }
        if (S_ISDIR(st.st_mode)) { ok = copy_tree(src, dst); continue; }
        FILE *in = fopen(src, "rb"), *out = in ? fopen(dst, "wb") : NULL;
        char buf[8192];
        size_t n;
        while (in && out && (n = fread(buf, 1, sizeof buf, in)) > 0)
            if (fwrite(buf, 1, n, out) != n) ok = false;
        if (!in || !out) ok = false;
        if (in) fclose(in);
        if (out && fclose(out) != 0) ok = false;
    }
    closedir(d);
    return ok;
}

static void remove_tree(const char *dir) {   /* an autosave folder: files, and folders of files */
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char p[1400];
        snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        struct stat st;
        if (stat(p, &st) == 0 && S_ISDIR(st.st_mode)) remove_tree(p);
        else remove(p);
    }
    closedir(d);
    rmdir(dir);
}

static bool thing_there(const st_app *a) {   /* the thing whose events are shown */
    int m = ST_THING_MAP(a->ev_owner);
    return m < a->proj.nmap && a->proj.map[m].w3 && ST_THING_INDEX(a->ev_owner) < a->proj.map[m].w3->nthing;
}

static void clamp_selection(st_app *a) {
    if (a->sel_pal >= a->proj.npal) a->sel_pal = a->proj.npal - 1;
    if (a->sel_pal < 0) a->sel_pal = 0;
    if (a->sel_spr >= a->proj.nspr) a->sel_spr = a->proj.nspr - 1;
    if (a->sel_ts >= a->proj.nts) a->sel_ts = a->proj.nts - 1;
    if (a->sel_ts < 0) a->sel_ts = 0;
    if (a->proj.nts > 0 && a->sel_tile >= a->proj.ts[a->sel_ts].ntiles) a->sel_tile = a->proj.ts[a->sel_ts].ntiles - 1;
    if (a->sel_tile < 0) a->sel_tile = 0;
    if (a->sel_map >= a->proj.nmap) a->sel_map = a->proj.nmap - 1;
    if (a->sel_map < 0) a->sel_map = 0;
    if (a->sel_script >= a->proj.nscript) a->sel_script = a->proj.nscript - 1;
    if (a->sel_spr < 0 && a->proj.nspr > 0) a->sel_spr = 0;
    if (a->sel_obj >= a->proj.nobj) a->sel_obj = a->proj.nobj - 1;
    if (a->sel_obj < 0) a->sel_obj = 0;
    if (a->obj_brush >= a->proj.nobj) a->obj_brush = 0;
    if (a->sel_sfx >= a->proj.nsfx) a->sel_sfx = a->proj.nsfx - 1;
    if (a->sel_sfx < 0) a->sel_sfx = 0;
    if (a->sel_tune >= a->proj.ntune) a->sel_tune = a->proj.ntune - 1;
    if (a->sel_tune < 0) a->sel_tune = 0;
    if (a->sel_song >= a->proj.nsong) a->sel_song = a->proj.nsong - 1;
    if (a->sel_song < 0) a->sel_song = 0;
    if (a->sel_audio >= a->proj.naudio) a->sel_audio = a->proj.naudio - 1;
    if (a->sel_pfx >= a->proj.npfx) a->sel_pfx = a->proj.npfx - 1;
    if (a->sel_pfx < 0) a->sel_pfx = 0;
    if (a->sel_scene >= a->proj.nscene) a->sel_scene = a->proj.nscene - 1;
    if (a->sel_scene < 0) a->sel_scene = 0;
    if (a->sel_hud >= a->proj.hud.n) a->sel_hud = a->proj.hud.n - 1;
    if (a->sel_hud < 0) a->sel_hud = 0;
    if (a->sel_mat3 >= a->proj.nmat3) a->sel_mat3 = a->proj.nmat3 - 1;
    if (a->sel_mat3 < 0) a->sel_mat3 = 0;
    if (a->sel_model >= a->proj.nmodel) a->sel_model = a->proj.nmodel - 1;
    if (a->w3_mat >= a->proj.nmat3) a->w3_mat = 0;
    if (a->w3_model >= a->proj.nmodel) { a->w3_model = -1; if (a->w3_shape < 0) a->w3_shape = 0; }
    {
        const st_world *w = a->sel_map >= 0 && a->sel_map < a->proj.nmap ? a->proj.map[a->sel_map].w3 : NULL;
        if (!w || a->w3_sel >= w->nthing) a->w3_sel = -1;
        if (w && a->w3_layer >= w->h) a->w3_layer = w->h - 1;
    }
    if (a->view == ST_VIEW_EVENTS && ((a->ev_kind == ST_OWN_MAP && a->ev_owner >= a->proj.nmap) ||
                                      (a->ev_kind == ST_OWN_OBJECT && a->ev_owner >= a->proj.nobj) ||
                                      (a->ev_kind == ST_OWN_THING && !thing_there(a))))
        st_app_show(a, a->ev_kind == ST_OWN_OBJECT ? ST_VIEW_OBJECT : ST_VIEW_MAP);
    if (a->sel_spr >= 0 && a->sel_spr < a->proj.nspr) {
        st_sprite *s = &a->proj.spr[a->sel_spr];
        if (a->frame >= s->nframes) a->frame = s->nframes - 1;
        if (a->frame < 0) a->frame = 0;
        if (a->anim >= s->nanims) a->anim = s->nanims - 1;
    }
}

/* ------------------------------------------------------------------ commands */
st_app *st_app_create(const char *font_dir, float scale, const char *projects_dir) {
    st_app *a = calloc(1, sizeof *a);
    if (!a) return NULL;
    a->ui = st_ui_create(font_dir, scale);
    if (!a->ui) { free(a); return NULL; }
    snprintf(a->projects_dir, sizeof a->projects_dir, "%s", projects_dir ? projects_dir : ".");
    snprintf(a->examples_dir, sizeof a->examples_dir, "%s/../examples", font_dir ? font_dir : ".");
    snprintf(a->templates_dir, sizeof a->templates_dir, "%s/../templates", font_dir ? font_dir : ".");
    snprintf(a->new_name, sizeof a->new_name, "My Game");
    a->sel_spr = -1;
    a->play_x = a->play_y = a->play_obj = -1;
    a->play_reload = true;
    a->cheat_x = a->cheat_y = -1;
    a->evref_x = a->evref_y = a->tut_x = a->tut_y = -1;
    a->grid = true;
    a->color = 4;
    a->map_zoom = 2;
    a->brush = 1;
    a->layer = 1;
    a->show_screens = true;
    a->sel_area = -1;
    a->help = true;
    a->w3_sel = -1;
    a->w3_layer = 1;
    a->w3_brush = 3;
    a->w3_step = 3;
    a->w3_role = ST_ROLE_SCENERY;
    a->w3_model = -1;
    a->tab_view[ST_TAB_GAME] = ST_VIEW_GUIDE;
    a->tab_view[ST_TAB_ART] = ST_VIEW_SPRITE;
    a->tab_view[ST_TAB_WORLD] = ST_VIEW_MAP;
    a->tab_view[ST_TAB_SOUND] = ST_VIEW_SFX;
    a->import_trim = a->import_normalise = true;
    snprintf(a->export_dir, sizeof a->export_dir, "%.1000s/Exports", a->projects_dir);
    snprintf(a->players_dir, sizeof a->players_dir, "%.1000s/Players", a->projects_dir);
    a->share_with_os = true;
    a->icon_ink = 0;
    a->tune_low = 60;
    a->tune_drag = -1;
    a->se.song = a->se.track = -1;
    a->se.arr_from = a->se.arr_to = -1;
    a->audio_sel_from = a->audio_sel_to = -1;
    a->pfx_repeat = true;
    a->scene_key = a->scene_cue = -1;
    a->pfx_x = a->pfx_y = 120;
    a->pfx_seed = 0x2545F491u;
    kb_rng_seed(&a->pfx_rng, 7);
    a->tab_view[ST_TAB_OBJECTS] = ST_VIEW_OBJECT;
    a->tab_view[ST_TAB_SCRIPTS] = ST_VIEW_SCRIPT;
    return a;
}

void st_app_preview(st_app *a, const int16_t *pcm, int frames, int tune) {
    if (a->preview) { kb_sound_free(a->preview); a->preview = NULL; }   /* also stops it */
    a->preview_tune = 0;
    if (!pcm || frames < 1) return;
    size_t len;
    uint8_t *wav = st_wav_encode(pcm, frames, ST_SOUND_RATE, &len);
    char err[120];
    a->preview = wav ? kb_sound_load_wav_mem(wav, len, err, sizeof err) : NULL;
    free(wav);
    if (!a->preview) return;
    kb_audio_play(a->preview, KB_BUS_SFX, 1.0f, 0.0f, false);
    a->preview_t0 = a->now;
    a->preview_tune = tune;
}

void st_app_preview_loop(st_app *a, const int16_t *pcm, int frames, int loop_start, int loop_end) {
    st_app_preview(a, NULL, 0, 0);
    if (!pcm || frames < 1) return;
    size_t len;
    uint8_t *wav = st_wav_encode(pcm, frames, ST_SOUND_RATE, &len);
    char err[120];
    a->preview = wav ? kb_sound_load_wav_mem(wav, len, err, sizeof err) : NULL;
    free(wav);
    if (!a->preview) return;
    if (loop_end > loop_start && loop_end <= frames) { a->preview->loop_start = (uint32_t)loop_start; a->preview->loop_end = (uint32_t)loop_end; }
    kb_audio_play(a->preview, KB_BUS_SFX, 1.0f, 0.0f, true);
    a->preview_t0 = a->now;
}

void st_app_close(st_app *a) {
    st_songed_reset(a);   /* stops the song; its samples belong to this project */
    a->hud_try_set = false;   /* the HUD preview's values are this project's */
    a->ejected[0] = 0;
    a->pfx_shown = 0;
    st_app_play_stop(a);
    st_learn_stop(a);
    st_app_preview(a, NULL, 0, 0);
    if (a->has_project) st_project_free(&a->proj);
    st_history_clear(&a->hist);
    a->has_project = a->dirty = false;
    a->dir[0] = 0;
    free(a->pub);       /* the last export belongs to the project that is closed */
    a->pub = NULL;
    free(a->made);
    a->made = NULL;
    a->made_msg[0] = 0;
    a->copied[0] = 0;
    a->sel_spr = -1;
    a->sel_pal = 0;
    a->play_x = a->play_y = -1;
    st_app_show(a, ST_VIEW_GUIDE);
}

void st_app_destroy(st_app *a) {
    if (!a) return;
    st_app_close(a);
    st_ui_destroy(a->ui);
    st_canvas_free(&a->canvas);
    for (int i = 0; i < a->nfields; i++) free(a->fields[i]);
    free(a->fields);
    free(a->mapbuf);
    free(a->code_lines);
    free(a->stroke_base);
    free(a->composite);
    free(a->flood_stack);
    free(a->places);
    kb_particles_destroy(a->pfx_ps);
    st_world_ui_free(a);
    if (a->learn_edits) {
        const st_lesson *ls;
        int n = st_learn_lessons(&ls);
        for (int i = 0; i < n; i++) free(a->learn_edits[i]);
        free(a->learn_edits);
    }
    free(a);
}

bool st_app_open(st_app *a, const char *dir) {
    a->play_lang = 0;
    a->sel_lang = a->lang_page = 0;
    a->lang_missing = false;
    a->lang_find[0] = a->new_lang[0] = a->lang_path[0] = 0;
    a->perf_sel = -1;
    a->tut_session = 0;   /* Play and Export in the tutorial count for the project they were done in */
    st_project p;
    memset(&p, 0, sizeof p);
    char err[300];
    if (!st_project_load(&p, dir, err, sizeof err)) {
        st_app_message(a, true, "Could not open: %s", err);
        return false;
    }
    st_app_close(a);
    a->proj = p;
    a->has_project = true;
    snprintf(a->dir, sizeof a->dir, "%s", dir);
    a->sel_spr = p.nspr ? 0 : -1;
    a->frame = a->anim = 0;
    a->sel_ts = a->sel_tile = a->sel_map = 0;
    a->view_x = a->view_y = 0;
    a->sel_script = p.nscript ? 0 : -1;
    a->new_spr_w = p.def_spr_w;
    a->new_spr_h = p.def_spr_h;
    a->new_tile = p.def_tile;
    a->new_map_w = p.def_map_w;
    a->new_map_h = p.def_map_h;
    a->size_spr = 0;
    a->tab_view[ST_TAB_ART] = p.nspr || !p.nts ? ST_VIEW_SPRITE : ST_VIEW_TILESET;
    a->tab_view[ST_TAB_SCRIPTS] = ST_VIEW_SCRIPT;
    st_app_show(a, ST_VIEW_GUIDE);
    a->last_autosave = a->now;
    st_app_message(a, false, "Opened %s", p.name);
    return true;
}

bool st_app_open_example(st_app *a, const char *name) {
    char src[2200], dir[2400], base[100];
    snprintf(src, sizeof src, "%s/%s", a->examples_dir, name);
    snprintf(base, sizeof base, "%s", name);
    char *dot = strstr(base, ".kbproj");
    if (dot) *dot = 0;
    if (!kb_platform_mkdirs(a->projects_dir)) {
        st_app_message(a, true, "Cannot create the projects folder %s", a->projects_dir);
        return false;
    }
    /* a copy of its own, so the example stays as it is: "Lantern Meadow", then "Lantern Meadow 2", ... */
    snprintf(dir, sizeof dir, "%s/%s.kbproj", a->projects_dir, base);
    for (int k = 2; exists(dir) && k < 1000; k++) snprintf(dir, sizeof dir, "%s/%s %d.kbproj", a->projects_dir, base, k);
    if (!copy_tree(src, dir)) {
        remove_tree(dir);
        st_app_message(a, true, "Could not copy the example %s into %s", base, a->projects_dir);
        return false;
    }
    if (!st_app_open(a, dir)) return false;
    st_app_message(a, false, "Opened your own copy of the example %s: change anything, the original stays as it is", base);
    return true;
}

const st_template_info ST_TEMPLATES[ST_TEMPLATE_COUNT] = {
    { "Platformer.kbproj", "Platformer", "Run and jump through two levels: coins, slimes, a bat, a flag" },
    { "Top-down adventure.kbproj", "Top-down", "Explore a village and a cave: talk, find a key, open a gate" },
    { "Shoot-em-up.kbproj", "Shoot-'em-up", "A ship, lasers and waves of enemies: four short scripts" },
    { "Puzzle.kbproj", "Puzzle", "Push the crates onto the spots: three puzzles, one script" },
    { "3D garden.kbproj", "3D garden", "A garden of blocks in 3D: gems, trees, thorns, a tower to climb" },
};

/* a project name made safe for a folder ("My Game" if nothing is left) and a free folder for it in the projects folder */
static bool new_folder(st_app *a, const char *name, char *base, size_t baselen, char *dir, size_t dirlen) {
    char clean[ST_NAME_MAX] = { 0 };
    int n = 0;
    for (const char *s = name ? name : ""; *s && n < ST_NAME_MAX - 1; s++)
        if (!strchr("/\\:*?\"<>|", *s) && (unsigned char)*s >= 0x20) clean[n++] = *s;   /* what no disk or SD card takes in a name */
    clean[n = (int)st_utf8_clean(clean, (size_t)n)] = 0;   /* no half character at the end */
    while (n && (clean[n - 1] == ' ' || clean[n - 1] == '.')) clean[--n] = 0;
    snprintf(base, baselen, "%s", clean[0] && clean[0] != '.' ? clean : "My Game");
    if (!kb_platform_mkdirs(a->projects_dir)) {
        st_app_message(a, true, "Cannot create the projects folder %s", a->projects_dir);
        return false;
    }
    snprintf(dir, dirlen, "%s/%s.kbproj", a->projects_dir, base);
    for (int k = 2; exists(dir) && k < 1000; k++) snprintf(dir, dirlen, "%s/%s %d.kbproj", a->projects_dir, base, k);
    return true;
}

bool st_app_new_from_template(st_app *a, const char *name, const char *template_folder) {
    if (!template_folder) return st_app_new_project(a, name);
    char base[ST_NAME_MAX], dir[1100], src[1100], err[300];
    if (!new_folder(a, name, base, sizeof base, dir, sizeof dir)) return false;
    snprintf(src, sizeof src, "%s/%s", a->templates_dir, template_folder);
    if (!copy_tree(src, dir)) {
        remove_tree(dir);
        st_app_message(a, true, "Could not copy the template %s into %s", template_folder, a->projects_dir);
        return false;
    }
    /* the copy is yours: your name, an ID made from it (so it does not replace another game on the console), version 1.0.0 */
    st_project *p = calloc(1, sizeof *p);
    bool ok = p && st_project_load(p, dir, err, sizeof err);
    if (ok) {
        st_project fresh;
        st_project_init(&fresh, base);
        snprintf(p->name, sizeof p->name, "%s", fresh.name);
        snprintf(p->id, sizeof p->id, "%s", fresh.id);
        snprintf(p->version, sizeof p->version, "1.0.0");
        st_project_free(&fresh);
        ok = st_project_save(p, dir, err, sizeof err);
    }
    if (p) { st_project_free(p); free(p); }
    if (!ok) {
        remove_tree(dir);
        st_app_message(a, true, "Could not make the project from the template: %s", err);
        return false;
    }
    if (!st_app_open(a, dir)) return false;
    st_app_message(a, false, "Made %s from a template: play it (Play button), then change anything", base);
    return true;
}

bool st_app_new_project(st_app *a, const char *name) {
    char base[ST_NAME_MAX], dir[1100];
    if (!new_folder(a, name, base, sizeof base, dir, sizeof dir)) return false;
    st_project p;
    st_project_init(&p, base);
    p.title.on = p.ending.on = true;   /* a new game has a title screen and an end screen (Game → Title & end screens) */
    char err[300];
    if (!st_project_save(&p, dir, err, sizeof err)) {
        st_project_free(&p);
        st_app_message(a, true, "Could not create the project: %s", err);
        return false;
    }
    st_project_free(&p);
    return st_app_open(a, dir);
}

bool st_app_save(st_app *a) {
    if (!a->has_project) return false;
    char err[300];
    if (!st_project_save(&a->proj, a->dir, err, sizeof err)) {
        st_app_message(a, true, "Could not save: %s", err);
        return false;
    }
    char as[1100];
    snprintf(as, sizeof as, "%s/.autosave", a->dir);
    remove_tree(as);
    a->dirty = false;
    st_app_message(a, false, "Saved");
    return true;
}

bool st_app_play(st_app *a) { return st_app_play_start(a, -1, 0, 0); }

bool st_app_play_here(st_app *a) {
    if (!a->has_project || a->proj.nmap == 0) return st_app_play(a);
    int m = a->sel_map < 0 || a->sel_map >= a->proj.nmap ? 0 : a->sel_map;
    if (a->proj.map[m].w3) return st_app_play_start(a, m, -1, -1);   /* a 3D map: from its start */
    return st_app_play_start(a, m, a->view_x + a->map_vw / 2, a->view_y + a->map_vh / 2);
}

bool st_app_play_window(st_app *a) {
    if (!a->has_project) return false;
    char dir[1100], err[300], notes[300];
    snprintf(dir, sizeof dir, "%s/.play", a->dir);
    if (!st_project_export(&a->proj, a->dir, dir, false, notes, sizeof notes, err, sizeof err)) {
        st_app_message(a, true, "Could not make the game: %s", err);
        return false;
    }
    if (!a->run_game) { st_app_message(a, false, "Game made in %s. %s", dir, notes); return true; }
    if (!a->run_game(dir, err, sizeof err)) { st_app_message(a, true, "Could not start the game: %s", err); return false; }
    st_app_message(a, false, "Playing (Esc or closing its window stops it). %s", notes);
    return true;
}

bool st_app_play_sim(st_app *a) {
    if (!a->has_project || !a->run_sim) return false;
    char dir[1100], err[300], notes[300];
    snprintf(dir, sizeof dir, "%s/.play-sim", a->dir);   /* its own folder: Play in editor writes .play again at every edit */
    if (!st_project_export(&a->proj, a->dir, dir, false, notes, sizeof notes, err, sizeof err)) {
        st_app_message(a, true, "Could not make the game: %s", err);
        return false;
    }
    if (!a->run_sim(dir, err, sizeof err)) { st_app_message(a, true, "Could not start the simulator: %s", err); return false; }
    st_app_message(a, false, "Playing in the simulator. Hold START and SELECT there for the console's menu. %s", notes);
    return true;
}

/* the Size boxes show the size again after the project changed under them */
static void forget_sizes(st_app *a) { a->size_spr = a->size_for = 0; }

void st_app_undo(st_app *a) {
    if (a->has_project && st_history_undo(&a->hist, &a->proj)) { a->dirty = true; clamp_selection(a); forget_sizes(a); }
}
void st_app_redo(st_app *a) {
    if (a->has_project && st_history_redo(&a->hist, &a->proj)) { a->dirty = true; clamp_selection(a); forget_sizes(a); }
}

bool st_app_code_focused(const st_app *a) {
    return a->has_project && (a->view == ST_VIEW_SCRIPT || a->view == ST_VIEW_LEARN) && a->code.id && a->ui->mu.focus == a->code.id;
}

static void draw_frame(st_app *a, int W, int H, double now);
bool st_app_key(st_app *a, int key) {
    if ((key & 0xff) == ST_KEY_ESCAPE && mu_close_popup(&a->ui->mu)) return true;
    if (a->has_project && st_find_key(a, key)) return true;
    bool song = a->song_focus && a->view == ST_VIEW_SONG;
    if ((key & 0xff) == ST_KEY_SPACE && !song) return false;
    if ((key & 0xff) == ST_KEY_ESCAPE && !(st_app_code_focused(a) && a->code.ac_open)) return false;   /* only to close the list */
    if ((!st_app_code_focused(a) && !song) || a->nkeys >= (int)(sizeof a->keys / sizeof a->keys[0])) return false;
    a->keys[a->nkeys++] = key;
    return true;
}

bool st_app_box_key(st_app *a, int key, bool word, bool line) {
    int k = 0;
    switch (key & 0xff) {
    case ST_KEY_LEFT: k = line ? MU_EDIT_HOME : word ? MU_EDIT_WORDLEFT : MU_EDIT_LEFT; break;
    case ST_KEY_RIGHT: k = line ? MU_EDIT_END : word ? MU_EDIT_WORDRIGHT : MU_EDIT_RIGHT; break;
    case ST_KEY_HOME: case ST_KEY_UP: k = MU_EDIT_HOME; break;
    case ST_KEY_END: case ST_KEY_DOWN: k = MU_EDIT_END; break;
    case ST_KEY_TAB: k = MU_EDIT_TAB; break;
    case ST_KEY_DELETE: k = MU_EDIT_DELETE; break;
    case ST_KEY_BACKSPACE: k = MU_EDIT_BACKSPACE; break;
    default: return false;
    }
    if (!a->ui->mu.box) return false;
    if ((key & ST_KEY_SHIFT) && k != MU_EDIT_DELETE && k != MU_EDIT_BACKSPACE) k |= MU_EDIT_SHIFT;
    st_ui_text(a->ui, (char[]){ (char)k, 0 });
    return true;
}

/* Close (the button, Cmd+N): with unsaved changes it asks for a second press, and keeps them for Recover */
static void close_project(st_app *a) {
    if (a->dirty && !(a->close_asked > 0 && a->now - a->close_asked < 8.0)) {
        a->close_asked = a->now;
        st_app_message(a, true, "Not saved yet. Press Save first, or Close again to close without saving");
        return;
    }
    if (a->dirty) {
        char as[1100], err[300];
        snprintf(as, sizeof as, "%s/.autosave", a->dir);
        st_project_save(&a->proj, as, err, sizeof err);
    }
    st_app_close(a);
}

/* a file dropped on the window: its path goes into the box of the page that brings such files in */
void st_app_drop(st_app *a, const char *path) {
    char p[1024];
    snprintf(p, sizeof p, "%s", path);
    size_t l = strlen(p);
    while (l > 1 && p[l - 1] == '/') p[--l] = 0;
    const char *dot = strrchr(p, '.');
    if (!dot || strchr(dot, '/')) dot = "";
    if (!strcasecmp(dot, ".kbproj")) {
        if (a->has_project) st_app_message(a, true, "Close this project first, then drop the other one here");
        else st_app_open(a, p);
        return;
    }
    if (!a->has_project) { st_app_message(a, true, "Open or make a project first, then drop the file here"); return; }
    if (a->proj.nts > 0 && !strcasecmp(dot, ".png")) {
        snprintf(a->import_path, sizeof a->import_path, "%s", p);
        st_app_show(a, ST_VIEW_TILESET);
        st_app_message(a, false, "Press Import tiles to cut the picture into tiles of this set");
    } else if (!strcasecmp(dot, ".png")) {
        st_app_message(a, true, "Make a tile set first (Art tab, + Tile set), then drop the picture here");
    } else if (!strcasecmp(dot, ".lua")) {
        snprintf(a->lua_path, sizeof a->lua_path, "%s", p);
        st_app_show(a, ST_VIEW_IMPORT);
        st_app_message(a, false, "Press Import to bring the script in");
    } else if (!strcasecmp(dot, ".obj")) {
        snprintf(a->model_path, sizeof a->model_path, "%s", p);
        a->sel_model = -1;
        st_app_show(a, ST_VIEW_MODEL);
        st_app_message(a, false, "Press Import to bring the model in");
    } else if (!strcasecmp(dot, ".wav") || !strcasecmp(dot, ".ogg") || !strcasecmp(dot, ".mp3") || !strcasecmp(dot, ".flac") || !strcasecmp(dot, ".xm") ||
               !strcasecmp(dot, ".mod") || !strcasecmp(dot, ".mid") || !strcasecmp(dot, ".midi")) {
        snprintf(a->sound_path, sizeof a->sound_path, "%s", p);
        a->sel_audio = -1;
        st_app_show(a, ST_VIEW_AUDIO);
        st_app_message(a, false, "Press Import to bring the sound in");
    } else st_app_message(a, true, "The Studio brings in PNG, WAV, Ogg, MP3, FLAC, XM, MOD, MIDI, OBJ and Lua files");
}

/* What is typed into a number box counts once the box is left. A click that leaves it may choose another object, sprite or
 * page, and the box then shows that one's number: so what was typed is taken first, before the click (or shortcut) does
 * anything. */
static void take_typed(st_app *a) {
    if (!a->typing || a->canvas.w < 1) return;
    mu_Context *ctx = &a->ui->mu;
    int pressed = ctx->mouse_pressed, down = ctx->mouse_down;
    ctx->mouse_pressed = ctx->mouse_down = 0;
    if (ctx->input_text[0] || ctx->key_pressed || st_ui_text_pending(a->ui)) draw_frame(a, a->canvas.w, a->canvas.h, a->now);   /* the last of it */
    mu_set_focus(ctx, 0);
    draw_frame(a, a->canvas.w, a->canvas.h, a->now);
    ctx->mouse_pressed = pressed;
    ctx->mouse_down = down;
}

void st_app_shortcut(st_app *a, char key, bool shift) {
    if (key != 'v' && key != 'a' && key != 'c' && key != 'x') take_typed(a);
    if ((st_app_code_focused(a) || (a->song_focus && a->view == ST_VIEW_SONG)) && (key == 'a' || key == 'c' || key == 'x' || key == 'v')) {
        st_app_key(a, key == 'a' ? ST_KEY_SELECT_ALL : key == 'c' ? ST_KEY_COPY : key == 'x' ? ST_KEY_CUT : ST_KEY_PASTE);
        return;
    }
    if (key == 'a' || key == 'c' || key == 'x') {
        if (a->ui->mu.box) st_ui_text(a->ui, (char[]){ key == 'a' ? MU_EDIT_ALL : key == 'c' ? MU_EDIT_COPY : MU_EDIT_CUT, 0 });
        return;
    }
    if (key == 'v') {   /* into the text box being typed in: a path from the Finder, a name */
        char *t = a->clip_get ? a->clip_get() : NULL;
        if (t) {
            size_t o = 0;
            for (const char *s = t; *s; s++) if ((unsigned char)*s >= 0x20 && *s != 0x7f) t[o++] = *s;   /* one line */
            t[st_utf8_clean(t, o)] = 0;
            st_ui_text(a->ui, t);
        }
        free(t);
        return;
    }
    if ((key == 'z' || key == 'y') && a->ui->mu.mouse_down) return;   /* not under a line or a box being drawn */
    if (key == 'k' && a->has_project) { if (a->find_open) a->find_open = false; else st_find_open(a); }
    else if (key == 'z' && !shift) st_app_undo(a);
    else if ((key == 'z' && shift) || key == 'y') st_app_redo(a);
    else if (key == 's') st_app_save(a);
    else if (key == 'n' && a->has_project) close_project(a);
}

static void autosave(st_app *a) {
    if (!a->has_project || !a->dirty || a->now - a->last_change < 2.0 || a->now - a->last_autosave < AUTOSAVE_EVERY) return;
    char as[1100], err[300];
    snprintf(as, sizeof as, "%s/.autosave", a->dir);
    a->last_autosave = a->now;
    if (!st_project_save(&a->proj, as, err, sizeof err)) st_app_message(a, true, "Autosave failed: %s", err);
}

static void recover_autosave(st_app *a) {
    char as[1100];
    snprintf(as, sizeof as, "%s/.autosave", a->dir);
    st_project p;
    memset(&p, 0, sizeof p);
    char err[300];
    if (!st_project_load(&p, as, err, sizeof err)) { st_app_message(a, true, "Autosave unreadable: %s", err); return; }
    change(a);
    st_project_free(&a->proj);
    a->proj = p;
    clamp_selection(a);
    st_app_message(a, false, "Recovered the autosaved changes (Undo puts the saved version back)");
}

bool st_app_animating(const st_app *a) {
    bool sound = a->has_project && a->preview && st_view_tab(a->view) == ST_TAB_SOUND && kb_audio_active_voices() > 0;   /* the playhead moves */
    bool game = a->play && !a->play->paused;
    bool page = false;   /* something on the page itself moves */
    if (a->has_project) switch (a->view) {
    case ST_VIEW_SPRITE: page = a->playing; break;
    case ST_VIEW_TILESET: page = a->sel_ts >= 0 && a->sel_ts < a->proj.nts && st_tileset_anim_with(&a->proj.ts[a->sel_ts], a->sel_tile, &(int){ 0 }) >= 0; break;
    case ST_VIEW_PARTICLES: page = true; break;
    case ST_VIEW_SCENE: page = a->scene_playing; break;
    case ST_VIEW_MAP: page = !a->map_still && a->sel_map >= 0 && a->sel_map < a->proj.nmap && st_map_moves(&a->proj, &a->proj.map[a->sel_map]); break;
    case ST_VIEW_LEARN: page = a->learn_play && !a->learn_play->paused; break;
    default: break;
    }
    return page || sound || game || st_ui_text_pending(a->ui);
}

/* ------------------------------------------------------------------ tabs and views */
st_tab st_view_tab(st_view v) {
    switch (v) {
    case ST_VIEW_SPRITE: case ST_VIEW_TILESET: case ST_VIEW_PARTICLES: return ST_TAB_ART;
    case ST_VIEW_SFX: case ST_VIEW_TUNE: case ST_VIEW_AUDIO: case ST_VIEW_SONG: return ST_TAB_SOUND;
    case ST_VIEW_MAP: case ST_VIEW_MAT3: case ST_VIEW_MODEL: return ST_TAB_WORLD;
    case ST_VIEW_OBJECT: return ST_TAB_OBJECTS;
    case ST_VIEW_SCRIPT: case ST_VIEW_IMPORT: case ST_VIEW_LEARN: return ST_TAB_SCRIPTS;
    default: return ST_TAB_GAME;
    }
}

void st_app_show(st_app *a, st_view v) {
    if (v < 0 || v >= ST_VIEW_COUNT) v = ST_VIEW_GUIDE;
    a->view = v;
    /* the events page belongs to the tab of whose events they are */
    a->tab = v == ST_VIEW_EVENTS ? (a->ev_kind == ST_OWN_MAP || a->ev_kind == ST_OWN_THING ? ST_TAB_WORLD : a->ev_kind == ST_OWN_OBJECT ? ST_TAB_OBJECTS : ST_TAB_GAME)
                                 : st_view_tab(v);
    a->tab_view[a->tab] = v;
    a->tab_ev[a->tab].kind = a->ev_kind;
    a->tab_ev[a->tab].owner = a->ev_owner;
}

void st_app_events(st_app *a, int owner_kind, int owner) {
    a->ev_kind = owner_kind;
    a->ev_owner = owner_kind == ST_OWN_GAME ? 0 : owner;
    if (owner_kind == ST_OWN_MAP) a->sel_map = owner;
    if (owner_kind == ST_OWN_OBJECT) a->sel_obj = owner;
    if (owner_kind == ST_OWN_THING) { a->sel_map = ST_THING_MAP(owner); a->w3_sel = ST_THING_INDEX(owner); }
    st_app_show(a, ST_VIEW_EVENTS);
}

void st_app_tab(st_app *a, st_tab t) {
    if (t < 0 || t >= ST_TAB_COUNT) t = ST_TAB_GAME;
    static const st_view home[ST_TAB_COUNT] = { [ST_TAB_GAME] = ST_VIEW_GUIDE, [ST_TAB_ART] = ST_VIEW_SPRITE, [ST_TAB_SOUND] = ST_VIEW_SFX,
        [ST_TAB_WORLD] = ST_VIEW_MAP, [ST_TAB_OBJECTS] = ST_VIEW_OBJECT, [ST_TAB_SCRIPTS] = ST_VIEW_SCRIPT };
    st_view v = a->tab_view[t];
    if (v == ST_VIEW_EVENTS) {   /* the events that were open there (an object's, a map's, the game's), if they still are */
        int k = a->tab_ev[t].kind, o = a->tab_ev[t].owner;
        st_tab of = k == ST_OWN_MAP || k == ST_OWN_THING ? ST_TAB_WORLD : k == ST_OWN_OBJECT ? ST_TAB_OBJECTS : ST_TAB_GAME;
        /* another object or map chosen meanwhile (Find, a click on a map) is the one wanted now */
        bool there = k == ST_OWN_GAME || (k == ST_OWN_OBJECT && o == a->sel_obj) || (k == ST_OWN_MAP && o == a->sel_map) ||
                     (k == ST_OWN_THING && ST_THING_MAP(o) == a->sel_map);
        if (of == t && there) st_app_events(a, k, o);
        else st_app_show(a, home[t]);
        return;
    }
    st_app_show(a, st_view_tab(v) == t ? v : home[t]);
}

/* ------------------------------------------------------------------ small widgets */
static int label_w(st_app *a) { return st_ui_px(a->ui, 110); }

static void text_field(st_app *a, const char *label, char *model, int cap) {
    mu_Context *ctx = &a->ui->mu;
    mu_layout_row(ctx, 2, (int[]){ label_w(a), -1 }, 0);
    mu_label(ctx, label);
    char buf[256];
    snprintf(buf, sizeof buf, "%s", model);
    mu_Id id = mu_get_id(ctx, label, (int)strlen(label));
    mu_Rect r = mu_layout_next(ctx);
    int res = mu_textbox_raw(ctx, buf, cap < (int)sizeof buf ? cap : (int)sizeof buf, id, r, cap <= ST_NAME_MAX ? MU_OPT_SELECTALL : 0);
    st_ui_register(a->ui, label, r);
    if ((res & MU_RES_CHANGE) && strcmp(buf, model)) {
        change_grouped(a);
        snprintf(model, (size_t)cap, "%s", buf);
    }
}

/* a box for a file's path: not part of the project (no undo step), and as long as the model is */
static void path_field(st_app *a, const char *label, char *model, int cap) {
    mu_Context *ctx = &a->ui->mu;
    mu_layout_row(ctx, 2, (int[]){ label_w(a), -1 }, 0);
    mu_label(ctx, label);
    mu_Id id = mu_get_id(ctx, label, (int)strlen(label));
    mu_Rect r = mu_layout_next(ctx);
    mu_textbox_raw(ctx, model, cap, id, r, MU_OPT_SELECTALL);
    st_ui_register(a->ui, label, r);
}
void st_path_field(st_app *a, const char *label, char *model, int cap) { path_field(a, label, model, cap); }

static struct st_field *field_of(st_app *a, const char *key) {
    static struct st_field none;                 /* (out of memory) */
    char k[sizeof none.key];
    snprintf(k, sizeof k, "%s", key);
    for (int i = 0; i < a->nfields; i++) {       /* boxes are drawn in the same order every frame: the next is usually right */
        int at = (a->next_field + i) % a->nfields;
        if (!strcmp(a->fields[at]->key, k)) { a->next_field = at + 1; return a->fields[at]; }
    }
    if (a->nfields == a->cap_fields) {
        int cap = a->cap_fields ? a->cap_fields * 2 : 128;
        struct st_field **f = realloc(a->fields, (size_t)cap * sizeof *f);
        if (!f) return &none;
        a->fields = f;
        a->cap_fields = cap;
    }
    struct st_field *f = calloc(1, sizeof *f);   /* its own allocation: microui knows a slider by the address of its value */
    if (!f) return &none;
    memcpy(f->key, k, sizeof k);
    a->fields[a->nfields++] = f;
    a->next_field = a->nfields;
    return f;
}

/* a box that keeps what is typed until it is left was drawn: is it being typed in? */
static bool field_typing(st_app *a, struct st_field *f, mu_Id id, mu_Rect r) {
    f->drawn = a->frame_no;
    f->r = r;
    if (a->ui->mu.focus != id) return false;
    f->editing = true;
    a->typing = f;
    return true;
}

/* a box you type a whole number into. What is typed counts when you press Return or click somewhere else; a
 * number outside lo..hi is brought into range (and the status line says so), anything else puts the old value
 * back. Returns true with *v set when the value changed. Registered under `key` for tests. */
static bool typed_int(st_app *a, const char *key, int *v, int lo, int hi) {
    mu_Context *ctx = &a->ui->mu;
    struct st_field *f = field_of(a, key);
    char *text = f->text;
    bool *editing = &f->editing;
    mu_Id id = mu_get_id(ctx, key, (int)strlen(key));
    if (!*editing) snprintf(text, sizeof f->text, "%d", *v);
    mu_Rect r = mu_layout_next(ctx);
    int res = mu_textbox_raw(ctx, text, (int)sizeof f->text, id, r, MU_OPT_SELECTALL);
    st_ui_register(a->ui, key, r);
    if (field_typing(a, f, id, r)) return false;
    if (!*editing && !(res & MU_RES_SUBMIT)) return false;
    *editing = false;
    char *end = NULL;
    long n = strtol(text, &end, 10);
    while (end && *end == ' ') end++;
    if (!end || end == text || *end) {
        if (text[0]) st_app_message(a, true, "Type a whole number from %d to %d", lo, hi);
        return false;
    }
    if (n < lo || n > hi) {
        st_app_message(a, true, "%ld is out of range: it must be %d to %d, so it is now %d", n, lo, hi, n < lo ? lo : hi);
        n = n < lo ? lo : hi;
    }
    if ((int)n == *v) return false;
    *v = (int)n;
    return true;
}

/* a typed number that is part of the project: one undo step per change */
static bool number_field(st_app *a, const char *key, int *v, int lo, int hi) {
    int nv = *v;
    if (!typed_int(a, key, &nv, lo, hi)) return false;
    change(a);
    *v = nv;
    return true;
}

static bool slider_field(st_app *a, const char *key, int *v, int lo, int hi) {
    mu_Context *ctx = &a->ui->mu;
    mu_Real *f = &field_of(a, key)->v;
    *f = (mu_Real)*v;
    mu_push_id(ctx, key, (int)strlen(key));
    int res = mu_slider_ex(ctx, f, (mu_Real)lo, (mu_Real)hi, 1, "%.0f", MU_OPT_ALIGNCENTER);
    mu_pop_id(ctx);
    st_ui_register(a->ui, key, a->ui->mu.last_rect);
    int nv = (int)lroundf(*f);
    if ((res & MU_RES_CHANGE) && nv != *v) {
        change_grouped(a);
        *v = nv;
        return true;
    }
    return false;
}

void st_app_change(st_app *a) { change(a); }
void st_app_change_grouped(st_app *a) { change_grouped(a); }
int st_label_w(st_app *a) { return label_w(a); }
void st_text_field(st_app *a, const char *label, char *model, int cap) { text_field(a, label, model, cap); }
bool st_number_field(st_app *a, const char *key, int *v, int lo, int hi) { return number_field(a, key, v, lo, hi); }
bool st_typed_number(st_app *a, const char *key, int *v, int lo, int hi) { return typed_int(a, key, v, lo, hi); }

/* a text box that keeps what is typed while it has the focus, so it can be empty or not yet valid; returns true
 * when the text changed, with it in out. When the box loses the focus it shows `current` again. */
bool st_edit_text(st_app *a, const char *key, const char *current, char *out, int cap) {
    mu_Context *ctx = &a->ui->mu;
    struct st_field *f = field_of(a, key);
    char *text = f->text;
    int tcap = (int)sizeof f->text < cap ? (int)sizeof f->text : cap;
    mu_Id id = mu_get_id(ctx, key, (int)strlen(key));
    if (!f->editing) snprintf(text, (size_t)tcap, "%s", current);
    mu_Rect r = mu_layout_next(ctx);
    int res = mu_textbox_raw(ctx, text, tcap, id, r, tcap <= ST_NAME_MAX ? MU_OPT_SELECTALL : 0);
    st_ui_register(a->ui, key, r);
    f->drawn = a->frame_no;
    f->editing = ctx->focus == id;
    if (!(res & MU_RES_CHANGE)) return false;
    snprintf(out, (size_t)cap, "%s", text);
    return true;
}

bool st_inline_text(st_app *a, const char *key, char *model, int cap) {
    mu_Context *ctx = &a->ui->mu;
    char buf[256];
    snprintf(buf, sizeof buf, "%s", model);
    mu_Id id = mu_get_id(ctx, key, (int)strlen(key));
    mu_Rect r = mu_layout_next(ctx);
    int res = mu_textbox_raw(ctx, buf, cap < (int)sizeof buf ? cap : (int)sizeof buf, id, r, cap <= ST_NAME_MAX ? MU_OPT_SELECTALL : 0);
    st_ui_register(a->ui, key, r);
    if ((res & MU_RES_CHANGE) && strcmp(buf, model)) {
        change_grouped(a);
        snprintf(model, (size_t)cap, "%s", buf);
        return true;
    }
    return false;
}

/* seconds with one decimal ("2.5"), kept as tenths; one undo step per change */
bool st_tenths_field(st_app *a, const char *key, int *v, int lo, int hi) {
    mu_Context *ctx = &a->ui->mu;
    struct st_field *f = field_of(a, key);
    char *text = f->text;
    bool *editing = &f->editing;
    mu_Id id = mu_get_id(ctx, key, (int)strlen(key));
    if (!*editing) snprintf(text, sizeof f->text, "%d.%d", *v / 10, *v % 10);
    mu_Rect r = mu_layout_next(ctx);
    int res = mu_textbox_raw(ctx, text, (int)sizeof f->text, id, r, MU_OPT_SELECTALL);
    st_ui_register(a->ui, key, r);
    if (field_typing(a, f, id, r)) return false;
    if (!*editing && !(res & MU_RES_SUBMIT)) return false;
    *editing = false;
    char *end = NULL;
    double d = strtod(text, &end);
    while (end && *end == ' ') end++;
    if (!end || end == text || *end) {
        if (text[0]) st_app_message(a, true, "Type a number of seconds, like 2 or 0.5");
        return false;
    }
    long n = lround(d * 10);
    if (n < lo || n > hi) {
        n = n < lo ? lo : hi;
        st_app_message(a, true, "Seconds must be %d.%d to %d.%d, so it is now %ld.%ld", lo / 10, lo % 10, hi / 10, hi % 10, n / 10, n % 10);
    }
    if ((int)n == *v) return false;
    change(a);
    *v = (int)n;
    return true;
}
bool st_int_box(st_app *a, const char *key, int *v, int lo, int hi) { return typed_int(a, key, v, lo, hi); }
const uint32_t *st_pal_colours(const st_app *a, int pal) { return a->proj.pal[pal >= 0 && pal < a->proj.npal ? pal : 0].c; }

static void begin_bar_window(st_app *a, const char *name, mu_Rect r, int extra) {
    mu_Context *ctx = &a->ui->mu;
    mu_Container *c = mu_get_container(ctx, name);
    if (c) c->rect = r;
    mu_begin_window_ex(ctx, name, r, MU_OPT_NOTITLE | MU_OPT_NORESIZE | MU_OPT_NOCLOSE | extra);
}
static void begin_panel_window(st_app *a, const char *name, mu_Rect r) { begin_bar_window(a, name, r, 0); }

/* ------------------------------------------------------------------ start screen */
static int cmp_str(const void *x, const void *y) { return strcmp(*(char *const *)x, *(char *const *)y); }

static void start_screen(st_app *a, int W, int H) {
    mu_Context *ctx = &a->ui->mu;
    int w = st_ui_px(a->ui, 560), h = H - st_ui_px(a->ui, 80);
    if (w > W - 20) w = W - 20;
    begin_panel_window(a, "##start", mu_rect((W - w) / 2, st_ui_px(a->ui, 40), w, h));
    st_heading(a->ui, "Kirabako Studio");
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    mu_label(ctx, "Make games for the five-colour console, no code needed.");
    st_heading(a->ui, "New project");
    text_field(a, "Name", a->new_name, sizeof a->new_name);
    {
        /* start from: an empty project or a template (a small finished game to change) */
        bool have[ST_TEMPLATE_COUNT];
        int nt = 0;
        for (int i = 0; i < ST_TEMPLATE_COUNT; i++) {
            char path[1200];
            snprintf(path, sizeof path, "%s/%s", a->templates_dir, ST_TEMPLATES[i].folder);
            have[i] = exists(path);
            nt += have[i];
        }
        if (a->new_template > 0 && !have[a->new_template - 1]) a->new_template = 0;
        if (nt) {
            int bw = (mu_get_current_container(ctx)->body.w - label_w(a) - st_ui_px(a->ui, 40)) / (ST_TEMPLATE_COUNT + 1);
            int long_w = st_font_width(a->ui->font, ST_TEMPLATES[2].label, -1) + 2 * ctx->style->padding;   /* Shoot-'em-up */
            if (long_w > bw) bw -= (long_w - bw + ST_TEMPLATE_COUNT - 1) / ST_TEMPLATE_COUNT;
            else long_w = bw;
            mu_layout_row(ctx, ST_TEMPLATE_COUNT + 2, (int[]){ label_w(a), bw, bw, bw, long_w, bw, bw }, 0);
            mu_label(ctx, "Start from");
            if (st_button_on(a->ui, "Empty##tpl", a->new_template == 0)) a->new_template = 0;
            for (int i = 0; i < ST_TEMPLATE_COUNT; i++) {
                char label[80];
                snprintf(label, sizeof label, "%s##tpl", ST_TEMPLATES[i].label);
                if (have[i] && st_button_on(a->ui, label, a->new_template == i + 1)) a->new_template = i + 1;
                else if (!have[i]) mu_label(ctx, "");
            }
            mu_layout_row(ctx, 2, (int[]){ label_w(a), -1 }, 0);
            mu_label(ctx, "");
            mu_label(ctx, a->new_template ? ST_TEMPLATES[a->new_template - 1].about : "Nothing yet: you make it all, step by step");
        }
    }
    mu_layout_row(ctx, 2, (int[]){ label_w(a), -1 }, 0);
    mu_label(ctx, "");
    if (st_button(a->ui, "Create"))
        st_app_new_from_template(a, a->new_name, a->new_template ? ST_TEMPLATES[a->new_template - 1].folder : NULL);

    /* examples: each opens as a copy in the projects folder */
    {
        char *ex[16];
        int nex = 0;
        DIR *d = opendir(a->examples_dir);
        if (d) {
            struct dirent *e;
            while ((e = readdir(d)) && nex < 16) {
                size_t l = strlen(e->d_name);
                if (l > 7 && !strcmp(e->d_name + l - 7, ".kbproj")) ex[nex++] = strdup(e->d_name);
            }
            closedir(d);
        }
        qsort(ex, (size_t)nex, sizeof ex[0], cmp_str);
        if (nex > 0) {
            st_heading(a->ui, "Examples");
            mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
            mu_label(ctx, "Finished games to play and take apart. Each opens as your own copy.");
        }
        static const struct { const char *folder, *about; } ABOUT[] = {
            { "Lantern Meadow.kbproj", "The full example: a platformer using every part" },
            { "Block Drop.kbproj", "Falling blocks: a whole game in one script" },
            { "Star Patrol.kbproj", "A space shooter: waves of enemies and a mothership" },
            { "The Locked Study.kbproj", "Point and click: look around a room and escape" },
            { "Hero of the Glade.kbproj", "Sword adventure: a cave, a key, a guardian" },
            { "Crystal Quest.kbproj", "Turn-based role-playing: battles, magic, levels" },
            { "Pebble Cup.kbproj", "A 3D kart racer: two circuits, three rivals, drifting" },
            { "Lantern Parade.kbproj", "A rhythm game: its steps are notes in the music editor" },
        };
        for (int i = 0; i < nex; i++) {
            if (!ex[i]) continue;
            char label[300];
            snprintf(label, sizeof label, "%.*s##example", (int)(strlen(ex[i]) - 7), ex[i]);
            const char *about = "";
            for (size_t k = 0; k < sizeof ABOUT / sizeof ABOUT[0]; k++)
                if (!strcmp(ex[i], ABOUT[k].folder)) about = ABOUT[k].about;
            mu_layout_row(ctx, 2, (int[]){ st_ui_px(a->ui, 170), -1 }, 0);
            if (st_button(a->ui, label)) st_app_open_example(a, ex[i]);
            mu_label(ctx, about);
        }
        for (int i = 0; i < nex; i++) free(ex[i]);
    }
    st_heading(a->ui, "Open");
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    char where[1200];
    snprintf(where, sizeof where, "Projects in %s", a->projects_dir);
    mu_label(ctx, where);
    char **names = NULL;
    int n = 0, cap = 0;
    DIR *d = opendir(a->projects_dir);
    if (d) {
        struct dirent *e;
        while ((e = readdir(d))) {
            size_t l = strlen(e->d_name);
            if (l <= 7 || strcmp(e->d_name + l - 7, ".kbproj")) continue;
            if (n == cap) {
                int nc = cap ? cap * 2 : 64;
                char **np = realloc(names, (size_t)nc * sizeof *np);
                if (!np) break;
                names = np;
                cap = nc;
            }
            if ((names[n] = strdup(e->d_name))) n++;
        }
        closedir(d);
    }
    if (n) qsort(names, (size_t)n, sizeof names[0], cmp_str);
    mu_push_id(ctx, "projects", 8);   /* a project called Create is not the Create button */
    for (int i = 0; i < n; i++) {
        char label[300];
        snprintf(label, sizeof label, "%.*s", (int)(strlen(names[i]) - 7), names[i]);
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        if (st_button(a->ui, label)) {
            char dir[1400];
            snprintf(dir, sizeof dir, "%s/%s", a->projects_dir, names[i]);
            st_app_open(a, dir);
        }
    }
    if (n == 0) { mu_layout_row(ctx, 1, (int[]){ -1 }, 0); mu_label(ctx, "(none yet)"); }
    mu_pop_id(ctx);
    for (int i = 0; i < n; i++) free(names[i]);
    free(names);
    path_field(a, "Folder", a->open_path, sizeof a->open_path);
    mu_layout_row(ctx, 2, (int[]){ label_w(a), -1 }, 0);
    mu_label(ctx, "");
    if (st_button(a->ui, "Open folder") && a->open_path[0]) st_app_open(a, a->open_path);
    mu_end_window(ctx);
}

/* ------------------------------------------------------------------ help */
typedef struct help_text { const char *title, *body; } help_text;
static const help_text HELP_3D = { "3D maps: levels built from blocks",
    "A 3D map is a grid of blocks you build with the mouse, things you put on it, and where the player starts. Build "
    "adds a block on the side you click (or on the grid, at its layer: - and + move the grid up and down), Remove takes "
    "one away, Paint gives one another material. Shape ground makes hills and hollows. Put things puts a shape or a model there as scenery, a pickup, the "
    "goal, a hazard, a sign or an invisible trigger (the map's events can run when the player reaches it). Choose picks "
    "a thing to change on the Thing page (where it can have events of its own), or drags it. Right-drag (or the Turn buttons) turns the view, the wheel goes "
    "nearer and farther, middle-drag slides it. World has the size, sky, light, fog, the camera and the player; Game view "
    "shows it through the game's camera. Materials (on the left) say how blocks and things are coloured." };
static const help_text HELP[ST_VIEW_COUNT] = {
    [ST_VIEW_GUIDE] = { "Start here",
        "A game is made left to right along the tabs at the top. Game: colours and settings. Art: draw pictures. "
        "World: build levels with them. Objects: decide what things do. Scripts: optional Lua code, for when the "
        "ready-made behaviours are not enough. You never have to write code. Press Play at any time to try the game." },
    [ST_VIEW_SETTINGS] = { "Game settings",
        "The game's name and who made it, and the sizes new sprites, tile sets and maps start with. Any size can be "
        "typed: the console's own limits are sprites and tiles of up to 256 pixels on a side and maps "
        "of up to 1024 cells on a side. Bigger things use more of the console's memory." },
    [ST_VIEW_PALETTE] = { "Colours",
        "Every Kirabako game shows five colours at a time; a palette is one set of five. Click a colour to change it. "
        "Make more palettes if parts of your game need other colours: each sprite, tile set and map chooses the palette "
        "it is shown in." },
    [ST_VIEW_FLAGS] = { "Tile flags",
        "Flags are labels you put on tiles to make them special. Eight are built in and work by themselves: one-way, "
        "ladder, water, hazard, slippery, bouncy, breakable and goal. Make your own here: each comes with a Lua script "
        "that says what happens when something touches, stands on or leaves a tile with that flag. Put flags on tiles "
        "in the tile set editor (Art tab, + Flag)." },
    [ST_VIEW_EXPORT] = { "Export: the game as a cartridge",
        "Makes the game into a cartridge every Kirabako runs: a folder and one .kbx file. First say what the console "
        "shows about it (name, description, icon). Export writes both and checks every file the way the console will "
        "read it; anything wrong is listed here. Then copy the .kbx to an SD card (the console finds it when the card is "
        "put in), to an RG CubeXX's card (KIRABAKO or SHARE: the game appears in the Library), or to the simulator's "
        "Library. Play still tries the game straight away." },
    [ST_VIEW_SCREENS] = { "Title and end screens",
        "The title screen comes before the first map and waits for A. The end screen comes after the last map's "
        "goal (or a Win the game action) and shows the score; A goes back to the title. Each can have a picture (any "
        "sprite, made bigger), a big title, a line of text and a blinking prompt. Write {score} or {name of a "
        "variable} in a text to show its value. Switch a screen off to skip it. Arriving says how "
        "the picture changes as the screen comes; Best scores adds a table of the five best after the end screen." },
    [ST_VIEW_DIALOGUE] = { "Dialogue: people talking",
        "A dialogue is a conversation shown in a box: who speaks, a portrait (any sprite) and the words, typed out a "
        "letter at a time. A shows the next box. The last line can offer choices (Up and Down, then A): a choice can set "
        "a variable and go on to another dialogue, so talks can branch. To start one, give an object an event \"When the "
        "player talks to it\" (A next to it) with the action Show dialogue; events wait until the talk is over. "
        "Scripts use game.dialogue(\"name\"). Write {score} or {a variable} in the words to show its value." },
    [ST_VIEW_MENUS] = { "Menus and text",
        "How dialogue boxes and menus look in the whole game: the font (the console's own, or one of four others), "
        "the box (plain, rounded, double or with a shadow), its colours, how fast words are typed out, and a sound for "
        "the letters. Below, the ready-made menus: a pause menu on START, lives with a Game over menu, and a menu on "
        "the title screen (Start, and How to play showing one of your dialogues). The preview shows each in your "
        "first map's colours." },
    [ST_VIEW_PLAYER] = { "Player settings: a game more people can play",
        "Games made here can have a Settings menu, for the person playing: other buttons for the same things, a palette "
        "that is easier to see, a slower game, no flashes or shaking, words shown at once. It opens from the pause menu, "
        "from an item of the title menu (Open the settings), or with SELECT on a title screen without a menu. What the "
        "player chooses is remembered. You choose here what it offers; nothing else in the game needs changing." },
    [ST_VIEW_LANGS] = { "Languages: the game in other words",
        "Every text of the game is listed here by itself: dialogue, messages, signs, the title, menus, the HUD, and words "
        "in scripts. Add a language and write each text in it; what you leave empty is shown in the game's own language. "
        "The ready-made menus' words are already there in French, German, Spanish, Italian and Portuguese. The player "
        "chooses the language in the game's Settings menu (or the first time the game starts). To have someone else "
        "translate, save the table: any spreadsheet opens it." },
    [ST_VIEW_LEARN] = { "Learn Lua: your first code",
        "Short lessons for people who have never written code. Each one explains a few new words, then shows an example "
        "with a note on every line. The little screen runs the example; change the code and it runs again by itself "
        "(Reset code puts it back). Click the screen to use your keyboard there. Part 1 is Lua itself, part 2 is scripts "
        "for objects in your Studio games, part 3 builds a whole game in four steps. The Lua cheat sheet (bottom right) "
        "is there whenever you need it." },
    [ST_VIEW_VARS] = { "Variables",
        "A variable is a named number the game remembers, like coins, keys or stars (lives are ready-made: Menus & text, "
        "Lives; the game over comes with them). Events change it (Set a variable, "
        "Add to a variable) and check it (only if coins is at least 3). Scripts use game.var(\"coins\") and "
        "game.set_var(\"coins\", 3). Show on screen puts it under the score while you play. Every new game starts each "
        "variable at its start value." },
    [ST_VIEW_EVENTS] = { "Events: when this happens, do that",
        "An event is a rule. Choose when it happens (when it starts, every frame, every few seconds, when a button is "
        "pressed, when the player touches an object or gets to a place, when the last enemy is gone), optionally a "
        "condition (only if a variable is at least some number), then the actions, done in order from the top. Those after "
        "Otherwise are done when the condition is not so. Wait pauses before the next action. No code needed; "
        "Show as Lua shows the same event written in Lua, to learn from." },
    [ST_VIEW_SFX] = { "Sound effects: made from settings",
        "A sound effect is made by the console's synthesiser from a few settings, so it costs almost no space. Press "
        "one of the ready-made kinds (Jump, Coin, Hit, ...) to start, then Play and change it: the wave is the kind of "
        "tone, the pitch can slide from start to end, attack / hold / decay are how it fades in, stays and fades out, "
        "vibrato wobbles the pitch, and the jump changes the pitch partway through (like a coin's ding). Mutate makes "
        "a small random change. Events play it with Play a sound; scripts with game.sound(\"name\"). Name an effect "
        "jump, collect, hurt, stomp, bounce, break, next map, win or start and the game plays it at that moment in place "
        "of its own beep." },
    [ST_VIEW_TUNE] = { "Tunes: music, a step at a time",
        "A tune has four channels (usually melody, bass, chords and drums). Each column is a step (a sixteenth note; "
        "four steps make a beat) and each row a note. Click a square to put a note there, click a note to take it "
        "away, and drag a note's right end to make it longer or shorter. Effects: pick one (Trill, Vibrato, Slide, "
        "Bend, a chord, Short, Echo) and click notes to give it to them; Notes goes back to placing notes. Choose each "
        "channel's wave, volume and how quickly its notes fade. Play hears it. Maps, the title and end screens loop a "
        "tune as their music." },
    [ST_VIEW_SCENE] = { "Cutscenes: little films in the game",
        "A cutscene is a timeline on one map: the camera glides from place to place, objects walk along their keys, and "
        "cues happen at their time (dialogue, a message, a sound, music, waiting for A, a variable set, a shake, a flash, "
        "particles). The game stands still while it plays. Move the playhead along the top of the timeline to see any "
        "moment; add keys and cues at the playhead; drag them along to retime them, or drag on the preview to move the "
        "chosen key. Play it with the event action Play a cutscene." },
    [ST_VIEW_HUD] = { "HUD: what is shown over the game",
        "The HUD is what stays on the screen while the game is played: the score, lives, a health bar, a row of hearts, "
        "a timer, a mini-map. Until you make your own, the game shows the score, lives and the variables marked "
        "\"show\". Make your own to add items and drag them where you want them on the preview; each can show always "
        "or only when a variable says so (a key icon only once the key is found)." },
    [ST_VIEW_PARTICLES] = { "Particles: sparkles, smoke, rain",
        "Particles are many tiny dots that fly, fall and change colour: a sparkle when a coin is taken, an explosion, "
        "smoke from a chimney, rain over a whole map. A burst goes off once; a stream keeps going at its place; weather "
        "covers the whole screen. Start from one of the kinds, then change the numbers and watch the preview (it is the "
        "game's own particles). Use them with the event action Show particles, or as a map's Particles (World tab). Drawn "
        "as: any sprite of yours instead of squares (leaves, hearts, puffs of smoke)." },
    [ST_VIEW_SONG] = { "Songs: music on a piano roll",
        "A song has up to eight tracks; each has an instrument — a waveform (square, triangle, sawtooth, sine, noise) or "
        "a sample from your audio files — with its envelope (attack, decay, sustain, release), a slide in and vibrato. "
        "Pick a track on the left; its notes are bright in the roll, the other tracks faint. Click and drag in the roll "
        "to draw a note, drag a note to move it, drag its right end to change its length, right-click to delete; "
        "Shift-click or Shift-drag selects, the velocity lane under the roll sets how loud each note is. The grid "
        "buttons choose what notes snap to. Click the ruler to put the cursor there (Play starts there), drag on it to "
        "set the loop. The strip at the top shows the whole song: drag across bars to copy, paste or clear them in every "
        "track. Markers name places, and a Tempo change makes the song faster or slower from there on. Once the roll is clicked: Space plays, Delete deletes, the arrows move notes, " ST_CMD "+C / V copy and paste, "
        "and with Keys on the keyboard is a piano (Z S X D C ... and Q 2 W 3 E ...); Record writes what you play. Songs "
        "cost little room in a game: the console plays the notes itself. Maps, screens and Play music use them like "
        "tunes; scripts have kb.song_beat() for music games." },
    [ST_VIEW_AUDIO] = { "Audio files",
        "Bring in sounds and music made elsewhere: a WAV, Ogg Vorbis, MP3 or FLAC file, or a tracker module (XM or MOD, "
        "played through once into a recording); a MIDI file becomes a song. Audio is made into the console's kind of "
        "sound (one channel, 22,050 samples a second); Trim silence cuts quiet bits at the start and end, Normalise "
        "makes it as loud as it can be. Drag across its picture to choose a part: use only that part, or loop it "
        "(music plays the start once, then repeats the green part). Its note lets a song's sample play it in tune. "
        "In the game: small (Ogg) keeps long music from making the game big; the project keeps the full recording." },
    [ST_VIEW_SPRITE] = { "Sprites: pictures of things",
        "Sprites are the pictures of the player, enemies, coins and anything else that is not part of the level. Pick a "
        "tool and a colour, then draw on the big canvas. Each frame is one picture; add frames and an animation to "
        "flip through them (Animate plays it). The blue cross is the origin, the point that is put where you place "
        "the object on a map; the pink box is the hit box, the part that touches things. Size changes the canvas." },
    [ST_VIEW_TILESET] = { "Tile sets: pieces of a level",
        "Tiles are the squares you paint maps with. Click a tile in the list on the right to choose it, then draw it; + Tile "
        "adds another. Collision on means solid: things stand on it and walls stop them. + Flag gives the tile a "
        "special behaviour such as ladder, water or hazard. Add from sprite cuts one of your sprites into tiles. "
        "Animate this tile adds frames: water, lamps, conveyor belts move on every map. Make auto-tiles makes a set that "
        "draws its own edges as you paint; the one with 47 also has the corners inside a bend." },
    [ST_VIEW_MAT3] = { "3D materials: how surfaces look",
        "A material colours the blocks and things of 3D maps in the five colours: shaded from a dark colour in shadow to a "
        "light one in full light, one colour everywhere, a glow that never goes dark, hard cartoon bands, or a sprite drawn "
        "on every face. Flat faces give a cut-gem look; dithering mixes two colours where the light is between them. The "
        "preview turns a ball, a block or a teapot under the light so you can see it." },
    [ST_VIEW_MODEL] = { "3D models: shapes from other tools",
        "Import an OBJ file made in Blender, MagicaVoxel or another 3D tool, then put it on 3D maps (Put things, or as the "
        "player). Only its shape is used: a thing made from it is coloured by the material you give that thing. Size sets "
        "how big it starts (its longest side, in tenths of a block); it stands on its base unless you keep the place it "
        "was made at. If it lies on its side, turn on z up." },
    [ST_VIEW_MAP] = { "Maps: your levels",
        "Choose a tile on the right and paint the map with the mouse. Paint draws, Erase removes, Fill fills an area, "
        "Box draws a rectangle, Pick copies a tile from the map. Back is drawn behind everything, Main is the layer with "
        "collision, Front is drawn in front of objects. To place an object, choose it in the Objects list on the right "
        "and click the map. Every map needs a player. Scroll (or hold the right mouse button and drag, or click the "
        "mini-map) to look around. Areas marks places by dragging: an event can start when the player gets "
        "there. Map settings has the name, size, tiles and colours, and Moving backgrounds: hills, clouds, stars or your own "
        "pictures that move more slowly than the map." },
    [ST_VIEW_OBJECT] = { "Objects: what things do",
        "An object is a thing in the game: the player, an enemy, a coin, a door. Give it a sprite and a behaviour, "
        "which is what it does by itself (a player, an enemy, a coin, a moving platform, a shot, a checkpoint); behaviours are "
        "ready-made, so you only choose speeds and values. The first "
        "object you make is the player. For anything else, give the object a script: Lua functions that run when it "
        "appears (on_start), every frame (on_update) and when the player touches it (on_touch)." },
    [ST_VIEW_SCRIPT] = { "Scripts: optional Lua code",
        "A script does nothing until an object or a tile flag uses it (choose it in that object's or flag's Script "
        "menu). The editor checks the code as you type and lists what you can use: type kb. or game. (Tab picks; the line "
        "under the code says what a call takes and does; marks in the margin show mistakes). Scripts can use game.score(), game.add_score(n), "
        "game.var(name), game.set_var(name, n), game.add_var(name, n), game.message(text), game.sound(name), "
        "game.shake(seconds), game.spawn(name, x, y), game.objects(name), game.player, game.hurt(object), "
        "game.get_tile(x, y), game.set_tile(x, y, tile), game.find_tile(tile), game.next_map(), game.go_map(name), "
        "game.win() and the console's kb functions (docs/LUA_API.md)." },
    [ST_VIEW_IMPORT] = { "Import a Lua file",
        "Drop a .lua file on this window, or paste its full path, and press Import. The code is copied into the project, so later changes "
        "to the original file do not affect the game." },
};

/* draws `text` wrapped to `width` from (x, y) like mu_text does; returns the number of lines */
static int wrap_lines(mu_Context *ctx, mu_Font font, const char *text, int x, int y, int width, int lh, mu_Color col, bool draw) {
    int lines = 0;
    const char *p = text, *start, *end;
    do {
        int w = 0;
        start = end = p;
        do {
            const char *word = p;
            while (*p && *p != ' ' && *p != '\n') p++;
            w += ctx->text_width(font, word, (int)(p - word));
            if (w > width && end != start) break;
            w += ctx->text_width(font, p, 1);
            end = p++;
        } while (*end && *end != '\n');
        if (draw) mu_draw_text(ctx, font, start, (int)(end - start), mu_vec2(x, y + lines * lh), col);
        lines++;
        p = end + 1;
    } while (*end);
    return lines;
}

/* the height left in the editor from the next row down to its bottom, keeping `below` for rows after it */
int st_space_left(st_app *a, int below) {
    mu_Context *ctx = &a->ui->mu;
    mu_Layout *l = &ctx->layout_stack.items[ctx->layout_stack.idx - 1];
    mu_Container *c = mu_get_current_container(ctx);
    int y = l->body.y + l->next_row, bottom = c->body.y + c->body.h - ctx->style->padding;
    return bottom - y - below;
}

/* a row's height (buttons, labels, text boxes) with the gap under it */
/* where a w×h image goes inside box: centred, whole-pixel zoom when it fits, shrunk to fit when it is larger */
mu_Rect st_fit(mu_Rect box, int w, int h) {
    if (w < 1 || h < 1 || box.w < 1 || box.h < 1) return mu_rect(box.x, box.y, 0, 0);
    int z = box.w / w < box.h / h ? box.w / w : box.h / h, dw, dh;
    if (z >= 1) { dw = w * z; dh = h * z; }
    else if ((long)box.w * h <= (long)box.h * w) { dw = box.w; dh = (int)((long)h * box.w / w); }
    else { dh = box.h; dw = (int)((long)w * box.h / h); }
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;
    return mu_rect(box.x + (box.w - dw) / 2, box.y + (box.h - dh) / 2, dw, dh);
}

int st_row_h(st_app *a) { return st_font_height(a->ui->font) + 2 * a->ui->mu.style->padding + a->ui->mu.style->spacing; }

void st_paragraph(st_app *a, const char *text) {
    mu_layout_row(&a->ui->mu, 1, (int[]){ -1 }, 0);
    mu_text(&a->ui->mu, text);
}

void st_help(st_app *a, st_view v) {
    mu_Context *ctx = &a->ui->mu;
    a->help_h = 0;
    if (!a->help || v < 0 || v >= ST_VIEW_COUNT || !HELP[v].body) return;
    const help_text *ht = &HELP[v];
    if (v == ST_VIEW_MAP && a->has_project && a->sel_map >= 0 && a->sel_map < a->proj.nmap && a->proj.map[a->sel_map].w3) ht = &HELP_3D;
    mu_Container *cnt = mu_get_current_container(ctx);
    int pad = st_ui_px(a->ui, 10), lh = st_font_height(a->ui->font);
    int width = cnt->body.w - 2 * ctx->style->padding - 2 * pad;
    int lines = wrap_lines(ctx, a->ui->font, ht->body, 0, 0, width, lh, mu_color(0, 0, 0, 0), false);
    int h = 2 * pad + lh + st_ui_px(a->ui, 4) + lines * lh;
    mu_layout_row(ctx, 1, (int[]){ -1 }, h);
    mu_Rect r = mu_layout_next(ctx);
    mu_draw_rect(ctx, r, mu_color(46, 40, 70, 255));
    mu_draw_rect(ctx, mu_rect(r.x, r.y, st_ui_px(a->ui, 4), r.h), mu_color(160, 130, 230, 255));
    char title[120];
    snprintf(title, sizeof title, "How this works: %s", ht->title);
    mu_draw_text(ctx, a->ui->font, title, -1, mu_vec2(r.x + pad, r.y + pad), mu_color(205, 185, 255, 255));
    wrap_lines(ctx, a->ui->font, ht->body, r.x + pad, r.y + pad + lh + st_ui_px(a->ui, 4), width, lh, ctx->style->colors[MU_COLOR_TEXT], true);
    st_ui_register(a->ui, "Help box", r);
    a->help_h = h + ctx->style->spacing;
}

/* ------------------------------------------------------------------ top bar, status line and the left lists */
static const char *const TAB_NAMES[ST_TAB_COUNT] = { "Game", "Art", "Sound", "World", "Objects", "Scripts" };

static void top_bar(st_app *a, int W, int topH) {
    mu_Context *ctx = &a->ui->mu;
    begin_bar_window(a, "##top", mu_rect(0, 0, W, topH), MU_OPT_NOSCROLL);
    int bw = st_ui_px(a->ui, 70), tw = st_ui_px(a->ui, 96), gap = st_ui_px(a->ui, 16), more = st_ui_px(a->ui, 14);
    char as[1100];
    snprintf(as, sizeof as, "%s/.autosave/project.json", a->dir);
    bool recover = exists(as) && !a->dirty;
    int hw = st_ui_px(a->ui, 90), sp = ctx->style->spacing;
    bool here = a->view == ST_VIEW_MAP && a->proj.nmap > 0;
    /* a window too narrow for all of it: smaller buttons, so Save and Undo never end up under Help and Close */
    int room = W - 2 * ctx->style->padding - 16 * sp, want = 6 * bw + 6 * tw + hw + 2 * gap + (here ? bw + more : 0) + (recover ? bw : 0) + more;
    if (want > room) {
        int need = st_ui_px(a->ui, 6 * 45 + 6 * 61 + 62 + 2 * 6 + (here ? 45 + 14 : 0) + (recover ? 45 : 0) + 14);
        double k = want > need ? (double)(room - need) / (want - need) : 0;
        if (k < 0) k = 0;
        bw = st_ui_px(a->ui, 45) + (int)(k * (bw - st_ui_px(a->ui, 45)));
        tw = st_ui_px(a->ui, 61) + (int)(k * (tw - st_ui_px(a->ui, 61)));
        hw = st_ui_px(a->ui, 62) + (int)(k * (hw - st_ui_px(a->ui, 62)));
        gap = st_ui_px(a->ui, 6) + (int)(k * (gap - st_ui_px(a->ui, 6)));
    }
    mu_layout_row(ctx, 17, (int[]){ bw, here ? bw + more + gap : gap, tw, tw, tw, tw, tw, tw, gap, bw, bw, bw, bw, recover ? bw + more : 1, -(hw + bw + 2 * sp), hw, bw }, 0);
    if (st_button_on(a->ui, "Play", true)) st_app_play(a);
    if (here) {   /* the gap after Play holds Play here, which keeps a gap of its own on the right */
        mu_Rect r = mu_layout_next(ctx);
        mu_layout_set_next(ctx, mu_rect(r.x, r.y, r.w - gap, r.h), 0);
        if (st_button(a->ui, "Play here")) st_app_play_here(a);
    } else mu_label(ctx, "");
    for (int t = 0; t < ST_TAB_COUNT; t++) {
        char label[40];
        snprintf(label, sizeof label, "%d  %s##tab", t + 1, TAB_NAMES[t]);
        if (st_button_on(a->ui, label, (int)a->tab == t)) st_app_tab(a, (st_tab)t);
    }
    mu_label(ctx, "");
    if (st_button(a->ui, "Save")) st_app_save(a);
    if (st_button(a->ui, "Undo")) st_app_undo(a);
    if (st_button(a->ui, "Redo")) st_app_redo(a);
    if (st_button_on(a->ui, "Find##top", a->find_open)) { if (a->find_open) a->find_open = false; else st_find_open(a); }
    if (recover) { if (st_button(a->ui, "Recover")) recover_autosave(a); }
    else mu_label(ctx, "");
    mu_layout_next(ctx);
    if (st_button_on(a->ui, a->help ? "Help: on" : "Help: off", a->help)) a->help = !a->help;
    if (st_button(a->ui, "Close")) {
        close_project(a);
    }
    mu_end_window(ctx);
}

static void status_line(st_app *a, mu_Rect r) {
    mu_Context *ctx = &a->ui->mu;
    begin_bar_window(a, "##status", r, MU_OPT_NOSCROLL);
    int tw = st_ui_px(a->ui, 100), cw = st_ui_px(a->ui, 150);
    char title[160];
    snprintf(title, sizeof title, "%s%s", a->proj.name, a->dirty ? "  (not saved)" : "  (saved)");
    int nw = st_ui_px(a->ui, 260);
    if (r.w < st_ui_px(a->ui, 1100)) {   /* a narrow window: the message gets the room the name does not need */
        int need = st_font_width(a->ui->font, title, -1) + 4 * ctx->style->padding;
        if (need < nw) nw = need;
    }
    mu_layout_row(ctx, 4, (int[]){ nw, -(tw + cw + 2 * ctx->style->spacing), tw, cw }, 0);
    mu_label(ctx, title);
    mu_Rect sr = mu_layout_next(ctx);
    if (a->status[0] && a->now < a->status_until) {   /* on two lines when it is long, never under the buttons */
        mu_Color sc = a->status_error ? mu_color(255, 140, 120, 255) : mu_color(150, 220, 160, 255);
        int fh = st_font_height(a->ui->font), lines = wrap_lines(ctx, a->ui->font, a->status, 0, 0, sr.w, fh, sc, false);
        if (lines > 2) lines = 2;
        mu_push_clip_rect(ctx, mu_rect(sr.x, r.y, sr.w, r.h));
        wrap_lines(ctx, a->ui->font, a->status, sr.x, sr.y + (sr.h - lines * fh) / 2, sr.w, fh, sc, true);
        mu_pop_clip_rect(ctx);
    }
    if (st_button_on(a->ui, "Tutorial", a->tut_open)) st_app_tutorial(a, !a->tut_open);
    if (st_button_on(a->ui, "Lua cheat sheet", a->cheat_open)) a->cheat_open = !a->cheat_open;   /* from anywhere */
    mu_end_window(ctx);
}

/* one line of the left list; returns true when it was clicked */
static bool list_item(st_app *a, const char *label, bool on) {
    mu_layout_row(&a->ui->mu, 1, (int[]){ -1 }, 0);
    return st_button_on(a->ui, label, on) != 0;
}

static void list_note(st_app *a, const char *text) {
    mu_Context *ctx = &a->ui->mu;
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    mu_Rect r = mu_layout_next(ctx);
    mu_draw_text(ctx, a->ui->font, text, -1, mu_vec2(r.x, r.y + (r.h - st_font_height(a->ui->font)) / 2), mu_color(150, 146, 170, 255));
}

/* "W [  ] H [  ]" boxes for a new thing's size */
static void size_boxes(st_app *a, const char *kw, int *w, const char *kh, int *h, int max) {
    mu_Context *ctx = &a->ui->mu;
    int lw = st_ui_px(a->ui, 18), nw = st_ui_px(a->ui, 56);
    mu_layout_row(ctx, 5, (int[]){ lw, nw, lw, nw, -1 }, 0);
    mu_label(ctx, "W");
    typed_int(a, kw, w, 1, max);
    mu_label(ctx, "H");
    typed_int(a, kh, h, 1, max);
    mu_label(ctx, "");
}

static void new_sprite(st_app *a) {
    change(a);
    int i = st_project_add_sprite(&a->proj, "sprite", a->new_spr_w, a->new_spr_h);
    if (i >= 0) { a->sel_spr = i; a->frame = a->anim = 0; st_app_show(a, ST_VIEW_SPRITE); }
    else st_app_message(a, true, a->proj.nspr >= ST_MAX_SPRITES ? "A project can have up to %d sprites" : "Not enough memory for that sprite", ST_MAX_SPRITES);
}

static void new_tileset(st_app *a) {
    change(a);
    char nm[ST_NAME_MAX];
    snprintf(nm, sizeof nm, "tiles %d", a->proj.nts + 1);
    int i = st_project_add_tileset(&a->proj, nm, a->new_tile);
    if (i >= 0) { a->proj.ts[i].pal = a->sel_pal; a->sel_ts = i; a->sel_tile = 0; st_app_show(a, ST_VIEW_TILESET); }
    else st_app_message(a, true, a->proj.nts >= ST_MAX_TILESETS ? "A project can have up to %d tile sets" : "Not enough memory for that tile set", ST_MAX_TILESETS);
}

static void new_map(st_app *a) {
    if (a->proj.nts == 0) { st_app_message(a, true, "Make a tile set first (Art tab): maps are painted with tiles"); return; }
    int tsi = a->sel_ts >= 0 && a->sel_ts < a->proj.nts ? a->sel_ts : 0;
    change(a);
    char nm[ST_NAME_MAX];
    snprintf(nm, sizeof nm, "map %d", a->proj.nmap + 1);
    int i = st_project_add_map(&a->proj, nm, a->new_map_w, a->new_map_h, tsi);
    if (i >= 0) {
        a->proj.map[i].pal = a->proj.ts[tsi].pal;
        a->sel_map = i;
        a->view_x = a->view_y = 0;
        a->map_settings = false;
        st_app_show(a, ST_VIEW_MAP);
    } else {
        st_app_message(a, true, a->proj.nmap >= ST_MAX_MAPS ? "A project can have up to %d maps" : "Not enough memory for that map", ST_MAX_MAPS);
    }
}

static void new_object(st_app *a) {
    change(a);
    char nm[ST_NAME_MAX];
    snprintf(nm, sizeof nm, "object %d", a->proj.nobj + 1);
    /* the first object is the player, with the first sprite if there is one */
    bool first = a->proj.nobj == 0;
    int i = st_project_add_objtype(&a->proj, first ? "player" : nm, first ? ST_BEH_PLATFORMER : ST_BEH_NONE);
    if (i < 0) { st_app_message(a, true, "A project can have up to %d objects", ST_MAX_OBJTYPES); return; }
    if (first && a->proj.nspr > 0) a->proj.obj[i].sprite = 0;
    a->sel_obj = i;
    st_app_show(a, ST_VIEW_OBJECT);
}

static void new_script(st_app *a) {
    change(a);
    int i = st_project_add_script(&a->proj, "script", "-- A Lua script for your game.\n\n");
    if (i >= 0) { a->sel_script = i; st_app_show(a, ST_VIEW_SCRIPT); }
    else st_app_message(a, true, "A project can have up to %d scripts", ST_MAX_SCRIPTS);
}

static void left_list(st_app *a, mu_Rect r) {
    mu_Context *ctx = &a->ui->mu;
    begin_panel_window(a, "##assets", r);
    char label[100];
    switch (a->tab) {
    case ST_TAB_GAME:
        if (list_item(a, "Start here", a->view == ST_VIEW_GUIDE)) st_app_show(a, ST_VIEW_GUIDE);
        if (list_item(a, "Game settings", a->view == ST_VIEW_SETTINGS)) st_app_show(a, ST_VIEW_SETTINGS);
        if (list_item(a, "Title & end screens", a->view == ST_VIEW_SCREENS)) st_app_show(a, ST_VIEW_SCREENS);
        if (list_item(a, "Variables", a->view == ST_VIEW_VARS)) st_app_show(a, ST_VIEW_VARS);
        snprintf(label, sizeof label, "Dialogue (%d)", a->proj.ndlg);
        if (list_item(a, label, a->view == ST_VIEW_DIALOGUE)) st_app_show(a, ST_VIEW_DIALOGUE);
        if (list_item(a, "Menus & text", a->view == ST_VIEW_MENUS)) st_app_show(a, ST_VIEW_MENUS);
        if (list_item(a, "Player settings", a->view == ST_VIEW_PLAYER)) st_app_show(a, ST_VIEW_PLAYER);
        snprintf(label, sizeof label, "Languages (%d)", a->proj.nlang + 1);
        if (list_item(a, label, a->view == ST_VIEW_LANGS)) st_app_show(a, ST_VIEW_LANGS);
        snprintf(label, sizeof label, a->proj.hud.custom ? "HUD (%d)" : "HUD (automatic)", a->proj.hud.n);
        if (list_item(a, label, a->view == ST_VIEW_HUD)) st_app_show(a, ST_VIEW_HUD);
        st_heading(a->ui, "Cutscenes");
        for (int i = 0; i < a->proj.nscene; i++) {
            snprintf(label, sizeof label, "%s##scene%d", a->proj.scene[i].name, i);
            if (list_item(a, label, a->view == ST_VIEW_SCENE && a->sel_scene == i)) {
                if (a->sel_scene != i) { a->scene_t = 0; a->scene_row = 0; a->scene_key = a->scene_cue = -1; a->scene_playing = false; }
                a->sel_scene = i;
                st_app_show(a, ST_VIEW_SCENE);
            }
        }
        if (list_item(a, "+ Cutscene", false)) {
            char nm[ST_NAME_MAX];
            for (int k = 1; k < 1000; k++) {
                snprintf(nm, sizeof nm, k == 1 ? "Cutscene" : "Cutscene %d", k);
                if (st_project_find_scene(&a->proj, nm) < 0) break;
            }
            change(a);
            int i = st_project_add_scene(&a->proj, nm, a->sel_map);
            if (i >= 0) {
                a->sel_scene = i;
                a->scene_t = 0; a->scene_row = 0; a->scene_key = a->scene_cue = -1; a->scene_playing = false;
                st_app_show(a, ST_VIEW_SCENE);
            } else st_app_message(a, true, "A project can have up to %d cutscenes", ST_MAX_SCENES);
        }
        st_heading(a->ui, "Rules and export");
        snprintf(label, sizeof label, "Game events (%d)", st_project_count_events(&a->proj, ST_OWN_GAME, 0));
        if (list_item(a, label, a->view == ST_VIEW_EVENTS && a->ev_kind == ST_OWN_GAME)) st_app_events(a, ST_OWN_GAME, 0);
        if (list_item(a, "Tile flags", a->view == ST_VIEW_FLAGS)) st_app_show(a, ST_VIEW_FLAGS);
        if (list_item(a, "Export", a->view == ST_VIEW_EXPORT)) st_app_show(a, ST_VIEW_EXPORT);
        st_heading(a->ui, "Colours");
        for (int i = 0; i < a->proj.npal; i++) {
            snprintf(label, sizeof label, "%s##pal%d", a->proj.pal[i].name, i);
            if (list_item(a, label, a->view == ST_VIEW_PALETTE && a->sel_pal == i)) { a->sel_pal = i; st_app_show(a, ST_VIEW_PALETTE); }
        }
        if (list_item(a, "+ Palette", false)) {
            st_palette p = a->proj.pal[a->sel_pal];
            snprintf(p.name, sizeof p.name, "Palette %d", a->proj.npal + 1);
            change(a);
            int i = st_project_add_palette(&a->proj, &p);
            if (i >= 0) { a->sel_pal = i; st_app_show(a, ST_VIEW_PALETTE); }
            else st_app_message(a, true, "A project can have up to %d palettes", ST_MAX_PALETTES);
        }
        break;
    case ST_TAB_ART:
        st_heading(a->ui, "Sprites");
        list_note(a, "Pictures of things that move");
        for (int i = 0; i < a->proj.nspr; i++) {
            snprintf(label, sizeof label, "%s  %d×%d##spr%d", a->proj.spr[i].name, a->proj.spr[i].w, a->proj.spr[i].h, i);
            if (list_item(a, label, a->view == ST_VIEW_SPRITE && a->sel_spr == i)) {
                if (a->sel_spr != i) { a->frame = 0; a->anim = 0; }
                a->sel_spr = i;
                st_app_show(a, ST_VIEW_SPRITE);
            }
        }
        size_boxes(a, "New sprite W", &a->new_spr_w, "New sprite H", &a->new_spr_h, ST_SPRITE_DRAWN);
        if (list_item(a, "+ Sprite", false)) new_sprite(a);
        st_heading(a->ui, "Tile sets");
        list_note(a, "Squares to build levels with");
        for (int i = 0; i < a->proj.nts; i++) {
            snprintf(label, sizeof label, "%s  %d×%d##ts%d", a->proj.ts[i].name, a->proj.ts[i].size, a->proj.ts[i].size, i);
            if (list_item(a, label, a->view == ST_VIEW_TILESET && a->sel_ts == i)) {
                if (a->sel_ts != i) a->sel_tile = 0;
                a->sel_ts = i;
                st_app_show(a, ST_VIEW_TILESET);
            }
        }
        {
            int lw = st_ui_px(a->ui, 64), nw = st_ui_px(a->ui, 56);
            mu_layout_row(ctx, 3, (int[]){ lw, nw, -1 }, 0);
            mu_label(ctx, "Tile size");
            typed_int(a, "New tile size", &a->new_tile, ST_TILE_MIN, ST_TILE_MAX);
            mu_label(ctx, "pixels");
        }
        if (list_item(a, "+ Tile set", false)) new_tileset(a);
        st_heading(a->ui, "Particles");
        list_note(a, "Sparkles, smoke, fire, rain, snow");
        for (int i = 0; i < a->proj.npfx; i++) {
            snprintf(label, sizeof label, "%s  (%s)##pfx%d", a->proj.pfx[i].name, st_pfx_kind_ids[a->proj.pfx[i].kind], i);
            if (list_item(a, label, a->view == ST_VIEW_PARTICLES && a->sel_pfx == i)) { a->sel_pfx = i; st_app_show(a, ST_VIEW_PARTICLES); }
        }
        if (list_item(a, "+ Particles", false)) {
            char nm[ST_NAME_MAX];
            for (int k = 1; k < 1000; k++) {
                snprintf(nm, sizeof nm, k == 1 ? "sparkle" : "sparkle %d", k);
                if (st_project_find_pfx(&a->proj, nm) < 0) break;
            }
            change(a);
            int i = st_project_add_pfx(&a->proj, nm, ST_PFXP_SPARKLE);
            if (i >= 0) { a->sel_pfx = i; st_app_show(a, ST_VIEW_PARTICLES); }
            else st_app_message(a, true, "A project can have up to %d particle effects", ST_MAX_PFX);
        }
        break;
    case ST_TAB_SOUND:
        st_heading(a->ui, "Sound effects");
        list_note(a, "Made by the console's synthesiser");
        for (int i = 0; i < a->proj.nsfx; i++) {
            snprintf(label, sizeof label, "%s##sfx%d", a->proj.sfx[i].name, i);
            if (list_item(a, label, a->view == ST_VIEW_SFX && a->sel_sfx == i)) { a->sel_sfx = i; st_app_show(a, ST_VIEW_SFX); }
        }
        if (list_item(a, "+ Sound effect", false)) {
            char nm[ST_NAME_MAX];
            st_project_unique_sound_name(&a->proj, "sound", nm, sizeof nm);
            change(a);
            int i = st_project_add_sfx(&a->proj, nm);
            if (i >= 0) { a->sel_sfx = i; st_app_show(a, ST_VIEW_SFX); }
            else st_app_message(a, true, "A project can have up to %d sound effects", ST_MAX_SFX);
        }
        st_heading(a->ui, "Tunes");
        list_note(a, "Music, written a step at a time");
        for (int i = 0; i < a->proj.ntune; i++) {
            snprintf(label, sizeof label, "%s##tune%d", a->proj.tune[i].name, i);
            if (list_item(a, label, a->view == ST_VIEW_TUNE && a->sel_tune == i)) { a->sel_tune = i; st_app_show(a, ST_VIEW_TUNE); }
        }
        if (list_item(a, "+ Tune", false)) {
            char nm[ST_NAME_MAX];
            st_project_unique_sound_name(&a->proj, "tune", nm, sizeof nm);
            change(a);
            int i = st_project_add_tune(&a->proj, nm);
            if (i >= 0) { a->sel_tune = i; a->tune_page = 0; st_app_show(a, ST_VIEW_TUNE); }
            else st_app_message(a, true, "A project can have up to %d tunes", ST_MAX_TUNES);
        }
        st_heading(a->ui, "Audio files");
        list_note(a, "WAV, Ogg, MP3, XM and MOD files");
        for (int i = 0; i < a->proj.naudio; i++) {
            snprintf(label, sizeof label, "%s##audio%d", a->proj.audio[i].name, i);
            if (list_item(a, label, a->view == ST_VIEW_AUDIO && a->sel_audio == i)) { a->sel_audio = i; st_app_show(a, ST_VIEW_AUDIO); }
        }
        if (list_item(a, "Import audio", a->view == ST_VIEW_AUDIO && a->sel_audio < 0)) { a->sel_audio = -1; st_app_show(a, ST_VIEW_AUDIO); }
        st_heading(a->ui, "Songs");
        list_note(a, "Music on a piano roll, up to 8 tracks");
        for (int i = 0; i < a->proj.nsong; i++) {
            snprintf(label, sizeof label, "%s##song%d", a->proj.song[i].name, i);
            if (list_item(a, label, a->view == ST_VIEW_SONG && a->sel_song == i)) { a->sel_song = i; st_app_show(a, ST_VIEW_SONG); }
        }
        if (list_item(a, "+ Song", false)) {
            char nm[ST_NAME_MAX];
            st_project_unique_sound_name(&a->proj, "song", nm, sizeof nm);
            change(a);
            int i = st_project_add_song(&a->proj, nm);
            if (i >= 0) { a->sel_song = i; st_app_show(a, ST_VIEW_SONG); }
            else st_app_message(a, true, "A project can have up to %d songs", ST_MAX_SONGS);
        }
        break;
    case ST_TAB_WORLD:
        st_heading(a->ui, "Maps");
        list_note(a, "Your levels, painted with tiles");
        for (int i = 0; i < a->proj.nmap; i++) {
            if (a->proj.map[i].w3)
                snprintf(label, sizeof label, "%s  3D %d×%d×%d##map%d", a->proj.map[i].name, a->proj.map[i].w3->w, a->proj.map[i].w3->d,
                         a->proj.map[i].w3->h, i);
            else snprintf(label, sizeof label, "%s  %d×%d##map%d", a->proj.map[i].name, a->proj.map[i].w, a->proj.map[i].h, i);
            if (list_item(a, label, (a->view == ST_VIEW_MAP || (a->view == ST_VIEW_EVENTS && (a->ev_kind == ST_OWN_THING ? ST_THING_MAP(a->ev_owner) == i : a->ev_kind == ST_OWN_MAP && a->ev_owner == i))) && a->sel_map == i)) {
                if (a->sel_map != i) a->view_x = a->view_y = 0;
                a->sel_map = i;
                st_app_show(a, ST_VIEW_MAP);
            }
        }
        list_note(a, "Size in tiles (3D: in blocks):");
        size_boxes(a, "New map W", &a->new_map_w, "New map H", &a->new_map_h, ST_MAP_MAX);
        if (list_item(a, "+ Map", false)) new_map(a);
        if (list_item(a, "+ 3D map", false)) st_world_new_map(a);
        if (a->proj.nts > 0) {
            snprintf(label, sizeof label, "New maps use \"%s\"", a->proj.ts[a->sel_ts >= 0 && a->sel_ts < a->proj.nts ? a->sel_ts : 0].name);
            list_note(a, label);
        }
        st_heading(a->ui, "3D materials");
        list_note(a, "How 3D blocks and things look");
        for (int i = 0; i < a->proj.nmat3; i++) {
            snprintf(label, sizeof label, "%s##mat3l%d", a->proj.mat3[i].name, i);
            if (list_item(a, label, a->view == ST_VIEW_MAT3 && a->sel_mat3 == i)) { a->sel_mat3 = i; st_app_show(a, ST_VIEW_MAT3); }
        }
        if (list_item(a, "+ Material", false)) {
            change(a);
            snprintf(label, sizeof label, "Material %d", a->proj.nmat3 + 1);
            int i = st_project_add_mat3(&a->proj, label, ST_MAT_RAMP);
            if (i >= 0) { a->sel_mat3 = i; st_app_show(a, ST_VIEW_MAT3); }
            else st_app_message(a, true, "A project can have up to %d 3D materials", ST_MAX_MATS3);
        }
        st_heading(a->ui, "3D models");
        list_note(a, "Shapes made in other 3D tools (OBJ)");
        for (int i = 0; i < a->proj.nmodel; i++) {
            snprintf(label, sizeof label, "%s##model%d", a->proj.model[i].name, i);
            if (list_item(a, label, a->view == ST_VIEW_MODEL && a->sel_model == i)) { a->sel_model = i; st_app_show(a, ST_VIEW_MODEL); }
        }
        if (list_item(a, "Import model (.obj)", a->view == ST_VIEW_MODEL && a->sel_model < 0)) { a->sel_model = -1; st_app_show(a, ST_VIEW_MODEL); }
        break;
    case ST_TAB_OBJECTS:
        st_heading(a->ui, "Objects");
        list_note(a, "Things in the game and what they do");
        for (int i = 0; i < a->proj.nobj; i++) {
            snprintf(label, sizeof label, "%s##obj%d", a->proj.obj[i].name, i);
            if (list_item(a, label, (a->view == ST_VIEW_OBJECT || (a->view == ST_VIEW_EVENTS && a->ev_kind == ST_OWN_OBJECT && a->ev_owner == i)) && a->sel_obj == i)) {
                a->sel_obj = i;
                st_app_show(a, ST_VIEW_OBJECT);
            }
        }
        if (list_item(a, "+ Object", false)) new_object(a);
        break;
    default:
        st_heading(a->ui, "Scripts");
        list_note(a, "Optional Lua code");
        for (int i = 0; i < a->proj.nscript; i++) {
            snprintf(label, sizeof label, "%s##script%d", a->proj.script[i].name, i);
            if (list_item(a, label, a->view == ST_VIEW_SCRIPT && a->sel_script == i)) { a->sel_script = i; st_app_show(a, ST_VIEW_SCRIPT); }
        }
        if (list_item(a, "+ Script", false)) new_script(a);
        if (list_item(a, "Import .lua", a->view == ST_VIEW_IMPORT)) st_app_show(a, ST_VIEW_IMPORT);
        st_heading(a->ui, "Learn Lua");
        list_note(a, "Never written code? Start here");
        if (list_item(a, "Lessons##learn", a->view == ST_VIEW_LEARN)) st_app_show(a, ST_VIEW_LEARN);
        if (list_item(a, a->cheat_open ? "Cheat sheet: open##list" : "Cheat sheet##list", a->cheat_open)) a->cheat_open = !a->cheat_open;
        break;
    }
    mu_end_window(ctx);
}

/* ------------------------------------------------------------------ custom tile flags and scripts */
static const char FLAG_TEMPLATE[] =
    "-- Custom tile flag \"%s\".\n"
    "-- Tiles with this flag call these functions in the game (all optional; delete the ones you do not need).\n"
    "-- actor: what touches the tile (the player, an enemy, ...); tile: tile.x, tile.y (the cell), tile.layer,\n"
    "-- tile.id (the tile number). The game API (game.score(), game.add_score(n), game.message(text), ...) is listed\n"
    "-- on the Scripts tab's help box.\n"
    "\n"
    "function on_touch(actor, tile)\n"
    "    -- when an actor starts touching the tile\n"
    "end\n"
    "\n"
    "function on_stand(actor, tile)\n"
    "    -- every frame an actor stands on it\n"
    "end\n"
    "\n"
    "function on_leave(actor, tile)\n"
    "    -- when the actor stops touching it\n"
    "end\n";

static const char OBJECT_TEMPLATE[] =
    "-- Script for the object \"%s\". Every function is optional: delete the ones you do not need.\n"
    "-- self is this object: self.x, self.y (where it is, in pixels), self.vx, self.vy (its speed), self.face\n"
    "-- (1 right, -1 left), self.alive (set it to false to remove the object) and self.type (its name).\n"
    "-- Keep your own values on self (self.timer = 0): variables outside the functions are shared by every\n"
    "-- copy of this object. The game API (game.score(), game.message(text), game.spawn(name, x, y), ...)\n"
    "-- is listed in the Scripts tab's help box.\n"
    "\n"
    "function on_start(self)\n"
    "    -- when the object appears (its map starts, or game.spawn makes it)\n"
    "end\n"
    "\n"
    "function on_update(self)\n"
    "    -- every frame (60 a second), after its behaviour has moved it\n"
    "end\n"
    "\n"
    "function on_touch(self, player)\n"
    "    -- when the player starts touching it\n"
    "end\n";

/* a new script for an object, from the template, chosen as the object's script; returns the script or -1 */
int st_app_object_script(st_app *a, int obj) {
    if (obj < 0 || obj >= a->proj.nobj) return -1;
    if (a->proj.nscript >= ST_MAX_SCRIPTS) { st_app_message(a, true, "A project can have up to %d scripts", ST_MAX_SCRIPTS); return -1; }
    change(a);
    char code[sizeof OBJECT_TEMPLATE + ST_NAME_MAX];
    snprintf(code, sizeof code, OBJECT_TEMPLATE, a->proj.obj[obj].name);
    int si = st_project_add_script(&a->proj, a->proj.obj[obj].name, code);
    if (si < 0) return -1;
    char nm[ST_NAME_MAX];
    memcpy(nm, a->proj.script[si].name, sizeof nm);
    memcpy(a->proj.obj[obj].script, nm, sizeof nm);
    a->sel_script = si;
    st_app_message(a, false, "Made the script \"%s\" for %s: fill in its functions on the Scripts tab", a->proj.script[si].name, a->proj.obj[obj].name);
    return si;
}

static const char MAP_TEMPLATE[] =
    "-- Script for the map \"%s\": the rules of a whole level, or a game of its own. Every function is optional.\n"
    "-- game.player is the player. On a 3D map game.things(\"name\") are the things with that name.\n"
    "\n"
    "function on_start()\n"
    "    -- when the map begins\n"
    "end\n"
    "\n"
    "function on_update()\n"
    "    -- every frame (60 a second)\n"
    "end\n"
    "\n"
    "function on_hud()\n"
    "    -- drawing over the game: kb.text(\"HELLO\", 4, 20, 4)\n"
    "end\n";

/* a new script for a map, from the template, chosen as the map's script; returns the script or -1 */
int st_app_map_script(st_app *a, int map) {
    if (map < 0 || map >= a->proj.nmap) return -1;
    if (a->proj.nscript >= ST_MAX_SCRIPTS) { st_app_message(a, true, "A project can have up to %d scripts", ST_MAX_SCRIPTS); return -1; }
    change(a);
    char code[sizeof MAP_TEMPLATE + ST_NAME_MAX];
    snprintf(code, sizeof code, MAP_TEMPLATE, a->proj.map[map].name);
    int si = st_project_add_script(&a->proj, a->proj.map[map].name, code);
    if (si < 0) return -1;
    char nm[ST_NAME_MAX];
    memcpy(nm, a->proj.script[si].name, sizeof nm);
    memcpy(a->proj.map[map].script, nm, sizeof nm);
    a->sel_script = si;
    st_app_show(a, ST_VIEW_SCRIPT);
    return si;
}

/* a new custom flag with its own script from the template; returns its bit or -1 */
int st_app_new_flag(st_app *a) {
    if (a->proj.nflag >= ST_MAX_CUSTOM_FLAGS || a->proj.nscript >= ST_MAX_SCRIPTS) {
        st_app_message(a, true, "No room for another custom flag (%d flags, %d scripts at most)", ST_MAX_CUSTOM_FLAGS, ST_MAX_SCRIPTS);
        return -1;
    }
    char name[ST_NAME_MAX];
    int n = a->proj.nflag + 1;
    do snprintf(name, sizeof name, "flag %d", n++);
    while (st_flag_bit(&a->proj, name) >= 0 || st_project_find_script(&a->proj, name) >= 0);
    change(a);
    char code[sizeof FLAG_TEMPLATE + ST_NAME_MAX];
    snprintf(code, sizeof code, FLAG_TEMPLATE, name);
    int si = st_project_add_script(&a->proj, name, code);
    return st_project_add_flag(&a->proj, name, si >= 0 ? a->proj.script[si].name : "");
}

static void custom_flags(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_paragraph(a, a->proj.nflag ? "Your own flags: a name, the script that says what the flag does, and buttons to edit the script or "
                                    "delete the flag." : "No flags of your own yet. + Custom flag makes one, with a script to fill in.");
    for (int i = 0; i < a->proj.nflag; i++) {
        st_flagdef *fd = &a->proj.flag[i];
        mu_push_id(ctx, &i, sizeof i);
        char key[32];
        snprintf(key, sizeof key, "Flag name %d", i);
        char buf[ST_NAME_MAX];
        mu_layout_row(ctx, 4, (int[]){ st_ui_px(a->ui, 200), st_ui_px(a->ui, 200), st_ui_px(a->ui, 110), st_ui_px(a->ui, 110) }, 0);
        if (st_edit_text(a, key, fd->name, buf, sizeof buf) && buf[0] && st_flag_bit(&a->proj, buf) < 0) {
            change_grouped(a);
            snprintf(fd->name, sizeof fd->name, "%s", buf);
        }
        char sl[90], popup[40];
        snprintf(sl, sizeof sl, "Script: %s##flagscript%d", fd->script[0] ? fd->script : "(none)", i);
        snprintf(popup, sizeof popup, "flag script %d", i);
        if (st_button(a->ui, sl)) mu_open_popup(ctx, popup);
        if (mu_begin_popup(ctx, popup)) {
            for (int k = -1; k < a->proj.nscript; k++) {
                char item[90];
                snprintf(item, sizeof item, "%s##pick%d", k < 0 ? "(none)" : a->proj.script[k].name, k);
                mu_layout_row(ctx, 1, (int[]){ st_ui_px(a->ui, 200) }, 0);
                if (st_button(a->ui, item)) {
                    change(a);
                    snprintf(fd->script, sizeof fd->script, "%s", k < 0 ? "" : a->proj.script[k].name);
                    mu_get_current_container(ctx)->open = 0;
                }
            }
            mu_end_popup(ctx);
        }
        char el[40], dl[40];
        snprintf(el, sizeof el, "Edit script##flag%d", i);
        snprintf(dl, sizeof dl, "Delete##flag%d", i);
        if (st_button(a->ui, el)) {
            int si = st_project_find_script(&a->proj, fd->script);
            if (si >= 0) { a->sel_script = si; st_app_show(a, ST_VIEW_SCRIPT); }
            else st_app_message(a, true, "This flag has no script: choose one or make one with + Script");
        }
        if (st_button(a->ui, dl)) { change(a); st_project_delete_flag(&a->proj, i); mu_pop_id(ctx); break; }
        mu_pop_id(ctx);
    }
    mu_layout_row(ctx, 1, (int[]){ st_ui_px(a->ui, 200) }, 0);
    if (st_button(a->ui, "+ Custom flag")) st_app_new_flag(a);
}

/* ------------------------------------------------------------------ the script editor */
static void import_lua(st_app *a) {
    FILE *f = a->lua_path[0] ? fopen(a->lua_path, "rb") : NULL;
    if (!f) { st_app_message(a, true, "Cannot open %s", a->lua_path[0] ? a->lua_path : "(no file given)"); return; }
    char *buf = malloc(ST_SCRIPT_MAX + 2);
    size_t n = buf ? fread(buf, 1, ST_SCRIPT_MAX + 1, f) : 0;
    fclose(f);
    if (!buf) return;
    if (n > ST_SCRIPT_MAX || memchr(buf, 0, n)) {
        st_app_message(a, true, "%s is not a Lua text file of at most 256 KB", a->lua_path);
        free(buf);
        return;
    }
    /* tabs become four spaces, \r goes */
    char *clean = malloc(n * 4 + 1);
    size_t o = 0;
    for (size_t i = 0; clean && i < n; i++) {
        if (buf[i] == '\r') continue;
        if (buf[i] == '\t') { memcpy(clean + o, "    ", 4); o += 4; }
        else clean[o++] = buf[i];
    }
    free(buf);
    if (!clean) return;
    clean[o] = 0;
    if (o > ST_SCRIPT_MAX) { st_app_message(a, true, "%s is too long", a->lua_path); free(clean); return; }
    const char *base = strrchr(a->lua_path, '/');
    base = base ? base + 1 : a->lua_path;
    char name[ST_NAME_MAX];
    snprintf(name, sizeof name, "%.*s", (int)sizeof name - 1, base);
    char *dot = strrchr(name, '.');
    if (dot && !strcmp(dot, ".lua")) *dot = 0;
    change(a);
    int i = st_project_add_script(&a->proj, name, clean);
    free(clean);
    if (i < 0) { st_app_message(a, true, "A project can have up to %d scripts", ST_MAX_SCRIPTS); return; }
    a->sel_script = i;
    st_app_show(a, ST_VIEW_SCRIPT);
    st_app_message(a, false, "Imported %s", a->proj.script[i].name);
}

static void script_editor(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    if (a->view == ST_VIEW_IMPORT) {
        st_heading(a->ui, "Import a Lua file");
        st_paragraph(a, "For example /Users/you/Desktop/enemy.lua. It is copied into the project's scripts folder.");
        path_field(a, "Lua file", a->lua_path, sizeof a->lua_path);
        mu_layout_row(ctx, 2, (int[]){ label_w(a), st_ui_px(a->ui, 160) }, 0);
        mu_label(ctx, "");
        if (st_button(a->ui, "Import")) import_lua(a);
        return;
    }
    st_script *sc = &a->proj.script[a->sel_script];
    st_heading(a->ui, sc->name);
    char typed[ST_NAME_MAX];
    mu_layout_row(ctx, 2, (int[]){ label_w(a), -1 }, 0);
    mu_label(ctx, "Script name");
    if (st_edit_text(a, "Script name", sc->name, typed, sizeof typed) && typed[0] && strcmp(typed, sc->name)) {
        if (st_project_find_script(&a->proj, typed) >= 0) st_app_message(a, true, "Another script is called \"%s\"", typed);
        else {
            change_grouped(a);
            st_project_rename_script(&a->proj, a->sel_script, typed);
        }
    }
    {   /* who uses it */
        char used[300];
        int n = snprintf(used, sizeof used, "Used by: ");
        bool any = false;
        for (int k = 0; k < a->proj.nobj && n < (int)sizeof used - 60; k++)
            if (!strcmp(a->proj.obj[k].script, sc->name)) { n += snprintf(used + n, sizeof used - (size_t)n, "%sobject %s", any ? ", " : "", a->proj.obj[k].name); any = true; }
        for (int k = 0; k < a->proj.nflag && n < (int)sizeof used - 60; k++)
            if (!strcmp(a->proj.flag[k].script, sc->name)) { n += snprintf(used + n, sizeof used - (size_t)n, "%sflag %s", any ? ", " : "", a->proj.flag[k].name); any = true; }
        for (int k = 0; k < a->proj.nmap && n < (int)sizeof used - 60; k++)
            if (!strcmp(a->proj.map[k].script, sc->name)) { n += snprintf(used + n, sizeof used - (size_t)n, "%smap %s", any ? ", " : "", a->proj.map[k].name); any = true; }
        if (!any) snprintf(used, sizeof used, "Not used yet: choose it in a map's, an object's or a tile flag's Script menu, or it does nothing.");
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        mu_label(ctx, used);
    }
    mu_Container *cnt = mu_get_current_container(ctx);
    int row = st_font_height(a->ui->font) + 2 * ctx->style->padding + ctx->style->spacing;
    int h = st_space_left(a, row);
    (void)cnt;
    if (h < st_ui_px(a->ui, 200)) h = st_ui_px(a->ui, 200);
    mu_layout_row(ctx, 1, (int[]){ -1 }, h);
    st_code_editor(a, a->sel_script, mu_layout_next(ctx));
    sc = &a->proj.script[a->sel_script];
    mu_layout_row(ctx, 3, (int[]){ -st_ui_px(a->ui, 330), st_ui_px(a->ui, 160), st_ui_px(a->ui, 160) }, 0);
    mu_Rect sr = mu_layout_next(ctx);
    mu_draw_text(ctx, a->ui->font, a->code.ok ? "Lua syntax OK" : a->code.err, -1,
                 mu_vec2(sr.x, sr.y + (sr.h - st_font_height(a->ui->font)) / 2),
                 a->code.ok ? mu_color(150, 220, 160, 255) : mu_color(255, 140, 120, 255));
    st_ui_register(a->ui, a->code.ok ? "Lua syntax OK" : "Lua error", sr);
    if (st_button(a->ui, "Import .lua##here")) st_app_show(a, ST_VIEW_IMPORT);
    if (st_button(a->ui, "Delete script")) {
        change(a);
        st_project_delete_script(&a->proj, a->sel_script);
        a->sel_script = a->proj.nscript ? 0 : -1;
    }
}

/* ------------------------------------------------------------------ the Game tab: start here, settings, flags */
static bool sprite_drawn(const st_sprite *s) {
    size_t n = (size_t)s->w * (size_t)s->h * (size_t)s->nframes;
    for (size_t i = 0; i < n; i++) if (s->px[i] != ST_CLEAR) return true;
    return false;
}

static bool is_player(const st_objtype *o) { return o->behaviour == ST_BEH_PLATFORMER || o->behaviour == ST_BEH_TOPDOWN; }

static void guide_page(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_heading(a->ui, "Your first game, step by step");
    char tl[200];
    snprintf(tl, sizeof tl, "The tutorial makes a small platform game with you, from nothing, in about %d minutes. Its window stays "
             "open while you work, ticks each step off and points at the button to press.", st_tutorial_minutes());
    st_paragraph(a, tl);
    mu_layout_row(ctx, 1, (int[]){ st_ui_px(a->ui, 220) }, 0);
    if (st_button_on(a->ui, a->tut_open ? "The tutorial is open" : "Start the tutorial", a->tut_open)) st_app_tutorial(a, true);
    st_heading(a->ui, "Make your first game");
    st_project *p = &a->proj;
    bool tile = false, solid = false, sprite = false, player = false, placed = false;
    for (int i = 0; i < p->nts; i++)
        for (int k = 0; k < p->ts[i].ntiles; k++) {
            const uint8_t *px = st_tile(&p->ts[i], k);
            bool drawn = false;
            for (int j = 0; j < p->ts[i].size * p->ts[i].size && !drawn; j++) drawn = px[j] != ST_CLEAR;
            tile |= drawn;
            solid |= drawn && p->ts[i].solid[k];
        }
    for (int i = 0; i < p->nspr; i++) sprite |= sprite_drawn(&p->spr[i]);
    for (int i = 0; i < p->nobj; i++) player |= is_player(&p->obj[i]) && p->obj[i].sprite >= 0;
    for (int i = 0; i < p->nmap; i++)
        for (int k = 0; k < p->map[i].ninst; k++) {
            int t = p->map[i].inst[k].type;
            placed |= t >= 0 && t < p->nobj && is_player(&p->obj[t]);
        }
    struct { bool done; const char *text; st_view go; } steps[] = {
        { true, "Choose your colours. Game tab, Colours. A starting set is ready, so you can skip this and come back later.", ST_VIEW_PALETTE },
        { tile && solid, "Draw a ground tile. Art tab: type a tile size and press + Tile set, draw on the big canvas, then turn "
                         "Collision on so things can stand on it.", ST_VIEW_TILESET },
        { sprite, "Draw your player. Art tab: type a size and press + Sprite, then draw it.", ST_VIEW_SPRITE },
        { player, "Make the player object. Objects tab: press + Object (the first one is the player) and choose its sprite. "
                  "Pick Platformer (side view, jumps) or Top-down (seen from above).", ST_VIEW_OBJECT },
        { placed, "Build a level. World tab: type a size and press + Map. Choose a tile on the right and paint, then choose "
                  "your player in the Objects list on the right and click the map to put it there.", ST_VIEW_MAP },
        { false, "Press Play (top left) to try it. Esc or closing the game's window stops it. Then add enemies, coins and "
                 "more maps: touching a tile with the goal flag goes to the next map.", ST_VIEW_COUNT },
    };
    int sw = st_ui_px(a->ui, 64), gw = st_ui_px(a->ui, 70);
    for (int i = 0; i < (int)(sizeof steps / sizeof steps[0]); i++) {
        mu_layout_row(ctx, 3, (int[]){ sw, -gw - ctx->style->spacing, -1 }, 0);
        mu_Rect r = mu_layout_next(ctx);
        char tag[24];
        snprintf(tag, sizeof tag, steps[i].done ? "Done" : "Step %d", i + 1);
        mu_draw_text(ctx, a->ui->font, tag, -1, mu_vec2(r.x, r.y + ctx->style->padding),
                     steps[i].done ? mu_color(150, 220, 160, 255) : mu_color(205, 185, 255, 255));
        mu_layout_begin_column(ctx);
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        mu_text(ctx, steps[i].text);
        mu_layout_end_column(ctx);
        char go[24];
        snprintf(go, sizeof go, i == 5 ? "Play##step%d" : "Go##step%d", i + 1);
        if (st_button(a->ui, go)) {
            if (steps[i].go == ST_VIEW_COUNT) st_app_play(a);
            else st_app_show(a, steps[i].go);
        }
        mu_layout_row(ctx, 1, (int[]){ -1 }, st_ui_px(a->ui, 6));
        mu_layout_next(ctx);
    }
    st_heading(a->ui, "The tabs");
    st_paragraph(a, "1 Game: this page, the game's settings, its colours and tile flags.");
    st_paragraph(a, "2 Art: sprites (pictures of things that move) and tile sets (squares that levels are built from).");
    st_paragraph(a, "3 Sound: sound effects, tunes and songs, made here or brought in from files.");
    st_paragraph(a, "4 World: maps. Paint them with tiles and place objects on them.");
    st_paragraph(a, "5 Objects: the player, enemies, coins, doors: their sprite, a ready-made behaviour and optionally a script.");
    st_paragraph(a, "6 Scripts: Lua code for objects and tile flags. Only needed for things the behaviours do not do.");
    st_paragraph(a, "Every page has a How this works box at the top (Help: on/off in the top right turns them off). Save "
                    "keeps your work; Undo and Redo (" ST_CMD "+Z, " ST_CMD "+Shift+Z) step through every change.");
}

static void settings_page(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_heading(a->ui, "Game settings");
    text_field(a, "Name", a->proj.name, sizeof a->proj.name);
    text_field(a, "ID", a->proj.id, sizeof a->proj.id);
    text_field(a, "Developer", a->proj.developer, sizeof a->proj.developer);
    text_field(a, "Version", a->proj.version, sizeof a->proj.version);
    st_paragraph(a, "The ID names the game on every console: lower case, dots between the parts, for example studio.my-game.");
    st_heading(a->ui, "Sizes new things start with");
    int nw = st_ui_px(a->ui, 64), lw = st_ui_px(a->ui, 160), xw = st_ui_px(a->ui, 18);
    struct { const char *label, *kw, *kh, *unit; int *w, *h, lo, hi; int *new_w, *new_h; } rows[] = {
        { "Sprites", "Default sprite W", "Default sprite H", "pixels", &a->proj.def_spr_w, &a->proj.def_spr_h, 1, ST_SPRITE_DRAWN, &a->new_spr_w, &a->new_spr_h },
        { "Tiles", "Default tile size", NULL, "pixels square", &a->proj.def_tile, NULL, ST_TILE_MIN, ST_TILE_MAX, &a->new_tile, NULL },
        { "Maps", "Default map W", "Default map H", "tiles", &a->proj.def_map_w, &a->proj.def_map_h, 1, ST_MAP_MAX, &a->new_map_w, &a->new_map_h },
    };
    for (int i = 0; i < 3; i++) {
        if (rows[i].h) mu_layout_row(ctx, 5, (int[]){ lw, nw, xw, nw, -1 }, 0);
        else mu_layout_row(ctx, 3, (int[]){ lw, nw, -1 }, 0);
        mu_label(ctx, rows[i].label);
        if (number_field(a, rows[i].kw, rows[i].w, rows[i].lo, rows[i].hi)) *rows[i].new_w = *rows[i].w;
        if (rows[i].h) {
            mu_label(ctx, "×");
            if (number_field(a, rows[i].kh, rows[i].h, rows[i].lo, rows[i].hi)) *rows[i].new_h = *rows[i].h;
        }
        mu_label(ctx, rows[i].unit);
    }
    char line[300];
    snprintf(line, sizeof line, "The screen is 240×240 pixels. The console's limits: sprites and tiles up to %d pixels on a side (all of a "
             "sprite's frames, or all the tiles of a set, share one picture of up to %d), "
             "maps up to %d×%d tiles.", ST_SPRITE_DRAWN, KB_IMAGE_MAX_DIM, ST_MAP_MAX, ST_MAP_MAX);
    st_paragraph(a, line);
    char where[1200];
    snprintf(where, sizeof where, "Saved in %s", a->dir);
    st_paragraph(a, where);
}

static void flags_page(st_app *a) {
    st_heading(a->ui, "Tile flags");
    custom_flags(a);
}

/* what an editor shows when there is nothing in it yet */
static void empty_page(st_app *a, const char *heading, const char *text, const char *button, st_view go) {
    st_heading(a->ui, heading);
    st_paragraph(a, text);
    if (button) {
        mu_layout_row(&a->ui->mu, 1, (int[]){ st_ui_px(a->ui, 200) }, 0);
        if (st_button(a->ui, button)) st_app_show(a, go);
    }
}

/* ------------------------------------------------------------------ palette editor */
static float lum(uint32_t c) {
    float ch[3] = { (float)((c >> 16) & 255) / 255.f, (float)((c >> 8) & 255) / 255.f, (float)(c & 255) / 255.f };
    for (int i = 0; i < 3; i++) ch[i] = ch[i] <= 0.03928f ? ch[i] / 12.92f : powf((ch[i] + 0.055f) / 1.055f, 2.4f);
    return 0.2126f * ch[0] + 0.7152f * ch[1] + 0.0722f * ch[2];
}
static float contrast(uint32_t x, uint32_t y) {
    float a = lum(x), b = lum(y);
    if (a < b) { float t = a; a = b; b = t; }
    return (a + 0.05f) / (b + 0.05f);
}

static void palette_editor(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_palette *p = &a->proj.pal[a->sel_pal];
    st_heading(a->ui, "Palette");
    text_field(a, "Name", p->name, sizeof p->name);
    int sw = st_ui_px(a->ui, 72);
    mu_layout_row(ctx, 5, (int[]){ sw, sw, sw, sw, sw }, sw);
    for (int k = 0; k < 5; k++) {
        mu_Rect r = mu_layout_next(ctx);
        char key[16];
        snprintf(key, sizeof key, "Slot %d", k);
        mu_Id id = mu_get_id(ctx, key, (int)strlen(key));
        mu_update_control(ctx, id, r, 0);
        if (ctx->mouse_pressed == MU_MOUSE_LEFT && ctx->focus == id) { a->sel_slot = k; a->hex[0] = 0; }
        st_swatch(a->ui, r, p->c[k], a->sel_slot == k);
        st_ui_register(a->ui, key, r);
    }
    mu_layout_row(ctx, 5, (int[]){ sw, sw, sw, sw, sw }, 0);
    for (int k = 0; k < 5; k++) {
        char t[16];
        snprintf(t, sizeof t, "%d%s", k, k == 0 ? " dark" : k == 4 ? " light" : "");
        mu_label(ctx, t);
    }
    uint32_t *c = &p->c[a->sel_slot];
    int rgb[3] = { (int)(*c >> 16) & 255, (int)(*c >> 8) & 255, (int)*c & 255 };
    static const char *const nm[3] = { "Red", "Green", "Blue" };
    for (int k = 0; k < 3; k++) {
        mu_layout_row(ctx, 2, (int[]){ label_w(a), st_ui_px(a->ui, 300) }, 0);
        mu_label(ctx, nm[k]);
        if (slider_field(a, nm[k], &rgb[k], 0, 255))
            *c = ((uint32_t)rgb[0] << 16) | ((uint32_t)rgb[1] << 8) | (uint32_t)rgb[2];
    }
    if (a->ui->mu.focus != mu_get_id(ctx, "Hex", 3)) snprintf(a->hex, sizeof a->hex, "#%06x", (unsigned)(*c & 0xFFFFFF));
    mu_layout_row(ctx, 3, (int[]){ label_w(a), st_ui_px(a->ui, 120), st_ui_px(a->ui, 80) }, 0);
    mu_label(ctx, "Hex");
    mu_Rect hr = mu_layout_next(ctx);
    int res = mu_textbox_raw(ctx, a->hex, sizeof a->hex, mu_get_id(ctx, "Hex", 3), hr, MU_OPT_SELECTALL);
    st_ui_register(a->ui, "Hex", hr);
    bool apply = st_button(a->ui, "Apply") || (res & MU_RES_SUBMIT);
    if (apply) {
        const char *h = a->hex[0] == '#' ? a->hex + 1 : a->hex;
        char *end = NULL;
        unsigned long v = strtoul(h, &end, 16);
        if (strlen(h) == 6 && end && *end == 0) {
            if (v != (*c & 0xFFFFFF)) { change(a); *c = (uint32_t)v; }
        } else {
            st_app_message(a, true, "Type a colour as six hex digits, like #1a1c2c");
        }
    }
    /* checks */
    st_heading(a->ui, "Checks");
    float cr = contrast(p->c[0], p->c[4]);
    bool ordered = true;
    for (int k = 1; k < 5; k++) if (lum(p->c[k]) < lum(p->c[k - 1])) ordered = false;
    int uniq = 0;
    for (int k = 0; k < 5; k++) {
        bool dup = false;
        for (int j = 0; j < k; j++) if ((p->c[j] & 0xFFFFFF) == (p->c[k] & 0xFFFFFF)) dup = true;
        if (!dup) uniq++;
    }
    char line[160];
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    snprintf(line, sizeof line, "%s Text contrast (slot 4 on slot 0): %.1f:1%s", cr >= 4.5f ? "OK:" : "Fix:", (double)cr,
             cr >= 4.5f ? "" : " (4.5:1 or more reads best)");
    mu_label(ctx, line);
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    snprintf(line, sizeof line, "%s %s", ordered ? "OK:" : "Fix:", ordered ? "Dark to light" : "Not dark to light (games expect slot 0 darkest)");
    mu_label(ctx, line);
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    snprintf(line, sizeof line, "%s %d different colours", uniq == 5 ? "OK:" : "Fix:", uniq);
    mu_label(ctx, line);
    /* every sprite in this palette, so a palette meant for another level or a night scene can be judged on the art */
    if (a->proj.nspr > 0) {
        st_heading(a->ui, "Sprites in this palette");
        int th = st_ui_px(a->ui, 64);
        int n = a->proj.nspr < 12 ? a->proj.nspr : 12;
        int widths[12];
        for (int i = 0; i < n; i++) widths[i] = th;
        mu_layout_row(ctx, n, widths, th);
        for (int i = 0; i < n; i++) {
            st_sprite *sp = &a->proj.spr[i];
            mu_Rect r = mu_layout_next(ctx);
            mu_draw_rect(ctx, r, mu_color((int)(p->c[0] >> 16 & 255), (int)(p->c[0] >> 8 & 255), (int)(p->c[0] & 255), 255));
            int b3 = st_ui_px(a->ui, 3);
            st_image(a->ui, st_fit(mu_rect(r.x + b3, r.y + b3, r.w - 2 * b3, r.h - 2 * b3), sp->w, sp->h), st_sprite_frame(sp, 0), sp->w, sp->h, p->c, false);
            char key[80];
            snprintf(key, sizeof key, "Preview %s", sp->name);
            st_ui_register(a->ui, key, r);
        }
    }
    /* actions */
    mu_layout_row(ctx, 2, (int[]){ st_ui_px(a->ui, 160), st_ui_px(a->ui, 160) }, 0);
    if (st_button(a->ui, "Sort dark to light")) {
        change(a);
        for (int i = 1; i < 5; i++)
            for (int j = i; j > 0 && lum(p->c[j]) < lum(p->c[j - 1]); j--) { uint32_t t = p->c[j]; p->c[j] = p->c[j - 1]; p->c[j - 1] = t; }
    }
    if (st_button(a->ui, "Delete palette")) {
        if (a->proj.npal <= 1) st_app_message(a, true, "A project needs at least one palette");
        else { change(a); st_project_delete_palette(&a->proj, a->sel_pal); clamp_selection(a); return; }
    }
    /* the built-in themes */
    st_heading(a->ui, "Start from a theme");
    int n = kb_theme_count();
    int mini = st_ui_px(a->ui, 22);
    for (int i = 0; i < n; i++) {
        const kb_palette *t = kb_theme_get(i);
        if (!t) continue;
        mu_layout_row(ctx, 6, (int[]){ st_ui_px(a->ui, 150), mini, mini, mini, mini, mini }, mini);
        char label[80];
        snprintf(label, sizeof label, "%s##theme", t->name);
        if (st_button(a->ui, label)) {
            change(a);
            for (int k = 0; k < 5; k++) p->c[k] = ((uint32_t)t->colors[k].r << 16) | ((uint32_t)t->colors[k].g << 8) | t->colors[k].b;
            snprintf(p->name, sizeof p->name, "%s", t->name);
        }
        for (int k = 0; k < 5; k++) {
            mu_Rect r = mu_layout_next(ctx);
            st_swatch(a->ui, r, ((uint32_t)t->colors[k].r << 16) | ((uint32_t)t->colors[k].g << 8) | t->colors[k].b, false);
        }
    }
}

/* ------------------------------------------------------------------ sprite editor */
static void plot(const st_sprite *s, uint8_t *f, int x, int y, uint8_t v) {
    if (x >= 0 && y >= 0 && x < s->w && y < s->h) f[y * s->w + x] = v;
}
static void line_px(const st_sprite *s, uint8_t *f, int x0, int y0, int x1, int y1, uint8_t v) {
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1, dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (;;) {
        plot(s, f, x0, y0, v);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}
static void rect_px(const st_sprite *s, uint8_t *f, int x0, int y0, int x1, int y1, uint8_t v, bool filled) {
    if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++)
            if (filled || y == y0 || y == y1 || x == x0 || x == x1) plot(s, f, x, y, v);
}
static void ellipse_px(const st_sprite *s, uint8_t *f, int x0, int y0, int x1, int y1, uint8_t v) {
    if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
    double cx = (x0 + x1) / 2.0, cy = (y0 + y1) / 2.0, rx = (x1 - x0) / 2.0 + 0.5, ry = (y1 - y0) / 2.0 + 0.5;
    /* a pixel is on the outline if it is inside and one of its 4 neighbours is outside */
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
#define IN(px, py) ((((px) - cx) * ((px) - cx)) / (rx * rx) + (((py) - cy) * ((py) - cy)) / (ry * ry) <= 1.0)
            if (IN(x, y) && (!IN(x - 1, y) || !IN(x + 1, y) || !IN(x, y - 1) || !IN(x, y + 1))) plot(s, f, x, y, v);
#undef IN
        }
}
/* the stroke and onion-skin buffers hold one frame of the sprite being edited */
static bool scratch(st_app *a, size_t n) {
    if (n <= a->scratch_cap) return true;
    uint8_t *b = realloc(a->stroke_base, n), *c = b ? realloc(a->composite, n) : NULL;
    if (b) a->stroke_base = b;
    if (c) a->composite = c;
    if (!b || !c) return false;
    a->scratch_cap = n;
    return true;
}

static void flood(st_app *a, const st_sprite *s, uint8_t *f, int x, int y, uint8_t v) {
    if (x < 0 || y < 0 || x >= s->w || y >= s->h) return;
    uint8_t old = f[y * s->w + x];
    if (old == v) return;
    size_t need = (size_t)s->w * (size_t)s->h * 4 + 4;
    if (need > a->flood_cap) {
        int *ns = realloc(a->flood_stack, need * sizeof *ns);
        if (!ns) return;
        a->flood_stack = ns;
        a->flood_cap = need;
    }
    int *stack = a->flood_stack;
    int n = 0;
    stack[n++] = y * s->w + x;
    while (n) {
        int i = stack[--n], px = i % s->w, py = i / s->w;
        if (f[i] != old) continue;
        f[i] = v;
        if (px > 0) stack[n++] = i - 1;
        if (px < s->w - 1) stack[n++] = i + 1;
        if (py > 0) stack[n++] = i - s->w;
        if (py < s->h - 1) stack[n++] = i + s->w;
    }
}

static const uint32_t *sprite_colours(const st_app *a, const st_sprite *s) {
    return a->proj.pal[s->pal >= 0 && s->pal < a->proj.npal ? s->pal : 0].c;
}

/* an editable pixel image (a sprite frame or a tile) with the drawing tools; geometry from s->w, s->h.
 * prev: a frame to show faintly under transparent pixels (onion skin), or NULL. Returns where it was drawn. */
mu_Rect st_pixel_canvas(st_app *a, const st_sprite *s, uint8_t *f, const uint8_t *prev, const uint32_t *pal, mu_Rect area,
                        const char *key) {
    mu_Context *ctx = &a->ui->mu;
    /* whole pixels when the image fits at least once; shrunk to fit when it is larger than the space */
    int zoom = area.w / s->w < area.h / s->h ? area.w / s->w : area.h / s->h, dw, dh;
    if (zoom >= 1) { dw = s->w * zoom; dh = s->h * zoom; }
    else if ((long)area.w * s->h <= (long)area.h * s->w) { dw = area.w; dh = (int)((long)s->h * area.w / s->w); }
    else { dh = area.h; dw = (int)((long)s->w * area.h / s->h); }
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;
    mu_Rect r = mu_rect(area.x + (area.w - dw) / 2, area.y + (area.h - dh) / 2, dw, dh);
    mu_Id id = mu_get_id(ctx, key, (int)strlen(key));
    mu_update_control(ctx, id, r, MU_OPT_HOLDFOCUS);
    st_ui_register(a->ui, key, r);
    int mx = (int)((long)(ctx->mouse_pos.x - r.x) * s->w / r.w), my = (int)((long)(ctx->mouse_pos.y - r.y) * s->h / r.h);
    if (ctx->mouse_pos.x < r.x) mx = -1;
    if (ctx->mouse_pos.y < r.y) my = -1;
    uint8_t v = a->tool == ST_TOOL_ERASER ? ST_CLEAR : (uint8_t)a->color;
    if (ctx->focus == id && ctx->mouse_pressed == MU_MOUSE_LEFT && !a->stroking) {
        if (a->tool == ST_TOOL_PICK) {
            if (mx >= 0 && my >= 0 && mx < s->w && my < s->h) {
                uint8_t got = f[my * s->w + mx];
                if (got < 5) a->color = got;
            }
        } else {
            change(a);   /* f stays valid: the undo snapshot is a copy */
            a->stroking = true;
            a->sx = a->lx = mx;
            a->sy = a->ly = my;
            if (!scratch(a, (size_t)s->w * (size_t)s->h)) { a->stroking = false; return r; }
            memcpy(a->stroke_base, f, (size_t)s->w * (size_t)s->h);
            if (a->tool == ST_TOOL_FILL) { flood(a, s, f, mx, my, v); a->stroking = false; }
            else if (a->tool == ST_TOOL_PENCIL || a->tool == ST_TOOL_ERASER) plot(s, f, mx, my, v);
        }
    }
    if (a->stroking) {
        if (a->tool == ST_TOOL_PENCIL || a->tool == ST_TOOL_ERASER) {
            line_px(s, f, a->lx, a->ly, mx, my, v);
        } else {
            memcpy(f, a->stroke_base, (size_t)s->w * (size_t)s->h);
            if (a->tool == ST_TOOL_LINE) line_px(s, f, a->sx, a->sy, mx, my, v);
            else if (a->tool == ST_TOOL_RECT) rect_px(s, f, a->sx, a->sy, mx, my, v, false);
            else if (a->tool == ST_TOOL_FILLED) rect_px(s, f, a->sx, a->sy, mx, my, v, true);
            else if (a->tool == ST_TOOL_ELLIPSE) ellipse_px(s, f, a->sx, a->sy, mx, my, v);
        }
        a->lx = mx;
        a->ly = my;
        a->last_change = a->now;
        if (!(ctx->mouse_down & MU_MOUSE_LEFT)) { a->stroking = false; mu_set_focus(ctx, 0); }
    }
    /* draw: onion skin of the previous frame under the transparent pixels */
    const uint8_t *show = f;
    if (prev && scratch(a, (size_t)s->w * (size_t)s->h)) {
        for (int i = 0; i < s->w * s->h; i++) a->composite[i] = f[i] < 5 ? f[i] : prev[i] < 5 ? (uint8_t)(10 + prev[i]) : ST_CLEAR;
        show = a->composite;
    }
    st_image(a->ui, r, show, s->w, s->h, pal, true);
    if (a->grid && zoom >= 6) {
        mu_Color gc = mu_color(0, 0, 0, 40);
        for (int x = 1; x < s->w; x++) mu_draw_rect(ctx, mu_rect(r.x + x * zoom, r.y, 1, r.h), gc);
        for (int y = 1; y < s->h; y++) mu_draw_rect(ctx, mu_rect(r.x, r.y + y * zoom, r.w, 1), gc);
    }
    return r;
}

/* the drawing tools and the five colours (+ transparent, grid); the colour row has `extra` more cells for the caller */
void st_pixel_tools(st_app *a, const uint32_t *pal, int extra, const int *extra_w) {
    mu_Context *ctx = &a->ui->mu;
    int tw = st_ui_px(a->ui, 82), all = mu_get_current_container(ctx)->body.w - 2 * ctx->style->padding;
    if (ST_TOOL_COUNT * (tw + ctx->style->spacing) > all) tw = all / ST_TOOL_COUNT - ctx->style->spacing;   /* a narrow window */
    if (tw < st_ui_px(a->ui, 66)) tw = st_ui_px(a->ui, 66);
    mu_layout_row(ctx, ST_TOOL_COUNT, (int[]){ tw, tw, tw, tw, tw, tw, tw, tw }, 0);
    for (int t = 0; t < ST_TOOL_COUNT; t++)
        if (st_button_on(a->ui, TOOL_NAMES[t], a->tool == t)) a->tool = t;
    int sw = st_ui_px(a->ui, 34), widths[16];
    for (int k = 0; k < 5; k++) widths[k] = sw;
    widths[5] = st_ui_px(a->ui, 70);
    widths[6] = st_ui_px(a->ui, 76);
    for (int k = 0; k < extra && k < 9; k++) widths[7 + k] = extra_w[k];
    mu_layout_row(ctx, 7 + extra, widths, sw);
    for (int k = 0; k < 5; k++) {
        mu_Rect r = mu_layout_next(ctx);
        char key[16];
        snprintf(key, sizeof key, "Colour %d", k);
        mu_Id id = mu_get_id(ctx, key, (int)strlen(key));
        mu_update_control(ctx, id, r, 0);
        if (ctx->mouse_pressed == MU_MOUSE_LEFT && ctx->focus == id) { a->color = k; if (a->tool == ST_TOOL_ERASER || a->tool == ST_TOOL_PICK) a->tool = ST_TOOL_PENCIL; }
        st_swatch(a->ui, r, pal[k], a->color == k && a->tool != ST_TOOL_ERASER);
        st_ui_register(a->ui, key, r);
    }
    if (st_button_on(a->ui, "Clear##colour", a->tool == ST_TOOL_ERASER)) a->tool = ST_TOOL_ERASER;
    if (st_button_on(a->ui, "Grid", a->grid)) a->grid = !a->grid;
}

/* a "Palette: name" button with a menu of the project's palettes; `key` keeps menus apart */
void st_palette_menu(st_app *a, int *pal, const char *key, int width) {
    mu_Context *ctx = &a->ui->mu;
    char pl[120], popup[48];
    snprintf(pl, sizeof pl, "Palette: %s##%s", a->proj.pal[*pal >= 0 && *pal < a->proj.npal ? *pal : 0].name, key);
    snprintf(popup, sizeof popup, "Palette menu %s", key);
    mu_layout_row(ctx, 1, (int[]){ width }, 0);
    if (st_button(a->ui, pl)) mu_open_popup(ctx, popup);
    if (mu_begin_popup(ctx, popup)) {
        for (int i = 0; i < a->proj.npal; i++) {
            char item[90];
            snprintf(item, sizeof item, "%s##use%d", a->proj.pal[i].name, i);
            int mini = st_ui_px(a->ui, 18);
            mu_layout_row(ctx, 6, (int[]){ st_ui_px(a->ui, 150), mini, mini, mini, mini, mini }, 0);
            if (st_button_on(a->ui, item, *pal == i)) {
                if (*pal != i) { change(a); *pal = i; }
                mu_get_current_container(ctx)->open = 0;
            }
            for (int k = 0; k < 5; k++) st_swatch(a->ui, mu_layout_next(ctx), a->proj.pal[i].c[k], false);
        }
        mu_end_popup(ctx);
    }
}

/* the frame strip and its buttons, under the sprite canvas */
static int frame_cols(st_app *a, int width) {   /* how many thumbnails fit side by side */
    int n = width / (st_ui_px(a->ui, 56) + a->ui->mu.style->spacing);
    return n < 1 ? 1 : n > 16 ? 16 : n;
}

static void frame_strip(st_app *a, st_sprite *s, int width) {
    mu_Context *ctx = &a->ui->mu;
    int aw = st_ui_px(a->ui, 96), per = frame_cols(a, width);
    if (5 * (aw + ctx->style->spacing) > width) aw = width / 5 - ctx->style->spacing;
    int th = st_ui_px(a->ui, 56);
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    mu_label(ctx, "Frames");
    int cols = s->nframes < per ? s->nframes : per;
    int widths[16];
    for (int i = 0; i < cols; i++) widths[i] = th;
    for (int start = 0; start < s->nframes; start += per) {
        int n = s->nframes - start < per ? s->nframes - start : per;
        mu_layout_row(ctx, n, widths, th);
        for (int i = start; i < start + n; i++) {
            mu_Rect r = mu_layout_next(ctx);
            char key[24];
            snprintf(key, sizeof key, "Frame %d", i + 1);
            mu_Id id = mu_get_id(ctx, key, (int)strlen(key));
            mu_update_control(ctx, id, r, 0);
            if (ctx->mouse_pressed == MU_MOUSE_LEFT && ctx->focus == id) a->frame = i;
            mu_draw_rect(ctx, r, i == a->frame ? mu_color(107, 79, 168, 255) : ctx->style->colors[MU_COLOR_BASE]);
            int b = st_ui_px(a->ui, 3);
            st_image(a->ui, st_fit(mu_rect(r.x + b, r.y + b, r.w - 2 * b, r.h - 2 * b), s->w, s->h), st_sprite_frame(s, i), s->w, s->h,
                     sprite_colours(a, s), true);
            st_ui_register(a->ui, key, r);
        }
    }
    mu_layout_row(ctx, 5, (int[]){ aw, aw, aw, aw, aw }, 0);
    if (st_button(a->ui, "+ Frame")) {
        change(a);
        int nf = st_sprite_add_frame(s, -1);
        if (nf >= 0) a->frame = nf;
        else st_app_message(a, true, "This sprite can have up to %d frames", st_sprite_max_frames(s->w, s->h));
    }
    if (st_button(a->ui, "Duplicate")) {
        change(a);
        int nf = st_sprite_add_frame(s, a->frame);
        if (nf >= 0) a->frame = nf;
        else st_app_message(a, true, "This sprite can have up to %d frames", st_sprite_max_frames(s->w, s->h));
    }
    if (st_button(a->ui, "Delete frame") && s->nframes > 1) { change(a); st_sprite_delete_frame(s, a->frame); clamp_selection(a); }
    if (st_button(a->ui, "Move left") && a->frame > 0) { change(a); st_sprite_move_frame(s, a->frame, -1); a->frame--; }
    if (st_button(a->ui, "Move right") && a->frame < s->nframes - 1) { change(a); st_sprite_move_frame(s, a->frame, 1); a->frame++; }
}

static void sprite_editor(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_sprite *s = &a->proj.spr[a->sel_spr];
    char title[120];
    snprintf(title, sizeof title, "%s  (%d×%d, %d frame%s)", s->name, s->w, s->h, s->nframes, s->nframes == 1 ? "" : "s");
    st_heading(a->ui, title);
    int ex[2] = { st_ui_px(a->ui, 76), st_ui_px(a->ui, 76) };
    st_pixel_tools(a, sprite_colours(a, s), 2, ex);
    if (st_button_on(a->ui, "Onion", a->onion)) a->onion = !a->onion;
    if (st_button_on(a->ui, a->playing ? "Stop##anim" : "Animate", a->playing)) a->playing = !a->playing;
    /* which palette the sprite is shown and saved in */
    st_palette_menu(a, &s->pal, "sprpal", st_ui_px(a->ui, 260));
    /* frame actions */
    int aw = st_ui_px(a->ui, 96);
    mu_layout_row(ctx, 6, (int[]){ aw, aw, aw, aw, aw, aw }, 0);
    uint8_t *f = st_sprite_frame(s, a->frame);
    size_t fs = (size_t)s->w * (size_t)s->h;
    if (st_button(a->ui, "Flip H")) {
        change(a);
        for (int y = 0; y < s->h; y++)
            for (int x = 0; x < s->w / 2; x++) { uint8_t t = f[y * s->w + x]; f[y * s->w + x] = f[y * s->w + s->w - 1 - x]; f[y * s->w + s->w - 1 - x] = t; }
    }
    if (st_button(a->ui, "Flip V")) {
        change(a);
        for (int y = 0; y < s->h / 2; y++)
            for (int x = 0; x < s->w; x++) { uint8_t t = f[y * s->w + x]; f[y * s->w + x] = f[(s->h - 1 - y) * s->w + x]; f[(s->h - 1 - y) * s->w + x] = t; }
    }
    if (st_button(a->ui, "Rotate 90°")) {
        if (s->w != s->h) st_app_message(a, true, "Only square sprites can be rotated");
        else {
            change(a);
            if (!scratch(a, fs)) return;
            memcpy(a->stroke_base, f, fs);
            for (int y = 0; y < s->h; y++)
                for (int x = 0; x < s->w; x++) f[x * s->w + (s->w - 1 - y)] = a->stroke_base[y * s->w + x];
        }
    }
    if (st_button(a->ui, "Clear frame")) { change(a); memset(f, ST_CLEAR, fs); }
    if (st_button(a->ui, "Delete sprite")) {
        change(a);
        st_project_delete_sprite(&a->proj, a->sel_spr);
        a->sel_spr = a->proj.nspr ? (a->sel_spr > 0 ? a->sel_spr - 1 : 0) : -1;
        forget_sizes(a);
        a->frame = a->anim = 0;
        clamp_selection(a);
        return;
    }
    mu_label(ctx, "");

    /* canvas on the left, preview and properties on the right */
    mu_Container *cnt = mu_get_current_container(ctx);
    int right = st_ui_px(a->ui, 280);
    /* the canvas takes what the rows above and below it leave (heading + 4 rows above; label, thumbnails, buttons below) */
    int row = st_font_height(a->ui->font) + 2 * ctx->style->padding + ctx->style->spacing;
    int total_h = st_space_left(a, 0), strip_h = 2 * row + st_ui_px(a->ui, 56) + 2 * ctx->style->spacing;
    int left = cnt->body.w - 2 * ctx->style->padding - right - ctx->style->spacing;
    if (left < st_ui_px(a->ui, 300)) left = st_ui_px(a->ui, 300);
    strip_h += (s->nframes - 1) / frame_cols(a, left) * (st_ui_px(a->ui, 56) + ctx->style->spacing);
    if (total_h < st_ui_px(a->ui, 200) + strip_h) total_h = st_ui_px(a->ui, 200) + strip_h;
    mu_layout_row(ctx, 2, (int[]){ -right - ctx->style->spacing, -1 }, total_h);
    mu_layout_begin_column(ctx);
    {
        mu_layout_row(ctx, 1, (int[]){ -1 }, total_h - strip_h);
        mu_Rect r = st_pixel_canvas(a, s, st_sprite_frame(s, a->frame), a->onion && a->frame > 0 ? st_sprite_frame(s, a->frame - 1) : NULL,
                                    sprite_colours(a, s), mu_layout_next(ctx), "Sprite canvas");
        s = &a->proj.spr[a->sel_spr];
#define SX(v) (r.x + (int)((long)(v) * r.w / s->w))
#define SY(v) (r.y + (int)((long)(v) * r.h / s->h))
        mu_draw_box(ctx, mu_rect(SX(s->hx), SY(s->hy), SX(s->hx + s->hw) - SX(s->hx), SY(s->hy + s->hh) - SY(s->hy)), mu_color(255, 120, 200, 200));
        int ox = (SX(s->ox) + SX(s->ox + 1)) / 2, oy = (SY(s->oy) + SY(s->oy + 1)) / 2, k = st_ui_px(a->ui, 6);
#undef SX
#undef SY
        mu_draw_rect(ctx, mu_rect(ox - k, oy, 2 * k + 1, 1), mu_color(120, 220, 255, 230));
        mu_draw_rect(ctx, mu_rect(ox, oy - k, 1, 2 * k + 1), mu_color(120, 220, 255, 230));
        frame_strip(a, s, left);
    }
    mu_layout_end_column(ctx);
    mu_layout_begin_column(ctx);
    {
        int pv = st_ui_px(a->ui, 128);
        mu_layout_row(ctx, 1, (int[]){ pv }, pv);
        mu_Rect pr = mu_layout_next(ctx);
        int shown = a->frame;
        if (a->playing && s->nanims > 0 && a->anim >= 0) {
            st_anim *an = &s->anims[a->anim];
            int step = (int)(a->now * an->fps);
            shown = an->first + (an->loop ? step % an->count : (step < an->count ? step : an->count - 1));
        }
        const uint32_t *bgc = sprite_colours(a, s);
        mu_draw_rect(ctx, pr, mu_color((int)(bgc[0] >> 16 & 255), (int)(bgc[0] >> 8 & 255), (int)(bgc[0] & 255), 255));
        st_image(a->ui, st_fit(pr, s->w, s->h), st_sprite_frame(s, shown), s->w, s->h, sprite_colours(a, s), false);
        text_field(a, "Sprite name", s->name, sizeof s->name);
        int nw = st_ui_px(a->ui, 56);
        /* size: typed, applied with Resize (every frame keeps its top-left part) */
        if (a->size_spr != a->sel_spr + 1) { a->size_w = s->w; a->size_h = s->h; a->size_spr = a->sel_spr + 1; }
        mu_layout_row(ctx, 4, (int[]){ label_w(a), nw, nw, -1 }, 0);
        mu_label(ctx, "Size");
        typed_int(a, "Sprite W", &a->size_w, 1, ST_SPRITE_DRAWN);
        typed_int(a, "Sprite H", &a->size_h, 1, ST_SPRITE_DRAWN);
        if (st_button(a->ui, "Resize##sprite") && (a->size_w != s->w || a->size_h != s->h)) {
            if (s->nframes > st_sprite_max_frames(a->size_w, a->size_h)) {
                st_app_message(a, true, "%d frames of %d×%d do not fit in one picture (at most %d)", s->nframes, a->size_w, a->size_h,
                               st_sprite_max_frames(a->size_w, a->size_h));
            } else {
                change(a);
                s = &a->proj.spr[a->sel_spr];
                if (!st_sprite_resize(s, a->size_w, a->size_h)) st_app_message(a, true, "Not enough memory to resize the sprite");
                else st_app_message(a, false, "%s is now %d×%d", s->name, s->w, s->h);
            }
            a->size_spr = 0;
        }
        mu_layout_row(ctx, 3, (int[]){ label_w(a), nw, nw }, 0);
        mu_label(ctx, "Origin");
        number_field(a, "ox", &s->ox, -s->w, 2 * s->w);
        number_field(a, "oy", &s->oy, -s->h, 2 * s->h);
        mu_layout_row(ctx, 3, (int[]){ label_w(a), nw, nw }, 0);
        mu_label(ctx, "Hit box at");
        number_field(a, "hx", &s->hx, -s->w, 2 * s->w);
        number_field(a, "hy", &s->hy, -s->h, 2 * s->h);
        mu_layout_row(ctx, 3, (int[]){ label_w(a), nw, nw }, 0);
        mu_label(ctx, "Hit box size");
        number_field(a, "hw", &s->hw, 0, 2 * s->w);
        number_field(a, "hh", &s->hh, 0, 2 * s->h);
        /* animations */
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        mu_label(ctx, "Animations");
        for (int i = 0; i < s->nanims; i++) {
            char label[80];
            snprintf(label, sizeof label, "%s##anim%d", s->anims[i].name, i);
            mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
            if (st_button_on(a->ui, label, a->anim == i)) a->anim = i;
        }
        if (a->anim >= 0 && a->anim < s->nanims) {
            st_anim *an = &s->anims[a->anim];
            text_field(a, "Animation", an->name, sizeof an->name);
            mu_layout_row(ctx, 4, (int[]){ label_w(a), st_ui_px(a->ui, 48), st_ui_px(a->ui, 48), st_ui_px(a->ui, 48) }, 0);
            mu_label(ctx, "First, count, fps");
            number_field(a, "first", &an->first, 0, s->nframes - 1);
            number_field(a, "count", &an->count, 1, s->nframes - an->first);
            number_field(a, "fps", &an->fps, 1, 60);
            mu_layout_row(ctx, 2, (int[]){ label_w(a), -1 }, 0);
            mu_label(ctx, "");
            int loop = an->loop;
            if (mu_checkbox(ctx, "Loop", &loop)) { change(a); an->loop = loop != 0; }
        }
        mu_layout_row(ctx, 2, (int[]){ st_ui_px(a->ui, 130), -1 }, 0);
        if (st_button(a->ui, "+ Animation")) {
            if (s->nanims >= ST_MAX_ANIMS) st_app_message(a, true, "A sprite can have up to %d animations", ST_MAX_ANIMS);
            else {
                change(a);
                s->anims[s->nanims] = (st_anim){ "", 0, s->nframes, 8, true };
                snprintf(s->anims[s->nanims].name, sizeof s->anims[0].name, "anim %d", s->nanims + 1);
                a->anim = s->nanims++;
            }
        }
        if (st_button(a->ui, "Delete animation") && s->nanims > 0 && a->anim >= 0) {
            change(a);
            memmove(&s->anims[a->anim], &s->anims[a->anim + 1], (size_t)(s->nanims - a->anim - 1) * sizeof s->anims[0]);
            s->nanims--;
            clamp_selection(a);
        }
    }
    mu_layout_end_column(ctx);

}

/* ------------------------------------------------------------------ frame */
static void draw_frame(st_app *a, int W, int H, double now) {
    a->now = now;
    a->frame_no++;
    a->typing = NULL;
    if (!st_canvas_resize(&a->canvas, W, H)) return;
    st_ui *ui = a->ui;
    ui->mu.time = now;
    ui->mu.screen = mu_vec2(W, H);
    st_ui_begin(ui);
    if (ui->mu.focus != a->edit_focus) a->edit_focus = 0;
    if (!a->has_project) {
        start_screen(a, W, H);
    } else {
        int topH = st_font_height(ui->font) + 4 * ui->mu.style->padding, statusH = topH;
        int side = st_ui_px(ui, 250);
        clamp_selection(a);
        top_bar(a, W, topH);
        left_list(a, mu_rect(0, topH, side, H - topH - statusH));
        status_line(a, mu_rect(0, H - statusH, W, statusH));
        begin_panel_window(a, "##editor", mu_rect(side, topH, W - side, H - topH - statusH));
        st_help(a, a->view);
        st_project *p = &a->proj;
        switch (a->view) {
        case ST_VIEW_SETTINGS: settings_page(a); break;
        case ST_VIEW_FLAGS: flags_page(a); break;
        case ST_VIEW_PALETTE: palette_editor(a); break;
        case ST_VIEW_SPRITE:
            if (p->nspr > 0 && a->sel_spr >= 0) sprite_editor(a);
            else empty_page(a, "No sprites yet", "Type a width and height on the left (in pixels) and press + Sprite. Sprites are "
                            "the pictures of the player, enemies and other things that move. For the pieces a level is built "
                            "from, make a tile set instead.", NULL, ST_VIEW_SPRITE);
            break;
        case ST_VIEW_TILESET:
            if (p->nts > 0) st_tileset_editor(a);
            else empty_page(a, "No tile sets yet", "Type a tile size on the left (in pixels; 8 or 16 are good starts) and press "
                            "+ Tile set. Tiles are the squares you paint maps with.", NULL, ST_VIEW_TILESET);
            break;
        case ST_VIEW_MAP:
            if (p->nmap > 0 && p->map[a->sel_map].w3) st_world_editor(a);
            else if (p->nmap > 0 && p->nts > 0) st_map_editor(a);
            else if (p->nmap > 0) empty_page(a, "This map needs tiles", "A 2D map is painted with tiles, so make a tile set first "
                                             "(a 3D map needs none).", "Go to tile sets", ST_VIEW_TILESET);
            else if (p->nts == 0) empty_page(a, "First, some tiles", "2D maps are painted with tiles, so make a tile set first. "
                                             "Or press + 3D map on the left: a 3D map is built from blocks and needs no tiles.",
                                             "Go to tile sets", ST_VIEW_TILESET);
            else empty_page(a, "No maps yet", "Type a width and height on the left (in tiles) and press + Map. One screen is "
                            "240×240 pixels, so with 16-pixel tiles it is 15×15 tiles.", NULL, ST_VIEW_MAP);
            break;
        case ST_VIEW_OBJECT:
            if (p->nobj > 0) st_object_editor(a);
            else empty_page(a, "No objects yet", "Press + Object on the left. The first object is your player; after that make "
                            "enemies, coins and anything else, then place them on your maps (World tab).", NULL, ST_VIEW_OBJECT);
            break;
        case ST_VIEW_SCRIPT:
            if (p->nscript > 0 && a->sel_script >= 0) script_editor(a);
            else empty_page(a, "No scripts yet", "Scripts are optional. + Script starts an empty one and Import .lua brings in a "
                            "file. An object's page can also make a script for that object, with its functions ready to fill in.",
                            NULL, ST_VIEW_SCRIPT);
            break;
        case ST_VIEW_IMPORT: script_editor(a); break;
        case ST_VIEW_SCREENS: st_screens_page(a); break;
        case ST_VIEW_EXPORT: st_export_page(a); break;
        case ST_VIEW_SFX:
            if (p->nsfx > 0) st_sfx_editor(a);
            else empty_page(a, "No sound effects yet", "Press + Sound effect on the left: it starts as a blip, and the "
                            "buttons Jump, Coin, Hit and the rest make other kinds in one click.", NULL, ST_VIEW_SFX);
            break;
        case ST_VIEW_TUNE:
            if (p->ntune > 0) st_tune_editor(a);
            else empty_page(a, "No tunes yet", "Press + Tune on the left to start one: a grid where each click puts a "
                            "note down.", NULL, ST_VIEW_TUNE);
            break;
        case ST_VIEW_AUDIO: st_audio_page(a); break;
        case ST_VIEW_HUD: st_hud_page(a); break;
        case ST_VIEW_SCENE:
            if (p->nscene > 0) st_scene_page(a);
            else empty_page(a, "No cutscenes yet", "Press + Cutscene on the left: a timeline on one of your maps where the camera "
                            "and objects move and dialogue, sounds and other cues happen, while the game stands still.", NULL, ST_VIEW_SCENE);
            break;
        case ST_VIEW_PARTICLES:
            if (p->npfx > 0) st_particles_page(a);
            else empty_page(a, "No particles yet", "Press + Particles on the left: it starts as a sparkle, and the buttons "
                            "Explosion, Smoke, Fire, Rain, Snow and the rest make other kinds in one click.", NULL, ST_VIEW_PARTICLES);
            break;
        case ST_VIEW_SONG:
            if (p->nsong > 0) st_song_editor(a);
            else empty_page(a, "No songs yet", "Press + Song on the left: a piano roll where you draw notes with the mouse, "
                            "with up to eight tracks, each its own instrument.", NULL, ST_VIEW_SONG);
            break;
        case ST_VIEW_VARS: st_variables_page(a); break;
        case ST_VIEW_DIALOGUE: st_dialogue_page(a); break;
        case ST_VIEW_MENUS: st_menus_page(a); break;
        case ST_VIEW_PLAYER: st_player_page(a); break;
        case ST_VIEW_LANGS: st_langs_page(a); break;
        case ST_VIEW_LEARN: st_learn_page(a); break;
        case ST_VIEW_EVENTS: st_events_editor(a); break;
        case ST_VIEW_MAT3:
            if (p->nmat3 > 0) st_mat3_page(a);
            else empty_page(a, "No 3D materials yet", "Press + Material on the left. A material says how a 3D surface is coloured: "
                            "shaded from dark to light, one colour, glowing, in hard bands, or with a sprite drawn on it. The "
                            "first 3D map makes a few to start with.", NULL, ST_VIEW_MAT3);
            break;
        case ST_VIEW_MODEL: st_model_page(a); break;
        default: guide_page(a); break;
        }
        mu_end_window(&ui->mu);
        if (a->view != ST_VIEW_LEARN) st_learn_stop(a);   /* the example runs only while its page is shown */
        st_play_window(a, W, H, topH);   /* over everything */
        st_cheat_window(a, W, H, topH);
        st_evref_window(a, W, H, topH);
        st_tutorial_window(a, W, H, topH);
        st_find_window(a, W, H, topH);
        autosave(a);
    }
    a->nkeys = 0;   /* keys nobody took this frame */
    if (a->view != ST_VIEW_SONG) {   /* the music editor plays only while it is shown */
        if (a->se.ks) st_song_stop(a);
        a->song_focus = false;
    }
    st_ui_end(ui, &a->canvas);
    if (ui->mu.copied[0]) {
        if (a->clip_set) a->clip_set(ui->mu.copied);
        ui->mu.copied[0] = 0;
    }
    st_tutorial_highlight(a);
    for (int i = 0; i < a->nfields; i++)   /* a box no longer shown was left: it does not wait to be shown for something else */
        if (a->fields[i]->editing && a->fields[i]->drawn != a->frame_no) a->fields[i]->editing = false;
}

void st_app_frame(st_app *a, int W, int H, double now) {
    const mu_Context *ctx = &a->ui->mu;
    if (a->typing && ctx->mouse_pressed) {
        mu_Rect r = a->typing->r;
        int x = ctx->mouse_pos.x - r.x, y = ctx->mouse_pos.y - r.y;
        if (x < 0 || y < 0 || x >= r.w || y >= r.h) { a->now = now; take_typed(a); }
    }
    draw_frame(a, W, H, now);
}

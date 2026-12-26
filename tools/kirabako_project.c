/* kirabako-project — Kirabako Studio projects (.kbproj folders) without the Studio's window: check, export, tidy.
 * The same loading, exporting and checking code as the Studio's. The files are described in docs/STUDIO_FILES.md. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kirabako/kirabako.h"
#include "kirabako/kb_platform.h"
#include "st_project.h"
#include "st_publish.h"

static int usage(FILE *f) {
    fprintf(f, "kirabako-project %s — Kirabako Studio projects from the command line\n"
               "  kirabako-project info PROJECT.kbproj             what is in it, and mistakes that are easy to make\n"
               "  kirabako-project export PROJECT.kbproj OUT-DIR   make OUT-DIR/<name>.kbx (and its folder), checked as a console would\n"
               "  kirabako-project tidy PROJECT.kbproj NEW.kbproj  load it and save it again exactly as the Studio writes it:\n"
               "                                                   anything missing or different in NEW was not understood\n"
               "  kirabako-project eject PROJECT.kbproj OUT-DIR    turn it into an ordinary Lua cartridge folder\n",
            KB_VERSION_STRING);
    return f == stdout ? 0 : 2;
}

static int info(const st_project *p) {
    printf("%s  (%s, version %s, by %s)\n", p->name, p->id, p->version, p->developer);
    printf("%d palettes, %d sprites, %d tile sets, %d maps, %d objects, %d scripts, %d events\n", p->npal, p->nspr, p->nts, p->nmap, p->nobj, p->nscript, p->nev);
    for (int i = 0; i < p->nspr; i++) printf("  sprite %d: %s, %dx%d, %d frames\n", i, p->spr[i].name, p->spr[i].w, p->spr[i].h, p->spr[i].nframes);
    for (int i = 0; i < p->nts; i++) printf("  tile set %d: %s\n", i, p->ts[i].name);
    for (int i = 0; i < p->nobj; i++) printf("  object %d: %s (%s)\n", i, p->obj[i].name, st_behaviour_ids[p->obj[i].behaviour]);
    for (int i = 0; i < p->nmap; i++) printf("  map %d: %s, %dx%d cells\n", i, p->map[i].name, p->map[i].w, p->map[i].h);
    return 0;
}

/* ---- mistakes that are easy to make when the files are written by hand and that no format check can call wrong ---- */
static int g_warn;
#define WARN(...) do { printf("warning: " __VA_ARGS__); putchar('\n'); g_warn++; } while (0)

static bool has_anim(const st_project *p, int spr, const char *name) {
    if (!name[0] || spr < 0 || spr >= p->nspr) return !name[0];
    for (int i = 0; i < p->spr[spr].nanims; i++) if (!strcmp(p->spr[spr].anims[i].name, name)) return true;
    return false;
}
static bool has_script(const st_project *p, const char *name) { return !name[0] || st_project_find_script(p, name) >= 0; }
static bool has_obj(const st_project *p, const char *name) {
    for (int i = 0; i < p->nobj; i++) if (!strcmp(p->obj[i].name, name)) return true;
    return false;
}
static bool has_map(const st_project *p, const char *name) {
    for (int i = 0; i < p->nmap; i++) if (!strcmp(p->map[i].name, name)) return true;
    return false;
}
static bool has_var(const st_project *p, const char *name) {
    for (int i = 0; i < p->nvar; i++) if (!strcmp(p->var[i].name, name)) return true;
    return !strcmp(name, "score");
}
static bool has_dialogue(const st_project *p, const char *name) {
    for (int i = 0; i < p->ndlg; i++) if (!strcmp(p->dlg[i].name, name)) return true;
    return false;
}
static bool has_sound(const st_project *p, const char *name) {
    return st_project_sound_kind(p, name, NULL) != 0;
}

/* does the object's hit box, with its origin at x, y, lie in a solid tile of the main layer? */
static bool in_wall(const st_project *p, const st_map *m, const st_objtype *o, int x, int y) {
    if (o->sprite < 0 || o->sprite >= p->nspr || m->tileset < 0 || m->tileset >= p->nts) return false;
    const st_sprite *s = &p->spr[o->sprite];
    const st_tileset *t = &p->ts[m->tileset];
    int x0 = x - s->ox + s->hx, y0 = y - s->oy + s->hy;
    for (int py = y0; py < y0 + s->hh; py++)
        for (int px = x0; px < x0 + s->hw; px++) {
            if (px < 0 || py < 0) continue;
            int c = st_map_get(m, 1, px / t->size, py / t->size);
            if (c > 0 && c <= t->ntiles && t->solid[c - 1]) return true;
        }
    return false;
}

static void lint(const st_project *p) {
    if (!p->nmap) WARN("the project has no maps, so there is nothing to play");
    for (int i = 0; i < p->nobj; i++) {
        const st_objtype *o = &p->obj[i];
        if (!has_anim(p, o->sprite, o->anim_idle)) WARN("object %s: its sprite has no animation \"%s\" (idle)", o->name, o->anim_idle);
        if (!has_anim(p, o->sprite, o->anim_move)) WARN("object %s: its sprite has no animation \"%s\" (move)", o->name, o->anim_move);
        if (!has_script(p, o->script)) WARN("object %s: there is no script \"%s\"", o->name, o->script);
    }
    for (int i = 0; i < p->nmap; i++) {
        const st_map *m = &p->map[i];
        if (!has_script(p, m->script)) WARN("map %s: there is no script \"%s\"", m->name, m->script);
        if (m->music[0] && !has_sound(p, m->music)) WARN("map %s: there is no music \"%s\"", m->name, m->music);
        if (m->w3) continue;
        bool player = false, scripted = m->script[0] != 0;
        for (int k = 0; k < m->ninst; k++) {
            int ty = m->inst[k].type, x = m->inst[k].x, y = m->inst[k].y;
            if (ty < 0 || ty >= p->nobj) continue;
            const st_objtype *o = &p->obj[ty];
            if (o->behaviour == ST_BEH_PLATFORMER || o->behaviour == ST_BEH_TOPDOWN) player = true;
            if (o->script[0]) scripted = true;
            bool moves = o->behaviour == ST_BEH_PLATFORMER || o->behaviour == ST_BEH_TOPDOWN || o->behaviour == ST_BEH_PATROL || o->behaviour == ST_BEH_CHASER;
            if (moves && in_wall(p, m, o, x, y)) {
                int up = 0;
                while (up < 64 && in_wall(p, m, o, x, y - up)) up++;
                if (up < 64) WARN("map %s: %s at %d, %d starts inside a solid tile and may fall through it; y %d is clear of it", m->name, o->name, x, y, y - up);
                else WARN("map %s: %s at %d, %d starts inside solid tiles", m->name, o->name, x, y);
            }
            if (p->nts && (x < 0 || y < 0 || x > m->w * p->ts[m->tileset].size || y > m->h * p->ts[m->tileset].size)) WARN("map %s: %s at %d, %d is outside the map", m->name, o->name, x, y);
        }
        if (!player && !scripted) WARN("map %s: no player on it (an object with the behaviour platformer or topdown) and no script", m->name);
    }
    for (int i = 0; i < p->nev; i++) {
        const st_event *e = &p->ev[i];
        if (e->cond_var[0] && !has_var(p, e->cond_var)) WARN("event %d (%s): there is no variable \"%s\"", i, st_trigger_ids[e->trigger], e->cond_var);
        for (int k = 0; k < e->nact; k++) {
            const st_action *a = &e->act[k];
            const char *what = NULL;
            if ((a->kind == ST_ACT_SET_VAR || a->kind == ST_ACT_ADD_VAR) && !has_var(p, a->ref)) what = "variable";
            else if (a->kind == ST_ACT_SOUND && a->ref[0] && !has_sound(p, a->ref)) what = "sound";
            else if (a->kind == ST_ACT_MUSIC && a->ref[0] && !has_sound(p, a->ref)) what = "music";
            else if ((a->kind == ST_ACT_SPAWN || a->kind == ST_ACT_SHOOT) && !has_obj(p, a->ref)) what = "object";
            else if (a->kind == ST_ACT_GO_MAP && !has_map(p, a->ref)) what = "map";
            else if (a->kind == ST_ACT_DIALOGUE && !has_dialogue(p, a->ref)) what = "dialogue";
            else if (a->kind == ST_ACT_CUTSCENE && st_project_find_scene(p, a->ref) < 0) what = "cutscene";
            if (what && !strcmp(what, "sound"))
                for (int b = 0; b < ST_SOUND_COUNT; b++)
                    if (!strcmp(st_sound_ids[b], a->ref)) { WARN("event %d, action %d (sound): the built-in sound %s is \"a\": %d without a \"ref\"", i, k, a->ref, b); what = NULL; break; }
            if (what) WARN("event %d (%s), action %d (%s): there is no %s \"%s\"", i, st_trigger_ids[e->trigger], k, st_action_ids[a->kind], what, a->ref);
        }
    }
}

int main(int argc, char **argv) {
    kb_platform_args(&argc, &argv);
    if (argc >= 2 && (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h"))) return usage(stdout);
    const char *cmd = argc >= 3 ? argv[1] : "", *dir = argc >= 3 ? argv[2] : "", *out = argc >= 4 ? argv[3] : NULL;
    bool is_info = !strcmp(cmd, "info");
    if (!is_info && strcmp(cmd, "export") && strcmp(cmd, "tidy") && strcmp(cmd, "eject")) return usage(stderr);
    if (argc != (is_info ? 3 : 4)) return usage(stderr);
    kb_engine_init();
    char err[400] = "";
    static st_project p;
    if (!st_project_load(&p, dir, err, sizeof err)) { fprintf(stderr, "kirabako-project: %s: %s\n", dir, err); return 1; }
    int rc = 0;
    if (is_info) { rc = info(&p); lint(&p); }
    else if (!strcmp(cmd, "tidy")) {
        /* imported audio stays in the project's own folder: the Studio copies it, this only rewrites the text and pictures */
        if (!st_project_save(&p, out, err, sizeof err)) { fprintf(stderr, "kirabako-project: %s\n", err); rc = 1; }
        else {
            printf("wrote %s\n", out);
            if (p.naudio) printf("(copy %s/sounds there too: %d audio files)\n", dir, p.naudio);
        }
    } else {
        static st_publish r;
        bool ok = !strcmp(cmd, "export") ? st_publish_game(&p, dir, out, &r, err, sizeof err) : st_publish_eject(&p, dir, out, &r, err, sizeof err);
        if (!ok) { fprintf(stderr, "kirabako-project: %s\n", err); rc = 1; }
        else {
            if (r.notes[0]) printf("note: %s\n", r.notes);
            for (int i = 0; i < r.nlines; i++) printf("problem: %s\n", r.line[i]);
            if (r.problems) { printf("%d problems, no .kbx made\n", r.problems); rc = 1; }
            else { lint(&p); printf("%d files, no problems%s\n%s\n", r.files, g_warn ? " that stop it from running, but see the warnings" : "", r.kbx[0] ? r.kbx : r.folder); }
        }
    }
    st_project_free(&p);
    return rc;
}

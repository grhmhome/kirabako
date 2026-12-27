/* Kirabako Studio: project model and files (see st_project.h). */
#define _POSIX_C_SOURCE 200809L
#include "st_project.h"
#include "st_json.h"
#include "kirabako/kb_audio.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#ifndef _WIN32
#include <unistd.h>
#endif
#include "kirabako/kb_image.h"
#include "kirabako/kb_json.h"
#include "kirabako/kb_palette.h"
#include "kirabako/kb_platform.h"
#include "lauxlib.h"
#include "lua.h"

#define FILE_MAX ST_JSON_FILE_MAX

static void set_err(char *err, int len, const char *fmt, ...) {
    if (!err || len <= 0) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, (size_t)len, fmt, ap);
    va_end(ap);
}

static int find_id(const char *const *ids, int n, const char *s);
static void copy_str(char *dst, int cap, const char *src) { snprintf(dst, (size_t)cap, "%s", src ? src : ""); }

static uint32_t rgb_of(kb_rgb c) { return ((uint32_t)c.r << 16) | ((uint32_t)c.g << 8) | c.b; }

/* 16×16 sprites and tiles; a map two screens wide and one tall */
static void st_project_default_sizes(st_project *p) {
    p->def_spr_w = p->def_spr_h = 16;
    p->def_tile = 16;
    p->def_map_w = 30;
    p->def_map_h = 15;
}

int st_sheet_cols(int cell_w, int count, int pref) {
    int fit = cell_w > 0 ? KB_IMAGE_MAX_DIM / cell_w : 1, c = count < pref ? count : pref;
    if (c > fit) c = fit;
    return c < 1 ? 1 : c;
}

int st_sprite_max_frames(int w, int h) {
    if (w < 1 || h < 1 || w > ST_SPRITE_MAX || h > ST_SPRITE_MAX) return 0;
    long n = (long)(KB_IMAGE_MAX_DIM / w) * (long)(KB_IMAGE_MAX_DIM / h);
    return n < ST_MAX_FRAMES ? (int)n : ST_MAX_FRAMES;
}

int st_tileset_capacity(int size) {
    if (size < ST_TILE_MIN || size > ST_TILE_MAX) return 0;
    long n = (long)st_sheet_cols(size, 16, 16) * (long)(KB_IMAGE_MAX_DIM / size);
    return n < ST_MAX_TILES ? (int)n : ST_MAX_TILES;
}

void st_project_init(st_project *p, const char *name) {
    memset(p, 0, sizeof *p);
    copy_str(p->name, sizeof p->name, name && *name ? name : "My Game");
    char slug[40] = { 0 };
    int n = 0;
    for (const char *s = p->name; *s && n < 30; s++) {
        unsigned char ch = (unsigned char)*s;
        if (isalnum(ch)) slug[n++] = (char)tolower(ch);
        else if (n && slug[n - 1] != '-') slug[n++] = '-';
    }
    while (n && slug[n - 1] == '-') slug[--n] = 0;
    snprintf(p->id, sizeof p->id, "studio.%s", n ? slug : "game");
    copy_str(p->developer, sizeof p->developer, "Me");
    copy_str(p->version, sizeof p->version, "1.0.0");
    copy_str(p->description, sizeof p->description, "Made with Kirabako Studio.");
    memset(p->icon, ST_CLEAR, sizeof p->icon);
    st_project_default_sizes(p);
    st_card_defaults(&p->title, false, p->name);
    st_card_defaults(&p->ending, true, NULL);
    st_look_defaults(&p->look);
    st_options_defaults(&p->opt);
    copy_str(p->lang_name, sizeof p->lang_name, "English");
    p->lang_ask = true;
    st_menus_defaults(&p->menus);   /* new projects pause with START; older ones keep what they had */
    const kb_palette *t = kb_theme_get(0);
    st_palette pal;
    memset(&pal, 0, sizeof pal);
    copy_str(pal.name, sizeof pal.name, t ? t->name : "Main");
    for (int i = 0; i < 5; i++) pal.c[i] = t ? rgb_of(t->colors[i]) : (uint32_t)(0x000000 + 0x3F3F3F * i);
    p->pal[0] = pal;
    p->npal = 1;
}

void st_project_free(st_project *p) {
    for (int i = 0; i < p->nspr; i++) free(p->spr[i].px);
    for (int i = 0; i < p->nts; i++) free(p->ts[i].px);
    for (int i = 0; i < p->nmap; i++)
        for (int l = 0; l < ST_LAYERS; l++) free(p->map[i].cells[l]);
    for (int i = 0; i < p->nmap; i++) free(p->map[i].inst);
    for (int i = 0; i < p->nmap; i++) st_world_free(p->map[i].w3);
    for (int i = 0; i < p->nmodel; i++) free(p->model[i].obj);
    for (int i = 0; i < p->nscript; i++) free(p->script[i].code);
    free(p->ev);
    free(p->dlg);
    free(p->scene);
    for (int i = 0; i < p->nlang; i++) free(p->lang[i].tr);
    for (int i = 0; i < p->nsong; i++) st_song_free(&p->song[i]);
    free(p->song);
    memset(p, 0, sizeof *p);
}

static void *dup_mem(const void *src, size_t n) {
    void *d = malloc(n ? n : 1);
    if (d && n) memcpy(d, src, n);
    return d;
}

bool st_project_copy(st_project *dst, const st_project *src) {
    *dst = *src;
    for (int i = 0; i < src->nspr; i++) dst->spr[i].px = NULL;
    for (int i = 0; i < src->nts; i++) dst->ts[i].px = NULL;
    for (int i = 0; i < src->nmap; i++)
        for (int l = 0; l < ST_LAYERS; l++) dst->map[i].cells[l] = NULL;
    for (int i = 0; i < src->nmap; i++) dst->map[i].inst = NULL;
    for (int i = 0; i < src->nmap; i++) dst->map[i].w3 = NULL;
    for (int i = 0; i < src->nmodel; i++) dst->model[i].obj = NULL;
    for (int i = 0; i < src->nscript; i++) dst->script[i].code = NULL;
    dst->ev = NULL;
    dst->dlg = NULL;
    dst->scene = NULL;
    for (int i = 0; i < src->nlang; i++) dst->lang[i].tr = NULL;
    dst->song = NULL;
    dst->nsong = 0;
    bool ok = true;
    if (src->nsong) {
        ok = (dst->song = calloc((size_t)src->nsong, sizeof(st_song))) != NULL;
        for (int i = 0; i < src->nsong && ok; i++) {
            ok = st_song_copy(&dst->song[i], &src->song[i]);
            if (ok) dst->nsong = i + 1;
        }
    }
    if (src->nev) ok = (dst->ev = dup_mem(src->ev, (size_t)src->nev * sizeof(st_event))) != NULL;
    if (ok && src->ndlg) ok = (dst->dlg = dup_mem(src->dlg, (size_t)src->ndlg * sizeof(st_dialogue))) != NULL;
    if (ok && src->nscene) ok = (dst->scene = dup_mem(src->scene, (size_t)src->nscene * sizeof(st_scene))) != NULL;
    for (int i = 0; i < src->nlang && ok; i++)
        if (src->lang[i].n) ok = (dst->lang[i].tr = dup_mem(src->lang[i].tr, (size_t)src->lang[i].n * sizeof(st_tr))) != NULL;
    for (int i = 0; i < src->nscript && ok; i++)
        ok = (dst->script[i].code = dup_mem(src->script[i].code, strlen(src->script[i].code) + 1)) != NULL;
    for (int i = 0; i < src->nspr && ok; i++)
        ok = (dst->spr[i].px = dup_mem(src->spr[i].px, (size_t)src->spr[i].nframes * (size_t)src->spr[i].w * (size_t)src->spr[i].h)) != NULL;
    for (int i = 0; i < src->nts && ok; i++)
        ok = (dst->ts[i].px = dup_mem(src->ts[i].px, (size_t)src->ts[i].ntiles * (size_t)src->ts[i].size * (size_t)src->ts[i].size)) != NULL;
    for (int i = 0; i < src->nmap && ok; i++)
        for (int l = 0; l < ST_LAYERS && ok; l++)
            ok = (dst->map[i].cells[l] = dup_mem(src->map[i].cells[l], (size_t)src->map[i].w * (size_t)src->map[i].h * 2)) != NULL;
    for (int i = 0; i < src->nmap && ok; i++)
        if (src->map[i].ninst) ok = (dst->map[i].inst = dup_mem(src->map[i].inst, (size_t)src->map[i].ninst * sizeof(st_instance))) != NULL;
    for (int i = 0; i < src->nmap && ok; i++)
        if (src->map[i].w3) ok = (dst->map[i].w3 = st_world_dup(src->map[i].w3)) != NULL;
    for (int i = 0; i < src->nmodel && ok; i++)
        if (src->model[i].obj) ok = (dst->model[i].obj = dup_mem(src->model[i].obj, src->model[i].len + 1)) != NULL;
    if (!ok) st_project_free(dst);
    return ok;
}

static size_t project_bytes(const st_project *p) {
    size_t n = sizeof *p;
    for (int i = 0; i < p->nspr; i++) n += (size_t)p->spr[i].nframes * (size_t)p->spr[i].w * (size_t)p->spr[i].h;
    for (int i = 0; i < p->nts; i++) n += (size_t)p->ts[i].ntiles * (size_t)p->ts[i].size * (size_t)p->ts[i].size;
    for (int i = 0; i < p->nmap; i++) n += (size_t)p->map[i].w * (size_t)p->map[i].h * 2 * ST_LAYERS;
    for (int i = 0; i < p->nscript; i++) n += strlen(p->script[i].code) + 1;
    for (int i = 0; i < p->nmap; i++) n += (size_t)p->map[i].ninst * sizeof(st_instance);
    for (int i = 0; i < p->nmap; i++)
        if (p->map[i].w3) n += sizeof(st_world) + (p->map[i].w3->gh ? 2 * (size_t)(p->map[i].w3->w + 1) * (size_t)(p->map[i].w3->d + 1) : 0) + (size_t)p->map[i].w3->w * (size_t)p->map[i].w3->d * (size_t)p->map[i].w3->h +
                               (size_t)p->map[i].w3->nthing * sizeof(st_thing);
    for (int i = 0; i < p->nmodel; i++) n += p->model[i].len + 1;
    n += (size_t)p->nev * sizeof(st_event);
    n += (size_t)p->ndlg * sizeof(st_dialogue);
    for (int i = 0; i < p->nlang; i++) n += (size_t)p->lang[i].n * sizeof(st_tr);
    for (int i = 0; i < p->nsong; i++) {
        n += sizeof(st_song);
        for (int k = 0; k < p->song[i].ntracks; k++) n += (size_t)p->song[i].track[k].nnotes * sizeof(st_snote);
    }
    return n;
}

static bool tanims_equal(const st_tileset *x, const st_tileset *y) {
    if (x->nanims != y->nanims) return false;
    for (int i = 0; i < x->nanims; i++) {
        const st_tanim *a = &x->anim[i], *b = &y->anim[i];
        if (a->width != b->width || a->nframes != b->nframes || a->fps != b->fps || memcmp(a->frame, b->frame, sizeof a->frame[0] * (size_t)a->nframes)) return false;
    }
    return true;
}

static bool backs_equal(const st_map *x, const st_map *y) {
    if (x->nback != y->nback || x->narea != y->narea) return false;
    for (int i = 0; i < x->narea; i++) {
        const st_area *a = &x->area[i], *b = &y->area[i];
        if (strcmp(a->name, b->name) || a->x != b->x || a->y != b->y || a->w != b->w || a->h != b->h) return false;
    }
    for (int i = 0; i < x->nback; i++) {
        const st_back *a = &x->back[i], *b = &y->back[i];
        if (a->sprite != b->sprite || a->x != b->x || a->y != b->y || a->move_x != b->move_x || a->move_y != b->move_y || a->drift_x != b->drift_x ||
            a->drift_y != b->drift_y || a->rep_x != b->rep_x || a->rep_y != b->rep_y || a->front != b->front) return false;
    }
    return true;
}

static bool card_equal(const st_card *x, const st_card *y) {
    return x->on == y->on && !strcmp(x->title, y->title) && !strcmp(x->line, y->line) && !strcmp(x->prompt, y->prompt) &&
           x->sprite == y->sprite && !strcmp(x->anim, y->anim) && x->scale == y->scale && x->size == y->size && x->pal == y->pal &&
           x->bg == y->bg && x->ink == y->ink && x->score == y->score && !strcmp(x->music, y->music) &&
           x->trans == y->trans && x->trans_colour == y->trans_colour && x->trans_time == y->trans_time && x->scores == y->scores;
}

static bool sounds_equal(const st_project *a, const st_project *b) {
    if (a->nsfx != b->nsfx || a->naudio != b->naudio || a->ntune != b->ntune || a->nsong != b->nsong) return false;
    for (int i = 0; i < a->nsong; i++) if (!st_song_equal(&a->song[i], &b->song[i])) return false;
    for (int i = 0; i < a->nsfx; i++) {
        const st_sfx *x = &a->sfx[i], *y = &b->sfx[i];
        if (strcmp(x->name, y->name) || x->wave != y->wave || x->freq != y->freq || x->freq_end != y->freq_end || x->attack != y->attack ||
            x->hold != y->hold || x->decay != y->decay || x->duty != y->duty || x->vib_depth != y->vib_depth || x->vib_speed != y->vib_speed ||
            x->arp != y->arp || x->arp_time != y->arp_time || x->volume != y->volume)
            return false;
    }
    for (int i = 0; i < a->naudio; i++)
        if (strcmp(a->audio[i].name, b->audio[i].name) || strcmp(a->audio[i].file, b->audio[i].file) || a->audio[i].frames != b->audio[i].frames ||
            a->audio[i].trim_start != b->audio[i].trim_start || a->audio[i].trim_end != b->audio[i].trim_end ||
            a->audio[i].loop_start != b->audio[i].loop_start || a->audio[i].loop_end != b->audio[i].loop_end || a->audio[i].root != b->audio[i].root ||
            a->audio[i].compact != b->audio[i].compact)
            return false;
    for (int i = 0; i < a->ntune; i++) {
        const st_tune *x = &a->tune[i], *y = &b->tune[i];
        if (strcmp(x->name, y->name) || x->bpm != y->bpm || x->steps != y->steps) return false;
        for (int c = 0; c < ST_TUNE_CHANNELS; c++)
            if (x->wave[c] != y->wave[c] || x->volume[c] != y->volume[c] || x->decay[c] != y->decay[c] ||
                memcmp(x->note[c], y->note[c], (size_t)x->steps) || memcmp(x->fx[c], y->fx[c], (size_t)x->steps))
                return false;
    }
    for (int i = 0; i < a->nmap; i++)
        if (strcmp(a->map[i].music, b->map[i].music) || a->map[i].show_name != b->map[i].show_name || a->map[i].trans != b->map[i].trans ||
            a->map[i].trans_colour != b->map[i].trans_colour || a->map[i].trans_time != b->map[i].trans_time ||
            strcmp(a->map[i].weather, b->map[i].weather) || strcmp(a->map[i].script, b->map[i].script))
            return false;
    if (a->nscene != b->nscene) return false;
    for (int i = 0; i < a->nscene; i++)
        if (!st_scene_equal(&a->scene[i], &b->scene[i])) return false;
    if (a->hud.custom != b->hud.custom || a->hud.n != b->hud.n) return false;
    for (int i = 0; i < a->hud.n; i++)
        if (!st_hud_equal(&a->hud.item[i], &b->hud.item[i])) return false;
    if (a->npfx != b->npfx) return false;
    for (int i = 0; i < a->npfx; i++)
        if (!st_pfx_equal(&a->pfx[i], &b->pfx[i])) return false;
    return true;
}

static bool event_equal(const st_event *x, const st_event *y) {
    if (x->owner_kind != y->owner_kind || x->owner != y->owner || x->trigger != y->trigger || x->param != y->param ||
        strcmp(x->cond_var, y->cond_var) || x->cond_op != y->cond_op || x->cond_val != y->cond_val || x->nact != y->nact)
        return false;
    for (int i = 0; i < x->nact; i++) {
        const st_action *s = &x->act[i], *t = &y->act[i];
        if (s->kind != t->kind || s->a != t->a || s->b != t->b || s->c != t->c || strcmp(s->ref, t->ref) || strcmp(s->text, t->text))
            return false;
    }
    return true;
}

static bool dialogue_equal(const st_dialogue *x, const st_dialogue *y) {
    if (strcmp(x->name, y->name) || x->nlines != y->nlines || x->nchoices != y->nchoices) return false;
    for (int i = 0; i < x->nlines; i++)
        if (strcmp(x->line[i].who, y->line[i].who) || x->line[i].portrait != y->line[i].portrait || strcmp(x->line[i].text, y->line[i].text))
            return false;
    for (int i = 0; i < x->nchoices; i++) {
        const st_dlg_choice *s = &x->choice[i], *t = &y->choice[i];
        if (strcmp(s->text, t->text) || strcmp(s->next, t->next) || strcmp(s->var, t->var) || s->value != t->value) return false;
    }
    return true;
}

static bool options_equal(const st_project *a, const st_project *b) {
    const st_options *x = &a->opt, *y = &b->opt;
    if (x->on != y->on || x->controls != y->controls || x->contrast != y->contrast || x->speed != y->speed || x->calm != y->calm ||
        x->text != y->text || x->contrast_pal != y->contrast_pal || strcmp(a->lang_name, b->lang_name) || a->lang_ask != b->lang_ask ||
        a->nlang != b->nlang)
        return false;
    for (int i = 0; i < ST_PAD_COUNT; i++) if (strcmp(x->does[i], y->does[i])) return false;
    for (int i = 0; i < a->nlang; i++) {
        const st_lang *l = &a->lang[i], *m = &b->lang[i];
        if (strcmp(l->name, m->name) || l->n != m->n) return false;
        for (int k = 0; k < l->n; k++) if (strcmp(l->tr[k].src, m->tr[k].src) || strcmp(l->tr[k].text, m->tr[k].text)) return false;
    }
    return true;
}

/* dialogue, its look and the menus */
static bool talk_equal(const st_project *a, const st_project *b) {
    const st_look *x = &a->look, *y = &b->look;
    if (x->font != y->font || x->box != y->box || x->box_sprite != y->box_sprite || x->bg != y->bg || x->border != y->border || x->ink != y->ink ||
        x->accent != y->accent || x->speed != y->speed || x->top != y->top || strcmp(x->blip, y->blip))
        return false;
    const st_menus *m = &a->menus, *n = &b->menus;
    if (m->pause != n->pause || m->lives != n->lives || m->title_menu != n->title_menu || m->nitems != n->nitems ||
        m->saves != n->saves || m->autosave != n->autosave || a->ndlg != b->ndlg)
        return false;
    for (int i = 0; i < m->nitems; i++)
        if (strcmp(m->item[i].text, n->item[i].text) || m->item[i].kind != n->item[i].kind || strcmp(m->item[i].ref, n->item[i].ref) ||
            strcmp(m->item[i].lua, n->item[i].lua))
            return false;
    for (int i = 0; i < a->ndlg; i++)
        if (!dialogue_equal(&a->dlg[i], &b->dlg[i])) return false;
    return true;
}

/* the title, end screen, variables and events */
static bool extras_equal(const st_project *a, const st_project *b) {
    if (!talk_equal(a, b) || !options_equal(a, b)) return false;
    if (a->nmap == b->nmap && !sounds_equal(a, b)) return false;
    if (!card_equal(&a->title, &b->title) || !card_equal(&a->ending, &b->ending) || a->nvar != b->nvar || a->nev != b->nev) return false;
    for (int i = 0; i < a->nvar; i++)
        if (strcmp(a->var[i].name, b->var[i].name) || a->var[i].value != b->var[i].value || a->var[i].show != b->var[i].show) return false;
    for (int i = 0; i < a->nev; i++)
        if (!event_equal(&a->ev[i], &b->ev[i])) return false;
    return true;
}

static bool three_d_equal(const st_project *a, const st_project *b) {
    if (a->nmat3 != b->nmat3 || a->nmodel != b->nmodel) return false;
    for (int i = 0; i < a->nmat3; i++) {
        const st_mat3 *x = &a->mat3[i], *y = &b->mat3[i];
        if (strcmp(x->name, y->name) || x->kind != y->kind || x->lo != y->lo || x->hi != y->hi || x->sprite != y->sprite || x->steps != y->steps ||
            x->floor != y->floor || x->flat != y->flat || x->dither != y->dither || x->unlit != y->unlit || x->two_sided != y->two_sided)
            return false;
    }
    for (int i = 0; i < a->nmodel; i++) {
        const st_model *x = &a->model[i], *y = &b->model[i];
        if (strcmp(x->name, y->name) || x->len != y->len || x->z_up != y->z_up || x->as_made != y->as_made || x->size != y->size ||
            (x->len && memcmp(x->obj, y->obj, x->len)))
            return false;
    }
    return true;
}

bool st_project_equal(const st_project *a, const st_project *b) {
    if (!extras_equal(a, b)) return false;
    if (strcmp(a->description, b->description) || a->kind != b->kind || a->has_icon != b->has_icon || a->icon_pal != b->icon_pal ||
        memcmp(a->icon, b->icon, sizeof a->icon))
        return false;
    if (strcmp(a->name, b->name) || strcmp(a->id, b->id) || strcmp(a->developer, b->developer) ||
        strcmp(a->version, b->version) || a->npal != b->npal || a->nspr != b->nspr || a->def_spr_w != b->def_spr_w ||
        a->def_spr_h != b->def_spr_h || a->def_tile != b->def_tile || a->def_map_w != b->def_map_w || a->def_map_h != b->def_map_h)
        return false;
    for (int i = 0; i < a->npal; i++)
        if (strcmp(a->pal[i].name, b->pal[i].name) || memcmp(a->pal[i].c, b->pal[i].c, sizeof a->pal[i].c)) return false;
    for (int i = 0; i < a->nspr; i++) {
        const st_sprite *x = &a->spr[i], *y = &b->spr[i];
        if (strcmp(x->name, y->name) || x->w != y->w || x->h != y->h || x->nframes != y->nframes || x->ox != y->ox ||
            x->oy != y->oy || x->hx != y->hx || x->hy != y->hy || x->hw != y->hw || x->hh != y->hh || x->nanims != y->nanims ||
            x->pal != y->pal)
            return false;
        if (memcmp(x->px, y->px, (size_t)x->nframes * (size_t)x->w * (size_t)x->h)) return false;
        for (int k = 0; k < x->nanims; k++) {
            const st_anim *m = &x->anims[k], *n = &y->anims[k];
            if (strcmp(m->name, n->name) || m->first != n->first || m->count != n->count || m->fps != n->fps || m->loop != n->loop)
                return false;
        }
    }
    if (a->nts != b->nts || a->nmap != b->nmap) return false;
    for (int i = 0; i < a->nts; i++) {
        const st_tileset *x = &a->ts[i], *y = &b->ts[i];
        if (strcmp(x->name, y->name) || x->size != y->size || x->ntiles != y->ntiles || x->pal != y->pal || x->nautos != y->nautos ||
            memcmp(x->solid, y->solid, (size_t)x->ntiles) || memcmp(x->flags, y->flags, sizeof x->flags[0] * (size_t)x->ntiles) ||
            memcmp(x->autos, y->autos, sizeof x->autos[0] * (size_t)x->nautos) || memcmp(x->auto_n, y->auto_n, sizeof x->auto_n[0] * (size_t)x->nautos) ||
            !tanims_equal(x, y) ||
            memcmp(x->px, y->px, (size_t)x->ntiles * (size_t)x->size * (size_t)x->size))
            return false;
    }
    for (int i = 0; i < a->nmap; i++) {
        const st_map *x = &a->map[i], *y = &b->map[i];
        if (strcmp(x->name, y->name) || x->w != y->w || x->h != y->h || x->tileset != y->tileset || x->pal != y->pal || x->bg != y->bg)
            return false;
        for (int l = 0; l < ST_LAYERS; l++)
            if (memcmp(x->cells[l], y->cells[l], (size_t)x->w * (size_t)x->h * 2)) return false;
        if (x->ninst != y->ninst || (x->ninst && memcmp(x->inst, y->inst, (size_t)x->ninst * sizeof(st_instance)))) return false;
        if (!backs_equal(x, y)) return false;
        if (!st_world_equal(x->w3, y->w3)) return false;
    }
    if (!three_d_equal(a, b)) return false;
    if (a->nobj != b->nobj) return false;
    for (int i = 0; i < a->nobj; i++) {
        const st_objtype *x = &a->obj[i], *y = &b->obj[i];
        if (strcmp(x->name, y->name) || x->sprite != y->sprite || x->behaviour != y->behaviour || x->speed != y->speed ||
            x->jump != y->jump || x->gravity != y->gravity || x->value != y->value || x->range != y->range || x->way != y->way || x->health != y->health ||
            strcmp(x->anim_idle, y->anim_idle) || strcmp(x->anim_move, y->anim_move) || strcmp(x->script, y->script))
            return false;
    }
    if (a->nflag != b->nflag || a->nscript != b->nscript) return false;
    for (int i = 0; i < a->nflag; i++)
        if (strcmp(a->flag[i].name, b->flag[i].name) || strcmp(a->flag[i].script, b->flag[i].script)) return false;
    for (int i = 0; i < a->nscript; i++)
        if (strcmp(a->script[i].name, b->script[i].name) || strcmp(a->script[i].code, b->script[i].code)) return false;
    return true;
}

static bool name_taken(const st_project *p, const char *name, int except) {
    for (int i = 0; i < p->nspr; i++)
        if (i != except && !strcasecmp(p->spr[i].name, name)) return true;
    return false;
}

void st_project_unique_sprite_name(const st_project *p, const char *base, char *out, int cap) {
    copy_str(out, cap, base && *base ? base : "sprite");
    for (int n = 2; name_taken(p, out, -1) && n < 10000; n++) snprintf(out, (size_t)cap, "%s %d", base && *base ? base : "sprite", n);
}

int st_project_add_sprite(st_project *p, const char *name, int w, int h) {
    if (p->nspr >= ST_MAX_SPRITES || w < 1 || h < 1 || w > ST_SPRITE_MAX || h > ST_SPRITE_MAX) return -1;
    st_sprite *s = &p->spr[p->nspr];
    memset(s, 0, sizeof *s);
    s->px = malloc((size_t)w * (size_t)h);
    if (!s->px) return -1;
    memset(s->px, ST_CLEAR, (size_t)w * (size_t)h);
    st_project_unique_sprite_name(p, name, s->name, sizeof s->name);
    s->w = w;
    s->h = h;
    s->nframes = 1;
    s->ox = w / 2;
    s->oy = h - 1;
    s->hw = w;
    s->hh = h;
    s->anims[0] = (st_anim){ "idle", 0, 1, 8, true };
    s->nanims = 1;
    return p->nspr++;
}

void st_project_delete_sprite(st_project *p, int i) {
    if (i < 0 || i >= p->nspr) return;
    for (int k = 0; k < p->nobj; k++) {
        if (p->obj[k].sprite == i) p->obj[k].sprite = -1;
        else if (p->obj[k].sprite > i) p->obj[k].sprite--;
    }
    st_card *cards[2] = { &p->title, &p->ending };
    for (int k = 0; k < 2; k++) {
        if (cards[k]->sprite == i) cards[k]->sprite = -1;
        else if (cards[k]->sprite > i) cards[k]->sprite--;
    }
    if (p->look.box_sprite == i) p->look.box_sprite = -1;   /* the box's picture */
    else if (p->look.box_sprite > i) p->look.box_sprite--;
    for (int d = 0; d < p->ndlg; d++)   /* portraits */
        for (int k = 0; k < p->dlg[d].nlines; k++) {
            int *pt = &p->dlg[d].line[k].portrait;
            if (*pt == i) *pt = -1;
            else if (*pt > i) (*pt)--;
        }
    for (int h = 0; h < p->hud.n; h++) {   /* the HUD's icons and pictures */
        int *ss[2] = { &p->hud.item[h].sprite, &p->hud.item[h].sprite2 };
        for (int k = 0; k < 2; k++) {
            if (*ss[k] == i) *ss[k] = -1;
            else if (*ss[k] > i) (*ss[k])--;
        }
    }
    for (int k = 0; k < p->npfx; k++) {   /* particles drawn as it */
        if (p->pfx[k].sprite == i) p->pfx[k].sprite = -1;
        else if (p->pfx[k].sprite > i) p->pfx[k].sprite--;
    }
    for (int k = 0; k < p->nmap; k++)   /* moving backgrounds made of it go */
        for (int b = p->map[k].nback - 1; b >= 0; b--) {
            if (p->map[k].back[b].sprite == i) st_map_delete_back(&p->map[k], b);
            else if (p->map[k].back[b].sprite > i) p->map[k].back[b].sprite--;
        }
    for (int k = 0; k < p->nmat3; k++) {   /* 3D materials' textures */
        if (p->mat3[k].sprite == i) p->mat3[k].sprite = -1;
        else if (p->mat3[k].sprite > i) p->mat3[k].sprite--;
    }
    free(p->spr[i].px);
    memmove(&p->spr[i], &p->spr[i + 1], (size_t)(p->nspr - i - 1) * sizeof p->spr[0]);
    p->nspr--;
}

int st_project_add_palette(st_project *p, const st_palette *src) {
    if (p->npal >= ST_MAX_PALETTES) return -1;
    p->pal[p->npal] = *src;
    return p->npal++;
}

const char *const st_builtin_flags[ST_BUILTIN_FLAGS] = { "one-way", "ladder", "water", "hazard", "slippery", "bouncy", "breakable", "goal" };
const char *const st_layer_names[ST_LAYERS] = { "back", "main", "front" };

/* ------------------------------------------------------------------ tile sets */
int st_project_add_tileset(st_project *p, const char *name, int size) {
    if (p->nts >= ST_MAX_TILESETS || size < ST_TILE_MIN || size > ST_TILE_MAX) return -1;
    st_tileset *t = &p->ts[p->nts];
    memset(t, 0, sizeof *t);
    t->px = malloc((size_t)size * (size_t)size);
    if (!t->px) return -1;
    memset(t->px, ST_CLEAR, (size_t)size * (size_t)size);
    copy_str(t->name, sizeof t->name, name && *name ? name : "tiles");
    t->size = size;
    t->ntiles = 1;   /* tile 0 starts empty, ready to draw */
    return p->nts++;
}

void st_project_delete_tileset(st_project *p, int i) {
    if (i < 0 || i >= p->nts) return;
    free(p->ts[i].px);
    memmove(&p->ts[i], &p->ts[i + 1], (size_t)(p->nts - i - 1) * sizeof p->ts[0]);
    p->nts--;
    for (int k = 0; k < p->nmap; k++) {
        st_map *m = &p->map[k];
        if (m->tileset > i) m->tileset--;
        else if (m->tileset == i) {   /* its tiles are gone: an empty map on the first tile set */
            m->tileset = 0;
            for (int l = 0; l < ST_LAYERS; l++) memset(m->cells[l], 0, (size_t)m->w * (size_t)m->h * 2);
        }
    }
}

uint8_t *st_tile(st_tileset *t, int tile) {
    if (tile < 0) tile = 0;
    if (tile >= t->ntiles) tile = t->ntiles - 1;
    return t->px + (size_t)tile * (size_t)t->size * (size_t)t->size;
}

int st_tileset_add_tile(st_tileset *t, int copy_of) {
    if (t->ntiles >= st_tileset_capacity(t->size)) return -1;
    size_t ts = (size_t)t->size * (size_t)t->size;
    uint8_t *px = realloc(t->px, ts * (size_t)(t->ntiles + 1));
    if (!px) return -1;
    t->px = px;
    if (copy_of >= 0 && copy_of < t->ntiles) {
        memcpy(px + ts * (size_t)t->ntiles, px + ts * (size_t)copy_of, ts);
        t->solid[t->ntiles] = t->solid[copy_of];
        t->flags[t->ntiles] = t->flags[copy_of];
    } else {
        memset(px + ts * (size_t)t->ntiles, ST_CLEAR, ts);
        t->solid[t->ntiles] = 0;
        t->flags[t->ntiles] = 0;
    }
    return t->ntiles++;
}

int st_tileset_auto_of(const st_tileset *t, int tile) {
    for (int i = 0; i < t->nautos; i++)
        if (tile >= t->autos[i] && tile < t->autos[i] + t->auto_n[i]) return i;
    return -1;
}

/* the 47 different neighbourhoods: a corner only matters when both sides next to it have a neighbour */
static int mask47(int m) {
    if ((m & 3) != 3) m &= ~16;    /* up and right -> up-right */
    if ((m & 6) != 6) m &= ~32;    /* right and down */
    if ((m & 12) != 12) m &= ~64;  /* down and left */
    if ((m & 9) != 9) m &= ~128;   /* left and up */
    return m & 255;
}
int st_auto47_index(int mask) {
    int want = mask47(mask), n = 0;
    for (int m = 0; m < want; m++)
        if (mask47(m) == m) n++;
    return n;
}
int st_auto47_mask(int index) {
    for (int m = 0, n = 0; m < 256; m++)
        if (mask47(m) == m && n++ == index) return m;
    return 255;
}
int st_tileset_auto_middle(const st_tileset *t, int a) { return a >= 0 && a < t->nautos ? t->autos[a] + t->auto_n[a] - 1 : 0; }

/* ---- animated tiles */
int st_tileset_anim_of(const st_tileset *t, int tile) {
    for (int i = 0; i < t->nanims; i++)
        if (tile >= t->anim[i].frame[0] && tile < t->anim[i].frame[0] + t->anim[i].width) return i;
    return -1;
}

int st_tileset_anim_with(const st_tileset *t, int tile, int *frame) {
    *frame = 0;
    for (int i = 0; i < t->nanims; i++)
        for (int f = 0; f < t->anim[i].nframes; f++)
            if (tile >= t->anim[i].frame[f] && tile < t->anim[i].frame[f] + t->anim[i].width) { *frame = f; return i; }
    return -1;
}

int st_tileset_shown(const st_tileset *t, int tile, double seconds) {
    int i = st_tileset_anim_of(t, tile);
    if (i < 0) return tile;
    const st_tanim *a = &t->anim[i];
    int f = (int)fmod(floor((seconds < 0 ? 0 : seconds) * a->fps + 1e-9), a->nframes);
    return a->frame[f] + tile - a->frame[0];
}

int st_tileset_add_frame(st_tileset *t, int tile) {
    int i = st_tileset_anim_of(t, tile), as = st_tileset_auto_of(t, tile);
    int from = as >= 0 ? t->autos[as] : tile, width = as >= 0 ? t->auto_n[as] : 1;
    if (tile < 0 || tile >= t->ntiles || t->ntiles + width > st_tileset_capacity(t->size)) return -1;
    if (i < 0 ? t->nanims >= ST_MAX_TANIMS : t->anim[i].nframes >= ST_TANIM_FRAMES) return -1;
    if (i < 0) {
        t->anim[t->nanims] = (st_tanim){ .width = width, .nframes = 1, .fps = 6, .frame = { from } };
        i = t->nanims++;
    }
    st_tanim *a = &t->anim[i];
    int last = a->frame[a->nframes - 1], first = t->ntiles;
    for (int k = 0; k < a->width; k++)
        if (st_tileset_add_tile(t, last + k) < 0) return -1;
    a->frame[a->nframes++] = first;
    return first;
}

void st_tileset_delete_frame(st_project *p, int ts, int anim, int frame) {
    if (ts < 0 || ts >= p->nts || anim < 0 || anim >= p->ts[ts].nanims) return;
    st_tanim *a = &p->ts[ts].anim[anim];
    if (frame < 1 || frame >= a->nframes) return;
    int first = a->frame[frame], width = a->width;
    for (int k = width - 1; k >= 0; k--) st_project_delete_tile(p, ts, first + k);   /* (the frame goes with its last tile) */
}

/* a tile is gone: later ones move down; a frame that lost one is no longer one, an animation without its first frame
 * (or with only that) goes */
static void anims_lose_tile(st_tileset *t, int tile) {
    for (int i = 0; i < t->nanims; i++) {
        st_tanim *a = &t->anim[i];
        bool drop = false;
        for (int f = 0; f < a->nframes; f++) {
            if (tile >= a->frame[f] && tile < a->frame[f] + a->width) {
                if (f == 0) drop = true;
                memmove(&a->frame[f], &a->frame[f + 1], (size_t)(a->nframes - f - 1) * sizeof a->frame[0]);
                a->nframes--;
                f--;
            } else if (a->frame[f] > tile) {
                a->frame[f]--;
            }
        }
        if (drop || a->nframes < 2) {
            memmove(&t->anim[i], &t->anim[i + 1], (size_t)(t->nanims - i - 1) * sizeof t->anim[0]);
            t->nanims--;
            i--;
        }
    }
}

void st_project_delete_tile(st_project *p, int tsi, int tile) {
    if (tsi < 0 || tsi >= p->nts) return;
    st_tileset *t = &p->ts[tsi];
    if (tile < 0 || tile >= t->ntiles || t->ntiles <= 1) return;
    size_t ts = (size_t)t->size * (size_t)t->size;
    memmove(t->px + ts * (size_t)tile, t->px + ts * (size_t)(tile + 1), ts * (size_t)(t->ntiles - tile - 1));
    memmove(&t->solid[tile], &t->solid[tile + 1], (size_t)(t->ntiles - tile - 1));
    memmove(&t->flags[tile], &t->flags[tile + 1], (size_t)(t->ntiles - tile - 1) * sizeof t->flags[0]);
    t->ntiles--;
    /* an auto-tile set that loses a tile is no longer one; later sets move down */
    for (int i = 0; i < t->nautos; i++) {
        if (tile >= t->autos[i] && tile < t->autos[i] + t->auto_n[i]) {
            memmove(&t->autos[i], &t->autos[i + 1], (size_t)(t->nautos - i - 1) * sizeof t->autos[0]);
            memmove(&t->auto_n[i], &t->auto_n[i + 1], (size_t)(t->nautos - i - 1) * sizeof t->auto_n[0]);
            t->nautos--;
            i--;
        } else if (t->autos[i] > tile) {
            t->autos[i]--;
        }
    }
    anims_lose_tile(t, tile);
    for (int k = 0; k < p->nmap; k++) {
        st_map *m = &p->map[k];
        if (m->tileset != tsi) continue;
        for (int l = 0; l < ST_LAYERS; l++)
            for (int c = 0; c < m->w * m->h; c++) {
                uint16_t v = m->cells[l][c];
                if (v == (uint16_t)(tile + 1)) m->cells[l][c] = 0;
                else if (v > tile + 1) m->cells[l][c] = (uint16_t)(v - 1);
            }
    }
}

int st_tileset_make_auto(st_tileset *t, int base) {
    if (base < 0 || base >= t->ntiles || t->ntiles + 16 > st_tileset_capacity(t->size) || t->nautos >= ST_MAX_AUTOS) return -1;
    int first = t->ntiles;
    int n = t->size;
    for (int m = 0; m < 16; m++) {
        int k = st_tileset_add_tile(t, base);
        if (k < 0) return -1;
        uint8_t *f = st_tile(t, k);
        /* an edge on each side that has no neighbour: up 1, right 2, down 4, left 8 */
        for (int i = 0; i < n; i++) {
            if (!(m & 1)) f[i] = 0;
            if (!(m & 4)) f[(n - 1) * n + i] = 0;
            if (!(m & 8)) f[i * n] = 0;
            if (!(m & 2)) f[i * n + n - 1] = 0;
        }
    }
    t->auto_n[t->nautos] = 16;
    t->autos[t->nautos++] = first;
    return first;
}

int st_tileset_make_auto47(st_tileset *t, int base) {
    if (base < 0 || base >= t->ntiles || t->ntiles + 47 > st_tileset_capacity(t->size) || t->nautos >= ST_MAX_AUTOS) return -1;
    int first = t->ntiles, n = t->size, c = n >= 12 ? 2 : 1;   /* an inner corner's square: as wide as the eye needs */
    for (int i = 0; i < 47; i++) {
        int k = st_tileset_add_tile(t, base), m = st_auto47_mask(i);
        if (k < 0) return -1;
        uint8_t *f = st_tile(t, k);
        for (int q = 0; q < n; q++) {   /* an edge on each side without a neighbour, as on the 16 */
            if (!(m & 1)) f[q] = 0;
            if (!(m & 4)) f[(n - 1) * n + q] = 0;
            if (!(m & 8)) f[q * n] = 0;
            if (!(m & 2)) f[q * n + n - 1] = 0;
        }
        /* the inside of a bend: two neighbours, but not the one between them */
        for (int y = 0; y < c; y++)
            for (int x = 0; x < c; x++) {
                if (x + y >= c) continue;
                if ((m & 3) == 3 && !(m & 16)) f[y * n + n - 1 - x] = 0;
                if ((m & 6) == 6 && !(m & 32)) f[(n - 1 - y) * n + n - 1 - x] = 0;
                if ((m & 12) == 12 && !(m & 64)) f[(n - 1 - y) * n + x] = 0;
                if ((m & 9) == 9 && !(m & 128)) f[y * n + x] = 0;
            }
        /* rounded outer corners: the square's very corner is see-through where two sides are open */
        if (n >= 6) {
            if (!(m & 3)) f[n - 1] = ST_CLEAR;
            if (!(m & 6)) f[n * n - 1] = ST_CLEAR;
            if (!(m & 12)) f[(n - 1) * n] = ST_CLEAR;
            if (!(m & 9)) f[0] = ST_CLEAR;
        }
    }
    t->auto_n[t->nautos] = 47;
    t->autos[t->nautos++] = first;
    return first;
}

int st_tileset_import(st_tileset *t, const uint32_t *argb, int w, int h, const uint32_t pal[5]) {
    int n = t->size, added = 0;
    for (int ty = 0; ty + n <= h; ty += n)
        for (int tx = 0; tx + n <= w; tx += n) {
            bool empty = true;
            for (int y = 0; y < n && empty; y++)
                for (int x = 0; x < n && empty; x++) empty = (argb[(size_t)(ty + y) * (size_t)w + (size_t)(tx + x)] >> 24) < 128;
            if (empty) continue;   /* see-through squares of a sheet are skipped */
            int k = st_tileset_add_tile(t, -1);
            if (k < 0) return added;
            uint8_t *f = st_tile(t, k);
            for (int y = 0; y < n; y++)
                for (int x = 0; x < n; x++) {
                    uint32_t c = argb[(size_t)(ty + y) * (size_t)w + (size_t)(tx + x)];
                    if ((c >> 24) < 128) { f[y * n + x] = ST_CLEAR; continue; }
                    int best = 0;
                    long bd = -1;
                    for (int s = 0; s < 5; s++) {
                        long dr = (long)((c >> 16) & 255) - (long)((pal[s] >> 16) & 255);
                        long dg = (long)((c >> 8) & 255) - (long)((pal[s] >> 8) & 255);
                        long db = (long)(c & 255) - (long)(pal[s] & 255);
                        long d = 3 * dr * dr + 4 * dg * dg + 2 * db * db;
                        if (bd < 0 || d < bd) { bd = d; best = s; }
                    }
                    f[y * n + x] = (uint8_t)best;
                }
            added++;
        }
    return added;
}

int st_tileset_add_sprite(st_tileset *t, const st_sprite *s, int frame) {
    int n = t->size, cols = (s->w + n - 1) / n, rows = (s->h + n - 1) / n;
    if (t->ntiles + cols * rows > st_tileset_capacity(t->size)) return -1;
    if (frame < 0 || frame >= s->nframes) frame = 0;
    const uint8_t *src = s->px + (size_t)frame * (size_t)s->w * (size_t)s->h;
    int first = t->ntiles;
    for (int ty = 0; ty < rows; ty++)
        for (int tx = 0; tx < cols; tx++) {
            int k = st_tileset_add_tile(t, -1);
            if (k < 0) return -1;
            uint8_t *f = st_tile(t, k);
            for (int y = 0; y < n; y++)
                for (int x = 0; x < n; x++) {
                    int sx = tx * n + x, sy = ty * n + y;
                    f[y * n + x] = sx < s->w && sy < s->h ? src[(size_t)sy * (size_t)s->w + (size_t)sx] : ST_CLEAR;
                }
        }
    return first;
}

/* ------------------------------------------------------------------ flags and scripts */
const char *st_flag_name(const st_project *p, int bit) {
    if (bit >= 0 && bit < ST_BUILTIN_FLAGS) return st_builtin_flags[bit];
    if (bit >= ST_BUILTIN_FLAGS && bit - ST_BUILTIN_FLAGS < p->nflag) return p->flag[bit - ST_BUILTIN_FLAGS].name;
    return NULL;
}

int st_flag_bit(const st_project *p, const char *name) {
    for (int b = 0; b < ST_BUILTIN_FLAGS + p->nflag; b++)
        if (!strcmp(st_flag_name(p, b), name)) return b;
    return -1;
}

int st_project_add_flag(st_project *p, const char *name, const char *script) {
    if (p->nflag >= ST_MAX_CUSTOM_FLAGS || !name || !*name || st_flag_bit(p, name) >= 0) return -1;
    copy_str(p->flag[p->nflag].name, sizeof p->flag[0].name, name);
    copy_str(p->flag[p->nflag].script, sizeof p->flag[0].script, script);
    return ST_BUILTIN_FLAGS + p->nflag++;
}

void st_project_delete_flag(st_project *p, int c) {
    if (c < 0 || c >= p->nflag) return;
    int bit = ST_BUILTIN_FLAGS + c;
    uint32_t low = (1u << bit) - 1u;
    for (int i = 0; i < p->nts; i++)
        for (int k = 0; k < p->ts[i].ntiles; k++) {
            uint32_t m = p->ts[i].flags[k];
            p->ts[i].flags[k] = (m & low) | ((bit < 31 ? m >> (bit + 1) : 0) << bit);
        }
    memmove(&p->flag[c], &p->flag[c + 1], (size_t)(p->nflag - c - 1) * sizeof p->flag[0]);
    p->nflag--;
}

int st_project_find_script(const st_project *p, const char *name) {
    for (int i = 0; i < p->nscript; i++)
        if (!strcmp(p->script[i].name, name)) return i;
    return -1;
}

void st_project_rename_script(st_project *p, int i, const char *name) {
    if (i < 0 || i >= p->nscript) return;
    char old[ST_NAME_MAX];
    copy_str(old, sizeof old, p->script[i].name);
    copy_str(p->script[i].name, sizeof p->script[i].name, name);
    for (int k = 0; k < p->nmap; k++) if (!strcmp(p->map[k].script, old)) copy_str(p->map[k].script, sizeof p->map[k].script, p->script[i].name);
    for (int k = 0; k < p->nobj; k++) if (!strcmp(p->obj[k].script, old)) copy_str(p->obj[k].script, sizeof p->obj[k].script, p->script[i].name);
    for (int k = 0; k < p->nflag; k++) if (!strcmp(p->flag[k].script, old)) copy_str(p->flag[k].script, sizeof p->flag[k].script, p->script[i].name);
}

int st_project_add_script(st_project *p, const char *name, const char *code) {
    if (p->nscript >= ST_MAX_SCRIPTS) return -1;
    size_t len = code ? strlen(code) : 0;
    if (len > ST_SCRIPT_MAX) return -1;
    st_script *sc = &p->script[p->nscript];
    sc->code = malloc(len + 1);
    if (!sc->code) return -1;
    memcpy(sc->code, code ? code : "", len + 1);
    /* a unique name */
    char base[ST_NAME_MAX];
    copy_str(base, sizeof base, name && *name ? name : "script");
    copy_str(sc->name, sizeof sc->name, base);
    for (int n = 2; st_project_find_script(p, sc->name) >= 0 && n < 1000; n++) {
        char num[16];
        snprintf(num, sizeof num, " %d", n);
        copy_str(sc->name, sizeof sc->name, base);
        if (strlen(sc->name) + strlen(num) < sizeof sc->name) memcpy(sc->name + strlen(sc->name), num, strlen(num) + 1);
    }
    return p->nscript++;
}

void st_project_delete_script(st_project *p, int i) {
    if (i < 0 || i >= p->nscript) return;
    for (int k = 0; k < p->nflag; k++)
        if (!strcmp(p->flag[k].script, p->script[i].name)) p->flag[k].script[0] = 0;
    for (int k = 0; k < p->nobj; k++)
        if (!strcmp(p->obj[k].script, p->script[i].name)) p->obj[k].script[0] = 0;
    for (int k = 0; k < p->nmap; k++)
        if (!strcmp(p->map[k].script, p->script[i].name)) p->map[k].script[0] = 0;
    free(p->script[i].code);
    memmove(&p->script[i], &p->script[i + 1], (size_t)(p->nscript - i - 1) * sizeof p->script[0]);
    p->nscript--;
}

bool st_script_set_code(st_script *sc, const char *code, size_t len) {
    if (len > ST_SCRIPT_MAX) return false;
    char *c = malloc(len + 1);
    if (!c) return false;
    memcpy(c, code, len);
    c[len] = 0;
    free(sc->code);
    sc->code = c;
    return true;
}

bool st_lua_check(const char *code, size_t len, const char *name, char *err, int errlen, int *line) {
    if (line) *line = 0;
    lua_State *L = luaL_newstate();
    if (!L) { set_err(err, errlen, "out of memory"); return false; }
    char chunk[ST_NAME_MAX + 2];
    snprintf(chunk, sizeof chunk, "=%s", name ? name : "script");
    int rc = luaL_loadbuffer(L, code, len, chunk);
    if (rc != LUA_OK) {
        const char *msg = lua_tostring(L, -1);
        msg = msg ? msg : "error";
        /* "name:12: message" → line 12, "message" */
        const char *c = strstr(msg, ":");
        int ln = 0;
        if (c && c[1] >= '0' && c[1] <= '9') {
            ln = atoi(c + 1);
            const char *after = strchr(c + 1, ':');
            if (after) msg = after + 1;
            while (*msg == ' ') msg++;
        }
        if (line) *line = ln;
        if (ln > 0) set_err(err, errlen, "line %d: %s", ln, msg);
        else set_err(err, errlen, "%s", msg);
    }
    lua_close(L);
    return rc == LUA_OK;
}

/* ------------------------------------------------------------------ objects */
const char *const st_behaviour_ids[ST_BEH_COUNT] = { "none", "platformer", "topdown", "patrol", "chaser", "collectible", "hazard", "lift", "shot", "checkpoint" };
const char *const st_behaviour_names[ST_BEH_COUNT] = { "Scenery", "Player: platformer", "Player: top-down", "Enemy: patrol",
                                                       "Enemy: chaser", "Collectible", "Hazard", "Moving platform", "Shot",
                                                       "Checkpoint" };
const char *const st_way_names[ST_WAY_COUNT] = { "across", "up and down", "round in a circle" };
const char *const st_hits_names[ST_HITS_COUNT] = { "enemies", "the player", "both" };

void st_objtype_defaults(st_objtype *o, int b) {
    o->behaviour = b >= 0 && b < ST_BEH_COUNT ? b : ST_BEH_NONE;
    o->speed = b == ST_BEH_PLATFORMER ? 90 : b == ST_BEH_TOPDOWN ? 80 : b == ST_BEH_PATROL ? 30 : b == ST_BEH_CHASER ? 40 : b == ST_BEH_LIFT ? 30 : b == ST_BEH_SHOT ? 160 : 0;
    o->jump = b == ST_BEH_PLATFORMER ? 40 : 0;
    o->gravity = b == ST_BEH_PLATFORMER || b == ST_BEH_PATROL ? 60 : 0;
    o->value = b == ST_BEH_COLLECTIBLE ? 1 : 0;
    o->range = b == ST_BEH_CHASER ? 100 : b == ST_BEH_LIFT ? 64 : 0;
    o->way = 0;
    o->health = 1;
}

int st_project_add_objtype(st_project *p, const char *name, int behaviour) {
    if (p->nobj >= ST_MAX_OBJTYPES) return -1;
    st_objtype *o = &p->obj[p->nobj];
    memset(o, 0, sizeof *o);
    copy_str(o->name, sizeof o->name, name && *name ? name : "object");
    o->sprite = p->nspr ? 0 : -1;
    st_objtype_defaults(o, behaviour);
    return p->nobj++;
}

void st_project_delete_objtype(st_project *p, int i) {
    if (i < 0 || i >= p->nobj) return;
    for (int k = 0; k < p->nmap; k++) {
        st_map *m = &p->map[k];
        for (int j = m->ninst - 1; j >= 0; j--) {
            if (m->inst[j].type == i) st_map_delete_instance(m, j);
            else if (m->inst[j].type > i) m->inst[j].type--;
        }
    }
    memmove(&p->obj[i], &p->obj[i + 1], (size_t)(p->nobj - i - 1) * sizeof p->obj[0]);
    p->nobj--;
    st_scenes_object_deleted(p, i);
    for (int k = p->nev - 1; k >= 0; k--) {   /* its events go too */
        if (p->ev[k].trigger == ST_TRIG_NONE_LEFT) {   /* (a map's or the game's, waiting for these) */
            if (p->ev[k].param == i) p->ev[k].param = -1;
            else if (p->ev[k].param > i) p->ev[k].param--;
        }
        if (p->ev[k].owner_kind != ST_OWN_OBJECT) continue;
        if (p->ev[k].owner == i) st_project_delete_event(p, k);
        else if (p->ev[k].owner > i) p->ev[k].owner--;
    }
}

int st_map_add_instance(st_map *m, int type, int x, int y) {
    if (m->ninst >= ST_MAX_INSTANCES) return -1;
    st_instance *n = realloc(m->inst, (size_t)(m->ninst + 1) * sizeof *n);
    if (!n) return -1;
    m->inst = n;
    m->inst[m->ninst] = (st_instance){ type, x, y };
    return m->ninst++;
}

void st_map_delete_instance(st_map *m, int i) {
    if (i < 0 || i >= m->ninst) return;
    memmove(&m->inst[i], &m->inst[i + 1], (size_t)(m->ninst - i - 1) * sizeof m->inst[0]);
    if (--m->ninst == 0) { free(m->inst); m->inst = NULL; }
}

int st_map_instance_at(const st_project *p, const st_map *m, int x, int y) {
    for (int i = m->ninst - 1; i >= 0; i--) {
        const st_instance *in = &m->inst[i];
        int w = 8, h = 8, ox = 4, oy = 7;
        if (in->type >= 0 && in->type < p->nobj && p->obj[in->type].sprite >= 0 && p->obj[in->type].sprite < p->nspr) {
            const st_sprite *sp = &p->spr[p->obj[in->type].sprite];
            w = sp->w; h = sp->h; ox = sp->ox; oy = sp->oy;
        }
        int x0 = in->x - ox, y0 = in->y - oy;
        if (x >= x0 && y >= y0 && x < x0 + w && y < y0 + h) return i;
    }
    return -1;
}

/* ------------------------------------------------------------------ maps */
int st_project_add_map(st_project *p, const char *name, int w, int h, int tileset) {
    if (p->nmap >= ST_MAX_MAPS || w < 1 || h < 1 || w > ST_MAP_MAX || h > ST_MAP_MAX) return -1;
    st_map *m = &p->map[p->nmap];
    memset(m, 0, sizeof *m);
    for (int l = 0; l < ST_LAYERS; l++) {
        m->cells[l] = calloc((size_t)w * (size_t)h, 2);
        if (!m->cells[l]) { for (int k = 0; k < l; k++) free(m->cells[k]); return -1; }
    }
    copy_str(m->name, sizeof m->name, name && *name ? name : "map");
    m->w = w;
    m->h = h;
    m->tileset = tileset < 0 ? 0 : tileset;
    return p->nmap++;
}

void st_project_delete_map(st_project *p, int i) {
    if (i < 0 || i >= p->nmap) return;
    for (int l = 0; l < ST_LAYERS; l++) free(p->map[i].cells[l]);
    free(p->map[i].inst);
    st_world_free(p->map[i].w3);
    memmove(&p->map[i], &p->map[i + 1], (size_t)(p->nmap - i - 1) * sizeof p->map[0]);
    p->nmap--;
    st_scenes_map_deleted(p, i);
    for (int k = p->nev - 1; k >= 0; k--) {   /* its events go too */
        if (p->ev[k].owner_kind == ST_OWN_THING) {
            if (ST_THING_MAP(p->ev[k].owner) == i) st_project_delete_event(p, k);
            else if (ST_THING_MAP(p->ev[k].owner) > i) p->ev[k].owner -= ST_MAX_THINGS;
            continue;
        }
        if (p->ev[k].owner_kind != ST_OWN_MAP) continue;
        if (p->ev[k].owner == i) st_project_delete_event(p, k);
        else if (p->ev[k].owner > i) p->ev[k].owner--;
    }
}


/* ------------------------------------------------------------------ sounds */
const char *const st_wave_ids[ST_WAVE_COUNT] = { "square", "triangle", "saw", "sine", "noise" };
const char *const st_kind_ids[ST_KIND_COUNT] = { "game", "app", "demo" };

void st_project_icon_from_sprite(st_project *p, int s, int frame) {
    if (s < 0 || s >= p->nspr) return;
    st_sprite *sp = &p->spr[s];
    if (frame < 0 || frame >= sp->nframes) frame = 0;
    const uint8_t *f = st_sprite_frame(sp, frame);
    int big = sp->w > sp->h ? sp->w : sp->h;
    int out = big < ST_ICON ? big : ST_ICON;            /* small sprites stay their size */
    int ow = sp->w * out / big, oh = sp->h * out / big;
    if (ow < 1) ow = 1;
    if (oh < 1) oh = 1;
    int x0 = (ST_ICON - ow) / 2, y0 = (ST_ICON - oh) / 2;
    memset(p->icon, ST_CLEAR, sizeof p->icon);
    for (int y = 0; y < oh; y++)
        for (int x = 0; x < ow; x++) p->icon[(y0 + y) * ST_ICON + x0 + x] = f[(y * sp->h / oh) * sp->w + x * sp->w / ow];
    p->icon_pal = sp->pal;
    p->has_icon = true;
}
const char *const st_fx_ids[ST_FX_COUNT] = { "", "trill", "vibrato", "slide-up", "slide-down", "bend", "major", "minor", "short", "echo" };
const char *const st_fx_names[ST_FX_COUNT] = { "None", "Trill", "Vibrato", "Slide up", "Slide down", "Bend in", "Major chord",
                                               "Minor chord", "Short", "Echo" };
const char *const st_fx_marks[ST_FX_COUNT] = { "", "tr", "~", "/", "\\", "b", "M", "m", "!", "e" };
const char *const st_preset_names[ST_PRESET_COUNT] = { "Jump", "Coin", "Hit", "Power-up", "Explosion", "Laser", "Blip", "Random" };

int st_project_sound_kind(const st_project *p, const char *name, int *index) {
    for (int i = 0; i < p->nsfx; i++) if (!strcmp(p->sfx[i].name, name)) { if (index) *index = i; return 1; }
    for (int i = 0; i < p->naudio; i++) if (!strcmp(p->audio[i].name, name)) { if (index) *index = i; return 2; }
    for (int i = 0; i < p->ntune; i++) if (!strcmp(p->tune[i].name, name)) { if (index) *index = i; return 3; }
    for (int i = 0; i < p->nsong; i++) if (!strcmp(p->song[i].name, name)) { if (index) *index = i; return 4; }
    return 0;
}

bool st_project_sound_taken(const st_project *p, const char *name) { return st_project_sound_kind(p, name, NULL) != 0; }

void st_project_unique_sound_name(const st_project *p, const char *base, char *out, int cap) {
    snprintf(out, (size_t)cap, "%s", base && *base ? base : "sound");
    for (int k = 2; st_project_sound_taken(p, out) && k < 10000; k++) snprintf(out, (size_t)cap, "%s %d", base && *base ? base : "sound", k);
}

static uint32_t rng_next(uint32_t *s) {   /* xorshift: deterministic, the same on every machine */
    uint32_t x = *s ? *s : 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    return *s = x;
}
static int rng_range(uint32_t *s, int lo, int hi) { return lo + (int)(rng_next(s) % (uint32_t)(hi - lo + 1)); }

void st_sfx_preset(st_sfx *s, int preset, uint32_t seed) {
    char name[ST_NAME_MAX];
    memcpy(name, s->name, sizeof name);
    memset(s, 0, sizeof *s);
    memcpy(s->name, name, sizeof name);
    uint32_t r = seed * 2654435761u + 1u;
    s->duty = 50;
    s->volume = 70;
    s->attack = 2;
    switch (preset) {
    case ST_PRESET_JUMP:
        s->wave = ST_WAVE_SQUARE; s->duty = rng_range(&r, 25, 50);
        s->freq = rng_range(&r, 250, 420); s->freq_end = s->freq * rng_range(&r, 18, 26) / 10;
        s->hold = rng_range(&r, 40, 90); s->decay = rng_range(&r, 80, 160);
        break;
    case ST_PRESET_COIN:
        s->wave = rng_range(&r, 0, 1) ? ST_WAVE_SQUARE : ST_WAVE_TRIANGLE;
        s->freq = s->freq_end = rng_range(&r, 800, 1300);
        s->hold = rng_range(&r, 30, 80); s->decay = rng_range(&r, 150, 300);
        s->arp = rng_range(&r, 4, 7); s->arp_time = rng_range(&r, 40, 80);
        break;
    case ST_PRESET_HIT:
        s->wave = rng_range(&r, 0, 2) ? ST_WAVE_NOISE : ST_WAVE_SAW;
        s->freq = rng_range(&r, 300, 900); s->freq_end = s->freq / rng_range(&r, 2, 4);
        s->hold = rng_range(&r, 10, 30); s->decay = rng_range(&r, 80, 180);
        break;
    case ST_PRESET_POWERUP:
        s->wave = rng_range(&r, 0, 1) ? ST_WAVE_SQUARE : ST_WAVE_TRIANGLE;
        s->freq = rng_range(&r, 200, 400); s->freq_end = s->freq * rng_range(&r, 3, 5);
        s->hold = rng_range(&r, 200, 400); s->decay = rng_range(&r, 100, 250);
        s->vib_depth = rng_range(&r, 0, 1) ? rng_range(&r, 3, 10) : 0; s->vib_speed = rng_range(&r, 80, 160);
        break;
    case ST_PRESET_EXPLOSION:
        s->wave = ST_WAVE_NOISE;
        s->freq = rng_range(&r, 120, 300); s->freq_end = rng_range(&r, 30, 70);
        s->hold = rng_range(&r, 50, 150); s->decay = rng_range(&r, 400, 800);
        s->volume = 85;
        break;
    case ST_PRESET_LASER:
        s->wave = rng_range(&r, 0, 2) ? ST_WAVE_SQUARE : ST_WAVE_SAW; s->duty = rng_range(&r, 10, 40);
        s->freq = rng_range(&r, 900, 1800); s->freq_end = s->freq / rng_range(&r, 3, 6);
        s->hold = rng_range(&r, 20, 60); s->decay = rng_range(&r, 100, 220);
        break;
    case ST_PRESET_BLIP:
        s->wave = rng_range(&r, 0, 1) ? ST_WAVE_SQUARE : ST_WAVE_SINE;
        s->freq = s->freq_end = rng_range(&r, 500, 1200);
        s->hold = rng_range(&r, 20, 50); s->decay = rng_range(&r, 20, 60);
        break;
    default:   /* anything at all */
        s->wave = rng_range(&r, 0, ST_WAVE_COUNT - 1); s->duty = rng_range(&r, 10, 90);
        s->freq = rng_range(&r, 80, 2000); s->freq_end = rng_range(&r, 80, 2000);
        s->attack = rng_range(&r, 0, 100); s->hold = rng_range(&r, 0, 300); s->decay = rng_range(&r, 50, 600);
        s->vib_depth = rng_range(&r, 0, 1) ? rng_range(&r, 0, 30) : 0; s->vib_speed = rng_range(&r, 20, 200);
        s->arp = rng_range(&r, 0, 2) ? 0 : rng_range(&r, -12, 12); s->arp_time = rng_range(&r, 20, 300);
        break;
    }
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

void st_sfx_mutate(st_sfx *s, uint32_t seed) {
    uint32_t r = seed * 2246822519u + 7u;
    s->freq = clampi(s->freq * rng_range(&r, 85, 115) / 100, 20, 8000);
    s->freq_end = clampi(s->freq_end * rng_range(&r, 85, 115) / 100, 20, 8000);
    s->hold = clampi(s->hold + rng_range(&r, -20, 20), 0, 3000);
    s->decay = clampi(s->decay * rng_range(&r, 80, 120) / 100, 0, 3000);
    s->duty = clampi(s->duty + rng_range(&r, -10, 10), 5, 95);
    if (s->vib_depth) s->vib_depth = clampi(s->vib_depth + rng_range(&r, -3, 3), 0, 120);
}

static bool sound_slot_ok(const st_project *p, const char *name) { return name && *name && !st_project_sound_taken(p, name); }

int st_project_add_sfx(st_project *p, const char *name) {
    if (p->nsfx >= ST_MAX_SFX || !sound_slot_ok(p, name)) return -1;
    st_sfx *s = &p->sfx[p->nsfx];
    memset(s, 0, sizeof *s);
    copy_str(s->name, sizeof s->name, name);
    st_sfx_preset(s, ST_PRESET_BLIP, 1);
    return p->nsfx++;
}

int st_project_add_audio(st_project *p, const char *name, const char *file, int frames) {
    if (p->naudio >= ST_MAX_AUDIO || !sound_slot_ok(p, name) || !file || !*file) return -1;
    st_audio *a = &p->audio[p->naudio];
    memset(a, 0, sizeof *a);
    copy_str(a->name, sizeof a->name, name);
    copy_str(a->file, sizeof a->file, file);
    a->frames = frames;
    a->root = 60;
    return p->naudio++;
}

bool st_audio_as_ogg(const st_project *p, int i) {
    if (i < 0 || i >= p->naudio || !p->audio[i].compact) return false;
    for (int s = 0; s < p->nsong; s++)
        for (int k = 0; k < p->song[s].ntracks; k++)
            if (p->song[s].track[k].inst.source == ST_SRC_SAMPLE && !strcmp(p->song[s].track[k].inst.sample, p->audio[i].name)) return false;
    return true;
}

void st_tune_defaults(st_tune *t) {
    char name[ST_NAME_MAX];
    memcpy(name, t->name, sizeof name);
    memset(t, 0, sizeof *t);
    memcpy(t->name, name, sizeof name);
    t->bpm = 120;
    t->steps = 32;
    static const int waves[ST_TUNE_CHANNELS] = { ST_WAVE_SQUARE, ST_WAVE_TRIANGLE, ST_WAVE_SQUARE, ST_WAVE_NOISE };
    static const int vols[ST_TUNE_CHANNELS] = { 60, 70, 40, 50 };
    static const int decays[ST_TUNE_CHANNELS] = { 0, 0, 300, 80 };
    for (int c = 0; c < ST_TUNE_CHANNELS; c++) { t->wave[c] = waves[c]; t->volume[c] = vols[c]; t->decay[c] = decays[c]; }
}

int st_project_add_tune(st_project *p, const char *name) {
    if (p->ntune >= ST_MAX_TUNES || !sound_slot_ok(p, name)) return -1;
    st_tune *t = &p->tune[p->ntune];
    memset(t, 0, sizeof *t);
    copy_str(t->name, sizeof t->name, name);
    st_tune_defaults(t);
    return p->ntune++;
}

void st_project_delete_sfx(st_project *p, int i) {
    if (i < 0 || i >= p->nsfx) return;
    memmove(&p->sfx[i], &p->sfx[i + 1], (size_t)(p->nsfx - i - 1) * sizeof p->sfx[0]);
    p->nsfx--;
}
void st_project_delete_audio(st_project *p, int i) {
    if (i < 0 || i >= p->naudio) return;
    memmove(&p->audio[i], &p->audio[i + 1], (size_t)(p->naudio - i - 1) * sizeof p->audio[0]);
    p->naudio--;
}
void st_project_delete_tune(st_project *p, int i) {
    if (i < 0 || i >= p->ntune) return;
    memmove(&p->tune[i], &p->tune[i + 1], (size_t)(p->ntune - i - 1) * sizeof p->tune[0]);
    p->ntune--;
}

void st_project_rename_sound(st_project *p, const char *old, const char *name) {
    char o[ST_NAME_MAX], n[ST_NAME_MAX];
    copy_str(o, sizeof o, old);
    copy_str(n, sizeof n, name);
    int i, kind = st_project_sound_kind(p, o, &i);
    if (!kind || !n[0] || st_project_sound_taken(p, n)) return;
    char *field = kind == 1 ? p->sfx[i].name : kind == 2 ? p->audio[i].name : kind == 3 ? p->tune[i].name : p->song[i].name;
    copy_str(field, ST_NAME_MAX, n);
    if (kind == 2)   /* songs' sample instruments name their audio */
        for (int s = 0; s < p->nsong; s++)
            for (int k = 0; k < p->song[s].ntracks; k++)
                if (!strcmp(p->song[s].track[k].inst.sample, o)) copy_str(p->song[s].track[k].inst.sample, ST_NAME_MAX, n);
    for (int k = 0; k < p->nev; k++)
        for (int j = 0; j < p->ev[k].nact; j++) {
            st_action *a = &p->ev[k].act[j];
            if ((a->kind == ST_ACT_SOUND || a->kind == ST_ACT_MUSIC) && !strcmp(a->ref, o)) copy_str(a->ref, sizeof a->ref, n);
        }
    st_scenes_rename(p, ST_CUE_SOUND, o, n);
    for (int k = 0; k < p->nmap; k++)
        if (!strcmp(p->map[k].music, o)) copy_str(p->map[k].music, sizeof p->map[k].music, n);
    if (!strcmp(p->title.music, o)) copy_str(p->title.music, sizeof p->title.music, n);
    if (!strcmp(p->ending.music, o)) copy_str(p->ending.music, sizeof p->ending.music, n);
    if (!strcmp(p->look.blip, o)) copy_str(p->look.blip, sizeof p->look.blip, n);
}

/* ------------------------------------------------------------------ title and end screens, variables, events */
const char *const st_trigger_ids[ST_TRIG_COUNT] = { "start", "frame", "timer", "button", "touch", "talk", "reach", "becomes", "removed", "none_left" };
const char *const st_action_ids[ST_ACT_COUNT] = { "score", "set_var", "add_var", "message", "sound", "move", "speed",
    "teleport", "spawn", "remove", "hurt", "next_map", "go_map", "win", "set_tile", "wait", "shake", "lua", "music", "dialogue", "save",
    "particles", "stop_particles", "flash", "fade", "cycle", "cutscene", "else", "shoot", "checkpoint" };
const char *const st_aim_ids[ST_AIM_COUNT] = { "facing", "player", "up", "down", "left", "right" };
const char *const st_aim_names[ST_AIM_COUNT] = { "the way it faces", "at the player", "up", "down", "left", "right" };
const char *const st_action_names[ST_ACT_COUNT] = { "Add to the score", "Set a variable", "Add to a variable",
    "Show a message", "Play a sound", "Move", "Set speed", "Put at", "Make an object", "Remove this object",
    "Hurt the player", "Go to the next map", "Go to a map", "Win the game", "Change a tile", "Wait", "Shake the screen",
    "Run Lua", "Play music", "Show dialogue", "Save the game", "Show particles", "Stop particles", "Flash the screen",
    "Fade the screen", "Cycle colours", "Play a cutscene", "Otherwise", "Shoot", "Start again from here" };
const char *const st_op_ids[ST_OP_COUNT] = { "=", "~=", "<", ">", "<=", ">=" };
const char *const st_button_ids[ST_BUTTON_COUNT] = { "A", "B", "UP", "DOWN", "LEFT", "RIGHT", "START", "SELECT" };
const char *const st_op_names[ST_OP_COUNT] = { "is", "is not", "is less than", "is more than", "is at most", "is at least" };
const char *const st_button_names[ST_BUTTON_COUNT] = { "A", "B", "Up", "Down", "Left", "Right", "Start", "Select" };
const char *const st_sound_ids[ST_SOUND_COUNT] = { "jump", "coin", "hit", "power-up", "explosion", "blip", "door", "thunder" };

void st_card_defaults(st_card *c, bool ending, const char *title) {
    memset(c, 0, sizeof *c);
    copy_str(c->title, sizeof c->title, ending ? "YOU WIN!" : title && *title ? title : "My Game");
    copy_str(c->line, sizeof c->line, ending ? "Thanks for playing" : "");
    copy_str(c->prompt, sizeof c->prompt, ending ? "Press A to play again" : "Press A to start");
    c->sprite = -1;
    c->scale = 2;
    c->size = ending ? 2 : 3;
    c->bg = 0;
    c->ink = 4;
    c->score = ending;
}

/* ------------------------------------------------------------------ dialogue, its look, the menus */
const char *const st_font_ids[ST_FONT_COUNT] = { "mono", "sans", "bold", "tall", "tiny" };
const char *const st_font_names[ST_FONT_COUNT] = { "Kirabako Mono", "Sans", "Bold", "Tall", "Tiny" };
const char *const st_box_ids[ST_BOX_COUNT] = { "plain", "round", "double", "shadow", "none", "picture" };
const char *const st_box_names[ST_BOX_COUNT] = { "Plain", "Rounded", "Double", "Shadow", "No box", "Picture" };

const char *const st_item_ids[ST_ITEM_COUNT] = { "new", "continue", "load", "dialogue", "lua", "quit", "settings" };
const char *const st_item_names[ST_ITEM_COUNT] = { "Start a new game", "Continue the last game", "Choose a saved game",
                                                   "Show a dialogue", "Run Lua", "Quit", "Open the settings" };

void st_menus_defaults(st_menus *m) {
    memset(m, 0, sizeof *m);
    m->pause = true;
    st_menus_add_item(m, ST_ITEM_NEW);
}

int st_menus_add_item(st_menus *m, int kind) {
    if (m->nitems >= ST_MAX_MENU_ITEMS || kind < 0 || kind >= ST_ITEM_COUNT) return -1;
    st_title_item *it = &m->item[m->nitems];
    memset(it, 0, sizeof *it);
    it->kind = kind;
    static const char *const words[ST_ITEM_COUNT] = { "Start", "Continue", "Load", "How to play", "Options", "Quit", "Settings" };
    copy_str(it->text, sizeof it->text, words[kind]);
    if (kind == ST_ITEM_LUA) copy_str(it->lua, sizeof it->lua, "game.set_var(\"hard\", 1 - game.var(\"hard\"))");
    return m->nitems++;
}

void st_menus_delete_item(st_menus *m, int i) {
    if (i < 0 || i >= m->nitems) return;
    memmove(&m->item[i], &m->item[i + 1], (size_t)(m->nitems - i - 1) * sizeof m->item[0]);
    m->nitems--;
    memset(&m->item[m->nitems], 0, sizeof m->item[0]);
}

void st_menus_move_item(st_menus *m, int i, int dir) {
    int j = i + dir;
    if (i < 0 || i >= m->nitems || j < 0 || j >= m->nitems) return;
    st_title_item t = m->item[i];
    m->item[i] = m->item[j];
    m->item[j] = t;
}

void st_look_defaults(st_look *l) {
    memset(l, 0, sizeof *l);
    l->font = ST_FONT_MONO;
    l->box = ST_BOX_PLAIN;
    l->box_sprite = -1;
    l->bg = 0;
    l->border = 4;
    l->ink = 4;
    l->accent = 3;
    l->speed = 40;
}

int st_project_find_dialogue(const st_project *p, const char *name) {
    for (int i = 0; i < p->ndlg; i++)
        if (!strcmp(p->dlg[i].name, name)) return i;
    return -1;
}

int st_project_add_dialogue(st_project *p, const char *name) {
    if (!name || !*name || p->ndlg >= ST_MAX_DIALOGUES || st_project_find_dialogue(p, name) >= 0) return -1;
    st_dialogue *n = realloc(p->dlg, (size_t)(p->ndlg + 1) * sizeof *n);
    if (!n) return -1;
    p->dlg = n;
    st_dialogue *d = &p->dlg[p->ndlg];
    memset(d, 0, sizeof *d);
    copy_str(d->name, sizeof d->name, name);
    d->nlines = 1;
    d->line[0].portrait = -1;
    copy_str(d->line[0].text, sizeof d->line[0].text, "Hello!");
    return p->ndlg++;
}

/* every place that names a dialogue: choices, Show dialogue actions, How to play */
static void dialogue_refs(st_project *p, const char *old, const char *name) {
    for (int d = 0; d < p->ndlg; d++)
        for (int c = 0; c < p->dlg[d].nchoices; c++)
            if (!strcmp(p->dlg[d].choice[c].next, old)) copy_str(p->dlg[d].choice[c].next, ST_NAME_MAX, name);
    for (int k = 0; k < p->nev; k++)
        for (int j = 0; j < p->ev[k].nact; j++) {
            st_action *a = &p->ev[k].act[j];
            if (a->kind == ST_ACT_DIALOGUE && !strcmp(a->ref, old)) copy_str(a->ref, sizeof a->ref, name);
        }
    st_scenes_rename(p, ST_CUE_DIALOGUE, old, name);
    for (int i = 0; i < p->menus.nitems; i++)
        if (p->menus.item[i].kind == ST_ITEM_DIALOGUE && !strcmp(p->menus.item[i].ref, old)) copy_str(p->menus.item[i].ref, ST_NAME_MAX, name);
}

void st_project_delete_dialogue(st_project *p, int i) {
    if (i < 0 || i >= p->ndlg) return;
    char old[ST_NAME_MAX];
    copy_str(old, sizeof old, p->dlg[i].name);
    memmove(&p->dlg[i], &p->dlg[i + 1], (size_t)(p->ndlg - i - 1) * sizeof p->dlg[0]);
    if (--p->ndlg == 0) { free(p->dlg); p->dlg = NULL; }
    dialogue_refs(p, old, "");
}

bool st_project_rename_dialogue(st_project *p, int i, const char *name) {
    if (i < 0 || i >= p->ndlg || !name || !*name) return false;
    int other = st_project_find_dialogue(p, name);
    if (other >= 0) return other == i;
    char old[ST_NAME_MAX];
    copy_str(old, sizeof old, p->dlg[i].name);
    copy_str(p->dlg[i].name, sizeof p->dlg[i].name, name);
    dialogue_refs(p, old, p->dlg[i].name);
    return true;
}

int st_dialogue_add_line(st_dialogue *d, int after) {
    if (d->nlines >= ST_DLG_LINES) return -1;
    if (after < 0 || after >= d->nlines) after = d->nlines - 1;
    int at = after + 1;
    memmove(&d->line[at + 1], &d->line[at], (size_t)(d->nlines - at) * sizeof d->line[0]);
    st_dlg_line *l = &d->line[at];
    memset(l, 0, sizeof *l);
    l->portrait = -1;
    if (after >= 0) {   /* the same speaker goes on talking */
        copy_str(l->who, sizeof l->who, d->line[after].who);
        l->portrait = d->line[after].portrait;
    }
    d->nlines++;
    return at;
}

void st_dialogue_delete_line(st_dialogue *d, int i) {
    if (i < 0 || i >= d->nlines || d->nlines <= 1) return;
    memmove(&d->line[i], &d->line[i + 1], (size_t)(d->nlines - i - 1) * sizeof d->line[0]);
    d->nlines--;
    memset(&d->line[d->nlines], 0, sizeof d->line[0]);
}

void st_dialogue_move_line(st_dialogue *d, int i, int dir) {
    int j = i + dir;
    if (i < 0 || i >= d->nlines || j < 0 || j >= d->nlines) return;
    st_dlg_line t = d->line[i];
    d->line[i] = d->line[j];
    d->line[j] = t;
}

int st_dialogue_add_choice(st_dialogue *d) {
    if (d->nchoices >= ST_DLG_CHOICES) return -1;
    st_dlg_choice *c = &d->choice[d->nchoices];
    memset(c, 0, sizeof *c);
    snprintf(c->text, sizeof c->text, d->nchoices == 0 ? "Yes" : d->nchoices == 1 ? "No" : "Maybe");
    return d->nchoices++;
}

void st_dialogue_delete_choice(st_dialogue *d, int i) {
    if (i < 0 || i >= d->nchoices) return;
    memmove(&d->choice[i], &d->choice[i + 1], (size_t)(d->nchoices - i - 1) * sizeof d->choice[0]);
    d->nchoices--;
    memset(&d->choice[d->nchoices], 0, sizeof d->choice[0]);
}

void st_project_rename_var_refs(st_project *p, const char *old, const char *name) {
    for (int k = 0; k < p->nev; k++) {
        if (!strcmp(p->ev[k].cond_var, old)) copy_str(p->ev[k].cond_var, ST_NAME_MAX, name);
        for (int j = 0; j < p->ev[k].nact; j++) {
            st_action *ac = &p->ev[k].act[j];
            if ((ac->kind == ST_ACT_SET_VAR || ac->kind == ST_ACT_ADD_VAR) && !strcmp(ac->ref, old)) copy_str(ac->ref, ST_NAME_MAX, name);
        }
    }
    for (int d = 0; d < p->ndlg; d++)
        for (int c = 0; c < p->dlg[d].nchoices; c++)
            if (!strcmp(p->dlg[d].choice[c].var, old)) copy_str(p->dlg[d].choice[c].var, ST_NAME_MAX, name);
    st_scenes_rename(p, ST_CUE_SET_VAR, old, name);
    for (int h = 0; h < p->hud.n; h++) {   /* the HUD's values and conditions */
        if (!strcmp(p->hud.item[h].var, old)) copy_str(p->hud.item[h].var, ST_NAME_MAX, name);
        if (!strcmp(p->hud.item[h].cond_var, old)) copy_str(p->hud.item[h].cond_var, ST_NAME_MAX, name);
    }
}

int st_project_find_var(const st_project *p, const char *name) {
    for (int i = 0; i < p->nvar; i++)
        if (!strcmp(p->var[i].name, name)) return i;
    return -1;
}

int st_project_add_var(st_project *p, const char *name, int value) {
    if (!name || !*name || p->nvar >= ST_MAX_VARS || st_project_find_var(p, name) >= 0 || !strcmp(name, "score")) return -1;
    st_var *v = &p->var[p->nvar];
    memset(v, 0, sizeof *v);
    copy_str(v->name, sizeof v->name, name);
    v->value = value;
    return p->nvar++;
}

void st_project_delete_var(st_project *p, int i) {
    if (i < 0 || i >= p->nvar) return;
    memmove(&p->var[i], &p->var[i + 1], (size_t)(p->nvar - i - 1) * sizeof p->var[0]);
    p->nvar--;
}

bool st_trigger_allowed(int owner_kind, int trigger) {
    if (trigger < 0 || trigger >= ST_TRIG_COUNT) return false;
    if (trigger == ST_TRIG_REACH) return owner_kind == ST_OWN_MAP;
    if (trigger == ST_TRIG_BECOMES) return true;
    if (trigger == ST_TRIG_REMOVED) return owner_kind == ST_OWN_OBJECT;
    if (trigger == ST_TRIG_NONE_LEFT) return owner_kind == ST_OWN_MAP || owner_kind == ST_OWN_GAME;
    return (trigger != ST_TRIG_TOUCH && trigger != ST_TRIG_TALK) || owner_kind == ST_OWN_OBJECT || owner_kind == ST_OWN_THING;
}

bool st_action_allowed(int owner_kind, int kind) {
    if (kind < 0 || kind >= ST_ACT_COUNT) return false;
    if (owner_kind == ST_OWN_THING) return kind != ST_ACT_SPAWN && kind != ST_ACT_SET_TILE && kind != ST_ACT_SHOOT && kind != ST_ACT_CHECKPOINT;   /* (2D maps' only) */
    return kind != ST_ACT_REMOVE || owner_kind == ST_OWN_OBJECT;
}

const char *st_trigger_label(int owner_kind, int trigger) {
    switch (trigger) {
    case ST_TRIG_START: return owner_kind == ST_OWN_GAME ? "When the game starts" : owner_kind == ST_OWN_MAP ? "When the map starts" : "When it appears";
    case ST_TRIG_FRAME: return "Every frame";
    case ST_TRIG_TIMER: return "Every few seconds";
    case ST_TRIG_BUTTON: return "When a button is pressed";
    case ST_TRIG_TOUCH: return "When the player touches it";
    case ST_TRIG_TALK: return "When the player talks to it";
    case ST_TRIG_REACH: return "When the player gets to a place";
    case ST_TRIG_BECOMES: return "The moment something is true";
    case ST_TRIG_REMOVED: return "When it is gone";
    case ST_TRIG_NONE_LEFT: return "When the last one is gone";
    default: return "?";
    }
}

int st_project_add_event(st_project *p, int owner_kind, int owner, int trigger) {
    if (p->nev >= ST_MAX_EVENTS || !st_trigger_allowed(owner_kind, trigger)) return -1;
    st_event *n = realloc(p->ev, (size_t)(p->nev + 1) * sizeof *n);
    if (!n) return -1;
    p->ev = n;
    st_event *e = &p->ev[p->nev];
    memset(e, 0, sizeof *e);
    e->owner_kind = owner_kind;
    e->owner = owner_kind == ST_OWN_GAME ? 0 : owner;
    e->trigger = trigger;
    e->param = trigger == ST_TRIG_TIMER ? 20 : trigger == ST_TRIG_NONE_LEFT || trigger == ST_TRIG_REACH ? -1 : 0;   /* every 2 seconds; button A */
    e->cond_op = ST_OP_GE;
    return p->nev++;
}

void st_project_delete_event(st_project *p, int i) {
    if (i < 0 || i >= p->nev) return;
    memmove(&p->ev[i], &p->ev[i + 1], (size_t)(p->nev - i - 1) * sizeof p->ev[0]);
    if (--p->nev == 0) { free(p->ev); p->ev = NULL; }
}

void st_project_move_event(st_project *p, int i, int dir) {
    if (i < 0 || i >= p->nev) return;
    for (int j = i + dir; j >= 0 && j < p->nev; j += dir)
        if (p->ev[j].owner_kind == p->ev[i].owner_kind && p->ev[j].owner == p->ev[i].owner) {
            st_event t = p->ev[i];
            p->ev[i] = p->ev[j];
            p->ev[j] = t;
            return;
        }
}

int st_project_count_events(const st_project *p, int owner_kind, int owner) {
    int n = 0;
    for (int i = 0; i < p->nev; i++) n += p->ev[i].owner_kind == owner_kind && (owner_kind == ST_OWN_GAME || p->ev[i].owner == owner);
    return n;
}

int st_event_add_action(st_event *e, int kind) {
    if (e->nact >= ST_MAX_ACTIONS || kind < 0 || kind >= ST_ACT_COUNT) return -1;
    st_action *a = &e->act[e->nact];
    memset(a, 0, sizeof *a);
    a->kind = kind;
    switch (kind) {
    case ST_ACT_SCORE: case ST_ACT_ADD_VAR: a->a = 1; break;
    case ST_ACT_MESSAGE: copy_str(a->text, sizeof a->text, "Hello!"); a->a = 20; break;
    case ST_ACT_WAIT: a->a = 10; break;
    case ST_ACT_SHAKE: a->a = 5; break;
    case ST_ACT_SET_TILE: a->c = -1; break;
    case ST_ACT_LUA: copy_str(a->text, sizeof a->text, "-- one line of Lua"); break;
    case ST_ACT_FLASH: a->a = 4; a->b = 2; break;            /* the lightest slot, a fifth of a second */
    case ST_ACT_FADE: a->c = 5; break;                       /* out to slot 0 in half a second */
    case ST_ACT_CYCLE: a->a = 1; a->b = 3; a->c = 8; break;
    case ST_ACT_SHOOT: a->b = 3; break;
    default: break;
    }
    return e->nact++;
}

void st_event_delete_action(st_event *e, int i) {
    if (i < 0 || i >= e->nact) return;
    memmove(&e->act[i], &e->act[i + 1], (size_t)(e->nact - i - 1) * sizeof e->act[0]);
    e->nact--;
    memset(&e->act[e->nact], 0, sizeof e->act[0]);
}

void st_event_move_action(st_event *e, int i, int dir) {
    int j = i + dir;
    if (i < 0 || i >= e->nact || j < 0 || j >= e->nact) return;
    st_action t = e->act[i];
    e->act[i] = e->act[j];
    e->act[j] = t;
}

int st_map_add_area(st_map *m, int x, int y, int w, int h) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > m->w) w = m->w - x;
    if (y + h > m->h) h = m->h - y;
    if (m->narea >= ST_MAX_AREAS || w < 1 || h < 1) return -1;
    st_area *a = &m->area[m->narea];
    *a = (st_area){ .x = x, .y = y, .w = w, .h = h };
    for (int n = m->narea + 1; n < 200; n++) {
        snprintf(a->name, sizeof a->name, "area %d", n);
        bool used = false;
        for (int i = 0; i < m->narea; i++) used = used || !strcmp(m->area[i].name, a->name);
        if (!used) break;
    }
    return m->narea++;
}

void st_project_delete_area(st_project *p, int map, int i) {
    if (map < 0 || map >= p->nmap || i < 0 || i >= p->map[map].narea) return;
    st_map *m = &p->map[map];
    memmove(&m->area[i], &m->area[i + 1], (size_t)(m->narea - i - 1) * sizeof m->area[0]);
    m->narea--;
    for (int k = 0; k < p->nev; k++) {
        st_event *e = &p->ev[k];
        if (e->owner_kind != ST_OWN_MAP || e->owner != map || e->trigger != ST_TRIG_REACH) continue;
        if (e->param == i) e->param = -1;
        else if (e->param > i) e->param--;
    }
}

int st_map_area_at(const st_map *m, int x, int y) {
    for (int i = m->narea - 1; i >= 0; i--)
        if (x >= m->area[i].x && y >= m->area[i].y && x < m->area[i].x + m->area[i].w && y < m->area[i].y + m->area[i].h) return i;
    return -1;
}

/* the actions of these kinds that name `old` */
static void rename_act_refs(st_project *p, int kind1, int kind2, const char *old, const char *name) {
    for (int k = 0; k < p->nev; k++)
        for (int j = 0; j < p->ev[k].nact; j++) {
            st_action *ac = &p->ev[k].act[j];
            if ((ac->kind == kind1 || ac->kind == kind2) && !strcmp(ac->ref, old)) copy_str(ac->ref, ST_NAME_MAX, name);
        }
}

bool st_project_rename_object(st_project *p, int i, const char *name) {
    if (i < 0 || i >= p->nobj || !name || !*name) return false;
    int same = 0;
    for (int k = 0; k < p->nobj; k++) {
        if (k != i && !strcmp(p->obj[k].name, name)) return false;
        if (k != i && !strcmp(p->obj[k].name, p->obj[i].name)) same++;   /* (two of one name, from an old project: it is not clear which one is meant) */
    }
    if (!same) rename_act_refs(p, ST_ACT_SPAWN, ST_ACT_SHOOT, p->obj[i].name, name);
    copy_str(p->obj[i].name, sizeof p->obj[i].name, name);
    return true;
}

bool st_project_rename_map(st_project *p, int i, const char *name) {
    if (i < 0 || i >= p->nmap || !name || !*name) return false;
    int same = 0;
    for (int k = 0; k < p->nmap; k++) {
        if (k != i && !strcmp(p->map[k].name, name)) return false;
        if (k != i && !strcmp(p->map[k].name, p->map[i].name)) same++;
    }
    if (!same) rename_act_refs(p, ST_ACT_GO_MAP, ST_ACT_GO_MAP, p->map[i].name, name);
    copy_str(p->map[i].name, sizeof p->map[i].name, name);
    return true;
}

bool st_map_resize(st_map *m, int w, int h) {
    if (w < 1 || h < 1 || w > ST_MAP_MAX || h > ST_MAP_MAX) return false;
    uint16_t *nc[ST_LAYERS];
    for (int l = 0; l < ST_LAYERS; l++) {
        nc[l] = calloc((size_t)w * (size_t)h, 2);
        if (!nc[l]) { for (int k = 0; k < l; k++) free(nc[k]); return false; }
        for (int y = 0; y < h && y < m->h; y++)
            memcpy(nc[l] + (size_t)y * (size_t)w, m->cells[l] + (size_t)y * (size_t)m->w, (size_t)(w < m->w ? w : m->w) * 2);
    }
    for (int l = 0; l < ST_LAYERS; l++) { free(m->cells[l]); m->cells[l] = nc[l]; }
    m->w = w;
    m->h = h;
    return true;
}

uint16_t st_map_get(const st_map *m, int layer, int x, int y) {
    if (layer < 0 || layer >= ST_LAYERS || x < 0 || y < 0 || x >= m->w || y >= m->h) return 0;
    return m->cells[layer][(size_t)y * (size_t)m->w + (size_t)x];
}

static int cell_auto(const st_tileset *t, uint16_t cell) { return cell ? st_tileset_auto_of(t, cell - 1) : -1; }

/* gives an auto-tile cell the shape that matches its neighbours */
static void reshape(st_map *m, const st_tileset *t, int layer, int x, int y) {
    uint16_t c = st_map_get(m, layer, x, y);
    int a = cell_auto(t, c);
    if (a < 0) return;
    int mask = (cell_auto(t, st_map_get(m, layer, x, y - 1)) == a ? 1 : 0) | (cell_auto(t, st_map_get(m, layer, x + 1, y)) == a ? 2 : 0) |
               (cell_auto(t, st_map_get(m, layer, x, y + 1)) == a ? 4 : 0) | (cell_auto(t, st_map_get(m, layer, x - 1, y)) == a ? 8 : 0);
    if (t->auto_n[a] == 47) {
        mask |= (cell_auto(t, st_map_get(m, layer, x + 1, y - 1)) == a ? 16 : 0) | (cell_auto(t, st_map_get(m, layer, x + 1, y + 1)) == a ? 32 : 0) |
                (cell_auto(t, st_map_get(m, layer, x - 1, y + 1)) == a ? 64 : 0) | (cell_auto(t, st_map_get(m, layer, x - 1, y - 1)) == a ? 128 : 0);
        mask = st_auto47_index(mask);
    }
    m->cells[layer][(size_t)y * (size_t)m->w + (size_t)x] = (uint16_t)(t->autos[a] + mask + 1);
}

void st_map_paint(st_map *m, const st_tileset *t, int layer, int x, int y, uint16_t cell) {
    if (layer < 0 || layer >= ST_LAYERS || x < 0 || y < 0 || x >= m->w || y >= m->h) return;
    if (t && cell > t->ntiles) cell = 0;
    m->cells[layer][(size_t)y * (size_t)m->w + (size_t)x] = cell;
    if (!t) return;
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++) reshape(m, t, layer, x + dx, y + dy);
}

void st_map_fill(st_map *m, const st_tileset *t, int layer, int x, int y, uint16_t cell) {
    if (layer < 0 || layer >= ST_LAYERS || x < 0 || y < 0 || x >= m->w || y >= m->h) return;
    uint16_t old = st_map_get(m, layer, x, y);
    int olda = t ? cell_auto(t, old) : -1;
    int newa = t ? cell_auto(t, cell) : -1;
    if (old == cell || (olda >= 0 && olda == newa)) return;
    size_t n = (size_t)m->w * (size_t)m->h;
    int *stack = malloc(n * 4 * sizeof *stack + 4 * sizeof *stack);
    uint8_t *done = calloc(n, 1);
    if (!stack || !done) { free(stack); free(done); return; }
    size_t top = 0;
    stack[top++] = y * m->w + x;
    while (top) {
        int i = stack[--top];
        if (done[i]) continue;
        uint16_t v = m->cells[layer][i];
        bool same = olda >= 0 ? cell_auto(t, v) == olda : v == old;
        if (!same) continue;
        done[i] = 1;
        m->cells[layer][i] = cell;
        int px = i % m->w, py = i / m->w;
        if (px > 0) stack[top++] = i - 1;
        if (px < m->w - 1) stack[top++] = i + 1;
        if (py > 0) stack[top++] = i - m->w;
        if (py < m->h - 1) stack[top++] = i + m->w;
    }
    /* auto tiles: reshape what was filled and its border */
    if (t)
        for (int yy = 0; yy < m->h; yy++)
            for (int xx = 0; xx < m->w; xx++) {
                bool near = false;
                for (int dy = -1; dy <= 1 && !near; dy++)
                    for (int dx = -1; dx <= 1 && !near; dx++)
                        near = xx + dx >= 0 && yy + dy >= 0 && xx + dx < m->w && yy + dy < m->h && done[(size_t)(yy + dy) * (size_t)m->w + (size_t)(xx + dx)];
                if (near) reshape(m, t, layer, xx, yy);
            }
    free(stack);
    free(done);
}

void st_project_delete_palette(st_project *p, int i) {
    if (i < 0 || i >= p->npal || p->npal <= 1) return;
    memmove(&p->pal[i], &p->pal[i + 1], (size_t)(p->npal - i - 1) * sizeof p->pal[0]);
    p->npal--;
    for (int k = 0; k < p->nspr; k++) {
        if (p->spr[k].pal == i) p->spr[k].pal = 0;
        else if (p->spr[k].pal > i) p->spr[k].pal--;
    }
    for (int k = 0; k < p->nts; k++) {
        if (p->ts[k].pal == i) p->ts[k].pal = 0;
        else if (p->ts[k].pal > i) p->ts[k].pal--;
    }
    st_card *cards[2] = { &p->title, &p->ending };
    for (int k = 0; k < 2; k++) {
        if (cards[k]->pal == i) cards[k]->pal = 0;
        else if (cards[k]->pal > i) cards[k]->pal--;
    }
    for (int k = 0; k < p->nmap; k++) {
        if (p->map[k].pal == i) p->map[k].pal = 0;
        else if (p->map[k].pal > i) p->map[k].pal--;
    }
    if (p->opt.contrast_pal == i) p->opt.contrast_pal = -1;
    else if (p->opt.contrast_pal > i) p->opt.contrast_pal--;
}

/* ------------------------------------------------------------------ high contrast */
static double channel(unsigned v) {
    double c = v / 255.0;
    return c <= 0.03928 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);
}
static double luminance(uint32_t c) {
    return 0.2126 * channel((c >> 16) & 255) + 0.7152 * channel((c >> 8) & 255) + 0.0722 * channel(c & 255);
}
/* t 0: black, 1: the colour, 2: white */
static uint32_t shade(uint32_t c, double t) {
    uint32_t out = 0;
    for (int sh = 16; sh >= 0; sh -= 8) {
        double v = (c >> sh) & 255;
        v = t <= 1 ? v * t : v + (255 - v) * (t - 1);
        out |= (uint32_t)(v + 0.5) << sh;
    }
    return out;
}

void st_high_contrast(const uint32_t in[5], uint32_t out[5]) {
    int order[5] = { 0, 1, 2, 3, 4 };   /* darkest first; the same brightness keeps the slots' order */
    for (int i = 1; i < 5; i++)
        for (int k = i; k > 0 && luminance(in[order[k]] & 0xFFFFFF) < luminance(in[order[k - 1]] & 0xFFFFFF); k--) {
            int t = order[k];
            order[k] = order[k - 1];
            order[k - 1] = t;
        }
    for (int i = 0; i < 5; i++) {
        /* black to white is a contrast of 21: four equal steps of 21^(1/4) = 2.14 */
        double want = 0.05 * pow(21.0, i / 4.0) - 0.05, lo = 0, hi = 2;
        uint32_t c = in[order[i]] & 0xFFFFFF;
        for (int k = 0; k < 20; k++) {
            double mid = (lo + hi) / 2;
            if (luminance(shade(c, mid)) < want) lo = mid;
            else hi = mid;
        }
        out[order[i]] = i == 0 ? 0x000000u : i == 4 ? 0xFFFFFFu : shade(c, hi);
    }
}

bool st_sprite_resize(st_sprite *s, int w, int h) {
    if (s->nframes > st_sprite_max_frames(w, h)) return false;
    uint8_t *n = malloc((size_t)w * (size_t)h * (size_t)s->nframes);
    if (!n) return false;
    memset(n, ST_CLEAR, (size_t)w * (size_t)h * (size_t)s->nframes);
    for (int f = 0; f < s->nframes; f++)
        for (int y = 0; y < h && y < s->h; y++)
            memcpy(n + ((size_t)f * (size_t)h + (size_t)y) * (size_t)w, s->px + ((size_t)f * (size_t)s->h + (size_t)y) * (size_t)s->w,
                   (size_t)(w < s->w ? w : s->w));
    free(s->px);
    s->px = n;
    /* keep the origin and hit box inside the new size */
    if (s->ox >= w) s->ox = w - 1;
    if (s->oy >= h) s->oy = h - 1;
    if (s->hx + s->hw > w || s->hy + s->hh > h || (s->hw == s->w && s->hh == s->h)) { s->hx = s->hy = 0; s->hw = w; s->hh = h; }
    s->w = w;
    s->h = h;
    return true;
}

uint8_t *st_sprite_frame(st_sprite *s, int f) {
    if (f < 0) f = 0;
    if (f >= s->nframes) f = s->nframes - 1;
    return s->px + (size_t)f * (size_t)s->w * (size_t)s->h;
}

int st_sprite_add_frame(st_sprite *s, int copy_of) {
    if (s->nframes >= st_sprite_max_frames(s->w, s->h)) return -1;
    size_t fs = (size_t)s->w * (size_t)s->h;
    uint8_t *px = realloc(s->px, fs * (size_t)(s->nframes + 1));
    if (!px) return -1;
    s->px = px;
    int at = copy_of >= 0 && copy_of < s->nframes ? copy_of + 1 : s->nframes;
    memmove(px + fs * (size_t)(at + 1), px + fs * (size_t)at, fs * (size_t)(s->nframes - at));
    if (copy_of >= 0 && copy_of < s->nframes) memcpy(px + fs * (size_t)at, px + fs * (size_t)copy_of, fs);
    else memset(px + fs * (size_t)at, ST_CLEAR, fs);
    s->nframes++;
    return at;
}

void st_sprite_delete_frame(st_sprite *s, int f) {
    if (f < 0 || f >= s->nframes || s->nframes <= 1) return;
    size_t fs = (size_t)s->w * (size_t)s->h;
    memmove(s->px + fs * (size_t)f, s->px + fs * (size_t)(f + 1), fs * (size_t)(s->nframes - f - 1));
    s->nframes--;
    for (int i = 0; i < s->nanims; i++) {
        st_anim *a = &s->anims[i];
        if (a->first >= s->nframes) a->first = s->nframes - 1;
        if (a->first + a->count > s->nframes) a->count = s->nframes - a->first;
        if (a->count < 1) a->count = 1;
    }
}

void st_sprite_move_frame(st_sprite *s, int f, int dir) {
    int g = f + (dir < 0 ? -1 : 1);
    if (f < 0 || f >= s->nframes || g < 0 || g >= s->nframes) return;
    size_t fs = (size_t)s->w * (size_t)s->h;
    uint8_t *tmp = malloc(fs);
    if (!tmp) return;
    memcpy(tmp, s->px + fs * (size_t)f, fs);
    memcpy(s->px + fs * (size_t)f, s->px + fs * (size_t)g, fs);
    memcpy(s->px + fs * (size_t)g, tmp, fs);
    free(tmp);
}

void st_slug(const char *name, const char *fallback, char *out, int cap) {
    char base[40] = { 0 };
    int n = 0;
    for (const char *c = name; *c && n < 32; c++) {
        unsigned char ch = (unsigned char)*c;
        if (isalnum(ch)) base[n++] = (char)tolower(ch);
        else if ((ch == ' ' || ch == '-' || ch == '_') && n && base[n - 1] != '-') base[n++] = '-';
    }
    while (n && base[n - 1] == '-') base[--n] = 0;
    copy_str(out, cap, n ? base : fallback);
}

typedef const char *(*name_fn)(const st_project *p, int i);
static const char *spr_name(const st_project *p, int i) { return p->spr[i].name; }
static const char *ts_name(const st_project *p, int i) { return p->ts[i].name; }
static const char *map_name(const st_project *p, int i) { return p->map[i].name; }
static const char *script_name(const st_project *p, int i) { return p->script[i].name; }
static const char *song_name(const st_project *p, int i) { return p->song[i].name; }
static const char *model_name(const st_project *p, int i) { return p->model[i].name; }

/* two names can make the same file name ("Hero!" and "hero"): the later ones are numbered. Each depends on the ones
 * before it, so they are all made in order, and no two are ever the same ("hero 2" and then "hero" too). */
static void file_for(name_fn name_of, const st_project *p, int i, const char *fallback, char *out, int cap) {
    char names[ST_MAX_SPRITES][64];   /* (the most there can be of anything with files) */
    if (i >= ST_MAX_SPRITES) i = ST_MAX_SPRITES - 1;
    for (int n = 0; n <= i; n++) {
        char base[40];
        st_slug(name_of(p, n), fallback, base, sizeof base);
        size_t bl = strlen(base);
        int same = 0;
        for (int k = 0; k < n; k++) same += !strncmp(names[k], base, bl) && (names[k][bl] == 0 || names[k][bl] == '-');
        if (same) snprintf(names[n], sizeof names[n], "%s-%d", base, same + 1);
        else snprintf(names[n], sizeof names[n], "%s", base);
        for (int k = 0; same && k < n; k++)
            if (!strcmp(names[k], names[n])) { snprintf(names[n], sizeof names[n], "%s-%d", base, ++same + 1); k = -1; }
    }
    copy_str(out, cap, names[i]);
}

void st_sprite_file_name(const st_project *p, int i, char *out, int cap) { file_for(spr_name, p, i, "sprite", out, cap); }

/* ------------------------------------------------------------------ files */
/* Saving a project: every file is first written beside its old one (name.tmp); only when all of them are safely on the
 * disk do they take the old ones' places. A full disk or a pulled card then leaves the project as it was, not half new
 * and half old (objects and maps say which sprite or tile set by number, so a mixture would be wrong). */
static struct { bool on; char **path; int n, cap; } saving;

static void saving_end(void) {   /* throws away what is not in place yet */
    for (int i = 0; i < saving.n; i++) {
        char tmp[1110];
        snprintf(tmp, sizeof tmp, "%s.tmp", saving.path[i]);
        remove(tmp);
        free(saving.path[i]);
    }
    free(saving.path);
    memset(&saving, 0, sizeof saving);
}

static bool same_file(const char *path, const void *data, size_t len) {   /* is this what the file already holds? */
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    const char *d = data;
    char buf[16384];
    size_t at = 0, n;
    bool same = true;
    while (same && (n = fread(buf, 1, sizeof buf, f)) > 0) {
        same = n <= len - at && !memcmp(buf, d + at, n);
        at += n;
    }
    same = same && !ferror(f) && at == len;
    fclose(f);
    return same;
}

static bool write_file(const char *path, const void *data, size_t len, char *err, int errlen) {
    char tmp[1110];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    if (saving.on && same_file(path, data, len)) return true;   /* nothing to do for the parts that did not change */
    FILE *f = fopen(tmp, "wb");
    if (!f) { set_err(err, errlen, "cannot write %s: %s", path, strerror(errno)); return false; }
    errno = 0;
    bool ok = fwrite(data, 1, len, f) == len;
    ok = fflush(f) == 0 && ok;
    if (ok && saving.on) ok = fsync(fileno(f)) == 0 || errno == EINVAL || errno == ENOTSUP;   /* (some shared folders cannot) */
    int why = errno;
    ok = (fclose(f) == 0) && ok;
    if (ok && saving.on) {
        if (saving.n == saving.cap) {
            int nc = saving.cap ? saving.cap * 2 : 64;
            char **np = realloc(saving.path, (size_t)nc * sizeof *np);
            if (np) { saving.path = np; saving.cap = nc; }
        }
        char *keep = saving.n < saving.cap ? strdup(path) : NULL;
        if (!keep) { remove(tmp); set_err(err, errlen, "out of memory"); return false; }
        saving.path[saving.n++] = keep;
        return true;
    }
    if (!ok || rename(tmp, path) != 0) {
        if (ok) why = errno;
        remove(tmp);
        set_err(err, errlen, "cannot write %s: %s", path, why ? strerror(why) : "is the disk full?");
        return false;
    }
    return true;
}

static bool saving_commit(char *err, int errlen) {
    while (saving.n > 0) {   /* the last one written is project.json, which names the others: it goes last */
        char tmp[1110];
        snprintf(tmp, sizeof tmp, "%s.tmp", saving.path[0]);
        if (rename(tmp, saving.path[0]) != 0) { set_err(err, errlen, "cannot write %s: %s", saving.path[0], strerror(errno)); return false; }
        free(saving.path[0]);
        memmove(saving.path, saving.path + 1, (size_t)--saving.n * sizeof saving.path[0]);
    }
    return true;
}

static char *read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    char *buf = NULL;
    if (fseek(f, 0, SEEK_END) == 0) {
        long n = ftell(f);
        if (n >= 0 && (unsigned long)n <= FILE_MAX && fseek(f, 0, SEEK_SET) == 0) {
            buf = malloc((size_t)n + 1);
            if (buf && fread(buf, 1, (size_t)n, f) == (size_t)n) { buf[n] = 0; *len = (size_t)n; }
            else { free(buf); buf = NULL; }
        }
    }
    fclose(f);
    return buf;
}

/* a project file's text: damaged characters (a name cut in the middle of a letter, as older versions could save) go */
static bool parse_json(char *text, size_t len, kb_json_doc *doc) { return st_json_parse(text, st_utf8_clean(text, len), doc); }

typedef struct sbuf { char *s; size_t n, cap; bool bad; } sbuf;
static void sb_add(sbuf *b, const char *fmt, ...) {
    if (b->bad) return;
    for (;;) {
        va_list ap;
        va_start(ap, fmt);
        int k = vsnprintf(b->s ? b->s + b->n : NULL, b->s ? b->cap - b->n : 0, fmt, ap);
        va_end(ap);
        if (k < 0) { b->bad = true; return; }
        if (b->s && b->n + (size_t)k < b->cap) { b->n += (size_t)k; return; }
        size_t nc = (b->cap ? b->cap * 2 : 1024) + (size_t)k;
        char *ns = realloc(b->s, nc);
        if (!ns) { b->bad = true; return; }
        b->s = ns;
        b->cap = nc;
    }
}
static void sb_str(sbuf *b, const char *s) {   /* a JSON string */
    sb_add(b, "\"");
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') sb_add(b, "\\%c", c);
        else if (c < 0x20) sb_add(b, "\\u%04x", c);
        else if (c < 0x80) sb_add(b, "%c", c);
        else {   /* never half a character: such a file could not be read again */
            int n = st_utf8_len(s);
            if (!n) continue;
            sb_add(b, "%.*s", n, s);
            s += n - 1;
        }
    }
    sb_add(b, "\"");
}

static void save_extras(sbuf *b, const st_project *p);

static bool save_sprite(const st_project *p, int i, const char *dir, char *err, int errlen) {
    const st_sprite *s = &p->spr[i];
    char file[48], path[1100];
    st_sprite_file_name(p, i, file, sizeof file);
    sbuf b = { 0 };
    sb_add(&b, "{\n  \"name\": ");
    sb_str(&b, s->name);
    sb_add(&b, ",\n  \"width\": %d,\n  \"height\": %d,\n  \"frames\": %d,\n  \"palette\": %d,\n", s->w, s->h, s->nframes, s->pal);
    sb_add(&b, "  \"origin\": [%d, %d],\n  \"hitbox\": [%d, %d, %d, %d],\n  \"animations\": [", s->ox, s->oy, s->hx, s->hy, s->hw, s->hh);
    for (int k = 0; k < s->nanims; k++) {
        const st_anim *a = &s->anims[k];
        sb_add(&b, "%s\n    { \"name\": ", k ? "," : "");
        sb_str(&b, a->name);
        sb_add(&b, ", \"first\": %d, \"count\": %d, \"fps\": %d, \"loop\": %s }", a->first, a->count, a->fps, a->loop ? "true" : "false");
    }
    sb_add(&b, "%s]\n}\n", s->nanims ? "\n  " : "");
    if (b.bad) { free(b.s); set_err(err, errlen, "out of memory"); return false; }
    snprintf(path, sizeof path, "%s/sprites/%s.json", dir, file);
    bool ok = write_file(path, b.s, b.n, err, errlen);
    free(b.s);
    if (!ok) return false;
    /* frames side by side, wrapping into more rows when a row would be too wide; slot 5 of the PNG is transparent */
    int cols = st_sheet_cols(s->w, s->nframes, s->nframes), rows = (s->nframes + cols - 1) / cols;
    int W = s->w * cols, H = s->h * rows;
    uint8_t *strip = malloc((size_t)W * (size_t)H);
    if (!strip) { set_err(err, errlen, "out of memory"); return false; }
    memset(strip, 5, (size_t)W * (size_t)H);
    for (int f = 0; f < s->nframes; f++)
        for (int y = 0; y < s->h; y++)
            for (int x = 0; x < s->w; x++) {
                uint8_t v = s->px[((size_t)f * (size_t)s->h + (size_t)y) * (size_t)s->w + (size_t)x];
                strip[(size_t)((f / cols) * s->h + y) * (size_t)W + (size_t)((f % cols) * s->w + x)] = v < 5 ? v : 5;
            }
    const uint32_t *c = p->pal[s->pal >= 0 && s->pal < p->npal ? s->pal : 0].c;
    uint32_t pal[6] = { c[0], c[1], c[2], c[3], c[4], 0 };
    size_t plen = 0;
    uint8_t *png = kb_png_encode_indexed(strip, W, H, pal, 6, 5, &plen);
    free(strip);
    if (!png) { set_err(err, errlen, "cannot encode %s.png", file); return false; }
    snprintf(path, sizeof path, "%s/sprites/%s.png", dir, file);
    ok = write_file(path, png, plen, err, errlen);
    free(png);
    return ok;
}

static bool save_png(const char *path, const uint8_t *idx, int w, int h, const uint32_t *c, char *err, int errlen) {
    uint32_t pal[6] = { c[0], c[1], c[2], c[3], c[4], 0 };
    size_t plen = 0;
    uint8_t *png = kb_png_encode_indexed(idx, w, h, pal, 6, 5, &plen);
    if (!png) { set_err(err, errlen, "cannot encode %s", path); return false; }
    bool ok = write_file(path, png, plen, err, errlen);
    free(png);
    return ok;
}

static const uint32_t *pal_colours(const st_project *p, int k) { return p->pal[k >= 0 && k < p->npal ? k : 0].c; }

static bool save_tileset(const st_project *p, int i, const char *dir, char *err, int errlen) {
    const st_tileset *t = &p->ts[i];
    char file[48], path[1100];
    file_for(ts_name, p, i, "tiles", file, sizeof file);
    sbuf b = { 0 };
    sb_add(&b, "{\n  \"name\": ");
    sb_str(&b, t->name);
    sb_add(&b, ",\n  \"tile_size\": %d,\n  \"tiles\": %d,\n  \"palette\": %d,\n  \"solid\": \"", t->size, t->ntiles, t->pal);
    for (int k = 0; k < t->ntiles; k++) sb_add(&b, "%s%d", k ? "," : "", t->solid[k] ? 1 : 0);
    sb_add(&b, "\",\n  \"flags\": {");   /* only tiles that have flags: "tile number": [names] */
    bool any = false;
    for (int k = 0; k < t->ntiles; k++) {
        if (!t->flags[k]) continue;
        sb_add(&b, "%s\n    \"%d\": [", any ? "," : "", k);
        bool first = true;
        for (int bit = 0; bit < 32; bit++) {
            const char *nm = (t->flags[k] >> bit) & 1u ? st_flag_name(p, bit) : NULL;
            if (!nm) continue;
            sb_add(&b, "%s", first ? "" : ", ");
            sb_str(&b, nm);
            first = false;
        }
        sb_add(&b, "]");
        any = true;
    }
    sb_add(&b, "%s},\n  \"autotiles\": [", any ? "\n  " : "");
    for (int k = 0; k < t->nautos; k++) {   /* 16 tiles: just the first one's number, as always */
        if (t->auto_n[k] == 16) sb_add(&b, "%s%d", k ? ", " : "", t->autos[k]);
        else sb_add(&b, "%s{ \"first\": %d, \"tiles\": %d }", k ? ", " : "", t->autos[k], t->auto_n[k]);
    }
    if (t->nanims) {
        sb_add(&b, "],\n  \"animated\": [");
        for (int k = 0; k < t->nanims; k++) {
            const st_tanim *a = &t->anim[k];
            sb_add(&b, "%s\n    { \"width\": %d, \"fps\": %d, \"frames\": [", k ? "," : "", a->width, a->fps);
            for (int f = 0; f < a->nframes; f++) sb_add(&b, "%s%d", f ? ", " : "", a->frame[f]);
            sb_add(&b, "] }");
        }
        sb_add(&b, "\n  ");
    }
    sb_add(&b, "]\n}\n");
    if (b.bad) { free(b.s); set_err(err, errlen, "out of memory"); return false; }
    snprintf(path, sizeof path, "%s/tilesets/%s.json", dir, file);
    bool ok = write_file(path, b.s, b.n, err, errlen);
    free(b.s);
    if (!ok) return false;
    int n = t->size, cols = st_sheet_cols(n, 16, 16), rows = (t->ntiles + cols - 1) / cols;
    int W = cols * n, H = rows * n;
    uint8_t *img = malloc((size_t)W * (size_t)H);
    if (!img) { set_err(err, errlen, "out of memory"); return false; }
    memset(img, 5, (size_t)W * (size_t)H);
    for (int k = 0; k < t->ntiles; k++)
        for (int y = 0; y < n; y++)
            for (int x = 0; x < n; x++) {
                uint8_t v = t->px[((size_t)k * (size_t)n + (size_t)y) * (size_t)n + (size_t)x];
                img[(size_t)((k / cols) * n + y) * (size_t)W + (size_t)((k % cols) * n + x)] = v < 5 ? v : 5;
            }
    snprintf(path, sizeof path, "%s/tilesets/%s.png", dir, file);
    ok = save_png(path, img, W, H, pal_colours(p, t->pal), err, errlen);
    free(img);
    return ok;
}

static bool save_map(const st_project *p, int i, const char *dir, char *err, int errlen) {
    const st_map *m = &p->map[i];
    char file[48], path[1100];
    file_for(map_name, p, i, "map", file, sizeof file);
    sbuf b = { 0 };
    sb_add(&b, "{\n  \"name\": ");
    sb_str(&b, m->name);
    sb_add(&b, ",\n  \"width\": %d,\n  \"height\": %d,\n  \"tileset\": %d,\n  \"palette\": %d,\n  \"background\": %d,\n  \"music\": ",
           m->w, m->h, m->tileset, m->pal, m->bg);
    sb_str(&b, m->music);
    if (m->show_name) sb_add(&b, ",\n  \"show_name\": true");
    if (m->trans) sb_add(&b, ",\n  \"transition\": { \"kind\": \"%s\", \"colour\": %d, \"time\": %d }", st_trans_ids[m->trans], m->trans_colour, m->trans_time);
    if (m->nback) {
        sb_add(&b, ",\n  \"backgrounds\": [");
        for (int k = 0; k < m->nback; k++) {
            const st_back *q = &m->back[k];
            sb_add(&b, "%s\n    { \"sprite\": %d, \"at\": [%d, %d], \"move\": [%d, %d], \"drift\": [%d, %d], \"repeat\": [%s, %s], \"front\": %s }", k ? "," : "", q->sprite,
                   q->x, q->y, q->move_x, q->move_y, q->drift_x, q->drift_y, q->rep_x ? "true" : "false", q->rep_y ? "true" : "false", q->front ? "true" : "false");
        }
        sb_add(&b, "\n  ]");
    }
    if (m->narea) {
        sb_add(&b, ",\n  \"areas\": [");
        for (int k = 0; k < m->narea; k++) {
            sb_add(&b, "%s\n    { \"name\": ", k ? "," : "");
            sb_str(&b, m->area[k].name);
            sb_add(&b, ", \"at\": [%d, %d], \"size\": [%d, %d] }", m->area[k].x, m->area[k].y, m->area[k].w, m->area[k].h);
        }
        sb_add(&b, "\n  ]");
    }
    if (m->weather[0]) { sb_add(&b, ",\n  \"particles\": "); sb_str(&b, m->weather); }
    if (m->script[0]) { sb_add(&b, ",\n  \"script\": "); sb_str(&b, m->script); }
    sb_add(&b, ",\n  \"layers\": {");
    for (int l = 0; l < (m->w3 ? 0 : ST_LAYERS); l++) {   /* (a 3D map has no tiles) */
        sb_add(&b, "%s\n    \"%s\": [", l ? "," : "", st_layer_names[l]);
        for (int y = 0; y < m->h; y++) {
            sb_add(&b, "%s\n      \"", y ? "," : "");
            for (int x = 0; x < m->w; x++) sb_add(&b, "%s%u", x ? "," : "", (unsigned)m->cells[l][(size_t)y * (size_t)m->w + (size_t)x]);
            sb_add(&b, "\"");
        }
        sb_add(&b, "\n    ]");
    }
    sb_add(&b, "\n  },\n  \"objects\": [");
    for (int k = 0; k < m->ninst; k++) sb_add(&b, "%s[%d, %d, %d]", k ? ", " : "", m->inst[k].type, m->inst[k].x, m->inst[k].y);
    sb_add(&b, "]");
    if (m->w3) {   /* a 3D map */
        char *wj = st_world_json(m->w3);
        if (!wj) b.bad = true;
        else sb_add(&b, ",\n  \"world\": %s", wj);
        free(wj);
    }
    sb_add(&b, "\n}\n");
    if (b.bad) { free(b.s); set_err(err, errlen, "out of memory"); return false; }
    snprintf(path, sizeof path, "%s/maps/%s.json", dir, file);
    bool ok = write_file(path, b.s, b.n, err, errlen);
    free(b.s);
    return ok;
}

/* removes files in dir/sub with the given extensions that are not in the project any more */
static void clean_dir(const st_project *p, const char *dir, const char *sub, name_fn name_of, int count, const char *fallback) {
    char path[1100];
    snprintf(path, sizeof path, "%s/%s", dir, sub);
    DIR *d = opendir(path);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        const char *dot = strrchr(e->d_name, '.');
        if (!dot || (strcmp(dot, ".json") && strcmp(dot, ".png") && strcmp(dot, ".lua") && strcmp(dot, ".obj") && strcmp(dot, ".tmp"))) continue;
        bool keep = false;
        for (int i = 0; i < count && !keep; i++) {
            char file[48];
            file_for(name_of, p, i, fallback, file, sizeof file);
            keep = (size_t)(dot - e->d_name) == strlen(file) && !strncmp(e->d_name, file, strlen(file));
        }
        if (!keep) {
            char victim[1400];
            snprintf(victim, sizeof victim, "%s/%s", path, e->d_name);
            remove(victim);
        }
    }
    closedir(d);
}

static bool save_files(const st_project *p, const char *dir, char *err, int errlen) {
    char path[1100];
    static const char *const subs[5] = { "sprites", "tilesets", "maps", "scripts", "songs" };
    for (int k = 0; k < (p->nsong ? 5 : 4); k++) {   /* songs/ only for a project that has songs */
        snprintf(path, sizeof path, "%s/%s", dir, subs[k]);
        if (!kb_platform_mkdirs(path)) { set_err(err, errlen, "cannot create %s", path); return false; }
    }
    sbuf b = { 0 };
    sb_add(&b, "{\n  \"format\": \"kirabako-studio-project\",\n  \"format_version\": 1,\n  \"name\": ");
    sb_str(&b, p->name);
    sb_add(&b, ",\n  \"id\": ");
    sb_str(&b, p->id);
    sb_add(&b, ",\n  \"developer\": ");
    sb_str(&b, p->developer);
    sb_add(&b, ",\n  \"version\": ");
    sb_str(&b, p->version);
    sb_add(&b, ",\n  \"description\": ");
    sb_str(&b, p->description);
    sb_add(&b, ",\n  \"type\": \"%s\"", st_kind_ids[p->kind >= 0 && p->kind < ST_KIND_COUNT ? p->kind : 0]);
    if (p->has_icon) {   /* 16 rows: . see-through, 0-4 the palette's slots */
        sb_add(&b, ",\n  \"icon\": { \"palette\": %d, \"rows\": [", p->icon_pal);
        for (int y = 0; y < ST_ICON; y++) {
            char row[ST_ICON + 1];
            for (int x = 0; x < ST_ICON; x++) {
                uint8_t v = p->icon[y * ST_ICON + x];
                row[x] = v < 5 ? (char)('0' + v) : '.';
            }
            row[ST_ICON] = 0;
            sb_add(&b, "%s\n    \"%s\"", y ? "," : "", row);
        }
        sb_add(&b, " ] }");
    }
    sb_add(&b, ",\n  \"defaults\": { \"sprite\": [%d, %d], \"tile\": %d, \"map\": [%d, %d] }",
           p->def_spr_w, p->def_spr_h, p->def_tile, p->def_map_w, p->def_map_h);
    sb_add(&b, ",\n  \"palettes\": [");
    for (int i = 0; i < p->npal; i++) {
        sb_add(&b, "%s\n    { \"name\": ", i ? "," : "");
        sb_str(&b, p->pal[i].name);
        sb_add(&b, ", \"colors\": [");
        for (int k = 0; k < 5; k++) sb_add(&b, "%s\"#%06x\"", k ? ", " : "", (unsigned)(p->pal[i].c[k] & 0xFFFFFF));
        sb_add(&b, "] }");
    }
    sb_add(&b, "\n  ],\n  \"sprites\": [");
    for (int i = 0; i < p->nspr; i++) {
        char file[48];
        st_sprite_file_name(p, i, file, sizeof file);
        sb_add(&b, "%s\"%s\"", i ? ", " : "", file);
    }
    sb_add(&b, "],\n  \"tilesets\": [");
    for (int i = 0; i < p->nts; i++) {
        char file[48];
        file_for(ts_name, p, i, "tiles", file, sizeof file);
        sb_add(&b, "%s\"%s\"", i ? ", " : "", file);
    }
    sb_add(&b, "],\n  \"scripts\": [");
    for (int i = 0; i < p->nscript; i++) {
        char file[48];
        file_for(script_name, p, i, "script", file, sizeof file);
        sb_add(&b, "%s{ \"name\": ", i ? ", " : "");
        sb_str(&b, p->script[i].name);
        sb_add(&b, ", \"file\": \"%s\" }", file);
    }
    sb_add(&b, "],\n  \"flags\": [");
    for (int i = 0; i < p->nflag; i++) {
        sb_add(&b, "%s\n    { \"name\": ", i ? "," : "");
        sb_str(&b, p->flag[i].name);
        sb_add(&b, ", \"script\": ");
        sb_str(&b, p->flag[i].script);
        sb_add(&b, " }");
    }
    sb_add(&b, "%s],\n  \"objects\": [", p->nflag ? "\n  " : "");
    for (int i = 0; i < p->nobj; i++) {
        const st_objtype *o = &p->obj[i];
        sb_add(&b, "%s\n    { \"name\": ", i ? "," : "");
        sb_str(&b, o->name);
        sb_add(&b, ", \"sprite\": %d, \"behaviour\": \"%s\", \"speed\": %d, \"jump\": %d, \"gravity\": %d, \"value\": %d, \"range\": %d, \"idle\": ",
               o->sprite, st_behaviour_ids[o->behaviour], o->speed, o->jump, o->gravity, o->value, o->range);
        sb_str(&b, o->anim_idle);
        sb_add(&b, ", \"move\": ");
        sb_str(&b, o->anim_move);
        sb_add(&b, ", \"script\": ");
        sb_str(&b, o->script);
        if (o->way) sb_add(&b, ", \"way\": %d", o->way);
        if (o->health > 1) sb_add(&b, ", \"health\": %d", o->health);
        sb_add(&b, " }");
    }
    sb_add(&b, "%s],\n", p->nobj ? "\n  " : "");
    save_extras(&b, p);
    sb_add(&b, "  \"maps\": [");
    for (int i = 0; i < p->nmap; i++) {
        char file[48];
        file_for(map_name, p, i, "map", file, sizeof file);
        sb_add(&b, "%s\"%s\"", i ? ", " : "", file);
    }
    sb_add(&b, "],\n  \"songs\": [");
    for (int i = 0; i < p->nsong; i++) {
        char file[48];
        file_for(song_name, p, i, "song", file, sizeof file);
        sb_add(&b, "%s\"%s\"", i ? ", " : "", file);
    }
    sb_add(&b, "]\n}\n");
    if (b.bad) { free(b.s); set_err(err, errlen, "out of memory"); return false; }
    for (int i = 0; i < p->nspr; i++)
        if (!save_sprite(p, i, dir, err, errlen)) { free(b.s); return false; }
    for (int i = 0; i < p->nts; i++)
        if (!save_tileset(p, i, dir, err, errlen)) { free(b.s); return false; }
    for (int i = 0; i < p->nmap; i++)
        if (!save_map(p, i, dir, err, errlen)) { free(b.s); return false; }
    for (int i = 0; i < p->nscript; i++) {
        char file[48];
        file_for(script_name, p, i, "script", file, sizeof file);
        snprintf(path, sizeof path, "%s/scripts/%s.lua", dir, file);
        if (!write_file(path, p->script[i].code, strlen(p->script[i].code), err, errlen)) { free(b.s); return false; }
    }
    if (p->nmodel) {
        snprintf(path, sizeof path, "%s/models", dir);
        if (!kb_platform_mkdirs(path)) { set_err(err, errlen, "cannot create %s", path); free(b.s); return false; }
    }
    for (int i = 0; i < p->nmodel; i++) {
        char file[48];
        file_for(model_name, p, i, "model", file, sizeof file);
        snprintf(path, sizeof path, "%s/models/%s.obj", dir, file);
        if (!write_file(path, p->model[i].obj, p->model[i].len, err, errlen)) { free(b.s); return false; }
    }
    for (int i = 0; i < p->nsong; i++) {
        char file[48];
        file_for(song_name, p, i, "song", file, sizeof file);
        snprintf(path, sizeof path, "%s/songs/%s.json", dir, file);
        char *json = st_song_json(p, &p->song[i]);
        bool wrote = json && write_file(path, json, strlen(json), err, errlen);
        if (!json) set_err(err, errlen, "out of memory");
        free(json);
        if (!wrote) { free(b.s); return false; }
    }
    snprintf(path, sizeof path, "%s/project.json", dir);
    bool ok = write_file(path, b.s, b.n, err, errlen);
    free(b.s);
    return ok;
}

bool st_project_save(const st_project *p, const char *dir, char *err, int errlen) {
    saving.on = true;
    bool ok = save_files(p, dir, err, errlen) && saving_commit(err, errlen);
    saving_end();
    if (!ok) return false;
    /* files of sprites, tile sets and maps no longer in the project (deleted or renamed) */
    clean_dir(p, dir, "sprites", spr_name, p->nspr, "sprite");
    clean_dir(p, dir, "tilesets", ts_name, p->nts, "tiles");
    clean_dir(p, dir, "maps", map_name, p->nmap, "map");
    clean_dir(p, dir, "scripts", script_name, p->nscript, "script");
    clean_dir(p, dir, "songs", song_name, p->nsong, "song");
    clean_dir(p, dir, "models", model_name, p->nmodel, "model");
    return true;
}

static bool valid_file_name(const char *s) {
    size_t n = strlen(s);
    if (n == 0 || n > 40) return false;
    for (; *s; s++)
        if (!(islower((unsigned char)*s) || isdigit((unsigned char)*s) || *s == '-' || *s == '_')) return false;
    return true;
}

static bool parse_hex(const char *s, uint32_t *out) {
    if (!s || s[0] != '#' || strlen(s) != 7) return false;
    uint32_t v = 0;
    for (int i = 1; i < 7; i++) {
        int c = tolower((unsigned char)s[i]);
        if (!isxdigit(c)) return false;
        v = v * 16 + (uint32_t)(isdigit(c) ? c - '0' : c - 'a' + 10);
    }
    *out = v;
    return true;
}

static int jint(const kb_json *v, int fallback, int lo, int hi) {
    double d = kb_json_number(v, fallback);
    if (d != d) d = fallback;
    if (d < lo) d = lo;
    if (d > hi) d = hi;
    return (int)d;
}

static bool load_sprite(st_project *p, const char *dir, const char *file, char *err, int errlen) {
    char path[1100];
    size_t len = 0;
    snprintf(path, sizeof path, "%s/sprites/%s.json", dir, file);
    char *text = read_file(path, &len);
    if (!text) { set_err(err, errlen, "missing sprites/%s.json", file); return false; }
    kb_json_doc doc;
    bool ok = parse_json(text, len, &doc);
    free(text);
    if (!ok || !doc.root || doc.root->type != KB_JSON_OBJECT) {
        set_err(err, errlen, "sprites/%s.json: %s", file, ok ? "not an object" : doc.error);
        kb_json_free(&doc);
        return false;
    }
    const kb_json *r = doc.root;
    int w = jint(kb_json_get(r, "width"), 0, 0, 100000), h = jint(kb_json_get(r, "height"), 0, 0, 100000);
    int nf = jint(kb_json_get(r, "frames"), 0, 0, 100000);
    if (w < 1 || h < 1 || w > ST_SPRITE_MAX || h > ST_SPRITE_MAX || nf < 1 || nf > st_sprite_max_frames(w, h) || p->nspr >= ST_MAX_SPRITES) {
        set_err(err, errlen, "sprites/%s.json: size or frame count out of range", file);
        kb_json_free(&doc);
        return false;
    }
    st_sprite *s = &p->spr[p->nspr];
    memset(s, 0, sizeof *s);
    copy_str(s->name, sizeof s->name, kb_json_string(kb_json_get(r, "name"), file));
    s->w = w;
    s->h = h;
    s->nframes = nf;
    const kb_json *o = kb_json_get(r, "origin"), *hb = kb_json_get(r, "hitbox");
    s->ox = jint(kb_json_at(o, 0), w / 2, -ST_SPRITE_MAX, 2 * ST_SPRITE_MAX);
    s->oy = jint(kb_json_at(o, 1), h - 1, -ST_SPRITE_MAX, 2 * ST_SPRITE_MAX);
    s->hx = jint(kb_json_at(hb, 0), 0, -ST_SPRITE_MAX, 2 * ST_SPRITE_MAX);
    s->hy = jint(kb_json_at(hb, 1), 0, -ST_SPRITE_MAX, 2 * ST_SPRITE_MAX);
    s->hw = jint(kb_json_at(hb, 2), w, 0, 2 * ST_SPRITE_MAX);
    s->hh = jint(kb_json_at(hb, 3), h, 0, 2 * ST_SPRITE_MAX);
    s->pal = jint(kb_json_get(r, "palette"), 0, 0, p->npal - 1);   /* palettes are loaded first */
    const kb_json *anims = kb_json_get(r, "animations");
    for (size_t k = 0; anims && anims->type == KB_JSON_ARRAY && k < anims->length && s->nanims < ST_MAX_ANIMS; k++) {
        const kb_json *a = kb_json_at(anims, k);
        if (!a || a->type != KB_JSON_OBJECT) continue;
        st_anim *m = &s->anims[s->nanims++];
        copy_str(m->name, sizeof m->name, kb_json_string(kb_json_get(a, "name"), "anim"));
        m->first = jint(kb_json_get(a, "first"), 0, 0, nf - 1);
        m->count = jint(kb_json_get(a, "count"), 1, 1, nf - m->first);
        m->fps = jint(kb_json_get(a, "fps"), 8, 1, 60);
        m->loop = kb_json_bool(kb_json_get(a, "loop"), true);
    }
    kb_json_free(&doc);
    /* pixels */
    snprintf(path, sizeof path, "%s/sprites/%s.png", dir, file);
    char *png = read_file(path, &len);
    if (!png) { set_err(err, errlen, "missing sprites/%s.png", file); return false; }
    uint32_t *argb = NULL;
    uint8_t *idx = NULL;
    int pw = 0, ph = 0;
    char perr[96];
    ok = kb_png_decode((const uint8_t *)png, len, &argb, &idx, &pw, &ph, perr, sizeof perr);
    free(png);
    int cols = st_sheet_cols(w, nf, nf);
    if (!ok || pw != w * cols || ph != h * ((nf + cols - 1) / cols)) {
        set_err(err, errlen, "sprites/%s.png: %s", file, ok ? "size does not match the sprite" : perr);
        free(argb);
        free(idx);
        return false;
    }
    s->px = malloc((size_t)w * (size_t)h * (size_t)nf);
    if (!s->px) { free(argb); free(idx); set_err(err, errlen, "out of memory"); return false; }
    for (int f = 0; f < nf; f++)
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                size_t src = (size_t)((f / cols) * h + y) * (size_t)pw + (size_t)((f % cols) * w + x);
                uint8_t v;
                if (idx) v = idx[src] < 5 ? idx[src] : ST_CLEAR;   /* a PNG from the Studio */
                else v = kb_image_index_for(argb[src]);           /* edited elsewhere as full colour */
                if (v > 4) v = ST_CLEAR;
                s->px[((size_t)f * (size_t)h + (size_t)y) * (size_t)w + (size_t)x] = v;
            }
    free(argb);
    free(idx);
    p->nspr++;
    return true;
}

static kb_json_doc *open_json(const char *path, const char *shown, kb_json_doc *doc, char *err, int errlen) {
    size_t len = 0;
    char *text = read_file(path, &len);
    struct stat st;
    bool there = !text && stat(path, &st) == 0;
    if (!text) { set_err(err, errlen, there ? "cannot read %s" : "missing %s", shown); return NULL; }
    bool ok = parse_json(text, len, doc);
    free(text);
    if (!ok || !doc->root || doc->root->type != KB_JSON_OBJECT) {
        set_err(err, errlen, "%s: %s", shown, ok ? "not an object" : doc->error);
        kb_json_free(doc);
        return NULL;
    }
    return doc;
}

/* "1,0,3,..." → exactly n numbers each 0..max; false otherwise */
static bool parse_row(const char *s, int n, int max, uint16_t *out8, uint8_t *out_u8) {
    for (int i = 0; i < n; i++) {
        if (!isdigit((unsigned char)*s)) return false;
        long v = 0;
        while (isdigit((unsigned char)*s)) { v = v * 10 + (*s++ - '0'); if (v > 100000) return false; }
        if (v > max) return false;
        if (out8) out8[i] = (uint16_t)v;
        if (out_u8) out_u8[i] = (uint8_t)v;
        if (i < n - 1) { if (*s != ',') return false; s++; }
    }
    return *s == 0;
}

static bool load_tileset(st_project *p, const char *dir, const char *file, char *err, int errlen) {
    char path[1100], shown[80];
    snprintf(path, sizeof path, "%s/tilesets/%s.json", dir, file);
    snprintf(shown, sizeof shown, "tilesets/%s.json", file);
    kb_json_doc doc;
    if (!open_json(path, shown, &doc, err, errlen)) return false;
    const kb_json *r = doc.root;
    int size = jint(kb_json_get(r, "tile_size"), 0, 0, 1000), n = jint(kb_json_get(r, "tiles"), 0, 0, 100000);
    if (size < ST_TILE_MIN || size > ST_TILE_MAX || n < 1 || n > st_tileset_capacity(size) || p->nts >= ST_MAX_TILESETS) {
        set_err(err, errlen, "%s: tiles must be %d to %d pixels and there must be 1 to %d of them", shown, ST_TILE_MIN, ST_TILE_MAX,
                st_tileset_capacity(size > 0 ? size : 1));
        kb_json_free(&doc);
        return false;
    }
    st_tileset *t = &p->ts[p->nts];
    memset(t, 0, sizeof *t);
    copy_str(t->name, sizeof t->name, kb_json_string(kb_json_get(r, "name"), file));
    t->size = size;
    t->ntiles = n;
    t->pal = jint(kb_json_get(r, "palette"), 0, 0, p->npal - 1);
    const kb_json *old = kb_json_get(r, "collision");
    if (old && !kb_json_get(r, "solid")) {
        /* a tile set from the first version of stage 2: one collision type per tile becomes solid + a flag */
        uint8_t coll[ST_MAX_TILES];
        if (!parse_row(kb_json_string(old, ""), n, 5, NULL, coll)) {
            set_err(err, errlen, "%s: \"collision\" needs %d numbers 0 to 5", shown, n);
            kb_json_free(&doc);
            return false;
        }
        static const int as_flag[6] = { -1, -1, 0, 1, 3, 2 };   /* none solid one-way ladder hazard water */
        for (int k = 0; k < n; k++) {
            t->solid[k] = coll[k] == 1 || coll[k] == 2;
            if (as_flag[coll[k]] >= 0) t->flags[k] = 1u << as_flag[coll[k]];
        }
    } else {
        if (!parse_row(kb_json_string(kb_json_get(r, "solid"), ""), n, 1, NULL, t->solid)) {
            set_err(err, errlen, "%s: \"solid\" needs %d numbers, 0 or 1", shown, n);
            kb_json_free(&doc);
            return false;
        }
        const kb_json *fl = kb_json_get(r, "flags");
        for (const kb_json *e = fl && fl->type == KB_JSON_OBJECT ? fl->child : NULL; e; e = e->next) {
            char *end = NULL;
            long k = strtol(e->key ? e->key : "", &end, 10);
            if (!e->key || !*e->key || *end || k < 0 || k >= n || e->type != KB_JSON_ARRAY) {
                set_err(err, errlen, "%s: \"flags\" has an entry for tile \"%s\", which does not exist", shown, e->key ? e->key : "");
                kb_json_free(&doc);
                return false;
            }
            for (const kb_json *f = e->child; f; f = f->next) {
                int bit = st_flag_bit(p, kb_json_string(f, ""));
                if (bit < 0) {
                    set_err(err, errlen, "%s: tile %ld has the flag \"%s\", which the project does not define", shown, k, kb_json_string(f, ""));
                    kb_json_free(&doc);
                    return false;
                }
                t->flags[k] |= 1u << bit;
            }
        }
    }
    const kb_json *autos = kb_json_get(r, "autotiles");
    for (size_t k = 0; autos && autos->type == KB_JSON_ARRAY && k < autos->length && t->nautos < ST_MAX_AUTOS; k++) {
        const kb_json *e = kb_json_at(autos, k);
        bool wide = e && e->type == KB_JSON_OBJECT;
        int f = jint(wide ? kb_json_get(e, "first") : e, -1, -1, 100000), w = wide ? jint(kb_json_get(e, "tiles"), 0, 0, 1000) : 16;
        if (f < 0 || (w != 16 && w != 47) || f + w > n) { set_err(err, errlen, "%s: auto-tile set at %d does not fit", shown, f); kb_json_free(&doc); return false; }
        t->auto_n[t->nautos] = w;
        t->autos[t->nautos++] = f;
    }
    const kb_json *an = kb_json_get(r, "animated");
    for (size_t k = 0; an && an->type == KB_JSON_ARRAY && k < an->length && t->nanims < ST_MAX_TANIMS; k++) {
        const kb_json *e = kb_json_at(an, k), *fr = kb_json_get(e, "frames");
        st_tanim *a = &t->anim[t->nanims];
        a->width = jint(kb_json_get(e, "width"), 1, 0, 1000);
        a->fps = jint(kb_json_get(e, "fps"), 6, 1, 30);
        a->nframes = fr && fr->type == KB_JSON_ARRAY && fr->length <= ST_TANIM_FRAMES ? (int)fr->length : 0;
        bool good = a->nframes >= 2 && (a->width == 1 || a->width == 16 || a->width == 47);
        for (int f = 0; good && f < a->nframes; f++) {
            a->frame[f] = jint(kb_json_at(fr, (size_t)f), -1, -1, 100000);
            good = a->frame[f] >= 0 && a->frame[f] + a->width <= n;
        }
        if (!good) { set_err(err, errlen, "%s: animated tile %d needs 2 to %d frames that are tiles of the set", shown, (int)k + 1, ST_TANIM_FRAMES); kb_json_free(&doc); return false; }
        t->nanims++;
    }
    kb_json_free(&doc);
    size_t len = 0;
    snprintf(path, sizeof path, "%s/tilesets/%s.png", dir, file);
    char *png = read_file(path, &len);
    if (!png) { set_err(err, errlen, "missing tilesets/%s.png", file); return false; }
    uint32_t *argb = NULL;
    uint8_t *idx = NULL;
    int pw = 0, ph = 0;
    char perr[96];
    bool ok = kb_png_decode((const uint8_t *)png, len, &argb, &idx, &pw, &ph, perr, sizeof perr);
    free(png);
    int cols = st_sheet_cols(size, 16, 16);
    if (!ok || pw != cols * size || ph != (n + cols - 1) / cols * size) {
        set_err(err, errlen, "tilesets/%s.png: %s", file, ok ? "size does not match the tile count" : perr);
        free(argb); free(idx);
        return false;
    }
    t->px = malloc((size_t)n * (size_t)size * (size_t)size);
    if (!t->px) { free(argb); free(idx); set_err(err, errlen, "out of memory"); return false; }
    for (int k = 0; k < n; k++)
        for (int y = 0; y < size; y++)
            for (int x = 0; x < size; x++) {
                size_t src = (size_t)((k / cols) * size + y) * (size_t)pw + (size_t)((k % cols) * size + x);
                uint8_t v = idx ? (idx[src] < 5 ? idx[src] : ST_CLEAR) : kb_image_index_for(argb[src]);
                t->px[((size_t)k * (size_t)size + (size_t)y) * (size_t)size + (size_t)x] = v > 4 ? ST_CLEAR : v;
            }
    free(argb);
    free(idx);
    p->nts++;
    return true;
}

static bool load_map(st_project *p, const char *dir, const char *file, char *err, int errlen) {
    char path[1100], shown[80];
    snprintf(path, sizeof path, "%s/maps/%s.json", dir, file);
    snprintf(shown, sizeof shown, "maps/%s.json", file);
    kb_json_doc doc;
    if (!open_json(path, shown, &doc, err, errlen)) return false;
    const kb_json *r = doc.root;
    int w = jint(kb_json_get(r, "width"), 0, 0, 100000), h = jint(kb_json_get(r, "height"), 0, 0, 100000);
    int tsi = jint(kb_json_get(r, "tileset"), 0, 0, 100000);
    if (w < 1 || h < 1 || w > ST_MAP_MAX || h > ST_MAP_MAX || p->nmap >= ST_MAX_MAPS) {
        set_err(err, errlen, "%s: a map is 1 to %d cells on each side", shown, ST_MAP_MAX);
        kb_json_free(&doc);
        return false;
    }
    if (p->nts > 0 ? tsi >= p->nts : tsi != 0) { set_err(err, errlen, "%s: there is no tile set %d", shown, tsi); kb_json_free(&doc); return false; }
    int maxcell = p->nts > 0 ? p->ts[tsi].ntiles : 0;
    int k = st_project_add_map(p, kb_json_string(kb_json_get(r, "name"), file), w, h, tsi);
    if (k < 0) { set_err(err, errlen, "out of memory"); kb_json_free(&doc); return false; }
    st_map *m = &p->map[k];
    m->pal = jint(kb_json_get(r, "palette"), 0, 0, p->npal - 1);
    m->bg = jint(kb_json_get(r, "background"), 0, 0, 4);
    copy_str(m->music, sizeof m->music, kb_json_string(kb_json_get(r, "music"), ""));
    m->show_name = kb_json_bool(kb_json_get(r, "show_name"), false);
    copy_str(m->script, sizeof m->script, kb_json_string(kb_json_get(r, "script"), ""));
    const kb_json *tr = kb_json_get(r, "transition");
    if (tr) {
        int kind = find_id(st_trans_ids, ST_TRANS_COUNT, kb_json_string(kb_json_get(tr, "kind"), "none"));
        m->trans = kind < 0 ? ST_TRANS_NONE : kind;
        m->trans_colour = jint(kb_json_get(tr, "colour"), 0, 0, 4);
        m->trans_time = jint(kb_json_get(tr, "time"), 4, 1, 30);
    }
    copy_str(m->weather, sizeof m->weather, kb_json_string(kb_json_get(r, "particles"), ""));
    const kb_json *ar = kb_json_get(r, "areas");
    for (size_t i = 0; ar && ar->type == KB_JSON_ARRAY && i < ar->length && m->narea < ST_MAX_AREAS; i++) {
        const kb_json *e = kb_json_at(ar, i), *at = kb_json_get(e, "at"), *sz = kb_json_get(e, "size");
        st_area *q = &m->area[m->narea++];
        copy_str(q->name, sizeof q->name, kb_json_string(kb_json_get(e, "name"), "area"));
        q->x = jint(kb_json_at(at, 0), 0, 0, ST_MAP_MAX - 1);
        q->y = jint(kb_json_at(at, 1), 0, 0, ST_MAP_MAX - 1);
        q->w = jint(kb_json_at(sz, 0), 1, 1, ST_MAP_MAX);
        q->h = jint(kb_json_at(sz, 1), 1, 1, ST_MAP_MAX);
    }
    const kb_json *bk = kb_json_get(r, "backgrounds");
    for (size_t i = 0; bk && bk->type == KB_JSON_ARRAY && i < bk->length && m->nback < ST_MAX_BACKS; i++) {
        const kb_json *e = kb_json_at(bk, i), *at = kb_json_get(e, "at"), *mv = kb_json_get(e, "move"), *dr = kb_json_get(e, "drift"), *rp = kb_json_get(e, "repeat");
        int sp = jint(kb_json_get(e, "sprite"), -1, -1, 100000);
        if (sp >= p->nspr) { set_err(err, errlen, "%s: background %d uses sprite %d, which does not exist", shown, (int)i + 1, sp); kb_json_free(&doc); return false; }
        st_back *q = &m->back[m->nback++];
        q->sprite = sp;
        q->x = jint(kb_json_at(at, 0), 0, -4096, 4096);
        q->y = jint(kb_json_at(at, 1), 0, -4096, 4096);
        q->move_x = jint(kb_json_at(mv, 0), 50, 0, 200);
        q->move_y = jint(kb_json_at(mv, 1), 0, 0, 200);
        q->drift_x = jint(kb_json_at(dr, 0), 0, -240, 240);
        q->drift_y = jint(kb_json_at(dr, 1), 0, -240, 240);
        q->rep_x = kb_json_bool(kb_json_at(rp, 0), true);
        q->rep_y = kb_json_bool(kb_json_at(rp, 1), false);
        q->front = kb_json_bool(kb_json_get(e, "front"), false);
    }
    const kb_json *layers = kb_json_get(r, "layers");
    for (int l = 0; l < ST_LAYERS; l++) {
        const kb_json *rows = kb_json_get(layers, st_layer_names[l]);
        if (!rows) continue;   /* a missing layer is empty */
        bool good = rows->type == KB_JSON_ARRAY && rows->length == (size_t)h;
        for (int y = 0; good && y < h; y++)
            good = parse_row(kb_json_string(kb_json_at(rows, (size_t)y), ""), w, maxcell, m->cells[l] + (size_t)y * (size_t)w, NULL);
        if (!good) {
            set_err(err, errlen, "%s: layer \"%s\" needs %d rows of %d numbers 0 to %d", shown, st_layer_names[l], h, w, maxcell);
            kb_json_free(&doc);
            return false;   /* the caller frees the half-made project */
        }
    }
    const kb_json *objs = kb_json_get(r, "objects");
    for (size_t i = 0; objs && objs->type == KB_JSON_ARRAY && i < objs->length; i++) {
        const kb_json *e = kb_json_at(objs, i);
        int type = jint(kb_json_at(e, 0), -1, -1, 100000), x = jint(kb_json_at(e, 1), 0, -100000, 100000), y = jint(kb_json_at(e, 2), 0, -100000, 100000);
        bool good = e && e->type == KB_JSON_ARRAY && e->length == 3 && type >= 0 && type < p->nobj && x >= -4096 && y >= -4096 &&
                    x < m->w * 16 + 4096 && y < m->h * 16 + 4096 && st_map_add_instance(m, type, x, y) >= 0;
        if (!good) {
            set_err(err, errlen, "%s: placed object %d is not [type, x, y] with a known type and a position on the map", shown, (int)i + 1);
            kb_json_free(&doc);
            return false;
        }
    }
    const kb_json *world = kb_json_get(r, "world");
    if (world) {
        char e2[200];
        m->w3 = st_world_read(world, p->nmat3, p->nmodel, e2, sizeof e2);
        if (!m->w3) { set_err(err, errlen, "%s: %s", shown, e2); kb_json_free(&doc); return false; }
    }
    kb_json_free(&doc);
    return true;
}

/* the title and end screens, variables and events (all optional in project.json) */
static void save_card(sbuf *b, const char *key, const st_card *c) {
    sb_add(b, "  \"%s\": { \"on\": %s, \"title\": ", key, c->on ? "true" : "false");
    sb_str(b, c->title);
    sb_add(b, ", \"line\": ");
    sb_str(b, c->line);
    sb_add(b, ", \"prompt\": ");
    sb_str(b, c->prompt);
    sb_add(b, ",\n    \"sprite\": %d, \"anim\": ", c->sprite);
    sb_str(b, c->anim);
    sb_add(b, ", \"scale\": %d, \"size\": %d, \"palette\": %d, \"background\": %d, \"ink\": %d, \"score\": %s, \"music\": ",
           c->scale, c->size, c->pal, c->bg, c->ink, c->score ? "true" : "false");
    sb_str(b, c->music);
    if (c->trans) sb_add(b, ",\n    \"transition\": { \"kind\": \"%s\", \"colour\": %d, \"time\": %d }", st_trans_ids[c->trans], c->trans_colour, c->trans_time);
    if (c->scores) sb_add(b, ",\n    \"best_scores\": true");
    sb_add(b, " },\n");
}

static void save_sounds(sbuf *b, const st_project *p) {
    sb_add(b, "  \"sfx\": [");
    for (int i = 0; i < p->nsfx; i++) {
        const st_sfx *s = &p->sfx[i];
        sb_add(b, "%s\n    { \"name\": ", i ? "," : "");
        sb_str(b, s->name);
        sb_add(b, ", \"wave\": \"%s\", \"freq\": [%d, %d], \"envelope\": [%d, %d, %d], \"duty\": %d, \"vibrato\": [%d, %d], \"arp\": [%d, %d], \"volume\": %d }",
               st_wave_ids[s->wave], s->freq, s->freq_end, s->attack, s->hold, s->decay, s->duty, s->vib_depth, s->vib_speed, s->arp, s->arp_time, s->volume);
    }
    sb_add(b, "%s],\n  \"audio\": [", p->nsfx ? "\n  " : "");
    for (int i = 0; i < p->naudio; i++) {
        sb_add(b, "%s\n    { \"name\": ", i ? "," : "");
        sb_str(b, p->audio[i].name);
        const st_audio *au = &p->audio[i];
        sb_add(b, ", \"file\": \"%s\", \"frames\": %d", au->file, au->frames);
        if (au->trim_start || au->trim_end) sb_add(b, ", \"trim\": [%d, %d]", au->trim_start, au->trim_end);
        if (au->loop_start || au->loop_end) sb_add(b, ", \"loop\": [%d, %d]", au->loop_start, au->loop_end);
        if (au->root != 60) sb_add(b, ", \"root\": %d", au->root);
        if (au->compact) sb_add(b, ", \"compact\": true");
        sb_add(b, " }");
    }
    sb_add(b, "%s],\n  \"tunes\": [", p->naudio ? "\n  " : "");
    for (int i = 0; i < p->ntune; i++) {
        const st_tune *t = &p->tune[i];
        sb_add(b, "%s\n    { \"name\": ", i ? "," : "");
        sb_str(b, t->name);
        sb_add(b, ", \"bpm\": %d, \"steps\": %d, \"channels\": [", t->bpm, t->steps);
        for (int c = 0; c < ST_TUNE_CHANNELS; c++) {
            sb_add(b, "%s\n      { \"wave\": \"%s\", \"volume\": %d, \"decay\": %d, \"notes\": \"", c ? "," : "", st_wave_ids[t->wave[c]], t->volume[c], t->decay[c]);
            for (int k = 0; k < t->steps; k++) sb_add(b, "%s%d", k ? "," : "", t->note[c][k]);
            sb_add(b, "\"");
            bool any = false;   /* effects only when there are some: "step:effect,..." */
            for (int k = 0; k < t->steps; k++) {
                if (t->fx[c][k] == ST_FX_NONE || t->fx[c][k] >= ST_FX_COUNT) continue;
                sb_add(b, "%s%d:%s", any ? "," : ", \"effects\": \"", k, st_fx_ids[t->fx[c][k]]);
                any = true;
            }
            sb_add(b, "%s }", any ? "\"" : "");
        }
        sb_add(b, "\n    ] }");
    }
    sb_add(b, "%s],\n", p->ntune ? "\n  " : "");
}

static void save_options(sbuf *b, const st_project *p) {
    const st_options *o = &p->opt;
#define YN(x) ((x) ? "true" : "false")
    sb_add(b, "  \"player_settings\": { \"on\": %s, \"controls\": %s, \"contrast\": %s, \"speed\": %s, \"calm\": %s, \"text\": %s, "
              "\"contrast_palette\": %d,\n    \"buttons\": {", YN(o->on), YN(o->controls), YN(o->contrast), YN(o->speed), YN(o->calm),
           YN(o->text), o->contrast_pal);
    bool any = false;
    for (int i = 0; i < ST_PAD_COUNT; i++) {
        if (!o->does[i][0]) continue;
        sb_add(b, "%s \"%s\": ", any ? "," : "", st_pad_ids[i]);
        sb_str(b, o->does[i]);
        any = true;
    }
    sb_add(b, " } },\n  \"language\": ");
    sb_str(b, p->lang_name);
    sb_add(b, ",\n  \"ask_language\": %s,\n  \"translations\": [", YN(p->lang_ask));
    for (int i = 0; i < p->nlang; i++) {
        sb_add(b, "%s\n    { \"name\": ", i ? "," : "");
        sb_str(b, p->lang[i].name);
        sb_add(b, ", \"texts\": [");
        for (int k = 0; k < p->lang[i].n; k++) {
            sb_add(b, "%s\n      [", k ? "," : "");
            sb_str(b, p->lang[i].tr[k].src);
            sb_add(b, ", ");
            sb_str(b, p->lang[i].tr[k].text);
            sb_add(b, "]");
        }
        sb_add(b, " ] }");
    }
    sb_add(b, "%s],\n", p->nlang ? "\n  " : "");
#undef YN
}

static bool load_options(st_project *np, const kb_json *r, char *err, int errlen) {
    st_options *o = &np->opt;
    memset(o, 0, sizeof *o);
    o->contrast_pal = -1;
    const kb_json *j = kb_json_get(r, "player_settings");   /* (a project from before there were any: no Settings menu) */
    if (j && j->type == KB_JSON_OBJECT) {
        o->on = kb_json_bool(kb_json_get(j, "on"), false);
        o->controls = kb_json_bool(kb_json_get(j, "controls"), true);
        o->contrast = kb_json_bool(kb_json_get(j, "contrast"), true);
        o->speed = kb_json_bool(kb_json_get(j, "speed"), true);
        o->calm = kb_json_bool(kb_json_get(j, "calm"), true);
        o->text = kb_json_bool(kb_json_get(j, "text"), true);
        o->contrast_pal = jint(kb_json_get(j, "contrast_palette"), -1, -1, np->npal - 1);
        const kb_json *bt = kb_json_get(j, "buttons");
        for (int i = 0; i < ST_PAD_COUNT; i++) copy_str(o->does[i], sizeof o->does[i], kb_json_string(kb_json_get(bt, st_pad_ids[i]), ""));
    } else {
        o->controls = o->contrast = o->speed = o->calm = o->text = true;
    }
    copy_str(np->lang_name, sizeof np->lang_name, kb_json_string(kb_json_get(r, "language"), "English"));
    np->lang_ask = kb_json_bool(kb_json_get(r, "ask_language"), true);
    const kb_json *ls = kb_json_get(r, "translations");
    for (size_t i = 0; ls && ls->type == KB_JSON_ARRAY && i < ls->length; i++) {
        const kb_json *e = kb_json_at(ls, i);
        const char *nm = kb_json_string(kb_json_get(e, "name"), "");
        int k = st_project_add_lang(np, nm);
        if (k < 0) { set_err(err, errlen, "project.json: language \"%s\" has no name, is there twice, or there are more than %d", nm, ST_MAX_LANGS); return false; }
        const kb_json *ts = kb_json_get(e, "texts");
        for (size_t t = 0; ts && ts->type == KB_JSON_ARRAY && t < ts->length; t++) {
            const kb_json *pair = kb_json_at(ts, t);
            if (!st_lang_set(&np->lang[k], kb_json_string(kb_json_at(pair, 0), ""), kb_json_string(kb_json_at(pair, 1), ""))) {
                set_err(err, errlen, "project.json: language \"%s\" has more than %d texts", nm, ST_MAX_TR);
                return false;
            }
        }
    }
    return true;
}

static void save_talk(sbuf *b, const st_project *p) {
    const st_look *l = &p->look;
    sb_add(b, "  \"look\": { \"font\": \"%s\", \"box\": \"%s\", \"background\": %d, \"border\": %d, \"ink\": %d, \"highlight\": %d, "
              "\"speed\": %d, \"top\": %s, \"blip\": ", st_font_ids[l->font], st_box_ids[l->box], l->bg, l->border, l->ink, l->accent,
           l->speed, l->top ? "true" : "false");
    sb_str(b, l->blip);
    if (l->box_sprite >= 0) sb_add(b, ", \"box_sprite\": %d", l->box_sprite);
    sb_add(b, " },\n  \"menus\": { \"pause\": %s, \"lives\": %d, \"title_menu\": %s, \"saves\": %d, \"autosave\": %s,\n    \"title_items\": [",
           p->menus.pause ? "true" : "false", p->menus.lives, p->menus.title_menu ? "true" : "false", p->menus.saves,
           p->menus.autosave ? "true" : "false");
    for (int i = 0; i < p->menus.nitems; i++) {
        const st_title_item *it = &p->menus.item[i];
        sb_add(b, "%s\n      { \"text\": ", i ? "," : "");
        sb_str(b, it->text);
        sb_add(b, ", \"do\": \"%s\"", st_item_ids[it->kind]);
        if (it->ref[0]) { sb_add(b, ", \"ref\": "); sb_str(b, it->ref); }
        if (it->lua[0]) { sb_add(b, ", \"lua\": "); sb_str(b, it->lua); }
        sb_add(b, " }");
    }
    sb_add(b, " ] },\n  \"dialogues\": [");
    for (int i = 0; i < p->ndlg; i++) {
        const st_dialogue *d = &p->dlg[i];
        sb_add(b, "%s\n    { \"name\": ", i ? "," : "");
        sb_str(b, d->name);
        sb_add(b, ", \"lines\": [");
        for (int k = 0; k < d->nlines; k++) {
            sb_add(b, "%s\n      { \"who\": ", k ? "," : "");
            sb_str(b, d->line[k].who);
            sb_add(b, ", \"portrait\": %d, \"text\": ", d->line[k].portrait);
            sb_str(b, d->line[k].text);
            sb_add(b, " }");
        }
        sb_add(b, " ]");
        if (d->nchoices) {
            sb_add(b, ",\n      \"choices\": [");
            for (int k = 0; k < d->nchoices; k++) {
                const st_dlg_choice *c = &d->choice[k];
                sb_add(b, "%s\n        { \"text\": ", k ? "," : "");
                sb_str(b, c->text);
                sb_add(b, ", \"next\": ");
                sb_str(b, c->next);
                sb_add(b, ", \"var\": ");
                sb_str(b, c->var);
                sb_add(b, ", \"value\": %d }", c->value);
            }
            sb_add(b, " ]");
        }
        sb_add(b, " }");
    }
    sb_add(b, "%s],\n", p->ndlg ? "\n  " : "");
}

/* particle effects: only when there are some (older projects' files stay the same) */
static void save_pfx(sbuf *b, const st_project *p) {
    if (!p->npfx) return;
    sb_add(b, "  \"particles\": [");
    for (int i = 0; i < p->npfx; i++) {
        const st_pfx *f = &p->pfx[i];
        sb_add(b, "%s\n    { \"name\": ", i ? "," : "");
        sb_str(b, f->name);
        sb_add(b, ", \"kind\": \"%s\", \"count\": %d, \"rate\": %d, \"duration\": %d, \"angle\": %d, \"spread\": %d,\n      \"speed\": [%d, %d], "
                  "\"gravity\": %d, \"drag\": %d, \"life\": [%d, %d], \"size\": %d, \"jitter\": %d, \"colours\": [",
               st_pfx_kind_ids[f->kind], f->count, f->rate, f->duration, f->angle, f->spread, f->speed_min, f->speed_max, f->gravity, f->drag,
               f->life_min, f->life_max, f->size, f->jitter);
        for (int k = 0; k < f->ncolors; k++) sb_add(b, "%s%d", k ? ", " : "", f->colors[k]);
        sb_add(b, "]");
        if (f->sprite >= 0) sb_add(b, ", \"sprite\": %d", f->sprite);
        sb_add(b, " }");
    }
    sb_add(b, "\n  ],\n");
}

static bool load_pfx(st_project *np, const kb_json *r, char *err, int errlen) {
    const kb_json *arr = kb_json_get(r, "particles");
    for (size_t i = 0; arr && arr->type == KB_JSON_ARRAY && i < arr->length; i++) {
        const kb_json *e = kb_json_at(arr, i);
        const char *nm = kb_json_string(kb_json_get(e, "name"), "");
        int k = st_project_add_pfx(np, nm, 0);
        if (k < 0) { set_err(err, errlen, "project.json: particles \"%s\" have no name, a name already used, or there are more than %d", nm, ST_MAX_PFX); return false; }
        st_pfx *f = &np->pfx[k];
        int kind = find_id(st_pfx_kind_ids, ST_PFX_KIND_COUNT, kb_json_string(kb_json_get(e, "kind"), "burst"));
        f->kind = kind < 0 ? ST_PFX_BURST : kind;
        const kb_json *sp = kb_json_get(e, "speed"), *lf = kb_json_get(e, "life"), *cs = kb_json_get(e, "colours");
        f->count = jint(kb_json_get(e, "count"), f->count, 1, 500);
        f->rate = jint(kb_json_get(e, "rate"), f->rate, 1, 600);
        f->duration = jint(kb_json_get(e, "duration"), 0, 0, 6000);
        f->angle = jint(kb_json_get(e, "angle"), f->angle, -100000, 100000);
        f->spread = jint(kb_json_get(e, "spread"), f->spread, 0, 180);
        f->speed_min = jint(kb_json_at(sp, 0), f->speed_min, 0, 600);
        f->speed_max = jint(kb_json_at(sp, 1), f->speed_max, 0, 600);
        f->gravity = jint(kb_json_get(e, "gravity"), 0, -600, 600);
        f->drag = jint(kb_json_get(e, "drag"), 0, 0, 100);
        f->life_min = jint(kb_json_at(lf, 0), f->life_min, 1, 200);
        f->life_max = jint(kb_json_at(lf, 1), f->life_max, 1, 200);
        f->size = jint(kb_json_get(e, "size"), 1, 1, 8);
        f->jitter = jint(kb_json_get(e, "jitter"), 0, 0, 120);
        f->sprite = jint(kb_json_get(e, "sprite"), -1, -1, np->nspr - 1);
        size_t nc = cs && cs->type == KB_JSON_ARRAY ? cs->length : 0;
        if (nc < 1 || nc > 4) { set_err(err, errlen, "project.json: particles \"%s\" need 1 to 4 colours", nm); return false; }
        f->ncolors = (int)nc;
        for (size_t c = 0; c < nc; c++) f->colors[c] = (uint8_t)jint(kb_json_at(cs, c), 0, 0, 4);
        st_pfx_clamp(f);
    }
    return true;
}

/* the HUD: only when the project has its own */
static void save_hud(sbuf *b, const st_project *p) {
    if (!p->hud.custom) return;
    sb_add(b, "  \"hud\": [");
    for (int i = 0; i < p->hud.n; i++) {
        const st_hud *h = &p->hud.item[i];
        sb_add(b, "%s\n    { \"name\": ", i ? "," : "");
        sb_str(b, h->name);
        sb_add(b, ", \"kind\": \"%s\", \"x\": %d, \"y\": %d, \"w\": %d, \"h\": %d, \"text\": ", st_hud_kind_ids[h->kind], h->x, h->y, h->w, h->h);
        sb_str(b, h->text);
        sb_add(b, ",\n      \"value\": \"%s\", \"var\": ", st_hud_value_ids[h->value]);
        sb_str(b, h->var);
        sb_add(b, ", \"max\": %d, \"digits\": %d, \"clock\": %s, \"sprite\": %d, \"sprite2\": %d, \"spacing\": %d,\n"
                  "      \"ink\": %d, \"back\": %d, \"edge\": %d, \"game_font\": %s, \"scale\": %d, \"if\": ",
               h->max, h->digits, h->clock ? "true" : "false", h->sprite, h->sprite2, h->spacing, h->ink, h->back, h->edge,
               h->game_font ? "true" : "false", h->scale);
        sb_str(b, h->cond_var);
        sb_add(b, ", \"op\": \"%s\", \"is\": %d }", st_op_ids[h->cond_op], h->cond_val);
    }
    sb_add(b, "\n  ],\n");
}

static bool load_hud(st_project *np, const kb_json *r, char *err, int errlen) {
    const kb_json *arr = kb_json_get(r, "hud");
    if (!arr) return true;
    if (arr->type != KB_JSON_ARRAY) { set_err(err, errlen, "project.json: \"hud\" is not a list"); return false; }
    np->hud.custom = true;
    for (size_t i = 0; i < arr->length; i++) {
        if (np->hud.n >= ST_MAX_HUD) { set_err(err, errlen, "project.json: the HUD has more than %d items", ST_MAX_HUD); return false; }
        const kb_json *e = kb_json_at(arr, i);
        st_hud *h = &np->hud.item[np->hud.n];
        memset(h, 0, sizeof *h);
        copy_str(h->name, sizeof h->name, kb_json_string(kb_json_get(e, "name"), ""));
        int kind = find_id(st_hud_kind_ids, ST_HUD_KIND_COUNT, kb_json_string(kb_json_get(e, "kind"), "text"));
        if (kind < 0) { set_err(err, errlen, "project.json: HUD item \"%s\" is of an unknown kind", h->name); return false; }
        h->kind = kind;
        h->x = jint(kb_json_get(e, "x"), 4, -240, 480);
        h->y = jint(kb_json_get(e, "y"), 4, -240, 480);
        h->w = jint(kb_json_get(e, "w"), 60, 1, 240);
        h->h = jint(kb_json_get(e, "h"), 6, 1, 240);
        copy_str(h->text, sizeof h->text, kb_json_string(kb_json_get(e, "text"), ""));
        int v = find_id(st_hud_value_ids, ST_HV_COUNT, kb_json_string(kb_json_get(e, "value"), "score"));
        h->value = v < 0 ? ST_HV_SCORE : v;
        copy_str(h->var, sizeof h->var, kb_json_string(kb_json_get(e, "var"), ""));
        h->max = jint(kb_json_get(e, "max"), 3, 1, 9999);
        h->digits = jint(kb_json_get(e, "digits"), 0, 0, 9);
        h->clock = kb_json_bool(kb_json_get(e, "clock"), false);
        h->sprite = jint(kb_json_get(e, "sprite"), -1, -1, np->nspr - 1);
        h->sprite2 = jint(kb_json_get(e, "sprite2"), -1, -1, np->nspr - 1);
        h->spacing = jint(kb_json_get(e, "spacing"), 2, -16, 32);
        h->ink = jint(kb_json_get(e, "ink"), 4, -1, 4);
        h->back = jint(kb_json_get(e, "back"), -1, -1, 4);
        h->edge = jint(kb_json_get(e, "edge"), -1, -1, 4);
        h->game_font = kb_json_bool(kb_json_get(e, "game_font"), false);
        h->scale = jint(kb_json_get(e, "scale"), 1, 1, 4);
        copy_str(h->cond_var, sizeof h->cond_var, kb_json_string(kb_json_get(e, "if"), ""));
        int op = find_id(st_op_ids, ST_OP_COUNT, kb_json_string(kb_json_get(e, "op"), "="));
        h->cond_op = op < 0 ? ST_OP_EQ : op;
        h->cond_val = jint(kb_json_get(e, "is"), 0, -2147483647, 2147483647);
        if (!h->name[0]) snprintf(h->name, sizeof h->name, "item %d", np->hud.n + 1);
        np->hud.n++;
    }
    return true;
}

/* cutscenes: only when there are some */
static void save_keys(sbuf *b, const st_skey *k, int n) {
    sb_add(b, "[");
    for (int i = 0; i < n; i++) sb_add(b, "%s[%d, %d, %d%s]", i ? ", " : "", k[i].t, k[i].x, k[i].y, k[i].smooth ? ", 1" : "");
    sb_add(b, "]");
}

static void save_scenes(sbuf *b, const st_project *p) {
    if (!p->nscene) return;
    sb_add(b, "  \"cutscenes\": [");
    for (int i = 0; i < p->nscene; i++) {
        const st_scene *s = &p->scene[i];
        sb_add(b, "%s\n    { \"name\": ", i ? "," : "");
        sb_str(b, s->name);
        sb_add(b, ", \"map\": %d, \"length\": %d, \"bars\": %s, \"skip\": %s, \"hide_hud\": %s,\n      \"camera\": ", s->map, s->length,
               s->bars ? "true" : "false", s->skip ? "true" : "false", s->hide_hud ? "true" : "false");
        save_keys(b, s->cam, s->ncam);
        sb_add(b, ",\n      \"objects\": [");
        for (int a = 0; a < s->nact; a++) {
            sb_add(b, "%s{ \"object\": %d, \"keys\": ", a ? ", " : "", s->act[a].obj);
            save_keys(b, s->act[a].key, s->act[a].nkeys);
            sb_add(b, " }");
        }
        sb_add(b, "],\n      \"cues\": [");
        for (int c = 0; c < s->ncue; c++) {
            const st_cue *q = &s->cue[c];
            sb_add(b, "%s\n        { \"t\": %d, \"kind\": \"%s\", \"ref\": ", c ? "," : "", q->t, st_cue_ids[q->kind]);
            sb_str(b, q->ref);
            sb_add(b, ", \"text\": ");
            sb_str(b, q->text);
            sb_add(b, ", \"a\": %d, \"b\": %d }", q->a, q->b);
        }
        sb_add(b, "] }");
    }
    sb_add(b, "\n  ],\n");
}

/* a list of [t, x, y(, smooth)] keys */
static bool load_keys(const kb_json *arr, st_skey *k, int *n, const char *name, char *err, int errlen) {
    *n = 0;
    for (size_t i = 0; arr && arr->type == KB_JSON_ARRAY && i < arr->length; i++) {
        if (*n >= ST_SCENE_KEYS) { set_err(err, errlen, "project.json: cutscene \"%s\" has more than %d keys in a row", name, ST_SCENE_KEYS); return false; }
        const kb_json *e = kb_json_at(arr, i);
        k[*n].t = jint(kb_json_at(e, 0), 0, 0, 100000);
        k[*n].x = jint(kb_json_at(e, 1), 0, -100000, 100000);
        k[*n].y = jint(kb_json_at(e, 2), 0, -100000, 100000);
        k[*n].smooth = jint(kb_json_at(e, 3), 0, 0, 1) == 1;
        (*n)++;
    }
    return true;
}

static bool load_scenes(st_project *np, const kb_json *r, char *err, int errlen) {
    const kb_json *arr = kb_json_get(r, "cutscenes");
    for (size_t i = 0; arr && arr->type == KB_JSON_ARRAY && i < arr->length; i++) {
        const kb_json *e = kb_json_at(arr, i);
        const char *nm = kb_json_string(kb_json_get(e, "name"), "");
        int si = st_project_add_scene(np, nm, 0);
        if (si < 0) { set_err(err, errlen, "project.json: cutscene \"%s\" has no name, a name already used, or there are more than %d", nm, ST_MAX_SCENES); return false; }
        st_scene *s = &np->scene[si];
        s->map = jint(kb_json_get(e, "map"), -1, -1, np->nmap - 1);
        s->length = jint(kb_json_get(e, "length"), 50, 1, 100000);
        s->bars = kb_json_bool(kb_json_get(e, "bars"), true);
        s->skip = kb_json_bool(kb_json_get(e, "skip"), true);
        s->hide_hud = kb_json_bool(kb_json_get(e, "hide_hud"), true);
        if (!load_keys(kb_json_get(e, "camera"), s->cam, &s->ncam, nm, err, errlen)) return false;
        const kb_json *objs = kb_json_get(e, "objects");
        for (size_t a = 0; objs && objs->type == KB_JSON_ARRAY && a < objs->length; a++) {
            const kb_json *o = kb_json_at(objs, a);
            int obj = jint(kb_json_get(o, "object"), -1, -1, np->nobj - 1);
            if (obj < 0) continue;   /* an object type that is gone */
            int k = st_scene_add_actor(s, obj);
            if (k < 0) { set_err(err, errlen, "project.json: cutscene \"%s\" moves more than %d objects", nm, ST_SCENE_ACTORS); return false; }
            if (!load_keys(kb_json_get(o, "keys"), s->act[k].key, &s->act[k].nkeys, nm, err, errlen)) return false;
        }
        const kb_json *cues = kb_json_get(e, "cues");
        for (size_t c = 0; cues && cues->type == KB_JSON_ARRAY && c < cues->length; c++) {
            const kb_json *q = kb_json_at(cues, c);
            int kind = find_id(st_cue_ids, ST_CUE_COUNT, kb_json_string(kb_json_get(q, "kind"), ""));
            if (kind < 0) { set_err(err, errlen, "project.json: cutscene \"%s\" has a cue of an unknown kind", nm); return false; }
            if (s->ncue >= ST_SCENE_CUES) { set_err(err, errlen, "project.json: cutscene \"%s\" has more than %d cues", nm, ST_SCENE_CUES); return false; }
            st_cue *cu = &s->cue[s->ncue++];
            memset(cu, 0, sizeof *cu);
            cu->t = jint(kb_json_get(q, "t"), 0, 0, 100000);
            cu->kind = kind;
            copy_str(cu->ref, sizeof cu->ref, kb_json_string(kb_json_get(q, "ref"), ""));
            copy_str(cu->text, sizeof cu->text, kb_json_string(kb_json_get(q, "text"), ""));
            cu->a = jint(kb_json_get(q, "a"), 0, -1000000000, 1000000000);
            cu->b = jint(kb_json_get(q, "b"), 0, -1000000000, 1000000000);
        }
        st_scene_sort(s);
    }
    return true;
}

/* 3D materials and models: only when there are some */
static void save_3d(sbuf *b, const st_project *p) {
    if (p->nmat3) {
        sb_add(b, "  \"materials3d\": [");
        for (int i = 0; i < p->nmat3; i++) {
            const st_mat3 *m = &p->mat3[i];
            sb_add(b, "%s\n    { \"name\": ", i ? "," : "");
            sb_str(b, m->name);
            sb_add(b, ", \"kind\": \"%s\", \"colours\": [%d, %d], \"sprite\": %d, \"steps\": %d, \"floor\": %d, \"flat\": %s, \"dither\": %s, "
                      "\"unlit\": %s, \"two_sided\": %s }",
                   st_mat_kind_ids[m->kind], m->lo, m->hi, m->sprite, m->steps, m->floor, m->flat ? "true" : "false", m->dither ? "true" : "false",
                   m->unlit ? "true" : "false", m->two_sided ? "true" : "false");
        }
        sb_add(b, "\n  ],\n");
    }
    if (p->nmodel) {
        sb_add(b, "  \"models\": [");
        for (int i = 0; i < p->nmodel; i++) {
            const st_model *m = &p->model[i];
            char file[48];
            file_for(model_name, p, i, "model", file, sizeof file);
            sb_add(b, "%s\n    { \"name\": ", i ? "," : "");
            sb_str(b, m->name);
            sb_add(b, ", \"file\": \"%s\", \"z_up\": %s, \"as_made\": %s, \"size\": %d }", file, m->z_up ? "true" : "false",
                   m->as_made ? "true" : "false", m->size);
        }
        sb_add(b, "\n  ],\n");
    }
}

static bool load_3d(st_project *np, const kb_json *r, const char *dir, char *err, int errlen) {
    const kb_json *mats = kb_json_get(r, "materials3d");
    for (size_t i = 0; mats && mats->type == KB_JSON_ARRAY && i < mats->length; i++) {
        const kb_json *e = kb_json_at(mats, i);
        int kind = find_id(st_mat_kind_ids, ST_MAT_KIND_COUNT, kb_json_string(kb_json_get(e, "kind"), "ramp"));
        int k = st_project_add_mat3(np, kb_json_string(kb_json_get(e, "name"), ""), kind < 0 ? ST_MAT_RAMP : kind);
        if (k < 0) { set_err(err, errlen, "project.json: a project can have up to %d 3D materials", ST_MAX_MATS3); return false; }
        st_mat3 *m = &np->mat3[k];
        const kb_json *cs = kb_json_get(e, "colours");
        m->lo = jint(kb_json_at(cs, 0), m->lo, 0, 4);
        m->hi = jint(kb_json_at(cs, 1), m->hi, 0, 4);
        m->sprite = jint(kb_json_get(e, "sprite"), -1, -1, np->nspr - 1);
        m->steps = jint(kb_json_get(e, "steps"), 3, 0, 8);
        m->floor = jint(kb_json_get(e, "floor"), 0, 0, 4);
        m->flat = kb_json_bool(kb_json_get(e, "flat"), false);
        m->dither = kb_json_bool(kb_json_get(e, "dither"), true);
        m->unlit = kb_json_bool(kb_json_get(e, "unlit"), false);
        m->two_sided = kb_json_bool(kb_json_get(e, "two_sided"), false);
    }
    const kb_json *models = kb_json_get(r, "models");
    for (size_t i = 0; models && models->type == KB_JSON_ARRAY && i < models->length; i++) {
        const kb_json *e = kb_json_at(models, i);
        const char *file = kb_json_string(kb_json_get(e, "file"), "");
        if (!valid_file_name(file)) { set_err(err, errlen, "project.json: \"%s\" is not a valid model file name", file); return false; }
        char path[1100], e2[200];
        snprintf(path, sizeof path, "%s/models/%s.obj", dir, file);
        size_t len = 0;
        char *text = read_file(path, &len);
        if (!text) { set_err(err, errlen, "missing models/%s.obj", file); return false; }
        int k = st_project_add_model(np, kb_json_string(kb_json_get(e, "name"), file), text, len, e2, sizeof e2);
        free(text);
        if (k < 0) { set_err(err, errlen, "models/%s.obj: %s", file, e2); return false; }
        np->model[k].z_up = kb_json_bool(kb_json_get(e, "z_up"), false);
        np->model[k].as_made = kb_json_bool(kb_json_get(e, "as_made"), false);
        np->model[k].size = jint(kb_json_get(e, "size"), 10, 1, 1000);
    }
    return true;
}

static void save_extras(sbuf *b, const st_project *p) {
    save_3d(b, p);
    save_sounds(b, p);
    save_talk(b, p);
    save_options(b, p);
    save_pfx(b, p);
    save_hud(b, p);
    save_scenes(b, p);
    save_card(b, "title", &p->title);
    save_card(b, "ending", &p->ending);
    sb_add(b, "  \"variables\": [");
    for (int i = 0; i < p->nvar; i++) {
        sb_add(b, "%s\n    { \"name\": ", i ? "," : "");
        sb_str(b, p->var[i].name);
        sb_add(b, ", \"value\": %d, \"show\": %s }", p->var[i].value, p->var[i].show ? "true" : "false");
    }
    sb_add(b, "%s],\n  \"events\": [", p->nvar ? "\n  " : "");
    static const char *const owners[4] = { "game", "map", "object", "thing" };
    for (int i = 0; i < p->nev; i++) {
        const st_event *e = &p->ev[i];
        bool th = e->owner_kind == ST_OWN_THING;
        sb_add(b, "%s\n    { \"for\": \"%s\", \"index\": %d, ", i ? "," : "", owners[e->owner_kind], th ? ST_THING_MAP(e->owner) : e->owner);
        if (th) sb_add(b, "\"thing\": %d, ", ST_THING_INDEX(e->owner));
        sb_add(b, "\"when\": \"%s\", \"param\": %d", st_trigger_ids[e->trigger], e->param);
        if (e->cond_var[0]) {
            sb_add(b, ", \"if\": { \"var\": ");
            sb_str(b, e->cond_var);
            sb_add(b, ", \"op\": \"%s\", \"value\": %d }", st_op_ids[e->cond_op], e->cond_val);
        }
        sb_add(b, ",\n      \"do\": [");
        for (int k = 0; k < e->nact; k++) {
            const st_action *a = &e->act[k];
            sb_add(b, "%s\n        { \"do\": \"%s\"", k ? "," : "", st_action_ids[a->kind]);
            if (a->a) sb_add(b, ", \"a\": %d", a->a);
            if (a->b) sb_add(b, ", \"b\": %d", a->b);
            if (a->c) sb_add(b, ", \"c\": %d", a->c);
            if (a->ref[0]) { sb_add(b, ", \"ref\": "); sb_str(b, a->ref); }
            if (a->text[0]) { sb_add(b, ", \"text\": "); sb_str(b, a->text); }
            sb_add(b, " }");
        }
        sb_add(b, "%s] }", e->nact ? "\n      " : "");
    }
    sb_add(b, "%s],\n", p->nev ? "\n  " : "");
}

static int find_id(const char *const *ids, int n, const char *s) {
    for (int i = 0; i < n; i++)
        if (!strcmp(ids[i], s)) return i;
    return -1;
}

static void load_card(const kb_json *j, st_card *c, int nspr, int npal) {
    if (!j || j->type != KB_JSON_OBJECT) return;
    c->on = kb_json_bool(kb_json_get(j, "on"), false);
    copy_str(c->title, sizeof c->title, kb_json_string(kb_json_get(j, "title"), c->title));
    copy_str(c->line, sizeof c->line, kb_json_string(kb_json_get(j, "line"), c->line));
    copy_str(c->prompt, sizeof c->prompt, kb_json_string(kb_json_get(j, "prompt"), c->prompt));
    c->sprite = jint(kb_json_get(j, "sprite"), -1, -1, nspr - 1);
    copy_str(c->anim, sizeof c->anim, kb_json_string(kb_json_get(j, "anim"), ""));
    c->scale = jint(kb_json_get(j, "scale"), c->scale, 1, 8);
    c->size = jint(kb_json_get(j, "size"), c->size, 1, 4);
    c->pal = jint(kb_json_get(j, "palette"), 0, 0, npal - 1);
    c->bg = jint(kb_json_get(j, "background"), c->bg, 0, 4);
    c->ink = jint(kb_json_get(j, "ink"), c->ink, 0, 4);
    c->score = kb_json_bool(kb_json_get(j, "score"), c->score);
    copy_str(c->music, sizeof c->music, kb_json_string(kb_json_get(j, "music"), ""));
    c->scores = kb_json_bool(kb_json_get(j, "best_scores"), false);
    const kb_json *tr = kb_json_get(j, "transition");
    if (tr) {
        int kind = find_id(st_trans_ids, ST_TRANS_COUNT, kb_json_string(kb_json_get(tr, "kind"), "none"));
        c->trans = kind < 0 ? ST_TRANS_NONE : kind;
        c->trans_colour = jint(kb_json_get(tr, "colour"), 0, 0, 4);
        c->trans_time = jint(kb_json_get(tr, "time"), 4, 1, 30);
    }
}

static int find_id(const char *const *ids, int n, const char *s);

static bool load_sounds(st_project *np, const kb_json *r, const char *dir, char *err, int errlen) {
    const kb_json *arr = kb_json_get(r, "sfx");
    for (size_t i = 0; arr && arr->type == KB_JSON_ARRAY && i < arr->length; i++) {
        const kb_json *e = kb_json_at(arr, i);
        const char *nm = kb_json_string(kb_json_get(e, "name"), "");
        int k = st_project_add_sfx(np, nm), w = find_id(st_wave_ids, ST_WAVE_COUNT, kb_json_string(kb_json_get(e, "wave"), ""));
        if (k < 0 || w < 0) { set_err(err, errlen, "project.json: sound effect \"%s\" has no name, a name already used, an unknown wave, or there are too many", nm); return false; }
        st_sfx *s = &np->sfx[k];
        const kb_json *f = kb_json_get(e, "freq"), *env = kb_json_get(e, "envelope"), *vib = kb_json_get(e, "vibrato"), *arp = kb_json_get(e, "arp");
        s->wave = w;
        s->freq = jint(kb_json_at(f, 0), 440, 20, 8000);
        s->freq_end = jint(kb_json_at(f, 1), s->freq, 20, 8000);
        s->attack = jint(kb_json_at(env, 0), 0, 0, 5000);
        s->hold = jint(kb_json_at(env, 1), 50, 0, 5000);
        s->decay = jint(kb_json_at(env, 2), 100, 0, 5000);
        s->duty = jint(kb_json_get(e, "duty"), 50, 5, 95);
        s->vib_depth = jint(kb_json_at(vib, 0), 0, 0, 120);
        s->vib_speed = jint(kb_json_at(vib, 1), 0, 0, 500);
        s->arp = jint(kb_json_at(arp, 0), 0, -24, 24);
        s->arp_time = jint(kb_json_at(arp, 1), 0, 0, 5000);
        s->volume = jint(kb_json_get(e, "volume"), 70, 0, 100);
    }
    arr = kb_json_get(r, "audio");
    for (size_t i = 0; arr && arr->type == KB_JSON_ARRAY && i < arr->length; i++) {
        const kb_json *e = kb_json_at(arr, i);
        const char *nm = kb_json_string(kb_json_get(e, "name"), ""), *file = kb_json_string(kb_json_get(e, "file"), "");
        char path[1200];
        snprintf(path, sizeof path, "%s/sounds/%s.wav", dir, file);
        FILE *fp = valid_file_name(file) ? fopen(path, "rb") : NULL;
        if (!fp) { set_err(err, errlen, "project.json: the audio \"%s\" needs its file sounds/%s.wav", nm, file); return false; }
        fclose(fp);
        int ai = st_project_add_audio(np, nm, file, jint(kb_json_get(e, "frames"), 0, 0, KB_SOUND_MAX_FRAMES));
        if (ai < 0) {
            set_err(err, errlen, "project.json: audio \"%s\" has no name, a name already used, or there are too many", nm);
            return false;
        }
        st_audio *au = &np->audio[ai];
        const kb_json *tr = kb_json_get(e, "trim"), *lp = kb_json_get(e, "loop");
        au->trim_start = jint(kb_json_at(tr, 0), 0, 0, au->frames);
        au->trim_end = jint(kb_json_at(tr, 1), 0, 0, au->frames);
        if (au->trim_end >= au->frames) au->trim_end = 0;   /* to the end */
        if (au->trim_end && au->trim_end <= au->trim_start) au->trim_start = au->trim_end = 0;
        if (!au->trim_end && au->trim_start >= au->frames) au->trim_start = 0;
        au->loop_start = jint(kb_json_at(lp, 0), 0, 0, st_audio_length(au));
        au->loop_end = jint(kb_json_at(lp, 1), 0, 0, st_audio_length(au));
        if (au->loop_end <= au->loop_start) au->loop_start = au->loop_end = 0;
        au->root = jint(kb_json_get(e, "root"), 60, 0, 127);
        au->compact = kb_json_bool(kb_json_get(e, "compact"), false);
    }
    arr = kb_json_get(r, "tunes");
    for (size_t i = 0; arr && arr->type == KB_JSON_ARRAY && i < arr->length; i++) {
        const kb_json *e = kb_json_at(arr, i);
        const char *nm = kb_json_string(kb_json_get(e, "name"), "");
        int k = st_project_add_tune(np, nm);
        if (k < 0) { set_err(err, errlen, "project.json: tune \"%s\" has no name, a name already used, or there are too many", nm); return false; }
        st_tune *t = &np->tune[k];
        t->bpm = jint(kb_json_get(e, "bpm"), 120, 30, 300);
        t->steps = jint(kb_json_get(e, "steps"), 32, 1, ST_TUNE_MAX_STEPS);
        const kb_json *chs = kb_json_get(e, "channels");
        for (int c = 0; c < ST_TUNE_CHANNELS; c++) {
            const kb_json *ch = kb_json_at(chs, (size_t)c);
            if (!ch) continue;
            int w = find_id(st_wave_ids, ST_WAVE_COUNT, kb_json_string(kb_json_get(ch, "wave"), ""));
            if (w >= 0) t->wave[c] = w;
            t->volume[c] = jint(kb_json_get(ch, "volume"), t->volume[c], 0, 100);
            t->decay[c] = jint(kb_json_get(ch, "decay"), t->decay[c], 0, 5000);
            const char *notes = kb_json_string(kb_json_get(ch, "notes"), "");
            for (int s = 0; s < t->steps && *notes; s++) {
                int v = atoi(notes);
                t->note[c][s] = (uint8_t)(v == ST_NOTE_HOLD || (v >= ST_NOTE_LOW && v <= ST_NOTE_HIGH) ? v : ST_NOTE_REST);
                while (*notes && *notes != ',') notes++;
                if (*notes == ',') notes++;
            }
            const char *fx = kb_json_string(kb_json_get(ch, "effects"), "");
            while (*fx) {
                int s = atoi(fx);
                const char *colon = strchr(fx, ':');
                if (!colon) break;
                const char *id = colon + 1, *end = strchr(id, ',');
                size_t len = end ? (size_t)(end - id) : strlen(id);
                for (int f = 1; f < ST_FX_COUNT; f++)
                    if (strlen(st_fx_ids[f]) == len && !strncmp(st_fx_ids[f], id, len) && s >= 0 && s < t->steps) t->fx[c][s] = (uint8_t)f;
                fx = end ? end + 1 : id + len;
            }
        }
    }
    return true;
}

static bool load_talk(st_project *np, const kb_json *r, char *err, int errlen) {
    st_look_defaults(&np->look);
    const kb_json *l = kb_json_get(r, "look");
    if (l && l->type == KB_JSON_OBJECT) {
        int f = find_id(st_font_ids, ST_FONT_COUNT, kb_json_string(kb_json_get(l, "font"), "mono"));
        int bx = find_id(st_box_ids, ST_BOX_COUNT, kb_json_string(kb_json_get(l, "box"), "plain"));
        np->look.font = f >= 0 ? f : ST_FONT_MONO;
        np->look.box = bx >= 0 ? bx : ST_BOX_PLAIN;
        np->look.bg = jint(kb_json_get(l, "background"), np->look.bg, 0, 4);
        np->look.border = jint(kb_json_get(l, "border"), np->look.border, 0, 4);
        np->look.ink = jint(kb_json_get(l, "ink"), np->look.ink, 0, 4);
        np->look.accent = jint(kb_json_get(l, "highlight"), np->look.accent, 0, 4);
        np->look.speed = jint(kb_json_get(l, "speed"), np->look.speed, 0, 1000);
        np->look.top = kb_json_bool(kb_json_get(l, "top"), false);
        copy_str(np->look.blip, sizeof np->look.blip, kb_json_string(kb_json_get(l, "blip"), ""));
        np->look.box_sprite = jint(kb_json_get(l, "box_sprite"), -1, -1, np->nspr - 1);
    }
    const kb_json *m = kb_json_get(r, "menus");
    if (m && m->type == KB_JSON_OBJECT) {
        np->menus.pause = kb_json_bool(kb_json_get(m, "pause"), false);
        np->menus.lives = jint(kb_json_get(m, "lives"), 0, 0, 99);
        np->menus.title_menu = kb_json_bool(kb_json_get(m, "title_menu"), false);
        np->menus.saves = jint(kb_json_get(m, "saves"), 0, 0, ST_MAX_SAVES);
        np->menus.autosave = kb_json_bool(kb_json_get(m, "autosave"), false);
        const kb_json *items = kb_json_get(m, "title_items");
        if (items && items->type == KB_JSON_ARRAY) {
            if (items->length > ST_MAX_MENU_ITEMS) { set_err(err, errlen, "project.json: the title menu has more than %d items", ST_MAX_MENU_ITEMS); return false; }
            for (size_t i = 0; i < items->length; i++) {
                const kb_json *ij = kb_json_at(items, i);
                int kind = find_id(st_item_ids, ST_ITEM_COUNT, kb_json_string(kb_json_get(ij, "do"), ""));
                if (kind < 0) { set_err(err, errlen, "project.json: title menu item %d does something unknown", (int)i + 1); return false; }
                int at = st_menus_add_item(&np->menus, kind);
                if (at < 0) { set_err(err, errlen, "project.json: too many title menu items"); return false; }
                st_title_item *it = &np->menus.item[at];
                copy_str(it->text, sizeof it->text, kb_json_string(kb_json_get(ij, "text"), it->text));
                copy_str(it->ref, sizeof it->ref, kb_json_string(kb_json_get(ij, "ref"), ""));
                copy_str(it->lua, sizeof it->lua, kb_json_string(kb_json_get(ij, "lua"), ""));
            }
        } else {   /* written before the title menu could be changed: Start, and How to play if it had one */
            st_menus_add_item(&np->menus, ST_ITEM_NEW);
            const char *help = kb_json_string(kb_json_get(m, "help"), "");
            int at = help[0] ? st_menus_add_item(&np->menus, ST_ITEM_DIALOGUE) : -1;
            if (at >= 0) copy_str(np->menus.item[at].ref, ST_NAME_MAX, help);
        }
    } else {
        st_menus_add_item(&np->menus, ST_ITEM_NEW);
    }
    const kb_json *ds = kb_json_get(r, "dialogues");
    for (size_t i = 0; ds && ds->type == KB_JSON_ARRAY && i < ds->length; i++) {
        const kb_json *e = kb_json_at(ds, i);
        const char *nm = kb_json_string(kb_json_get(e, "name"), "");
        int k = st_project_add_dialogue(np, nm);
        if (k < 0) { set_err(err, errlen, "project.json: dialogue \"%s\" has no name, a name already used, or there are too many", nm); return false; }
        st_dialogue *d = &np->dlg[k];
        const kb_json *lines = kb_json_get(e, "lines"), *chs = kb_json_get(e, "choices");
        size_t nl = lines && lines->type == KB_JSON_ARRAY ? lines->length : 0;
        if (nl < 1 || nl > ST_DLG_LINES) { set_err(err, errlen, "project.json: dialogue \"%s\" needs 1 to %d lines", nm, ST_DLG_LINES); return false; }
        d->nlines = (int)nl;
        for (size_t j = 0; j < nl; j++) {
            const kb_json *lj = kb_json_at(lines, j);
            st_dlg_line *ln = &d->line[j];
            copy_str(ln->who, sizeof ln->who, kb_json_string(kb_json_get(lj, "who"), ""));
            ln->portrait = jint(kb_json_get(lj, "portrait"), -1, -1, np->nspr - 1);
            copy_str(ln->text, sizeof ln->text, kb_json_string(kb_json_get(lj, "text"), ""));
        }
        size_t nc = chs && chs->type == KB_JSON_ARRAY ? chs->length : 0;
        if (nc > ST_DLG_CHOICES) { set_err(err, errlen, "project.json: dialogue \"%s\" has more than %d choices", nm, ST_DLG_CHOICES); return false; }
        d->nchoices = (int)nc;
        for (size_t j = 0; j < nc; j++) {
            const kb_json *cj = kb_json_at(chs, j);
            st_dlg_choice *c = &d->choice[j];
            copy_str(c->text, sizeof c->text, kb_json_string(kb_json_get(cj, "text"), ""));
            copy_str(c->next, sizeof c->next, kb_json_string(kb_json_get(cj, "next"), ""));
            copy_str(c->var, sizeof c->var, kb_json_string(kb_json_get(cj, "var"), ""));
            c->value = jint(kb_json_get(cj, "value"), 0, -1000000000, 1000000000);
        }
    }
    return true;
}

static bool load_extras(st_project *np, const kb_json *r, const char *dir, char *err, int errlen) {
    if (!load_sounds(np, r, dir, err, errlen)) return false;
    if (!load_talk(np, r, err, errlen) || !load_options(np, r, err, errlen)) return false;
    if (!load_pfx(np, r, err, errlen)) return false;
    if (!load_hud(np, r, err, errlen)) return false;
    if (!load_scenes(np, r, err, errlen)) return false;
    np->title.sprite = np->ending.sprite = -1;   /* (a project file without them) */
    np->title.scale = np->title.size = np->ending.scale = np->ending.size = 1;
    load_card(kb_json_get(r, "title"), &np->title, np->nspr, np->npal);
    load_card(kb_json_get(r, "ending"), &np->ending, np->nspr, np->npal);
    const kb_json *vars = kb_json_get(r, "variables");
    for (size_t i = 0; vars && vars->type == KB_JSON_ARRAY && i < vars->length; i++) {
        const kb_json *e = kb_json_at(vars, i);
        const char *nm = kb_json_string(kb_json_get(e, "name"), "");
        int v = st_project_add_var(np, nm, jint(kb_json_get(e, "value"), 0, -1000000000, 1000000000));
        if (v < 0) { set_err(err, errlen, "project.json: variable \"%s\" has no name, is defined twice, or there are too many", nm); return false; }
        np->var[v].show = kb_json_bool(kb_json_get(e, "show"), false);
    }
    const kb_json *evs = kb_json_get(r, "events");
    static const char *const owners[4] = { "game", "map", "object", "thing" };
    for (size_t i = 0; evs && evs->type == KB_JSON_ARRAY && i < evs->length; i++) {
        const kb_json *e = kb_json_at(evs, i);
        int ok_kind = find_id(owners, 4, kb_json_string(kb_json_get(e, "for"), ""));
        int trig = find_id(st_trigger_ids, ST_TRIG_COUNT, kb_json_string(kb_json_get(e, "when"), ""));
        int idx = jint(kb_json_get(e, "index"), -1, -1, 100000);
        bool owner_ok = ok_kind == ST_OWN_GAME || (ok_kind == ST_OWN_MAP && idx >= 0 && idx < np->nmap) ||
                        (ok_kind == ST_OWN_OBJECT && idx >= 0 && idx < np->nobj);
        if (ok_kind == ST_OWN_THING && idx >= 0 && idx < np->nmap && np->map[idx].w3) {   /* a 3D map's thing */
            int th = jint(kb_json_get(e, "thing"), -1, -1, 100000);
            owner_ok = th >= 0 && th < np->map[idx].w3->nthing;
            idx = ST_THING_OWNER(idx, th);
        }
        int k = owner_ok && trig >= 0 ? st_project_add_event(np, ok_kind, idx, trig) : -1;
        if (k < 0) { set_err(err, errlen, "project.json: event %d is for an unknown map or object, has an unknown \"when\", or there are too many", (int)i + 1); return false; }
        st_event *ev = &np->ev[k];
        ev->param = jint(kb_json_get(e, "param"), ev->param, trig == ST_TRIG_REACH || trig == ST_TRIG_NONE_LEFT ? -1 : 0, 100000);
        if (trig == ST_TRIG_NONE_LEFT && ev->param >= np->nobj) ev->param = -1;
        if (trig == ST_TRIG_REACH && !np->map[idx].w3 && ev->param >= np->map[idx].narea) ev->param = -1;
        if (trig == ST_TRIG_BUTTON && ev->param >= ST_BUTTON_COUNT) ev->param = 0;
        const kb_json *c = kb_json_get(e, "if");
        if (c && c->type == KB_JSON_OBJECT) {
            copy_str(ev->cond_var, sizeof ev->cond_var, kb_json_string(kb_json_get(c, "var"), ""));
            int op = find_id(st_op_ids, ST_OP_COUNT, kb_json_string(kb_json_get(c, "op"), ">="));
            ev->cond_op = op >= 0 ? op : ST_OP_GE;
            ev->cond_val = jint(kb_json_get(c, "value"), 0, -1000000000, 1000000000);
        }
        const kb_json *acts = kb_json_get(e, "do");
        for (size_t j = 0; acts && acts->type == KB_JSON_ARRAY && j < acts->length; j++) {
            const kb_json *aj = kb_json_at(acts, j);
            int kind = find_id(st_action_ids, ST_ACT_COUNT, kb_json_string(kb_json_get(aj, "do"), ""));
            int n = kind >= 0 ? st_event_add_action(ev, kind) : -1;
            if (n < 0) { set_err(err, errlen, "project.json: event %d, action %d is unknown, or there are more than %d", (int)i + 1, (int)j + 1, ST_MAX_ACTIONS); return false; }
            st_action *a = &ev->act[n];
            a->a = jint(kb_json_get(aj, "a"), 0, -1000000000, 1000000000);
            a->b = jint(kb_json_get(aj, "b"), 0, -1000000000, 1000000000);
            a->c = jint(kb_json_get(aj, "c"), 0, -1000000000, 1000000000);
            copy_str(a->ref, sizeof a->ref, kb_json_string(kb_json_get(aj, "ref"), ""));
            copy_str(a->text, sizeof a->text, kb_json_string(kb_json_get(aj, "text"), ""));
        }
    }
    return true;
}

bool st_project_load(st_project *p, const char *dir, char *err, int errlen) {
    char path[1100];
    size_t len = 0;
    snprintf(path, sizeof path, "%s/project.json", dir);
    char *text = read_file(path, &len);
    if (!text) { set_err(err, errlen, "%s is not a Kirabako Studio project (no project.json)", dir); return false; }
    kb_json_doc doc;
    bool ok = parse_json(text, len, &doc);
    free(text);
    if (!ok || !doc.root || doc.root->type != KB_JSON_OBJECT) {
        set_err(err, errlen, "project.json: %s", ok ? "not an object" : doc.error);
        kb_json_free(&doc);
        return false;
    }
    const kb_json *r = doc.root;
    if (strcmp(kb_json_string(kb_json_get(r, "format"), ""), "kirabako-studio-project")) {
        set_err(err, errlen, "project.json is not a Kirabako Studio project");
        kb_json_free(&doc);
        return false;
    }
    if (jint(kb_json_get(r, "format_version"), 1, 0, 1000000) > 1) {
        set_err(err, errlen, "this project was made by a newer Kirabako Studio");
        kb_json_free(&doc);
        return false;
    }
    st_project np;
    memset(&np, 0, sizeof np);
    copy_str(np.name, sizeof np.name, kb_json_string(kb_json_get(r, "name"), "My Game"));
    copy_str(np.id, sizeof np.id, kb_json_string(kb_json_get(r, "id"), "studio.game"));
    copy_str(np.developer, sizeof np.developer, kb_json_string(kb_json_get(r, "developer"), ""));
    copy_str(np.version, sizeof np.version, kb_json_string(kb_json_get(r, "version"), "1.0.0"));
    copy_str(np.description, sizeof np.description, kb_json_string(kb_json_get(r, "description"), "Made with Kirabako Studio."));
    {
        const char *kind = kb_json_string(kb_json_get(r, "type"), "game");
        for (int k = 0; k < ST_KIND_COUNT; k++) if (!strcmp(kind, st_kind_ids[k])) np.kind = k;
        memset(np.icon, ST_CLEAR, sizeof np.icon);
        const kb_json *icon = kb_json_get(r, "icon"), *rows = icon ? kb_json_get(icon, "rows") : NULL;
        if (rows && rows->type == KB_JSON_ARRAY && rows->length == ST_ICON) {
            np.has_icon = true;
            np.icon_pal = jint(kb_json_get(icon, "palette"), 0, 0, ST_MAX_PALETTES - 1);
            for (int y = 0; y < ST_ICON; y++) {
                const char *row = kb_json_string(kb_json_at(rows, y), "");
                for (int x = 0; x < ST_ICON && row[x]; x++)
                    np.icon[y * ST_ICON + x] = row[x] >= '0' && row[x] <= '4' ? (uint8_t)(row[x] - '0') : ST_CLEAR;
            }
        }
    }
    st_project_default_sizes(&np);
    const kb_json *defs = kb_json_get(r, "defaults");
    if (defs && defs->type == KB_JSON_OBJECT) {
        const kb_json *ds = kb_json_get(defs, "sprite"), *dm = kb_json_get(defs, "map");
        np.def_spr_w = jint(kb_json_at(ds, 0), np.def_spr_w, 1, ST_SPRITE_DRAWN);
        np.def_spr_h = jint(kb_json_at(ds, 1), np.def_spr_h, 1, ST_SPRITE_DRAWN);
        np.def_tile = jint(kb_json_get(defs, "tile"), np.def_tile, ST_TILE_MIN, ST_TILE_MAX);
        np.def_map_w = jint(kb_json_at(dm, 0), np.def_map_w, 1, ST_MAP_MAX);
        np.def_map_h = jint(kb_json_at(dm, 1), np.def_map_h, 1, ST_MAP_MAX);
    }
    const kb_json *pals = kb_json_get(r, "palettes");
    for (size_t i = 0; pals && pals->type == KB_JSON_ARRAY && i < pals->length && np.npal < ST_MAX_PALETTES; i++) {
        const kb_json *e = kb_json_at(pals, i), *cols = kb_json_get(e, "colors");
        st_palette pal;
        memset(&pal, 0, sizeof pal);
        copy_str(pal.name, sizeof pal.name, kb_json_string(kb_json_get(e, "name"), "Palette"));
        bool good = cols && cols->type == KB_JSON_ARRAY && cols->length == 5;
        for (int k = 0; good && k < 5; k++) good = parse_hex(kb_json_string(kb_json_at(cols, (size_t)k), ""), &pal.c[k]);
        if (!good) {
            set_err(err, errlen, "project.json: palette %d needs five colours like \"#1a1c2c\"", (int)i + 1);
            kb_json_free(&doc);
            return false;
        }
        np.pal[np.npal++] = pal;
    }
    if (np.npal == 0) { set_err(err, errlen, "project.json has no palette"); kb_json_free(&doc); return false; }
    const kb_json *sprites = kb_json_get(r, "sprites");
    for (size_t i = 0; sprites && sprites->type == KB_JSON_ARRAY && i < sprites->length; i++) {
        const char *file = kb_json_string(kb_json_at(sprites, i), "");
        if (!valid_file_name(file)) {
            set_err(err, errlen, "project.json: \"%s\" is not a valid sprite file name", file);
            st_project_free(&np);
            kb_json_free(&doc);
            return false;
        }
        if (!load_sprite(&np, dir, file, err, errlen)) { st_project_free(&np); kb_json_free(&doc); return false; }
    }
    const kb_json *scripts = kb_json_get(r, "scripts");
    for (size_t i = 0; scripts && scripts->type == KB_JSON_ARRAY && i < scripts->length; i++) {
        const kb_json *e = kb_json_at(scripts, i);
        const char *file = kb_json_string(kb_json_get(e, "file"), "");
        bool good = valid_file_name(file) && np.nscript < ST_MAX_SCRIPTS;
        if (!good) set_err(err, errlen, "project.json: \"%s\" is not a valid script file name", file);
        char path2[1100];
        size_t len2 = 0;
        char *code = NULL;
        if (good) {
            snprintf(path2, sizeof path2, "%s/scripts/%s.lua", dir, file);
            code = read_file(path2, &len2);
            good = code && len2 <= ST_SCRIPT_MAX && strlen(code) == len2;
            if (!good) set_err(err, errlen, code ? "scripts/%s.lua is too long or not text" : "missing scripts/%s.lua", file);
        }
        if (good) {
            st_script *sc = &np.script[np.nscript++];
            copy_str(sc->name, sizeof sc->name, kb_json_string(kb_json_get(e, "name"), file));
            sc->code = code;
            code = NULL;
        }
        free(code);
        if (!good) { st_project_free(&np); kb_json_free(&doc); return false; }
    }
    const kb_json *flags = kb_json_get(r, "flags");
    for (size_t i = 0; flags && flags->type == KB_JSON_ARRAY && i < flags->length; i++) {
        const kb_json *e = kb_json_at(flags, i);
        const char *nm = kb_json_string(kb_json_get(e, "name"), "");
        if (st_project_add_flag(&np, nm, kb_json_string(kb_json_get(e, "script"), "")) < 0) {
            set_err(err, errlen, "project.json: custom flag \"%s\" has no name, is defined twice, or there are too many", nm);
            st_project_free(&np);
            kb_json_free(&doc);
            return false;
        }
    }
    const kb_json *objs = kb_json_get(r, "objects");
    for (size_t i = 0; objs && objs->type == KB_JSON_ARRAY && i < objs->length; i++) {
        const kb_json *e = kb_json_at(objs, i);
        const char *bid = kb_json_string(kb_json_get(e, "behaviour"), "");
        int beh = -1;
        for (int k = 0; k < ST_BEH_COUNT; k++)
            if (!strcmp(bid, st_behaviour_ids[k])) beh = k;
        int spr = jint(kb_json_get(e, "sprite"), -1, -2, 100000);
        if (beh < 0 || spr < -1 || spr >= np.nspr || np.nobj >= ST_MAX_OBJTYPES) {
            set_err(err, errlen, "project.json: object %d needs a known behaviour and sprite (\"%s\")", (int)i + 1, bid);
            st_project_free(&np);
            kb_json_free(&doc);
            return false;
        }
        st_objtype *o = &np.obj[np.nobj++];
        memset(o, 0, sizeof *o);
        copy_str(o->name, sizeof o->name, kb_json_string(kb_json_get(e, "name"), "object"));
        o->sprite = spr;
        o->behaviour = beh;
        o->speed = jint(kb_json_get(e, "speed"), 0, 0, 1000);
        o->jump = jint(kb_json_get(e, "jump"), 0, 0, 1000);
        o->gravity = jint(kb_json_get(e, "gravity"), 0, 0, 1000);
        o->value = jint(kb_json_get(e, "value"), 0, -100000, 100000);
        o->range = jint(kb_json_get(e, "range"), 0, 0, 10000);
        o->way = jint(kb_json_get(e, "way"), 0, 0, 2);
        o->health = jint(kb_json_get(e, "health"), 1, 1, 99);
        copy_str(o->anim_idle, sizeof o->anim_idle, kb_json_string(kb_json_get(e, "idle"), ""));
        copy_str(o->anim_move, sizeof o->anim_move, kb_json_string(kb_json_get(e, "move"), ""));
        copy_str(o->script, sizeof o->script, kb_json_string(kb_json_get(e, "script"), ""));
    }
    if (!load_3d(&np, r, dir, err, errlen)) { st_project_free(&np); kb_json_free(&doc); return false; }   /* before the maps */
    static const char *const lists[2] = { "tilesets", "maps" };
    for (int L = 0; L < 2; L++) {
        const kb_json *arr = kb_json_get(r, lists[L]);
        for (size_t i = 0; arr && arr->type == KB_JSON_ARRAY && i < arr->length; i++) {
            const char *file = kb_json_string(kb_json_at(arr, i), "");
            bool good = valid_file_name(file);
            if (!good) set_err(err, errlen, "project.json: \"%s\" is not a valid file name", file);
            else good = L == 0 ? load_tileset(&np, dir, file, err, errlen) : load_map(&np, dir, file, err, errlen);
            if (!good) { st_project_free(&np); kb_json_free(&doc); return false; }
        }
    }
    if (!load_extras(&np, r, dir, err, errlen)) { st_project_free(&np); kb_json_free(&doc); return false; }
    const kb_json *songs = kb_json_get(r, "songs");
    for (size_t i = 0; songs && songs->type == KB_JSON_ARRAY && i < songs->length; i++) {
        const char *file = kb_json_string(kb_json_at(songs, i), "");
        bool good = valid_file_name(file);
        if (!good) set_err(err, errlen, "project.json: \"%s\" is not a valid file name", file);
        else {
            snprintf(path, sizeof path, "%s/songs/%s.json", dir, file);
            size_t slen = 0;
            char *stext = read_file(path, &slen);
            if (!stext) { set_err(err, errlen, "songs/%s.json is missing", file); good = false; }
            else {
                kb_json_doc sd;
                good = parse_json(stext, slen, &sd);
                char name[ST_NAME_MAX];
                copy_str(name, sizeof name, good ? kb_json_string(kb_json_get(sd.root, "name"), file) : file);
                if (!good) set_err(err, errlen, "songs/%s.json: line %d: %s", file, sd.error_line, sd.error);
                kb_json_free(&sd);
                if (good) good = st_song_read(&np, name, stext, slen, err, errlen);
                free(stext);
            }
        }
        if (!good) { st_project_free(&np); kb_json_free(&doc); return false; }
    }
    kb_json_free(&doc);
    st_project_free(p);
    *p = np;
    return true;
}

/* ------------------------------------------------------------------ undo */
static st_project *clone(const st_project *p) {
    st_project *c = malloc(sizeof *c);
    if (c && !st_project_copy(c, p)) { free(c); c = NULL; }
    return c;
}
static void drop(st_project *p) {
    if (p) { st_project_free(p); free(p); }
}

void st_history_push(st_history *h, const st_project *before) {
    st_project *c = clone(before);
    if (!c) return;
    if (h->nundo == ST_HISTORY) {
        drop(h->undo[0]);
        memmove(h->undo, h->undo + 1, (ST_HISTORY - 1) * sizeof h->undo[0]);
        h->nundo--;
    }
    h->undo[h->nundo++] = c;
    for (int i = 0; i < h->nredo; i++) drop(h->redo[i]);
    h->nredo = 0;
    /* big maps make big snapshots: keep the history under about 256 MB (always at least the last step) */
    size_t total = 0;
    for (int i = 0; i < h->nundo; i++) total += project_bytes(h->undo[i]);
    while (h->nundo > 1 && total > ((size_t)256 << 20)) {
        total -= project_bytes(h->undo[0]);
        drop(h->undo[0]);
        memmove(h->undo, h->undo + 1, (size_t)(h->nundo - 1) * sizeof h->undo[0]);
        h->nundo--;
    }
}

static bool swap_in(st_project **stack, int *n, st_project **other, int *nother, st_project *cur) {
    if (*n == 0) return false;
    st_project *now = clone(cur);
    if (!now) return false;
    st_project *prev = stack[--*n];
    if (*nother == ST_HISTORY) {
        drop(other[0]);
        memmove(other, other + 1, (ST_HISTORY - 1) * sizeof other[0]);
        (*nother)--;
    }
    other[(*nother)++] = now;
    st_project_free(cur);
    *cur = *prev;
    free(prev);
    return true;
}

bool st_history_undo(st_history *h, st_project *cur) { return swap_in(h->undo, &h->nundo, h->redo, &h->nredo, cur); }
bool st_history_redo(st_history *h, st_project *cur) { return swap_in(h->redo, &h->nredo, h->undo, &h->nundo, cur); }

void st_history_clear(st_history *h) {
    for (int i = 0; i < h->nundo; i++) drop(h->undo[i]);
    for (int i = 0; i < h->nredo; i++) drop(h->redo[i]);
    h->nundo = h->nredo = 0;
}

void st_tileset_file_name(const st_project *p, int i, char *out, int cap) { file_for(ts_name, p, i, "tiles", out, cap); }
void st_map_file_name(const st_project *p, int i, char *out, int cap) { file_for(map_name, p, i, "map", out, cap); }
void st_song_file_name(const st_project *p, int i, char *out, int cap) { file_for(song_name, p, i, "song", out, cap); }
void st_script_file_name(const st_project *p, int i, char *out, int cap) { file_for(script_name, p, i, "script", out, cap); }

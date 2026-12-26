/* Kirabako Studio: the cutscene editor (Game tab → Cutscenes). A preview of the map where the cutscene's camera looks
 * at the playhead's time, with its objects where their keys put them (st_scene_pos: the game's sums), and a timeline:
 * a ruler to scrub, a row for the camera, one for each object, one for the cues. Keys and cues are dragged along
 * their rows to change their time; a key's place is typed or dragged on the preview. */
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "st_app_int.h"
#include "kirabako/kb_gfx2d.h"

static int px(st_app *a, int v) { return st_ui_px(a->ui, v); }

static uint8_t PIX[240 * 240];

enum { DRAG_NONE, DRAG_SCRUB, DRAG_KEY, DRAG_CUE, DRAG_VIEW };

static st_scene *cur(st_app *a) {
    return a->sel_scene >= 0 && a->sel_scene < a->proj.nscene ? &a->proj.scene[a->sel_scene] : NULL;
}

/* the keys of a row: 0 the camera, 1.. an object (NULL for the cues' row) */
static st_skey *row_keys(st_scene *s, int row, int **n) {
    if (row == 0) { *n = &s->ncam; return s->cam; }
    if (row >= 1 && row <= s->nact) { *n = &s->act[row - 1].nkeys; return s->act[row - 1].key; }
    *n = NULL;
    return NULL;
}

/* the first placed object of a type on the cutscene's map, or -1 */
static int first_instance(const st_project *p, const st_scene *s, int obj) {
    if (s->map < 0 || s->map >= p->nmap) return -1;
    const st_map *m = &p->map[s->map];
    for (int k = 0; k < m->ninst; k++)
        if (m->inst[k].type == obj) return k;
    return -1;
}

static int player_instance(const st_project *p, const st_scene *s) {
    if (s->map < 0 || s->map >= p->nmap) return -1;
    const st_map *m = &p->map[s->map];
    for (int k = 0; k < m->ninst; k++) {
        int t = m->inst[k].type;
        if (t >= 0 && t < p->nobj && (p->obj[t].behaviour == ST_BEH_PLATFORMER || p->obj[t].behaviour == ST_BEH_TOPDOWN)) return k;
    }
    return -1;
}

/* the camera's top left at time t (on the player when there are no camera keys) */
static void camera_at(const st_project *p, const st_scene *s, double t, int *cx, int *cy) {
    int pi = player_instance(p, s);
    int pxx = 120, pyy = 120;
    if (pi >= 0) { pxx = p->map[s->map].inst[pi].x; pyy = p->map[s->map].inst[pi].y; }
    st_scene_camera(p, s, t, pxx, pyy, cx, cy);
}

static void draw_sprite_at(const st_project *p, int obj, double x, double y, bool flip) {
    if (obj < 0 || obj >= p->nobj) return;
    int si = p->obj[obj].sprite;
    if (si < 0 || si >= p->nspr) {   /* no sprite: a box, as the game draws one */
        kb_rectfill((int)floor(x) - 4, (int)floor(y) - 7, 8, 8, 3);
        return;
    }
    const st_sprite *sp = &p->spr[si];
    kb_surface src;
    kb_surface_wrap(&src, sp->px, sp->w, sp->h, sp->w);
    kb_blit(&src, 0, 0, sp->w, sp->h, (int)floor(x) - sp->ox, (int)floor(y) - sp->oy, flip ? KB_FLIP_H : KB_FLIP_NONE);
}

static void draw_layer(const st_project *p, const st_map *m, int layer, int cx, int cy, double secs) {
    if (p->nts == 0) return;
    const st_tileset *t = m->tileset >= 0 && m->tileset < p->nts ? &p->ts[m->tileset] : &p->ts[0];
    int ts = t->size;
    int x0 = cx < 0 ? 0 : cx / ts, y0 = cy < 0 ? 0 : cy / ts;
    for (int cyy = y0; cyy < m->h && cyy * ts - cy < 240; cyy++)
        for (int cxx = x0; cxx < m->w && cxx * ts - cx < 240; cxx++) {
            uint16_t cell = m->cells[layer][cyy * m->w + cxx];
            if (!cell || cell - 1 >= t->ntiles) continue;
            kb_surface src;
            kb_surface_wrap(&src, t->px + (size_t)st_tileset_shown(t, cell - 1, secs) * (size_t)ts * (size_t)ts, ts, ts, ts);
            kb_blit(&src, 0, 0, ts, ts, cxx * ts - cx, cyy * ts - cy, 0);
        }
}

/* the cutscene at time t, as the game shows it (the objects in their first frames) */
static void draw_preview(st_app *a, const st_scene *s, double t) {
    const st_project *p = &a->proj;
    static kb_surface surf;
    kb_surface_wrap(&surf, PIX, 240, 240, 240);
    kb_draw_state_push();
    kb_draw_state_reset();
    kb_target(&surf);
    if (s->map < 0 || s->map >= p->nmap) {
        kb_cls(0);
        kb_draw_state_pop();
        return;
    }
    const st_map *m = &p->map[s->map];
    kb_cls((kb_color)(m->bg >= 0 && m->bg < 5 ? m->bg : 0));
    int cx, cy;
    camera_at(p, s, t, &cx, &cy);
    st_backs_draw(p, m, false, cx, cy, t / 10, PIX, 240, 240, 0, 0);
    draw_layer(p, m, 0, cx, cy, t / 10);
    draw_layer(p, m, 1, cx, cy, t / 10);
    kb_camera(cx, cy);
    for (int k = 0; k < m->ninst; k++) {   /* the placed objects; those the cutscene moves, where it moves them */
        int type = m->inst[k].type;
        int moved = -1;
        for (int i = 0; i < s->nact; i++)
            if (s->act[i].obj == type && first_instance(p, s, type) == k) moved = i;
        if (moved < 0) draw_sprite_at(p, type, m->inst[k].x, m->inst[k].y, false);
    }
    for (int i = 0; i < s->nact; i++) {
        double x, y;
        if (!st_scene_pos(s->act[i].key, s->act[i].nkeys, t, &x, &y)) continue;
        double bx, by;   /* which way it faces: as it last moved */
        bool flip = false;
        if (st_scene_pos(s->act[i].key, s->act[i].nkeys, t - 0.5, &bx, &by) && bx > x + 0.01) flip = true;
        draw_sprite_at(p, s->act[i].obj, x, y, flip);
    }
    kb_camera(0, 0);
    draw_layer(p, m, 2, cx, cy, t / 10);
    st_backs_draw(p, m, true, cx, cy, t / 10, PIX, 240, 240, 0, 0);
    if (s->bars) {
        kb_rectfill(0, 0, 240, 20, 0);
        kb_rectfill(0, 220, 240, 20, 0);
    }
    kb_draw_state_pop();
}

static char *secs(char *out, size_t cap, double tenths) {
    snprintf(out, cap, "%.1f s", tenths / 10.0);
    return out;
}

/* a popup's item */
static bool pick(st_app *a, const char *label, bool on) {
    mu_layout_row(&a->ui->mu, 1, (int[]){ px(a, 220) }, 0);
    if (!st_button_on(a->ui, label, on)) return false;
    mu_get_current_container(&a->ui->mu)->open = 0;
    return true;
}

/* a name chosen from a list (dialogues, sounds, variables, particles) */
static void name_menu(st_app *a, const char *key, char *ref, int n, const char *(*name_of)(const st_project *, int), const char *none) {
    mu_Context *ctx = &a->ui->mu;
    char t[120], popup[64];
    snprintf(popup, sizeof popup, "Scene menu %s", key);
    snprintf(t, sizeof t, "%s##%s", ref[0] ? ref : none, key);
    if (st_button(a->ui, t)) mu_open_popup(ctx, popup);
    if (mu_begin_popup(ctx, popup)) {
        for (int i = 0; i < n; i++) {
            const char *nm = name_of(&a->proj, i);
            snprintf(t, sizeof t, "%s##%s%d", nm, key, i);
            if (pick(a, t, !strcmp(ref, nm)) && strcmp(ref, nm)) {
                st_app_change(a);
                snprintf(cur(a)->cue[a->scene_cue].ref, ST_NAME_MAX, "%s", nm);
            }
        }
        if (!n) {
            mu_layout_row(ctx, 1, (int[]){ px(a, 220) }, 0);
            mu_label(ctx, "(none in the project yet)");
        }
        mu_end_popup(ctx);
    }
}

static const char *dlg_name(const st_project *p, int i) { return p->dlg[i].name; }
static const char *var_name(const st_project *p, int i) { return p->var[i].name; }
static const char *pfx_name(const st_project *p, int i) { return p->pfx[i].name; }
/* every sound: effects, audio, tunes, songs */
static const char *sound_name(const st_project *p, int i) {
    if (i < p->nsfx) return p->sfx[i].name;
    i -= p->nsfx;
    if (i < p->naudio) return p->audio[i].name;
    i -= p->naudio;
    if (i < p->ntune) return p->tune[i].name;
    return p->song[i - p->ntune].name;
}

/* ------------------------------------------------------------------ the timeline */
#define ROW_LABEL 130

static double time_at(int x, mu_Rect r, double span) {
    double t = (x - r.x) * span / (r.w > 1 ? r.w : 1);
    return t < 0 ? 0 : t;
}
static int x_of(double t, mu_Rect r, double span) { return r.x + (int)(t * r.w / span); }

static void timeline(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_scene *s = cur(a);
    double span = st_scene_end(s) + 10;
    int rh = px(a, 22);
    int nrows = 2 + s->nact + 1;   /* the ruler, the camera, the objects, the cues */
    char t[160];
    mu_Rect area = { 0, 0, 0, 0 };
    for (int row = -1; row < nrows - 1; row++) {
        mu_layout_row(ctx, 2, (int[]){ px(a, ROW_LABEL), -1 }, rh);
        if (row < 0) mu_label(ctx, "Time");
        else if (row == 0) mu_label(ctx, "Camera");
        else if (row <= s->nact) {
            int o = s->act[row - 1].obj;
            snprintf(t, sizeof t, "%s", o >= 0 && o < a->proj.nobj ? a->proj.obj[o].name : "?");
            mu_label(ctx, t);
        } else mu_label(ctx, "Cues");
        mu_Rect r = mu_layout_next(ctx);
        if (row < 0) area = r;
        bool chosen = row >= 0 && row == a->scene_row;
        mu_draw_rect(ctx, r, row < 0 ? mu_color(40, 36, 56, 255) : chosen ? mu_color(52, 44, 80, 255) : mu_color(30, 28, 42, 255));
        char key[40];
        snprintf(key, sizeof key, "Scene row %d", row);
        st_ui_register(a->ui, key, r);
        if (row < 0) {   /* the ruler: a mark each second */
            for (int sec = 0; sec * 10 <= span; sec++) {
                int x = x_of(sec * 10, r, span);
                mu_draw_rect(ctx, mu_rect(x, r.y + r.h - 6, 1, 6), mu_color(150, 140, 190, 255));
                snprintf(t, sizeof t, "%d", sec);
                mu_draw_text(ctx, ctx->style->font, t, -1, mu_vec2(x + 2, r.y + 2), mu_color(150, 140, 190, 255));
            }
            int end = x_of(st_scene_end(s), r, span);
            mu_draw_rect(ctx, mu_rect(end, r.y, 2, r.h), mu_color(220, 120, 140, 255));
        } else if (row <= s->nact) {
            int *n;
            st_skey *k = row_keys(s, row, &n);
            for (int i = 0; i < *n; i++) {
                if (i + 1 < *n) mu_draw_rect(ctx, mu_rect(x_of(k[i].t, r, span), r.y + r.h / 2, x_of(k[i + 1].t, r, span) - x_of(k[i].t, r, span), 1),
                                             mu_color(110, 100, 150, 255));
                bool sel = chosen && a->scene_key == i && a->scene_cue < 0;
                int x = x_of(k[i].t, r, span);
                mu_draw_rect(ctx, mu_rect(x - 4, r.y + r.h / 2 - 4, 9, 9), sel ? mu_color(255, 220, 120, 255) : k[i].smooth ? mu_color(150, 220, 200, 255)
                                                                                                                       : mu_color(200, 180, 255, 255));
                snprintf(key, sizeof key, "Scene key %d %d", row, i);
                st_ui_register(a->ui, key, mu_rect(x - 4, r.y + r.h / 2 - 4, 9, 9));
            }
        } else {
            for (int i = 0; i < s->ncue; i++) {
                int x = x_of(s->cue[i].t, r, span);
                bool sel = a->scene_row == nrows - 2 && a->scene_cue == i;
                mu_draw_rect(ctx, mu_rect(x - 1, r.y + 2, 3, r.h - 4), sel ? mu_color(255, 220, 120, 255) : mu_color(240, 150, 190, 255));
                char letter[2] = { st_cue_names[s->cue[i].kind][0], 0 };
                if (s->cue[i].kind == ST_CUE_SET_VAR) letter[0] = 'V';
                if (s->cue[i].kind == ST_CUE_MUSIC) letter[0] = 'M';
                if (s->cue[i].kind == ST_CUE_SHAKE) letter[0] = 'K';
                mu_draw_text(ctx, ctx->style->font, letter, -1, mu_vec2(x + 3, r.y + 3), mu_color(240, 200, 220, 255));
                snprintf(key, sizeof key, "Scene cue %d", i);
                st_ui_register(a->ui, key, mu_rect(x - 4, r.y, 9, r.h));
            }
        }
        /* the mouse: a key or cue taken hold of, or the playhead moved */
        snprintf(key, sizeof key, "Scene row %d", row);
        mu_Id id = mu_get_id(ctx, key, (int)strlen(key));
        mu_update_control(ctx, id, r, MU_OPT_HOLDFOCUS);
        if (ctx->focus == id && ctx->mouse_pressed == MU_MOUSE_LEFT) {
            int mx = ctx->mouse_pos.x;
            a->scene_drag = DRAG_SCRUB;
            if (row >= 0) { a->scene_row = row; a->scene_key = -1; a->scene_cue = -1; }
            if (row >= 0 && row <= s->nact) {
                int *n;
                st_skey *k = row_keys(s, row, &n);
                for (int i = 0; i < *n; i++)
                    if (abs(x_of(k[i].t, r, span) - mx) <= 5) { a->scene_key = i; a->scene_drag = DRAG_KEY; a->scene_t = k[i].t; break; }
            } else if (row > s->nact) {
                for (int i = 0; i < s->ncue; i++)
                    if (abs(x_of(s->cue[i].t, r, span) - mx) <= 5) { a->scene_cue = i; a->scene_drag = DRAG_CUE; a->scene_t = s->cue[i].t; break; }
            }
            if (a->scene_drag == DRAG_SCRUB) { a->scene_t = time_at(mx, r, span); a->scene_playing = false; }
            a->scene_span = span;
            a->scene_x0 = r.x;
            a->scene_w = r.w;
        }
    }
    /* dragging: on any row, the time follows the mouse */
    if (a->scene_drag == DRAG_SCRUB || a->scene_drag == DRAG_KEY || a->scene_drag == DRAG_CUE) {
        if (!(ctx->mouse_down & MU_MOUSE_LEFT)) a->scene_drag = DRAG_NONE;
        else {
            mu_Rect r = mu_rect(a->scene_x0, 0, a->scene_w, 1);
            double tm = time_at(ctx->mouse_pos.x, r, a->scene_span);
            int tt = (int)floor(tm + 0.5);
            if (a->scene_drag == DRAG_SCRUB) a->scene_t = tm;
            else if (a->scene_drag == DRAG_KEY) {
                int *n;
                st_skey *k = row_keys(s, a->scene_row, &n);
                if (k && a->scene_key >= 0 && a->scene_key < *n && k[a->scene_key].t != tt) {
                    st_app_change_grouped(a);
                    s = cur(a);
                    k = row_keys(s, a->scene_row, &n);
                    st_skey moved = k[a->scene_key];
                    moved.t = tt;
                    st_scene_delete_key(k, n, a->scene_key);
                    a->scene_key = st_scene_add_key(k, n, moved.t, moved.x, moved.y);
                    if (a->scene_key >= 0) k[a->scene_key].smooth = moved.smooth;
                }
                a->scene_t = tt;
            } else if (a->scene_cue >= 0 && a->scene_cue < s->ncue && s->cue[a->scene_cue].t != tt) {
                st_app_change_grouped(a);
                s = cur(a);
                st_cue moved = s->cue[a->scene_cue];
                moved.t = tt;
                st_scene_delete_cue(s, a->scene_cue);
                int at = 0;   /* back in time order */
                while (at < s->ncue && s->cue[at].t <= tt) at++;
                memmove(&s->cue[at + 1], &s->cue[at], (size_t)(s->ncue - at) * sizeof s->cue[0]);
                s->cue[at] = moved;
                s->ncue++;
                a->scene_cue = at;
                a->scene_t = tt;
            }
        }
    }
    /* the playhead, down every row */
    if (area.w > 0) {
        int x = x_of(a->scene_t, area, span);
        mu_draw_rect(ctx, mu_rect(x, area.y, 2, (rh + ctx->style->spacing) * nrows), mu_color(255, 230, 140, 255));
    }
}

/* ------------------------------------------------------------------ the chosen key, object or cue */
static void key_settings(st_app *a, st_skey *k) {
    mu_Context *ctx = &a->ui->mu;
    mu_layout_row(ctx, 4, (int[]){ px(a, 90), px(a, 70), px(a, 60), -1 }, 0);
    mu_label(ctx, "At");
    int t = k->t;
    if (st_tenths_field(a, "Scene key time", &t, 0, 100000) && t != k->t) {
        st_scene *s = cur(a);
        int *n;
        st_skey *ks = row_keys(s, a->scene_row, &n);
        st_skey moved = *k;
        st_scene_delete_key(ks, n, a->scene_key);
        a->scene_key = st_scene_add_key(ks, n, t, moved.x, moved.y);
        if (a->scene_key >= 0) ks[a->scene_key].smooth = moved.smooth;
        a->scene_t = t;
        return;
    }
    mu_label(ctx, "s");
    mu_label(ctx, "");
    mu_layout_row(ctx, 5, (int[]){ px(a, 90), px(a, 20), px(a, 70), px(a, 20), px(a, 70) }, 0);
    mu_label(ctx, a->scene_row == 0 ? "Looks at" : "Stands at");
    mu_label(ctx, "x");
    st_number_field(a, "Scene key x", &k->x, -100000, 100000);
    mu_label(ctx, "y");
    st_number_field(a, "Scene key y", &k->y, -100000, 100000);
    mu_layout_row(ctx, 2, (int[]){ px(a, 170), px(a, 120) }, 0);
    if (st_button_on(a->ui, k->smooth ? "Smooth: on##scenekey" : "Smooth: off##scenekey", k->smooth)) {
        bool was = k->smooth;
        st_app_change(a);
        st_scene *s = cur(a);
        int *n;
        st_skey *ks = row_keys(s, a->scene_row, &n);
        ks[a->scene_key].smooth = !was;
        return;
    }
    if (st_button(a->ui, "Delete key")) {
        st_app_change(a);
        st_scene *s = cur(a);
        int *n;
        st_skey *ks = row_keys(s, a->scene_row, &n);
        st_scene_delete_key(ks, n, a->scene_key);
        a->scene_key = -1;
        return;
    }
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    mu_label(ctx, "Drag on the preview to move it. Smooth: it slows into this key.");
}

static void cue_settings(st_app *a, int ci) {
    mu_Context *ctx = &a->ui->mu;
    st_project *p = &a->proj;
    st_scene *s = cur(a);
    st_cue *c = &s->cue[ci];
    char t[120];
    mu_layout_row(ctx, 3, (int[]){ px(a, 90), px(a, 70), -1 }, 0);
    mu_label(ctx, "At");
    int tt = c->t;
    if (st_tenths_field(a, "Scene cue time", &tt, 0, 100000) && tt != c->t) {
        st_cue moved = *c;
        moved.t = tt;
        st_scene_delete_cue(s, ci);
        int at = 0;
        while (at < s->ncue && s->cue[at].t <= tt) at++;
        memmove(&s->cue[at + 1], &s->cue[at], (size_t)(s->ncue - at) * sizeof s->cue[0]);
        s->cue[at] = moved;
        s->ncue++;
        a->scene_cue = at;
        a->scene_t = tt;
        return;
    }
    snprintf(t, sizeof t, "s: %s", st_cue_names[c->kind]);
    mu_label(ctx, t);
    switch (c->kind) {
    case ST_CUE_DIALOGUE:
        mu_layout_row(ctx, 2, (int[]){ px(a, 90), px(a, 220) }, 0);
        mu_label(ctx, "Dialogue");
        name_menu(a, "cuedlg", c->ref, p->ndlg, dlg_name, "(choose a dialogue)");
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        mu_label(ctx, "The cutscene waits until the talk is over.");
        break;
    case ST_CUE_MESSAGE:
        mu_layout_row(ctx, 2, (int[]){ px(a, 90), px(a, 260) }, 0);
        mu_label(ctx, "Words");
        st_inline_text(a, "Scene cue text", c->text, ST_TEXT_MAX);
        mu_layout_row(ctx, 3, (int[]){ px(a, 90), px(a, 70), -1 }, 0);
        mu_label(ctx, "For");
        st_tenths_field(a, "Scene cue a", &cur(a)->cue[ci].a, 1, 600);
        mu_label(ctx, "seconds");
        break;
    case ST_CUE_SOUND: case ST_CUE_MUSIC:
        mu_layout_row(ctx, 2, (int[]){ px(a, 90), px(a, 220) }, 0);
        mu_label(ctx, c->kind == ST_CUE_SOUND ? "Sound" : "Music");
        name_menu(a, "cuesnd", c->ref, p->nsfx + p->naudio + p->ntune + p->nsong, sound_name, "(choose a sound)");
        break;
    case ST_CUE_WAIT:
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        mu_label(ctx, "The cutscene waits here until A is pressed (\"A >\" blinks).");
        break;
    case ST_CUE_SET_VAR:
        mu_layout_row(ctx, 4, (int[]){ px(a, 90), px(a, 180), px(a, 24), px(a, 80) }, 0);
        mu_label(ctx, "Variable");
        name_menu(a, "cuevar", c->ref, p->nvar, var_name, "(choose a variable)");
        mu_label(ctx, "to");
        st_number_field(a, "Scene cue a", &cur(a)->cue[ci].a, -1000000000, 1000000000);
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        mu_label(ctx, "Skipping the cutscene still sets it.");
        break;
    case ST_CUE_SHAKE:
        mu_layout_row(ctx, 3, (int[]){ px(a, 90), px(a, 70), -1 }, 0);
        mu_label(ctx, "For");
        st_tenths_field(a, "Scene cue a", &c->a, 1, 600);
        mu_label(ctx, "seconds");
        break;
    case ST_CUE_FLASH:
        mu_layout_row(ctx, 5, (int[]){ px(a, 90), px(a, 60), px(a, 40), px(a, 70), -1 }, 0);
        mu_label(ctx, "Colour");
        st_number_field(a, "Scene cue a", &c->a, 0, 4);
        mu_label(ctx, "for");
        st_tenths_field(a, "Scene cue b", &cur(a)->cue[ci].b, 1, 600);
        mu_label(ctx, "seconds");
        break;
    case ST_CUE_PARTICLES:
        mu_layout_row(ctx, 2, (int[]){ px(a, 90), px(a, 220) }, 0);
        mu_label(ctx, "Particles");
        name_menu(a, "cuepfx", c->ref, p->npfx, pfx_name, "(choose particles)");
        mu_layout_row(ctx, 5, (int[]){ px(a, 90), px(a, 20), px(a, 70), px(a, 20), px(a, 70) }, 0);
        mu_label(ctx, "At");
        mu_label(ctx, "x");
        st_number_field(a, "Scene cue a", &cur(a)->cue[ci].a, -100000, 100000);
        mu_label(ctx, "y");
        st_number_field(a, "Scene cue b", &cur(a)->cue[ci].b, -100000, 100000);
        break;
    case ST_CUE_LUA:
        mu_layout_row(ctx, 2, (int[]){ px(a, 90), -1 }, 0);
        mu_label(ctx, "Lua");
        st_inline_text(a, "Scene cue text", c->text, ST_TEXT_MAX);
        break;
    default: break;
    }
    mu_layout_row(ctx, 1, (int[]){ px(a, 170) }, 0);
    if (st_button(a->ui, "Delete cue")) {
        st_app_change(a);
        st_scene_delete_cue(cur(a), ci);
        a->scene_cue = -1;
    }
}

/* ------------------------------------------------------------------ the page */
void st_scene_page(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_project *p = &a->proj;
    st_scene *s = cur(a);
    if (!s) return;
    char t[200], b1[24], b2[24];
    snprintf(t, sizeof t, "Cutscene: %s", s->name);
    st_heading(a->ui, t);
    double end = st_scene_end(s);
    /* playing: the playhead moves on in real time */
    if (a->scene_playing) {
        a->scene_t += (a->now - a->scene_clock) * 10;
        if (a->scene_t >= end) { a->scene_t = end; a->scene_playing = false; }
    }
    a->scene_clock = a->now;
    if (a->scene_t > end + 10) a->scene_t = end;
    if (a->scene_row > s->nact + 1) a->scene_row = 0;
    if (a->scene_cue >= s->ncue) a->scene_cue = -1;
    int size = px(a, 360);
    mu_layout_row(ctx, 2, (int[]){ size + 2 * ctx->style->padding, -1 }, 0);
    mu_layout_begin_column(ctx);
    draw_preview(a, s, a->scene_t);
    mu_layout_row(ctx, 1, (int[]){ size }, size);
    mu_Rect r = mu_layout_next(ctx);
    int pal = s->map >= 0 && s->map < p->nmap ? p->map[s->map].pal : 0;
    st_image(a->ui, r, PIX, 240, 240, st_pal_colours(a, pal), false);
    st_ui_register(a->ui, "Scene preview", r);
    {   /* dragging on the preview moves the chosen key: an object follows the mouse; the camera's view does too */
        mu_Id id = mu_get_id(ctx, "Scene preview", 13);
        mu_update_control(ctx, id, r, MU_OPT_HOLDFOCUS);
        int *n = NULL;
        st_skey *k = a->scene_row <= s->nact ? row_keys(s, a->scene_row, &n) : NULL;
        bool has_key = k && a->scene_key >= 0 && a->scene_key < *n && a->scene_cue < 0;
        if (ctx->focus == id && ctx->mouse_pressed == MU_MOUSE_LEFT && has_key) {
            a->scene_drag = DRAG_VIEW;
            a->scene_mx = ctx->mouse_pos.x;
            a->scene_my = ctx->mouse_pos.y;
            a->scene_kx = k[a->scene_key].x;
            a->scene_ky = k[a->scene_key].y;
        }
        if (a->scene_drag == DRAG_VIEW) {
            if (!(ctx->mouse_down & MU_MOUSE_LEFT) || !has_key) a->scene_drag = DRAG_NONE;
            else {
                int dx = (ctx->mouse_pos.x - a->scene_mx) * 240 / r.w, dy = (ctx->mouse_pos.y - a->scene_my) * 240 / r.h;
                int sign = a->scene_row == 0 ? -1 : 1;   /* the camera moves the other way: the map follows the mouse */
                int nx = a->scene_kx + sign * dx, ny = a->scene_ky + sign * dy;
                if (nx != k[a->scene_key].x || ny != k[a->scene_key].y) {
                    st_app_change_grouped(a);
                    s = cur(a);
                    k = row_keys(s, a->scene_row, &n);
                    k[a->scene_key].x = nx;
                    k[a->scene_key].y = ny;
                }
            }
        }
    }
    int bw = px(a, 86);
    mu_layout_row(ctx, 4, (int[]){ bw, bw, bw, -1 }, 0);
    if (st_button(a->ui, a->scene_playing ? "Stop##scene" : "Play##scene")) {
        a->scene_playing = !a->scene_playing;
        if (a->scene_playing && a->scene_t >= end) a->scene_t = 0;
    }
    if (st_button(a->ui, "Start##scene")) { a->scene_t = 0; a->scene_playing = false; }
    if (st_button(a->ui, "End##scene")) { a->scene_t = end; a->scene_playing = false; }
    snprintf(t, sizeof t, "%s of %s", secs(b1, sizeof b1, a->scene_t), secs(b2, sizeof b2, end));
    mu_label(ctx, t);
    {   /* what happens now */
        const char *now = NULL;
        for (int i = 0; i < s->ncue; i++)
            if (s->cue[i].t <= a->scene_t + 1e-9 && a->scene_t - s->cue[i].t < 10) now = st_cue_names[s->cue[i].kind];
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        snprintf(t, sizeof t, "%s%s", now ? "Just now: " : "", now ? now : "Objects are shown in their first frame.");
        mu_label(ctx, t);
    }
    mu_layout_end_column(ctx);
    mu_layout_begin_column(ctx);
    /* the cutscene's settings */
    {
        char name[ST_NAME_MAX];
        mu_layout_row(ctx, 2, (int[]){ px(a, 90), px(a, 220) }, 0);
        mu_label(ctx, "Name");
        if (st_edit_text(a, "Cutscene name", s->name, name, sizeof name) && name[0] && strcmp(name, s->name)) {
            if (st_project_find_scene(p, name) >= 0) st_app_message(a, true, "Another cutscene is called \"%s\"", name);
            else {
                st_app_change_grouped(a);
                st_project_rename_scene(p, a->sel_scene, name);
            }
        }
        s = cur(a);
    }
    mu_layout_row(ctx, 2, (int[]){ px(a, 90), px(a, 220) }, 0);
    mu_label(ctx, "Map");
    snprintf(t, sizeof t, "%s##scenemap", s->map >= 0 && s->map < p->nmap ? p->map[s->map].name : "(choose a map)");
    if (st_button(a->ui, t)) mu_open_popup(ctx, "Scene map");
    if (mu_begin_popup(ctx, "Scene map")) {
        for (int m = 0; m < p->nmap; m++) {
            snprintf(t, sizeof t, "%s##scenemap%d", p->map[m].name, m);
            if (pick(a, t, s->map == m) && s->map != m) { st_app_change(a); cur(a)->map = m; }
        }
        mu_end_popup(ctx);
    }
    s = cur(a);
    mu_layout_row(ctx, 3, (int[]){ px(a, 90), px(a, 70), -1 }, 0);
    mu_label(ctx, "Length");
    st_tenths_field(a, "Cutscene length", &s->length, 1, 100000);
    mu_label(ctx, "seconds (or to its last key or cue)");
    s = cur(a);
    int ow = px(a, 120);
    mu_layout_row(ctx, 3, (int[]){ ow, ow, ow }, 0);
    if (st_button_on(a->ui, s->bars ? "Bars: on##scene" : "Bars: off##scene", s->bars)) { st_app_change(a); cur(a)->bars = !s->bars; }
    s = cur(a);
    if (st_button_on(a->ui, s->skip ? "Skip: START##scene" : "Skip: no##scene", s->skip)) { st_app_change(a); cur(a)->skip = !s->skip; }
    s = cur(a);
    if (st_button_on(a->ui, s->hide_hud ? "HUD: hidden##scene" : "HUD: shown##scene", !s->hide_hud)) { st_app_change(a); cur(a)->hide_hud = !s->hide_hud; }
    s = cur(a);
    /* adding at the playhead */
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    snprintf(t, sizeof t, "Add at %s:", secs(b1, sizeof b1, a->scene_t));
    mu_label(ctx, t);
    int at = (int)floor(a->scene_t + 0.5);
    mu_layout_row(ctx, 3, (int[]){ px(a, 130), px(a, 130), px(a, 130) }, 0);
    if (st_button(a->ui, "+ Camera key")) {
        int cx, cy;
        camera_at(p, s, a->scene_t, &cx, &cy);
        st_app_change(a);
        s = cur(a);
        int k = st_scene_add_key(s->cam, &s->ncam, at, cx + 120, cy + 120);
        if (k < 0) st_app_message(a, true, "A row holds up to %d keys", ST_SCENE_KEYS);
        else { a->scene_row = 0; a->scene_key = k; a->scene_cue = -1; }
    }
    if (st_button(a->ui, "+ Object##scene")) mu_open_popup(ctx, "Scene object");
    if (mu_begin_popup(ctx, "Scene object")) {
        for (int o = 0; o < p->nobj; o++) {
            snprintf(t, sizeof t, "%s##sceneobj%d", p->obj[o].name, o);
            if (pick(a, t, false)) {
                st_app_change(a);
                s = cur(a);
                int i = st_scene_add_actor(s, o);
                if (i < 0) st_app_message(a, true, "A cutscene moves up to %d objects", ST_SCENE_ACTORS);
                else {   /* its first key: where it is placed on the map (or the middle of the view) */
                    int pi = first_instance(p, s, o), cx, cy;
                    camera_at(p, s, a->scene_t, &cx, &cy);
                    int x = pi >= 0 ? p->map[s->map].inst[pi].x : cx + 120, y = pi >= 0 ? p->map[s->map].inst[pi].y : cy + 120;
                    st_scene_add_key(s->act[i].key, &s->act[i].nkeys, 0, x, y);
                    a->scene_row = i + 1;
                    a->scene_key = 0;
                    a->scene_cue = -1;
                }
            }
        }
        if (!p->nobj) {
            mu_layout_row(ctx, 1, (int[]){ px(a, 220) }, 0);
            mu_label(ctx, "Make one on the Objects tab");
        }
        mu_end_popup(ctx);
    }
    if (st_button(a->ui, "+ Cue##scene")) mu_open_popup(ctx, "Scene cue");
    if (mu_begin_popup(ctx, "Scene cue")) {
        for (int k = 0; k < ST_CUE_COUNT; k++) {
            snprintf(t, sizeof t, "%s##scenecue%d", st_cue_names[k], k);
            if (pick(a, t, false)) {
                st_app_change(a);
                s = cur(a);
                int c = st_scene_add_cue(s, at, k);
                if (c < 0) st_app_message(a, true, "A cutscene has up to %d cues", ST_SCENE_CUES);
                else { a->scene_row = s->nact + 1; a->scene_cue = c; a->scene_key = -1; }
            }
        }
        mu_end_popup(ctx);
    }
    s = cur(a);
    /* the chosen row: a key on it, or a cue */
    if (a->scene_row >= 1 && a->scene_row <= s->nact) {
        int o = s->act[a->scene_row - 1].obj;
        snprintf(t, sizeof t, "%s", o >= 0 && o < p->nobj ? p->obj[o].name : "?");
        st_heading(a->ui, t);
        mu_layout_row(ctx, 2, (int[]){ px(a, 130), px(a, 150) }, 0);
        if (st_button(a->ui, "+ Key here##scene")) {
            double x = 0, y = 0;
            st_sactor *ac = &s->act[a->scene_row - 1];
            st_scene_pos(ac->key, ac->nkeys, a->scene_t, &x, &y);
            st_app_change(a);
            s = cur(a);
            ac = &s->act[a->scene_row - 1];
            int k = st_scene_add_key(ac->key, &ac->nkeys, at, (int)floor(x), (int)floor(y));
            if (k < 0) st_app_message(a, true, "A row holds up to %d keys", ST_SCENE_KEYS);
            else { a->scene_key = k; a->scene_cue = -1; }
        }
        if (st_button(a->ui, "Take it out##scene")) {
            st_app_change(a);
            st_scene_delete_actor(cur(a), a->scene_row - 1);
            a->scene_row = 0;
            a->scene_key = -1;
        }
        s = cur(a);
    } else if (a->scene_row == 0) {
        st_heading(a->ui, "Camera");
        if (!s->ncam) {
            mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
            mu_label(ctx, "No keys: the camera stays on the player.");
        }
    }
    if (a->scene_row <= s->nact) {
        int *n;
        st_skey *k = row_keys(s, a->scene_row, &n);
        if (k && a->scene_key >= 0 && a->scene_key < *n) {
            snprintf(t, sizeof t, "Key %d", a->scene_key + 1);
            st_heading(a->ui, t);
            key_settings(a, &k[a->scene_key]);
        }
    } else if (a->scene_cue >= 0 && a->scene_cue < s->ncue) {
        st_heading(a->ui, "Cue");
        cue_settings(a, a->scene_cue);
    }
    mu_layout_end_column(ctx);
    /* the timeline, the whole width */
    st_heading(a->ui, "Timeline");
    if (cur(a)) timeline(a);
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    mu_label(ctx, "Click or drag along the top to move the playhead; drag a key or a cue to change its time.");
    mu_layout_row(ctx, 2, (int[]){ px(a, 200), -1 }, 0);
    if (st_button(a->ui, "Delete cutscene")) {
        st_app_change(a);
        st_project_delete_scene(p, a->sel_scene);
        if (a->sel_scene >= p->nscene) a->sel_scene = p->nscene - 1;
        if (a->sel_scene < 0) a->sel_scene = 0;
    }
    s = cur(a);
    if (s) {
        snprintf(t, sizeof t, "Play it with the event action Play a cutscene, or game.cutscene(\"%s\") in a script.", s->name);
        mu_label(ctx, t);
    }
}

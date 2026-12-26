/* Kirabako Studio: the particle designer (Art tab → Particles). Its preview runs the effect on the engine's own
 * particles with the settings the game gets (st_pfx_cfg) and the same timing (st_pfx_due, st_pfx_edge), so what it
 * shows is what the game shows. */
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "st_app_int.h"
#include "kirabako/kb_gfx2d.h"

static int px(st_app *a, int v) { return st_ui_px(a->ui, v); }

/* the preview's picture */
static uint8_t PIX[240 * 240];

/* the palette the preview shows: the first map's, or the first */
static int preview_palette(const st_app *a) { return a->proj.nmap > 0 ? a->proj.map[0].pal : 0; }

static void restart(st_app *a) {
    memset(&a->pfx_run, 0, sizeof a->pfx_run);
    a->pfx_again = 0;
}

/* runs the effect for the time that has passed (60 ticks a second, at most 8 at once) */
static void run_preview(st_app *a, const st_pfx *f) {
    if (!a->pfx_ps) a->pfx_ps = kb_particles_create(2048, 0x51A7u);
    if (!a->pfx_ps) return;
    /* drawn as a sprite: its frames, one after another over each particle's life */
    static kb_surface pic;
    static kb_sheet sheet;   /* (one column: a cell a frame) */
    const st_sprite *sp = f->sprite >= 0 && f->sprite < a->proj.nspr ? &a->proj.spr[f->sprite] : NULL;
    if (sp) {
        kb_surface_wrap(&pic, sp->px, sp->w, sp->h * sp->nframes, sp->w);
        sheet = (kb_sheet){ .image = &pic, .cell_w = sp->w, .cell_h = sp->h, .cols = 1, .rows = sp->nframes };
    }
    kb_particles_sheet(a->pfx_ps, sp ? &sheet : NULL, sp ? sp->nframes : 0);
    if (a->pfx_shown != a->sel_pfx + 1) {   /* another effect: start afresh */
        kb_particles_clear(a->pfx_ps);
        restart(a);
        a->pfx_shown = a->sel_pfx + 1;
        a->pfx_clock = a->now;
    }
    if (a->now - a->pfx_clock > 8.0 / 60) a->pfx_clock = a->now - 8.0 / 60;   /* after a pause: no catching up */
    kb_particle_cfg cfg = st_pfx_cfg(f);
    while (a->now - a->pfx_clock >= 1.0 / 60 - 1e-9) {
        a->pfx_clock += 1.0 / 60;
        if (a->pfx_run.done && a->pfx_ps->count == 0 && a->pfx_repeat) {   /* over: again, after a moment */
            if (a->pfx_again == 0) a->pfx_again = a->pfx_clock + 0.4;
            else if (a->pfx_clock >= a->pfx_again) restart(a);
        }
        int n = st_pfx_due(f, &a->pfx_run);
        if (n > 0 && f->kind == ST_PFX_WEATHER) {
            for (int i = 0; i < n; i++) {
                float x, y;
                st_pfx_edge(f, kb_rng_float(&a->pfx_rng), &x, &y);
                kb_particles_emit(a->pfx_ps, x, y, 1, &cfg);
            }
        } else if (n > 0) {
            kb_particles_emit(a->pfx_ps, a->pfx_x, a->pfx_y, n, &cfg);
        }
        kb_particles_update(a->pfx_ps);
    }
}

static void draw_preview(st_app *a) {
    static kb_surface s;
    kb_surface_wrap(&s, PIX, 240, 240, 240);
    kb_draw_state_push();
    kb_draw_state_reset();
    kb_target(&s);
    kb_cls((kb_color)a->pfx_bg);
    if (a->pfx_ps) kb_particles_draw(a->pfx_ps);
    kb_draw_state_pop();
}

/* five swatches of the preview's palette in a row; returns the slot clicked (-1 none) */
static int swatches(st_app *a, const char *key, int on) {
    mu_Context *ctx = &a->ui->mu;
    const uint32_t *pal = st_pal_colours(a, preview_palette(a));
    int hit = -1;
    for (int c = 0; c < 5; c++) {
        mu_Rect r = mu_layout_next(ctx);
        char k[64];
        snprintf(k, sizeof k, "%s %d", key, c);
        mu_Id id = mu_get_id(ctx, k, (int)strlen(k));
        mu_update_control(ctx, id, r, 0);
        if (ctx->mouse_pressed == MU_MOUSE_LEFT && ctx->focus == id) hit = c;
        st_swatch(a->ui, r, pal[c], on == c);
        st_ui_register(a->ui, k, r);
    }
    return hit;
}

/* a label, then a number field, then a few words after it */
static void number_row(st_app *a, const char *label, const char *key, int *v, int lo, int hi, const char *after, bool tenths) {
    mu_Context *ctx = &a->ui->mu;
    mu_layout_row(ctx, 3, (int[]){ px(a, 170), px(a, 70), -1 }, 0);
    mu_label(ctx, label);
    if (tenths) st_tenths_field(a, key, v, lo, hi);
    else st_number_field(a, key, v, lo, hi);
    mu_label(ctx, after);
}

/* two numbers: from .. to */
static void range_row(st_app *a, const char *label, const char *k1, int *v1, const char *k2, int *v2, int lo, int hi, const char *after,
                      bool tenths) {
    mu_Context *ctx = &a->ui->mu;
    mu_layout_row(ctx, 5, (int[]){ px(a, 170), px(a, 70), px(a, 24), px(a, 70), -1 }, 0);
    mu_label(ctx, label);
    if (tenths) st_tenths_field(a, k1, v1, lo, hi);
    else st_number_field(a, k1, v1, lo, hi);
    mu_label(ctx, "to");
    if (tenths) st_tenths_field(a, k2, v2, lo, hi);
    else st_number_field(a, k2, v2, lo, hi);
    mu_label(ctx, after);
}

void st_particles_page(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_project *p = &a->proj;
    if (a->sel_pfx < 0 || a->sel_pfx >= p->npfx) return;
    st_pfx *f = &p->pfx[a->sel_pfx];
    char t[200];
    snprintf(t, sizeof t, "Particles: %s", f->name);
    st_heading(a->ui, t);
    /* its name (events and maps follow a rename) */
    {
        char name[ST_NAME_MAX];
        mu_layout_row(ctx, 2, (int[]){ st_label_w(a), -1 }, 0);
        mu_label(ctx, "Name");
        if (st_edit_text(a, "Particles name", f->name, name, sizeof name) && name[0] && strcmp(name, f->name)) {
            if (st_project_find_pfx(p, name) >= 0) st_app_message(a, true, "Other particles are called \"%s\"", name);
            else {
                st_app_change_grouped(a);
                st_project_rename_pfx(&a->proj, a->sel_pfx, name);
            }
        }
        f = &p->pfx[a->sel_pfx];
    }
    /* the preview, and what it shows */
    run_preview(a, f);
    draw_preview(a);
    int pv = px(a, 300);
    /* two columns: the preview and its buttons; the settings */
    mu_layout_row(ctx, 2, (int[]){ pv + 2 * ctx->style->padding, -1 }, 0);
    mu_layout_begin_column(ctx);
    mu_layout_row(ctx, 1, (int[]){ pv }, pv);
    mu_Rect r = mu_layout_next(ctx);
    st_image(a->ui, r, PIX, 240, 240, st_pal_colours(a, preview_palette(a)), false);
    st_ui_register(a->ui, "Particles preview", r);
    {   /* a click (or a drag) moves where they start */
        mu_Id id = mu_get_id(ctx, "Particles preview", 17);
        mu_update_control(ctx, id, r, MU_OPT_HOLDFOCUS);
        if (ctx->focus == id && (ctx->mouse_down & MU_MOUSE_LEFT) && r.w > 0) {
            a->pfx_x = (float)((ctx->mouse_pos.x - r.x) * 240 / r.w);
            a->pfx_y = (float)((ctx->mouse_pos.y - r.y) * 240 / r.h);
            a->pfx_x = a->pfx_x < 0 ? 0 : a->pfx_x > 239 ? 239 : a->pfx_x;
            a->pfx_y = a->pfx_y < 0 ? 0 : a->pfx_y > 239 ? 239 : a->pfx_y;
        }
    }
    int half = (pv - ctx->style->spacing) / 2;
    mu_layout_row(ctx, 2, (int[]){ half, half }, 0);
    if (st_button(a->ui, "Again##pfx")) { kb_particles_clear(a->pfx_ps); restart(a); }
    if (st_button_on(a->ui, a->pfx_repeat ? "Repeat: on##pfx" : "Repeat: off##pfx", a->pfx_repeat)) a->pfx_repeat = !a->pfx_repeat;
    int sw = px(a, 26);
    mu_layout_row(ctx, 6, (int[]){ px(a, 90), sw, sw, sw, sw, sw }, sw);
    mu_label(ctx, "Background");
    int bg = swatches(a, "Preview background", a->pfx_bg);
    if (bg >= 0) a->pfx_bg = bg;
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    snprintf(t, sizeof t, "%d particles flying", a->pfx_ps ? a->pfx_ps->count : 0);
    mu_label(ctx, t);
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    mu_label(ctx, f->kind == ST_PFX_WEATHER ? "Weather fills the screen." : "Click the picture to move");
    if (f->kind != ST_PFX_WEATHER) {
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        mu_label(ctx, "where they start.");
    }
    mu_layout_row(ctx, 1, (int[]){ half }, 0);
    if (st_button(a->ui, "Mutate##pfx")) {
        st_app_change(a);
        st_pfx_mutate(&p->pfx[a->sel_pfx], &a->pfx_seed);
        restart(a);
    }
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    mu_label(ctx, "a little different each time");
    mu_layout_end_column(ctx);
    mu_layout_begin_column(ctx);
    f = &p->pfx[a->sel_pfx];
    /* start from a kind */
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    mu_label(ctx, "Start from:");
    int bw = px(a, 104);
    for (int row = 0; row < 2; row++) {
        mu_layout_row(ctx, 5, (int[]){ bw, bw, bw, bw, bw }, 0);
        for (int k = row * 5; k < row * 5 + 5 && k < ST_PFXP_COUNT; k++) {
            snprintf(t, sizeof t, "%s##pfxp", st_pfx_preset_names[k]);
            if (st_button(a->ui, t)) {
                st_app_change(a);
                st_pfx_preset(&p->pfx[a->sel_pfx], k);
                kb_particles_clear(a->pfx_ps);
                restart(a);
            }
        }
    }
    f = &p->pfx[a->sel_pfx];
    /* what kind */
    mu_layout_row(ctx, 4, (int[]){ px(a, 170), bw, bw, bw }, 0);
    mu_label(ctx, "It is");
    for (int k = 0; k < ST_PFX_KIND_COUNT; k++) {
        snprintf(t, sizeof t, "%s##pfxk", st_pfx_kind_names[k]);
        if (st_button_on(a->ui, t, f->kind == k) && f->kind != k) {
            st_app_change(a);
            p->pfx[a->sel_pfx].kind = k;
            restart(a);
        }
    }
    f = &p->pfx[a->sel_pfx];
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    mu_label(ctx, f->kind == ST_PFX_BURST ? "A burst: all of them at once, then it is over (a sparkle, an explosion)."
                  : f->kind == ST_PFX_STREAM ? "A stream: a few every moment at its place, following what it was started on (smoke, fire)."
                  : "Weather: across the whole screen from the edge they move away from (rain, snow, bubbles).");
    /* how many, how long */
    if (f->kind == ST_PFX_BURST) number_row(a, "Particles", "pfx count", &f->count, 1, 500, "at once", false);
    else number_row(a, "Particles", "pfx rate", &f->rate, 1, 600, "a second", false);
    f = &p->pfx[a->sel_pfx];
    if (f->kind == ST_PFX_STREAM) number_row(a, "For", "pfx duration", &f->duration, 0, 6000, "seconds (0: until stopped)", true);
    f = &p->pfx[a->sel_pfx];
    /* how they move */
    number_row(a, "Direction", "pfx angle", &f->angle, 0, 359, "degrees: 0 right, 90 down, 180 left, 270 up", false);
    f = &p->pfx[a->sel_pfx];
    number_row(a, "Spread", "pfx spread", &f->spread, 0, 180, "degrees either side (180: every way)", false);
    f = &p->pfx[a->sel_pfx];
    range_row(a, "Speed", "pfx speed min", &f->speed_min, "pfx speed max", &f->speed_max, 0, 600, "pixels a second", false);
    f = &p->pfx[a->sel_pfx];
    number_row(a, "Gravity", "pfx gravity", &f->gravity, -600, 600, "pulls down (less than 0: they rise)", false);
    f = &p->pfx[a->sel_pfx];
    number_row(a, "Slowing", "pfx drag", &f->drag, 0, 100, "percent of their speed lost each second", false);
    f = &p->pfx[a->sel_pfx];
    range_row(a, "Each lives", "pfx life min", &f->life_min, "pfx life max", &f->life_max, 1, 200, "seconds", true);
    f = &p->pfx[a->sel_pfx];
    number_row(a, "Size", "pfx size", &f->size, 1, 8, "pixels across", false);
    f = &p->pfx[a->sel_pfx];
    number_row(a, "Start spread", "pfx jitter", &f->jitter, 0, 120, "pixels from the place, at most", false);
    f = &p->pfx[a->sel_pfx];
    if (f->speed_max < f->speed_min) f->speed_max = f->speed_min;   /* (part of the same change) */
    if (f->life_max < f->life_min) f->life_max = f->life_min;
    /* a sprite instead of squares */
    mu_layout_row(ctx, 3, (int[]){ px(a, 170), px(a, 200), -1 }, 0);
    mu_label(ctx, "Drawn as");
    snprintf(t, sizeof t, "%s##pfxspr", f->sprite >= 0 && f->sprite < p->nspr ? p->spr[f->sprite].name : "(squares)");
    if (st_menu(a, t, "Particle picture")) {
        for (int k = -1; k < p->nspr; k++) {
            snprintf(t, sizeof t, "%s##pfxspr%d", k < 0 ? "(squares)" : p->spr[k].name, k);
            if (st_menu_item(a, t, f->sprite == k, px(a, 220)) && f->sprite != k) {
                st_app_change(a);
                p->pfx[a->sel_pfx].sprite = k;
            }
        }
        mu_end_popup(ctx);
    }
    f = &p->pfx[a->sel_pfx];
    mu_label(ctx, f->sprite >= 0 ? "its frames play once over each particle's life" : "or any sprite: leaves, hearts, coins, smoke");
    /* colours, one after another over each particle's life */
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    mu_label(ctx, f->sprite >= 0 ? "Size and colours are for squares; a sprite has its own." : "Colours, one after another as each particle gets older:");
    for (int k = 0; f->sprite < 0 && k < f->ncolors; k++) {
        mu_layout_row(ctx, 6, (int[]){ px(a, 170), sw, sw, sw, sw, sw }, sw);
        snprintf(t, sizeof t, k == 0 ? "First" : k == f->ncolors - 1 ? "Last" : "Then");
        mu_label(ctx, t);
        char key[40];
        snprintf(key, sizeof key, "Particle colour %d", k + 1);
        int c = swatches(a, key, f->colors[k]);
        if (c >= 0 && c != f->colors[k]) {
            st_app_change(a);
            p->pfx[a->sel_pfx].colors[k] = (uint8_t)c;
        }
        f = &p->pfx[a->sel_pfx];
    }
    if (f->sprite < 0) {
    mu_layout_row(ctx, 2, (int[]){ bw, bw }, 0);
    if (st_button(a->ui, "+ Colour##pfx") && f->ncolors < 4) {
        st_app_change(a);
        f = &p->pfx[a->sel_pfx];
        f->colors[f->ncolors] = f->colors[f->ncolors - 1] > 0 ? (uint8_t)(f->colors[f->ncolors - 1] - 1) : 0;
        f->ncolors++;
    }
    f = &p->pfx[a->sel_pfx];
    if (st_button(a->ui, "- Colour##pfx") && f->ncolors > 1) {
        st_app_change(a);
        p->pfx[a->sel_pfx].ncolors--;
    }
    }
    /* where it is used */
    f = &p->pfx[a->sel_pfx];
    int uses = 0;
    for (int i = 0; i < p->nev; i++)
        for (int k = 0; k < p->ev[i].nact; k++)
            if ((p->ev[i].act[k].kind == ST_ACT_PARTICLES || p->ev[i].act[k].kind == ST_ACT_STOP_PARTICLES) && !strcmp(p->ev[i].act[k].ref, f->name)) uses++;
    int maps = 0;
    for (int m = 0; m < p->nmap; m++) maps += !strcmp(p->map[m].weather, f->name);
    snprintf(t, sizeof t, "Used by %d event action%s and %d map%s. In a script: game.particles(\"%s\", x, y)", uses, uses == 1 ? "" : "s", maps,
             maps == 1 ? "" : "s", f->name);
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    mu_label(ctx, t);
    mu_layout_row(ctx, 1, (int[]){ px(a, 200) }, 0);
    if (st_button(a->ui, "Delete particles")) {
        st_app_change(a);
        st_project_delete_pfx(&a->proj, a->sel_pfx);
        if (a->sel_pfx >= a->proj.npfx) a->sel_pfx = a->proj.npfx - 1;
        if (a->sel_pfx < 0) a->sel_pfx = 0;
        a->pfx_shown = 0;
    }
    mu_layout_end_column(ctx);
}

/* Kirabako Studio: the Tutorial window (your first game, a step at a time, ticked off from the project, pointing at
 * the button to press) and the Event reference window. */
#define _POSIX_C_SOURCE 200809L
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "st_app_int.h"

static int px(st_app *a, int v) { return st_ui_px(a->ui, v); }

static bool contains(const char *hay, const char *needle) {
    if (!needle[0]) return true;
    size_t n = strlen(needle);
    for (const char *h = hay; *h; h++) {
        size_t k = 0;
        while (k < n && h[k] && tolower((unsigned char)h[k]) == tolower((unsigned char)needle[k])) k++;
        if (k == n) return true;
    }
    return false;
}

/* the reference's text without Markdown's * and ** */
static void plain(char *out, size_t cap, const char *in) {
    size_t o = 0;
    for (const char *c = in; *c && o + 1 < cap; c++) if (*c != '*') out[o++] = *c;
    out[o] = 0;
}

static int float_w, float_h;   /* the size the open one was given */

/* a floating window kept on the screen, w by h until its corner is dragged (then *uw by *uh); false if microui does not draw it this frame */
static bool begin_float(st_app *a, const char *title, int *x, int *y, int *uw, int *uh, int w, int h, int W, int H, int dx, int dy) {
    mu_Context *ctx = &a->ui->mu;
    if (*uw > 0) { w = mu_clamp(*uw, px(a, 280), W); h = mu_clamp(*uh, px(a, 200), H); }
    if (*x < 0 || *y < 0) { *x = dx; *y = dy; }
    if (*x > W - px(a, 80)) *x = W - px(a, 80);
    if (*y > H - px(a, 60)) *y = H - px(a, 60);
    if (*x < 0) *x = 0;
    if (*y < 0) *y = 0;
    mu_Container *cnt = mu_get_container(ctx, title);
    if (cnt) cnt->rect = mu_rect(*x, *y, w, h);
    if (!mu_begin_window_ex(ctx, title, mu_rect(*x, *y, w, h), MU_OPT_NOCLOSE)) return false;
    float_w = w;
    float_h = h;
    mu_bring_to_front(ctx, mu_get_current_container(ctx));
    return true;
}
static void end_float(st_app *a, int *x, int *y, int *uw, int *uh, const char *corner) {
    mu_Container *cnt = mu_get_current_container(&a->ui->mu);
    if (cnt->rect.w != float_w || cnt->rect.h != float_h) { *uw = cnt->rect.w; *uh = cnt->rect.h; }   /* its corner was dragged */
    st_grip(a->ui, corner);
    *x = cnt->rect.x;
    *y = cnt->rect.y;
    mu_end_window(&a->ui->mu);
}

/* ------------------------------------------------------------------ the tutorial */
static st_view view_named(const char *go) {
    static const struct { const char *id; st_view v; } V[] = {
        { "guide", ST_VIEW_GUIDE }, { "settings", ST_VIEW_SETTINGS }, { "screens", ST_VIEW_SCREENS }, { "vars", ST_VIEW_VARS },
        { "palette", ST_VIEW_PALETTE }, { "export", ST_VIEW_EXPORT }, { "sprite", ST_VIEW_SPRITE }, { "tileset", ST_VIEW_TILESET },
        { "sfx", ST_VIEW_SFX }, { "map", ST_VIEW_MAP }, { "object", ST_VIEW_OBJECT },
    };
    for (size_t i = 0; i < sizeof V / sizeof V[0]; i++) if (!strcmp(V[i].id, go)) return V[i].v;
    return ST_VIEW_COUNT;
}

void st_app_tutorial(st_app *a, bool open) {
    a->tut_open = open;
    int n = st_tutorial_steps(NULL);
    if (a->tut_step < 0 || a->tut_step >= n) a->tut_step = 0;
}

void st_app_tutorial_show_me(st_app *a) {
    const st_tut_step *s;
    int n = st_tutorial_steps(&s);
    if (a->tut_step < 0 || a->tut_step >= n) return;
    st_view v = view_named(s[a->tut_step].go);
    if (v != ST_VIEW_COUNT) st_app_show(a, v);
}

static bool find_point(const st_ui *ui, const char *point, st_rect *out);
/* a step can point at a few buttons, "A | B": where those on screen are (up to 4) */
static int points(const st_ui *ui, const char *list, st_rect *out) {
    int n = 0;
    char one[64];
    for (const char *c = list; *c && n < 4; ) {
        const char *bar = strstr(c, " | ");
        size_t len = bar ? (size_t)(bar - c) : strlen(c);
        snprintf(one, sizeof one, "%.*s", (int)len, c);
        if (one[0] && find_point(ui, one, &out[n])) n++;
        c += len + (bar ? 3 : 0);
    }
    return n;
}
static bool overlap(st_rect r, int x, int y, int w, int h) { return r.x < x + w && x < r.x + r.w && r.y < y + h && y < r.y + r.h; }

void st_tutorial_window(st_app *a, int W, int H, int topH) {
    if (!a->tut_open || !a->has_project) return;
    mu_Context *ctx = &a->ui->mu;
    const st_tut_step *s;
    int n = st_tutorial_steps(&s);
    if (n <= 0) return;
    if (a->tut_step < 0 || a->tut_step >= n) a->tut_step = 0;
    int w = px(a, 400), h = px(a, 380);
    if (w > W - px(a, 40)) w = W - px(a, 40);
    if (h > H - topH - px(a, 40)) h = H - topH - px(a, 40);
    if (a->tut_w > 0) { w = a->tut_w; h = a->tut_h; }
    const char *title = "Tutorial: your first game";
    /* never over the button it points at: the editors are drawn already, so it can be found; if the window would
     * cover it, the window moves to the first corner that does not */
    st_rect pr[4];
    int np = a->tut_x >= 0 && !st_tutorial_step_done(&a->proj, a->tut_step, a->tut_session) ? points(a->ui, s[a->tut_step].point, pr) : 0;
    bool covered = false;
    for (int i = 0; i < np; i++) covered |= overlap(pr[i], a->tut_x, a->tut_y, w, h);
    if (covered) {
        int m = px(a, 20), left = px(a, 260);
        const int cx[4] = { W - w - m, left, W - w - m, left }, cy[4] = { H - h - topH - px(a, 16), H - h - topH - px(a, 16), topH + m, topH + m };
        for (int k = 0; k < 4; k++) {
            bool clear = true;
            for (int i = 0; i < np; i++) clear &= !overlap(pr[i], cx[k], cy[k], w, h);
            if (clear) { a->tut_x = cx[k]; a->tut_y = cy[k]; break; }
        }
    }
    if (!begin_float(a, title, &a->tut_x, &a->tut_y, &a->tut_w, &a->tut_h, w, h, W, H, W - w - px(a, 20), H - h - topH - px(a, 16))) return;
    st_ui_register(a->ui, "Tutorial window", mu_get_current_container(ctx)->rect);
    const st_tut_step *st = &s[a->tut_step];
    bool done = st_tutorial_step_done(&a->proj, a->tut_step, a->tut_session);
    int ndone = 0, left = 0;
    for (int i = 0; i < n; i++) {
        bool d = st_tutorial_step_done(&a->proj, i, a->tut_session);
        ndone += d;
        if (!d) left += s[i].minutes;
    }
    char line[200];
    snprintf(line, sizeof line, "Step %d of %d · %s", a->tut_step + 1, n, st->chapter);
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    st_note(a, line);
    st_heading(a->ui, st->title);
    /* the words */
    int bh = st_row_h(a) * 3 + 4 * ctx->style->spacing;
    mu_layout_row(ctx, 1, (int[]){ -1 }, h - bh - st_row_h(a) * 3 - px(a, 24));
    mu_begin_panel(ctx, "Tutorial words");
    for (const char *c = st->words; *c; ) {
        const char *e = strchr(c, '\n');
        size_t len = e ? (size_t)(e - c) : strlen(c);
        char para[ST_TUT_TEXT];
        snprintf(para, sizeof para, "%.*s", (int)len, c);
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        mu_text(ctx, para);
        mu_layout_row(ctx, 1, (int[]){ -1 }, px(a, 4));
        mu_layout_next(ctx);
        c += len + (e ? 1 : 0);
    }
    mu_end_panel(ctx);
    /* done or not, and the buttons */
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    mu_Rect r = mu_layout_next(ctx);
    const char *state = !strcmp(st->id, "read") ? "Read it, then Next." : done ? "Done! Press Next." : "To do: the Studio ticks it off when it is done.";
    mu_draw_text(ctx, a->ui->font, state, -1, mu_vec2(r.x, r.y + (r.h - st_font_height(a->ui->font)) / 2),
                 done && strcmp(st->id, "read") ? mu_color(150, 220, 160, 255) : mu_color(205, 185, 255, 255));
    st_ui_register(a->ui, done ? "Tutorial: done" : "Tutorial: to do", r);
    int bw = (w - 4 * ctx->style->padding - 3 * ctx->style->spacing) / 4;
    mu_layout_row(ctx, 4, (int[]){ bw, bw, bw, -1 }, 0);
    if (st_button(a->ui, "< Back##tut") && a->tut_step > 0) a->tut_step--;
    if (view_named(st->go) != ST_VIEW_COUNT) { if (st_button(a->ui, "Show me##tut")) st_app_tutorial_show_me(a); }
    else mu_label(ctx, "");
    if (st_button_on(a->ui, a->tut_step + 1 < n ? "Next >##tut" : "Finish##tut", done) ) {
        if (a->tut_step + 1 < n) a->tut_step++;
        else a->tut_open = false;
    }
    if (st_button(a->ui, "Close##tut")) a->tut_open = false;
    snprintf(line, sizeof line, "%d of %d steps done · about %d minute%s to go", ndone, n, left, left == 1 ? "" : "s");
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    st_note(a, line);
    end_float(a, &a->tut_x, &a->tut_y, &a->tut_w, &a->tut_h, "Resize##tut");
}

/* where the label (or, for "##key", a label ending in it) was drawn this frame */
static bool find_point(const st_ui *ui, const char *point, st_rect *out) {
    if (strncmp(point, "##", 2)) return st_ui_find(ui, point, out);
    size_t n = strlen(point);
    for (int i = 0; i < ui->nreg; i++) {
        size_t l = strlen(ui->reg[i].label);
        if (l >= n && !strcmp(ui->reg[i].label + l - n, point)) { if (out) *out = ui->reg[i].r; return true; }
    }
    return false;
}

void st_tutorial_highlight(st_app *a) {
    if (!a->tut_open || !a->has_project) return;
    const st_tut_step *s;
    int n = st_tutorial_steps(&s);
    if (a->tut_step < 0 || a->tut_step >= n) return;
    bool done = st_tutorial_step_done(&a->proj, a->tut_step, a->tut_session);
    const char *point = done ? (a->tut_step + 1 < n ? "Next >##tut" : "Finish##tut") : s[a->tut_step].point;
    st_rect r[4];
    int np = points(a->ui, point, r);
    /* glowing boxes that breathe once a second */
    double t = a->now - floor(a->now);
    int alpha = 140 + (int)(115.0 * (0.5 + 0.5 * sin(t * 6.2831853)));
    uint32_t col = ((uint32_t)alpha << 24) | 0xffd24au;
    int g = px(a, 3);
    st_canvas_noclip(&a->canvas);
    for (int i = 0; i < np; i++)
        st_canvas_frame(&a->canvas, (st_rect){ r[i].x - g - 1, r[i].y - g - 1, r[i].w + 2 * g + 2, r[i].h + 2 * g + 2 }, g, col);
}

/* ------------------------------------------------------------------ the event reference */
/* the examples' Lua never changes: made once, kept while the Studio runs */
static char *TRIGGER_LUA[ST_TRIG_COUNT], *ACTION_LUA[ST_ACT_COUNT];
static char *trigger_lua(int t) { if (!TRIGGER_LUA[t]) TRIGGER_LUA[t] = st_evref_trigger_lua(t); return TRIGGER_LUA[t]; }
static char *action_lua(int k) { if (!ACTION_LUA[k]) ACTION_LUA[k] = st_evref_action_lua(k); return ACTION_LUA[k]; }

static void ref_entry(st_app *a, const char *name, const st_evdoc *d, const char *extra, const char *lua) {
    mu_Context *ctx = &a->ui->mu;
    char buf[1200];
    st_heading(a->ui, name);
    plain(buf, sizeof buf, d->what);
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    mu_text(ctx, buf);
    if (extra && extra[0]) { mu_layout_row(ctx, 1, (int[]){ -1 }, 0); mu_text(ctx, extra); }
    if (d->settings[0]) {
        char set[700];
        plain(set, sizeof set, d->settings);
        snprintf(buf, sizeof buf, "Settings: %s", set);
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        mu_text(ctx, buf);
    }
    snprintf(buf, sizeof buf, "For example: %s", d->example);
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    mu_text(ctx, buf);
    if (lua) {   /* the Lua, in the code font */
        int lines = 1;
        for (const char *c = lua; *c; c++) lines += *c == '\n' && c[1];
        int lh = st_font_height(a->ui->font_mono) + 2, pad = ctx->style->padding;
        mu_layout_row(ctx, 1, (int[]){ -1 }, lines * lh + 2 * pad);
        mu_Rect r = mu_layout_next(ctx);
        mu_draw_rect(ctx, r, mu_color(24, 22, 34, 255));
        int y = r.y + pad;
        for (const char *l = lua; *l; ) {
            const char *e = strchr(l, '\n');
            int len = e ? (int)(e - l) : (int)strlen(l);
            bool comment = len >= 2 && l[0] == '-' && l[1] == '-';
            mu_draw_text(ctx, a->ui->font_mono, l, len, mu_vec2(r.x + pad, y), comment ? mu_color(130, 170, 130, 255) : mu_color(220, 216, 235, 255));
            y += lh;
            if (!e) break;
            l = e + 1;
        }
    }
}

void st_evref_window(st_app *a, int W, int H, int topH) {
    if (!a->evref_open || !a->has_project) return;
    mu_Context *ctx = &a->ui->mu;
    int w = px(a, 560), h = H - topH - px(a, 60);
    if (w > W - px(a, 40)) w = W - px(a, 40);
    if (!begin_float(a, "Event reference", &a->evref_x, &a->evref_y, &a->evref_w, &a->evref_h, w, h, W, H, W - w - px(a, 20), topH + px(a, 20))) return;
    st_ui_register(a->ui, "Event reference window", mu_get_current_container(ctx)->rect);
    mu_layout_row(ctx, 3, (int[]){ px(a, 50), -(px(a, 80) + ctx->style->spacing), px(a, 80) }, 0);
    mu_label(ctx, "Find");
    mu_Id fid = mu_get_id(ctx, "Event find", 10);
    mu_Rect fr = mu_layout_next(ctx);
    mu_textbox_raw(ctx, a->evref_find, sizeof a->evref_find, fid, fr, 0);
    st_ui_register(a->ui, "Event find", fr);
    if (st_button(a->ui, "Close##evref")) a->evref_open = false;
    const char *f = a->evref_find;
    char buf[1400];
    int shown = 0;
    if (!f[0]) {
        for (const char *texts[] = { ST_EVREF_INTRO, ST_EVREF_OWNERS }, **t = texts; t < texts + 2; t++) {
            for (const char *c = *t; *c; ) {
                const char *e = strchr(c, '\n');
                size_t len = e ? (size_t)(e - c) : strlen(c);
                char para[800];
                snprintf(para, sizeof para, "%.*s", (int)len, c);
                plain(buf, sizeof buf, para);
                mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
                mu_text(ctx, buf);
                c += len + (e ? 1 : 0);
            }
        }
    }
    bool head = false;
    for (int t = 0; t < ST_TRIG_COUNT; t++) {
        const st_evdoc *d = st_evref_trigger(t);
        const char *name = st_trigger_label(ST_OWN_OBJECT, t);
        if (!contains(name, f) && !contains(d->what, f) && !contains(d->example, f)) continue;
        if (!head) { mu_layout_row(ctx, 1, (int[]){ -1 }, 0); st_note(a, "TRIGGERS: when an event runs"); head = true; }
        ref_entry(a, name, d, t == ST_TRIG_NONE_LEFT ? "For: the game and maps." : st_trigger_allowed(ST_OWN_GAME, t) ? "For: the game, maps and objects." : t == ST_TRIG_REACH ? "For: maps." : t == ST_TRIG_REMOVED ? "For: objects." : "For: objects and 3D things.", trigger_lua(t));
        shown++;
    }
    if (!f[0] || contains("only if condition", f)) {
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        st_note(a, "THE CONDITION");
        st_heading(a->ui, "Only if");
        plain(buf, sizeof buf, ST_EVREF_CONDITION);
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        mu_text(ctx, buf);
        shown++;
    }
    head = false;
    for (int k = 0; k < ST_ACT_COUNT; k++) {
        const st_evdoc *d = st_evref_action(k);
        if (!contains(st_action_names[k], f) && !contains(d->what, f) && !contains(d->example, f)) continue;
        if (!head) { mu_layout_row(ctx, 1, (int[]){ -1 }, 0); st_note(a, "ACTIONS: what an event does"); head = true; }
        ref_entry(a, st_action_names[k], d, st_action_allowed(ST_OWN_GAME, k) ? "" : "For: objects' and 3D things' events only.", action_lua(k));
        shown++;
    }
    if (!shown) {
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        mu_text(ctx, "Nothing matches. Try a shorter word.");
    }
    end_float(a, &a->evref_x, &a->evref_y, &a->evref_w, &a->evref_h, "Resize##evref");
}

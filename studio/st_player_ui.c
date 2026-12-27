/* Kirabako Studio: the pages for the person who plays: Player settings (what the game's Settings menu offers) and
 * Languages (every text of the game in other languages); and Play in editor's Speed tab (how fast the game will run
 * on a console). */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "st_app_int.h"
#include "st_perf.h"
#include "st_play.h"
#include "st_talk.h"
#include "kirabako/kb_gfx2d.h"

static int px(st_app *a, int v) { return st_ui_px(a->ui, v); }

/* ------------------------------------------------------------------ Player settings */
static void offer(st_app *a, const char *name, bool *on, const char *what) {
    mu_Context *ctx = &a->ui->mu;
    char label[80];
    snprintf(label, sizeof label, "%s: %s", name, *on ? "on" : "off");
    mu_layout_row(ctx, 2, (int[]){ px(a, 200), -1 }, 0);
    if (st_button_on(a->ui, label, *on)) { st_app_change(a); *on = !*on; }
    st_note(a, what);
}

static void swatches(st_app *a, const uint32_t c[5]) {
    mu_Context *ctx = &a->ui->mu;
    for (int i = 0; i < 5; i++) st_swatch(a->ui, mu_layout_next(ctx), c[i], false);
}

void st_player_page(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_project *p = &a->proj;
    st_options *o = &p->opt;
    int full = mu_get_current_container(ctx)->body.w - 2 * ctx->style->padding;
    int pv = px(a, 360), sp = ctx->style->spacing;
    bool side = full - pv - sp >= px(a, 560);
    mu_layout_row(ctx, side ? 2 : 1, (int[]){ side ? full - pv - sp : -1, -1 }, 0);
    mu_layout_begin_column(ctx);
    st_heading(a->ui, "What the game's Settings menu offers");
    offer(a, "Settings menu", &o->on, o->on ? "the player opens it from the pause menu, the title menu, or SELECT on the title"
                                            : p->nlang ? "off: it has the languages only" : "off: the game has none");
    if (o->on) {
        offer(a, "Speed", &o->speed, "100, 75 or 50 percent: more time to react (music keeps its speed)");
        offer(a, "Other buttons", &o->controls, "the player can give each button's job to another one");
        offer(a, "Less flashing", &o->calm, "no flashes or shaking; colours never flicker");
        offer(a, "Reading help", &o->text, "words shown at once, and messages that stay longer");
        offer(a, "High contrast", &o->contrast, "five colours that are easy to tell apart");
        if (o->contrast) {
            int sw = px(a, 26);
            mu_layout_row(ctx, 2, (int[]){ px(a, 200), px(a, 260) }, 0);
            mu_label(ctx, "Its colours");
            char label[90];
            snprintf(label, sizeof label, "%s##hcpal", o->contrast_pal >= 0 && o->contrast_pal < p->npal ? p->pal[o->contrast_pal].name
                                                                                                         : "Made from each palette");
            if (st_menu(a, label, "hc palette")) {
                for (int i = -1; i < p->npal; i++) {
                    char item[90];
                    snprintf(item, sizeof item, "%s##hcp%d", i < 0 ? "Made from each palette" : p->pal[i].name, i);
                    if (st_menu_item(a, item, o->contrast_pal == i, px(a, 260)) && o->contrast_pal != i) {
                        st_app_change(a);
                        p->opt.contrast_pal = i;
                    }
                }
                mu_end_popup(ctx);
            }
            for (int i = 0; i < p->npal && i < 6 && o->contrast_pal < 0; i++) {
                uint32_t hc[5];
                st_high_contrast(p->pal[i].c, hc);
                mu_layout_row(ctx, 12, (int[]){ px(a, 200), sw, sw, sw, sw, sw, px(a, 30), sw, sw, sw, sw, sw }, 0);
                mu_label(ctx, p->pal[i].name);
                swatches(a, p->pal[i].c);
                mu_label(ctx, "  >");
                swatches(a, hc);
            }
        }
        if (o->controls) {
            st_heading(a->ui, "What each button does");
            st_paragraph(a, "For the Controls menu: a word or two each, like Jump. Buttons you leave empty are not listed there "
                            "(all are, when every one is empty); the arrows always are.");
            for (int i = 0; i < ST_PAD_COUNT; i++) {
                char key[32];
                mu_layout_row(ctx, 2, (int[]){ px(a, 80), px(a, 260) }, 0);
                mu_label(ctx, st_pad_ids[i]);
                snprintf(key, sizeof key, "does %s", st_pad_ids[i]);
                st_inline_text(a, key, o->does[i], sizeof o->does[i]);
            }
        }
    }
    mu_layout_end_column(ctx);
    if (side) {   /* the menu as the game shows it */
        mu_layout_begin_column(ctx);
        const char *items[9];
        char lang[80];
        int n = 0;
        if (p->nlang) { snprintf(lang, sizeof lang, "Language: %s", p->lang_name); items[n++] = lang; }
        if (o->on && o->speed) items[n++] = "Speed: 100%";
        if (o->on && o->contrast) items[n++] = "Colours: normal";
        if (o->on && o->calm) items[n++] = "Flashes, shaking: on";
        if (o->on && o->text) { items[n++] = "Words typed out: on"; items[n++] = "Long messages: off"; }
        if (o->on && o->controls) items[n++] = "Controls";
        items[n++] = "Back";
        if (n > 1) st_menu_picture(a, "SETTINGS", items, n, 0, st_talk_palette(p), "Settings preview", pv);
        mu_layout_end_column(ctx);
    }
}

/* ------------------------------------------------------------------ Languages */
#define LANG_ROWS 8

static bool has_words(const char *in, const char *find) {   /* find anywhere in it, small letters or capitals */
    size_t n = strlen(find);
    if (!n) return true;
    for (; *in; in++) {
        size_t k = 0;
        while (k < n && in[k] && (in[k] | ((in[k] >= 'A' && in[k] <= 'Z') ? 32 : 0)) == (find[k] | ((find[k] >= 'A' && find[k] <= 'Z') ? 32 : 0))) k++;
        if (k == n) return true;
    }
    return false;
}

static void add_language(st_app *a, const char *name) {
    st_app_change(a);
    int i = st_project_add_lang(&a->proj, name);
    if (i < 0) {
        st_app_message(a, true, name[0] ? "\"%s\" is there already, or there are %d languages" : "Type the language's name first%.0s", name, ST_MAX_LANGS);
        return;
    }
    a->sel_lang = i;
    a->lang_page = 0;
    a->new_lang[0] = 0;
    int n = st_lang_fill(&a->proj, i);
    if (n) st_app_message(a, false, "Added %s, with %d of the ready-made menus' words", name, n);
}

/* one translation: typed text goes straight into the project (a whole typing session is one undo step) */
static void tr_field(st_app *a, st_lang *l, const char *src, const char *key) {
    mu_Context *ctx = &a->ui->mu;
    char buf[ST_TR_TEXT];
    snprintf(buf, sizeof buf, "%s", st_lang_get(l, src));
    mu_Id id = mu_get_id(ctx, src, (int)strlen(src));   /* the box goes with the words, not with its row */
    mu_Rect r = mu_layout_next(ctx);
    int res = mu_textbox_raw(ctx, buf, (int)sizeof buf, id, r, MU_OPT_SELECTALL);
    st_ui_register(a->ui, key, r);
    if (!(res & MU_RES_CHANGE)) return;
    st_app_change_grouped(a);
    if (!st_lang_set(l, src, buf)) st_app_message(a, true, "A language can have up to %d texts", ST_MAX_TR);
}

static void table_row(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_project *p = &a->proj;
    if (!a->lang_path[0]) snprintf(a->lang_path, sizeof a->lang_path, "%.990s/translations.tsv", a->dir);
    st_heading(a->ui, "A table for a translator");
    mu_layout_row(ctx, 3, (int[]){ -(px(a, 120) + px(a, 120) + 2 * ctx->style->spacing), px(a, 120), -1 }, 0);
    mu_Id id = mu_get_id(ctx, "table path", 10);
    mu_Rect r = mu_layout_next(ctx);
    mu_textbox_raw(ctx, a->lang_path, (int)sizeof a->lang_path, id, r, MU_OPT_SELECTALL);
    st_ui_register(a->ui, "Table path", r);
    char err[400];
    if (st_button(a->ui, "Save the table")) {
        if (st_lang_write_table(p, a->lang_path, err, sizeof err)) st_app_message(a, false, "Saved the table: %s", a->lang_path);
        else st_app_message(a, true, "%s", err);
    }
    if (st_button(a->ui, "Read it back")) {
        st_app_change(a);
        int n = st_lang_read_table(p, a->lang_path, err, sizeof err);
        if (n < 0) st_app_message(a, true, "%s", err);
        else st_app_message(a, false, "Read the table: %d translation%s changed", n, n == 1 ? "" : "s");
    }
    st_paragraph(a, "The table has a line for each text and a column for each language, with tabs between: any spreadsheet opens it (as "
                    "UTF-8 text). Keep the first line and the column of the original words as they are.");
}

void st_langs_page(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_project *p = &a->proj;
    char label[120], line[400];
    st_heading(a->ui, "The game's languages");
    int lw = px(a, 200);
    mu_layout_row(ctx, 3, (int[]){ lw, px(a, 200), -1 }, 0);
    mu_label(ctx, "The project is written in");
    st_inline_text(a, "Project language", p->lang_name, sizeof p->lang_name);
    st_note(a, "as the player should read it");
    mu_layout_row(ctx, 3, (int[]){ lw, px(a, 200), px(a, 120) }, 0);
    if (st_menu(a, "+ Language", "new language")) {
        for (int i = 0; i < ST_LANG_READY; i++) {
            bool there = !strcmp(p->lang_name, st_lang_ready[i]);
            for (int k = 0; k < p->nlang; k++) if (!strcmp(p->lang[k].name, st_lang_ready[i])) there = true;
            if (!there && st_menu_item(a, st_lang_ready[i], false, px(a, 200))) add_language(a, st_lang_ready[i]);
        }
        mu_layout_row(ctx, 1, (int[]){ px(a, 200) }, 0);
        mu_label(ctx, "or type another one:");
        mu_end_popup(ctx);
    }
    char typed[ST_NAME_MAX];
    if (st_edit_text(a, "New language name", a->new_lang, typed, sizeof typed)) snprintf(a->new_lang, sizeof a->new_lang, "%s", typed);
    if (st_button(a->ui, "Add this one")) add_language(a, a->new_lang);
    if (!p->nlang) {
        st_paragraph(a, "The game has one language. Add another to write its texts in it: type its name the way its speakers write it. "
                        "The console's fonts have the letters of the languages written in Latin letters (French, Polish, Turkish, ...); "
                        "others, like Greek, Russian or Japanese, are not in them.");
        return;
    }
    if (a->sel_lang >= p->nlang) a->sel_lang = p->nlang - 1;
    if (a->sel_lang < 0) a->sel_lang = 0;
    for (int i = 0; i < p->nlang; i += 4) {
        int bw = px(a, 150);
        mu_layout_row(ctx, 4, (int[]){ bw, bw, bw, bw }, 0);
        for (int k = i; k < i + 4 && k < p->nlang; k++) {
            snprintf(label, sizeof label, "%s##lang%d", p->lang[k].name, k);
            if (st_button_on(a->ui, label, a->sel_lang == k)) { a->sel_lang = k; a->lang_page = 0; }
        }
    }
    mu_layout_row(ctx, 2, (int[]){ px(a, 260), -1 }, 0);
    if (st_button_on(a->ui, p->lang_ask ? "Ask the first time: on" : "Ask the first time: off", p->lang_ask)) { st_app_change(a); p->lang_ask = !p->lang_ask; }
    st_note(a, p->lang_ask ? "a new player picks the language before the title" : "it starts in the project's language; Settings changes it");

    st_lang *l = &p->lang[a->sel_lang];
    int n = 0, done = 0, shown = 0;
    st_ltext *t = st_lang_texts(p, &n);
    int *list = malloc((size_t)(n ? n : 1) * sizeof *list);
    if (!list) { free(t); return; }
    for (int i = 0; i < n; i++) {
        const char *tr = st_lang_get(l, t[i].src);
        if (tr[0]) done++;
        if (a->lang_missing && tr[0]) {   /* one being written stays in the list until the typing is over */
            if (ctx->focus != mu_get_id(ctx, t[i].src, (int)strlen(t[i].src))) continue;
        }
        if (has_words(t[i].src, a->lang_find) || has_words(tr, a->lang_find)) list[shown++] = i;
    }
    snprintf(line, sizeof line, "%s: %d of %d texts", l->name, done, n);
    st_heading(a->ui, line);
    mu_layout_row(ctx, 5, (int[]){ px(a, 130), px(a, 110), px(a, 170), px(a, 40), px(a, 180) }, 0);
    if (st_button_on(a->ui, a->lang_missing ? "Missing only##langs" : "All texts##langs", a->lang_missing)) { a->lang_missing = !a->lang_missing; a->lang_page = 0; }
    if (st_button(a->ui, "Delete##lang")) {
        st_app_change(a);
        st_project_delete_lang(p, a->sel_lang);
        a->play_lang = 0;
        free(list);
        free(t);
        return;
    }
    snprintf(label, sizeof label, "Play in %s##langs", l->name);
    if (st_button(a->ui, label)) {
        st_app_play_stop(a);   /* (which forgets the language of the last one) */
        a->play_lang = a->sel_lang + 2;
        st_app_play_start(a, -1, 0, 0);
    }
    mu_label(ctx, "Find");
    if (st_edit_text(a, "Find a text", a->lang_find, typed, sizeof typed)) { snprintf(a->lang_find, sizeof a->lang_find, "%s", typed); a->lang_page = 0; }

    int pages = (shown + LANG_ROWS - 1) / LANG_ROWS;
    if (a->lang_page >= pages) a->lang_page = pages ? pages - 1 : 0;
    for (int k = a->lang_page * LANG_ROWS; k < shown && k < (a->lang_page + 1) * LANG_ROWS; k++) {
        const st_ltext *e = &t[list[k]];
        char flat[ST_DLG_TEXT * 2], problem[200], key[40];
        size_t o = 0;
        for (const char *c = e->src; *c && o + 3 < sizeof flat; c++) {   /* a new line inside it shows as \n */
            if (*c == '\n') { flat[o++] = '\\'; flat[o++] = 'n'; }
            else flat[o++] = *c;
        }
        flat[o] = 0;
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        st_note(a, e->where);
        st_paragraph(a, flat);
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        snprintf(key, sizeof key, "tr%d", k - a->lang_page * LANG_ROWS);
        tr_field(a, l, e->src, key);
        const char *tr = st_lang_get(l, e->src);
        st_lang_problem(p, e->src, tr, problem, sizeof problem);
        /* the title and end screens' small text and the HUD are one line: what does not fit is cut off */
        if (!problem[0] && (!strcmp(e->where, "End screen") || !strcmp(e->where, "Title screen") || !strncmp(e->where, "HUD", 3)) && kb_text_width(tr) > 236)
            snprintf(problem, sizeof problem, "Wider than the screen: %d letters fit", 236 / 6);
        if (problem[0]) st_paragraph(a, problem);
    }
    if (!shown) st_paragraph(a, n == 0 ? "The game has no texts yet." : a->lang_missing && !a->lang_find[0] ? "Every text is translated." : "No text like that.");
    if (pages > 1) {
        mu_layout_row(ctx, 3, (int[]){ px(a, 90), px(a, 90), -1 }, 0);
        if (st_button(a->ui, "Before##langs") && a->lang_page > 0) a->lang_page--;
        if (st_button(a->ui, "Next##langs") && a->lang_page + 1 < pages) a->lang_page++;
        snprintf(line, sizeof line, "page %d of %d", a->lang_page + 1, pages);
        st_note(a, line);
    }
    /* translations of words the game no longer has: written for a text that was changed since */
    int old = 0;
    const char *first = NULL;
    for (int i = 0; i < l->n; i++) {
        bool there = false;
        for (int k = 0; k < n && !there; k++) there = !strcmp(t[k].src, l->tr[i].src);
        bool ready = false;   /* the ready-made menus' come and go with the settings: no need to mention them */
        if (!there) for (int k = 0; k < ST_LANG_READY; k++) if (!strcmp(st_lang_ready[k], l->name)) ready = st_lang_is_builtin(l->tr[i].src);
        if (!there && !ready) { if (!old) first = l->tr[i].text; old++; }
    }
    if (old) {
        snprintf(line, sizeof line, "%d translation%s of words the game no longer has (changed or deleted since), like \"%.80s\". They are kept in "
                                    "case the words come back.", old, old == 1 ? "" : "s", first);
        st_paragraph(a, line);
        mu_layout_row(ctx, 1, (int[]){ px(a, 220) }, 0);
        if (st_button(a->ui, "Delete the unused ones")) {
            st_app_change(a);
            for (int i = l->n - 1; i >= 0; i--) {
                bool there = st_lang_is_builtin(l->tr[i].src);
                for (int k = 0; k < n && !there; k++) there = !strcmp(t[k].src, l->tr[i].src);
                if (there) continue;
                char src[ST_DLG_TEXT];
                snprintf(src, sizeof src, "%s", l->tr[i].src);
                st_lang_set(l, src, "");
            }
        }
    }
    free(list);
    free(t);
    table_row(a);
}

/* ------------------------------------------------------------------ Play in editor: the Speed tab */
static mu_Color part_colour(int i) {
    return i == 0 ? mu_color(150, 170, 255, 255) : i == 1 ? mu_color(120, 200, 150, 255) : mu_color(205, 185, 140, 255);
}

/* a frame on the console as a bar: logic, drawing, showing it; the line is the 16.7 ms there are */
static void frame_bar(st_app *a, const double part[3]) {
    mu_Context *ctx = &a->ui->mu;
    mu_layout_row(ctx, 1, (int[]){ -1 }, px(a, 18));
    mu_Rect r = mu_layout_next(ctx);
    mu_draw_rect(ctx, r, mu_color(30, 27, 44, 255));
    double top = ST_FRAME_MS * 1.5, at = 0;
    for (int i = 0; i < 3; i++) {
        double to = at + part[i] > top ? top : at + part[i];
        int x0 = r.x + (int)(r.w * at / top), x1 = r.x + (int)(r.w * to / top);
        if (x1 > x0) mu_draw_rect(ctx, mu_rect(x0, r.y, x1 - x0, r.h), part_colour(i));
        at = to;
    }
    mu_draw_rect(ctx, mu_rect(r.x + (int)(r.w / 1.5), r.y, px(a, 2), r.h), mu_color(240, 110, 120, 255));
    st_ui_register(a->ui, "Frame bar##perf", r);
}

static void two(st_app *a, int w, const char *name, const char *fmt, double x, double y) {
    mu_Context *ctx = &a->ui->mu;
    char line[120];
    mu_layout_row(ctx, 2, (int[]){ w * 38 / 100, -1 }, 0);
    mu_label(ctx, name);
    snprintf(line, sizeof line, fmt, x, y);
    mu_label(ctx, line);
}

void st_perf_tab(st_app *a, int w) {
    mu_Context *ctx = &a->ui->mu;
    st_play *p = a->play;
    if (!a->perf.ready) st_devices_load(&a->perf, a->projects_dir);
    st_devices *v = &a->perf;
    mu_layout_row(ctx, 3, (int[]){ w / 3 - ctx->style->spacing, w / 3 - ctx->style->spacing, -1 }, 0);
    for (int i = 0; i < ST_DEV_COUNT; i++) {
        char label[60];
        snprintf(label, sizeof label, "%s##perf", v->d[i].name);
        if (st_button_on(a->ui, label, a->perf_dev == i)) a->perf_dev = i;
    }
    int dev = a->perf_dev;
    st_paragraph(a, dev == ST_DEV_HERE ? "Timed on this computer, while it also draws the Studio."
                    : v->d[dev].measured ? "Worked out from this computer's times and the numbers your console gave."
                                         : "A guess: nobody has timed this console yet. Give its numbers below for a better one.");
    if (dev == ST_DEV_PI3)
        st_paragraph(a, "The slowest console Kirabako is made for (four small cores at 1.2 GHz): what is fast enough here is fast "
                        "enough on every Kirabako.");
    /* the screens seen so far, the slowest known by their number */
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    mu_label(ctx, p->nscreens ? "Milliseconds a frame (16.7 fits), by screen:" : "Play a little: each screen is timed as you visit it.");
    int sel = a->perf_sel >= 0 && a->perf_sel < p->nscreens ? a->perf_sel : p->screen_at;
    for (int i = 0; i < p->nscreens; i++) {
        double avg = st_perf_average(v, dev, &p->screen[i]);
        char label[120];
        snprintf(label, sizeof label, "%s  %.1f%s##perfs%d", p->screen[i].name, avg, avg > ST_FRAME_MS ? "  too slow" : avg > ST_FRAME_MS * 0.8 ? "  close" : "", i);
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        if (st_button_on(a->ui, label, sel == i)) a->perf_sel = a->perf_sel == i ? -1 : i;
    }
    if (sel >= 0 && sel < p->nscreens) {
        const st_play_cost *c = &p->screen[sel];
        double f = c->frames > 0 ? c->frames : 1, show = dev == ST_DEV_HERE ? 0 : v->d[dev].screen;
        double part[3] = { st_perf_frame(v, dev, c->update_ms / f, 0) - show, st_perf_frame(v, dev, 0, c->draw_ms / f) - show, show };
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        mu_label(ctx, "");
        frame_bar(a, part);
        two(a, w, "Working out", "%.1f ms (blue)", part[0], 0);
        two(a, w, "Drawing", "%.1f ms (green)", part[1], 0);
        if (dev != ST_DEV_HERE) two(a, w, "Showing it", "%.1f ms (sand)", part[2], 0);
        two(a, w, "Slowest frame", "%.1f ms", st_perf_worst(v, dev, c), 0);
        two(a, w, "Pixels drawn", "%.1f screens (most %.1f)", c->pixels / f / ST_SCREENFUL, c->max_pixels / ST_SCREENFUL);
        if (c->max_tris > 0) two(a, w, "Triangles", "%.0f (most %.0f)", c->tris / f, c->max_tris);
        two(a, w, "Drawings", "%.0f (most %.0f)", c->calls / f, c->max_calls);
        two(a, w, "Lua steps", "%.0f thousand (most %.0f)", c->steps / f, c->max_steps);
        two(a, w, "Memory", "%.1f MB of 64", (double)c->max_memory / (1024.0 * 1024.0), 0);
        st_advice adv[ST_PERF_ADVICE];
        int n = st_perf_advice(v, dev, c, adv, ST_PERF_ADVICE);
        for (int i = 0; i < n; i++) st_paragraph(a, adv[i].text);
        if (!n) st_paragraph(a, "Nothing to worry about here.");
    }
    mu_layout_row(ctx, 1, (int[]){ px(a, 150) }, 0);
    if (st_button(a->ui, "Time them again##perf")) { st_play_costs_reset(p); a->perf_sel = -1; }
    if (dev == ST_DEV_HERE) return;
    /* the console's own numbers */
    st_paragraph(a, "On the console: Settings, About, hold L + R, then BENCHMARK. When it is done it shows three numbers for "
                    "Kirabako Studio. Type them here:");
    static const char *const KEYS[3] = { "logic##perf", "drawing##perf", "screen##perf" };
    if (a->perf_num_for != dev + 1) {
        const double now[3] = { v->d[dev].logic, v->d[dev].drawing, v->d[dev].screen };
        for (int i = 0; i < 3; i++) {
            if (v->d[dev].measured) snprintf(a->perf_num[i], sizeof a->perf_num[i], "%.2f", now[i]);
            else a->perf_num[i][0] = 0;
        }
        a->perf_num_for = dev + 1;
    }
    for (int i = 0; i < 3; i++) {
        char typed[16];
        mu_layout_row(ctx, 2, (int[]){ w * 38 / 100, px(a, 90) }, 0);
        mu_label(ctx, i == 0 ? "LOGIC" : i == 1 ? "DRAWING" : "SCREEN");
        if (st_edit_text(a, KEYS[i], a->perf_num[i], typed, sizeof typed)) snprintf(a->perf_num[i], sizeof a->perf_num[i], "%s", typed);
    }
    mu_layout_row(ctx, 2, (int[]){ px(a, 130), px(a, 140) }, 0);
    if (st_button(a->ui, "Use these##perf")) {
        double x[3];
        bool ok = true;
        for (int i = 0; i < 3; i++) {
            char *end;
            for (char *c = a->perf_num[i]; *c; c++) if (*c == ',') *c = '.';
            x[i] = strtod(a->perf_num[i], &end);
            if (end == a->perf_num[i] || *end || !(x[i] > 0) || x[i] > 9999) ok = false;
        }
        if (!ok) st_app_message(a, true, "Type the three numbers as the console shows them, like 5.50");
        else {
            v->d[dev].logic = x[0];
            v->d[dev].drawing = x[1];
            v->d[dev].screen = x[2];
            v->d[dev].measured = true;
            bool kept = st_devices_save(v, a->projects_dir);
            st_app_message(a, !kept, kept ? "Kept for every project: %s" : "Used now, but could not be written down for next time (%s)", v->d[dev].name);
        }
    }
    if (v->d[dev].measured && st_button(a->ui, "Back to the guess##perf")) {
        st_device_guess(&v->d[dev], dev);
        a->perf_num_for = 0;
        st_devices_save(v, a->projects_dir);
    }
}

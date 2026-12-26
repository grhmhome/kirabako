/* Kirabako Studio: the Learn Lua page (a lesson's words, its example in the code editor, and the example running on
 * a little screen that starts again whenever the code changes) and the Lua cheat sheet window. */
#define _POSIX_C_SOURCE 200809L
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "st_app_int.h"
#include "st_code.h"
#include "st_learn.h"
#include "st_play.h"

static int px(st_app *a, int v) { return st_ui_px(a->ui, v); }

static unsigned hash_text(const char *s) {
    unsigned h = 2166136261u;
    for (; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u;
    return h ? h : 1;
}

void st_learn_stop(st_app *a) {
    if (!a->learn_play) return;
    st_play_close(a->learn_play);
    a->learn_play = NULL;
    a->learn_running = 0;
    a->learn_focus = false;
}

/* the lesson's example as it is now (its own text until it is changed) */
static char *lesson_code(st_app *a, int i) {
    const st_lesson *ls;
    int n = st_learn_lessons(&ls);
    if (!a->learn_edits) a->learn_edits = calloc((size_t)n, sizeof *a->learn_edits);
    if (!a->learn_edits || i < 0 || i >= n) return NULL;
    if (!a->learn_edits[i]) a->learn_edits[i] = strdup(ls[i].code);
    return a->learn_edits[i];
}

/* makes the example into a little cartridge and starts it (stopping Play: the engine is shared) */
static void start_example(st_app *a, int i, const char *code) {
    const st_lesson *ls;
    st_learn_lessons(&ls);
    st_learn_stop(a);
    st_app_play_stop(a);
    char dir[1100], err[300];
    snprintf(dir, sizeof dir, "%s/.learn", a->has_project ? a->dir : a->projects_dir);
    a->learn_ran = hash_text(code);
    a->learn_running = i + 1;
    a->learn_err[0] = 0;
    if (!st_learn_cartridge(&ls[i], code, &a->proj.pal[0], dir, err, sizeof err)) {
        snprintf(a->learn_err, sizeof a->learn_err, "%s", err);
        return;
    }
    a->learn_play = st_play_open(dir, NULL, err, sizeof err);
    if (!a->learn_play) snprintf(a->learn_err, sizeof a->learn_err, "%s", err);
}

static void show_lesson(st_app *a, int i) {
    st_learn_stop(a);
    a->lesson = i;
    a->learn_err[0] = 0;
}

/* a paragraph of words, wrapped to the column */
static void words(st_app *a, const char *text) {
    const char *w = text;
    while (*w) {
        const char *e = strchr(w, '\n');
        size_t len = e ? (size_t)(e - w) : strlen(w);
        char para[1200];
        snprintf(para, sizeof para, "%.*s", (int)(len < sizeof para ? len : sizeof para - 1), w);
        if (para[0]) {
            st_paragraph(a, para);
            mu_layout_row(&a->ui->mu, 1, (int[]){ -1 }, px(a, 4));   /* a little space between paragraphs */
            mu_layout_next(&a->ui->mu);
        }
        w += len + (e ? 1 : 0);
    }
}

static void lesson_list(st_app *a, const st_lesson *ls, int n) {
    mu_Context *ctx = &a->ui->mu;
    const char *part = "";
    for (int i = 0; i < n; i++) {
        if (strcmp(part, ls[i].part)) {
            part = ls[i].part;
            mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
            st_note(a, part);
        }
        char label[140];
        snprintf(label, sizeof label, "%d. %s##lesson%d", i + 1, ls[i].title, i);
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        if (st_button_on(a->ui, label, a->lesson == i) && a->lesson != i) show_lesson(a, i);
    }
}

/* the example's screen, its buttons and what went wrong */
static void example_panel(st_app *a, const st_lesson *l, int size) {
    mu_Context *ctx = &a->ui->mu;
    st_play *p = a->learn_play;
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    st_note(a, a->learn_focus ? "Your keys go to the example (Esc or click outside)." : "Click the screen to use your keys there.");
    if (a->play) {   /* one game at a time: the engine is shared */
        mu_layout_row(ctx, 2, (int[]){ px(a, 200), -1 }, 0);
        if (st_button(a->ui, "Run the example here")) { st_app_play_stop(a); a->learn_ran = 0; }
        st_note(a, "(stops the game in Play)");
    }
    mu_layout_row(ctx, 1, (int[]){ size }, size);
    mu_Rect r = mu_layout_next(ctx);
    if (p) st_image_argb(a->ui, r, p->argb, ST_PLAY_W, ST_PLAY_H);
    else mu_draw_rect(ctx, r, mu_color(24, 23, 31, 255));
    if (a->learn_focus) mu_draw_box(ctx, mu_rect(r.x - 1, r.y - 1, r.w + 2, r.h + 2), mu_color(205, 185, 255, 255));
    st_ui_register(a->ui, "Example screen", r);
    if (ctx->mouse_pressed) a->learn_focus = p && mu_mouse_over(ctx, r);
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    char keys[220];
    snprintf(keys, sizeof keys, "Buttons: %s", l->keys);
    mu_text(ctx, keys);
    mu_layout_row(ctx, 2, (int[]){ px(a, 140), -1 }, 0);
    if (st_button(a->ui, "Start again##learn")) a->learn_ran = 0;   /* runs it again from the top */
    mu_label(ctx, "");
    if (a->learn_err[0]) {
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        mu_text(ctx, "Something is not right yet:");
        mu_text(ctx, a->learn_err);
        mu_text(ctx, st_learn_hint(a->learn_err));
        st_ui_register(a->ui, "Example problem", mu_layout_next(ctx));
    }
    if (p && l->kind == ST_LESSON_GAME) {   /* the game's own messages: script errors, game.log, print (not its routine notes) */
        int idx[4], k = 0;
        for (int i = p->nlog - 1; i >= 0 && k < 4; i--) {
            const char *t = p->log[i];
            if (!strncmp(t, "frame ", 6) || !strcmp(t, "game starts") || !strncmp(t, "music", 5) || !strncmp(t, "talk to ", 8) ||
                !strncmp(t, "dialogue", 8))
                continue;
            idx[k++] = i;
        }
        if (k) {
            mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
            st_note(a, "The game says:");
            while (k--) mu_text(ctx, p->log[idx[k]]);
        }
    }
}

void st_learn_page(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    const st_lesson *ls;
    int n = st_learn_lessons(&ls);
    if (n <= 0) { st_paragraph(a, "The lessons could not be read."); return; }
    if (a->lesson < 0 || a->lesson >= n) a->lesson = 0;
    const st_lesson *l = &ls[a->lesson];
    char *code = lesson_code(a, a->lesson);
    if (!code) return;
    int script = -2 - a->lesson;

    /* the example runs again when its code has changed and has rested half a second, if it is valid Lua */
    unsigned h = hash_text(code);
    bool changed = h != a->learn_ran || a->learn_running != a->lesson + 1;
    if (changed && a->now - a->code.last_edit >= 0.5 && !a->play) {   /* (while Play runs the game, the example waits) */
        char err[300];
        int line = 0;
        if (st_lua_check(code, strlen(code), "example", err, sizeof err, &line)) start_example(a, a->lesson, code);
        else { snprintf(a->learn_err, sizeof a->learn_err, "%s", err); a->learn_ran = h; if (!a->learn_running) a->learn_running = a->lesson + 1; }
    }
    if (a->learn_play) {
        st_play_advance(a->learn_play, a->now, a->learn_focus ? a->play_keys : 0);
        if (l->kind == ST_LESSON_GAME) st_play_read_log(a->learn_play);
        if (st_play_failed(a->learn_play)) snprintf(a->learn_err, sizeof a->learn_err, "%s", st_play_error(a->learn_play));
    }

    int full = mu_get_current_container(ctx)->body.w - 2 * ctx->style->padding;
    int list = px(a, 250), screen = px(a, 480), sp = ctx->style->spacing;
    if (full - list - screen - 2 * sp < px(a, 560)) screen = px(a, 360);   /* the code needs the room more */
    if (full - list - screen - 2 * sp < px(a, 460)) screen = px(a, 240);
    bool side = full - list - screen - 2 * sp >= px(a, 400);
    mu_layout_row(ctx, side ? 3 : 2, (int[]){ list, side ? full - list - screen - 2 * sp : -1, -1 }, 0);
    mu_layout_begin_column(ctx);
    lesson_list(a, ls, n);
    mu_layout_end_column(ctx);

    mu_layout_begin_column(ctx);
    char title[160];
    snprintf(title, sizeof title, "%d. %s", a->lesson + 1, l->title);
    st_heading(a->ui, title);
    words(a, l->words);
    st_heading(a->ui, "What it is for");
    st_paragraph(a, l->what_for);
    char use[320];
    if (l->kind == ST_LESSON_GAME) {
        snprintf(use, sizeof use, "This code is the script of the %s in a small game (you are the hero on the left).", l->thing);
        st_paragraph(a, use);
    }
    int lines = 1;
    for (const char *c = code; *c; c++) lines += *c == '\n';
    int lh = st_font_height(a->ui->font_mono) + px(a, 2);
    int eh = (lines + 2) * lh;
    if (eh < px(a, 160)) eh = px(a, 160);
    if (eh > px(a, 560)) eh = px(a, 560);
    mu_layout_row(ctx, 1, (int[]){ -1 }, eh);
    st_code_editor(a, script, mu_layout_next(ctx));
    code = lesson_code(a, a->lesson);
    mu_layout_row(ctx, 4, (int[]){ px(a, 120), px(a, 140), px(a, 150), -1 }, 0);
    if (st_button(a->ui, "Reset code")) {   /* the lesson's own example again */
        free(a->learn_edits[a->lesson]);
        a->learn_edits[a->lesson] = strdup(l->code);
        a->code.cursor = a->code.anchor = 0;
        a->learn_ran = 0;
    }
    if (st_button(a->ui, "Copy the code")) {
        if (a->clip_set) { a->clip_set(code); st_app_message(a, false, "Copied: paste it into a script with %s+V", ST_CMD); }
    }
    if (l->kind == ST_LESSON_GAME) {
        if (st_button(a->ui, "Use in my game")) {   /* a new script with this code, to choose on an object's page */
            char name[ST_NAME_MAX];
            snprintf(name, sizeof name, "%.40s", l->thing);
            for (int k = 2; st_project_find_script(&a->proj, name) >= 0 && k < 100; k++) snprintf(name, sizeof name, "%.40s %d", l->thing, k);
            st_app_change(a);
            int sc = st_project_add_script(&a->proj, name, code);
            if (sc < 0) st_app_message(a, true, "No room for another script");
            else st_app_message(a, false, "Script \"%s\" made: choose it on an object's page (Objects tab, Script)", name);
        }
    } else {
        mu_label(ctx, "");
    }
    st_note(a, a->code.ok ? "" : "the code has a mistake (in red)");
    if (l->ntries) {
        st_heading(a->ui, "Try this (change the code above)");
        for (int k = 0; k < l->ntries; k++) {
            char t[230];
            snprintf(t, sizeof t, "- %s", l->tries[k]);
            st_paragraph(a, t);
        }
    }
    mu_layout_row(ctx, 3, (int[]){ px(a, 120), px(a, 120), -1 }, 0);
    if (a->lesson > 0 && st_button(a->ui, "< Back##lesson")) show_lesson(a, a->lesson - 1);
    else if (a->lesson == 0) mu_label(ctx, "");
    if (a->lesson + 1 < n && st_button(a->ui, "Next >##lesson")) show_lesson(a, a->lesson + 1);
    if (!side) example_panel(a, l, screen);
    mu_layout_end_column(ctx);
    if (side) {
        mu_layout_begin_column(ctx);
        example_panel(a, l, screen);
        mu_layout_end_column(ctx);
    }
}

/* ------------------------------------------------------------------ the cheat sheet window */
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

void st_cheat_window(st_app *a, int W, int H, int topH) {
    if (!a->cheat_open) return;
    mu_Context *ctx = &a->ui->mu;
    int w = px(a, 520), h = H - topH - px(a, 60);
    if (w > W - px(a, 40)) w = W - px(a, 40);
    if (a->cheat_w > 0) { w = mu_clamp(a->cheat_w, px(a, 280), W); h = mu_clamp(a->cheat_h, px(a, 200), H); }
    if (a->cheat_x < 0 || a->cheat_y < 0) { a->cheat_x = W - w - px(a, 20); a->cheat_y = topH + px(a, 20); }
    if (a->cheat_x > W - px(a, 80)) a->cheat_x = W - px(a, 80);
    if (a->cheat_y > H - px(a, 60)) a->cheat_y = H - px(a, 60);
    if (a->cheat_y < 0) a->cheat_y = 0;
    const char *title = "Lua cheat sheet";
    mu_Container *cnt = mu_get_container(ctx, title);
    if (cnt) cnt->rect = mu_rect(a->cheat_x, a->cheat_y, w, h);
    if (!mu_begin_window_ex(ctx, title, mu_rect(a->cheat_x, a->cheat_y, w, h), MU_OPT_NOCLOSE)) return;
    cnt = mu_get_current_container(ctx);
    mu_bring_to_front(ctx, cnt);
    st_ui_register(a->ui, "Cheat sheet window", cnt->rect);
    mu_layout_row(ctx, 3, (int[]){ px(a, 50), -(px(a, 80) + ctx->style->spacing), px(a, 80) }, 0);
    mu_label(ctx, "Find");
    mu_Id fid = mu_get_id(ctx, "Cheat find", 10);
    mu_Rect fr = mu_layout_next(ctx);
    mu_textbox_raw(ctx, a->cheat_find, sizeof a->cheat_find, fid, fr, 0);
    st_ui_register(a->ui, "Cheat find", fr);
    if (st_button(a->ui, "Close##cheat")) a->cheat_open = false;
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    st_note(a, "Click a line of code to copy it.");
    const st_cheat *cs;
    int n = st_learn_cheats(&cs), shown = 0;
    const char *section = "";
    for (int i = 0; i < n; i++) {
        if (!contains(cs[i].code, a->cheat_find) && !contains(cs[i].meaning, a->cheat_find) && !contains(cs[i].section, a->cheat_find)) continue;
        if (strcmp(section, cs[i].section)) { section = cs[i].section; st_heading(a->ui, section); }
        char label[200];
        snprintf(label, sizeof label, "%s##cheat%d", cs[i].code, i);
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        if (st_button(a->ui, label) && a->clip_set) {
            a->clip_set(cs[i].code);
            st_app_message(a, false, "Copied: %s", cs[i].code);
        }
        mu_layout_row(ctx, 2, (int[]){ px(a, 14), -1 }, 0);
        mu_label(ctx, "");
        mu_text(ctx, cs[i].meaning);
        shown++;
    }
    if (!shown) {
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        mu_text(ctx, "Nothing matches. Try a shorter word.");
    }
    if (cnt->rect.w != w || cnt->rect.h != h) { a->cheat_w = cnt->rect.w; a->cheat_h = cnt->rect.h; }   /* its corner was dragged */
    st_grip(a->ui, "Resize##cheat");
    a->cheat_x = cnt->rect.x;
    a->cheat_y = cnt->rect.y;
    mu_end_window(ctx);
}

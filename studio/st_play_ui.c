/* Kirabako Studio: Play in editor's window. The game runs in a window that floats over the editor, so maps,
 * sprites and scripts can be changed while it runs: every change is made into a new game and the game starts
 * again where the player was (a reload). Beside the game: what its variables hold, its objects (and everything about
 * the one chosen), its log, and how long its frames take. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "st_app_int.h"
#include "st_play.h"
#include "kirabako/kb_input.h"

#define ASK_EVERY 0.25   /* seconds between questions to the game (variables, objects, log) */

static int px(st_app *a, int points) { return st_ui_px(a->ui, points); }

/* ------------------------------------------------------------------ starting and stopping */
static void free_snapshot(st_app *a) {
    if (!a->play_proj) return;
    st_project_free(a->play_proj);
    free(a->play_proj);
    a->play_proj = NULL;
}

/* the language chosen for trying the game (Languages page); not kept in the game's own settings */
static void use_play_lang(st_app *a, st_play *p) {
    if (a->play_lang <= 0 || a->play_lang - 2 >= a->proj.nlang || !a->proj.nlang) return;
    char cmd[80], out[16];
    snprintf(cmd, sizeof cmd, "lang %s", a->play_lang == 1 ? a->proj.lang_name : a->proj.lang[a->play_lang - 2].name);
    st_play_ask(p, cmd, out, sizeof out);
}

/* makes the debug game from the project as it is now, into <project>/.play, and starts it */
static st_play *make_and_start(st_app *a, char *err, int errlen) {
    char dir[1100], saves[1100], notes[300];
    snprintf(dir, sizeof dir, "%s/.play", a->dir);
    snprintf(saves, sizeof saves, "%s/.play-saves", a->dir);
    if (!st_project_export(&a->proj, a->dir, dir, true, notes, sizeof notes, err, errlen)) return NULL;
    st_play *p = st_play_open(dir, saves, err, errlen);
    if (!p) return NULL;
    free_snapshot(a);
    a->play_proj = calloc(1, sizeof *a->play_proj);
    if (a->play_proj && !st_project_copy(a->play_proj, &a->proj)) { free(a->play_proj); a->play_proj = NULL; }
    a->play_check = a->now;
    if (notes[0]) st_play_note(p, notes);
    use_play_lang(a, p);
    return p;
}

static void ask_now(st_app *a) { a->play_ask_t = -1; }

bool st_app_play_start(st_app *a, int map, int x, int y) {
    if (!a->has_project) return false;
    st_app_play_stop(a);
    st_learn_stop(a);   /* one game at a time: the engine is shared */
    char err[300];
    st_play *p = make_and_start(a, err, sizeof err);
    if (!p) { st_app_message(a, true, "Could not make the game: %s", err); return false; }
    a->play = p;
    a->tut_session |= ST_TUT_PLAYED;   /* the tutorial's "Play it!" */
    a->play_focus = true;
    a->play_fresh = true;
    a->play_obj = -1;
    a->perf_sel = -1;
    a->play_watch[0] = a->play_objects[0] = a->play_object[0] = 0;
    if (map >= 0) {
        char cmd[80], out[16];
        snprintf(cmd, sizeof cmd, "goto %d %d %d", map + 1, x, y);
        st_play_ask(p, cmd, out, sizeof out);
    }
    if (a->play_boxes) {
        char out[16];
        st_play_ask(p, "boxes on", out, sizeof out);
    }
    ask_now(a);
    st_app_message(a, false, map >= 0 ? "Playing from here. Click the game and use your keys; edits reload it."
                                      : "Playing. Click the game and use your keys; edits reload it.");
    return true;
}

void st_app_play_stop(st_app *a) {
    if (!a->play) return;
    st_play_close(a->play);
    a->play = NULL;
    a->play_focus = false;
    a->play_lang = 0;
    free_snapshot(a);
}

/* the project changed: a new game from it, started where the player was, with the log and the settings kept */
bool st_app_play_reload(st_app *a) {
    if (!a->play) return false;
    st_play *old = a->play;
    static char state[4096];
    st_play_ask(old, "state", state, sizeof state);
    bool paused = old->paused;
    char err[300];
    st_play_close(old);
    a->play = NULL;
    st_play *p = make_and_start(a, err, sizeof err);
    if (!p) {
        free_snapshot(a);
        a->play_focus = false;
        st_app_message(a, true, "Could not make the game again: %s", err);
        return false;
    }
    a->play = p;
    char cmd[4200], out[16];
    if (!strncmp(state, "mode\tmap", 8)) {
        snprintf(cmd, sizeof cmd, "restore %s", state);
        st_play_ask(p, cmd, out, sizeof out);
    }
    if (a->play_boxes) st_play_ask(p, "boxes on", out, sizeof out);
    st_play_note(p, "-- your changes are in: the game started again where you were --");
    if (paused) {
        st_play_step(p, 0);   /* something to look at */
        st_play_pause(p, true);
    }
    ask_now(a);
    return true;
}

bool st_app_game_keys(const st_app *a) { return (a->play && a->play_focus) || (a->learn_play && a->learn_focus); }

/* the game's buttons on the keyboard (the console's default keys) */
unsigned st_app_game_buttons(const bool *held) {
    unsigned b = 0;
    static const int map[ST_GAME_KEY_COUNT] = { KB_BTN_UP, KB_BTN_DOWN, KB_BTN_LEFT, KB_BTN_RIGHT, KB_BTN_A, KB_BTN_B,
                                                KB_BTN_C, KB_BTN_L, KB_BTN_R, KB_BTN_START, KB_BTN_SELECT };
    for (int i = 0; i < ST_GAME_KEY_COUNT; i++) if (held[i]) b |= KB_BTN_MASK(map[i]);
    return b;
}

/* ------------------------------------------------------------------ what the game is asked */
static void refresh(st_app *a) {
    st_play *p = a->play;
    st_play_ask(p, "watch", a->play_watch, sizeof a->play_watch);
    st_play_ask(p, "objects", a->play_objects, sizeof a->play_objects);
    if (a->play_obj > 0) {
        char cmd[40];
        snprintf(cmd, sizeof cmd, "object %d", a->play_obj);
        st_play_ask(p, cmd, a->play_object, sizeof a->play_object);
    } else {
        a->play_object[0] = 0;
    }
    st_play_read_log(p);
    a->play_ask_t = a->now;
}

/* the next line of an answer (tab-separated fields, split in place into f) */
static char *next_line(char *s, char **f, int nf, int *got) {
    if (!s || !*s) return NULL;
    char *end = strchr(s, '\n');
    if (end) *end++ = 0;
    int n = 0;
    char *c = s;
    while (n < nf) {
        f[n++] = c;
        char *t = strchr(c, '\t');
        if (!t) break;
        *t = 0;
        c = t + 1;
    }
    *got = n;
    return end ? end : s + strlen(s);
}

/* ------------------------------------------------------------------ the window's parts */
static void watch_tab(st_app *a, int w) {
    mu_Context *ctx = &a->ui->mu;
    static char copy[sizeof a->play_watch];
    snprintf(copy, sizeof copy, "%s", a->play_watch);
    const char *section = "";
    char *s = copy, *f[3];
    int n;
    bool any_var = false, any_data = false;
    while ((s = next_line(s, f, 3, &n))) {
        if (n < 3) continue;
        if (strcmp(section, f[0])) {
            section = f[0];
            mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
            if (!strcmp(section, "var")) { mu_label(ctx, "Variables"); any_var = true; }
            else if (!strcmp(section, "data")) { mu_label(ctx, "game.data (set by scripts)"); any_data = true; }
            else mu_label(ctx, "The game");
        }
        mu_layout_row(ctx, 2, (int[]){ w * 45 / 100, -1 }, 0);
        mu_label(ctx, f[1]);
        mu_label(ctx, f[2]);
    }
    if (!any_var && !any_data) {
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        mu_text(ctx, "This game has no variables (Game tab, Variables) and its scripts keep nothing in game.data.");
    }
}

static void objects_tab(st_app *a, int w) {
    mu_Context *ctx = &a->ui->mu;
    static char copy[sizeof a->play_objects];
    snprintf(copy, sizeof copy, "%s", a->play_objects);
    char *s = copy, *f[6];
    int n, count = 0;
    while ((s = next_line(s, f, 6, &n))) {
        if (n < 5) continue;
        int i = atoi(f[0]);
        char label[160];
        snprintf(label, sizeof label, "%s%s  (%s, %s)%s##playobj%d", f[1], n > 5 && f[5][0] ? " - player" : "", f[2], f[3],
                 strcmp(f[4], "yes") ? " - gone" : "", i);
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        if (st_button_on(a->ui, label, a->play_obj == i)) {
            a->play_obj = a->play_obj == i ? -1 : i;
            ask_now(a);
        }
        if (a->play_obj == i && a->play_object[0]) {
            static char fields[sizeof a->play_object];
            snprintf(fields, sizeof fields, "%s", a->play_object);
            char *t = fields, *g[2];
            int m;
            while ((t = next_line(t, g, 2, &m))) {
                if (m < 2) continue;
                mu_layout_row(ctx, 3, (int[]){ px(a, 12), w * 40 / 100, -1 }, 0);
                mu_label(ctx, "");
                mu_label(ctx, g[0]);
                mu_label(ctx, g[1]);
            }
        }
        count++;
    }
    if (!count) {
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        mu_text(ctx, "No objects on this map (or the title screen is showing).");
    }
}

static void log_tab(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_play *p = a->play;
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    if (!p->nlog) mu_text(ctx, "Nothing yet. game.log(\"text\") and print(...) in a script write here, and so do script errors.");
    int from = p->nlog > 80 ? p->nlog - 80 : 0;
    for (int i = from; i < p->nlog; i++) {
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        mu_text(ctx, p->log[i]);
    }
}

/* the frame-time meter (this computer): a bar a frame, the console's 16.7 ms as a line two thirds of the way up */
static void meter(st_app *a, mu_Rect r) {
    mu_Context *ctx = &a->ui->mu;
    st_play *p = a->play;
    mu_draw_rect(ctx, r, mu_color(30, 27, 44, 255));
    float budget = 1000.0f / 60.0f, top = budget * 1.5f;
    int line_y = r.y + r.h - (int)((float)r.h * budget / top);
    int n = p->ms_n, bw = r.w / ST_PLAY_TIMES > 0 ? r.w / ST_PLAY_TIMES : 1;
    for (int k = 0; k < n; k++) {
        int i = (p->ms_at - n + k + ST_PLAY_TIMES) % ST_PLAY_TIMES;
        float v = p->ms[i] > top ? top : p->ms[i];
        int h = (int)((float)r.h * v / top);
        if (h < 2) h = 2;
        int x = r.x + r.w - (n - k) * bw;
        if (x < r.x) continue;
        mu_draw_rect(ctx, mu_rect(x, r.y + r.h - h, bw, h), p->ms[i] > budget ? mu_color(230, 110, 120, 255) : mu_color(120, 200, 150, 255));
    }
    mu_draw_rect(ctx, mu_rect(r.x, line_y, r.w, 1), mu_color(205, 185, 255, 200));
    st_ui_register(a->ui, "Frame time##play", r);
}

/* ------------------------------------------------------------------ the window */
/* its size around a game picture of gs pixels */
static int window_h(st_app *a, int gs) {
    mu_Context *ctx = &a->ui->mu;
    return ctx->style->title_height + 2 * ctx->style->padding + 4 * st_row_h(a) + gs + px(a, 36) + ctx->style->spacing * 3;
}
static int window_w(st_app *a, int gs) {
    mu_Context *ctx = &a->ui->mu;
    return 2 * ctx->style->padding + gs + ctx->style->spacing + px(a, 310);
}

void st_play_window(st_app *a, int W, int H, int topH) {
    st_play *p = a->play;
    if (!p) return;
    mu_Context *ctx = &a->ui->mu;

    /* the game runs: due ticks, with the keys only while it has the focus */
    unsigned keys = a->play_focus ? a->play_keys : 0;
    if (st_play_advance(p, a->now, keys) > 0 || a->play_ask_t < 0) {
        if (a->play_ask_t < 0 || a->now - a->play_ask_t >= ASK_EVERY) refresh(a);
    }
    if (st_play_quit(p)) {   /* the game asked to quit (kb.quit) */
        st_app_play_stop(a);
        st_app_message(a, false, "The game quit.");
        return;
    }
    /* edits: a new game when the project differs from the one running (once the editing pauses) */
    if (a->play_reload && a->now - a->play_check >= 0.5) {
        a->play_check = a->now;
        if (a->play_proj && a->now - a->last_change >= 0.4 && !st_project_equal(a->play_proj, &a->proj)) {
            st_app_play_reload(a);
            p = a->play;
            if (!p) return;
        }
    }

    if (a->play_zoom < 1 || a->play_zoom > 3) {   /* the largest that fits the window */
        a->play_zoom = 1;
        for (int z = 3; z >= 2; z--) {
            if (window_h(a, px(a, 240 * z)) <= H - topH - px(a, 40) && window_w(a, px(a, 240 * z)) <= W - px(a, 40)) { a->play_zoom = z; break; }
        }
    }
    int zoom = a->play_w > 0 ? 0 : a->play_zoom, gs = px(a, 240 * a->play_zoom), ww = window_w(a, gs), wh = window_h(a, gs);
    if (!zoom) {   /* its corner was dragged: the picture as large as fits, the inspector has the rest */
        int least = px(a, 180);
        ww = mu_clamp(a->play_w, window_w(a, least), mu_max(W, window_w(a, least)));
        wh = mu_clamp(a->play_h, window_h(a, least), mu_max(H, window_h(a, least)));
        gs = mu_min(ww - window_w(a, 0), wh - window_h(a, 0));
    }
    if (a->play_x < 0 || a->play_y < 0) { a->play_x = W - ww - px(a, 12); a->play_y = topH + px(a, 12); }
    if (a->play_x > W - px(a, 80)) a->play_x = W - px(a, 80);
    if (a->play_y > H - px(a, 60)) a->play_y = H - px(a, 60);
    if (a->play_x < -ww + px(a, 80)) a->play_x = -ww + px(a, 80);
    if (a->play_y < 0) a->play_y = 0;
    const char *title = "Play in editor";
    mu_Container *cnt = mu_get_container(ctx, title);
    if (cnt) cnt->rect = mu_rect(a->play_x, a->play_y, ww, wh);
    if (!mu_begin_window_ex(ctx, title, mu_rect(a->play_x, a->play_y, ww, wh), MU_OPT_NOCLOSE | MU_OPT_NOSCROLL)) return;
    cnt = mu_get_current_container(ctx);
    mu_bring_to_front(ctx, cnt);   /* always over the editor */
    st_ui_register(a->ui, "Play window", cnt->rect);

    /* the controls */
    int cw = cnt->body.w - 2 * ctx->style->padding, sp = ctx->style->spacing, bw = (cw - 5 * sp) / 6;
    mu_layout_row(ctx, 6, (int[]){ bw, bw, bw, bw, bw, -1 }, 0);
    if (st_button_on(a->ui, p->paused ? "Resume##play" : "Pause##play", p->paused)) { st_play_pause(p, !p->paused); ask_now(a); }
    if (st_button(a->ui, "Step##play")) {
        st_play_pause(p, true);
        st_play_step(p, keys);
        ask_now(a);
    }
    if (st_button(a->ui, "Restart##play")) {
        int lang = a->play_lang;
        st_app_play_stop(a);
        a->play_lang = lang;
        st_app_play_start(a, -1, 0, 0);
    }
    p = a->play;
    if (!p) { mu_end_window(ctx); return; }
    if (st_button(a->ui, "Stop##play")) { st_app_play_stop(a); mu_end_window(ctx); return; }
    if (st_button_on(a->ui, a->play_boxes ? "Boxes: on##play" : "Boxes: off##play", a->play_boxes)) {
        a->play_boxes = !a->play_boxes;
        char out[16];
        st_play_ask(p, a->play_boxes ? "boxes on" : "boxes off", out, sizeof out);
        if (p->paused) st_play_redraw(p);
    }
    if (st_button_on(a->ui, a->play_reload ? "Reload: on##play" : "Reload: off##play", a->play_reload)) a->play_reload = !a->play_reload;
    int sw = px(a, 34), lw = px(a, 44), rest = cw - lw - 3 * sw - 5 * sp;
    mu_layout_row(ctx, 6, (int[]){ lw, sw, sw, sw, rest / 2, -1 }, 0);
    mu_label(ctx, "Size");
    for (int z = 1; z <= 3; z++) {
        char label[24];
        snprintf(label, sizeof label, "%d×##playzoom", z);
        if (st_button_on(a->ui, label, zoom == z)) { a->play_zoom = z; a->play_w = a->play_h = 0; }
    }
    if (st_button(a->ui, "Own window##play")) st_app_play_window(a);
    if (a->run_sim) { if (st_button(a->ui, "In the simulator##play")) st_app_play_sim(a); }
    else mu_label(ctx, "");

    /* the game and, beside it, the inspector */
    int panel_w = cnt->body.w - 2 * ctx->style->padding - gs - ctx->style->spacing;
    int col_h = wh - window_h(a, 0) + px(a, 36) + 2 * st_row_h(a);
    mu_layout_row(ctx, 2, (int[]){ gs, -1 }, col_h);
    mu_layout_begin_column(ctx);
    mu_layout_row(ctx, 1, (int[]){ gs }, gs);
    mu_Rect gr = mu_layout_next(ctx);
    mu_Id gid = mu_get_id(ctx, "Game screen##play", 17);
    mu_update_control(ctx, gid, gr, 0);
    st_image_argb(a->ui, gr, p->argb, ST_PLAY_W, ST_PLAY_H);
    if (a->play_focus) mu_draw_box(ctx, mu_rect(gr.x - 1, gr.y - 1, gr.w + 2, gr.h + 2), mu_color(205, 185, 255, 255));
    st_ui_register(a->ui, "Game screen##play", gr);
    if (ctx->mouse_pressed && mu_mouse_over(ctx, gr)) a->play_focus = true;
    mu_layout_row(ctx, 1, (int[]){ -1 }, px(a, 36));
    meter(a, mu_layout_next(ctx));
    float avg, max;
    st_play_times(p, &avg, &max);
    char line[200];
    snprintf(line, sizeof line, "%.1f ms a frame (most %.1f; 16.7 fits)   %d draws   Lua %zu KB   frame %llu", avg, max, p->draw_calls,
             st_play_memory(p) / 1024, (unsigned long long)p->ticks);
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    mu_label(ctx, line);
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    mu_label(ctx, a->play_focus ? "Your keys play the game. Esc or a click outside gives them back."
                                : "Click the game to play: arrows, Z = A, X = B, C, A/S = L/R, Return = Start.");
    mu_layout_end_column(ctx);

    mu_layout_begin_column(ctx);
    if (st_play_failed(p)) {
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        mu_text(ctx, "The game stopped with an error (fix it and it reloads):");
        mu_text(ctx, st_play_error(p));
    }
    int tw = panel_w / 4 - ctx->style->spacing;
    mu_layout_row(ctx, 4, (int[]){ tw, tw, tw, -1 }, 0);
    static const char *const TABS[4] = { "Watch##play", "Objects##play", "Log##play", "Speed##play" };
    for (int t = 0; t < 4; t++) if (st_button_on(a->ui, TABS[t], a->play_tab == t)) a->play_tab = t;
    mu_layout_row(ctx, 1, (int[]){ -1 }, -ctx->style->title_height);   /* the corner below it is for dragging */
    mu_begin_panel(ctx, "##playpanel");
    mu_Container *pc = mu_get_current_container(ctx);
    int inner = pc->body.w - 2 * ctx->style->padding;
    if (a->play_tab == 3) st_perf_tab(a, inner);
    else if (a->play_tab == 1) objects_tab(a, inner);
    else if (a->play_tab == 2) {
        static int seen = -1;
        log_tab(a);
        if (seen != p->nlog) { pc->scroll.y = pc->content_size.y; seen = p->nlog; }   /* follow the newest line */
    } else watch_tab(a, inner);
    mu_end_panel(ctx);
    mu_layout_end_column(ctx);

    if (cnt->rect.w != ww || cnt->rect.h != wh) { a->play_w = cnt->rect.w; a->play_h = cnt->rect.h; }   /* its corner was dragged */
    st_grip(a->ui, "Resize##play");
    a->play_x = cnt->rect.x;   /* dragged by its title */
    a->play_y = cnt->rect.y;
    /* a click anywhere else gives the keys back to the editor */
    mu_Rect wr = cnt->rect;
    mu_Vec2 m = ctx->mouse_pos;
    if (ctx->mouse_pressed && !a->play_fresh && !(m.x >= wr.x && m.x < wr.x + wr.w && m.y >= wr.y && m.y < wr.y + wr.h)) a->play_focus = false;
    a->play_fresh = false;
    mu_end_window(ctx);
}

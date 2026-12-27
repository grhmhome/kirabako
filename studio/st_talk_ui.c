/* Kirabako Studio: the Dialogue page (conversations, their lines and choices) and the Menus & text page (how
 * dialogue and menus look, and the ready-made menus), each with a preview drawn the way the game draws it. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "st_app_int.h"
#include "st_fonts.h"
#include "st_talk.h"
#include "kirabako/kb_gfx2d.h"
#include "kirabako/kb_surface.h"

static int px(st_app *a, int v) { return st_ui_px(a->ui, v); }

/* {score} and {variable} as they are when a game starts */
static void fill(const st_project *p, const char *in, char *out, size_t cap) {
    size_t n = 0;
    while (*in && n + 1 < cap) {
        const char *close = *in == '{' ? strchr(in, '}') : NULL;
        if (close && close - in - 1 < ST_NAME_MAX) {
            char name[ST_NAME_MAX];
            snprintf(name, sizeof name, "%.*s", (int)(close - in - 1), in + 1);
            int v = st_project_find_var(p, name);
            if (v >= 0 || !strcmp(name, "score")) {
                n += (size_t)snprintf(out + n, cap - n, "%d", v >= 0 ? p->var[v].value : 0);
                if (n >= cap) n = cap - 1;
                in = close + 1;
                continue;
            }
        }
        out[n++] = *in++;
    }
    out[n] = 0;
}

/* draws into a 240×240 picture: what `draw` puts on the map's first screen */
static uint8_t PIX[240 * 240];
static void begin_picture(void) {
    static kb_surface s;
    kb_surface_wrap(&s, PIX, 240, 240, 240);
    kb_draw_state_push();
    kb_draw_state_reset();
    kb_target(&s);
}
static void end_picture(void) { kb_draw_state_pop(); }

static void preview(st_app *a, int pal, const char *label, int size) {
    mu_Context *ctx = &a->ui->mu;
    mu_layout_row(ctx, 1, (int[]){ size }, size);
    mu_Rect r = mu_layout_next(ctx);
    st_image(a->ui, r, PIX, 240, 240, st_pal_colours(a, pal), false);
    st_ui_register(a->ui, label, r);
}

void st_menu_picture(st_app *a, const char *title, const char *const *items, int n, int sel, int pal, const char *label, int size) {
    begin_picture();
    st_talk_backdrop(&a->proj);
    st_talk_menu(&a->proj, title, items, n, sel, false);
    end_picture();
    preview(a, pal, label, size);
}

/* ------------------------------------------------------------------ the Dialogue page */
static void dialogue_list(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_project *p = &a->proj;
    for (int i = 0; i < p->ndlg; i++) {
        char label[90];
        snprintf(label, sizeof label, "%s##dlg%d", p->dlg[i].name, i);
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        if (st_button_on(a->ui, label, a->sel_dlg == i)) { a->sel_dlg = i; a->dlg_line = 0; a->dlg_sel = 0; }
    }
    if (!a->new_dlg[0]) snprintf(a->new_dlg, sizeof a->new_dlg, "Talk %d", p->ndlg + 1);
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    st_note(a, p->ndlg ? "A new one, named:" : "The first one, named:");
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    char typed[ST_NAME_MAX];
    if (st_edit_text(a, "New dialogue name", a->new_dlg, typed, sizeof typed)) snprintf(a->new_dlg, sizeof a->new_dlg, "%s", typed);
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    if (st_button(a->ui, "+ Dialogue")) {
        if (st_project_find_dialogue(p, a->new_dlg) >= 0 || !a->new_dlg[0]) {
            st_app_message(a, true, "There is already a dialogue called \"%s\": type another name", a->new_dlg);
        } else {
            st_app_change(a);
            int k = st_project_add_dialogue(p, a->new_dlg);
            if (k < 0) st_app_message(a, true, "No room for more dialogue (%d at most)", ST_MAX_DIALOGUES);
            else { a->sel_dlg = k; a->dlg_line = 0; a->new_dlg[0] = 0; }
        }
    }
}

static void portrait_menu(st_app *a, int di, int li, int width) {
    st_project *p = &a->proj;
    st_dlg_line *ln = &p->dlg[di].line[li];
    char label[90], popup[40];
    snprintf(label, sizeof label, "%s##dlgface%d", ln->portrait >= 0 && ln->portrait < p->nspr ? p->spr[ln->portrait].name : "(no portrait)", li);
    snprintf(popup, sizeof popup, "dlgface %d", li);
    if (!st_menu(a, label, popup)) return;
    for (int i = -1; i < p->nspr; i++) {
        char item[90];
        snprintf(item, sizeof item, "%s##dfi%d", i < 0 ? "(no portrait)" : p->spr[i].name, i);
        if (st_menu_item(a, item, ln->portrait == i, width) && ln->portrait != i) {
            st_app_change(a);
            p->dlg[di].line[li].portrait = i;
        }
    }
    mu_end_popup(&a->ui->mu);
}

static void choice_row(st_app *a, int di, int ci) {
    mu_Context *ctx = &a->ui->mu;
    st_project *p = &a->proj;
    st_dlg_choice *c = &p->dlg[di].choice[ci];
    int bw = px(a, 30);
    char key[48], label[120], popup[40];
    /* its words (and delete), then where it goes and what it sets */
    mu_layout_row(ctx, 3, (int[]){ px(a, 20), -(bw + ctx->style->spacing), bw }, 0);
    snprintf(label, sizeof label, "%d.", ci + 1);
    mu_label(ctx, label);
    snprintf(key, sizeof key, "dlg%d_choice%d", di, ci);
    st_inline_text(a, key, c->text, sizeof c->text);
    snprintf(label, sizeof label, "x##dlgcdel%d", ci);
    if (st_button(a->ui, label)) {
        st_app_change(a);
        st_dialogue_delete_choice(&p->dlg[di], ci);
        if (a->dlg_sel >= p->dlg[di].nchoices) a->dlg_sel = 0;
        return;
    }
    mu_layout_row(ctx, 7, (int[]){ px(a, 20), px(a, 34), px(a, 140), px(a, 52), px(a, 110), px(a, 60), -1 }, 0);
    mu_label(ctx, "");
    c = &p->dlg[di].choice[ci];
    st_note(a, "then");
    c = &p->dlg[di].choice[ci];
    snprintf(label, sizeof label, "%s##dlgnext%d", c->next[0] ? c->next : "(the talk ends)", ci);
    snprintf(popup, sizeof popup, "dlgnext %d", ci);
    if (st_menu(a, label, popup)) {
        for (int i = -1; i < p->ndlg; i++) {
            const char *nm = i < 0 ? "" : p->dlg[i].name;
            char item[90];
            snprintf(item, sizeof item, "%s##dni%d", i < 0 ? "(the talk ends)" : nm, i);
            if (st_menu_item(a, item, !strcmp(c->next, nm), px(a, 200)) && strcmp(c->next, nm)) {
                st_app_change(a);
                snprintf(p->dlg[di].choice[ci].next, ST_NAME_MAX, "%s", nm);
            }
        }
        mu_end_popup(ctx);
    }
    c = &p->dlg[di].choice[ci];
    st_note(a, "and set");
    snprintf(label, sizeof label, "%s##dlgvar%d", c->var[0] ? c->var : "(nothing)", ci);
    snprintf(popup, sizeof popup, "dlgvar %d", ci);
    if (st_menu(a, label, popup)) {
        for (int i = -2; i < p->nvar; i++) {
            const char *nm = i == -2 ? "" : i == -1 ? "score" : p->var[i].name;
            char item[90];
            snprintf(item, sizeof item, "%s##dvi%d", i == -2 ? "(nothing)" : nm, i);
            if (st_menu_item(a, item, !strcmp(c->var, nm), px(a, 180)) && strcmp(c->var, nm)) {
                st_app_change(a);
                snprintf(p->dlg[di].choice[ci].var, ST_NAME_MAX, "%s", nm);
            }
        }
        mu_end_popup(ctx);
    }
    c = &p->dlg[di].choice[ci];
    snprintf(key, sizeof key, "dlg%d_value%d", di, ci);
    if (c->var[0]) { st_number_field(a, key, &c->value, -1000000, 1000000); st_note(a, "(its value)"); }
    else { mu_label(ctx, ""); mu_label(ctx, ""); }
}

static void dialogue_form(st_app *a, int di) {
    mu_Context *ctx = &a->ui->mu;
    st_project *p = &a->proj;
    st_dialogue *d = &p->dlg[di];
    int lw = st_label_w(a), bw = px(a, 30);
    mu_layout_row(ctx, 3, (int[]){ lw, -(px(a, 150) + ctx->style->spacing), px(a, 150) }, 0);
    mu_label(ctx, "Name");
    char typed[ST_NAME_MAX];
    if (st_edit_text(a, "Dialogue name", d->name, typed, sizeof typed) && typed[0]) {
        if (st_project_find_dialogue(p, typed) >= 0 && strcmp(typed, d->name)) {
            st_app_message(a, true, "There is already a dialogue called \"%s\"", typed);
        } else if (strcmp(typed, d->name)) {
            st_app_change_grouped(a);
            st_project_rename_dialogue(p, di, typed);
        }
    }
    if (st_button(a->ui, "Delete dialogue")) {
        st_app_change(a);
        st_project_delete_dialogue(p, di);
        if (a->sel_dlg >= p->ndlg) a->sel_dlg = p->ndlg - 1;
        a->dlg_line = 0;
        return;
    }
    d = &p->dlg[di];
    st_paragraph(a, "Each line is one speaker's words; long words go on over more boxes. A shows the next.");
    for (int i = 0; i < d->nlines; i++) {
        char key[48], label[60];
        mu_layout_row(ctx, 8, (int[]){ px(a, 20), px(a, 130), px(a, 140), px(a, 62), bw, bw, bw, -1 }, 0);
        snprintf(label, sizeof label, "%d.", i + 1);
        mu_label(ctx, label);
        snprintf(key, sizeof key, "dlg%d_who%d", di, i);
        st_inline_text(a, key, d->line[i].who, sizeof d->line[i].who);
        portrait_menu(a, di, i, px(a, 200));
        d = &p->dlg[di];
        snprintf(label, sizeof label, "Show##dlgshow%d", i);
        if (st_button_on(a->ui, label, a->dlg_line == i)) a->dlg_line = i;
        snprintf(label, sizeof label, "^##dlgup%d", i);
        if (st_button(a->ui, label) && i > 0) { st_app_change(a); st_dialogue_move_line(&p->dlg[di], i, -1); }
        snprintf(label, sizeof label, "v##dlgdn%d", i);
        if (st_button(a->ui, label) && i + 1 < p->dlg[di].nlines) { st_app_change(a); st_dialogue_move_line(&p->dlg[di], i, 1); }
        snprintf(label, sizeof label, "x##dlgdel%d", i);
        if (st_button(a->ui, label) && p->dlg[di].nlines > 1) {
            st_app_change(a);
            st_dialogue_delete_line(&p->dlg[di], i);
            if (a->dlg_line >= p->dlg[di].nlines) a->dlg_line = p->dlg[di].nlines - 1;
        }
        mu_label(ctx, "");
        d = &p->dlg[di];
        if (i >= d->nlines) break;
        mu_layout_row(ctx, 2, (int[]){ px(a, 20), -1 }, 0);
        mu_label(ctx, "");
        snprintf(key, sizeof key, "dlg%d_text%d", di, i);
        st_inline_text(a, key, d->line[i].text, sizeof d->line[i].text);
        d = &p->dlg[di];
    }
    mu_layout_row(ctx, 2, (int[]){ px(a, 120), -1 }, 0);
    if (st_button(a->ui, "+ Line")) {
        st_app_change(a);
        int k = st_dialogue_add_line(&p->dlg[di], p->dlg[di].nlines - 1);
        if (k < 0) st_app_message(a, true, "A dialogue has at most %d lines: go on in another one (a choice can lead to it)", ST_DLG_LINES);
        else a->dlg_line = k;
    }
    st_note(a, "the same speaker goes on");
    d = &p->dlg[di];
    st_heading(a->ui, "Choices");
    st_paragraph(a, d->nchoices ? "Shown with the last line. Up and Down pick, A takes one. A choice can set a variable (for "
                                  "an event's \"only if\" later) and go on to another dialogue."
                                : "None: the talk ends after the last line. Add choices to ask the player something.");
    for (int i = 0; i < p->dlg[di].nchoices; i++) choice_row(a, di, i);
    mu_layout_row(ctx, 1, (int[]){ px(a, 120) }, 0);
    if (p->dlg[di].nchoices < ST_DLG_CHOICES && st_button(a->ui, "+ Choice")) {
        st_app_change(a);
        st_dialogue_add_choice(&p->dlg[di]);
        a->dlg_line = p->dlg[di].nlines - 1;
    }
    d = &p->dlg[di];
    if (d->nchoices > 1 && a->dlg_line == d->nlines - 1) {
        mu_layout_row(ctx, 1 + d->nchoices, (int[]){ px(a, 150), px(a, 70), px(a, 70), px(a, 70), px(a, 70) }, 0);
        st_note(a, "Preview with chosen:");
        for (int i = 0; i < d->nchoices; i++) {
            char label[30];
            snprintf(label, sizeof label, "%d##dlgpick%d", i + 1, i);
            if (st_button_on(a->ui, label, a->dlg_sel == i)) a->dlg_sel = i;
        }
    }
}

static void dialogue_preview(st_app *a, int di, int size) {
    const st_project *p = &a->proj;
    const st_dialogue *d = &p->dlg[di];
    int line = a->dlg_line >= 0 && a->dlg_line < d->nlines ? a->dlg_line : 0;
    char text[ST_DLG_TEXT * 2];
    fill(p, d->line[line].text, text, sizeof text);
    begin_picture();
    st_talk_backdrop(p);
    st_talk_dialogue(p, d, line, text, a->dlg_sel < d->nchoices ? a->dlg_sel : 0);
    end_picture();
    mu_layout_row(&a->ui->mu, 1, (int[]){ -1 }, 0);
    char cap[120];
    snprintf(cap, sizeof cap, "Line %d, as the game shows it (its first box):", line + 1);
    st_note(a, cap);
    preview(a, st_talk_palette(p), "Dialogue preview", size);
}

void st_dialogue_page(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_project *p = &a->proj;
    st_heading(a->ui, "Dialogue");
    if (a->sel_dlg >= p->ndlg) a->sel_dlg = p->ndlg - 1;
    if (a->sel_dlg < 0 && p->ndlg) a->sel_dlg = 0;
    int full = mu_get_current_container(ctx)->body.w - 2 * ctx->style->padding;
    int list = px(a, 190), pv = px(a, 480), sp = ctx->style->spacing;
    if (full - list - pv - 2 * sp < px(a, 470)) pv = px(a, 240);   /* a narrow window: a smaller preview */
    bool side = full - list - pv - 2 * sp >= px(a, 470);
    mu_layout_row(ctx, side ? 3 : 2, (int[]){ list, side ? full - list - pv - 2 * sp : -1, -1 }, 0);
    mu_layout_begin_column(ctx);
    dialogue_list(a);
    mu_layout_end_column(ctx);
    mu_layout_begin_column(ctx);
    if (a->sel_dlg < 0) {
        st_paragraph(a, "No dialogue yet. Type a name on the left and press + Dialogue. Then make an object people can "
                        "talk to: on its events, \"When the player talks to it\" with the action Show dialogue.");
    } else {
        dialogue_form(a, a->sel_dlg);
        if (!side && a->sel_dlg >= 0 && a->sel_dlg < p->ndlg) dialogue_preview(a, a->sel_dlg, pv);
    }
    mu_layout_end_column(ctx);
    if (side) {
        mu_layout_begin_column(ctx);
        if (a->sel_dlg >= 0 && a->sel_dlg < p->ndlg) dialogue_preview(a, a->sel_dlg, pv);
        mu_layout_end_column(ctx);
    }
}

/* ------------------------------------------------------------------ the Menus & text page */
static void menus_preview(st_app *a, int size) {
    mu_Context *ctx = &a->ui->mu;
    st_project *p = &a->proj;
    mu_layout_row(ctx, 4, (int[]){ px(a, 100), px(a, 100), px(a, 110), px(a, 100) }, 0);
    static const char *const TABS[4] = { "Dialogue##mp", "Pause##mp", "Game over##mp", "Title##mp" };
    for (int i = 0; i < 4; i++) if (st_button_on(a->ui, TABS[i], a->menu_preview == i)) a->menu_preview = i;
    int pal = st_talk_palette(p);
    if (a->menu_preview == 3) {   /* the title screen with its menu */
        st_card_picture(a, &p->title, false, PIX);
        pal = p->title.pal >= 0 && p->title.pal < p->npal ? p->title.pal : 0;
        begin_picture();
        if (p->menus.title_menu && p->menus.nitems > 0) {   /* every item (Continue and Load show once there is a save) */
            static char words[ST_MAX_MENU_ITEMS][ST_TEXT_MAX * 2];
            const char *items[ST_MAX_MENU_ITEMS];
            for (int i = 0; i < p->menus.nitems; i++) {
                fill(p, p->menus.item[i].text, words[i], sizeof words[i]);
                items[i] = words[i];
            }
            st_talk_menu(p, "", items, p->menus.nitems, 0, true);
        }
        end_picture();
    } else {
        begin_picture();
        st_talk_backdrop(p);
        if (a->menu_preview == 1) {
            const char *items[5];
            int n = 0;
            items[n++] = "Continue";
            items[n++] = "Restart this map";
            if (p->menus.saves > 0) items[n++] = "Save the game";
            if (p->opt.on || p->nlang > 0) items[n++] = "Settings";
            items[n++] = p->title.on ? "Quit to the title" : "Start again";
            st_talk_menu(p, "PAUSED", items, n, 0, false);
        } else if (a->menu_preview == 2) {
            const char *items[2] = { "Try again", p->title.on ? "Quit to the title" : "Start again" };
            st_talk_menu(p, "GAME OVER", items, 2, 0, false);
        } else {
            st_dialogue sample;
            memset(&sample, 0, sizeof sample);
            if (p->ndlg > 0) sample = p->dlg[0];
            else {
                sample.nlines = 1;
                snprintf(sample.line[0].who, sizeof sample.line[0].who, "Someone");
                sample.line[0].portrait = p->nspr > 0 ? 0 : -1;
                snprintf(sample.line[0].text, sizeof sample.line[0].text, "Hello! This is how people talk in your game.");
            }
            char text[ST_DLG_TEXT * 2];
            fill(p, sample.line[0].text, text, sizeof text);
            st_talk_dialogue(p, &sample, 0, text, 0);
        }
        end_picture();
    }
    if (a->menu_preview == 3 && !p->menus.title_menu) {
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        st_note(a, p->title.on ? "The title menu is off: the title shows its prompt." : "The title screen is off (Title & end screens).");
    }
    preview(a, pal, "Menus preview", size);
}

void st_menus_page(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_project *p = &a->proj;
    int full = mu_get_current_container(ctx)->body.w - 2 * ctx->style->padding;
    int pv = px(a, 480), sp = ctx->style->spacing;
    if (full - pv - sp < px(a, 520)) pv = px(a, 240);
    bool side = full - pv - sp >= px(a, 520);
    mu_layout_row(ctx, side ? 2 : 1, (int[]){ side ? full - pv - sp : -1, -1 }, 0);
    mu_layout_begin_column(ctx);
    st_heading(a->ui, "How dialogue and menus look");
    int lw = st_label_w(a);
    mu_layout_row(ctx, 1 + ST_FONT_COUNT, (int[]){ lw, px(a, 120), px(a, 70), px(a, 70), px(a, 70), px(a, 70) }, 0);
    mu_label(ctx, "Font");
    for (int f = 0; f < ST_FONT_COUNT; f++) {
        char label[60];
        snprintf(label, sizeof label, "%s##font", st_font_names[f]);
        if (st_button_on(a->ui, label, p->look.font == f) && p->look.font != f) { st_app_change(a); p->look.font = f; }
    }
    mu_layout_row(ctx, 1 + ST_BOX_COUNT, (int[]){ lw, px(a, 64), px(a, 74), px(a, 64), px(a, 64), px(a, 64), px(a, 64) }, 0);
    mu_label(ctx, "Box");
    for (int b = 0; b < ST_BOX_COUNT; b++) {
        char label[60];
        snprintf(label, sizeof label, "%s##box", st_box_names[b]);
        if (st_button_on(a->ui, label, p->look.box == b) && p->look.box != b) { st_app_change(a); p->look.box = b; }
    }
    if (p->look.box == ST_BOX_PICTURE) {   /* the sprite it is made from */
        mu_layout_row(ctx, 3, (int[]){ lw, px(a, 200), -1 }, 0);
        mu_label(ctx, "Box picture");
        char label[90];
        snprintf(label, sizeof label, "%s##boxspr", p->look.box_sprite >= 0 && p->look.box_sprite < p->nspr ? p->spr[p->look.box_sprite].name
                                                                                                           : "(choose a sprite)");
        if (st_menu(a, label, "box sprite")) {
            for (int i = 0; i < p->nspr; i++) {
                char item[90];
                snprintf(item, sizeof item, "%s##bsi%d", p->spr[i].name, i);
                if (st_menu_item(a, item, p->look.box_sprite == i, px(a, 220)) && p->look.box_sprite != i) {
                    st_app_change(a);
                    p->look.box_sprite = i;
                }
            }
            if (p->nspr == 0) {
                mu_layout_row(ctx, 1, (int[]){ px(a, 220) }, 0);
                mu_label(ctx, "Draw one on the Art tab");
            }
            mu_end_popup(ctx);
        }
        const st_sprite *bs = p->look.box_sprite >= 0 && p->look.box_sprite < p->nspr ? &p->spr[p->look.box_sprite] : NULL;
        st_note(a, !bs ? "until then a plain box" : bs->w < 3 || bs->h < 3 ? "too small (3×3 at least): a plain box" : "");
        st_paragraph(a, "Draw a box as a sprite (9×9 or bigger works well). Its first frame is cut in nine: the corners (a third "
                        "of its width and height) stay as drawn, the edges and the middle repeat to fill any size. See-through "
                        "pixels show the game behind.");
    } else if (p->look.box == ST_BOX_NONE) {
        st_paragraph(a, "No box: only the words (and the names, portraits and the chosen item's mark). Pick colours for the words "
                        "that show on your maps.");
    }
    const uint32_t *pal = st_pal_colours(a, st_talk_palette(p));
    st_slot_row(a, "Inside", &p->look.bg, pal, "Box inside %d");
    st_slot_row(a, "Edge", &p->look.border, pal, "Box edge %d");
    st_slot_row(a, "Words", &p->look.ink, pal, "Box words %d");
    st_slot_row(a, "Chosen", &p->look.accent, pal, "Box chosen %d");
    mu_layout_row(ctx, 3, (int[]){ lw, px(a, 64), -1 }, 0);
    mu_label(ctx, "Typing speed");
    st_number_field(a, "Typing speed", &p->look.speed, 0, 1000);
    st_note(a, "letters a second (0: all at once)");
    mu_layout_row(ctx, 3, (int[]){ lw, px(a, 90), px(a, 90) }, 0);
    mu_label(ctx, "Dialogue at");
    if (st_button_on(a->ui, "Bottom##where", !p->look.top) && p->look.top) { st_app_change(a); p->look.top = false; }
    if (st_button_on(a->ui, "Top##where", p->look.top) && !p->look.top) { st_app_change(a); p->look.top = true; }
    mu_layout_row(ctx, 2, (int[]){ lw, px(a, 240) }, 0);
    mu_label(ctx, "Letter sound");
    st_sound_menu(a, p->look.blip, "##blip", "blip", false, px(a, 240));

    st_heading(a->ui, "Ready-made menus");
    mu_layout_row(ctx, 2, (int[]){ px(a, 200), -1 }, 0);
    if (st_button_on(a->ui, p->menus.pause ? "Pause menu: on" : "Pause menu: off", p->menus.pause)) {
        st_app_change(a);
        p->menus.pause = !p->menus.pause;
    }
    st_note(a, "START pauses: Continue, Restart this map, Save (with slots), Settings, Quit");
    mu_layout_row(ctx, 3, (int[]){ lw, px(a, 64), -1 }, 0);
    mu_label(ctx, "Lives");
    st_number_field(a, "Lives", &p->menus.lives, 0, 99);
    st_note(a, p->menus.lives ? "then Game over: Try again or Quit (shown on screen)" : "0: as many tries as it takes");
    st_heading(a->ui, "Saved games");
    mu_layout_row(ctx, 3, (int[]){ lw, px(a, 64), -1 }, 0);
    mu_label(ctx, "Save slots");
    st_number_field(a, "Save slots", &p->menus.saves, 0, ST_MAX_SAVES);
    st_note(a, p->menus.saves == 0 ? "0: the game is not saved" : p->menus.saves == 1 ? "one saved game" : "each new game picks a slot");
    if (p->menus.saves > 0) {
        mu_layout_row(ctx, 2, (int[]){ px(a, 200), -1 }, 0);
        if (st_button_on(a->ui, p->menus.autosave ? "Save at each map: on" : "Save at each map: off", p->menus.autosave)) {
            st_app_change(a);
            p->menus.autosave = !p->menus.autosave;
        }
        st_note(a, "also: the pause menu's Save, and the Save the game action");
    }

    st_heading(a->ui, "Title menu");
    mu_layout_row(ctx, 2, (int[]){ px(a, 200), -1 }, 0);
    if (st_button_on(a->ui, p->menus.title_menu ? "Title menu: on" : "Title menu: off", p->menus.title_menu)) {
        st_app_change(a);
        p->menus.title_menu = !p->menus.title_menu;
    }
    st_note(a, p->title.on ? "these items, top to bottom, instead of the title's prompt" : "needs the title screen (Title & end screens)");
    if (p->menus.title_menu) {
        int bw = px(a, 30);
        for (int i = 0; i < p->menus.nitems; i++) {
            st_title_item *it = &p->menus.item[i];
            char key[48], label[120], popup[40];
            mu_layout_row(ctx, 5, (int[]){ px(a, 20), -(3 * (bw + ctx->style->spacing)), bw, bw, bw }, 0);
            snprintf(label, sizeof label, "%d.", i + 1);
            mu_label(ctx, label);
            snprintf(key, sizeof key, "titem%d", i);
            st_inline_text(a, key, it->text, sizeof it->text);
            snprintf(label, sizeof label, "^##titup%d", i);
            if (st_button(a->ui, label) && i > 0) { st_app_change(a); st_menus_move_item(&p->menus, i, -1); }
            snprintf(label, sizeof label, "v##titdn%d", i);
            if (st_button(a->ui, label) && i + 1 < p->menus.nitems) { st_app_change(a); st_menus_move_item(&p->menus, i, 1); }
            snprintf(label, sizeof label, "x##titdel%d", i);
            if (st_button(a->ui, label)) { st_app_change(a); st_menus_delete_item(&p->menus, i); break; }
            it = &p->menus.item[i];
            mu_layout_row(ctx, 3, (int[]){ px(a, 20), px(a, 200), -1 }, 0);
            mu_label(ctx, "");
            snprintf(label, sizeof label, "%s##titkind%d", st_item_names[it->kind], i);
            snprintf(popup, sizeof popup, "titkind %d", i);
            if (st_menu(a, label, popup)) {
                for (int k = 0; k < ST_ITEM_COUNT; k++) {
                    char item[80];
                    snprintf(item, sizeof item, "%s##tki%d", st_item_names[k], k);
                    if (st_menu_item(a, item, it->kind == k, px(a, 220)) && it->kind != k) {
                        st_app_change(a);
                        p->menus.item[i].kind = k;
                    }
                }
                mu_end_popup(ctx);
            }
            it = &p->menus.item[i];
            if (it->kind == ST_ITEM_DIALOGUE) {
                snprintf(label, sizeof label, "%s##titref%d", it->ref[0] ? it->ref : "(choose a dialogue)", i);
                snprintf(popup, sizeof popup, "titref %d", i);
                if (st_menu(a, label, popup)) {
                    for (int k = 0; k < p->ndlg; k++) {
                        char item[90];
                        snprintf(item, sizeof item, "%s##tri%d", p->dlg[k].name, k);
                        if (st_menu_item(a, item, !strcmp(it->ref, p->dlg[k].name), px(a, 220)) && strcmp(it->ref, p->dlg[k].name)) {
                            st_app_change(a);
                            snprintf(p->menus.item[i].ref, ST_NAME_MAX, "%s", p->dlg[k].name);
                        }
                    }
                    if (p->ndlg == 0) {
                        mu_layout_row(ctx, 1, (int[]){ px(a, 220) }, 0);
                        mu_label(ctx, "Write one on Game → Dialogue");
                    }
                    mu_end_popup(ctx);
                }
            } else if (it->kind == ST_ITEM_LUA) {
                snprintf(key, sizeof key, "titlua%d", i);
                st_inline_text(a, key, it->lua, sizeof it->lua);
            } else {
                static const char *const WHAT[ST_ITEM_COUNT] = {
                    "the first map (with slots: pick one first)", "the last saved game (shown once there is one)",
                    "a list of the saved games", "", "", "back to the console's Library",
                    "the player's settings (the Player settings page says which)" };
                st_note(a, it->kind >= 0 && it->kind < ST_ITEM_COUNT && WHAT[it->kind] ? WHAT[it->kind] : "");
            }
            if ((it->kind == ST_ITEM_CONTINUE || it->kind == ST_ITEM_LOAD) && p->menus.saves == 0) {
                mu_layout_row(ctx, 2, (int[]){ px(a, 20), -1 }, 0);
                mu_label(ctx, "");
                st_note(a, "needs save slots (above): until then it is not shown");
            }
        }
        mu_layout_row(ctx, 2, (int[]){ px(a, 120), -1 }, 0);
        if (p->menus.nitems < ST_MAX_MENU_ITEMS && st_button(a->ui, "+ Item")) {
            st_app_change(a);
            st_menus_add_item(&p->menus, p->menus.nitems == 0 ? ST_ITEM_NEW : ST_ITEM_DIALOGUE);
        }
        st_note(a, "Run Lua can be an option: \"Hard: {hard}\" with game.set_var(\"hard\", 1 - game.var(\"hard\"))");
    }
    st_paragraph(a, "Scripts can use the same look: game.text(\"Hi\", x, y) writes in this font, game.box(x, y, w, h) draws a "
                    "box, game.say(\"Hello\", \"Name\") shows one box of words.");
    if (!side) menus_preview(a, pv);
    mu_layout_end_column(ctx);
    if (side) {
        mu_layout_begin_column(ctx);
        menus_preview(a, pv);
        mu_layout_end_column(ctx);
    }
}

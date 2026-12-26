/* Kirabako Studio: the HUD editor (Game tab → HUD). The preview draws the first map's top-left screen and the HUD over
 * it with st_hud_draw (the game's own steps), with the values the game starts with or ones you try; items are
 * chosen and dragged on it, and set on the right. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "st_app_int.h"
#include "st_talk.h"
#include "kirabako/kb_gfx2d.h"

static int px(st_app *a, int v) { return st_ui_px(a->ui, v); }

static uint8_t PIX[240 * 240];

static void draw_preview(st_app *a) {
    static kb_surface s;
    kb_surface_wrap(&s, PIX, 240, 240, 240);
    kb_draw_state_push();
    kb_draw_state_reset();
    kb_target(&s);
    st_talk_backdrop(&a->proj);
    st_hud_draw(&a->proj, &a->hud_try);
    kb_draw_state_pop();
}

/* a popup's item: true when chosen (and the popup closes) */
static bool pick(st_app *a, const char *label, bool on) {
    mu_layout_row(&a->ui->mu, 1, (int[]){ px(a, 220) }, 0);
    if (!st_button_on(a->ui, label, on)) return false;
    mu_get_current_container(&a->ui->mu)->open = 0;
    return true;
}

/* a row: a label, "none" (when allowed), five swatches of the preview's palette */
static void colour_row(st_app *a, const char *label, const char *key, int *slot, bool none) {
    mu_Context *ctx = &a->ui->mu;
    int sw = px(a, 24);
    mu_layout_row(ctx, 7, (int[]){ px(a, 120), px(a, 54), sw, sw, sw, sw, sw }, sw);
    mu_label(ctx, label);
    char k[80];
    if (none) {
        snprintf(k, sizeof k, "none##%s", key);
        if (st_button_on(a->ui, k, *slot < 0) && *slot >= 0) { st_app_change(a); *slot = -1; }
    } else {
        mu_layout_next(ctx);
    }
    const uint32_t *pal = st_pal_colours(a, st_talk_palette(&a->proj));
    for (int c = 0; c < 5; c++) {
        mu_Rect r = mu_layout_next(ctx);
        snprintf(k, sizeof k, "%s %d", key, c);
        mu_Id id = mu_get_id(ctx, k, (int)strlen(k));
        mu_update_control(ctx, id, r, 0);
        if (ctx->mouse_pressed == MU_MOUSE_LEFT && ctx->focus == id && *slot != c) { st_app_change(a); *slot = c; }
        st_swatch(a->ui, r, pal[c], *slot == c);
        st_ui_register(a->ui, k, r);
    }
}

/* a sprite chosen from the project's ("none" when allowed) */
static void sprite_menu(st_app *a, const char *label, const char *key, int *sprite, bool none) {
    mu_Context *ctx = &a->ui->mu;
    st_project *p = &a->proj;
    mu_layout_row(ctx, 2, (int[]){ px(a, 120), px(a, 220) }, 0);
    mu_label(ctx, label);
    char t[120], popup[64];
    snprintf(popup, sizeof popup, "HUD sprites %s", key);
    snprintf(t, sizeof t, "%s##%s", *sprite >= 0 && *sprite < p->nspr ? p->spr[*sprite].name : none ? "(none)" : "(choose a sprite)", key);
    if (st_button(a->ui, t)) mu_open_popup(ctx, popup);
    if (mu_begin_popup(ctx, popup)) {
        if (none && pick(a, "(none)##hudsprnone", *sprite < 0) && *sprite >= 0) { st_app_change(a); *sprite = -1; }
        for (int i = 0; i < p->nspr; i++) {
            snprintf(t, sizeof t, "%s##hudspr%d", p->spr[i].name, i);
            if (pick(a, t, *sprite == i) && *sprite != i) { st_app_change(a); *sprite = i; }
        }
        if (!p->nspr) {
            mu_layout_row(ctx, 1, (int[]){ px(a, 220) }, 0);
            mu_label(ctx, "Draw one on the Art tab first");
        }
        mu_end_popup(ctx);
    }
}

/* what a number, bar or icons shows: the value, and the variable when it is one */
static void value_menu(st_app *a, st_hud *h) {
    mu_Context *ctx = &a->ui->mu;
    st_project *p = &a->proj;
    mu_layout_row(ctx, 2, (int[]){ px(a, 120), px(a, 220) }, 0);
    mu_label(ctx, "Shows");
    char t[120];
    snprintf(t, sizeof t, "%s##hudvalue", st_hud_value_names[h->value]);
    if (st_button(a->ui, t)) mu_open_popup(ctx, "HUD value");
    if (mu_begin_popup(ctx, "HUD value")) {
        for (int v = 0; v < ST_HV_COUNT; v++) {
            snprintf(t, sizeof t, "%s##hudv%d", st_hud_value_names[v], v);
            if (pick(a, t, h->value == v) && h->value != v) {
                st_app_change(a);
                h = &p->hud.item[a->sel_hud];
                h->value = v;
                if (v == ST_HV_VAR && !h->var[0] && p->nvar > 0) snprintf(h->var, sizeof h->var, "%s", p->var[0].name);
            }
        }
        mu_end_popup(ctx);
    }
    h = &p->hud.item[a->sel_hud];
    if (h->value != ST_HV_VAR) return;
    mu_layout_row(ctx, 2, (int[]){ px(a, 120), px(a, 220) }, 0);
    mu_label(ctx, "Variable");
    snprintf(t, sizeof t, "%s##hudvar", h->var[0] ? h->var : "(choose a variable)");
    if (st_button(a->ui, t)) mu_open_popup(ctx, "HUD variable");
    if (mu_begin_popup(ctx, "HUD variable")) {
        for (int v = 0; v < p->nvar; v++) {
            snprintf(t, sizeof t, "%s##hudvv%d", p->var[v].name, v);
            if (pick(a, t, !strcmp(h->var, p->var[v].name)) && strcmp(h->var, p->var[v].name)) {
                st_app_change(a);
                snprintf(p->hud.item[a->sel_hud].var, ST_NAME_MAX, "%s", p->var[v].name);
            }
        }
        if (!p->nvar) {
            mu_layout_row(ctx, 1, (int[]){ px(a, 220) }, 0);
            mu_label(ctx, "Make one on Game → Variables");
        }
        mu_end_popup(ctx);
    }
}

/* shown always, or only when a variable (or the score, or lives) is something */
static void condition(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_project *p = &a->proj;
    st_hud *h = &p->hud.item[a->sel_hud];
    char t[120];
    bool cond = h->cond_var[0] != 0;
    mu_layout_row(ctx, cond ? 4 : 2, (int[]){ px(a, 120), px(a, 150), px(a, 130), px(a, 70) }, 0);
    mu_label(ctx, "Shown");
    snprintf(t, sizeof t, "%s##hudif", cond ? h->cond_var : "always");
    if (st_button(a->ui, t)) mu_open_popup(ctx, "HUD condition");
    if (mu_begin_popup(ctx, "HUD condition")) {
        int n = p->nvar + 3;
        for (int i = 0; i < n; i++) {
            const char *nm = i == 0 ? "" : i == 1 ? "score" : i == 2 ? "lives" : p->var[i - 3].name;
            snprintf(t, sizeof t, "%s##hudc%d", i == 0 ? "always" : nm, i);
            if (pick(a, t, !strcmp(h->cond_var, nm)) && strcmp(h->cond_var, nm)) {
                st_app_change(a);
                snprintf(p->hud.item[a->sel_hud].cond_var, ST_NAME_MAX, "%s", nm);
            }
        }
        mu_end_popup(ctx);
    }
    h = &p->hud.item[a->sel_hud];
    if (!h->cond_var[0]) return;
    snprintf(t, sizeof t, "%s##hudop", st_op_names[h->cond_op]);
    if (st_button(a->ui, t)) mu_open_popup(ctx, "HUD op");
    if (mu_begin_popup(ctx, "HUD op")) {
        for (int o = 0; o < ST_OP_COUNT; o++) {
            snprintf(t, sizeof t, "%s##hudo%d", st_op_names[o], o);
            if (pick(a, t, h->cond_op == o) && h->cond_op != o) { st_app_change(a); p->hud.item[a->sel_hud].cond_op = o; }
        }
        mu_end_popup(ctx);
    }
    st_number_field(a, "HUD condition value", &p->hud.item[a->sel_hud].cond_val, -1000000000, 1000000000);
}

/* the preview: 2x the screen; click to choose, drag to move */
static void preview(st_app *a, int size) {
    mu_Context *ctx = &a->ui->mu;
    st_project *p = &a->proj;
    draw_preview(a);
    mu_layout_row(ctx, 1, (int[]){ size }, size);
    mu_Rect r = mu_layout_next(ctx);
    st_image(a->ui, r, PIX, 240, 240, st_pal_colours(a, st_talk_palette(p)), false);
    st_ui_register(a->ui, "HUD preview", r);
    if (!p->hud.custom || r.w <= 0) return;
    int sx = (ctx->mouse_pos.x - r.x) * 240 / r.w, sy = (ctx->mouse_pos.y - r.y) * 240 / r.h;
    mu_Id id = mu_get_id(ctx, "HUD preview", 11);
    mu_update_control(ctx, id, r, MU_OPT_HOLDFOCUS);
    if (ctx->focus == id && ctx->mouse_pressed == MU_MOUSE_LEFT) {
        for (int i = p->hud.n - 1; i >= 0; i--) {   /* the one on top */
            int x, y, w, h;
            st_hud_bounds(p, i, &a->hud_try, &x, &y, &w, &h);
            if (sx >= x - 1 && sx < x + w + 1 && sy >= y - 1 && sy < y + h + 1) {
                a->sel_hud = i;
                a->hud_drag = true;
                a->hud_dx = sx - p->hud.item[i].x;
                a->hud_dy = sy - p->hud.item[i].y;
                break;
            }
        }
    }
    if (a->hud_drag) {
        if (!(ctx->mouse_down & MU_MOUSE_LEFT)) a->hud_drag = false;
        else if (a->sel_hud >= 0 && a->sel_hud < p->hud.n) {
            int nx = sx - a->hud_dx, ny = sy - a->hud_dy;
            nx = nx < -240 ? -240 : nx > 480 ? 480 : nx;
            ny = ny < -240 ? -240 : ny > 480 ? 480 : ny;
            st_hud *h = &p->hud.item[a->sel_hud];
            if (nx != h->x || ny != h->y) {
                st_app_change_grouped(a);   /* one drag: one undo step */
                h = &p->hud.item[a->sel_hud];
                h->x = nx;
                h->y = ny;
            }
        }
    }
    if (a->sel_hud >= 0 && a->sel_hud < p->hud.n) {   /* the chosen item: a frame round it */
        int x, y, w, h;
        st_hud_bounds(p, a->sel_hud, &a->hud_try, &x, &y, &w, &h);
        mu_Rect b = mu_rect(r.x + (x - 1) * r.w / 240, r.y + (y - 1) * r.h / 240, (w + 2) * r.w / 240, (h + 2) * r.h / 240);
        mu_draw_box(ctx, b, mu_color(255, 220, 120, 255));
    }
}

/* the value the chosen item shows, to try others in the preview */
static int *try_slot(st_app *a, const st_hud *h) {
    switch (h->value) {
    case ST_HV_SCORE: return &a->hud_try.score;
    case ST_HV_LIVES: return &a->hud_try.lives;
    case ST_HV_VAR: {
        int v = st_project_find_var(&a->proj, h->var);
        return v >= 0 ? &a->hud_try.vars[v] : NULL;
    }
    case ST_HV_MAP_TIME: return &a->hud_try.map_secs;
    case ST_HV_GAME_TIME: return &a->hud_try.game_secs;
    case ST_HV_LEFT: return &a->hud_try.left;
    default: return NULL;
    }
}

static void item_settings(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_project *p = &a->proj;
    st_hud *h = &p->hud.item[a->sel_hud];
    char t[200];
    /* its name */
    {
        char name[ST_NAME_MAX];
        mu_layout_row(ctx, 2, (int[]){ px(a, 120), px(a, 220) }, 0);
        mu_label(ctx, "Name");
        if (st_edit_text(a, "HUD name", h->name, name, sizeof name) && name[0] && strcmp(name, h->name)) {
            bool used = false;
            for (int i = 0; i < p->hud.n; i++) used |= i != a->sel_hud && !strcmp(p->hud.item[i].name, name);
            if (used) st_app_message(a, true, "Another item is called \"%s\"", name);
            else {
                st_app_change_grouped(a);
                snprintf(p->hud.item[a->sel_hud].name, ST_NAME_MAX, "%s", name);
            }
        }
    }
    h = &p->hud.item[a->sel_hud];
    mu_layout_row(ctx, 5, (int[]){ px(a, 120), px(a, 24), px(a, 64), px(a, 24), px(a, 64) }, 0);
    mu_label(ctx, "Place");
    mu_label(ctx, "x");
    st_number_field(a, "HUD x", &h->x, -240, 480);
    mu_label(ctx, "y");
    st_number_field(a, "HUD y", &p->hud.item[a->sel_hud].y, -240, 480);
    h = &p->hud.item[a->sel_hud];
    bool sized = h->kind == ST_HUD_BAR || h->kind == ST_HUD_MINIMAP;
    if (sized) {
        mu_layout_row(ctx, 5, (int[]){ px(a, 120), px(a, 24), px(a, 64), px(a, 24), px(a, 64) }, 0);
        mu_label(ctx, "Size");
        mu_label(ctx, "w");
        st_number_field(a, "HUD w", &h->w, 1, 240);
        mu_label(ctx, "h");
        st_number_field(a, "HUD h", &p->hud.item[a->sel_hud].h, 1, 240);
        h = &p->hud.item[a->sel_hud];
    }
    switch (h->kind) {
    case ST_HUD_TEXT: case ST_HUD_NUMBER:
        mu_layout_row(ctx, 2, (int[]){ px(a, 120), px(a, 220) }, 0);
        mu_label(ctx, h->kind == ST_HUD_TEXT ? "Words" : "Words before");
        st_inline_text(a, "HUD text", h->text, ST_TEXT_MAX);
        h = &p->hud.item[a->sel_hud];
        if (h->kind == ST_HUD_NUMBER) {
            value_menu(a, h);
            h = &p->hud.item[a->sel_hud];
            mu_layout_row(ctx, 4, (int[]){ px(a, 120), px(a, 64), px(a, 160), px(a, 120) }, 0);
            mu_label(ctx, "Digits");
            st_number_field(a, "HUD digits", &h->digits, 0, 9);
            mu_label(ctx, h->digits ? "(0s in front)" : "(as it is)");
            if (st_button_on(a->ui, h->clock ? "As a clock: on##hud" : "As a clock: off##hud", h->clock)) {
                st_app_change(a);
                p->hud.item[a->sel_hud].clock = !h->clock;
            }
        }
        h = &p->hud.item[a->sel_hud];
        colour_row(a, "Colour", "HUD ink", &h->ink, false);
        h = &p->hud.item[a->sel_hud];
        colour_row(a, "Shadow", "HUD shadow", &h->edge, true);
        h = &p->hud.item[a->sel_hud];
        mu_layout_row(ctx, 4, (int[]){ px(a, 120), px(a, 150), px(a, 60), px(a, 64) }, 0);
        mu_label(ctx, "Font");
        snprintf(t, sizeof t, "%s##hudfont", h->game_font ? "the game's" : "the console's");
        if (st_button(a->ui, t)) { st_app_change(a); p->hud.item[a->sel_hud].game_font = !h->game_font; }
        h = &p->hud.item[a->sel_hud];
        if (!h->game_font || p->look.font == ST_FONT_MONO) {
            mu_label(ctx, "size");
            st_number_field(a, "HUD scale", &h->scale, 1, 4);
        }
        break;
    case ST_HUD_BAR:
        value_menu(a, h);
        h = &p->hud.item[a->sel_hud];
        mu_layout_row(ctx, 3, (int[]){ px(a, 120), px(a, 64), -1 }, 0);
        mu_label(ctx, "Full at");
        st_number_field(a, "HUD max", &h->max, 1, 9999);
        mu_label(ctx, "(the bar is full when it is this)");
        h = &p->hud.item[a->sel_hud];
        colour_row(a, "Filled", "HUD ink", &h->ink, true);
        h = &p->hud.item[a->sel_hud];
        colour_row(a, "Empty", "HUD back", &h->back, true);
        h = &p->hud.item[a->sel_hud];
        colour_row(a, "Edge", "HUD edge", &h->edge, true);
        break;
    case ST_HUD_ICONS:
        value_menu(a, h);
        h = &p->hud.item[a->sel_hud];
        sprite_menu(a, "Icon", "hudicon", &h->sprite, false);
        h = &p->hud.item[a->sel_hud];
        sprite_menu(a, "Empty places", "hudicon2", &h->sprite2, true);
        h = &p->hud.item[a->sel_hud];
        mu_layout_row(ctx, 4, (int[]){ px(a, 120), px(a, 64), px(a, 70), px(a, 64) }, 0);
        mu_label(ctx, "Places");
        st_number_field(a, "HUD max", &h->max, 1, 9999);
        mu_label(ctx, "spacing");
        st_number_field(a, "HUD spacing", &p->hud.item[a->sel_hud].spacing, -16, 32);
        break;
    case ST_HUD_PICTURE: sprite_menu(a, "Picture", "hudpic", &h->sprite, false); break;
    case ST_HUD_MINIMAP:
        colour_row(a, "Walls", "HUD ink", &h->ink, true);
        h = &p->hud.item[a->sel_hud];
        colour_row(a, "Floor", "HUD back", &h->back, true);
        h = &p->hud.item[a->sel_hud];
        colour_row(a, "Player", "HUD edge", &h->edge, true);
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        mu_label(ctx, "It shows the main layer's solid tiles, and the player as a dot.");
        break;
    default: break;
    }
    condition(a);
    /* try another value in the preview */
    h = &p->hud.item[a->sel_hud];
    int *slot = (h->kind == ST_HUD_NUMBER || h->kind == ST_HUD_BAR || h->kind == ST_HUD_ICONS) ? try_slot(a, h) : NULL;
    if (slot) {
        mu_layout_row(ctx, 3, (int[]){ px(a, 120), px(a, 64), -1 }, 0);
        mu_label(ctx, "Try");
        st_typed_number(a, "HUD try", slot, -1000000, 1000000);
        mu_label(ctx, "(the preview only)");
    }
}

void st_hud_page(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_project *p = &a->proj;
    st_heading(a->ui, "HUD");
    if (!a->hud_try_set) {
        st_hud_start(p, 0, &a->hud_try);
        a->hud_try_set = true;
    }
    a->hud_try.map = 0;
    if (a->hud_try.lives < 0 && p->menus.lives > 0) a->hud_try.lives = p->menus.lives;
    if (p->menus.lives <= 0) a->hud_try.lives = -1;
    int size = px(a, 480);
    mu_layout_row(ctx, 2, (int[]){ size + 2 * ctx->style->padding, -1 }, 0);
    mu_layout_begin_column(ctx);
    preview(a, size);
    mu_layout_row(ctx, 2, (int[]){ px(a, 200), -1 }, 0);
    if (st_button(a->ui, "Back to the start values")) st_hud_start(p, 0, &a->hud_try);
    mu_label(ctx, "The first map, as the game starts.");
    mu_layout_end_column(ctx);
    mu_layout_begin_column(ctx);
    if (!p->hud.custom) {
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        mu_label(ctx, "This game shows the automatic HUD:");
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        mu_label(ctx, "the score once there is one, lives (if the game has");
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        mu_label(ctx, "them), and the variables marked \"show\".");
        mu_layout_row(ctx, 1, (int[]){ px(a, 220) }, 0);
        if (st_button(a->ui, "Make my own HUD")) {
            st_app_change(a);
            st_hud_make_custom(p);
            a->sel_hud = 0;
        }
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        mu_label(ctx, "It starts as what you see now; then add, move and change.");
        mu_layout_end_column(ctx);
        return;
    }
    /* the items */
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    mu_label(ctx, "Items (later ones are drawn on top):");
    char t[200];
    for (int i = 0; i < p->hud.n; i++) {
        mu_layout_row(ctx, 1, (int[]){ px(a, 340) }, 0);
        snprintf(t, sizeof t, "%s  (%s)%s##hudi%d", p->hud.item[i].name, st_hud_kind_names[p->hud.item[i].kind],
                 st_hud_shown(p, i, &a->hud_try) ? "" : "  - hidden now", i);
        if (st_button_on(a->ui, t, i == a->sel_hud)) a->sel_hud = i;
    }
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    mu_label(ctx, "Add:");
    int bw = px(a, 108);
    mu_layout_row(ctx, 3, (int[]){ bw, bw, bw }, 0);
    for (int k = 0; k < ST_HUD_KIND_COUNT; k++) {
        snprintf(t, sizeof t, "+ %s##hudadd", st_hud_kind_names[k]);
        if (st_button(a->ui, t)) {
            st_app_change(a);
            int i = st_hud_add(p, k);
            if (i >= 0) a->sel_hud = i;
            else st_app_message(a, true, "A HUD can have up to %d items", ST_MAX_HUD);
        }
    }
    if (p->hud.n > 0 && a->sel_hud >= 0 && a->sel_hud < p->hud.n) {
        int sb = px(a, 82);
        mu_layout_row(ctx, 4, (int[]){ sb, sb, sb, sb }, 0);
        if (st_button(a->ui, "Up##hud") && a->sel_hud > 0) { st_app_change(a); st_hud_move(p, a->sel_hud, -1); a->sel_hud--; }
        if (st_button(a->ui, "Down##hud") && a->sel_hud < p->hud.n - 1) { st_app_change(a); st_hud_move(p, a->sel_hud, 1); a->sel_hud++; }
        if (st_button(a->ui, "Copy##hud")) {
            st_app_change(a);
            int i = st_hud_duplicate(p, a->sel_hud);
            if (i >= 0) a->sel_hud = i;
        }
        if (st_button(a->ui, "Delete##hud")) {
            st_app_change(a);
            st_hud_delete(p, a->sel_hud);
            if (a->sel_hud >= p->hud.n) a->sel_hud = p->hud.n - 1;
            if (a->sel_hud < 0) a->sel_hud = 0;
        }
    }
    if (p->hud.n > 0 && a->sel_hud >= 0 && a->sel_hud < p->hud.n) {
        snprintf(t, sizeof t, "%s (%s)", p->hud.item[a->sel_hud].name, st_hud_kind_names[p->hud.item[a->sel_hud].kind]);
        st_heading(a->ui, t);
        item_settings(a);
    }
    mu_layout_row(ctx, 1, (int[]){ px(a, 260) }, 0);
    if (st_button(a->ui, "Use the automatic HUD again")) {
        st_app_change(a);
        p->hud.custom = false;
        p->hud.n = 0;
    }
    mu_layout_end_column(ctx);
}

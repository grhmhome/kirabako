/* Kirabako Studio: the events page (event sheets for the game, a map or an object), the variables page and the
 * title / end screens page. */
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "st_app_int.h"
#include "kirabako/kb_gfx2d.h"

#define OP_NAMES st_op_names
#define BUTTON_NAMES st_button_names

static int px(st_app *a, int v) { return st_ui_px(a->ui, v); }

/* a button that opens a popup; true while the popup is open */
static bool menu(st_app *a, const char *label, const char *popup) {
    if (st_button(a->ui, label)) mu_open_popup(&a->ui->mu, popup);
    return mu_begin_popup(&a->ui->mu, popup) != 0;
}
bool st_menu(st_app *a, const char *label, const char *popup) { return menu(a, label, popup); }

/* one line of a popup; true when chosen (and closes the popup) */
bool st_menu_item(st_app *a, const char *label, bool on, int width);
static bool menu_item(st_app *a, const char *label, bool on, int width) { return st_menu_item(a, label, on, width); }
bool st_menu_item(st_app *a, const char *label, bool on, int width) {
    mu_layout_row(&a->ui->mu, 1, (int[]){ width }, 0);
    if (!st_button_on(a->ui, label, on)) return false;
    mu_get_current_container(&a->ui->mu)->open = 0;
    return true;
}

static void note(st_app *a, const char *text);
void st_note(st_app *a, const char *text) { note(a, text); }

/* the actions' menu: two columns, so all of them fit on a small screen; true when chosen (and closes the popup) */
static bool action_item(st_app *a, const char *label, bool on, int *col) {
    if (*col % 2 == 0) mu_layout_row(&a->ui->mu, 2, (int[]){ px(a, 200), px(a, 200) }, 0);
    (*col)++;
    if (!st_button_on(a->ui, label, on)) return false;
    mu_get_current_container(&a->ui->mu)->open = 0;
    return true;
}

static void note(st_app *a, const char *text) {
    mu_Context *ctx = &a->ui->mu;
    mu_Rect r = mu_layout_next(ctx);
    mu_draw_text(ctx, a->ui->font, text, -1, mu_vec2(r.x, r.y + (r.h - st_font_height(a->ui->font)) / 2), mu_color(150, 146, 170, 255));
}

static const char *owner_name(const st_project *p, int kind, int owner) {
    if (kind == ST_OWN_MAP && owner >= 0 && owner < p->nmap) return p->map[owner].name;
    if (kind == ST_OWN_OBJECT && owner >= 0 && owner < p->nobj) return p->obj[owner].name;
    if (kind == ST_OWN_THING) {
        static char nm[80];
        const st_world *w = p->map[ST_THING_MAP(owner)].w3;
        int i = ST_THING_INDEX(owner);
        if (w && i < w->nthing && w->thing[i].name[0]) snprintf(nm, sizeof nm, "%s", w->thing[i].name);
        else snprintf(nm, sizeof nm, "thing %d", i + 1);
        return nm;
    }
    return "the game";
}

static bool map_is_3d(const st_project *p, int owner_kind, int owner) {
    return owner_kind == ST_OWN_MAP && owner >= 0 && owner < p->nmap && p->map[owner].w3;
}

/* ------------------------------------------------------------------ one action */
/* the popup of names (variables, objects or maps) for an action's ref */
static void ref_menu(st_app *a, int ei, int k, int what) {
    st_project *p = &a->proj;
    st_action *ac = &p->ev[ei].act[k];
    char label[120], popup[48];
    snprintf(label, sizeof label, "%s##ev%d_a%d_ref", ac->ref[0] ? ac->ref : what == 0 ? "(choose a variable)" : what == 1 ? "(choose an object)"
             : what == 2 ? "(choose a map)" : what == 3 ? "(choose a dialogue)" : what == 5 ? "(all of them)" : what == 6 ? "(choose a cutscene)"
             : "(choose particles)", ei, k);
    snprintf(popup, sizeof popup, "ref %d %d", ei, k);
    if (!menu(a, label, popup)) return;
    int n = what == 0 ? p->nvar + 1 : what == 1 ? p->nobj : what == 2 ? p->nmap : what == 3 ? p->ndlg : what == 5 ? p->npfx + 1
          : what == 6 ? p->nscene : p->npfx;
    for (int i = 0; i < n; i++) {
        const char *nm = what == 0 ? (i == 0 ? "score" : p->var[i - 1].name) : what == 1 ? p->obj[i].name : what == 2 ? p->map[i].name
                       : what == 3 ? p->dlg[i].name : what == 5 ? (i == 0 ? "" : p->pfx[i - 1].name) : what == 6 ? p->scene[i].name
                       : p->pfx[i].name;
        if (what == 5 && i == 0) {   /* stopping: every effect */
            if (menu_item(a, "(all of them)##refall", !ac->ref[0], px(a, 220))) { st_app_change(a); p->ev[ei].act[k].ref[0] = 0; }
            continue;
        }
        char item[100];
        snprintf(item, sizeof item, "%s##refi%d", nm, i);
        if (menu_item(a, item, !strcmp(ac->ref, nm), px(a, 220))) {
            st_app_change(a);
            snprintf(p->ev[ei].act[k].ref, ST_NAME_MAX, "%s", nm);
        }
    }
    if (what == 0 && p->nvar == 0) {
        mu_layout_row(&a->ui->mu, 1, (int[]){ px(a, 220) }, 0);
        mu_label(&a->ui->mu, "Make variables on Game → Variables");
    }
    if (what == 3 && p->ndlg == 0) {
        mu_layout_row(&a->ui->mu, 1, (int[]){ px(a, 220) }, 0);
        mu_label(&a->ui->mu, "Write dialogue on Game → Dialogue");
    }
    if (what == 6 && p->nscene == 0) {
        mu_layout_row(&a->ui->mu, 1, (int[]){ px(a, 220) }, 0);
        mu_label(&a->ui->mu, "Make one on Game → Cutscenes");
    }
    if ((what == 4 || what == 5) && p->npfx == 0) {
        mu_layout_row(&a->ui->mu, 1, (int[]){ px(a, 220) }, 0);
        mu_label(&a->ui->mu, "Design them on Art → Particles");
    }
    mu_end_popup(&a->ui->mu);
}

static void action_row(st_app *a, int ei, int k) {
    mu_Context *ctx = &a->ui->mu;
    st_project *p = &a->proj;
    st_event *e = &p->ev[ei];
    st_action *ac = &e->act[k];
    bool obj = e->owner_kind == ST_OWN_OBJECT || e->owner_kind == ST_OWN_THING;
    bool d3 = e->owner_kind == ST_OWN_THING || map_is_3d(p, e->owner_kind, e->owner);   /* places in blocks: x, up, deep */
    bool d3_place = d3 && (ac->kind == ST_ACT_MOVE || ac->kind == ST_ACT_SPEED || ac->kind == ST_ACT_TELEPORT);
    int widths[16], n = 0, bw = px(a, 34), lw = px(a, 22), nw = px(a, 64);
    int fx = ac->kind == ST_ACT_PARTICLES ? st_project_find_pfx(p, ac->ref) : -1;
    bool weather = fx >= 0 && p->pfx[fx].kind == ST_PFX_WEATHER;   /* the whole screen: no place to choose */
    widths[n++] = px(a, 26);   /* number */
    widths[n++] = px(a, 190);  /* the kind */
    switch (ac->kind) {
    case ST_ACT_SCORE: widths[n++] = nw; break;
    case ST_ACT_SET_VAR: case ST_ACT_ADD_VAR: widths[n++] = px(a, 160); widths[n++] = px(a, 30); widths[n++] = nw; break;
    case ST_ACT_MESSAGE: widths[n++] = px(a, 280); widths[n++] = px(a, 28); widths[n++] = px(a, 50); widths[n++] = px(a, 60); break;
    case ST_ACT_SOUND: case ST_ACT_MUSIC: widths[n++] = px(a, 220); break;
    case ST_ACT_GO_MAP: widths[n++] = px(a, 160); break;
    case ST_ACT_SHOOT: widths[n++] = px(a, 150); widths[n++] = px(a, 140); widths[n++] = px(a, 60); widths[n++] = px(a, 40); widths[n++] = px(a, 150); break;
    case ST_ACT_DIALOGUE: widths[n++] = px(a, 200); widths[n++] = px(a, 220); break;
    case ST_ACT_MOVE: case ST_ACT_SPEED: case ST_ACT_TELEPORT: widths[n++] = lw; widths[n++] = nw; widths[n++] = lw; widths[n++] = nw;
        if (d3_place) { widths[2] = px(a, 48); widths[4] = px(a, 40); widths[n++] = px(a, 24); widths[n++] = nw; }
        widths[n++] = px(a, 150);
        break;
    case ST_ACT_SPAWN: widths[n++] = px(a, 150); widths[n++] = lw; widths[n++] = nw; widths[n++] = lw; widths[n++] = nw; break;
    case ST_ACT_SET_TILE: widths[n++] = lw; widths[n++] = nw; widths[n++] = lw; widths[n++] = nw; widths[n++] = px(a, 34); widths[n++] = nw; break;
    case ST_ACT_WAIT: case ST_ACT_SHAKE: widths[n++] = px(a, 50); widths[n++] = px(a, 60); break;
    case ST_ACT_LUA: widths[n++] = px(a, 380); break;
    case ST_ACT_PARTICLES:
        widths[n++] = px(a, 150);
        if (weather) widths[n++] = px(a, 220);
        else {
            if (!obj) widths[n++] = px(a, 120);
            widths[n++] = lw; widths[n++] = nw; widths[n++] = lw; widths[n++] = nw;
        }
        break;
    case ST_ACT_STOP_PARTICLES: widths[n++] = px(a, 200); break;
    case ST_ACT_CUTSCENE: widths[n++] = px(a, 200); widths[n++] = px(a, 260); break;
    case ST_ACT_FLASH:
        widths[n++] = px(a, 30);
        for (int c = 0; c < 5; c++) widths[n++] = px(a, 22);
        widths[n++] = px(a, 26); widths[n++] = px(a, 50); widths[n++] = px(a, 60);
        break;
    case ST_ACT_FADE:
        widths[n++] = px(a, 110);
        if (ac->a != 1) for (int c = 0; c < 5; c++) widths[n++] = px(a, 22);
        widths[n++] = px(a, 26); widths[n++] = px(a, 50); widths[n++] = px(a, 60);
        break;
    case ST_ACT_CYCLE:
        widths[n++] = px(a, 40); widths[n++] = px(a, 44); widths[n++] = px(a, 22); widths[n++] = px(a, 44);
        widths[n++] = px(a, 44); widths[n++] = px(a, 50); widths[n++] = px(a, 120);
        break;
    default: widths[n++] = px(a, 260); break;
    }
    widths[n++] = -(3 * bw + 3 * ctx->style->spacing);   /* the rest of the row */
    widths[n++] = bw;
    widths[n++] = bw;
    widths[n++] = bw;
    mu_layout_row(ctx, n, widths, 0);
    char t[160], key[48], popup[48];
    snprintf(t, sizeof t, "%d.", k + 1);
    mu_label(ctx, t);
    snprintf(t, sizeof t, "%s##act%d_%d", st_action_names[ac->kind], ei, k);
    snprintf(popup, sizeof popup, "kind %d %d", ei, k);
    if (menu(a, t, popup)) {
        int col = 0;
        for (int i = 0; i < ST_ACT_COUNT; i++) {
            if (!st_action_allowed(e->owner_kind, i)) continue;
            char item[80];
            snprintf(item, sizeof item, "%s##kind%d", st_action_names[i], i);
            if (action_item(a, item, ac->kind == i, &col) && ac->kind != i) {
                st_app_change(a);
                st_action fresh;
                st_event tmp;
                memset(&tmp, 0, sizeof tmp);
                st_event_add_action(&tmp, i);
                fresh = tmp.act[0];
                if (d3 && i == ST_ACT_TELEPORT) { fresh.a = fresh.b = 15; fresh.c = 10; }   /* on the floor of the corner's cell */
                p->ev[ei].act[k] = fresh;
            }
        }
        mu_end_popup(ctx);
    }
    ac = &p->ev[ei].act[k];
#define KEY(f) (snprintf(key, sizeof key, "ev%d_a%d_%s", ei, k, f), key)
    switch (ac->kind) {
    case ST_ACT_SCORE: st_number_field(a, KEY("a"), &ac->a, -100000, 100000); break;
    case ST_ACT_SET_VAR: case ST_ACT_ADD_VAR:
        ref_menu(a, ei, k, 0);
        ac = &p->ev[ei].act[k];
        mu_label(ctx, ac->kind == ST_ACT_SET_VAR ? "to" : "add");
        st_number_field(a, KEY("a"), &ac->a, -1000000, 1000000);
        break;
    case ST_ACT_MESSAGE:
        st_inline_text(a, KEY("text"), ac->text, sizeof ac->text);
        mu_label(ctx, "for");
        st_tenths_field(a, KEY("a"), &ac->a, 1, 600);
        mu_label(ctx, "seconds");
        break;
    case ST_ACT_SOUND:   /* the project's sounds (by name), then the built-in ones */
        snprintf(t, sizeof t, "%s##ev%d_a%d_snd", ac->ref[0] ? ac->ref : st_sound_ids[ac->a >= 0 && ac->a < ST_SOUND_COUNT ? ac->a : 0], ei, k);
        snprintf(popup, sizeof popup, "snd %d %d", ei, k);
        if (menu(a, t, popup)) {
            for (int i = 0; i < p->nsfx + p->ntune + p->naudio; i++) {
                const char *nm = i < p->nsfx ? p->sfx[i].name : i < p->nsfx + p->ntune ? p->tune[i - p->nsfx].name : p->audio[i - p->nsfx - p->ntune].name;
                char item[90];
                snprintf(item, sizeof item, "%s##psnd%d", nm, i);
                if (menu_item(a, item, !strcmp(ac->ref, nm), px(a, 220)) && strcmp(ac->ref, nm)) {
                    st_app_change(a);
                    snprintf(p->ev[ei].act[k].ref, ST_NAME_MAX, "%s", nm);
                }
            }
            for (int i = 0; i < ST_SOUND_COUNT; i++) {
                char item[60];
                snprintf(item, sizeof item, "%s (built in)##sndi%d", st_sound_ids[i], i);
                if (menu_item(a, item, !ac->ref[0] && ac->a == i, px(a, 220)) && (ac->ref[0] || ac->a != i)) {
                    st_app_change(a);
                    p->ev[ei].act[k].a = i;
                    p->ev[ei].act[k].ref[0] = 0;
                }
            }
            mu_end_popup(ctx);
        }
        break;
    case ST_ACT_MUSIC: {
        char key2[48], pop2[48];
        snprintf(key2, sizeof key2, "##ev%d_a%d_mus", ei, k);
        snprintf(pop2, sizeof pop2, "mus %d %d", ei, k);
        st_sound_menu(a, p->ev[ei].act[k].ref, key2, pop2, true, px(a, 220));
        break;
    }
    case ST_ACT_MOVE: case ST_ACT_SPEED: case ST_ACT_TELEPORT:
        if (d3_place) {
            mu_label(ctx, "across");
            st_tenths_field(a, KEY("a"), &ac->a, -10000, 10000);
            mu_label(ctx, "deep");
            st_tenths_field(a, KEY("b"), &ac->b, -10000, 10000);
            mu_label(ctx, "up");
            st_tenths_field(a, KEY("c"), &ac->c, -10000, 10000);
            note(a, ac->kind == ST_ACT_SPEED ? (obj ? "blocks a second (it)" : "blocks a second (player)")
                                             : (obj ? "blocks (this thing)" : "blocks (the player)"));
            break;
        }
        mu_label(ctx, "x");
        st_number_field(a, KEY("a"), &ac->a, -100000, 100000);
        mu_label(ctx, "y");
        st_number_field(a, KEY("b"), &ac->b, -100000, 100000);
        note(a, ac->kind == ST_ACT_MOVE ? (obj ? "pixels (this object)" : "pixels (the player)")
                : ac->kind == ST_ACT_SPEED ? (obj ? "pixels a second (it)" : "pixels a second (player)")
                : (obj ? "map pixels (this object)" : "map pixels (the player)"));
        break;
    case ST_ACT_SPAWN:
        ref_menu(a, ei, k, 1);
        ac = &p->ev[ei].act[k];
        mu_label(ctx, obj ? "+x" : "x");
        st_number_field(a, KEY("a"), &ac->a, -100000, 100000);
        mu_label(ctx, obj ? "+y" : "y");
        st_number_field(a, KEY("b"), &ac->b, -100000, 100000);
        break;
    case ST_ACT_SHOOT:
        ref_menu(a, ei, k, 1);
        ac = &p->ev[ei].act[k];
        snprintf(t, sizeof t, "%s##ev%d_a%d_aim", st_aim_names[ac->a >= 0 && ac->a < ST_AIM_COUNT ? ac->a : 0], ei, k);
        snprintf(popup, sizeof popup, "aim %d %d", ei, k);
        if (menu(a, t, popup)) {
            for (int i = 0; i < ST_AIM_COUNT; i++) {
                char item[60];
                snprintf(item, sizeof item, "%s##aimi%d", st_aim_names[i], i);
                if (menu_item(a, item, ac->a == i, px(a, 160)) && ac->a != i) { st_app_change(a); p->ev[ei].act[k].a = i; }
            }
            mu_end_popup(ctx);
        }
        ac = &p->ev[ei].act[k];
        mu_label(ctx, "at most");
        st_number_field(a, KEY("b"), &ac->b, 0, 100);
        note(a, ac->b ? "at once from it" : "0: any number");
        break;
    case ST_ACT_ELSE: note(a, e->cond_var[0] && e->trigger != ST_TRIG_BECOMES ? "what follows, when that is not so" : "choose an Only if above for this"); break;
    case ST_ACT_CHECKPOINT: note(a, "after being hurt"); break;
    case ST_ACT_GO_MAP: ref_menu(a, ei, k, 2); break;
    case ST_ACT_DIALOGUE: ref_menu(a, ei, k, 3); note(a, "the game waits until it is over"); break;
    case ST_ACT_SET_TILE:
        mu_label(ctx, "x");
        st_number_field(a, KEY("a"), &ac->a, 0, ST_MAP_MAX - 1);
        mu_label(ctx, "y");
        st_number_field(a, KEY("b"), &ac->b, 0, ST_MAP_MAX - 1);
        mu_label(ctx, "tile");
        st_number_field(a, KEY("c"), &ac->c, -1, ST_MAX_TILES - 1);
        break;
    case ST_ACT_WAIT: case ST_ACT_SHAKE:
        st_tenths_field(a, KEY("a"), &ac->a, 1, 6000);
        mu_label(ctx, "seconds");
        break;
    case ST_ACT_LUA: st_inline_text(a, KEY("text"), ac->text, sizeof ac->text); break;
    case ST_ACT_PARTICLES:
        ref_menu(a, ei, k, 4);
        ac = &p->ev[ei].act[k];
        if (weather) { note(a, "weather: the whole screen"); break; }
        if (!obj) {
            snprintf(t, sizeof t, "%s##ev%d_a%d_where", ac->c == 1 ? "at a place" : "at the player", ei, k);
            if (st_button(a->ui, t)) { st_app_change(a); p->ev[ei].act[k].c = ac->c == 1 ? 0 : 1; }
            ac = &p->ev[ei].act[k];
        }
        bool place = !obj && ac->c == 1;
        mu_label(ctx, place ? "x" : "+x");
        st_number_field(a, KEY("a"), &ac->a, -100000, 100000);
        mu_label(ctx, place ? "y" : "+y");
        st_number_field(a, KEY("b"), &ac->b, -100000, 100000);
        break;
    case ST_ACT_STOP_PARTICLES: ref_menu(a, ei, k, 5); break;
    case ST_ACT_CUTSCENE: ref_menu(a, ei, k, 6); note(a, "the event waits until it is over"); break;
    case ST_ACT_FLASH: case ST_ACT_FADE: {
        bool fade = ac->kind == ST_ACT_FADE;
        if (fade) {
            snprintf(t, sizeof t, "%s##ev%d_a%d_fade", ac->a == 1 ? "back in" : "out to", ei, k);
            if (st_button(a->ui, t)) { st_app_change(a); p->ev[ei].act[k].a = ac->a == 1 ? 0 : 1; }
            ac = &p->ev[ei].act[k];
        } else {
            mu_label(ctx, "in");
        }
        if (!fade || ac->a != 1) {   /* the colour: five swatches of the first palette */
            int *slot = fade ? &ac->b : &ac->a;
            const uint32_t *pal = st_pal_colours(a, 0);
            for (int c = 0; c < 5; c++) {
                mu_Rect r = mu_layout_next(ctx);
                snprintf(t, sizeof t, "ev%d_a%d colour %d", ei, k, c);
                mu_Id id = mu_get_id(ctx, t, (int)strlen(t));
                mu_update_control(ctx, id, r, 0);
                if (ctx->mouse_pressed == MU_MOUSE_LEFT && ctx->focus == id && *slot != c) {
                    st_app_change(a);
                    ac = &p->ev[ei].act[k];
                    slot = fade ? &ac->b : &ac->a;
                    *slot = c;
                }
                st_swatch(a->ui, r, pal[c], *slot == c);
                st_ui_register(a->ui, t, r);
            }
        }
        mu_label(ctx, "for");
        st_tenths_field(a, KEY(fade ? "c" : "b"), fade ? &ac->c : &ac->b, 1, 600);
        mu_label(ctx, "seconds");
        break;
    }
    case ST_ACT_CYCLE:
        mu_label(ctx, "slots");
        st_number_field(a, KEY("a"), &ac->a, 0, 4);
        mu_label(ctx, "to");
        st_number_field(a, KEY("b"), &ac->b, 0, 4);
        mu_label(ctx, "every");
        st_number_field(a, KEY("c"), &ac->c, 0, 600);
        note(a, ac->c ? "frames a step" : "0: stops cycling");
        break;
    case ST_ACT_REMOVE: note(a, "it disappears from the map"); break;
    case ST_ACT_HURT: note(a, "back to where it started"); break;
    case ST_ACT_NEXT_MAP: note(a, "or the end screen after the last"); break;
    case ST_ACT_WIN: note(a, "the end screen"); break;
    default: mu_label(ctx, ""); break;
    }
#undef KEY
    mu_layout_next(ctx);
    snprintf(t, sizeof t, "^##actup%d_%d", ei, k);
    if (st_button(a->ui, t) && k > 0) { st_app_change(a); st_event_move_action(&p->ev[ei], k, -1); }
    snprintf(t, sizeof t, "v##actdn%d_%d", ei, k);
    if (st_button(a->ui, t) && k + 1 < p->ev[ei].nact) { st_app_change(a); st_event_move_action(&p->ev[ei], k, 1); }
    snprintf(t, sizeof t, "×##actdel%d_%d", ei, k);
    if (st_button(a->ui, t)) { st_app_change(a); st_event_delete_action(&p->ev[ei], k); }
}

/* ------------------------------------------------------------------ one event */
/* returns false if the event list changed (stop drawing this frame) */
/* 3D maps' "reach" events: their triggers */
static int first_trigger(const st_project *p, int map) {
    const st_world *w = map >= 0 && map < p->nmap ? p->map[map].w3 : NULL;
    for (int i = 0; w && i < w->nthing; i++)
        if (w->thing[i].role == ST_ROLE_TRIGGER) return i;
    return map >= 0 && map < p->nmap && !w && p->map[map].narea ? 0 : -1;   /* (a 2D map: its first area) */
}
static void trigger_name(const st_world *w, int i, char *out, size_t cap) {
    if (!w || i < 0 || i >= w->nthing) snprintf(out, cap, "(choose)");
    else if (w->thing[i].name[0]) snprintf(out, cap, "%s", w->thing[i].name);
    else snprintf(out, cap, "Trigger (thing %d)", i + 1);
}

static bool event_card(st_app *a, int ei, int number) {
    mu_Context *ctx = &a->ui->mu;
    st_project *p = &a->proj;
    st_event *e = &p->ev[ei];
    char t[160], popup[48], key[48];
    int bw = px(a, 34), sp = ctx->style->spacing;
    /* a line above each event */
    mu_layout_row(ctx, 1, (int[]){ -1 }, px(a, 8));
    mu_Rect line = mu_layout_next(ctx);
    mu_draw_rect(ctx, mu_rect(line.x, line.y + line.h / 2, line.w, 1), mu_color(80, 74, 110, 255));
    /* When ... */
    int widths[] = { px(a, 70), px(a, 260), px(a, 70), px(a, 90), -(2 * bw + px(a, 80) + 3 * sp), bw, bw, px(a, 80) };
    mu_layout_row(ctx, 8, widths, 0);
    snprintf(t, sizeof t, "Event %d", number);
    mu_label(ctx, t);
    snprintf(t, sizeof t, "%s##evtrig%d", st_trigger_label(e->owner_kind, e->trigger), ei);
    snprintf(popup, sizeof popup, "trig %d", ei);
    if (menu(a, t, popup)) {
        for (int i = 0; i < ST_TRIG_COUNT; i++) {
            if (!st_trigger_allowed(e->owner_kind, i)) continue;
            char item[80];
            snprintf(item, sizeof item, "%s##trigi%d", st_trigger_label(e->owner_kind, i), i);
            if (menu_item(a, item, e->trigger == i, px(a, 260)) && e->trigger != i) {
                st_app_change(a);
                p->ev[ei].trigger = i;
                p->ev[ei].param = i == ST_TRIG_TIMER ? 20 : i == ST_TRIG_REACH ? first_trigger(p, e->owner) : i == ST_TRIG_NONE_LEFT ? -1 : 0;
            }
        }
        mu_end_popup(ctx);
    }
    e = &p->ev[ei];
    if (e->trigger == ST_TRIG_TIMER) {
        mu_label(ctx, "every");
        snprintf(key, sizeof key, "ev%d_every", ei);
        st_tenths_field(a, key, &e->param, 1, 36000);
    } else if (e->trigger == ST_TRIG_BUTTON) {
        mu_label(ctx, "button");
        snprintf(t, sizeof t, "%s##evbtn%d", BUTTON_NAMES[e->param >= 0 && e->param < ST_BUTTON_COUNT ? e->param : 0], ei);
        snprintf(popup, sizeof popup, "btn %d", ei);
        if (menu(a, t, popup)) {
            for (int i = 0; i < ST_BUTTON_COUNT; i++) {
                char item[40];
                snprintf(item, sizeof item, "%s##btni%d", BUTTON_NAMES[i], i);
                if (menu_item(a, item, e->param == i, px(a, 120)) && e->param != i) { st_app_change(a); p->ev[ei].param = i; }
            }
            mu_end_popup(ctx);
        }
    } else if (e->trigger == ST_TRIG_REACH) {
        const st_world *w = e->owner >= 0 && e->owner < p->nmap ? p->map[e->owner].w3 : NULL;
        const st_map *flat = !w && e->owner >= 0 && e->owner < p->nmap ? &p->map[e->owner] : NULL;
        mu_label(ctx, flat ? "area" : "trigger");
        char nm[80];
        trigger_name(w, e->param, nm, sizeof nm);
        if (flat && e->param >= 0 && e->param < flat->narea) snprintf(nm, sizeof nm, "%s", flat->area[e->param].name);
        snprintf(t, sizeof t, "%s##evreach%d", nm, ei);
        snprintf(popup, sizeof popup, "reach %d", ei);
        if (menu(a, t, popup)) {
            int n = 0;
            for (int i = 0; w && i < w->nthing; i++) {
                if (w->thing[i].role != ST_ROLE_TRIGGER) continue;
                char item[100];
                trigger_name(w, i, nm, sizeof nm);
                snprintf(item, sizeof item, "%s##reachi%d", nm, i);
                n++;
                if (menu_item(a, item, e->param == i, px(a, 200)) && e->param != i) { st_app_change(a); p->ev[ei].param = i; }
            }
            for (int i = 0; flat && i < flat->narea; i++, n++) {
                char item[100];
                snprintf(item, sizeof item, "%s##reachi%d", flat->area[i].name, i);
                if (menu_item(a, item, e->param == i, px(a, 200)) && e->param != i) { st_app_change(a); p->ev[ei].param = i; }
            }
            if (!n) { mu_layout_row(ctx, 1, (int[]){ px(a, 260) }, 0); mu_label(ctx, flat ? "No areas yet: the map's Areas layer" : "No triggers yet: Put things as Trigger"); }
            mu_end_popup(ctx);
        }
    } else if (e->trigger == ST_TRIG_NONE_LEFT) {
        mu_label(ctx, "of");
        snprintf(t, sizeof t, "%s##evnone%d", e->param >= 0 && e->param < p->nobj ? p->obj[e->param].name : "(choose)", ei);
        snprintf(popup, sizeof popup, "none %d", ei);
        if (menu(a, t, popup)) {
            for (int i = 0; i < p->nobj; i++) {
                char item[100];
                snprintf(item, sizeof item, "%s##nonei%d", p->obj[i].name, i);
                if (menu_item(a, item, e->param == i, px(a, 200)) && e->param != i) { st_app_change(a); p->ev[ei].param = i; }
            }
            mu_end_popup(ctx);
        }
    } else {
        mu_label(ctx, "");
        mu_label(ctx, "");
    }
    mu_label(ctx, e->trigger == ST_TRIG_TIMER ? "seconds" : "");
    snprintf(t, sizeof t, "^##evup%d", ei);
    if (st_button(a->ui, t)) { st_app_change(a); st_project_move_event(p, ei, -1); return false; }
    snprintf(t, sizeof t, "v##evdn%d", ei);
    if (st_button(a->ui, t)) { st_app_change(a); st_project_move_event(p, ei, 1); return false; }
    snprintf(t, sizeof t, "Delete##evdel%d", ei);
    if (st_button(a->ui, t)) { st_app_change(a); st_project_delete_event(p, ei); return false; }
    /* only if ... */
    e = &p->ev[ei];
    mu_layout_row(ctx, 4, (int[]){ px(a, 70), px(a, 170), px(a, 140), px(a, 90) }, 0);
    mu_label(ctx, e->trigger == ST_TRIG_BECOMES ? "What" : "Only if");
    snprintf(t, sizeof t, "%s##evcond%d", e->cond_var[0] ? e->cond_var : e->trigger == ST_TRIG_BECOMES ? "(choose)" : "(always)", ei);
    snprintf(popup, sizeof popup, "cond %d", ei);
    if (menu(a, t, popup)) {
        for (int i = -1; i <= p->nvar; i++) {
            const char *nm = i < 0 ? "" : i == 0 ? "score" : p->var[i - 1].name;
            char item[100];
            snprintf(item, sizeof item, "%s##condi%d", i < 0 ? "(always)" : nm, i);
            if (menu_item(a, item, !strcmp(e->cond_var, nm), px(a, 200)) && strcmp(e->cond_var, nm)) {
                st_app_change(a);
                snprintf(p->ev[ei].cond_var, ST_NAME_MAX, "%s", nm);
            }
        }
        mu_end_popup(ctx);
    }
    e = &p->ev[ei];
    if (e->cond_var[0]) {
        snprintf(t, sizeof t, "%s##evop%d", OP_NAMES[e->cond_op], ei);
        snprintf(popup, sizeof popup, "op %d", ei);
        if (menu(a, t, popup)) {
            for (int i = 0; i < ST_OP_COUNT; i++) {
                char item[60];
                snprintf(item, sizeof item, "%s##opi%d", OP_NAMES[i], i);
                if (menu_item(a, item, e->cond_op == i, px(a, 140)) && e->cond_op != i) { st_app_change(a); p->ev[ei].cond_op = i; }
            }
            mu_end_popup(ctx);
        }
        snprintf(key, sizeof key, "ev%d_condval", ei);
        st_number_field(a, key, &p->ev[ei].cond_val, -1000000000, 1000000000);
    }
    /* the actions */
    e = &p->ev[ei];
    if (e->nact == 0) {
        mu_layout_row(ctx, 2, (int[]){ px(a, 26), -1 }, 0);
        mu_label(ctx, "");
        note(a, "Nothing to do yet: + Action adds what happens.");
    }
    for (int k = 0; k < p->ev[ei].nact; k++) action_row(a, ei, k);
    mu_layout_row(ctx, 2, (int[]){ px(a, 26), px(a, 140) }, 0);
    mu_label(ctx, "");
    snprintf(t, sizeof t, "+ Action##evadd%d", ei);
    snprintf(popup, sizeof popup, "addact %d", ei);
    if (menu(a, t, popup)) {
        int col = 0;
        for (int i = 0; i < ST_ACT_COUNT; i++) {
            if (!st_action_allowed(p->ev[ei].owner_kind, i)) continue;
            char item[80];
            snprintf(item, sizeof item, "%s##addk%d", st_action_names[i], i);
            if (action_item(a, item, false, &col)) {
                st_app_change(a);
                if (st_event_add_action(&p->ev[ei], i) < 0) st_app_message(a, true, "An event can have up to %d actions", ST_MAX_ACTIONS);
            }
        }
        mu_end_popup(ctx);
    }
    return true;
}

/* the Lua of these events, in the code font */
static void lua_panel(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    char *lua = st_events_lua(&a->proj, a->ev_kind, a->ev_owner);
    if (!lua) return;
    int lines = 1;
    for (const char *c = lua; *c; c++) lines += *c == '\n';
    int lh = st_font_height(a->ui->font_mono) + px(a, 2), pad = px(a, 8);
    mu_layout_row(ctx, 1, (int[]){ -1 }, lines * lh + 2 * pad);
    mu_Rect r = mu_layout_next(ctx);
    mu_draw_rect(ctx, r, mu_color(22, 20, 32, 255));
    st_ui_register(a->ui, "Events Lua", r);
    int y = r.y + pad;
    for (const char *l = lua; *l; y += lh) {
        const char *e = strchr(l, '\n');
        int n = e ? (int)(e - l) : (int)strlen(l);
        bool comment = n >= 2 && l[0] == '-' && l[1] == '-';
        mu_draw_text(ctx, a->ui->font_mono, l, n, mu_vec2(r.x + pad, y), comment ? mu_color(130, 170, 130, 255) : mu_color(220, 216, 235, 255));
        if (!e) break;
        l = e + 1;
    }
    free(lua);
}

void st_events_editor(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_project *p = &a->proj;
    char t[160];
    snprintf(t, sizeof t, a->ev_kind == ST_OWN_GAME ? "Events: the whole game" : a->ev_kind == ST_OWN_MAP ? "Events: map \"%s\"" :
             a->ev_kind == ST_OWN_THING ? "Events: 3D thing \"%s\"" : "Events: object \"%s\"",
             owner_name(p, a->ev_kind, a->ev_owner));
    st_heading(a->ui, t);
    mu_layout_row(ctx, 4, (int[]){ px(a, 200), px(a, 150), px(a, 130), -1 }, 0);
    if (a->ev_kind == ST_OWN_GAME) {
        if (st_button(a->ui, "Variables##fromev")) st_app_show(a, ST_VIEW_VARS);
    } else {
        snprintf(t, sizeof t, "Back to the %s", a->ev_kind == ST_OWN_OBJECT ? "object" : "map");
        if (st_button(a->ui, t)) {
            if (a->ev_kind == ST_OWN_THING) st_app_show(a, ST_VIEW_MAP);
            else if (a->ev_kind == ST_OWN_MAP) { a->sel_map = a->ev_owner; st_app_show(a, ST_VIEW_MAP); }
            else { a->sel_obj = a->ev_owner; st_app_show(a, ST_VIEW_OBJECT); }
            return;
        }
    }
    if (st_button_on(a->ui, a->show_lua ? "Show events" : "Show as Lua", a->show_lua)) a->show_lua = !a->show_lua;
    if (st_button_on(a->ui, "Reference##events", a->evref_open)) a->evref_open = !a->evref_open;
    note(a, a->ev_kind == ST_OWN_GAME ? "These run on every map." : a->ev_kind == ST_OWN_MAP ? "These run while this map is played." :
             a->ev_kind == ST_OWN_THING ? "These run for this one thing."
                                                                  : "These run for every copy of this object.");
    if (a->show_lua) {
        st_paragraph(a, "The same events, as the Lua the game runs (events.lua in the exported game). -- starts a comment.");
        lua_panel(a);
        return;
    }
    int number = 0;
    for (int i = 0; i < p->nev; i++) {
        if (p->ev[i].owner_kind != a->ev_kind || (a->ev_kind != ST_OWN_GAME && p->ev[i].owner != a->ev_owner)) continue;
        if (!event_card(a, i, ++number)) return;
    }
    if (number == 0) st_paragraph(a, "No events yet. + Event starts one: first choose when it happens.");
    mu_layout_row(ctx, 1, (int[]){ -1 }, px(a, 8));
    mu_layout_next(ctx);
    mu_layout_row(ctx, 1, (int[]){ px(a, 200) }, 0);
    if (menu(a, "+ Event", "new event")) {
        for (int i = 0; i < ST_TRIG_COUNT; i++) {
            if (!st_trigger_allowed(a->ev_kind, i)) continue;
            char item[80];
            snprintf(item, sizeof item, "%s##newtrig%d", st_trigger_label(a->ev_kind, i), i);
            if (menu_item(a, item, false, px(a, 260))) {
                st_app_change(a);
                int ne = st_project_add_event(p, a->ev_kind, a->ev_owner, i);
                if (ne < 0) st_app_message(a, true, "A project can have up to %d events", ST_MAX_EVENTS);
                else if (i == ST_TRIG_REACH) p->ev[ne].param = first_trigger(p, a->ev_owner);
            }
        }
        mu_end_popup(ctx);
    }
}

/* ------------------------------------------------------------------ variables */
/* a variable's new name must be new and not "score"; the events that use it follow the rename */
static void rename_var(st_project *p, int i, const char *name) {
    char old[ST_NAME_MAX];
    snprintf(old, sizeof old, "%s", p->var[i].name);
    snprintf(p->var[i].name, sizeof p->var[i].name, "%s", name);
    st_project_rename_var_refs(p, old, p->var[i].name);
}

void st_variables_page(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_project *p = &a->proj;
    st_heading(a->ui, "Variables");
    if (p->nvar) {
        mu_layout_row(ctx, 4, (int[]){ px(a, 240), px(a, 100), px(a, 160), px(a, 90) }, 0);
        note(a, "Name");
        note(a, "Starts at");
        note(a, "");
        note(a, "");
    }
    for (int i = 0; i < p->nvar; i++) {
        mu_layout_row(ctx, 4, (int[]){ px(a, 240), px(a, 100), px(a, 160), px(a, 90) }, 0);
        char key[48], name[ST_NAME_MAX];
        snprintf(name, sizeof name, "%s", p->var[i].name);
        snprintf(key, sizeof key, "var%d_name", i);
        /* what is typed is kept while typing; it renames the variable whenever it is a good name */
        if (st_edit_text(a, key, p->var[i].name, name, sizeof name) && name[0] && strcmp(name, p->var[i].name)) {
            if (!strcmp(name, "score") || st_project_find_var(p, name) >= 0)
                st_app_message(a, true, "A variable needs a name of its own (not \"score\")");
            else {
                st_app_change_grouped(a);
                rename_var(p, i, name);
            }
        }
        snprintf(key, sizeof key, "var%d_value", i);
        st_number_field(a, key, &p->var[i].value, -1000000000, 1000000000);
        char t[60];
        if (p->hud.custom) {   /* the project's own HUD: on screen means an item showing it there */
            bool on = false;
            for (int h = 0; h < p->hud.n; h++) on |= p->hud.item[h].value == ST_HV_VAR && !strcmp(p->hud.item[h].var, p->var[i].name);
            snprintf(t, sizeof t, "%s##varshow%d", on ? "On the HUD: yes" : "On the HUD: no", i);
            if (st_button_on(a->ui, t, on)) {
                st_app_change(a);
                if (on) {
                    for (int h = p->hud.n - 1; h >= 0; h--)
                        if (p->hud.item[h].value == ST_HV_VAR && !strcmp(p->hud.item[h].var, p->var[i].name)) st_hud_delete(p, h);
                } else {
                    int h = st_hud_add(p, ST_HUD_NUMBER);
                    if (h < 0) st_app_message(a, true, "The HUD has %d items already", ST_MAX_HUD);
                    else {
                        st_hud *it = &p->hud.item[h];
                        snprintf(it->name, sizeof it->name, "%s", p->var[i].name);
                        snprintf(it->text, sizeof it->text, "%s ", p->var[i].name);
                        for (char *c = it->text; *c; c++) if (*c >= 'a' && *c <= 'z') *c = (char)(*c - 'a' + 'A');
                        it->value = ST_HV_VAR;
                        snprintf(it->var, sizeof it->var, "%s", p->var[i].name);
                    }
                }
            }
        } else {
            snprintf(t, sizeof t, "%s##varshow%d", p->var[i].show ? "On screen: yes" : "On screen: no", i);
            if (st_button_on(a->ui, t, p->var[i].show)) { st_app_change(a); p->var[i].show = !p->var[i].show; }
        }
        snprintf(t, sizeof t, "Delete##vardel%d", i);
        if (st_button(a->ui, t)) { st_app_change(a); st_project_delete_var(p, i); return; }
    }
    if (!p->nvar) st_paragraph(a, "No variables yet.");
    int lives = st_project_find_var(p, "lives");
    if (lives < 0) lives = st_project_find_var(p, "Lives");
    if (lives >= 0 && p->menus.lives == 0) {   /* the first thing people try: a variable alone ends no game */
        st_paragraph(a, "To lose a life each time the player is hurt, with a Game over at the end, you need no variable: the game counts "
                        "them itself when Menus & text says how many there are.");
        mu_layout_row(ctx, 1, (int[]){ px(a, 200) }, 0);
        if (st_button(a->ui, "Lives in Menus & text")) st_app_show(a, ST_VIEW_MENUS);
    }
    mu_layout_row(ctx, 1, (int[]){ px(a, 200) }, 0);
    if (st_button(a->ui, "+ Variable")) {
        char nm[ST_NAME_MAX];
        int n = p->nvar + 1;
        do snprintf(nm, sizeof nm, "variable %d", n++); while (st_project_find_var(p, nm) >= 0);
        st_app_change(a);
        if (st_project_add_var(p, nm, 0) < 0) st_app_message(a, true, "A project can have up to %d variables", ST_MAX_VARS);
    }
    st_paragraph(a, "Use them in events (Set a variable, Add to a variable, Only if ...), in texts as {name}, and in scripts with "
                    "game.var(\"name\"), game.set_var(\"name\", n) and game.add_var(\"name\", n).");
    st_paragraph(a, p->hud.custom ? "On the HUD: an item showing it is added to the game's own HUD (or taken away); move and "
                                    "change it on Game → HUD."
                                  : "On screen: shown under the score as NAME value. For bars, hearts and more, make the game's "
                                    "own HUD on Game → HUD.");
}

/* ------------------------------------------------------------------ title and end screens */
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

/* the screen as the game draws it (same layout as draw_card in studio/runtime/main.lua) into a 240×240 picture */
void st_card_picture(st_app *a, const st_card *c, bool ending, uint8_t *pix) {
    const st_project *p = &a->proj;
    kb_surface s;
    kb_surface_wrap(&s, pix, 240, 240, 240);
    kb_draw_state_push();
    kb_draw_state_reset();
    kb_target(&s);
    kb_cls((kb_color)c->bg);
    const st_sprite *spr = c->sprite >= 0 && c->sprite < p->nspr ? &p->spr[c->sprite] : NULL;
    int pic_w = 0, pic_h = 0;
    if (spr) {
        int sc = c->scale;
        while (sc > 1 && (spr->w * sc > 224 || spr->h * sc > 120)) sc--;
        pic_w = spr->w * sc;
        pic_h = spr->h * sc;
    }
    char title[160], line[160];
    fill(p, c->title, title, sizeof title);
    fill(p, c->line, line, sizeof line);
    int size = c->size;
    while (size > 1 && kb_text_width_scaled(title, size) > 232) size--;
    bool score = ending && c->score;
    int h = (spr ? pic_h + 10 : 0) + (title[0] ? 8 * size : 0) + (line[0] ? 14 : 0) + (score ? 14 : 0);
    int y = (204 - h) / 2;
    if (y < 6) y = 6;
    if (spr) {
        int frame = 0;
        for (int i = 0; i < spr->nanims; i++)
            if (!strcmp(spr->anims[i].name, c->anim)) {
                const st_anim *an = &spr->anims[i];
                int step = an->fps > 0 ? (int)(a->now * an->fps) : 0;
                frame = an->first + (an->count > 0 ? (an->loop ? step % an->count : (step < an->count ? step : an->count - 1)) : 0);
            }
        if (frame >= spr->nframes) frame = 0;
        kb_surface src;
        kb_surface_wrap(&src, (uint8_t *)spr->px + (size_t)frame * (size_t)spr->w * (size_t)spr->h, spr->w, spr->h, spr->w);
        kb_blit_scaled(&src, 0, 0, spr->w, spr->h, (240 - pic_w) / 2, y, pic_w, pic_h, 0);
        y += pic_h + 10;
    }
    if (title[0]) {
        kb_text_scaled(title, 120 - kb_text_width_scaled(title, size) / 2, y, (kb_color)c->ink, size);
        y += 8 * size + 6;
    }
    if (line[0]) {
        kb_text_centered(line, 120, y, (kb_color)c->ink);
        y += 14;
    }
    if (score) kb_text_centered("SCORE 0", 120, y, (kb_color)c->ink);
    if (c->prompt[0] && (int)(a->now * 2) % 2 == 0) {
        char pr[160];
        fill(p, c->prompt, pr, sizeof pr);
        kb_text_centered(pr, 120, 216, (kb_color)c->ink);
    }
    kb_draw_state_pop();
}

static void slot_row(st_app *a, const char *label, int *slot, const uint32_t *pal, const char *keyfmt);
void st_slot_row(st_app *a, const char *label, int *slot, const uint32_t *pal, const char *keyfmt) { slot_row(a, label, slot, pal, keyfmt); }
static void slot_row(st_app *a, const char *label, int *slot, const uint32_t *pal, const char *keyfmt) {
    mu_Context *ctx = &a->ui->mu;
    int sw = px(a, 30);
    mu_layout_row(ctx, 6, (int[]){ st_label_w(a), sw, sw, sw, sw, sw }, sw);
    mu_label(ctx, label);
    for (int k = 0; k < 5; k++) {
        mu_Rect r = mu_layout_next(ctx);
        char key[40];
        snprintf(key, sizeof key, keyfmt, k);
        mu_Id id = mu_get_id(ctx, key, (int)strlen(key));
        mu_update_control(ctx, id, r, 0);
        if (ctx->mouse_pressed == MU_MOUSE_LEFT && ctx->focus == id && *slot != k) { st_app_change(a); *slot = k; }
        st_swatch(a->ui, r, pal[k], *slot == k);
        st_ui_register(a->ui, key, r);
    }
}

void st_screens_page(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_project *p = &a->proj;
    st_heading(a->ui, "Title and end screens");
    mu_layout_row(ctx, 2, (int[]){ px(a, 180), px(a, 180) }, 0);
    if (st_button_on(a->ui, "Title screen##card", a->card_edit == 0)) a->card_edit = 0;
    if (st_button_on(a->ui, "End screen##card", a->card_edit == 1)) a->card_edit = 1;
    bool ending = a->card_edit == 1;
    st_card *c = ending ? &p->ending : &p->title;
    int side = px(a, 240 * 2 + 16);
    mu_Container *cnt = mu_get_current_container(ctx);
    int form = cnt->body.w - side - 3 * ctx->style->padding;
    if (form < px(a, 320)) form = px(a, 320);
    mu_layout_row(ctx, 2, (int[]){ form, -1 }, 0);
    mu_layout_begin_column(ctx);
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    if (st_button_on(a->ui, c->on ? (ending ? "End screen: on" : "Title screen: on") : (ending ? "End screen: off" : "Title screen: off"), c->on)) {
        st_app_change(a);
        c = ending ? &p->ending : &p->title;
        c->on = !c->on;
    }
    c = ending ? &p->ending : &p->title;
    st_paragraph(a, ending ? (c->on ? "Shown when the last map's goal is reached, or by a Win the game action. A goes back to the title."
                                    : "Off: the game shows a small YOU WIN! box over the last map instead.")
                           : (c->on ? "Shown before the first map; A starts the game." : "Off: the game starts on the first map at once."));
    st_text_field(a, ending ? "End title" : "Title", c->title, sizeof c->title);
    st_text_field(a, ending ? "End line" : "Line", c->line, sizeof c->line);
    st_text_field(a, ending ? "End prompt" : "Prompt", c->prompt, sizeof c->prompt);
    /* the picture */
    char t[120];
    int lw = st_label_w(a);
    mu_layout_row(ctx, 2, (int[]){ lw, -1 }, 0);
    mu_label(ctx, "Picture");
    snprintf(t, sizeof t, "%s##cardspr", c->sprite >= 0 && c->sprite < p->nspr ? p->spr[c->sprite].name : "(none)");
    if (menu(a, t, "card sprite")) {
        for (int i = -1; i < p->nspr; i++) {
            char item[90];
            snprintf(item, sizeof item, "%s##cspr%d", i < 0 ? "(none)" : p->spr[i].name, i);
            if (menu_item(a, item, c->sprite == i, px(a, 220)) && c->sprite != i) {
                st_app_change(a);
                c = ending ? &p->ending : &p->title;
                c->sprite = i;
                c->anim[0] = 0;
            }
        }
        mu_end_popup(ctx);
    }
    c = ending ? &p->ending : &p->title;
    if (c->sprite >= 0 && c->sprite < p->nspr) {
        const st_sprite *s = &p->spr[c->sprite];
        mu_layout_row(ctx, 2, (int[]){ lw, -1 }, 0);
        mu_label(ctx, "Animation");
        snprintf(t, sizeof t, "%s##cardanim", c->anim[0] ? c->anim : "(first frame)");
        if (menu(a, t, "card anim")) {
            for (int i = -1; i < s->nanims; i++) {
                char item[90];
                const char *nm = i < 0 ? "" : s->anims[i].name;
                snprintf(item, sizeof item, "%s##canim%d", i < 0 ? "(first frame)" : nm, i);
                if (menu_item(a, item, !strcmp(c->anim, nm), px(a, 220)) && strcmp(c->anim, nm)) {
                    st_app_change(a);
                    c = ending ? &p->ending : &p->title;
                    snprintf(c->anim, sizeof c->anim, "%s", nm);
                }
            }
            mu_end_popup(ctx);
        }
        c = ending ? &p->ending : &p->title;
        mu_layout_row(ctx, 3, (int[]){ lw, px(a, 64), -1 }, 0);
        mu_label(ctx, "Picture size");
        st_number_field(a, ending ? "End picture size" : "Picture size", &c->scale, 1, 8);
        note(a, "times bigger");
    }
    c = ending ? &p->ending : &p->title;
    mu_layout_row(ctx, 3, (int[]){ lw, px(a, 64), -1 }, 0);
    mu_label(ctx, "Title size");
    st_number_field(a, ending ? "End title size" : "Title size", &c->size, 1, 4);
    note(a, "1 to 4");
    c = ending ? &p->ending : &p->title;
    st_palette_menu(a, &c->pal, ending ? "endpal" : "titlepal", form - 2 * ctx->style->padding);
    c = ending ? &p->ending : &p->title;
    const uint32_t *pal = st_pal_colours(a, c->pal);
    slot_row(a, "Background", &c->bg, pal, ending ? "End background %d" : "Title background %d");
    c = ending ? &p->ending : &p->title;
    slot_row(a, "Text", &c->ink, pal, ending ? "End text %d" : "Text colour %d");
    c = ending ? &p->ending : &p->title;
    if (ending) {
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        if (st_button_on(a->ui, c->score ? "Show the score: yes" : "Show the score: no", c->score)) {
            st_app_change(a);
            p->ending.score = !p->ending.score;
        }
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        if (st_button_on(a->ui, c->scores ? "Best scores: yes" : "Best scores: no", c->scores)) {
            st_app_change(a);
            p->ending.scores = !p->ending.scores;
        }
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        note(a, c->scores ? "After this screen: the five best, with three letters each. They are kept." : "Yes: the five best scores are shown after this screen.");
    }
    mu_layout_row(ctx, 2, (int[]){ lw, -1 }, 0);
    mu_label(ctx, "Music");
    st_sound_menu(a, c->music, ending ? "##endmusic" : "##titlemusic", ending ? "end music" : "title music", true, px(a, 240));
    c = ending ? &p->ending : &p->title;
    st_transition_fields(a, "Arriving", ending ? "endtrans" : "titletrans", &c->trans, &c->trans_colour, &c->trans_time, c->pal,
                         ending ? "The end screen appears at once." : "The title screen appears at once.");
    st_paragraph(a, "Write {score} or {name} (a variable) in a text to show its value: \"You found {coins} coins\".");
    mu_layout_end_column(ctx);
    /* the preview: what the console shows */
    mu_layout_begin_column(ctx);
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    note(a, "On the console (the score and variables as they start):");
    int pw = px(a, 480);
    mu_layout_row(ctx, 1, (int[]){ pw }, pw);
    mu_Rect r = mu_layout_next(ctx);
    static uint8_t pix[240 * 240];
    c = ending ? &p->ending : &p->title;
    st_card_picture(a, c, ending, pix);
    st_image(a->ui, r, pix, 240, 240, st_pal_colours(a, c->pal), false);
    st_ui_register(a->ui, "Screen preview", r);
    mu_layout_end_column(ctx);
}

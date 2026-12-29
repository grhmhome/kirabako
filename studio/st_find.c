/* Kirabako Studio: Find (Cmd+K, or Ctrl+K) — opens anything in the project by typing a part of its name: pages,
 * sprites, tile sets, maps, objects, sounds, dialogue, scripts and the rest; and finds words inside scripts, dialogue
 * and events (which event uses this variable?). */
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include "st_app_int.h"

#define SHOW 16
typedef struct { char label[120], kind[40]; int view, index, line, rank; } hit;
typedef struct { hit h[SHOW]; int n, total; const char *q; } hits;

/* where q is in s, small and capital letters alike; -1 */
static int where(const char *s, const char *q) {
    size_t n = strlen(q);
    for (int i = 0; s[i]; i++) {
        size_t k = 0;
        while (k < n && s[i + (int)k] && tolower((unsigned char)s[i + (int)k]) == tolower((unsigned char)q[k])) k++;
        if (k == n) return i;
    }
    return -1;
}

/* adds a result, the best first: names that start with the words, names that have them, then words inside things */
static void add(hits *hs, int rank, const char *label, const char *kind, int view, int index, int line) {
    hs->total++;
    int at = hs->n;
    while (at > 0 && hs->h[at - 1].rank > rank) at--;
    if (at >= SHOW) return;
    int last = hs->n < SHOW ? hs->n++ : SHOW - 1;
    memmove(&hs->h[at + 1], &hs->h[at], sizeof hs->h[0] * (size_t)(last - at));
    hit *h = &hs->h[at];
    snprintf(h->label, sizeof h->label, "%.110s", label);
    snprintf(h->kind, sizeof h->kind, "%s", kind);
    h->view = view; h->index = index; h->line = line; h->rank = rank;
}
static void name(hits *hs, const char *nm, const char *kind, int view, int index) {
    int at = where(nm, hs->q);
    if (at < 0) return;
    add(hs, !hs->q[0] ? 2 : at == 0 ? (strlen(nm) == strlen(hs->q) ? 0 : 1) : 2, nm, kind, view, index, -1);
}

static const struct { const char *name; st_view v; } PAGES[] = {
    { "Start here", ST_VIEW_GUIDE }, { "Game settings", ST_VIEW_SETTINGS }, { "Title & end screens", ST_VIEW_SCREENS }, { "Best scores", ST_VIEW_SCREENS },
    { "Variables", ST_VIEW_VARS }, { "Dialogue", ST_VIEW_DIALOGUE }, { "Menus & text", ST_VIEW_MENUS }, { "Lives and game over", ST_VIEW_MENUS },
    { "Pause menu", ST_VIEW_MENUS }, { "Saved games", ST_VIEW_MENUS }, { "Player settings", ST_VIEW_PLAYER },
    { "Languages", ST_VIEW_LANGS }, { "HUD", ST_VIEW_HUD }, { "Tile flags", ST_VIEW_FLAGS }, { "Export", ST_VIEW_EXPORT }, { "Learn Lua", ST_VIEW_LEARN },
    { "Import audio or MIDI", ST_VIEW_AUDIO }, { "Import a script", ST_VIEW_IMPORT }, { "Import a 3D model", ST_VIEW_MODEL },
};

/* an event's words, when one of them has the query: its condition, what its actions name or say */
static bool event_has(const st_event *e, const char *q, char *out, size_t cap) {
    if (e->cond_var[0] && where(e->cond_var, q) >= 0) { snprintf(out, cap, "only if %s", e->cond_var); return true; }
    for (int k = 0; k < e->nact; k++) {
        const char *w = e->act[k].ref[0] && where(e->act[k].ref, q) >= 0 ? e->act[k].ref : e->act[k].text[0] && where(e->act[k].text, q) >= 0 ? e->act[k].text : NULL;
        if (w) { snprintf(out, cap, "%s: %.60s", st_action_names[e->act[k].kind], w); return true; }
    }
    return false;
}

static void search(const st_project *p, hits *hs) {
    const char *q = hs->q;
    char t[200], w[120];
    for (size_t i = 0; i < sizeof PAGES / sizeof PAGES[0]; i++) name(hs, PAGES[i].name, "page", PAGES[i].v, -1);
    if (!q[0]) return;   /* nothing typed yet: the pages */
    for (int i = 0; i < p->nspr; i++) name(hs, p->spr[i].name, "sprite", ST_VIEW_SPRITE, i);
    for (int i = 0; i < p->nts; i++) name(hs, p->ts[i].name, "tile set", ST_VIEW_TILESET, i);
    for (int i = 0; i < p->npfx; i++) name(hs, p->pfx[i].name, "particles", ST_VIEW_PARTICLES, i);
    for (int i = 0; i < p->npal; i++) name(hs, p->pal[i].name, "palette", ST_VIEW_PALETTE, i);
    for (int i = 0; i < p->nmap; i++) {
        name(hs, p->map[i].name, p->map[i].w3 ? "3D map" : "map", ST_VIEW_MAP, i);
        for (int k = 0; k < p->map[i].narea; k++)
            if (where(p->map[i].area[k].name, q) >= 0) { snprintf(t, sizeof t, "%s, on %s", p->map[i].area[k].name, p->map[i].name); add(hs, 3, t, "area", ST_VIEW_MAP, i, k); }
    }
    for (int i = 0; i < p->nmat3; i++) name(hs, p->mat3[i].name, "3D material", ST_VIEW_MAT3, i);
    for (int i = 0; i < p->nobj; i++) name(hs, p->obj[i].name, "object", ST_VIEW_OBJECT, i);
    for (int i = 0; i < p->nsfx; i++) name(hs, p->sfx[i].name, "sound effect", ST_VIEW_SFX, i);
    for (int i = 0; i < p->ntune; i++) name(hs, p->tune[i].name, "tune", ST_VIEW_TUNE, i);
    for (int i = 0; i < p->naudio; i++) name(hs, p->audio[i].name, "audio", ST_VIEW_AUDIO, i);
    for (int i = 0; i < p->nsong; i++) name(hs, p->song[i].name, "song", ST_VIEW_SONG, i);
    for (int i = 0; i < p->nscene; i++) name(hs, p->scene[i].name, "cutscene", ST_VIEW_SCENE, i);
    for (int i = 0; i < p->nvar; i++) name(hs, p->var[i].name, "variable", ST_VIEW_VARS, -1);
    for (int i = 0; i < p->nscript; i++) name(hs, p->script[i].name, "script", ST_VIEW_SCRIPT, i);
    for (int i = 0; i < p->ndlg; i++) {
        name(hs, p->dlg[i].name, "dialogue", ST_VIEW_DIALOGUE, i);
        for (int k = 0; k < p->dlg[i].nlines; k++)
            if (where(p->dlg[i].line[k].text, q) >= 0) { snprintf(t, sizeof t, "%s: %s", p->dlg[i].name, p->dlg[i].line[k].text); add(hs, 5, t, "words", ST_VIEW_DIALOGUE, i, k); break; }
    }
    for (int i = 0; i < p->nev; i++) {
        const st_event *e = &p->ev[i];
        if (!event_has(e, q, w, sizeof w)) continue;
        const char *of = e->owner_kind == ST_OWN_MAP && e->owner < p->nmap ? p->map[e->owner].name : e->owner_kind == ST_OWN_OBJECT && e->owner < p->nobj ? p->obj[e->owner].name
                       : e->owner_kind == ST_OWN_THING ? "a 3D thing" : "the game";
        snprintf(t, sizeof t, "%s: %s", of, w);
        add(hs, 4, t, "event", ST_VIEW_EVENTS, i, -1);
    }
    for (int i = 0; i < p->nscript; i++) {   /* a script's lines: the first three that have it */
        int line = 1, found = 0;
        for (const char *c = p->script[i].code; c && *c && found < 3; line++) {
            const char *nl = strchr(c, '\n');
            size_t n = nl ? (size_t)(nl - c) : strlen(c);
            char l[160];
            snprintf(l, sizeof l, "%.*s", (int)(n < sizeof l ? n : sizeof l - 1), c);
            if (where(l, q) >= 0) {
                const char *s = l;
                while (*s == ' ' || *s == '\t') s++;
                snprintf(t, sizeof t, "%s, line %d: %s", p->script[i].name, line, s);
                add(hs, 6, t, "script", ST_VIEW_SCRIPT, i, line);
                found++;
            }
            c = nl ? nl + 1 : NULL;
        }
    }
}

static void open_hit(st_app *a, const hit *h) {
    int i = h->index;
    switch (h->view) {
    case ST_VIEW_SPRITE: if (a->sel_spr != i) { a->frame = 0; a->anim = 0; } a->sel_spr = i; break;
    case ST_VIEW_TILESET: if (a->sel_ts != i) a->sel_tile = 0; a->sel_ts = i; break;
    case ST_VIEW_PARTICLES: a->sel_pfx = i; break;
    case ST_VIEW_PALETTE: a->sel_pal = i; break;
    case ST_VIEW_MAP:
        a->sel_map = i;
        if (h->line >= 0 && h->line < a->proj.map[i].narea) {   /* an area: in the middle of the view */
            const st_area *q = &a->proj.map[i].area[h->line];
            int ts = a->proj.map[i].tileset < a->proj.nts ? a->proj.ts[a->proj.map[i].tileset].size : 16;
            a->layer = ST_LAYERS + 1;
            a->map_settings = false;
            a->sel_area = h->line;
            a->view_x = (q->x + q->w / 2) * ts - a->map_vw / 2;
            a->view_y = (q->y + q->h / 2) * ts - a->map_vh / 2;
        }
        break;
    case ST_VIEW_MAT3: a->sel_mat3 = i; break;
    case ST_VIEW_MODEL: a->sel_model = -1; break;
    case ST_VIEW_OBJECT: a->sel_obj = i; break;
    case ST_VIEW_SFX: a->sel_sfx = i; break;
    case ST_VIEW_TUNE: a->sel_tune = i; break;
    case ST_VIEW_AUDIO: a->sel_audio = i; break;
    case ST_VIEW_SONG: a->sel_song = i; break;
    case ST_VIEW_SCENE: a->sel_scene = i; a->scene_t = 0; a->scene_row = 0; a->scene_key = a->scene_cue = -1; a->scene_playing = false; break;
    case ST_VIEW_DIALOGUE: if (i >= 0) { a->sel_dlg = i; a->dlg_line = h->line >= 0 ? h->line : 0; } break;
    case ST_VIEW_SCRIPT: a->sel_script = i; if (h->line > 0) st_code_goto(a, i, h->line); break;
    case ST_VIEW_IMPORT: a->sel_script = -1; break;
    case ST_VIEW_EVENTS: st_app_events(a, a->proj.ev[i].owner_kind, a->proj.ev[i].owner); return;
    default: break;
    }
    st_app_show(a, (st_view)h->view);
}

void st_find_open(st_app *a) {
    if (!a->has_project) return;
    a->find_open = true;
    a->find_text[0] = 0;
    a->find_sel = 0;
    a->find_focus = true;
}

bool st_find_key(st_app *a, int key) {
    if (!a->find_open) return false;
    switch (key & 0xff) {
    case ST_KEY_ESCAPE: a->find_open = false; return true;
    case ST_KEY_UP: a->find_sel--; return true;
    case ST_KEY_DOWN: a->find_sel++; return true;
    default: return false;
    }
}

void st_find_window(st_app *a, int W, int H, int topH) {
    if (!a->find_open) return;
    mu_Context *ctx = &a->ui->mu;
    static hits hs;
    memset(&hs, 0, sizeof hs);
    hs.q = a->find_text;
    while (*hs.q == ' ') hs.q++;
    search(&a->proj, &hs);
    if (a->find_sel >= hs.n) a->find_sel = hs.n - 1;
    if (a->find_sel < 0) a->find_sel = 0;
    int row = st_font_height(a->ui->font) + 2 * ctx->style->padding + ctx->style->spacing;
    int w = st_ui_px(a->ui, 620), h = row * (SHOW + 3) + st_ui_px(a->ui, 20);
    if (w > W - 40) w = W - 40;
    if (h > H - topH - 20) h = H - topH - 20;
    mu_Rect r = mu_rect((W - w) / 2, topH + st_ui_px(a->ui, 30), w, h);
    if (r.y + r.h > H) r.y = topH;
    const char *title = "Find anything in the project";
    mu_Container *cnt = mu_get_container(ctx, title);
    if (cnt) cnt->rect = r;
    if (!mu_begin_window_ex(ctx, title, r, MU_OPT_NOCLOSE | MU_OPT_NORESIZE | MU_OPT_NOSCROLL)) return;
    cnt = mu_get_current_container(ctx);
    mu_bring_to_front(ctx, cnt);
    st_ui_register(a->ui, "Find window", cnt->rect);
    mu_layout_row(ctx, 2, (int[]){ -(st_ui_px(a->ui, 80) + ctx->style->spacing), -1 }, 0);
    mu_Id fid = mu_get_id(ctx, "Find text", 9);
    mu_Rect fr = mu_layout_next(ctx);
    if (a->find_focus) {   /* (until the click that opened it is over: a press elsewhere takes the focus away) */
        mu_set_focus(ctx, fid);
        a->find_focus = ctx->mouse_down || ctx->mouse_pressed;
    }
    char was[sizeof a->find_text];
    snprintf(was, sizeof was, "%s", a->find_text);
    int res = mu_textbox_raw(ctx, a->find_text, sizeof a->find_text, fid, fr, 0);
    st_ui_register(a->ui, "Find text", fr);
    if (strcmp(was, a->find_text)) a->find_sel = 0;
    int go = (res & MU_RES_SUBMIT) && hs.n ? a->find_sel : -1;
    if (st_button(a->ui, "Close##find")) a->find_open = false;
    for (int i = 0; i < hs.n; i++) {
        char label[180];
        snprintf(label, sizeof label, "%s##find%d", hs.h[i].label, i);
        mu_layout_row(ctx, 2, (int[]){ st_ui_px(a->ui, 110), -1 }, 0);
        st_note(a, hs.h[i].kind);
        if (st_button_on(a->ui, label, i == a->find_sel)) go = i;
    }
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    if (!hs.n) st_note(a, "Nothing has these letters. Try fewer.");
    else {
        char t[120];
        if (hs.total > hs.n) snprintf(t, sizeof t, "and %d more: type more letters", hs.total - hs.n);
        else snprintf(t, sizeof t, "Up and Down choose, Enter opens, Esc closes");
        st_note(a, t);
    }
    if (go >= 0) {
        hit h2 = hs.h[go];
        a->find_open = false;
        mu_set_focus(ctx, 0);
        open_hit(a, &h2);
    }
    mu_end_window(ctx);
}

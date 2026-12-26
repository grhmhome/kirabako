/* Kirabako Studio: the HUD (see st_project.h) — its items, their values, and drawing them as the game does.
 *
 * The drawing here and the runtime's ("the HUD" in studio/runtime/main.lua) are the same steps with the same engine
 * calls, so the editor's preview is the game's screen; tests/test_studio.c compares the two pixel by pixel. */
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "st_project.h"
#include "st_fonts.h"
#include "kirabako/kb_gfx2d.h"

const char *const st_hud_kind_ids[ST_HUD_KIND_COUNT] = { "text", "number", "bar", "icons", "picture", "minimap" };
const char *const st_hud_kind_names[ST_HUD_KIND_COUNT] = { "Words", "Number", "Bar", "Icons", "Picture", "Mini-map" };
const char *const st_hud_value_ids[ST_HV_COUNT] = { "score", "lives", "var", "map_time", "game_time", "left" };
const char *const st_hud_value_names[ST_HV_COUNT] = { "The score", "Lives left", "A variable", "Seconds on this map",
                                                      "Seconds in the game", "Things left to collect" };

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

void st_hud_clamp(st_hud *h) {
    h->kind = clampi(h->kind, 0, ST_HUD_KIND_COUNT - 1);
    h->x = clampi(h->x, -240, 480);
    h->y = clampi(h->y, -240, 480);
    h->w = clampi(h->w, 1, 240);
    h->h = clampi(h->h, 1, 240);
    h->value = clampi(h->value, 0, ST_HV_COUNT - 1);
    h->max = clampi(h->max, 1, 9999);
    h->digits = clampi(h->digits, 0, 9);
    h->spacing = clampi(h->spacing, -16, 32);
    h->ink = clampi(h->ink, -1, 4);
    h->back = clampi(h->back, -1, 4);
    h->edge = clampi(h->edge, -1, 4);
    h->scale = clampi(h->scale, 1, 4);
    h->cond_op = clampi(h->cond_op, 0, ST_OP_COUNT - 1);
    if (h->sprite < -1) h->sprite = -1;
    if (h->sprite2 < -1) h->sprite2 = -1;
}

bool st_hud_equal(const st_hud *a, const st_hud *b) {
    return !strcmp(a->name, b->name) && a->kind == b->kind && a->x == b->x && a->y == b->y && a->w == b->w && a->h == b->h &&
           !strcmp(a->text, b->text) && a->value == b->value && !strcmp(a->var, b->var) && a->max == b->max && a->digits == b->digits &&
           a->clock == b->clock && a->sprite == b->sprite && a->sprite2 == b->sprite2 && a->spacing == b->spacing && a->ink == b->ink &&
           a->back == b->back && a->edge == b->edge && a->game_font == b->game_font && a->scale == b->scale &&
           !strcmp(a->cond_var, b->cond_var) && a->cond_op == b->cond_op && a->cond_val == b->cond_val;
}

static bool name_used(const st_project *p, const char *name, int skip) {
    for (int i = 0; i < p->hud.n; i++)
        if (i != skip && !strcmp(p->hud.item[i].name, name)) return true;
    return false;
}

static void unique_name(const st_project *p, const char *base, char *out, int skip) {
    for (int k = 1; k < 1000; k++) {
        if (k == 1) snprintf(out, ST_NAME_MAX, "%s", base);
        else snprintf(out, ST_NAME_MAX, "%s %d", base, k);
        if (!name_used(p, out, skip)) return;
    }
}

/* the first sprite, or -1 */
static int a_sprite(const st_project *p) { return p->nspr > 0 ? 0 : -1; }

int st_hud_add(st_project *p, int kind) {
    if (p->hud.n >= ST_MAX_HUD || kind < 0 || kind >= ST_HUD_KIND_COUNT) return -1;
    st_hud *h = &p->hud.item[p->hud.n];
    memset(h, 0, sizeof *h);
    static const char *const base[ST_HUD_KIND_COUNT] = { "words", "number", "bar", "icons", "picture", "mini-map" };
    unique_name(p, base[kind], h->name, -1);
    h->kind = kind;
    h->x = 4;
    h->y = 4 + 12 * (p->hud.n % 18);
    h->w = 60;
    h->h = 6;
    h->value = ST_HV_SCORE;
    h->max = 3;
    h->sprite = h->sprite2 = -1;
    h->spacing = 2;
    h->ink = 4;
    h->back = -1;
    h->edge = -1;
    h->scale = 1;
    h->cond_op = ST_OP_EQ;
    switch (kind) {
    case ST_HUD_TEXT: snprintf(h->text, sizeof h->text, "LEVEL 1"); break;
    case ST_HUD_NUMBER: snprintf(h->text, sizeof h->text, "SCORE "); break;
    case ST_HUD_BAR:
        h->value = p->nvar > 0 ? ST_HV_VAR : ST_HV_LIVES;
        if (p->nvar > 0) snprintf(h->var, sizeof h->var, "%s", p->var[0].name);
        h->max = 10;
        h->ink = 3;
        h->back = 1;
        h->edge = 4;
        break;
    case ST_HUD_ICONS:
        h->value = ST_HV_LIVES;
        h->sprite = a_sprite(p);
        break;
    case ST_HUD_PICTURE: h->sprite = a_sprite(p); break;
    case ST_HUD_MINIMAP:
        h->x = 240 - 4 - 48;
        h->w = h->h = 48;
        h->ink = 3;
        h->back = 0;
        h->edge = 4;
        break;
    default: break;
    }
    return p->hud.n++;
}

void st_hud_delete(st_project *p, int i) {
    if (i < 0 || i >= p->hud.n) return;
    memmove(&p->hud.item[i], &p->hud.item[i + 1], sizeof p->hud.item[0] * (size_t)(p->hud.n - i - 1));
    p->hud.n--;
}

void st_hud_move(st_project *p, int i, int dir) {
    int j = i + dir;
    if (i < 0 || i >= p->hud.n || j < 0 || j >= p->hud.n) return;
    st_hud t = p->hud.item[i];
    p->hud.item[i] = p->hud.item[j];
    p->hud.item[j] = t;
}

int st_hud_duplicate(st_project *p, int i) {
    if (i < 0 || i >= p->hud.n || p->hud.n >= ST_MAX_HUD) return -1;
    st_hud c = p->hud.item[i];
    unique_name(p, p->hud.item[i].name, c.name, -1);
    c.y += 12;
    st_hud_clamp(&c);
    p->hud.item[p->hud.n] = c;
    return p->hud.n++;
}

void st_hud_make_custom(st_project *p) {
    if (p->hud.custom) return;
    p->hud.custom = true;
    if (p->hud.n) return;
    int ink = p->nmap > 0 && p->map[0].bg >= 2 ? 0 : 4;
    int y = 4;
    {   /* the score (the automatic HUD shows it once there is one; this one always) */
        int i = st_hud_add(p, ST_HUD_NUMBER);
        st_hud *h = &p->hud.item[i];
        snprintf(h->name, sizeof h->name, "score");
        h->ink = ink;
        h->y = y;
        y += 10;
    }
    if (p->menus.lives > 0) {
        int i = st_hud_add(p, ST_HUD_NUMBER);
        st_hud *h = &p->hud.item[i];
        snprintf(h->name, sizeof h->name, "lives");
        snprintf(h->text, sizeof h->text, "LIVES ");
        h->value = ST_HV_LIVES;
        h->ink = ink;
        h->y = y;
        y += 10;
    }
    for (int v = 0; v < p->nvar && p->hud.n < ST_MAX_HUD; v++) {
        if (!p->var[v].show) continue;
        int i = st_hud_add(p, ST_HUD_NUMBER);
        st_hud *h = &p->hud.item[i];
        unique_name(p, p->var[v].name, h->name, i);
        snprintf(h->text, sizeof h->text, "%s ", p->var[v].name);
        for (char *c = h->text; *c; c++) if (*c >= 'a' && *c <= 'z') *c = (char)(*c - 'a' + 'A');
        h->value = ST_HV_VAR;
        snprintf(h->var, sizeof h->var, "%s", p->var[v].name);
        h->ink = ink;
        h->y = y;
        y += 10;
    }
}

/* ------------------------------------------------------------------ values */
static int player_type(const st_project *p) {
    for (int t = 0; t < p->nobj; t++)
        if (p->obj[t].behaviour == ST_BEH_PLATFORMER || p->obj[t].behaviour == ST_BEH_TOPDOWN) return t;
    return -1;
}

void st_hud_start(const st_project *p, int map, st_hud_now *now) {
    memset(now, 0, sizeof *now);
    now->map = map;
    now->lives = p->menus.lives > 0 ? p->menus.lives : -1;
    for (int v = 0; v < p->nvar; v++) now->vars[v] = p->var[v].value;
    now->player_x = now->player_y = -1;
    if (map < 0 || map >= p->nmap) return;
    const st_map *m = &p->map[map];
    int pt = player_type(p);
    for (int k = 0; k < m->ninst; k++) {
        int t = m->inst[k].type;
        if (t < 0 || t >= p->nobj) continue;
        if (p->obj[t].behaviour == ST_BEH_COLLECTIBLE) now->left++;
        if (t == pt && now->player_x < 0) { now->player_x = m->inst[k].x; now->player_y = m->inst[k].y; }
    }
}

static int var_value(const st_project *p, const char *name, const st_hud_now *now) {
    if (!strcmp(name, "score")) return now->score;
    if (!strcmp(name, "lives")) return now->lives < 0 ? 0 : now->lives;
    int v = st_project_find_var(p, name);
    return v >= 0 ? now->vars[v] : 0;
}

int st_hud_value_of(const st_project *p, const st_hud *h, const st_hud_now *now) {
    switch (h->value) {
    case ST_HV_SCORE: return now->score;
    case ST_HV_LIVES: return now->lives < 0 ? 0 : now->lives;
    case ST_HV_VAR: return var_value(p, h->var, now);
    case ST_HV_MAP_TIME: return now->map_secs;
    case ST_HV_GAME_TIME: return now->game_secs;
    case ST_HV_LEFT: return now->left;
    default: return 0;
    }
}

bool st_hud_shown(const st_project *p, int i, const st_hud_now *now) {
    const st_hud *h = &p->hud.item[i];
    if (now->hidden[i]) return false;
    if (!h->cond_var[0]) return true;
    int v = var_value(p, h->cond_var, now), c = h->cond_val;
    switch (h->cond_op) {
    case ST_OP_EQ: return v == c;
    case ST_OP_NE: return v != c;
    case ST_OP_LT: return v < c;
    case ST_OP_GT: return v > c;
    case ST_OP_LE: return v <= c;
    case ST_OP_GE: return v >= c;
    default: return true;
    }
}

void st_hud_words(const st_project *p, const st_hud *h, const st_hud_now *now, char *out, int cap) {
    if (h->kind != ST_HUD_NUMBER) { snprintf(out, (size_t)cap, "%s", h->text); return; }
    int v = st_hud_value_of(p, h, now);
    if (h->clock) {
        if (v < 0) v = 0;
        snprintf(out, (size_t)cap, "%s%d:%02d", h->text, v / 60, v % 60);
    } else if (h->digits > 0) {
        char num[16];
        int d = h->digits > 9 ? 9 : h->digits;
        snprintf(num, sizeof num, "%0*ld", d, v < 0 ? -(long)v : (long)v);
        snprintf(out, (size_t)cap, "%s%s%s", h->text, v < 0 ? "-" : "", num);
    } else {
        snprintf(out, (size_t)cap, "%s%d", h->text, v);
    }
}

/* ------------------------------------------------------------------ drawing (as the game draws) */
static const st_sprite *sprite_of(const st_project *p, int i) { return i >= 0 && i < p->nspr ? &p->spr[i] : NULL; }

/* a sprite's first frame, unscaled, its clear pixels left (the game: sheet:draw(0, x, y)) */
static void draw_sprite(const st_sprite *s, int x, int y) {
    kb_surface src;
    kb_surface_wrap(&src, s->px, s->w, s->h, s->w);
    kb_blit(&src, 0, 0, s->w, s->h, x, y, 0);
}

static void words_at(const st_project *p, const st_hud *h, const char *text, int x, int y, int ink) {
    if (h->game_font && p->look.font != ST_FONT_MONO) st_pfont_text(p->look.font, text, x, y, ink);
    else kb_text_scaled(text, x, y, (kb_color)ink, h->scale);
}

static int words_w(const st_project *p, const st_hud *h, const char *text) {
    if (h->game_font && p->look.font != ST_FONT_MONO) return st_pfont_width(p->look.font, text);
    return kb_text_width_scaled(text, h->scale);
}

static int words_h(const st_project *p, const st_hud *h) {
    if (h->game_font && p->look.font != ST_FONT_MONO) return st_pfont_cell_h(p->look.font);
    return 7 * h->scale;
}

/* the mini-map: the main layer's solid tiles, scaled into w × h, row by row in runs (the game builds the same runs) */
static void minimap(const st_project *p, const st_hud *h, const st_hud_now *now) {
    if (now->map < 0 || now->map >= p->nmap) return;
    const st_map *m = &p->map[now->map];
    const st_tileset *t = m->tileset >= 0 && m->tileset < p->nts ? &p->ts[m->tileset] : p->nts ? &p->ts[0] : NULL;
    if (h->back >= 0) kb_rectfill(h->x, h->y, h->w, h->h, (kb_color)h->back);
    if (t && m->w > 0 && m->h > 0 && h->ink >= 0) {
        double s = fmin((double)h->w / m->w, (double)h->h / m->h);
        for (int cy = 0; cy < m->h; cy++) {
            int y0 = (int)floor(cy * s), y1 = (int)floor((cy + 1) * s);
            if (y1 <= y0) y1 = y0 + 1;
            int run = -1;
            for (int cx = 0; cx <= m->w; cx++) {
                bool solid = false;
                if (cx < m->w) {
                    uint16_t cell = m->cells[1][cy * m->w + cx];
                    solid = cell && cell - 1 < t->ntiles && t->solid[cell - 1];
                }
                if (solid && run < 0) run = cx;
                if (!solid && run >= 0) {
                    int x0 = (int)floor(run * s), x1 = (int)floor(cx * s);
                    if (x1 <= x0) x1 = x0 + 1;
                    kb_rectfill(h->x + x0, h->y + y0, x1 - x0, y1 - y0, (kb_color)h->ink);
                    run = -1;
                }
            }
        }
        if (now->player_x >= 0 && h->edge >= 0) {   /* the player: a dot */
            int ts = t->size;
            int dx = (int)floor(now->player_x / (double)ts * s), dy = (int)floor((now->player_y - 1) / (double)ts * s);
            kb_rectfill(h->x + dx - 1, h->y + dy - 1, 3, 3, (kb_color)h->edge);
        }
    }
}

static void draw_item(const st_project *p, const st_hud *h, const st_hud_now *now) {
    char text[ST_TEXT_MAX + 32];
    switch (h->kind) {
    case ST_HUD_TEXT: case ST_HUD_NUMBER:
        st_hud_words(p, h, now, text, sizeof text);
        if (h->edge >= 0) words_at(p, h, text, h->x + 1, h->y + 1, h->edge);   /* a shadow */
        if (h->ink >= 0) words_at(p, h, text, h->x, h->y, h->ink);
        break;
    case ST_HUD_BAR: {
        int v = st_hud_value_of(p, h, now);
        int fw = v <= 0 ? 0 : v >= h->max ? h->w : (int)((long)h->w * v / h->max);
        if (h->back >= 0) kb_rectfill(h->x, h->y, h->w, h->h, (kb_color)h->back);
        if (fw > 0 && h->ink >= 0) kb_rectfill(h->x, h->y, fw, h->h, (kb_color)h->ink);
        if (h->edge >= 0) kb_rect(h->x - 1, h->y - 1, h->w + 2, h->h + 2, (kb_color)h->edge);
        break;
    }
    case ST_HUD_ICONS: {
        const st_sprite *on = sprite_of(p, h->sprite), *off = sprite_of(p, h->sprite2);
        if (!on) break;
        int v = st_hud_value_of(p, h, now), places = h->max;
        for (int i = 0; i < places; i++) {
            const st_sprite *s = i < v ? on : off;
            if (s) draw_sprite(s, h->x + i * (on->w + h->spacing), h->y);
        }
        break;
    }
    case ST_HUD_PICTURE: {
        const st_sprite *s = sprite_of(p, h->sprite);
        if (s) draw_sprite(s, h->x, h->y);
        break;
    }
    case ST_HUD_MINIMAP:
        minimap(p, h, now);
        break;
    default: break;
    }
}

static void auto_line(const char *t, int y, kb_color ink) {   /* outlined, so it can be read over trees and clouds too */
    kb_color edge = ink == 0 ? 4 : 0;
    kb_text(t, 3, y, edge);
    kb_text(t, 5, y, edge);
    kb_text(t, 4, y - 1, edge);
    kb_text(t, 4, y + 1, edge);
    kb_text(t, 4, y, ink);
}

/* the automatic HUD: the score once there is one, lives, the variables marked "show" */
static bool draw_auto(const st_project *p, const st_hud_now *now) {
    int bg = now->map >= 0 && now->map < p->nmap ? p->map[now->map].bg : 0;
    kb_color ink = bg >= 2 ? 0 : 4;
    int y = 4;
    char t[ST_NAME_MAX + 32];
    bool any = false;
    if (now->left > 0 || now->score != 0) {
        snprintf(t, sizeof t, "SCORE %d", now->score);
        auto_line(t, y, ink);
        y += 10;
        any = true;
    }
    if (p->menus.lives > 0 && now->player_x >= 0) {
        snprintf(t, sizeof t, "LIVES %d", now->lives < 0 ? 0 : now->lives);
        auto_line(t, y, ink);
        y += 10;
        any = true;
    }
    for (int v = 0; v < p->nvar; v++) {
        if (!p->var[v].show) continue;
        char up[ST_NAME_MAX];
        snprintf(up, sizeof up, "%s", p->var[v].name);
        for (char *c = up; *c; c++) if (*c >= 'a' && *c <= 'z') *c = (char)(*c - 'a' + 'A');
        snprintf(t, sizeof t, "%s %d", up, now->vars[v]);
        auto_line(t, y, ink);
        y += 10;
        any = true;
    }
    return any;
}

bool st_hud_draw(const st_project *p, const st_hud_now *now) {
    if (!p->hud.custom) return draw_auto(p, now);
    bool any = false;
    for (int i = 0; i < p->hud.n; i++) {
        if (!st_hud_shown(p, i, now)) continue;
        draw_item(p, &p->hud.item[i], now);
        any = true;
    }
    return any;
}

void st_hud_bounds(const st_project *p, int i, const st_hud_now *now, int *x, int *y, int *w, int *h) {
    const st_hud *it = &p->hud.item[i];
    *x = it->x;
    *y = it->y;
    *w = it->w;
    *h = it->h;
    char text[ST_TEXT_MAX + 32];
    switch (it->kind) {
    case ST_HUD_TEXT: case ST_HUD_NUMBER:
        st_hud_words(p, it, now, text, sizeof text);
        *w = words_w(p, it, text);
        *h = words_h(p, it);
        if (*w < 4) *w = 4;
        break;
    case ST_HUD_ICONS: {
        const st_sprite *s = sprite_of(p, it->sprite);
        *w = s ? it->max * (s->w + it->spacing) - it->spacing : 8;
        *h = s ? s->h : 8;
        break;
    }
    case ST_HUD_PICTURE: {
        const st_sprite *s = sprite_of(p, it->sprite);
        *w = s ? s->w : 8;
        *h = s ? s->h : 8;
        break;
    }
    default: break;
    }
}

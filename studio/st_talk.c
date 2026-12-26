/* Kirabako Studio: dialogue boxes and menus as the game draws them (see st_talk.h). */
#include "st_talk.h"

#include <stdio.h>
#include <string.h>

#include "st_fonts.h"
#include "kirabako/kb_gfx2d.h"
#include "kirabako/kb_surface.h"

/* a sprite's first frame cut in nine: corners as drawn, edges and middle repeated (the runtime's picture_box) */
static void picture_box(const st_sprite *s, int x, int y, int w, int h) {
    int cw = s->w / 3, ch = s->h / 3, mw = s->w - 2 * cw, mh = s->h - 2 * ch;
    kb_surface src;
    kb_surface_wrap(&src, s->px, s->w, s->h, s->w);
    int xs[3] = { x, x + cw, x + w - cw }, ws[3] = { cw, w - 2 * cw, cw }, sxs[3] = { 0, cw, s->w - cw };
    int ys[3] = { y, y + ch, y + h - ch }, hs[3] = { ch, h - 2 * ch, ch }, sys[3] = { 0, ch, s->h - ch };
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++) {
            int pw = c == 1 ? mw : cw, ph = r == 1 ? mh : ch;   /* the piece of the picture */
            if (pw <= 0 || ph <= 0) continue;
            for (int yy = 0; yy < hs[r]; yy += ph)
                for (int xx = 0; xx < ws[c]; xx += pw) {
                    int bw = ws[c] - xx < pw ? ws[c] - xx : pw, bh = hs[r] - yy < ph ? hs[r] - yy : ph;
                    kb_blit(&src, sxs[c], sys[r], bw, bh, xs[c] + xx, ys[r] + yy, 0);
                }
        }
}

void st_talk_box_in(const st_project *p, int x, int y, int w, int h) {
    const st_look *l = &p->look;
    if (l->box == ST_BOX_PICTURE) {
        if (l->box_sprite >= 0 && l->box_sprite < p->nspr && p->spr[l->box_sprite].w >= 3 && p->spr[l->box_sprite].h >= 3) {
            picture_box(&p->spr[l->box_sprite], x, y, w, h);
            return;
        }
        st_look plain = *l;   /* no picture chosen yet: a plain box */
        plain.box = ST_BOX_PLAIN;
        st_talk_box(&plain, x, y, w, h);
        return;
    }
    st_talk_box(l, x, y, w, h);
}

void st_talk_box(const st_look *l, int x, int y, int w, int h) {
    kb_color bg = (kb_color)l->bg, br = (kb_color)l->border;
    switch (l->box) {
    case ST_BOX_NONE: break;   /* the words alone */
    case ST_BOX_ROUND:
        kb_rectfill(x + 1, y + 1, w - 2, h - 2, bg);
        kb_line(x + 2, y, x + w - 3, y, br);
        kb_line(x + 2, y + h - 1, x + w - 3, y + h - 1, br);
        kb_line(x, y + 2, x, y + h - 3, br);
        kb_line(x + w - 1, y + 2, x + w - 1, y + h - 3, br);
        kb_pset(x + 1, y + 1, br);
        kb_pset(x + w - 2, y + 1, br);
        kb_pset(x + 1, y + h - 2, br);
        kb_pset(x + w - 2, y + h - 2, br);
        break;
    case ST_BOX_DOUBLE:
        kb_rectfill(x, y, w, h, bg);
        kb_rect(x, y, w, h, br);
        kb_rect(x + 2, y + 2, w - 4, h - 4, br);
        break;
    case ST_BOX_SHADOW:
        kb_rectfill(x + 3, y + 3, w, h, br);
        kb_rectfill(x, y, w, h, bg);
        kb_rect(x, y, w, h, br);
        break;
    default:
        kb_rectfill(x, y, w, h, bg);
        kb_rect(x, y, w, h, br);
        break;
    }
}

int st_talk_rows(int font) {
    int r = 40 / st_pfont_line_h(font);
    return r < 2 ? 2 : r;
}

/* the same as wrap() in the runtime: each paragraph ('\n') on its own; words joined by one space; a word longer
 * than the line cut where it must be; empty lines at the end dropped */
int st_talk_wrap(int font, const char *text, int width, char (*lines)[ST_DLG_TEXT], int max) {
    int n = 0;
    const char *s = text ? text : "";
    for (;;) {
        const char *end = strchr(s, '\n');
        size_t plen = end ? (size_t)(end - s) : strlen(s);
        char cur[ST_DLG_TEXT] = "";
        size_t i = 0;
        while (i < plen) {
            while (i < plen && (s[i] == ' ' || s[i] == '\t')) i++;
            if (i >= plen) break;
            size_t wl = 0;
            while (i + wl < plen && s[i + wl] != ' ' && s[i + wl] != '\t') wl++;
            char word[ST_DLG_TEXT];
            snprintf(word, sizeof word, "%.*s", (int)(wl < sizeof word ? wl : sizeof word - 1), s + i);
            i += wl;
            char trial[2 * ST_DLG_TEXT + 8];
            snprintf(trial, sizeof trial, cur[0] ? "%s %s" : "%s%s", cur, word);
            if (st_pfont_width(font, trial) <= width) { snprintf(cur, sizeof cur, "%.*s", (int)sizeof cur - 1, trial); continue; }
            if (cur[0] && n < max) snprintf(lines[n++], ST_DLG_TEXT, "%s", cur);
            char *w = word;
            while (st_pfont_width(font, w) > width && n < max) {   /* longer than a line: as much as fits */
                size_t k = 1, len = strlen(w);
                while (k < len && ((unsigned char)w[k] & 0xC0) == 0x80) k++;   /* the whole of the first letter */
                char part[ST_DLG_TEXT];
                while (k < len) {
                    size_t next = k + 1;
                    while (next < len && ((unsigned char)w[next] & 0xC0) == 0x80) next++;
                    snprintf(part, sizeof part, "%.*s", (int)next, w);
                    if (st_pfont_width(font, part) > width) break;
                    k = next;
                }
                snprintf(lines[n++], ST_DLG_TEXT, "%.*s", (int)k, w);
                w += k;
            }
            snprintf(cur, sizeof cur, "%s", w);
        }
        if (n < max) snprintf(lines[n++], ST_DLG_TEXT, "%s", cur);
        if (!end) break;
        s = end + 1;
    }
    while (n > 0 && !lines[n - 1][0]) n--;
    return n;
}

/* the dialogue box's place: y and height (and the name tab's height) for a font */
static void box_place(const st_look *l, int *y, int *h, int *tab) {
    int lh = st_pfont_line_h(l->font);
    *h = st_talk_rows(l->font) * lh + 2 * ST_TALK_PAD - 2;
    if (*h < ST_TALK_FACE + 2 * ST_TALK_PAD) *h = ST_TALK_FACE + 2 * ST_TALK_PAD;
    *tab = lh + 4;
    *y = l->top ? ST_TALK_MARGIN + *tab - 1 : 240 - ST_TALK_MARGIN - *h;
}

static void portrait(const st_sprite *s, int x, int y) {
    int w = s->w, h = s->h, big = w > h ? w : h, dw, dh;
    if (big > ST_TALK_FACE) { dw = w * ST_TALK_FACE / big; dh = h * ST_TALK_FACE / big; }
    else { int k = ST_TALK_FACE / big; dw = w * k; dh = h * k; }
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;
    kb_surface src;
    kb_surface_wrap(&src, s->px, w, h, w);
    kb_blit_scaled(&src, 0, 0, w, h, x + (ST_TALK_FACE - dw) / 2, y + (ST_TALK_FACE - dh) / 2, dw, dh, 0);
}

void st_talk_dialogue(const st_project *p, const st_dialogue *d, int line, const char *text, int sel) {
    const st_look *l = &p->look;
    if (!d || line < 0 || line >= d->nlines) return;
    const st_dlg_line *ln = &d->line[line];
    int x = ST_TALK_MARGIN, w = 240 - 2 * ST_TALK_MARGIN, y, h, tab;
    box_place(l, &y, &h, &tab);
    int lh = st_pfont_line_h(l->font);
    st_talk_box_in(p, x, y, w, h);
    const st_sprite *face = ln->portrait >= 0 && ln->portrait < p->nspr ? &p->spr[ln->portrait] : NULL;
    if (face) portrait(face, x + ST_TALK_PAD, y + ST_TALK_PAD);
    if (ln->who[0]) {   /* the name, on a tab over the box's edge */
        int nw = st_pfont_width(l->font, ln->who) + 10, tx = x + 6, ty = l->top ? ST_TALK_MARGIN : y - tab + 1;
        st_talk_box_in(p, tx, ty, nw, tab);
        st_pfont_text(l->font, ln->who, tx + 5, ty + 3, l->accent);
    }
    int tx = x + ST_TALK_PAD + (face ? ST_TALK_FACE + ST_TALK_PAD : 0), tw = x + w - ST_TALK_PAD - tx;
    char lines[32][ST_DLG_TEXT];
    int n = st_talk_wrap(l->font, text, tw, lines, 32), rows = st_talk_rows(l->font);
    for (int i = 0; i < n && i < rows; i++) st_pfont_text(l->font, lines[i], tx, y + ST_TALK_PAD + i * lh, l->ink);
    if (line == d->nlines - 1 && d->nchoices > 0 && n <= rows) {   /* the choices, beside the box */
        int cw = 0;
        for (int i = 0; i < d->nchoices; i++) {
            int t = st_pfont_width(l->font, d->choice[i].text);
            if (t > cw) cw = t;
        }
        cw += 20;
        int chh = d->nchoices * lh + 8, cx = 240 - ST_TALK_MARGIN - cw, cy = l->top ? y + h + 2 : y - chh - 2;
        st_talk_box_in(p, cx, cy, cw, chh);
        for (int i = 0; i < d->nchoices; i++) {
            int col = i == sel ? l->accent : l->ink;
            if (i == sel) st_pfont_text(l->font, ">", cx + 4, cy + 4 + i * lh, col);
            st_pfont_text(l->font, d->choice[i].text, cx + 12, cy + 4 + i * lh, col);
        }
    } else {   /* "more to read": a small arrow in the corner */
        int ax = x + w - ST_TALK_PAD - 5, ay = y + h - ST_TALK_PAD - 3;
        kb_line(ax, ay, ax + 4, ay, (kb_color)l->ink);
        kb_line(ax + 1, ay + 1, ax + 3, ay + 1, (kb_color)l->ink);
        kb_pset(ax + 2, ay + 2, (kb_color)l->ink);
    }
}

void st_talk_menu(const st_project *p, const char *title, const char *const *items, int n, int sel, bool low) {
    const st_look *l = &p->look;
    int lh = st_pfont_line_h(l->font), iw = 0;
    for (int i = 0; i < n; i++) {
        int t = st_pfont_width(l->font, items[i]);
        if (t > iw) iw = t;
    }
    int tw = title && title[0] ? st_pfont_width(l->font, title) : 0;
    int w = (tw > iw + 12 ? tw : iw + 12) + 24, top = title && title[0] ? lh + 6 : 0, h = top + n * lh + 10;
    int x = (240 - w) / 2, y = low ? 240 - h - 10 : (240 - h) / 2;
    st_talk_box_in(p, x, y, w, h);
    if (top) st_pfont_text(l->font, title, x + (w - tw) / 2, y + 6, l->accent);
    for (int i = 0; i < n; i++) {
        int col = i == sel ? l->accent : l->ink, iy = y + 6 + top + i * lh;
        if (i == sel) st_pfont_text(l->font, ">", x + 8, iy, col);
        st_pfont_text(l->font, items[i], x + 18, iy, col);
    }
}

int st_talk_palette(const st_project *p) {
    int pal = p->nmap > 0 ? p->map[0].pal : 0;
    return pal >= 0 && pal < p->npal ? pal : 0;
}

void st_talk_backdrop(const st_project *p) {
    if (p->nmap == 0 || p->nts == 0) { kb_cls(1); return; }
    const st_map *m = &p->map[0];
    kb_cls((kb_color)(m->bg >= 0 && m->bg < 5 ? m->bg : 0));
    const st_tileset *t = m->tileset >= 0 && m->tileset < p->nts ? &p->ts[m->tileset] : &p->ts[0];
    int ts = t->size;
    kb_surface *to = kb_get_target();
    if (to && to->w == 240 && to->h == 240 && to->pitch == 240) st_backs_draw(p, m, false, 0, 0, 0, to->pixels, 240, 240, 0, 0);
    for (int layer = 0; layer < ST_LAYERS; layer++)
        for (int cy = 0; cy < m->h && cy * ts < 240; cy++)
            for (int cx = 0; cx < m->w && cx * ts < 240; cx++) {
                uint16_t cell = m->cells[layer][cy * m->w + cx];
                if (!cell || cell - 1 >= t->ntiles) continue;
                kb_surface src;
                kb_surface_wrap(&src, t->px + (size_t)(cell - 1) * (size_t)ts * (size_t)ts, ts, ts, ts);
                kb_blit(&src, 0, 0, ts, ts, cx * ts, cy * ts, 0);
            }
}

/* Kirabako OS — UI toolkit. */
#include "os_ui.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

kb_color ui_ink_on(kb_color bg) {
    const kb_palette *p = kb_palette_get();
    float b = kb_rgb_luma(p->colors[bg]), i = kb_rgb_luma(p->colors[UI_INK]), w = kb_rgb_luma(p->colors[UI_PAPER]);
    return (b - i) >= (w - b) ? UI_INK : UI_PAPER;
}

kb_color ui_tone(kb_color bg, kb_color want) {
    const kb_palette *p = kb_palette_get();
    float b = kb_rgb_luma(p->colors[bg]), i = fabsf(kb_rgb_luma(p->colors[UI_INK]) - b), w = fabsf(kb_rgb_luma(p->colors[UI_PAPER]) - b);
    float enough = (i > w ? i : w) * 0.4f;
    for (int c = want, step = want < bg ? -1 : 1; c >= UI_INK && c <= UI_PAPER; c += step)
        if (fabsf(kb_rgb_luma(p->colors[c]) - b) >= enough) return (kb_color)c;
    return i >= w ? UI_INK : UI_PAPER;
}

void ui_background(int frame) {
    kb_cls(UI_PAPER);
    /* Polka dots drifting diagonally, one pixel every 4 frames (15 px/s) on both axes together.
     * Alternate rows are offset by half a dot spacing, so the pattern only repeats every two rows:
     * the vertical offset wraps at 32 (not 16), otherwise each wrap would jump the rows sideways. */
    int step = frame / 4;
    int ox = step % 16, oy = step % 32;
    for (int row = -2; row < 15; row++) {
        int py = row * 16 + oy;
        if (py < -2 || py >= 240) continue;
        int stagger = (row & 1) * 8;
        for (int x = -16; x < 240; x += 16) {
            int px = x + ox + stagger;
            kb_rectfill(px, py, 2, 2, UI_LIGHT);
        }
    }
}

void ui_header(const char *title, const char *right) {
    kb_rectfill(0, 0, 240, 17, UI_DARK);
    kb_hline(0, 239, 17, UI_INK);
    kb_text("\x7f", 5, 5, UI_SOFT_ON_DARK);
    kb_text(title, 15, 5, UI_ON_DARK);
    if (right) kb_text(right, 235 - kb_text_width(right), 5, UI_SOFT_ON_DARK);
}

void ui_battery(int x, int y, int pct, bool charging, kb_color ink) {
    kb_rect(x, y, 18, 9, ink);
    kb_vline(x + 18, y + 3, y + 5, ink);
    kb_vline(x + 19, y + 3, y + 5, ink);
    int w = pct <= 0 ? 0 : pct >= 100 ? 14 : 1 + pct * 13 / 100;
    if (w) kb_rectfill(x + 2, y + 2, w, 5, ink);
    if (!charging) return;
    static const char *const bolt[9] = { "...#", "..##", ".##.", "###.", "####", ".###", ".##.", "##..", "#..." };
    for (int j = 0; j < 9; j++)
        for (int i = 0; i < 4; i++) if (bolt[j][i] == '#') kb_pset(x - 6 + i, y + j, ink);
}

void ui_hints(const char *text) {
    kb_rectfill(0, 228, 240, 12, UI_DARK);
    kb_hline(0, 239, 227, UI_INK);
    kb_text_centered(text, 120, 230, UI_SOFT_ON_DARK);
}

void ui_rrect(int x, int y, int w, int h, kb_color fill, kb_color border) {
    if (w < 4 || h < 4) { kb_rectfill(x, y, w, h, fill); return; }
    kb_rectfill(x + 1, y + 1, w - 2, h - 2, fill);
    kb_hline(x + 2, x + w - 3, y, border);
    kb_hline(x + 2, x + w - 3, y + h - 1, border);
    kb_vline(x, y + 2, y + h - 3, border);
    kb_vline(x + w - 1, y + 2, y + h - 3, border);
    kb_pset(x + 1, y + 1, border); kb_pset(x + w - 2, y + 1, border);
    kb_pset(x + 1, y + h - 2, border); kb_pset(x + w - 2, y + h - 2, border);
}

void ui_icon(const char *const *art, int x, int y, int scale) {
    if (!art) {   /* generic cartridge icon */
        ui_rrect(x, y, 16 * scale, 16 * scale, UI_MID, UI_INK);
        kb_rectfill(x + 3 * scale, y + 3 * scale, 10 * scale, 6 * scale, UI_PAPER);
        return;
    }
    for (int r = 0; r < 16; r++)
        for (int c = 0; c < 16; c++) {
            char ch = art[r][c];
            if (ch < '0' || ch > '4') continue;
            if (scale == 1) kb_pset(x + c, y + r, (kb_color)(ch - '0'));
            else kb_rectfill(x + c * scale, y + r * scale, scale, scale, (kb_color)(ch - '0'));
        }
}

int ui_text_wrap(const char *text, int x, int y, int max_chars, int max_lines, kb_color c) {
    if (!text || max_chars < 1) return 0;
    int lines = 0;
    const char *p = text;
    while (*p && lines < max_lines) {
        while (*p == ' ') p++;
        if (!*p) break;
        /* characters, not bytes: an accented letter is two, and is never cut in half */
        const char *end = p, *space = NULL;
        int n = 0;
        while (*end && *end != '\n' && n < max_chars) {
            if (*end == ' ') space = end;
            const char *q = end;
            kb_text_next(&q);
            end = q;
            n++;
        }
        if (*end && *end != '\n' && *end != ' ' && space) end = space;
        size_t take = (size_t)(end - p);
        char buf[200];
        if (take > sizeof buf - 3) take = sizeof buf - 3;
        memcpy(buf, p, take);
        buf[take] = '\0';
        const char *next = p + take;
        if (*next == '\n') next++;
        n = kb_text_width(buf) / KB_FONT_CELL_W;
        if (lines == max_lines - 1 && next[strspn(next, " \n")]) {   /* more than fits */
            while (take > 0 && (n > max_chars - 2 || buf[take - 1] == ' ')) { do take--; while (take > 0 && ((unsigned char)buf[take] & 0xC0) == 0x80); n--; }
            memcpy(buf + take, "..", 3);
        }
        kb_text(buf, x, y + lines * 9, c);
        p = next;
        lines++;
    }
    return lines;
}

void ui_slider(int x, int y, int w, int value, int max, bool selected) {
    kb_rectfill(x, y + 3, w, 3, selected ? ui_ink_on(UI_MID) : UI_MID);
    int kx = x + (max ? value * (w - 6) / max : 0);
    ui_rrect(kx, y, 7, 9, selected ? UI_PAPER : UI_LIGHT, UI_INK);
}

void ui_scrollbar(int x, int y, int h, int first, int visible, int total) {
    if (total <= visible) return;
    kb_vline(x + 1, y, y + h - 1, UI_LIGHT);
    int th = h * visible / total;
    if (th < 6) th = 6;
    int ty = y + (h - th) * first / (total - visible);
    kb_rectfill(x, ty, 3, th, UI_DARK);
}

void ui_row(int y, int h, bool selected) {
    if (selected) { ui_rrect(6, y, 224, h, UI_MID, UI_INK); kb_rectfill(4, y + 3, 2, h - 6, UI_INK); }
}

/* ------------------------------------------------------------------ sounds */
static kb_sound *g_snd[UI_SND_COUNT];

void ui_sounds_init(void) {
    if (g_snd[0]) return;
    g_snd[UI_SND_MOVE]   = kb_sound_tone(KB_WAVE_SQUARE, 1180.0f, 0.025f, 0.18f);
    g_snd[UI_SND_SELECT] = kb_sound_sweep(KB_WAVE_SQUARE, 700.0f, 1400.0f, 0.07f, 0.25f);
    g_snd[UI_SND_BACK]   = kb_sound_sweep(KB_WAVE_SQUARE, 900.0f, 450.0f, 0.07f, 0.22f);
    g_snd[UI_SND_ERROR]  = kb_sound_tone(KB_WAVE_SQUARE, 180.0f, 0.16f, 0.3f);
    g_snd[UI_SND_TOGGLE] = kb_sound_tone(KB_WAVE_TRIANGLE, 880.0f, 0.05f, 0.35f);
    static const float jingle[4] = { 523.25f, 659.25f, 783.99f, 1046.5f };   /* the Sound page's test chord */
    for (int i = 0; i < 4; i++) g_snd[UI_SND_JINGLE0 + i] = kb_sound_tone(KB_WAVE_TRIANGLE, jingle[i], i == 3 ? 0.5f : 0.16f, 0.45f);
}

void ui_sounds_free(void) {
    for (int i = 0; i < UI_SND_COUNT; i++) { kb_sound_free(g_snd[i]); g_snd[i] = NULL; }
}

void ui_play(ui_sound s) {
    if ((int)s >= 0 && s < UI_SND_COUNT && g_snd[s]) kb_audio_play(g_snd[s], s >= UI_SND_JINGLE0 ? KB_BUS_MUSIC : KB_BUS_SFX, 1.0f, 0.0f, false);
}

/* -------------------------------------------------------------------- menu */
#define MENU_VISIBLE 8

void ui_menu_open(ui_menu *m, const char *title) {
    memset(m, 0, sizeof *m);
    snprintf(m->title, sizeof m->title, "%s", title ? title : "");
}

void ui_menu_add(ui_menu *m, const char *opt) {
    if (m->n < UI_MENU_MAX) snprintf(m->opt[m->n++], sizeof m->opt[0], "%s", opt);
}

int ui_menu_update(ui_menu *m) {
    if (m->n == 0) return -1;
    if (kb_btn_repeat(KB_BTN_UP))   { m->sel = (m->sel + m->n - 1) % m->n; ui_play(UI_SND_MOVE); }
    if (kb_btn_repeat(KB_BTN_DOWN)) { m->sel = (m->sel + 1) % m->n; ui_play(UI_SND_MOVE); }
    if (m->sel < m->first) m->first = m->sel;
    if (m->sel >= m->first + MENU_VISIBLE) m->first = m->sel - MENU_VISIBLE + 1;
    if (kb_btnp(KB_BTN_A)) { ui_play(UI_SND_SELECT); return m->sel; }
    if (kb_btnp(KB_BTN_B)) { ui_play(UI_SND_BACK); return -1; }
    return -2;
}

void ui_menu_draw(const ui_menu *m) {
    int vis = m->n < MENU_VISIBLE ? m->n : MENU_VISIBLE;
    int h = 22 + vis * 13, y = 120 - h / 2;
    kb_fillp(kb_dither_pattern(8), KB_TRANSPARENT);
    kb_rectfill(0, 0, 240, 240, UI_INK);   /* 50% dim of whatever is behind */
    kb_fillp_reset();
    ui_rrect(40, y + 3, 164, h, UI_INK, UI_INK);   /* shadow */
    ui_rrect(36, y, 164, h, UI_PAPER, UI_INK);
    kb_rectfill(37, y + 1, 162, 13, UI_DARK);
    kb_text_centered(m->title, 118, y + 4, UI_ON_DARK);
    for (int i = 0; i < vis; i++) {
        int k = m->first + i, ry = y + 18 + i * 13;
        if (k == m->sel) ui_rrect(40, ry - 2, 156, 12, UI_MID, UI_INK);
        kb_text(m->opt[k], 46, ry, k == m->sel ? UI_ON_MID : UI_INK);
    }
    if (m->n > MENU_VISIBLE) ui_scrollbar(193, y + 17, vis * 13, m->first, MENU_VISIBLE, m->n);
}

/* ---------------------------------------------------------------- keyboard */
static const char *const KB_UP[4] = { "ABCDEFGHIJ", "KLMNOPQRST", "UVWXYZ-_!?", "0123456789" };
static const char *const KB_LO[4] = { "abcdefghij", "klmnopqrst", "uvwxyz.'&+", "0123456789" };
/* action row (row 4): col 0-1 case, 2-5 space, 6-7 delete, 8-9 ok */

void ui_kb_open(ui_keyboard *k, const char *title, const char *initial) {
    memset(k, 0, sizeof *k);
    snprintf(k->title, sizeof k->title, "%s", title ? title : "");
    snprintf(k->text, sizeof k->text, "%s", initial ? initial : "");
}

static int kb_action(int col) { return col <= 1 ? 0 : col <= 5 ? 1 : col <= 7 ? 2 : 3; }

int ui_kb_update(ui_keyboard *k) {
    k->blink++;
    if (kb_btn_repeat(KB_BTN_LEFT))  { k->col = (k->col + 9) % 10; ui_play(UI_SND_MOVE); }
    if (kb_btn_repeat(KB_BTN_RIGHT)) { k->col = (k->col + 1) % 10; ui_play(UI_SND_MOVE); }
    if (kb_btn_repeat(KB_BTN_UP))    { k->row = (k->row + 4) % 5; ui_play(UI_SND_MOVE); }
    if (kb_btn_repeat(KB_BTN_DOWN))  { k->row = (k->row + 1) % 5; ui_play(UI_SND_MOVE); }
    if (kb_btnp(KB_BTN_SELECT)) { k->lower = !k->lower; ui_play(UI_SND_TOGGLE); }
    if (kb_btnp(KB_BTN_START)) { ui_play(UI_SND_SELECT); return 1; }
    size_t len = strlen(k->text);
    if (kb_btn_repeat(KB_BTN_B)) {
        if (!len) { ui_play(UI_SND_BACK); return -1; }
        k->text[len - 1] = '\0';
        ui_play(UI_SND_MOVE);
    }
    if (kb_btnp(KB_BTN_A)) {
        if (k->row < 4) {
            if (len < UI_KB_MAX) { k->text[len] = (k->lower ? KB_LO : KB_UP)[k->row][k->col]; k->text[len + 1] = '\0'; ui_play(UI_SND_TOGGLE); }
            else ui_play(UI_SND_ERROR);
        } else switch (kb_action(k->col)) {
            case 0: k->lower = !k->lower; ui_play(UI_SND_TOGGLE); break;
            case 1: if (len && len < UI_KB_MAX && k->text[len - 1] != ' ') { k->text[len] = ' '; k->text[len + 1] = '\0'; } ui_play(UI_SND_TOGGLE); break;
            case 2: if (len) k->text[len - 1] = '\0'; ui_play(UI_SND_MOVE); break;
            default: ui_play(UI_SND_SELECT); return 1;
        }
    }
    return 0;
}

void ui_kb_draw(const ui_keyboard *k) {
    kb_fillp(kb_dither_pattern(8), KB_TRANSPARENT);
    kb_rectfill(0, 0, 240, 240, UI_INK);
    kb_fillp_reset();
    int y0 = 70;
    ui_rrect(8, y0, 224, 150, UI_PAPER, UI_INK);
    kb_rectfill(9, y0 + 1, 222, 13, UI_DARK);
    kb_text_centered(k->title, 120, y0 + 4, UI_ON_DARK);
    ui_rrect(16, y0 + 19, 208, 16, UI_LIGHT, UI_INK);
    kb_text(k->text, 21, y0 + 23, UI_ON_LIGHT);
    if ((k->blink / 20) % 2 == 0) kb_vline(21 + kb_text_width(k->text) + 2, y0 + 22, y0 + 31, UI_ON_LIGHT);
    char cnt[16];
    snprintf(cnt, sizeof cnt, "%d", UI_KB_MAX - (int)strlen(k->text));
    kb_text(cnt, 218 - kb_text_width(cnt), y0 + 23, ui_tone(UI_LIGHT, UI_MID));
    const char *const *rows = k->lower ? KB_LO : KB_UP;
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 10; c++) {
            int x = 20 + c * 20, y = y0 + 40 + r * 18;
            bool sel = (k->row == r && k->col == c);
            ui_rrect(x, y, 18, 16, sel ? UI_MID : UI_LIGHT, sel ? UI_INK : UI_MID);
            char s[2] = { rows[r][c], 0 };
            kb_text(s, x + 7, y + 5, sel ? UI_ON_MID : UI_ON_LIGHT);
        }
    static const char *const act[4] = { "aA", "SPACE", "DEL", "OK" };
    static const int ax[4] = { 0, 2, 6, 8 }, aw[4] = { 2, 4, 2, 2 };
    for (int i = 0; i < 4; i++) {
        int x = 20 + ax[i] * 20, y = y0 + 40 + 4 * 18, w = aw[i] * 20 - 2;
        bool sel = k->row == 4 && kb_action(k->col) == i;
        ui_rrect(x, y, w, 16, sel ? UI_MID : UI_LIGHT, sel ? UI_INK : UI_MID);
        kb_text_centered(act[i], x + w / 2 + 1, y + 5, sel ? UI_ON_MID : UI_ON_LIGHT);
    }
    ui_hints("A TYPE  B DEL  START OK  SEL aA");
}

/* ----------------------------------------------------------------- confirm */
void ui_confirm_open(ui_confirm *c, const char *text) {
    memset(c, 0, sizeof *c);
    snprintf(c->text, sizeof c->text, "%s", text);
}

int ui_confirm_update(ui_confirm *c) {
    if (kb_btnp(KB_BTN_LEFT) || kb_btnp(KB_BTN_RIGHT)) { c->sel ^= 1; ui_play(UI_SND_MOVE); }
    if (kb_btnp(KB_BTN_A)) { ui_play(c->sel ? UI_SND_SELECT : UI_SND_BACK); return c->sel ? 1 : -1; }
    if (kb_btnp(KB_BTN_B)) { ui_play(UI_SND_BACK); return -1; }
    return 0;
}

void ui_confirm_draw(const ui_confirm *c) {
    kb_fillp(kb_dither_pattern(8), KB_TRANSPARENT);
    kb_rectfill(0, 0, 240, 240, UI_INK);
    kb_fillp_reset();
    ui_rrect(24, 76, 192, 88, UI_PAPER, UI_INK);
    ui_text_wrap(c->text, 34, 88, 28, 4, UI_INK);
    for (int i = 0; i < 2; i++) {
        bool sel = (c->sel == (i == 0 ? 0 : 1));
        int x = i == 0 ? 50 : 130;
        ui_rrect(x, 136, 60, 18, sel ? UI_MID : UI_LIGHT, UI_INK);
        kb_text_centered(i == 0 ? "NO" : "YES", x + 31, 142, sel ? UI_ON_MID : UI_ON_LIGHT);
    }
}

void ui_message_draw(const char *text) {
    int lines = ui_text_wrap(text, -1000, 0, 30, 6, UI_INK);   /* (out of the picture: only counted) */
    int h = 48 + (lines > 3 ? (lines - 3) * 9 : 0), y = 118 - h / 2;
    ui_rrect(20, y + 2, 200, h, UI_INK, UI_INK);
    ui_rrect(18, y, 200, h, UI_PAPER, UI_INK);
    ui_text_wrap(text, 28, y + 10, 30, 6, UI_INK);
}

/* --------------------------------------------------------- controller art */
static void btn(int x, int y, int w, int h, bool down, const char *label) {
    ui_rrect(x, y, w, h, down ? UI_INK : UI_PAPER, UI_INK);
    if (!down) kb_hline(x + 2, x + w - 3, y + h - 2, UI_LIGHT);
    kb_text_centered(label, x + w / 2 + 1, y + (h - 7) / 2, down ? UI_PAPER : UI_INK);
}

void ui_controller(int x, int y, kb_buttons b) {
#define D(n) ((b >> KB_BTN_##n) & 1)
    ui_rrect(x, y + 10, 200, 92, UI_LIGHT, UI_INK);       /* body */
    btn(x + 8, y, 46, 14, D(L), "L");
    btn(x + 146, y, 46, 14, D(R), "R");
    btn(x + 30, y + 30, 18, 18, D(UP), "\x80");
    btn(x + 30, y + 66, 18, 18, D(DOWN), "\x81");
    btn(x + 12, y + 48, 18, 18, D(LEFT), "\x82");
    btn(x + 48, y + 48, 18, 18, D(RIGHT), "\x83");
    kb_rectfill(x + 31, y + 49, 16, 16, UI_MID);
    btn(x + 124, y + 62, 22, 22, D(A), "A");            /* face buttons read A, B, C from left to right */
    btn(x + 148, y + 46, 22, 22, D(B), "B");
    btn(x + 172, y + 30, 22, 22, D(C), "C");
    btn(x + 54, y + 85, 30, 12, D(SELECT), "SEL");
    btn(x + 86, y + 85, 36, 12, D(START), "START");
#undef D
}

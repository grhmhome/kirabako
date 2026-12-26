/* Kirabako Studio: dialogue and menu fonts (see st_fonts.h). */
#include "st_fonts.h"

#include <stdlib.h>
#include <string.h>

#include "st_project.h"
#include "kirabako/kb_gfx2d.h"

/* Tiny: 3×5 capitals, digits and signs, made for Kirabako. Each is five rows of three ('#' ink), characters
 * 32..126 in order (made by a script from row drawings); small letters (NULL here) use the capitals. */
static const char *const TINY[95] = {
    "...............", ".#..#..#.....#.", "#.##.#.........", "#.#####.#####.#", ".####..#..####.", "#.#..#.#.#..#.#", ".#.#.#.#.#.#.##", ".#..#..........",
    "..#.#..#..#...#", "#...#..#..#.#..", "...#.#.#.#.#...", "....#.###.#....", "..........#.#..", "......###......", ".............#.", "..#..#.#.#..#..",
    "####.##.##.####", ".#.##..#..#.###", "##...#.#.#..###", "##...#.#...###.", "#.##.####..#..#", "####..##...###.", ".###..####.####", "###..#.#..#..#.",
    "####.#####.####", "####.####..###.", "....#.....#....", "....#.....#.#..", "..#.#.#...#...#", "...###...###...", "#...#...#.#.#..", "##...#.#.....#.",
    ".#.#.#####...##", ".#.#.#####.##.#", "##.#.###.#.###.", ".###..#..#...##", "##.#.##.##.###.", "####..##.#..###", "####..##.#..#..", ".###..#.##.#.##",
    "#.##.#####.##.#", "###.#..#..#.###", "..#..#..##.#.#.", "#.##.###.#.##.#", "#..#..#..#..###", "#.########.##.#", "##.#.##.##.##.#", ".#.#.##.##.#.#.",
    "##.#.###.#..#..", ".#.#.##.###..##", "##.#.###.#.##.#", ".###...#...###.", "###.#..#..#..#.", "#.##.##.##.####", "#.##.##.##.#.#.", "#.##.########.#",
    "#.##.#.#.#.##.#", "#.##.#.#..#..#.", "###..#.#.#..###", "##.#..#..#..##.", "#..#...#...#..#", ".##..#..#..#.##", ".#.#.#.........", "............###",
    "#...#..........", NULL, NULL, NULL, NULL, NULL, NULL, NULL,
    NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL,
    NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL,
    NULL, NULL, NULL, ".##.#.#...#..##", ".#..#..#..#..#.", "##..#...#.#.##.", "...##..##......",
};

int st_pfont_count(void) { return ST_FONT_CHARS + kb_font_ext_count(); }
int st_pfont_char(int i) { return i < ST_FONT_CHARS ? ST_FONT_FIRST + i : kb_font_ext_char(i - ST_FONT_CHARS); }

/* Tiny has no room for accents: the plain letter (or sign) that says the same */
static int plain(int ch) {
    static const struct { const char *from; char to; } PLAIN[] = {
        { "ÀÁÂÃÄÅàáâãäåĂăĄąªÆæ", 'A' }, { "ÇçĆćČč", 'C' }, { "ĎďĐđÐð", 'D' }, { "ÈÉÊËèéêëĘęĚěŒœ€", 'E' }, { "Ğğ", 'G' },
        { "ÌÍÎÏìíîïİı", 'I' }, { "ĽľŁł£", 'L' }, { "ÑñŃńŇň", 'N' }, { "ÒÓÔÕÖØòóôõöøŐőº", 'O' }, { "Þþ", 'P' }, { "ŔŕŘř", 'R' },
        { "ŚśŞşŠšȘșß", 'S' }, { "ŢţŤťȚț", 'T' }, { "ÙÚÛÜùúûüŮůŰű", 'U' }, { "ÝýÿŸ", 'Y' }, { "ŹźŻżŽž", 'Z' }, { "¡", '!' }, { "¿", '?' },
        { "«»“”„", '"' }, { "‘’", '\'' }, { "‚", ',' }, { "–—", '-' }, { "…·•", '.' }, { "×", 'X' }, { "÷", '/' }, { "°", '*' },
    };
    if (ch < 128) return ch;
    for (size_t i = 0; i < sizeof PLAIN / sizeof PLAIN[0]; i++)
        for (const char *s = PLAIN[i].from; *s;) if (kb_text_next(&s) == ch) return PLAIN[i].to;
    return '?';
}

/* a Tiny glyph's 15 cells */
static const char *tiny_rows(int ch) {
    ch = plain(ch);
    if (ch >= 'a' && ch <= 'z') ch -= 32;
    const char *g = ch >= 32 && ch <= 126 ? TINY[ch - 32] : NULL;
    return g ? g : TINY['?' - 32];
}

static int clampf(int f) { return f >= 0 && f < ST_FONT_COUNT ? f : ST_FONT_MONO; }

int st_pfont_cell_w(int font) {
    switch (clampf(font)) {
    case ST_FONT_BOLD: return 7;
    case ST_FONT_TINY: return 4;
    default: return 6;
    }
}
int st_pfont_cell_h(int font) {
    switch (clampf(font)) {
    case ST_FONT_TALL: return 16;
    case ST_FONT_TINY: return 6;
    default: return 8;
    }
}
int st_pfont_line_h(int font) { return st_pfont_cell_h(font) + 2; }

/* the console font's rows for a character (bit 4 = left) */
static const uint8_t *mono_rows(int ch) {
    return kb_font_glyph(ch);
}

int st_pfont_glyph(int font, int ch, uint8_t *cell) {
    font = clampf(font);
    int cw = st_pfont_cell_w(font), chh = st_pfont_cell_h(font);
    uint8_t tmp[16 * 16];
    memset(tmp, 0, sizeof tmp);
    if (ch < ST_FONT_FIRST || (ch >= ST_FONT_FIRST + ST_FONT_CHARS - 1 && kb_font_ext_index(ch) < 0)) ch = '?';
    int w = 0;   /* glyph width before trimming */
    if (font == ST_FONT_TINY) {
        const char *g = tiny_rows(ch);
        for (int y = 0; y < 5; y++)
            for (int x = 0; x < 3; x++) tmp[y * cw + x] = g[y * 3 + x] == '#';
        w = 3;
    } else {
        const uint8_t *rows = mono_rows(ch);
        int tall = font == ST_FONT_TALL ? 2 : 1;
        for (int y = 0; y < 8; y++) {
            unsigned r = rows[y];
            if (font == ST_FONT_BOLD) r = (r << 1) | r;   /* bit 5 is the leftmost of 6 */
            int bits = font == ST_FONT_BOLD ? 6 : 5;
            for (int x = 0; x < bits; x++)
                if (r & (1u << (bits - 1 - x)))
                    for (int t = 0; t < tall; t++) tmp[(y * tall + t) * cw + x] = 1;
        }
        w = font == ST_FONT_BOLD ? 6 : 5;
    }
    int adv;
    if (font == ST_FONT_MONO) {
        adv = 6;
    } else {   /* proportional: trimmed to its ink, one pixel after it; a space is a fixed gap */
        int left = w, right = -1;
        for (int x = 0; x < w; x++)
            for (int y = 0; y < chh; y++)
                if (tmp[y * cw + x]) { if (x < left) left = x; if (x > right) right = x; }
        if (right < 0) {
            adv = font == ST_FONT_TINY ? 3 : 4;
        } else {
            for (int y = 0; y < chh; y++) {   /* move the ink to the left edge */
                for (int x = 0; x < cw; x++) tmp[y * cw + x] = (x + left < cw) ? tmp[y * cw + x + left] : 0;
            }
            adv = right - left + 2;
        }
    }
    if (cell) memcpy(cell, tmp, (size_t)cw * (size_t)chh);
    return adv;
}

int st_pfont_advance(int font, int ch) { return st_pfont_glyph(font, ch, NULL); }

int st_pfont_width(int font, const char *s) {
    if (clampf(font) == ST_FONT_MONO) return kb_text_width(s ? s : "");   /* the console's own measure */
    int w = 0, best = 0;
    while (s && *s) {
        int ch = kb_text_next(&s);
        if (ch == '\n') { if (w > best) best = w; w = 0; continue; }
        w += st_pfont_advance(font, ch);
    }
    if (w > best) best = w;
    return best > 0 ? best - 1 : 0;   /* no gap after the last character */
}

int st_pfont_text(int font, const char *s, int x, int y, int ink) {
    font = clampf(font);
    if (font == ST_FONT_MONO) return kb_text(s ? s : "", x, y, (kb_color)ink);   /* what kb.text draws */
    int cw = st_pfont_cell_w(font), chh = st_pfont_cell_h(font), x0 = x;
    uint8_t cell[16 * 16];
    for (const char *c = s; c && *c;) {
        int ch = kb_text_next(&c);
        if (ch == '\n') { x = x0; y += st_pfont_line_h(font); continue; }
        int adv = st_pfont_glyph(font, ch, cell);
        for (int yy = 0; yy < chh; yy++)
            for (int xx = 0; xx < cw; xx++)
                if (cell[yy * cw + xx]) kb_pset(x + xx, y + yy, (kb_color)ink);
        x += adv;
    }
    return st_pfont_width(font, s);
}

uint8_t *st_pfont_sheet(int font, int ink, int *w, int *h) {
    int cw = st_pfont_cell_w(font), chh = st_pfont_cell_h(font);
    int count = st_pfont_count(), W = 16 * cw, H = (count + 15) / 16 * chh;
    uint8_t *px = malloc((size_t)W * (size_t)H);
    if (!px) return NULL;
    memset(px, ST_CLEAR, (size_t)W * (size_t)H);
    uint8_t cell[16 * 16];
    for (int i = 0; i < count; i++) {
        st_pfont_glyph(font, st_pfont_char(i), cell);
        int ox = (i % 16) * cw, oy = (i / 16) * chh;
        for (int y = 0; y < chh; y++)
            for (int x = 0; x < cw; x++)
                if (cell[y * cw + x]) px[(size_t)(oy + y) * (size_t)W + (size_t)(ox + x)] = (uint8_t)ink;
    }
    *w = W;
    *h = H;
    return px;
}
